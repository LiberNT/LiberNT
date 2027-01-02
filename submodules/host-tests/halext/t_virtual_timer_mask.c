/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin that a disabled or deferred virtual timer interrupt is also masked at the timer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "gic_internal.h"
#include "halarch.h"

static BOOLEAN HasGenericTimer = TRUE;
#undef HalpArchHasGenericTimer
#define HalpArchHasGenericTimer() (HasGenericTimer)
#include "ntos/hal/armcommon/gic/gic_common.c"
#include "ntos/hal/armcommon/halarm64.c"
#include "ntos/hal/armcommon/timer.c"
#include <hostrt.h>

#define VIRTUAL_TIMER  27
#define PHYSICAL_TIMER 30
#define TIMER_ENABLE   1
#define TIMER_IMASK    2

static ULONG Redistributor[0x20000 / sizeof(ULONG)];
static LONG64 TimerControl, Daif;
static ULONG TimerAccesses, Ended;

LONG64 _ReadStatusReg(int Name)
{
    switch (Name)
    {
        case ARM64_SR_DAIF: return Daif;
        case ARM64_SR_CNTV_CTL_EL0: TimerAccesses++; return TimerControl;
    }
    HostFail("read of system register %#x", Name);
    return 0;
}

VOID _WriteStatusReg(int Name, LONG64 Value)
{
    switch (Name)
    {
        case ARM64_SR_DAIF: Daif = Value; return;
        case ARM64_SR_CNTV_CTL_EL0: TimerAccesses++; TimerControl = Value; return;
        case ARM64_SR_ICC_PMR_EL1: return;
    }
    HostFail("write of system register %#x", Name);
}

const HAL_ARM64_INTERRUPT_CONTROLLER *HalpArm64InterruptController;
HALP_ARM64_GTDT_INFO HalpArm64GtdtInfo;
#undef KeGetCurrentProcessorNumber
ULONG NTAPI KeGetCurrentProcessorNumber(VOID) { return 0; }
VOID HalpGicv3EndInterrupt(ULONG IntId) { (void)IntId; Ended++; }
BOOLEAN HalpArm64IsNmiSource(ULONG IntId) { (void)IntId; return FALSE; }
BOOLEAN HalpSecondaryIsIntId(ULONG IntId) { (void)IntId; return FALSE; }

/* Apple's hypervisor signals the virtual timer whenever its output is high, whatever the enable bit says */
static BOOLEAN Signalled(VOID)
{
    return (TimerControl & (TIMER_ENABLE | TIMER_IMASK)) == TIMER_ENABLE;
}

ULONG NTAPI HalpArm64TranslateGsiToIntId(ULONG Gsi, PUCHAR Polarity, PUCHAR TriggerMode)
{
    *Polarity = *TriggerMode = 0;
    return Gsi;
}

static KIRQL VectorIrql(ULONG IntId)
{
    KAFFINITY Affinity;
    KIRQL Irql;

    HOST_CHECK(HalpGetRootInterruptVector(IntId, IntId, &Irql, &Affinity) == IntId && Affinity == 1);
    return Irql;
}

static BOOLEAN Take(ULONG IntId)
{
    KIRQL OldIrql;

    return HalBeginSystemInterrupt(CLOCK_LEVEL, IntId, &OldIrql);
}

/* Only the virtual timer is disabled again when it arrives while it is already deferred */
static ULONG DisabledAgain(ULONG IntId)
{
    volatile ULONG *Disable = HalpMmio(HalpGicrSgiBase(0), GICR_ICENABLER0);
    ULONG Written;

    HOST_CHECK(HalEnableSystemInterrupt(IntId, CLOCK_LEVEL, LevelSensitive));
    HostIrql = CLOCK_LEVEL;
    *Disable = 0;
    HOST_CHECK(!Take(IntId) && *Disable == 1u << IntId);
    *Disable = 0;
    HOST_CHECK(!Take(IntId));
    Written = *Disable;
    HostIrql = PASSIVE_LEVEL;
    HalSetGicPriorityMask(PASSIVE_LEVEL);
    HalDisableSystemInterrupt(IntId, CLOCK_LEVEL);
    return Written;
}

