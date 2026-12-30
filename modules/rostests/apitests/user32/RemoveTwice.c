/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for objects that are removed twice while they are in use
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define COMMAND_ID 100

static HHOOK Hook, NextHook;
static HWINEVENTHOOK EventHook;
static HACCEL Accelerators;
static UINT Calls, NextCalls;

static LRESULT CALLBACK
HookProc(int Code, WPARAM wParam, LPARAM lParam)
{
    if (!Calls++)
    {
        ok(UnhookWindowsHookEx(Hook), "UnhookWindowsHookEx failed with %lu\n", GetLastError());
        SetLastError(0xdeadbeef);
        ok(!UnhookWindowsHookEx(Hook), "a removed hook was removed again\n");
        ok(GetLastError() == ERROR_INVALID_HOOK_HANDLE, "error %lu\n", GetLastError());
    }
    return CallNextHookEx(Hook, Code, wParam, lParam);
}

static LRESULT CALLBACK
NextHookProc(int Code, WPARAM wParam, LPARAM lParam)
{
    NextCalls++;
    return CallNextHookEx(NextHook, Code, wParam, lParam);
}

static void
TestHook(void)
{
    MSG Message = { 0 };

    NextHook = SetWindowsHookExW(WH_MSGFILTER, NextHookProc, NULL, GetCurrentThreadId());
    Hook = SetWindowsHookExW(WH_MSGFILTER, HookProc, NULL, GetCurrentThreadId());
    ok(Hook && NextHook, "a hook is missing\n");
    Calls = NextCalls = 0;
    CallMsgFilterW(&Message, MSGF_USER);
    ok(Calls == 1 && NextCalls == 1, "calls %u %u\n", Calls, NextCalls);
    CallMsgFilterW(&Message, MSGF_USER);
    ok(Calls == 1 && NextCalls == 2, "calls %u %u\n", Calls, NextCalls);
    ok(UnhookWindowsHookEx(NextHook), "UnhookWindowsHookEx failed with %lu\n", GetLastError());
}

static void CALLBACK
EventProc(HWINEVENTHOOK Handle, DWORD Event, HWND hWnd, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    if (!Calls++)
    {
        ok(UnhookWinEvent(EventHook), "UnhookWinEvent failed with %lu\n", GetLastError());
        SetLastError(0xdeadbeef);
        ok(!UnhookWinEvent(EventHook), "a removed event hook was removed again\n");
        ok(GetLastError() == ERROR_INVALID_HANDLE, "error %lu\n", GetLastError());
    }
}

static void CALLBACK
NextEventProc(HWINEVENTHOOK Handle, DWORD Event, HWND hWnd, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    NextCalls++;
}

static void
TestEventHook(HWND hWnd)
{
    HWINEVENTHOOK NextEventHook;

    NextEventHook = SetWinEventHook(EVENT_OBJECT_HELPCHANGE, EVENT_OBJECT_HELPCHANGE, GetModuleHandleW(NULL), NextEventProc,
                                    GetCurrentProcessId(), GetCurrentThreadId(), WINEVENT_INCONTEXT);
    EventHook = SetWinEventHook(EVENT_OBJECT_HELPCHANGE, EVENT_OBJECT_HELPCHANGE, GetModuleHandleW(NULL), EventProc,
                                GetCurrentProcessId(), GetCurrentThreadId(), WINEVENT_INCONTEXT);
    ok(EventHook && NextEventHook, "an event hook is missing\n");
    Calls = NextCalls = 0;
    NotifyWinEvent(EVENT_OBJECT_HELPCHANGE, hWnd, OBJID_WINDOW, CHILDID_SELF);
    ok(Calls == 1, "calls %u\n", Calls);
    NextCalls = 0;
    NotifyWinEvent(EVENT_OBJECT_HELPCHANGE, hWnd, OBJID_WINDOW, CHILDID_SELF);
    ok(Calls == 1 && NextCalls == 1, "calls %u %u\n", Calls, NextCalls);
    ok(UnhookWinEvent(NextEventHook), "UnhookWinEvent failed with %lu\n", GetLastError());
}

static LRESULT CALLBACK
WindowProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_COMMAND && LOWORD(wParam) == COMMAND_ID)
    {
        Calls++;
        ok(DestroyAcceleratorTable(Accelerators), "DestroyAcceleratorTable failed with %lu\n", GetLastError());
        SetLastError(0xdeadbeef);
        ok(!DestroyAcceleratorTable(Accelerators), "a destroyed accelerator table was destroyed again\n");
        ok(GetLastError() == ERROR_INVALID_ACCEL_HANDLE, "error %lu\n", GetLastError());
        return 0;
    }
    return DefWindowProcW(hWnd, Message, wParam, lParam);
}

static void
TestAccelerators(HWND hWnd)
{
    ACCEL Accelerator = { FVIRTKEY, VK_F5, COMMAND_ID };
    MSG Message = { hWnd, WM_KEYDOWN, VK_F5, 1 };

    Accelerators = CreateAcceleratorTableW(&Accelerator, 1);
    ok(Accelerators != NULL, "CreateAcceleratorTable failed with %lu\n", GetLastError());
    Calls = 0;
    ok(TranslateAcceleratorW(hWnd, Accelerators, &Message), "TranslateAccelerator failed with %lu\n", GetLastError());
    ok(Calls == 1, "calls %u\n", Calls);
    ok(!TranslateAcceleratorW(hWnd, Accelerators, &Message), "a destroyed accelerator table was used\n");
    ok(Calls == 1, "calls %u\n", Calls);
}

START_TEST(RemoveTwice)
{
    WNDCLASSW Class = { 0 };
    HWND hWnd;

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"RemoveTwice";
    ok(RegisterClassW(&Class), "RegisterClass failed with %lu\n", GetLastError());
    hWnd = CreateWindowW(L"RemoveTwice", L"RemoveTwice", WS_OVERLAPPED, 0, 0, 100, 100, NULL, NULL, Class.hInstance, NULL);
    ok(hWnd != NULL, "CreateWindow failed with %lu\n", GetLastError());

    TestAccelerators(hWnd);
    TestEventHook(hWnd);
    TestHook();

    DestroyWindow(hWnd);
    UnregisterClassW(L"RemoveTwice", Class.hInstance);
}
