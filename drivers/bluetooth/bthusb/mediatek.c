/*
 * PROJECT:     LiberNT Bluetooth USB transport
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     MediaTek controller identification and firmware download
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "bthusb.h"
#include "mediatek.h"

#define NDEBUG
#include <debug.h>

#define MTK_REGISTER_CHIP_ID        0x70010200
#define MTK_REGISTER_CHIP_FLAVOR    0x70010020
#define MTK_REGISTER_FW_VERSION     0x80021004
#define MTK_REGISTER_EP_RESET       0x74011890
#define MTK_EP_RESET_IN_OUT         0x00010001

#define MTK_REQUEST_READ_REGISTER   0x63
#define MTK_REQUEST_WRITE_UHW       0x02
#define MTK_REQUEST_READ_ANSWER     0x01
#define MTK_REQUEST_TYPE_READ       0xC0
#define MTK_REQUEST_TYPE_WRITE_UHW  0x5E
#define MTK_ANSWER_VALUE            48
#define MTK_ANSWER_SIZE             64

#define MTK_OPCODE_WMT              0xFC6F
#define MTK_EVENT_WMT               0xE4
#define MTK_WMT_HEADER_SIZE         5
#define MTK_WMT_MAX_DATA            250

#define MTK_WMT_PATCH_DOWNLOAD      0x01
#define MTK_WMT_FUNCTION_CONTROL    0x06

#define MTK_DOWNLOAD_ANNOUNCE       0
#define MTK_DOWNLOAD_FIRST          1
#define MTK_DOWNLOAD_MIDDLE         2
#define MTK_DOWNLOAD_LAST           3

#define MTK_SECTION_NEEDED          0
#define MTK_SECTION_BUSY            1
#define MTK_SECTION_PRESENT         2

#define MTK_FILE_HEADER_SIZE        32
#define MTK_FILE_DESCRIPTOR_SIZE    64
#define MTK_FILE_MAPS               (MTK_FILE_HEADER_SIZE + MTK_FILE_DESCRIPTOR_SIZE)
#define MTK_FILE_SECTION_COUNT      (MTK_FILE_HEADER_SIZE + 12)
#define MTK_FILE_MAX_SIZE           (16 * 1024 * 1024)
#define MTK_MAP_SIZE                64
#define MTK_MAP_OFFSET              4
#define MTK_MAP_ANNOUNCE            12
#define MTK_MAP_DOWNLOAD_SIZE       16
#define MTK_ANNOUNCE_SIZE           (MTK_MAP_SIZE - MTK_MAP_ANNOUNCE)

#define MTK_ANSWER_TIMEOUT_MS       10000
#define MTK_ANSWER_POLL_US          500
#define MTK_ANSWER_FAST_POLLS       20
#define MTK_SECTION_RETRIES         20
#define MTK_SETTLE_MS               100

C_ASSERT(MTK_WMT_HEADER_SIZE + MTK_WMT_MAX_DATA == MAXUCHAR);
C_ASSERT(1 + MTK_ANNOUNCE_SIZE <= MTK_WMT_MAX_DATA);

typedef struct _BTHUSB_USB_ID
{
    USHORT VendorId;
    USHORT ProductId;
} BTHUSB_USB_ID;

/* Modules that carry the id of the company that built them */
static const BTHUSB_USB_ID BthUsbMediaTekModules[] =
{
    {0x043e, 0x3109}, {0x043e, 0x310c},
    {0x0489, 0xe0c8}, {0x0489, 0xe0cd}, {0x0489, 0xe0d8}, {0x0489, 0xe0d9}, {0x0489, 0xe0e0}, {0x0489, 0xe0e2},
    {0x0489, 0xe0e4}, {0x0489, 0xe0f1}, {0x0489, 0xe0f2}, {0x0489, 0xe0f5}, {0x0489, 0xe0f6}, {0x0489, 0xe102},
    {0x0489, 0xe113}, {0x0489, 0xe118}, {0x0489, 0xe11e},
    {0x04ca, 0x3801}, {0x04ca, 0x3802}, {0x04ca, 0x3804}, {0x04ca, 0x38e4},
    {0x13d3, 0x3560}, {0x13d3, 0x3563}, {0x13d3, 0x3564}, {0x13d3, 0x3567}, {0x13d3, 0x3568}, {0x13d3, 0x3578},
    {0x13d3, 0x3583}, {0x13d3, 0x3585}, {0x13d3, 0x3602}, {0x13d3, 0x3603}, {0x13d3, 0x3604}, {0x13d3, 0x3605},
    {0x13d3, 0x3606}, {0x13d3, 0x3607}, {0x13d3, 0x3608}, {0x13d3, 0x3614}, {0x13d3, 0x3615},
    {0x35f5, 0x7922},
};

