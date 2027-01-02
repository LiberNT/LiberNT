/*
 * PROJECT:     LiberNT WDDM 2.x Graphics Memory Manager and Scheduler
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Scheduler queue ownership core
 *
 * The ordering rules this core enforces are the ones the WDDM scheduler
 * contract depends on:
 *
 *   - Fence order equals dispatch order. Unpublished virtual fence reservations
 *     may be assigned to ready work; published and patched fences never move.
 *   - A packet that was never dispatched is never retired as completed; only
 *     cancellation or abort may terminate it.
 *   - Every admitted packet reaches exactly one terminal edge, and produces
 *     exactly one retirement record.
 *   - A claim is issued to one caller at a time and is committed exactly once.
 */

#include "scheduler_core.h"

static VOID
Dxgmms2SchedCoreInitializeEngine(
    _Out_ PDXGMMS2_SCHED_ENGINE Engine)
{
    RtlZeroMemory(Engine, sizeof(*Engine));
    InitializeListHead(&Engine->RunQueue);
    Engine->State = Dxgmms2EngineIdle;
    Engine->NextClaimToken = 1;
}

static PDXGMMS2_SCHED_ENGINE
Dxgmms2SchedCoreEngine(
    _In_ PDXGMMS2_SCHED_CORE Core,
    _In_ ULONG EngineOrdinal)
{
    if (!Core->Started || EngineOrdinal >= Core->EngineCount)
        return NULL;
    return &Core->Engines[EngineOrdinal];
}

static ULONG
Dxgmms2SchedCoreCountReservations(
    _In_ PDXGMMS2_SCHED_CORE Core)
{
    ULONG Count = 0;
    ULONG Index;

    for (Index = 0; Index < Core->EngineCount; ++Index)
        Count += Core->Engines[Index].ReservedPacketCount;
    return Count;
}

VOID
Dxgmms2SchedCoreInitialize(
    _Out_ PDXGMMS2_SCHED_CORE Core)
{
    ULONG Index;

    RtlZeroMemory(Core, sizeof(*Core));
    for (Index = 0; Index < DXGMMS2_SCHEDULER_MAX_ENGINES; ++Index)
        Dxgmms2SchedCoreInitializeEngine(&Core->Engines[Index]);
    InitializeListHead(&Core->RetirementList);
    InitializeListHead(&Core->FreeList);
    Core->MaxDispatched = DXGMMS2_SCHED_MAX_DISPATCHED;
    Core->NextDispatchSequence = 0;
    Core->AdmissionOpen = FALSE;
    Core->Started = FALSE;
}

NTSTATUS
Dxgmms2SchedCoreStart(
    _Inout_ PDXGMMS2_SCHED_CORE Core,
    _In_ ULONG EngineCount)
{
    if (EngineCount == 0 || EngineCount > DXGMMS2_SCHEDULER_MAX_ENGINES)
        return STATUS_INVALID_PARAMETER;
    if (Core->Started)
        return STATUS_INVALID_DEVICE_STATE;
    ASSERT(Core->MaxDispatched != 0);
    Core->NextDispatchSequence = 0;
    Core->EngineCount = EngineCount;
    Core->Started = TRUE;
    Core->AdmissionOpen = TRUE;
    return STATUS_SUCCESS;
}

VOID
Dxgmms2SchedCoreSetAdmission(
    _Inout_ PDXGMMS2_SCHED_CORE Core,
    _In_ BOOLEAN Open)
{
    Core->AdmissionOpen = Open;
}

/* Gives Packet the place and the fence of First; everything between them moves back by one. The queue keeps its set of
 * fences and their order. */
static VOID
Dxgmms2SchedCoreMoveAhead(
    _Inout_ PDXGMMS2_SCHED_PACKET Packet,
    _Inout_ PLIST_ENTRY First)
{
    PLIST_ENTRY Entry;
    ULONG Fence = CONTAINING_RECORD(First, DXGMMS2_SCHED_PACKET, Entry)->SubmissionFenceId;

    for (Entry = First; Entry != &Packet->Entry; Entry = Entry->Flink)
    {
        PDXGMMS2_SCHED_PACKET Earlier = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);
        PDXGMMS2_SCHED_PACKET Next = CONTAINING_RECORD(Entry->Flink, DXGMMS2_SCHED_PACKET, Entry);

        ASSERT(!Earlier->FenceBound && !Earlier->Dispatched && !Earlier->Claimed);
        Earlier->SubmissionFenceId = Next->SubmissionFenceId;
    }
    Packet->SubmissionFenceId = Fence;
    RemoveEntryList(&Packet->Entry);
    InsertTailList(First, &Packet->Entry);
}

static BOOLEAN
Dxgmms2SchedCoreOwnerRunning(PDXGMMS2_SCHED_ENGINE Engine, PDXGMMS2_SCHED_PACKET Packet)
{
    PLIST_ENTRY Entry;

    for (Entry = Engine->RunQueue.Flink; Entry != &Packet->Entry; Entry = Entry->Flink)
    {
        PDXGMMS2_SCHED_PACKET Earlier = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);

        if (!Earlier->Dispatched)
            break;
        if (Earlier->OwnerCookie == Packet->OwnerCookie)
            return TRUE;
    }
    return FALSE;
}

