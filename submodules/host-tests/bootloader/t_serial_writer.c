/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Pin boot serial writer selection against the real serial implementation
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <blefi.h>
#include <cportlib/cportlib.h>
#include <cportlib/uartinfo.h>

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
static EFI_DEVICE_PATH_PROTOCOL SerialDevicePathEnd =
{
    END_DEVICE_PATH_TYPE,
    END_ENTIRE_DEVICE_PATH_SUBTYPE,
    {sizeof(EFI_DEVICE_PATH_PROTOCOL), 0}
};
static int SerialHandle;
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
    (VOID)This;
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
    (VOID)This;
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
    (VOID)This;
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
    UINTN SearchType,
    EFI_GUID* Protocol,
    VOID* SearchKey,
    UINTN* NoHandles,
    EFI_HANDLE** Buffer)
{
    (VOID)SearchType;
    (VOID)SearchKey;

    if (memcmp(Protocol, &SerialIoGuid, sizeof(*Protocol)) != 0)
        return EFI_NOT_FOUND;

    *Buffer = malloc(sizeof(**Buffer));
    if (!*Buffer)
        return EFI_UNSUPPORTED;

    (*Buffer)[0] = &SerialHandle;
    *NoHandles = 1;
    return EFI_SUCCESS;
}

static EFI_STATUS
EFIAPI
MockHandleProtocol(
    EFI_HANDLE Handle,
    EFI_GUID* Protocol,
    VOID** Interface)
{
    if (Handle != &SerialHandle)
        return EFI_NOT_FOUND;

    if (memcmp(Protocol, &SerialIoGuid, sizeof(*Protocol)) == 0)
    {
        *Interface = &SerialProtocol;
        return EFI_SUCCESS;
    }

    if (memcmp(Protocol, &DevicePathGuid, sizeof(*Protocol)) == 0)
    {
        *Interface = &SerialDevicePathEnd;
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
    MockLocateHandleBuffer,
    MockHandleProtocol,
    MockFreePool,
    MockLocateProtocol
};

static EFI_SYSTEM_TABLE SystemTable =
{
    {0, 0, 0, 0, 0},
    FirmwareVendor,
    0,
    NULL,
    NULL,
    NULL,
    NULL,
    NULL,
    &BootServices
};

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

    fprintf(stderr, "%s length got %zu want %zu\n", Name, Length, ExpectedLength);
    fprintf(stderr, "%s got", Name);
    for (i = 0; i < Length; i++)
        fprintf(stderr, " %02x", Bytes[i]);
    fprintf(stderr, "\n%s want", Name);
    for (i = 0; i < ExpectedLength; i++)
        fprintf(stderr, " %02x", (UCHAR)Expected[i]);
    fprintf(stderr, "\n");
    return 1;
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

    if (strcmp(argv[1], "direct") == 0)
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

    WriteThroughBootPaths();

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
            fprintf(stderr, "firmware writes got %lu calls %zu bytes want none\n", (unsigned long)FirmwareWriteCalls, FirmwareLength);
            Failed = 1;
        }
    }
    else
    {
        Failed |= CheckBytes("firmware bytes", FirmwareBytes, FirmwareLength, Expected, sizeof(Expected) - 1);
        if (DirectLength != 0 || CpPutByteCalls != 0)
        {
            fprintf(stderr, "direct writes got %lu calls %zu bytes want none\n", (unsigned long)CpPutByteCalls, DirectLength);
            Failed = 1;
        }
        if (FirmwareWriteCalls == 0)
        {
            fprintf(stderr, "firmware writer was not called\n");
            Failed = 1;
        }
    }

    if (Failed)
        return 1;

    printf("%s writer emitted the boot bytes exactly once\n", argv[1]);
    return 0;
}