static
ULONG
BthUsbMediaTekGet32(
    _In_reads_bytes_(4) const UCHAR *Data)
{
    return (ULONG)Data[0] | ((ULONG)Data[1] << 8) | ((ULONG)Data[2] << 16) | ((ULONG)Data[3] << 24);
}

static
VOID
BthUsbMediaTekSleep(
    _In_ ULONG Milliseconds)
{
    LARGE_INTEGER Interval;

    Interval.QuadPart = -(LONGLONG)Milliseconds * 10000;
    KeDelayExecutionThread(KernelMode, FALSE, &Interval);
}

BOOLEAN
BthUsbIsMediaTek(
    _In_ USHORT VendorId,
    _In_ USHORT ProductId)
{
    ULONG Index;

    if (VendorId == 0x0e8d)
        return TRUE;
    for (Index = 0; Index < RTL_NUMBER_OF(BthUsbMediaTekModules); Index++)
    {
        if (BthUsbMediaTekModules[Index].VendorId == VendorId && BthUsbMediaTekModules[Index].ProductId == ProductId)
            return TRUE;
    }
    return FALSE;
}

static
NTSTATUS
BthUsbMediaTekReadRegister(
    _In_ PBTHUSB_DEVICE Dev,
    _In_ ULONG Register,
    _Out_ PULONG Value)
{
    UCHAR Data[4];
    ULONG Length = sizeof(Data);
    NTSTATUS Status;

    *Value = 0;
    Status = BthUsbControlTransfer(Dev, MTK_REQUEST_TYPE_READ, MTK_REQUEST_READ_REGISTER,
                                   (USHORT)(Register >> 16), (USHORT)Register, Data, &Length);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Length != sizeof(Data))
        return STATUS_DEVICE_PROTOCOL_ERROR;
    *Value = BthUsbMediaTekGet32(Data);
    return STATUS_SUCCESS;
}

static
NTSTATUS
BthUsbMediaTekWriteUhw(
    _In_ PBTHUSB_DEVICE Dev,
    _In_ ULONG Register,
    _In_ ULONG Value)
{
    UCHAR Data[4] = {(UCHAR)Value, (UCHAR)(Value >> 8), (UCHAR)(Value >> 16), (UCHAR)(Value >> 24)};
    ULONG Length = sizeof(Data);

    return BthUsbControlTransfer(Dev, MTK_REQUEST_TYPE_WRITE_UHW, MTK_REQUEST_WRITE_UHW,
                                 (USHORT)(Register >> 16), (USHORT)Register, Data, &Length);
}

