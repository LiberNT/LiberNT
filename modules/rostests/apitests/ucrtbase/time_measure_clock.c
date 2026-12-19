/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test elapsed clock measurement
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <time.h>
#include <windows.h>

static unsigned long long
TickResolution(void)
{
    unsigned long long First = GetTickCount64();
    unsigned long long Second;
    unsigned int Iterations = 0;

    do
    {
        Second = GetTickCount64();
        Iterations++;
    } while (Second == First && Iterations < 100000000);
    ok(Second != First, "tick count advanced after %u iterations\n", Iterations);
    if (Second == First)
        return 0;
    return Second - First;
}

static void
BusyWork(void)
{
    volatile unsigned long long Value = 1;
    unsigned long long i;

    for (i = 0; i < 2000000; ++i)
        Value = (Value * 33u + i) ^ (Value >> 7);
}

START_TEST(time_measure_clock)
{
    clock_t First;
    clock_t Second;
    clock_t BeforeSleep;
    clock_t AfterSleep;
    clock_t AfterBusy;
    long SleepDelta;
    unsigned long long ReferenceBeforeStart;
    unsigned long long ReferenceBeforeEnd;
    unsigned long long ReferenceAfterStart;
    unsigned long long ReferenceAfterEnd;
    unsigned long long ReferenceDelta;
    unsigned long long ClockReferenceDelta;
    unsigned long long BeforeBracket;
    unsigned long long AfterBracket;
    unsigned long long TickResolutionValue;
    unsigned long long ClockResolution;
    unsigned long long AllowedDelta;
    int Error;

    ok(CLOCKS_PER_SEC == 1000, "clocks per sec %ld\n", (long)CLOCKS_PER_SEC);

    errno = 7;
    First = clock();
    Error = errno;
    ok(First != (clock_t)-1, "clock first %ld\n", (long)First);
    ok(First >= 0, "clock first sign %ld\n", (long)First);
    ok(Error == 7, "clock errno %d\n", Error);

    Second = clock();
    ok(Second != (clock_t)-1, "clock second %ld\n", (long)Second);
    ok(Second >= First, "clock order %ld then %ld\n", (long)First, (long)Second);

    TickResolutionValue = TickResolution();
    ReferenceBeforeStart = GetTickCount64();
    BeforeSleep = clock();
    ReferenceBeforeEnd = GetTickCount64();
    Sleep(50);
    ReferenceAfterStart = GetTickCount64();
    AfterSleep = clock();
    ReferenceAfterEnd = GetTickCount64();
    SleepDelta = (long)(AfterSleep - BeforeSleep);
    ReferenceDelta = ReferenceAfterStart - ReferenceBeforeEnd;
    BeforeBracket = ReferenceBeforeEnd - ReferenceBeforeStart;
    AfterBracket = ReferenceAfterEnd - ReferenceAfterStart;
    if (SleepDelta < 0)
        ClockReferenceDelta = ReferenceDelta + 1;
    else if ((unsigned long long)SleepDelta >= ReferenceDelta)
        ClockReferenceDelta = (unsigned long long)SleepDelta - ReferenceDelta;
    else
        ClockReferenceDelta = ReferenceDelta - (unsigned long long)SleepDelta;
    ok(AfterSleep != (clock_t)-1, "clock after sleep %ld\n", (long)AfterSleep);
    ok(AfterSleep >= BeforeSleep, "clock sleep order %ld then %ld\n", (long)BeforeSleep, (long)AfterSleep);
    ok(ReferenceDelta != 0, "clock monotonic sleep delta %llu\n", ReferenceDelta);
    ok(SleepDelta > 0 && (unsigned long long)SleepDelta * 2 >= ReferenceDelta,
       "clock sleep advancement %ld/%llu\n", SleepDelta, ReferenceDelta);
    ClockResolution = (1000ULL + CLOCKS_PER_SEC - 1) / CLOCKS_PER_SEC;
    AllowedDelta = BeforeBracket + AfterBracket + TickResolutionValue + ClockResolution;
    ok(ClockReferenceDelta <= AllowedDelta,
       "clock/reference sleep delta %ld/%llu brackets %llu/%llu resolutions %llu/%llu limit %llu\n",
       SleepDelta, ReferenceDelta, BeforeBracket, AfterBracket,
       TickResolutionValue, ClockResolution, AllowedDelta);

    BusyWork();
    AfterBusy = clock();
    ok(AfterBusy != (clock_t)-1, "clock after busy %ld\n", (long)AfterBusy);
    ok(AfterBusy >= AfterSleep, "clock busy order %ld then %ld\n", (long)AfterSleep, (long)AfterBusy);
}
