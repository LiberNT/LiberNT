/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise priority preemption against the scheduler queue and fence timeline
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgmms2/scheduler_core.c"
#include "drivers/directx/dxgmms2/timeline_core.c"
#include "drivers/directx/dxgmms2/priority_preemption.h"
#include <hostrt.h>

#define VIRTUAL (DXGMMS2_SCHEDULER_ADMIT_VIRTUAL | DXGMMS2_SCHEDULER_ADMIT_UNBOUND_FENCE)
#define NORMAL D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL
#define HIGHER D3DKMT_SCHEDULINGPRIORITYCLASS_REALTIME

static DXGMMS2_PREEMPTION_STATE State;
static DXGMMS2_PREEMPTION_PACKET Details[6];
static DXGMMS2_SCHED_CORE Core;
static DXGMMS2_SCHED_PACKET Packets[6];
static DXGMMS2_SCHED_ENGINE *Engine = &Core.Engines[0];

static VOID
Start(VOID)
{
    RtlZeroMemory(&State, sizeof(State));
    RtlZeroMemory(Details, sizeof(Details));
    State.SchedulingCaps.PreemptionAware = 1;
    State.SchedulingCaps.MultiEngineAware = 1;
    State.SoftwareDma = TRUE;
    State.PreemptCommandAvailable = TRUE;
    State.PreemptionCaps.GraphicsPreemptionGranularity = D3DKMDT_GRAPHICS_PREEMPTION_PIXEL_BOUNDARY;
    Dxgmms2SchedCoreInitialize(&Core);
    HOST_CHECK(Dxgmms2SchedCoreStart(&Core, 1) == STATUS_SUCCESS);
}

static VOID
Admit(ULONG Id, ULONG Owner, LONG Priority, ULONG Flags)
{
    DXGMMS2_SCHEDULER_ADMIT_INFO_V1 Info = {0};
    ULONG Fence;

    Details[Id].PacketCookie = Id;
    Details[Id].PriorityClass = Priority;
    Info.PacketCookie = Id;
    Info.OwnerCookie = Owner;
    Info.Flags = Flags;
    Info.Priority = Priority;
    HOST_CHECK(Dxgmms2SchedCoreAdmit(&Core, &Info, &Packets[Id], &Fence) == STATUS_SUCCESS);
    HOST_CHECK(Fence != 0 && Fence == Packets[Id].SubmissionFenceId);
}

static VOID
Ready(ULONG Id)
{
    HOST_CHECK(Dxgmms2SchedCoreMarkReady(&Core, 0, Id) == STATUS_SUCCESS);
}

static VOID
Dispatch(ULONG Id, NTSTATUS Status)
{
    DXGMMS2_SCHEDULER_CLAIM_V1 Claim = {0};
    PDXGMMS2_SCHED_PACKET Failed;

    HOST_CHECK(Dxgmms2SchedCoreClaim(&Core, 0, &Claim));
    HOST_CHECK(Claim.PacketCookie == Id);
    HOST_CHECK(Dxgmms2SchedCorePublishDispatch(&Core, 0, Claim.ClaimToken) == STATUS_SUCCESS);
    HOST_CHECK(Dxgmms2SchedCoreCompleteDispatch(&Core, 0, Claim.ClaimToken, Status, &Failed) == STATUS_SUCCESS);
    HOST_CHECK(Failed == NULL);
}

static VOID
Running(ULONG Id)
{
    Admit(Id, Id, NORMAL, VIRTUAL);
    Ready(Id);
    Dispatch(Id, STATUS_SUCCESS);
}

static ULONGLONG
Target(VOID)
{
    DXGMMS2_PREEMPTION_PACKET Snapshot[RTL_NUMBER_OF(Details)];
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    for (Entry = Engine->RunQueue.Flink; Entry != &Engine->RunQueue; Entry = Entry->Flink)
    {
        PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);
        Snapshot[Count++] = Details[Packet->PacketCookie];
    }
    HOST_CHECK(Engine->PendingPacketCount == Count);
    return Dxgmms2PriorityPreemptionTarget(&Core, 0, &State, Snapshot, Count);
}

