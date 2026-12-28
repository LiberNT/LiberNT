/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive engine watchdog decisions across submission and completion callbacks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define DXGKRNL_TIMEOUT_TEST
#include "t_live_preemption.c"

static VOID CheckReset(VOID)
{
    HOST_CHECK(Resets == 1 && Recoveries == 1 && Adapter.TdrDetectedCount == 1);
    HOST_CHECK(Devices[1].ExecutionState == D3DKMT_DEVICEEXECUTION_HUNG);
    HOST_CHECK(Devices[2].ExecutionState == D3DKMT_DEVICEEXECUTION_ACTIVE);
    HOST_CHECK(!References && !Adapter.TdrWorkQueued && !Adapter.TdrDdiTimerArmed);
    HOST_CHECK(!Engines[0].PendingPreemptionFenceId && !Engines[0].PreemptionDdiState);
    HOST_CHECK(Terminal[1] == 1 && !Success[1]);
}

static VOID CheckExemptHead(BOOLEAN Tracked)
{
    DXGKRNL_SUBMIT_DMA_BUFFER Tail = {0};

    StartTimeout(0);
    Contexts[1].UserModeCreateFlags.DisableGpuTimeout = TRUE;
    Admit(1, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Dispatch(1);
    Tick(100, 0);
    Tick(20000100, 0);
    HostSetInterruptTime(21000100);
    FixedSubmission = Tracked;
    Admit(2, 2, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    FixedSubmission = FALSE;
    Dispatch(2);
    if (Tracked)
    {
        Tail.SubmissionFenceId = Packets[2].SubmissionFenceId;
        Tail.Device = &Devices[2];
        Tail.Adapter = &Adapter;
        Packets[2].TrackerReservation = &Tail;
        InsertTailList(&Adapter.SubmitDmaListHead, &Tail.ListEntry);
    }
    Response = Silent;
    Tick(21000100, 0);
    Tick(41000099, 0);
    Tick(41000100, 1);
    HOST_CHECK(HostRunWorkItems() == 1);
    HOST_CHECK(Attempts == 1 && Waits == 1);
    CheckReset();
    HOST_CHECK(!Terminal[2] && !HardwareDone[2]);
    if (Tracked)
        RemoveEntryList(&Tail.ListEntry);
    if (!Resets)
        return;
    if (Tracked)
    {
        HOST_CHECK(Packets[2].SubmissionFenceId == Tail.SubmissionFenceId);
        VidSchCancelContextPackets(&Adapter, &Contexts[2], STATUS_CANCELLED);
        HOST_CHECK(Terminal[2] && !Success[2]);
    }
    else
    {
        Dispatch(2);
        HOST_CHECK(LastFence > Request);
        HOST_CHECK(Adapter.NodeResetSubmittedFenceId[0] == LastFence);
        Notify(2, 0, TRUE);
        HOST_CHECK(!Adapter.NodeResetSubmittedFenceId[0]);
        HOST_CHECK(Success[2] == 1);
    }
    End(2);
}

static VOID CheckEngineDeadlines(VOID)
{
    PDXGMMS2_SCHEDULER_INTERFACE_V1 Sched = &Adapter.Mms2SchedulerInterface;
    DXGMMS2_SCHEDULER_RETIREMENT_V1 Records[2];
    ULONG Count;

    StartNodes(2);
    Adapter.TdrTimerActive = 1;
    KeInitializeMutex(&Adapter.Level3TransitionMutex, 0);
    KeInitializeSpinLock(&Adapter.SubmitDmaLock);
    InitializeListHead(&Adapter.SubmitDmaListHead);
    ExInitializeRundownProtection(&Adapter.RundownRef);
    ExInitializeWorkItem(&Adapter.TdrWorkItem, DxgkpTdrWorker, &Adapter);
    for (ULONG Node = 0; Node < 2; ++Node)
    {
        DXGMMS2_SCHEDULER_ADMIT_INFO_V1 Info = {sizeof(Info), DXGMMS2_SCHEDULER_VERSION_1};
        DXGMMS2_SCHEDULER_CLAIM_V1 Claim = {sizeof(Claim), DXGMMS2_SCHEDULER_VERSION_1};
        ULONG Fence;

        HostSetInterruptTime(100 + Node * 10000000);
        Info.NodeOrdinal = Info.EngineOrdinal = Node;
        Info.PacketCookie = (ULONG_PTR)&Packets[Node + 1];
        HOST_CHECK(Sched->AdmitPacket(&Provider, &Info, &Fence) == STATUS_SUCCESS && Fence == 1);
        HOST_CHECK(Sched->ClaimNextPacket(&Provider, Node, &Claim) == STATUS_SUCCESS);
        HOST_CHECK(Sched->PublishDispatch(&Provider, Node, Claim.ClaimToken) == STATUS_SUCCESS);
        HOST_CHECK(Sched->CompleteDispatch(&Provider, Node, Claim.ClaimToken, STATUS_SUCCESS) == STATUS_SUCCESS);
        Tick(KeQueryInterruptTime(), 0);
    }
    Tick(20000099, 0);
    HOST_CHECK(Sched->NotifyCompletion(&Provider, 0, 1) == STATUS_SUCCESS);
    Tick(20000100, 0);
    Tick(30000099, 0);
    Tick(30000100, 1);
    HOST_CHECK(Adapter.TdrWorkNode == 1 && Adapter.TdrWorkFence == 1);
    HOST_CHECK(Sched->NotifyCompletion(&Provider, 1, 1) == STATUS_SUCCESS);
    HOST_CHECK(Sched->DrainRetirements(&Provider, Records, 2, &Count) == STATUS_SUCCESS && Count == 2);
    Adapter.TdrTimerActive = 0;
    HOST_CHECK(HostRunWorkItems() == 1 && !Adapter.TdrWorkQueued);
}

static VOID CheckProgress(BOOLEAN Desktop)
{
    StartTimeout(1);
    if (Desktop)
        Adapter.TdrConfig.TdrLimitCount = 0;
    else
        Adapter.TdrConfig.TdrLevel = DXGKP_TDR_LEVEL_BUGCHECK;
    for (ULONG Round = 0; Round < 3; ++Round)
    {
        ULONG Id = Round + 2;
        ULONGLONG Now = KeQueryInterruptTime();

        if (Desktop)
        {
            Tick(Now, 0);
            Tick(Now + 19999999, 0);
            Admit(Id, Id, D3DKMT_SCHEDULINGPRIORITYCLASS_REALTIME);
            HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[Id]));
            Tick(Now + 20000000, 0);
            Notify(Round ? Id - 1 : 0, Request, TRUE);
            Dispatch(Id);
            Notify(Id, 0, TRUE);
        }
        else
            Timeout();
        HOST_CHECK(Attempts == Round + 1 && !Resets && !Recoveries);
        HOST_CHECK(!Terminal[1] && !Engines[0].PendingPreemptionFenceId);
        HOST_CHECK(Adapter.NodeStatistics[0].PreemptionsCompleted == Round + 1);
        Dispatch(1);
        HOST_CHECK(Runs[1] == Round + 2 && LastFence > Request);
    }
    Adapter.TdrConfig.TdrLevel = DXGKP_TDR_LEVEL_RECOVER;
    Adapter.TdrConfig.TdrLimitCount = 5;
    Response = Silent;
    if (Desktop)
    {
        ULONGLONG Now = KeQueryInterruptTime();

        Admit(5, 5, D3DKMT_SCHEDULINGPRIORITYCLASS_REALTIME);
        HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[5]));
        Tick(Now + 19999999, 0);
        Tick(Now + 20000000, 1);
        HOST_CHECK(HostRunWorkItems() == 1);
        HOST_CHECK(!Terminal[5] && !Runs[5]);
        Dispatch(5);
        Notify(5, 0, TRUE);
    }
    else
        Timeout();
    HOST_CHECK(Attempts == 4 && Waits == (Desktop ? 0 : 4));
    Tick(KeQueryInterruptTime() + 1000000, 0);
    CheckReset();
    End(Desktop ? 5 : 1);
}

