/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests hooks that are passed on without the structure they come with
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static HHOOK FirstHook, NextHook;
static int PassedCode, NextCode, NextCalls;
static WPARAM NextWParam;
static LPARAM PassedLParam, NextLParam;
static BOOL Passing;
static LRESULT PassedResult;

static LRESULT CALLBACK NextProc(int Code, WPARAM wParam, LPARAM lParam)
{
    if (Passing)
    {
        NextCalls++;
        NextCode = Code;
        NextWParam = wParam;
        NextLParam = lParam;
        return 0x77;
    }
    return CallNextHookEx(NextHook, Code, wParam, lParam);
}

static LRESULT CALLBACK FirstProc(int Code, WPARAM wParam, LPARAM lParam)
{
    if (PassedCode != -1 && !Passing)
    {
        Passing = TRUE;
        PassedResult = CallNextHookEx(FirstHook, PassedCode, 0x1234, PassedLParam);
        Passing = FALSE;
        PassedCode = -1;
    }
    return CallNextHookEx(FirstHook, Code, wParam, lParam);
}

static void SetHooks(int Id)
{
    BOOL LowLevel = Id == WH_KEYBOARD_LL || Id == WH_MOUSE_LL;
    HMODULE Module = LowLevel ? GetModuleHandleW(NULL) : NULL;
    DWORD Thread = LowLevel ? 0 : GetCurrentThreadId();

    PassedCode = -1;
    NextHook = SetWindowsHookExW(Id, NextProc, Module, Thread);
    FirstHook = SetWindowsHookExW(Id, FirstProc, Module, Thread);
    ok(NextHook && FirstHook, "hook %d: error %lu\n", Id, GetLastError());
}

static void RemoveHooks(void)
{
    UnhookWindowsHookEx(FirstHook);
    UnhookWindowsHookEx(NextHook);
}

static void Arm(int Code)
{
    NextCalls = 0;
    NextCode = -1;
    NextWParam = 0;
    NextLParam = 0xdead;
    PassedLParam = 0;
    PassedResult = 0xdead;
    PassedCode = Code;
}

static void CheckPassed(const char *What, int Code, BOOL Called)
{
    ok(PassedCode == -1, "%s: the first hook was not called\n", What);
    PassedCode = -1;
    ok(NextCalls == Called, "%s: the next hook was called %d times\n", What, NextCalls);
    ok(PassedResult == (Called ? 0x77 : 0), "%s: returned %p\n", What, (void *)PassedResult);
    if (!Called)
        return;
    ok(NextCode == Code, "%s: code %d\n", What, NextCode);
    ok(NextWParam == 0x1234, "%s: wParam %p\n", What, (void *)NextWParam);
    ok(NextLParam == 0, "%s: lParam %p\n", What, (void *)NextLParam);
}

START_TEST(HookNullPointer)
{
    static const struct { int Code; const char *Name; BOOL Called; } Cbt[] =
    {
        { HCBT_MOVESIZE, "HCBT_MOVESIZE", FALSE }, { HCBT_ACTIVATE, "HCBT_ACTIVATE", FALSE },
        { HCBT_CLICKSKIPPED, "HCBT_CLICKSKIPPED", FALSE }, { HCBT_CREATEWND, "HCBT_CREATEWND", FALSE },
        { HCBT_KEYSKIPPED, "HCBT_KEYSKIPPED", TRUE }, { HCBT_SETFOCUS, "HCBT_SETFOCUS", TRUE },
    };
    HWND Window, Child;
    LRESULT Result;
    RECT Rect = { 1, 2, 3, 4 };
    MSG Message;
    UINT i;

    Window = CreateWindowExW(0, L"Static", L"hooks", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 100, NULL, NULL, NULL, NULL);
    Child = CreateWindowExW(0, L"Button", L"child", WS_CHILD | WS_VISIBLE, 0, 0, 20, 20, Window, NULL, NULL, NULL);
    ok(Window && Child, "windows: error %lu\n", GetLastError());

    SetHooks(WH_CBT);
    for (i = 0; i < 12; i++)
    {
        Passing = TRUE;
        NextCalls = 0;
        Result = DefWindowProcW(Window, 0x3ff, i, i & 1 ? (LPARAM)&Rect : 0);
        ok(Result == 0, "message 0x3ff, %u: returned %p\n", i, (void *)Result);
        ok(NextCalls == 0, "message 0x3ff, %u: called a hook\n", i);
        Result = DefWindowProcW(Window, 0x3ff, i, i & 1 ? 0 : (LPARAM)&Rect);
        ok(Result == 0, "message 0x3ff, %u: returned %p\n", i, (void *)Result);
        ok(NextCalls == 0, "message 0x3ff, %u: called a hook\n", i);
        Passing = FALSE;
    }
    for (i = 0; i < ARRAYSIZE(Cbt); i++)
    {
        SetFocus(i & 1 ? Window : Child);
        Arm(Cbt[i].Code);
        SetFocus(i & 1 ? Child : Window);
        CheckPassed(Cbt[i].Name, Cbt[i].Code, Cbt[i].Called);
    }
    RemoveHooks();

    SetHooks(WH_GETMESSAGE);
    PostMessageW(Window, WM_USER, 0, 0);
    Arm(HC_ACTION);
    ok(PeekMessageW(&Message, Window, WM_USER, WM_USER, PM_REMOVE), "no message\n");
    CheckPassed("WH_GETMESSAGE", HC_ACTION, FALSE);
    RemoveHooks();

    SetHooks(WH_MSGFILTER);
    Arm(MSGF_DIALOGBOX);
    CallMsgFilterW(&Message, MSGF_DIALOGBOX);
    CheckPassed("WH_MSGFILTER", MSGF_DIALOGBOX, FALSE);
    RemoveHooks();

    SetHooks(WH_KEYBOARD_LL);
    Arm(HC_ACTION);
    keybd_event(VK_F20, 0, 0, 0);
    keybd_event(VK_F20, 0, KEYEVENTF_KEYUP, 0);
    CheckPassed("WH_KEYBOARD_LL", HC_ACTION, FALSE);
    RemoveHooks();

    SetHooks(WH_MOUSE_LL);
    Arm(HC_ACTION);
    mouse_event(MOUSEEVENTF_MOVE, 1, 1, 0, 0);
    CheckPassed("WH_MOUSE_LL", HC_ACTION, FALSE);
    RemoveHooks();
    DestroyWindow(Window);
}