VOID
Dxgmms2SchedCoreOrderReplay(_Inout_ PDXGMMS2_SCHED_ENGINE Engine)
{
    PDXGMMS2_SCHED_PACKET Head, Winner = NULL, Running = NULL;
    LIST_ENTRY Paging, Ready, Waiting;
    PLIST_ENTRY Entry;

    ASSERT(!IsListEmpty(&Engine->RunQueue));
    ASSERT(Engine->State == Dxgmms2EnginePreempted || Engine->State == Dxgmms2EngineResetting);
    Head = CONTAINING_RECORD(Engine->RunQueue.Flink, DXGMMS2_SCHED_PACKET, Entry);
    Engine->LastDispatchedOwner = Head->OwnerCookie;
    InitializeListHead(&Paging);
    InitializeListHead(&Ready);
    InitializeListHead(&Waiting);
    Entry = Engine->RunQueue.Flink;
    while (Entry != &Engine->RunQueue)
    {
        PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);

        Entry = Entry->Flink;
        ASSERT(!Packet->Claimed);
        if (Packet->Flags & DXGMMS2_SCHEDULER_ADMIT_PAGING)
        {
            RemoveEntryList(&Packet->Entry);
            InsertTailList(&Paging, &Packet->Entry);
        }
        else if (Engine->State == Dxgmms2EnginePreempted && Head->Dispatched &&
                 Packet->OwnerCookie != Head->OwnerCookie && Packet->Ready &&
                 Packet->Priority >= Head->Priority && NT_SUCCESS(Packet->DeferredStatus) &&
                 !Dxgmms2SchedCoreOwnerRunning(Engine, Packet))
        {
            if (Packet->Dispatched)
            {
                if (!Running || Packet->Priority > Running->Priority)
                    Running = Packet;
            }
            else
            {
                RemoveEntryList(&Packet->Entry);
                InsertTailList(&Ready, &Packet->Entry);
                if (!Winner || Packet->Priority > Winner->Priority)
                    Winner = Packet;
            }
        }
        else if (!Packet->Ready)
        {
            RemoveEntryList(&Packet->Entry);
            InsertTailList(&Waiting, &Packet->Entry);
        }
    }
    if (Running && (!Winner || Running->Priority > Winner->Priority))
        Winner = Running;
    if (Winner)
    {
        RemoveEntryList(&Winner->Entry);
        InsertHeadList(&Ready, &Winner->Entry);
    }
    while (!IsListEmpty(&Ready))
    {
        Entry = RemoveTailList(&Ready);
        InsertHeadList(&Engine->RunQueue, Entry);
    }
    while (!IsListEmpty(&Paging))
    {
        Entry = RemoveTailList(&Paging);
        InsertHeadList(&Engine->RunQueue, Entry);
    }
    while (!IsListEmpty(&Waiting))
    {
        Entry = RemoveHeadList(&Waiting);
        InsertTailList(&Engine->RunQueue, Entry);
    }
}

VOID
Dxgmms2SchedCorePlanReplay(
    _Inout_ PDXGMMS2_SCHED_ENGINE Engine,
    _Inout_ PDXGMMS2_SCHED_PACKET Winner,
    _In_reads_(Running) const ULONG *Reservations,
    _In_ ULONG Running)
{
    PLIST_ENTRY First = Engine->RunQueue.Flink;
    PLIST_ENTRY Entry;
    ULONG Index;

    ASSERT(Engine->State == Dxgmms2EnginePreempting);
    ASSERT(Running != 0);
    ASSERT(Winner->Ready);
    ASSERT(!Winner->Dispatched);
    for (Index = 0; Index < Running; ++Index)
    {
        ASSERT(First != &Engine->RunQueue);
        ASSERT(CONTAINING_RECORD(First, DXGMMS2_SCHED_PACKET, Entry)->Dispatched);
        First = First->Flink;
    }
    if (First != &Winner->Entry)
    {
        ASSERT(!Winner->FenceBound);
        Dxgmms2SchedCoreMoveAhead(Winner, First);
    }
    Winner->FenceBound = TRUE;
    Winner->PriorityTarget = TRUE;
    Entry = Engine->RunQueue.Flink;
    for (Index = 0; Index < Running; ++Index)
    {
        PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);
        PLIST_ENTRY Tail;
        ULONG Slot = Reservations[Index];

        ASSERT(Packet->ReplayFenceId == 0);
        for (Tail = Engine->RunQueue.Blink; Tail != &Winner->Entry; Tail = Tail->Blink)
        {
            PDXGMMS2_SCHED_PACKET Later = CONTAINING_RECORD(Tail, DXGMMS2_SCHED_PACKET, Entry);
            ULONG Previous = Later->SubmissionFenceId;

            ASSERT(!Later->FenceBound);
            ASSERT(!Later->Claimed);
            ASSERT((LONG)(Slot - Previous) > 0);
            Later->SubmissionFenceId = Slot;
            Slot = Previous;
        }
        ASSERT((LONG)(Slot - Winner->SubmissionFenceId) > 0);
        Packet->ReplayFenceId = Slot;
        Entry = Entry->Flink;
    }
    Engine->LastSubmittedFenceId = Reservations[Running - 1];
    Engine->NextFenceId = (LONG)Engine->LastSubmittedFenceId;
}

/* A packet whose fence is fixed at admission cannot change places later, so it takes the place of the first packet that
 * waits for a dependency of another context. It never passes a fixed fence or its own context. */
static PLIST_ENTRY
Dxgmms2SchedCoreFindWaitingWork(
    _In_ PDXGMMS2_SCHED_ENGINE Engine,
    _In_ PDXGMMS2_SCHED_PACKET Packet)
{
    PLIST_ENTRY Entry;
    PLIST_ENTRY First = NULL;

    /* FIXME: a fixed fence behind waiting work of its own context still holds back every context */
    for (Entry = Packet->Entry.Blink; Entry != &Engine->RunQueue; Entry = Entry->Blink)
    {
        PDXGMMS2_SCHED_PACKET Earlier = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);

        if (Earlier->FenceBound || Earlier->Dispatched || Earlier->Claimed || Earlier->OwnerCookie == Packet->OwnerCookie)
            break;
        if (!Earlier->Ready)
            First = Entry;
    }
    return First;
}

static VOID
Dxgmms2SchedCoreUpdateWatch(_Inout_ PDXGMMS2_SCHED_ENGINE Engine)
{
    PLIST_ENTRY First = Engine->RunQueue.Flink;
    ULONG Fence = 0;

    if (First != &Engine->RunQueue)
    {
        PDXGMMS2_SCHED_PACKET Head = CONTAINING_RECORD(First, DXGMMS2_SCHED_PACKET, Entry);

        if (Head->Dispatched && NT_SUCCESS(Head->DeferredStatus))
        {
            PLIST_ENTRY Entry;

            ASSERT(Head->SubmissionFenceId);
            if (!(Head->Flags & DXGMMS2_SCHEDULER_ADMIT_NO_TIMEOUT))
                Fence = Head->SubmissionFenceId;
            for (Entry = First->Flink; !Fence && Entry != &Engine->RunQueue; Entry = Entry->Flink)
            {
                PDXGMMS2_SCHED_PACKET Other = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);

                if (Other->DeviceCookie && Other->DeviceCookie != Head->DeviceCookie &&
                    Other->Ready && NT_SUCCESS(Other->DeferredStatus) &&
                    !(Other->Flags & DXGMMS2_SCHEDULER_ADMIT_PAGING))
                    Fence = Head->SubmissionFenceId;
            }
        }
    }
    if (Engine->WatchFence != Fence)
    {
        Engine->WatchFence = Fence;
        Engine->WatchStart = Fence ? KeQueryInterruptTime() : 0;
    }
}

