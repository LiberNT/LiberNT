/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     BTHUSB gives a MediaTek controller its firmware before it sends any HCI command
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "drivers/bluetooth/bthusb/usb.c"
#include "drivers/bluetooth/bthusb/intel.c"
#include "drivers/bluetooth/bthusb/mediatek.c"
#include "drivers/bluetooth/bthusb/bthusb.c"
#include "sdk/lib/drivers/rtkbtfw/rtkbtfw.c"
#include <hostrt.h>
#include <hostwdf.h>
#include <setjmp.h>

#define SECTIONS 5
#define MAPS (32 + 64)
#define DATA (MAPS + SECTIONS * 64)

typedef enum { RomOnly, FirmwareLoaded, Operational, Gone } CHIP_STATE;
typedef enum { AnswerNormal, AnswerNever, AnswerWrongOp, AnswerShort, AnswerStop } ANSWER_MODE;

static const ULONG SectionSize[SECTIONS] = { 600, 0, 250, 251, 300 };

static BTHUSB_DEVICE Dev;
static DEVICE_OBJECT Lower;
static jmp_buf ThreadExit;
static NTSTATUS ThreadStatus;

static UCHAR File[DATA + 2048];
static ULONG FileLength, FilePosition;
static BOOLEAN FilePresent;
static ULONG FilesOpened, FilesClosed;

static struct
{
    CHIP_STATE State;
    ANSWER_MODE Mode;
    BOOLEAN Kept;             /* The firmware runs since before the driver started */
    ULONG Id;
    ULONG HciCommands, VendorRequests, WmtCommands, PdoRequests;
    ULONG Section;            /* The section being downloaded */
    ULONG Received;
    ULONG Loaded, Skipped, Busy;
    BOOLEAN EndpointReset;
    UCHAR Answer[16];
    ULONG AnswerLength;
    ULONG NotReady;           /* Polls answered with no data before the answer */
} Chip;

static VOID Put32(PUCHAR Data, ULONG Value) { ULONG i; for (i = 0; i < 4; i++) Data[i] = (UCHAR)(Value >> (8 * i)); }

static VOID BuildFile(VOID)
{
    ULONG Index, Offset = DATA;

    for (Index = 0; Index < sizeof(File); Index++)
        File[Index] = (UCHAR)(Index * 7 + (Index >> 8));
    Put32(File + 32 + 12, SECTIONS);
    for (Index = 0; Index < SECTIONS; Index++)
    {
        Put32(File + MAPS + Index * 64 + 4, Offset);
        Put32(File + MAPS + Index * 64 + 8, SectionSize[Index]);
        Put32(File + MAPS + Index * 64 + 16, SectionSize[Index]);
        Offset += SectionSize[Index];
    }
    FileLength = Offset;
}

static VOID SendEvent(const UCHAR *Event, ULONG Length) { BthUsbReceive(&Dev, BthUsbRxEvent, Event, Length); }

static VOID WmtAnswer(UCHAR Op, UCHAR Flag)
{
    const UCHAR Answer[7] = { 0xe4, 5, 2, Op, 1, 0, Flag };

    RtlCopyMemory(Chip.Answer, Answer, sizeof(Answer));
    Chip.AnswerLength = sizeof(Answer);
    Chip.NotReady = 2;
    if (Chip.Mode == AnswerWrongOp)
        Chip.Answer[3] = Op + 1;
    if (Chip.Mode == AnswerShort)
        Chip.AnswerLength = 6;
    if (Chip.Mode == AnswerNever)
        Chip.NotReady = MAXULONG;
}