static VOID
Transition(ULONG Old, ULONG New)
{
    HOST_CHECK(Dxgmms2SchedCoreSetEngineState(&Core, 0, Old, New, NULL) == STATUS_SUCCESS);
}

static VOID
Request(ULONG Fence)
{
    if (Target() != 0)
    {
        Transition(Dxgmms2EngineRunning, Dxgmms2EnginePreempting);
        State.PendingFenceId = Fence;
    }
}

static VOID
CheckRequest(VOID)
{
    Start();
    Running(1);
    Running(2);
    Admit(3, 3, HIGHER, VIRTUAL);
    Details[1].SpareFenceId = 4;
    Details[2].SpareFenceId = 5;
    Ready(3);
    Request(9);
    HOST_CHECK(Engine->State == Dxgmms2EnginePreempting);
    HOST_CHECK(State.PendingFenceId == 9);
    Request(10);
    HOST_CHECK(State.PendingFenceId == 9);
    HOST_CHECK(!Target());
}

static VOID
CheckDecision(VOID)
{
    DXGMMS2_PREEMPTION_STATE Saved;
    DXGMMS2_SCHEDULER_CLAIM_V1 Claim = {0};
    ULONG Mode;

    Start();
    Admit(1, 1, HIGHER, VIRTUAL);
    Ready(1);
    HOST_CHECK(!Target());
    Start();
    Running(1);
    Running(2);
    Admit(3, 3, HIGHER, VIRTUAL);
    Details[1].SpareFenceId = 4;
    Details[2].SpareFenceId = 5;
    HOST_CHECK(!Target());
    Ready(3);
    HOST_CHECK(Target() == 3);
    HOST_CHECK(Target() == 3);
    HOST_CHECK(Engine->State == Dxgmms2EngineRunning && Engine->PendingPacketCount == 3);
    HOST_CHECK(Packets[1].SubmissionFenceId == 1 && Packets[2].SubmissionFenceId == 2 && Packets[3].SubmissionFenceId == 3);
    HOST_CHECK(!Dxgmms2SchedCoreClaim(&Core, 0, &Claim));

    Saved = State;
    State.SchedulingCaps.PreemptionAware = 0;
    HOST_CHECK(!Target());
    State = Saved;
    State.SchedulingCaps.MultiEngineAware = 0;
    HOST_CHECK(!Target());
    State = Saved;
    State.PreemptCommandAvailable = FALSE;
    HOST_CHECK(!Target());
    State = Saved;
    State.SoftwareDma = FALSE;
    HOST_CHECK(!Target());
    State = Saved;
    State.PendingFenceId = 10;
    HOST_CHECK(!Target());
    State = Saved;
    State.Completing = TRUE;
    HOST_CHECK(!Target());
    State = Saved;
    State.ResetHeld = TRUE;
    HOST_CHECK(!Target());
    State = Saved;
    State.Stopping = TRUE;
    HOST_CHECK(!Target());
    State = Saved;
    State.NodeOrdinal = 1;
    HOST_CHECK(!Target());
    State = Saved;
    Dxgmms2SchedCoreSetAdmission(&Core, FALSE);
    HOST_CHECK(!Target());
    Dxgmms2SchedCoreSetAdmission(&Core, TRUE);
    for (Mode = 0; Mode < Dxgmms2EngineStateCount; ++Mode)
    {
        Engine->State = Mode;
        HOST_CHECK((Target() != 0) == (Mode == Dxgmms2EngineRunning));
    }
    Engine->State = Dxgmms2EngineRunning;
    HOST_CHECK(!Dxgmms2PriorityPreemptionTarget(&Core, 1, &State, Details + 1, 3));
    HOST_CHECK(!Dxgmms2PriorityPreemptionTarget(&Core, 0, &State, Details + 1, 2));
    HOST_CHECK(!Dxgmms2PriorityPreemptionTarget(&Core, 0, &State, Details, 3));

    State.PreemptionCaps.GraphicsPreemptionGranularity = D3DKMDT_GRAPHICS_PREEMPTION_NONE;
    HOST_CHECK(!Target());
    State.PreemptionCaps.GraphicsPreemptionGranularity = D3DKMDT_GRAPHICS_PREEMPTION_DMA_BUFFER_BOUNDARY;
    HOST_CHECK(Target() == 3);
    State.PreemptionCaps.GraphicsPreemptionGranularity = D3DKMDT_GRAPHICS_PREEMPTION_PRIMITIVE_BOUNDARY;
    HOST_CHECK(Target() == 3);
    State.PreemptionCaps.ComputePreemptionGranularity = D3DKMDT_COMPUTE_PREEMPTION_DMA_BUFFER_BOUNDARY;
    HOST_CHECK(Target() == 3);
    State.PreemptionCaps.ComputePreemptionGranularity = D3DKMDT_COMPUTE_PREEMPTION_DISPATCH_BOUNDARY;
    HOST_CHECK(Target() == 3);
    State.PreemptionCaps.GraphicsPreemptionGranularity = D3DKMDT_GRAPHICS_PREEMPTION_NONE;
    HOST_CHECK(!Target());
    State = Saved;

    Details[3].PriorityClass = NORMAL;
    HOST_CHECK(!Target());
    Details[3].PriorityClass = D3DKMT_SCHEDULINGPRIORITYCLASS_IDLE;
    HOST_CHECK(!Target());
    Details[3].PriorityClass = HIGHER;
    Details[1].PriorityClass = HIGHER;
    HOST_CHECK(!Target());
    Details[1].PriorityClass = NORMAL;
    Details[2].PriorityClass = HIGHER;
    HOST_CHECK(!Target());
    Details[2].PriorityClass = NORMAL;
    Packets[3].Priority = Packets[1].Priority;
    HOST_CHECK(Target() == 3);

    Details[1].SpareFenceId = 0;
    HOST_CHECK(!Target());
    Details[1].SpareFenceId = 1;
    HOST_CHECK(!Target());
    Details[1].SpareFenceId = 3;
    HOST_CHECK(!Target());
    Details[1].SpareFenceId = 5;
    HOST_CHECK(!Target());
    Details[1].SpareFenceId = 6;
    HOST_CHECK(!Target());
    Details[1].SpareFenceId = 4;
    HOST_CHECK(Target() == 3);
    Details[1].SpareFenceId = 0x80000001u;
    Details[2].SpareFenceId = 0x80000002u;
    HOST_CHECK(!Target());
    Details[1].SpareFenceId = 4;
    Details[2].SpareFenceId = 5;
    Details[3].PriorityClass = (D3DKMT_SCHEDULINGPRIORITYCLASS)-1;
    HOST_CHECK(!Target());
}

