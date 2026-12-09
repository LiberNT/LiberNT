/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that SetWindowPos without SWP_NOACTIVATE on a WS_EX_NOACTIVATE window
 *              does not take the foreground from the active window, from another thread or the same one
 * COPYRIGHT:   Copyright 2026 Sabaoon <sabaoongfx@gmail.com>
 */

#include "precomp.h"

#define NA_MAIN_CLASS   L"NoActivateWindowPosMain"
#define NA_HELPER_CLASS L"NoActivateWindowPosHelper"
#define WM_NA_DESTROY   (WM_APP + 1)

static HWND g_Main;
static HWND g_Helper;
static HANDLE g_Ready;
static volatile LONG g_MainDeactivated;

typedef struct _NA_CASE
{
    DWORD ExStyle;
    BOOL FullScreen;
} NA_CASE;

static void PumpFor(DWORD Ms)
{
    DWORD End = GetTickCount() + Ms;
    MSG Msg;

    for (;;)
    {
        DWORD Now = GetTickCount();
        if ((LONG)(End - Now) <= 0)
            break;
        MsgWaitForMultipleObjects(0, NULL, FALSE, End - Now, QS_ALLINPUT);
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
    }
}

static void PumpWait(HANDLE Handle)
{
    DWORD End = GetTickCount() + 5000;
    MSG Msg;

    for (;;)
    {
        DWORD Now = GetTickCount();
        if ((LONG)(End - Now) <= 0)
            break;
        if (MsgWaitForMultipleObjects(1, &Handle, FALSE, End - Now, QS_ALLINPUT) == WAIT_OBJECT_0)
            break;
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
    }
}

static LRESULT CALLBACK MainProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (hWnd == g_Main &&
        ((Msg == WM_ACTIVATE && LOWORD(wParam) == WA_INACTIVE) ||
         (Msg == WM_NCACTIVATE && !wParam)))
    {
        InterlockedIncrement(&g_MainDeactivated);
    }
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static HWND CreateHelper(const NA_CASE *Case)
{
    HWND hWnd;
    int x = 400, y = 100, cx = 100, cy = 100;

    hWnd = CreateWindowW(NA_HELPER_CLASS, L"", 0, 0, 0, 0, 0, NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (!hWnd)
        return NULL;
    SetWindowLongW(hWnd, GWL_STYLE, 0);
    SetWindowLongW(hWnd, GWL_EXSTYLE, (LONG)Case->ExStyle);
    if (Case->FullScreen)
    {
        x = 0;
        y = 0;
        cx = GetSystemMetrics(SM_CXSCREEN);
        cy = GetSystemMetrics(SM_CYSCREEN);
    }
    SetWindowPos(hWnd, HWND_TOPMOST, x, y, cx, cy, 0);
    return hWnd;
}

static DWORD WINAPI HelperThread(LPVOID Param)
{
    MSG Msg;

    g_Helper = CreateHelper((const NA_CASE *)Param);
    SetEvent(g_Ready);
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
    {
        if (Msg.message == WM_NA_DESTROY)
        {
            DestroyWindow(g_Helper);
            break;
        }
        DispatchMessageW(&Msg);
    }
    return 0;
}

static BOOL TakeForeground(void)
{
    SetForegroundWindow(g_Main);
    PumpFor(200);
    return GetForegroundWindow() == g_Main && GetActiveWindow() == g_Main;
}

static void CheckOtherThread(const NA_CASE *Case, PCSTR Name)
{
    HANDLE Thread;
    DWORD ThreadId;

    if (!TakeForeground())
    {
        skip("%s: the test window could not take the foreground\n", Name);
        return;
    }

    InterlockedExchange(&g_MainDeactivated, 0);
    g_Helper = NULL;
    Thread = CreateThread(NULL, 0, HelperThread, (PVOID)Case, 0, &ThreadId);
    ok(Thread != NULL, "%s: CreateThread failed with %lu\n", Name, GetLastError());
    if (!Thread)
        return;
    PumpWait(g_Ready);
    PumpFor(300);

    ok(g_Helper != NULL, "%s: the helper window was not created\n", Name);
    ok(!IsWindowVisible(g_Helper), "%s: the helper window is visible\n", Name);
    ok(GetForegroundWindow() == g_Main, "%s: the foreground window is %p, expected %p\n",
       Name, GetForegroundWindow(), g_Main);
    ok(GetActiveWindow() == g_Main, "%s: the active window is %p, expected %p\n",
       Name, GetActiveWindow(), g_Main);
    ok(g_MainDeactivated == 0, "%s: the main window got %ld deactivation messages\n",
       Name, g_MainDeactivated);

    PostThreadMessageW(ThreadId, WM_NA_DESTROY, 0, 0);
    PumpWait(Thread);
    CloseHandle(Thread);
}

static void CheckSameThread(const NA_CASE *Case, PCSTR Name)
{
    HWND Helper;

    if (!TakeForeground())
    {
        skip("%s: the test window could not take the foreground\n", Name);
        return;
    }

    InterlockedExchange(&g_MainDeactivated, 0);
    Helper = CreateHelper(Case);
    PumpFor(300);
    ok(Helper != NULL, "%s: the helper window was not created\n", Name);
    ok(GetForegroundWindow() == g_Main, "%s: the foreground window is %p, expected %p\n",
       Name, GetForegroundWindow(), g_Main);
    ok(GetActiveWindow() == g_Main, "%s: the active window is %p, expected %p\n",
       Name, GetActiveWindow(), g_Main);
    ok(g_MainDeactivated == 0, "%s: the main window got %ld deactivation messages\n",
       Name, g_MainDeactivated);
    DestroyWindow(Helper);
    PumpFor(100);
}

START_TEST(NoActivateWindowPos)
{
    static const NA_CASE LayeredTransition =
    {
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, TRUE
    };
    static const NA_CASE PlainNoActivate =
    {
        WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, FALSE
    };
    WNDCLASSW Class;

    ZeroMemory(&Class, sizeof(Class));
    Class.lpfnWndProc = MainProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = NA_MAIN_CLASS;
    RegisterClassW(&Class);
    Class.lpfnWndProc = DefWindowProcW;
    Class.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    Class.lpszClassName = NA_HELPER_CLASS;
    RegisterClassW(&Class);

    g_Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_Main = CreateWindowW(NA_MAIN_CLASS, L"NoActivateWindowPos", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                           100, 100, 300, 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(g_Main != NULL, "CreateWindowW failed with %lu\n", GetLastError());
    if (!g_Main)
        return;
    UpdateWindow(g_Main);
    PumpFor(300);

    CheckOtherThread(&LayeredTransition, "other thread, layered no-activate");
    CheckOtherThread(&PlainNoActivate, "other thread, no-activate");
    CheckSameThread(&LayeredTransition, "same thread, layered no-activate");

    DestroyWindow(g_Main);
    CloseHandle(g_Ready);
    UnregisterClassW(NA_MAIN_CLASS, GetModuleHandleW(NULL));
    UnregisterClassW(NA_HELPER_CLASS, GetModuleHandleW(NULL));
}