static VOID WmtCommand(const UCHAR *Data, ULONG Length)
{
    ULONG Size = Length - 8, Index;
    UCHAR Op = Data[4], Flag = Data[7];

    Chip.WmtCommands++;
    HOST_CHECK(Length >= 8 && Data[2] == Length - 3 && Data[3] == 1);
    HOST_CHECK((ULONG)(Data[5] | (Data[6] << 8)) == Size + 1);
    HOST_CHECK_MSG(Chip.AnswerLength == 0, "a command was sent before the answer to the last one was read");
    if (Chip.Mode == AnswerStop)
        Dev.Stopping = TRUE;
    if (Op == 6)
    {
        HOST_CHECK(Flag == 0 && Size == 1 && Data[8] == 1);
        HOST_CHECK_MSG(Chip.Loaded + Chip.Skipped == 4, "enabled after %u of 4 sections", Chip.Loaded + Chip.Skipped);
        HOST_CHECK_MSG(Chip.EndpointReset, "enabled before the endpoint reset option was set");
        Chip.State = Operational;
        WmtAnswer(6, 0);
        return;
    }
    HOST_CHECK_MSG(Op == 1, "operation %u", Op);
    if (Flag == 0)
    {
        HOST_CHECK(Size == 53 && Data[8] == 0);
        for (Index = 0; Index < SECTIONS; Index++)
        {
            if (!memcmp(Data + 9, File + MAPS + Index * 64 + 12, 52))
                break;
        }
        HOST_CHECK_MSG(Index < SECTIONS && SectionSize[Index], "unknown or empty section announced");
        Chip.Section = Index;
        Chip.Received = 0;
        if (Chip.Kept || Index == 2)
        {
            Chip.Skipped++;
            WmtAnswer(1, 2);
        }
        else if (Index == 3 && Chip.Busy < 3)
        {
            Chip.Busy++;
            WmtAnswer(1, 1);
        }
        else
        {
            WmtAnswer(1, 0);
        }
        return;
    }
    if (Chip.Section >= SECTIONS || Size == 0 || Size > SectionSize[Chip.Section] - Chip.Received)
    {
        HOST_CHECK_MSG(FALSE, "%u bytes do not fit section %u", Size, Chip.Section);
        WmtAnswer(1, 0);
        return;
    }
    HOST_CHECK_MSG(!memcmp(Data + 8, File + File[MAPS + Chip.Section * 64 + 4] +
                           (File[MAPS + Chip.Section * 64 + 5] << 8) + Chip.Received, Size),
                   "section %u differs at %u", Chip.Section, Chip.Received);
    HOST_CHECK_MSG(Flag == (Chip.Received == 0 ? 1 : Chip.Received + Size == SectionSize[Chip.Section] ? 3 : 2),
                   "flag %u at %u of section %u", Flag, Chip.Received, Chip.Section);
    Chip.Received += Size;
    if (Chip.Received == SectionSize[Chip.Section])
        Chip.Loaded++;
    WmtAnswer(1, 0);
}

/* A controller without its firmware answers an HCI command with an error and leaves the bus */
static VOID HciCommand(const UCHAR *Data, ULONG Length)
{
    UCHAR Event[14] = { 0x0e, 4, 1, Data[0], Data[1], 0 };
    USHORT Opcode = (USHORT)(Data[0] | (Data[1] << 8));

    if (Opcode == 0xfc6f)
    {
        WmtCommand(Data, Length);
        return;
    }
    Chip.HciCommands++;
    if (Chip.State != Operational)
    {
        Event[5] = 1;
        SendEvent(Event, 6);
        Chip.State = Gone;
        return;
    }
    if (Opcode == 0x1001)
    {
        Event[1] = 12;
        Event[6] = 12;
        Event[9] = 12;
        Event[10] = 0x46;
        SendEvent(Event, 14);
        return;
    }
    SendEvent(Event, 6);
}