/*
 * Dxgmms2SchedCoreAdmit
 *
 * Reserve a monotonically ordered fence slot. Unbound virtual submissions
 * receive their final slot when ready; patched and published fences are fixed.
 * A virtual submission with a fixed fence and paging work may get an earlier
 * slot than the one they asked for; OutFenceId is the one they keep.
 */
NTSTATUS
Dxgmms2SchedCoreAdmit(
    _Inout_ PDXGMMS2_SCHED_CORE Core,
    _In_ const DXGMMS2_SCHEDULER_ADMIT_INFO_V1 *Info,
    _Inout_ PDXGMMS2_SCHED_PACKET Packet,
    _Out_ PULONG OutFenceId)
{
    PDXGMMS2_SCHED_ENGINE Engine;
    ULONG FenceId;
    BOOLEAN Paging = (Info->Flags & DXGMMS2_SCHEDULER_ADMIT_PAGING) != 0;

    *OutFenceId = 0;
    if (!Core->AdmissionOpen)
        return STATUS_DEVICE_NOT_READY;
    Engine = Dxgmms2SchedCoreEngine(Core, Info->EngineOrdinal);
    if (Engine == NULL)
        return STATUS_INVALID_PARAMETER;
    if ((Info->Flags & DXGMMS2_SCHEDULER_ADMIT_UNBOUND_FENCE) != 0 &&
        ((Info->Flags & DXGMMS2_SCHEDULER_ADMIT_VIRTUAL) == 0 ||
         (Info->Flags & (DXGMMS2_SCHEDULER_ADMIT_PAGING | DXGMMS2_SCHEDULER_ADMIT_PRESENT)) != 0 ||
         Info->OwnerCookie == 0))
        return STATUS_INVALID_PARAMETER;
    if (Core->TotalPackets >= DXGMMS2_SCHED_MAX_PACKETS)
        return STATUS_DEVICE_BUSY;
    if ((Info->Flags & DXGMMS2_SCHEDULER_ADMIT_CONSUME_RESERVATION) != 0)
    {
        if (Engine->ReservedPacketCount == 0)
            return STATUS_INVALID_DEVICE_STATE;
    }
    else if (Core->TotalPackets +
                 Dxgmms2SchedCoreCountReservations(Core) >=
                 DXGMMS2_SCHED_MAX_PACKETS ||
             Engine->PendingPacketCount +
                 Engine->ReservedPacketCount >=
                 DXGMMS2_SCHED_MAX_PACKETS)
    {
        return STATUS_DEVICE_BUSY;
    }
    if (Engine->State == Dxgmms2EngineError || Engine->State == Dxgmms2EngineResetting)
        return STATUS_DEVICE_NOT_READY;

    if ((Info->Flags & DXGMMS2_SCHEDULER_ADMIT_PREFENCED) != 0)
    {
        if (Info->SubmissionFenceId == 0)
            return STATUS_INVALID_PARAMETER;
        FenceId = Info->SubmissionFenceId;
    }
    else
    {
        do
        {
            FenceId = (ULONG)InterlockedIncrement(&Engine->NextFenceId);
        } while (FenceId == 0);
    }

    /* A caller-supplied fence must not reorder the queue. */
    if (Engine->PendingPacketCount != 0 && (LONG)(FenceId - Engine->LastSubmittedFenceId) <= 0 &&
        Engine->LastSubmittedFenceId != 0)
        return STATUS_INVALID_PARAMETER;
    if ((Info->Flags & DXGMMS2_SCHEDULER_ADMIT_PREFENCED) != 0)
        Engine->NextFenceId = (LONG)FenceId;

    Packet->PacketCookie = Info->PacketCookie;
    Packet->OwnerCookie = Info->OwnerCookie;
    Packet->DeviceCookie = Info->Size == sizeof(DXGMMS2_SCHED_ADMIT) ?
        CONTAINING_RECORD(Info, DXGMMS2_SCHED_ADMIT, Info)->DeviceCookie : Info->OwnerCookie;
    Packet->Rebind = Info->Size == sizeof(DXGMMS2_SCHED_ADMIT) ?
        CONTAINING_RECORD(Info, DXGMMS2_SCHED_ADMIT, Info)->Rebind : NULL;
    Packet->SubmissionFenceId = FenceId;
    Packet->NodeOrdinal = Info->NodeOrdinal;
    Packet->Flags = Info->Flags;
    Packet->Priority = Info->Priority;
    Packet->DeferredStatus = STATUS_SUCCESS;
    Packet->DispatchSequence = 0;
    Packet->Dispatched = FALSE;
    Packet->Claimed = FALSE;
    Packet->ClaimToken = 0;
    Packet->FenceBound = (Info->Flags & DXGMMS2_SCHEDULER_ADMIT_UNBOUND_FENCE) == 0;
    Packet->Ready = Packet->FenceBound && (Info->Flags & DXGMMS2_SCHEDULER_ADMIT_HOLD) == 0;
    Packet->PriorityTarget = FALSE;
    Packet->ReplayFenceId = 0;
    Packet->ReplayCancelStatus = STATUS_SUCCESS;

    InsertTailList(&Engine->RunQueue, &Packet->Entry);
    Engine->PendingPacketCount++;
    if ((Info->Flags & DXGMMS2_SCHEDULER_ADMIT_CONSUME_RESERVATION) != 0)
        Engine->ReservedPacketCount--;
    Engine->LastSubmittedFenceId = FenceId;
    Core->TotalPackets++;
    /* The contexts that wait may need this very paging work before they become ready. */
    if (Packet->FenceBound && (Paging || (Packet->OwnerCookie != 0 && (Info->Flags & DXGMMS2_SCHEDULER_ADMIT_VIRTUAL) != 0)))
    {
        PLIST_ENTRY First = Dxgmms2SchedCoreFindWaitingWork(Engine, Packet);

        if (First != NULL)
            Dxgmms2SchedCoreMoveAhead(Packet, First);
    }
    if (Packet->Ready)
        Dxgmms2SchedCoreUpdateWatch(Engine);
    *OutFenceId = Packet->SubmissionFenceId;
    return STATUS_SUCCESS;
}

