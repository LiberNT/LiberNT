/*
 * PROJECT:     LiberNT CPU profiler
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     AMD64 performance counter and time stamp counter reads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <intrin.h>
#include "../clock.h"

ULONGLONG ReadClockTicks(void)
{
    LARGE_INTEGER Counter;

    QueryPerformanceCounter(&Counter);
    return (ULONGLONG)Counter.QuadPart;
}

/* TODO: user mode cannot read the core cycle counter, so this runs at the constant time stamp rate */
ULONGLONG ReadClockCycles(void)
{
    _mm_lfence();
    return __rdtsc();
}

ULONGLONG ReadClockFrequency(void)
{
    LARGE_INTEGER Frequency;

    QueryPerformanceFrequency(&Frequency);
    return (ULONGLONG)Frequency.QuadPart;
}
