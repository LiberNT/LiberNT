/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The registry, the PCI configuration space, waiting, endpoint visits and debugging as a USB miniport gets them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.h"
#include "drivers/usb/usbport/async.c"
#include "drivers/usb/usbport/miniport.c"
#include "drivers/usb/usbport/services.c"
#include <hostrt.h>
#include <setjmp.h>
#include <string.h>

#define KEY_HANDLE (HANDLE)(ULONG_PTR)0x1234
#define BLOCKS (LONG)(HostPoolAllocations - HostPoolFrees)

static struct
{
    USBPORT_DEVICE_EXTENSION Extension;
    UCHAR Miniport[64];
} Controller;
static DEVICE_OBJECT Fdo, Pdo;

/* The registry */
static NTSTATUS OpenStatus, SetStatus;
static UCHAR Value[64];
static ULONG ValueLength;
static ULONG OpenedKeys, OpenHandles, LastKeyType, Queries;

/* The configuration space */
static UCHAR ConfigSpace[256];
static ULONG ConfigCalls, ConfigLimit;

static LONGLONG LastInterval;
static ULONG Waits;
static PUSBPORT_ENDPOINT VisitedEndpoint;
static ULONG Visits, VisitType;

NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT DeviceObject, ULONG DevInstKeyType, ACCESS_MASK DesiredAccess, PHANDLE KeyHandle)
{
    HOST_CHECK(DeviceObject == &Pdo && DesiredAccess == STANDARD_RIGHTS_ALL);
    LastKeyType = DevInstKeyType;
    if (!NT_SUCCESS(OpenStatus))
        return OpenStatus;
    OpenedKeys++;
    OpenHandles++;
    *KeyHandle = KEY_HANDLE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    HOST_CHECK(Handle == KEY_HANDLE && OpenHandles);
    OpenHandles--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName, KEY_VALUE_INFORMATION_CLASS InformationClass,
                               PVOID Information, ULONG Length, PULONG ResultLength)
{
    PKEY_VALUE_FULL_INFORMATION Full = Information;

    HOST_CHECK(KeyHandle == KEY_HANDLE && InformationClass == KeyValueFullInformation);
    Queries++;
    if (wcscmp(ValueName->Buffer, L"Known"))
        return STATUS_OBJECT_NAME_NOT_FOUND;

    *ResultLength = ALIGN_UP_BY(FIELD_OFFSET(KEY_VALUE_FULL_INFORMATION, Name) + ValueName->Length, sizeof(PVOID)) + ValueLength;
    if (Length < sizeof(*Full))
        return STATUS_BUFFER_TOO_SMALL;
    if (*ResultLength > Length)
        return STATUS_BUFFER_OVERFLOW;
    Full->TitleIndex = 0;
    Full->Type = REG_BINARY;
    Full->NameLength = ValueName->Length;
    Full->DataLength = ValueLength;
    Full->DataOffset = *ResultLength - ValueLength;
    memcpy(Full->Name, ValueName->Buffer, ValueName->Length);
    memcpy((PUCHAR)Full + Full->DataOffset, Value, ValueLength);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName, ULONG TitleIndex, ULONG Type, PVOID Data, ULONG DataSize)
{
    HOST_CHECK(KeyHandle == KEY_HANDLE && !wcscmp(ValueName->Buffer, L"Known") && !TitleIndex && Type == REG_DWORD);
    if (!NT_SUCCESS(SetStatus))
        return SetStatus;
    ValueLength = DataSize;
    memcpy(Value, Data, DataSize);
    return STATUS_SUCCESS;
}

NTSTATUS KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    HOST_CHECK(WaitMode == KernelMode && !Alertable);
    LastInterval = Interval->QuadPart;
    Waits++;
    return STATUS_SUCCESS;
}

VOID NTAPI USBPORT_InvalidateEndpointHandler(PDEVICE_OBJECT FdoDevice, PUSBPORT_ENDPOINT Endpoint, ULONG Type)
{
    HOST_CHECK(FdoDevice == &Fdo);
    VisitedEndpoint = Endpoint;
    VisitType = Type;
    Visits++;
}

