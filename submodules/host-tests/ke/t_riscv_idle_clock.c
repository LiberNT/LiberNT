/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A RISC-V clock interrupt after the idle wait finds the clock running and charges only a due deadline
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef void VOID;
typedef unsigned char BOOLEAN, KIRQL;
typedef uint32_t ULONG;
typedef int32_t LONG;
typedef int64_t LONG64, *PLONG64;
typedef uint64_t ULONG64;
typedef uintptr_t ULONG_PTR;
typedef volatile LONG *PLONG;
typedef ULONG KSPIN_LOCK;
typedef enum { ProfileTime } KPROFILE_SOURCE;
typedef struct { LONG64 Error, Value; } RISCV_SBI_RETURN;

#define TRUE 1
#define FALSE 0
#define MAXULONG 0xFFFFFFFFu
#define MAXIMUM_PROCESSORS 2
#define DISPATCH_LEVEL 2
#define APC_LEVEL 1
#define PROFILE_LEVEL 27
#define RISCV_SSTATUS_SPP 0x100
#define HAL_INITIALIZATION_FAILED 0x5C
#define KI_RISCV_FENCE_SLEEPING 1
#define KI_RISCV_FENCE_TLB 2
#define KI_RISCV_FENCE_ICACHE 4
#define NTAPI
#define FORCEINLINE static inline
#define DECLSPEC_NORETURN
#define _In_
#define _Inout_
#define min(a, b) ((a) < (b) ? (a) : (b))

typedef enum { Standby, Running } KTHREAD_STATE;
typedef struct { LONG KernelTime; } KPROCESS, *PKPROCESS;
typedef struct { PKPROCESS Process; ULONG KernelTime; KTHREAD_STATE State; } KTHREAD, *PKTHREAD;
typedef struct
{
    ULONG Number;
    PKTHREAD CurrentThread, NextThread, IdleThread;
    ULONG KernelTime;
    BOOLEAN Sleeping, TimerRequest;
    LONG64 SetMember;
    struct { ULONG DpcQueueDepth; } DpcData[1];
    struct { void *Next; } DeferredReadyListHead;
    void *DpcStack;
} KPRCB, *PKPRCB;
typedef struct { KPRCB Prcb; BOOLEAN InterruptEnable; LONG FenceState; } KPCR, *PKPCR;
typedef struct { ULONG_PTR Sstatus; struct { ULONG_PTR Pc; } Context; KIRQL PreviousIrql; } KTRAP_FRAME, *PKTRAP_FRAME;

static KPCR Pcrs[MAXIMUM_PROCESSORS];
static KTHREAD Idle[MAXIMUM_PROCESSORS];
static KPROCESS IdleProcess;
static KSPIN_LOCK KiRiscvIdleAccountingLock[MAXIMUM_PROCESSORS];
static LONG64 KiIdleSummary[1];
static jmp_buf Leave;
static ULONG Hart, Passes, SystemTicks, RunTicks, IdleTicks, Interrupts, Failures, Checks;
static ULONG64 HostTime, SleepTicks, Programmed;
static ULONG ElapsedBefore;
static BOOLEAN PendingAtWake, TimerPending, InInterrupt, QueryArmed, QueryAsleep, DeadlineArrives;
static ULONG HalpRiscvCurrentTimeIncrement, HalpRiscvTimebaseFrequency = 10000000;

