/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What KeShouldYieldProcessor counts as waiting for the processor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define TEST_PRIORITY (LOW_REALTIME_PRIORITY + 4)

typedef struct _YIELD_PEER
{
    KEVENT Parked;
    KEVENT Go;
    KPRIORITY Priority;
} YIELD_PEER, *PYIELD_PEER;

static KDEFERRED_ROUTINE EmptyDpc;

static
VOID
NTAPI
EmptyDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(DeferredContext);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);
}

static
VOID
NTAPI
PeerThread(
    _In_ PVOID Parameter)
{
    PYIELD_PEER Peer = Parameter;

    KeSetSystemAffinityThread(AFFINITY_MASK(0));
    KeSetPriorityThread(KeGetCurrentThread(), Peer->Priority);
    KeSetEvent(&Peer->Parked, IO_NO_INCREMENT, FALSE);
    KeWaitForSingleObject(&Peer->Go, Executive, KernelMode, FALSE, NULL);
    KeRevertToUserAffinityThread();
}

/* Makes a thread of this priority ready on the processor, or queues a DPC, and asks before anything else can happen there */
static
VOID
TestWaiting(
    _In_ KPRIORITY Priority,
    _In_ BOOLEAN Expected)
{
    YIELD_PEER Peer;
    PKTHREAD Thread = NULL;
    KDPC Dpc;
    KIRQL OldIrql;
    LOGICAL Before, After;

    KeInitializeDpc(&Dpc, EmptyDpc, NULL);
    if (Priority != 0)
    {
        KeInitializeEvent(&Peer.Parked, NotificationEvent, FALSE);
        KeInitializeEvent(&Peer.Go, NotificationEvent, FALSE);
        Peer.Priority = Priority;
        Thread = KmtStartThread(PeerThread, &Peer);
        if (Thread == NULL)
            return;
        KeWaitForSingleObject(&Peer.Parked, Executive, KernelMode, FALSE, NULL);
    }
    KeFlushQueuedDpcs();

    /* No interrupt queues a DPC or ends the turn of this thread meanwhile */
    _disable();
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    Before = KeShouldYieldProcessor();
    if (Priority != 0)
        KeSetEvent(&Peer.Go, IO_NO_INCREMENT, FALSE);
    else
        KeInsertQueueDpc(&Dpc, NULL, NULL);
    After = KeShouldYieldProcessor();
    _enable();
    KeLowerIrql(OldIrql);

    if (Priority != 0)
        KmtFinishThread(Thread, NULL);
    else
        KeFlushQueuedDpcs();

    ok(!Before, "priority %ld: %lu with nothing waiting\n", Priority, (ULONG)Before);
    ok(!!After == Expected, "priority %ld: %lu, expected %u\n", Priority, (ULONG)After, Expected);
}

static
VOID
NTAPI
TestThread(
    _In_opt_ PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);

    KeSetSystemAffinityThread(AFFINITY_MASK(0));
    KeSetPriorityThread(KeGetCurrentThread(), TEST_PRIORITY);

    TestWaiting(TEST_PRIORITY - 1, FALSE);
    TestWaiting(TEST_PRIORITY, FALSE);
    TestWaiting(TEST_PRIORITY + 1, TRUE);
    TestWaiting(0, TRUE);

    KeRevertToUserAffinityThread();
}

START_TEST(KeShouldYieldProcessor)
{
    KmtFinishThread(KmtStartThread(TestThread, NULL), NULL);
}