static VOID CheckCompletedHead(VOID)
{
    StartTimeout(0);
    Contexts[1].UserModeCreateFlags.DisableGpuTimeout = TRUE;
    Admit(1, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Dispatch(1);
    Admit(2, 2, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Dispatch(2);
    Tick(100, 0);
    Tick(20000100, 1);
    Notify(1, 0, TRUE);
    Response = Silent;
    HOST_CHECK(HostRunWorkItems() == 1);
    HOST_CHECK(!Attempts && !Resets && !Waits);
    HOST_CHECK(Devices[2].ExecutionState == D3DKMT_DEVICEEXECUTION_ACTIVE);
    if (!Resets)
    {
        Tick(21000100, 0);
        Tick(40000099, 0);
        Notify(2, 0, TRUE);
        End(2);
    }
}

static NTSTATUS APIENTRY SubmitPaging(HANDLE Handle, const DXGKARG_SUBMITCOMMAND *Args)
{
    HOST_CHECK(Handle == &Adapter && Args->Flags.Paging);
    HOST_CHECK(Args->Flags.Resubmission == (Submitted != 0));
    HOST_CHECK(Args->SubmissionFenceId == 1);
    ++Submitted;
    return STATUS_SUCCESS;
}

static NTSTATUS AnswerOnly(VOID)
{
    HostSetInterruptTime(KeQueryInterruptTime() + 19999999);
    Notify(0, Request, TRUE);
    return STATUS_SUCCESS;
}

static VOID CheckPagingProgress(VOID)
{
    StartTimeout(0);
    Miniport.InitData.s.DxgkDdiSubmitCommand = SubmitPaging;
    PagingSubmission = FixedSubmission = TRUE;
    Admit(1, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    PagingSubmission = FixedSubmission = FALSE;
    Dispatch(1);
    DuringWait = AnswerOnly;
    Timeout();
    DuringWait = NULL;
    HOST_CHECK(Attempts == 1 && Waits == 1 && !Resets && !Terminal[1]);
    if (Resets)
        return;
    Dispatch(1);
    Tick(40000099, 0);
    Tick(60000098, 0);
    Tick(60000099, 1);
    Notify(1, 0, TRUE);
    HOST_CHECK(HostRunWorkItems() == 1);
    HOST_CHECK(Attempts == 1 && !Resets && Success[1]);
    End(1);
}

static NTSTATUS APIENTRY SubmitPhysical(HANDLE Handle, const DXGKARG_SUBMITCOMMAND *Args)
{
    HOST_CHECK(Handle == &Adapter && AtDdi == 1);
    HOST_CHECK(KeGetCurrentIrql() == DISPATCH_LEVEL);
    HOST_CHECK(Args->Flags.Present);
    HOST_CHECK(Args->Flags.Resubmission ? Args->SubmissionFenceId > Request : Args->SubmissionFenceId == LastFence + 1);
    LastFence = Args->SubmissionFenceId;
    ++Submitted;
    return STATUS_SUCCESS;
}

static NTSTATUS FinishDuringWait(VOID)
{
    HostSetInterruptTime(KeQueryInterruptTime() + 19999999);
    Notify(1, 0, TRUE);
    HOST_CHECK(Success[1] && !Resets && !Recoveries);
    HostSetInterruptTime(KeQueryInterruptTime() + 1);
    return STATUS_TIMEOUT;
}

static VOID CheckFixed(BOOLEAN Physical, BOOLEAN Waiting, BOOLEAN Silence)
{
    ULONG Id = Waiting ? 2 : 1;

    StartTimeout(Waiting);
    Miniport.InitData.s.DxgkDdiSubmitCommand = SubmitPhysical;
    PhysicalPresent = Physical;
    FixedSubmission = TRUE;
    Admit(Id, Id, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    PhysicalPresent = FixedSubmission = FALSE;
    if (!Waiting)
        Dispatch(1);
    Response = Silent;
    DuringWait = Silence ? NULL : FinishDuringWait;
    Timeout();
    DuringWait = NULL;
    HOST_CHECK(Attempts == 1 && Waits == 1);
    if (Silence)
        CheckReset();
    else
    {
        HOST_CHECK(Success[1] && !Resets && !Recoveries && !Adapter.TdrDetectedCount);
        HOST_CHECK(Devices[1].ExecutionState == D3DKMT_DEVICEEXECUTION_ACTIVE);
        if (!Request || Resets)
            return;
        Notify(1, Request, TRUE);
        HOST_CHECK(Engines[0].CompletedPreemptionFenceId == (LONG)Request);
        if (Waiting)
        {
            HOST_CHECK(Packets[2].SubmissionFenceId == 2 && !Terminal[2]);
            Dispatch(2);
            Notify(2, 0, TRUE);
        }
    }
    End(Id);
}

static VOID CheckLateAnswer(VOID)
{
    StartTimeout(1);
    Admit(2, 2, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Dispatch(2);
    DuringWait = FinishDuringWait;
    Timeout();
    DuringWait = NULL;
    HOST_CHECK(Attempts == 1 && Waits == 1 && !Resets && !Terminal[2]);
    HOST_CHECK(Engines[0].PreemptionDdiState == 2);
    HostSetInterruptTime(KeQueryInterruptTime() + 10000);
    Notify(1, Request, TRUE);
    HOST_CHECK(Engines[0].CompletedPreemptionFenceId == (LONG)Request);
    HOST_CHECK(!Engines[0].PendingPreemptionFenceId && !Engines[0].PriorityRequest);
    Tick(41000100, 0);
    if (HostQueuedWorkItems())
    {
        HOST_CHECK(HostRunWorkItems() == 1);
        HOST_CHECK(!Resets && Devices[2].ExecutionState == D3DKMT_DEVICEEXECUTION_ACTIVE);
        return;
    }
    Dispatch(2);
    HOST_CHECK(LastFence > Request && Runs[2] == 2 && !Terminal[2]);
    Notify(2, 0, TRUE);
    HOST_CHECK(Success[2] && !Resets && !Recoveries && !References);
    End(2);
}

static VOID ClaimAtTimeout(BOOLEAN Enter)
{
    static DXGMMS2_SCHEDULER_CLAIM_V1 Claim;
    PDXGMMS2_SCHEDULER_INTERFACE_V1 Sched = &Adapter.Mms2SchedulerInterface;

    HOST_CHECK(!Engines[0].QueueLock && !Provider.SchedulerLock);
    if (Enter)
    {
        Claim.Size = sizeof(Claim);
        Claim.Version = DXGMMS2_SCHEDULER_VERSION_1;
        HOST_CHECK(Sched->ClaimNextPacket(Sched->SchedulerHandle, 0, &Claim) == STATUS_SUCCESS);
        HOST_CHECK(Claim.PacketCookie == (ULONG_PTR)&Packets[2]);
    }
    else
    {
        HOST_CHECK(VidSchpReadState(&Engines[0]) == VidSchEngineSubmitting);
        HOST_CHECK(Sched->CompleteDispatch(Sched->SchedulerHandle, 0, Claim.ClaimToken, STATUS_SUCCESS) == STATUS_SUCCESS);
        SchedulerClassChange = NULL;
    }
}

static VOID CheckRetry(BOOLEAN Claim)
{
    StartTimeout(1);
    if (Claim)
    {
        Admit(2, 2, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
        HOST_CHECK(VidSchIsContextOrderPacketDispatchable(&Packets[2]));
        SchedulerClassChange = ClaimAtTimeout;
    }
    else
        SubmissionBusy = TRUE;
    Timeout();
    SubmissionBusy = FALSE;
    HOST_CHECK(!SchedulerClassChange);
    HOST_CHECK(!Resets && !Attempts && !Waits && !Terminal[1]);
    HOST_CHECK(Devices[1].ExecutionState == D3DKMT_DEVICEEXECUTION_ACTIVE);
    if (Resets)
        return;
    Tick(21000100, 1);
    HOST_CHECK(HostRunWorkItems() == 1);
    HOST_CHECK(Attempts == 1 && Waits == 1 && !Resets && !References);
    if (!Attempts || Resets)
        return;
    if (Claim)
    {
        BOOLEAN Turn = VidSchIsContextOrderPacketDispatchable(&Packets[2]);

        HOST_CHECK(Turn);
        if (!Turn)
            return;
        Dispatch(2);
    }
    Dispatch(1);
    Notify(1, 0, TRUE);
    End(Claim ? 2 : 1);
}

static VOID CheckFenceOrder(VOID)
{
    Begin(FALSE);
    Notify(0, Request, TRUE);
    Dispatch(3);
    HOST_CHECK(2 < Request && Request < LastFence);
    Dispatch(1);
    HOST_CHECK(LastFence > Packets[3].SubmissionFenceId);
    Notify(3, 0, TRUE);
    Dispatch(2);
    HOST_CHECK(LastFence > Packets[1].SubmissionFenceId);
    Notify(2, 0, TRUE);
    End(3);

    Start();
    Admit(1, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Dispatch(1);
    FixedSubmission = TRUE;
    Admit(2, 2, D3DKMT_SCHEDULINGPRIORITYCLASS_REALTIME);
    FixedSubmission = FALSE;
    HOST_CHECK(VidSchIsContextOrderPacketDispatchable(&Packets[2]));
    HOST_CHECK(!Attempts && !Request);
    if (Request)
        return;
    Dispatch(2);
    HOST_CHECK(LastFence == 2);
    Notify(2, 0, TRUE);
    End(2);
}

static ULONG NextId(VOID)
{
    ULONGLONG Cookie = 0;
    PDXGMMS2_SCHEDULER_INTERFACE_V1 Sched = &Adapter.Mms2SchedulerInterface;

    if (!Sched->PeekNextPacket(Sched->SchedulerHandle, 0, &Cookie))
        return 0;
    for (ULONG Id = 1; Id < RTL_NUMBER_OF(Packets); ++Id)
        if (Cookie == (ULONG_PTR)&Packets[Id])
            return Id;
    HOST_CHECK(FALSE);
    return 0;
}

static VOID FillExempt(VOID)
{
    StartTimeout(0);
    Contexts[1].UserModeCreateFlags.DisableGpuTimeout = TRUE;
    for (ULONG Id = 1; Id <= 2; ++Id)
    {
        Admit(Id, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
        Dispatch(Id);
    }
    for (ULONG TickIndex = 0; TickIndex <= DXGKP_TDR_IDLE_TICKS; ++TickIndex)
        Tick(100 + TickIndex * 1000000, 0);
    Tick(600000100, 0);
    HOST_CHECK(DxgkpTdrWorkOutstanding(&Adapter));
    HOST_CHECK(!Attempts && !Resets && !HostQueuedWorkItems());
}

static VOID CheckContention(BOOLEAN Cancel)
{
    FillExempt();
    Contexts[2].Device = &Devices[1];
    Admit(3, 2, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[3]));
    Tick(630000100, 0);
    Tick(660000100, 0);
    VidSchCancelContextPackets(&Adapter, &Contexts[2], STATUS_CANCELLED);
    Admit(4, 3, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Tick(700000100, 0);
    Tick(730000100, 0);
    Packets[4].FencePending = 1;
    HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[4]));
    Tick(760000100, 0);
    HOST_CHECK(!Adapter.TdrTimerParked);
    Packets[4].FencePending = 0;
    HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[4]));
    Tick(761000100, 0);
    Tick(780000099, 0);
    Tick(780000100, 1);
    HOST_CHECK(Adapter.TdrWorkFence == Packets[1].SubmissionFenceId);
    if (Cancel)
        VidSchCancelContextPackets(&Adapter, &Contexts[3], STATUS_CANCELLED);
    Response = Silent;
    HOST_CHECK(HostRunWorkItems() == 1);
    if (Cancel)
    {
        HOST_CHECK(!Attempts && !Resets && Terminal[4] && !Success[4]);
        Notify(2, 0, TRUE);
    }
    else
    {
        HOST_CHECK(Attempts == 1 && Waits == 1);
        CheckReset();
        HOST_CHECK(Terminal[2] == 1 && !Success[2] && !Terminal[4]);
        HOST_CHECK(NextId() == 4);
        if (NextId() != 4)
            return;
        Dispatch(4);
        HOST_CHECK(LastFence > Request);
        Notify(4, 0, TRUE);
    }
    End(4);
}

static VOID CheckTurns(BOOLEAN Fixed)
{
    StartTimeout(2);
    FixedSubmission = Fixed;
    Admit(3, 2, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    FixedSubmission = FALSE;
    HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[3]));
    Admit(4, 3, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[4]));
    Admit(5, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[5]));
    for (ULONG Round = 0; Round < 6; ++Round)
    {
        ULONG Turn[] = {3, 4, 1};
        ULONG Id = Turn[Round % RTL_NUMBER_OF(Turn)];
        ULONGLONG Now = KeQueryInterruptTime();

        ExpectedDevice = Packets[Turn[(Round + 2) % RTL_NUMBER_OF(Turn)]].Device;
        Tick(Now, 0);
        Tick(Now + 19999999, 0);
        Tick(Now + 20000000, 1);
        DuringWait = AnswerOnly;
        HOST_CHECK(HostRunWorkItems() == 1);
        DuringWait = NULL;
        HOST_CHECK(!Resets && Attempts == Round + 1 && Waits == Attempts);
        HOST_CHECK(NextId() == Id);
        if (NextId() != Id)
            return;
        Dispatch(Id);
        HOST_CHECK(LastFence > Request);
        HOST_CHECK(!Runs[5] && !Monitored[1] && !Monitored[2] && !Monitored[3]);
        if (Id == 1)
        {
            HOST_CHECK(NextId() == 2);
            Dispatch(2);
        }
    }
    HOST_CHECK(Runs[3] == 2 && Runs[4] == 2);
    Notify(2, 0, TRUE);
    for (ULONG Index = 0; Index < 3; ++Index)
    {
        ULONG Id = NextId();

        HOST_CHECK(Id >= 3 && Id <= 5 && !Terminal[Id]);
        if (!Id)
            return;
        Dispatch(Id);
        Notify(Id, 0, TRUE);
    }
    End(5);
}

static VOID CheckFullTurns(VOID)
{
    ULONG Head = 1;

    StartTimeout(1);
    Admit(2, 2, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Dispatch(2);
    Admit(3, 3, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[3]));
    for (ULONG Round = 0; Round < 6; ++Round)
    {
        ULONG Waiting = Head == 1 ? 3 : Head - 1;
        ULONGLONG Now = KeQueryInterruptTime();

        ExpectedDevice = Packets[Head].Device;
        Tick(Now, 0);
        Tick(Now + 19999999, 0);
        Tick(Now + 20000000, 1);
        HOST_CHECK(Adapter.TdrWorkFence == Packets[Head].SubmissionFenceId);
        DuringWait = AnswerOnly;
        HOST_CHECK(HostRunWorkItems() == 1);
        DuringWait = NULL;
        HOST_CHECK(!Resets && Attempts == Round + 1);
        HOST_CHECK(NextId() == Waiting);
        if (NextId() != Waiting)
            return;
        Dispatch(Waiting);
        HOST_CHECK(NextId() == Head);
        if (NextId() != Head)
            return;
        Dispatch(Head);
        HOST_CHECK(!NextId() && !Terminal[1] && !Terminal[2] && !Terminal[3]);
        Head = Waiting;
    }
    HOST_CHECK(Runs[1] == 5 && Runs[2] == 5 && Runs[3] == 4);
    Notify(2, 0, TRUE);
    Dispatch(3);
    Notify(3, 0, TRUE);
    End(3);
}

static VOID CheckWaitingTurn(VOID)
{
    StartTimeout(2);
    Admit(3, 2, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[3]));
    Timeout();
    HOST_CHECK(NextId() == 3 && !Resets);
    if (NextId() != 3)
        return;
    Dispatch(3);
    Notify(3, 0, TRUE);
    HOST_CHECK(Success[3] == 1 && !Terminal[1] && !Terminal[2]);
    Dispatch(1);
    Dispatch(2);
    Notify(2, 0, TRUE);
    End(3);
}

