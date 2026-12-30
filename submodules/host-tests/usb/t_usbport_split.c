/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     USB requests that are longer than one transfer of the controller: sent in parts, and ended exactly once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"
#include <sys/wait.h>
#include <unistd.h>

#define PART 4096
#define PAGES 20
#define MAX_PARTS 64

/* The client frees all of it when the request ends */
typedef struct _REQUEST
{
    IRP Irp;
    IO_STACK_LOCATION Stack[2];
    URB Urb;
    MDL Mdl;
    PFN_NUMBER Pages[PAGES];
} REQUEST;

static PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
static USBPORT_DEVICE_HANDLE Device;
static USBPORT_PIPE_HANDLE Pipe;
static PUSBPORT_ENDPOINT Endpoint;
static USBPORT_IRP_TABLE ActiveTable, PendingTable;
static REQUEST *Request;
static PUSBPORT_TRANSFER Parent;
static UCHAR Buffer[PAGES * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static ULONG RequestLength, BaseBlocks;

/* The memory as the controller sees it */
static ULONGLONG FirstAddress, RunDistance;
static ULONG RunPages;

/* What the controller has got, in the order in which it got it */
static struct
{
    PUSBPORT_TRANSFER_PARAMETERS Parameters;
    PUSBPORT_SCATTER_GATHER_LIST List;
    BOOLEAN IsOpen;
} Sent[MAX_PARTS];
static ULONG SentCount, Attempts, FailAttempt, Moved;
static MPSTATUS FailStatus;
static BOOLEAN IsStopped, IsUsb3, IsFull;

/* How the request ended */
static ULONG Ended, EndLength;
static USBD_STATUS EndStatus;
static NTSTATUS EndIrpStatus;

static UCHAR StreamByte(ULONG Position)
{
    return (UCHAR)(Position * 7 + (Position >> 8) + 1);
}

static ULONG OpenParts(VOID)
{
    ULONG i, Count = 0;

    for (i = 0; i < SentCount; i++)
        Count += Sent[i].IsOpen;
    return Count;
}

VOID NTAPI IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    HOST_CHECK(Irp == &Request->Irp);
    HOST_CHECK_MSG(!HeldCount, "the request was completed with a spin lock held");
    HOST_CHECK_MSG(!Irp->CancelRoutine, "the request was completed with a cancel routine");
    HOST_CHECK_MSG(!OpenParts(), "the request ended while the controller has %u of its parts", OpenParts());
    if (Ended++)
        return;
    EndStatus = Request->Urb.UrbHeader.Status;
    EndLength = Request->Urb.UrbControlTransfer.TransferBufferLength;
    EndIrpStatus = Irp->IoStatus.Status;
    HOST_CHECK(!mprotect(Request, PAGE_SIZE * 2, PROT_NONE));
}

VOID NTAPI KeBugCheckEx(ULONG Code, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3, ULONG_PTR P4)
{
    HostFail("bug check 0x%x (%lx)", (unsigned)Code, (unsigned long)P1);
}

VOID NTAPI USBPORT_DetachDumpEndpoint(PUSBPORT_DUMP_CONTEXT Context, PUSBPORT_ENDPOINT DumpEndpoint)
{
}

static NTSTATUS NTAPI AllocateChannel(PDMA_ADAPTER DmaAdapter, PDEVICE_OBJECT DeviceObject, ULONG Registers, PDRIVER_CONTROL Routine,
                                      PVOID Context)
{
    Routine(DeviceObject, NULL, (PVOID)0x1234, Context);
    return STATUS_SUCCESS;
}

static PHYSICAL_ADDRESS NTAPI MapPages(PDMA_ADAPTER DmaAdapter, PMDL Mdl, PVOID MapRegisterBase, PVOID CurrentVa, PULONG Length,
                                       BOOLEAN WriteToDevice)
{
    ULONG_PTR Offset = (PUCHAR)CurrentVa - Buffer;
    PHYSICAL_ADDRESS Address;
    ULONG Run = RunPages * PAGE_SIZE;

    Address.QuadPart = FirstAddress + Offset / Run * RunDistance + Offset % Run;
    *Length = min(*Length, Run - Offset % Run);
    return Address;
}

static PUCHAR MemoryAt(ULONGLONG Address)
{
    ULONGLONG Offset = Address - FirstAddress;
    ULONG_PTR Place = Offset / RunDistance * RunPages * PAGE_SIZE + Offset % RunDistance;

    if (Address < FirstAddress || Offset % RunDistance >= RunPages * PAGE_SIZE || Place >= sizeof(Buffer))
        HostFail("the controller uses address 0x%llx", (unsigned long long)Address);
    return Buffer + Place;
}

static BOOLEAN NTAPI FlushBuffers(PDMA_ADAPTER DmaAdapter, PMDL Mdl, PVOID MapRegisterBase, PVOID CurrentVa, ULONG Length, BOOLEAN WriteToDevice)
{
    HOST_CHECK(Mdl == &Request->Mdl && MapRegisterBase == (PVOID)0x1234);
    HOST_CHECK_MSG(!OpenParts(), "the buffer was flushed while the controller has %u parts of it", OpenParts());
    Record("flush ");
    return TRUE;
}

