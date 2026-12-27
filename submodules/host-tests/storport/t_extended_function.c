/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     StorPortExtendedFunction SList, PoFx, RPMB, telemetry and adapter registry reads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/port/storport/precomp.h"
#include <hostrt.h>
#include <string.h>
#include <wchar.h>

static KIRQL TestIrql = PASSIVE_LEVEL;
static NTSTATUS TestOpenDeviceKeyStatus = STATUS_SUCCESS;
static NTSTATUS TestOpenSubKeyStatus = STATUS_SUCCESS;
static ULONG TestRegValueType = REG_DWORD;
static ULONG TestRegValueData = 0x08000010UL;
static BOOLEAN TestRegValuePresent = TRUE;
static ULONG TestOpenedDisposition;
static HANDLE TestDeviceKeyHandle = (HANDLE)(ULONG_PTR)0x1111;
static HANDLE TestSubKeyHandle = (HANDLE)(ULONG_PTR)0x2222;
static ULONG TestClosedKeys;

#undef KeGetCurrentIrql
#define KeGetCurrentIrql() TestIrql

static NTSTATUS
NTAPI
MockIoOpenDeviceRegistryKey(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG DevInstKeyType,
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PHANDLE DevInstRegKey)
{
    TestOpenedDisposition = DevInstKeyType;
    if (!NT_SUCCESS(TestOpenDeviceKeyStatus))
        return TestOpenDeviceKeyStatus;
    *DevInstRegKey = TestDeviceKeyHandle;
    return STATUS_SUCCESS;
}

static NTSTATUS
NTAPI
MockZwOpenKey(
    _Out_ PHANDLE KeyHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ POBJECT_ATTRIBUTES ObjectAttributes)
{
    if (!NT_SUCCESS(TestOpenSubKeyStatus))
        return TestOpenSubKeyStatus;
    *KeyHandle = TestSubKeyHandle;
    return STATUS_SUCCESS;
}

static NTSTATUS
NTAPI
MockZwQueryValueKey(
    _In_ HANDLE KeyHandle,
    _In_ PUNICODE_STRING ValueName,
    _In_ KEY_VALUE_INFORMATION_CLASS KeyValueInformationClass,
    _Out_writes_bytes_opt_(Length) PVOID KeyValueInformation,
    _In_ ULONG Length,
    _Out_ PULONG ResultLength)
{
    ULONG Needed = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG);

    if (!TestRegValuePresent)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *ResultLength = Needed;
    if (KeyValueInformation == NULL || Length < Needed)
        return STATUS_BUFFER_TOO_SMALL;
    {
        PKEY_VALUE_PARTIAL_INFORMATION Info = KeyValueInformation;

        Info->TitleIndex = 0;
        Info->Type = TestRegValueType;
        Info->DataLength = sizeof(ULONG);
        memcpy(Info->Data, &TestRegValueData, sizeof(ULONG));
    }
    return STATUS_SUCCESS;
}

static NTSTATUS
NTAPI
MockZwClose(_In_ HANDLE Handle)
{
    TestClosedKeys++;
    return STATUS_SUCCESS;
}