static PDXGMMS2_SCHED_PACKET
Dxgmms2SchedCoreNextReady(
    _In_ PDXGMMS2_SCHED_CORE Core,
    _In_ PDXGMMS2_SCHED_ENGINE Engine,
    _Out_ PLIST_ENTRY *First)
{
    PLIST_ENTRY Entry;
    PDXGMMS2_SCHED_PACKET Best = NULL;
    ULONG Dispatched = 0;

    *First = NULL;
    if (Engine->State != Dxgmms2EngineIdle && Engine->State != Dxgmms2EngineRunning)
        return NULL;
    for (Entry = Engine->RunQueue.Flink; Entry != &Engine->RunQueue; Entry = Entry->Flink)
    {
        PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);

        if (Packet->Dispatched)
        {
            /* Preemption can leave a rejected submission behind work that
             * must be resubmitted. Its published fence remains a barrier. */
            if (*First != NULL && !NT_SUCCESS(Packet->DeferredStatus))
                return Best;
            /* A rejected packet holds no slot in the hardware queue. */
            if (NT_SUCCESS(Packet->DeferredStatus) &&
                ++Dispatched >= Core->MaxDispatched)
                return NULL;
            continue;
        }
        if (*First == NULL)
            *First = Entry;
        if (Packet->Claimed)
            return NULL;
        /* Published/patched fences are barriers. Only unbound reservations
         * can exchange fence slots; neither a fixed packet nor anything
         * after it may pass the earlier reservations. */
        if (Packet->FenceBound)
            return *First == Entry && Packet->Ready ? Packet : Best;
        if (!Packet->Ready)
            continue;
        /* MarkReady admits only the first unsubmitted packet of each owner.
         * Prefer higher priority, and rotate equal-priority ready contexts.
         * FIFO admission alone lets a busy game delay DWM by a whole batch. */
        if (Best == NULL || Packet->Priority > Best->Priority ||
            (Packet->Priority == Best->Priority &&
             Best->OwnerCookie == Engine->LastDispatchedOwner &&
             Packet->OwnerCookie != Engine->LastDispatchedOwner))
        {
            Best = Packet;
        }
    }
    return Best;
}

NTSTATUS
Dxgmms2SchedCoreMarkReady(
    _Inout_ PDXGMMS2_SCHED_CORE Core,
    _In_ ULONG EngineOrdinal,
    _In_ ULONGLONG PacketCookie)
{
    PDXGMMS2_SCHED_ENGINE Engine = Dxgmms2SchedCoreEngine(Core, EngineOrdinal);
    PLIST_ENTRY Entry;

    if (Engine == NULL || PacketCookie == 0)
        return STATUS_INVALID_PARAMETER;
    for (Entry = Engine->RunQueue.Flink; Entry != &Engine->RunQueue; Entry = Entry->Flink)
    {
        PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);
        PLIST_ENTRY Earlier;

        if (Packet->PacketCookie != PacketCookie)
            continue;
        for (Earlier = Engine->RunQueue.Flink; Earlier != Entry; Earlier = Earlier->Flink)
        {
            PDXGMMS2_SCHED_PACKET Previous = CONTAINING_RECORD(Earlier, DXGMMS2_SCHED_PACKET, Entry);

            if (!Previous->Dispatched && Packet->OwnerCookie != 0 && Previous->OwnerCookie == Packet->OwnerCookie)
                return STATUS_DEVICE_BUSY;
        }
        if (!Packet->Ready)
        {
            Packet->Ready = TRUE;
            Dxgmms2SchedCoreUpdateWatch(Engine);
        }
        return STATUS_SUCCESS;
    }
    return STATUS_NOT_FOUND;
}

/* Jobs whose context still waits for a signal may stay queued while the engine is suspended */
static BOOLEAN
Dxgmms2SchedCoreIsQuiet(
    _In_ PDXGMMS2_SCHED_CORE Core,
    _In_ PDXGMMS2_SCHED_ENGINE Engine)
{
    PLIST_ENTRY Entry, First;

    for (Entry = Engine->RunQueue.Flink; Entry != &Engine->RunQueue; Entry = Entry->Flink)
    {
        PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);

        if (Packet->Dispatched || Packet->Claimed || (Packet->Flags & DXGMMS2_SCHEDULER_ADMIT_PAGING))
            return FALSE;
    }
    return Dxgmms2SchedCoreNextReady(Core, Engine, &First) == NULL;
}

/*
 * Dxgmms2SchedCoreClaim
 *
 * Hands the first eligible packet to one dispatcher. Dispatched packets form
 * a prefix of the FIFO and remain queued until their fences retire.
 * Only one dispatch claim may be outstanding on an engine, so miniport submit
 * order cannot diverge from queue order.
 */
BOOLEAN
Dxgmms2SchedCoreClaim(
    _Inout_ PDXGMMS2_SCHED_CORE Core,
    _In_ ULONG EngineOrdinal,
    _Out_ DXGMMS2_SCHEDULER_CLAIM_V1 *Claim)
{
    PDXGMMS2_SCHED_ENGINE Engine = Dxgmms2SchedCoreEngine(Core, EngineOrdinal);
    PDXGMMS2_SCHED_PACKET Packet;
    PLIST_ENTRY First;

    if (Engine == NULL || IsListEmpty(&Engine->RunQueue))
        return FALSE;
    Packet = Dxgmms2SchedCoreNextReady(Core, Engine, &First);
    if (Packet == NULL)
        return FALSE;

    /* Keep the reserved identity set and queue's fence order intact while
     * moving ready work ahead of contexts waiting for dependencies. */
    if (&Packet->Entry != First)
        Dxgmms2SchedCoreMoveAhead(Packet, First);

    Packet->Claimed = TRUE;
    Packet->ClaimToken = Engine->NextClaimToken++;
    if (Engine->NextClaimToken == 0)
        Engine->NextClaimToken = 1;
    Engine->State = Dxgmms2EngineSubmitting;

    Claim->NodeOrdinal = EngineOrdinal;
    Claim->EngineOrdinal = EngineOrdinal;
    Claim->PacketCookie = Packet->PacketCookie;
    Claim->ClaimToken = Packet->ClaimToken;
    Claim->SubmissionFenceId = Packet->SubmissionFenceId;
    Claim->Flags = Packet->Flags;
    return TRUE;
}

static PDXGMMS2_SCHED_PACKET
Dxgmms2SchedCoreFindClaim(
    _In_ PDXGMMS2_SCHED_ENGINE Engine,
    _In_ ULONGLONG ClaimToken)
{
    PLIST_ENTRY Entry;

    if (ClaimToken == 0)
        return NULL;
    for (Entry = Engine->RunQueue.Flink; Entry != &Engine->RunQueue; Entry = Entry->Flink)
    {
        PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);

        if (Packet->Claimed && Packet->ClaimToken == ClaimToken)
            return Packet;
    }
    return NULL;
}

