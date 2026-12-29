/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Console display state and modern standby
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <libernt/drivers/acpi/acpi.h>
#define NDEBUG
#include <debug.h>

#define POP_FADT_LOW_POWER_S0_IDLE  (1UL << 21)
#define POP_STANDBY_TAG             'bSoP'
#define POP_DISPLAY_CHANGE_SLOW_MS  5000

typedef struct _POP_STANDBY_PROCESS
{
    LIST_ENTRY Link;
    PEPROCESS Process;
} POP_STANDBY_PROCESS, *PPOP_STANDBY_PROCESS;

extern PKWIN32_POWEREVENT_CALLOUT PopEventCallout;

BOOLEAN PopAoAc;
static KMUTEX PopDisplayLock;
static WORK_QUEUE_ITEM PopDisplayWorkItem;
static volatile LONG PopDisplayQueued;
/* The state asked for, and above it a count of the requests, so that one can tell whether another came after it */
#define POP_DISPLAY_STATE_MASK 0xFFUL
#define POP_DISPLAY_REQUEST    0x100UL
static volatile LONG PopDisplayTarget = PowerMonitorOn;
static MONITOR_DISPLAY_STATE PopDisplayState = PowerMonitorOn;
static LIST_ENTRY PopStandbyPausedList;
static volatile LONG PopStandbyRequested;
static BOOLEAN PopStandbyActive;
static KTIMER PopDisplayIdleTimer;
static KDPC PopDisplayIdleDpc;
static WORK_QUEUE_ITEM PopDisplayIdleWorkItem;
static PVOID PopVideoTimeoutWatch;
static volatile LONG PopDisplayIdleQueued;
static volatile LONG PopDisplayActivityTick;
static volatile LONG PopDisplayActivityCount;
static volatile LONG PopDisplayChangeRuns;
static volatile LONG PopDisplayChangeTick;
static volatile PVOID PopDisplayCallback;
static ULONG PopDisplaySlowTick;

static
ULONG
PopTickMilliseconds(VOID)
{
    LARGE_INTEGER TickCount;

    KeQueryTickCount(&TickCount);
    return (ULONG)KiTickCountToMs(TickCount);
}

BOOLEAN
NTAPI
PopDetectAoAc(VOID)
{
    PFADT Fadt;

    if (HalGetCachedAcpiTable == NULL)
        return FALSE;

    Fadt = HalGetCachedAcpiTable(FADT_SIGNATURE, NULL, NULL);
    if (Fadt == NULL || Fadt->Header.Length < RTL_SIZEOF_THROUGH_FIELD(FADT, flags))
        return FALSE;

    return (Fadt->flags & POP_FADT_LOW_POWER_S0_IDLE) != 0;
}

static
BOOLEAN
PopStandbyIsDesktopApplication(
    _In_ PEPROCESS Process)
{
    SID_IDENTIFIER_AUTHORITY NtAuthority = {SECURITY_NT_AUTHORITY};
    PACCESS_TOKEN Token;
    PTOKEN_USER User = NULL;
    PSID Sid;
    BOOLEAN Desktop = FALSE;

    if (Process == PsInitialSystemProcess ||
        Process == PsGetCurrentProcess() ||
        Process->BreakOnTermination ||
        PsGetProcessSessionId(Process) == 0 ||
        PsGetProcessExitProcessCalled(Process))
    {
        return FALSE;
    }

    Token = PsReferencePrimaryToken(Process);
    if (Token == NULL)
        return FALSE;

    if (NT_SUCCESS(SeQueryInformationToken(Token, TokenUser, (PVOID *)&User)))
    {
        Sid = User->User.Sid;
        Desktop = RtlValidSid(Sid) &&
                  RtlEqualMemory(RtlIdentifierAuthoritySid(Sid), &NtAuthority, sizeof(NtAuthority)) &&
                  *RtlSubAuthorityCountSid(Sid) >= 1 &&
                  *RtlSubAuthoritySid(Sid, 0) == SECURITY_NT_NON_UNIQUE;
        ExFreePool(User);
    }

    PsDereferencePrimaryToken(Token);
    return Desktop;
}

static
VOID
PopStandbyPauseDesktopApplications(VOID)
{
    PPOP_STANDBY_PROCESS Entry;
    PEPROCESS Process;
    ULONG Count = 0;

    for (Process = PsGetNextProcess(NULL); Process != NULL; Process = PsGetNextProcess(Process))
    {
        if (!PopStandbyIsDesktopApplication(Process))
            continue;

        Entry = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Entry), POP_STANDBY_TAG);
        if (Entry == NULL)
            continue;

        if (!NT_SUCCESS(PsSuspendProcess(Process)))
        {
            ExFreePoolWithTag(Entry, POP_STANDBY_TAG);
            continue;
        }

        ObReferenceObject(Process);
        Entry->Process = Process;
        InsertTailList(&PopStandbyPausedList, &Entry->Link);
        Count++;
    }

    DPRINT1("Modern standby paused %lu desktop applications\n", Count);
}

