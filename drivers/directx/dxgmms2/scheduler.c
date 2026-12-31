/*
 * PROJECT:     LiberNT WDDM 2.x Graphics Memory Manager and Scheduler
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Typed scheduler ownership interface exported to dxgkrnl
 *
 * dxgmms2 owns the run queues; dxgkrnl owns packet content and the miniport
 * DDI calls.  Every entry point here validates its typed request, takes the
 * scheduler spinlock, mutates the core, and releases the lock before
 * returning, so no dxgmms2 lock is ever held across a dxgkrnl or miniport
 * call.  Retirement records are produced under the same lock and drained
 * separately, which keeps the exactly-once terminal guarantee.
 */

#include "dxgmms2_private.h"
#include <windef.h>
#include <d3dkmddi.h>
#include "priority_preemption.h"

static PDXGMMS2_ADAPTER_CONTEXT
Dxgmms2SchedulerContext(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = (PDXGMMS2_ADAPTER_CONTEXT)Scheduler;

    if (Context == NULL || Context->Signature != DXGMMS2_ADAPTER_SIGNATURE)
        return NULL;
    return Context;
}

static VOID
Dxgmms2SchedulerReleaseReplayLocked(
    _Inout_ PDXGMMS2_ADAPTER_CONTEXT Context,
    _Inout_ PDXGMMS2_SCHED_PACKET Packet)
{
    if (Packet->ReplayFenceId)
    {
        ULONG Generation = (ULONG)ReadAcquire(&Context->Timeline.Generation);
        BOOLEAN Released = Dxgmms2TimelineReleaseFence(&Context->Timeline, Generation, Packet->NodeOrdinal, Packet->ReplayFenceId);

        ASSERT(Released);
        /* A committed replay slot already advanced the engine's admission watermark. */
        Packet->ReplayFenceId = 0;
    }
}

static ULONG
Dxgmms2SchedulerReserveReplayLocked(
    _Inout_ PDXGMMS2_ADAPTER_CONTEXT Context,
    _In_ ULONG Generation,
    _In_ ULONG Node)
{
    ULONG Fence = Dxgmms2TimelineAllocateFence(&Context->Timeline, Generation);

    if (Fence && !Dxgmms2TimelineReserveFence(&Context->Timeline, Generation, Node, Fence))
    {
        (VOID)Dxgmms2TimelineReturnFence(&Context->Timeline, Generation, Fence);
        return 0;
    }
    return Fence;
}

static ULONG
Dxgmms2SchedulerPlanTimeoutLocked(
    _Inout_ PDXGMMS2_ADAPTER_CONTEXT Context,
    _Inout_ DXGMMS2_PREEMPTION_STATE *State)
{
    ULONG Node = State->NodeOrdinal;
    PDXGMMS2_SCHED_CORE Core = &Context->SchedulerCore;
    PDXGMMS2_SCHED_ENGINE Engine = &Core->Engines[Node];
    DXGMMS2_PREEMPTION_PACKET *Slots = Context->PreemptionSnapshot;
    ULONG Generation = (ULONG)ReadAcquire(&Context->Timeline.Generation);
    ULONG Request, Previous, Oldest, Count = 0;
    BOOLEAN Valid = TRUE;
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(!KeTestSpinLock(&Context->SchedulerLock));
    State->RetryTimeout = TRUE;
    State->FixedFences = FALSE;
    if (!Core->Started || !Core->AdmissionOpen || Engine->State != Dxgmms2EngineRunning || IsListEmpty(&Engine->RunQueue))
        return 0;
    ASSERT(Engine->PendingPacketCount != 0);
    ASSERT(Engine->PendingPacketCount <= RTL_NUMBER_OF(Context->PreemptionSnapshot));
    Oldest = CONTAINING_RECORD(Engine->RunQueue.Flink, DXGMMS2_SCHED_PACKET, Entry)->SubmissionFenceId;
    for (Entry = Engine->RunQueue.Flink; Entry != &Engine->RunQueue; Entry = Entry->Flink)
    {
        PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);

        if (Packet->Claimed || Packet->ReplayFenceId || Packet->PriorityTarget ||
            (Entry == Engine->RunQueue.Flink && !Packet->Dispatched))
            return 0;
        if (!(Packet->Flags & DXGMMS2_SCHEDULER_ADMIT_UNBOUND_FENCE) ||
            (!Packet->Dispatched && Packet->FenceBound) || !NT_SUCCESS(Packet->DeferredStatus))
        {
            State->RetryTimeout = FALSE;
            State->FixedFences = TRUE;
            return 0;
        }
    }
    State->RetryTimeout = FALSE;
    Request = Dxgmms2TimelineAllocateFence(&Context->Timeline, Generation);
    if (!Request)
        return 0;
    Previous = Request;
    while (Valid && Count < Engine->PendingPacketCount)
    {
        ULONG Fence = Dxgmms2SchedulerReserveReplayLocked(Context, Generation, Node);

        if (!Fence)
            break;
        Slots[Count++].SpareFenceId = Fence;
        Valid = (LONG)(Fence - Previous) > 0 && (LONG)(Fence - Oldest) > 0 &&
                (!Engine->LastCompletedFenceId || (LONG)(Fence - Engine->LastCompletedFenceId) > 0);
        Previous = Fence;
    }
    if (Valid && Count == Engine->PendingPacketCount &&
        NT_SUCCESS(Dxgmms2SchedCoreSetEngineState(Core, Node, Dxgmms2EngineRunning, Dxgmms2EnginePreempting, NULL)))
    {
        ULONG Index = 0;

        for (Entry = Engine->RunQueue.Flink; Entry != &Engine->RunQueue; Entry = Entry->Flink)
        {
            PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);
            ULONG Fence = Slots[Index++].SpareFenceId;

            if (Packet->Dispatched)
                Packet->ReplayFenceId = Fence;
            else
            {
                BOOLEAN Released = Dxgmms2TimelineReleaseFence(&Context->Timeline, Generation, Node, Packet->SubmissionFenceId);

                ASSERT(Released);
                Packet->SubmissionFenceId = Fence;
            }
        }
        ASSERT(Index == Count);
        Engine->LastSubmittedFenceId = Previous;
        Engine->NextFenceId = (LONG)Previous;
        return Request;
    }
    while (Count)
    {
        ULONG Fence = Slots[--Count].SpareFenceId;
        BOOLEAN Released = Dxgmms2TimelineReleaseFence(&Context->Timeline, Generation, Node, Fence);

        ASSERT(Released);
        (VOID)Dxgmms2TimelineReturnFence(&Context->Timeline, Generation, Fence);
    }
    (VOID)Dxgmms2TimelineReturnFence(&Context->Timeline, Generation, Request);
    return 0;
}