static ULONG NTAPI GetBusData(PVOID Context, ULONG DataType, PVOID Buffer, ULONG Offset, ULONG Length)
{
    HOST_CHECK(Context == &Pdo && DataType == PCI_WHICHSPACE_CONFIG);
    ConfigCalls++;
    if (Offset + Length > ConfigLimit)
        Length = Offset < ConfigLimit ? ConfigLimit - Offset : 0;
    memcpy(Buffer, ConfigSpace + Offset, Length);
    return Length;
}

static ULONG NTAPI SetBusData(PVOID Context, ULONG DataType, PVOID Buffer, ULONG Offset, ULONG Length)
{
    HOST_CHECK(Context == &Pdo && DataType == PCI_WHICHSPACE_CONFIG);
    ConfigCalls++;
    if (Offset + Length > ConfigLimit)
        Length = Offset < ConfigLimit ? ConfigLimit - Offset : 0;
    memcpy(ConfigSpace + Offset, Buffer, Length);
    return Length;
}

static NTSTATUS Get(BOOL IsDriverKey, PCWSTR Name, PVOID Buffer, ULONG Length)
{
    return USBPORT_GetRegistryKeyValueFullInfo(&Fdo, &Pdo, IsDriverKey, Name, (ULONG)(wcslen(Name) + 1) * sizeof(WCHAR), Buffer, Length);
}

static VOID TestGetValue(VOID)
{
    static const UCHAR Zero[sizeof(Value)];
    LONG Blocks = BLOCKS;
    UCHAR Buffer[sizeof(Value) + 8], Untouched[sizeof(Buffer)];
    ULONG Length, i, IsDriverKey;
    NTSTATUS Status;

    memset(Untouched, 0xEE, sizeof(Untouched));
    for (i = 0; i < sizeof(Value); i++)
        Value[i] = (UCHAR)(i + 1);

    for (IsDriverKey = 0; IsDriverKey <= 1; IsDriverKey++)
    {
        for (Length = 1; Length <= 16; Length++)
        {
            for (ValueLength = 0; ValueLength <= 40; ValueLength++)
            {
                memset(Buffer, 0xEE, sizeof(Buffer));
                Status = Get(IsDriverKey, L"Known", Buffer, Length);
                HOST_CHECK(LastKeyType == (IsDriverKey ? PLUGPLAY_REGKEY_DRIVER : PLUGPLAY_REGKEY_DEVICE));
                HOST_CHECK(!memcmp(Buffer + Length, Untouched, sizeof(Buffer) - Length));
                HOST_CHECK_MSG(ValueLength > Length || Status == STATUS_SUCCESS, "%u bytes for a value of %u: %08x",
                               (unsigned)Length, (unsigned)ValueLength, (unsigned)Status);
                if (Status == STATUS_SUCCESS)
                    HOST_CHECK(!memcmp(Buffer, Value, min(Length, ValueLength)) &&
                               (ValueLength >= Length || !memcmp(Buffer + ValueLength, Zero, Length - ValueLength)));
                else
                    HOST_CHECK(Status == STATUS_BUFFER_OVERFLOW && !memcmp(Buffer, Untouched, Length));
            }
        }
    }

    memset(Buffer, 0xEE, sizeof(Buffer));
    HOST_CHECK(Get(TRUE, L"Missing", Buffer, 4) == STATUS_OBJECT_NAME_NOT_FOUND && !memcmp(Buffer, Untouched, 4));
    OpenStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    HOST_CHECK(Get(TRUE, L"Known", Buffer, 4) == STATUS_OBJECT_NAME_NOT_FOUND && !memcmp(Buffer, Untouched, 4));
    OpenStatus = STATUS_SUCCESS;
    HostPoolFailAfter = 0;
    HOST_CHECK(Get(TRUE, L"Known", Buffer, 4) == STATUS_INSUFFICIENT_RESOURCES && !memcmp(Buffer, Untouched, 4));
    HostPoolFailAfter = -1;
    HOST_CHECK(!OpenHandles && BLOCKS == Blocks);

    /* The length with the header does not fit in 32 bits. A value without a match keeps the old code from copying */
    Queries = 0;
    HOST_CHECK(Get(TRUE, L"Missing", Buffer, MAXULONG - 8) == STATUS_INTEGER_OVERFLOW);
    HOST_CHECK_MSG(!Queries, "4 GB are read into a block that is only a few bytes long");
    HOST_CHECK(!OpenHandles && BLOCKS == Blocks);
}

