/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A processor that becomes active while the machine is frozen is either in the freeze or waits for its end
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "ntos/ke/amd64/freeze.c"
#include <hostrt.h>
#include <pthread.h>
#include <sched.h>

PKPRCB KiProcessorBlock[MAXIMUM_PROCESSORS];
ULONG KeProcessorCount = 2;
ULONG KiProcessorSetWords = 1;
KAFFINITY_EX KeActiveProcessors;
BOOLEAN KiRelaxedTiming;
BOOLEAN KdEnteredDebugger;
volatile PKPRCB KdpPortOwnerPrcb;
static VOID NTAPI Halted(VOID);
#pragma push_macro("HalHaltSystem")
#undef HalHaltSystem
HAL_PRIVATE_DISPATCH HalPrivateDispatchTable = { .HalHaltSystem = Halted };
#pragma pop_macro("HalHaltSystem")

/* Each test thread plays one processor: the one whose control region it is bound to */
static KIPCR Pcr[2];
static _Thread_local ULONG CurrentCpu;
static volatile LONG PublisherSpun, Done, GateEnabled, GateReached, GateRelease, FreezeDone, Requests, ReentryEnabled, AutoThaw, GatePhase;

#define LOAD(x) __atomic_load_n(&(x), __ATOMIC_ACQUIRE)
#define STORE(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELEASE)

static VOID Play(ULONG Cpu)
{
    CurrentCpu = Cpu;
    HostUseProcessorBlock(&Pcr[Cpu]);
}

static VOID NTAPI Halted(VOID)
{
    HOST_CHECK_MSG(FALSE, "processor %u halted", CurrentCpu);
    abort();
}

BOOLEAN KiHasFreezeFailure(VOID) { return FALSE; }
BOOLEAN KiIsBugCheckEntryOwner(PKPRCB Prcb) { (void)Prcb; return FALSE; }

VOID KiSetFreezeFailure(VOID)
{
    HOST_CHECK_MSG(FALSE, "a freeze failed");
    abort();
}

LARGE_INTEGER NTAPI KeQueryPerformanceCounter(PLARGE_INTEGER PerformanceFrequency)
{
    LARGE_INTEGER Counter;

    PerformanceFrequency->QuadPart = 10000000;
    Counter.QuadPart = 1;
    return Counter;
}

KCONTINUE_STATUS NTAPI KdReportProcessorChange(VOID) { return ContinueSuccess; }
VOID MiAmd64ProcessTlbRequest(ULONG Source) { (void)Source; }
VOID NTAPI KiSaveProcessorControlState(PKPROCESSOR_STATE ProcessorState) { (void)ProcessorState; }
VOID NTAPI KiRestoreProcessorControlState(PKPROCESSOR_STATE ProcessorState) { (void)ProcessorState; }

VOID __cpuidex(int CpuInfo[4], int Function, int SubFunction)
{
    (void)Function; (void)SubFunction;
    RtlZeroMemory(CpuInfo, 4 * sizeof(int));
}

VOID __cpuid(int CpuInfo[4], int Function) { __cpuidex(CpuInfo, Function, 0); }

VOID KiActivateProcessor(PKPRCB Prcb)
{
    __atomic_or_fetch(&KeActiveProcessors.Bitmap[0], Prcb->SetMember, __ATOMIC_RELEASE);
}

/* The racing points: processor 1 publishing itself stops where it reads the freeze owner, or where it gives up the
   active set, until processor 0 has started its freeze */