static VOID
CheckBarriers(VOID)
{
    DXGMMS2_SCHEDULER_CLAIM_V1 Claim = {0};

    Start();
    Running(1);
    Details[1].SpareFenceId = 5;
    Admit(2, 2, HIGHER, 0);
    Admit(3, 3, HIGHER, VIRTUAL);
    Ready(3);
    HOST_CHECK(!Target());
    Start();
    Running(1);
    Details[1].SpareFenceId = 5;
    Admit(2, 2, NORMAL, VIRTUAL);
    Admit(3, 3, HIGHER, VIRTUAL);
    Ready(3);
    HOST_CHECK(Target() == 3);
    HOST_CHECK(Dxgmms2SchedCoreClaim(&Core, 0, &Claim));
    HOST_CHECK(!Target());
    HOST_CHECK(Dxgmms2SchedCorePublishDispatch(&Core, 0, Claim.ClaimToken) == STATUS_SUCCESS);
    HOST_CHECK(!Target());
    Start();
    Running(1);
    Admit(2, 1, HIGHER, VIRTUAL);
    Ready(2);
    Details[1].SpareFenceId = 3;
    HOST_CHECK(!Target());
    Start();
    Running(1);
    Admit(2, 2, HIGHER, VIRTUAL);
    Ready(2);
    Admit(3, 3, NORMAL, 0);
    Details[1].SpareFenceId = 4;
    HOST_CHECK(!Target());
    Start();
    Admit(1, 1, NORMAL, 0);
    Dispatch(1, STATUS_SUCCESS);
    Admit(2, 2, HIGHER, VIRTUAL);
    Ready(2);
    Details[1].SpareFenceId = 3;
    HOST_CHECK(!Target());
    Start();
    Admit(1, 1, NORMAL, DXGMMS2_SCHEDULER_ADMIT_PAGING);
    Dispatch(1, STATUS_SUCCESS);
    Admit(2, 2, HIGHER, VIRTUAL);
    Ready(2);
    Details[1].SpareFenceId = 3;
    HOST_CHECK(!Target());
    Start();
    Running(1);
    Admit(2, 2, NORMAL, VIRTUAL);
    Ready(2);
    Dispatch(2, STATUS_INVALID_PARAMETER);
    Admit(3, 3, HIGHER, VIRTUAL);
    Ready(3);
    Details[1].SpareFenceId = 4;
    Details[2].SpareFenceId = 5;
    HOST_CHECK(!Target());
}

