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
    FixedSubmission = Tracked;
    Admit(2, 2, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    FixedSubmission = FALSE;
    Dispatch(2);
    if (Tracked)
    {
        Tail.SubmissionFenceId = Packets[2].SubmissionFenceId;
        Tail.Device = &Devices[2];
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
        Notify(2, 0, TRUE);
        HOST_CHECK(Success[2] == 1);
    }
    End(2);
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
        Tick(41000099, 0);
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
    FixedSubmission = TRUE;
    Admit(1, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    FixedSubmission = FALSE;
    Packets[1].VirtualAddressing = FALSE;
    Packets[1].SubmitFlags = VIDSCH_SUBMITFLAG_PAGING;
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
    HOST_CHECK(Args->Flags.Present && Args->SubmissionFenceId == LastFence + 1);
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
    Dispatch(1);
    if (Claim)
        Dispatch(2);
    Notify(Claim ? 2 : 1, 0, TRUE);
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
    return HOST_CHECK_DONE();
}