static NTSTATUS
NTAPI
MockRtlAnsiStringToUnicodeString(
    _Inout_ PUNICODE_STRING Dest,
    _In_ PCANSI_STRING Src,
    _In_ BOOLEAN Allocate)
{
    USHORT i;

    if (!Allocate)
        return STATUS_NOT_IMPLEMENTED;
    Dest->Buffer = malloc((Src->Length + 1) * sizeof(WCHAR));
    if (!Dest->Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;
    for (i = 0; i < Src->Length; i++)
        Dest->Buffer[i] = (WCHAR)(UCHAR)Src->Buffer[i];
    Dest->Buffer[Src->Length] = UNICODE_NULL;
    Dest->Length = Src->Length * sizeof(WCHAR);
    Dest->MaximumLength = (Src->Length + 1) * sizeof(WCHAR);
    return STATUS_SUCCESS;
}

static VOID
NTAPI
MockRtlFreeUnicodeString(_Inout_ PUNICODE_STRING Str)
{
    free(Str->Buffer);
    Str->Buffer = NULL;
    Str->Length = Str->MaximumLength = 0;
}

#define IoOpenDeviceRegistryKey MockIoOpenDeviceRegistryKey
#define ZwOpenKey MockZwOpenKey
#define ZwQueryValueKey MockZwQueryValueKey
#define ZwClose MockZwClose
#define RtlAnsiStringToUnicodeString MockRtlAnsiStringToUnicodeString
#define RtlFreeUnicodeString MockRtlFreeUnicodeString
#include "drivers/storage/port/storport/storport.c"
#undef IoOpenDeviceRegistryKey
#undef ZwOpenKey
#undef ZwQueryValueKey
#undef ZwClose
#undef RtlAnsiStringToUnicodeString
#undef RtlFreeUnicodeString

static VOID TestSListFunctions(PVOID HwExt)
{
    DECLSPEC_ALIGN(16) SLIST_HEADER Head;
    DECLSPEC_ALIGN(16) SLIST_ENTRY EntryA, EntryB;
    PSLIST_ENTRY Result = NULL;
    SHORT Depth = -1;

    HOST_CHECK(StorPortExtendedFunction(ExtFunctionInitializeSListHead, HwExt, NULL) ==
               STOR_STATUS_INVALID_PARAMETER);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionInitializeSListHead, HwExt, &Head) ==
               STOR_STATUS_SUCCESS);

    HOST_CHECK(StorPortExtendedFunction(ExtFunctionQueryDepthSList, HwExt, &Head, &Depth) ==
               STOR_STATUS_SUCCESS && Depth == 0);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionInterlockedPushEntrySList, HwExt, &Head, &EntryA, &Result) ==
               STOR_STATUS_SUCCESS && Result == NULL);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionInterlockedPushEntrySList, HwExt, &Head, &EntryB, &Result) ==
               STOR_STATUS_SUCCESS && Result == &EntryA);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionQueryDepthSList, HwExt, &Head, &Depth) ==
               STOR_STATUS_SUCCESS && Depth == 2);

    HOST_CHECK(StorPortExtendedFunction(ExtFunctionInterlockedPopEntrySList, HwExt, &Head, &Result) ==
               STOR_STATUS_SUCCESS && Result == &EntryB);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionInterlockedFlushSList, HwExt, &Head, &Result) ==
               STOR_STATUS_SUCCESS && Result == &EntryA);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionQueryDepthSList, HwExt, &Head, &Depth) ==
               STOR_STATUS_SUCCESS && Depth == 0);
}

static VOID TestPoFxRpmbAndTelemetry(PVOID HwExt)
{
    BOOLEAN D3Cold = TRUE;
    ULONG DummyCaps = 0;

    HOST_CHECK(StorPortExtendedFunction(ExtFunctionInitializePoFxPower, NULL, NULL, NULL, &D3Cold) ==
               STOR_STATUS_INVALID_PARAMETER);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionInitializePoFxPower, HwExt, NULL, NULL, &D3Cold) ==
               STOR_STATUS_SUCCESS && D3Cold == FALSE);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionInitializePoFxPower, HwExt, NULL, NULL, NULL) ==
               STOR_STATUS_SUCCESS);

    HOST_CHECK(StorPortExtendedFunction(ExtFunctionInitializeRpmb, HwExt, NULL, NULL) ==
               STOR_STATUS_INVALID_PARAMETER);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionInitializeRpmb, NULL, NULL, &DummyCaps) ==
               STOR_STATUS_INVALID_PARAMETER);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionInitializeRpmb, HwExt, NULL, &DummyCaps) ==
               STOR_STATUS_SUCCESS);

    HOST_CHECK(StorPortExtendedFunction(ExtFunctionPoFxSetComponentLatency, HwExt) == STOR_STATUS_SUCCESS);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionPoFxSetComponentResidency, HwExt) == STOR_STATUS_SUCCESS);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionPoFxSetPerfState, HwExt) == STOR_STATUS_SUCCESS);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionMiniportEtwEvent2, HwExt) == STOR_STATUS_SUCCESS);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionMiniportEtwEvent4, HwExt) == STOR_STATUS_SUCCESS);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionMiniportEtwEvent8, HwExt) == STOR_STATUS_SUCCESS);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionMiniportTelemetry, HwExt) == STOR_STATUS_SUCCESS);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionMiniportTelemetryEx, HwExt) == STOR_STATUS_SUCCESS);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionMiniportChannelEtwEvent2, HwExt) == STOR_STATUS_SUCCESS);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionMiniportChannelEtwEvent4, HwExt) == STOR_STATUS_SUCCESS);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionMiniportChannelEtwEvent8, HwExt) == STOR_STATUS_SUCCESS);
}