/* The answer comes over the control pipe, which returns no data until the controller has one */
static
NTSTATUS
BthUsbMediaTekReadAnswer(
    _In_ PBTHUSB_DEVICE Dev,
    _In_ UCHAR Operation,
    _Out_ PUCHAR Flag)
{
    ULONGLONG Deadline = KeQueryInterruptTime() + MTK_ANSWER_TIMEOUT_MS * 10000ULL;
    UCHAR Answer[MTK_ANSWER_SIZE];
    ULONG Length, Polls;
    NTSTATUS Status;

    *Flag = 0;
    for (Polls = 0;; Polls++)
    {
        if (Dev->Stopping)
            return STATUS_CANCELLED;
        Length = sizeof(Answer);
        Status = BthUsbControlTransfer(Dev, MTK_REQUEST_TYPE_READ, MTK_REQUEST_READ_ANSWER,
                                       MTK_ANSWER_VALUE, 0, Answer, &Length);
        if (!NT_SUCCESS(Status))
            return Status;
        if (Length)
            break;
        if (KeQueryInterruptTime() >= Deadline)
            return STATUS_IO_TIMEOUT;
        /* There are about 1800 commands, and a sleep can take a whole clock tick */
        if (Polls < MTK_ANSWER_FAST_POLLS)
            KeStallExecutionProcessor(MTK_ANSWER_POLL_US);
        else
            BthUsbMediaTekSleep(1);
    }
    if (Length < 2 + MTK_WMT_HEADER_SIZE || Answer[0] != MTK_EVENT_WMT || Answer[3] != Operation)
    {
        DPRINT1("BTHUSB: MediaTek operation %u got an answer of %lu bytes for event 0x%02x\n",
                Operation, Length, Answer[0]);
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }
    *Flag = Answer[6];
    return STATUS_SUCCESS;
}

