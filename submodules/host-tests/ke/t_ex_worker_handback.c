/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A system worker runs the routine an item was queued with and reports it even after the routine reused the item
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/ex/exworker.c"
#include <hostrt.h>
#include <setjmp.h>
#include <sys/mman.h>

static PWORK_QUEUE_ITEM Item;
static ULONG Removes, Stops, Ran, Wrong;
static ULONG_PTR Stop[5];
static int Argument, OtherArgument;
static sigjmp_buf Stopped;

KPRIORITY NTAPI KeSetBasePriorityThread(PKTHREAD Thread, KPRIORITY Increment)
{
    (void)Thread; (void)Increment;
    return 0;
}

PLIST_ENTRY NTAPI KeRemoveQueue(PKQUEUE Queue, KPROCESSOR_MODE WaitMode, PLARGE_INTEGER Timeout)
{
    (void)Queue; (void)WaitMode; (void)Timeout;
    return (Removes++ == 0) ? &Item->List : (PLIST_ENTRY)(ULONG_PTR)STATUS_TIMEOUT;
}

VOID NTAPI KeBugCheckEx(ULONG BugCheckCode, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3, ULONG_PTR P4)
{
    Stops++;
    Stop[0] = BugCheckCode;
    Stop[1] = P1;
    Stop[2] = P2;
    Stop[3] = P3;
    Stop[4] = P4;
    siglongjmp(Stopped, 1);
}

static VOID NTAPI Other(PVOID Parameter)
{
    (void)Parameter;
    Wrong++;
}

static VOID NTAPI Queued(PVOID Parameter)
{
    HOST_CHECK(Parameter == &Argument);
    Ran++;
}

/* A routine may reuse its item, and this one also forgets to come back at PASSIVE_LEVEL */
static VOID NTAPI ReuseAndRaise(PVOID Parameter)
{
    HOST_CHECK(Parameter == &Argument);
    Ran++;
    memset(Item, 0xA5, sizeof(*Item));
    HostIrql = DISPATCH_LEVEL;
}

/* Whoever queued the item sets it up again the moment it is handed back: the hand-back store is the first write to the
   read-only page the item sits on */
static BOOLEAN HandBack(PVOID Address)
{
    if (Address != (PVOID)&Item->List.Flink)
        return FALSE;
    if (mprotect(Item, PAGE_SIZE, PROT_READ | PROT_WRITE) != 0)
        return FALSE;
    Item->WorkerRoutine = Other;
    Item->Parameter = &OtherArgument;
    return TRUE;
}

static VOID Run(PWORKER_THREAD_ROUTINE Routine, BOOLEAN SetUpAgain)
{
    PEXP_WORKER_THREAD_CONTEXT Context = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Context), EXP_WORKER_TAG);

    Context->QueueType = DelayedWorkQueue;
    Context->Dynamic = TRUE;
    Context->OnDemand = FALSE;
    ExWorkerQueue[DelayedWorkQueue].DynamicThreadCount = 1;
    HOST_CHECK(mprotect(Item, PAGE_SIZE, PROT_READ | PROT_WRITE) == 0);
    Item->List.Flink = &Item->List;
    Item->WorkerRoutine = Routine;
    Item->Parameter = &Argument;
    Removes = Stops = Ran = Wrong = 0;
    HostIrql = PASSIVE_LEVEL;
    if (SetUpAgain)
        HOST_CHECK(mprotect(Item, PAGE_SIZE, PROT_READ) == 0);
    HostFaultHook = SetUpAgain ? HandBack : NULL;
    if (!sigsetjmp(Stopped, 0))
        ExpWorkerThreadEntryPoint(Context);
    HostFaultHook = NULL;
    HostIrql = PASSIVE_LEVEL;
}

int main(void)
{
    InitializeListHead(&ExpWorkerListHead);
    Item = mmap(NULL, PAGE_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    HOST_CHECK(Item != MAP_FAILED);

    /* An item set up again as soon as it is handed back */
    Run(Queued, TRUE);
    HOST_CHECK_MSG(Ran == 1 && Wrong == 0, "the worker ran %u queued and %u later routines", Ran, Wrong);
    HOST_CHECK(Stops == 0 && Item->List.Flink == NULL);

    /* A routine that reused its item and returned at DISPATCH_LEVEL */
    Run(ReuseAndRaise, FALSE);
    HOST_CHECK(Ran == 1 && Stops == 1);
    HOST_CHECK(Stop[0] == WORKER_THREAD_RETURNED_AT_BAD_IRQL);
    HOST_CHECK_MSG(Stop[1] == (ULONG_PTR)ReuseAndRaise && Stop[2] == DISPATCH_LEVEL, "stop reports routine %p at IRQL %u", (PVOID)Stop[1], (ULONG)Stop[2]);
    HOST_CHECK_MSG(Stop[3] == (ULONG_PTR)&Argument && Stop[4] == (ULONG_PTR)Item, "stop reports parameter %p and item %p", (PVOID)Stop[3], (PVOID)Stop[4]);
    return HOST_CHECK_DONE();
}