static VOID NTAPI FreeRegisters(PDMA_ADAPTER DmaAdapter, PVOID MapRegisterBase, ULONG Count)
{
    HOST_CHECK(MapRegisterBase == (PVOID)0x1234);
    HOST_CHECK_MSG(!OpenParts(), "the map registers were freed while the controller has %u parts of the buffer", OpenParts());
    Record("free ");
}

static VOID AddSent(PUSBPORT_TRANSFER_PARAMETERS Parameters, PUSBPORT_SCATTER_GATHER_LIST List)
{
    ULONG i, Length = 0;

    for (i = 0; i < List->SgElementCount; i++)
    {
        HOST_CHECK_MSG(List->SgElement[i].SgOffset == Length, "part %u, element %u starts at %u, expected %u", SentCount, i,
                       (unsigned)List->SgElement[i].SgOffset, Length);
        HOST_CHECK_MSG((PUCHAR)List->MappedSystemVa + Length == MemoryAt(List->SgElement[i].SgPhysicalAddress.QuadPart),
                       "part %u, element %u has another virtual than physical address", SentCount, i);
        HOST_CHECK(List->SgElement[i].SgTransferLength &&
                   (List->SgElement[i].SgPhysicalAddress.QuadPart & (PAGE_SIZE - 1)) + List->SgElement[i].SgTransferLength <= PAGE_SIZE);
        Length += (ULONG)List->SgElement[i].SgTransferLength;
    }
    HOST_CHECK_MSG(Length == Parameters->TransferBufferLength, "the elements of part %u cover %u of %u bytes", SentCount, Length,
                   Parameters->TransferBufferLength);
    HOST_CHECK(List->CurrentVa == (ULONG_PTR)List->MappedSystemVa);
    HOST_CHECK((Parameters != &Parent->TransferParameters) == (RequestLength > Endpoint->EndpointProperties.MaxTransferSize));
    HOST_CHECK(Parameters->TransferBufferLength && Parameters->TransferBufferLength <= Endpoint->EndpointProperties.MaxTransferSize);
    if (SentCount == MAX_PARTS)
        HostFail("too many parts");
    Sent[SentCount].Parameters = Parameters;
    Sent[SentCount].List = List;
    Sent[SentCount++].IsOpen = TRUE;
}

static MPSTATUS NTAPI SubmitPart(PVOID MiniPortExtension, PVOID MiniPortEndpoint, PUSBPORT_TRANSFER_PARAMETERS Parameters,
                                 PVOID MiniPortTransfer, PUSBPORT_SCATTER_GATHER_LIST SgList)
{
    CHECK_LOCKED("SubmitTransfer");
    HOST_CHECK(SgList == &USBPORT_GetMiniportTransferHeader(MiniPortTransfer)->Transfer->SgList);
    HOST_CHECK(Parameters == &USBPORT_GetMiniportTransferHeader(MiniPortTransfer)->Transfer->TransferParameters);
    HOST_CHECK_MSG(!IsStopped, "part %u was sent behind one that ended short", SentCount);
    memset(MiniPortTransfer, 0xCC, MINIPORT_TRANSFER_SIZE);
    if (IsFull)
        return MP_STATUS_BUSY;
    if (++Attempts == FailAttempt)
        return FailStatus;
    AddSent(Parameters, SgList);
    return MP_STATUS_SUCCESS;
}

static VOID NTAPI AbortPart(PVOID MiniPortExtension, PVOID MiniPortEndpoint, PVOID MiniPortTransfer, PULONG CompletedLength)
{
    ULONG i;

    CHECK_LOCKED("AbortTransfer");
    for (i = 0; i < SentCount && Sent[i].Parameters != &USBPORT_GetMiniportTransferHeader(MiniPortTransfer)->Transfer->TransferParameters; i++)
        ;
    HOST_CHECK_MSG(i < SentCount && Sent[i].IsOpen, "a part that the controller does not have was aborted");
    Sent[i].IsOpen = FALSE;
    *CompletedLength = AbortedLength;
    Moved += AbortedLength;
    Record("abort ");
}

/* The controller moves Length bytes of a part and is through with it. USB 3 miniports report that without the miniport lock */
static VOID EndPart(ULONG Number, USBD_STATUS Status, ULONG Length)
{
    PUSBPORT_SCATTER_GATHER_LIST List = Sent[Number].List;
    ULONG i, j, Done;
    KIRQL OldIrql;

    HOST_CHECK(Sent[Number].IsOpen);
    Sent[Number].IsOpen = FALSE;
    for (i = Done = 0; Done < Length; i++)
    {
        for (j = 0; j < List->SgElement[i].SgTransferLength && Done < Length; j++, Done++)
            *MemoryAt(List->SgElement[i].SgPhysicalAddress.QuadPart + j) = StreamByte(Moved++);
    }
    if (IsUsb3)
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    else
        KeAcquireSpinLock(&Extension->MiniportSpinLock, &OldIrql);
    USBPORT_MiniportCompleteTransfer(Controller.Miniport, Endpoint + 1, Sent[Number].Parameters, Status, Length);
    if (IsUsb3)
        KeLowerIrql(OldIrql);
    else
        KeReleaseSpinLock(&Extension->MiniportSpinLock, OldIrql);
}

