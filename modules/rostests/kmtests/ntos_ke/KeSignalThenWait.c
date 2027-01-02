/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A signal that announces a wait returns at DISPATCH_LEVEL, and the wait restores the caller's IRQL
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

typedef enum _TEST_SIGNAL
{
    TestSetEvent,
    TestPulseEvent,
    TestReleaseSemaphore,
    TestReleaseMutex,
    TestSignals
} TEST_SIGNAL;

typedef enum _TEST_WAIT
{
    TestWaitSingleReady,
    TestWaitSingleTimeout,
    TestWaitMultipleReady,
    TestWaitMultipleTimeout,
    TestRemoveQueueReady,
    TestRemoveQueueTimeout,
    TestWaits
} TEST_WAIT;

typedef struct _TEST_PARTNER
{
    KEVENT Request;
    KEVENT Reply;
    ULONG Rounds;
} TEST_PARTNER, *PTEST_PARTNER;

static const PCSTR SignalNames[TestSignals] = { "KeSetEvent", "KePulseEvent", "KeReleaseSemaphore", "KeReleaseMutex" };
static const PCSTR WaitNames[TestWaits] = { "single, ready", "single, timeout", "multiple, ready", "multiple, timeout", "queue, ready", "queue, timeout" };

static
VOID
TestPair(
    _In_ TEST_SIGNAL Signal,
    _In_ TEST_WAIT Wait,
    _In_ KIRQL Irql)
{
    LARGE_INTEGER Zero = { { 0 } };
    KSEMAPHORE Semaphore;
    KEVENT Signalled, Other[2];
    PVOID Objects[2] = { &Other[0], &Other[1] };
    LIST_ENTRY Item;
    PLIST_ENTRY Entry;
    KQUEUE Queue;
    KMUTEX Mutex;
    KIRQL OldIrql, AfterSignal, AfterWait;
    LONG State = -1, ExpectedState = 0;
    NTSTATUS Status = STATUS_UNSUCCESSFUL, ExpectedStatus = STATUS_SUCCESS;

    KeInitializeEvent(&Signalled, NotificationEvent, FALSE);
    KeInitializeSemaphore(&Semaphore, 0, 5);
    KeInitializeMutex(&Mutex, 0);
    KeInitializeEvent(&Other[0], NotificationEvent, FALSE);
    KeInitializeEvent(&Other[1], NotificationEvent, Wait == TestWaitSingleReady || Wait == TestWaitMultipleReady);
    KeInitializeQueue(&Queue, 1);
    if (Wait == TestRemoveQueueReady)
        KeInsertQueue(&Queue, &Item);
    if (Signal == TestReleaseMutex)
        KeWaitForSingleObject(&Mutex, Executive, KernelMode, FALSE, NULL);

    KeRaiseIrql(Irql, &OldIrql);
    switch (Signal)
    {
        case TestSetEvent:
            State = KeSetEvent(&Signalled, IO_NO_INCREMENT, TRUE);
            break;
        case TestPulseEvent:
            State = KePulseEvent(&Signalled, IO_NO_INCREMENT, TRUE);
            break;
        case TestReleaseSemaphore:
            State = KeReleaseSemaphore(&Semaphore, IO_NO_INCREMENT, 1, TRUE);
            break;
        default:
            State = KeReleaseMutex(&Mutex, TRUE);
            break;
    }
    AfterSignal = KeGetCurrentIrql();

    switch (Wait)
    {
        case TestWaitSingleReady:
        case TestWaitSingleTimeout:
            Status = KeWaitForSingleObject(&Other[1], Executive, KernelMode, FALSE, &Zero);
            ExpectedStatus = Wait == TestWaitSingleReady ? STATUS_SUCCESS : STATUS_TIMEOUT;
            break;
        case TestWaitMultipleReady:
        case TestWaitMultipleTimeout:
            Status = KeWaitForMultipleObjects(2, Objects, WaitAny, Executive, KernelMode, FALSE, &Zero, NULL);
            ExpectedStatus = Wait == TestWaitMultipleReady ? STATUS_WAIT_1 : STATUS_TIMEOUT;
            break;
        default:
            Entry = KeRemoveQueue(&Queue, KernelMode, &Zero);
            Status = Entry == &Item ? STATUS_SUCCESS : (NTSTATUS)(ULONG_PTR)Entry;
            ExpectedStatus = Wait == TestRemoveQueueReady ? STATUS_SUCCESS : STATUS_TIMEOUT;
            break;
    }
    AfterWait = KeGetCurrentIrql();
    KmtSetIrql(OldIrql);

    ok(AfterSignal == DISPATCH_LEVEL, "%s at IRQL %u, wait %s: IRQL %u after the signal\n", SignalNames[Signal], Irql, WaitNames[Wait], AfterSignal);
    ok(AfterWait == Irql, "%s at IRQL %u, wait %s: IRQL %u after the wait\n", SignalNames[Signal], Irql, WaitNames[Wait], AfterWait);
    ok(Status == ExpectedStatus, "%s at IRQL %u, wait %s: 0x%08lx\n", SignalNames[Signal], Irql, WaitNames[Wait], Status);
    ok(State == ExpectedState, "%s at IRQL %u, wait %s: previous state %ld\n", SignalNames[Signal], Irql, WaitNames[Wait], State);
    ok_eq_long(KeReadStateEvent(&Signalled), Signal == TestSetEvent ? 1L : 0L);
    ok_eq_long(KeReadStateSemaphore(&Semaphore), Signal == TestReleaseSemaphore ? 1L : 0L);
    ok_eq_long(KeReadStateMutex(&Mutex), 1L);
    KeRundownQueue(&Queue);
}

