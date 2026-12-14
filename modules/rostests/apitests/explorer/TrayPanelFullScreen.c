/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the corner panel of the taskbar goes below a full-screen window and comes back with it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <libernt/lnttheme.h>

/* Private message of the taskbar's MSTaskSwWClass window */
#define TSWM_MARKFULLSCREEN (WM_USER + 7)

typedef HRESULT (WINAPI *PFN_APPLY)(PCWSTR);
typedef HRESULT (WINAPI *PFN_CLEAR)(VOID);

static VOID CALLBACK
WindowShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static BOOL CALLBACK
MatchPanel(HWND Window, LPARAM Param)
{
    HWND *Panel = (HWND *)Param;
    WCHAR Class[64];

    if (!IsWindowVisible(Window) || GetWindow(Window, GW_OWNER) != Panel[0] ||
        !GetClassNameW(Window, Class, ARRAYSIZE(Class)) || wcscmp(Class, L"PlasmaTrayPanel"))
    {
        return TRUE;
    }
    Panel[1] = Window;
    return FALSE;
}

static BOOL CALLBACK
MatchTaskList(HWND Window, LPARAM Param)
{
    WCHAR Class[64];

    if (!GetClassNameW(Window, Class, ARRAYSIZE(Class)) || wcscmp(Class, L"MSTaskSwWClass"))
        return TRUE;
    *(HWND *)Param = Window;
    return FALSE;
}

static BOOL
IsAbove(HWND Upper, HWND Lower)
{
    HWND Window;

    for (Window = Upper; Window; Window = GetWindow(Window, GW_HWNDNEXT))
    {
        if (Window == Lower)
            return TRUE;
    }
    return FALSE;
}

static VOID
TestFullScreenWindow(HWND Tray, HWND Panel, HWND TaskList, DWORD ExStyle)
{
    HWND Window = CreateWindowExW(ExStyle, L"Static", L"TrayPanelFullScreen", WS_POPUP, 0, 0,
                                  GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL, NULL, NULL);

    ok(Window != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Window)
        return;
    ok(IsAbove(Panel, Tray), "0x%lx: the taskbar covers its corner panel before the change\n", ExStyle);

    ShowWindow(Window, SW_SHOW);
    SetForegroundWindow(Window);
    SendMessageW(TaskList, TSWM_MARKFULLSCREEN, (WPARAM)Window, TRUE);
    ok(IsAbove(Window, Tray), "0x%lx: the taskbar is above the full-screen window\n", ExStyle);
    ok(IsAbove(Window, Panel), "0x%lx: the corner panel is above the full-screen window\n", ExStyle);
    ok(IsAbove(Panel, Tray), "0x%lx: the taskbar covers its corner panel under the full-screen window\n", ExStyle);

    ShowWindow(Window, SW_HIDE);
    SendMessageW(TaskList, TSWM_MARKFULLSCREEN, (WPARAM)Window, FALSE);
    ok(GetWindowLongW(Tray, GWL_EXSTYLE) & WS_EX_TOPMOST, "0x%lx: the taskbar did not come back to the top\n", ExStyle);
    ok(GetWindowLongW(Panel, GWL_EXSTYLE) & WS_EX_TOPMOST, "0x%lx: the corner panel did not come back to the top\n", ExStyle);
    ok(IsAbove(Panel, Tray), "0x%lx: the taskbar covers its corner panel afterwards\n", ExStyle);
    DestroyWindow(Window);
}

/* The taskbar opens its corner panel once it took the theme over */
static HWND
WaitForPanel(HWND Tray)
{
    HWND Panel[2] = { Tray, NULL };
    MSG Msg;

    for (;;)
    {
        EnumWindows(MatchPanel, (LPARAM)Panel);
        if (Panel[1] || GetMessageW(&Msg, NULL, 0, 0) <= 0)
            return Panel[1];
        DispatchMessageW(&Msg);
    }
}

START_TEST(TrayPanelFullScreen)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL), Panel, TaskList = NULL;
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous), ProcessId = 0;
    HWINEVENTHOOK Hook;

    if (!pApply || !pClear || !Tray || !(GetWindowLongW(Tray, GWL_EXSTYLE) & WS_EX_TOPMOST))
    {
        skip("no theme engine or no taskbar on top of the windows\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
    {
        Previous[0] = 0;
    }
    GetWindowThreadProcessId(Tray, &ProcessId);
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, WindowShown, ProcessId, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed with %lu\n", GetLastError());
    if (!Hook)
        return;

    ok(pApply(L"org.libernt.earzu") == S_OK, "The theme could not be applied\n");
    Panel = WaitForPanel(Tray);
    EnumChildWindows(Tray, MatchTaskList, (LPARAM)&TaskList);
    ok(Panel != NULL && TaskList != NULL, "The taskbar has panel %p and task list %p\n", Panel, TaskList);
    if (Panel && TaskList)
    {
        TestFullScreenWindow(Tray, Panel, TaskList, 0);
        TestFullScreenWindow(Tray, Panel, TaskList, WS_EX_TOPMOST);
    }

    UnhookWinEvent(Hook);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
}