static ULONG LengthOf(ULONG Number)
{
    return Sent[Number].Parameters->TransferBufferLength;
}

/* What the driver does by itself until it waits for the controller */
static VOID Pump(VOID)
{
    ULONG i;

    for (i = 0; i < 3; i++)
    {
        USBPORT_FlushDoneTransfers(&Fdo);
        USBPORT_WorkerThreadHandler(&Fdo);
        NextFrame();
        Work(Endpoint);
    }
    USBPORT_FlushDoneTransfers(&Fdo);
}

static VOID Start(ULONG Type, BOOLEAN Usb3, ULONG MaxLength)
{
    StartController(Usb3 ? USB_MINIPORT_FLAGS_USB3 : 0, TOTAL_USB11_BUS_BANDWIDTH);
    IsUsb3 = Usb3;
    Interface.Packet.SubmitTransfer = SubmitPart;
    Interface.Packet.AbortTransfer = AbortPart;
    if (Usb3)
        Interface.Packet.MiniPortVersion = USB_MINIPORT_VERSION_XHCI;
    AdapterOperations.AllocateAdapterChannel = AllocateChannel;
    AdapterOperations.MapTransfer = MapPages;
    AdapterOperations.FlushAdapterBuffers = FlushBuffers;
    AdapterOperations.FreeMapRegisters = FreeRegisters;
    Extension->NumberMapRegs = PAGES;
    Extension->ActiveIrpTable = &ActiveTable;
    Extension->PendingIrpTable = &PendingTable;
    memset(&ActiveTable, 0, sizeof(ActiveTable));
    memset(&PendingTable, 0, sizeof(PendingTable));
    RootHub.CommonExtension.IsPDO = TRUE;
    RootHub.FdoDevice = &Fdo;
    Requirements.MaxTransferSize = MaxLength;
    InitDevice(&Device, UsbFullSpeed, 1);
    InitPipe(&Pipe, Type, Type == USB_ENDPOINT_TYPE_CONTROL ? 0 : 0x81, 64, 1);
    Endpoint = OpenEndpointOf(&Device, &Pipe);
    Endpoint->EndpointProperties.MaxTransferSize = MaxLength;
    memset(Buffer, 0, sizeof(Buffer));
    memset(Sent, 0, sizeof(Sent));
    SentCount = Attempts = FailAttempt = Moved = 0;
    IsStopped = IsFull = FALSE;
    Ended = EndLength = 0;
    EndStatus = EndIrpStatus = 0x5A5A5A5A;
    FirstAddress = Usb3 ? 0x1F0000000 : 0x10000000;
    RunDistance = Usb3 ? 0x30000000 : 0x300000;
    RunPages = 1;
    BaseBlocks = PoolBlocks;
}

