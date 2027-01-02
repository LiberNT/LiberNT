/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Matching of timeBeginPeriod and timeEndPeriod calls inside one process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <mmsystem.h>
#include <ndk/kefuncs.h>

typedef UINT (WINAPI *PFN_TIME_PERIOD)(UINT);
typedef UINT (WINAPI *PFN_TIME_CAPS)(TIMECAPS *, UINT);

static PFN_TIME_PERIOD pBegin, pEnd;

static void Begin(UINT Period, UINT Expected)
{
    UINT Result = pBegin(Period);
    ok(Result == Expected, "timeBeginPeriod(%u) returned %u, expected %u\n", Period, Result, Expected);
}

static void End(UINT Period, UINT Expected)
{
    UINT Result = pEnd(Period);
    ok(Result == Expected, "timeEndPeriod(%u) returned %u, expected %u\n", Period, Result, Expected);
}

/* Whether this process holds a request, left as it was found */
static BOOLEAN Held(VOID)
{
    ULONG Current;
    NTSTATUS Status = NtSetTimerResolution(10000, FALSE, &Current);

    if (Status == STATUS_TIMER_RESOLUTION_NOT_SET)
        return FALSE;
    ok_ntstatus(Status, STATUS_SUCCESS);
    Status = NtSetTimerResolution(10000, TRUE, &Current);
    ok_ntstatus(Status, STATUS_SUCCESS);
    return TRUE;
}

static void Expect(BOOLEAN Expected)
{
    BOOLEAN Found = Held();
    ok(Found == Expected, "Request held: %u, expected %u\n", Found, Expected);
}

START_TEST(TimerPeriodRequests)
{
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    static const UINT Periods[] = { 0, 1, 15, 16, 17, 20, 1000, 65535, 65536, 1000000, 1000001, 0xFFFFFFFF };
    PFN_TIME_CAPS pCaps;
    TIMECAPS Caps = { 0, 0 };
    UINT i;

    pBegin = (PFN_TIME_PERIOD)GetProcAddress(Kernel32, "timeBeginPeriod");
    pEnd = (PFN_TIME_PERIOD)GetProcAddress(Kernel32, "timeEndPeriod");
    pCaps = (PFN_TIME_CAPS)GetProcAddress(Kernel32, "timeGetDevCaps");
    ok(pBegin && pEnd && pCaps, "The period calls are not exported by kernel32\n");
    if (!pBegin || !pEnd || !pCaps)
        return;

    i = pCaps(&Caps, sizeof(Caps));
    ok_eq_uint(i, TIMERR_NOERROR);
    ok_eq_uint(Caps.wPeriodMin, 1);
    ok_eq_uint(Caps.wPeriodMax, 1000000);
    Expect(FALSE);

    /* The same period twice: the first end only takes back one of them */
    Begin(1, TIMERR_NOERROR);
    Expect(TRUE);
    Begin(1, TIMERR_NOERROR);
    Expect(TRUE);
    End(1, TIMERR_NOERROR);
    Expect(TRUE);
    End(1, TIMERR_NOERROR);
    Expect(FALSE);

    /* Two periods: each end takes back its own */
    Begin(1, TIMERR_NOERROR);
    Begin(5, TIMERR_NOERROR);
    End(1, TIMERR_NOERROR);
    Expect(TRUE);
    End(5, TIMERR_NOERROR);
    Expect(FALSE);

    Begin(5, TIMERR_NOERROR);
    Begin(1, TIMERR_NOERROR);
    End(1, TIMERR_NOERROR);
    Expect(TRUE);
    End(5, TIMERR_NOERROR);
    Expect(FALSE);

    /* An end nobody began, alone and beside a request for another period */
    End(1, TIMERR_NOCANDO);
    Begin(1, TIMERR_NOERROR);
    End(2, TIMERR_NOCANDO);
    Expect(TRUE);
    End(1, TIMERR_NOERROR);
    Expect(FALSE);

    /* Zero is refused, and a period the clock reaches anyway asks for nothing */
    for (i = 0; i < RTL_NUMBER_OF(Periods); i++)
    {
        winetest_push_context("period %u", Periods[i]);
        Begin(Periods[i], Periods[i] ? TIMERR_NOERROR : TIMERR_NOCANDO);
        Expect(Periods[i] >= 1 && Periods[i] <= 15);
        End(Periods[i], Periods[i] ? TIMERR_NOERROR : TIMERR_NOCANDO);
        Expect(FALSE);
        winetest_pop_context();
    }
}