PVOID _InterlockedCompareExchangePointer(PVOID volatile *Destination, PVOID Exchange, PVOID Comperand)
{
    PVOID Result = Comperand;

    __atomic_compare_exchange_n(Destination, &Result, Exchange, FALSE, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    if (Destination == (PVOID volatile *)&KiFreezeOwner && CurrentCpu == 1 && Exchange == NULL && Result == NULL &&
        LOAD(GateEnabled))
    {
        STORE(GateReached, 1);
        if (LOAD(ReentryEnabled))
        {
            while (LOAD(KiFreezeOwner) == NULL)
                sched_yield();
            KxFreezeExecution();
            KxThawExecution();
        }
        else
        {
            while (!LOAD(GateRelease))
                sched_yield();
        }
    }
    return Result;
}

PVOID _InterlockedExchangePointer(PVOID volatile *Target, PVOID Value)
{
    if (Target == (PVOID volatile *)&KiFreezeActiveSetOwner && Value == NULL && CurrentCpu == 1 && LOAD(GatePhase) == 2 &&
        !LOAD(GateReached))
    {
        STORE(GateReached, 1);
        while (LOAD(KiFreezeOwner) == NULL)
            sched_yield();
        KxFreezeExecution();
        KxThawExecution();
    }
    return __atomic_exchange_n(Target, Value, __ATOMIC_SEQ_CST);
}

/* A processor that takes the freeze NMI is frozen at once, unless the scenario leaves processor 1 to freeze itself */
VOID FASTCALL (KiIpiSendProcessor)(ULONG Number, ULONG IpiRequest)
{
    HOST_CHECK(Number == 1 - CurrentCpu && IpiRequest == IPI_FREEZE);
    __atomic_add_fetch(&Requests, 1, __ATOMIC_SEQ_CST);
    if (CurrentCpu != 0 || LOAD(GatePhase) != 2)
        STORE(Pcr[1 - CurrentCpu].Prcb.IpiFrozen, IPI_FROZEN_STATE_FROZEN);
}

/* A processor frozen by the NMI resumes once thawed; one that froze itself resumes on its own */
void _mm_pause(void)
{
    if (CurrentCpu == 1)
        STORE(PublisherSpun, 1);
    if (CurrentCpu == 0 && LOAD(Pcr[1].Prcb.IpiFrozen) == IPI_FROZEN_STATE_THAW && LOAD(GatePhase) != 2)
        STORE(Pcr[1].Prcb.IpiFrozen, IPI_FROZEN_STATE_RUNNING);
    if (CurrentCpu == 1 && LOAD(Pcr[0].Prcb.IpiFrozen) == IPI_FROZEN_STATE_THAW)
        STORE(Pcr[0].Prcb.IpiFrozen, IPI_FROZEN_STATE_RUNNING);
    sched_yield();
}

static PVOID Publish(PVOID Ignored)
{
    (void)Ignored;
    Play(1);
    KiPublishActiveProcessor(KeGetCurrentPrcb());
    STORE(Done, 1);
    return NULL;
}

static PVOID Freeze(PVOID Ignored)
{
    (void)Ignored;
    Play(0);
    KxFreezeExecution();
    if (LOAD(AutoThaw))
        KxThawExecution();
    STORE(FreezeDone, 1);
    return NULL;
}

static VOID ResetFlags(VOID)
{
    KeActiveProcessors.Bitmap[0] = 1;
    Done = PublisherSpun = GateReached = GateRelease = FreezeDone = Requests = 0;
}

int main(void)
{
    pthread_t Thread, Freezer;
    ULONG i;

    for (i = 0; i < 2; i++)
    {
        Pcr[i].Self = (PVOID)&Pcr[i];
        Pcr[i].CurrentPrcb = &Pcr[i].Prcb;
        Pcr[i].Prcb.Number = i;
        Pcr[i].Prcb.SetMember = AFFINITY_MASK(i);
        KiProcessorBlock[i] = &Pcr[i].Prcb;
    }
    KeActiveProcessors.Size = 1;
    KeActiveProcessors.Count = 1;
    Play(0);

    /* A processor publishing itself during a freeze waits for the thaw */
    KeActiveProcessors.Bitmap[0] = 1;
    KxFreezeExecution();
    HOST_CHECK(KiFreezeOwner == &Pcr[0].Prcb);
    HOST_CHECK(pthread_create(&Thread, NULL, Publish, NULL) == 0);
    while (!LOAD(PublisherSpun) && !LOAD(Done))
        sched_yield();
    HOST_CHECK_MSG(!LOAD(Done), "a processor became active inside a freeze");
    HOST_CHECK((KeActiveProcessors.Bitmap[0] & 2) == 0);
    KxThawExecution();
    HOST_CHECK(pthread_join(Thread, NULL) == 0);
    HOST_CHECK(LOAD(Done) && (KeActiveProcessors.Bitmap[0] & 2) != 0 && KiFreezeOwner == NULL);

    /* A freeze that starts while processor 1 publishes itself either sees it active and freezes it, or does not see it */
    ResetFlags();
    STORE(GateEnabled, 1);
    HOST_CHECK(pthread_create(&Thread, NULL, Publish, NULL) == 0);
    while (!LOAD(GateReached))
        sched_yield();
    HOST_CHECK(pthread_create(&Freezer, NULL, Freeze, NULL) == 0);
    while (LOAD(KiFreezeOwner) == NULL)
        sched_yield();
    HOST_CHECK_MSG(!LOAD(FreezeDone), "the freeze finished while a processor held the active set");
    STORE(GateRelease, 1);
    HOST_CHECK(pthread_join(Thread, NULL) == 0);
    HOST_CHECK(pthread_join(Freezer, NULL) == 0);
    HOST_CHECK_MSG(Requests == 1 && (KeActiveProcessors.Bitmap[0] & 2) != 0, "%d freeze requests", (int)Requests);
    HOST_CHECK(Pcr[1].Prcb.IpiFrozen == IPI_FROZEN_STATE_FROZEN);
    Play(0);
    KxThawExecution();
    HOST_CHECK(Pcr[1].Prcb.IpiFrozen == IPI_FROZEN_STATE_RUNNING);

    /* An owner of the active set keeps it across its own freeze and thaw */
    KeActiveProcessors.Bitmap[0] = 1;
    KiFreezeActiveSetOwner = &Pcr[0].Prcb;
    KxFreezeExecution();
    HOST_CHECK(KiFreezeActiveSetOwner == &Pcr[0].Prcb);
    KxThawExecution();
    HOST_CHECK(KiFreezeActiveSetOwner == &Pcr[0].Prcb);
    KiFreezeActiveSetOwner = NULL;

    /* Processor 1 freezes the machine itself from inside its publication, once processor 0 has thawed */
    ResetFlags();
    STORE(ReentryEnabled, 1);
    STORE(AutoThaw, 1);
    HOST_CHECK(pthread_create(&Thread, NULL, Publish, NULL) == 0);
    while (!LOAD(GateReached))
        sched_yield();
    HOST_CHECK(pthread_create(&Freezer, NULL, Freeze, NULL) == 0);
    HOST_CHECK(pthread_join(Freezer, NULL) == 0);
    HOST_CHECK(pthread_join(Thread, NULL) == 0);
    HOST_CHECK(Requests == 1 && KeActiveProcessors.Bitmap[0] == 3 && KiFreezeOwner == NULL);
    HOST_CHECK(KiFreezeActiveSetOwner == NULL);

    /* Processor 1 gives up the active set while processor 0 freezes: it freezes itself, then takes its own freeze */
    ResetFlags();
    STORE(GateEnabled, 0);
    STORE(GatePhase, 2);
    HOST_CHECK(pthread_create(&Thread, NULL, Publish, NULL) == 0);
    while (!LOAD(GateReached))
        sched_yield();
    HOST_CHECK(pthread_create(&Freezer, NULL, Freeze, NULL) == 0);
    HOST_CHECK(pthread_join(Freezer, NULL) == 0);
    HOST_CHECK(pthread_join(Thread, NULL) == 0);
    HOST_CHECK_MSG(Requests == 2 && KeActiveProcessors.Bitmap[0] == 3 && KiFreezeOwner == NULL, "%d freeze requests", (int)Requests);
    HOST_CHECK(KiFreezeActiveSetOwner == NULL);
    return HOST_CHECK_DONE();
}
