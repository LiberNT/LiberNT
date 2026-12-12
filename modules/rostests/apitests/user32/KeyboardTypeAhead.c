/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that queued keyboard input goes to the focus window at the time it is retrieved
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define CLASSNAME L"KeyboardTypeAhead"
#define MARKER_KEY VK_F8

static HWND s_Edit1, s_Edit2;
static WNDPROC s_OldProc;
static UINT s_Moved;
static HANDLE s_MarkerDown, s_MarkerUp;

static LRESULT CALLBACK
EditProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == WM_KEYDOWN && wParam == VK_F2)
    {
        s_Moved++;
        SetFocus(s_Edit2);
        return 0;
    }
    return CallWindowProcW(s_OldProc, hwnd, uMsg, wParam, lParam);
}

/* The input of one SendInput call is hooked and queued event by event, in order */
static LRESULT CALLBACK
MarkerHookProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    const KBDLLHOOKSTRUCT *Key = (const KBDLLHOOKSTRUCT *)lParam;

    if (nCode == HC_ACTION && Key->vkCode == MARKER_KEY)
        SetEvent((Key->flags & LLKHF_UP) ? s_MarkerUp : s_MarkerDown);
    return CallNextHookEx(NULL, nCode, wParam, lParam);
}

static DWORD WINAPI
HookThread(PVOID Param)
{
    HANDLE Ready = Param;
    HHOOK Hook;
    MSG Msg;

    Hook = SetWindowsHookExW(WH_KEYBOARD_LL, MarkerHookProc, GetModuleHandleW(NULL), 0);
    ok(Hook != NULL, "SetWindowsHookExW failed with error %lu\n", GetLastError());
    PeekMessageW(&Msg, NULL, 0, 0, PM_NOREMOVE);
    SetEvent(Ready);
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    if (Hook)
        UnhookWindowsHookEx(Hook);
    return 0;
}

static void
KeyInput(INPUT *Input, WORD Vk, WCHAR Char, BOOL Up)
{
    ZeroMemory(Input, sizeof(*Input));
    Input->type = INPUT_KEYBOARD;
    Input->ki.wVk = Vk;
    Input->ki.wScan = Char;
    Input->ki.dwFlags = (Char ? KEYEVENTF_UNICODE : 0) | (Up ? KEYEVENTF_KEYUP : 0);
}

static void
PumpMessages(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Msg);
        DispatchMessageW(&Msg);
    }
}

START_TEST(KeyboardTypeAhead)
{
    WNDCLASSW wc = { 0 };
    HWND hwnd;
    INPUT Input[7];
    WCHAR Text1[16], Text2[16];
    HANDLE Ready, Thread;
    DWORD ThreadId;

    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = CLASSNAME;
    ok(RegisterClassW(&wc) != 0, "RegisterClassW failed with error %lu\n", GetLastError());
    hwnd = CreateWindowW(CLASSNAME, CLASSNAME, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 300, 150, NULL, NULL, wc.hInstance, NULL);
    ok(hwnd != NULL, "CreateWindowW failed with error %lu\n", GetLastError());
    if (!hwnd)
        return;
    s_Edit1 = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER, 10, 10, 200, 24, hwnd, (HMENU)1, wc.hInstance, NULL);
    s_Edit2 = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER, 10, 50, 200, 24, hwnd, (HMENU)2, wc.hInstance, NULL);
    s_OldProc = (WNDPROC)SetWindowLongPtrW(s_Edit1, GWLP_WNDPROC, (LONG_PTR)EditProc);

    SetForegroundWindow(hwnd);
    SetFocus(s_Edit1);
    PumpMessages();
    if (GetForegroundWindow() != hwnd || GetFocus() != s_Edit1)
    {
        skip("the test window is not the foreground window with the keyboard focus\n");
        DestroyWindow(hwnd);
        UnregisterClassW(CLASSNAME, wc.hInstance);
        return;
    }

    s_MarkerDown = CreateEventW(NULL, FALSE, FALSE, NULL);
    s_MarkerUp = CreateEventW(NULL, FALSE, FALSE, NULL);
    Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, HookThread, Ready, 0, &ThreadId);
    ok(Thread != NULL, "CreateThread failed with error %lu\n", GetLastError());
    if (!Thread)
        return;
    ok(WaitForSingleObject(Ready, 5000) == WAIT_OBJECT_0, "the hook thread did not start\n");

    KeyInput(&Input[0], VK_F2, 0, FALSE);
    KeyInput(&Input[1], VK_F2, 0, TRUE);
    KeyInput(&Input[2], 0, L'a', FALSE);
    KeyInput(&Input[3], 0, L'a', TRUE);
    KeyInput(&Input[4], 0, L'b', FALSE);
    KeyInput(&Input[5], 0, L'b', TRUE);
    KeyInput(&Input[6], MARKER_KEY, 0, FALSE);
    ok(SendInput(_countof(Input), Input, sizeof(INPUT)) == _countof(Input), "SendInput failed with error %lu\n", GetLastError());

    /* Nothing is retrieved until every key before the marker is in the queue */
    ok(WaitForSingleObject(s_MarkerDown, 5000) == WAIT_OBJECT_0, "the keys were not queued\n");

    KeyInput(&Input[0], MARKER_KEY, 0, TRUE);
    ok(SendInput(1, Input, sizeof(INPUT)) == 1, "SendInput failed with error %lu\n", GetLastError());
    ok(WaitForSingleObject(s_MarkerUp, 5000) == WAIT_OBJECT_0, "the marker key was not released\n");
    PumpMessages();

    Text1[0] = Text2[0] = UNICODE_NULL;
    GetWindowTextW(s_Edit1, Text1, _countof(Text1));
    GetWindowTextW(s_Edit2, Text2, _countof(Text2));
    ok(s_Moved == 1, "the focus change ran %u times\n", s_Moved);
    ok(GetFocus() == s_Edit2, "the focus is %p, expected %p\n", GetFocus(), s_Edit2);
    ok(!wcscmp(Text1, L""), "the first edit got \"%ls\"\n", Text1);
    ok(!wcscmp(Text2, L"ab"), "the second edit got \"%ls\", expected \"ab\"\n", Text2);

    PostThreadMessageW(ThreadId, WM_QUIT, 0, 0);
    WaitForSingleObject(Thread, 5000);
    CloseHandle(Thread);
    CloseHandle(Ready);
    CloseHandle(s_MarkerUp);
    CloseHandle(s_MarkerDown);
    DestroyWindow(hwnd);
    UnregisterClassW(CLASSNAME, wc.hInstance);
}
