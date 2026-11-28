/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that console display changes delivered through CSRSS leave no window manager state behind
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <apitest.h>
#include <winuser.h>
#include <ndk/exfuncs.h>
#include <ndk/pofuncs.h>
#include "window_counts.h"

/* Window lists are not compared: unrelated GUI activity fills and frees the cached list (gpwlCache) */
static BOOL
SameThreads(const WM_COUNTS *Left, const WM_COUNTS *Right)
{
    return Left->Infos == Right->Infos && Left->Queues == Right->Queues;
}

static BOOL
StableThreads(WM_COUNTS *Counts)
{
    WM_COUNTS Next;
    ULONG Tries;

    if (!ReadCounts(Counts))
        return FALSE;
    for (Tries = 0; Tries < 100; Tries++)
    {
        Sleep(200);
        if (!ReadCounts(&Next))
            return FALSE;
        if (SameThreads(&Next, Counts))
            return TRUE;
        *Counts = Next;
    }
    ok(0, "the thread infos and message queues did not settle\n");
    return FALSE;
}

static SETTLE_RESULT
SettledThreads(const WM_COUNTS *Expected, WM_COUNTS *Counts)
{
    DWORD Start = GetTickCount();

    for (;;)
    {
        if (!ReadCounts(Counts))
            return ReadFailed;
        if (SameThreads(Counts, Expected))
            return Settled;
        if (GetTickCount() - Start >= 10000)
            return NotSettled;
        Sleep(100);
    }
}

static BOOL
RequestDisplay(HWND Window, LONG State, ULONG Cycle, const WM_COUNTS *Expected)
{
    ULONG Deliveries = DisplayDeliveries;
    SETTLE_RESULT Result;
    WM_COUNTS After;

    DefWindowProcW(Window, WM_SYSCOMMAND, SC_MONITORPOWER, State ? -1 : 2);
    if (!WaitDisplayState(Deliveries, State, 10000))
    {
        ok(0, "cycle %lu: the display was not reported %s, state %ld after %lu deliveries\n", Cycle, State ? "on" : "off",
           DisplayState, DisplayDeliveries);
        return FALSE;
    }
    Result = SettledThreads(Expected, &After);
    ok(Result != ReadFailed, "cycle %lu: the window manager counts could not be read after the display went %s\n", Cycle,
       State ? "on" : "off");
    ok(Result != NotSettled,
       "cycle %lu: thread infos and message queues in use were %ld/%ld before the display went %s, %ld/%ld after\n", Cycle,
       Expected->Infos, Expected->Queues, State ? "on" : "off", After.Infos, After.Queues);
    return Result == Settled;
}

START_TEST(PowerCallout)
{
    EXECUTION_STATE Previous, Ignored;
    HPOWERNOTIFY Notify;
    WM_COUNTS Counts;
    NTSTATUS Status;
    HWND Window;
    ULONG Cycle, Deliveries;
    BOOL Failed = FALSE;

    Status = NtSetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED, &Previous);
    ok(Status == STATUS_SUCCESS, "the display could not be kept on: 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    Window = OpenDisplayWindow(&Notify);
    if (Window)
    {
        ok(WaitDisplayState(0, 1, 10000), "the display was not reported on, state %ld after %lu deliveries\n", DisplayState,
           DisplayDeliveries);
        if (DisplayState == 1 && StableThreads(&Counts))
        {
            for (Cycle = 0; Cycle < 2; Cycle++)
            {
                Failed = !RequestDisplay(Window, 0, Cycle, &Counts) || !RequestDisplay(Window, 1, Cycle, &Counts);
                if (Failed)
                    break;
            }
        }
        if (Failed)
        {
            WaitDisplayState(DisplayDeliveries, -1, 1000);
            Deliveries = DisplayDeliveries;
            DefWindowProcW(Window, WM_SYSCOMMAND, SC_MONITORPOWER, -1);
            if (DisplayState != 1)
                ok(WaitDisplayState(Deliveries, 1, 10000), "the display could not be turned back on after the failure, state %ld\n",
                   DisplayState);
            else if (!WaitDisplayState(Deliveries, 1, 1000))
                trace("on requested after the failure, recovery unconfirmed: the last delivered state was on\n");
        }
        CloseDisplayWindow(Window, Notify);
    }
    Status = NtSetThreadExecutionState(Previous, &Ignored);
    ok(Status == STATUS_SUCCESS, "the display request could not be restored: 0x%lx\n", Status);
}