static VOID CheckResetReplay(BOOLEAN Physical, BOOLEAN Answered)
{
    DXGKRNL_SUBMIT_DMA_BUFFER Tail = {0};
    DXGKVMM_ALLOCATION Allocation = {0};
    PDXGKVMM_ALLOCATION References[] = {&Allocation};
    ULONG Fence, Old;
    ULONGLONG Cookie;
    PDXGMMS2_SCHEDULER_INTERFACE_V1 Sched = &Adapter.Mms2SchedulerInterface;

    StartTimeout(1);
    Miniport.InitData.s.DxgkDdiSubmitCommand = SubmitPhysical;
    PhysicalPresent = Physical;
    FixedSubmission = TRUE;
    Admit(2, 2, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    FixedSubmission = PhysicalPresent = FALSE;
    Dispatch(2);
    Old = Packets[2].SubmissionFenceId;
    Tail.Adapter = &Adapter;
    Tail.Device = &Devices[2];
    Tail.SubmissionFenceId = Old;
    Tail.FenceIdentityOwned = TRUE;
    Tail.SignalFenceValue = 71;
    Tail.AllocationReferenceList = References;
    Tail.AllocationReferenceCount = 1;
    KeInitializeMutex(&Allocation.ResidencyLock, 0);
    Allocation.LastRefEpoch = Adapter.SubmittedFenceIdentityEpoch;
    Allocation.LastRefFenceId[0] = Allocation.LastWriteFenceId[0] = Old;
    Packets[2].Tracked = TRUE;
    Packets[2].TrackerReservation = &Tail;
    Packets[2].TrackerOwnsDmaBuffer = TRUE;
    Packets[2].FenceIdentityReserved = FALSE;
    InsertTailList(&Adapter.SubmitDmaListHead, &Tail.ListEntry);
    Response = Silent;
    if (Physical)
    {
        LastAborted = 1;
        ExInitializeWorkItem(&Packets[1].CleanupWorkItem, VidSchpFaultCleanupWorker, &Packets[1]);
    }
    DuringWait = Answered ? AnswerOnly : NULL;
    Timeout();
    DuringWait = NULL;
    HOST_CHECK(Attempts == 1 && Request == 3 && Waits == 1);
    if (!Answered)
        CheckReset();
    else
    {
        HOST_CHECK(!Resets && !Recoveries);
        HOST_CHECK(NextId() == 2);
        if (NextId() != 2)
            return;
    }
    HOST_CHECK(!Terminal[2] && !Monitored[2]);
    HOST_CHECK(!DxgkIsSubmittedFenceIdentity(&Adapter, 0, Old));
    HOST_CHECK(MemoryWait(Old) == STATUS_IO_TIMEOUT);
    HOST_CHECK(Engines[0].DispatchRing[1].Preempted);
    Dispatch(2);
    Fence = Packets[2].SubmissionFenceId;
    HOST_CHECK(Fence > Request && LastFence == Fence);
    if (!Answered)
        HOST_CHECK(Adapter.NodeResetSubmittedFenceId[0] == Fence);
    HOST_CHECK(Tail.SubmissionFenceId == Fence && Tail.SignalFenceValue == 71);
    HOST_CHECK(Allocation.LastRefFenceId[0] == Fence && Allocation.LastWriteFenceId[0] == Fence);
    HOST_CHECK(Adapter.NodeLastSubmittedFenceId[0] == Fence);
    HOST_CHECK(Sched->GetOldestDispatchedOnEngine(&Provider, 0, &Old, &Cookie));
    HOST_CHECK(Old == Fence && Cookie == (ULONG_PTR)&Packets[2]);
    HOST_CHECK(Engines[0].LastDispatchFence == Fence);
    HOST_CHECK(MemoryWait(2) == STATUS_IO_TIMEOUT);
    Notify(2, 0, TRUE);
    HOST_CHECK(Success[2] && Monitored[2] == 2);
    HOST_CHECK(MemoryWait(2) == (Answered ? STATUS_IO_TIMEOUT : STATUS_SUCCESS));
    RemoveEntryList(&Tail.ListEntry);
    HOST_CHECK(Dxgmms2TimelineReleaseFence(&Provider.Timeline, Generation, 0, Tail.SubmissionFenceId));
    if (Answered)
    {
        Dispatch(1);
        Notify(1, 0, TRUE);
        HOST_CHECK(MemoryWait(2) == STATUS_SUCCESS);
    }
    End(2);
}

static NTSTATUS APIENTRY ReplayPaging(HANDLE Handle, const DXGKARG_SUBMITCOMMAND *Args)
{
    HOST_CHECK(Handle == &Adapter && Args->Flags.Paging && AtDdi == 1);
    HOST_CHECK(Args->Flags.Resubmission == (Runs[2] != 0));
    HOST_CHECK(Args->SubmissionFenceId == 2);
    ++Runs[2];
    ++Submitted;
    LastFence = Args->SubmissionFenceId;
    return STATUS_SUCCESS;
}

static VOID CheckMixedPaging(VOID)
{
    BOOLEAN PagingAborted = TRUE;

    StartTimeout(1);
    Miniport.InitData.s.DxgkDdiSubmitCommand = ReplayPaging;
    FixedSubmission = PagingSubmission = TRUE;
    Admit(2, 2, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    FixedSubmission = PagingSubmission = FALSE;
    Dispatch(2);
    Admit(3, 3, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[3]));
    HOST_CHECK(VidSchResetEngine(&Adapter, 0, FALSE, &PagingAborted) == STATUS_SUCCESS);
    HOST_CHECK(!PagingAborted && Resets == 1);
    HOST_CHECK(NextId() == 2 && Packets[2].SubmissionFenceId == 2);
    if (NextId() != 2)
        return;
    Dispatch(2);
    Notify(2, 0, TRUE);
    HOST_CHECK(Success[2] && !Terminal[1] && !Terminal[3]);
    HOST_CHECK(MemoryWait(1) == STATUS_IO_TIMEOUT);
    Dispatch(1);
    HOST_CHECK(LastFence > 3 && Runs[1] == 2);
    Dispatch(3);
    Notify(3, 0, TRUE);
    End(3);
}

static NTSTATUS AdmitFixedDuringWait(VOID)
{
    FixedSubmission = TRUE;
    Admit(2, 2, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    FixedSubmission = FALSE;
    HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[2]));
    return AnswerOnly();
}