/* A read of Length bytes to a buffer that starts Offset bytes into a page */
static VOID Send(ULONG Offset, ULONG Length)
{
    ULONG i;

    RequestLength = Length;
    Request = mmap(NULL, PAGE_SIZE * 2, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    C_ASSERT(sizeof(*Request) <= PAGE_SIZE * 2);
    Request->Mdl.Size = (CSHORT)(sizeof(MDL) + PAGES * sizeof(PFN_NUMBER));
    Request->Mdl.MdlFlags = MDL_MAPPED_TO_SYSTEM_VA;
    Request->Mdl.StartVa = Buffer;
    Request->Mdl.ByteOffset = Offset;
    Request->Mdl.ByteCount = Length;
    Request->Mdl.MappedSystemVa = Buffer + Offset;
    for (i = 0; i < PAGES; i++)
        Request->Pages[i] = 0x100 + i;
    Request->Urb.UrbHeader.Function = URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER;
    Request->Urb.UrbHeader.Status = USBD_STATUS_PENDING;
    Request->Urb.UrbHeader.UsbdDeviceHandle = &Device;
    Request->Urb.UrbControlTransfer.PipeHandle = &Pipe;
    Request->Urb.UrbControlTransfer.TransferFlags = USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK;
    Request->Urb.UrbControlTransfer.TransferBufferLength = Length;
    Request->Urb.UrbControlTransfer.TransferBuffer = Buffer + Offset;
    Request->Urb.UrbControlTransfer.TransferBufferMDL = &Request->Mdl;
    Request->Irp.StackCount = 1;
    Request->Irp.CurrentLocation = 1;
    Request->Irp.Tail.Overlay.CurrentStackLocation = Request->Stack;
    Request->Stack[0].DeviceObject = &RootHubPdo;
    Request->Stack[0].Parameters.Others.Argument1 = &Request->Urb;
    if (USBPORT_AllocateTransfer(&Fdo, &Request->Urb, &Device, &Request->Irp, NULL) != USBD_STATUS_SUCCESS)
        HostFail("no transfer");
    Parent = Request->Urb.UrbControlTransfer.hca.Reserved8[0];
    InterlockedIncrement(&Device.DeviceHandleLock);
    USBPORT_QueueTransferUrb(&Request->Urb);
}

static VOID CheckEnded(const char *Name, USBD_STATUS Status, ULONG Length)
{
    ULONG i;

    HOST_CHECK_MSG(Ended == 1, "%s: the request ended %u times", Name, Ended);
    HOST_CHECK_MSG(EndStatus == Status, "%s: status 0x%x, expected 0x%x", Name, (unsigned)EndStatus, (unsigned)Status);
    HOST_CHECK_MSG(EndIrpStatus == USBPORT_USBDStatusToNtStatus(NULL, Status), "%s: the IRP has 0x%x", Name, (unsigned)EndIrpStatus);
    HOST_CHECK_MSG(EndLength == Length, "%s: %u bytes, expected %u", Name, EndLength, Length);
    HOST_CHECK_MSG(PoolBlocks == BaseBlocks, "%s: %d blocks are left", Name, (int)(PoolBlocks - BaseBlocks));
    HOST_CHECK_MSG(IsListEmpty(&Endpoint->TransferList) && IsListEmpty(&Endpoint->CancelList) && IsListEmpty(&Endpoint->MappingTransferList) &&
                   IsListEmpty(&Endpoint->PendingTransferList) && IsListEmpty(&Extension->DoneTransferList), "%s: a list is not empty", Name);
    HOST_CHECK(!OpenParts() && !HeldCount && !Endpoint->TimeoutPin && !Device.DeviceHandleLock);
    for (i = 0; i < RTL_NUMBER_OF(ActiveTable.irp) && !ActiveTable.irp[i] && !PendingTable.irp[i]; i++)
        ;
    HOST_CHECK_MSG(i == RTL_NUMBER_OF(ActiveTable.irp), "%s: the request is still in a table", Name);
}

static VOID CheckData(const char *Name, ULONG Offset)
{
    ULONG i;

    for (i = 0; i < EndLength && Buffer[Offset + i] == StreamByte(i); i++)
        ;
    HOST_CHECK_MSG(i == EndLength, "%s: byte %u of %u is wrong", Name, i, EndLength);
    for (i = Offset + EndLength; i < sizeof(Buffer) && !Buffer[i]; i++)
        ;
    HOST_CHECK_MSG(i == sizeof(Buffer), "%s: byte %u behind the data was written", Name, i);
}

/* Every length, alignment and size of a part: the parts cover the buffer, one after the other */
static VOID TestWhole(BOOLEAN Usb3, ULONG Maximum)
{
    static const ULONG Lengths[] = {1, 4095, 4096, 4097, 8192, 12288, 16383, 16384, 20481};
    static const ULONG Offsets[] = {0, 1, 512, 4095};
    static const ULONG Runs[] = {1, 3};
    ULONG i, j, l, n, Unit;
    char Name[96];

    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
    for (j = 0; j < RTL_NUMBER_OF(Offsets); j++)
    for (l = 0; l < RTL_NUMBER_OF(Runs); l++)
    {
        sprintf(Name, "%u bytes at %u, at most %u, runs of %u pages", Lengths[i], Offsets[j], Maximum, Runs[l]);
        Start(USB_ENDPOINT_TYPE_BULK, Usb3, Maximum);
        RunPages = Runs[l];
        Send(Offsets[j], Lengths[i]);
        Pump();
        for (n = 0; n < SentCount; n++)
        {
            HOST_CHECK(!Ended);
            HOST_CHECK_MSG(Moved + LengthOf(n) == Lengths[i] || !(LengthOf(n) % 64), "%s: part %u ends inside of a packet", Name, n);
            EndPart(n, USBD_STATUS_SUCCESS, LengthOf(n));
            Pump();
        }
        Unit = Lengths[i] <= Maximum ? Lengths[i] : Maximum / 64 * 64;
        HOST_CHECK_MSG(SentCount == (Lengths[i] + Unit - 1) / Unit, "%s: %u parts", Name, SentCount);
        CheckEnded(Name, USBD_STATUS_SUCCESS, Lengths[i]);
        CheckData(Name, Offsets[j]);
        /* The fixture keeps every block, so each address is only used once */
        BlockCount = 0;
    }
}

static const ULONG ShortLengths[] = {0, 1, 512, PART - 1};
static const USBD_STATUS Errors[] = {USBD_STATUS_SUCCESS, USBD_STATUS_DEV_NOT_RESPONDING, USBD_STATUS_STALL_PID, USBD_STATUS_DATA_UNDERRUN};

/* The driver sends the parts itself. Part Which of four ends short: none is sent behind it, and the request is over */
static VOID TestShort(ULONG Which, BOOLEAN IsError)
{
    ULONG i, j, n, Usb3, Length;
    char Name[96];

    for (Usb3 = 0; Usb3 < 2; Usb3++)
    for (i = IsError; i < (IsError ? RTL_NUMBER_OF(Errors) : 1); i++)
    for (j = 0; j < RTL_NUMBER_OF(ShortLengths); j++)
    {
        sprintf(Name, "part %u ends with 0x%x and %u bytes%s", Which, (unsigned)Errors[i], ShortLengths[j], Usb3 ? ", USB 3" : "");
        Start(USB_ENDPOINT_TYPE_BULK, (BOOLEAN)Usb3, PART);
        Send(0, 4 * PART);
        Pump();
        for (n = 0; n < Which; n++)
        {
            EndPart(n, USBD_STATUS_SUCCESS, PART);
            Pump();
        }
        Length = Which * PART + ShortLengths[j];
        EndPart(Which, Errors[i], ShortLengths[j]);
        IsStopped = TRUE;
        Pump();
        /* A controller that has got more parts still gives them back */
        for (n = Which + 1; n < SentCount; n++)
        {
            HOST_CHECK_MSG(!Ended, "%s: the request ended before part %u came back", Name, n);
            EndPart(n, USBD_STATUS_SUCCESS, 0);
            Pump();
        }
        CheckEnded(Name, Errors[i], Length);
        CheckData(Name, 0);
    }
}

/* Every state that the other parts can be in when one ends short: not sent, with the controller, or done */
static VOID TestStates(ULONG Which, BOOLEAN IsError)
{
    enum { Unsent, IsSent, IsDone };
    PUSBPORT_TRANSFER Parts[4];
    USBD_STATUS Status, Expected;
    ULONG Mask, Rest, n, State[4], Left, Length, End;
    PLIST_ENTRY Entry;
    char Name[96];
    KIRQL OldIrql;

    /* The parts that are with the controller come back full, with an error, or short, in both orders */
    for (Mask = 0; Mask < 81; Mask++)
    for (End = 0; End < 6; End++)
    {
        for (n = 0, Rest = Mask; n < 4; n++, Rest /= 3)
            State[n] = Rest % 3;
        if (State[Which] != Unsent)
            continue;
        State[Which] = IsSent;
        sprintf(Name, "part %u ends short, the parts are %u%u%u%u, end %u", Which, State[0], State[1], State[2], State[3], End);
        Start(USB_ENDPOINT_TYPE_BULK, FALSE, PART);
        /* Nothing is sent by the driver */
        IsFull = TRUE;
        Send(0, 4 * PART);
        KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &OldIrql);
        for (n = 0, Entry = Endpoint->TransferList.Flink; Entry != &Endpoint->TransferList && n < 4; Entry = Entry->Flink, n++)
            Parts[n] = CONTAINING_RECORD(Entry, USBPORT_TRANSFER, TransferLink);
        HOST_CHECK(n == 4 && Entry == &Endpoint->TransferList && !SentCount);
        for (n = 0; n < 4; n++)
        {
            Sent[n].Parameters = &Parts[n]->TransferParameters;
            Sent[n].List = &Parts[n]->SgList;
            Sent[n].IsOpen = State[n] != Unsent;
            if (State[n] != Unsent)
                InterlockedOr((PLONG)&Parts[n]->Flags, TRANSFER_FLAG_SUBMITED);
        }
        SentCount = 4;
        KeReleaseSpinLock(&Endpoint->EndpointSpinLock, OldIrql);
        Length = 0;
        Expected = IsError ? USBD_STATUS_DEV_NOT_RESPONDING : USBD_STATUS_SUCCESS;
        for (n = 0; n < 4; n++)
        {
            if (State[n] == IsDone)
            {
                EndPart(n, USBD_STATUS_SUCCESS, PART);
                Length += PART;
            }
        }
        if (End & 1)
            USBPORT_FlushDoneTransfers(&Fdo);
        EndPart(Which, Expected, 100);
        Length += 100;
        IsStopped = TRUE;
        Pump();
        Left = OpenParts();
        for (n = 0; Left; n++, Left--)
        {
            ULONG Number;

            HOST_CHECK_MSG(!Ended, "%s: the request ended before a part came back", Name);
            for (Number = End & 1 ? 3 : 0; !Sent[Number].IsOpen; Number += End & 1 ? -1 : 1)
                ;
            Status = End / 2 == 1 ? USBD_STATUS_STALL_PID : USBD_STATUS_SUCCESS;
            if (Expected == USBD_STATUS_SUCCESS)
                Expected = Status;
            EndPart(Number, Status, End / 2 ? 7 : PART);
            Length += End / 2 ? 7 : PART;
            Pump();
        }
        CheckEnded(Name, Expected, Length);
        BlockCount = 0;
    }
}