static ULONG
Dxgmms2SchedulerPlanPriorityLocked(
    _Inout_ PDXGMMS2_ADAPTER_CONTEXT Context,
    _In_ const DXGMMS2_PREEMPTION_STATE *State,
    _In_ PDXGMMS2_READ_CLASS ReadClass)
{
    PDXGMMS2_SCHED_CORE Core = &Context->SchedulerCore;
    ULONG Node = State->NodeOrdinal;
    PDXGMMS2_SCHED_ENGINE Engine = &Core->Engines[Node];
    DXGMMS2_PREEMPTION_PACKET *Snapshot = Context->PreemptionSnapshot;
    ULONG Generation = (ULONG)ReadAcquire(&Context->Timeline.Generation);
    ULONG Next = (ULONG)ReadAcquire(&Context->Timeline.NextFenceId);
    ULONG Reservations[16];
    PLIST_ENTRY Entry;
    PDXGMMS2_SCHED_PACKET Winner = NULL;
    ULONG Index, Count = 0, Running = 0, Reserved = 0;
    ULONGLONG Target;
    ULONG Request;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(!KeTestSpinLock(&Context->SchedulerLock));
    if (Engine->State != Dxgmms2EngineRunning || Engine->PendingPacketCount < 2)
        return 0;
    for (Entry = Engine->RunQueue.Flink; Entry != &Engine->RunQueue; Entry = Entry->Flink)
    {
        PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);
        DXGMMS2_PREEMPTION_PACKET *Info = &Snapshot[Count++];

        ASSERT(Count <= DXGMMS2_SCHED_MAX_PACKETS);
        Info->PacketCookie = Packet->PacketCookie;
        Info->PriorityClass = ReadClass(Packet->PacketCookie);
        if (Packet->Dispatched)
        {
            if (++Next == 0)
                ++Next;
            Info->SpareFenceId = Next;
            ++Running;
        }
    }
    ASSERT(Count == Engine->PendingPacketCount);
    Target = Dxgmms2PriorityPreemptionTarget(Core, Node, State, Snapshot, Count);
    if (!Target || Running > RTL_NUMBER_OF(Reservations))
        return 0;
    for (Entry = Engine->RunQueue.Flink; Entry != &Engine->RunQueue; Entry = Entry->Flink)
    {
        PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);

        if (!Packet->Dispatched && Packet->FenceBound)
            return 0;
        if (Packet->PacketCookie == Target)
            Winner = Packet;
    }
    ASSERT(Winner != NULL);
    ASSERT(!Winner->FenceBound);
    ASSERT(Running != 0);
    Request = Dxgmms2SchedulerReserveReplayLocked(Context, Generation, Node);
    if (!Request)
        return 0;
    for (Index = 0; Index < Running; ++Index)
    {
        ULONG Fence = Dxgmms2SchedulerReserveReplayLocked(Context, Generation, Node);

        if (!Fence)
            break;
        Reservations[Reserved++] = Fence;
        Snapshot[Index].SpareFenceId = Fence;
    }
    if (Reserved == Running && (LONG)(Request - Engine->LastSubmittedFenceId) > 0 &&
        Dxgmms2PriorityPreemptionTarget(Core, Node, State, Snapshot, Count) == Target &&
        NT_SUCCESS(Dxgmms2SchedCoreSetEngineState(Core, Node, Dxgmms2EngineRunning, Dxgmms2EnginePreempting, NULL)))
    {
        BOOLEAN Released;

        /* The first movable slot becomes the request, followed by the winner and replay slots. */
        for (Entry = Engine->RunQueue.Blink; Entry != &Engine->RunQueue; Entry = Entry->Blink)
        {
            PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);
            ULONG Previous = Packet->SubmissionFenceId;

            if (Packet->Dispatched)
                break;
            ASSERT(!Packet->Claimed);
            ASSERT(!Packet->FenceBound);
            ASSERT((LONG)(Request - Previous) > 0);
            Packet->SubmissionFenceId = Request;
            Request = Previous;
        }
        Released = Dxgmms2TimelineReleaseFence(&Context->Timeline, Generation, Node, Request);
        ASSERT(Released);
        Engine->PriorityReplay = TRUE;
        Dxgmms2SchedCorePlanReplay(Engine, Winner, Reservations, Running);
        ASSERT((LONG)(Winner->SubmissionFenceId - Request) > 0);
        return Request;
    }
    while (Reserved)
    {
        ULONG Fence = Reservations[--Reserved];
        BOOLEAN Released = Dxgmms2TimelineReleaseFence(&Context->Timeline, Generation, Node, Fence);

        ASSERT(Released);
        (VOID)Dxgmms2TimelineReturnFence(&Context->Timeline, Generation, Fence);
    }
    {
        BOOLEAN Released = Dxgmms2TimelineReleaseFence(&Context->Timeline, Generation, Node, Request);

        ASSERT(Released);
    }
    (VOID)Dxgmms2TimelineReturnFence(&Context->Timeline, Generation, Request);
    return 0;
}

static ULONG NTAPI
Dxgmms2SchedulerBeginPreemption(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _Inout_ DXGMMS2_PREEMPTION_STATE *State,
    _In_opt_ PDXGMMS2_READ_CLASS ReadClass)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    KIRQL OldIrql;
    ULONG Request = 0;

    if (!Context || !State)
        return 0;
    KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
    /* A watchdog request has no competing context to compare. */
    if (State->NodeOrdinal < Context->SchedulerCore.EngineCount)
    {
        Request = ReadClass ? Dxgmms2SchedulerPlanPriorityLocked(Context, State, ReadClass)
                            : Dxgmms2SchedulerPlanTimeoutLocked(Context, State);
    }
    KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    return Request;
}

