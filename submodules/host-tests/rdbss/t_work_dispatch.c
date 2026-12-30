/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RDBSS queues non-paged work items and runs each spin-up request once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* The source casts to volatile long *, 64 bits wide here, for routines that take 32 bits */
#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rxce/rxce.c"
#include <hostrt.h>
#include <setjmp.h>

static PVOID Blocks[4];
static POOL_TYPE BlockPools[4];
static int Allocated;
static PLIST_ENTRY Queued;
static jmp_buf ThreadEnd;
static RX_WORK_QUEUE Queues[2];
static int Runs[2];

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    BlockPools[Allocated] = PoolType;
    return Blocks[Allocated++] = calloc(1, NumberOfBytes);
}

LONG NTAPI KeInsertQueue(PRKQUEUE Queue, PLIST_ENTRY Entry)
{
    Queued = Entry;
    return 0;
}

static POBJECT_TYPE ThreadType;
POBJECT_TYPE *PsThreadType = &ThreadType;

NTSTATUS NTAPI ObReferenceObjectByPointer(PVOID Object, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                          KPROCESSOR_MODE AccessMode)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PsTerminateSystemThread(NTSTATUS ExitStatus)
{
    longjmp(ThreadEnd, 1);
}

/* The dispatcher thread is told to end once it has looked at the list */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    RxDispatcher.State = RxDispatcherInactive;
    return STATUS_SUCCESS;
}

static VOID NTAPI Work(PVOID Context)
{
}

static VOID NTAPI SpinUp(PVOID Context)
{
    if (++Runs[(PRX_WORK_QUEUE)Context - Queues] > 3)
        longjmp(ThreadEnd, 2);
}

int main(void)
{
    static WORK_QUEUE_ITEM Requests[2];
    static RDBSS_DEVICE_OBJECT Device;
    PRX_WORK_QUEUE WorkQueue = &RxDispatcherWorkQueues.WorkQueue[CriticalWorkQueue];
    NTSTATUS Status;
    int Index, End;

    RxDispatcher.State = RxDispatcherActive;
    RxDispatcher.pWorkQueueDispatcher = &RxDispatcherWorkQueues;
    KeInitializeSpinLock(&WorkQueue->SpinLock);
    WorkQueue->State = RxWorkQueueActive;
    WorkQueue->NumberOfIdleWorkerThreads = 1;
    Status = RxDispatchToWorkerThread(&Device, CriticalWorkQueue, Work, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Allocated == 1 &&
                   Queued == &((PRX_WORK_DISPATCH_ITEM)Blocks[0])->WorkQueueItem.List, "the work was not queued: 0x%08X",
                   (unsigned)Status);
    HOST_CHECK_MSG(!(BlockPools[0] & PagedPool),
                   "the item queued under the spin lock of the work queue comes from pool type %d", BlockPools[0]);

    InitializeListHead(&RxDispatcher.SpinUpRequests);
    KeInitializeSpinLock(&RxDispatcher.SpinUpRequestsLock);
    KeInitializeEvent(&RxDispatcher.SpinUpRequestsEvent, NotificationEvent, TRUE);
    KeInitializeEvent(&RxDispatcher.SpinUpRequestsTearDownEvent, NotificationEvent, FALSE);
    for (Index = 0; Index < 2; Index++)
    {
        Queues[Index].WorkQueueItemForSpinUpWorkerThreadInUse = 1;
        Requests[Index].WorkerRoutine = SpinUp;
        Requests[Index].Parameter = &Queues[Index];
        InsertTailList(&RxDispatcher.SpinUpRequests, &Requests[Index].List);
    }
    End = setjmp(ThreadEnd);
    if (!End)
        RxSpinUpRequestsDispatcher(&RxDispatcher);
    HOST_CHECK_MSG(End == 1 && Runs[0] == 1, "the first spin-up request ran %d times", Runs[0]);
    HOST_CHECK_MSG(Runs[1] == 1 && IsListEmpty(&RxDispatcher.SpinUpRequests), "the second spin-up request ran %d times",
                   Runs[1]);
    HOST_CHECK_MSG(!Queues[0].WorkQueueItemForSpinUpWorkerThreadInUse && !Queues[1].WorkQueueItemForSpinUpWorkerThreadInUse,
                   "the spin-up items of the work queues were not given back exactly once");
    return HOST_CHECK_DONE();
}