/* The controller has no room for a part, or refuses it */
static VOID TestRefused(VOID)
{
    static const struct { MPSTATUS Answer; USBD_STATUS Status; } Answers[] =
    {
        {MP_STATUS_BUSY, USBD_STATUS_SUCCESS},
        {MP_STATUS_NO_RESOURCES, USBD_STATUS_INSUFFICIENT_RESOURCES},
        {MP_STATUS_FAILURE, USBD_STATUS_REQUEST_FAILED},
        {MP_STATUS_NOT_SUPPORTED, USBD_STATUS_NOT_SUPPORTED},
    };
    ULONG i, n, Which, Usb3, Count;
    char Name[96];

    for (Usb3 = 0; Usb3 < 2; Usb3++)
    for (i = 0; i < RTL_NUMBER_OF(Answers); i++)
    for (Which = 0; Which < 4; Which++)
    {
        sprintf(Name, "part %u is answered with %u%s", Which, (unsigned)Answers[i].Answer, Usb3 ? ", USB 3" : "");
        Start(USB_ENDPOINT_TYPE_BULK, (BOOLEAN)Usb3, PART);
        FailAttempt = Which + 1;
        FailStatus = Answers[i].Answer;
        Send(0, 4 * PART);
        Pump();
        for (n = 0; n < SentCount; n++)
        {
            EndPart(n, USBD_STATUS_SUCCESS, PART);
            Pump();
        }
        /* A controller that is only busy gets the part again */
        Count = Answers[i].Status == USBD_STATUS_SUCCESS ? 4 : Which;
        HOST_CHECK_MSG(SentCount == Count, "%s: %u parts were sent", Name, SentCount);
        CheckEnded(Name, Answers[i].Status, Count * PART);
        CheckData(Name, 0);
    }
}

