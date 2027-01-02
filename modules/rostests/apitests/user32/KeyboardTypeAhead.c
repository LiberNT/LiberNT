/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that queued keyboard input goes to the focus window at the time it is retrieved
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <strsafe.h>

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

static HANDLE
StartMarkerThread(PDWORD ThreadId)
{
    HANDLE Ready, Thread;

    s_MarkerDown = CreateEventW(NULL, FALSE, FALSE, NULL);
    s_MarkerUp = CreateEventW(NULL, FALSE, FALSE, NULL);
    Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, HookThread, Ready, 0, ThreadId);
    ok(Thread != NULL, "CreateThread failed with error %lu\n", GetLastError());
    if (Thread)
        ok(WaitForSingleObject(Ready, 5000) == WAIT_OBJECT_0, "the hook thread did not start\n");
    CloseHandle(Ready);
    return Thread;
}

static void
StopMarkerThread(HANDLE Thread, DWORD ThreadId)
{
    PostThreadMessageW(ThreadId, WM_QUIT, 0, 0);
    WaitForSingleObject(Thread, 5000);
    CloseHandle(Thread);
    CloseHandle(s_MarkerUp);
    CloseHandle(s_MarkerDown);
}

/* Nothing is retrieved until every key before the marker is in the queue */
static void
QueueKeys(INPUT *Input, UINT Count)
{
    KeyInput(&Input[Count], MARKER_KEY, 0, FALSE);
    ok(SendInput(Count + 1, Input, sizeof(INPUT)) == Count + 1, "SendInput failed with error %lu\n", GetLastError());
    ok(WaitForSingleObject(s_MarkerDown, 5000) == WAIT_OBJECT_0, "the keys were not queued\n");
    KeyInput(&Input[0], MARKER_KEY, 0, TRUE);
    ok(SendInput(1, Input, sizeof(INPUT)) == 1, "SendInput failed with error %lu\n", GetLastError());
    ok(WaitForSingleObject(s_MarkerUp, 5000) == WAIT_OBJECT_0, "the marker key was not released\n");
}

START_TEST(KeyboardTypeAhead)
{
    WNDCLASSW wc = { 0 };
    HWND hwnd;
    INPUT Input[7];
    WCHAR Text1[16], Text2[16];
    HANDLE Thread;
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

    Thread = StartMarkerThread(&ThreadId);
    if (!Thread)
        return;

    KeyInput(&Input[0], VK_F2, 0, FALSE);
    KeyInput(&Input[1], VK_F2, 0, TRUE);
    KeyInput(&Input[2], 0, L'a', FALSE);
    KeyInput(&Input[3], 0, L'a', TRUE);
    KeyInput(&Input[4], 0, L'b', FALSE);
    KeyInput(&Input[5], 0, L'b', TRUE);
    QueueKeys(Input, 6);
    PumpMessages();

    Text1[0] = Text2[0] = UNICODE_NULL;
    GetWindowTextW(s_Edit1, Text1, _countof(Text1));
    GetWindowTextW(s_Edit2, Text2, _countof(Text2));
    ok(s_Moved == 1, "the focus change ran %u times\n", s_Moved);
    ok(GetFocus() == s_Edit2, "the focus is %p, expected %p\n", GetFocus(), s_Edit2);
    ok(!wcscmp(Text1, L""), "the first edit got \"%ls\"\n", Text1);
    ok(!wcscmp(Text2, L"ab"), "the second edit got \"%ls\", expected \"ab\"\n", Text2);

    StopMarkerThread(Thread, ThreadId);
    DestroyWindow(hwnd);
    UnregisterClassW(CLASSNAME, wc.hInstance);
}

#define FOCUS_CLASS L"KeyboardFocusGone"

typedef enum
{
    DestroyFocus,
    DestroyFocusOfDisabledParent,
    DestroyFocusInDisabledContainer,
    DestroyContainer,
    DestroyDisabledContainer,
    DestroyFocusHookRefuses,
    DestroyFocusThenFocusOther,
    DestroyEverything,
} FOCUS_ACTION;

static HWND s_Top, s_Container, s_Focus, s_Other;
static FOCUS_ACTION s_Action;
static CHAR s_Keys[256];
static BOOL s_Refuse;

static LRESULT CALLBACK
RefuseFocusProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    if (nCode == HCBT_SETFOCUS && s_Refuse)
        return 1;
    return CallNextHookEx(NULL, nCode, wParam, lParam);
}