static VOID CheckLateFixed(VOID)
{
    ULONGLONG Cookie;
    DXGMMS2_SCHEDULER_CLAIM_V1 Claim = {sizeof(Claim), DXGMMS2_SCHEDULER_VERSION_1};
    PDXGMMS2_SCHEDULER_INTERFACE_V1 Sched = &Adapter.Mms2SchedulerInterface;

    StartTimeout(1);
    DuringWait = AdmitFixedDuringWait;
    Timeout();
    DuringWait = NULL;
    HOST_CHECK(Sched->PeekNextPacket(&Provider, 0, &Cookie) && Cookie == (ULONG_PTR)&Packets[2]);
    HOST_CHECK(Sched->ClaimNextPacket(&Provider, 0, &Claim) == STATUS_SUCCESS);
    HOST_CHECK(Claim.PacketCookie == (ULONG_PTR)&Packets[2] && Claim.SubmissionFenceId == Packets[2].SubmissionFenceId);
    HOST_CHECK(Sched->CompleteDispatch(&Provider, 0, Claim.ClaimToken, STATUS_SUCCESS) == STATUS_SUCCESS);
    if (Claim.SubmissionFenceId != Packets[2].SubmissionFenceId || NextId() != 2)
        return;
    Dispatch(2);
    Dispatch(1);
    Notify(1, 0, TRUE);
    End(2);
}

