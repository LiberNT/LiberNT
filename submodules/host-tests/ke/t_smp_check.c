/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise deferred SMP reports with a lock cycle across processors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ke/dpcobj.c"
#include "ntos/ke/smpreport.h"
#include <hostrt.h>
#include <pthread.h>

static KIPCR Pcr[4];
static KTHREAD Thread;
static ULONG Reports, JitterLogs;
static PCSTR Expected[] =
{
    "LockOrderCycle APC Thread",
    "LockOrderCycle Thread PRCB",
    "LockOrderCycle PRCB APC",
    "DpcDepth - -",
    "DpcTail - -",
    "DpcSingleton - -",
    "UntrackedRelease Timer -",
    "LockOrderCycle Thread Object",
    "LockOrderCycle Object Thread",
    "ObjectAddressOrder Object Object"
};

ULONG DbgPrintEx(ULONG Component, ULONG Level, PCSTR Format, ...)
{
    va_list Args;
    CHAR Message[80];
    PCSTR Kind, From, To;

    HOST_CHECK(HostIrql == PASSIVE_LEVEL);
    HOST_CHECK(Component == DPFLTR_DEFAULT_ID && Level == DPFLTR_ERROR_LEVEL);
    if (strstr(Format, "[SMP] Jitter"))
    {
        va_start(Args, Format);
        if (strstr(Format, "site="))
        {
            HOST_CHECK(!strcmp(va_arg(Args, PCSTR), "RemoveDpc"));
            HOST_CHECK(va_arg(Args, ULONG) == 42);
            HOST_CHECK(va_arg(Args, ULONG) == 256);
            HOST_CHECK(va_arg(Args, ULONG) == 15);
        }
        else
        {
            HOST_CHECK(va_arg(Args, ULONG) == 42);
        }
        va_end(Args);
        ++JitterLogs;
        return 0;
    }
    HOST_CHECK(Reports < RTL_NUMBER_OF(Expected));
    if (Reports >= RTL_NUMBER_OF(Expected))
        return 0;
    va_start(Args, Format);
    Kind = va_arg(Args, PCSTR);
    From = va_arg(Args, PCSTR);
    To = va_arg(Args, PCSTR);
    va_end(Args);
    snprintf(Message, sizeof(Message), "%s %s %s", Kind, From, To);
    HOST_CHECK(strcmp(Message, Expected[Reports]) == 0);
    Reports++;
    return 0;
}

static VOID UseCpu(ULONG Cpu)
{
    Pcr[Cpu].Self = (PVOID)&Pcr[Cpu];
    Pcr[Cpu].CurrentPrcb = &Pcr[Cpu].Prcb;
    Pcr[Cpu].Prcb.Number = Cpu;
    HostUseProcessorBlock(&Pcr[Cpu]);
    HostIrql = SYNCH_LEVEL;
}

static VOID Report(ULONG Count)
{
    HostIrql = PASSIVE_LEVEL;
    KiReportSmpChecks();
    KiReportSmpChecks();
    HOST_CHECK(Reports == Count);
}

/* One processor locks an object before a thread, another the thread before the object */
static VOID TestObjectOrder(ULONG Reported)
{
    static KEVENT Event[3];

    UseCpu(0);
    KiAcquireDispatcherObject(&Event[0].Header);
    KiAcquireThreadLock(&Thread);
    KiReleaseThreadLock(&Thread);
    KiReleaseDispatcherObject(&Event[0].Header);

    UseCpu(1);
    KiAcquireThreadLock(&Thread);
    HOST_CHECK(KiTryAcquireDispatcherObject(&Event[0].Header));
    HOST_CHECK(!KiTryAcquireDispatcherObject(&Event[0].Header));
    KiReleaseThreadLock(&Thread);
    KiReleaseDispatcherObject(&Event[0].Header);
    Report(Reported);

    UseCpu(2);
    KiAcquireThreadLock(&Thread);
    KiAcquireDispatcherObject(&Event[0].Header);
    KiReleaseDispatcherObject(&Event[0].Header);
    KiReleaseThreadLock(&Thread);
    Report(Reported + 2);
}

