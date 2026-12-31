/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Input and display requirements switch the display on whenever they come, also while a driver holds the change up
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define INITGUID
#include <ntoskrnl.h>

static ULONG HostSmaller(ULONG First, ULONG Second);

#undef min
#define min(First, Second) HostSmaller(First, Second)
#include "ntos/po/standby.c"
#include "ntos/po/podevice.c"
#include <hostrt.h>

#define TIMEOUT 60

typedef enum { NoActivity, DisplayRequired, UserInput, KeptOn } ACTIVITY;

PKWIN32_POWEREVENT_CALLOUT PopEventCallout;
static ACTIVITY WhileJudging;
static ACTIVITY WhileHeld;
static ULONG HeldSeconds;
static ULONG Published;
static ULONG Start;
static ULONG Reports;
static PVOID KeepOn;

static VOID Act(ACTIVITY Activity);
static VOID SetTime(ULONG Seconds);
static VOID CheckHeld(VOID);

PVOID NTAPI RtlPcToFileHeader(PVOID PcValue, PVOID *BaseOfImage) { Reports++; *BaseOfImage = NULL; return NULL; }
BOOLEAN NTAPI PopEnterConsoleSession(PVOID *Session, PKAPC_STATE ApcState) { return FALSE; }
VOID NTAPI PopLeaveConsoleSession(PVOID Session, PKAPC_STATE ApcState) { }
BOOLEAN NTAPI PopLockConsoleOnWake(VOID) { return FALSE; }
VOID PopSleepCallWin32(POWERSTATETASK Task, POWER_ACTION SystemAction, SYSTEM_POWER_STATE SystemState, ULONG Flags) { }

VOID NTAPI PopWaitForSettingCalls(VOID) { }
ULONG NTAPI PopGetVideoTimeout(VOID) { return TIMEOUT; }

NTSTATUS NTAPI PopSetPowerSettingValue(LPCGUID Guid, SYSTEM_POWER_CONDITION Condition, PVOID Value, ULONG Length)
{
    HOST_CHECK(Length == sizeof(ULONG) && Condition < PoConditionMaximum);
    if (IsEqualGUID(Guid, &GUID_CONSOLE_DISPLAY_STATE))
        Published = *(PULONG)Value;
    if (HeldSeconds != 0 && *(PULONG)Value == PowerMonitorOff)
        CheckHeld();
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PoRegisterPowerSettingCallback(PDEVICE_OBJECT DeviceObject, LPCGUID Guid, PPOWER_SETTING_CALLBACK Callback, PVOID Context, PVOID *Handle)
{
    HOST_CHECK(Callback == PopVideoTimeoutChanged);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Object == &PopDisplayLock && Timeout == NULL && PopDisplayLock.OwnerThread == NULL);
    PopDisplayLock.OwnerThread = KeGetCurrentThread();
    return STATUS_SUCCESS;
}

LONG NTAPI KeReleaseMutex(PKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK(Mutex == &PopDisplayLock && Mutex->OwnerThread == KeGetCurrentThread());
    Mutex->OwnerThread = NULL;
    return 0;
}

static VOID Act(ACTIVITY Activity)
{
    if (Activity == KeptOn)
        KeepOn = PoRegisterSystemState(NULL, ES_DISPLAY_REQUIRED | ES_CONTINUOUS);
    else if (Activity != NoActivity)
        PoSetSystemState(Activity == UserInput ? ES_USER_PRESENT : ES_DISPLAY_REQUIRED);
}

/* A driver keeps its callback for a while, and win32k does not know yet that the display goes off */
static VOID CheckHeld(VOID)
{
    ULONG Seconds = HeldSeconds;

    HeldSeconds = 0;
#ifdef POP_DISPLAY_CHANGE_SLOW_MS
    PopNoteDisplayCallback(CheckHeld);
    HOST_CHECK(PopDisplayCallback == CheckHeld);
    Reports = 0;
#endif
    Act(WhileHeld);
    HOST_CHECK_MSG(PopGetDisplayState() == (WhileHeld == NoActivity ? PowerMonitorOff : PowerMonitorOn), "activity %u during the change asked for nothing", (unsigned)WhileHeld);
    HOST_CHECK(PopDisplayState == PowerMonitorOff);
#ifdef POP_DISPLAY_CHANGE_SLOW_MS
    PopCheckDisplayChange();
    HOST_CHECK(Reports == 0);
#endif
    SetTime(Start + TIMEOUT + 1 + Seconds);
#ifdef POP_DISPLAY_CHANGE_SLOW_MS
    PopCheckDisplayChange();
    PopCheckDisplayChange();
    HOST_CHECK_MSG(Reports == (Seconds * 1000 >= POP_DISPLAY_CHANGE_SLOW_MS), "a change held for %u s is reported %u times", (unsigned)Seconds, (unsigned)Reports);
    PopNoteDisplayCallback(NULL);
    HOST_CHECK(PopDisplayCallback == NULL);
#endif
}

static ULONG HostSmaller(ULONG First, ULONG Second)
{
    ACTIVITY Activity = WhileJudging;

    WhileJudging = NoActivity;
    Act(Activity);
    return First < Second ? First : Second;
}

