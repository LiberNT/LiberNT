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

static NTSTATUS TestPoFxRegisterStatus = STATUS_SUCCESS;
static ULONG TestPoFxRegisterCalls;
static ULONG TestPoFxStartCalls;
static ULONG TestPoFxLatencyCalls;
static ULONG TestPoFxResidencyCalls;
static ULONG TestPoFxCompleteIdleCondCalls;
static ULONG TestPoFxCompleteIdleStateCalls;
static PDEVICE_OBJECT TestPoFxRegisteredPdo;
static POHANDLE TestPoFxHandle = (POHANDLE)(ULONG_PTR)0x3333;
static POHANDLE TestPoFxStartedHandle;
static POHANDLE TestPoFxLastHandle;
static ULONG TestPoFxLastComponent;
static ULONGLONG TestPoFxLastValue;
static ULONG TestPoFxCapturedVersion;
static ULONG TestPoFxCapturedComponentCount;
static ULONG TestPoFxCapturedIdleCount;
static ULONG TestPoFxCapturedDeepest;
static GUID TestPoFxCapturedId;
static PO_FX_COMPONENT_IDLE_STATE TestPoFxCapturedStates[2];
static PPO_FX_COMPONENT_ACTIVE_CONDITION_CALLBACK TestPoFxActiveCb;
static PPO_FX_COMPONENT_IDLE_CONDITION_CALLBACK TestPoFxIdleCondCb;
static PPO_FX_COMPONENT_IDLE_STATE_CALLBACK TestPoFxIdleStateCb;
static PVOID TestPoFxContext;

static NTSTATUS
NTAPI
MockPoFxRegisterDevice(
    _In_ PDEVICE_OBJECT Pdo,
    _In_ PPO_FX_DEVICE Device,
    _Out_ POHANDLE *Handle)
{
    PPO_FX_DEVICE_V2 V2 = (PPO_FX_DEVICE_V2)Device;

    TestPoFxRegisterCalls++;
    TestPoFxRegisteredPdo = Pdo;
    if (!NT_SUCCESS(TestPoFxRegisterStatus))
    {
        *Handle = NULL;
        return TestPoFxRegisterStatus;
    }
    TestPoFxCapturedVersion = V2->Version;
    TestPoFxCapturedComponentCount = V2->ComponentCount;
    TestPoFxActiveCb = V2->ComponentActiveConditionCallback;
    TestPoFxIdleCondCb = V2->ComponentIdleConditionCallback;
    TestPoFxIdleStateCb = V2->ComponentIdleStateCallback;
    TestPoFxContext = V2->DeviceContext;
    if (V2->ComponentCount > 0)
    {
        ULONG i;

        TestPoFxCapturedId = V2->Components[0].Id;
        TestPoFxCapturedIdleCount = V2->Components[0].IdleStateCount;
        TestPoFxCapturedDeepest = V2->Components[0].DeepestWakeableIdleState;
        for (i = 0; i < V2->Components[0].IdleStateCount && i < 2; i++)
            TestPoFxCapturedStates[i] = V2->Components[0].IdleStates[i];
    }
    *Handle = TestPoFxHandle;
    return STATUS_SUCCESS;
}

static VOID
NTAPI
MockPoFxStartDevicePowerManagement(_In_ POHANDLE Handle)
{
    TestPoFxStartCalls++;
    TestPoFxStartedHandle = Handle;
}

static VOID
NTAPI
MockPoFxCompleteIdleCondition(_In_ POHANDLE Handle, _In_ ULONG Component)
{
    TestPoFxCompleteIdleCondCalls++;
    TestPoFxLastHandle = Handle;
    TestPoFxLastComponent = Component;
}

static VOID
NTAPI
MockPoFxCompleteIdleState(_In_ POHANDLE Handle, _In_ ULONG Component)
{
    TestPoFxCompleteIdleStateCalls++;
    TestPoFxLastHandle = Handle;
    TestPoFxLastComponent = Component;
}

