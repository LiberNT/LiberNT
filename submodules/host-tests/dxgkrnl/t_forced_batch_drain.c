/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A destroy batch the stop path is forcing gets no worker of its own
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/vidmm.c"
#include "drivers/directx/dxgkrnl/vidmm_worker_drain_core.c"
#include <hostrt.h>

static DXGKRNL_ADAPTER Adapter;
static PDXGKVMM_DESTROY_BATCH Drained;
static PDXGKVMM_DESTROY_BATCH Forced;
static PWORK_QUEUE_ITEM Queued[4];
static ULONG QueuedCount;
static BOOLEAN ParkedWorker;

BOOLEAN DxgkAcquireKmdCall(PDXGKRNL_ADAPTER CallAdapter)
{
    HOST_CHECK(CallAdapter == &Adapter);
    return TRUE;
}

VOID DxgkReleaseKmdCall(PDXGKRNL_ADAPTER CallAdapter)
{
    HOST_CHECK(CallAdapter == &Adapter);
}

/* The batch being forced starts its worker: the adapter resumes and the other batch drains on another thread */
LONG NTAPI KeResetEvent(PRKEVENT Event)
{
    LONG Previous = Event->Header.SignalState;

    Event->Header.SignalState = 0;
    if (Forced != NULL && Event == &Forced->WorkerIdleEvent)
    {
        Forced = NULL;
        InterlockedExchange(&Adapter.VidMmDestroyQueuesBlocked, 0);
        DxgkpVidMmNotifyDestroyBatchAllocationDrained(Drained);
    }
    return Previous;
}

VOID NTAPI ExQueueWorkItem(PWORK_QUEUE_ITEM WorkItem, WORK_QUEUE_TYPE QueueType)
{
    PDXGKVMM_DESTROY_BATCH Batch = WorkItem->Parameter;

    (void)QueueType;
    if (InterlockedCompareExchange(&Batch->Listed, 0, 0) == 0 && !IsListEmpty(&Batch->QuarantineEntry))
        ParkedWorker = TRUE;
    HOST_CHECK(QueuedCount < ARRAYSIZE(Queued));
    if (QueuedCount < ARRAYSIZE(Queued))
        Queued[QueuedCount++] = WorkItem;
}

static PDXGKVMM_DESTROY_BATCH NewQuarantinedBatch(LONG PendingAllocations)
{
    PDXGKVMM_DESTROY_BATCH Batch = DxgkpVidMmAllocateDestroyBatch(&Adapter, 0);

    HOST_CHECK(Batch != NULL);
    Batch->DestroyCommitted = 1;
    Batch->PendingAllocationCount = PendingAllocations;
    DxgkpVidMmRegisterDestroyBatch(Batch);
    DxgkpVidMmFreeDestroyBatch(Batch);
    InterlockedExchange(&Batch->Quarantined, 1);
    return Batch;
}

int main(void)
{
    ULONG Allocations;
    ULONG Index;

    DxgkpVidMmEnsureGlobalsInitialized();
    Allocations = HostPoolAllocations - HostPoolFrees;
    InterlockedExchange(&Adapter.VidMmDestroyQueuesBlocked, 1);

    Drained = NewQuarantinedBatch(1);
    Forced = NewQuarantinedBatch(0);

    HOST_CHECK(DxgkpVidMmForceQuarantinedDestroyBatches(&Adapter) != 0);
    HOST_CHECK_MSG(Forced == NULL, "the ready batch was not destroyed");
    HOST_CHECK_MSG(!ParkedWorker, "a worker was queued for a batch still on the list of the batches being forced");

    for (Index = 0; !ParkedWorker && Index < QueuedCount; ++Index)
        Queued[Index]->WorkerRoutine(Queued[Index]->Parameter);
    HOST_CHECK_MSG(IsListEmpty(&DxgkVidMmDestroyBatchListHead), "a destroy batch was left on the list");
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Allocations, "%lu pool blocks were left", (unsigned long)(HostPoolAllocations - HostPoolFrees - Allocations));
    HOST_CHECK(Adapter.VidMmDestroyWorkerCount == 0);
    return HOST_CHECK_DONE();
}