static NTSTATUS Control(struct _URB_CONTROL_TRANSFER *Transfer)
{
    PUSB_DEFAULT_PIPE_SETUP_PACKET Setup = (PUSB_DEFAULT_PIPE_SETUP_PACKET)Transfer->SetupPacket;
    ULONG Register = ((ULONG)Setup->wValue.W << 16) | Setup->wIndex.W, Value = 0;
    BOOLEAN In = (Setup->bmRequestType.B & 0x80) != 0;

    Chip.VendorRequests++;
    HOST_CHECK(Transfer->TransferFlags & USBD_DEFAULT_PIPE_TRANSFER);
    HOST_CHECK(In == !!(Transfer->TransferFlags & USBD_TRANSFER_DIRECTION_IN));
    HOST_CHECK(Setup->wLength == Transfer->TransferBufferLength);
    switch ((Setup->bmRequestType.B << 8) | Setup->bRequest)
    {
        case 0xc063:
            HOST_CHECK(Transfer->TransferBufferLength == 4);
            if (Register == 0x70010200) Value = Chip.Id;
            if (Register == 0x80021004) Value = 0xab00;
            Put32(Transfer->TransferBuffer, Value);
            return STATUS_SUCCESS;
        case 0xc001:
            HOST_CHECK(Setup->wValue.W == 48 && Setup->wIndex.W == 0);
            if (Chip.NotReady)
            {
                if (Chip.NotReady != MAXULONG) Chip.NotReady--;
                Transfer->TransferBufferLength = 0;
                return STATUS_SUCCESS;
            }
            HOST_CHECK(Chip.AnswerLength && Transfer->TransferBufferLength >= Chip.AnswerLength);
            RtlCopyMemory(Transfer->TransferBuffer, Chip.Answer, Chip.AnswerLength);
            Transfer->TransferBufferLength = Chip.AnswerLength;
            Chip.AnswerLength = 0;
            return STATUS_SUCCESS;
        case 0x5e02:
            HOST_CHECK(Register == 0x74011890 && Transfer->TransferBufferLength == 4);
            HOST_CHECK(*(PULONG)Transfer->TransferBuffer == 0x00010001);
            Chip.EndpointReset = TRUE;
            return STATUS_SUCCESS;
    }
    HOST_CHECK_MSG(FALSE, "request %02x %02x", Setup->bmRequestType.B, Setup->bRequest);
    return STATUS_UNSUCCESSFUL;
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    PURB Urb = Stack->Parameters.Others.Argument1;
    PIO_COMPLETION_ROUTINE Completion = Stack->CompletionRoutine;
    PVOID Context = Stack->Context;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Chip.State == Gone)
        Status = STATUS_DEVICE_NOT_CONNECTED;
    else if (Urb->UrbHeader.Function == URB_FUNCTION_CLASS_DEVICE)
        HciCommand(Urb->UrbControlVendorClassRequest.TransferBuffer, Urb->UrbControlVendorClassRequest.TransferBufferLength);
    else if (Urb->UrbHeader.Function == URB_FUNCTION_CONTROL_TRANSFER)
        Status = Control(&Urb->UrbControlTransfer);
    else
        HOST_CHECK_MSG(FALSE, "URB function %x", Urb->UrbHeader.Function);

    Irp->IoStatus.Status = Status;
    if (Completion)
        Completion(DeviceObject, Irp, Context);
    else
        free(Irp);
    return Status;
}

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG Code, PDEVICE_OBJECT DeviceObject, PVOID In, ULONG InLength, PVOID Out, ULONG OutLength,
                                         BOOLEAN Internal, PKEVENT Event, PIO_STATUS_BLOCK IoStatus)
{
    (void)Code; (void)In; (void)InLength; (void)Out; (void)OutLength; (void)Internal; (void)Event; (void)IoStatus;
    return HostAllocateIrp(DeviceObject->StackSize);
}
PIRP NTAPI IoAllocateIrp(CCHAR StackSize, BOOLEAN ChargeQuota) { (void)ChargeQuota; return HostAllocateIrp(StackSize); }
VOID NTAPI IoFreeIrp(PIRP Irp) { free(Irp); }

