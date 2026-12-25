/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that C++ programs get the timer functions from timeapi.h
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_LEAN_AND_MEAN
#include <apitest.h>
#include <timeapi.h>

START_TEST(TimeApiHeaderCxx)
{
    TIMECAPS Caps = { 0 };
    MMRESULT Result;
    DWORD Start;

    Result = timeGetDevCaps(&Caps, sizeof(Caps));
    ok(Result == TIMERR_NOERROR, "timeGetDevCaps returned %u\n", Result);
    ok(Caps.wPeriodMin >= 1 && Caps.wPeriodMin <= Caps.wPeriodMax, "the periods are %u to %u\n",
       Caps.wPeriodMin, Caps.wPeriodMax);
    Result = timeBeginPeriod(Caps.wPeriodMin);
    ok(Result == TIMERR_NOERROR, "timeBeginPeriod returned %u\n", Result);
    Start = timeGetTime();
    Sleep(50);
    ok(timeGetTime() != Start, "the time stands still\n");
    Result = timeEndPeriod(Caps.wPeriodMin);
    ok(Result == TIMERR_NOERROR, "timeEndPeriod returned %u\n", Result);
}