static
VOID
PopStandbyResumeDesktopApplications(VOID)
{
    PPOP_STANDBY_PROCESS Entry;
    PLIST_ENTRY Link;
    ULONG Count = 0;

    while (!IsListEmpty(&PopStandbyPausedList))
    {
        Link = RemoveHeadList(&PopStandbyPausedList);
        Entry = CONTAINING_RECORD(Link, POP_STANDBY_PROCESS, Link);
        PsResumeProcess(Entry->Process);
        ObDereferenceObject(Entry->Process);
        ExFreePoolWithTag(Entry, POP_STANDBY_TAG);
        Count++;
    }

    DPRINT1("Modern standby resumed %lu desktop applications\n", Count);
}

static
VOID
PopPublishDisplayState(
    _In_ MONITOR_DISPLAY_STATE State)
{
    WIN32_POWEREVENT_PARAMETERS Parameters;
    ULONG MonitorOn = (State != PowerMonitorOff);
    ULONG Value = State;
    ULONG Condition;
    KAPC_STATE ApcState;
    PVOID Session;

    for (Condition = PoAc; Condition < PoConditionMaximum; Condition++)
    {
        PopSetPowerSettingValue(&GUID_CONSOLE_DISPLAY_STATE, (SYSTEM_POWER_CONDITION)Condition, &Value, sizeof(Value));
        PopSetPowerSettingValue(&GUID_MONITOR_POWER_ON, (SYSTEM_POWER_CONDITION)Condition, &MonitorOn, sizeof(MonitorOn));
    }

    /* The monitors follow the state before win32k hears of it */
    PopWaitForSettingCalls();

    if (PopAoAc && State == PowerMonitorOff)
    {
        PopSleepCallWin32(PowerState_MonitorOff, PowerActionSleep, PowerSystemWorking, 0);
    }
    else if (PopEventCallout != NULL && PopEnterConsoleSession(&Session, &ApcState))
    {
        Parameters.EventNumber = PsW32DisplayState;
        Parameters.Code = State;
        (VOID)PopEventCallout(&Parameters);
        PopLeaveConsoleSession(Session, &ApcState);
    }
}

/* A display timeout only turns the screen off; modern standby is entered by a sleep action and left when the display comes back on */
static
VOID
PopApplyDisplayState(
    _In_ MONITOR_DISPLAY_STATE State)
{
    MONITOR_DISPLAY_STATE Previous = PopDisplayState;
    BOOLEAN Standby = (InterlockedExchange(&PopStandbyRequested, FALSE) != FALSE) && State == PowerMonitorOff;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(PopDisplayLock.OwnerThread == KeGetCurrentThread());
    ASSERT(!PopStandbyActive || PopAoAc);
    ASSERT(!PopStandbyActive || Previous == PowerMonitorOff);
    ASSERT(PopStandbyActive || IsListEmpty(&PopStandbyPausedList));

    if (State != Previous)
    {
        PopDisplayState = State;
        InterlockedExchange(&PopDisplayChangeTick, (LONG)PopTickMilliseconds());
        InterlockedExchange(&PopDisplayChangeRuns, TRUE);
        DPRINT1("The console display is now %s\n",
                State == PowerMonitorOff ? "off" : State == PowerMonitorDim ? "dimmed" : "on");

        if (PopStandbyActive)
        {
            PopStandbyActive = FALSE;
            PopStandbyResumeDesktopApplications();
            DPRINT1("Modern standby exited\n");
        }

        PopPublishDisplayState(State);
        InterlockedExchange(&PopDisplayChangeRuns, FALSE);
        DPRINT1("The console display change took %lu ms\n",
                PopTickMilliseconds() - (ULONG)InterlockedCompareExchange(&PopDisplayChangeTick, 0, 0));
    }

    if (Standby && !PopStandbyActive)
    {
        ASSERT(PopAoAc);
        ASSERT(PopDisplayState == PowerMonitorOff);

        if (PopLockConsoleOnWake())
            PopSleepCallWin32(PowerState_NotifyWL, PowerActionSleep, PowerSystemWorking, POWER_ACTION_LOCK_CONSOLE);

        DPRINT1("Modern standby entered\n");
        PopStandbyActive = TRUE;
        PopStandbyPauseDesktopApplications();
    }
}