static VOID TestSetValue(VOID)
{
    ULONG Data = 0x12345678, IsDriverKey;

    for (IsDriverKey = 0; IsDriverKey <= 1; IsDriverKey++)
    {
        ValueLength = 0;
        HOST_CHECK(USBPORT_SetRegistryKeyValue(&Pdo, IsDriverKey, REG_DWORD, L"Known", &Data, sizeof(Data)) == STATUS_SUCCESS);
        HOST_CHECK(LastKeyType == (IsDriverKey ? PLUGPLAY_REGKEY_DRIVER : PLUGPLAY_REGKEY_DEVICE));
        HOST_CHECK(ValueLength == sizeof(Data) && !memcmp(Value, &Data, sizeof(Data)) && !OpenHandles);
    }
    SetStatus = STATUS_ACCESS_DENIED;
    HOST_CHECK(USBPORT_SetRegistryKeyValue(&Pdo, TRUE, REG_DWORD, L"Known", &Data, sizeof(Data)) == STATUS_ACCESS_DENIED);
    SetStatus = STATUS_SUCCESS;
    OpenStatus = STATUS_NO_SUCH_DEVICE;
    HOST_CHECK(USBPORT_SetRegistryKeyValue(&Pdo, TRUE, REG_DWORD, L"Known", &Data, sizeof(Data)) == STATUS_NO_SUCH_DEVICE);
    OpenStatus = STATUS_SUCCESS;
    HOST_CHECK(!OpenHandles);
}

static VOID TestMiniportValue(VOID)
{
    PVOID Miniport = Controller.Miniport;
    ULONG Data = 0;

    ValueLength = sizeof(Data);
    HOST_CHECK(USBPORT_GetMiniportRegistryKeyValue(Miniport, TRUE, L"Known", 12, &Data, sizeof(Data)) == MP_STATUS_SUCCESS);
    HOST_CHECK(LastKeyType == PLUGPLAY_REGKEY_DRIVER && !memcmp(&Data, Value, sizeof(Data)));
    HOST_CHECK(USBPORT_GetMiniportRegistryKeyValue(Miniport, FALSE, L"Known", 12, &Data, sizeof(Data)) == MP_STATUS_SUCCESS);
    HOST_CHECK(LastKeyType == PLUGPLAY_REGKEY_DEVICE);
    HOST_CHECK(USBPORT_GetMiniportRegistryKeyValue(Miniport, TRUE, L"Missing", 16, &Data, sizeof(Data)) == MP_STATUS_UNSUCCESSFUL);
    ValueLength = 40;
    HOST_CHECK(USBPORT_GetMiniportRegistryKeyValue(Miniport, TRUE, L"Known", 12, &Data, sizeof(Data)) == MP_STATUS_UNSUCCESSFUL);
    OpenStatus = STATUS_NO_SUCH_DEVICE;
    HOST_CHECK(USBPORT_GetMiniportRegistryKeyValue(Miniport, TRUE, L"Known", 12, &Data, sizeof(Data)) == MP_STATUS_UNSUCCESSFUL);
    OpenStatus = STATUS_SUCCESS;
    ValueLength = sizeof(Data);
    HOST_CHECK(USBPORT_GetMiniportRegistryKeyValue(Miniport, TRUE, L"Known", 12, &Data, 0x100000004) == MP_STATUS_UNSUCCESSFUL);
    HOST_CHECK(USBPORT_GetMiniportRegistryKeyValue(Miniport, TRUE, L"Known", 0x10000000C, &Data, 4) == MP_STATUS_UNSUCCESSFUL);
    HOST_CHECK(!OpenHandles);
}

