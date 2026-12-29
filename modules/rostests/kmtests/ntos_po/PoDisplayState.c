/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The console display state, the platform information and the display idle timeout
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef struct _DISPLAY_SETTING_WATCH
{
    KEVENT Matched;
    KEVENT Called;
    volatile LONG Count;
    volatile LONG Value;
    volatile LONG Expected;
} DISPLAY_SETTING_WATCH, *PDISPLAY_SETTING_WATCH;

typedef struct _ULONG_SETTING_BUFFER
{
    ULONG Version;
    GUID Guid;
    SYSTEM_POWER_CONDITION PowerCondition;
    ULONG DataLength;
    ULONG Value;
} ULONG_SETTING_BUFFER;

C_ASSERT(FIELD_OFFSET(ULONG_SETTING_BUFFER, Value) == FIELD_OFFSET(SET_POWER_SETTING_VALUE, Data));

static DISPLAY_SETTING_WATCH DisplayWatch;
static DISPLAY_SETTING_WATCH MonitorWatch;
static DISPLAY_SETTING_WATCH TimeoutWatch;
static DISPLAY_SETTING_WATCH LaterWatch;

static
NTSTATUS
NTAPI
SettingCallback(
    _In_ LPCGUID SettingGuid,
    _In_reads_bytes_(ValueLength) PVOID Value,
    _In_ ULONG ValueLength,
    _Inout_opt_ PVOID Context)
{
    PDISPLAY_SETTING_WATCH Watch = Context;

    UNREFERENCED_PARAMETER(SettingGuid);

    if (Watch == NULL || Value == NULL || ValueLength != sizeof(ULONG))
        return STATUS_SUCCESS;

    InterlockedExchange(&Watch->Value, *(PLONG)Value);
    InterlockedIncrement(&Watch->Count);
    KeSetEvent(&Watch->Called, IO_NO_INCREMENT, FALSE);
    if (*(PLONG)Value == InterlockedCompareExchange(&Watch->Expected, 0, 0))
        KeSetEvent(&Watch->Matched, IO_NO_INCREMENT, FALSE);

    return STATUS_SUCCESS;
}