/*
 * Dxgmms2SchedCorePublishDispatch
 *
 * Marks the claimed packet as dispatched.  The caller invokes this
 * immediately before the miniport submit, so the fence becomes visible as
 * submitted in the same order the hardware receives the work.
 */
NTSTATUS
Dxgmms2SchedCorePublishDispatch(
    _Inout_ PDXGMMS2_SCHED_CORE Core,
    _In_ ULONG EngineOrdinal,
    _In_ ULONGLONG ClaimToken)
{
    PDXGMMS2_SCHED_ENGINE Engine = Dxgmms2SchedCoreEngine(Core, EngineOrdinal);
    PDXGMMS2_SCHED_PACKET Packet;

    if (Engine == NULL)
        return STATUS_INVALID_PARAMETER;
    Packet = Dxgmms2SchedCoreFindClaim(Engine, ClaimToken);
    if (Packet == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Packet->Dispatched)
        return STATUS_INVALID_DEVICE_STATE;
    Packet->Dispatched = TRUE;
    Packet->FenceBound = TRUE;
    Engine->LastDispatchedOwner = Packet->OwnerCookie;
    Packet->DispatchSequence = ++Core->NextDispatchSequence;
    if (Packet->DispatchSequence == 0)
        Packet->DispatchSequence = ++Core->NextDispatchSequence;
    Dxgmms2SchedCoreUpdateWatch(Engine);
    return STATUS_SUCCESS;
}

/*
 * Dxgmms2SchedCoreCompleteDispatch
 *
 * Commits the outcome of the miniport submit exactly once.  A failed dispatch
 * removes the packet immediately and hands it back for terminalization.
 * A malformed virtual submission is an ordered no-op: the miniport has
 * rejected its contents, but its fence cannot retire ahead of earlier work.
 */
NTSTATUS
Dxgmms2SchedCoreCompleteDispatch(
    _Inout_ PDXGMMS2_SCHED_CORE Core,
    _In_ ULONG EngineOrdinal,
    _In_ ULONGLONG ClaimToken,
    _In_ NTSTATUS DispatchStatus,
    _Outptr_result_maybenull_ PDXGMMS2_SCHED_PACKET *OutFailed)
{
    PDXGMMS2_SCHED_ENGINE Engine = Dxgmms2SchedCoreEngine(Core, EngineOrdinal);
    PDXGMMS2_SCHED_PACKET Packet;

    *OutFailed = NULL;
    if (Engine == NULL)
        return STATUS_INVALID_PARAMETER;
    Packet = Dxgmms2SchedCoreFindClaim(Engine, ClaimToken);
    if (Packet == NULL)
        return STATUS_INVALID_PARAMETER;

    Packet->Claimed = FALSE;
    Packet->ClaimToken = 0;
    if (DispatchStatus == STATUS_INVALID_PARAMETER && Packet->Dispatched &&
        (Packet->Flags & DXGMMS2_SCHEDULER_ADMIT_VIRTUAL) != 0)
    {
        Packet->DeferredStatus = DispatchStatus;
        Dxgmms2SchedCoreUpdateWatch(Engine);
        if (Engine->State == Dxgmms2EngineSubmitting)
            Engine->State = Dxgmms2EngineRunning;
        return STATUS_SUCCESS;
    }
    if (!NT_SUCCESS(DispatchStatus))
    {
        RemoveEntryList(&Packet->Entry);
        InitializeListHead(&Packet->Entry);
        Engine->PendingPacketCount--;
        Core->TotalPackets--;
        Packet->Dispatched = FALSE;
        Packet->DispatchSequence = 0;
        *OutFailed = Packet;
        Dxgmms2SchedCoreUpdateWatch(Engine);
        /* Only the dispatch's own state may be retired here.  Reset, preempt
         * and suspend take the engine away from the submitter, and committing
         * a claim must not put it back. */
        if (Engine->State == Dxgmms2EngineSubmitting)
            Engine->State = IsListEmpty(&Engine->RunQueue) ? Dxgmms2EngineIdle : Dxgmms2EngineRunning;
        return STATUS_SUCCESS;
    }
    if (Engine->State == Dxgmms2EngineSubmitting)
        Engine->State = Dxgmms2EngineRunning;
    return STATUS_SUCCESS;
}

/*
 * Dxgmms2SchedCoreNotifyCompletion
 *
 * Retires every dispatched packet at or below the reported fence watermark.
 * The walk stops at the first packet that was never dispatched, so a hardware
 * watermark can never retire work the miniport has not seen.
 */
ULONG
Dxgmms2SchedCoreNotifyCompletion(
    _Inout_ PDXGMMS2_SCHED_CORE Core,
    _In_ ULONG EngineOrdinal,
    _In_ ULONG CompletedFenceId,
    _Out_writes_to_(Capacity, return) PDXGMMS2_SCHED_PACKET *Retired,
    _In_ ULONG Capacity)
{
    PDXGMMS2_SCHED_ENGINE Engine = Dxgmms2SchedCoreEngine(Core, EngineOrdinal);
    ULONG Count = 0;

    if (Engine == NULL)
        return 0;
    /*
     * A zero watermark means "re-evaluate against what was already reported".
     * The hardware can complete a packet while its dispatch claim is still
     * outstanding, in which case that notification could not retire it; the
     * claim's committer replays the sweep so the packet is not stranded.
     */
    if (CompletedFenceId == 0)
        CompletedFenceId = Engine->LastCompletedFenceId;
    else if ((LONG)(CompletedFenceId - Engine->LastCompletedFenceId) > 0)
        Engine->LastCompletedFenceId = CompletedFenceId;
    while (Count < Capacity && !IsListEmpty(&Engine->RunQueue))
    {
        PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Engine->RunQueue.Flink, DXGMMS2_SCHED_PACKET, Entry);

        if (!Packet->Dispatched || Packet->Claimed)
            break;
        /* A rejected packet contains no GPU work. Reaching the queue head
         * proves all its predecessors have retired, even if no interrupt
         * carries the rejected fence itself. Never advance the hardware
         * watermark here: a later valid submission still needs completion. */
        if (NT_SUCCESS(Packet->DeferredStatus) &&
            (CompletedFenceId == 0 ||
             (LONG)(CompletedFenceId - Packet->SubmissionFenceId) < 0))
            break;
        RemoveEntryList(&Packet->Entry);
        InitializeListHead(&Packet->Entry);
        Engine->PendingPacketCount--;
        Core->TotalPackets--;
        Retired[Count++] = Packet;
    }
    if (Count)
        Dxgmms2SchedCoreUpdateWatch(Engine);
    if (IsListEmpty(&Engine->RunQueue) && Engine->State == Dxgmms2EngineRunning)
        Engine->State = Dxgmms2EngineIdle;
    return Count;
}

