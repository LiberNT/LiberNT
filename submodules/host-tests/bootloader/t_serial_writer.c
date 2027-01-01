/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin boot serial writer selection against the real serial implementation
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "bootloader/uefi/serial.c"
#include "bootloader/arch/x86/comport.c"
#include <hostcheck.h>

#define RECORD_CAPACITY 512

static BOOLEAN CpInitializeFails;
static ULONG CpInitializeCalls;
static ULONG CpPutByteCalls;
static UCHAR DirectBytes[RECORD_CAPACITY];
static SIZE_T DirectLength;
static ULONG FirmwareWriteCalls;
static UCHAR FirmwareBytes[RECORD_CAPACITY];
static SIZE_T FirmwareLength;

static EFI_GUID SerialIoGuid = EFI_SERIAL_IO_PROTOCOL_GUID;
static EFI_GUID DevicePathGuid = EFI_DEVICE_PATH_PROTOCOL_GUID;
static EFI_GUID GraphicsOutputGuid = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
static EFI_GUID TextOutputGuid = EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL_GUID;
static struct
{
    ACPI_HID_DEVICE_PATH Acpi;
    EFI_DEVICE_PATH_PROTOCOL End;
} SerialPaths[2];
static UINTN PortCount = 1;
static EFI_SERIAL_IO_PROTOCOL SecondProtocol;
static SIZE_T SecondLength;
static UCHAR SecondBytes[RECORD_CAPACITY];
static BOOLEAN SecondOpened;
static ULONG ConfigureCalls[2];
static CHAR16 FirmwareVendor[] = {'M', 'o', 'c', 'k', 0};

NTSTATUS
NTAPI
CpInitialize(
    _Inout_ PCPPORT Port,
    _In_ PUCHAR Address,
    _In_ ULONG BaudRate)
{
    CpInitializeCalls++;
    if ((ULONG_PTR)Address != 0x3F8 || BaudRate != DEFAULT_DEBUG_BAUD_RATE)
        return STATUS_NOT_FOUND;

    if (CpInitializeFails)
        return STATUS_NOT_FOUND;

    Port->Address = Address;
    Port->BaudRate = BaudRate;
    Port->Flags = 0;
    return STATUS_SUCCESS;
}

VOID
NTAPI
CpPutByte(
    _Inout_ PCPPORT Port,
    _In_ UCHAR Byte)
{
    ASSERT(Port->Address != NULL);
    ASSERT(DirectLength < sizeof(DirectBytes));
    DirectBytes[DirectLength++] = Byte;
    CpPutByteCalls++;
}

static EFI_STATUS
EFIAPI
MockSerialSetAttributes(
    EFI_SERIAL_IO_PROTOCOL* This,
    UINT64 BaudRate,
    UINT32 ReceiveFifoDepth,
    UINT32 Timeout,
    EFI_PARITY_TYPE Parity,
    UINT8 DataBits,
    EFI_STOP_BITS_TYPE StopBits)
{
    ConfigureCalls[This == &SecondProtocol]++;
    (VOID)BaudRate;
    (VOID)ReceiveFifoDepth;
    (VOID)Timeout;
    (VOID)Parity;
    (VOID)DataBits;
    (VOID)StopBits;
    return EFI_SUCCESS;
}

static EFI_STATUS
EFIAPI
MockSerialSetControl(
    EFI_SERIAL_IO_PROTOCOL* This,
    UINT32 Control)
{
    ConfigureCalls[This == &SecondProtocol]++;
    (VOID)Control;
    return EFI_SUCCESS;
}

static EFI_STATUS
EFIAPI
MockSerialWrite(
    EFI_SERIAL_IO_PROTOCOL* This,
    UINTN* BufferSize,
    VOID* Buffer)
{
    if (This == &SecondProtocol)
    {
        ASSERT(SecondLength + *BufferSize <= sizeof(SecondBytes));
        memcpy(SecondBytes + SecondLength, Buffer, *BufferSize);
        SecondLength += *BufferSize;
        return EFI_SUCCESS;
    }
    ASSERT(FirmwareLength + *BufferSize <= sizeof(FirmwareBytes));
    memcpy(FirmwareBytes + FirmwareLength, Buffer, *BufferSize);
    FirmwareLength += *BufferSize;
    FirmwareWriteCalls++;
    return EFI_SUCCESS;
}

static SERIAL_IO_MODE SerialMode =
{
    0,
    0,
    115200,
    0,
    8,
    NoParity,
    OneStopBit
};

static EFI_SERIAL_IO_PROTOCOL SerialProtocol =
{
    0,
    NULL,
    MockSerialSetAttributes,
    MockSerialSetControl,
    NULL,
    MockSerialWrite,
    NULL,
    &SerialMode,
    NULL
};