/* A retirement record is produced under the scheduler lock and queued for the
 * caller to drain; the packet slot returns to the free list at the same time. */
static VOID
Dxgmms2SchedulerQueueRetirementLocked(
    _Inout_ PDXGMMS2_ADAPTER_CONTEXT Context,
    _In_ PDXGMMS2_SCHED_PACKET Packet,
    _In_ ULONG Reason,
    _In_ NTSTATUS TerminalStatus,
    _In_ ULONG Flags)
{
    PDXGMMS2_SCHED_RETIREMENT Record;

    if (IsListEmpty(&Context->SchedulerRetirementFreeList))
    {
        /* The record pool is sized to the packet pool, so this cannot happen
         * while packet accounting is correct. */
        ASSERT(FALSE);
        return;
    }
    Dxgmms2SchedulerReleaseReplayLocked(Context, Packet);
    Record = CONTAINING_RECORD(RemoveHeadList(&Context->SchedulerRetirementFreeList), DXGMMS2_SCHED_RETIREMENT, Entry);
    RtlZeroMemory(&Record->Record, sizeof(Record->Record));
    Record->Record.PacketCookie = Packet->PacketCookie;
    Record->Record.OwnerCookie = Packet->OwnerCookie;
    Record->Record.SubmissionFenceId = Packet->SubmissionFenceId;
    Record->Record.Reason = Reason;
    Record->Record.TerminalStatus = TerminalStatus;
    Record->Record.Flags = Flags;
    InsertTailList(&Context->SchedulerRetirementList, &Record->Entry);

    RtlZeroMemory(Packet, sizeof(*Packet));
    InsertTailList(&Context->SchedulerPacketFreeList, &Packet->Entry);
}

static NTSTATUS
NTAPI
Dxgmms2SchedulerStart(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _In_ ULONG EngineCount)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    KIRQL OldIrql;
    NTSTATUS Status;

    if (Context == NULL)
        return STATUS_INVALID_HANDLE;
    KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
    Status = Dxgmms2SchedCoreStart(&Context->SchedulerCore, EngineCount);
    KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    return Status;
}

static NTSTATUS
NTAPI
Dxgmms2SchedulerAdmitPacket(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _In_ const DXGMMS2_SCHEDULER_ADMIT_INFO_V1 *Info,
    _Out_ PULONG OutFenceId)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    PDXGMMS2_SCHED_PACKET Packet;
    KIRQL OldIrql;
    NTSTATUS Status;

    if (OutFenceId == NULL)
        return STATUS_INVALID_PARAMETER;
    *OutFenceId = 0;
    if (Context == NULL || Info == NULL)
        return STATUS_INVALID_HANDLE;
    if (Info->Size < DXGMMS2_SCHEDULER_ADMIT_INFO_V1_SIZE || Info->Version != DXGMMS2_SCHEDULER_VERSION_1)
        return STATUS_REVISION_MISMATCH;
    if ((Info->Flags & ~DXGMMS2_SCHEDULER_ADMIT_VALID_MASK) != 0 || Info->PacketCookie == 0 || Info->Reserved != 0)
        return STATUS_INVALID_PARAMETER;

    KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
    if (IsListEmpty(&Context->SchedulerPacketFreeList))
    {
        KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
        return STATUS_DEVICE_BUSY;
    }
    Packet = CONTAINING_RECORD(RemoveHeadList(&Context->SchedulerPacketFreeList), DXGMMS2_SCHED_PACKET, Entry);
    Status = Dxgmms2SchedCoreAdmit(&Context->SchedulerCore, Info, Packet, OutFenceId);
    if (!NT_SUCCESS(Status))
    {
        RtlZeroMemory(Packet, sizeof(*Packet));
        InsertTailList(&Context->SchedulerPacketFreeList, &Packet->Entry);
    }
    KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    return Status;
}

static NTSTATUS
NTAPI
Dxgmms2SchedulerClaimNextPacket(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _In_ ULONG EngineOrdinal,
    _Inout_ DXGMMS2_SCHEDULER_CLAIM_V1 *Claim)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    KIRQL OldIrql;
    BOOLEAN Claimed;

    if (Context == NULL || Claim == NULL)
        return STATUS_INVALID_HANDLE;
    if (Claim->Size < DXGMMS2_SCHEDULER_CLAIM_V1_SIZE || Claim->Version != DXGMMS2_SCHEDULER_VERSION_1)
        return STATUS_REVISION_MISMATCH;

    KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
    Claimed = Dxgmms2SchedCoreClaim(&Context->SchedulerCore, EngineOrdinal, Claim);
    KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    return Claimed ? STATUS_SUCCESS : STATUS_NO_MORE_ENTRIES;
}

static NTSTATUS
NTAPI
Dxgmms2SchedulerPublishDispatch(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _In_ ULONG EngineOrdinal,
    _In_ ULONGLONG ClaimToken)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    KIRQL OldIrql;
    NTSTATUS Status;

    if (Context == NULL)
        return STATUS_INVALID_HANDLE;
    KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
    Status = Dxgmms2SchedCorePublishDispatch(&Context->SchedulerCore, EngineOrdinal, ClaimToken);
    KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    return Status;
}

