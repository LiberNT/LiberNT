/*
 * PROJECT:         LiberNT kernel-mode tests
 * LICENSE:         GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:         Power-setting callback and update tests
 */

#include <kmt_test.h>

#define HEADER_SIZE FIELD_OFFSET(SET_POWER_SETTING_VALUE, Data)
#define LONG_VALUE 65536
#define CALLS 64
#define LIMIT_MS 10000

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
static const GUID BeforeSetting = { 0x7b1e3a52, 0x0c4d, 0x4f1e, { 0x9a, 0x10, 0x5d, 0x2f, 0x6c, 0x33, 0x81, 0x0d } };
static const GUID AfterSetting = { 0x7b1e3a52, 0x0c4d, 0x4f1e, { 0x9a, 0x10, 0x5d, 0x2f, 0x6c, 0x33, 0x81, 0x0b } };
static const GUID HoldSetting = { 0x7b1e3a52, 0x0c4d, 0x4f1e, { 0x9a, 0x10, 0x5d, 0x2f, 0x6c, 0x33, 0x81, 0x0c } };
static WATCH Watch, Other, Preference, Holder, Before, After;
static KEVENT Entered, LetGo;
static volatile LONG HoldNext;
static PSET_POWER_SETTING_VALUE Buffer;
static SYSTEM_POWER_CONDITION Current, NotCurrent;