static VOID
NTAPI
MockPoFxSetComponentLatency(_In_ POHANDLE Handle, _In_ ULONG Component, _In_ ULONGLONG Latency)
{
    TestPoFxLatencyCalls++;
    TestPoFxLastHandle = Handle;
    TestPoFxLastComponent = Component;
    TestPoFxLastValue = Latency;
}

static VOID
NTAPI
MockPoFxSetComponentResidency(_In_ POHANDLE Handle, _In_ ULONG Component, _In_ ULONGLONG Residency)
{
    TestPoFxResidencyCalls++;
    TestPoFxLastHandle = Handle;
    TestPoFxLastComponent = Component;
    TestPoFxLastValue = Residency;
}

#define IoOpenDeviceRegistryKey MockIoOpenDeviceRegistryKey
#define ZwOpenKey MockZwOpenKey
#define ZwQueryValueKey MockZwQueryValueKey
#define ZwClose MockZwClose
#define RtlAnsiStringToUnicodeString MockRtlAnsiStringToUnicodeString
#define RtlFreeUnicodeString MockRtlFreeUnicodeString
#define PoFxRegisterDevice MockPoFxRegisterDevice
#define PoFxStartDevicePowerManagement MockPoFxStartDevicePowerManagement
#define PoFxCompleteIdleCondition MockPoFxCompleteIdleCondition
#define PoFxCompleteIdleState MockPoFxCompleteIdleState
#define PoFxSetComponentLatency MockPoFxSetComponentLatency
#define PoFxSetComponentResidency MockPoFxSetComponentResidency
#include "drivers/storage/port/storport/storport.c"
#undef IoOpenDeviceRegistryKey
#undef ZwOpenKey
#undef ZwQueryValueKey
#undef ZwClose
#undef RtlAnsiStringToUnicodeString
#undef RtlFreeUnicodeString
#undef PoFxRegisterDevice
#undef PoFxStartDevicePowerManagement
#undef PoFxCompleteIdleCondition
#undef PoFxCompleteIdleState
#undef PoFxSetComponentLatency
#undef PoFxSetComponentResidency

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

typedef struct _TEST_POFX_DEVICE_ONE_COMP
{
    ULONG Version;
    ULONG Size;
    ULONG ComponentCount;
    ULONG Flags;
    ULONG CompVersion;
    ULONG CompSize;
    ULONG FStateCount;
    ULONG DeepestWakeableFState;
    GUID Id;
    STOR_POFX_COMPONENT_IDLE_STATE FStates[2];
} TEST_POFX_DEVICE_ONE_COMP;