static ULONG
Acknowledge(ULONG RequestId, ULONG Completed)
{
    PDXGMMS2_SCHED_PACKET Batch[RTL_NUMBER_OF(Packets)];
    ULONG Count, Index;

    if (!RequestId || State.PendingFenceId != RequestId)
        return 0;
    Transition(Dxgmms2EnginePreempting, Dxgmms2EnginePreempted);
    State.PendingFenceId = 0;
    Count = Dxgmms2SchedCoreNotifyCompletion(&Core, 0, Completed, Batch, RTL_NUMBER_OF(Batch));
    for (Index = 0; Index < Count; ++Index)
        HOST_CHECK((LONG)(Completed - Batch[Index]->SubmissionFenceId) >= 0);
    Count = Dxgmms2SchedCoreResetDispatched(&Core, 0, Batch, RTL_NUMBER_OF(Batch));
    for (Index = 0; Index < Count; ++Index)
    {
        HOST_CHECK(Batch[Index]->FenceBound && !Batch[Index]->Dispatched);
    }
    Transition(Dxgmms2EnginePreempted, Dxgmms2EngineIdle);
    return Count;
}

static VOID
CheckProgress(VOID)
{
    PDXGMMS2_SCHED_PACKET Batch[4];

    CheckRequest();
    HOST_CHECK(Acknowledge(9, 0) == 2);
    Dispatch(1, STATUS_SUCCESS);
    Dispatch(2, STATUS_SUCCESS);
    HOST_CHECK(Target() == 3);
    HOST_CHECK(Dxgmms2SchedCoreNotifyCompletion(&Core, 0, 1, Batch, 4) == 1 && Batch[0] == &Packets[1]);
    HOST_CHECK(Target() == 3);

    CheckRequest();
    HOST_CHECK(!Acknowledge(8, 0) && State.PendingFenceId == 9);
    HOST_CHECK(Acknowledge(9, 1) == 1);
    HOST_CHECK(!Acknowledge(9, 1));
    HOST_CHECK(Engine->LastCompletedFenceId == 1 && Core.TotalPackets == 2);
    Dispatch(2, STATUS_SUCCESS);
    HOST_CHECK(Target() == 3);
    HOST_CHECK(Dxgmms2SchedCoreNotifyCompletion(&Core, 0, 2, Batch, 4) == 1 && Batch[0] == &Packets[2]);
    Dispatch(3, STATUS_SUCCESS);
    HOST_CHECK(Dxgmms2SchedCoreNotifyCompletion(&Core, 0, 3, Batch, 4) == 1 && Batch[0] == &Packets[3]);
    Running(4);
    Admit(5, 5, HIGHER, VIRTUAL);
    Ready(5);
    Details[4].SpareFenceId = 6;
    HOST_CHECK(Target() == 5);

    CheckRequest();
    HOST_CHECK(Dxgmms2SchedCoreNotifyCompletion(&Core, 0, 2, Batch, 4) == 2);
    HOST_CHECK(!Target() && State.PendingFenceId == 9);
    HOST_CHECK(Acknowledge(9, 2) == 0);
    HOST_CHECK(Core.TotalPackets == 1 && Engine->LastCompletedFenceId == 2);
    Dispatch(3, STATUS_SUCCESS);
    HOST_CHECK(Dxgmms2SchedCoreNotifyCompletion(&Core, 0, 3, Batch, 4) == 1 && Batch[0] == &Packets[3]);
}