int main(void)
{
    HalpGicUseSysRegs = TRUE;
    HalpGicrCpuBase[0] = (ULONG_PTR)Redistributor;

    HOST_CHECK(HalEnableSystemInterrupt(VIRTUAL_TIMER, CLOCK_LEVEL, LevelSensitive));
    TimerControl = TIMER_ENABLE;
    HOST_CHECK(Signalled());

    HostIrql = CLOCK_LEVEL;
    HOST_CHECK(!Take(VIRTUAL_TIMER));
    HOST_CHECK(Ended == 1 && !Signalled());

    /* KiArm64StartLocalTimer writes the whole control register, also while the interrupt is deferred */
    TimerControl = TIMER_ENABLE;
    HOST_CHECK(!Take(VIRTUAL_TIMER));
    HOST_CHECK(Ended == 2 && !Signalled());

    HalSetGicPriorityMask(CLOCK_LEVEL);
    HOST_CHECK(!Signalled());
    HostIrql = PASSIVE_LEVEL;
    HalSetGicPriorityMask(PASSIVE_LEVEL);
    HOST_CHECK(Signalled());

    HalDisableSystemInterrupt(VIRTUAL_TIMER, CLOCK_LEVEL);
    HOST_CHECK(!Signalled() && (TimerControl & TIMER_ENABLE));
    HOST_CHECK(HalEnableSystemInterrupt(VIRTUAL_TIMER, CLOCK_LEVEL, LevelSensitive));
    HOST_CHECK(Signalled());

    /* A timer that is off stays off */
    TimerControl = 0;
    HalDisableSystemInterrupt(VIRTUAL_TIMER, CLOCK_LEVEL);
    HOST_CHECK(HalEnableSystemInterrupt(VIRTUAL_TIMER, CLOCK_LEVEL, LevelSensitive));
    HOST_CHECK(TimerControl == 0);

    /* The controller alone silences every other interrupt */
    TimerAccesses = 0;
    HOST_CHECK(HalEnableSystemInterrupt(PHYSICAL_TIMER, CLOCK_LEVEL, LevelSensitive));
    HostIrql = CLOCK_LEVEL;
    HOST_CHECK(!Take(PHYSICAL_TIMER));
    HostIrql = PASSIVE_LEVEL;
    HalSetGicPriorityMask(PASSIVE_LEVEL);
    HalDisableSystemInterrupt(PHYSICAL_TIMER, CLOCK_LEVEL);
    HOST_CHECK(TimerAccesses == 0);

    /* The firmware may give the virtual timer another PPI, and INTID 27 is then something else */
    HalpArm64GtdtInfo.Present = TRUE;
    HalpArm64GtdtInfo.VirtualTimerInterrupt = 20;
    HOST_CHECK(VectorIrql(20) == CLOCK_LEVEL);
    HOST_CHECK(VectorIrql(VIRTUAL_TIMER) == CLOCK_LEVEL - 1);
    HOST_CHECK(VectorIrql(PHYSICAL_TIMER) == CLOCK_LEVEL);
    HalDisableSystemInterrupt(VIRTUAL_TIMER, CLOCK_LEVEL);
    HOST_CHECK(TimerAccesses == 0);
    TimerControl = TIMER_ENABLE;
    HOST_CHECK(HalEnableSystemInterrupt(20, CLOCK_LEVEL, LevelSensitive));
    HostIrql = CLOCK_LEVEL;
    HOST_CHECK(!Take(20) && !Signalled());
    HostIrql = PASSIVE_LEVEL;
    HalSetGicPriorityMask(PASSIVE_LEVEL);
    HOST_CHECK(Signalled());
    HOST_CHECK(DisabledAgain(20) == 1u << 20 && DisabledAgain(VIRTUAL_TIMER) == 0);
    RtlZeroMemory(&HalpArm64GtdtInfo, sizeof(HalpArm64GtdtInfo));
    HOST_CHECK(VectorIrql(20) == CLOCK_LEVEL - 1);
    HOST_CHECK(VectorIrql(VIRTUAL_TIMER) == CLOCK_LEVEL);
    HOST_CHECK(VectorIrql(PHYSICAL_TIMER) == CLOCK_LEVEL);
    TimerAccesses = 0;

    HOST_CHECK(DisabledAgain(VIRTUAL_TIMER) == 1u << VIRTUAL_TIMER);
    HOST_CHECK(DisabledAgain(PHYSICAL_TIMER) == 0);
    HOST_CHECK(DisabledAgain(25) == 0);
    TimerAccesses = 0;

    /* INTID 27 is another device on a processor without the generic timer */
    HasGenericTimer = FALSE;
    HOST_CHECK(HalEnableSystemInterrupt(VIRTUAL_TIMER, CLOCK_LEVEL, LevelSensitive));
    HalDisableSystemInterrupt(VIRTUAL_TIMER, CLOCK_LEVEL);
    HOST_CHECK(DisabledAgain(VIRTUAL_TIMER) == 0);
    HOST_CHECK(TimerAccesses == 0);

    return HOST_CHECK_DONE();
}
