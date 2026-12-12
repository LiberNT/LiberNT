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
    unsigned long long ReferenceBefore;
    unsigned long long ReferenceAfter;
    unsigned long long ReferenceDelta;
    unsigned long long ClockReferenceDelta;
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

    BeforeSleep = clock();
    ReferenceBefore = GetTickCount64();
    Sleep(50);
    ReferenceAfter = GetTickCount64();
    AfterSleep = clock();
    SleepDelta = (long)(AfterSleep - BeforeSleep);
    ReferenceDelta = ReferenceAfter - ReferenceBefore;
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
    ok(ClockReferenceDelta <= 250, "clock/reference sleep delta %ld/%llu\n", SleepDelta, ReferenceDelta);

    BusyWork();
    AfterBusy = clock();
    ok(AfterBusy != (clock_t)-1, "clock after busy %ld\n", (long)AfterBusy);
    ok(AfterBusy >= AfterSleep, "clock busy order %ld then %ld\n", (long)AfterSleep, (long)AfterBusy);
}