/* Later reservations slide down over a cancelled slot, leaving the newest id of the unbound run free. */
static VOID
Dxgmms2SchedCoreGiveBackFenceSlot(
    _Inout_ PDXGMMS2_SCHED_ENGINE Engine,
    _Inout_ PDXGMMS2_SCHED_PACKET Packet)
{
    PLIST_ENTRY Entry;
    ULONG Fence = Packet->SubmissionFenceId;

    for (Entry = Packet->Entry.Flink; Entry != &Engine->RunQueue; Entry = Entry->Flink)
    {
        PDXGMMS2_SCHED_PACKET Later = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);
        ULONG Slot;

        /* TODO: an id left below a fixed fence stays unused, and a miniport tracking contiguous ids stalls behind it */
        if (Later->FenceBound || Later->Claimed)
            break;
        Slot = Later->SubmissionFenceId;
        Later->SubmissionFenceId = Fence;
        Fence = Slot;
    }
    Packet->SubmissionFenceId = Fence;
    if (Engine->LastSubmittedFenceId == Fence)
        Engine->LastSubmittedFenceId = Fence - 1;
    if ((ULONG)Engine->NextFenceId == Fence)
        Engine->NextFenceId = (LONG)(Fence - 1);
}

static ULONG
Dxgmms2SchedCoreRemoveMatching(
    _Inout_ PDXGMMS2_SCHED_CORE Core,
    _In_ ULONGLONG OwnerCookie,
    _In_ BOOLEAN MatchAll,
    _In_ BOOLEAN IncludeDispatched,
    _Out_writes_to_(Capacity, return) PDXGMMS2_SCHED_PACKET *Removed,
    _In_ ULONG Capacity)
{
    ULONG Count = 0;
    ULONG Index;

    for (Index = 0; Index < Core->EngineCount && Count < Capacity; ++Index)
    {
        PDXGMMS2_SCHED_ENGINE Engine = &Core->Engines[Index];
        PLIST_ENTRY Entry = Engine->RunQueue.Flink;

        while (Entry != &Engine->RunQueue && Count < Capacity)
        {
            PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);
            PLIST_ENTRY Next = Entry->Flink;

            /* A packet the miniport already owns cannot be pulled back here;
             * it terminalizes through completion or reset instead. */
            if ((MatchAll || Packet->OwnerCookie == OwnerCookie) && (IncludeDispatched || (!Packet->Dispatched && !Packet->Claimed)))
            {
                if (!MatchAll && !Packet->FenceBound)
                    Dxgmms2SchedCoreGiveBackFenceSlot(Engine, Packet);
                RemoveEntryList(&Packet->Entry);
                InitializeListHead(&Packet->Entry);
                Engine->PendingPacketCount--;
                Core->TotalPackets--;
                Removed[Count++] = Packet;
            }
            Entry = Next;
        }
        Dxgmms2SchedCoreUpdateWatch(Engine);
        if (IsListEmpty(&Engine->RunQueue) && Engine->State == Dxgmms2EngineRunning)
            Engine->State = Dxgmms2EngineIdle;
    }
    return Count;
}

ULONG
Dxgmms2SchedCoreCancelOwner(
    _Inout_ PDXGMMS2_SCHED_CORE Core,
    _In_ ULONGLONG OwnerCookie,
    _Out_writes_to_(Capacity, return) PDXGMMS2_SCHED_PACKET *Cancelled,
    _In_ ULONG Capacity)
{
    return Dxgmms2SchedCoreRemoveMatching(Core, OwnerCookie, FALSE, FALSE, Cancelled, Capacity);
}

ULONG
Dxgmms2SchedCoreAbortAll(
    _Inout_ PDXGMMS2_SCHED_CORE Core,
    _In_ BOOLEAN IncludeDispatched,
    _Out_writes_to_(Capacity, return) PDXGMMS2_SCHED_PACKET *Aborted,
    _In_ ULONG Capacity)
{
    return Dxgmms2SchedCoreRemoveMatching(Core, 0, TRUE, IncludeDispatched, Aborted, Capacity);
}

BOOLEAN
Dxgmms2SchedCoreIsIdle(
    _In_ PDXGMMS2_SCHED_CORE Core)
{
    return Core->TotalPackets == 0;
}

NTSTATUS
Dxgmms2SchedCoreQueryEngine(
    _In_ PDXGMMS2_SCHED_CORE Core,
    _In_ ULONG EngineOrdinal,
    _Inout_ DXGMMS2_SCHEDULER_ENGINE_STATUS_V1 *Status)
{
    PDXGMMS2_SCHED_ENGINE Engine = Dxgmms2SchedCoreEngine((PDXGMMS2_SCHED_CORE)Core, EngineOrdinal);

    if (Engine == NULL)
        return STATUS_INVALID_PARAMETER;
    Status->State = Engine->State;
    Status->PendingPacketCount = Engine->PendingPacketCount;
    Status->LastSubmittedFenceId = Engine->LastSubmittedFenceId;
    Status->LastCompletedFenceId = Engine->LastCompletedFenceId;
    if (Status->Size == sizeof(DXGMMS2_SCHED_WATCH))
    {
        DXGMMS2_SCHED_WATCH *Watch = CONTAINING_RECORD(Status, DXGMMS2_SCHED_WATCH, Status);

        Watch->Available = TRUE;
        Watch->Start = Engine->WatchStart;
        Watch->Fence = Engine->WatchFence;
        Watch->Quiet = Dxgmms2SchedCoreIsQuiet(Core, Engine);
    }
    Status->OldestKickedFenceId = 0;
    if (!IsListEmpty(&Engine->RunQueue))
    {
        PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Engine->RunQueue.Flink, DXGMMS2_SCHED_PACKET, Entry);

        if (Packet->Dispatched)
            Status->OldestKickedFenceId = Packet->SubmissionFenceId;
    }
    return STATUS_SUCCESS;
}

