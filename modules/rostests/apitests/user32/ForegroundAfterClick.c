/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the foreground of a window shown by the process that received the last click
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <strsafe.h>
#include "fghide.h"

#define HELPER L"user32_apitest_fghide.exe"

typedef enum _INPUT_TARGET
{
    InputNone,
    InputOwn,
    InputOther
} INPUT_TARGET;

typedef struct _ORDER_CONTEXT
{
    HANDLE Reached, Continue;
    HWND Foreground;
    BOOL TakesForeground;
    UINT Case;
} ORDER_CONTEXT;

static HRESULT (WINAPI *pDwmFlush)(VOID);
static BOOL Clicked;
static HWND Neutral, ClickedOther;
static HANDLE HelperFocus, HelperClick;

static LRESULT CALLBACK
WindowProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_LBUTTONUP)
        Clicked = TRUE;
    return DefWindowProcW(hWnd, Message, wParam, lParam);
}

static VOID
WaitAndDispatch(HANDLE Handle)
{
    MSG Message;

    while (MsgWaitForMultipleObjects(1, &Handle, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
}

static BOOL
Click(HWND hWnd)
{
    INPUT Input[2] = { 0 };
    UINT Sent;
    RECT Rect;
    POINT Center;
    MSG Message;

    if (!GetWindowRect(hWnd, &Rect))
    {
        ok(FALSE, "GetWindowRect failed: %lu\n", GetLastError());
        return FALSE;
    }
    Center.x = (Rect.left + Rect.right) / 2;
    Center.y = (Rect.top + Rect.bottom) / 2;
    if (!SetCursorPos(Center.x, Center.y))
    {
        ok(FALSE, "SetCursorPos failed: %lu\n", GetLastError());
        return FALSE;
    }
    /* Windows 11 sends a click to the window that is on the screen, a new window gets none before it is composed */
    if (pDwmFlush)
        pDwmFlush();
    if (WindowFromPoint(Center) != hWnd)
    {
        ok(FALSE, "Window %p covers the window to click\n", WindowFromPoint(Center));
        return FALSE;
    }

    Input[0].type = INPUT_MOUSE;
    Input[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    Input[1].type = INPUT_MOUSE;
    Input[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    Clicked = FALSE;
    Sent = SendInput(ARRAYSIZE(Input), Input, sizeof(INPUT));
    ok(Sent == ARRAYSIZE(Input), "SendInput sent %u events: %lu\n", Sent, GetLastError());
    if (Sent != ARRAYSIZE(Input))
    {
        if (Sent == 1)
            SendInput(1, &Input[1], sizeof(INPUT));
        return FALSE;
    }

    if (hWnd == ClickedOther)
    {
        WaitAndDispatch(HelperClick);
        return TRUE;
    }
    while (!Clicked && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    ok(Clicked, "The window did not receive the click\n");
    return Clicked;
}

static BOOL
GiveForegroundAway(VOID)
{
    BOOL Ret = SetForegroundWindow(Neutral);

    ok(Ret, "SetForegroundWindow failed: %lu\n", GetLastError());
    while (Ret && GetForegroundWindow() != Neutral)
        WaitAndDispatch(HelperFocus);
    return Ret;
}

static VOID
ShowTestWindow(HWND Previous, BOOL TakesForeground, UINT Case)
{
    HWND hWnd, Foreground;

    hWnd = CreateWindowExW(0, L"ForegroundAfterClick", L"main", WS_POPUP, 60, 60, 300, 200, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!hWnd)
        return;
    ShowWindow(hWnd, SW_SHOW);
    Foreground = GetForegroundWindow();
    if (TakesForeground)
    {
        ok(Foreground == hWnd, "Case %u: the foreground window is %p, expected the shown window %p\n", Case, Foreground, hWnd);
        GiveForegroundAway();
    }
    else
    {
        ok(Foreground == Previous, "Case %u: the foreground window is %p, expected the previous window %p\n",
           Case, Foreground, Previous);
        ok(GetActiveWindow() == hWnd, "Case %u: the active window is %p, expected the shown window %p\n",
           Case, GetActiveWindow(), hWnd);
    }
    DestroyWindow(hWnd);
}

static DWORD WINAPI
ShowThread(LPVOID Parameter)
{
    ShowTestWindow(Parameter, TRUE, 0);
    ShowTestWindow(Parameter, FALSE, 1);
    return 0;
}

static DWORD WINAPI
OrderThread(LPVOID Parameter)
{
    ORDER_CONTEXT *Context = Parameter;

    SetEvent(Context->Reached);
    WaitForSingleObject(Context->Continue, INFINITE);
    ok(IsGUIThread(TRUE), "IsGUIThread failed: %lu\n", GetLastError());
    SetEvent(Context->Reached);
    WaitForSingleObject(Context->Continue, INFINITE);
    ShowTestWindow(Context->Foreground, Context->TakesForeground, Context->Case);
    return 0;
}

static BOOL
SendTestInput(INPUT_TARGET Target, HWND Own, HWND *Foreground)
{
    if (Target == InputNone)
        return TRUE;
    if (!Click(Target == InputOwn ? Own : ClickedOther))
        return FALSE;
    if (Target == InputOwn)
    {
        *Foreground = Neutral;
        return GiveForegroundAway();
    }
    *Foreground = ClickedOther;
    ok(GetForegroundWindow() == ClickedOther, "The foreground window is %p, expected the clicked window %p\n",
       GetForegroundWindow(), ClickedOther);
    return GetForegroundWindow() == ClickedOther;
}

static VOID
TestInputOrder(HWND Own)
{
    static const struct
    {
        INPUT_TARGET BeforeCreation, BeforeGuiCall, BeforeShow;
        BOOL TakesForeground;
    } Orders[] =
    {
        { InputOwn, InputOther, InputNone, FALSE },
        { InputOwn, InputNone, InputOther, TRUE },
        { InputOther, InputOwn, InputNone, TRUE },
        { InputOther, InputNone, InputOwn, FALSE },
    };
    ORDER_CONTEXT Context;
    HANDLE Thread;
    BOOL Ready;
    UINT i;

    Context.Reached = CreateEventW(NULL, FALSE, FALSE, NULL);
    Context.Continue = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Context.Reached && Context.Continue, "CreateEventW failed: %lu\n", GetLastError());

    for (i = 0; Context.Reached && Context.Continue && i < ARRAYSIZE(Orders); i++)
    {
        Context.TakesForeground = Orders[i].TakesForeground;
        Context.Case = 10 + i;
        Ready = SendTestInput(InputOwn, Own, &Context.Foreground);
        if (Ready && Orders[i].BeforeCreation != InputOwn)
            Ready = SendTestInput(Orders[i].BeforeCreation, Own, &Context.Foreground);
        Thread = Ready ? CreateThread(NULL, 0, OrderThread, &Context, 0, NULL) : NULL;
        ok(Thread != NULL, "The thread was not started\n");
        if (Thread)
        {
            WaitAndDispatch(Context.Reached);
            SendTestInput(Orders[i].BeforeGuiCall, Own, &Context.Foreground);
            SetEvent(Context.Continue);
            WaitAndDispatch(Context.Reached);
            SendTestInput(Orders[i].BeforeShow, Own, &Context.Foreground);
            SetEvent(Context.Continue);
            WaitAndDispatch(Thread);
            CloseHandle(Thread);
        }
    }

    if (Context.Reached)
        CloseHandle(Context.Reached);
    if (Context.Continue)
        CloseHandle(Context.Continue);
}

static DWORD WINAPI
LauncherThread(LPVOID Parameter)
{
    ORDER_CONTEXT *Context = Parameter;

    ok(IsGUIThread(TRUE), "IsGUIThread failed: %lu\n", GetLastError());
    SetEvent(Context->Reached);
    WaitForSingleObject(Context->Continue, INFINITE);
    ShowTestWindow(Context->Foreground, Context->TakesForeground, Context->Case);
    return 0;
}

static VOID
TestLauncher(VOID)
{
    typedef enum { LauncherOpen, LauncherHidden, LauncherDestroyed } LAUNCHER_STATE;
    static const struct
    {
        INPUT_TARGET LastClick;
        LAUNCHER_STATE State;
        BOOL OtherThread;
        BOOL TakesForeground;
    } Cases[] =
    {
        { InputOwn,   LauncherOpen,      FALSE, TRUE },
        { InputOwn,   LauncherHidden,    FALSE, TRUE },
        { InputOwn,   LauncherDestroyed, FALSE, TRUE },
        { InputOther, LauncherOpen,      FALSE, FALSE },
        { InputOther, LauncherHidden,    FALSE, FALSE },
        { InputOther, LauncherDestroyed, FALSE, FALSE },
        { InputOwn,   LauncherOpen,      TRUE,  FALSE },
        { InputOwn,   LauncherHidden,    TRUE,  TRUE },
        { InputOwn,   LauncherDestroyed, TRUE,  TRUE },
        { InputOther, LauncherOpen,      TRUE,  TRUE },
        { InputOther, LauncherHidden,    TRUE,  FALSE },
        { InputOther, LauncherDestroyed, TRUE,  FALSE },
    };
    ORDER_CONTEXT Context;
    HANDLE Thread;
    HWND Launcher;
    UINT i;

    Context.Reached = CreateEventW(NULL, FALSE, FALSE, NULL);
    Context.Continue = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Context.Reached && Context.Continue, "CreateEventW failed: %lu\n", GetLastError());

    for (i = 0; Context.Reached && Context.Continue && i < ARRAYSIZE(Cases); i++)
    {
        Thread = NULL;
        Launcher = CreateWindowExW(WS_EX_TOPMOST, L"ForegroundAfterClick", L"launcher", WS_POPUP | WS_VISIBLE,
                                   100, 100, 200, 150, NULL, NULL, GetModuleHandleW(NULL), NULL);
        ok(Launcher != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
        if (Launcher && Cases[i].OtherThread)
        {
            Thread = CreateThread(NULL, 0, LauncherThread, &Context, 0, NULL);
            ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
            if (Thread)
                WaitAndDispatch(Context.Reached);
        }

        if (Launcher)
        {
            Click(Launcher);
            ok(GetForegroundWindow() == Launcher, "The clicked window is not the foreground window\n");
            if (Cases[i].LastClick == InputOther)
                ok(SendTestInput(InputOther, Launcher, &Context.Foreground), "Case %u: the other window was not clicked\n", 20 + i);
            if (Cases[i].State == LauncherHidden)
                ShowWindow(Launcher, SW_HIDE);
            else if (Cases[i].State == LauncherDestroyed)
                DestroyWindow(Launcher);

            Context.Foreground = GetForegroundWindow();
            Context.TakesForeground = Cases[i].TakesForeground;
            Context.Case = 20 + i;
            if (Thread)
            {
                SetEvent(Context.Continue);
                WaitAndDispatch(Thread);
                CloseHandle(Thread);
            }
            else if (!Cases[i].OtherThread)
            {
                ShowTestWindow(Context.Foreground, Context.TakesForeground, Context.Case);
            }
            if (Cases[i].State != LauncherDestroyed)
                DestroyWindow(Launcher);
        }
    }

    if (Context.Reached)
        CloseHandle(Context.Reached);
    if (Context.Continue)
        CloseHandle(Context.Continue);
}

static DWORD WINAPI
ShowOnceThread(LPVOID Parameter)
{
    ORDER_CONTEXT *Context = Parameter;

    ShowTestWindow(Context->Foreground, Context->TakesForeground, Context->Case);
    return 0;
}

static VOID
TestNewThread(BOOL TakesForeground, UINT Case)
{
    ORDER_CONTEXT Context = { NULL, NULL, Neutral, TakesForeground, Case };
    HANDLE Thread = CreateThread(NULL, 0, ShowOnceThread, &Context, 0, NULL);

    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Thread)
        return;
    WaitAndDispatch(Thread);
    CloseHandle(Thread);
}

static VOID
TestAllowSetForeground(HWND Own)
{
    DWORD Targets[] = { GetCurrentProcessId(), ASFW_ANY, 0 };
    BOOL Ret;
    UINT i;

    GetWindowThreadProcessId(Neutral, &Targets[2]);
    for (i = 0; i < ARRAYSIZE(Targets); i++)
    {
        winetest_push_context("Allow %u", i);
        if (Click(Own))
        {
            Ret = AllowSetForegroundWindow(Targets[i]);
            ok(Ret, "AllowSetForegroundWindow failed: %lu\n", GetLastError());
            if (GiveForegroundAway())
                TestNewThread(i == 0, 40 + 2 * i);
            if (Click(Own) && GiveForegroundAway())
                TestNewThread(TRUE, 41 + 2 * i);
        }
        winetest_pop_context();
    }
}

static VOID
TestClick(VOID)
{
    HINSTANCE Instance = GetModuleHandleW(NULL);
    HANDLE Thread;
    HWND hWnd;

    hWnd = CreateWindowExW(WS_EX_TOPMOST, L"ForegroundAfterClick", L"launcher", WS_POPUP | WS_VISIBLE, 100, 100, 200, 150,
                           NULL, NULL, Instance, NULL);
    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!hWnd)
        return;
    if (!Click(hWnd))
    {
        DestroyWindow(hWnd);
        return;
    }
    ok(GetForegroundWindow() == hWnd, "The clicked window is not the foreground window\n");
    GiveForegroundAway();
    DestroyWindow(hWnd);
    ok(GetForegroundWindow() == Neutral, "The foreground window is %p, expected the helper window %p\n",
       GetForegroundWindow(), Neutral);

    Thread = CreateThread(NULL, 0, ShowThread, Neutral, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    ShowTestWindow(Neutral, FALSE, 2);

    hWnd = CreateWindowExW(WS_EX_TOPMOST, L"ForegroundAfterClick", L"launcher", WS_POPUP, 100, 100, 200, 150, NULL, NULL,
                           Instance, NULL);
    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (hWnd)
    {
        ShowWindow(hWnd, SW_SHOWNOACTIVATE);
        TestInputOrder(hWnd);
        TestAllowSetForeground(hWnd);
        DestroyWindow(hWnd);
    }
}

static BOOL
StartHelper(PROCESS_INFORMATION *Helper)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 32], *Slash;
    STARTUPINFOW Startup = { sizeof(Startup) };
    HANDLE Wait[2];
    BOOL Started;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    Slash = wcsrchr(Path, L'\\');
    if (!Slash || FAILED(StringCchCopyW(Slash + 1, ARRAYSIZE(Path) - (Slash + 1 - Path), HELPER)))
        return FALSE;
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\" ForegroundAfterClick", Path);
    Wait[0] = CreateEventW(NULL, FALSE, FALSE, FGHIDE_READY_EVENT);
    if (!Wait[0])
        return FALSE;
    Started = CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, Helper);
    if (Started)
    {
        Wait[1] = Helper->hProcess;
        WaitForMultipleObjects(ARRAYSIZE(Wait), Wait, FALSE, INFINITE);
    }
    CloseHandle(Wait[0]);
    return Started;
}

