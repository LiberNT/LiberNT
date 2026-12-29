/*
 * PROJECT:         LiberNT kernel-mode tests
 * LICENSE:         GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:         Power-setting callback and update tests
 */

#include <kmt_test.h>

#define HEADER_SIZE FIELD_OFFSET(SET_POWER_SETTING_VALUE, Data)
#define LONG_VALUE 65536
#define CALLS 64

typedef struct _CALL
{
    ULONG Value;
    ULONG Length;
    KIRQL Irql;
} CALL;

typedef struct _WATCH
{
    LPCGUID Setting;
    PVOID Handle;
    KSEMAPHORE Called;
    volatile LONG Count;
    LONG Taken;
    BOOLEAN UnregisterItself;
    NTSTATUS UnregisterStatus[2];
    CALL Calls[CALLS];
} WATCH, *PWATCH;

static const GUID OwnSetting = { 0x7b1e3a52, 0x0c4d, 0x4f1e, { 0x9a, 0x10, 0x5d, 0x2f, 0x6c, 0x33, 0x81, 0x07 } };
static const GUID OtherSetting = { 0x7b1e3a52, 0x0c4d, 0x4f1e, { 0x9a, 0x10, 0x5d, 0x2f, 0x6c, 0x33, 0x81, 0x08 } };
static WATCH Watch, Other, Preference;
static PSET_POWER_SETTING_VALUE Buffer;
static SYSTEM_POWER_CONDITION Current, NotCurrent;

static
NTSTATUS
NTAPI
SettingCallback(
    _In_ LPCGUID SettingGuid,
    _In_reads_bytes_(ValueLength) PVOID Value,
    _In_ ULONG ValueLength,
    _Inout_opt_ PVOID Context)
{
    PWATCH Me = Context;
    CALL *Call = &Me->Calls[Me->Count % CALLS];

    ok(RtlCompareMemory(SettingGuid, Me->Setting, sizeof(GUID)) == sizeof(GUID), "Unexpected setting GUID\n");
    Call->Irql = KeGetCurrentIrql();
    Call->Length = ValueLength;
    Call->Value = 0;
    RtlCopyMemory(&Call->Value, Value, min(ValueLength, sizeof(Call->Value)));
    if (Me->UnregisterItself)
    {
        Me->UnregisterItself = FALSE;
        Me->UnregisterStatus[0] = PoUnregisterPowerSettingCallback(Me->Handle);
        Me->UnregisterStatus[1] = PoUnregisterPowerSettingCallback(Me->Handle);
    }
    InterlockedIncrement(&Me->Count);
    KeReleaseSemaphore(&Me->Called, IO_NO_INCREMENT, 1, FALSE);
    return STATUS_SUCCESS;
}

static
NTSTATUS
Register(
    _Out_ PWATCH Me,
    _In_ LPCGUID Setting)
{
    RtlZeroMemory(Me, sizeof(*Me));
    Me->Setting = Setting;
    KeInitializeSemaphore(&Me->Called, 0, MAXLONG);
    return PoRegisterPowerSettingCallback(NULL, Setting, SettingCallback, Me, &Me->Handle);
}

/* Windows 11 calls from a thread of its own, so a call is waited for */
static
CALL *
NextCall(
    _Inout_ PWATCH Me)
{
    KeWaitForSingleObject(&Me->Called, Executive, KernelMode, FALSE, NULL);
    return &Me->Calls[Me->Taken++ % CALLS];
}

static
NTSTATUS
SetBuffer(
    _In_ LPCGUID Setting,
    _In_ ULONG Version,
    _In_ SYSTEM_POWER_CONDITION Condition,
    _In_ ULONG Value,
    _In_ ULONG DataLength,
    _In_ ULONG InputLength)
{
    RtlZeroMemory(Buffer, HEADER_SIZE + LONG_VALUE);
    Buffer->Version = Version;
    Buffer->Guid = *Setting;
    Buffer->PowerCondition = Condition;
    Buffer->DataLength = DataLength;
    RtlCopyMemory(Buffer->Data, &Value, sizeof(Value));
    return ZwPowerInformation(SetPowerSettingValue, Buffer, InputLength, NULL, 0);
}