/* Several objects are held together in address order, whatever order they are released in; one that is only tried cannot deadlock */
static VOID TestObjectAddressOrder(ULONG Reported, ULONG Released)
{
    static KEVENT Event[MAXIMUM_WAIT_OBJECTS];

    UseCpu(3);
    for (ULONG Index = 0; Index < RTL_NUMBER_OF(Event); ++Index)
        KiAcquireDispatcherObject(&Event[Index].Header);
    for (ULONG Index = RTL_NUMBER_OF(Event); Index != 0; --Index)
        KiReleaseDispatcherObject(&Event[Index - 1].Header);
    Report(Reported);

    UseCpu(3);
    KiAcquireDispatcherObject(&Event[0].Header);
    KiAcquireDispatcherObject(&Event[1].Header);
    KiAcquireDispatcherObject(&Event[2].Header);
    KiReleaseDispatcherObject(&Event[1].Header);
    KiReleaseDispatcherObject(&Event[2].Header);
    KiReleaseDispatcherObject(&Event[0].Header);
    KiAcquireDispatcherObject(&Event[2].Header);
    KiReleaseDispatcherObject(&Event[2].Header);
    KiAcquireDispatcherObject(&Event[1].Header);
    HOST_CHECK(KiTryAcquireDispatcherObject(&Event[0].Header));
    KiReleaseDispatcherObject(&Event[0].Header);
    KiReleaseDispatcherObject(&Event[1].Header);
    Report(Reported);

    HostIrql = SYNCH_LEVEL;
    KiAcquireDispatcherObject(&Event[1].Header);
    KiAcquireDispatcherObject(&Event[2].Header);
    KiReleaseDispatcherObject(&Event[Released].Header);
    KiAcquireDispatcherObject(&Event[0].Header);
    KiReleaseDispatcherObject(&Event[0].Header);
    KiReleaseDispatcherObject(&Event[3 - Released].Header);
    Report(Reported + 1);
}

static pthread_barrier_t Start;
static KI_SMP_SAMPLE Slots[64];

static void *Record(void *Context)
{
    ULONG Index;
    ULONG Cpu = (ULONG)(ULONG_PTR)Context;

    UseCpu(Cpu);
    for (Index = 0; Index < RTL_NUMBER_OF(Slots); ++Index)
    {
        pthread_barrier_wait(&Start);
        KiRecordSample(&Slots[Index], &Pcr[Cpu], &Pcr[Cpu].Prcb, (LONG)(Cpu + Index));
    }
    return NULL;
}

static VOID TestConcurrentPublication(VOID)
{
    pthread_t Workers[RTL_NUMBER_OF(Pcr)];
    ULONG Index, Cpu;

    if (pthread_barrier_init(&Start, NULL, RTL_NUMBER_OF(Workers)))
        HostFail("Could not initialize the publication barrier");
    for (Cpu = 0; Cpu < RTL_NUMBER_OF(Workers); ++Cpu)
        if (pthread_create(&Workers[Cpu], NULL, Record, (void *)(ULONG_PTR)Cpu))
            HostFail("Could not start a sample writer");
    for (Cpu = 0; Cpu < RTL_NUMBER_OF(Workers); ++Cpu)
        if (pthread_join(Workers[Cpu], NULL))
            HostFail("Could not join a sample writer");
    HOST_CHECK(pthread_barrier_destroy(&Start) == 0);

    for (Index = 0; Index < RTL_NUMBER_OF(Slots); ++Index)
    {
        KI_SMP_SAMPLE *Slot = &Slots[Index];
        Cpu = Slot->Cpu;
        HOST_CHECK(Slot->State == 2);
        if (Cpu >= RTL_NUMBER_OF(Pcr))
            HostFail("Invalid processor in sample");
        HOST_CHECK(Slot->Caller == &Pcr[Cpu]);
        HOST_CHECK(Slot->Object == &Pcr[Cpu].Prcb);
        HOST_CHECK(Slot->Value == (LONG)(Cpu + Index));
        HOST_CHECK(Slot->Irql == SYNCH_LEVEL);
    }
}

static VOID TestJitter(VOID)
{
    KDPC Dpc = {0};
    KI_JITTER_COUNTER *Counter = &KiJitterCounters[KiJitterRemoveDpc];

    Dpc.Type = DpcObject;
    UseCpu(0);
    HostIrql = PASSIVE_LEVEL;
    HOST_CHECK(!KiParseJitterSeed(NULL));
    HOST_CHECK(!KiParseJitterSeed(""));
    HOST_CHECK(!KiParseJitterSeed("0"));
    HOST_CHECK(!KiParseJitterSeed("-42"));
    HOST_CHECK(!KiParseJitterSeed("42x"));
    HOST_CHECK(!KiParseJitterSeed("4294967296"));
    HOST_CHECK(KiParseJitterSeed("4294967295") == MAXULONG);
    HOST_CHECK(KiParseJitterSeed("42/DEBUG") == 42);
    HOST_CHECK(KiJitterLength(42, KiJitterInsertApc, 4) == 16);
    HOST_CHECK(KiJitterLength(43, KiJitterInsertApc, 4) == 0);

    HOST_CHECK(!KeRemoveQueueDpc(&Dpc));
    HOST_CHECK(Counter->Calls == 0);
    KiConfigureSmpJitter("42 DEBUG");
    HostIrql = DISPATCH_LEVEL;
    HOST_CHECK(!KeRemoveQueueDpc(&Dpc));
    HostIrql = PASSIVE_LEVEL;
    SmpDbgEnabled = FALSE;
    HOST_CHECK(!KeRemoveQueueDpc(&Dpc));
    HOST_CHECK(Counter->Calls == 0);
    SmpDbgEnabled = TRUE;
    for (ULONG Index = 0; Index < 256; ++Index)
        HOST_CHECK(!KeRemoveQueueDpc(&Dpc));
    HOST_CHECK(Counter->Calls == 256 && Counter->Delayed == 15);
    HOST_CHECK(!KiJitterCounters[KiJitterInsertDpc].Calls);
    HOST_CHECK(HostIrql == PASSIVE_LEVEL);
    KiReportSmpChecks();
    KiReportSmpChecks();
    HOST_CHECK(JitterLogs == 2);
}

