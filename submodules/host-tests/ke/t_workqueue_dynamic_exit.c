/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A dynamic executive worker that goes away gives back only its own count
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/ex/exworker.c"
#include <hostrt.h>

static WORK_QUEUE_ITEM Item;
static WORK_QUEUE_TYPE RunningQueue;
static ULONG Removals, Ran;

static VOID NTAPI Worker(PVOID Parameter)
{
    HOST_CHECK(Parameter == &Item);
    HOST_CHECK_MSG(Item.List.Flink == NULL, "the item was not handed back before its routine ran");
    Ran++;
}

KPRIORITY NTAPI KeSetBasePriorityThread(PKTHREAD Thread, KPRIORITY Increment)
{
    HOST_CHECK(Thread == KeGetCurrentThread());
    (void)Increment;
    return 0;
}

PLIST_ENTRY NTAPI KeRemoveQueue(PKQUEUE Queue, KPROCESSOR_MODE WaitMode, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Queue == &ExWorkerQueue[RunningQueue].WorkerQueue && WaitMode == KernelMode);
    HOST_CHECK_MSG(Timeout != NULL && Timeout->QuadPart == EXP_DEADLOCK_INTERVAL, "a dynamic worker waits without its timeout");
    return (Removals++ == 0) ? &Item.List : (PLIST_ENTRY)(ULONG_PTR)STATUS_TIMEOUT;
}

LONG NTAPI KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    (void)Increment; (void)Wait;
    HOST_CHECK_MSG(FALSE, "an event %p was set for a queue that needs no thread", (PVOID)Event);
    return 0;
}

static VOID RunDynamicWorker(WORK_QUEUE_TYPE QueueType, BOOLEAN OnDemand)
{
    PEXP_WORKER_THREAD_CONTEXT Context = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Context), EXP_WORKER_TAG);

    Context->QueueType = QueueType;
    Context->Dynamic = TRUE;
    Context->OnDemand = OnDemand;
    ExpWorkerStarting[QueueType] = 1;
    Removals = 0;
    RunningQueue = QueueType;
    Item.List.Flink = &Item.List;
    Item.WorkerRoutine = Worker;
    Item.Parameter = &Item;
    ExWorkerQueue[QueueType].DynamicThreadCount = 1;
    ExpWorkerThreadEntryPoint(Context);
    HOST_CHECK_MSG(ExWorkerQueue[QueueType].DynamicThreadCount == 0, "queue %d kept %d dynamic threads", QueueType, (int)ExWorkerQueue[QueueType].DynamicThreadCount);
    HOST_CHECK_MSG(ExpWorkerStarting[QueueType] == (OnDemand ? 0 : 1), "queue %d starting count %d", QueueType, (int)ExpWorkerStarting[QueueType]);
    HOST_CHECK(IsListEmpty(&ExpWorkerListHead));
}

int main(void)
{
    InitializeListHead(&ExpWorkerListHead);
    RunDynamicWorker(CriticalWorkQueue, FALSE);
    RunDynamicWorker(DelayedWorkQueue, FALSE);
    RunDynamicWorker(CriticalWorkQueue, TRUE);
    RunDynamicWorker(DelayedWorkQueue, TRUE);
    HOST_CHECK(Ran == 4);
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%u allocations, %u frees", HostPoolAllocations, HostPoolFrees);
    HOST_CHECK(ExpAdditionalCriticalWorkerThreads == 0);
    HOST_CHECK(ExpAdditionalDelayedWorkerThreads == 0);
    HOST_CHECK(ExWorkerQueue[CriticalWorkQueue].WorkItemsProcessed == 2 && ExWorkerQueue[DelayedWorkQueue].WorkItemsProcessed == 2);
    return HOST_CHECK_DONE();
}