static EFI_STATUS
EFIAPI
MockLocateHandleBuffer(
    EFI_LOCATE_SEARCH_TYPE SearchType,
    EFI_GUID* Protocol,
    VOID* SearchKey,
    UINTN* NoHandles,
    EFI_HANDLE** Buffer)
{
    (VOID)SearchType;
    (VOID)SearchKey;

    if (memcmp(Protocol, &SerialIoGuid, sizeof(*Protocol)) != 0)
        return EFI_NOT_FOUND;

    *Buffer = malloc(PortCount * sizeof(**Buffer));
    if (!*Buffer)
        return EFI_UNSUPPORTED;

    (*Buffer)[0] = &SerialPaths[0];
    if (PortCount == 2)
        (*Buffer)[1] = &SerialPaths[1];
    *NoHandles = PortCount;
    return EFI_SUCCESS;
}

static EFI_STATUS
EFIAPI
MockHandleProtocol(
    EFI_HANDLE Handle,
    EFI_GUID* Protocol,
    VOID** Interface)
{
    if (Handle != &SerialPaths[0] && Handle != &SerialPaths[1])
        return EFI_NOT_FOUND;

    if (memcmp(Protocol, &SerialIoGuid, sizeof(*Protocol)) == 0)
    {
        if (Handle == &SerialPaths[1])
        {
            SecondOpened = TRUE;
            *Interface = &SecondProtocol;
        }
        else
            *Interface = &SerialProtocol;
        return EFI_SUCCESS;
    }

    if (memcmp(Protocol, &DevicePathGuid, sizeof(*Protocol)) == 0)
    {
        *Interface = Handle;
        return EFI_SUCCESS;
    }

    return EFI_NOT_FOUND;
}

static EFI_STATUS
EFIAPI
MockFreePool(
    VOID* Buffer)
{
    free(Buffer);
    return EFI_SUCCESS;
}

static EFI_STATUS
EFIAPI
MockLocateProtocol(
    EFI_GUID* Protocol,
    VOID* Registration,
    VOID** Interface)
{
    (VOID)Registration;
    (VOID)Interface;

    if (memcmp(Protocol, &GraphicsOutputGuid, sizeof(*Protocol)) == 0 ||
        memcmp(Protocol, &TextOutputGuid, sizeof(*Protocol)) == 0)
    {
        return EFI_NOT_FOUND;
    }

    return EFI_NOT_FOUND;
}

static EFI_BOOT_SERVICES BootServices =
{
    .LocateHandleBuffer = MockLocateHandleBuffer,
    .HandleProtocol = MockHandleProtocol,
    .FreePool = MockFreePool,
    .LocateProtocol = MockLocateProtocol
};

static EFI_SYSTEM_TABLE SystemTable = { .FirmwareVendor = FirmwareVendor, .BootServices = &BootServices };

EFI_HANDLE GlobalImageHandle;
EFI_SYSTEM_TABLE* GlobalSystemTable = &SystemTable;
volatile BOOLEAN BootServicesExitedFlag;
BOOLEAN FwDebugScreen;
BOOLEAN FwDebugEnabled = TRUE;

ULONG
UdpLogOpen(VOID)
{
    return 0;
}

VOID
UdpLogWrite(
    _In_ PCSTR Text)
{
    (VOID)Text;
}

VOID
BootLogStart(
    _In_ BOOLEAN NewLog)
{
    (VOID)NewLog;
}

VOID
BootLogWrite(
    _In_ PCSTR Text)
{
    (VOID)Text;
}

static int
CheckBytes(
    const char* Name,
    const UCHAR* Bytes,
    SIZE_T Length,
    const char* Expected,
    SIZE_T ExpectedLength)
{
    SIZE_T i;

    if (Length == ExpectedLength && memcmp(Bytes, Expected, Length) == 0)
        return 0;

    fprintf(stderr, "%s length got %zu want %zu\n", Name, (size_t)Length, (size_t)ExpectedLength);
    fprintf(stderr, "%s got", Name);
    for (i = 0; i < Length; i++)
        fprintf(stderr, " %02x", Bytes[i]);
    fprintf(stderr, "\n%s want", Name);
    for (i = 0; i < ExpectedLength; i++)
        fprintf(stderr, " %02x", (UCHAR)Expected[i]);
    fprintf(stderr, "\n");
    return 1;
}

static int
ContainsBytes(
    const UCHAR* Bytes,
    SIZE_T Length,
    const char* Needle)
{
    SIZE_T NeedleLength = strlen(Needle);
    SIZE_T i;

    if (Length < NeedleLength)
        return 0;

    for (i = 0; i + NeedleLength <= Length; i++)
    {
        if (memcmp(Bytes + i, Needle, NeedleLength) == 0)
            return 1;
    }

    return 0;
}

static void
WriteThroughBootPaths(VOID)
{
    UefiSerialPutChar('Z');
    FwDebugPrint("A\n");
    UefiSerialMirror(L"M\n");
}

