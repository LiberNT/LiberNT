/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Dispatching a WM_SYSTIMER that names no system timer of the thread calls no timer
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#ifndef WM_SYSTIMER
#define WM_SYSTIMER 0x0118
#endif

static LONG TimerCalls;

static VOID CALLBACK
CountTimer(HWND hwnd, UINT uMsg, UINT_PTR idEvent, DWORD dwTime)
{
    UNREFERENCED_PARAMETER(hwnd);
    UNREFERENCED_PARAMETER(uMsg);
    UNREFERENCED_PARAMETER(idEvent);
    UNREFERENCED_PARAMETER(dwTime);
    InterlockedIncrement(&TimerCalls);
}

static VOID
DispatchForged(HWND hwnd, WPARAM wParam, LPARAM lParam, PCSTR What)
{
    MSG Msg = { 0 };
    LRESULT Result;

    Msg.hwnd = hwnd;
    Msg.message = WM_SYSTIMER;
    Msg.wParam = wParam;
    Msg.lParam = lParam;
    TimerCalls = 0;
    SetLastError(0xdeadbeef);
    Result = DispatchMessageW(&Msg);
    ok(Result == 0, "%s: DispatchMessageW returned %Id\n", What, (INT_PTR)Result);
    ok(TimerCalls == 0, "%s: %ld timer calls\n", What, TimerCalls);
}

START_TEST(SystemTimerDispatch)
{
    HWND hwnd;
    UINT_PTR Windowless;

    hwnd = CreateWindowExW(0, L"STATIC", L"SystemTimerDispatch", WS_OVERLAPPEDWINDOW, 0, 0, 200, 100, NULL, NULL, NULL, NULL);
    ok(hwnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!hwnd)
        return;

    ok(SetTimer(hwnd, 7, 60000, CountTimer) == 7, "SetTimer failed: %lu\n", GetLastError());
    Windowless = SetTimer(NULL, 0, 60000, CountTimer);
    ok(Windowless != 0, "SetTimer without a window failed: %lu\n", GetLastError());

    DispatchForged(hwnd, 7, 0x1234, "the id of a normal timer");
    DispatchForged(hwnd, 7, (LPARAM)CountTimer, "the id and procedure of a normal timer");
    DispatchForged(hwnd, 0xffff, 0x1234, "an id the window has no timer for");
    DispatchForged(NULL, 0xffff, 0x1234, "no window");

    ok(CreateCaret(hwnd, NULL, 2, 10), "CreateCaret failed: %lu\n", GetLastError());
    ok(ShowCaret(hwnd), "ShowCaret failed: %lu\n", GetLastError());
    DispatchForged(hwnd, 7, 0x1234, "a normal timer's id while the caret blinks");

    ok(DestroyCaret(), "DestroyCaret failed: %lu\n", GetLastError());
    ok(KillTimer(hwnd, 7), "KillTimer failed: %lu\n", GetLastError());
    ok(KillTimer(NULL, Windowless), "KillTimer without a window failed: %lu\n", GetLastError());
    ok(DestroyWindow(hwnd), "DestroyWindow failed: %lu\n", GetLastError());
}