static VOID
CheckFenceOrder(VOID)
{
    static DXGMMS2_TIMELINE_CONTEXT Timeline;
    DXGMMS2_FENCE_SNAPSHOT_V1 Snapshot = {0};
    PDXGMMS2_SCHED_PACKET Batch[3];
    ULONGLONG Next;
    ULONG Generation, Id;

    Start();
    Running(1);
    Admit(2, 2, HIGHER, VIRTUAL);
    Ready(2);
    HOST_CHECK(!Target());
    Dxgmms2TimelineInitialize(&Timeline);
    HOST_CHECK(Dxgmms2TimelineStart(&Timeline, 1) == STATUS_SUCCESS);
    Generation = Timeline.Generation;
    Snapshot.Size = DXGMMS2_FENCE_SNAPSHOT_V1_SIZE;
    Snapshot.Version = DXGMMS2_SCHEDULER_TIMELINE_VERSION_1;
    for (Id = 1; Id <= 3; Id++)
    {
        HOST_CHECK(Dxgmms2TimelineAllocateFence(&Timeline, Generation) == Id);
        HOST_CHECK(Dxgmms2TimelineReserveFence(&Timeline, Generation, 0, Id));
    }
    HOST_CHECK(Dxgmms2TimelinePublishFence(&Timeline, Generation, 0, 1));
    Details[1].SpareFenceId = 3;
    HOST_CHECK(Target() == 2);
    Request(Dxgmms2TimelineAllocateFence(&Timeline, Generation));
    HOST_CHECK(Dxgmms2TimelineNotifyFenceCompletion(&Timeline, Generation, 0, 0, DXGMMS2_TIMELINE_NOTIFY_PREEMPTED, &Snapshot) == STATUS_SUCCESS);
    HOST_CHECK(Snapshot.LastCompletedFence == 0);
    HOST_CHECK(Acknowledge(4, 0) == 1);
    HOST_CHECK(Dxgmms2SchedCorePeekNext(&Core, 0, &Next) && Next == 1);
    HOST_CHECK(Packets[1].FenceBound && Packets[1].SubmissionFenceId == 1);
    HOST_CHECK(Packets[2].SubmissionFenceId == 2);

    /* Counterfactual: completing 2 ahead of an unchanged replay of 1 covers both. */
    HOST_CHECK(Dxgmms2TimelineNotifyFenceCompletion(&Timeline, Generation, 0, 2, 0, &Snapshot) == STATUS_DATA_ERROR);
    HOST_CHECK(Dxgmms2TimelinePublishFence(&Timeline, Generation, 0, 2));
    HOST_CHECK(Dxgmms2TimelineNotifyFenceCompletion(&Timeline, Generation, 0, 2, 0, &Snapshot) == STATUS_SUCCESS);
    HOST_CHECK(Dxgmms2TimelineFenceReached(Snapshot.LastCompletedFence, 1));
    HOST_CHECK(!Dxgmms2TimelineFenceReached(Snapshot.LastCompletedFence, 3));
    HOST_CHECK(!Dxgmms2SchedCoreNotifyCompletion(&Core, 0, 2, Batch, 3));
    Dispatch(1, STATUS_SUCCESS);
    HOST_CHECK(Dxgmms2SchedCoreNotifyCompletion(&Core, 0, 0, Batch, 3) == 1 && Batch[0] == &Packets[1]);

    /* Model a separate queue with the urgent packet at 2 and a fresh, protected replay at 3. */
    Start();
    Engine->NextFenceId = 1;
    Admit(2, 2, HIGHER, VIRTUAL);
    Ready(2);
    Admit(1, 1, NORMAL, DXGMMS2_SCHEDULER_ADMIT_VIRTUAL);
    HOST_CHECK(Packets[2].SubmissionFenceId == 2 && Packets[1].SubmissionFenceId == 3);
    Dispatch(2, STATUS_SUCCESS);
    HOST_CHECK(Dxgmms2SchedCoreNotifyCompletion(&Core, 0, Snapshot.LastCompletedFence, Batch, 3) == 1);
    HOST_CHECK(Batch[0] == &Packets[2]);
    HOST_CHECK(Dxgmms2TimelinePublishFence(&Timeline, Generation, 0, 3));
    Dispatch(1, STATUS_SUCCESS);
    HOST_CHECK(!Dxgmms2SchedCoreNotifyCompletion(&Core, 0, 0, Batch, 3));
    HOST_CHECK(Dxgmms2TimelineNotifyFenceCompletion(&Timeline, Generation, 0, 3, 0, &Snapshot) == STATUS_SUCCESS);
    HOST_CHECK(Snapshot.LastCompletedFence == 3);
    HOST_CHECK(Dxgmms2SchedCoreNotifyCompletion(&Core, 0, Snapshot.LastCompletedFence, Batch, 3) == 1);
    HOST_CHECK(Batch[0] == &Packets[1] && Dxgmms2SchedCoreIsIdle(&Core));
    for (Id = 1; Id <= 3; Id++)
        HOST_CHECK(Dxgmms2TimelineReleaseFence(&Timeline, Generation, 0, Id));
    HOST_CHECK(Timeline.LiveIdentityCount == 0);
    HOST_CHECK(NT_SUCCESS(Dxgmms2TimelineBeginStop(&Timeline)));
    HOST_CHECK(NT_SUCCESS(Dxgmms2TimelineCompleteStop(&Timeline)));

    Start();
    Engine->NextFenceId = -3;
    Engine->LastCompletedFenceId = (ULONG)-3;
    Running(1);
    Admit(2, 2, HIGHER, VIRTUAL);
    Ready(2);
    Details[1].SpareFenceId = 1;
    HOST_CHECK(Packets[2].SubmissionFenceId == MAXULONG && Target() == 2);
    Details[1].SpareFenceId = 0;
    HOST_CHECK(!Target());
}