_IRQL_requires_max_(HIGH_LEVEL)
ULONG
Dxgmms2SchedCoreReadEngineState(
    _In_ PDXGMMS2_SCHED_CORE Core,
    _In_ ULONG EngineOrdinal)
{
    ASSERT(Core != NULL);
    if (EngineOrdinal >= RTL_NUMBER_OF(Core->Engines) ||
        !ReadBooleanAcquire(&Core->Started) ||
        EngineOrdinal >= ReadULongAcquire(&Core->EngineCount))
    {
        return Dxgmms2EngineError;
    }
    return ReadULongAcquire(&Core->Engines[EngineOrdinal].State);
}

/*
 * Dxgmms2SchedCoreReserve / Unreserve
 *
 * A caller that must build a packet before it can admit it reserves its queue
 * slot first, so the depth bound is enforced against work in preparation as
 * well as work already queued and a build cannot fail admission afterwards.
 */
NTSTATUS
Dxgmms2SchedCoreReserve(
    _Inout_ PDXGMMS2_SCHED_CORE Core,
    _In_ ULONG EngineOrdinal)
{
    PDXGMMS2_SCHED_ENGINE Engine = Dxgmms2SchedCoreEngine(Core, EngineOrdinal);

    if (Engine == NULL)
        return STATUS_INVALID_PARAMETER;
    if (!Core->AdmissionOpen)
        return STATUS_DEVICE_NOT_READY;
    /*
     * A reservation protects one slot in the adapter-wide packet pool, not
     * merely this engine's queue.  Without the global sum, another engine can
     * fill the pool after this call succeeds and make the promised consuming
     * admission fail.
     */
    if (Core->TotalPackets +
            Dxgmms2SchedCoreCountReservations(Core) >=
            DXGMMS2_SCHED_MAX_PACKETS ||
        Engine->PendingPacketCount +
            Engine->ReservedPacketCount >=
            DXGMMS2_SCHED_MAX_PACKETS)
        return STATUS_DEVICE_BUSY;
    Engine->ReservedPacketCount++;
    return STATUS_SUCCESS;
}

VOID
Dxgmms2SchedCoreUnreserve(
    _Inout_ PDXGMMS2_SCHED_CORE Core,
    _In_ ULONG EngineOrdinal)
{
    PDXGMMS2_SCHED_ENGINE Engine = Dxgmms2SchedCoreEngine(Core, EngineOrdinal);

    if (Engine != NULL && Engine->ReservedPacketCount != 0)
        Engine->ReservedPacketCount--;
}

ULONG
Dxgmms2SchedCoreResetDispatched(
    _Inout_ PDXGMMS2_SCHED_CORE Core,
    _In_ ULONG EngineOrdinal,
    _Out_writes_to_(Capacity, return) PDXGMMS2_SCHED_PACKET *Packets,
    _In_ ULONG Capacity)
{
    PDXGMMS2_SCHED_ENGINE Engine = Dxgmms2SchedCoreEngine(Core, EngineOrdinal);
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    if (Engine == NULL)
        return 0;
    for (Entry = Engine->RunQueue.Flink; Entry != &Engine->RunQueue && Count < Capacity; Entry = Entry->Flink)
    {
        PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);

        if (!Packet->Dispatched || Packet->Claimed ||
            !NT_SUCCESS(Packet->DeferredStatus))
            continue;
        Packet->Dispatched = FALSE;
        Packet->DispatchSequence = 0;
        Packets[Count++] = Packet;
    }
    Dxgmms2SchedCoreUpdateWatch(Engine);
    return Count;
}

BOOLEAN
Dxgmms2SchedCorePeekNext(
    _In_ PDXGMMS2_SCHED_CORE Core,
    _In_ ULONG EngineOrdinal,
    _Out_ PULONGLONG OutPacketCookie)
{
    PDXGMMS2_SCHED_ENGINE Engine = Dxgmms2SchedCoreEngine((PDXGMMS2_SCHED_CORE)Core, EngineOrdinal);
    PDXGMMS2_SCHED_PACKET Packet;
    PLIST_ENTRY First;

    *OutPacketCookie = 0;
    if (Engine == NULL || IsListEmpty(&Engine->RunQueue))
        return FALSE;
    Packet = Dxgmms2SchedCoreNextReady(Core, Engine, &First);
    if (Packet == NULL)
        return FALSE;
    *OutPacketCookie = Packet->PacketCookie;
    return TRUE;
}

BOOLEAN
Dxgmms2SchedCoreGetOldestDispatched(
    _In_ PDXGMMS2_SCHED_CORE Core,
    _Out_ PULONG EngineOrdinal,
    _Out_ PULONG FenceId,
    _Out_ PULONGLONG PacketCookie)
{
    ULONGLONG OldestDispatchSequence = 0;
    ULONG Index;

    *EngineOrdinal = 0;
    *FenceId = 0;
    *PacketCookie = 0;
    for (Index = 0; Index < Core->EngineCount; ++Index)
    {
        const DXGMMS2_SCHED_ENGINE *Engine = &Core->Engines[Index];

        const DXGMMS2_SCHED_PACKET *Packet;

        if (!Engine->WatchFence)
            continue;
        ASSERT(!IsListEmpty(&Engine->RunQueue));
        Packet = CONTAINING_RECORD(Engine->RunQueue.Flink, DXGMMS2_SCHED_PACKET, Entry);
        ASSERT(Packet->Dispatched);
        ASSERT(Packet->SubmissionFenceId == Engine->WatchFence);
        if (!OldestDispatchSequence || Packet->DispatchSequence < OldestDispatchSequence)
        {
            OldestDispatchSequence = Packet->DispatchSequence;
            *EngineOrdinal = Index;
            *FenceId = Engine->WatchFence;
            *PacketCookie = Packet->PacketCookie;
        }
    }
    return *FenceId != 0;
}

BOOLEAN
Dxgmms2SchedCoreGetOldestDispatchedOnEngine(
    _In_ PDXGMMS2_SCHED_CORE Core,
    _In_ ULONG EngineOrdinal,
    _Out_ PULONG FenceId,
    _Out_ PULONGLONG PacketCookie)
{
    PDXGMMS2_SCHED_ENGINE Engine;
    PDXGMMS2_SCHED_PACKET Packet;

    *FenceId = 0;
    *PacketCookie = 0;
    Engine = Dxgmms2SchedCoreEngine(Core, EngineOrdinal);
    if (Engine == NULL || IsListEmpty(&Engine->RunQueue))
        return FALSE;

    Packet = CONTAINING_RECORD(
                 Engine->RunQueue.Flink,
                 DXGMMS2_SCHED_PACKET,
                 Entry);
    if (!Packet->Dispatched)
        return FALSE;

    *FenceId = Packet->SubmissionFenceId;
    *PacketCookie = Packet->PacketCookie;
    return TRUE;
}