static NTSTATUS
NTAPI
Dxgmms2SchedulerCompleteDispatch(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _In_ ULONG EngineOrdinal,
    _In_ ULONGLONG ClaimToken,
    _In_ NTSTATUS DispatchStatus)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    PDXGMMS2_SCHED_PACKET Failed = NULL;
    PDXGMMS2_SCHED_PACKET Retired[DXGMMS2_SCHEDULER_MAX_RETIREMENTS];
    KIRQL OldIrql;
    NTSTATUS Status;
    ULONG Count;
    ULONG Index;

    if (Context == NULL)
        return STATUS_INVALID_HANDLE;
    KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
    Status = Dxgmms2SchedCoreCompleteDispatch(&Context->SchedulerCore, EngineOrdinal, ClaimToken, DispatchStatus, &Failed);
    if (NT_SUCCESS(Status) && Failed != NULL)
        Dxgmms2SchedulerQueueRetirementLocked(Context, Failed, Dxgmms2RetireAborted, DispatchStatus, 0);
    KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    if (!NT_SUCCESS(Status))
        return Status;

    /*
     * The hardware may have signalled this packet's fence while the claim was
     * still outstanding, so the completion notification could not retire it.
     * Replay the sweep against the reported watermark now that the claim is
     * released; otherwise that packet would sit in the queue forever.
     */
    do
    {
        KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
        Count = Dxgmms2SchedCoreNotifyCompletion(&Context->SchedulerCore, EngineOrdinal, 0, Retired, RTL_NUMBER_OF(Retired));
        for (Index = 0; Index < Count; ++Index)
            Dxgmms2SchedulerQueueRetirementLocked(Context, Retired[Index],
                NT_SUCCESS(Retired[Index]->DeferredStatus) ? Dxgmms2RetireCompleted : Dxgmms2RetireAborted,
                Retired[Index]->DeferredStatus, 0);
        KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    } while (Count == RTL_NUMBER_OF(Retired));
    return Status;
}

static NTSTATUS
NTAPI
Dxgmms2SchedulerNotifyCompletion(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _In_ ULONG EngineOrdinal,
    _In_ ULONG CompletedFenceId)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    PDXGMMS2_SCHED_PACKET Retired[DXGMMS2_SCHEDULER_MAX_RETIREMENTS];
    KIRQL OldIrql;
    ULONG Count;
    ULONG Index;

    if (Context == NULL)
        return STATUS_INVALID_HANDLE;
    /* One watermark can retire more packets than a single batch holds; keep
     * going until the queue stops yielding, so nothing is left un-retired. */
    do
    {
        KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
        Count = Dxgmms2SchedCoreNotifyCompletion(&Context->SchedulerCore, EngineOrdinal, CompletedFenceId, Retired, RTL_NUMBER_OF(Retired));
        for (Index = 0; Index < Count; ++Index)
            Dxgmms2SchedulerQueueRetirementLocked(Context, Retired[Index],
                NT_SUCCESS(Retired[Index]->DeferredStatus) ? Dxgmms2RetireCompleted : Dxgmms2RetireAborted,
                Retired[Index]->DeferredStatus, 0);
        KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    } while (Count == RTL_NUMBER_OF(Retired));
    return STATUS_SUCCESS;
}

static NTSTATUS
NTAPI
Dxgmms2SchedulerDrainRetirements(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _Out_writes_to_(Capacity, *RetiredCount) DXGMMS2_SCHEDULER_RETIREMENT_V1 *Records,
    _In_ ULONG Capacity,
    _Out_ PULONG RetiredCount)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    KIRQL OldIrql;
    ULONG Count = 0;

    if (RetiredCount == NULL)
        return STATUS_INVALID_PARAMETER;
    *RetiredCount = 0;
    if (Context == NULL || (Capacity != 0 && Records == NULL))
        return STATUS_INVALID_HANDLE;

    KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
    while (Count < Capacity && !IsListEmpty(&Context->SchedulerRetirementList))
    {
        PDXGMMS2_SCHED_RETIREMENT Record = CONTAINING_RECORD(RemoveHeadList(&Context->SchedulerRetirementList), DXGMMS2_SCHED_RETIREMENT, Entry);

        Records[Count++] = Record->Record;
        RtlZeroMemory(&Record->Record, sizeof(Record->Record));
        InsertTailList(&Context->SchedulerRetirementFreeList, &Record->Entry);
    }
    KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    *RetiredCount = Count;
    return STATUS_SUCCESS;
}

static NTSTATUS
NTAPI
Dxgmms2SchedulerCancelOwnerPackets(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _In_ ULONGLONG OwnerCookie,
    _In_ NTSTATUS CancelStatus)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    PDXGMMS2_SCHED_PACKET Cancelled[DXGMMS2_SCHEDULER_MAX_RETIREMENTS];
    KIRQL OldIrql;
    ULONG Count;
    ULONG Generation;
    ULONG Index;

    if (Context == NULL)
        return STATUS_INVALID_HANDLE;
    Generation = (ULONG)InterlockedCompareExchange(&Context->Timeline.Generation, 0, 0);
    do
    {
        KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
        for (Index = 0; Index < DXGMMS2_SCHED_MAX_PACKETS; ++Index)
        {
            PDXGMMS2_SCHED_PACKET Packet = &Context->SchedulerPackets[Index];

            if (Packet->ReplayFenceId && Packet->OwnerCookie == OwnerCookie)
                Packet->ReplayCancelStatus = CancelStatus;
        }
        Count = Dxgmms2SchedCoreCancelOwner(&Context->SchedulerCore, OwnerCookie, Cancelled, RTL_NUMBER_OF(Cancelled));
        for (Index = 0; Index < Count; ++Index)
        {
            ULONG Flags = 0;

            if (!Cancelled[Index]->FenceBound &&
                Dxgmms2TimelineReleaseFence(&Context->Timeline, Generation, Cancelled[Index]->NodeOrdinal, Cancelled[Index]->SubmissionFenceId))
            {
                Flags = DXGMMS2_SCHEDULER_RETIRE_FENCE_RELEASED;
                (VOID)Dxgmms2TimelineReturnFence(&Context->Timeline, Generation, Cancelled[Index]->SubmissionFenceId);
            }
            Dxgmms2SchedulerQueueRetirementLocked(Context, Cancelled[Index], Dxgmms2RetireCancelled, CancelStatus, Flags);
        }
        KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    } while (Count == RTL_NUMBER_OF(Cancelled));
    /* Preempted predecessors can be cancelled without another interrupt.
     * Re-evaluate any ordered rejection they left at an engine's head. */
    for (Index = 0; Index < Context->SchedulerCore.EngineCount; ++Index)
        (VOID)Dxgmms2SchedulerNotifyCompletion(Scheduler, Index, 0);
    return STATUS_SUCCESS;
}