static
VOID
NTAPI
PopDisplayWorker(
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);

    KeWaitForSingleObject(&PopDisplayLock, Executive, KernelMode, FALSE, NULL);
    InterlockedExchange(&PopDisplayQueued, 0);
    PopApplyDisplayState(PopGetDisplayState());
    KeReleaseMutex(&PopDisplayLock, FALSE);
}

static
VOID
PopQueueDisplayWorker(VOID)
{
    if (InterlockedExchange(&PopDisplayQueued, 1) == 0)
        ExQueueWorkItem(&PopDisplayWorkItem, DelayedWorkQueue);
}

/* Asks for a state unless another request came after the target was read */
static
BOOLEAN
PopReplaceDisplayTarget(
    _Inout_ PLONG Target,
    _In_ MONITOR_DISPLAY_STATE State)
{
    LONG New = (LONG)((((ULONG)*Target & ~POP_DISPLAY_STATE_MASK) + POP_DISPLAY_REQUEST) | State);

    ASSERT((ULONG)State <= POP_DISPLAY_STATE_MASK);

    if (InterlockedCompareExchange(&PopDisplayTarget, New, *Target) != *Target)
        return FALSE;

    *Target = New;
    return TRUE;
}

VOID
NTAPI
PopRequestDisplayState(
    _In_ MONITOR_DISPLAY_STATE State)
{
    LONG Target;

    do
    {
        Target = InterlockedCompareExchange(&PopDisplayTarget, 0, 0);
    } while (!PopReplaceDisplayTarget(&Target, State));

    PopQueueDisplayWorker();
}

VOID
NTAPI
PopRequestModernStandby(VOID)
{
    ASSERT(PopAoAc);

    InterlockedExchange(&PopStandbyRequested, TRUE);
    PopRequestDisplayState(PowerMonitorOff);
}

MONITOR_DISPLAY_STATE
NTAPI
PopGetDisplayState(VOID)
{
    return (MONITOR_DISPLAY_STATE)(InterlockedCompareExchange(&PopDisplayTarget, 0, 0) & POP_DISPLAY_STATE_MASK);
}

NTSTATUS
NTAPI
PopSetSessionDisplayState(
    _In_ KPROCESSOR_MODE PreviousMode,
    _In_reads_bytes_opt_(InputBufferLength) PVOID InputBuffer,
    _In_ ULONG InputBufferLength)
{
    ULONG State;

    if (PreviousMode != KernelMode)
        return STATUS_ACCESS_DENIED;

    if (InputBuffer == NULL || InputBufferLength != sizeof(ULONG))
        return STATUS_INVALID_PARAMETER;

    State = *(PULONG)InputBuffer;
    if (State > PowerMonitorDim)
        return STATUS_INVALID_PARAMETER;

    PopRequestDisplayState((MONITOR_DISPLAY_STATE)State);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
PopQueryPlatformInformation(
    _In_opt_ PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _Out_writes_bytes_opt_(OutputBufferLength) PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength)
{
    POWER_PLATFORM_INFORMATION Information;

    if (InputBuffer != NULL || InputBufferLength != 0 || OutputBuffer == NULL)
        return STATUS_INVALID_PARAMETER;

    if (OutputBufferLength < sizeof(Information))
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(&Information, sizeof(Information));
    Information.AoAc = PopAoAc;
    RtlCopyMemory(OutputBuffer, &Information, sizeof(Information));
    return STATUS_SUCCESS;
}

/* Input reports here on its own: win32k learns the display state only after every driver did */
VOID
NTAPI
PopNoteDisplayActivity(
    _In_ EXECUTION_STATE Reason,
    _In_ BOOLEAN TurnOn)
{
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Reason & (ES_DISPLAY_REQUIRED | ES_USER_PRESENT));

    InterlockedExchange(&PopDisplayActivityTick, (LONG)PopTickMilliseconds());
    InterlockedIncrement(&PopDisplayActivityCount);
    if (TurnOn && PopGetDisplayState() != PowerMonitorOn)
    {
        DPRINT1("The console display is asked on by %s\n", (Reason & ES_USER_PRESENT) ? "input" : "a display requirement");
        PopRequestDisplayState(PowerMonitorOn);
    }
}

VOID
NTAPI
PopNoteDisplayCallback(
    _In_opt_ PVOID Callback)
{
    InterlockedExchangePointer(&PopDisplayCallback, Callback);
}

