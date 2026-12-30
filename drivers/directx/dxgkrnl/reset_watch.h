/*
 * PROJECT:     LiberNT graphics kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read a scheduler engine's timeout interval under the provider lock
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "../dxgmms2/scheduler_core.h"

static __inline BOOLEAN
VidSchpReadWatch(PDXGKRNL_ADAPTER Adapter, ULONG Node, DXGMMS2_SCHED_WATCH *Watch)
{
    PDXGMMS2_SCHEDULER_INTERFACE_V1 Sched = &Adapter->Mms2SchedulerInterface;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (!ReadAcquire(&Adapter->Mms2SchedulerValid) || !Sched->QueryEngineStatus)
        return FALSE;
    RtlZeroMemory(Watch, sizeof(*Watch));
    Watch->Status.Size = sizeof(*Watch);
    Watch->Status.Version = DXGMMS2_SCHEDULER_VERSION_1;
    return NT_SUCCESS(Sched->QueryEngineStatus(Sched->SchedulerHandle, Node, &Watch->Status)) && Watch->Available;
}

static __inline BOOLEAN
VidSchpWatchExpired(PDXGKRNL_ADAPTER Adapter, ULONG Node, ULONG Fence)
{
    DXGMMS2_SCHED_WATCH Watch;
    ULONGLONG Now;

    if (!VidSchpReadWatch(Adapter, Node, &Watch))
        return TRUE;
    Now = KeQueryInterruptTime();
    return Watch.Fence == Fence && Now >= Watch.Start &&
           Now - Watch.Start >= (ULONGLONG)Adapter->TdrConfig.TdrDelay * 10000000ULL;
}

static __inline BOOLEAN
VidSchpReadEngineWatches(PDXGKRNL_ADAPTER Adapter, PULONG Fence, PULONG Node, PULONGLONG Start, PBOOLEAN Active)
{
    BOOLEAN Available = FALSE;
    ULONG Index;

    *Fence = 0;
    for (Index = 0; Index < Adapter->NodeCount && Index < DXGK_MAX_TRACKED_NODES; ++Index)
    {
        DXGMMS2_SCHED_WATCH Watch;

        if (!VidSchpReadWatch(Adapter, Index, &Watch))
            continue;
        if (Watch.Status.PendingPacketCount)
            Available = TRUE;
        if (Watch.Status.OldestKickedFenceId)
            *Active = TRUE;
        if (!Watch.Fence || Watch.Status.State == Dxgmms2EnginePreempting)
            continue;
        ASSERT(Watch.Fence == Watch.Status.OldestKickedFenceId);
        if (!*Fence || Watch.Start < *Start)
        {
            *Node = Index;
            *Fence = Watch.Fence;
            *Start = Watch.Start;
        }
    }
    return Available;
}