static VOID TestConfigSpace(VOID)
{
    PBUS_INTERFACE_STANDARD BusInterface = &Controller.Extension.BusInterface;
    PVOID Miniport = Controller.Miniport;
    UCHAR Buffer[8], Written[4] = { 9, 8, 7, 6 };
    ULONG i;

    for (i = 0; i < sizeof(ConfigSpace); i++)
        ConfigSpace[i] = (UCHAR)(i ^ 0x5A);
    ConfigLimit = sizeof(ConfigSpace);
    BusInterface->Context = &Pdo;

    /* No PCI bus */
    memset(Buffer, 0xEE, sizeof(Buffer));
    HOST_CHECK(USBPORT_ReadWriteConfigSpace(Miniport, TRUE, Buffer, 0, 4) == MP_STATUS_UNSUCCESSFUL);
    HOST_CHECK(!Buffer[0] && !Buffer[1] && !Buffer[2] && !Buffer[3] && Buffer[4] == 0xEE);
    HOST_CHECK(USBPORT_ReadWriteConfigSpace(Miniport, FALSE, Written, 0, 4) == MP_STATUS_UNSUCCESSFUL && Written[0] == 9);
    BusInterface->GetBusData = GetBusData;
    HOST_CHECK(USBPORT_ReadWriteConfigSpace(Miniport, FALSE, Written, 0, 4) == MP_STATUS_UNSUCCESSFUL && !ConfigCalls);
    BusInterface->SetBusData = SetBusData;

    HOST_CHECK(USBPORT_ReadWriteConfigSpace(Miniport, TRUE, Buffer, 0x60, 4) == MP_STATUS_SUCCESS);
    HOST_CHECK(!memcmp(Buffer, ConfigSpace + 0x60, 4) && Buffer[4] == 0xEE);
    HOST_CHECK(USBPORT_ReadWriteConfigSpace(Miniport, FALSE, Written, 0x60, 4) == MP_STATUS_SUCCESS);
    HOST_CHECK(!memcmp(Written, ConfigSpace + 0x60, 4) && ConfigCalls == 2);

    /* The bus does only a part */
    ConfigLimit = 0x62;
    memset(Buffer, 0xEE, sizeof(Buffer));
    HOST_CHECK(USBPORT_ReadWriteConfigSpace(Miniport, TRUE, Buffer, 0x60, 4) == MP_STATUS_UNSUCCESSFUL);
    HOST_CHECK(Buffer[0] == 9 && Buffer[1] == 8 && !Buffer[2] && !Buffer[3] && Buffer[4] == 0xEE);
    HOST_CHECK(USBPORT_ReadWriteConfigSpace(Miniport, FALSE, Written, 0x60, 4) == MP_STATUS_UNSUCCESSFUL);
    HOST_CHECK(USBPORT_ReadWriteConfigSpace(Miniport, TRUE, Buffer, 0x80, 4) == MP_STATUS_UNSUCCESSFUL);
}

static VOID TestWait(VOID)
{
    static const ULONG Times[] = { 1, 2, 10, 100, 1000, 429496, 429497, 3600000, MAXULONG };
    LONGLONG Tick = KeQueryTimeIncrement();
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Times); i++)
    {
        HOST_CHECK(USBPORT_Wait(Controller.Miniport, Times[i]) == STATUS_SUCCESS && Waits == i + 1);
        HOST_CHECK_MSG(LastInterval == -(Times[i] * 10000LL + Tick - 1), "a wait of %u ms takes %lld ms", (unsigned)Times[i],
                       (long long)(-LastInterval / 10000));
    }
    Waits = 0;
    HOST_CHECK(USBPORT_Wait(Controller.Miniport, 0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!Waits, "a wait of 0 ms takes up to a clock tick");
}

static VOID TestVisits(VOID)
{
    static USBPORT_ENDPOINT Endpoint[2];

    USBPORT_InvalidateEndpoint(Controller.Miniport, Endpoint + 1);
    HOST_CHECK(Visits == 1 && VisitedEndpoint == Endpoint && VisitType == INVALIDATE_ENDPOINT_ONLY);
    USBPORT_InvalidateEndpoint(Controller.Miniport, NULL);
    HOST_CHECK(Visits == 2 && !VisitedEndpoint && VisitType == INVALIDATE_ENDPOINT_ONLY);
}

