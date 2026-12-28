/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Workers: work items run one after the other for one client
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksp.h"

#define KSP_WORKER_TAG 'rWsK'

typedef struct _KSP_WORKER
{
    KSPIN_LOCK Lock;
    LIST_ENTRY Items;
    BOOLEAN Running;
    KEVENT Idle;
    WORK_QUEUE_TYPE QueueType;
    WORK_QUEUE_ITEM Runner;
    PWORK_QUEUE_ITEM CountedItem;
    volatile LONG Count;
} KSP_WORKER, *PKSP_WORKER;

static WORKER_THREAD_ROUTINE KspRunWorker;

static
PWORK_QUEUE_ITEM
KspNextWorkItem(
    _Inout_ PKSP_WORKER Worker)
{
    PWORK_QUEUE_ITEM Item = NULL;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Worker->Lock, &OldIrql);
    ASSERT(Worker->Running);
    if (IsListEmpty(&Worker->Items))
    {
        Worker->Running = FALSE;
        KeSetEvent(&Worker->Idle, IO_NO_INCREMENT, FALSE);
    }
    else
    {
        Item = CONTAINING_RECORD(RemoveHeadList(&Worker->Items), WORK_QUEUE_ITEM, List);
    }
    KeReleaseSpinLock(&Worker->Lock, OldIrql);

    return Item;
}

static
VOID
NTAPI
KspRunWorker(
    _In_ PVOID Parameter)
{
    PKSP_WORKER Worker = Parameter;
    PWORK_QUEUE_ITEM Item;

    ASSERT(Worker != NULL);
    while ((Item = KspNextWorkItem(Worker)) != NULL)
    {
        Item->WorkerRoutine(Item->Parameter);
        ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    }
}

static
NTSTATUS
KspCreateWorker(
    _In_ WORK_QUEUE_TYPE WorkQueueType,
    _In_opt_ PWORK_QUEUE_ITEM CountedItem,
    _Out_ PKSWORKER *Worker)
{
    PKSP_WORKER New;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    *Worker = NULL;

    if ((ULONG)WorkQueueType >= MaximumWorkQueue)
        return STATUS_INVALID_PARAMETER;

    New = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*New), KSP_WORKER_TAG);
    if (New == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    KeInitializeSpinLock(&New->Lock);
    InitializeListHead(&New->Items);
    New->Running = FALSE;
    KeInitializeEvent(&New->Idle, NotificationEvent, TRUE);
    New->QueueType = WorkQueueType;
    ExInitializeWorkItem(&New->Runner, KspRunWorker, New);
    New->CountedItem = CountedItem;
    New->Count = 0;

    *Worker = New;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsRegisterWorker(
    _In_ WORK_QUEUE_TYPE WorkQueueType,
    _Out_ PKSWORKER *Worker)
{
    return KspCreateWorker(WorkQueueType, NULL, Worker);
}

NTSTATUS
NTAPI
KsRegisterCountedWorker(
    _In_ WORK_QUEUE_TYPE WorkQueueType,
    _Inout_ PWORK_QUEUE_ITEM CountedWorkItem,
    _Out_ PKSWORKER *Worker)
{
    ASSERT(CountedWorkItem != NULL);
    return KspCreateWorker(WorkQueueType, CountedWorkItem, Worker);
}

VOID
NTAPI
KsUnregisterWorker(
    _Inout_ PKSWORKER Worker)
{
    PKSP_WORKER Old = Worker;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeWaitForSingleObject(&Old->Idle, Executive, KernelMode, FALSE, NULL);

    /* The runner signals the event with the lock held: it is done with the worker once the lock is free */
    KeAcquireSpinLock(&Old->Lock, &OldIrql);
    ASSERT(!Old->Running);
    ASSERT(IsListEmpty(&Old->Items));
    KeReleaseSpinLock(&Old->Lock, OldIrql);

    ExFreePoolWithTag(Old, KSP_WORKER_TAG);
}

NTSTATUS
NTAPI
KsQueueWorkItem(
    _Inout_ PKSWORKER Worker,
    _Inout_ PWORK_QUEUE_ITEM WorkItem)
{
    PKSP_WORKER Target = Worker;
    BOOLEAN Start;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(WorkItem->WorkerRoutine != NULL);

    KeAcquireSpinLock(&Target->Lock, &OldIrql);
    InsertTailList(&Target->Items, &WorkItem->List);
    Start = !Target->Running;
    if (Start)
    {
        Target->Running = TRUE;
        KeClearEvent(&Target->Idle);
    }
    KeReleaseSpinLock(&Target->Lock, OldIrql);

    if (Start)
        ExQueueWorkItem(&Target->Runner, Target->QueueType);
    return STATUS_SUCCESS;
}

ULONG
NTAPI
KsIncrementCountedWorker(
    _Inout_ PKSWORKER Worker)
{
    PKSP_WORKER Target = Worker;
    LONG Count;

    ASSERT(Target->CountedItem != NULL);
    Count = InterlockedIncrement(&Target->Count);
    ASSERT(Count > 0);
    if (Count == 1)
        KsQueueWorkItem(Worker, Target->CountedItem);
    return (ULONG)Count;
}

ULONG
NTAPI
KsDecrementCountedWorker(
    _Inout_ PKSWORKER Worker)
{
    PKSP_WORKER Target = Worker;
    LONG Count;

    ASSERT(Target->CountedItem != NULL);
    Count = InterlockedDecrement(&Target->Count);
    ASSERT(Count >= 0);
    return (ULONG)Count;
}
