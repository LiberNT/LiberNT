/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that a kernel APC queued while its thread runs the delivery loop is delivered or stays pending
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

/* The other processor can queue its APC around every look at the list */
static VOID OtherProcessorMayQueue(VOID);
static BOOLEAN WatchedIsListEmpty(PLIST_ENTRY Head)
{
    BOOLEAN Empty;

    OtherProcessorMayQueue();
    Empty = IsListEmpty(Head);
    OtherProcessorMayQueue();
    return Empty;
}
#define IsListEmpty WatchedIsListEmpty
#include "ntos/ke/apcobj.c"
#include <hostrt.h>

/*
 * The flag every other processor sees. The field of the thread is what the delivering processor sees: it keeps NOT_STORED
 * until that processor writes the flag, and the write then waits in its store buffer.
 */
#define NOT_STORED 0x80
static UCHAR Visible;
static KTHREAD Target;
static KAPC First, Second;
static BOOLEAN ApcLocked, LoseInterrupts;
static ULONG Point, QueueAt, Delivered, Interrupts;

/* A fence or a locked instruction makes the store visible; without one it may stay behind any number of later reads */
static VOID DrainStoreBuffer(VOID)
{
    if (!(Target.ApcState.KernelApcPending & NOT_STORED))
        Visible = Target.ApcState.KernelApcPending;
    Target.ApcState.KernelApcPending = Visible | NOT_STORED;
}

VOID __dmb(unsigned int Type)
{
    if (KeGetCurrentIrql() == APC_LEVEL)
        DrainStoreBuffer();
}

VOID KeAcquireInStackQueuedSpinLockRaiseToSynch(PKSPIN_LOCK Lock, PKLOCK_QUEUE_HANDLE Handle)
{
    HOST_CHECK(Lock == &Target.ApcQueueLock && !ApcLocked);
    ApcLocked = TRUE;
    DrainStoreBuffer();
    Handle->OldIrql = KfRaiseIrql(SYNCH_LEVEL);
}

VOID KeReleaseInStackQueuedSpinLock(PKLOCK_QUEUE_HANDLE Handle)
{
    HOST_CHECK(ApcLocked);
    ApcLocked = FALSE;
    KeLowerIrql(Handle->OldIrql);
}

VOID NTAPI KiIpiSend(KAFFINITY TargetSet, ULONG Request)
{
    HOST_CHECK(TargetSet == AFFINITY_MASK(1) && Request == IPI_APC);
    Interrupts += !LoseInterrupts;
}

static VOID NTAPI CountDelivery(PKAPC Apc, PKNORMAL_ROUTINE *N, PVOID *C, PVOID *A, PVOID *B)
{
    Delivered++;
}

static VOID Queue(PKAPC Apc)
{
    UCHAR Deliverer = Target.ApcState.KernelApcPending;

    memset(Apc, 0, sizeof(*Apc));
    Apc->Thread = &Target;
    Apc->KernelRoutine = CountDelivery;
    Target.ApcState.KernelApcPending = Visible;
    KfRaiseIrql(SYNCH_LEVEL);
    KiInsertQueueApc(Apc, 0);
    KeLowerIrql(APC_LEVEL);
    Visible = Target.ApcState.KernelApcPending;
    Target.ApcState.KernelApcPending = (Deliverer & NOT_STORED) ? (Visible | NOT_STORED) : Deliverer;
}

/* The APC lock keeps the other processor out; anywhere else it can queue its APC */
static VOID OtherProcessorMayQueue(VOID)
{
    if (!ApcLocked && Point++ == QueueAt)
        Queue(&Second);
}

static BOOLEAN Run(BOOLEAN AlreadyQueued, ULONG When, PBOOLEAN Passed)
{
    ULONG Queued = AlreadyQueued + 1;
    BOOLEAN Pending, Left;

    memset(&Target, 0, sizeof(Target));
    InitializeListHead(&Target.ApcState.ApcListHead[KernelMode]);
    InitializeListHead(&Target.ApcState.ApcListHead[UserMode]);
    Target.ApcStatePointer[OriginalApcEnvironment] = &Target.ApcState;
    Target.State = Running;
    Point = Delivered = Interrupts = 0;
    ApcLocked = FALSE;
    Visible = FALSE;
    Target.ApcState.KernelApcPending = NOT_STORED;
    Target.NextProcessor = 1;
    QueueAt = When;
    if (AlreadyQueued)
        Queue(&First);

    OtherProcessorMayQueue();
    KiDeliverApcList(KernelMode, NULL, NULL);
    DrainStoreBuffer();
    if (Point <= When)
        return FALSE;

    Left = Target.ApcState.ApcListHead[KernelMode].Flink != &Target.ApcState.ApcListHead[KernelMode];
    Pending = Visible;
    *Passed = Left ? Pending && Interrupts == Queued : Delivered == Queued;
    HOST_CHECK_MSG(*Passed, "%s, other processor queues at point %u: %u of %u delivered, pending %u, %u interrupts",
                   AlreadyQueued ? "one APC queued" : "empty list", When, Delivered, Queued, Pending, Interrupts);
    return TRUE;
}

int main(int argc, char **argv)
{
    ULONG When;
    int AlreadyQueued;
    BOOLEAN Passed;

    KeGetCurrentPrcb()->CurrentThread = &Target;
    KfRaiseIrql(APC_LEVEL);
    LoseInterrupts = argc > 1 && !strcmp(argv[1], "lose-interrupts");
    for (AlreadyQueued = 0; AlreadyQueued <= 1; AlreadyQueued++)
    {
        for (When = 0; Run(AlreadyQueued, When, &Passed); When++)
            ;
    }

    return HOST_CHECK_DONE();
}