static
PVOID
Register(
    _In_ LPCGUID Setting,
    _Out_ PDISPLAY_SETTING_WATCH Context)
{
    PVOID Handle = NULL;
    NTSTATUS Status;

    KeInitializeEvent(&Context->Matched, NotificationEvent, FALSE);
    KeInitializeEvent(&Context->Called, NotificationEvent, FALSE);
    Context->Count = 0;
    Context->Value = -1;
    Context->Expected = -1;

    Status = PoRegisterPowerSettingCallback(NULL, Setting, SettingCallback, Context, &Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    return NT_SUCCESS(Status) ? Handle : NULL;
}

/* Only for a setting that has a value: without one there is no first call */
static
PVOID
Watch(
    _In_ LPCGUID Setting,
    _Out_ PDISPLAY_SETTING_WATCH Context)
{
    PVOID Handle = Register(Setting, Context);

    if (Handle != NULL)
        KeWaitForSingleObject(&Context->Called, Executive, KernelMode, FALSE, NULL);
    return Handle;
}

static
VOID
Unwatch(
    _In_opt_ PVOID Handle)
{
    if (Handle != NULL)
        ok_eq_hex(PoUnregisterPowerSettingCallback(Handle), STATUS_SUCCESS);
}

static
BOOLEAN
WaitForValue(
    _Inout_ PDISPLAY_SETTING_WATCH Context,
    _In_ LONG Expected,
    _In_ LONG Milliseconds)
{
    LARGE_INTEGER Timeout;

    KeClearEvent(&Context->Matched);
    InterlockedExchange(&Context->Expected, Expected);
    if (InterlockedCompareExchange(&Context->Value, 0, 0) == Expected)
        return TRUE;

    Timeout.QuadPart = -10000LL * Milliseconds;
    return KeWaitForSingleObject(&Context->Matched, Executive, KernelMode, FALSE, &Timeout) == STATUS_SUCCESS;
}

static
NTSTATUS
SetDisplayState(
    _In_reads_bytes_opt_(Length) PVOID Input,
    _In_ ULONG Length)
{
    return ZwPowerInformation(SessionDisplayState, Input, Length, NULL, 0);
}

static
NTSTATUS
SetVideoTimeout(
    _In_ SYSTEM_POWER_CONDITION Condition,
    _In_ ULONG Seconds)
{
    ULONG_SETTING_BUFFER Setting;

    RtlZeroMemory(&Setting, sizeof(Setting));
    Setting.Version = POWER_SETTING_VALUE_VERSION;
    Setting.Guid = GUID_VIDEO_POWERDOWN_TIMEOUT;
    Setting.PowerCondition = Condition;
    Setting.DataLength = sizeof(ULONG);
    Setting.Value = Seconds;
    return ZwPowerInformation(SetPowerSettingValue, &Setting, sizeof(Setting), NULL, 0);
}

static
VOID
TestPlatformInformation(VOID)
{
    SYSTEM_POWER_CAPABILITIES Capabilities;
    POWER_PLATFORM_INFORMATION Information;
    ULONG Input = 0;
    NTSTATUS Status;

    RtlZeroMemory(&Capabilities, sizeof(Capabilities));
    Status = ZwPowerInformation(SystemPowerCapabilities, NULL, 0, &Capabilities, sizeof(Capabilities));
    ok_eq_hex(Status, STATUS_SUCCESS);

    Information.AoAc = 0xCC;
    Status = ZwPowerInformation(PlatformInformation, NULL, 0, &Information, sizeof(Information));
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_uint(Information.AoAc, Capabilities.AoAc);

    Status = ZwPowerInformation(PlatformInformation, &Input, sizeof(Input), &Information, sizeof(Information));
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Status = ZwPowerInformation(PlatformInformation, NULL, 0, NULL, 0);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Status = ZwPowerInformation(PlatformInformation, NULL, 0, &Information, 0);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
}

static
VOID
TestDisplayStateRequests(VOID)
{
    ULONG Large[2] = { PowerMonitorOn, 0 };
    ULONG State;
    NTSTATUS Status;

    Status = SetDisplayState(NULL, sizeof(ULONG));
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    State = PowerMonitorOn;
    Status = SetDisplayState(&State, sizeof(USHORT));
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Status = SetDisplayState(Large, sizeof(Large));
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    State = PowerMonitorDim + 1;
    Status = SetDisplayState(&State, sizeof(State));
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);

    /* The request of one ULONG is LiberNT's own: Windows 11 takes another, unpublished input here */
    State = PowerMonitorDim;
    Status = SetDisplayState(&State, sizeof(State));
    if (skip(Status != STATUS_INVALID_PARAMETER, "the display state is not requested with one ULONG\n"))
        return;
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ok(WaitForValue(&DisplayWatch, PowerMonitorDim, 2000), "the display was not dimmed, state %ld\n", DisplayWatch.Value);

    State = PowerMonitorOn;
    Status = SetDisplayState(&State, sizeof(State));
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ok(WaitForValue(&DisplayWatch, PowerMonitorOn, 2000), "the display did not come back on, state %ld\n", DisplayWatch.Value);
}

/* The display timeout only turns the screen off: the system keeps running, so the calling desktop application is not paused */
static
VOID
TestCallerNotPaused(VOID)
{
    LARGE_INTEGER Interval;
    ULONG Count = MAXULONG;
    ULONG State = PowerMonitorOn;
    NTSTATUS Status;

    Interval.QuadPart = -10000LL * 100;
    KeDelayExecutionThread(KernelMode, FALSE, &Interval);

    Status = ZwQueryInformationThread(NtCurrentThread(), ThreadSuspendCount, &Count, sizeof(Count), NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Count, 0UL);

    if (NT_SUCCESS(Status) && Count != 0)
    {
        SetDisplayState(&State, sizeof(State));
        ok(WaitForValue(&DisplayWatch, PowerMonitorOn, 2000), "the display did not come back on, state %ld\n", DisplayWatch.Value);
    }
}