int main(int argc, char **argv)
{
    KDPC_DATA Queue = {0};
    SINGLE_LIST_ENTRY First = {0}, Last = {0};
    PKPRCB Prcb;
    PKDEFERRED_ROUTINE Routine;
    PVOID Context, Arg1, Arg2;
    KLOCK_QUEUE_HANDLE Handle;

    UseCpu(0);
    KiAcquireThreadLock(&Thread);
    HOST_CHECK(KiHeldLocks[0].Depth[KiLockThread] == 0);
    KiReleaseThreadLock(&Thread);
    SmpDbgEnabled = TRUE;
    KiAcquireApcLockRaiseToSynch(&Thread, &Handle);
    KiAcquireThreadLock(&Thread);
    KiReleaseApcLockFromSynchLevel(&Handle);
    KiReleaseThreadLock(&Thread);

    UseCpu(1);
    Prcb = KeGetCurrentPrcb();
    KiAcquireThreadLock(&Thread);
    KiAcquirePrcbLock(Prcb);
    KiReleasePrcbLock(Prcb);
    KiReleaseThreadLock(&Thread);

    UseCpu(2);
    KiTrackAcquire(KiLockPrcb, FALSE);
    KiTrackAcquire(KiLockApc, TRUE);
    KiTrackRelease(KiLockApc);
    KiTrackRelease(KiLockPrcb);
    Report(0);

    UseCpu(3);
    KiTrackAcquire(KiLockPrcb, FALSE);
    KiTrackAcquire(KiLockApc, FALSE);
    KiTrackRelease(KiLockApc);
    KiTrackRelease(KiLockPrcb);
    HOST_CHECK(KiLockOrder[KiLockPrcb][KiLockApc].Cpu == 3);
    HOST_CHECK(Reports == 0);
    Report(3);

    UseCpu(0);
    HostIrql = HIGH_LEVEL;
    Queue.DpcList.LastEntry = &Queue.DpcList.ListHead;
    KiCheckDpcQueue(&Queue);
    Queue.DpcList.ListHead.Next = Queue.DpcList.LastEntry = &First;
    Queue.DpcQueueDepth = 1;
    KiCheckDpcQueue(&Queue);
    First.Next = Queue.DpcList.LastEntry = &Last;
    Queue.DpcQueueDepth = 2;
    KiCheckDpcQueue(&Queue);
    Report(3);

    HostIrql = HIGH_LEVEL;
    Queue.DpcList.ListHead.Next = NULL;
    Queue.DpcList.LastEntry = &Queue.DpcList.ListHead;
    SmpDbgEnabled = FALSE;
    HOST_CHECK(!KiPopDpc(&Queue, &Routine, &Context, &Arg1, &Arg2));
    HOST_CHECK(KiDpcDepth.State == 0);
    SmpDbgEnabled = TRUE;
    HOST_CHECK(!KiPopDpc(&Queue, &Routine, &Context, &Arg1, &Arg2));
    Queue.DpcList.ListHead.Next = &First;
    Queue.DpcList.LastEntry = &Last;
    Queue.DpcQueueDepth = 1;
    KiCheckDpcQueue(&Queue);
    Queue.DpcList.LastEntry = NULL;
    KiCheckDpcQueue(&Queue);
    KiTrackRelease(KiLockTimer);
    HOST_CHECK(KiDpcDepth.Value == 2 && KiDpcDepth.Irql == HIGH_LEVEL);
    HOST_CHECK(KiDpcTail.Object == &Queue);
    HOST_CHECK(Reports == 3);
    Report(7);
    TestObjectOrder(7);
    TestObjectAddressOrder(9, argc > 1 && !strcmp(argv[1], "release-low") ? 1 : 2);
    HOST_CHECK(Reports == RTL_NUMBER_OF(Expected));
    TestConcurrentPublication();
    TestJitter();
    return HOST_CHECK_DONE();
}