int
main(
    int argc,
    char** argv)
{
    static const char Expected[] = "ZA\r\nM\n";
    int Failed = 0;

    if (argc != 2)
        return 2;

    BOOLEAN Mirror = strcmp(argv[1], "mirror") == 0;
    BOOLEAN Silent = strcmp(argv[1], "silent") == 0 || strcmp(argv[1], "dual-silent") == 0;
    if (Silent)
    {
        PortCount = strcmp(argv[1], "dual-silent") == 0 ? 2 : 1;
        CpInitializeFails = TRUE;
    }
    else if (Mirror || strcmp(argv[1], "mixed") == 0 || strcmp(argv[1], "dual-firmware") == 0)
    {
        PortCount = 2;
        CpInitializeFails = strcmp(argv[1], "dual-firmware") == 0;
    }
    else if (strcmp(argv[1], "direct") == 0)
    {
        CpInitializeFails = FALSE;
    }
    else if (strcmp(argv[1], "firmware") == 0)
    {
        CpInitializeFails = TRUE;
    }
    else
    {
        return 2;
    }

    /* Exercise firmware setup as well as writing on the mixed paths. */
    if (PortCount == 2)
        SerialMode.BaudRate = 0;
    SecondProtocol = SerialProtocol;
    for (UINTN i = 0; i < PortCount; ++i)
    {
        SerialPaths[i].Acpi.Header.Type = ACPI_DEVICE_PATH;
        SerialPaths[i].Acpi.Header.SubType = ACPI_DP;
        SerialPaths[i].Acpi.Header.Length[0] = sizeof(ACPI_HID_DEVICE_PATH);
        SerialPaths[i].Acpi.HID = EISA_PNP_ID(0x0501);
        SerialPaths[i].Acpi.UID = i;
        SerialPaths[i].End.Type = END_DEVICE_PATH_TYPE;
        SerialPaths[i].End.SubType = END_ENTIRE_DEVICE_PATH_SUBTYPE;
        SerialPaths[i].End.Length[0] = sizeof(EFI_DEVICE_PATH_PROTOCOL);
    }

    WriteThroughBootPaths();

    if (Silent)
    {
        FwDebugAnnounce("test", FALSE);
        if (CpInitializeCalls != 1 || CpPutByteCalls || DirectLength ||
            FirmwareWriteCalls || FirmwareLength || SecondLength ||
            ConfigureCalls[0] || ConfigureCalls[1])
        {
            fprintf(stderr, "unexpected serial activity after failed COM1 probe\n");
            return 1;
        }
        return 0;
    }

    if (PortCount == 2)
    {
        if (ConfigureCalls[0] != (CpInitializeFails ? 2 : 0) ||
            ConfigureCalls[1] != ((CpInitializeFails || Mirror) ? 2 : 0))
        {
            fprintf(stderr, "unexpected firmware port configuration calls %lu/%lu\n",
                    (unsigned long)ConfigureCalls[0], (unsigned long)ConfigureCalls[1]);
            Failed = 1;
        }
        if (!SecondOpened)
        {
            fprintf(stderr, "COM2 was not enumerated\n");
            Failed = 1;
        }
        Failed |= CheckBytes("COM2 firmware bytes", SecondBytes, SecondLength,
                             Expected, (CpInitializeFails || Mirror) ? sizeof(Expected) - 1 : 0);
    }

    if (CpInitializeCalls != 1)
    {
        fprintf(stderr, "CpInitialize calls got %lu want 1\n", (unsigned long)CpInitializeCalls);
        Failed = 1;
    }

    if (!CpInitializeFails)
    {
        Failed |= CheckBytes("direct bytes", DirectBytes, DirectLength, Expected, sizeof(Expected) - 1);
        if (FirmwareLength != 0 || FirmwareWriteCalls != 0)
        {
            fprintf(stderr, "firmware writes got %lu calls %zu bytes want none\n", (unsigned long)FirmwareWriteCalls, (size_t)FirmwareLength);
            Failed = 1;
        }
    }
    else
    {
        Failed |= CheckBytes("firmware bytes", FirmwareBytes, FirmwareLength, Expected, sizeof(Expected) - 1);
        if (DirectLength != 0 || CpPutByteCalls != 0)
        {
            fprintf(stderr, "direct writes got %lu calls %zu bytes want none\n", (unsigned long)CpPutByteCalls, (size_t)DirectLength);
            Failed = 1;
        }
        if (FirmwareWriteCalls == 0)
        {
            fprintf(stderr, "firmware writer was not called\n");
            Failed = 1;
        }
    }

    /* The port inventory of the announcement follows the same direct-port exclusion. */
    FirmwareWriteCalls = 0;
    FirmwareLength = 0;
    SecondLength = 0;
    FwDebugAnnounce("test", FALSE);

    if (!CpInitializeFails)
    {
        if (FirmwareWriteCalls != 0 || FirmwareLength != 0)
        {
            fprintf(stderr, "announcement wrote to firmware COM1: %lu calls %zu bytes want none\n",
                    (unsigned long)FirmwareWriteCalls, (size_t)FirmwareLength);
            Failed = 1;
        }
        if (PortCount == 2 && Mirror && !ContainsBytes(SecondBytes, SecondLength, "Serial port"))
        {
            fprintf(stderr, "the mirrored firmware port did not carry the port inventory\n");
            Failed = 1;
        }
    }
    else if (!ContainsBytes(FirmwareBytes, FirmwareLength, "Serial port"))
    {
        fprintf(stderr, "the firmware port did not carry the port inventory\n");
        Failed = 1;
    }

    if (Failed)
        return 1;

    printf("%s writer emitted the boot bytes exactly once\n", argv[1]);
    return 0;
}