START_TEST(PoDisplayStateOff)
{
    SYSTEM_BATTERY_STATE Battery;
    SYSTEM_POWER_CONDITION Condition;
    PVOID DisplayHandle;
    PVOID MonitorHandle;
    PVOID TimeoutHandle;
    ULONG Original;
    NTSTATUS Status;

    TestPlatformInformation();

    RtlZeroMemory(&Battery, sizeof(Battery));
    Status = ZwPowerInformation(SystemBatteryState, NULL, 0, &Battery, sizeof(Battery));
    ok_eq_hex(Status, STATUS_SUCCESS);
    Condition = Battery.AcOnLine ? PoAc : PoDc;

    DisplayHandle = Watch(&GUID_CONSOLE_DISPLAY_STATE, &DisplayWatch);
    MonitorHandle = Watch(&GUID_MONITOR_POWER_ON, &MonitorWatch);
    ok_eq_long(DisplayWatch.Count, 1);
    ok_eq_long(DisplayWatch.Value, PowerMonitorOn);
    ok_eq_long(MonitorWatch.Count, 1);
    ok_eq_long(MonitorWatch.Value, 1);

    TestDisplayStateRequests();

    /* The calls come one after another, so the timeout was told first if it has a value */
    TimeoutHandle = Register(&GUID_VIDEO_POWERDOWN_TIMEOUT, &TimeoutWatch);
    Unwatch(Watch(&GUID_CONSOLE_DISPLAY_STATE, &LaterWatch));
    Original = (TimeoutWatch.Count != 0) ? (ULONG)TimeoutWatch.Value : 0;
    Unwatch(TimeoutHandle);

    /* A suspension of this process stays pending instead of stopping this thread in the waits below */
    KeEnterCriticalRegion();
    Status = SetVideoTimeout(Condition, 1);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok(WaitForValue(&DisplayWatch, PowerMonitorOff, 5000), "the display did not idle out, state %ld\n", DisplayWatch.Value);
        ok(WaitForValue(&MonitorWatch, 0, 5000), "the monitor was not reported off, value %ld\n", MonitorWatch.Value);
        TestCallerNotPaused();
        ok_eq_hex(SetVideoTimeout(Condition, Original), STATUS_SUCCESS);
    }
    KeLeaveCriticalRegion();

    Unwatch(MonitorHandle);
    Unwatch(DisplayHandle);
}

START_TEST(PoDisplayStateOn)
{
    PVOID DisplayHandle;
    ULONG State = PowerMonitorOn;
    BOOLEAN On;

    DisplayHandle = Watch(&GUID_CONSOLE_DISPLAY_STATE, &DisplayWatch);

    On = WaitForValue(&DisplayWatch, PowerMonitorOn, 2000);
    ok(On, "a display requirement did not turn the display on, state %ld\n", DisplayWatch.Value);
    if (!On)
        SetDisplayState(&State, sizeof(State));

    Unwatch(DisplayHandle);
}

/* Runs while the display has idled out and the calling thread holds a display requirement */
START_TEST(PoDisplayStateKeptOff)
{
    PVOID DisplayHandle;
    PVOID Requirement;

    DisplayHandle = Watch(&GUID_CONSOLE_DISPLAY_STATE, &DisplayWatch);
    ok_eq_long(DisplayWatch.Value, PowerMonitorOff);

    ok(!WaitForValue(&DisplayWatch, PowerMonitorOn, 300), "the standing requirement of a program turned the display on\n");

    PoSetSystemState(ES_DISPLAY_REQUIRED);
    ok(!WaitForValue(&DisplayWatch, PowerMonitorOn, 300), "PoSetSystemState turned the display on\n");

    Requirement = PoRegisterSystemState(NULL, ES_CONTINUOUS | ES_DISPLAY_REQUIRED);
    ok(Requirement != NULL, "no display requirement was registered\n");
    ok(!WaitForValue(&DisplayWatch, PowerMonitorOn, 300), "PoRegisterSystemState turned the display on\n");
    if (Requirement != NULL)
        PoUnregisterSystemState(Requirement);

    Unwatch(DisplayHandle);
}

START_TEST(PoSetSystemState)
{
    EXECUTION_STATE Before = 0;
    EXECUTION_STATE After = 0;
    NTSTATUS Status;

    Status = ZwPowerInformation(SystemExecutionState, NULL, 0, &Before, sizeof(Before));
    ok_eq_hex(Status, STATUS_SUCCESS);

    PoSetSystemState(ES_DISPLAY_REQUIRED);

    Status = ZwPowerInformation(SystemExecutionState, NULL, 0, &After, sizeof(After));
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (Before & ES_DISPLAY_REQUIRED)
        skip(FALSE, "the display is already required by someone else\n");
    else
        ok(!(After & ES_DISPLAY_REQUIRED), "a passing display requirement was kept, state 0x%lx\n", After);
}