static NTSTATUS
NTAPI
Dxgmms2SchedulerAbortAllPackets(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _In_ ULONG Flags,
    _In_ NTSTATUS AbortStatus)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    PDXGMMS2_SCHED_PACKET Aborted[DXGMMS2_SCHEDULER_MAX_RETIREMENTS];
    KIRQL OldIrql;
    ULONG Count;
    ULONG Index;

    if (Context == NULL)
        return STATUS_INVALID_HANDLE;
    do
    {
        KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
        Count = Dxgmms2SchedCoreAbortAll(&Context->SchedulerCore, (Flags & DXGMMS2_SCHEDULER_ABORT_INCLUDE_DISPATCHED) != 0, Aborted, RTL_NUMBER_OF(Aborted));
        for (Index = 0; Index < Count; ++Index)
            Dxgmms2SchedulerQueueRetirementLocked(Context, Aborted[Index], Dxgmms2RetireAborted, AbortStatus, 0);
        KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    } while (Count == RTL_NUMBER_OF(Aborted));
    for (Index = 0; Index < Context->SchedulerCore.EngineCount; ++Index)
        (VOID)Dxgmms2SchedulerNotifyCompletion(Scheduler, Index, 0);
    return STATUS_SUCCESS;
}

static NTSTATUS
NTAPI
Dxgmms2SchedulerSetAdmission(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _In_ BOOLEAN Open)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    KIRQL OldIrql;

    if (Context == NULL)
        return STATUS_INVALID_HANDLE;
    KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
    Dxgmms2SchedCoreSetAdmission(&Context->SchedulerCore, Open);
    KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    return STATUS_SUCCESS;
}

static NTSTATUS
NTAPI
Dxgmms2SchedulerQueryEngineStatus(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _In_ ULONG EngineOrdinal,
    _Inout_ DXGMMS2_SCHEDULER_ENGINE_STATUS_V1 *Status)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    KIRQL OldIrql;
    NTSTATUS QueryStatus;

    if (Context == NULL || Status == NULL)
        return STATUS_INVALID_HANDLE;
    if (Status->Size < DXGMMS2_SCHEDULER_ENGINE_STATUS_V1_SIZE || Status->Version != DXGMMS2_SCHEDULER_VERSION_1)
        return STATUS_REVISION_MISMATCH;
    KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
    QueryStatus = Dxgmms2SchedCoreQueryEngine(&Context->SchedulerCore, EngineOrdinal, Status);
    KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    return QueryStatus;
}

static
_IRQL_requires_max_(HIGH_LEVEL)
ULONG
NTAPI
Dxgmms2SchedulerReadEngineState(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _In_ ULONG EngineOrdinal)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);

    if (Context == NULL)
        return Dxgmms2EngineError;
    return Dxgmms2SchedCoreReadEngineState(&Context->SchedulerCore, EngineOrdinal);
}

static NTSTATUS
NTAPI
Dxgmms2SchedulerSetEngineState(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _In_ ULONG EngineOrdinal,
    _In_ ULONG ExpectedState,
    _In_ ULONG NewState,
    _Out_opt_ PULONG OutPreviousState)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    KIRQL OldIrql;
    NTSTATUS Status;

    if (OutPreviousState != NULL)
        *OutPreviousState = Dxgmms2EngineError;
    if (Context == NULL)
        return STATUS_INVALID_HANDLE;
    KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
    Status = Dxgmms2SchedCoreSetEngineState(&Context->SchedulerCore, EngineOrdinal, ExpectedState, NewState, OutPreviousState);
    KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    return Status;
}

static BOOLEAN
NTAPI
Dxgmms2SchedulerIsIdle(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    KIRQL OldIrql;
    BOOLEAN Idle;

    if (Context == NULL)
        return TRUE;
    KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
    Idle = Dxgmms2SchedCoreIsIdle(&Context->SchedulerCore) && IsListEmpty(&Context->SchedulerRetirementList);
    KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    return Idle;
}


static NTSTATUS
NTAPI
Dxgmms2SchedulerReserveSlot(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _In_ ULONG EngineOrdinal)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    KIRQL OldIrql;
    NTSTATUS Status;

    if (Context == NULL)
        return STATUS_INVALID_HANDLE;
    KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
    Status = Dxgmms2SchedCoreReserve(&Context->SchedulerCore, EngineOrdinal);
    KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    return Status;
}

static VOID
NTAPI
Dxgmms2SchedulerReleaseSlot(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _In_ ULONG EngineOrdinal)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    KIRQL OldIrql;

    if (Context == NULL)
        return;
    KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
    Dxgmms2SchedCoreUnreserve(&Context->SchedulerCore, EngineOrdinal);
    KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
}

static VOID
Dxgmms2SchedulerFinishPriorityLocked(
    _Inout_ PDXGMMS2_ADAPTER_CONTEXT Context,
    _Inout_ PDXGMMS2_SCHED_ENGINE Engine)
{
    PLIST_ENTRY Entry = Engine->RunQueue.Flink;
    ULONG Generation = (ULONG)ReadAcquire(&Context->Timeline.Generation);

    while (Entry != &Engine->RunQueue)
    {
        PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);
        BOOLEAN Released;

        Entry = Entry->Flink;
        if (Packet->PriorityTarget)
        {
            Packet->PriorityTarget = FALSE;
            RemoveEntryList(&Packet->Entry);
            InsertHeadList(&Engine->RunQueue, &Packet->Entry);
            break;
        }
        if (!Packet->ReplayFenceId)
            break;
        ASSERT(Packet->Dispatched);
        ASSERT(!Packet->Claimed);
        if (!NT_SUCCESS(Packet->ReplayCancelStatus))
        {
            RemoveEntryList(&Packet->Entry);
            --Engine->PendingPacketCount;
            --Context->SchedulerCore.TotalPackets;
            Dxgmms2SchedulerQueueRetirementLocked(Context, Packet, Dxgmms2RetireCancelled, Packet->ReplayCancelStatus, 0);
            continue;
        }
        Released = Dxgmms2TimelineReleaseFence(&Context->Timeline, Generation, Packet->NodeOrdinal, Packet->SubmissionFenceId);
        ASSERT(Released);
        Packet->SubmissionFenceId = Packet->ReplayFenceId;
        Packet->ReplayFenceId = 0;
    }
}

