/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the input indicator follows the focus into a child window of another thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ime/indicml.h>
#include <inputindicator.h>

#define TEST_WNDCLASS L"InputModeFocus"
#define WM_INDICATOR_WINDOW_ACTIVATE (WM_USER + 10300)
#define WM_FOCUS  WM_APP
#define WM_FLUSH  (WM_APP + 1)
#define ANSWER_LIMIT 30000

typedef struct _WINDOWS
{
    HWND Parent;
    DWORD Style;
    HWND Window;
    HWND Tip;
    LONG Refreshes;
    HANDLE Event;
    HANDLE Thread;
} WINDOWS;

static WINDOWS s_Host, s_Child, s_Background, s_Sync;

static LRESULT CALLBACK
TipProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_INPUTINDICATOR_REFRESH)
    {
        WINDOWS *Windows = Window == s_Host.Tip ? &s_Host :
                           Window == s_Child.Tip ? &s_Child :
                           Window == s_Background.Tip ? &s_Background : &s_Sync;

        InterlockedIncrement(&Windows->Refreshes);
        if (Windows == &s_Sync)
            SetEvent(s_Sync.Event);
        return 0;
    }
    if (Message == WM_FLUSH)
    {
        SetEvent((HANDLE)lParam);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static LRESULT CALLBACK
WindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    switch (Message)
    {
        case WM_FOCUS:
            SetFocus(Window);
            return GetFocus() == Window;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void
Create(WINDOWS *Windows)
{
    Windows->Tip = CreateWindowW(INPUTINDICATOR_TIP_WNDCLASS, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    Windows->Window = CreateWindowExW(Windows->Parent || Windows == &s_Host ? 0 : WS_EX_NOACTIVATE,
                                      TEST_WNDCLASS, L"InputModeFocus", Windows->Style, 10, 10, 300, 200,
                                      Windows->Parent, NULL, NULL, NULL);
    ShowWindow(Windows->Window, SW_SHOWNOACTIVATE);
}

static DWORD WINAPI
WindowThread(PVOID Param)
{
    WINDOWS *Windows = (WINDOWS *)Param;
    MSG Msg;

    Create(Windows);
    SetEvent(Windows->Event);
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    DestroyWindow(Windows->Window);
    DestroyWindow(Windows->Tip);
    return 0;
}

static void
Pump(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static BOOL
Wait(HANDLE Object)
{
    const ULONGLONG Start = GetTickCount64();
    ULONGLONG Elapsed;
    DWORD Result;

    while ((Elapsed = GetTickCount64() - Start) < ANSWER_LIMIT)
    {
        Result = MsgWaitForMultipleObjects(1, &Object, FALSE, ANSWER_LIMIT - (DWORD)Elapsed, QS_ALLINPUT);
        if (Result == WAIT_OBJECT_0)
            return TRUE;
        if (Result != WAIT_OBJECT_0 + 1)
        {
            ok(0, "The wait returned %lu, error %lu\n", Result, GetLastError());
            return FALSE;
        }
        Pump();
    }
    ok(0, "The wait took longer than %u ms\n", ANSWER_LIMIT);
    return FALSE;
}

static BOOL
StartWindows(WINDOWS *Windows)
{
    Windows->Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Windows->Event != NULL, "CreateEventW failed, error %lu\n", GetLastError());
    if (!Windows->Event)
        return FALSE;
    Windows->Thread = CreateThread(NULL, 0, WindowThread, Windows, 0, NULL);
    ok(Windows->Thread != NULL, "CreateThread failed, error %lu\n", GetLastError());
    if (!Windows->Thread || !Wait(Windows->Event))
        return FALSE;
    ok(Windows->Window && Windows->Tip, "windows %p %p\n", Windows->Window, Windows->Tip);
    return Windows->Window && Windows->Tip;
}

static BOOL
StopWindows(WINDOWS *Windows)
{
    BOOL Stopped = TRUE;

    if (Windows->Thread)
    {
        ok(PostThreadMessageW(GetThreadId(Windows->Thread), WM_QUIT, 0, 0), "PostThreadMessageW failed, error %lu\n",
           GetLastError());
        Stopped = Wait(Windows->Thread);
        CloseHandle(Windows->Thread);
    }
    if (Windows->Event)
        CloseHandle(Windows->Event);
    return Stopped;
}

static BOOL
PostAndWait(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, HANDLE Event)
{
    BOOL Posted = PostMessageW(Window, Message, wParam, lParam);

    ok(Posted, "PostMessageW(%p, %u) failed, error %lu\n", Window, Message, GetLastError());
    return Posted && Wait(Event);
}

static BOOL
SyncIndicator(HWND Indicator)
{
    if (!PostAndWait(Indicator, WM_INDICATOR_WINDOW_ACTIVATE, (WPARAM)s_Sync.Window, 0, s_Sync.Event) ||
        !PostAndWait(s_Child.Tip, WM_FLUSH, 0, (LPARAM)s_Child.Event, s_Child.Event) ||
        !PostAndWait(s_Background.Tip, WM_FLUSH, 0, (LPARAM)s_Background.Event, s_Background.Event))
    {
        return FALSE;
    }
    Pump();
    return TRUE;
}

static void
TestFocus(HWND Indicator)
{
    DWORD_PTR HasFocus = FALSE;
    LRESULT Answered;
    LONG Before;

    SetForegroundWindow(s_Host.Window);
    SetFocus(s_Host.Window);
    ok(GetForegroundWindow() == s_Host.Window, "foreground window %p\n", GetForegroundWindow());
    ok(GetFocus() == s_Host.Window, "focus window %p\n", GetFocus());
    if (!SyncIndicator(Indicator))
        return;

    Before = s_Child.Refreshes;
    Answered = SendMessageTimeoutW(s_Child.Window, WM_FOCUS, 0, 0, SMTO_NORMAL, ANSWER_LIMIT, &HasFocus);
    ok(Answered != 0, "the child did not answer, error %lu\n", GetLastError());
    if (!Answered)
        return;
    ok(HasFocus, "the child has no focus\n");
    ok(GetForegroundWindow() == s_Host.Window, "foreground window %p\n", GetForegroundWindow());
    if (!SyncIndicator(Indicator))
        return;
    ok(s_Child.Refreshes > Before, "the indicator did not ask the thread of the child with the focus\n");

    Before = s_Host.Refreshes;
    SetFocus(s_Host.Window);
    ok(GetFocus() == s_Host.Window, "focus window %p\n", GetFocus());
    if (!SyncIndicator(Indicator))
        return;
    ok(s_Host.Refreshes > Before, "the indicator did not ask the thread of the host with the focus\n");

    Before = s_Background.Refreshes;
    NotifyWinEvent(EVENT_OBJECT_FOCUS, s_Background.Window, OBJID_CLIENT, CHILDID_SELF);
    ok(GetForegroundWindow() == s_Host.Window, "foreground window %p\n", GetForegroundWindow());
    if (!SyncIndicator(Indicator))
        return;
    ok(s_Background.Refreshes == Before, "the indicator asked the thread of a window in the background\n");
}

START_TEST(inputmodefocus)
{
    WNDCLASSW Class = { 0 };
    HWND Indicator = FindWindowW(INDICATOR_CLASSW, NULL);

    if (!Indicator)
    {
        skip("The input indicator does not run\n");
        return;
    }

    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpfnWndProc = WindowProc;
    Class.lpszClassName = TEST_WNDCLASS;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    Class.lpfnWndProc = TipProc;
    Class.lpszClassName = INPUTINDICATOR_TIP_WNDCLASS;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());

    s_Host.Style = WS_OVERLAPPEDWINDOW;
    Create(&s_Host);
    ok(s_Host.Window && s_Host.Tip, "host windows %p %p\n", s_Host.Window, s_Host.Tip);
    s_Child.Style = WS_CHILD;
    s_Child.Parent = s_Host.Window;
    s_Background.Style = WS_POPUP;
    s_Sync.Style = WS_POPUP;
    if (s_Host.Window && s_Host.Tip && StartWindows(&s_Child) && StartWindows(&s_Background) && StartWindows(&s_Sync))
        TestFocus(Indicator);

    StopWindows(&s_Sync);
    StopWindows(&s_Background);
    if (StopWindows(&s_Child))
        DestroyWindow(s_Host.Window);
    DestroyWindow(s_Host.Tip);
    UnregisterClassW(TEST_WNDCLASS, Class.hInstance);
    UnregisterClassW(INPUTINDICATOR_TIP_WNDCLASS, Class.hInstance);
}
