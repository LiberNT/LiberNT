/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test RCU and sleepable RCU synchronization, bound callbacks and auxiliary counter conversion
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

typedef struct _SRCU_TEST
{
    PKE_SRCU Rcu;
    KEVENT ReaderInside;
    KEVENT ReleaseReader;
    KEVENT SynchronizeDone;
} SRCU_TEST, *PSRCU_TEST;

static
VOID
NTAPI
SrcuReader(
    _In_ PVOID Context)
{
    PSRCU_TEST Test = Context;
    KE_SRCU_LOCK Lock;

    KeSrcuReadLock(Test->Rcu, &Lock);
    KeSetEvent(&Test->ReaderInside, IO_NO_INCREMENT, FALSE);
    KeWaitForSingleObject(&Test->ReleaseReader, Executive, KernelMode, FALSE, NULL);
    KeSrcuReadUnlock(Test->Rcu, &Lock);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
VOID
NTAPI
SrcuSynchronizer(
    _In_ PVOID Context)
{
    PSRCU_TEST Test = Context;

    KeSrcuSynchronize(Test->Rcu);
    KeSetEvent(&Test->SynchronizeDone, IO_NO_INCREMENT, FALSE);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
VOID
TestRcu(VOID)
{
    KIRQL Irql;

    KeRcuReadLock();
    ok_irql(DISPATCH_LEVEL);
    KeRcuReadLock();
    ok_irql(DISPATCH_LEVEL);
    KeRcuReadUnlock();
    ok_irql(DISPATCH_LEVEL);
    KeRcuReadUnlock();
    ok_irql(PASSIVE_LEVEL);

    KeRaiseIrql(APC_LEVEL, &Irql);
    KeRcuReadLock();
    KeRcuReadUnlock();
    ok_irql(APC_LEVEL);
    KeLowerIrql(Irql);

    KeRcuSynchronize();
    ok_irql(PASSIVE_LEVEL);
}

static
VOID
TestSrcu(VOID)
{
    SRCU_TEST Test;
    KE_SRCU_LOCK Lock;
    HANDLE Reader = NULL, Synchronizer = NULL;
    LARGE_INTEGER Zero = { 0 }, Guard;
    NTSTATUS Status;

    Test.Rcu = KeSrcuAllocate('tsrS');
    ok(Test.Rcu != NULL, "KeSrcuAllocate failed\n");
    if (!Test.Rcu) return;

    KeSrcuReadLock(Test.Rcu, &Lock);
    KeSrcuReadUnlock(Test.Rcu, &Lock);
    KeSrcuSynchronize(Test.Rcu);

    KeInitializeEvent(&Test.ReaderInside, NotificationEvent, FALSE);
    KeInitializeEvent(&Test.ReleaseReader, NotificationEvent, FALSE);
    KeInitializeEvent(&Test.SynchronizeDone, NotificationEvent, FALSE);

    Status = PsCreateSystemThread(&Reader, THREAD_ALL_ACCESS, NULL, NULL, NULL, SrcuReader, &Test);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) goto done;
    KeWaitForSingleObject(&Test.ReaderInside, Executive, KernelMode, FALSE, NULL);

    Status = PsCreateSystemThread(&Synchronizer, THREAD_ALL_ACCESS, NULL, NULL, NULL, SrcuSynchronizer, &Test);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = KeWaitForSingleObject(&Test.SynchronizeDone, Executive, KernelMode, FALSE, &Zero);
        ok_eq_hex(Status, STATUS_TIMEOUT);
        KeSrcuReadLock(Test.Rcu, &Lock);
        KeSrcuReadUnlock(Test.Rcu, &Lock);
        KeSetEvent(&Test.ReleaseReader, IO_NO_INCREMENT, FALSE);
        Guard.QuadPart = -10 * 1000 * 1000 * 10LL;
        Status = KeWaitForSingleObject(&Test.SynchronizeDone, Executive, KernelMode, FALSE, &Guard);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ZwWaitForSingleObject(Synchronizer, FALSE, NULL);
        ZwClose(Synchronizer);
    }
    else
        KeSetEvent(&Test.ReleaseReader, IO_NO_INCREMENT, FALSE);
    ZwWaitForSingleObject(Reader, FALSE, NULL);
    ZwClose(Reader);

done:
    KeSrcuFree(Test.Rcu);
}

#if defined(_M_AMD64)
static
BOUND_CALLBACK_STATUS
NTAPI
TestBound(VOID)
{
    return BoundExceptionContinueSearch;
}
#endif

START_TEST(KeRcu)
{
    ULONG64 Aux = 0xdead, Error = 0xdead;
    NTSTATUS Status;

    TestRcu();
    TestSrcu();

    Status = KeConvertPerformanceCounterToAuxiliaryCounter(KeQueryPerformanceCounter(NULL).QuadPart, &Aux, &Error);
    trace("KeConvertPerformanceCounterToAuxiliaryCounter: %lx, %I64u, %I64u\n", Status, Aux, Error);
    if (!NT_SUCCESS(Status))
        ok(Status == STATUS_NOT_SUPPORTED, "conversion failed with %lx\n", Status);

#if defined(_M_AMD64)
    {
        PVOID Handle = KeRegisterBoundCallback(TestBound);

        ok(Handle != NULL, "KeRegisterBoundCallback failed\n");
        if (Handle)
            ok_eq_hex(KeDeregisterBoundCallback(Handle), STATUS_SUCCESS);
    }
#endif
}