static VOID SetTime(ULONG Seconds)
{
    ULONG64 Ticks = Seconds * 10000000ULL / KeQueryTimeIncrement() + 1;

    SharedUserData->TickCount.High2Time = (LONG)(Ticks >> 32);
    SharedUserData->TickCount.LowPart = (ULONG)Ticks;
    SharedUserData->TickCount.High1Time = (LONG)(Ticks >> 32);
#ifdef _M_ARM64
    KeTickCount = SharedUserData->TickCount;
#endif
}

static VOID Begin(VOID)
{
    Start += 1000;
    SetTime(Start);
    SharedUserData->LastSystemRITEventTickCount = PopTickMilliseconds();
    Act(DisplayRequired);
    PopRequestDisplayState(PowerMonitorOn);
    HostRunWorkItems();
    HOST_CHECK(PopDisplayState == PowerMonitorOn);
}

static VOID CheckAt(ULONG Seconds, ULONG Expected, PCSTR What)
{
    SetTime(Seconds);
    PopCheckDisplayIdle();
    HostRunWorkItems();
    HOST_CHECK_MSG(PopDisplayState == Expected && Published == Expected, "%s: display state %u, published %u, not %u",
                   What, (unsigned)PopDisplayState, (unsigned)Published, (unsigned)Expected);
}

int main(void)
{
    ACTIVITY Activity;
    ULONG Seconds;

    SharedUserData->TickCountMultiplier = (ULONG)((ULONG64)KeQueryTimeIncrement() * (1 << 24) / 10000);
    PopInitializeDevicePower();
    PopInitializeStandby();

    Begin();
    CheckAt(Start + TIMEOUT - 2, PowerMonitorOn, "before the timeout");
    CheckAt(Start + TIMEOUT + 1, PowerMonitorOff, "after the timeout");
    Act(DisplayRequired);
    HostRunWorkItems();
    HOST_CHECK_MSG(PopDisplayState == PowerMonitorOn, "a display requirement leaves the display off");
    CheckAt(Start + 2 * TIMEOUT - 1, PowerMonitorOn, "the requirement did not restart the idle time");
    CheckAt(Start + 2 * TIMEOUT + 2, PowerMonitorOff, "the display stays on for good");

    for (Activity = DisplayRequired; Activity <= UserInput; Activity++)
    {
        /* Just before the idle time is over */
        Begin();
        SetTime(Start + TIMEOUT - 1);
        Act(Activity);
        CheckAt(Start + TIMEOUT + 5, PowerMonitorOn, "activity just before the timeout");
        CheckAt(Start + 2 * TIMEOUT + 5, PowerMonitorOff, "a second timeout");

        /* After the idle time was read, before the display is switched off */
        Begin();
        WhileJudging = Activity;
        CheckAt(Start + TIMEOUT + 1, PowerMonitorOn, Activity == UserInput ? "input while the idle time is judged" : "a requirement while the idle time is judged");
        HOST_CHECK(WhileJudging == NoActivity);
        CheckAt(Start + 2 * TIMEOUT + 5, PowerMonitorOff, "a timeout after that");

        /* Off and on again before the worker runs, then once more */
        Begin();
        PopRequestDisplayState(PowerMonitorOff);
        HostRunWorkItems();
        Act(Activity);
        PopRequestDisplayState(PowerMonitorOff);
        HostRunWorkItems();
        HOST_CHECK(PopDisplayState == PowerMonitorOff);
        Act(Activity);
        HostRunWorkItems();
        HOST_CHECK_MSG(PopDisplayState == PowerMonitorOn, "activity %u is ignored after an earlier wake was taken back", (unsigned)Activity);
    }

    Begin();
    WhileJudging = KeptOn;
    CheckAt(Start + TIMEOUT + 1, PowerMonitorOn, "a standing requirement while the idle time is judged");
    PoUnregisterSystemState(KeepOn);
    CheckAt(Start + 3 * TIMEOUT, PowerMonitorOff, "after the standing requirement");

    /* The display comes back as soon as the driver lets go, and not before */
    for (Activity = NoActivity; Activity <= UserInput; Activity++)
    {
        for (Seconds = 1; Seconds <= 100; Seconds += 33)
        {
            Begin();
            WhileHeld = Activity;
            HeldSeconds = Seconds;
            CheckAt(Start + TIMEOUT + 1, Activity == NoActivity ? PowerMonitorOff : PowerMonitorOn, "a driver holds the change up");
            HOST_CHECK(HeldSeconds == 0);
        }
    }

    /* A change that is over is not reported as slow */
    PopDisplayCallback = CheckHeld;
    Reports = 0;
    SetTime(Start + 1000);
    PopCheckDisplayChange();
    HOST_CHECK_MSG(Reports == 0, "a change that is over is reported as still running");
    PopDisplayCallback = NULL;

    /* The worker that makes the calls doesn't own the change of the display */
    HOST_CHECK(PopDisplayLock.OwnerThread != KeGetCurrentThread());
    PopNoteDisplayCallback(CheckHeld);
    HOST_CHECK(PopDisplayCallback == CheckHeld);
    PopNoteDisplayCallback(NULL);
    HOST_CHECK(PopDisplayCallback == NULL);
    return HOST_CHECK_DONE();
}