static void
RunFocusAction(void)
{
    HHOOK Hook;

    switch (s_Action)
    {
        case DestroyFocus:
            DestroyWindow(s_Focus);
            break;
        case DestroyFocusOfDisabledParent:
            EnableWindow(s_Top, FALSE);
            DestroyWindow(s_Focus);
            EnableWindow(s_Top, TRUE);
            break;
        case DestroyFocusInDisabledContainer:
            EnableWindow(s_Container, FALSE);
            DestroyWindow(s_Focus);
            break;
        case DestroyContainer:
            DestroyWindow(s_Container);
            break;
        case DestroyDisabledContainer:
            EnableWindow(s_Container, FALSE);
            DestroyWindow(s_Container);
            break;
        case DestroyFocusHookRefuses:
            Hook = SetWindowsHookExW(WH_CBT, RefuseFocusProc, NULL, GetCurrentThreadId());
            s_Refuse = TRUE;
            DestroyWindow(s_Focus);
            s_Refuse = FALSE;
            UnhookWindowsHookEx(Hook);
            break;
        case DestroyFocusThenFocusOther:
            EnableWindow(s_Container, FALSE);
            DestroyWindow(s_Focus);
            SetFocus(s_Other);
            break;
        case DestroyEverything:
            EnableWindow(s_Container, FALSE);
            DestroyWindow(s_Top);
            break;
    }
}

static LRESULT CALLBACK
FocusProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    size_t Length = strlen(s_Keys);

    if (uMsg != WM_KEYDOWN && uMsg != WM_KEYUP && uMsg != WM_SYSKEYDOWN && uMsg != WM_SYSKEYUP)
        return DefWindowProcW(hwnd, uMsg, wParam, lParam);
    StringCbPrintfA(s_Keys + Length, sizeof(s_Keys) - Length, "%s%s%s %Ix", Length ? ", " : "",
                    hwnd == s_Top ? "top" : hwnd == s_Container ? "container" : hwnd == s_Focus ? "focus" : "other",
                    uMsg == WM_KEYDOWN ? " down" : uMsg == WM_KEYUP ? " up" : uMsg == WM_SYSKEYDOWN ? " sysdown" : " sysup",
                    wParam);
    if (uMsg == WM_KEYDOWN && wParam == 'A')
        RunFocusAction();
    return 0;
}

START_TEST(KeyboardFocusGone)
{
    static const struct
    {
        FOCUS_ACTION Action;
        PCSTR Keys;
    } Cases[] =
    {
        { DestroyFocus, "focus down 41, container up 41, container down 77, container up 77" },
        { DestroyFocusOfDisabledParent, "focus down 41, top sysup 41, top sysdown 77, top sysup 77" },
        { DestroyFocusInDisabledContainer, "focus down 41, top sysup 41, top sysdown 77, top sysup 77" },
        { DestroyContainer, "focus down 41, top up 41, top down 77, top up 77" },
        { DestroyDisabledContainer, "focus down 41, top sysup 41, top sysdown 77, top sysup 77" },
        { DestroyFocusHookRefuses, "focus down 41, top sysup 41, top sysdown 77, top sysup 77" },
        { DestroyFocusThenFocusOther, "focus down 41, other up 41, other down 77, other up 77" },
        { DestroyEverything, "focus down 41" },
    };
    WNDCLASSW Class = { 0 };
    INPUT Input[3];
    HANDLE Thread;
    DWORD ThreadId;
    ULONG i;

    Class.lpfnWndProc = FocusProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = FOCUS_CLASS;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed with error %lu\n", GetLastError());
    Thread = StartMarkerThread(&ThreadId);
    if (!Thread)
        return;

    for (i = 0; i < _countof(Cases); i++)
    {
        s_Action = Cases[i].Action;
        s_Keys[0] = ANSI_NULL;
        s_Top = CreateWindowW(FOCUS_CLASS, L"top", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 300, 200, NULL, NULL,
                              Class.hInstance, NULL);
        s_Container = CreateWindowW(FOCUS_CLASS, L"container", WS_CHILD | WS_VISIBLE, 0, 0, 100, 100, s_Top, NULL,
                                    Class.hInstance, NULL);
        s_Focus = CreateWindowW(FOCUS_CLASS, L"focus", WS_CHILD | WS_VISIBLE, 0, 0, 50, 50,
                                s_Action == DestroyFocusOfDisabledParent ? s_Top : s_Container, NULL,
                                Class.hInstance, NULL);
        s_Other = CreateWindowW(FOCUS_CLASS, L"other", WS_CHILD | WS_VISIBLE, 100, 0, 50, 50, s_Top, NULL,
                                Class.hInstance, NULL);
        ok(s_Top && s_Container && s_Focus && s_Other, "%lu: CreateWindowW failed with error %lu\n", i, GetLastError());
        SetForegroundWindow(s_Top);
        SetFocus(s_Focus);
        PumpMessages();
        if (GetForegroundWindow() != s_Top || GetFocus() != s_Focus)
        {
            skip("%lu: the test window is not the foreground window with the keyboard focus\n", i);
            DestroyWindow(s_Top);
            continue;
        }

        KeyInput(&Input[0], 'A', 0, FALSE);
        KeyInput(&Input[1], 'A', 0, TRUE);
        QueueKeys(Input, 2);
        PumpMessages();
        ok(!strcmp(s_Keys, Cases[i].Keys), "%lu: got \"%s\", expected \"%s\"\n", i, s_Keys, Cases[i].Keys);
        if (IsWindow(s_Top))
            DestroyWindow(s_Top);
        PumpMessages();
    }

    StopMarkerThread(Thread, ThreadId);
    UnregisterClassW(FOCUS_CLASS, Class.hInstance);
}
