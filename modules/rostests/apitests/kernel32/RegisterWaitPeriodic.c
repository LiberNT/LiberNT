/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the timer of a registered wait
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define TIMEOUT_PERIOD_MS 32
#define SIGNAL_PERIOD_MS 1000
#define SIGNAL_AFTER_MS 160
#define ZERO_TIMEOUT_WINDOW_MS 64
#define TIME_CHANGE_PERIOD_MS 1000
#define TEST_WAIT_MS 120000
#define MS_TO_100NS(Ms) ((ULONGLONG)(Ms) * 10000)

typedef struct _PERIODIC_WAIT_CONTEXT
{
    volatile LONG Timeouts;
    volatile LONG Signals;
    volatile ULONGLONG FirstTimeout;
    HANDLE TimeoutSemaphore;
    HANDLE SignalSemaphore;
} PERIODIC_WAIT_CONTEXT, *PPERIODIC_WAIT_CONTEXT;

static VOID CALLBACK
PeriodicWaitCallback(
    _In_ PVOID Parameter,
    _In_ BOOLEAN TimedOut)
{
    PPERIODIC_WAIT_CONTEXT Context = Parameter;

    ULONGLONG Now;

    QueryUnbiasedInterruptTime(&Now);
    if (TimedOut)
    {
        if (InterlockedIncrement(&Context->Timeouts) == 1)
            Context->FirstTimeout = Now;
        ReleaseSemaphore(Context->TimeoutSemaphore, 1, NULL);
    }
    else
    {
        InterlockedIncrement(&Context->Signals);
        ReleaseSemaphore(Context->SignalSemaphore, 1, NULL);
    }
}

static BOOL
StartPeriodicWait(
    _Out_ PHANDLE Wait,
    _Out_ PHANDLE Event,
    _Out_ PPERIODIC_WAIT_CONTEXT Context,
    _In_ ULONG Milliseconds,
    _In_ ULONG Flags)
{
    ZeroMemory(Context, sizeof(*Context));
    *Wait = NULL;
    *Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    Context->TimeoutSemaphore = CreateSemaphoreW(NULL, 0, 0x10000, NULL);
    Context->SignalSemaphore = CreateSemaphoreW(NULL, 0, 0x10000, NULL);
    ok(*Event != NULL && Context->TimeoutSemaphore != NULL && Context->SignalSemaphore != NULL,
       "Failed to create the synchronization objects, error %lu\n", GetLastError());
    if (!*Event || !Context->TimeoutSemaphore || !Context->SignalSemaphore)
        return FALSE;

    ok(RegisterWaitForSingleObject(Wait, *Event, PeriodicWaitCallback, Context, Milliseconds, Flags),
       "RegisterWaitForSingleObject failed, error %lu\n", GetLastError());
    return *Wait != NULL;
}

static ULONGLONG
ClockTick(VOID)
{
    DWORD Adjustment, Increment;
    BOOL Disabled;

    ok(GetSystemTimeAdjustment(&Adjustment, &Increment, &Disabled), "GetSystemTimeAdjustment failed, error %lu\n", GetLastError());
    return Increment;
}

static VOID
StopPeriodicWait(
    _In_ HANDLE Wait,
    _In_ HANDLE Event,
    _In_ PPERIODIC_WAIT_CONTEXT Context)
{
    if (Wait)
        ok(UnregisterWaitEx(Wait, INVALID_HANDLE_VALUE), "UnregisterWaitEx failed, error %lu\n", GetLastError());
    if (Event)
        CloseHandle(Event);
    if (Context->TimeoutSemaphore)
        CloseHandle(Context->TimeoutSemaphore);
    if (Context->SignalSemaphore)
        CloseHandle(Context->SignalSemaphore);
}

static VOID
TestTimeoutRestartsTimer(
    _In_ ULONG Flags)
{
    PERIODIC_WAIT_CONTEXT Context;
    HANDLE Wait, Event;

    if (StartPeriodicWait(&Wait, &Event, &Context, TIMEOUT_PERIOD_MS, Flags))
    {
        ok(WaitForSingleObject(Context.TimeoutSemaphore, TEST_WAIT_MS) == WAIT_OBJECT_0,
           "Flags 0x%lx: the first timeout callback did not run\n", Flags);
        ok(WaitForSingleObject(Context.TimeoutSemaphore, TEST_WAIT_MS) == WAIT_OBJECT_0,
           "Flags 0x%lx: the timer did not restart after the first timeout\n", Flags);
        SetEvent(Event);
        ok(WaitForSingleObject(Context.SignalSemaphore, TEST_WAIT_MS) == WAIT_OBJECT_0,
           "Flags 0x%lx: the object was no longer waited on after a timeout\n", Flags);
    }
    StopPeriodicWait(Wait, Event, &Context);
}