enum { Issue, NewReady, Complete, Preempted, Reset, Cancel, Stop, EventCount };
static ULONG Orders, Issued, Answered;

static VOID
CheckOrder(const ULONG *Order, ULONG Owner)
{
    PDXGMMS2_SCHED_PACKET Batch[4];
    BOOLEAN ResetSeen = FALSE, Pending = FALSE, Replaying = FALSE, Finished = FALSE;
    BOOLEAN Cancelled = FALSE, Ready4 = FALSE, Stopping = FALSE;
    ULONG Index, Count, Left = 4;
    ULONGLONG Winner;

    Start();
    Running(1);
    Running(2);
    Admit(3, 3, HIGHER, VIRTUAL);
    Ready(3);
    Admit(4, 4, HIGHER, VIRTUAL);
    Details[1].SpareFenceId = 5;
    Details[2].SpareFenceId = 6;
    for (Index = 0; Index < EventCount; ++Index)
    {
        switch (Order[Index])
        {
            case Issue:
                Request(9);
                Pending = !ResetSeen && !Stopping && (!Cancelled || Owner != 3 || Ready4);
                Issued += Pending;
                break;
            case NewReady:
                Ready4 = !ResetSeen && !(Cancelled && Owner == 4);
                HOST_CHECK(Dxgmms2SchedCoreMarkReady(&Core, 0, 4) == (Ready4 ? STATUS_SUCCESS : STATUS_NOT_FOUND));
                break;
            case Complete:
                Count = Dxgmms2SchedCoreNotifyCompletion(&Core, 0, 1, Batch, 4);
                HOST_CHECK(Count == (!ResetSeen && !Finished));
                if (Count)
                {
                    HOST_CHECK(Batch[0] == &Packets[1]);
                    Finished = TRUE;
                    --Left;
                }
                break;
            case Preempted:
                /* The preemption interrupt can report completion 1 before its ordinary completion DPC runs. */
                Count = Acknowledge(9, 1);
                HOST_CHECK(Count == Pending);
                if (Pending)
                {
                    if (!Finished)
                        --Left;
                    Finished = Replaying = TRUE;
                    Pending = FALSE;
                    ++Answered;
                }
                HOST_CHECK(!Acknowledge(9, 1));
                break;
            case Reset:
                State.ResetHeld = TRUE;
                Transition(Engine->State, Dxgmms2EngineResetting);
                State.PendingFenceId = 0;
                Pending = FALSE;
                HOST_CHECK(Dxgmms2SchedCoreAbortAll(&Core, TRUE, Batch, 4) == Left);
                Transition(Dxgmms2EngineResetting, Dxgmms2EngineResetComplete);
                Transition(Dxgmms2EngineResetComplete, Dxgmms2EngineIdle);
                State.ResetHeld = FALSE;
                Left = 0;
                ResetSeen = TRUE;
                break;
            case Cancel:
                Count = Dxgmms2SchedCoreCancelOwner(&Core, Owner, Batch, 4);
                HOST_CHECK(Count == (!ResetSeen && (Owner >= 3 || (Replaying && Owner == 2))));
                if (Count)
                    HOST_CHECK(Batch[0] == &Packets[Owner]);
                Left -= Count;
                Cancelled = TRUE;
                break;
            case Stop:
                State.Stopping = Stopping = TRUE;
                Dxgmms2SchedCoreSetAdmission(&Core, FALSE);
                if (Left)
                    HOST_CHECK(Dxgmms2SchedCoreStop(&Core) == STATUS_DEVICE_BUSY);
                break;
            default:
                HostFail("Invalid event %u", Order[Index]);
        }
        HOST_CHECK(Core.TotalPackets == Left);
        HOST_CHECK((State.PendingFenceId == 9) == Pending);
        HOST_CHECK((Engine->State == Dxgmms2EnginePreempting) == Pending);
        Winner = Cancelled && Owner == 3 ? (Ready4 ? 4 : 0) : 3;
        if (Pending || Replaying || Stopping || ResetSeen)
            Winner = 0;
        HOST_CHECK(Target() == Winner);
    }
    HOST_CHECK(Dxgmms2SchedCoreStop(&Core) == STATUS_SUCCESS);
    HOST_CHECK(!Target() && !Core.Started);
    ++Orders;
}

static VOID
Permute(ULONG *Order, ULONG Depth, ULONG Used)
{
    ULONG Index;

    if (Depth == EventCount)
    {
        for (Index = 1; Index <= 4; ++Index)
            CheckOrder(Order, Index);
        return;
    }
    for (Index = 0; Index < EventCount; ++Index)
    {
        if ((Used & (1u << Index)) == 0)
        {
            Order[Depth] = Index;
            Permute(Order, Depth + 1, Used | (1u << Index));
        }
    }
}

int
main(void)
{
    ULONG Order[EventCount];

    CheckRequest();
    CheckDecision();
    CheckBarriers();
    CheckProgress();
    CheckFenceOrder();
    Permute(Order, 0, 0);
    HOST_CHECK(Orders == 5040 * 4);
    HOST_CHECK(Issued == 6468);
    HOST_CHECK(Answered == 2436);
    return HOST_CHECK_DONE();
}