typedef enum { CancelRequest, AbortPipe, LoseController, RemoveDevice, SuspendController } STOP;

static VOID NextVisit(VOID)
{
    NextFrame();
    USBPORT_WorkerThreadHandler(&Fdo);
    USBPORT_FlushDoneTransfers(&Fdo);
}

static VOID Stop(STOP How)
{
    KIRQL OldIrql;
    ULONG i;

    if (How == CancelRequest)
    {
        if (!Ended)
            IoCancelIrp(&Request->Irp);
    }
    else if (How == SuspendController)
    {
        WaitHook = NextVisit;
        USBPORT_FlushController(&Fdo);
        WaitHook = NULL;
        HOST_CHECK_MSG(!OpenParts(), "the controller is stopped with %u parts", OpenParts());
    }
    else
    {
        if (How == LoseController)
        {
            /* USBPORT_NukeAllEndpoints comes after the miniport has stopped the hardware */
            for (i = 0; i < SentCount; i++)
                Sent[i].IsOpen = FALSE;
        }
        if (How != AbortPipe)
        {
            KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &OldIrql);
            InterlockedOr((PLONG)&Endpoint->Flags, How == LoseController ? ENDPOINT_FLAG_NUKE : ENDPOINT_FLAG_ABORTING);
            KeReleaseSpinLock(&Endpoint->EndpointSpinLock, OldIrql);
        }
        USBPORT_AbortEndpoint(&Fdo, Endpoint, NULL);
    }
}

/* The request is stopped while part Which is with the controller, which may still end that part before it is asked to abort it */
static VOID TestStopped(STOP How)
{
    ULONG Which, Case, Length, n;
    USBD_STATUS Expected;
    char Name[96];

    for (Which = 0; Which < 4; Which++)
    for (Case = 0; Case < 5; Case++)
    {
        /* A controller that was stopped reports nothing any more, one that is to be suspended is empty when the call returns */
        if (Case == 3 && (How == LoseController || How == SuspendController))
            continue;
        sprintf(Name, "stop %u with part %u at the controller, case %u", How, Which, Case);
        Start(USB_ENDPOINT_TYPE_BULK, FALSE, PART);
        AbortedLength = Case == 1 ? 300 : 0;
        Send(0, 4 * PART);
        Pump();
        for (n = 0; n < Which; n++)
        {
            EndPart(n, USBD_STATUS_SUCCESS, PART);
            Pump();
        }
        Expected = How == LoseController || How == RemoveDevice ? USBD_STATUS_DEVICE_GONE : USBD_STATUS_CANCELED;
        Length = Which * PART;
        if (Case == 2)
            EndPart(Which, USBD_STATUS_SUCCESS, PART);
        if (Case == 4)
            EndPart(Which, USBD_STATUS_SUCCESS, 200);
        Stop(How);
        if (Case == 3)
            EndPart(Which, USBD_STATUS_SUCCESS, PART);
        if (Case == 2 || Case == 3)
        {
            Length += PART;
            if (Which == 3)
                Expected = USBD_STATUS_SUCCESS;
        }
        /* The request was over before it was stopped */
        if (Case == 4)
        {
            Length += 200;
            Expected = USBD_STATUS_SUCCESS;
        }
        if (Case == 1 && How != LoseController)
            Length += 300;
        /* The worker comes before the parts that ended are flushed */
        for (n = 0; n < 3; n++)
        {
            USBPORT_WorkerThreadHandler(&Fdo);
            Work(Endpoint);
            NextFrame();
        }
        Pump();
        CheckEnded(Name, Expected, Length);
    }
}

/*
 * Another processor has marked part 1, which ended short, as completed, and is not through with the parts behind it yet when
 * the worker comes. The worker must neither send nor take back a part that ends with part 1.
 */
static PUSBPORT_TRANSFER HalfEnded;

static VOID EndAtParent(PKSPIN_LOCK Lock)
{
    if (Lock != &Parent->TransferSpinLock)
        return;
    AcquireHook = NULL;
    InterlockedAnd((PLONG)&HalfEnded->Flags, ~TRANSFER_FLAG_COMPLETED);
    EndPart(1, USBD_STATUS_SUCCESS, 100);
    IsStopped = TRUE;
    HalfEnded = NULL;
}