static VOID TestRegistryReadAdapterKey(PVOID HwExt)
{
    ULONG Value = 0;
    PVOID DataPtr = &Value;
    ULONG DataLen = sizeof(Value);

    TestIrql = PASSIVE_LEVEL;
    TestOpenDeviceKeyStatus = STATUS_SUCCESS;
    TestOpenSubKeyStatus = STATUS_SUCCESS;
    TestRegValueType = REG_DWORD;
    TestRegValueData = 0x08000010UL;
    TestRegValuePresent = TRUE;
    TestClosedKeys = 0;
    TestOpenedDisposition = 0;

    HOST_CHECK(StorPortExtendedFunction(ExtFunctionRegistryReadAdapterKey, HwExt, NULL,
                                        (PUCHAR)"FeatureFlags", REG_DWORD, &DataPtr, &DataLen) ==
               STOR_STATUS_SUCCESS);
    HOST_CHECK(TestOpenedDisposition == PLUGPLAY_REGKEY_DEVICE);
    HOST_CHECK(Value == 0x08000010UL && DataLen == sizeof(ULONG));
    HOST_CHECK(TestClosedKeys == 1);

    Value = 0;
    DataLen = sizeof(Value);
    TestClosedKeys = 0;
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionRegistryReadAdapterKey, HwExt,
                                        (PUCHAR)"SubKey", (PUCHAR)"FeatureFlags",
                                        REG_DWORD, &DataPtr, &DataLen) ==
               STOR_STATUS_SUCCESS);
    HOST_CHECK(Value == 0x08000010UL && TestClosedKeys == 2);

    DataLen = 2;
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionRegistryReadAdapterKey, HwExt, NULL,
                                        (PUCHAR)"FeatureFlags", REG_DWORD, &DataPtr, &DataLen) ==
               STOR_STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(DataLen == sizeof(ULONG));

    DataLen = sizeof(Value);
    TestRegValueType = REG_SZ;
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionRegistryReadAdapterKey, HwExt, NULL,
                                        (PUCHAR)"FeatureFlags", REG_DWORD, &DataPtr, &DataLen) ==
               STOR_STATUS_UNSUCCESSFUL);

    TestRegValueType = REG_DWORD;
    TestRegValuePresent = FALSE;
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionRegistryReadAdapterKey, HwExt, NULL,
                                        (PUCHAR)"Missing", REG_DWORD, &DataPtr, &DataLen) ==
               STOR_STATUS_UNSUCCESSFUL);

    TestIrql = DISPATCH_LEVEL;
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionRegistryReadAdapterKey, HwExt, NULL,
                                        (PUCHAR)"FeatureFlags", REG_DWORD, &DataPtr, &DataLen) ==
               STOR_STATUS_INVALID_IRQL);
    TestIrql = PASSIVE_LEVEL;

    HOST_CHECK(StorPortExtendedFunction(ExtFunctionRegistryReadAdapterKey, HwExt, NULL,
                                        NULL, REG_DWORD, &DataPtr, &DataLen) ==
               STOR_STATUS_INVALID_PARAMETER);
}

int main(void)
{
    FDO_DEVICE_EXTENSION Fdo;
    DEVICE_OBJECT Pdo;
    MINIPORT_DEVICE_EXTENSION MiniportExt;

    RtlZeroMemory(&Fdo, sizeof(Fdo));
    RtlZeroMemory(&Pdo, sizeof(Pdo));
    RtlZeroMemory(&MiniportExt, sizeof(MiniportExt));
    Fdo.PhysicalDevice = &Pdo;
    Fdo.Miniport.DeviceExtension = &Fdo;
    Fdo.Miniport.MiniportExtension = &MiniportExt;
    MiniportExt.Miniport = &Fdo.Miniport;

    TestSListFunctions(MiniportExt.HwDeviceExtension);
    TestPoFxRpmbAndTelemetry(MiniportExt.HwDeviceExtension);
    TestRegistryReadAdapterKey(MiniportExt.HwDeviceExtension);

    return HOST_CHECK_DONE();
}
