/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An exception in a timer procedure ends the procedure, whichever way the message is dispatched
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

typedef LRESULT (WINAPI *PDISPATCH)(const MSG *);

static PDISPATCH Dispatch;
static LONG Calls;
static LONG Passed;
static HWND TimerWindow;

static VOID CALLBACK
FaultingTimer(HWND hwnd, UINT uMsg, UINT_PTR idEvent, DWORD dwTime)
{
    UNREFERENCED_PARAMETER(hwnd);
    UNREFERENCED_PARAMETER(uMsg);
    UNREFERENCED_PARAMETER(idEvent);
    UNREFERENCED_PARAMETER(dwTime);
    Calls++;
    *(volatile int *)NULL = 0;
    Passed++;
}

static VOID CALLBACK
NestingTimer(HWND hwnd, UINT uMsg, UINT_PTR idEvent, DWORD dwTime)
{
    MSG Msg = { 0 };

    UNREFERENCED_PARAMETER(uMsg);
    UNREFERENCED_PARAMETER(idEvent);
    UNREFERENCED_PARAMETER(dwTime);
    Msg.hwnd = hwnd;
    Msg.message = WM_TIMER;
    Msg.wParam = 7;
    Msg.lParam = (LPARAM)FaultingTimer;
    Dispatch(&Msg);
    Calls += 10;
    *(volatile int *)NULL = 0;
    Passed++;
}

static VOID
TestDispatch(PCSTR Name, PDISPATCH Function, TIMERPROC Proc, UINT_PTR Id, LONG Expected)
{
    DPI_AWARENESS_CONTEXT Before = GetThreadDpiAwarenessContext();
    MSG Msg = { 0 };
    LRESULT Result;

    Dispatch = Function;
    Calls = 0;
    Passed = 0;
    Msg.hwnd = TimerWindow;
    Msg.message = WM_TIMER;
    Msg.wParam = Id;
    Msg.lParam = (LPARAM)Proc;
    Result = Function(&Msg);
    ok(Result == 0, "%s: returned %Id\n", Name, (INT_PTR)Result);
    ok(Calls == Expected, "%s: calls %ld, expected %ld\n", Name, Calls, Expected);
    ok(Passed == 0, "%s: %ld procedures went on\n", Name, Passed);
    ok(AreDpiAwarenessContextsEqual(GetThreadDpiAwarenessContext(), Before), "%s: the DPI context changed\n", Name);
}

START_TEST(TimerProcException)
{
    PDISPATCH pNtUserDispatchMessage;
    DPI_AWARENESS_CONTEXT Old;

    pNtUserDispatchMessage = (PDISPATCH)GetProcAddress(LoadLibraryW(L"win32u.dll"), "NtUserDispatchMessage");
    ok(pNtUserDispatchMessage != NULL, "no NtUserDispatchMessage\n");
    if (!pNtUserDispatchMessage)
        return;

    Old = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
    ok(Old != NULL, "SetThreadDpiAwarenessContext failed: %lu\n", GetLastError());
    TimerWindow = CreateWindowExW(0, L"STATIC", L"TimerProcException", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    ok(TimerWindow != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!TimerWindow)
        return;

    ok(SetTimer(TimerWindow, 7, USER_TIMER_MAXIMUM, FaultingTimer) == 7, "SetTimer failed: %lu\n", GetLastError());
    ok(SetTimer(TimerWindow, 8, USER_TIMER_MAXIMUM, NestingTimer) == 8, "SetTimer failed: %lu\n", GetLastError());

    TestDispatch("DispatchMessageW", DispatchMessageW, FaultingTimer, 7, 1);
    TestDispatch("DispatchMessageA", DispatchMessageA, FaultingTimer, 7, 1);
    TestDispatch("DispatchMessageW, nested", DispatchMessageW, NestingTimer, 8, 11);
    TestDispatch("NtUserDispatchMessage", pNtUserDispatchMessage, FaultingTimer, 7, 1);
    TestDispatch("NtUserDispatchMessage, nested", pNtUserDispatchMessage, NestingTimer, 8, 11);

    KillTimer(TimerWindow, 7);
    KillTimer(TimerWindow, 8);
    DestroyWindow(TimerWindow);
    SetThreadDpiAwarenessContext(Old);
}