START_TEST(ForegroundAfterClick)
{
    WNDCLASSW Class = { 0 };
    PROCESS_INFORMATION Helper;
    HWND Control;
    POINT Cursor;

    pDwmFlush = (PVOID)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"ForegroundAfterClick";
    if (!RegisterClassW(&Class))
    {
        ok(FALSE, "RegisterClassW failed: %lu\n", GetLastError());
        return;
    }
    HelperFocus = CreateEventW(NULL, FALSE, FALSE, FGHIDE_FOCUS_EVENT);
    HelperClick = CreateEventW(NULL, FALSE, FALSE, FGHIDE_CLICK_EVENT);
    if (!HelperFocus || !HelperClick || !GetCursorPos(&Cursor) || !StartHelper(&Helper))
    {
        ok(FALSE, "The helper process was not started: %lu\n", GetLastError());
        if (HelperFocus)
            CloseHandle(HelperFocus);
        if (HelperClick)
            CloseHandle(HelperClick);
        UnregisterClassW(Class.lpszClassName, Class.hInstance);
        return;
    }

    Control = FindWindowW(FGHIDE_CONTROL_CLASS, L"ForegroundAfterClick");
    if (Control)
    {
        Neutral = (HWND)SendMessageW(Control, FGHIDE_CREATE, 500, 300);
        ClickedOther = (HWND)SendMessageW(Control, FGHIDE_CREATE, 500, 100);
    }
    ok(Neutral && ClickedOther, "The helper process has no windows\n");
    if (Neutral && ClickedOther)
    {
        SetWindowPos(ClickedOther, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        TestClick();
        TestLauncher();
    }

    TerminateProcess(Helper.hProcess, 0);
    WaitForSingleObject(Helper.hProcess, INFINITE);
    CloseHandle(Helper.hThread);
    CloseHandle(Helper.hProcess);
    CloseHandle(HelperFocus);
    CloseHandle(HelperClick);
    SetCursorPos(Cursor.x, Cursor.y);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