/* A limit only turns a hang into a failure, no result depends on it */
static
BOOLEAN
WaitFor(
    _In_ PVOID Object)
{
    LARGE_INTEGER Limit;

    Limit.QuadPart = -10000LL * LIMIT_MS;
    return KeWaitForSingleObject(Object, Executive, KernelMode, FALSE, &Limit) == STATUS_SUCCESS;
}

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
    if (Me == &Holder && InterlockedExchange(&HoldNext, FALSE))
    {
        KeSetEvent(&Entered, IO_NO_INCREMENT, FALSE);
        ok(WaitFor(&LetGo), "the held call was not let go\n");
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
    if (!WaitFor(&Me->Called))
    {
        ok(FALSE, "no call came\n");
        return NULL;
    }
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

/* Keeps the calls in one that is under way. What is asked for from here on is told once ExpectCalls lets go */
static
BOOLEAN
HoldCalls(VOID)
{
    NTSTATUS Status;
    BOOLEAN Held = FALSE;

    KeClearEvent(&Entered);
    KeClearEvent(&LetGo);
    InterlockedExchange(&HoldNext, TRUE);
    Status = Set(&HoldSetting, Current, 2 + Holder.Count);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        Held = WaitFor(&Entered);
    ok(Held, "the calls are not held\n");
    if (!Held)
        return FALSE;

    Status = Set(&BeforeSetting, Current, 2 + Before.Count);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        KeSetEvent(&LetGo, IO_NO_INCREMENT, FALSE);
    return NT_SUCCESS(Status);
}

/*
 * The calls come one after another, but LiberNT and Windows 11 order them differently. One marker was asked for and
 * registered before everything under test and the other one after it, so either order has told it all when both came.
 */
static
VOID
ExpectCalls(
    _Inout_ PWATCH Me,
    _In_ LONG Expected,
    _In_ PCSTR What)
{
    NTSTATUS Status;
    LONG Count;

    Status = Register(&After, &AfterSetting);
    KeSetEvent(&LetGo, IO_NO_INCREMENT, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NextCall(&Before) != NULL && NT_SUCCESS(Status) && NextCall(&After) != NULL)
    {
        Count = Me->Count - Me->Taken;
        ok(Count == Expected, "%s: told %ld times, expected %ld\n", What, Count, Expected);
        while (Me->Taken != Me->Count && NextCall(Me) != NULL);
    }
    if (NT_SUCCESS(Status))
        ok_eq_hex(PoUnregisterPowerSettingCallback(After.Handle), STATUS_SUCCESS);
}

static
VOID
ExpectCall(
    _Inout_ PWATCH Me,
    _In_ ULONG Value,
    _In_ ULONG Length)
{
    CALL *Call = NextCall(Me);

    if (Call == NULL)
        return;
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

    if (!HoldCalls())
        return;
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
    ExpectCalls(&Watch, 0, "refused values");
}

static
VOID
TestPowerSource(
    _In_ BOOLEAN AcOnLine)
{
    SYSTEM_BATTERY_STATE State;

    if (!HoldCalls())
        return;
    /* A caller cannot change the power source: the value is stored like any other */
    ok_eq_hex(Set(&GUID_ACDC_POWER_SOURCE, NotCurrent, NotCurrent), STATUS_SUCCESS);
    ok_eq_hex(ZwPowerInformation(SystemBatteryState, NULL, 0, &State, sizeof(State)), STATUS_SUCCESS);
    ok_eq_uint(State.AcOnLine, AcOnLine);
    ok_eq_hex(Set(&GUID_ACDC_POWER_SOURCE, Current, Current), STATUS_SUCCESS);
    ExpectCalls(&Watch, 0, "the power source set by a caller");
}

static
VOID
TestPowerSourceValue(VOID)
{
    NTSTATUS Status;

    Status = Register(&Other, &GUID_ACDC_POWER_SOURCE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    ExpectCall(&Other, Current, sizeof(ULONG));
    if (SetAndExpectCall(&Other, 5))
        SetAndExpectCall(&Other, Current);
    ok_eq_hex(PoUnregisterPowerSettingCallback(Other.Handle), STATUS_SUCCESS);
}

/* Registers for the value stored last and takes the first call */
static
BOOLEAN
RegisterOther(
    _In_ ULONG Value)
{
    NTSTATUS Status;

    Status = Set(&OtherSetting, Current, Value);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Status = Register(&Other, &OtherSetting);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return FALSE;
    ExpectCall(&Other, Value, sizeof(ULONG));
    return TRUE;
}

static
VOID
TestUnregister(VOID)
{
    if (!RegisterOther(90))
        return;
    ok_eq_hex(PoUnregisterPowerSettingCallback(Other.Handle), STATUS_SUCCESS);
    ok_eq_hex(PoUnregisterPowerSettingCallback(Other.Handle), STATUS_INVALID_PARAMETER);
    ok_eq_hex(PoUnregisterPowerSettingCallback(NULL), STATUS_INVALID_PARAMETER);
    if (!HoldCalls())
        return;
    ok_eq_hex(Set(&OtherSetting, Current, 91), STATUS_SUCCESS);
    ExpectCalls(&Other, 0, "an unregistered callback");

    if (!RegisterOther(92))
        return;
    Other.UnregisterItself = TRUE;
    SetAndExpectCall(&Other, 93);
    ok_eq_hex(Other.UnregisterStatus[0], STATUS_SUCCESS);
    ok_eq_hex(Other.UnregisterStatus[1], STATUS_INVALID_PARAMETER);
    ok_eq_hex(PoUnregisterPowerSettingCallback(Other.Handle), STATUS_INVALID_PARAMETER);
    if (!HoldCalls())
        return;
    ok_eq_hex(Set(&OtherSetting, Current, 94), STATUS_SUCCESS);
    ExpectCalls(&Other, 0, "a callback that unregistered itself");
}

/* The documentation allows both calls at PASSIVE_LEVEL only, Windows 11 takes them at APC_LEVEL as well */
static
VOID
TestApcLevel(VOID)
{
    NTSTATUS Status, UnregisterStatus = STATUS_UNSUCCESSFUL;
    LONG Count;
    KIRQL OldIrql;

    KeRaiseIrql(APC_LEVEL, &OldIrql);
    Status = Register(&Other, &OwnSetting);
    if (NT_SUCCESS(Status))
        UnregisterStatus = PoUnregisterPowerSettingCallback(Other.Handle);
    Count = Other.Count;
    KeLowerIrql(OldIrql);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(UnregisterStatus, STATUS_SUCCESS);
    ok(Count == 0 || Count == 1, "called %ld times\n", Count);
    if (!NT_SUCCESS(UnregisterStatus))
        return;
    ok_eq_hex(PoUnregisterPowerSettingCallback(Other.Handle), STATUS_INVALID_PARAMETER);
    if (HoldCalls())
        ExpectCalls(&Other, Count, "a callback unregistered at APC_LEVEL");
}

static
VOID
TestValue(
    _In_ SYSTEM_POWER_CONDITION Condition,
    _In_ ULONG Value,
    _In_ LONG Expected,
    _In_ PCSTR What)
{
    if (!HoldCalls())
        return;
    ok_eq_hex(Set(Watch.Setting, Condition, Value), STATUS_SUCCESS);
    ExpectCalls(&Watch, Expected, What);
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
    if (Call == NULL)
    {
        ok_eq_hex(PoUnregisterPowerSettingCallback(Preference.Handle), STATUS_SUCCESS);
        return;
    }
    Original = Call->Value;
    ok_eq_ulong(Call->Length, sizeof(ULONG));
    ok(Original <= 100, "Initial EPP value %lu exceeds 100\n", Original);
    ok_eq_uint(Call->Irql, PASSIVE_LEVEL);
    High = (Original == 101) ? 102 : 101;
    if (SetAndExpectCall(&Preference, High))
        SetAndExpectCall(&Preference, Original);
    ok_eq_hex(PoUnregisterPowerSettingCallback(Preference.Handle), STATUS_SUCCESS);
}

/* A known value first, whatever an earlier run left */
static
BOOLEAN
Start(
    _Out_ PWATCH Me,
    _In_ LPCGUID Setting)
{
    NTSTATUS Status;

    Status = Set(Setting, Current, 1);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Status = Register(Me, Setting);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return FALSE;
    ok(Me->Handle != NULL, "Registration handle is NULL\n");
    ExpectCall(Me, 1, sizeof(ULONG));
    return TRUE;
}

static
VOID
TestCalls(
    _In_ BOOLEAN AcOnLine)
{
    NTSTATUS Status;

    /* Without the first of these the markers prove nothing */
    TestValue(Current, 70, 1, "a changed value");
    TestValue(Current, 70, 0, "a value that did not change");
    TestValue(NotCurrent, 72, 0, "a value for the other power source");
    TestValue(Current, 71, 1, "another changed value");
    TestRefused();
    TestPowerSource(AcOnLine);
    TestUnregister();
    Status = SetBuffer(Watch.Setting, POWER_SETTING_VALUE_VERSION, Current, 73, sizeof(ULONG), HEADER_SIZE + 100);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ExpectCall(&Watch, 73, sizeof(ULONG));
    TestLengths(&Watch);
    TestPowerSourceValue();
    TestApcLevel();
}

START_TEST(PoPowerSettings)
{
    PWATCH Watches[] = { &Holder, &Before, &Watch };
    LPCGUID Settings[] = { &HoldSetting, &BeforeSetting, &OwnSetting };
    ULONG Started = 0;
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

    KeInitializeEvent(&Entered, NotificationEvent, FALSE);
    KeInitializeEvent(&LetGo, NotificationEvent, FALSE);
    InterlockedExchange(&HoldNext, FALSE);
    TestPreference();

    Status = Set(&AfterSetting, Current, 1);
    ok_eq_hex(Status, STATUS_SUCCESS);
    while (NT_SUCCESS(Status) && Started < RTL_NUMBER_OF(Watches) && Start(Watches[Started], Settings[Started]))
        Started++;
    if (Started == RTL_NUMBER_OF(Watches))
        TestCalls(State.AcOnLine);
    while (Started != 0)
        ok_eq_hex(PoUnregisterPowerSettingCallback(Watches[--Started]->Handle), STATUS_SUCCESS);
    ExFreePoolWithTag(Buffer, 'SPmK');

#ifdef KMT_PERSISTENT_POWER_TESTS
    RtlZeroMemory(&Watch, sizeof(Watch));
    Watch.Setting = &OwnSetting;
    KeInitializeSemaphore(&Watch.Called, 0, MAXLONG);
    ok_eq_hex(PoRegisterPowerSettingCallback(KmtDriverObject->DeviceObject, Watch.Setting, SettingCallback, &Watch, NULL), STATUS_SUCCESS);
    (VOID)NextCall(&Watch);
    trace("The no-handle callback remains registered; do not unload kmtest_drv\n");
#else
    skip(1, "Enable KMT_PERSISTENT_POWER_TESTS to exercise no-handle registration\n");
#endif
}
