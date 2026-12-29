/*
 * PROJECT:     LiberNT LoongArch64 HAL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Constant frequency counter, periodic clock and profile interval
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include "halp.h"

static ULONG64 HalpLaFrequency;
static ULONG64 HalpLaTimerLimit;
static ULONG HalpLaClockIncrement;
static ULONG HalpLaRunTimeElapsed[MAXIMUM_PROCESSORS];
static ULONG64 HalpLaProfileElapsed[MAXIMUM_PROCESSORS];
static BOOLEAN HalpLaProfileEnabled;
static ULONG HalpLaProfileInterval = 100000;
ULONG HalpLaCurrentTimeIncrement = LA_HAL_MAXIMUM_INCREMENT;

ULONG
HalpLaCpuConfig(_In_ ULONG Index)
{
    ULONG Result;

    __asm__ __volatile__("cpucfg %0, %1" : "=r"(Result) : "r"(Index));
    return Result;
}

ULONG64
HalpLaReadCounter(VOID)
{
    ULONG64 Value;

    __asm__ __volatile__("rdtime.d %0, $zero" : "=r"(Value) : : "memory");
    return Value;
}

static
ULONG64
HalpLaComputeFrequency(VOID)
{
    ULONG Clock, Ratio, Multiplier, Divisor;

    if (!(HalpLaCpuConfig(2) & LA_HAL_CPUCFG_CONSTANT_TIMER))
        return 0;
    Clock = HalpLaCpuConfig(4);
    Ratio = HalpLaCpuConfig(5);
    Multiplier = Ratio & 0xFFFF;
    Divisor = Ratio >> 16;
    if (!Clock || !Multiplier || !Divisor)
        return 0;
    return (ULONG64)Clock * Multiplier / Divisor;
}

ULONG64
HalpLaCounterFrequency(VOID)
{
    if (!HalpLaFrequency)
        HalpLaFrequency = HalpLaComputeFrequency();
    return HalpLaFrequency;
}

LA_HAL_FAILURE
HalpLaInitializeClock(VOID)
{
    ULONG TimerBits;

    if (!(HalpLaCpuConfig(2) & LA_HAL_CPUCFG_CONSTANT_TIMER))
        return LaHalNoConstantTimer;
    if (!HalpLaCounterFrequency())
        return LaHalInvalidTimerFrequency;

    __asm__ __volatile__("csrrd %0, 0x21" : "=r"(TimerBits));
    TimerBits = ((TimerBits >> 4) & 0xFF) + 1;
    if (TimerBits < 16 || TimerBits > 64)
        return LaHalTimerTooNarrow;
    HalpLaTimerLimit = (TimerBits == 64) ? MAXULONG64 : ((1ULL << TimerBits) - 1);
    HalpLaTimerLimit &= ~(LA_HAL_TCFG_QUANTUM - 1);
    return LaHalNoFailure;
}

static
ULONG64
HalpLaIncrementToTicks(_In_ ULONG Increment)
{
    ULONG64 Ticks = ((ULONG64)Increment * HalpLaFrequency + 9999999ULL) / 10000000ULL;

    Ticks = (Ticks + LA_HAL_TCFG_QUANTUM - 1) & ~(LA_HAL_TCFG_QUANTUM - 1);
    if (Ticks < LA_HAL_TCFG_QUANTUM)
        Ticks = LA_HAL_TCFG_QUANTUM;
    return min(Ticks, HalpLaTimerLimit);
}

VOID
HalpLaStartClock(VOID)
{
    ULONG64 Value;

    HalpLaClockIncrement = HalpLaCurrentTimeIncrement;
    Value = HalpLaIncrementToTicks(HalpLaClockIncrement) | LA_HAL_TCFG_PERIODIC | LA_HAL_TCFG_ENABLE;
    __asm__ __volatile__("csrwr %0, 0x41" : "+r"(Value) : : "memory");
}

LARGE_INTEGER
NTAPI
KeQueryPerformanceCounter(_Out_opt_ PLARGE_INTEGER PerformanceFrequency)
{
    LARGE_INTEGER Counter;
    ULONG64 Frequency = HalpLaCounterFrequency();

    Counter.QuadPart = Frequency ? (LONGLONG)HalpLaReadCounter() : 0;
    if (PerformanceFrequency)
        PerformanceFrequency->QuadPart = (LONGLONG)Frequency;
    return Counter;
}

VOID
NTAPI
KeStallExecutionProcessor(_In_ ULONG MicroSeconds)
{
    ULONG64 Frequency = HalpLaCounterFrequency();
    ULONG64 Start, Ticks;

    if (!Frequency)
        KeBugCheckEx(HAL_INITIALIZATION_FAILED, LaHalInvalidTimerFrequency, 0, 0, 0);
    Ticks = ((ULONG64)MicroSeconds * Frequency + 999999) / 1000000;
    Start = HalpLaReadCounter();
    while (HalpLaReadCounter() - Start < Ticks)
        YieldProcessor();
}

ULONG
NTAPI
HalSetTimeIncrement(_In_ ULONG Increment)
{
    Increment = max(Increment, LA_HAL_MINIMUM_INCREMENT);
    Increment = min(Increment, LA_HAL_MAXIMUM_INCREMENT);
    HalpLaCurrentTimeIncrement = Increment;
    return Increment;
}

VOID
NTAPI
HalStartProfileInterrupt(_In_ KPROFILE_SOURCE Source)
{
    if (Source != ProfileTime)
        return;
    HalpLaProfileElapsed[KeGetCurrentProcessorNumber()] = 0;
    HalpLaProfileEnabled = TRUE;
}

VOID
NTAPI
HalStopProfileInterrupt(_In_ KPROFILE_SOURCE Source)
{
    if (Source == ProfileTime)
        HalpLaProfileEnabled = FALSE;
}

ULONG_PTR
NTAPI
HalSetProfileInterval(_In_ ULONG_PTR Interval)
{
    KIRQL OldIrql;

    Interval = max(Interval, LA_HAL_MINIMUM_INCREMENT);
    Interval = min(Interval, MAXULONG - LA_HAL_MINIMUM_INCREMENT);
    KeRaiseIrql(HIGH_LEVEL, &OldIrql);
    HalpLaProfileInterval = (ULONG)Interval;
    HalpLaProfileElapsed[KeGetCurrentProcessorNumber()] = 0;
    KeLowerIrql(OldIrql);
    return Interval;
}

VOID
NTAPI
HalpLaClockInterrupt(_In_ PKTRAP_FRAME TrapFrame)
{
    ULONG Number = KeGetCurrentProcessorNumber();
    ULONG Increment = HalpLaClockIncrement;
    ULONG64 Clear = 1;

    __asm__ __volatile__("csrwr %0, 0x44" : "+r"(Clear) : : "memory");
    if (HalpLaClockIncrement != HalpLaCurrentTimeIncrement)
        HalpLaStartClock();

    if (HalpLaProfileEnabled)
    {
        HalpLaProfileElapsed[Number] += Increment;
        if (HalpLaProfileElapsed[Number] >= HalpLaProfileInterval)
        {
            KIRQL OldIrql;

            HalpLaProfileElapsed[Number] %= HalpLaProfileInterval;
            KeRaiseIrql(PROFILE_LEVEL, &OldIrql);
            KeProfileInterruptWithSource(TrapFrame, ProfileTime);
            KeLowerIrql(OldIrql);
        }
    }

    if (Number == 0)
    {
        KeUpdateSystemTime(TrapFrame, Increment, TrapFrame->PreviousIrql);
        return;
    }
    HalpLaRunTimeElapsed[Number] += Increment;
    if (HalpLaRunTimeElapsed[Number] >= LA_HAL_MAXIMUM_INCREMENT)
    {
        HalpLaRunTimeElapsed[Number] -= LA_HAL_MAXIMUM_INCREMENT;
        KeUpdateRunTime(TrapFrame, TrapFrame->PreviousIrql);
    }
}