/*
 * Dxgmms2SchedCoreIsValidTransition
 *
 * The engine state machine.  Every move an engine may make lives here, so a
 * caller cannot drive an engine into a state the scheduler does not model.
 */
BOOLEAN
Dxgmms2SchedCoreIsValidTransition(
    _In_ ULONG OldState,
    _In_ ULONG NewState)
{
    if (OldState >= Dxgmms2EngineStateCount || NewState >= Dxgmms2EngineStateCount)
        return FALSE;
    if (OldState == NewState)
        return TRUE;
    if (NewState == Dxgmms2EngineResetting)
        return (OldState != Dxgmms2EngineResetComplete);

    switch (OldState)
    {
        case Dxgmms2EngineIdle:
            return (NewState == Dxgmms2EngineBudgetComputed || NewState == Dxgmms2EngineSubmitting || NewState == Dxgmms2EngineSuspended || NewState == Dxgmms2EngineFlipPending || NewState == Dxgmms2EngineError);
        case Dxgmms2EngineBudgetComputed:
            return (NewState == Dxgmms2EngineIdle || NewState == Dxgmms2EngineSubmitting || NewState == Dxgmms2EngineSuspended || NewState == Dxgmms2EngineError);
        case Dxgmms2EngineSubmitting:
            return (NewState == Dxgmms2EngineRunning || NewState == Dxgmms2EngineIdle || NewState == Dxgmms2EngineError);
        case Dxgmms2EngineRunning:
            /* Submitting is reachable from Running: the scheduler pipelines,
             * claiming the next packet while the previous one is in flight. */
            return (NewState == Dxgmms2EngineCompleting || NewState == Dxgmms2EnginePreempting || NewState == Dxgmms2EngineSubmitting || NewState == Dxgmms2EngineIdle || NewState == Dxgmms2EngineSuspended || NewState == Dxgmms2EngineError);
        case Dxgmms2EnginePreempting:
            return (NewState == Dxgmms2EnginePreempted || NewState == Dxgmms2EngineRunning || NewState == Dxgmms2EngineError);
        case Dxgmms2EnginePreempted:
            return (NewState == Dxgmms2EngineIdle || NewState == Dxgmms2EngineSubmitting || NewState == Dxgmms2EngineSuspended || NewState == Dxgmms2EngineError);
        case Dxgmms2EngineResetting:
            return (NewState == Dxgmms2EngineResetComplete || NewState == Dxgmms2EngineError);
        case Dxgmms2EngineResetComplete:
            return (NewState == Dxgmms2EngineIdle || NewState == Dxgmms2EngineSuspended || NewState == Dxgmms2EngineError);
        case Dxgmms2EngineSuspended:
            return (NewState == Dxgmms2EngineResuming || NewState == Dxgmms2EngineError);
        case Dxgmms2EngineResuming:
            return (NewState == Dxgmms2EngineIdle || NewState == Dxgmms2EngineSuspended || NewState == Dxgmms2EngineError);
        case Dxgmms2EngineFlipPending:
            return (NewState == Dxgmms2EngineFlipExecuting || NewState == Dxgmms2EngineIdle || NewState == Dxgmms2EngineError);
        case Dxgmms2EngineFlipExecuting:
            return (NewState == Dxgmms2EngineCompleting || NewState == Dxgmms2EngineIdle || NewState == Dxgmms2EngineError);
        case Dxgmms2EngineCompleting:
            return (NewState == Dxgmms2EngineIdle || NewState == Dxgmms2EngineRunning || NewState == Dxgmms2EngineError);
        default:
            return FALSE;
    }
}

NTSTATUS
Dxgmms2SchedCoreSetEngineState(
    _Inout_ PDXGMMS2_SCHED_CORE Core,
    _In_ ULONG EngineOrdinal,
    _In_ ULONG ExpectedState,
    _In_ ULONG NewState,
    _Out_opt_ PULONG OutPreviousState)
{
    PDXGMMS2_SCHED_ENGINE Engine = Dxgmms2SchedCoreEngine(Core, EngineOrdinal);

    if (OutPreviousState != NULL)
        *OutPreviousState = Dxgmms2EngineError;
    if (Engine == NULL || NewState >= Dxgmms2EngineStateCount)
        return STATUS_INVALID_PARAMETER;
    if (ExpectedState != DXGMMS2_ENGINE_STATE_ANY && ExpectedState >= Dxgmms2EngineStateCount)
        return STATUS_INVALID_PARAMETER;
    if (OutPreviousState != NULL)
        *OutPreviousState = Engine->State;
    if (ExpectedState != DXGMMS2_ENGINE_STATE_ANY && Engine->State != ExpectedState)
        return STATUS_INVALID_DEVICE_STATE;
    if (!Dxgmms2SchedCoreIsValidTransition(Engine->State, NewState))
        return STATUS_INVALID_DEVICE_STATE;
    if (NewState == Dxgmms2EngineSuspended && (Engine->State == Dxgmms2EngineIdle || Engine->State == Dxgmms2EngineRunning) && !Dxgmms2SchedCoreIsQuiet(Core, Engine))
        return STATUS_DEVICE_BUSY;
    if (NewState == Dxgmms2EngineIdle || NewState == Dxgmms2EngineResetComplete)
    {
        Engine->PriorityReplay = FALSE;
        Engine->ReplayPrepared = FALSE;
    }
    Engine->State = NewState;
    return STATUS_SUCCESS;
}

/* EOF */

/*
 * Dxgmms2SchedCoreStop
 *
 * Returns the core to its pre-start state so the same adapter can be started
 * again after a PnP stop.  The caller must have drained every queue first.
 */
NTSTATUS
Dxgmms2SchedCoreStop(
    _Inout_ PDXGMMS2_SCHED_CORE Core)
{
    ULONG Index;

    if (!Core->Started)
        return STATUS_SUCCESS;
    if (Core->TotalPackets != 0)
        return STATUS_DEVICE_BUSY;
    for (Index = 0; Index < Core->EngineCount; ++Index)
    {
        PDXGMMS2_SCHED_ENGINE Engine = &Core->Engines[Index];

        if (!IsListEmpty(&Engine->RunQueue))
            return STATUS_DEVICE_BUSY;
        Dxgmms2SchedCoreInitializeEngine(Engine);
    }
    Core->EngineCount = 0;
    Core->AdmissionOpen = FALSE;
    Core->Started = FALSE;
    return STATUS_SUCCESS;
}

/* EOF */
