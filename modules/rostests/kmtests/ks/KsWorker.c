/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Contract of the workers of ks.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ks.h>

typedef struct _WORKER_STATE
{
    PKSWORKER Worker;
    KEVENT Started;
    KEVENT Gate;
    volatile LONG Order;
    LONG FirstEnd;
    LONG SecondStart;
    KIRQL Irql;
    LONG Runs;
    ULONG Tasks;
    ULONG LastCount;
} WORKER_STATE, *PWORKER_STATE;

static
BOOLEAN
WorkerWait(
    _In_ PKEVENT Event)
{
    LARGE_INTEGER Timeout;

    Timeout.QuadPart = -10LL * 10 * 1000 * 1000;
    return KeWaitForSingleObject(Event, Executive, KernelMode, FALSE, &Timeout) == STATUS_SUCCESS;
}

static
VOID
NTAPI
WorkerFirst(
    _In_ PVOID Parameter)
{
    PWORKER_STATE State = Parameter;

    State->Irql = KeGetCurrentIrql();
    KeSetEvent(&State->Started, IO_NO_INCREMENT, FALSE);
    WorkerWait(&State->Gate);
    State->FirstEnd = InterlockedIncrement(&State->Order);
}

static
VOID
NTAPI
WorkerSecond(
    _In_ PVOID Parameter)
{
    PWORKER_STATE State = Parameter;

    State->SecondStart = InterlockedIncrement(&State->Order);
}

static
VOID
NTAPI
WorkerCounted(
    _In_ PVOID Parameter)
{
    PWORKER_STATE State = Parameter;

    State->Runs++;
    KeSetEvent(&State->Started, IO_NO_INCREMENT, FALSE);
    WorkerWait(&State->Gate);
    do
    {
        State->Tasks++;
        State->LastCount = KsDecrementCountedWorker(State->Worker);
    } while (State->LastCount != 0 && State->Tasks < 8);
}

static
VOID
TestItems(VOID)
{
    WORK_QUEUE_ITEM First, Second;
    WORKER_STATE State;
    NTSTATUS Status;
    KIRQL OldIrql;

    RtlZeroMemory(&State, sizeof(State));
    KeInitializeEvent(&State.Started, SynchronizationEvent, FALSE);
    KeInitializeEvent(&State.Gate, SynchronizationEvent, FALSE);
    ExInitializeWorkItem(&First, WorkerFirst, &State);
    ExInitializeWorkItem(&Second, WorkerSecond, &State);

    Status = KsRegisterWorker(DelayedWorkQueue, &State.Worker);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (skip(NT_SUCCESS(Status), "No worker\n"))
        return;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    Status = KsQueueWorkItem(State.Worker, &First);
    KeLowerIrql(OldIrql);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_bool_true(WorkerWait(&State.Started), "First item started");
    ok_eq_uint(State.Irql, PASSIVE_LEVEL);

    ok_eq_hex(KsQueueWorkItem(State.Worker, &Second), STATUS_SUCCESS);
    KeSetEvent(&State.Gate, IO_NO_INCREMENT, FALSE);

    /* Unregistering waits for both, and the second waited for the first */
    KsUnregisterWorker(State.Worker);
    ok_eq_long(State.FirstEnd, 1L);
    ok_eq_long(State.SecondStart, 2L);
}

static
VOID
TestCounted(VOID)
{
    WORK_QUEUE_ITEM Item;
    WORKER_STATE State;
    NTSTATUS Status;

    RtlZeroMemory(&State, sizeof(State));
    KeInitializeEvent(&State.Started, SynchronizationEvent, FALSE);
    KeInitializeEvent(&State.Gate, SynchronizationEvent, FALSE);
    ExInitializeWorkItem(&Item, WorkerCounted, &State);

    Status = KsRegisterCountedWorker(DelayedWorkQueue, &Item, &State.Worker);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (skip(NT_SUCCESS(Status), "No worker\n"))
        return;

    /* Only the step from zero to one queues the item */
    ok_eq_ulong(KsIncrementCountedWorker(State.Worker), 1UL);
    ok_bool_true(WorkerWait(&State.Started), "Counted item started");
    ok_eq_ulong(KsIncrementCountedWorker(State.Worker), 2UL);
    ok_eq_ulong(KsIncrementCountedWorker(State.Worker), 3UL);
    KeSetEvent(&State.Gate, IO_NO_INCREMENT, FALSE);
    KsUnregisterWorker(State.Worker);
    ok_eq_long(State.Runs, 1L);
    ok_eq_ulong(State.Tasks, 3UL);
    ok_eq_ulong(State.LastCount, 0UL);
}

START_TEST(KsWorker)
{
    PKSWORKER Worker;
    NTSTATUS Status;

    Status = KsRegisterWorker(CriticalWorkQueue, &Worker);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        KsUnregisterWorker(Worker);

    TestItems();
    TestCounted();
}