NTSTATUS NTAPI ZwCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK IoStatus, PLARGE_INTEGER Size,
                            ULONG FileAttributes, ULONG Share, ULONG Disposition, ULONG Options, PVOID Ea, ULONG EaLength)
{
    static const WCHAR Name[] = L"\\SystemRoot\\System32\\drivers\\mediatek\\BT_RAM_CODE_MT7925_1_1_hdr.bin";

    (void)Access; (void)IoStatus; (void)Size; (void)FileAttributes; (void)Share; (void)Disposition; (void)Options; (void)Ea; (void)EaLength;
    HOST_CHECK_MSG(Attributes->ObjectName->Length == sizeof(Name) - sizeof(WCHAR) &&
                   !memcmp(Attributes->ObjectName->Buffer, Name, sizeof(Name) - sizeof(WCHAR)), "wrong firmware name");
    if (!FilePresent)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    FilesOpened++;
    FilePosition = 0;
    *Handle = (HANDLE)(ULONG_PTR)0x44;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI ZwQueryInformationFile(HANDLE Handle, PIO_STATUS_BLOCK IoStatus, PVOID Information, ULONG Length, FILE_INFORMATION_CLASS Class)
{
    (void)Handle; (void)IoStatus; (void)Length;
    HOST_CHECK(Class == FileStandardInformation);
    ((PFILE_STANDARD_INFORMATION)Information)->EndOfFile.QuadPart = FileLength;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI ZwReadFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, PIO_STATUS_BLOCK IoStatus, PVOID Buffer,
                          ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    (void)Handle; (void)Event; (void)Apc; (void)Context; (void)Offset; (void)Key;
    Length = min(Length, FileLength - FilePosition);
    RtlCopyMemory(Buffer, File + FilePosition, Length);
    FilePosition += Length;
    IoStatus->Information = Length;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI ZwClose(HANDLE Handle) { (void)Handle; FilesClosed++; return STATUS_SUCCESS; }
NTSTATUS NTAPI PsTerminateSystemThread(NTSTATUS Status) { ThreadStatus = Status; longjmp(ThreadExit, 1); }

static PWDFDEVICE_INIT PdoAllocate(PWDF_DRIVER_GLOBALS Globals, WDFDEVICE Device) { (void)Globals; (void)Device; Chip.PdoRequests++; return NULL; }

static VOID Run(const char *Name, USHORT VendorId, USHORT ProductId, ANSWER_MODE Mode, BOOLEAN Present, BOOLEAN Kept)
{
    ULONG Allocations = HostPoolAllocations - HostPoolFrees, Kind;

    printf("-- %s\n", Name);
    RtlZeroMemory(&Chip, sizeof(Chip));
    RtlZeroMemory(&Dev, sizeof(Dev));
    Chip.Id = 0x7925;
    Chip.Mode = Mode;
    Chip.Kept = Kept;
    FilePresent = Present;
    FilesOpened = FilesClosed = 0;
    Lower.StackSize = 2;
    Dev.LowerDeviceObject = &Lower;
    Dev.VendorId = VendorId;
    Dev.ProductId = ProductId;
    Dev.EventPacketSize = 16;
    KeInitializeSpinLock(&Dev.Lock);
    KeInitializeEvent(&Dev.EventArrived, NotificationEvent, FALSE);
    KeInitializeEvent(&Dev.IoDrained, NotificationEvent, FALSE);
    for (Kind = 0; Kind < BthUsbRxKinds; Kind++)
        InitializeListHead(&Dev.Rx[Kind].Packets);
    ThreadStatus = STATUS_PENDING;
    if (!setjmp(ThreadExit))
        BthUsbThread(&Dev);
    BthUsbFlushPackets(&Dev);
    HOST_CHECK_MSG(ThreadStatus != STATUS_PENDING, "the thread returned without ending");
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Allocations, "pool memory leaked");
    HOST_CHECK(FilesOpened == FilesClosed);
}

static VOID CheckQuiet(NTSTATUS Expected)
{
    HOST_CHECK_MSG(ThreadStatus == Expected, "status %08x, expected %08x", (unsigned)ThreadStatus, (unsigned)Expected);
    HOST_CHECK_MSG(Chip.HciCommands == 0, "%u HCI commands went to a controller without firmware", Chip.HciCommands);
    HOST_CHECK_MSG(Chip.State == RomOnly, "the controller left the bus");
    HOST_CHECK(!Dev.Ready && Chip.PdoRequests == 0);
}

static VOID CheckWorking(ULONG Loaded, ULONG Skipped)
{
    HOST_CHECK_MSG(ThreadStatus == STATUS_SUCCESS, "status %08x", (unsigned)ThreadStatus);
    HOST_CHECK_MSG(Chip.State == Operational, "the controller is in state %d", Chip.State);
    HOST_CHECK_MSG(Chip.Loaded == Loaded && Chip.Skipped == Skipped, "%u sections loaded, %u skipped", Chip.Loaded, Chip.Skipped);
    HOST_CHECK_MSG(Dev.Ready && Chip.PdoRequests == 1, "no radio was created");
    HOST_CHECK_MSG(Dev.Version.Manufacturer == 0x46, "manufacturer %u", Dev.Version.Manufacturer);
}

int main(void)
{
    ULONG64 Start;

    HostWdfSet(WdfPdoInitAllocate, PdoAllocate);
    BuildFile();

    Run("firmware download", 0x0e8d, 0x0717, AnswerNormal, TRUE, FALSE);
    CheckWorking(3, 1);
    HOST_CHECK_MSG(Chip.Busy == 3, "asked again %u times", Chip.Busy);

    Run("firmware already running", 0x0e8d, 0x0717, AnswerNormal, TRUE, TRUE);
    CheckWorking(0, 4);

    Run("module with another vendor's id", 0x0489, 0xe113, AnswerNormal, TRUE, FALSE);
    CheckWorking(3, 1);

    Run("no firmware file", 0x0e8d, 0x0717, AnswerNormal, FALSE, FALSE);
    CheckQuiet(STATUS_OBJECT_NAME_NOT_FOUND);
    HOST_CHECK(Chip.WmtCommands == 0);

    FileLength--;
    Run("truncated file", 0x0e8d, 0x0717, AnswerNormal, TRUE, FALSE);
    CheckQuiet(STATUS_INVALID_IMAGE_FORMAT);
    HOST_CHECK(Chip.WmtCommands == 0);
    FileLength = 64;
    Run("file without a section table", 0x0e8d, 0x0717, AnswerNormal, TRUE, FALSE);
    CheckQuiet(STATUS_INVALID_IMAGE_FORMAT);
    BuildFile();
    Put32(File + 32 + 12, 0x04000001);
    Run("section count that wraps", 0x0e8d, 0x0717, AnswerNormal, TRUE, FALSE);
    CheckQuiet(STATUS_INVALID_IMAGE_FORMAT);
    BuildFile();
    Put32(File + MAPS + 4, 0xffffff00);
    Run("section offset that wraps", 0x0e8d, 0x0717, AnswerNormal, TRUE, FALSE);
    CheckQuiet(STATUS_INVALID_IMAGE_FORMAT);
    BuildFile();

    Run("answer to another operation", 0x0e8d, 0x0717, AnswerWrongOp, TRUE, FALSE);
    CheckQuiet(STATUS_DEVICE_PROTOCOL_ERROR);
    Run("answer too short", 0x0e8d, 0x0717, AnswerShort, TRUE, FALSE);
    CheckQuiet(STATUS_DEVICE_PROTOCOL_ERROR);
    Start = HostGetInterruptTime();
    Run("no answer", 0x0e8d, 0x0717, AnswerNever, TRUE, FALSE);
    CheckQuiet(STATUS_IO_TIMEOUT);
    HOST_CHECK_MSG(HostGetInterruptTime() - Start < 20 * 10000000ULL, "waited for more than 20 s");
    Run("device stopped during the download", 0x0e8d, 0x0717, AnswerStop, TRUE, FALSE);
    CheckQuiet(STATUS_CANCELLED);
    HOST_CHECK_MSG(Chip.WmtCommands == 1, "%u commands after the stop", Chip.WmtCommands - 1);

    Run("controller of another vendor", 0x0a12, 0x0001, AnswerNormal, TRUE, FALSE);
    HOST_CHECK_MSG(Chip.VendorRequests == 0 && Chip.WmtCommands == 0, "it got MediaTek requests");
    HOST_CHECK(Chip.HciCommands != 0);
    return HOST_CHECK_DONE();
}
