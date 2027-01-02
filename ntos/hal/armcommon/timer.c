/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     System counter and processor clocks: the generic timer, or the timer an extension registers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "gic_internal.h"
#include "halext.h"

#define NDEBUG
#include <debug.h>

/* Generic timer (ARM ARM B8): the virtual timer, which interrupt controllers present as PPI 27 unless the GTDT names another. */
#define HALP_GENERIC_TIMER_VECTOR 27
#define HALP_CNT_CTL_ENABLE  0x1
#define HALP_CNT_CTL_ISTATUS 0x4

static const HAL_ARM64_TIMER *volatile HalpArm64Timer;

static
ULONG64
HalpGenericTimerQueryFrequency(VOID)
{
    return ARM64_READ_SYSREG(CNTFRQ_EL0);
}

static
ULONG64
HalpGenericTimerReadCounter(VOID)
{
    ARM64_ISB();
    return ARM64_READ_SYSREG(CNTVCT_EL0);
}

ULONG
HalpArm64VirtualTimerIntId(VOID)
{
    ULONG IntId = HalpArm64GtdtInfo.VirtualTimerInterrupt;

    if (HalpArm64InterruptController || !HalpArm64GtdtInfo.Present || IntId < 16 || IntId >= 32)
        return HALP_GENERIC_TIMER_VECTOR;
    return IntId;
}

static
BOOLEAN
HalpGenericTimerStartClock(
    _In_ ULONG ProcessorNumber,
    _Out_ PULONG ClockVector)
{
    UNREFERENCED_PARAMETER(ProcessorNumber);

    *ClockVector = HalpArm64VirtualTimerIntId();
    return TRUE;
}

static
VOID
HalpGenericTimerSetClockDeadline(
    _In_ ULONG64 Deadline)
{
    ARM64_WRITE_SYSREG(CNTV_CVAL_EL0, Deadline);
    ARM64_WRITE_SYSREG(CNTV_CTL_EL0, HALP_CNT_CTL_ENABLE);
    ARM64_ISB();
}

static
BOOLEAN
HalpGenericTimerAcknowledgeClock(VOID)
{
    return (ARM64_READ_SYSREG(CNTV_CTL_EL0) & HALP_CNT_CTL_ISTATUS) != 0;
}

static const HAL_ARM64_TIMER HalpGenericTimer =
{
    "Generic timer",
    HalpGenericTimerQueryFrequency,
    HalpGenericTimerReadCounter,
    HalpGenericTimerStartClock,
    HalpGenericTimerSetClockDeadline,
    HalpGenericTimerAcknowledgeClock,
    NULL
};

NTSTATUS
HalpArm64RegisterTimer(
    _In_ const HAL_ARM64_TIMER *Timer)
{
    const HAL_ARM64_TIMER *Previous;

    if (!Timer || !Timer->QueryFrequency || !Timer->ReadCounter || !Timer->StartClock ||
        !Timer->SetClockDeadline || !Timer->AcknowledgeClock)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Previous = InterlockedCompareExchangePointer((PVOID volatile *)&HalpArm64Timer, (PVOID)Timer, NULL);
    if (Previous)
    {
        ASSERT(Previous != Timer);
        return STATUS_TOO_LATE;
    }

    DPRINT1("[arm64][HALEXT] Timer: %s\n", Timer->Name);
    return STATUS_SUCCESS;
}

/* Once the generic timer is handed out it stays: a counter must not change source under its readers. */
const HAL_ARM64_TIMER *
NTAPI
HalArm64GetTimer(VOID)
{
    const HAL_ARM64_TIMER *Timer = ReadPointerAcquire((PVOID volatile *)&HalpArm64Timer);

    if (Timer)
        return Timer;

    if (!HalpArchHasGenericTimer())
        KeBugCheckEx(HAL_INITIALIZATION_FAILED, HAL_ARM64_BUGCHECK_NO_TIMER, 0, 0, 0);

    Timer = InterlockedCompareExchangePointer((PVOID volatile *)&HalpArm64Timer, (PVOID)&HalpGenericTimer, NULL);
    return Timer ? Timer : &HalpGenericTimer;
}

BOOLEAN
HalpArm64TimerPhase1MapRuntimeMmio(VOID)
{
    const HAL_ARM64_TIMER *Timer = ReadPointerAcquire((PVOID volatile *)&HalpArm64Timer);

    return !Timer || !Timer->Phase1MapRuntimeMmio || Timer->Phase1MapRuntimeMmio();
}
