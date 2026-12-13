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

static
BOOLEAN
WithinError(
    _In_ ULONG64 Value,
    _In_ ULONG64 Expected,
    _In_ ULONG64 Error)
{
    return Value <= Expected + Error && Expected <= Value + Error;
}

static
VOID
TestAuxiliaryCounter(VOID)
{
    ULONG64 Frequency = 0xdead, Aux = 0xdead, Later = 0xdead, Back = 0xdead, Error = 0xdead, Error2 = 0xdead, Slack;
    LARGE_INTEGER PerformanceFrequency, Qpc;
    NTSTATUS Status;

    Status = KeQueryAuxiliaryCounterFrequency(&Frequency);
#if defined(_M_ARM64)
    ok_eq_hex(Status, STATUS_SUCCESS);
#endif
    if (Status == STATUS_NOT_SUPPORTED)
    {
        Status = KeConvertPerformanceCounterToAuxiliaryCounter(KeQueryPerformanceCounter(NULL).QuadPart, &Aux, &Error);
        ok_eq_hex(Status, STATUS_NOT_SUPPORTED);
        skip(0, "no auxiliary counter\n");
        return;
    }
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Frequency != 0, "auxiliary counter frequency 0\n");
#if defined(_M_ARM64)
    {
        ULONG64 CounterFrequency;

        __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(CounterFrequency));
        ok(Frequency == CounterFrequency, "auxiliary counter frequency %I64u, counter %I64u\n", Frequency, CounterFrequency);
    }
#endif
    Qpc = KeQueryPerformanceCounter(&PerformanceFrequency);
    Slack = Frequency / 1000;

    Status = KeConvertPerformanceCounterToAuxiliaryCounter(Qpc.QuadPart, &Aux, &Error);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Error < Frequency / 100, "conversion error %I64u\n", Error);
    Status = KeConvertPerformanceCounterToAuxiliaryCounter(Qpc.QuadPart + PerformanceFrequency.QuadPart, &Later, &Error2);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(WithinError(Later - Aux, Frequency, Error + Error2 + Slack), "one second is %I64u auxiliary ticks\n", Later - Aux);
    Status = KeConvertAuxiliaryCounterToPerformanceCounter(Aux, &Back, &Error2);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(WithinError(Back, Qpc.QuadPart, Error + Error2 + Slack), "round trip %I64d -> %I64u -> %I64u\n", Qpc.QuadPart, Aux, Back);
    Status = KeConvertPerformanceCounterToAuxiliaryCounter(Qpc.QuadPart, &Aux, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);

    Aux = Error = 0xdead;
    ok_eq_hex(KeConvertPerformanceCounterToAuxiliaryCounter(0, &Aux, &Error), STATUS_INVALID_PARAMETER);
    ok(Aux == 0 && Error == 0, "outputs %I64u %I64u\n", Aux, Error);
    Back = Error = 0xdead;
    ok_eq_hex(KeConvertAuxiliaryCounterToPerformanceCounter(0, &Back, &Error), STATUS_INVALID_PARAMETER);
    ok(Back == 0 && Error == 0, "outputs %I64u %I64u\n", Back, Error);
}

START_TEST(KeRcu)
{
    TestRcu();
    TestSrcu();
    TestAuxiliaryCounter();

#if defined(_M_AMD64)
    {
        PVOID Handle = KeRegisterBoundCallback(TestBound);

        ok(Handle != NULL, "KeRegisterBoundCallback failed\n");
        if (Handle)
            ok_eq_hex(KeDeregisterBoundCallback(Handle), STATUS_SUCCESS);
    }
#endif
}
