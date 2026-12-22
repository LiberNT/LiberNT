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
#define WM_FINISH (WM_APP + 1)
#define WM_FLUSH  (WM_APP + 2)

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

        case WM_FINISH:
            DestroyWindow(Window);
            PostQuitMessage(0);
            return 0;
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

static void
Wait(HANDLE Object)
{
    while (MsgWaitForMultipleObjects(1, &Object, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
        Pump();
}

static void
StartWindows(WINDOWS *Windows)
{
    Windows->Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    Windows->Thread = CreateThread(NULL, 0, WindowThread, Windows, 0, NULL);
    Wait(Windows->Event);
}

static void
StopWindows(WINDOWS *Windows)
{
    SendMessageW(Windows->Window, WM_FINISH, 0, 0);
    Wait(Windows->Thread);
    CloseHandle(Windows->Thread);
    CloseHandle(Windows->Event);
}

static void
SyncIndicator(HWND Indicator)
{
    ok(PostMessageW(Indicator, WM_INDICATOR_WINDOW_ACTIVATE, (WPARAM)s_Sync.Window, 0),
       "PostMessageW failed, error %lu\n", GetLastError());
    Wait(s_Sync.Event);
    PostMessageW(s_Child.Tip, WM_FLUSH, 0, (LPARAM)s_Child.Event);
    Wait(s_Child.Event);
    PostMessageW(s_Background.Tip, WM_FLUSH, 0, (LPARAM)s_Background.Event);
    Wait(s_Background.Event);
    Pump();
}

START_TEST(inputmodefocus)
{
    WNDCLASSW Class = { 0 };
    HWND Indicator = FindWindowW(INDICATOR_CLASSW, NULL);
    LONG Before;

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
    s_Child.Style = WS_CHILD;
    s_Child.Parent = s_Host.Window;
    StartWindows(&s_Child);
    s_Background.Style = WS_POPUP;
    StartWindows(&s_Background);
    s_Sync.Style = WS_POPUP;
    StartWindows(&s_Sync);
    ok(s_Host.Window && s_Host.Tip, "host windows %p %p\n", s_Host.Window, s_Host.Tip);
    ok(s_Child.Window && s_Child.Tip, "child windows %p %p\n", s_Child.Window, s_Child.Tip);
    ok(s_Background.Window && s_Background.Tip, "background windows %p %p\n", s_Background.Window, s_Background.Tip);
    ok(s_Sync.Window && s_Sync.Tip, "sync windows %p %p\n", s_Sync.Window, s_Sync.Tip);

    SetForegroundWindow(s_Host.Window);
    SetFocus(s_Host.Window);
    ok(GetForegroundWindow() == s_Host.Window, "foreground window %p\n", GetForegroundWindow());
    ok(GetFocus() == s_Host.Window, "focus window %p\n", GetFocus());
    SyncIndicator(Indicator);

    Before = s_Child.Refreshes;
    ok(SendMessageW(s_Child.Window, WM_FOCUS, 0, 0), "the child has no focus\n");
    ok(GetForegroundWindow() == s_Host.Window, "foreground window %p\n", GetForegroundWindow());
    SyncIndicator(Indicator);
    ok(s_Child.Refreshes > Before, "the indicator did not ask the thread of the child with the focus\n");

    Before = s_Host.Refreshes;
    SetFocus(s_Host.Window);
    ok(GetFocus() == s_Host.Window, "focus window %p\n", GetFocus());
    SyncIndicator(Indicator);
    ok(s_Host.Refreshes > Before, "the indicator did not ask the thread of the host with the focus\n");

    Before = s_Background.Refreshes;
    NotifyWinEvent(EVENT_OBJECT_FOCUS, s_Background.Window, OBJID_CLIENT, CHILDID_SELF);
    ok(GetForegroundWindow() == s_Host.Window, "foreground window %p\n", GetForegroundWindow());
    SyncIndicator(Indicator);
    ok(s_Background.Refreshes == Before, "the indicator asked the thread of a window in the background\n");

    StopWindows(&s_Sync);
    StopWindows(&s_Background);
    StopWindows(&s_Child);
    DestroyWindow(s_Host.Tip);
    DestroyWindow(s_Host.Window);
    UnregisterClassW(TEST_WNDCLASS, Class.hInstance);
    UnregisterClassW(INPUTINDICATOR_TIP_WNDCLASS, Class.hInstance);
}