static
VOID
NTAPI
PartnerThread(
    _In_ PVOID Context)
{
    PTEST_PARTNER Partner = Context;
    ULONG Round;

    for (Round = 0; Round < Partner->Rounds; Round++)
    {
        KeWaitForSingleObject(&Partner->Request, Executive, KernelMode, FALSE, NULL);
        KeSetEvent(&Partner->Reply, IO_NO_INCREMENT, FALSE);
    }
}

static
VOID
TestHandOver(
    _In_ KIRQL Irql)
{
    TEST_PARTNER Partner;
    KIRQL OldIrql, AfterSignal, AfterWait;
    NTSTATUS Status;
    PKTHREAD Thread;
    ULONG Round;

    KeInitializeEvent(&Partner.Request, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Partner.Reply, SynchronizationEvent, FALSE);
    Partner.Rounds = 8;
    Thread = KmtStartThread(PartnerThread, &Partner);
    if (skip(Thread != NULL, "No thread\n"))
        return;

    for (Round = 0; Round < Partner.Rounds; Round++)
    {
        KeRaiseIrql(Irql, &OldIrql);
        KeSetEvent(&Partner.Request, IO_NO_INCREMENT, TRUE);
        AfterSignal = KeGetCurrentIrql();
        Status = KeWaitForSingleObject(&Partner.Reply, Executive, KernelMode, FALSE, NULL);
        AfterWait = KeGetCurrentIrql();
        KmtSetIrql(OldIrql);

        ok(AfterSignal == DISPATCH_LEVEL, "Round %lu at IRQL %u: IRQL %u after the signal\n", Round, Irql, AfterSignal);
        ok(AfterWait == Irql, "Round %lu at IRQL %u: IRQL %u after the wait\n", Round, Irql, AfterWait);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
    KmtFinishThread(Thread, NULL);
}

START_TEST(KeSignalThenWait)
{
    static const KIRQL Irqls[] = { PASSIVE_LEVEL, APC_LEVEL, DISPATCH_LEVEL };
    TEST_SIGNAL Signal;
    TEST_WAIT Wait;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Irqls); i++)
    {
        for (Signal = 0; Signal < TestSignals; Signal++)
        {
            for (Wait = 0; Wait < TestWaits; Wait++)
                TestPair(Signal, Wait, Irqls[i]);
        }
    }

    TestHandOver(PASSIVE_LEVEL);
    TestHandOver(APC_LEVEL);
    ok_irql(PASSIVE_LEVEL);
}