static VOID TestHalfEnded(VOID)
{
    ULONG IsCanceled, i;

    for (IsCanceled = 0; IsCanceled < 2; IsCanceled++)
    {
        Start(USB_ENDPOINT_TYPE_BULK, TRUE, PART);
        Send(0, 4 * PART);
        Pump();
        EndPart(0, USBD_STATUS_SUCCESS, PART);
        Pump();
        HOST_CHECK(SentCount == 2);
        if (IsCanceled)
            Stop(CancelRequest);
        HalfEnded = CONTAINING_RECORD(Sent[1].Parameters, USBPORT_TRANSFER, TransferParameters);
        InterlockedOr((PLONG)&HalfEnded->Flags, TRANSFER_FLAG_COMPLETED);
        AcquireHook = EndAtParent;
        for (i = 0; i < 4; i++)
        {
            Work(Endpoint);
            NextFrame();
        }
        AcquireHook = NULL;
        HOST_CHECK(!HalfEnded);
        Pump();
        CheckEnded(IsCanceled ? "a cancel that meets half an end" : "a visit that meets half an end", USBD_STATUS_SUCCESS, PART + 100);
        CheckData("half an end", 0);
    }
}

/* The parts of an interrupt request, whose memory the endpoint keeps only when it was sent as a whole */
static VOID TestInterrupt(VOID)
{
    ULONG n;

    Start(USB_ENDPOINT_TYPE_INTERRUPT, FALSE, PART);
    Send(0, 2 * PART);
    Pump();
    for (n = 0; n < SentCount; n++)
    {
        EndPart(n, USBD_STATUS_SUCCESS, PART);
        Pump();
    }
    HOST_CHECK(SentCount == 2 && !Endpoint->ReusableTransfer);
    CheckEnded("an interrupt request", USBD_STATUS_SUCCESS, 2 * PART);
    CheckData("an interrupt request", 0);
}

/* Another processor does Action at the lock that is taken or released as number Point */
static VOID (*Action)(VOID);
static ULONG Point, Points, PointCount;

static VOID ActWork(VOID)
{
    Work(Endpoint);
}

static VOID ActFlush(VOID)
{
    USBPORT_FlushDoneTransfers(&Fdo);
}

static VOID ActCancel(VOID)
{
    Stop(CancelRequest);
}

static VOID ActAbort(VOID)
{
    Stop(AbortPipe);
    Work(Endpoint);
}

static ULONG ActLength;

static VOID ActEnd(VOID)
{
    EndPart(1, USBD_STATUS_SUCCESS, ActLength);
    IsStopped = ActLength != PART;
}

/* A USB 3 controller can end a part that it still has while another processor holds the lock of the endpoint or of the miniport */
static BOOLEAN CanEnd(VOID)
{
    return Sent[1].IsOpen && !IsHeld(&Parent->TransferSpinLock) && !IsHeld(&Extension->DoneTransferSpinLock);
}

static VOID AtLock(PKSPIN_LOCK Lock)
{
    VOID (*Do)(VOID) = Action;

    if (!Do || (Do == ActEnd ? !CanEnd() : HeldCount) || Points++ != Point)
        return;
    Action = NULL;
    Do();
}

/* Part 1 ends while another processor visits the endpoint, flushes, or stops the request, and the other way round */
static VOID TestMeeting(VOID)
{
    static VOID (*const Actions[])(VOID) = {ActWork, ActFlush, ActCancel, ActAbort};
    ULONG i, j, n, Reverse;
    char Name[96];

    for (Reverse = 0; Reverse < 2; Reverse++)
    for (i = 0; i < RTL_NUMBER_OF(Actions); i++)
    for (j = 0; j < 2; j++)
    for (Point = 0; ; Point++)
    {
        ActLength = j ? PART : 100;
        sprintf(Name, "%s %u, %u bytes, lock %u", Reverse ? "an end during action" : "an end that meets action", i, ActLength, Point);
        Start(USB_ENDPOINT_TYPE_BULK, TRUE, PART);
        Send(0, 4 * PART);
        Pump();
        EndPart(0, USBD_STATUS_SUCCESS, PART);
        Pump();
        HOST_CHECK(SentCount == 2);
        Points = 0;
        Action = Reverse ? ActEnd : Actions[i];
        AcquireHook = ReleaseHook = AtLock;
        if (Reverse)
            Actions[i]();
        else
            ActEnd();
        AcquireHook = ReleaseHook = NULL;
        PointCount++;
        if (Action)
        {
            /* All points are through, or the part was aborted and cannot end any more */
            Action = NULL;
            break;
        }
        Pump();
        for (n = 2; n < SentCount; n++)
        {
            if (Sent[n].IsOpen)
                EndPart(n, USBD_STATUS_SUCCESS, PART);
            Pump();
        }
        Pump();
        HOST_CHECK_MSG(EndStatus == USBD_STATUS_SUCCESS || (i >= 2 && EndStatus == USBD_STATUS_CANCELED), "%s: status 0x%x", Name, (unsigned)EndStatus);
        CheckEnded(Name, EndStatus, Moved);
        if (EndStatus == USBD_STATUS_SUCCESS)
            HOST_CHECK_MSG(Moved == (j ? 4 * PART : PART + 100), "%s: success with %u bytes", Name, Moved);
        CheckData(Name, 0);
        BlockCount = 0;
    }
}