static
NTSTATUS
BthUsbMediaTekCommand(
    _In_ PBTHUSB_DEVICE Dev,
    _In_ UCHAR Operation,
    _In_ UCHAR Flag,
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length,
    _Out_ PUCHAR AnswerFlag)
{
    UCHAR Command[3 + MTK_WMT_HEADER_SIZE + MTK_WMT_MAX_DATA];
    NTSTATUS Status;

    ASSERT(Length != 0);
    ASSERT(Length <= MTK_WMT_MAX_DATA);
    *AnswerFlag = 0;
    if (Dev->Stopping)
        return STATUS_CANCELLED;
    Command[0] = (UCHAR)MTK_OPCODE_WMT;
    Command[1] = (UCHAR)(MTK_OPCODE_WMT >> 8);
    Command[2] = (UCHAR)(MTK_WMT_HEADER_SIZE + Length);
    Command[3] = 1;
    Command[4] = Operation;
    Command[5] = (UCHAR)(Length + 1);
    Command[6] = (UCHAR)((Length + 1) >> 8);
    Command[7] = Flag;
    RtlCopyMemory(Command + 8, Data, Length);
    Status = BthUsbWrite(Dev, HciPacketCommand, Command, 8 + Length, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    return BthUsbMediaTekReadAnswer(Dev, Operation, AnswerFlag);
}

static
NTSTATUS
BthUsbMediaTekValidateFirmware(
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length,
    _Out_ PULONG Sections)
{
    ULONG Count, Index;

    *Sections = 0;
    if (Length < MTK_FILE_MAPS)
        return STATUS_INVALID_IMAGE_FORMAT;
    Count = BthUsbMediaTekGet32(Data + MTK_FILE_SECTION_COUNT);
    if (!Count || Count > (Length - MTK_FILE_MAPS) / MTK_MAP_SIZE)
        return STATUS_INVALID_IMAGE_FORMAT;
    for (Index = 0; Index < Count; Index++)
    {
        const UCHAR *Map = Data + MTK_FILE_MAPS + Index * MTK_MAP_SIZE;
        ULONG Offset = BthUsbMediaTekGet32(Map + MTK_MAP_OFFSET);
        ULONG Size = BthUsbMediaTekGet32(Map + MTK_MAP_DOWNLOAD_SIZE);

        if (Size && (Offset > Length || Size > Length - Offset))
            return STATUS_INVALID_IMAGE_FORMAT;
    }
    *Sections = Count;
    return STATUS_SUCCESS;
}

static
NTSTATUS
BthUsbMediaTekReadFile(
    _In_ ULONG ChipId,
    _In_ ULONG FirmwareVersion,
    _In_ BOOLEAN Flavor,
    _Outptr_result_bytebuffer_(*Length) PUCHAR *Buffer,
    _Out_ PULONG Length)
{
    FILE_STANDARD_INFORMATION Info;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Path;
    WCHAR Name[96];
    NTSTATUS Status;
    HANDLE File;

    *Buffer = NULL;
    *Length = 0;
    Status = RtlStringCbPrintfW(Name, sizeof(Name),
                                L"\\SystemRoot\\System32\\drivers\\mediatek\\BT_RAM_CODE_MT%04x_1%ws_%x_hdr.bin",
                                ChipId, Flavor ? L"a" : L"", (FirmwareVersion & 0xff) + 1);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlInitUnicodeString(&Path, Name);
    InitializeObjectAttributes(&Attributes, &Path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateFile(&File, GENERIC_READ | SYNCHRONIZE, &Attributes, &IoStatus, NULL,
                          FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ, FILE_OPEN,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE, NULL, 0);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("BTHUSB: MediaTek firmware %wZ could not be opened: 0x%08lx\n", &Path, Status);
        return Status;
    }
    Status = ZwQueryInformationFile(File, &IoStatus, &Info, sizeof(Info), FileStandardInformation);
    if (NT_SUCCESS(Status) && (Info.EndOfFile.QuadPart <= 0 || Info.EndOfFile.QuadPart > MTK_FILE_MAX_SIZE))
        Status = STATUS_INVALID_IMAGE_FORMAT;
    if (NT_SUCCESS(Status))
    {
        *Length = (ULONG)Info.EndOfFile.QuadPart;
        *Buffer = ExAllocatePoolWithTag(PagedPool, *Length, BTHUSB_TAG);
        if (!*Buffer)
            Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    if (NT_SUCCESS(Status))
    {
        Status = ZwReadFile(File, NULL, NULL, NULL, &IoStatus, *Buffer, *Length, NULL, NULL);
        if (NT_SUCCESS(Status) && IoStatus.Information != *Length)
            Status = STATUS_END_OF_FILE;
    }
    ZwClose(File);
    if (!NT_SUCCESS(Status) && *Buffer)
    {
        ExFreePoolWithTag(*Buffer, BTHUSB_TAG);
        *Buffer = NULL;
    }
    return Status;
}

static
NTSTATUS
BthUsbMediaTekAnnounceSection(
    _In_ PBTHUSB_DEVICE Dev,
    _In_reads_bytes_(MTK_MAP_SIZE) const UCHAR *Map,
    _Out_ PBOOLEAN Needed)
{
    UCHAR Data[1 + MTK_ANNOUNCE_SIZE], Flag;
    NTSTATUS Status;
    ULONG Retry;

    *Needed = FALSE;
    Data[0] = 0;
    RtlCopyMemory(Data + 1, Map + MTK_MAP_ANNOUNCE, MTK_ANNOUNCE_SIZE);
    for (Retry = 0; Retry < MTK_SECTION_RETRIES; Retry++)
    {
        Status = BthUsbMediaTekCommand(Dev, MTK_WMT_PATCH_DOWNLOAD, MTK_DOWNLOAD_ANNOUNCE, Data, sizeof(Data), &Flag);
        if (!NT_SUCCESS(Status))
            return Status;
        if (Flag != MTK_SECTION_BUSY)
        {
            *Needed = Flag != MTK_SECTION_PRESENT;
            return STATUS_SUCCESS;
        }
        BthUsbMediaTekSleep(MTK_SETTLE_MS);
    }
    return STATUS_IO_TIMEOUT;
}

static
NTSTATUS
BthUsbMediaTekSendSection(
    _In_ PBTHUSB_DEVICE Dev,
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length)
{
    UCHAR Flag = MTK_DOWNLOAD_FIRST, Answer;
    NTSTATUS Status;

    while (Length)
    {
        ULONG Size = min(Length, MTK_WMT_MAX_DATA);

        if (Flag != MTK_DOWNLOAD_FIRST && Size == Length)
            Flag = MTK_DOWNLOAD_LAST;
        Status = BthUsbMediaTekCommand(Dev, MTK_WMT_PATCH_DOWNLOAD, Flag, Data, Size, &Answer);
        if (!NT_SUCCESS(Status))
            return Status;
        if (Answer == MTK_SECTION_BUSY)
            return STATUS_DEVICE_PROTOCOL_ERROR;
        Flag = MTK_DOWNLOAD_MIDDLE;
        Data += Size;
        Length -= Size;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
BthUsbMediaTekDownload(
    _In_ PBTHUSB_DEVICE Dev,
    _In_reads_bytes_(Length) const UCHAR *Firmware,
    _In_ ULONG Length)
{
    ULONG Sections, Index, Sent = 0;
    NTSTATUS Status;

    Status = BthUsbMediaTekValidateFirmware(Firmware, Length, &Sections);
    if (!NT_SUCCESS(Status))
        return Status;
    for (Index = 0; Index < Sections; Index++)
    {
        const UCHAR *Map = Firmware + MTK_FILE_MAPS + Index * MTK_MAP_SIZE;
        ULONG Offset = BthUsbMediaTekGet32(Map + MTK_MAP_OFFSET);
        ULONG Size = BthUsbMediaTekGet32(Map + MTK_MAP_DOWNLOAD_SIZE);
        BOOLEAN Needed;

        if (!Size)
            continue;
        ASSERT(Offset <= Length);
        ASSERT(Size <= Length - Offset);
        Status = BthUsbMediaTekAnnounceSection(Dev, Map, &Needed);
        if (!NT_SUCCESS(Status))
            return Status;
        if (!Needed)
            continue;
        Status = BthUsbMediaTekSendSection(Dev, Firmware + Offset, Size);
        if (!NT_SUCCESS(Status))
            return Status;
        Sent += Size;
    }
    BthUsbMediaTekSleep(MTK_SETTLE_MS);
    DPRINT1("BTHUSB: %04x:%04x MediaTek firmware %.14s, %lu bytes sent\n",
            Dev->VendorId, Dev->ProductId, Firmware, Sent);
    return STATUS_SUCCESS;
}

NTSTATUS
BthUsbMediaTekInitialize(
    _In_ PBTHUSB_DEVICE Dev)
{
    static const UCHAR Enable = 1;
    ULONG ChipId, FirmwareVersion, Flavor, Length;
    PUCHAR Firmware;
    NTSTATUS Status;
    UCHAR Answer;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Status = BthUsbMediaTekReadRegister(Dev, MTK_REGISTER_CHIP_ID, &ChipId);
    if (NT_SUCCESS(Status))
        Status = BthUsbMediaTekReadRegister(Dev, MTK_REGISTER_FW_VERSION, &FirmwareVersion);
    if (NT_SUCCESS(Status))
        Status = BthUsbMediaTekReadRegister(Dev, MTK_REGISTER_CHIP_FLAVOR, &Flavor);
    if (!NT_SUCCESS(Status))
        return Status;
    ChipId &= 0xffff;
    DPRINT1("BTHUSB: %04x:%04x MediaTek MT%04lx, firmware version 0x%08lx\n",
            Dev->VendorId, Dev->ProductId, ChipId, FirmwareVersion);
    switch (ChipId)
    {
        case 0x7902:
        case 0x7922:
        case 0x7925:
        case 0x7961:
            break;

        default:
            /* TODO: MT7663 and MT7668 use another firmware file format, MT6639 and MT7935 another sequence */
            return STATUS_NOT_SUPPORTED;
    }

    Status = BthUsbMediaTekReadFile(ChipId, FirmwareVersion, ChipId == 0x7961 && (Flavor & 0x80), &Firmware, &Length);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = BthUsbMediaTekDownload(Dev, Firmware, Length);
    ExFreePoolWithTag(Firmware, BTHUSB_TAG);
    /* TODO: reset the controller and try once more when the download fails */
    if (!NT_SUCCESS(Status))
        return Status;

    Status = BthUsbMediaTekWriteUhw(Dev, MTK_REGISTER_EP_RESET, MTK_EP_RESET_IN_OUT);
    if (!NT_SUCCESS(Status))
        return Status;
    return BthUsbMediaTekCommand(Dev, MTK_WMT_FUNCTION_CONTROL, 0, &Enable, sizeof(Enable), &Answer);
}