static
NTSTATUS
Set(
    _In_ LPCGUID Setting,
    _In_ SYSTEM_POWER_CONDITION Condition,
    _In_ ULONG Value)
{
    return SetBuffer(Setting, POWER_SETTING_VALUE_VERSION, Condition, Value, sizeof(Value), HEADER_SIZE + sizeof(Value));
}

/* Sets a value no test uses; every call that comes ahead of it was one too many */
static
VOID
ExpectNoCallBefore(
    _Inout_ PWATCH Me,
    _In_ PCSTR What)
{
    static ULONG Uses;
    ULONG Fence = 10 + Uses++ % 50, Extra = 0;
    NTSTATUS Status;

    Status = Set(Me->Setting, Current, Fence);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    while (NextCall(Me)->Value != Fence)
        Extra++;
    ok(Extra == 0, "%s: told %lu times\n", What, Extra);
}

static
VOID
ExpectCall(
    _Inout_ PWATCH Me,
    _In_ ULONG Value,
    _In_ ULONG Length)
{
    CALL *Call = NextCall(Me);

    ok(Call->Value == Value && Call->Length == Length, "told 0x%lx of %lu bytes, expected 0x%lx of %lu\n",
       Call->Value, Call->Length, Value, Length);
    ok(Call->Irql == PASSIVE_LEVEL, "called at IRQL %u\n", Call->Irql);
}

/* No value stored, no call to wait for */
static
BOOLEAN
SetAndExpectCall(
    _Inout_ PWATCH Me,
    _In_ ULONG Value)
{
    NTSTATUS Status = Set(Me->Setting, Current, Value);

    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return FALSE;
    ExpectCall(Me, Value, sizeof(ULONG));
    return TRUE;
}

static
VOID
TestLengths(
    _Inout_ PWATCH Me)
{
    static const ULONG Lengths[] = { 1, 3, 4, 5, 8, 1024, 1025, 4096, LONG_VALUE };
    ULONG Index, Value;
    NTSTATUS Status;

    for (Index = 0; Index < RTL_NUMBER_OF(Lengths); Index++)
    {
        Value = 200 + Index;
        Status = SetBuffer(Me->Setting, POWER_SETTING_VALUE_VERSION, Current, Value, Lengths[Index], HEADER_SIZE + Lengths[Index]);
        ok(Status == STATUS_SUCCESS, "%lu bytes: 0x%08lx\n", Lengths[Index], Status);
        if (NT_SUCCESS(Status))
            ExpectCall(Me, Value, Lengths[Index]);
    }
}