static NTSTATUS
Dxgmms2SchedulerRequeueLocked(
    _Inout_ PDXGMMS2_ADAPTER_CONTEXT Context,
    _Inout_ PDXGMMS2_SCHED_ENGINE Engine,
    _In_ ULONG Node)
{
    DXGMMS2_PREEMPTION_PACKET *Slots = Context->PreemptionSnapshot;
    ULONG Generation = (ULONG)ReadAcquire(&Context->Timeline.Generation);
    ULONG Count = 0, Index = 0;
    PLIST_ENTRY Entry;
    PDXGMMS2_SCHED_PACKET Head;
    BOOLEAN Planned, Reuse;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(!KeTestSpinLock(&Context->SchedulerLock));
    ASSERT(Engine->PendingPacketCount <= RTL_NUMBER_OF(Context->PreemptionSnapshot));
    if (IsListEmpty(&Engine->RunQueue))
        return STATUS_SUCCESS;
    Head = CONTAINING_RECORD(Engine->RunQueue.Flink, DXGMMS2_SCHED_PACKET, Entry);
    Planned = Head->ReplayFenceId != 0;
    Reuse = Planned;
    for (Entry = Engine->RunQueue.Flink; Reuse && Entry != &Engine->RunQueue; Entry = Entry->Flink)
    {
        PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);

        if (!Packet->Dispatched && Packet->FenceBound)
            Reuse = FALSE;
    }
    if (Planned || Engine->PriorityReplay)
        Dxgmms2SchedulerFinishPriorityLocked(Context, Engine);
    if (Engine->PriorityReplay || IsListEmpty(&Engine->RunQueue))
        return STATUS_SUCCESS;
    Head = CONTAINING_RECORD(Engine->RunQueue.Flink, DXGMMS2_SCHED_PACKET, Entry);
    if (!Head->Dispatched && Engine->State != Dxgmms2EngineResetting)
        return STATUS_SUCCESS;

    for (Entry = Engine->RunQueue.Flink; Entry != &Engine->RunQueue; Entry = Entry->Flink)
    {
        PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);
        ULONG Fence;

        if (Packet->Claimed)
            break;
        if ((Packet->Flags & DXGMMS2_SCHEDULER_ADMIT_PAGING) || !NT_SUCCESS(Packet->DeferredStatus))
            continue;
        Fence = Reuse ? Packet->SubmissionFenceId : Dxgmms2SchedulerReserveReplayLocked(Context, Generation, Node);
        if (!Fence)
            break;
        ASSERT(Count < Engine->PendingPacketCount);
        Slots[Count++].SpareFenceId = Fence;
        if ((Count > 1 && (LONG)(Fence - Slots[Count - 2].SpareFenceId) <= 0) ||
            (!Reuse && (LONG)(Fence - Engine->LastSubmittedFenceId) <= 0) ||
            (Engine->LastCompletedFenceId && (LONG)(Fence - Engine->LastCompletedFenceId) <= 0))
            break;
    }
    if (Entry != &Engine->RunQueue)
    {
        while (!Reuse && Count)
        {
            ULONG Fence = Slots[--Count].SpareFenceId;
            BOOLEAN Released = Dxgmms2TimelineReleaseFence(&Context->Timeline, Generation, Node, Fence);

            ASSERT(Released);
            (VOID)Dxgmms2TimelineReturnFence(&Context->Timeline, Generation, Fence);
        }
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    if (!Count)
        return STATUS_SUCCESS;

    Dxgmms2SchedCoreOrderReplay(Engine);
    for (Entry = Engine->RunQueue.Flink; Entry != &Engine->RunQueue; Entry = Entry->Flink)
    {
        PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);
        ULONG Previous = Packet->SubmissionFenceId;

        if ((Packet->Flags & DXGMMS2_SCHEDULER_ADMIT_PAGING) || !NT_SUCCESS(Packet->DeferredStatus))
            continue;
        ASSERT(Index < Count);
        Packet->SubmissionFenceId = Slots[Index++].SpareFenceId;
        if (!Reuse)
        {
            BOOLEAN Released;

            ASSERT((LONG)(Packet->SubmissionFenceId - Previous) > 0);
            if (Packet->Rebind && Packet->FenceBound && !(Planned && Packet->Dispatched))
                Packet->Rebind(Packet->PacketCookie, Previous, Packet->SubmissionFenceId, Packet->Dispatched);
            Released = Dxgmms2TimelineReleaseFence(&Context->Timeline, Generation, Node, Previous);
            ASSERT(Released);
        }
    }
    ASSERT(Index == Count);
    if (!Reuse)
    {
        Engine->LastSubmittedFenceId = Slots[Count - 1].SpareFenceId;
        Engine->NextFenceId = (LONG)Engine->LastSubmittedFenceId;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS
NTAPI
Dxgmms2SchedulerResetDispatched(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _In_ ULONG EngineOrdinal,
    _Out_writes_to_(Capacity, *Count) ULONGLONG *PacketCookies,
    _In_ ULONG Capacity,
    _Out_ PULONG Count)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    PDXGMMS2_SCHED_PACKET Packets[DXGMMS2_SCHEDULER_MAX_RETIREMENTS];
    KIRQL OldIrql;
    ULONG Found;
    ULONG Index;

    if (Count == NULL)
        return STATUS_INVALID_PARAMETER;
    *Count = 0;
    if (Context == NULL || (Capacity != 0 && PacketCookies == NULL))
        return STATUS_INVALID_HANDLE;

    KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
    if (Capacity && EngineOrdinal < Context->SchedulerCore.EngineCount &&
        (Context->SchedulerCore.Engines[EngineOrdinal].State == Dxgmms2EnginePreempted ||
         Context->SchedulerCore.Engines[EngineOrdinal].State == Dxgmms2EngineResetting))
    {
        PDXGMMS2_SCHED_ENGINE Engine = &Context->SchedulerCore.Engines[EngineOrdinal];

        if (!Engine->ReplayPrepared)
        {
            NTSTATUS Status = Dxgmms2SchedulerRequeueLocked(Context, Engine, EngineOrdinal);

            if (!NT_SUCCESS(Status))
            {
                KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
                return Status;
            }
            Engine->ReplayPrepared = TRUE;
        }
    }
    Found = Dxgmms2SchedCoreResetDispatched(&Context->SchedulerCore, EngineOrdinal, Packets,
                                            min(Capacity, (ULONG)RTL_NUMBER_OF(Packets)));
    for (Index = 0; Index < Found; ++Index)
        PacketCookies[Index] = Packets[Index]->PacketCookie;
    KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    *Count = Found;
    return STATUS_SUCCESS;
}