#define CHECK(Condition, ...) \
    do { Checks++; if (!(Condition)) { Failures++; printf("%s:%d: %s: ", __FILE__, __LINE__, #Condition); \
         printf(__VA_ARGS__); printf("\n"); } } while (0)
#define ASSERT(Condition) CHECK(Condition, "assertion of the kernel")

static ULONG MaximumIncrement(VOID);
#define RISCV_HAL_MAXIMUM_INCREMENT MaximumIncrement()

#define KeGetPcr() (&Pcrs[Hart])
#define KeGetCurrentPrcb() (&Pcrs[Hart].Prcb)
#define KeGetCurrentProcessorNumber() Hart
#define KeGetCurrentIrql() DISPATCH_LEVEL
#define KeRaiseIrql(New, Old) (*(Old) = DISPATCH_LEVEL)
#define KeLowerIrql(Irql) ((VOID)(Irql))
#define KfLowerIrql(Irql) ((VOID)(Irql))
#define KeDisableInterrupts() TRUE
#define KeRestoreInterrupts(Enabled) ((VOID)(Enabled))
#define KeMemoryBarrier() ((VOID)0)
#define YieldProcessor() ((VOID)0)
#define InterlockedOr(Target, Value) (*(Target) |= (Value))
#define InterlockedExchange(Target, Value) __atomic_exchange_n(Target, Value, __ATOMIC_SEQ_CST)
#define InterlockedExchangeAdd(Target, Value) __atomic_fetch_add(Target, Value, __ATOMIC_SEQ_CST)
#define InterlockedOr64(Target, Value) (*(Target) |= (Value))
#define InterlockedAnd64(Target, Value) (*(Target) &= (Value))
#define _ReturnAddress() __builtin_return_address(0)
#define KeBugCheckEx(...) CHECK(0, "bug check")
#define HalpRiscvReadTime() HostTime
#define HalpRiscvSyncProfileCounters() ((VOID)0)
#define KeProfileInterruptWithSource(Frame, Source) ((VOID)(Frame))
#define KiIsDpcInterruptRequested(Prcb) FALSE
#define HalClearSoftwareInterrupt(Irql) ((VOID)0)
#define KiRetireDpcListInDpcStack(Prcb, Stack) ((VOID)0)
#define KiIdleSchedule(Prcb) ((Prcb)->IdleThread)
#define KiReleasePrcbLock(Prcb) ((VOID)0)
#define KiWaitForThreadSwapOut(Thread) ((VOID)0)
#define KiSwapContext(Irql, Thread) ((VOID)(Thread))
#define KiRiscvIdlePoll(Pcr, Prcb) FALSE
#define KiRiscvIdleWorkPending(Prcb) FALSE
#define KiRiscvEnterIdleSubNode(Prcb) ((VOID)0)
#define KiRiscvLeaveIdleSubNode(Prcb) ((VOID)0)
#define KeUpdateSystemTime(Frame, Increment, Irql) ((VOID)(Frame), SystemTicks++)
#define KeUpdateRunTime(Frame, Irql) ((VOID)(Frame), RunTicks++)
#define KiUpdateIdleRunTime(Frame, Ticks) ((VOID)(Frame), IdleTicks += (Ticks))

static RISCV_SBI_RETURN HalpRiscvSetTimer(ULONG64 Deadline)
{
    RISCV_SBI_RETURN Result = { 0, 0 };

    Programmed = Deadline;
    return Result;
}

static VOID KeAcquireSpinLockAtDpcLevel(KSPIN_LOCK *Lock)
{
    CHECK(*Lock == 0, "hart %u waits for a lock that hart %u holds", Hart, *Lock - 1);
    *Lock = Hart + 1;
}

static VOID KeReleaseSpinLockFromDpcLevel(KSPIN_LOCK *Lock)
{
    CHECK(*Lock == Hart + 1, "hart %u releases a lock it does not hold", Hart);
    *Lock = 0;
}

static VOID KiAcquirePrcbLock(PKPRCB Prcb)
{
    (VOID)Prcb;
    if (++Passes == 2)
        longjmp(Leave, 1);
}

static VOID _enable(VOID);
static VOID _disable(VOID) { }
static VOID Instruction(const char *Text);
#define __asm__
#define __volatile__(...) Instruction(#__VA_ARGS__)
#include "riscv_clock.h"
#include "riscv_idle.h"
#undef __asm__
#undef __volatile__

static VOID QueryFromHart0(VOID)
{
    ULONG Current = Hart;

    Hart = 0;
    KiRiscvRefreshProcessorRunTime(&Pcrs[1].Prcb);
    Hart = Current;
}

/* The clock interrupt reads the maximum between adding the period and taking the maximum off: hart 0 runs there */
static ULONG MaximumIncrement(VOID)
{
    if (InInterrupt && QueryArmed && HalpRiscvClocks[Hart].RunTimeElapsed != ElapsedBefore)
    {
        QueryArmed = FALSE;
        QueryFromHart0();
    }
    return 156250;
}

static VOID _enable(VOID)
{
    KTRAP_FRAME Frame = { 0 };
    ULONG64 Deadline;

    if (!TimerPending)
        return;
    TimerPending = FALSE;
    Interrupts++;
    CHECK(!HalpRiscvClocks[Hart].Suspended, "hart %u takes a clock interrupt with its clock suspended", Hart);
    Deadline = HalpRiscvClocks[Hart].Deadline;
    if (DeadlineArrives)
        HostTime = Deadline;
    ElapsedBefore = HalpRiscvClocks[Hart].RunTimeElapsed;
    Programmed = 0;
    InInterrupt = TRUE;
    HalpRiscvClockInterrupt(&Frame);
    InInterrupt = FALSE;
    if (DeadlineArrives)
        Deadline += HalpRiscvClocks[Hart].Period;
    CHECK(HalpRiscvClocks[Hart].Deadline == Deadline, "the interrupt of hart %u sets the deadline %lld ticks off", Hart,
          (long long)(HalpRiscvClocks[Hart].Deadline - Deadline));
    CHECK(Programmed == Deadline, "the interrupt of hart %u programs %llu instead of %llu", Hart,
          (unsigned long long)Programmed, (unsigned long long)Deadline);
}

static VOID Instruction(const char *Text)
{
    if (strstr(Text, "wfi") == NULL)
        return;
    HostTime += SleepTicks;
    TimerPending = PendingAtWake;
    if (QueryAsleep)
        QueryFromHart0();
}

typedef enum { NoInterrupt, StaleInterrupt, DueInterrupt } INTERRUPT_KIND;

/* One sleep of a hart. STIP may stay set after stimecmp moved (privileged specification): the stale interrupt */
static ULONG Sleep(ULONG Number, ULONG Increment, ULONG Periods, INTERRUPT_KIND Kind, BOOLEAN QueryInInterrupt,
                   BOOLEAN QueryInSleep)
{
    BOOLEAN Pending = Kind != NoInterrupt;
    ULONG i;

    memset(Pcrs, 0, sizeof(Pcrs));
    memset(Idle, 0, sizeof(Idle));
    memset(HalpRiscvClocks, 0, sizeof(HalpRiscvClocks));
    memset(KiRiscvIdleAccountingLock, 0, sizeof(KiRiscvIdleAccountingLock));
    IdleProcess.KernelTime = 0;
    for (i = 0; i < MAXIMUM_PROCESSORS; i++)
    {
        Pcrs[i].Prcb.Number = i;
        Pcrs[i].Prcb.SetMember = 1LL << i;
        Pcrs[i].Prcb.CurrentThread = Pcrs[i].Prcb.IdleThread = &Idle[i];
        Pcrs[i].InterruptEnable = TRUE;
        Idle[i].Process = &IdleProcess;
    }
    Passes = SystemTicks = RunTicks = IdleTicks = Interrupts = 0;
    HostTime = 1000;
    Hart = Number;
    HalpRiscvCurrentTimeIncrement = Increment;
    HalpRiscvStartClock();
    SleepTicks = (ULONG64)Periods * HalpRiscvClocks[Number].Period;
    TimerPending = FALSE;
    PendingAtWake = Pending;
    DeadlineArrives = Kind == DueInterrupt;
    QueryArmed = QueryInInterrupt;
    QueryAsleep = QueryInSleep;
    if (setjmp(Leave) == 0)
        KiIdleLoop();
    CHECK(!TimerPending && Interrupts == Pending, "%u clock interrupts taken", Interrupts);
    CHECK(!QueryArmed, "hart 0 did not query during the clock interrupt");
    CHECK(!HalpRiscvClocks[Number].Suspended, "the clock stays suspended");
    CHECK((LONG64)(HalpRiscvClocks[Number].Deadline - HostTime) > 0, "the next deadline has passed");
    CHECK(HalpRiscvClocks[Number].RunTimeElapsed < 156250, "%u left", HalpRiscvClocks[Number].RunTimeElapsed);
    return RunTicks + IdleTicks + Pcrs[Number].Prcb.KernelTime;
}

int main(void)
{
    ULONG Ticks;

    Ticks = Sleep(1, 156250, 0, DueInterrupt, TRUE, FALSE);
    CHECK(Ticks == 1, "an arrived deadline charged %u ticks", Ticks);
    Ticks = Sleep(1, 156250, 0, StaleInterrupt, FALSE, FALSE);
    CHECK(Ticks == 0, "a stale interrupt charged %u ticks", Ticks);
    Ticks = Sleep(1, 156250, 100, NoInterrupt, FALSE, FALSE);
    CHECK(Ticks == 100, "100 slept periods charged %u ticks", Ticks);
    Ticks = Sleep(1, 156250, 100, NoInterrupt, FALSE, TRUE);
    CHECK(Ticks == 100 && IdleTicks == 0, "a query during 100 slept periods charged %u ticks, the hart %u", Ticks,
          IdleTicks);
    Ticks = Sleep(1, 156250, 100, StaleInterrupt, FALSE, FALSE);
    CHECK(Ticks == 100, "100 slept periods and a stale interrupt charged %u ticks", Ticks);
    Ticks = Sleep(1, 156250, 100, DueInterrupt, TRUE, FALSE);
    CHECK(Ticks == 101, "100 slept periods and an arrived deadline charged %u ticks", Ticks);
    Ticks = Sleep(1, 10000, 1000, DueInterrupt, TRUE, FALSE);
    CHECK(Ticks == 1001 * 10000 / 156250, "1001 short periods charged %u ticks", Ticks);
    Sleep(0, 156250, 0, DueInterrupt, FALSE, FALSE);
    CHECK(SystemTicks == 1 && IdleTicks == 0, "an arrived deadline charged hart 0 %u ticks", SystemTicks);
    Sleep(0, 156250, 0, StaleInterrupt, FALSE, FALSE);
    CHECK(SystemTicks == 0 && IdleTicks == 0, "a stale interrupt charged hart 0 %u ticks", SystemTicks);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