static
VOID
TestRefused(VOID)
{
    ULONG Length;

    ok_eq_hex(SetBuffer(Watch.Setting, POWER_SETTING_VALUE_VERSION - 1, Current, 90, 4, HEADER_SIZE + 4), STATUS_UNKNOWN_REVISION);
    ok_eq_hex(SetBuffer(Watch.Setting, POWER_SETTING_VALUE_VERSION + 1, Current, 90, 4, HEADER_SIZE + 4), STATUS_UNKNOWN_REVISION);
    ok_eq_hex(SetBuffer(Watch.Setting, POWER_SETTING_VALUE_VERSION, PoConditionMaximum, 90, 4, HEADER_SIZE + 4), STATUS_INVALID_PARAMETER);
    ok_eq_hex(SetBuffer(Watch.Setting, POWER_SETTING_VALUE_VERSION, Current, 90, 0, HEADER_SIZE), STATUS_INVALID_PARAMETER);
    ok_eq_hex(SetBuffer(Watch.Setting, POWER_SETTING_VALUE_VERSION, Current, 90, 5, HEADER_SIZE + 4), STATUS_INVALID_PARAMETER);
    ok_eq_hex(SetBuffer(Watch.Setting, POWER_SETTING_VALUE_VERSION, Current, 90, MAXULONG, HEADER_SIZE + 4), STATUS_INTEGER_OVERFLOW);
    ok_eq_hex(SetBuffer(Watch.Setting, POWER_SETTING_VALUE_VERSION + 1, Current, 90, 5, HEADER_SIZE + 4), STATUS_UNKNOWN_REVISION);
    ok_eq_hex(SetBuffer(Watch.Setting, POWER_SETTING_VALUE_VERSION + 1, Current, 90, 4, HEADER_SIZE), STATUS_UNKNOWN_REVISION);
    ok_eq_hex(SetBuffer(Watch.Setting, POWER_SETTING_VALUE_VERSION, Current, 90, 0, HEADER_SIZE + 4), STATUS_INVALID_PARAMETER);
    for (Length = 0; Length <= HEADER_SIZE; Length += sizeof(ULONG))
        ok_eq_hex(SetBuffer(Watch.Setting, POWER_SETTING_VALUE_VERSION, Current, 90, 4, Length), STATUS_INVALID_PARAMETER);
    ok_eq_hex(ZwPowerInformation(SetPowerSettingValue, NULL, 0, NULL, 0), STATUS_INVALID_PARAMETER);
    ExpectNoCallBefore(&Watch, "refused values");
}