static BOOLEAN
NTAPI
Dxgmms2SchedulerGetOldestDispatched(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _Out_ PULONG EngineOrdinal,
    _Out_ PULONG FenceId,
    _Out_ PULONGLONG PacketCookie)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    KIRQL OldIrql;
    BOOLEAN Found;

    if (EngineOrdinal == NULL || FenceId == NULL || PacketCookie == NULL)
        return FALSE;
    *EngineOrdinal = 0;
    *FenceId = 0;
    *PacketCookie = 0;
    if (Context == NULL)
        return FALSE;
    KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
    Found = Dxgmms2SchedCoreGetOldestDispatched(&Context->SchedulerCore, EngineOrdinal, FenceId, PacketCookie);
    KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    return Found;
}

static BOOLEAN
NTAPI
Dxgmms2SchedulerPeekNextPacket(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _In_ ULONG EngineOrdinal,
    _Out_ PULONGLONG OutPacketCookie)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    KIRQL OldIrql;
    BOOLEAN Found;

    if (OutPacketCookie == NULL)
        return FALSE;
    *OutPacketCookie = 0;
    if (Context == NULL)
        return FALSE;
    KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
    Found = Dxgmms2SchedCorePeekNext(&Context->SchedulerCore, EngineOrdinal, OutPacketCookie);
    KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    return Found;
}

static BOOLEAN
NTAPI
Dxgmms2SchedulerGetOldestDispatchedOnEngine(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _In_ ULONG EngineOrdinal,
    _Out_ PULONG FenceId,
    _Out_ PULONGLONG PacketCookie)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    KIRQL OldIrql;
    BOOLEAN Found;

    if (FenceId == NULL || PacketCookie == NULL)
        return FALSE;
    *FenceId = 0;
    *PacketCookie = 0;
    if (Context == NULL)
        return FALSE;

    KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
    Found = Dxgmms2SchedCoreGetOldestDispatchedOnEngine(
                &Context->SchedulerCore,
                EngineOrdinal,
                FenceId,
                PacketCookie);
    KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    return Found;
}

static NTSTATUS
NTAPI
Dxgmms2SchedulerMarkPacketReady(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _In_ ULONG EngineOrdinal,
    _In_ ULONGLONG PacketCookie)
{
    PDXGMMS2_ADAPTER_CONTEXT Context = Dxgmms2SchedulerContext(Scheduler);
    KIRQL OldIrql;
    NTSTATUS Status;

    if (Context == NULL)
        return STATUS_INVALID_HANDLE;
    KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
    Status = Dxgmms2SchedCoreMarkReady(&Context->SchedulerCore, EngineOrdinal, PacketCookie);
    KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    return Status;
}

NTSTATUS
Dxgmms2SchedulerStartAdapter(
    _Inout_ PDXGMMS2_ADAPTER_CONTEXT Context,
    _In_ ULONG NodeCount)
{
    DXGK_VIDSCHCAPS Caps;
    ULONG MaxDispatched = 0;
    KIRQL OldIrql;
    NTSTATUS Status;

    Caps.Value = Context->SchedulingCaps;
    if (Context->MiniportDdiVersion >= DXGKDDI_INTERFACE_VERSION_WDDM2_3)
        MaxDispatched = Caps.HwQueuePacketCap;
    KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
    Context->SchedulerCore.MaxDispatched = MaxDispatched != 0 ? MaxDispatched : DXGMMS2_SCHED_MAX_DISPATCHED;
    Status = Dxgmms2SchedCoreStart(&Context->SchedulerCore, NodeCount != 0 ? NodeCount : 1);
    KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    return Status;
}

VOID
Dxgmms2SchedulerStopAdapter(
    _Inout_ PDXGMMS2_ADAPTER_CONTEXT Context)
{
    /*
     * Closing admission is all a begin-stop may do.  Pulling a packet the
     * miniport already owns would invalidate a dispatch claim that is still
     * in flight, so dispatched work is left for dxgkrnl to abort once it has
     * established the stop/reset ownership boundary.
     */
    (VOID)Dxgmms2SchedulerSetAdmission((DXGMMS2_SCHEDULER_HANDLE)Context, FALSE);
    (VOID)Dxgmms2SchedulerAbortAllPackets((DXGMMS2_SCHEDULER_HANDLE)Context, 0, STATUS_DEVICE_REMOVED);
}

/*
 * Dxgmms2SchedulerResetAdapter — return the queue core to its pre-start state
 * so the same adapter can be started again after a PnP stop.
 */
NTSTATUS
Dxgmms2SchedulerResetAdapter(
    _Inout_ PDXGMMS2_ADAPTER_CONTEXT Context)
{
    KIRQL OldIrql;
    NTSTATUS Status;

    (VOID)Dxgmms2SchedulerAbortAllPackets((DXGMMS2_SCHEDULER_HANDLE)Context, DXGMMS2_SCHEDULER_ABORT_INCLUDE_DISPATCHED, STATUS_DEVICE_REMOVED);
    KeAcquireSpinLock(&Context->SchedulerLock, &OldIrql);
    Status = Dxgmms2SchedCoreStop(&Context->SchedulerCore);
    KeReleaseSpinLock(&Context->SchedulerLock, OldIrql);
    return Status;
}