/* A debugger is there */
static BOOLEAN IsEnabled = TRUE, IsMissing = FALSE;
BOOLEAN *KdDebuggerEnabled = &IsEnabled, *KdDebuggerNotPresent = &IsMissing;

static jmp_buf Stopped;
static ULONG StopCode, Prints, Breaks;
static ULONG_PTR StopValues[4];

DECLSPEC_NORETURN VOID NTAPI KeBugCheckEx(ULONG Code, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3, ULONG_PTR P4)
{
    StopCode = Code;
    StopValues[0] = P1;
    StopValues[1] = P2;
    StopValues[2] = P3;
    StopValues[3] = P4;
    longjmp(Stopped, 1);
}

ULONG NTAPI vDbgPrintExWithPrefix(PCCH Prefix, ULONG ComponentId, ULONG Level, PCCH Format, va_list Arguments)
{
    Prints++;
    return 0;
}

VOID NTAPI DbgBreakPoint(VOID)
{
    Breaks++;
}

VOID NTAPI RtlAssert(PVOID FailedAssertion, PVOID FileName, ULONG LineNumber, PCHAR Message)
{
}

static VOID CheckStop(ULONG_PTR First, ULONG_PTR Second, ULONG_PTR Third, ULONG_PTR Fourth, const char *Name)
{
    HOST_CHECK_MSG(StopCode == BUGCODE_USB_DRIVER && StopValues[0] == First && StopValues[1] == Second && StopValues[2] == Third && StopValues[3] == Fourth,
                   "%s: bug check 0x%x (0x%lx, 0x%lx, 0x%lx, 0x%lx)", Name, (unsigned)StopCode, (unsigned long)StopValues[0],
                   (unsigned long)StopValues[1], (unsigned long)StopValues[2], (unsigned long)StopValues[3]);
    StopCode = 0;
    memset(StopValues, 0, sizeof(StopValues));
}

static VOID TestDebugging(VOID)
{
    static CHAR Assertion[] = "Ring->Enqueue", File[] = "ring.c", Message[] = "the ring is full";

    HOST_CHECK(!USBPORT_DbgPrint(Controller.Miniport, 0, "%s %u", File, 7u) && !USBPORT_DbgPrint(Controller.Miniport, 0, NULL));
    HOST_CHECK(!USBPORT_TestDebugBreak(Controller.Miniport));
    HOST_CHECK_MSG(!Prints && !Breaks, "a miniport prints %u times and stops %u times", (unsigned)Prints, (unsigned)Breaks);
    HOST_CHECK(!USBPORT_LogEntry(Controller.Miniport, 'ICHE', 'tset', 1, 2, 3));

    if (!setjmp(Stopped))
        USBPORT_AssertFailure(Controller.Miniport, Assertion, File, 12, Message);
    CheckStop(7, 0, (ULONG_PTR)Message, (ULONG_PTR)File, "an assertion of the miniport");
    if (!setjmp(Stopped))
        USBPORT_AssertFailure(Controller.Miniport, Assertion, File, 12, NULL);
    CheckStop(7, 0, 0, (ULONG_PTR)File, "an assertion without a message");

    Controller.Extension.VendorID = 0x8086;
    Controller.Extension.DeviceID = 0x9D2F;
    if (!setjmp(Stopped))
        USBPORT_BugCheck(Controller.Miniport);
    CheckStop(3, 0x80869D2F, 0, 0, "a miniport that cannot go on");
}

int main(void)
{
    Fdo.DeviceExtension = &Controller.Extension;
    Controller.Extension.CommonExtension.SelfDevice = &Fdo;
    Controller.Extension.CommonExtension.LowerPdoDevice = &Pdo;
    Controller.Extension.MiniPortExt = Controller.Miniport;

    TestGetValue();
    TestSetValue();
    TestMiniportValue();
    TestConfigSpace();
    TestWait();
    TestVisits();
    TestDebugging();
    return HOST_CHECK_DONE();
}