/* No memory for one of the parts: the request ends, and nothing of it is sent */
static VOID TestNoMemory(VOID)
{
    ULONG i;

    for (i = 1; i <= 4; i++)
    {
        Start(USB_ENDPOINT_TYPE_BULK, FALSE, PART);
        HostPoolFailAfter = i;
        Send(0, 4 * PART);
        HostPoolFailAfter = -1;
        HOST_CHECK(IsListEmpty(&Parent->SplitTransfersList) && !(Parent->Flags & TRANSFER_FLAG_PARENT));
        Pump();
        HOST_CHECK(!SentCount);
        CheckEnded("no memory for a part", USBD_STATUS_INSUFFICIENT_RESOURCES, 0);
    }
}

/* A miniport that reports a part twice, the second time as a short one: the parts behind it are still sent */
static VOID TestTwice(VOID)
{
    ULONG n;

    Start(USB_ENDPOINT_TYPE_BULK, FALSE, PART);
    Send(0, 4 * PART);
    Pump();
    EndPart(0, USBD_STATUS_SUCCESS, PART);
    Sent[0].IsOpen = TRUE;
    EndPart(0, USBD_STATUS_STALL_PID, 0);
    Pump();
    for (n = 1; n < SentCount; n++)
    {
        EndPart(n, USBD_STATUS_SUCCESS, PART);
        Pump();
    }
    HOST_CHECK_MSG(SentCount == 4 && Ended == 1 && EndStatus == USBD_STATUS_SUCCESS && PoolBlocks == BaseBlocks,
                   "%u parts were sent, the request ended %u times with 0x%x", SentCount, Ended, (unsigned)EndStatus);
}

/* Only bulk and interrupt requests have parts */
static VOID TestControl(VOID)
{
    Start(USB_ENDPOINT_TYPE_CONTROL, FALSE, PART);
    Send(0, PART + 1);
    Pump();
    HOST_CHECK(!SentCount);
    CheckEnded("a control request that is too long", USBD_STATUS_INSUFFICIENT_RESOURCES, 0);
}

static VOID RunCase(const char *Name, VOID (*Case)(ULONG, BOOLEAN), ULONG First, BOOLEAN Second)
{
    int Result, Fds[2];
    ULONG Counts[2] = {0, 0};

    fflush(NULL);
    HOST_CHECK(!pipe(Fds));
    if (!fork())
    {
        HostChecks = HostCheckFailures = 0;
        alarm(10);
        Case(First, Second);
        CheckLockOrder();
        Counts[0] = HostChecks;
        Counts[1] = HostCheckFailures;
        write(Fds[1], Counts, sizeof(Counts));
        fflush(NULL);
        _exit(0);
    }
    close(Fds[1]);
    read(Fds[0], Counts, sizeof(Counts));
    close(Fds[0]);
    wait(&Result);
    HostChecks += Counts[0];
    HostCheckFailures += Counts[1];
    printf("%s %u %u: %u checks, %u failures\n", Name, First, Second, Counts[0], Counts[1]);
    HOST_CHECK_MSG(WIFEXITED(Result) && !WEXITSTATUS(Result), "%s %u %u %s", Name, First, Second,
                   WIFSIGNALED(Result) && WTERMSIG(Result) == SIGALRM ? "never returns" : "ended early");
}

static VOID CaseWhole(ULONG a, BOOLEAN b) { TestWhole(b, a); }
static VOID CaseRefused(ULONG a, BOOLEAN b) { TestRefused(); }
static VOID CaseStopped(ULONG a, BOOLEAN b) { TestStopped(a); }
static VOID CaseMeeting(ULONG a, BOOLEAN b)
{
    TestMeeting();
    printf("%u meetings\n", PointCount);
}
static VOID CaseNoMemory(ULONG a, BOOLEAN b) { TestNoMemory(); }
static VOID CaseHalfEnded(ULONG a, BOOLEAN b) { TestHalfEnded(); }
static VOID CaseInterrupt(ULONG a, BOOLEAN b) { TestInterrupt(); }
static VOID CaseTwice(ULONG a, BOOLEAN b) { TestTwice(); }
static VOID CaseControl(ULONG a, BOOLEAN b) { TestControl(); }

int main(void)
{
    static const ULONG Maxima[] = {4096, 5000, 8192, 12000, 0x40000};
    ULONG i;

    for (i = 0; i < 2 * RTL_NUMBER_OF(Maxima); i++)
        RunCase("whole", CaseWhole, Maxima[i / 2], i & 1);
    for (i = 0; i < 8; i++)
        RunCase("short", TestShort, i / 2, i & 1);
    for (i = 0; i < 8; i++)
        RunCase("states", TestStates, i / 2, i & 1);
    RunCase("refused", CaseRefused, 0, 0);
    for (i = CancelRequest; i <= SuspendController; i++)
        RunCase("stopped", CaseStopped, i, 0);
    RunCase("meeting", CaseMeeting, 0, 0);
    RunCase("no memory", CaseNoMemory, 0, 0);
    RunCase("half ended", CaseHalfEnded, 0, 0);
    RunCase("interrupt", CaseInterrupt, 0, 0);
    RunCase("twice", CaseTwice, 0, 0);
    RunCase("control", CaseControl, 0, 0);
    return HOST_CHECK_DONE();
}
