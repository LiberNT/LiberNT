/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Convert LoongArch constant-counter ticks to 100-nanosecond intervals
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define LA64_TCFG_QUANTUM 4

static inline BOOLEAN
KiLaElapsedTime(ULONG64 Ticks, ULONG64 Frequency, PULONG64 Time)
{
    ULONG64 Seconds, Milliseconds, Fraction, Remaining;

    ASSERT(Time != NULL);
    if (!Frequency || Frequency > ~0ULL / 10000)
        return FALSE;

    Seconds = Ticks / Frequency;
    Remaining = (Ticks % Frequency) * 1000;
    Milliseconds = Remaining / Frequency;
    Fraction = Milliseconds * 10000 + (Remaining % Frequency) * 10000 / Frequency;
    ASSERT(Fraction < 10000000);
    if (Seconds > (~0ULL - Fraction) / 10000000)
        return FALSE;
    *Time = Seconds * 10000000 + Fraction;
    return TRUE;
}

static inline BOOLEAN
KiLaClockPeriod(ULONG64 Frequency, PULONG64 Ticks, PULONG Increment)
{
    ULONG64 Period = Frequency / 64;
    ULONG64 Interval;

    ASSERT(Ticks != NULL);
    ASSERT(Increment != NULL);
    Period -= Period % LA64_TCFG_QUANTUM;
    if (!Period || !KiLaElapsedTime(Period, Frequency, &Interval) || !Interval)
        return FALSE;
    ASSERT(Interval <= 10000000 / 64);
    *Ticks = Period;
    *Increment = (ULONG)Interval;
    return TRUE;
}
