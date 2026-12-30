/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The timer resolution a process asks for in milliseconds
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#define _WINMM_
#include <mmsystem.h>

#define TIMER_PERIOD_SMALLEST 1
#define TIMER_PERIOD_LARGEST 1000000
#define TIMER_PERIOD_UNITS 10000

/* The clock already runs at this many milliseconds or better, so only a shorter period is a request */
#define TIMER_PERIOD_DEFAULT 16

static SRWLOCK TimerPeriodLock = SRWLOCK_INIT;
static ULONG TimerPeriodCount[TIMER_PERIOD_DEFAULT];

static UINT TimerPeriodShortest(VOID)
{
    UINT Period;

    for (Period = TIMER_PERIOD_SMALLEST; Period < TIMER_PERIOD_DEFAULT; Period++)
    {
        if (TimerPeriodCount[Period] != 0)
            break;
    }
    return Period;
}

static BOOLEAN TimerPeriodApply(UINT Before, UINT After)
{
    ULONG Current;

    if (Before == After)
        return TRUE;
    if (After == TIMER_PERIOD_DEFAULT)
        return NT_SUCCESS(NtSetTimerResolution(Before * TIMER_PERIOD_UNITS, FALSE, &Current));
    return NT_SUCCESS(NtSetTimerResolution(After * TIMER_PERIOD_UNITS, TRUE, &Current));
}

MMRESULT WINAPI timeGetDevCaps(TIMECAPS *caps, UINT size)
{
    if (!caps || size < sizeof(*caps))
        return TIMERR_NOCANDO;
    caps->wPeriodMin = TIMER_PERIOD_SMALLEST;
    caps->wPeriodMax = TIMER_PERIOD_LARGEST;
    return TIMERR_NOERROR;
}

MMRESULT WINAPI timeBeginPeriod(UINT period)
{
    MMRESULT Result = TIMERR_NOERROR;
    UINT Before;

    if (period < TIMER_PERIOD_SMALLEST)
        return TIMERR_NOCANDO;
    if (period >= TIMER_PERIOD_DEFAULT)
        return TIMERR_NOERROR;

    AcquireSRWLockExclusive(&TimerPeriodLock);
    Before = TimerPeriodShortest();
    ASSERT(TimerPeriodCount[period] != MAXULONG);
    TimerPeriodCount[period]++;
    if (!TimerPeriodApply(Before, TimerPeriodShortest()))
    {
        TimerPeriodCount[period]--;
        Result = TIMERR_NOCANDO;
    }
    ReleaseSRWLockExclusive(&TimerPeriodLock);
    return Result;
}

MMRESULT WINAPI timeEndPeriod(UINT period)
{
    MMRESULT Result = TIMERR_NOCANDO;
    UINT Before;

    if (period < TIMER_PERIOD_SMALLEST)
        return TIMERR_NOCANDO;
    if (period >= TIMER_PERIOD_DEFAULT)
        return TIMERR_NOERROR;

    AcquireSRWLockExclusive(&TimerPeriodLock);
    if (TimerPeriodCount[period] != 0)
    {
        Before = TimerPeriodShortest();
        TimerPeriodCount[period]--;
        TimerPeriodApply(Before, TimerPeriodShortest());
        Result = TIMERR_NOERROR;
    }
    ReleaseSRWLockExclusive(&TimerPeriodLock);
    return Result;
}
