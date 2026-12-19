/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An engine reset resets the dependent engines that do not finish their preemption in time
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/vidsch.c"
#include <hostrt.h>

#define NODE_COUNT 10
#define HUNG_NODE 9
#define BUSY_NODE 0
#define IDLE_NODE 1

DPT_BANK g_DxgPresentTrace;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static VIDSCH_CONTEXT Scheduler;
static VIDSCH_ENGINE Engines[NODE_COUNT];
static ULONG States[NODE_COUNT];
static ULONG ResetOrder[NODE_COUNT];
static ULONG ResetCount;
static ULONG PreemptCalls[NODE_COUNT];
static ULONG Claims[NODE_COUNT];
static ULONG BusyClaimsBeforeHungReset;
static ULONG BusyStateAtHungReset;
static ULONG NextFence = 200;
static ULONGLONG PreemptionWaitTime;
static BOOLEAN PreemptionCompletes;

BOOLEAN NTAPI DxgkAcquireKmdCall(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; return TRUE; }
VOID NTAPI DxgkReleaseKmdCall(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI DxgkBeginKmdExclusive(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI DxgkEndKmdExclusive(_In_ PDXGKRNL_ADAPTER CallAdapter, _In_ BOOLEAN Success) { (void)CallAdapter; (void)Success; }
VOID NTAPI DxgkEnterSchedulerClass(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI DxgkLeaveSchedulerClass(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
ULONG NTAPI DxgkAllocateSubmissionFenceId(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; return NextFence++; }
VOID NTAPI DxgkpDisarmTdrDdiDeadline(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
static ULONG TerminatedFence[NODE_COUNT];
VOID NTAPI DxgkNotifySubmissionFenceTermination(_In_ PDXGKRNL_ADAPTER CallAdapter, _In_ ULONG NodeOrdinal, _In_ ULONG FenceId)
{
    (void)CallAdapter;
    if (NodeOrdinal < NODE_COUNT && FenceId > TerminatedFence[NodeOrdinal])
        TerminatedFence[NodeOrdinal] = FenceId;
}
VOID NTAPI KeFlushQueuedDpcs(VOID) { }

NTSTATUS
KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;
    ULONG Node;

    (void)WaitReason;
    (void)WaitMode;
    (void)Alertable;
    if (Header->SignalState > 0)
    {
        if (Header->Type == SynchronizationEvent || Header->Type == 2 || Header->Type == 5)
            Header->SignalState--;
        return STATUS_SUCCESS;
    }
    for (Node = 0; Node < NODE_COUNT; Node++)
    {
        if (Object != &Engines[Node].PreemptionCompletedEvent)
            continue;
        HOST_CHECK_MSG(Timeout != NULL && Timeout->QuadPart < 0, "a preemption wait has a relative timeout");
        if (Timeout == NULL || Timeout->QuadPart >= 0)
            return STATUS_TIMEOUT;
        if (PreemptionCompletes)
        {
            Engines[Node].CompletedPreemptionEngineOrdinal = Engines[Node].PendingPreemptionEngineOrdinal;
            Engines[Node].CompletedPreemptionFenceId = Engines[Node].PendingPreemptionFenceId;
            Engines[Node].PendingPreemptionFenceId = 0;
            Engines[Node].PreemptionDdiState = 0;
            States[Node] = VidSchEngineIdle;
            return STATUS_SUCCESS;
        }
        PreemptionWaitTime += (ULONGLONG)-Timeout->QuadPart;
        HostSetInterruptTime(KeQueryInterruptTime() + (ULONGLONG)-Timeout->QuadPart);
        return STATUS_TIMEOUT;
    }
    HostFail("wait on unsignalled object %p would block", Object);
    return STATUS_UNSUCCESSFUL;
}

static NTSTATUS NTAPI QueryEngine(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, DXGMMS2_SCHEDULER_ENGINE_STATUS_V1 *Status)
{
    (void)Handle;
    if (EngineOrdinal >= NODE_COUNT)
        return STATUS_INVALID_PARAMETER;
    Status->State = States[EngineOrdinal];
    Status->LastSubmittedFenceId = 100;
    Status->LastCompletedFenceId = 90;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI SetEngineState(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, ULONG Expected, ULONG New, PULONG Previous)
{
    (void)Handle;
    if (EngineOrdinal >= NODE_COUNT)
        return STATUS_INVALID_PARAMETER;
    if (Previous != NULL)
        *Previous = States[EngineOrdinal];
    if (Expected != DXGMMS2_ENGINE_STATE_ANY && States[EngineOrdinal] != Expected)
        return STATUS_INVALID_DEVICE_STATE;
    States[EngineOrdinal] = New;
    return STATUS_SUCCESS;
}

static ULONG NTAPI ReadEngineState(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal)
{
    (void)Handle;
    return EngineOrdinal < NODE_COUNT ? States[EngineOrdinal] : (ULONG)VidSchEngineError;
}

static NTSTATUS NTAPI NotifyCompletion(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, ULONG FenceId)
{
    (void)Handle; (void)EngineOrdinal; (void)FenceId;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI DrainRetirements(DXGMMS2_SCHEDULER_HANDLE Handle, DXGMMS2_SCHEDULER_RETIREMENT_V1 *Records, ULONG Capacity, PULONG Count)
{
    (void)Handle; (void)Records; (void)Capacity;
    *Count = 0;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI ResetDispatched(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, PULONGLONG Cookies, ULONG Capacity, PULONG Count)
{
    (void)Handle; (void)EngineOrdinal; (void)Cookies; (void)Capacity;
    *Count = 0;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI ClaimNextPacket(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, DXGMMS2_SCHEDULER_CLAIM_V1 *Claim)
{
    (void)Handle; (void)Claim;
    if (EngineOrdinal < NODE_COUNT)
        Claims[EngineOrdinal]++;
    return STATUS_NO_MORE_ENTRIES;
}

static NTSTATUS APIENTRY DdiQueryDependentEngineGroup(const HANDLE Context, DXGKARG_QUERYDEPENDENTENGINEGROUP *Query)
{
    (void)Context;
    HOST_CHECK_MSG(Query->NodeOrdinal == HUNG_NODE, "the dependent engines of the hung node are queried");
    Query->DependentNodeOrdinalMask = (1ULL << HUNG_NODE) | (1ULL << BUSY_NODE) | (1ULL << IDLE_NODE);
    return STATUS_SUCCESS;
}

static BOOLEAN PreemptionKicksEngine;

static NTSTATUS APIENTRY DdiPreemptCommand(const HANDLE Context, const DXGKARG_PREEMPTCOMMAND *Preempt)
{
    (void)Context;
    if (Preempt->NodeOrdinal < NODE_COUNT)
        PreemptCalls[Preempt->NodeOrdinal]++;
    if (PreemptionKicksEngine && Preempt->NodeOrdinal < NODE_COUNT)
    {
        States[Preempt->NodeOrdinal] = VidSchEngineIdle;
        (VOID)VidSchpKickEngine(&Engines[Preempt->NodeOrdinal], NULL);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DdiResetEngine(const HANDLE Context, DXGKARG_RESETENGINE *Reset)
{
    (void)Context;
    if (ResetCount < NODE_COUNT)
        ResetOrder[ResetCount++] = Reset->NodeOrdinal;
    if (Reset->NodeOrdinal == HUNG_NODE)
    {
        BusyClaimsBeforeHungReset = Claims[BUSY_NODE];
        BusyStateAtHungReset = States[BUSY_NODE];
    }
    Reset->LastAbortedFenceId = 95;
    return STATUS_SUCCESS;
}

static VOID
Setup(VOID)
{
    ULONG Node;

    RtlZeroMemory(&Scheduler, sizeof(Scheduler));
    RtlZeroMemory(Engines, sizeof(Engines));
    RtlZeroMemory(ResetOrder, sizeof(ResetOrder));
    RtlZeroMemory(PreemptCalls, sizeof(PreemptCalls));
    RtlZeroMemory(Claims, sizeof(Claims));
    RtlZeroMemory(TerminatedFence, sizeof(TerminatedFence));
    RtlZeroMemory((PVOID)Adapter.NodeLastSubmittedFenceId, sizeof(Adapter.NodeLastSubmittedFenceId));
    RtlZeroMemory((PVOID)Adapter.NodeResetSubmittedFenceId, sizeof(Adapter.NodeResetSubmittedFenceId));
    Adapter.NodeLastSubmittedFenceId[BUSY_NODE] = 150;
    BusyClaimsBeforeHungReset = MAXULONG;
    BusyStateAtHungReset = MAXULONG;
    PreemptionKicksEngine = FALSE;
    ResetCount = 0;
    PreemptionWaitTime = 0;
    for (Node = 0; Node < NODE_COUNT; Node++)
    {
        States[Node] = VidSchEngineIdle;
        Engines[Node].Adapter = &Adapter;
        Engines[Node].Scheduler = &Scheduler;
        Engines[Node].SchedulerOrdinal = Node;
        KeInitializeSpinLock(&Engines[Node].QueueLock);
        InitializeListHead(&Engines[Node].ActivePacketList);
        KeInitializeEvent(&Engines[Node].PreemptionCompletedEvent, NotificationEvent, FALSE);
        KeInitializeEvent(&Engines[Node].CompletionEvent, NotificationEvent, FALSE);
        KeInitializeTimer(&Engines[Node].TdrTimer);
    }
    States[HUNG_NODE] = VidSchEngineRunning;
    States[BUSY_NODE] = VidSchEngineRunning;
    Scheduler.Engines = Engines;
    Scheduler.EngineCount = NODE_COUNT;
    Scheduler.Initialized = TRUE;
    Scheduler.LifecycleState = VidSchSchedulerRunning;
    ExInitializeFastMutex(&Scheduler.LifecycleMutex);
}

int main(void)
{
    BOOLEAN PagingAborted = TRUE;
    NTSTATUS Status;
    ULONG Index;
    BOOLEAN BusyReset = FALSE;
    BOOLEAN IdleReset = FALSE;
    BOOLEAN HungReset = FALSE;

    Miniport.UseDodLayout = FALSE;
    Miniport.InitData.s.DxgkDdiQueryDependentEngineGroup = DdiQueryDependentEngineGroup;
    Miniport.InitData.s.DxgkDdiPreemptCommand = DdiPreemptCommand;
    Miniport.InitData.s.DxgkDdiResetEngine = DdiResetEngine;
    Adapter.MiniportContext = &Miniport;
    Adapter.VidSchContext = &Scheduler;
    Adapter.Mms2SchedulerValid = 1;
    Adapter.Mms2SchedulerInterface.QueryEngineStatus = QueryEngine;
    Adapter.Mms2SchedulerInterface.SetEngineState = SetEngineState;
    Adapter.Mms2SchedulerInterface.ReadEngineState = ReadEngineState;
    Adapter.Mms2SchedulerInterface.NotifyCompletion = NotifyCompletion;
    Adapter.Mms2SchedulerInterface.DrainRetirements = DrainRetirements;
    Adapter.Mms2SchedulerInterface.ResetDispatched = ResetDispatched;
    Adapter.Mms2SchedulerInterface.ClaimNextPacket = ClaimNextPacket;

    Setup();
    PreemptionCompletes = FALSE;
    Status = VidSchResetEngine(&Adapter, HUNG_NODE, FALSE, &PagingAborted);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the hung engine is reset");
    HOST_CHECK_MSG(PreemptCalls[BUSY_NODE] == 1, "the busy dependent engine is asked to preempt once");
    HOST_CHECK_MSG(PreemptCalls[IDLE_NODE] == 0, "an idle dependent engine is not asked to preempt");
    HOST_CHECK_MSG(PreemptionWaitTime == 500ULL * 10000, "the dependent engines get 500 ms to preempt");
    for (Index = 0; Index < ResetCount; Index++)
    {
        if (ResetOrder[Index] == BUSY_NODE)
        {
            HOST_CHECK_MSG(!HungReset, "the dependent engine is reset before the hung engine");
            BusyReset = TRUE;
        }
        if (ResetOrder[Index] == IDLE_NODE)
            IdleReset = TRUE;
        if (ResetOrder[Index] == HUNG_NODE)
            HungReset = TRUE;
    }
    HOST_CHECK_MSG(HungReset, "the hung engine is reset by the driver");
    HOST_CHECK_MSG(BusyReset, "a dependent engine that does not preempt in time is reset");
    HOST_CHECK_MSG(!IdleReset, "an idle dependent engine is not reset");
    HOST_CHECK_MSG(ResetCount == 2, "only the hung engine and the stuck dependent engine are reset");
    HOST_CHECK_MSG(States[BUSY_NODE] == VidSchEngineIdle, "the stuck dependent engine is idle after its reset");
    HOST_CHECK_MSG(States[HUNG_NODE] == VidSchEngineIdle, "the hung engine is idle after its reset");
    HOST_CHECK_MSG(Engines[BUSY_NODE].PendingPreemptionFenceId == 0, "the reset dependent engine owes no preemption");
    HOST_CHECK_MSG(Engines[BUSY_NODE].PreemptionDdiState == 0, "the reset dependent engine has no preemption in the driver");
    HOST_CHECK_MSG(!PagingAborted, "no paging work was aborted");
    HOST_CHECK_MSG(BusyClaimsBeforeHungReset == 0,
                   "the reset dependent engine takes no new work before the hung engine is reset (%u claims)",
                   (unsigned)BusyClaimsBeforeHungReset);
    HOST_CHECK_MSG(BusyStateAtHungReset == VidSchEngineResetting,
                   "the reset dependent engine is held out of dispatch while the hung engine is reset (state %u)",
                   (unsigned)BusyStateAtHungReset);
    HOST_CHECK_MSG(Claims[BUSY_NODE] != 0, "the dependent engine takes work again once the whole group is reset");
    HOST_CHECK_MSG(TerminatedFence[BUSY_NODE] == 150,
                   "the empty surviving suffix of the held engine ends once the group is reset (fence %u)",
                   (unsigned)TerminatedFence[BUSY_NODE]);
    HOST_CHECK_MSG(Adapter.NodeResetSubmittedFenceId[BUSY_NODE] == 0, "no reset suffix is left pending on the held engine");

    Setup();
    PreemptionCompletes = TRUE;
    Status = VidSchResetEngine(&Adapter, HUNG_NODE, FALSE, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the hung engine is reset when its dependent engine preempts");
    HOST_CHECK_MSG(ResetCount == 1 && ResetOrder[0] == HUNG_NODE, "a dependent engine that preempts in time is not reset");
    HOST_CHECK_MSG(States[BUSY_NODE] == VidSchEngineIdle, "the preempted dependent engine is idle");

    Setup();
    PreemptionCompletes = TRUE;
    PreemptionKicksEngine = TRUE;
    Status = VidSchResetEngine(&Adapter, HUNG_NODE, FALSE, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the hung engine is reset when its dependent engine preempts and is kicked");
    HOST_CHECK_MSG(BusyClaimsBeforeHungReset == 0,
                   "a dependent engine that preempted in time takes no new work before the hung engine is reset (%u claims)",
                   (unsigned)BusyClaimsBeforeHungReset);
    HOST_CHECK_MSG(Claims[BUSY_NODE] != 0, "the preempted dependent engine takes work again once the hung engine is reset");

    Setup();
    PreemptionCompletes = FALSE;
    Index = 0;
    Status = VidSchPreemptEngine(&Adapter, BUSY_NODE, 0, &Index);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Index != 0, "the busy dependent engine starts preempting before the reset");
    HOST_CHECK_MSG(States[BUSY_NODE] == VidSchEnginePreempting, "the busy dependent engine is preempting");
    Status = VidSchResetEngine(&Adapter, HUNG_NODE, FALSE, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the hung engine is reset while a dependent engine is already preempting");
    HOST_CHECK_MSG(PreemptCalls[BUSY_NODE] == 1, "a dependent engine already preempting is not asked again");
    HOST_CHECK_MSG(PreemptionWaitTime == 500ULL * 10000, "the pending preemption gets the same 500 ms");
    HOST_CHECK_MSG(ResetCount == 2 && ResetOrder[0] == BUSY_NODE && ResetOrder[1] == HUNG_NODE,
                   "a dependent engine whose pending preemption does not finish is reset before the hung engine");
    HOST_CHECK_MSG(BusyClaimsBeforeHungReset == 0 && BusyStateAtHungReset == VidSchEngineResetting,
                   "a dependent engine reset after a pending preemption is held until the hung engine is reset");
    HOST_CHECK_MSG(States[BUSY_NODE] == VidSchEngineIdle, "the dependent engine is idle after its reset");
    HOST_CHECK_MSG(Engines[BUSY_NODE].PendingPreemptionFenceId == 0, "the dependent engine owes no preemption after its reset");
    return HOST_CHECK_DONE();
}