static VOID CheckRollbackFixed(VOID)
{
    PDXGMMS2_SCHEDULER_INTERFACE_V1 Sched = &Adapter.Mms2SchedulerInterface;
    ULONGLONG Cookies[2];
    KIRQL Old;
    ULONG Count;

    FixedSubmission = TRUE;
    StartTimeout(2);
    FixedSubmission = FALSE;
    HOST_CHECK(Dxgmms2TimelineReserveFence(&Provider.Timeline, Generation, 0, 4));
    KeAcquireSpinLock(&Engines[0].QueueLock, &Old);
    HOST_CHECK(VidSchpTryTransitionEngine(&Engines[0], VidSchEngineRunning, VidSchEngineResetting));
    HOST_CHECK(Sched->ResetDispatched(&Provider, 0, Cookies, 2, &Count) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Count == 0 && Provider.Timeline.LiveIdentityCount == 3);
    HOST_CHECK(Provider.Timeline.NextFenceId == 2 && !Adapter.WithdrawnDma.Next);
    HOST_CHECK(DxgkIsSubmittedFenceIdentity(&Adapter, 0, 1) && DxgkIsSubmittedFenceIdentity(&Adapter, 0, 2));
    KeReleaseSpinLock(&Engines[0].QueueLock, Old);
    HOST_CHECK(Dxgmms2TimelineReleaseFence(&Provider.Timeline, Generation, 0, 4));
    VidSchAbortAllPackets(&Adapter, STATUS_DEVICE_REMOVED);
    End(2);
}