static VOID
TestSignalRestartsTimer(
    _In_ ULONG Flags)
{
    PERIODIC_WAIT_CONTEXT Context;
    HANDLE Wait, Event;
    ULONGLONG Registered, Signaled, Delivered, Tick = ClockTick();

    QueryUnbiasedInterruptTime(&Registered);
    if (StartPeriodicWait(&Wait, &Event, &Context, SIGNAL_PERIOD_MS, Flags))
    {
        Sleep(SIGNAL_AFTER_MS);
        QueryUnbiasedInterruptTime(&Signaled);
        SetEvent(Event);
        ok(WaitForSingleObject(Context.SignalSemaphore, TEST_WAIT_MS) == WAIT_OBJECT_0,
           "Flags 0x%lx: the signal callback did not run\n", Flags);
        QueryUnbiasedInterruptTime(&Delivered);
        if (Delivered + Tick < Registered + MS_TO_100NS(SIGNAL_PERIOD_MS))
        {
            ok(WaitForSingleObject(Context.TimeoutSemaphore, TEST_WAIT_MS) == WAIT_OBJECT_0,
               "Flags 0x%lx: the timeout did not run after the signal\n", Flags);
            ok(Context.FirstTimeout + Tick >= Signaled + MS_TO_100NS(SIGNAL_PERIOD_MS),
               "Flags 0x%lx: the first timeout ran %I64u ms after the signal, before the restarted %u ms period\n",
               Flags, (Context.FirstTimeout - Signaled) / 10000, SIGNAL_PERIOD_MS);
        }
        else
        {
            skip("The signal took %I64u ms to arrive, longer than the period\n", (Delivered - Registered) / 10000);
        }
        ok(Context.Signals == 1, "Flags 0x%lx: expected 1 signal callback, got %ld\n", Flags, Context.Signals);
    }
    StopPeriodicWait(Wait, Event, &Context);
}

static VOID
TestZeroTimeout(
    _In_ ULONG Flags)
{
    PERIODIC_WAIT_CONTEXT Context;
    HANDLE Wait, Event;
    LONG Timeouts;

    if (StartPeriodicWait(&Wait, &Event, &Context, 0, Flags))
    {
        Sleep(ZERO_TIMEOUT_WINDOW_MS);
        ok(UnregisterWaitEx(Wait, INVALID_HANDLE_VALUE), "UnregisterWaitEx failed, error %lu\n", GetLastError());
        Wait = NULL;
        Timeouts = Context.Timeouts;
        ok(Timeouts >= 2 && Timeouts <= 400,
           "Flags 0x%lx: expected one zero timeout callback per clock tick, got %ld in %u ms\n", Flags, Timeouts, ZERO_TIMEOUT_WINDOW_MS);
    }
    StopPeriodicWait(Wait, Event, &Context);
}

static BOOL
EnableSystemTimePrivilege(VOID)
{
    TOKEN_PRIVILEGES Privileges;
    HANDLE Token;
    BOOL Result;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &Token))
        return FALSE;
    Privileges.PrivilegeCount = 1;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    Result = LookupPrivilegeValue(NULL, SE_SYSTEMTIME_NAME, &Privileges.Privileges[0].Luid) &&
             AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) &&
             GetLastError() == ERROR_SUCCESS;
    CloseHandle(Token);
    return Result;
}

static BOOL
ShiftSystemTime(
    _In_ LONGLONG Delta)
{
    FILETIME FileTime;
    SYSTEMTIME SystemTime;
    ULARGE_INTEGER Time;

    GetSystemTimeAsFileTime(&FileTime);
    Time.LowPart = FileTime.dwLowDateTime;
    Time.HighPart = FileTime.dwHighDateTime;
    Time.QuadPart += Delta;
    FileTime.dwLowDateTime = Time.LowPart;
    FileTime.dwHighDateTime = Time.HighPart;
    return FileTimeToSystemTime(&FileTime, &SystemTime) && SetSystemTime(&SystemTime);
}

static VOID
TestSystemTimeChange(
    _In_ ULONG Flags)
{
    static const LONGLONG Hour = 36000000000LL;
    PERIODIC_WAIT_CONTEXT Context, OtherContext;
    HANDLE Wait, Event, OtherWait, OtherEvent;
    ULONGLONG Registered, Tick = ClockTick();

    if (!EnableSystemTimePrivilege())
    {
        skip("SeSystemtimePrivilege is not available\n");
        return;
    }

    QueryUnbiasedInterruptTime(&Registered);
    if (StartPeriodicWait(&Wait, &Event, &Context, TIME_CHANGE_PERIOD_MS, Flags))
    {
        Sleep(32);
        if (ShiftSystemTime(Hour))
        {
            Sleep(64);
            if (StartPeriodicWait(&OtherWait, &OtherEvent, &OtherContext, INFINITE, WT_EXECUTEDEFAULT))
                Sleep(64);
            StopPeriodicWait(OtherWait, OtherEvent, &OtherContext);
            ok(ShiftSystemTime(-Hour), "Restoring the system time failed, error %lu\n", GetLastError());
            ok(WaitForSingleObject(Context.TimeoutSemaphore, TEST_WAIT_MS) == WAIT_OBJECT_0,
               "Flags 0x%lx: the timeout did not run\n", Flags);
            ok(Context.FirstTimeout + Tick >= Registered + MS_TO_100NS(TIME_CHANGE_PERIOD_MS),
               "Flags 0x%lx: the timeout ran %I64u ms after its registration, before its %u ms period, when the system time moved forward\n",
               Flags, (Context.FirstTimeout - Registered) / 10000, TIME_CHANGE_PERIOD_MS);
        }
        else
        {
            skip("SetSystemTime failed, error %lu\n", GetLastError());
        }
    }
    StopPeriodicWait(Wait, Event, &Context);
}

START_TEST(RegisterWaitPeriodic)
{
    TestTimeoutRestartsTimer(WT_EXECUTEDEFAULT);
    TestTimeoutRestartsTimer(WT_EXECUTEINWAITTHREAD);
    TestSignalRestartsTimer(WT_EXECUTEDEFAULT);
    TestZeroTimeout(WT_EXECUTEINWAITTHREAD);
    TestSystemTimeChange(WT_EXECUTEDEFAULT);
    TestSystemTimeChange(WT_EXECUTEONLYONCE | WT_EXECUTEINWAITTHREAD);
}
