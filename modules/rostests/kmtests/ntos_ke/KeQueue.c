/*
 * PROJECT:         LiberNT kernel-mode tests
 * LICENSE:         GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:         Kernel-Mode Test Suite KQUEUE API
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#ifdef _M_ARM64
typedef ULONG (NTAPI *PKMT_KE_REMOVE_QUEUE_EX)(PKQUEUE, KPROCESSOR_MODE, BOOLEAN, PLARGE_INTEGER, PLIST_ENTRY *, ULONG);

typedef struct _QUEUE_EX_WAIT_CONTEXT
{
    PKMT_KE_REMOVE_QUEUE_EX RemoveQueueEx;
    KQUEUE Queue;
    LIST_ENTRY Entries[3];
    PLIST_ENTRY Output[3];
    KEVENT Completed;
    ULONG Removed;
    ULONG CurrentCount;
} QUEUE_EX_WAIT_CONTEXT, *PQUEUE_EX_WAIT_CONTEXT;
#endif

typedef struct _QUEUE_DIRECT_HANDOFF_CONTEXT
{
    KQUEUE Queue;
    LIST_ENTRY Entries[2];
    KEVENT Completed[2];
    PLIST_ENTRY Results[2];
    ULONG ActiveCounts[2];
} QUEUE_DIRECT_HANDOFF_CONTEXT, *PQUEUE_DIRECT_HANDOFF_CONTEXT;

typedef struct _QUEUE_RUNDOWN_WAIT_CONTEXT
{
    KQUEUE Queue;
    KEVENT Completed;
    PLIST_ENTRY Result;
    ULONG CurrentCount;
} QUEUE_RUNDOWN_WAIT_CONTEXT, *PQUEUE_RUNDOWN_WAIT_CONTEXT;

typedef struct _QUEUE_RUNDOWN_OBJECT_WAIT_CONTEXT
{
    KQUEUE Queue;
    KEVENT Gate;
    KEVENT Completed;
    WAIT_TYPE WaitType;
    BOOLEAN Multiple;
    NTSTATUS Status;
} QUEUE_RUNDOWN_OBJECT_WAIT_CONTEXT, *PQUEUE_RUNDOWN_OBJECT_WAIT_CONTEXT;

#define QUEUE_TIMER_REUSE_ITERATIONS 32
#define QUEUE_TIMER_REUSE_WAITING 1
#define QUEUE_TIMER_REUSE_UNTIMED 2
#define QUEUE_TIMER_REUSE_DONE 3

typedef struct _QUEUE_TIMER_REUSE_CONTEXT
{
    KQUEUE Queue;
    LIST_ENTRY TimedEntry;
    LIST_ENTRY ReleaseEntry;
    KEVENT BeginIteration;
    KEVENT TimedEntryReturned;
    KEVENT IterationCompleted;
    volatile LONG Phase;
    volatile LONG Stop;
    ULONG TimedHandoffs;
    ULONG TimedTimeouts;
    ULONG StaleTimeouts;
    ULONG WrongResults;
} QUEUE_TIMER_REUSE_CONTEXT, *PQUEUE_TIMER_REUSE_CONTEXT;

static
BOOLEAN
WaitForQueueWaiter(
    _In_ PKQUEUE Queue)
{
    LARGE_INTEGER Delay;
    ULONG Attempt;

    Delay.QuadPart = -10 * 1000;
    for (Attempt = 0; Attempt < 5000; Attempt++)
    {
        KeMemoryBarrier();
        if (Queue->Header.WaitListHead.Flink != &Queue->Header.WaitListHead)
            return TRUE;

        KeDelayExecutionThread(KernelMode, FALSE, &Delay);
    }

    return FALSE;
}

static
BOOLEAN
SpinForQueueWaiter(
    _In_ PKQUEUE Queue,
    _In_ ULONG TimeoutMicroseconds)
{
    ULONG Attempt;

    for (Attempt = 0; Attempt < TimeoutMicroseconds / 50; Attempt++)
    {
        KeMemoryBarrier();
        if (Queue->Header.WaitListHead.Flink != &Queue->Header.WaitListHead)
            return TRUE;

        KeStallExecutionProcessor(50);
    }

    return FALSE;
}

static
NTSTATUS
SpinForTimerReuseTransition(
    _In_ PQUEUE_TIMER_REUSE_CONTEXT Context,
    _In_ ULONG TimeoutMicroseconds)
{
    ULONG Attempt;

    for (Attempt = 0; Attempt < TimeoutMicroseconds / 50; Attempt++)
    {
        KeMemoryBarrier();
        if (KeReadStateEvent(&Context->IterationCompleted))
            return STATUS_WAIT_0 + 1;
        if (KeReadStateEvent(&Context->TimedEntryReturned))
            return STATUS_WAIT_0;

        KeStallExecutionProcessor(50);
    }

    return STATUS_TIMEOUT;
}

#ifdef _M_ARM64

static VOID NTAPI QueueExWaitThread(_In_ PVOID Parameter)
{
    PQUEUE_EX_WAIT_CONTEXT Context = Parameter;

    KeSetSystemAffinityThread((KAFFINITY)1 << 1);
    Context->Removed = Context->RemoveQueueEx(&Context->Queue, KernelMode, FALSE, NULL, Context->Output, RTL_NUMBER_OF(Context->Output));
    Context->CurrentCount = Context->Queue.CurrentCount;
    KeSetEvent(&Context->Completed, IO_NO_INCREMENT, FALSE);
    KeRevertToUserAffinityThread();
}

#endif

static
VOID
NTAPI
QueueRundownWaitThread(
    _In_ PVOID Parameter)
{
    PQUEUE_RUNDOWN_WAIT_CONTEXT Context = Parameter;
    LARGE_INTEGER Timeout;

    Timeout.QuadPart = -5LL * 10 * 1000 * 1000;
    Context->Result = KeRemoveQueue(&Context->Queue, KernelMode, &Timeout);
    Context->CurrentCount = Context->Queue.CurrentCount;
    KeSetEvent(&Context->Completed, IO_NO_INCREMENT, FALSE);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
VOID
NTAPI
QueueRundownObjectWaitThread(
    _In_ PVOID Parameter)
{
    PQUEUE_RUNDOWN_OBJECT_WAIT_CONTEXT Context = Parameter;
    LARGE_INTEGER Timeout;
    PVOID Objects[2];

    Timeout.QuadPart = -500LL * 10 * 1000;
    Objects[0] = &Context->Queue;
    Objects[1] = &Context->Gate;
    if (Context->Multiple)
        Context->Status = KeWaitForMultipleObjects(RTL_NUMBER_OF(Objects), Objects, Context->WaitType, Executive, KernelMode, FALSE, &Timeout, NULL);
    else
        Context->Status = KeWaitForSingleObject(&Context->Queue, Executive, KernelMode, FALSE, &Timeout);
    KeSetEvent(&Context->Completed, IO_NO_INCREMENT, FALSE);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
VOID
NTAPI
QueueDirectHandoffThread(
    _In_ PVOID Parameter)
{
    PQUEUE_DIRECT_HANDOFF_CONTEXT Context = Parameter;
    LARGE_INTEGER Timeout;
    ULONG Index;

    Timeout.QuadPart = -5LL * 10 * 1000 * 1000;
    for (Index = 0; Index < RTL_NUMBER_OF(Context->Entries); Index++)
    {
        Context->Results[Index] = KeRemoveQueue(&Context->Queue, KernelMode, &Timeout);
        Context->ActiveCounts[Index] = Context->Queue.CurrentCount;
        KeSetEvent(&Context->Completed[Index], IO_NO_INCREMENT, FALSE);
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
VOID
NTAPI
QueueTimerReuseThread(
    _In_ PVOID Parameter)
{
    PQUEUE_TIMER_REUSE_CONTEXT Context = Parameter;
    LARGE_INTEGER Timeout;
    PLIST_ENTRY FirstResult;
    PLIST_ENTRY SecondResult;
    PLIST_ENTRY ExpectedResult;
    ULONG Index;

    KeSetSystemAffinityThread((KAFFINITY)1);
    for (Index = 0; Index < QUEUE_TIMER_REUSE_ITERATIONS; Index++)
    {
        KeWaitForSingleObject(&Context->BeginIteration, Executive, KernelMode, FALSE, NULL);
        KeMemoryBarrier();
        if (Context->Stop)
            break;

        Timeout.QuadPart = -20LL * 10 * 1000;
        InterlockedExchange(&Context->Phase, QUEUE_TIMER_REUSE_WAITING);
        FirstResult = KeRemoveQueue(&Context->Queue, KernelMode, &Timeout);
        if (FirstResult == &Context->TimedEntry)
        {
            Context->TimedHandoffs++;
            ExpectedResult = &Context->ReleaseEntry;
            InterlockedExchange(&Context->Phase, QUEUE_TIMER_REUSE_UNTIMED);
            KeSetEvent(&Context->TimedEntryReturned, IO_NO_INCREMENT, FALSE);
        }
        else if (FirstResult == (PLIST_ENTRY)(ULONG_PTR)STATUS_TIMEOUT)
        {
            Context->TimedTimeouts++;
            ExpectedResult = &Context->TimedEntry;
            InterlockedExchange(&Context->Phase, QUEUE_TIMER_REUSE_UNTIMED);
        }
        else
        {
            Context->WrongResults++;
            InterlockedExchange(&Context->Phase, QUEUE_TIMER_REUSE_DONE);
            KeSetEvent(&Context->IterationCompleted, IO_NO_INCREMENT, FALSE);
            continue;
        }

        SecondResult = KeRemoveQueue(&Context->Queue, KernelMode, NULL);
        if (SecondResult == (PLIST_ENTRY)(ULONG_PTR)STATUS_TIMEOUT)
            Context->StaleTimeouts++;
        else if (SecondResult != ExpectedResult)
            Context->WrongResults++;

        InterlockedExchange(&Context->Phase, QUEUE_TIMER_REUSE_DONE);
        KeSetEvent(&Context->IterationCompleted, IO_NO_INCREMENT, FALSE);
    }

    KeRevertToUserAffinityThread();
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
VOID
TestQueueOrder(VOID)
{
    KQUEUE Queue;
    LIST_ENTRY Entries[4];
    PLIST_ENTRY Entry;
    LARGE_INTEGER Timeout;
    LONG State;
    ULONG i;

    KeInitializeQueue(&Queue, 0);
    ok_eq_long(KeReadStateQueue(&Queue), 0L);

    for (i = 0; i < 4; i++)
    {
        State = KeInsertQueue(&Queue, &Entries[i]);
        ok_eq_long(State, (LONG)i);
    }
    ok_eq_long(KeReadStateQueue(&Queue), 4L);

    for (i = 0; i < 4; i++)
    {
        Entry = KeRemoveQueue(&Queue, KernelMode, NULL);
        ok_eq_pointer(Entry, &Entries[i]);
    }
    ok_eq_long(KeReadStateQueue(&Queue), 0L);

    Timeout.QuadPart = 0;
    Entry = KeRemoveQueue(&Queue, KernelMode, &Timeout);
    ok_eq_pointer(Entry, (PLIST_ENTRY)(ULONG_PTR)STATUS_TIMEOUT);

    KeRundownQueue(&Queue);
}

static
VOID
TestQueueHeadInsert(VOID)
{
    KQUEUE Queue;
    LIST_ENTRY Entries[3];
    PLIST_ENTRY Entry;
    LONG State;

    KeInitializeQueue(&Queue, 0);
    State = KeInsertQueue(&Queue, &Entries[0]);
    ok_eq_long(State, 0L);
    State = KeInsertHeadQueue(&Queue, &Entries[1]);
    ok_eq_long(State, 1L);
    State = KeInsertQueue(&Queue, &Entries[2]);
    ok_eq_long(State, 2L);

    Entry = KeRemoveQueue(&Queue, KernelMode, NULL);
    ok_eq_pointer(Entry, &Entries[1]);
    Entry = KeRemoveQueue(&Queue, KernelMode, NULL);
    ok_eq_pointer(Entry, &Entries[0]);
    Entry = KeRemoveQueue(&Queue, KernelMode, NULL);
    ok_eq_pointer(Entry, &Entries[2]);

    KeRundownQueue(&Queue);
}

static
VOID
TestQueueRundown(VOID)
{
    KQUEUE Queue;
    LIST_ENTRY Entries[2];
    PLIST_ENTRY First;

    KeInitializeQueue(&Queue, 0);
    KeInsertQueue(&Queue, &Entries[0]);
    KeInsertQueue(&Queue, &Entries[1]);

    First = KeRundownQueue(&Queue);
    ok(First != NULL, "KeRundownQueue returned NULL for non-empty queue\n");
    if (First != NULL)
    {
        ok_eq_pointer(First, &Entries[0]);
        ok_eq_pointer(First->Flink, &Entries[1]);
        ok_eq_pointer(Entries[1].Flink, First);
    }
    ok_bool_true(Queue.Header.Abandoned, "Rundown queue should be abandoned");
    ok_eq_long(KeReadStateQueue(&Queue), 0L);
    ok_bool_true(IsListEmpty(&Queue.EntryListHead), "Rundown queue head should be empty");

    KeInitializeQueue(&Queue, 0);
    First = KeRundownQueue(&Queue);
    ok_eq_pointer(First, NULL);
    {
        LARGE_INTEGER Poll;
        Poll.QuadPart = 0;
        First = KeRemoveQueue(&Queue, KernelMode, &Poll);
        ok_eq_pointer(First, (PLIST_ENTRY)(ULONG_PTR)STATUS_ABANDONED);
        ok_eq_ulong(Queue.CurrentCount, 1UL);
        ok_bool_true(IsListEmpty(&Queue.ThreadListHead), "Abandoned queue has a new worker");
    }

    KeInitializeQueue(&Queue, 1);
    KeInsertQueue(&Queue, &Entries[0]);
    First = KeRemoveQueue(&Queue, KernelMode, NULL);
    ok_eq_pointer(First, &Entries[0]);
    ok_eq_ulong(Queue.CurrentCount, 1UL);
    ok_bool_false(IsListEmpty(&Queue.ThreadListHead), "Active queue thread should be linked");
    First = KeRundownQueue(&Queue);
    ok_eq_pointer(First, NULL);
    trace("[KeQueue][RundownActive] current=%lu thread-empty=%u thread-queue=%p\n", Queue.CurrentCount, IsListEmpty(&Queue.ThreadListHead), KeGetCurrentThread()->Queue);
    ok_eq_ulong(Queue.CurrentCount, 0UL);
    ok_bool_true(IsListEmpty(&Queue.ThreadListHead), "Rundown thread list should be empty");
    ok_eq_pointer(KeGetCurrentThread()->Queue, NULL);
}

static
VOID
TestQueueAbandonedCount(VOID)
{
    KQUEUE Queue;
    KQUEUE Other;
    LIST_ENTRY Entry;
    LARGE_INTEGER Poll;
    PLIST_ENTRY Result;

    Poll.QuadPart = 0;

    KeInitializeQueue(&Queue, 0);
    KeRundownQueue(&Queue);
    Result = KeRemoveQueue(&Queue, KernelMode, &Poll);
    ok_eq_pointer(Result, (PLIST_ENTRY)(ULONG_PTR)STATUS_ABANDONED);
    ok_eq_ulong(Queue.CurrentCount, 1UL);
    Result = KeRemoveQueue(&Queue, KernelMode, &Poll);
    ok_eq_pointer(Result, (PLIST_ENTRY)(ULONG_PTR)STATUS_ABANDONED);
    ok_eq_ulong(Queue.CurrentCount, 2UL);
    ok_bool_true(IsListEmpty(&Queue.ThreadListHead), "An abandoned dequeue should not join the queue");
    ok_eq_pointer(KeGetCurrentThread()->Queue, NULL);
    ok_eq_pointer(KeRundownQueue(&Queue), NULL);
    ok_eq_ulong(Queue.CurrentCount, 0UL);

    KeInitializeQueue(&Queue, 1);
    KeInsertQueue(&Queue, &Entry);
    ok_eq_pointer(KeRemoveQueue(&Queue, KernelMode, NULL), &Entry);
    ok_eq_ulong(Queue.CurrentCount, 1UL);
    ok_eq_pointer(KeRundownQueue(&Queue), NULL);
    ok_eq_ulong(Queue.CurrentCount, 0UL);
    ok_eq_pointer(KeGetCurrentThread()->Queue, NULL);
    Result = KeRemoveQueue(&Queue, KernelMode, &Poll);
    ok_eq_pointer(Result, (PLIST_ENTRY)(ULONG_PTR)STATUS_ABANDONED);
    ok_eq_ulong(Queue.CurrentCount, 1UL);
    ok_bool_true(IsListEmpty(&Queue.ThreadListHead), "An abandoned dequeue should not join the queue");
    KeRundownQueue(&Queue);

    KeInitializeQueue(&Queue, 1);
    KeInsertQueue(&Queue, &Entry);
    ok_eq_pointer(KeRemoveQueue(&Queue, KernelMode, NULL), &Entry);
    KeInitializeQueue(&Other, 0);
    KeRundownQueue(&Other);
    Result = KeRemoveQueue(&Other, KernelMode, &Poll);
    trace("[KeQueue][AbandonedCount] leave current=%lu other=%lu thread-queue=%p\n", Queue.CurrentCount, Other.CurrentCount, KeGetCurrentThread()->Queue);
    ok_eq_pointer(Result, (PLIST_ENTRY)(ULONG_PTR)STATUS_ABANDONED);
    ok_eq_ulong(Queue.CurrentCount, 0UL);
    ok_bool_true(IsListEmpty(&Queue.ThreadListHead), "The queue left behind should drop the thread");
    ok_eq_ulong(Other.CurrentCount, 1UL);
    ok_bool_true(IsListEmpty(&Other.ThreadListHead), "An abandoned dequeue should not join the queue");
    ok_eq_pointer(KeGetCurrentThread()->Queue, NULL);
    KeRundownQueue(&Queue);
    KeRundownQueue(&Other);
}

static
VOID
TestQueueDirectHandoffAccounting(VOID)
{
    QUEUE_DIRECT_HANDOFF_CONTEXT Context;
    LARGE_INTEGER Timeout;
    HANDLE ThreadHandle;
    PVOID ThreadObject = NULL;
    NTSTATUS Status;
    BOOLEAN WaiterVisible;
    ULONG Index;

    RtlZeroMemory(&Context, sizeof(Context));
    KeInitializeQueue(&Context.Queue, 1);
    for (Index = 0; Index < RTL_NUMBER_OF(Context.Completed); Index++)
        KeInitializeEvent(&Context.Completed[Index], NotificationEvent, FALSE);

    Status = PsCreateSystemThread(&ThreadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, QueueDirectHandoffThread, &Context);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Status = ObReferenceObjectByHandle(ThreadHandle, SYNCHRONIZE, *PsThreadType, KernelMode, &ThreadObject, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ObCloseHandle(ThreadHandle, KernelMode);

    Timeout.QuadPart = -10LL * 10 * 1000 * 1000;
    for (Index = 0; Index < RTL_NUMBER_OF(Context.Entries); Index++)
    {
        WaiterVisible = WaitForQueueWaiter(&Context.Queue);
        ok(WaiterVisible, "Queue waiter %lu was not published\n", Index);

        KeInsertQueue(&Context.Queue, &Context.Entries[Index]);
        Status = KeWaitForSingleObject(&Context.Completed[Index], Executive, KernelMode, FALSE, &Timeout);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (Status != STATUS_SUCCESS)
            break;

        ok_eq_pointer(Context.Results[Index], &Context.Entries[Index]);
        ok_eq_ulong(Context.ActiveCounts[Index], 1UL);
    }

    if (ThreadObject != NULL)
    {
        Status = KeWaitForSingleObject(ThreadObject, Executive, KernelMode, FALSE, &Timeout);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ObDereferenceObject(ThreadObject);
    }

    KeRundownQueue(&Context.Queue);
}

static
VOID
TestQueueTimerReuseSmp(VOID)
{
    QUEUE_TIMER_REUSE_CONTEXT Context;
    HANDLE ThreadHandle;
    PVOID ThreadObject = NULL;
    NTSTATUS Status;
    BOOLEAN WaiterVisible;
    BOOLEAN Abort = FALSE;
    ULONG Index;

    if (KeNumberProcessors < 2)
    {
        skip(FALSE, "Single CPU -- skipping timed queue reuse race\n");
        return;
    }

    RtlZeroMemory(&Context, sizeof(Context));
    KeInitializeQueue(&Context.Queue, 1);
    KeInitializeEvent(&Context.BeginIteration, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Context.TimedEntryReturned, NotificationEvent, FALSE);
    KeInitializeEvent(&Context.IterationCompleted, NotificationEvent, FALSE);

    Status = PsCreateSystemThread(&ThreadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, QueueTimerReuseThread, &Context);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Status = ObReferenceObjectByHandle(ThreadHandle, SYNCHRONIZE, *PsThreadType, KernelMode, &ThreadObject, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        InterlockedExchange(&Context.Stop, TRUE);
        KeSetEvent(&Context.BeginIteration, IO_NO_INCREMENT, FALSE);
        ZwWaitForSingleObject(ThreadHandle, FALSE, NULL);
        ObCloseHandle(ThreadHandle, KernelMode);
        return;
    }
    ObCloseHandle(ThreadHandle, KernelMode);

    KeSetSystemAffinityThread((KAFFINITY)1 << 1);

    for (Index = 0; Index < QUEUE_TIMER_REUSE_ITERATIONS; Index++)
    {
        KeClearEvent(&Context.TimedEntryReturned);
        KeClearEvent(&Context.IterationCompleted);
        InterlockedExchange(&Context.Phase, 0);
        KeSetEvent(&Context.BeginIteration, IO_NO_INCREMENT, FALSE);

        WaiterVisible = SpinForQueueWaiter(&Context.Queue, 2 * 1000 * 1000);
        ok(WaiterVisible, "Timed queue waiter %lu was not published\n", Index);
        if (!WaiterVisible)
        {
            Abort = TRUE;
            break;
        }

        KeStallExecutionProcessor(15000 + (Index & 31) * 200);
        KeInsertQueue(&Context.Queue, &Context.TimedEntry);

        Status = SpinForTimerReuseTransition(&Context, 2 * 1000 * 1000);
        if (Status == STATUS_WAIT_0)
        {
            KeClearEvent(&Context.TimedEntryReturned);
            WaiterVisible = SpinForQueueWaiter(&Context.Queue, 2 * 1000 * 1000);
            ok(WaiterVisible, "Untimed queue waiter %lu was not published\n", Index);
            if (!WaiterVisible)
            {
                Abort = TRUE;
                break;
            }

            KeStallExecutionProcessor(20 * 1000);
            KeMemoryBarrier();
            if (Context.Phase == QUEUE_TIMER_REUSE_UNTIMED)
                KeInsertQueue(&Context.Queue, &Context.ReleaseEntry);
        }
        else if (Status != STATUS_WAIT_0 + 1)
        {
            ok(Status == STATUS_WAIT_0 || Status == STATUS_WAIT_0 + 1, "Unexpected iteration wait status 0x%08lx\n", Status);
            Abort = TRUE;
            break;
        }

        if (!KeReadStateEvent(&Context.IterationCompleted))
        {
            Status = SpinForTimerReuseTransition(&Context, 2 * 1000 * 1000);
            ok_eq_hex(Status, STATUS_WAIT_0 + 1);
            if (Status != STATUS_WAIT_0 + 1)
            {
                Abort = TRUE;
                break;
            }
        }
    }

    KeRevertToUserAffinityThread();
    if (Abort)
    {
        InterlockedExchange(&Context.Stop, TRUE);
        KeRundownQueue(&Context.Queue);
        KeSetEvent(&Context.BeginIteration, IO_NO_INCREMENT, FALSE);
    }
    Status = KeWaitForSingleObject(ThreadObject, Executive, KernelMode, FALSE, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ObDereferenceObject(ThreadObject);

    trace("[KeQueue][TimerReuse] handoff=%lu timeout=%lu stale=%lu wrong=%lu iterations=%lu\n", Context.TimedHandoffs, Context.TimedTimeouts, Context.StaleTimeouts, Context.WrongResults, Index);
    ok(Context.TimedHandoffs != 0, "No timed queue handoff reached the timer-reuse path\n");
    ok_eq_ulong(Context.StaleTimeouts, 0UL);
    ok_eq_ulong(Context.WrongResults, 0UL);
    ok_eq_ulong(Index, QUEUE_TIMER_REUSE_ITERATIONS);
    if (!Abort)
        KeRundownQueue(&Context.Queue);
}

static
VOID
TestQueueRundownWaiter(VOID)
{
    QUEUE_RUNDOWN_WAIT_CONTEXT Context;
    LARGE_INTEGER Timeout;
    HANDLE ThreadHandle;
    PVOID ThreadObject = NULL;
    PLIST_ENTRY First;
    NTSTATUS Status;
    BOOLEAN WaiterVisible;

    RtlZeroMemory(&Context, sizeof(Context));
    KeInitializeQueue(&Context.Queue, 1);
    KeInitializeEvent(&Context.Completed, NotificationEvent, FALSE);

    Status = PsCreateSystemThread(&ThreadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, QueueRundownWaitThread, &Context);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Status = ObReferenceObjectByHandle(ThreadHandle, SYNCHRONIZE, *PsThreadType, KernelMode, &ThreadObject, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ObCloseHandle(ThreadHandle, KernelMode);

    WaiterVisible = WaitForQueueWaiter(&Context.Queue);
    ok_bool_true(WaiterVisible, "Rundown queue waiter should be published");
    if (WaiterVisible)
    {
        First = KeRundownQueue(&Context.Queue);
        ok_eq_pointer(First, NULL);
    }

    Timeout.QuadPart = -10LL * 10 * 1000 * 1000;
    Status = KeWaitForSingleObject(&Context.Completed, Executive, KernelMode, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    trace("[KeQueue][Rundown] result=%p abandoned=%u current=%lu wait-empty=%u thread-empty=%u\n", Context.Result, Context.Queue.Header.Abandoned, Context.CurrentCount, IsListEmpty(&Context.Queue.Header.WaitListHead), IsListEmpty(&Context.Queue.ThreadListHead));
    ok_eq_pointer(Context.Result, (PLIST_ENTRY)(ULONG_PTR)STATUS_ABANDONED);
    ok_eq_ulong(Context.CurrentCount, 1UL);
    ok_eq_ulong(Context.Queue.CurrentCount, 1UL);
    ok_bool_true(Context.Queue.Header.Abandoned, "Rundown queue should be abandoned");
    ok_bool_true(IsListEmpty(&Context.Queue.Header.WaitListHead), "Rundown wait list should be empty");
    ok_bool_true(IsListEmpty(&Context.Queue.ThreadListHead), "Rundown thread list should be empty");

    if (ThreadObject != NULL)
    {
        Status = KeWaitForSingleObject(ThreadObject, Executive, KernelMode, FALSE, &Timeout);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ObDereferenceObject(ThreadObject);
    }
}

static
VOID
TestQueueRundownObjectWaiter(VOID)
{
    QUEUE_RUNDOWN_OBJECT_WAIT_CONTEXT Context;
    LARGE_INTEGER Timeout;
    HANDLE ThreadHandle;
    PVOID ThreadObject = NULL;
    PLIST_ENTRY First;
    NTSTATUS Status;
    BOOLEAN WaiterVisible;

    RtlZeroMemory(&Context, sizeof(Context));
    KeInitializeQueue(&Context.Queue, 1);
    KeInitializeEvent(&Context.Gate, NotificationEvent, FALSE);
    KeInitializeEvent(&Context.Completed, NotificationEvent, FALSE);
    Context.Status = STATUS_PENDING;

    Status = PsCreateSystemThread(&ThreadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, QueueRundownObjectWaitThread, &Context);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Status = ObReferenceObjectByHandle(ThreadHandle, SYNCHRONIZE, *PsThreadType, KernelMode, &ThreadObject, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ObCloseHandle(ThreadHandle, KernelMode);

    WaiterVisible = WaitForQueueWaiter(&Context.Queue);
    ok_bool_true(WaiterVisible, "Rundown object waiter should be published");
    if (WaiterVisible)
    {
        First = KeRundownQueue(&Context.Queue);
        ok_eq_pointer(First, NULL);
    }

    Timeout.QuadPart = -10LL * 10 * 1000 * 1000;
    Status = KeWaitForSingleObject(&Context.Completed, Executive, KernelMode, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    trace("[KeQueue][RundownObject] status=%08lx abandoned=%u current=%lu wait-empty=%u thread-empty=%u\n", Context.Status, Context.Queue.Header.Abandoned, Context.Queue.CurrentCount, IsListEmpty(&Context.Queue.Header.WaitListHead), IsListEmpty(&Context.Queue.ThreadListHead));
    ok_eq_hex(Context.Status, STATUS_SUCCESS);
    ok_bool_true(Context.Queue.Header.Abandoned, "Rundown queue should be abandoned");
    ok_bool_true(IsListEmpty(&Context.Queue.Header.WaitListHead), "Rundown wait list should be empty");
    ok_bool_true(IsListEmpty(&Context.Queue.ThreadListHead), "Rundown thread list should be empty");

    if (ThreadObject != NULL)
    {
        Status = KeWaitForSingleObject(ThreadObject, Executive, KernelMode, FALSE, &Timeout);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ObDereferenceObject(ThreadObject);
    }

    Timeout.QuadPart = 0;
    Status = KeWaitForSingleObject(&Context.Queue, Executive, KernelMode, FALSE, &Timeout);
    trace("[KeQueue][RundownObjectPost] status=%08lx\n", Status);
    ok_eq_hex(Status, STATUS_TIMEOUT);
}

static
VOID
TestQueueRundownMultipleWaiter(
    _In_ WAIT_TYPE WaitType)
{
    QUEUE_RUNDOWN_OBJECT_WAIT_CONTEXT Context;
    LARGE_INTEGER Timeout;
    HANDLE ThreadHandle;
    PVOID ThreadObject = NULL;
    PLIST_ENTRY First;
    NTSTATUS Status;
    BOOLEAN WaiterVisible;
    LONG CompletedBeforeGate;

    RtlZeroMemory(&Context, sizeof(Context));
    KeInitializeQueue(&Context.Queue, 1);
    KeInitializeEvent(&Context.Gate, NotificationEvent, FALSE);
    KeInitializeEvent(&Context.Completed, NotificationEvent, FALSE);
    Context.WaitType = WaitType;
    Context.Multiple = TRUE;
    Context.Status = STATUS_PENDING;

    Status = PsCreateSystemThread(&ThreadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, QueueRundownObjectWaitThread, &Context);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Status = ObReferenceObjectByHandle(ThreadHandle, SYNCHRONIZE, *PsThreadType, KernelMode, &ThreadObject, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ObCloseHandle(ThreadHandle, KernelMode);

    WaiterVisible = WaitForQueueWaiter(&Context.Queue);
    ok_bool_true(WaiterVisible, "Rundown multiple waiter should be published");
    if (WaiterVisible)
    {
        First = KeRundownQueue(&Context.Queue);
        ok_eq_pointer(First, NULL);
    }

    Timeout.QuadPart = -100LL * 10 * 1000;
    KeDelayExecutionThread(KernelMode, FALSE, &Timeout);
    CompletedBeforeGate = KeReadStateEvent(&Context.Completed);
    KeSetEvent(&Context.Gate, IO_NO_INCREMENT, FALSE);

    Timeout.QuadPart = -10LL * 10 * 1000 * 1000;
    Status = KeWaitForSingleObject(&Context.Completed, Executive, KernelMode, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    trace("[KeQueue][RundownMultiple] type=%u status=%08lx before-gate=%ld abandoned=%u wait-empty=%u\n", WaitType, Context.Status, CompletedBeforeGate, Context.Queue.Header.Abandoned, IsListEmpty(&Context.Queue.Header.WaitListHead));
    if (WaitType == WaitAny)
    {
        ok_eq_hex(Context.Status, STATUS_WAIT_0);
        ok_eq_long(CompletedBeforeGate, 1L);
    }
    else
    {
        ok_eq_hex(Context.Status, STATUS_TIMEOUT);
        ok_eq_long(CompletedBeforeGate, 0L);
    }
    ok_bool_true(IsListEmpty(&Context.Queue.Header.WaitListHead), "Rundown wait list should be empty");

    if (ThreadObject != NULL)
    {
        Status = KeWaitForSingleObject(ThreadObject, Executive, KernelMode, FALSE, &Timeout);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ObDereferenceObject(ThreadObject);
    }
}

typedef struct _QUEUE_RUNDOWN_ORDER_CONTEXT
{
    KQUEUE Queue;
    KEVENT Event;
    KEVENT Fresh;
    KEVENT Completed;
    PVOID Objects[2];
    ULONG Count;
    LARGE_INTEGER Timeout;
    NTSTATUS Status;
    NTSTATUS NextStatus;
} QUEUE_RUNDOWN_ORDER_CONTEXT, *PQUEUE_RUNDOWN_ORDER_CONTEXT;

#define QUEUE_RACE_EVENT 0
#define QUEUE_RACE_TIMER 1
#define QUEUE_RACE_PAST_DEADLINE 2

typedef struct _QUEUE_RUNDOWN_RACE_CONTEXT
{
    KQUEUE Queue;
    KEVENT Event;
    KEVENT Fresh;
    ULONG Mode;
    volatile LONG Iteration;
    volatile LONG Finished;
    volatile LONG Stop;
    NTSTATUS Status;
    NTSTATUS NextStatus;
} QUEUE_RUNDOWN_RACE_CONTEXT, *PQUEUE_RUNDOWN_RACE_CONTEXT;

static
VOID
NTAPI
QueueRundownOrderThread(
    _In_ PVOID Parameter)
{
    PQUEUE_RUNDOWN_ORDER_CONTEXT Context = Parameter;
    LARGE_INTEGER Zero;

    if (Context->Count == 1)
        Context->Status = KeWaitForSingleObject(Context->Objects[0], Executive, KernelMode, FALSE, &Context->Timeout);
    else
        Context->Status = KeWaitForMultipleObjects(Context->Count, Context->Objects, WaitAny, Executive, KernelMode, FALSE, &Context->Timeout, NULL);
    Zero.QuadPart = 0;
    Context->NextStatus = KeWaitForSingleObject(&Context->Fresh, Executive, KernelMode, FALSE, &Zero);
    KeSetEvent(&Context->Completed, IO_NO_INCREMENT, FALSE);
}

static
VOID
InitializeOrderContext(
    _Out_ PQUEUE_RUNDOWN_ORDER_CONTEXT Context,
    _In_ ULONG Count,
    _In_ ULONG QueueIndex)
{
    RtlZeroMemory(Context, sizeof(*Context));
    KeInitializeQueue(&Context->Queue, 1);
    KeInitializeEvent(&Context->Event, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Context->Fresh, NotificationEvent, FALSE);
    KeInitializeEvent(&Context->Completed, NotificationEvent, FALSE);
    Context->Count = Count;
    Context->Objects[QueueIndex] = &Context->Queue;
    if (Count == 2)
        Context->Objects[1 - QueueIndex] = &Context->Event;
    Context->Status = STATUS_PENDING;
    Context->NextStatus = STATUS_PENDING;
}

static
VOID
TestQueueRundownEventOrder(
    _In_ ULONG QueueIndex,
    _In_ BOOLEAN EventFirst)
{
    QUEUE_RUNDOWN_ORDER_CONTEXT Context;
    LARGE_INTEGER Timeout;
    PKTHREAD Thread;
    PLIST_ENTRY First;
    NTSTATUS Status;
    BOOLEAN WaiterVisible;
    LONG EventState;

    InitializeOrderContext(&Context, 2, QueueIndex);
    Context.Timeout.QuadPart = -2LL * 10 * 1000 * 1000;
    Thread = KmtStartThread(QueueRundownOrderThread, &Context);
    if (!Thread)
    {
        KeRundownQueue(&Context.Queue);
        return;
    }

    WaiterVisible = WaitForQueueWaiter(&Context.Queue);
    ok_bool_true(WaiterVisible, "Order waiter should be published");
    Timeout.QuadPart = -20LL * 10 * 1000;
    KeDelayExecutionThread(KernelMode, FALSE, &Timeout);

    Timeout.QuadPart = -5LL * 10 * 1000 * 1000;
    if (EventFirst)
    {
        KeSetEvent(&Context.Event, IO_NO_INCREMENT, FALSE);
        Status = KeWaitForSingleObject(&Context.Completed, Executive, KernelMode, FALSE, &Timeout);
        ok_eq_hex(Status, STATUS_SUCCESS);
        First = KeRundownQueue(&Context.Queue);
    }
    else
    {
        First = KeRundownQueue(&Context.Queue);
        KeSetEvent(&Context.Event, IO_NO_INCREMENT, FALSE);
        Status = KeWaitForSingleObject(&Context.Completed, Executive, KernelMode, FALSE, &Timeout);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }

    EventState = KeReadStateEvent(&Context.Event);
    trace("[KeQueue][Order] queue-index=%lu event-first=%u status=%08lx next=%08lx event=%ld wait-empty=%u\n", QueueIndex, EventFirst, Context.Status, Context.NextStatus, EventState, IsListEmpty(&Context.Queue.Header.WaitListHead));
    ok_eq_pointer(First, NULL);
    if (EventFirst)
    {
        ok_eq_hex(Context.Status, (NTSTATUS)(STATUS_WAIT_0 + 1 - QueueIndex));
        ok_eq_long(EventState, 0L);
    }
    else
    {
        ok_eq_hex(Context.Status, (NTSTATUS)(STATUS_WAIT_0 + QueueIndex));
        ok_eq_long(EventState, 1L);
    }
    ok_eq_hex(Context.NextStatus, STATUS_TIMEOUT);
    ok_bool_true(IsListEmpty(&Context.Queue.Header.WaitListHead), "Order wait list should be empty");
    KmtFinishThread(Thread, NULL);
}

static
VOID
TestQueueRundownPastDeadline(VOID)
{
    KQUEUE Queue;
    KEVENT Event;
    LARGE_INTEGER Deadline;
    PVOID Objects[2];
    NTSTATUS Status;

    KeInitializeQueue(&Queue, 1);
    KeInitializeEvent(&Event, SynchronizationEvent, FALSE);
    KeQuerySystemTime(&Deadline);
    Deadline.QuadPart -= 10LL * 1000 * 1000;
    Objects[0] = &Queue;
    Objects[1] = &Event;

    Status = KeWaitForSingleObject(&Queue, Executive, KernelMode, FALSE, &Deadline);
    ok_eq_hex(Status, STATUS_TIMEOUT);

    KeRundownQueue(&Queue);
    Status = KeWaitForSingleObject(&Queue, Executive, KernelMode, FALSE, &Deadline);
    trace("[KeQueue][PastDeadline] single=%08lx\n", Status);
    ok_eq_hex(Status, STATUS_TIMEOUT);

    Status = KeWaitForMultipleObjects(RTL_NUMBER_OF(Objects), Objects, WaitAny, Executive, KernelMode, FALSE, &Deadline, NULL);
    trace("[KeQueue][PastDeadline] any=%08lx\n", Status);
    ok_eq_hex(Status, STATUS_TIMEOUT);

    KeSetEvent(&Event, IO_NO_INCREMENT, FALSE);
    Status = KeWaitForMultipleObjects(RTL_NUMBER_OF(Objects), Objects, WaitAny, Executive, KernelMode, FALSE, &Deadline, NULL);
    trace("[KeQueue][PastDeadline] any-signalled=%08lx event=%ld\n", Status, KeReadStateEvent(&Event));
    ok_eq_hex(Status, (NTSTATUS)(STATUS_WAIT_0 + 1));
    ok_eq_long(KeReadStateEvent(&Event), 0L);
}

static
VOID
TestQueueRundownPendingDeadline(
    _In_ ULONG Count,
    _In_ ULONG QueueIndex)
{
    QUEUE_RUNDOWN_ORDER_CONTEXT Context;
    LARGE_INTEGER Timeout;
    PKTHREAD Thread;
    PLIST_ENTRY First;
    NTSTATUS Status;
    BOOLEAN WaiterVisible;

    InitializeOrderContext(&Context, Count, QueueIndex);
    KeQuerySystemTime(&Context.Timeout);
    Context.Timeout.QuadPart += 3LL * 10 * 1000 * 1000;
    Thread = KmtStartThread(QueueRundownOrderThread, &Context);
    if (!Thread)
    {
        KeRundownQueue(&Context.Queue);
        return;
    }

    WaiterVisible = WaitForQueueWaiter(&Context.Queue);
    ok_bool_true(WaiterVisible, "Deadline waiter should be published");
    First = KeRundownQueue(&Context.Queue);
    ok_eq_pointer(First, NULL);

    Timeout.QuadPart = -2LL * 10 * 1000 * 1000;
    Status = KeWaitForSingleObject(&Context.Completed, Executive, KernelMode, FALSE, &Timeout);
    trace("[KeQueue][PendingDeadline] count=%lu queue-index=%lu completed=%08lx status=%08lx next=%08lx\n", Count, QueueIndex, Status, Context.Status, Context.NextStatus);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (Status != STATUS_SUCCESS)
    {
        Timeout.QuadPart = -5LL * 10 * 1000 * 1000;
        KeWaitForSingleObject(&Context.Completed, Executive, KernelMode, FALSE, &Timeout);
    }
    ok_eq_hex(Context.Status, (NTSTATUS)(STATUS_WAIT_0 + QueueIndex));
    ok_eq_hex(Context.NextStatus, STATUS_TIMEOUT);
    KmtFinishThread(Thread, NULL);
}

static
LONG
QueueRaceRead(
    _In_ volatile LONG *Value)
{
    return InterlockedCompareExchange((PLONG)Value, 0, 0);
}

static
VOID
NTAPI
QueueRundownRaceThread(
    _In_ PVOID Parameter)
{
    PQUEUE_RUNDOWN_RACE_CONTEXT Context = Parameter;
    LARGE_INTEGER Timeout;
    LARGE_INTEGER Zero;
    PVOID Objects[2];
    LONG Done = 0;

    KeSetSystemAffinityThread((KAFFINITY)1 << 1);
    for (;;)
    {
        while (QueueRaceRead(&Context->Iteration) == Done && !QueueRaceRead(&Context->Stop))
            YieldProcessor();
        if (QueueRaceRead(&Context->Stop))
            break;
        Done = QueueRaceRead(&Context->Iteration);

        if (Context->Mode == QUEUE_RACE_EVENT)
        {
            Objects[0] = &Context->Queue;
            Objects[1] = &Context->Event;
            Timeout.QuadPart = -100LL * 10 * 1000;
            Context->Status = KeWaitForMultipleObjects(RTL_NUMBER_OF(Objects), Objects, WaitAny, Executive, KernelMode, FALSE, &Timeout, NULL);
        }
        else
        {
            if (Context->Mode == QUEUE_RACE_TIMER)
            {
                Timeout.QuadPart = -10LL * 1000 * (1 + (Done % 2));
            }
            else
            {
                KeQuerySystemTime(&Timeout);
                Timeout.QuadPart -= 1;
            }
            Context->Status = KeWaitForSingleObject(&Context->Queue, Executive, KernelMode, FALSE, &Timeout);
        }

        Zero.QuadPart = 0;
        Context->NextStatus = KeWaitForSingleObject(&Context->Fresh, Executive, KernelMode, FALSE, &Zero);
        InterlockedExchange((PLONG)&Context->Finished, Done);
    }

    KeRevertToUserAffinityThread();
}

static
VOID
TestQueueRundownRace(
    _In_ ULONG Mode,
    _In_ LONG Iterations)
{
    QUEUE_RUNDOWN_RACE_CONTEXT Context;
    PKTHREAD Thread;
    LONG Iteration;
    ULONG Spin;
    ULONG Stall;
    ULONG Released = 0;
    ULONG Other = 0;
    ULONG Bad = 0;
    ULONG Leaked = 0;
    ULONG Hung = 0;
    LONG EventState;

    if (KeNumberProcessors < 2)
    {
        skip(FALSE, "Single CPU -- skipping KeQueue rundown race\n");
        return;
    }

    RtlZeroMemory(&Context, sizeof(Context));
    Context.Mode = Mode;
    KeInitializeEvent(&Context.Fresh, NotificationEvent, FALSE);
    KeSetSystemAffinityThread((KAFFINITY)1);
    Thread = KmtStartThread(QueueRundownRaceThread, &Context);
    if (!Thread)
    {
        KeRevertToUserAffinityThread();
        return;
    }

    for (Iteration = 1; Iteration <= Iterations; Iteration++)
    {
        KeInitializeQueue(&Context.Queue, 1);
        KeInitializeEvent(&Context.Event, SynchronizationEvent, FALSE);
        Context.Status = STATUS_PENDING;
        Context.NextStatus = STATUS_PENDING;
        if (Mode == QUEUE_RACE_TIMER)
            Stall = 500 + ((ULONG)Iteration * 97) % 2500;
        else
            Stall = (ULONG)Iteration % 4;

        InterlockedExchange((PLONG)&Context.Iteration, Iteration);
        KeStallExecutionProcessor(Stall);
        KeRundownQueue(&Context.Queue);
        if (Mode == QUEUE_RACE_EVENT)
            KeSetEvent(&Context.Event, IO_NO_INCREMENT, FALSE);

        for (Spin = 0; QueueRaceRead(&Context.Finished) != Iteration && Spin < 200000; Spin++)
            KeStallExecutionProcessor(10);
        if (QueueRaceRead(&Context.Finished) != Iteration)
        {
            Hung++;
            break;
        }

        EventState = KeReadStateEvent(&Context.Event);
        if (Context.NextStatus != STATUS_TIMEOUT)
            Leaked++;
        if (!IsListEmpty(&Context.Queue.Header.WaitListHead))
            Bad++;
        if (Mode == QUEUE_RACE_EVENT)
        {
            if (Context.Status == STATUS_WAIT_0 && EventState == 1)
                Released++;
            else if (Context.Status == STATUS_WAIT_0 + 1 && EventState == 0)
                Other++;
            else
                Bad++;
        }
        else
        {
            if (Context.Status == STATUS_SUCCESS)
                Released++;
            else if (Context.Status == STATUS_TIMEOUT)
                Other++;
            else
                Bad++;
        }
    }

    trace("[KeQueue][Race] mode=%lu iterations=%ld released=%lu other=%lu bad=%lu leaked=%lu hung=%lu\n", Mode, Iteration - 1, Released, Other, Bad, Leaked, Hung);
    ok_eq_ulong(Bad, 0UL);
    ok_eq_ulong(Leaked, 0UL);
    ok_eq_ulong(Hung, 0UL);

    InterlockedExchange((PLONG)&Context.Stop, 1);
    KmtFinishThread(Thread, NULL);
    KeRevertToUserAffinityThread();
}

#ifdef _M_ARM64

static VOID TestQueueRemoveEx(VOID)
{
    PKMT_KE_REMOVE_QUEUE_EX RemoveQueueEx;
    KQUEUE Queue;
    LIST_ENTRY Entries[5];
    PLIST_ENTRY Output[6];
    PLIST_ENTRY PoisonPointer = (PLIST_ENTRY)(ULONG_PTR)0x5555555555555555ULL;
    LARGE_INTEGER Timeout;
    BOOLEAN InterruptsBefore;
    BOOLEAN InterruptsAfter;
    KIRQL OldIrql;
    ULONG Removed;
    ULONG Index;

    RemoveQueueEx = (PKMT_KE_REMOVE_QUEUE_EX)KmtGetSystemRoutineAddress(L"KeRemoveQueueEx");
    ok(RemoveQueueEx != NULL, "KeRemoveQueueEx is not exported\n");
    if (!RemoveQueueEx)
        return;

    KeInitializeQueue(&Queue, 1);
    for (Index = 0; Index < RTL_NUMBER_OF(Entries); Index++)
        KeInsertQueue(&Queue, &Entries[Index]);
    for (Index = 0; Index < RTL_NUMBER_OF(Output); Index++)
        Output[Index] = PoisonPointer;

    Timeout.QuadPart = 0;
    Removed = RemoveQueueEx(&Queue, KernelMode, FALSE, &Timeout, Output, 3);
    trace("[KeQueue][Ex] first removed=%lu state=%ld current=%lu out=%p,%p,%p,%p\n", Removed, KeReadStateQueue(&Queue), Queue.CurrentCount, Output[0], Output[1], Output[2], Output[3]);
    ok_eq_ulong(Removed, 3);
    ok_eq_pointer(Output[0], &Entries[0]);
    ok_eq_pointer(Output[1], &Entries[1]);
    ok_eq_pointer(Output[2], &Entries[2]);
    ok_eq_pointer(Output[3], PoisonPointer);
    ok_eq_pointer(Entries[0].Flink, NULL);
    ok_eq_pointer(Entries[1].Flink, NULL);
    ok_eq_pointer(Entries[2].Flink, NULL);
    ok_eq_long(KeReadStateQueue(&Queue), 2);
    ok_eq_ulong(Queue.CurrentCount, 1);

    for (Index = 0; Index < RTL_NUMBER_OF(Output); Index++)
        Output[Index] = PoisonPointer;
    Removed = RemoveQueueEx(&Queue, KernelMode, TRUE, &Timeout, Output, 5);
    trace("[KeQueue][Ex] partial removed=%lu state=%ld current=%lu out=%p,%p,%p\n", Removed, KeReadStateQueue(&Queue), Queue.CurrentCount, Output[0], Output[1], Output[2]);
    ok_eq_ulong(Removed, 2);
    ok_eq_pointer(Output[0], &Entries[3]);
    ok_eq_pointer(Output[1], &Entries[4]);
    ok_eq_pointer(Output[2], PoisonPointer);
    ok_eq_pointer(Entries[3].Flink, NULL);
    ok_eq_pointer(Entries[4].Flink, NULL);
    ok_eq_long(KeReadStateQueue(&Queue), 0);
    ok_eq_ulong(Queue.CurrentCount, 1);

    for (Index = 0; Index < RTL_NUMBER_OF(Output); Index++)
        Output[Index] = PoisonPointer;
    Removed = RemoveQueueEx(&Queue, KernelMode, FALSE, &Timeout, Output, 3);
    trace("[KeQueue][Ex] empty removed=%lu state=%ld current=%lu out=%p,%p\n", Removed, KeReadStateQueue(&Queue), Queue.CurrentCount, Output[0], Output[1]);
    ok_eq_ulong(Removed, 1);
    ok_eq_pointer(Output[0], (PLIST_ENTRY)(ULONG_PTR)STATUS_TIMEOUT);
    ok_eq_pointer(Output[1], PoisonPointer);
    ok_eq_long(KeReadStateQueue(&Queue), 0);
    ok_eq_ulong(Queue.CurrentCount, 1);
    KeRundownQueue(&Queue);

    KeInitializeQueue(&Queue, 1);
    for (Index = 0; Index < RTL_NUMBER_OF(Output); Index++)
        Output[Index] = PoisonPointer;
    Timeout.QuadPart = -10 * 1000 * 20;
    Removed = RemoveQueueEx(&Queue, KernelMode, FALSE, &Timeout, Output, 3);
    trace("[KeQueue][Ex] timed removed=%lu state=%ld current=%lu out=%p,%p\n", Removed, KeReadStateQueue(&Queue), Queue.CurrentCount, Output[0], Output[1]);
    ok_eq_ulong(Removed, 1);
    ok_eq_pointer(Output[0], (PLIST_ENTRY)(ULONG_PTR)STATUS_TIMEOUT);
    ok_eq_pointer(Output[1], PoisonPointer);
    ok_eq_long(KeReadStateQueue(&Queue), 0);
    ok_eq_ulong(Queue.CurrentCount, 1);
    KeRundownQueue(&Queue);

    KeInitializeQueue(&Queue, 1);
    KeInsertQueue(&Queue, &Entries[0]);
    for (Index = 0; Index < RTL_NUMBER_OF(Output); Index++)
        Output[Index] = PoisonPointer;
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    InterruptsBefore = KmtAreInterruptsEnabled();
    Removed = RemoveQueueEx(&Queue, KernelMode, FALSE, &Timeout, Output, 2);
    InterruptsAfter = KmtAreInterruptsEnabled();
    KeLowerIrql(OldIrql);
    trace("[KeQueue][Ex] dispatch-entry removed=%lu state=%ld current=%lu irq=%u/%u out=%p,%p\n", Removed, KeReadStateQueue(&Queue), Queue.CurrentCount, InterruptsBefore, InterruptsAfter, Output[0], Output[1]);
    ok_eq_ulong(Removed, 1);
    ok_eq_pointer(Output[0], &Entries[0]);
    ok_eq_pointer(Output[1], PoisonPointer);
    ok_eq_uint(InterruptsBefore, InterruptsAfter);

    for (Index = 0; Index < RTL_NUMBER_OF(Output); Index++)
        Output[Index] = PoisonPointer;
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    InterruptsBefore = KmtAreInterruptsEnabled();
    Removed = RemoveQueueEx(&Queue, KernelMode, TRUE, &Timeout, Output, 2);
    InterruptsAfter = KmtAreInterruptsEnabled();
    KeLowerIrql(OldIrql);
    trace("[KeQueue][Ex] dispatch-empty removed=%lu state=%ld current=%lu irq=%u/%u out=%p,%p\n", Removed, KeReadStateQueue(&Queue), Queue.CurrentCount, InterruptsBefore, InterruptsAfter, Output[0], Output[1]);
    ok_eq_ulong(Removed, 1);
    ok_eq_pointer(Output[0], (PLIST_ENTRY)(ULONG_PTR)STATUS_TIMEOUT);
    ok_eq_pointer(Output[1], PoisonPointer);
    ok_eq_uint(InterruptsBefore, InterruptsAfter);
    ok_eq_long(KeReadStateQueue(&Queue), 0);
    ok_eq_ulong(Queue.CurrentCount, 1);
    KeRundownQueue(&Queue);
}

static VOID TestQueueRemoveExDirectHandoff(_In_ PKMT_KE_REMOVE_QUEUE_EX RemoveQueueEx)
{
    QUEUE_EX_WAIT_CONTEXT Context;
    PKTHREAD WaitThread;
    LARGE_INTEGER Timeout;
    NTSTATUS Status;
    BOOLEAN WaiterVisible;
    KIRQL OldIrql;
    ULONG Index;

    if (KeNumberProcessors < 2)
    {
        skip(FALSE, "Single CPU -- skipping KeRemoveQueueEx direct handoff\n");
        return;
    }

    RtlZeroMemory(&Context, sizeof(Context));
    Context.RemoveQueueEx = RemoveQueueEx;
    KeInitializeQueue(&Context.Queue, 1);
    KeInitializeEvent(&Context.Completed, NotificationEvent, FALSE);
    KeSetSystemAffinityThread((KAFFINITY)1 << 1);
    WaitThread = KmtStartThread(QueueExWaitThread, &Context);
    if (!WaitThread)
    {
        KeRevertToUserAffinityThread();
        return;
    }

    WaiterVisible = WaitForQueueWaiter(&Context.Queue);
    ok_bool_true(WaiterVisible, "KeRemoveQueueEx waiter should be published");
    if (!WaiterVisible)
    {
        KeInsertQueue(&Context.Queue, &Context.Entries[0]);
        KmtFinishThread(WaitThread, NULL);
        KeRevertToUserAffinityThread();
        KeRundownQueue(&Context.Queue);
        return;
    }

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    for (Index = 0; Index < RTL_NUMBER_OF(Context.Entries); Index++)
        KeInsertQueue(&Context.Queue, &Context.Entries[Index]);
    KeLowerIrql(OldIrql);

    Timeout.QuadPart = -5LL * 10 * 1000 * 1000;
    Status = KeWaitForSingleObject(&Context.Completed, Executive, KernelMode, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    KmtFinishThread(WaitThread, NULL);
    trace("[KeQueue][Ex] handoff removed=%lu state=%ld current=%lu out=%p,%p,%p\n", Context.Removed, KeReadStateQueue(&Context.Queue), Context.CurrentCount, Context.Output[0], Context.Output[1], Context.Output[2]);
    ok_eq_ulong(Context.Removed, RTL_NUMBER_OF(Context.Entries));
    ok_eq_pointer(Context.Output[0], &Context.Entries[0]);
    ok_eq_pointer(Context.Output[1], &Context.Entries[1]);
    ok_eq_pointer(Context.Output[2], &Context.Entries[2]);
    ok_eq_pointer(Context.Entries[0].Flink, NULL);
    ok_eq_pointer(Context.Entries[1].Flink, NULL);
    ok_eq_pointer(Context.Entries[2].Flink, NULL);
    ok_eq_long(KeReadStateQueue(&Context.Queue), 0);
    ok_eq_ulong(Context.CurrentCount, 1);
    KeRevertToUserAffinityThread();
    KeRundownQueue(&Context.Queue);
}

#endif

START_TEST(KeQueue)
{
    TestQueueOrder();
    TestQueueHeadInsert();
    TestQueueRundown();
    TestQueueRundownWaiter();
    TestQueueAbandonedCount();
    TestQueueRundownObjectWaiter();
    TestQueueRundownMultipleWaiter(WaitAny);
    TestQueueRundownMultipleWaiter(WaitAll);
    TestQueueRundownEventOrder(0, FALSE);
    TestQueueRundownEventOrder(1, FALSE);
    TestQueueRundownEventOrder(0, TRUE);
    TestQueueRundownEventOrder(1, TRUE);
    TestQueueRundownPastDeadline();
    TestQueueRundownPendingDeadline(1, 0);
    TestQueueRundownPendingDeadline(2, 1);
    TestQueueRundownRace(QUEUE_RACE_EVENT, 2000);
    TestQueueRundownRace(QUEUE_RACE_TIMER, 400);
    TestQueueRundownRace(QUEUE_RACE_PAST_DEADLINE, 2000);
    TestQueueDirectHandoffAccounting();
    TestQueueTimerReuseSmp();
#ifdef _M_ARM64
    TestQueueRemoveEx();
    {
        PKMT_KE_REMOVE_QUEUE_EX RemoveQueueEx = (PKMT_KE_REMOVE_QUEUE_EX)KmtGetSystemRoutineAddress(L"KeRemoveQueueEx");
        if (RemoveQueueEx)
            TestQueueRemoveExDirectHandoff(RemoveQueueEx);
    }
#endif
}