static VOID Report(PCSTR Name)
{
    static unsigned int Checks, Failures;

    printf("%s %u checks, %u failures\n", Name, HostChecks - Checks, HostCheckFailures - Failures);
    Checks = HostChecks;
    Failures = HostCheckFailures;
}

int main(void)
{
    CheckExemptHead(TRUE);
    CheckExemptHead(FALSE);
    CheckCompletedHead();
    Report("exempt head");
    CheckProgress(FALSE);
    CheckProgress(TRUE);
    CheckEngineDeadlines();
    Report("engine progress");
    CheckPagingProgress();
    Report("paging progress");
    CheckFixed(FALSE, FALSE, TRUE);
    CheckFixed(FALSE, FALSE, FALSE);
    CheckFixed(TRUE, FALSE, FALSE);
    CheckFixed(TRUE, TRUE, FALSE);
    Report("fixed fences");
    CheckLateAnswer();
    Report("late answer");
    CheckRetry(TRUE);
    Report("dispatch claim");
    CheckRetry(FALSE);
    Report("next tick");
    CheckFenceOrder();
    Report("priority order");
    CheckContention(FALSE);
    CheckContention(TRUE);
    Report("engine contention");
    CheckWaitingTurn();
    CheckTurns(FALSE);
    CheckTurns(TRUE);
    CheckFullTurns();
    Report("context turns");
    CheckResetReplay(FALSE, FALSE);
    CheckResetReplay(TRUE, FALSE);
    CheckResetReplay(FALSE, TRUE);
    CheckMixedPaging();
    CheckLateFixed();
    CheckRollbackFixed();
    Report("reset replay");
    return HOST_CHECK_DONE();
}