static
VOID
TestPowerSource(
    _In_ BOOLEAN AcOnLine)
{
    SYSTEM_BATTERY_STATE State;
    NTSTATUS Status;

    /* A caller cannot change the power source: the value is stored like any other */
    ok_eq_hex(Set(&GUID_ACDC_POWER_SOURCE, NotCurrent, NotCurrent), STATUS_SUCCESS);
    ok_eq_hex(ZwPowerInformation(SystemBatteryState, NULL, 0, &State, sizeof(State)), STATUS_SUCCESS);
    ok_eq_uint(State.AcOnLine, AcOnLine);
    ok_eq_hex(Set(&GUID_ACDC_POWER_SOURCE, Current, Current), STATUS_SUCCESS);
    ExpectNoCallBefore(&Watch, "the power source set by a caller");

    Status = Register(&Other, &GUID_ACDC_POWER_SOURCE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    ExpectCall(&Other, Current, sizeof(ULONG));
    if (SetAndExpectCall(&Other, 5))
        SetAndExpectCall(&Other, Current);
    ok_eq_hex(PoUnregisterPowerSettingCallback(Other.Handle), STATUS_SUCCESS);
}

static
VOID
TestUnregister(VOID)
{
    NTSTATUS Status;

    Status = Set(&OtherSetting, Current, 90);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = Register(&Other, &OtherSetting);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    ExpectCall(&Other, 90, sizeof(ULONG));
    ok_eq_hex(PoUnregisterPowerSettingCallback(Other.Handle), STATUS_SUCCESS);
    ok_eq_hex(PoUnregisterPowerSettingCallback(Other.Handle), STATUS_INVALID_PARAMETER);
    ok_eq_hex(PoUnregisterPowerSettingCallback(NULL), STATUS_INVALID_PARAMETER);
    ok_eq_hex(Set(&OtherSetting, Current, 91), STATUS_SUCCESS);
    ExpectNoCallBefore(&Watch, "another setting");
    ok_eq_long(Other.Count, 1);

    Status = Register(&Other, &OtherSetting);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    (VOID)NextCall(&Other);
    ok_eq_ulong(Other.Calls[0].Value, 91);

    Other.UnregisterItself = TRUE;
    SetAndExpectCall(&Other, 92);
    ok_eq_hex(Other.UnregisterStatus[0], STATUS_SUCCESS);
    ok_eq_hex(Other.UnregisterStatus[1], STATUS_INVALID_PARAMETER);
    ok_eq_hex(PoUnregisterPowerSettingCallback(Other.Handle), STATUS_INVALID_PARAMETER);
    ok_eq_hex(Set(&OtherSetting, Current, 93), STATUS_SUCCESS);
    ExpectNoCallBefore(&Watch, "a callback that unregistered itself");
    ok_eq_long(Other.Count, 2);
}

/* A setting the system knows is not checked either */
static
VOID
TestPreference(VOID)
{
    ULONG Original;
    ULONG High;
    NTSTATUS Status;
    CALL *Call;

    Status = Register(&Preference, &GUID_PROCESSOR_PERF_ENERGY_PERFORMANCE_PREFERENCE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Call = NextCall(&Preference);
    Original = Call->Value;
    ok_eq_ulong(Call->Length, sizeof(ULONG));
    ok(Original <= 100, "Initial EPP value %lu exceeds 100\n", Original);
    ok_eq_uint(Call->Irql, PASSIVE_LEVEL);
    High = (Original == 101) ? 102 : 101;
    SetAndExpectCall(&Preference, High);
    if (Preference.Count == 2)
        SetAndExpectCall(&Preference, Original);
    ok_eq_hex(PoUnregisterPowerSettingCallback(Preference.Handle), STATUS_SUCCESS);
}

START_TEST(PoPowerSettings)
{
    SYSTEM_BATTERY_STATE State;
    NTSTATUS Status;

    Status = ZwPowerInformation(SystemBatteryState, NULL, 0, &State, sizeof(State));
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Current = State.AcOnLine ? PoAc : PoDc;
    NotCurrent = State.AcOnLine ? PoDc : PoAc;

    Buffer = ExAllocatePoolWithTag(NonPagedPool, HEADER_SIZE + LONG_VALUE, 'SPmK');
    if (skip(Buffer != NULL, "No memory\n"))
        return;

    TestPreference();

    /* Known values first, whatever an earlier run left */
    Status = Set(&OwnSetting, Current, 1);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = Register(&Watch, &OwnSetting);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, 'SPmK');
        return;
    }
    ok(Watch.Handle != NULL, "Registration handle is NULL\n");
    ExpectCall(&Watch, 1, sizeof(ULONG));

    SetAndExpectCall(&Watch, 70);
    ok_eq_hex(Set(Watch.Setting, Current, 70), STATUS_SUCCESS);
    ExpectNoCallBefore(&Watch, "a value that did not change");
    ok_eq_hex(Set(Watch.Setting, NotCurrent, 72), STATUS_SUCCESS);
    ExpectNoCallBefore(&Watch, "a value for the other power source");
    Status = SetBuffer(Watch.Setting, POWER_SETTING_VALUE_VERSION, Current, 73, sizeof(ULONG), HEADER_SIZE + 100);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ExpectCall(&Watch, 73, sizeof(ULONG));
    TestLengths(&Watch);
    TestRefused();
    TestPowerSource(State.AcOnLine);
    TestUnregister();

    ok_eq_hex(PoUnregisterPowerSettingCallback(Watch.Handle), STATUS_SUCCESS);
    ExFreePoolWithTag(Buffer, 'SPmK');

#ifdef KMT_PERSISTENT_POWER_TESTS
    RtlZeroMemory(&Watch, sizeof(Watch));
    Watch.Setting = &OwnSetting;
    KeInitializeSemaphore(&Watch.Called, 0, MAXLONG);
    ok_eq_hex(PoRegisterPowerSettingCallback(KmtDriverObject->DeviceObject, Watch.Setting, SettingCallback, &Watch, NULL), STATUS_SUCCESS);
    ok_eq_ulong(NextCall(&Watch)->Length, sizeof(ULONG));
    trace("The no-handle callback remains registered; do not unload kmtest_drv\n");
#else
    skip(1, "Enable KMT_PERSISTENT_POWER_TESTS to exercise no-handle registration\n");
#endif
}
