/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests high-resolution waitable timers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#include "precomp.h"

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

#define SAMPLES 41

typedef HANDLE (WINAPI *PFN_CREATE_EX)(LPSECURITY_ATTRIBUTES, LPCWSTR, DWORD, DWORD);

typedef VOID (WINAPI *PFN_QUERY_INTERRUPT_TIME)(PULONGLONG);

/* The timer signals, and not before the system clock has reached its due time */
static VOID
WaitForDue(HANDLE Timer, LONGLONG Due100ns)
{
    HMODULE Module = GetModuleHandleW(L"kernelbase.dll");
    PFN_QUERY_INTERRUPT_TIME QueryTick, QueryPrecise;
    LARGE_INTEGER Due;
    ULONGLONG Set = 0, Fired = 0;
    ULONG Index;

    if (!Module)
        Module = GetModuleHandleW(L"kernel32.dll");
    QueryTick = (PFN_QUERY_INTERRUPT_TIME)GetProcAddress(Module, "QueryInterruptTime");
    QueryPrecise = (PFN_QUERY_INTERRUPT_TIME)GetProcAddress(Module, "QueryInterruptTimePrecise");
    ok(QueryTick && QueryPrecise, "QueryInterruptTime or QueryInterruptTimePrecise is not exported\n");

    for (Index = 0; Index < SAMPLES; ++Index)
    {
        Due.QuadPart = Due100ns;
        if (QueryTick) QueryTick(&Set);
        ok(SetWaitableTimer(Timer, &Due, 0, NULL, NULL, FALSE), "SetWaitableTimer: %lu\n", GetLastError());
        ok(WaitForSingleObject(Timer, 5000) == WAIT_OBJECT_0, "the timer did not fire\n");
        if (QueryPrecise) QueryPrecise(&Fired);
        if (QueryTick && QueryPrecise)
            ok(Fired >= Set + (ULONGLONG)(-Due100ns), "the timer fired %I64u before its due time\n", Set + (ULONGLONG)(-Due100ns) - Fired);
    }
}

START_TEST(WaitableTimerHighResolution)
{
    PFN_CREATE_EX Create;
    HANDLE Timer;
    LARGE_INTEGER Due;
    DWORD Index;

    Create = (PFN_CREATE_EX)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "CreateWaitableTimerExW");
    if (!Create)
    {
        skip("No CreateWaitableTimerExW\n");
        return;
    }

    SetLastError(0xdeadbeef);
    Timer = Create(NULL, NULL, 0x80000000u, TIMER_ALL_ACCESS);
    ok(Timer == NULL && GetLastError() == ERROR_INVALID_PARAMETER, "unknown flag: %p, %lu\n", Timer, GetLastError());
    if (Timer) CloseHandle(Timer);

    Timer = Create(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    ok(Timer != NULL, "high resolution timer: %lu\n", GetLastError());
    if (!Timer) return;
    WaitForDue(Timer, -20000);
    /* TODO: how soon a high-resolution timer fires after its due time needs a non-timing check */

    /* An auto-reset timer signals one waiter and clears. */
    ok(WaitForSingleObject(Timer, 0) == WAIT_TIMEOUT, "the fired timer stayed signaled\n");

    Due.QuadPart = -2000000;
    ok(SetWaitableTimer(Timer, &Due, 0, NULL, NULL, FALSE), "SetWaitableTimer: %lu\n", GetLastError());
    ok(CancelWaitableTimer(Timer), "CancelWaitableTimer: %lu\n", GetLastError());
    ok(WaitForSingleObject(Timer, 300) == WAIT_TIMEOUT, "a cancelled timer fired\n");

    Due.QuadPart = -10000;
    ok(SetWaitableTimer(Timer, &Due, 5, NULL, NULL, FALSE), "periodic SetWaitableTimer: %lu\n", GetLastError());
    for (Index = 0; Index < 5; ++Index)
        ok(WaitForSingleObject(Timer, 5000) == WAIT_OBJECT_0, "periodic fire %lu did not arrive\n", Index);
    ok(CancelWaitableTimer(Timer), "CancelWaitableTimer: %lu\n", GetLastError());
    CloseHandle(Timer);

    Timer = Create(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION | CREATE_WAITABLE_TIMER_MANUAL_RESET, TIMER_ALL_ACCESS);
    ok(Timer != NULL, "manual-reset high resolution timer: %lu\n", GetLastError());
    if (!Timer) return;
    WaitForDue(Timer, -20000);
    /* TODO: how soon a manual-reset high-resolution timer fires after its due time needs a non-timing check */
    ok(WaitForSingleObject(Timer, 0) == WAIT_OBJECT_0, "a manual-reset timer did not stay signaled\n");
    CloseHandle(Timer);

    SetLastError(0xdeadbeef);
    Timer = Create(NULL, L"LiberNTHighResolutionTimerName", CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    trace("named high resolution timer: %p, %lu\n", Timer, GetLastError());
    if (Timer)
    {
        HANDLE Opened = OpenWaitableTimerW(TIMER_ALL_ACCESS, FALSE, L"LiberNTHighResolutionTimerName");

        ok(Opened != NULL, "the named timer did not open: %lu\n", GetLastError());
        if (Opened) CloseHandle(Opened);
        CloseHandle(Timer);
    }
}
