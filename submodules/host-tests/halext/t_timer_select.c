/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin how the ARM HAL picks its system timer: a registered one, else the generic timer, else a named bugcheck
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "gic_internal.h"
#include "halarch.h"
#include <setjmp.h>

/* The identification register of a processor without the generic timer */
static ULONG IdReads;
static BOOLEAN HasGenericTimer;
#undef HalpArchHasGenericTimer
#define HalpArchHasGenericTimer() (++IdReads, HasGenericTimer)
#include "ntos/hal/armcommon/timer.c"
#include <hostrt.h>

HALP_ARM64_GTDT_INFO HalpArm64GtdtInfo;
const HAL_ARM64_INTERRUPT_CONTROLLER *HalpArm64InterruptController;

static ULONG Cp15c14;
static LONG64 *Register(int Name)
{
    static LONG64 Values[4];

    switch (Name)
    {
        case ARM64_SR_CNTFRQ_EL0: return &Values[0];
        case ARM64_SR_CNTVCT_EL0: return &Values[1];
        case ARM64_SR_CNTV_CTL_EL0: return &Values[2];
        case ARM64_SR_CNTV_CVAL_EL0: return &Values[3];
    }
    HostFail("system register %#x", Name);
    return NULL;
}
/* The counter may be read ahead of the code before it, unless an instruction barrier comes first */
static BOOLEAN Synchronized;
static ULONG EarlyCounterReads;
VOID __isb(unsigned int Type) { Synchronized = TRUE; }
LONG64 _ReadStatusReg(int Name)
{
    ++Cp15c14;
    if (Name == ARM64_SR_CNTVCT_EL0)
    {
        EarlyCounterReads += !Synchronized;
        Synchronized = FALSE;
    }
    return *Register(Name);
}
VOID _WriteStatusReg(int Name, LONG64 Value) { ++Cp15c14; *Register(Name) = Value; }

static jmp_buf BugCheckJump;
static ULONG BugCheckCode, BugCheckParameter1;
DECLSPEC_NORETURN VOID NTAPI KeBugCheckEx(ULONG Code, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3, ULONG_PTR P4)
{
    BugCheckCode = Code;
    BugCheckParameter1 = (ULONG)P1;
    longjmp(BugCheckJump, 1);
}

static ULONG64 Frequency(VOID) { return 1000000; }
static ULONG64 Counter(VOID) { return 42; }
static BOOLEAN Start(ULONG Number, PULONG Vector) { *Vector = 32 + Number; return TRUE; }
static VOID Deadline(ULONG64 Value) { }
static BOOLEAN Acknowledge(VOID) { return TRUE; }
static int Mapped;
static BOOLEAN Map(VOID) { ++Mapped; return TRUE; }
static const HAL_ARM64_INTERRUPT_CONTROLLER Controller;
static const HAL_ARM64_TIMER Board = { "board", Frequency, Counter, Start, Deadline, Acknowledge, Map };
static const HAL_ARM64_TIMER Other = { "other", Frequency, Counter, Start, Deadline, Acknowledge, NULL };
static const HAL_ARM64_TIMER Incomplete = { "incomplete", Frequency, NULL, Start, Deadline, Acknowledge, NULL };

static ULONG ClockVector(const HAL_ARM64_TIMER *Timer, ULONG FirmwareInterrupt)
{
    ULONG Vector = 0;

    HalpArm64GtdtInfo.Present = TRUE;
    HalpArm64GtdtInfo.VirtualTimerInterrupt = FirmwareInterrupt;
    HOST_CHECK(Timer->StartClock(0, &Vector));
    return Vector;
}

static void Reset(int Generic)
{
    HalpArm64Timer = NULL;
    HasGenericTimer = Generic;
    Cp15c14 = IdReads = 0;
    BugCheckCode = BugCheckParameter1 = 0;
    Mapped = 0;
}

int main(void)
{
    const HAL_ARM64_TIMER *Timer;
    ULONG Vector;

    /* No generic timer and nothing registered: a named bugcheck, and CP15 c14 is never touched. */
    Reset(0);
    if (!setjmp(BugCheckJump))
    {
        HalArm64GetTimer();
        HOST_CHECK_MSG(FALSE, "no bugcheck");
    }
    HOST_CHECK(BugCheckCode == HAL_INITIALIZATION_FAILED && BugCheckParameter1 == HAL_ARM64_BUGCHECK_NO_TIMER);
    HOST_CHECK(Cp15c14 == 0 && HalpArm64Timer == NULL);
    HOST_CHECK(HalpArm64TimerPhase1MapRuntimeMmio() && Cp15c14 == 0);

    /* A registered timer serves every request, without consulting ID_PFR1 or CP15 c14. */
    Reset(0);
    HOST_CHECK(HalpArm64RegisterTimer(&Board) == STATUS_SUCCESS);
    Timer = HalArm64GetTimer();
    HOST_CHECK(Timer == &Board && Timer->ReadCounter() == 42 && Timer->QueryFrequency() == 1000000);
    HOST_CHECK(Timer->StartClock(2, &Vector) && Vector == 34);
    HOST_CHECK(IdReads == 0 && Cp15c14 == 0);
    HOST_CHECK(HalpArm64TimerPhase1MapRuntimeMmio() && Mapped == 1);
    HOST_CHECK(HalpArm64RegisterTimer(&Other) == STATUS_TOO_LATE && HalArm64GetTimer() == &Board);

    /* Incomplete timers are refused and leave the choice open. */
    Reset(0);
    HOST_CHECK(HalpArm64RegisterTimer(&Incomplete) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(HalpArm64RegisterTimer(NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(HalpArm64Timer == NULL);

    /* With the generic timer present, the first request hands it out for good: a later registration is too late. */
    Reset(1);
    *Register(ARM64_SR_CNTFRQ_EL0) = 62500000;
    *Register(ARM64_SR_CNTVCT_EL0) = 1234;
    Timer = HalArm64GetTimer();
    HOST_CHECK(Timer != &Board && Timer->QueryFrequency() == 62500000 && Timer->ReadCounter() == 1234);
    HOST_CHECK(Timer->ReadCounter() == 1234 && EarlyCounterReads == 0);
    HOST_CHECK(Timer->StartClock(1, &Vector) && Vector == 27);
    Timer->SetClockDeadline(5000);
    HOST_CHECK(*Register(ARM64_SR_CNTV_CVAL_EL0) == 5000 && *Register(ARM64_SR_CNTV_CTL_EL0) == 1 && !Timer->AcknowledgeClock());
    *Register(ARM64_SR_CNTV_CTL_EL0) |= 4;
    HOST_CHECK(Timer->AcknowledgeClock());
    HOST_CHECK(HalpArm64RegisterTimer(&Board) == STATUS_TOO_LATE && HalArm64GetTimer() == Timer);
    HOST_CHECK(HalpArm64TimerPhase1MapRuntimeMmio() && Mapped == 0);

    /* The GTDT names the interrupt of the virtual timer; anything but a PPI there leaves the usual one. */
    HOST_CHECK(ClockVector(Timer, 20) == 20 && ClockVector(Timer, 16) == 16 && ClockVector(Timer, 31) == 31);
    HOST_CHECK(ClockVector(Timer, 0) == 27 && ClockVector(Timer, 15) == 27 && ClockVector(Timer, 32) == 27);
    /* A controller of an extension presents the timer as INTID 27, whatever the firmware says. */
    HalpArm64InterruptController = &Controller;
    HOST_CHECK(ClockVector(Timer, 20) == 27);
    return HOST_CHECK_DONE();
}
