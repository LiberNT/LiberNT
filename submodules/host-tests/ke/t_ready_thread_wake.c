/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A processor is asked to run a woken thread only once that thread's lock is free
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "ntos/ke/schedule.c"
#include <hostrt.h>

#define CPUS 2

PKPRCB KiProcessorBlock[MAXIMUM_PROCESSORS];
KAFFINITY_EX KeActiveProcessors = { KAFFINITY_EX_STATIC_GROUPS, KAFFINITY_EX_STATIC_GROUPS };
KAFFINITY KiHeteroPerformanceSet[KE_MAXIMUM_GROUPS];
ULONG KiProcessorSetWords = 1;
ULONG KeProcessorCount = CPUS;
ULONG KiCyclesPerClockQuantum;
volatile KSYSTEM_TIME KeTickCount;
BOOLEAN SmpDbgEnabled;

VOID FASTCALL KiGetNonParkedProcessorSet(KAFFINITY *NonParkedSet) { KiCopyProcessorSet(NonParkedSet, KeActiveProcessors.Bitmap); }
VOID FASTCALL KiHeteroPreferredProcessorSet(PKTHREAD Thread, KAFFINITY *ProcessorSet) { (void)Thread; (void)ProcessorSet; }
VOID FASTCALL KiCheckProcessorUnpark(PKTHREAD Thread) { (void)Thread; }
BOOLEAN FASTCALL KiIsDpcThreadBusy(PKPRCB Prcb, PKTHREAD Thread) { (void)Prcb; (void)Thread; return FALSE; }
BOOLEAN FASTCALL KiShouldVacateProcessor(PKTHREAD Thread, PKPRCB Prcb) { (void)Thread; (void)Prcb; return FALSE; }
BOOLEAN FASTCALL KiSwapContext(KIRQL WaitIrql, PKTHREAD CurrentThread) { (void)WaitIrql; (void)CurrentThread; return FALSE; }

static KIPCR Pcr[CPUS];
static KTHREAD Idle[CPUS], Busy, Standing, Woken;
static KI_THREAD_AFFINITY Affinities[3];
static ULONG Requests, RequestsUnderLock;

/* The other processor can run the thread from this moment on, and takes the thread's lock first */
static VOID Requested(ULONG IpiRequest)
{
    HOST_CHECK(IpiRequest == IPI_DPC);
    HOST_CHECK(Pcr[1].Prcb.PrcbLock == 0);
    HOST_CHECK(Pcr[1].Prcb.NextThread != NULL);
    Requests++;
    RequestsUnderLock += Woken.ThreadLock != 0;
}

VOID FASTCALL (KiIpiSendProcessor)(ULONG Processor, ULONG IpiRequest) { HOST_CHECK(Processor == 1); Requested(IpiRequest); }
VOID FASTCALL KiIpiSend(KAFFINITY Processors, ULONG IpiRequest) { HOST_CHECK(Processors == AFFINITY_MASK(1)); Requested(IpiRequest); }

static VOID OnlyOnTheOther(PKTHREAD Thread, ULONG Index)
{
    KiAttachThreadAffinity(Thread, &Affinities[Index]);
    KiClearProcessorSet(KiThreadAffinity(Thread));
    KiAddProcessorToSet(KiThreadAffinity(Thread), 1);
}

static VOID Prepare(PKTHREAD Runner, KPRIORITY Priority)
{
    ULONG Cpu, Level;

    RtlZeroMemory(Pcr, sizeof(Pcr));
    RtlZeroMemory(Idle, sizeof(Idle));
    RtlZeroMemory(&Woken, sizeof(Woken));
    for (Cpu = 0; Cpu < CPUS; Cpu++)
    {
        PKPRCB Prcb = &Pcr[Cpu].Prcb;

        Pcr[Cpu].Self = (PVOID)&Pcr[Cpu];
        Pcr[Cpu].CurrentPrcb = Prcb;
        Prcb->Number = Cpu;
        for (Level = 0; Level < MAXIMUM_PRIORITY; Level++)
            InitializeListHead(&Prcb->DispatcherReadyListHead[Level]);
        Prcb->IdleThread = Prcb->CurrentThread = &Idle[Cpu];
        Idle[Cpu].State = Running;
        Idle[Cpu].NextProcessor = Cpu;
        KiProcessorBlock[Cpu] = Prcb;
        KiAddProcessorToSet(KeActiveProcessors.Bitmap, Cpu);
    }
    if (Runner != NULL)
    {
        RtlZeroMemory(Runner, sizeof(*Runner));
        Runner->Priority = Runner->BasePriority = 8;
        Runner->State = Running;
        Runner->NextProcessor = 1;
        OnlyOnTheOther(Runner, 1);
        Pcr[1].Prcb.CurrentThread = Runner;
    }
    KeNumberProcessors = CPUS;
    Woken.State = DeferredReady;
    Woken.Priority = Woken.BasePriority = (SCHAR)Priority;
    Woken.NextProcessor = 1;
    OnlyOnTheOther(&Woken, 0);
    Requests = RequestsUnderLock = 0;
    HostUseProcessorBlock(&Pcr[0]);
    HostIrql = DISPATCH_LEVEL;
}

int main(void)
{
    PKPRCB Other = &Pcr[1].Prcb;

    /* An idle processor takes the thread */
    Prepare(NULL, 8);
    KiDeferredReadyThread(&Woken);
    HOST_CHECK(Woken.State == Standby && Other->NextThread == &Woken && Woken.ThreadLock == 0);
    HOST_CHECK_MSG(Requests == 1, "idle: %u requests", Requests);
    HOST_CHECK_MSG(RequestsUnderLock == 0, "idle: %u requests under the thread's lock", RequestsUnderLock);

    /* The thread displaces a less important one */
    Prepare(&Busy, 10);
    KiDeferredReadyThread(&Woken);
    HOST_CHECK(Woken.State == Standby && Other->NextThread == &Woken && Busy.Preempted && Woken.ThreadLock == 0);
    HOST_CHECK_MSG(Requests == 1, "displacing: %u requests", Requests);
    HOST_CHECK_MSG(RequestsUnderLock == 0, "displacing: %u requests under the thread's lock", RequestsUnderLock);

    /* Another thread is already next on the idle processor, so this one goes to its queue */
    Prepare(NULL, 8);
    RtlZeroMemory(&Standing, sizeof(Standing));
    Standing.Priority = Standing.BasePriority = 9;
    Standing.State = Standby;
    Standing.NextProcessor = 1;
    OnlyOnTheOther(&Standing, 2);
    Other->NextThread = &Standing;
    KiDeferredReadyThread(&Woken);
    HOST_CHECK(Woken.State == Ready && Other->NextThread == &Standing && Woken.ThreadLock == 0);
    HOST_CHECK_MSG(Requests == 1, "queued: %u requests", Requests);
    HOST_CHECK_MSG(RequestsUnderLock == 0, "queued: %u requests under the thread's lock", RequestsUnderLock);

    /* A more important thread keeps its processor: nobody is asked for anything */
    Prepare(&Busy, 6);
    KiDeferredReadyThread(&Woken);
    HOST_CHECK(Woken.State == Ready && Other->NextThread == NULL && Woken.ThreadLock == 0);
    HOST_CHECK_MSG(Requests == 0, "waiting: %u requests", Requests);

    return HOST_CHECK_DONE();
}
