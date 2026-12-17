/*
 * PROJECT:     ReactOS host-native tests
 * FILE:        submodules/host-tests/mmcc/nvs/amd64/t_tlb.c
 * PURPOSE:     AMD64 translation lookaside buffer regression tests
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "tlbshim.h"
#include <mm/arch/amd64/tlb.h>
#include <mm/arch/amd64/hardware.h>
#include <pthread.h>
#include <setjmp.h>

typedef struct _TEST_CPU
{
    ULONG64 Cr3, Cr4;
    ULONG64 PageFlushes, FullFlushes, NonGlobalFlushes, Cr3Writes, Cr4Writes, Invpcids, NonGlobalInvpcids, CpuidCalls;
    ULONG64 Pages[8];
    ULONG64 Pending[KE_MAXIMUM_PROCESSORS / 64];
    BOOLEAN Enabled;
    KIRQL Irql;
} TEST_CPU;

static TEST_CPU Cpus[KE_MAXIMUM_PROCESSORS];
static _Thread_local ULONG CurrentCpu;
static ULONG64 ActiveSet[KE_MAXIMUM_PROCESSORS / 64];
static ULONG TlbWords = 1;
#define ActiveCpus ActiveSet[0]
static ULONG Checks, Failures, Finished;
static ULONG64 Ipis;
static ULONG DelayWait, DelayPolls, DelayReturned;
static ULONG WatchdogMode, WatchdogPolls, WatchdogBugchecks, WatchdogInjected, WatchdogEpochReads;
static ULONG64 WatchdogTime, WatchdogEpoch, WatchdogFrequency, WatchdogNow, WatchdogBaseline;
static jmp_buf WatchdogJump;
static ULONG PreemptibleWaits, InjectPreemption, WaitIrqlSeen;
static ULONG64 NestedFlushes;
static VOID (*PreemptHook)(VOID);
static _Thread_local ULONG NestDepth;
static _Thread_local ULONG64 PreemptSeed;
static ULONG ServiceGate, NestedSpinning, NestedSpinsBeforeIpi, NestedIpiSent, MigrateWaiter;
static ULONG64 SmpSeed;

BOOLEAN MiAmd64TlbWatchdogEnabled(VOID) { return WatchdogMode != 0 && WatchdogMode != 5; }
BOOLEAN MiAmd64TlbWatchdogFreezeActive(VOID) { return WatchdogMode == 2 && WatchdogPolls < 16000; }
ULONG64 MiAmd64TlbWatchdogEpoch(VOID)
{
    if (WatchdogMode == 8 && WatchdogPolls >= 10240 && ++WatchdogEpochReads == 3)
        WatchdogEpoch++;
    return WatchdogEpoch;
}
ULONG64 MiAmd64TlbWatchdogNow(PULONG64 Frequency)
{
    *Frequency = 1;
    if (WatchdogMode == 7 && WatchdogPolls >= 10240 && !WatchdogInjected)
    {
        WatchdogInjected = 1;
        CurrentCpu = 1;
        MiAmd64ProcessTlbRequest(0);
        CurrentCpu = 0;
    }
    if (WatchdogMode == 6 && WatchdogPolls >= 1024 && WatchdogEpoch == 0)
    {
        WatchdogEpoch++;
        WatchdogTime += 100;
    }
    return WatchdogTime;
}
VOID MiAmd64TlbWatchdogBugcheck(ULONG64 Frequency, ULONG64 Now, ULONG64 Baseline)
{
    WatchdogFrequency = Frequency;
    WatchdogNow = Now;
    WatchdogBaseline = Baseline;
    WatchdogBugchecks++;
    longjmp(WatchdogJump, 1);
}

#define CHECK(e) do { __atomic_fetch_add(&Checks, 1, __ATOMIC_RELAXED); if (!(e)) { if (__atomic_fetch_add(&Failures, 1, __ATOMIC_RELAXED) < 20) fprintf(stderr, "cpu%u %u: %s\n", CurrentCpu, __LINE__, #e); } } while (0)

ULONG MiAmd64TlbCpu(VOID) { return CurrentCpu; }
ULONG MiAmd64TlbWords(VOID) { return TlbWords; }
ULONG64 MiAmd64TlbActiveCpus(ULONG Word) { return ActiveSet[Word]; }
PVOID MiAmd64TlbAllocate(SIZE_T Size) { return calloc(1, Size); }
ULONG64 MiAmd64TlbReadCr3(VOID) { return Cpus[CurrentCpu].Cr3; }
ULONG64 MiAmd64TlbReadCr4(VOID) { return Cpus[CurrentCpu].Cr4; }

static VOID FlushAll(VOID)
{
    TEST_CPU *Cpu = &Cpus[CurrentCpu];
    ULONG Index;
    Cpu->FullFlushes++;
    for (Index = 0; Index < RTL_NUMBER_OF(Cpu->Pages); Index++)
        Cpu->Pages[Index] = 0;
}

static VOID FlushNonGlobal(VOID)
{
    TEST_CPU *Cpu = &Cpus[CurrentCpu];
    ULONG Index;
    Cpu->NonGlobalFlushes++;
    for (Index = 0; Index < RTL_NUMBER_OF(Cpu->Pages); Index++)
        if (Cpu->Pages[Index] < MI_AMD64_USER_END)
            Cpu->Pages[Index] = 0;
}

VOID MiAmd64TlbWriteCr3(ULONG64 Value)
{
    TEST_CPU *Cpu = &Cpus[CurrentCpu];
    CHECK(!Cpu->Enabled);
    CHECK(!(Value & (1ULL << 63)));
    CHECK((Cpu->Cr4 & (1ULL << 17)) == 0);
    Cpu->Cr3 = Value;
    Cpu->Cr3Writes++;
    if (Cpu->Cr4 & (1ULL << 7))
        FlushNonGlobal();
    else
        FlushAll();
}

VOID MiAmd64TlbWriteCr4(ULONG64 Value)
{
    TEST_CPU *Cpu = &Cpus[CurrentCpu];
    CHECK(!Cpu->Enabled);
    CHECK((Value ^ Cpu->Cr4) == (1ULL << 7));
    Cpu->Cr4 = Value;
    Cpu->Cr4Writes++;
    FlushAll();
}

VOID MiAmd64TlbPage(ULONG64 Address)
{
    TEST_CPU *Cpu = &Cpus[CurrentCpu];
    ULONG Index;
    CHECK(!Cpu->Enabled);
    CHECK((Address & (PAGE_SIZE - 1)) == 0);
    CHECK(MiAmd64CanonicalAddress(Address));
    for (Index = 0; Index < RTL_NUMBER_OF(Cpu->Pages); Index++)
        if (Cpu->Pages[Index] == Address)
            Cpu->Pages[Index] = 0;
    Cpu->PageFlushes++;
}

VOID MiAmd64TlbCpuid(int Registers[4], int Leaf)
{
    TEST_CPU *Cpu = &Cpus[CurrentCpu];
    CHECK(!Cpu->Enabled);
    Cpu->CpuidCalls++;
    memset(Registers, 0, 4 * sizeof(int));
    if (Leaf == 0)
        Registers[0] = CurrentCpu % 4 == 1 ? 1 : 7;
    else
    {
        CHECK(Leaf == 7 && CurrentCpu % 4 != 1);
        Registers[1] = CurrentCpu % 4 == 0 ? (1 << 10) : 0;
    }
}

VOID MiAmd64TlbInvpcid(VOID)
{
    CHECK(!Cpus[CurrentCpu].Enabled);
    CHECK(CurrentCpu % 4 == 0);
    Cpus[CurrentCpu].Invpcids++;
    FlushAll();
}

VOID MiAmd64TlbInvpcidNonGlobal(VOID)
{
    CHECK(!Cpus[CurrentCpu].Enabled);
    CHECK(CurrentCpu % 4 == 0);
    Cpus[CurrentCpu].NonGlobalInvpcids++;
    FlushNonGlobal();
}

BOOLEAN MiAmd64TlbDisableInterrupts(VOID)
{
    BOOLEAN Previous = Cpus[CurrentCpu].Enabled;
    Cpus[CurrentCpu].Enabled = FALSE;
    return Previous;
}

VOID MiAmd64TlbRestoreInterrupts(BOOLEAN Enabled)
{
    CHECK(!Cpus[CurrentCpu].Enabled);
    Cpus[CurrentCpu].Enabled = Enabled;
}

KIRQL MiAmd64TlbRaiseIrql(VOID)
{
    KIRQL Previous = Cpus[CurrentCpu].Irql;
    if (Previous < 12)
        Cpus[CurrentCpu].Irql = 12;
    return Previous;
}

VOID MiAmd64TlbLowerIrql(KIRQL Previous)
{
    CHECK(Previous <= Cpus[CurrentCpu].Irql);
    Cpus[CurrentCpu].Irql = Previous;
}

VOID MiAmd64TlbPause(VOID)
{
    if (__atomic_load_n(&DelayWait, __ATOMIC_RELAXED))
    {
        __atomic_store_n(&WaitIrqlSeen, Cpus[CurrentCpu].Irql, __ATOMIC_RELAXED);
        __atomic_fetch_add(&DelayPolls, 1, __ATOMIC_RELEASE);
    }
    if (NestDepth != 0 && PreemptHook != NULL)
    {
        __atomic_store_n(&NestedSpinning, 1, __ATOMIC_RELEASE);
        if (!__atomic_load_n(&NestedIpiSent, __ATOMIC_ACQUIRE))
            __atomic_fetch_add(&NestedSpinsBeforeIpi, 1, __ATOMIC_RELAXED);
    }
    sched_yield();
}

BOOLEAN MiAmd64TlbPreemptibleWait(KIRQL Previous)
{
    return Previous < 2 && Cpus[CurrentCpu].Enabled;
}

static ULONG64 NextRandom(VOID)
{
    PreemptSeed ^= PreemptSeed << 13;
    PreemptSeed ^= PreemptSeed >> 7;
    PreemptSeed ^= PreemptSeed << 17;
    return PreemptSeed;
}

VOID MiAmd64TlbLowerForWait(VOID)
{
    TEST_CPU *Cpu = &Cpus[CurrentCpu];
    VOID (*Hook)(VOID) = PreemptHook;

    CHECK(Cpu->Irql >= 2 && Cpu->Enabled);
    Cpu->Irql = 1;
    __atomic_fetch_add(&PreemptibleWaits, 1, __ATOMIC_RELAXED);
    if (Hook != NULL && NestDepth == 0)
    {
        NestDepth++;
        Hook();
        NestDepth--;
    }
    else if (InjectPreemption && NestDepth == 0 && NextRandom() % 4 == 0)
    {
        ULONG Self = CurrentCpu;

        NestDepth++;
        Cpu->Irql = 0;
        MiArchInvalidateTlbRange((PVOID)(ULONG_PTR)(0xffff800000400000ULL + (NextRandom() % 64) * PAGE_SIZE),
                                 PAGE_SIZE, MiTlbAllProcessors);
        CHECK(CurrentCpu == Self && Cpu->Irql == 0 && Cpu->Enabled);
        Cpu->Irql = 1;
        __atomic_fetch_add(&NestedFlushes, 1, __ATOMIC_RELAXED);
        NestDepth--;
    }
}

VOID KiSendMemoryIpi(ULONG Word, ULONG64 Targets)
{
    ULONG Target;
    CHECK(Word < TlbWords);
    CHECK(Word != CurrentCpu / 64 || (Targets & (1ULL << (CurrentCpu % 64))) == 0);
    CHECK((Targets & ~ActiveSet[Word]) == 0);
    if (NestDepth != 0 && PreemptHook != NULL)
        __atomic_store_n(&NestedIpiSent, 1, __ATOMIC_RELEASE);
    __atomic_fetch_add(&Ipis, 1, __ATOMIC_RELAXED);
    while (Targets)
    {
        Target = Word * 64 + (ULONG)__builtin_ctzll(Targets);
        __atomic_fetch_or(&Cpus[Target].Pending[CurrentCpu / 64], 1ULL << (CurrentCpu % 64), __ATOMIC_RELEASE);
        Targets &= Targets - 1;
    }
}

VOID MiAmd64TlbPoll(VOID)
{
    ULONG64 Sources;
    ULONG Word;

    if (WatchdogMode != 0)
    {
        WatchdogPolls++;
        WatchdogTime = WatchdogPolls / 1024 + (WatchdogEpoch ? 100 : 0);
        if (WatchdogMode == 3 && WatchdogPolls == 4000)
            WatchdogEpoch++;
        if (WatchdogMode == 7 && WatchdogPolls == 12000)
        {
            CurrentCpu = 2;
            MiAmd64ProcessTlbRequest(0);
            CurrentCpu = 0;
        }
        if ((WatchdogMode == 2 && WatchdogPolls == 17000) ||
            (WatchdogMode == 3 && WatchdogPolls == 8000) ||
            (WatchdogMode == 4 && WatchdogPolls == 2000) ||
            (WatchdogMode == 5 && WatchdogPolls == 17000) ||
            (WatchdogMode == 6 && WatchdogPolls == 8000) ||
            (WatchdogMode == 8 && WatchdogPolls == 12000))
        {
            if (WatchdogMode == 4)
                WatchdogTime += 100;
            CurrentCpu = 1;
            MiAmd64ProcessTlbRequest(0);
            CurrentCpu = 0;
        }
    }
    for (Word = 0; Word < TlbWords; Word++)
    {
        Sources = __atomic_exchange_n(&Cpus[CurrentCpu].Pending[Word], 0, __ATOMIC_ACQUIRE);
        while (Sources)
        {
            MiAmd64ProcessTlbRequest(Word * 64 + (ULONG)__builtin_ctzll(Sources));
            Sources &= Sources - 1;
        }
    }
}

static VOID SeedCpu(ULONG Cpu)
{
    Cpus[Cpu].Cr3 = 0x12345000;
    Cpus[Cpu].Cr4 = (1ULL << 20) | (1ULL << 21) | (1ULL << 5);
    if (Cpu % 4 == 0 || Cpu % 4 == 2)
        Cpus[Cpu].Cr4 |= 1ULL << 7;
    if (Cpu % 4 == 3)
    {
        Cpus[Cpu].Cr4 |= 1ULL << 17;
        Cpus[Cpu].Cr3 |= 42;
    }
    Cpus[Cpu].Enabled = TRUE;
    Cpus[Cpu].Irql = 0;
}

static VOID LocalCases(VOID)
{
    ULONG CpuIndex, Index;
    for (CpuIndex = 0; CpuIndex < 4; CpuIndex++)
    {
        TEST_CPU *Cpu = &Cpus[CpuIndex];
        ULONG64 Cr4, Cr3, Full, Pages, Cpuid;
        CurrentCpu = CpuIndex;
        ActiveCpus = 1ULL << CpuIndex;
        SeedCpu(CpuIndex);
        Cr4 = Cpu->Cr4;
        Cr3 = Cpu->Cr3;
        for (Index = 0; Index < RTL_NUMBER_OF(Cpu->Pages); Index++)
            Cpu->Pages[Index] = 0xffff800000000000ULL + (Index + 1) * PAGE_SIZE;
        MiArchInvalidateTlbRange((PVOID)(ULONG_PTR)0xffff800000001001ULL, PAGE_SIZE, MiTlbLocal);
        CHECK(Cpu->PageFlushes == 2 && Cpu->FullFlushes == 0);
        CHECK(Cpu->Pages[0] == 0 && Cpu->Pages[1] == 0 && Cpu->Pages[2] != 0);
        CHECK(Cpu->Enabled && Cpu->Irql == 0);
        MiArchInvalidateTlbRange(NULL, 0, MiTlbAllProcessors);
        CHECK(Cpu->PageFlushes == 2 && Cpu->FullFlushes == 0);
        KeFlushEntireTb(FALSE, FALSE);
        for (Index = 0; Index < RTL_NUMBER_OF(Cpu->Pages); Index++)
            CHECK(Cpu->Pages[Index] == 0);
        CHECK(Cpu->Cr4 == Cr4 && Cpu->Cr3 == Cr3);
        CHECK(Cpu->Enabled && Cpu->Irql == 0);
        CHECK(Cpu->Invpcids == (CpuIndex == 0 ? 1u : 0u));
        CHECK(Cpu->Cr3Writes == (CpuIndex == 1 ? 1u : 0u));
        CHECK(Cpu->Cr4Writes == (CpuIndex >= 2 ? 2u : 0u));
        Cpuid = Cpu->CpuidCalls;
        Full = Cpu->FullFlushes;
        Cpu->Enabled = FALSE;
        Cpu->Irql = 15;
        KeFlushCurrentTb();
        CHECK(!Cpu->Enabled && Cpu->Irql == 15);
        CHECK(Cpu->FullFlushes > Full);
        CHECK(Cpu->CpuidCalls == Cpuid);
        CHECK(Cpu->Cr4 == Cr4 && Cpu->Cr3 == Cr3);
        Cpu->Enabled = TRUE;
        Cpu->Irql = 0;
        Pages = Cpu->PageFlushes;
        Full = Cpu->FullFlushes;
        MiArchInvalidateTlbRange((PVOID)(ULONG_PTR)0xffffffffffffffffULL, 2, MiTlbLocal);
        MiArchInvalidateTlbRange((PVOID)(ULONG_PTR)0x7fffffffffffULL, 2, MiTlbLocal);
        MiArchInvalidateTlbRange((PVOID)(ULONG_PTR)0x800000000000ULL, 1, MiTlbLocal);
        MiArchInvalidateTlbRange((PVOID)(ULONG_PTR)0x1000, (SIZE_T)-1, MiTlbLocal);
        CHECK(Cpu->PageFlushes == Pages && Cpu->FullFlushes >= Full + 4);
        Full = Cpu->FullFlushes;
        MiAmd64FlushTargets(~ActiveCpus, 0, 0);
        CHECK(Cpu->FullFlushes == Full);
        MiArchInvalidateTlbRange((PVOID)(ULONG_PTR)0xffff800000001000ULL, 64 * PAGE_SIZE, MiTlbLocal);
        CHECK(Cpu->PageFlushes == Pages + 64 && Cpu->FullFlushes == Full);
        MiArchInvalidateTlbRange((PVOID)(ULONG_PTR)0x1000, 31 * PAGE_SIZE, MiTlbLocal);
        CHECK(Cpu->PageFlushes == Pages + 95 && Cpu->FullFlushes == Full && Cpu->NonGlobalFlushes == 0);
        Cpu->Pages[0] = 0x2000;
        Cpu->Pages[1] = 0xffff800000005000ULL;
        MiArchInvalidateTlbRange((PVOID)(ULONG_PTR)0x1000, 32 * PAGE_SIZE, MiTlbLocal);
        CHECK(Cpu->PageFlushes == Pages + 95 && Cpu->Pages[0] == 0);
        CHECK(Cpu->NonGlobalInvpcids == (CpuIndex == 0 ? 1u : 0u));
        if (CpuIndex == 0 || CpuIndex == 2)
            CHECK(Cpu->NonGlobalFlushes == 1 && Cpu->FullFlushes == Full && Cpu->Pages[1] != 0);
        else
            CHECK(Cpu->NonGlobalFlushes == 0 && Cpu->FullFlushes == Full + (CpuIndex == 1 ? 1u : 2u));
        CHECK(Cpu->Cr4 == Cr4 && Cpu->Enabled && Cpu->Irql == 0);
        Full = Cpu->FullFlushes;
        Cpu->NonGlobalFlushes = 0;
        MiArchInvalidateTlbRange((PVOID)(ULONG_PTR)(MI_AMD64_USER_END - 32 * PAGE_SIZE), 32 * PAGE_SIZE, MiTlbLocal);
        CHECK(Cpu->PageFlushes == Pages + 95);
        CHECK(Cpu->NonGlobalFlushes + Cpu->FullFlushes - Full != 0);
        MiArchInvalidateTlbRange((PVOID)(ULONG_PTR)(MI_AMD64_USER_END - 31 * PAGE_SIZE), 32 * PAGE_SIZE, MiTlbLocal);
        CHECK(Cpu->PageFlushes == Pages + 95);
        Full = Cpu->FullFlushes;
        MiArchInvalidateTlbRange((PVOID)(ULONG_PTR)0xffff800000001000ULL, 65 * PAGE_SIZE, MiTlbLocal);
        CHECK(Cpu->FullFlushes > Full && Cpu->PageFlushes == Pages + 95);
    }
    CHECK(KiTbFlushTimeStamp == 4);
    CHECK(Ipis == 0);
}

static VOID *Worker(PVOID Argument)
{
    ULONG Round, CpuCount = (ULONG)__builtin_popcountll(ActiveCpus);
    TEST_CPU *Cpu;
    ULONG64 Cr3, Cr4;
    CurrentCpu = (ULONG)(ULONG_PTR)Argument;
    PreemptSeed = SmpSeed * 0x9E3779B97F4A7C15ULL + CurrentCpu + 1;
    Cpu = &Cpus[CurrentCpu];
    Cr3 = Cpu->Cr3;
    Cr4 = Cpu->Cr4;
    for (Round = 0; Round < 500; Round++)
    {
        Cpu->Enabled = (Round & 1) != 0;
        Cpu->Irql = Round % 3;
        MiArchInvalidateTlbRange((PVOID)(ULONG_PTR)(0xffff800000000000ULL + Round * PAGE_SIZE),
                                (Round % 7 + 1) * PAGE_SIZE, MiTlbAllProcessors);
        CHECK(Cpu->Enabled == ((Round & 1) != 0) && Cpu->Irql == Round % 3);
        if (Round % 13 == 0)
            KeFlushEntireTb(TRUE, TRUE);
        if (Round % 17 == 0)
            MiAmd64FlushTargets(1ULL << ((CurrentCpu + 1) % CpuCount), 0x12345000, 1);
        MiAmd64TlbPoll();
    }
    __atomic_fetch_add(&Finished, 1, __ATOMIC_RELEASE);
    while (__atomic_load_n(&Finished, __ATOMIC_ACQUIRE) != CpuCount)
    {
        MiAmd64TlbPoll();
        sched_yield();
    }
    MiAmd64TlbPoll();
    CHECK(Cpu->Cr3 == Cr3 && Cpu->Cr4 == Cr4);
    return NULL;
}

static VOID SmpCase(ULONG Count, ULONG64 Seed)
{
    pthread_t Threads[16];
    ULONG64 BeforePages[16], BeforeFull[16];
    ULONG Cpu, Before = KiTbFlushTimeStamp;
    ActiveCpus = (1ULL << Count) - 1;
    Finished = 0;
    SmpSeed = Seed;
    NestedFlushes = 0;
    InjectPreemption = Seed != 0;
    for (Cpu = 0; Cpu < Count; Cpu++)
    {
        SeedCpu(Cpu);
        BeforePages[Cpu] = Cpus[Cpu].PageFlushes;
        BeforeFull[Cpu] = Cpus[Cpu].FullFlushes;
    }
    for (Cpu = 0; Cpu < Count; Cpu++)
        CHECK(pthread_create(&Threads[Cpu], NULL, Worker, (PVOID)(ULONG_PTR)Cpu) == 0);
    for (Cpu = 0; Cpu < Count; Cpu++)
        CHECK(pthread_join(Threads[Cpu], NULL) == 0);
    CHECK((ULONG)KiTbFlushTimeStamp == Before + Count * 39);
    for (Cpu = 0; Cpu < Count; Cpu++)
    {
        ULONG Source;
        ULONG64 Pages = Cpus[Cpu].PageFlushes, Full = Cpus[Cpu].FullFlushes;
        CurrentCpu = Cpu;
        CHECK(Pages == BeforePages[Cpu] + Count * 1994 + 30 + NestedFlushes);
        CHECK(Full == BeforeFull[Cpu] + Count * 39 * (Cpu % 4 >= 2 ? 2 : 1));
        CHECK(Cpus[Cpu].Pending[0] == 0);
        for (Source = 0; Source < Count; Source++)
            if (Source != Cpu)
                MiAmd64ProcessTlbRequest(Source);
        CHECK(Cpus[Cpu].PageFlushes == Pages && Cpus[Cpu].FullFlushes == Full);
    }
    CHECK(Seed == 0 || NestedFlushes != 0);
    InjectPreemption = 0;
}

static VOID *TargetPoller(PVOID Argument)
{
    CurrentCpu = (ULONG)(ULONG_PTR)Argument;
    while (__atomic_load_n(&Finished, __ATOMIC_ACQUIRE) == 0)
    {
        MiAmd64TlbPoll();
        sched_yield();
    }
    MiAmd64TlbPoll();
    return NULL;
}

static VOID TargetCase(VOID)
{
    pthread_t Thread;
    ULONG64 Pages[4], Full[4], Before = Ipis;
    ULONG Cpu;

    ActiveCpus = 0xf;
    Finished = 0;
    for (Cpu = 0; Cpu < 4; Cpu++)
    {
        SeedCpu(Cpu);
        Cpus[Cpu].Pending[0] = 0;
        Pages[Cpu] = Cpus[Cpu].PageFlushes;
        Full[Cpu] = Cpus[Cpu].FullFlushes;
    }
    CHECK(pthread_create(&Thread, NULL, TargetPoller, (PVOID)(ULONG_PTR)2) == 0);
    CurrentCpu = 0;
    MiArchTlbInvalidateProcessors(0x7ff00000ULL, 2, 1ULL << 2);
    CHECK(Ipis == Before + 1);
    CHECK(Cpus[0].PageFlushes == Pages[0] + 2);
    CHECK(Cpus[1].Pending[0] == 0 && Cpus[3].Pending[0] == 0);
    MiArchTlbInvalidateProcessors(0x7ff00000ULL, 0, 1ULL << 2);
    CHECK(Ipis == Before + 1);
    MiArchTlbInvalidateProcessors(0x7ff00000ULL, 1, 1ULL << 0);
    CHECK(Ipis == Before + 1 && Cpus[0].PageFlushes == Pages[0] + 3);
    MiArchTlbInvalidateProcessors(0x7ff00000ULL, 1, 1ULL << 6);
    CHECK(Ipis == Before + 1 && Cpus[0].PageFlushes == Pages[0] + 4);
    __atomic_store_n(&Finished, 1, __ATOMIC_RELEASE);
    CHECK(pthread_join(Thread, NULL) == 0);
    CHECK(Cpus[2].PageFlushes == Pages[2] + 2 && Cpus[2].FullFlushes == Full[2]);
    CHECK(Cpus[1].PageFlushes == Pages[1] && Cpus[1].FullFlushes == Full[1]);
    CHECK(Cpus[3].PageFlushes == Pages[3] && Cpus[3].FullFlushes == Full[3]);
}

static VOID *DelayedFlush(PVOID Argument)
{
    (void)Argument;
    CurrentCpu = 0;
    MiAmd64FlushTargets(2, 0x12345000, 1);
    __atomic_store_n(&DelayReturned, 1, __ATOMIC_RELEASE);
    return NULL;
}

static VOID DelayedTargetCase(VOID)
{
    pthread_t Thread;
    ULONG64 BeforePages;
    int Error;

    ActiveCpus = 3;
    SeedCpu(0);
    SeedCpu(1);
    Cpus[0].Pending[0] = Cpus[1].Pending[0] = 0;
    BeforePages = Cpus[1].PageFlushes;
    DelayPolls = DelayReturned = 0;
    __atomic_store_n(&DelayWait, 1, __ATOMIC_RELEASE);
    Error = pthread_create(&Thread, NULL, DelayedFlush, NULL);
    CHECK(Error == 0);
    if (Error != 0)
    {
        __atomic_store_n(&DelayWait, 0, __ATOMIC_RELEASE);
        return;
    }
    while (__atomic_load_n(&DelayPolls, __ATOMIC_ACQUIRE) < 128 &&
           !__atomic_load_n(&DelayReturned, __ATOMIC_ACQUIRE))
        sched_yield();
    CHECK(!__atomic_load_n(&DelayReturned, __ATOMIC_ACQUIRE));
    CurrentCpu = 1;
    MiAmd64TlbPoll();
    CHECK(pthread_join(Thread, NULL) == 0);
    __atomic_store_n(&DelayWait, 0, __ATOMIC_RELEASE);
    CHECK(Cpus[1].PageFlushes == BeforePages + 1);
    CHECK(DelayReturned == 1);
}

static VOID WatchdogCases(VOID)
{
    ULONG Mode;
    ActiveCpus = 7;
    SeedCpu(0);
    SeedCpu(1);
    SeedCpu(2);
    for (Mode = 1; Mode <= 8; Mode++)
    {
        WatchdogMode = Mode;
        WatchdogPolls = WatchdogBugchecks = WatchdogInjected = WatchdogEpochReads = 0;
        WatchdogTime = WatchdogEpoch = 0;
        WatchdogFrequency = WatchdogNow = WatchdogBaseline = 0;
        Cpus[0].Pending[0] = Cpus[1].Pending[0] = Cpus[2].Pending[0] = 0;
        CurrentCpu = 0;
        if (setjmp(WatchdogJump) == 0)
        {
            MiAmd64FlushTargets(Mode == 7 ? 6 : 2, 0x12345000, 1);
            CHECK(Mode != 1);
        }
        else
        {
            CHECK(Mode == 1);
            CHECK(WatchdogBugchecks == 1);
            CHECK(WatchdogFrequency == 1);
            CHECK(WatchdogNow - WatchdogBaseline >= 10);
            CurrentCpu = 1;
            MiAmd64TlbPoll();
            CHECK(Cpus[0].Irql == 1);
            Cpus[0].Irql = 0;
        }
        if (Mode == 8)
            CHECK(WatchdogEpoch == 1);
        if (Mode == 7)
            CHECK(WatchdogInjected == 1);
        if (Mode != 1)
            CHECK(WatchdogBugchecks == 0);
        WatchdogMode = 0;
    }
}
static KIRQL DelayStartIrql;
static BOOLEAN DelayStartEnabled;

static VOID *DelayedFlushAt(PVOID Argument)
{
    (void)Argument;
    CurrentCpu = 0;
    Cpus[0].Irql = DelayStartIrql;
    Cpus[0].Enabled = DelayStartEnabled;
    MiArchTlbInvalidateProcessors(0x12345000, 1, 2);
    CHECK(Cpus[0].Irql == DelayStartIrql && Cpus[0].Enabled == DelayStartEnabled);
    __atomic_store_n(&DelayReturned, 1, __ATOMIC_RELEASE);
    return NULL;
}

static VOID WaitIrqlCase(KIRQL Start, BOOLEAN Enabled, ULONG Expected)
{
    pthread_t Thread;
    ULONG64 BeforePages;
    ULONG BeforeWaits = PreemptibleWaits;

    ActiveCpus = 3;
    SeedCpu(0);
    SeedCpu(1);
    Cpus[0].Pending[0] = Cpus[1].Pending[0] = 0;
    BeforePages = Cpus[1].PageFlushes;
    DelayPolls = DelayReturned = 0;
    WaitIrqlSeen = 99;
    DelayStartIrql = Start;
    DelayStartEnabled = Enabled;
    __atomic_store_n(&DelayWait, 1, __ATOMIC_RELEASE);
    CHECK(pthread_create(&Thread, NULL, DelayedFlushAt, NULL) == 0);
    while (__atomic_load_n(&DelayPolls, __ATOMIC_ACQUIRE) < 128 &&
           !__atomic_load_n(&DelayReturned, __ATOMIC_ACQUIRE))
        sched_yield();
    CHECK(!__atomic_load_n(&DelayReturned, __ATOMIC_ACQUIRE));
    CHECK(__atomic_load_n(&WaitIrqlSeen, __ATOMIC_RELAXED) == Expected);
    CurrentCpu = 1;
    MiAmd64TlbPoll();
    CHECK(pthread_join(Thread, NULL) == 0);
    __atomic_store_n(&DelayWait, 0, __ATOMIC_RELEASE);
    CHECK(Cpus[1].PageFlushes == BeforePages + 1);
    CHECK(PreemptibleWaits == BeforeWaits + (Expected == 1 ? 1u : 0u));
}

static VOID SameCpuThread(VOID)
{
    CHECK(CurrentCpu == 0 && Cpus[0].Irql == 1 && Cpus[0].Enabled);
    Cpus[0].Irql = 0;
    MiArchTlbInvalidateProcessors(0x7ff10000ULL, 1, 1ULL << 1);
    CHECK(CurrentCpu == 0 && Cpus[0].Irql == 0 && Cpus[0].Enabled);
    CHECK(Cpus[1].Pages[0] == 0 && Cpus[1].Pages[1] == 0 && Cpus[1].Pages[2] != 0);
    if (MigrateWaiter)
    {
        CurrentCpu = 2;
        Cpus[2].Irql = 1;
        Cpus[2].Enabled = TRUE;
    }
    else
    {
        Cpus[0].Irql = 1;
    }
}

static VOID *GatedTargetPoller(PVOID Argument)
{
    CurrentCpu = (ULONG)(ULONG_PTR)Argument;
    while (__atomic_load_n(&ServiceGate, __ATOMIC_ACQUIRE) &&
           !__atomic_load_n(&NestedSpinning, __ATOMIC_ACQUIRE) &&
           __atomic_load_n(&Finished, __ATOMIC_ACQUIRE) == 0)
        sched_yield();
    while (__atomic_load_n(&Finished, __ATOMIC_ACQUIRE) == 0)
    {
        MiAmd64TlbPoll();
        sched_yield();
    }
    MiAmd64TlbPoll();
    return NULL;
}

static VOID *PreemptedWaiter(PVOID Argument)
{
    (void)Argument;
    CurrentCpu = 0;
    MiArchTlbInvalidateProcessors(0x7ff00000ULL, 1, 1ULL << 1);
    CHECK(CurrentCpu == (MigrateWaiter ? 2u : 0u));
    CHECK(Cpus[CurrentCpu].Irql == 0 && Cpus[CurrentCpu].Enabled);
    CHECK(Cpus[0].Irql == 0);
    CHECK(Cpus[1].Pages[0] == 0);
    return NULL;
}

static VOID PreemptedWaiterCase(BOOLEAN Migrate)
{
    pthread_t Waiter, Poller;
    ULONG BeforeWaits = PreemptibleWaits;
    ULONG64 BeforeIpis = Ipis;

    ActiveCpus = 7;
    SeedCpu(0);
    SeedCpu(1);
    SeedCpu(2);
    Cpus[0].Pending[0] = Cpus[1].Pending[0] = Cpus[2].Pending[0] = 0;
    Cpus[1].Pages[0] = 0x7ff00000ULL;
    Cpus[1].Pages[1] = 0x7ff10000ULL;
    Cpus[1].Pages[2] = 0x7ff20000ULL;
    Finished = 0;
    NestedSpinning = NestedSpinsBeforeIpi = NestedIpiSent = 0;
    MigrateWaiter = Migrate;
    ServiceGate = 1;
    PreemptHook = SameCpuThread;
    CHECK(pthread_create(&Poller, NULL, GatedTargetPoller, (PVOID)(ULONG_PTR)1) == 0);
    CHECK(pthread_create(&Waiter, NULL, PreemptedWaiter, NULL) == 0);
    CHECK(pthread_join(Waiter, NULL) == 0);
    __atomic_store_n(&Finished, 1, __ATOMIC_RELEASE);
    CHECK(pthread_join(Poller, NULL) == 0);
    PreemptHook = NULL;
    ServiceGate = 0;
    CHECK(NestedSpinsBeforeIpi != 0);
    CHECK(PreemptibleWaits == BeforeWaits + 2);
    CHECK(Ipis == BeforeIpis + 2);
    CHECK(Cpus[1].Pages[2] == 0x7ff20000ULL);
    CHECK(Cpus[0].Pending[0] == 0 && Cpus[1].Pending[0] == 0 && Cpus[2].Pending[0] == 0);
}

#define WIDE_CPUS 70
#define WIDE_ROUNDS 20

static VOID *WideWorker(PVOID Argument)
{
    ULONG Round;
    CurrentCpu = (ULONG)(ULONG_PTR)Argument;
    for (Round = 0; Round < WIDE_ROUNDS; Round++)
    {
        MiArchInvalidateTlbRange((PVOID)(ULONG_PTR)(0xffff800000000000ULL + Round * PAGE_SIZE), PAGE_SIZE,
                                MiTlbAllProcessors);
        MiAmd64TlbPoll();
    }
    __atomic_fetch_add(&Finished, 1, __ATOMIC_RELEASE);
    while (__atomic_load_n(&Finished, __ATOMIC_ACQUIRE) != WIDE_CPUS)
    {
        MiAmd64TlbPoll();
        sched_yield();
    }
    MiAmd64TlbPoll();
    return NULL;
}

static VOID WideCase(VOID)
{
    pthread_t Threads[WIDE_CPUS];
    ULONG64 Pages[WIDE_CPUS], Before = Ipis;
    ULONG Cpu;

    TlbWords = 2;
    ActiveSet[0] = ~0ULL;
    ActiveSet[1] = (1ULL << (WIDE_CPUS - 64)) - 1;
    Finished = 0;
    for (Cpu = 0; Cpu < WIDE_CPUS; Cpu++)
    {
        SeedCpu(Cpu);
        Cpus[Cpu].Pending[0] = Cpus[Cpu].Pending[1] = 0;
        Pages[Cpu] = Cpus[Cpu].PageFlushes;
    }
    for (Cpu = 0; Cpu < WIDE_CPUS; Cpu++)
        CHECK(pthread_create(&Threads[Cpu], NULL, WideWorker, (PVOID)(ULONG_PTR)Cpu) == 0);
    for (Cpu = 0; Cpu < WIDE_CPUS; Cpu++)
        CHECK(pthread_join(Threads[Cpu], NULL) == 0);
    for (Cpu = 0; Cpu < WIDE_CPUS; Cpu++)
    {
        CurrentCpu = Cpu;
        CHECK(Cpus[Cpu].PageFlushes == Pages[Cpu] + WIDE_CPUS * WIDE_ROUNDS);
        CHECK(Cpus[Cpu].Pending[0] == 0 && Cpus[Cpu].Pending[1] == 0);
    }
    CHECK(Ipis == Before + 2ULL * WIDE_CPUS * WIDE_ROUNDS);

    CurrentCpu = 0;
    Finished = 0;
    for (Cpu = 1; Cpu < WIDE_CPUS; Cpu++)
        CHECK(pthread_create(&Threads[Cpu], NULL, TargetPoller, (PVOID)(ULONG_PTR)Cpu) == 0);
    MiArchTlbInvalidateProcessors(0x7ff00000ULL, 1, 1ULL << 2);
    __atomic_store_n(&Finished, 1, __ATOMIC_RELEASE);
    for (Cpu = 1; Cpu < WIDE_CPUS; Cpu++)
        CHECK(pthread_join(Threads[Cpu], NULL) == 0);
    CHECK(Cpus[0].PageFlushes == Pages[0] + WIDE_CPUS * WIDE_ROUNDS + 1);
    CHECK(Cpus[2].PageFlushes == Pages[2] + WIDE_CPUS * WIDE_ROUNDS + 1);

    TlbWords = 1;
    ActiveSet[1] = 0;
}

int main(void)
{
    ULONG Cpu;

    for (Cpu = 0; Cpu < KE_MAXIMUM_PROCESSORS; Cpu++)
        CHECK(MiAmd64PrepareProcessorTlb(Cpu));
    CHECK(MiAmd64SelfMapSlotAddress(0, 0) == 0xfffff68000000000ULL);
    CHECK(MiAmd64SelfMapSlotAddress(0, 1) == 0xfffff6fb40000000ULL);
    CHECK(MiAmd64SelfMapSlotAddress(0, 2) == 0xfffff6fb7da00000ULL);
    CHECK(MiAmd64SelfMapSlotAddress(0, 3) == 0xfffff6fb7dbed000ULL);
    LocalCases();
    TargetCase();
    DelayedTargetCase();
    WatchdogCases();
    WaitIrqlCase(0, TRUE, 1);
    WaitIrqlCase(1, TRUE, 1);
    WaitIrqlCase(2, TRUE, 12);
    WaitIrqlCase(0, FALSE, 12);
    PreemptedWaiterCase(FALSE);
    PreemptedWaiterCase(TRUE);
    SmpCase(2, 0);
    SmpCase(4, 0);
    SmpCase(8, 0);
    {
        ULONG64 Seed;
        for (Seed = 1; Seed <= 8; Seed++)
        {
            SmpCase(4, Seed);
            SmpCase(8, Seed);
        }
    }
    WideCase();
    printf("AMD64 TLB: %u checks, %u failures, %llu IPI batches\n", Checks, Failures, Ipis);
    return Failures != 0;
}