static
VOID
PopCheckDisplayChange(VOID)
{
    ULONG Started;
    ULONG Elapsed;
    PVOID Callback;
    PVOID Base = NULL;

    if (InterlockedCompareExchange(&PopDisplayChangeRuns, 0, 0) == FALSE)
        return;

    Started = (ULONG)InterlockedCompareExchange(&PopDisplayChangeTick, 0, 0);
    Elapsed = PopTickMilliseconds() - Started;
    if (Elapsed < POP_DISPLAY_CHANGE_SLOW_MS || PopDisplaySlowTick == Started)
        return;

    PopDisplaySlowTick = Started;
    Callback = InterlockedCompareExchangePointer(&PopDisplayCallback, NULL, NULL);
    if (Callback != NULL)
        RtlPcToFileHeader(Callback, &Base);
    DPRINT1("The console display change still runs after %lu ms, in %s %p of the image at %p\n",
            Elapsed, Callback != NULL ? "callback" : "no driver callback", Callback, Base);
}

static
VOID
PopCheckDisplayIdle(VOID)
{
    ULONG Timeout;
    ULONG Now;
    ULONG Idle;
    LONG Activity;
    LONG Target;

    Target = InterlockedCompareExchange(&PopDisplayTarget, 0, 0);
    Timeout = PopGetVideoTimeout();
    if (Timeout == 0 || (Target & POP_DISPLAY_STATE_MASK) != PowerMonitorOn || PopIsDisplayRequired())
        return;

    Activity = InterlockedCompareExchange(&PopDisplayActivityCount, 0, 0);
    Now = PopTickMilliseconds();
    Idle = min(Now - SharedUserData->LastSystemRITEventTickCount,
               Now - (ULONG)InterlockedCompareExchange(&PopDisplayActivityTick, 0, 0));
    if (Idle / 1000 < Timeout)
        return;

    /* TODO: the sleep idle timeout (GUID_STANDBY_TIMEOUT), which enters modern standby on AoAc systems */
    if (!PopReplaceDisplayTarget(&Target, PowerMonitorOff))
        return;

    DPRINT1("The display idled out after %lu seconds\n", Timeout);

    /* Activity since the idle time was read may have seen the display on and asked for nothing */
    if (InterlockedCompareExchange(&PopDisplayActivityCount, 0, 0) != Activity || PopIsDisplayRequired())
        PopReplaceDisplayTarget(&Target, PowerMonitorOn);

    PopQueueDisplayWorker();
}

static
VOID
NTAPI
PopDisplayIdleWorker(
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);

    InterlockedExchange(&PopDisplayIdleQueued, 0);
    PopCheckDisplayChange();
    PopCheckDisplayIdle();
}

/* A new timeout applies to the time already spent idle, not only from the next periodic check */
static
NTSTATUS
NTAPI
PopVideoTimeoutChanged(
    _In_ LPCGUID SettingGuid,
    _In_reads_bytes_(ValueLength) PVOID Value,
    _In_ ULONG ValueLength,
    _Inout_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(SettingGuid);
    UNREFERENCED_PARAMETER(Value);
    UNREFERENCED_PARAMETER(ValueLength);
    UNREFERENCED_PARAMETER(Context);

    PopCheckDisplayIdle();
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
PopDisplayIdleDpcRoutine(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(DeferredContext);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (InterlockedExchange(&PopDisplayIdleQueued, 1) == 0)
        ExQueueWorkItem(&PopDisplayIdleWorkItem, DelayedWorkQueue);
}

VOID
NTAPI
PopInitializeStandby(VOID)
{
    LARGE_INTEGER DueTime;

    KeInitializeMutex(&PopDisplayLock, 0);
    ExInitializeWorkItem(&PopDisplayWorkItem, PopDisplayWorker, NULL);
    InitializeListHead(&PopStandbyPausedList);
    PopPublishDisplayState(PopDisplayState);

    PopDisplayActivityTick = (LONG)PopTickMilliseconds();
    ExInitializeWorkItem(&PopDisplayIdleWorkItem, PopDisplayIdleWorker, NULL);
    KeInitializeDpc(&PopDisplayIdleDpc, PopDisplayIdleDpcRoutine, NULL);
    KeInitializeTimerEx(&PopDisplayIdleTimer, SynchronizationTimer);
    DueTime.QuadPart = -10000000LL;
    KeSetTimerEx(&PopDisplayIdleTimer, DueTime, 1000, &PopDisplayIdleDpc);

    if (!NT_SUCCESS(PoRegisterPowerSettingCallback(NULL,
                                                   &GUID_VIDEO_POWERDOWN_TIMEOUT,
                                                   PopVideoTimeoutChanged,
                                                   NULL,
                                                   &PopVideoTimeoutWatch)))
    {
        DPRINT1("Display timeout changes are seen only by the periodic check\n");
    }
}