static VOID TestPoFxRpmbAndTelemetry(PFDO_DEVICE_EXTENSION Fdo, PVOID HwExt)
{
    BOOLEAN D3Cold = TRUE;
    ULONG DummyCaps = 0;
    STOR_ADDRESS UnitAddr = { 0 };
    TEST_POFX_DEVICE_ONE_COMP PoFxDesc;

    RtlZeroMemory(&PoFxDesc, sizeof(PoFxDesc));
    PoFxDesc.Version = STOR_POFX_DEVICE_VERSION_V1;
    PoFxDesc.Size = sizeof(PoFxDesc);
    PoFxDesc.ComponentCount = 1;
    PoFxDesc.CompVersion = STOR_POFX_COMPONENT_VERSION_V1;
    PoFxDesc.CompSize = STOR_POFX_COMPONENT_SIZE + sizeof(PoFxDesc.FStates);
    PoFxDesc.FStateCount = 2;
    PoFxDesc.DeepestWakeableFState = 1;
    PoFxDesc.Id = STORPORT_POFX_ADAPTER_GUID;
    PoFxDesc.FStates[0].Version = STOR_POFX_COMPONENT_IDLE_STATE_VERSION_V1;
    PoFxDesc.FStates[0].Size = sizeof(STOR_POFX_COMPONENT_IDLE_STATE);
    PoFxDesc.FStates[1].Version = STOR_POFX_COMPONENT_IDLE_STATE_VERSION_V1;
    PoFxDesc.FStates[1].Size = sizeof(STOR_POFX_COMPONENT_IDLE_STATE);
    PoFxDesc.FStates[1].TransitionLatency = 1000;
    PoFxDesc.FStates[1].ResidencyRequirement = 5000;
    PoFxDesc.FStates[1].NominalPower = 42;

    TestPoFxRegisterStatus = STATUS_SUCCESS;
    TestPoFxRegisterCalls = 0;
    TestPoFxStartCalls = 0;
    TestPoFxLatencyCalls = 0;
    TestPoFxResidencyCalls = 0;
    TestPoFxCompleteIdleCondCalls = 0;
    TestPoFxCompleteIdleStateCalls = 0;
    Fdo->PoFxHandle = NULL;

    HOST_CHECK(StorPortInitializePoFxPower(NULL, NULL, (PSTOR_POFX_DEVICE)&PoFxDesc, &D3Cold) ==
               STOR_STATUS_INVALID_PARAMETER);
    HOST_CHECK_MSG(StorPortInitializePoFxPower(HwExt, NULL, NULL, &D3Cold) ==
                   STOR_STATUS_INVALID_PARAMETER && D3Cold == TRUE && TestPoFxRegisterCalls == 0,
                   "NULL Device must return STOR_STATUS_INVALID_PARAMETER without registering");

    HOST_CHECK(StorPortInitializePoFxPower(HwExt, &UnitAddr, (PSTOR_POFX_DEVICE)&PoFxDesc, &D3Cold) ==
               STOR_STATUS_NOT_IMPLEMENTED && TestPoFxRegisterCalls == 0);

    TestIrql = DISPATCH_LEVEL;
    HOST_CHECK(StorPortInitializePoFxPower(HwExt, NULL, (PSTOR_POFX_DEVICE)&PoFxDesc, &D3Cold) ==
               STOR_STATUS_INVALID_IRQL);
    TestIrql = PASSIVE_LEVEL;

    PoFxDesc.Version = 99;
    HOST_CHECK(StorPortInitializePoFxPower(HwExt, NULL, (PSTOR_POFX_DEVICE)&PoFxDesc, &D3Cold) ==
               STOR_STATUS_INVALID_PARAMETER);
    PoFxDesc.Version = STOR_POFX_DEVICE_VERSION_V1;

    PoFxDesc.Size = 8;
    HOST_CHECK(StorPortInitializePoFxPower(HwExt, NULL, (PSTOR_POFX_DEVICE)&PoFxDesc, &D3Cold) ==
               STOR_STATUS_INVALID_PARAMETER);
    PoFxDesc.Size = sizeof(PoFxDesc);

    PoFxDesc.FStateCount = 0;
    HOST_CHECK(StorPortInitializePoFxPower(HwExt, NULL, (PSTOR_POFX_DEVICE)&PoFxDesc, &D3Cold) ==
               STOR_STATUS_INVALID_PARAMETER);
    PoFxDesc.FStateCount = 2;

    HOST_CHECK(StorPortExtendedFunction(ExtFunctionPoFxSetComponentLatency, HwExt, NULL, 0UL, 100ULL) ==
               STOR_STATUS_UNSUCCESSFUL && TestPoFxLatencyCalls == 0);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionPoFxSetComponentResidency, HwExt, NULL, 0UL, 200ULL) ==
               STOR_STATUS_UNSUCCESSFUL && TestPoFxResidencyCalls == 0);

    TestPoFxRegisterStatus = STATUS_INSUFFICIENT_RESOURCES;
    HOST_CHECK(StorPortInitializePoFxPower(HwExt, NULL, (PSTOR_POFX_DEVICE)&PoFxDesc, &D3Cold) ==
               STOR_STATUS_UNSUCCESSFUL);
    HOST_CHECK(Fdo->PoFxHandle == NULL && TestPoFxStartCalls == 0 && D3Cold == TRUE);

    TestPoFxRegisterStatus = STATUS_SUCCESS;
    TestPoFxRegisterCalls = 0;
    HOST_CHECK(StorPortInitializePoFxPower(HwExt, NULL, (PSTOR_POFX_DEVICE)&PoFxDesc, &D3Cold) ==
               STOR_STATUS_SUCCESS);
    HOST_CHECK(TestPoFxRegisterCalls == 1 && TestPoFxRegisteredPdo == Fdo->PhysicalDevice);
    HOST_CHECK(TestPoFxCapturedVersion == PO_FX_VERSION_V2 && TestPoFxCapturedComponentCount == 1);
    HOST_CHECK(TestPoFxCapturedIdleCount == 2 && TestPoFxCapturedDeepest == 1);
    HOST_CHECK(memcmp(&TestPoFxCapturedId, &STORPORT_POFX_ADAPTER_GUID, sizeof(GUID)) == 0);
    HOST_CHECK(TestPoFxCapturedStates[1].TransitionLatency == 1000 &&
               TestPoFxCapturedStates[1].ResidencyRequirement == 5000 &&
               TestPoFxCapturedStates[1].NominalPower == 42);
    HOST_CHECK(Fdo->PoFxHandle == TestPoFxHandle && TestPoFxStartCalls == 1 &&
               TestPoFxStartedHandle == TestPoFxHandle && D3Cold == FALSE);

    HOST_CHECK(StorPortInitializePoFxPower(HwExt, NULL, (PSTOR_POFX_DEVICE)&PoFxDesc, &D3Cold) ==
               STOR_STATUS_UNSUCCESSFUL && TestPoFxRegisterCalls == 1);

    HOST_CHECK(TestPoFxActiveCb != NULL && TestPoFxIdleCondCb != NULL && TestPoFxIdleStateCb != NULL);
    TestPoFxIdleCondCb(TestPoFxContext, 0);
    HOST_CHECK(TestPoFxCompleteIdleCondCalls == 1 && TestPoFxLastHandle == TestPoFxHandle &&
               TestPoFxLastComponent == 0);
    TestPoFxIdleStateCb(TestPoFxContext, 0, 1);
    HOST_CHECK(TestPoFxCompleteIdleStateCalls == 1 && TestPoFxLastHandle == TestPoFxHandle &&
               TestPoFxLastComponent == 0);

    HOST_CHECK(StorPortExtendedFunction(ExtFunctionPoFxSetComponentLatency, HwExt, NULL, 0UL, 1234ULL) ==
               STOR_STATUS_SUCCESS && TestPoFxLatencyCalls == 1 &&
               TestPoFxLastHandle == TestPoFxHandle && TestPoFxLastValue == 1234ULL);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionPoFxSetComponentResidency, HwExt, NULL, 0UL, 5678ULL) ==
               STOR_STATUS_SUCCESS && TestPoFxResidencyCalls == 1 &&
               TestPoFxLastHandle == TestPoFxHandle && TestPoFxLastValue == 5678ULL);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionPoFxSetComponentLatency, HwExt, &UnitAddr, 0UL, 1ULL) ==
               STOR_STATUS_NOT_IMPLEMENTED);

    HOST_CHECK(StorPortExtendedFunction(ExtFunctionInitializeRpmb, HwExt, NULL, NULL) ==
               STOR_STATUS_INVALID_PARAMETER);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionInitializeRpmb, NULL, NULL, &DummyCaps) ==
               STOR_STATUS_INVALID_PARAMETER);
    HOST_CHECK(StorPortExtendedFunction(ExtFunctionInitializeRpmb, HwExt, NULL, &DummyCaps) ==
               STOR_STATUS_SUCCESS);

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
    TestPoFxRpmbAndTelemetry(&Fdo, MiniportExt.HwDeviceExtension);
    TestRegistryReadAdapterKey(MiniportExt.HwDeviceExtension);

    return HOST_CHECK_DONE();
}
