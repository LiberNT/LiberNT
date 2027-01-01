/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A RISC-V clock interrupt after the idle wait finds the clock running and charges only a due deadline
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#include "hal/halriscv64/halp.h"

/* The clock interrupt reads the maximum between adding the period and taking the maximum off: hart 0 runs there */
static ULONG MaximumIncrement(VOID);
#undef RISCV_HAL_MAXIMUM_INCREMENT
#define RISCV_HAL_MAXIMUM_INCREMENT MaximumIncrement()

#include <hostasmsource.h>
#include "hal/halriscv64/clock.c"
#include "ntos/ke/riscv64/thrdini.c"
#include <hostasmsourceend.h>
#include <hostrt.h>
#include <setjmp.h>

#define HARTS 2
#define CHECK HOST_CHECK_MSG

ULONG HalpRiscvCurrentTimeIncrement;
ULONG64 HalpRiscvTimebaseFrequency = 10000000;
KAFFINITY KiIdleSummary[KE_MAXIMUM_GROUPS];

static __attribute__((aligned(PAGE_SIZE))) KIPCR Pcrs[HARTS];
static ETHREAD Idle[HARTS];
static EPROCESS IdleProcess;
static KSCHEDULER_SUBNODE SubNode;
static jmp_buf Leave;
static ULONG Hart, Sleeper, Passes, SystemTicks, RunTicks, IdleTicks, Interrupts;
static ULONG64 HostTime, SleepTicks, Programmed;
static ULONG ElapsedBefore;
static BOOLEAN PendingAtWake, TimerPending, InInterrupt, QueryArmed, QueryAsleep, DeadlineArrives;

static VOID UseHart(ULONG Number)
{
    Hart = Number;
    HostUseProcessorBlock(&Pcrs[Number]);
}

ULONG64 HalpRiscvReadTime(VOID) { return HostTime; }
VOID HalpRiscvSyncProfileCounters(VOID) { }
RISCV_SBI_RETURN HalpRiscvSetTimer(ULONG64 Deadline)
{
    RISCV_SBI_RETURN Result = { 0, 0 };

    Programmed = Deadline;
    return Result;
}
VOID FASTCALL KeUpdateSystemTime(PKTRAP_FRAME Frame, ULONG Increment, KIRQL Irql) { (void)Frame; (void)Increment; (void)Irql; SystemTicks++; }
VOID NTAPI KeUpdateRunTime(PKTRAP_FRAME Frame, KIRQL Irql) { (void)Frame; (void)Irql; RunTicks++; }
VOID NTAPI KiUpdateIdleRunTime(PKTRAP_FRAME Frame, ULONG Ticks) { HOST_CHECK(Frame->Sstatus == RISCV_SSTATUS_SPP); IdleTicks += Ticks; }

VOID NTAPI KeAcquireSpinLockAtDpcLevel(PKSPIN_LOCK Lock)
{
    CHECK(*Lock == 0, "hart %u waits for a lock that hart %u holds", Hart, (ULONG)*Lock - 1);
    *Lock = Hart + 1;
}
VOID NTAPI KeReleaseSpinLockFromDpcLevel(PKSPIN_LOCK Lock)
{
    CHECK(*Lock == Hart + 1, "hart %u releases a lock it does not hold", Hart);
    *Lock = 0;
}

PKTHREAD NTAPI KiIdleSchedule(PKPRCB Prcb)
{
    if (++Passes == 2)
        longjmp(Leave, 1);
    return Prcb->IdleThread;
}

static VOID QueryFromHart0(VOID)
{
    BOOLEAN Masked = HostInterruptsMasked;
    ULONG Current = Hart;

    HostInterruptsMasked = FALSE;
    UseHart(0);
    KiRiscvRefreshProcessorRunTime(&Pcrs[1].Prcb);
    HOST_CHECK(!HostInterruptsMasked);
    UseHart(Current);
    HostInterruptsMasked = Masked;
}

static ULONG MaximumIncrement(VOID)
{
    if (InInterrupt && QueryArmed && HalpRiscvClocks[Hart].RunTimeElapsed != ElapsedBefore)
    {
        QueryArmed = FALSE;
        QueryFromHart0();
    }
    return 156250;
}

VOID _enable(VOID)
{
    static KTRAP_FRAME Frame;
    ULONG64 Deadline;

    HostInterruptsMasked = FALSE;
    if (!TimerPending || Hart != Sleeper)
        return;
    HostInterruptsMasked = TRUE;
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
    HostInterruptsMasked = FALSE;
}

VOID HostInstruction(const char *Text)
{
    if (strstr(Text, "wfi") == NULL)
        return;
    HOST_CHECK(HostInterruptsMasked);
    HOST_CHECK(SubNode.IdleCpuSet == Pcrs[Hart].Prcb.SetMember);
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
    memset(&SubNode, 0, sizeof(SubNode));
    IdleProcess.Pcb.KernelTime = 0;
    HostInterruptsMasked = FALSE;
    KiRiscvIdlePollMicroseconds = 0;
    for (i = 0; i < HARTS; i++)
    {
        Pcrs[i].Prcb.Number = i;
        Pcrs[i].Prcb.SetMember = 1LL << i;
        Pcrs[i].Prcb.CurrentThread = Pcrs[i].Prcb.IdleThread = &Idle[i].Tcb;
        Pcrs[i].Prcb.SchedulerSubNode = &SubNode;
        Pcrs[i].InterruptEnable = TRUE;
        Pcrs[i].CurrentIrql = DISPATCH_LEVEL;
        Idle[i].Tcb.Process = &IdleProcess.Pcb;
    }
    Passes = SystemTicks = RunTicks = IdleTicks = Interrupts = 0;
    HostTime = 1000;
    Sleeper = Number;
    UseHart(Number);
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
    HOST_CHECK(SubNode.IdleCpuSet == 0);
    CHECK(!TimerPending && Interrupts == Pending, "%u clock interrupts taken", Interrupts);
    CHECK(!QueryArmed, "hart 0 did not query during the clock interrupt");
    CHECK(!HalpRiscvClocks[Number].Suspended, "the clock stays suspended");
    CHECK((LONG64)(HalpRiscvClocks[Number].Deadline - HostTime) > 0, "the next deadline has passed");
    CHECK(HalpRiscvClocks[Number].RunTimeElapsed < 156250, "%u left", HalpRiscvClocks[Number].RunTimeElapsed);
    HOST_CHECK(Idle[Number].Tcb.KernelTime == Pcrs[Number].Prcb.KernelTime);
    HOST_CHECK((ULONG)IdleProcess.Pcb.KernelTime == Pcrs[Number].Prcb.KernelTime);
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

    return HOST_CHECK_DONE();
}
