/*
 * PROJECT:     LiberNT graphics scheduler
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decide whether a ready context can interrupt a software-scheduled DMA queue
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "scheduler_core.h"
#include <windef.h>
#include <d3dkmddi.h>
#include <d3dkmthk.h>

#include "preemption_interface.h"

struct _DXGMMS2_PREEMPTION_STATE
{
    DXGK_VIDSCHCAPS SchedulingCaps;
    D3DKMDT_PREEMPTION_CAPS PreemptionCaps;
    ULONG NodeOrdinal;
    ULONG PendingFenceId;
    BOOLEAN SoftwareDma;
    BOOLEAN PreemptCommandAvailable;
    BOOLEAN Completing;
    BOOLEAN ResetHeld;
    BOOLEAN Stopping;
    BOOLEAN RetryTimeout;
    BOOLEAN FixedFences;
};

static __inline ULONGLONG
Dxgmms2PriorityPreemptionTarget(
    _In_ const DXGMMS2_SCHED_CORE *Core,
    _In_ ULONG EngineOrdinal,
    _In_ const DXGMMS2_PREEMPTION_STATE *State,
    _In_reads_(Count) const DXGMMS2_PREEMPTION_PACKET *Packets,
    _In_ ULONG Count)
{
    const DXGMMS2_SCHED_ENGINE *Engine;
    const LIST_ENTRY *Entry;
    D3DKMT_SCHEDULINGPRIORITYCLASS Highest = D3DKMT_SCHEDULINGPRIORITYCLASS_IDLE;
    ULONGLONG Target = 0;
    ULONG Index = 0, Running = 0, LastMovable = 0, Barrier = 0, Oldest;

    ASSERT(Core != NULL);
    ASSERT(State != NULL);
    if (!Core->Started || !Core->AdmissionOpen || EngineOrdinal >= Core->EngineCount ||
        !State->SoftwareDma || !State->PreemptCommandAvailable || !State->SchedulingCaps.PreemptionAware ||
        !State->SchedulingCaps.MultiEngineAware ||
        State->PreemptionCaps.GraphicsPreemptionGranularity == D3DKMDT_GRAPHICS_PREEMPTION_NONE ||
        State->PendingFenceId || State->Completing ||
        State->ResetHeld || State->Stopping)
        return 0;

    Engine = &Core->Engines[EngineOrdinal];
    if (Engine->State != Dxgmms2EngineRunning || Count != Engine->PendingPacketCount || Count < 2)
        return 0;

    ASSERT(Packets != NULL);
    ASSERT(!IsListEmpty(&Engine->RunQueue));
    Oldest = CONTAINING_RECORD(Engine->RunQueue.Flink, DXGMMS2_SCHED_PACKET, Entry)->SubmissionFenceId;
    for (Entry = Engine->RunQueue.Flink; Entry != &Engine->RunQueue; Entry = Entry->Flink)
    {
        const DXGMMS2_SCHED_PACKET *Packet = CONTAINING_RECORD(Entry, DXGMMS2_SCHED_PACKET, Entry);
        const DXGMMS2_PREEMPTION_PACKET *Info;
        const LIST_ENTRY *Earlier;

        ASSERT(Index < Count);
        Info = &Packets[Index++];
        if (Packet->PacketCookie != Info->PacketCookie || Packet->NodeOrdinal != State->NodeOrdinal ||
            Packet->Claimed || !NT_SUCCESS(Packet->DeferredStatus) ||
            (ULONG)Info->PriorityClass > D3DKMT_SCHEDULINGPRIORITYCLASS_REALTIME)
            return 0;
        if (Packet->Dispatched)
        {
            ASSERT(Packet->FenceBound);
            if (LastMovable || !(Packet->Flags & DXGMMS2_SCHEDULER_ADMIT_UNBOUND_FENCE))
                return 0;
            if (Info->PriorityClass > Highest)
                Highest = Info->PriorityClass;
            ++Running;
            continue;
        }
        if (Packet->FenceBound)
        {
            Barrier = Packet->SubmissionFenceId;
            break;
        }
        LastMovable = Packet->SubmissionFenceId;
        if (!Packet->Ready || Info->PriorityClass <= Highest)
            continue;
        for (Earlier = Engine->RunQueue.Flink; Earlier != Entry; Earlier = Earlier->Flink)
        {
            if (CONTAINING_RECORD(Earlier, DXGMMS2_SCHED_PACKET, Entry)->OwnerCookie == Packet->OwnerCookie)
                break;
        }
        if (Earlier == Entry)
        {
            Highest = Info->PriorityClass;
            Target = Packet->PacketCookie;
        }
    }

    if (!Running || !Target)
        return 0;
    /* One fresh reservation per interrupted packet must extend the movable slots before the next fixed fence. */
    for (Index = 0; Index < Running; ++Index)
    {
        ULONG Spare = Packets[Index].SpareFenceId;

        if (!Spare || (LONG)(Spare - LastMovable) <= 0 || (LONG)(Spare - Oldest) <= 0 ||
            (Engine->LastCompletedFenceId && (LONG)(Spare - Engine->LastCompletedFenceId) <= 0) ||
            (Barrier && (LONG)(Barrier - Spare) <= 0))
            return 0;
        LastMovable = Spare;
    }
    return Target;
}
