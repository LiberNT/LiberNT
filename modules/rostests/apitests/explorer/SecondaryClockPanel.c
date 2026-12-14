/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the floating dock of a second display has the clock in a corner panel of its own
 * COPYRIGHT:   Copyright 2026 Eitan Hadar
 */

#include <apitest.h>
#include <windows.h>
#include <libernt/lnttheme.h>

typedef HRESULT (WINAPI *PFN_APPLY)(PCWSTR);
typedef HRESULT (WINAPI *PFN_CLEAR)(VOID);

typedef struct _WINDOW_FIND
{
    PCWSTR Class;
    HWND Owner;
    HWND Window;
} WINDOW_FIND;

static VOID CALLBACK
WindowShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static BOOL CALLBACK
MatchWindow(HWND Window, LPARAM Param)
{
    WINDOW_FIND *Find = (WINDOW_FIND *)Param;
    WCHAR Class[64];

    if (!IsWindowVisible(Window) || GetWindow(Window, GW_OWNER) != Find->Owner ||
        !GetClassNameW(Window, Class, ARRAYSIZE(Class)) || wcscmp(Class, Find->Class))
    {
        return TRUE;
    }
    Find->Window = Window;
    return FALSE;
}

static HWND
ShownWindow(PCWSTR Class, HWND Owner)
{
    WINDOW_FIND Find = { Class, Owner, NULL };

    EnumWindows(MatchWindow, (LPARAM)&Find);
    return Find.Window;
}

static HWND
WaitForWindow(PCWSTR Class, HWND Owner)
{
    HWND Window;
    MSG Msg;

    while ((Window = ShownWindow(Class, Owner)) == NULL && GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    return Window;
}

static BOOL
TaskbarsOnAllDisplays(VOID)
{
    DWORD Value = 1, Size = sizeof(Value);

    return RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced",
                        L"MMTaskbarEnabled", RRF_RT_REG_DWORD, NULL, &Value, &Size) != ERROR_SUCCESS || Value != 0;
}

/* The main taskbar has its corner panel once it took the theme over, and the other one takes it over when told again */
static VOID
TestTheme(PCWSTR Theme, HWND Primary, PFN_APPLY pApply)
{
    RECT TrayRect, PanelRect, ClockRect, Common;
    MONITORINFO Info = { sizeof(Info) };
    HWND Tray, Panel, Clock;

    ok(pApply(Theme) == S_OK, "%ls could not be applied\n", Theme);
    ok(WaitForWindow(L"PlasmaTrayPanel", Primary) != NULL, "%ls: the main taskbar has no corner panel\n", Theme);
    Tray = WaitForWindow(L"Shell_SecondaryTrayWnd", NULL);
    ok(Tray != NULL, "%ls: the second display has no taskbar\n", Theme);
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    Panel = ShownWindow(L"PlasmaTrayPanel", Tray);
    ok(Panel != NULL, "%ls: the second display has no corner panel beside its dock\n", Theme);
    if (Panel == NULL)
        return;
    Clock = FindWindowExW(Panel, NULL, L"TrayClockWClass", NULL);
    ok(Clock != NULL && IsWindowVisible(Clock), "%ls: the corner panel shows no clock\n", Theme);
    ok(FindWindowExW(Tray, NULL, L"TrayClockWClass", NULL) == NULL, "%ls: the dock has a clock too\n", Theme);
    GetMonitorInfoW(MonitorFromWindow(Tray, MONITOR_DEFAULTTONEAREST), &Info);
    GetWindowRect(Tray, &TrayRect);
    GetWindowRect(Panel, &PanelRect);
    GetWindowRect(Clock, &ClockRect);
    ok(PanelRect.right == Info.rcMonitor.right && PanelRect.bottom == Info.rcMonitor.bottom &&
       PanelRect.left > (Info.rcMonitor.left + Info.rcMonitor.right) / 2,
       "%ls: the corner panel is at %s of the display at %s\n", Theme, wine_dbgstr_rect(&PanelRect),
       wine_dbgstr_rect(&Info.rcMonitor));
    ok(UnionRect(&Common, &PanelRect, &ClockRect) && EqualRect(&Common, &PanelRect),
       "%ls: the clock at %s leaves its panel at %s\n", Theme, wine_dbgstr_rect(&ClockRect), wine_dbgstr_rect(&PanelRect));
    ok(!IntersectRect(&Common, &TrayRect, &PanelRect), "%ls: the dock at %s lies under the clock at %s\n", Theme,
       wine_dbgstr_rect(&TrayRect), wine_dbgstr_rect(&PanelRect));
}

START_TEST(SecondaryClockPanel)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    HWND Primary = FindWindowW(L"Shell_TrayWnd", NULL);
    BOOL Single = GetSystemMetrics(SM_CMONITORS) == 1;
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous), ProcessId = 0;
    HWINEVENTHOOK Hook;
    LONG Result;

    if (!pApply || !pClear || !Primary || !TaskbarsOnAllDisplays())
    {
        skip("no theme engine or no taskbar on every display\n");
        return;
    }
    if (Single)
    {
        Result = SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_EXTEND);
        if (GetSystemMetrics(SM_CMONITORS) == 1)
        {
            skip("one display only (extending returned %ld)\n", Result);
            return;
        }
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
    {
        Previous[0] = 0;
    }
    GetWindowThreadProcessId(Primary, &ProcessId);
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, WindowShown, ProcessId, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed with %lu\n", GetLastError());
    if (Hook)
    {
        TestTheme(L"org.libernt.earzu", Primary, pApply);
        TestTheme(L"org.libernt.liber", Primary, pApply);
        UnhookWinEvent(Hook);
    }
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
    if (Single)
        SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_INTERNAL);
}