VOID
Dxgmms2SchedulerInitializeContext(
    _Inout_ PDXGMMS2_ADAPTER_CONTEXT Context)
{
    ULONG Index;

    KeInitializeSpinLock(&Context->SchedulerLock);
    Dxgmms2SchedCoreInitialize(&Context->SchedulerCore);
    InitializeListHead(&Context->SchedulerPacketFreeList);
    InitializeListHead(&Context->SchedulerRetirementList);
    InitializeListHead(&Context->SchedulerRetirementFreeList);
    for (Index = 0; Index < DXGMMS2_SCHED_MAX_PACKETS; ++Index)
        InsertTailList(&Context->SchedulerPacketFreeList, &Context->SchedulerPackets[Index].Entry);
    for (Index = 0; Index < DXGMMS2_SCHED_MAX_PACKETS; ++Index)
        InsertTailList(&Context->SchedulerRetirementFreeList, &Context->SchedulerRetirements[Index].Entry);
}

NTSTATUS
NTAPI
Dxgmms2QuerySchedulerInterface(
    _In_ DXGMMS2_ADAPTER_HANDLE Adapter,
    _Inout_ DXGMMS2_SCHEDULER_INTERFACE_V1 *SchedulerInterface)
{
    PDXGMMS2_ADAPTER_CONTEXT Context;
    ULONG Capacity;

    PAGED_CODE();
    if (SchedulerInterface == NULL)
        return STATUS_INVALID_PARAMETER;
    Capacity = SchedulerInterface->Size;
    if (Capacity < (FIELD_OFFSET(DXGMMS2_SCHEDULER_INTERFACE_V1, Version) + sizeof(SchedulerInterface->Version)))
    {
        if (Capacity >= sizeof(SchedulerInterface->Size))
            SchedulerInterface->Size = DXGMMS2_SCHEDULER_INTERFACE_V1_SIZE;
        return STATUS_BUFFER_TOO_SMALL;
    }
    if (SchedulerInterface->Version != DXGMMS2_SCHEDULER_VERSION_1)
        return STATUS_REVISION_MISMATCH;
    if (Capacity < DXGMMS2_SCHEDULER_INTERFACE_V1_BASE_SIZE)
    {
        SchedulerInterface->Size =
            DXGMMS2_SCHEDULER_INTERFACE_V1_BASE_SIZE;
        return STATUS_BUFFER_TOO_SMALL;
    }

    Context = Dxgmms2ReferenceAdapterContext(Adapter);
    if (Context == NULL)
        return STATUS_INVALID_HANDLE;

    RtlZeroMemory(
        SchedulerInterface,
        min(Capacity, DXGMMS2_SCHEDULER_INTERFACE_V1_SIZE));
    SchedulerInterface->Size =
        min(Capacity, DXGMMS2_SCHEDULER_INTERFACE_V1_SIZE);
    SchedulerInterface->Version = DXGMMS2_SCHEDULER_VERSION_1;
    SchedulerInterface->Generation = Context->Generation;
    SchedulerInterface->SchedulerHandle = (DXGMMS2_SCHEDULER_HANDLE)Context;
    SchedulerInterface->MaximumEngines = DXGMMS2_SCHEDULER_MAX_ENGINES;
    SchedulerInterface->Start = Dxgmms2SchedulerStart;
    SchedulerInterface->AdmitPacket = Dxgmms2SchedulerAdmitPacket;
    SchedulerInterface->ClaimNextPacket = Dxgmms2SchedulerClaimNextPacket;
    SchedulerInterface->PublishDispatch = Dxgmms2SchedulerPublishDispatch;
    SchedulerInterface->CompleteDispatch = Dxgmms2SchedulerCompleteDispatch;
    SchedulerInterface->NotifyCompletion = Dxgmms2SchedulerNotifyCompletion;
    SchedulerInterface->DrainRetirements = Dxgmms2SchedulerDrainRetirements;
    SchedulerInterface->CancelOwnerPackets = Dxgmms2SchedulerCancelOwnerPackets;
    SchedulerInterface->AbortAllPackets = Dxgmms2SchedulerAbortAllPackets;
    SchedulerInterface->SetAdmission = Dxgmms2SchedulerSetAdmission;
    SchedulerInterface->QueryEngineStatus = Dxgmms2SchedulerQueryEngineStatus;
    SchedulerInterface->SetEngineState = Dxgmms2SchedulerSetEngineState;
    SchedulerInterface->IsIdle = Dxgmms2SchedulerIsIdle;
    SchedulerInterface->ReserveSlot = Dxgmms2SchedulerReserveSlot;
    SchedulerInterface->ReleaseSlot = Dxgmms2SchedulerReleaseSlot;
    SchedulerInterface->ResetDispatched = Dxgmms2SchedulerResetDispatched;
    SchedulerInterface->GetOldestDispatched = Dxgmms2SchedulerGetOldestDispatched;
    SchedulerInterface->PeekNextPacket = Dxgmms2SchedulerPeekNextPacket;
    if (Capacity >= FIELD_OFFSET(DXGMMS2_SCHEDULER_INTERFACE_V1, MarkPacketReady))
    {
        SchedulerInterface->GetOldestDispatchedOnEngine =
            Dxgmms2SchedulerGetOldestDispatchedOnEngine;
    }
    if (Capacity >= FIELD_OFFSET(DXGMMS2_SCHEDULER_INTERFACE_V1, ReadEngineState))
        SchedulerInterface->MarkPacketReady = Dxgmms2SchedulerMarkPacketReady;
    if (Capacity >= DXGMMS2_SCHEDULER_INTERFACE_V1_SIZE)
        SchedulerInterface->ReadEngineState = Dxgmms2SchedulerReadEngineState;

    if (Capacity >= sizeof(DXGMMS2_PRIORITY_INTERFACE))
    {
        DXGMMS2_PRIORITY_INTERFACE *Extended = (DXGMMS2_PRIORITY_INTERFACE *)SchedulerInterface;

        Extended->BeginPreemption = Dxgmms2SchedulerBeginPreemption;
        SchedulerInterface->Size = sizeof(*Extended);
    }
    Dxgmms2DereferenceAdapterContext(Context);
    return STATUS_SUCCESS;
}

/* EOF */
