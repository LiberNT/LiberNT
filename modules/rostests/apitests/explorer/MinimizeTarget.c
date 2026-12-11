/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a window minimizes to the taskbar of the display it is on
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <undocuser.h>

#define MAX_TASKBARS 16

typedef struct _DISPLAY_AREAS
{
    ULONG Count;
    RECT Rect[16];
} DISPLAY_AREAS;

typedef struct _TASKBAR
{
    HWND TaskSwitch;
    HMONITOR Monitor;
} TASKBAR;

typedef struct _TASKBAR_SCAN
{
    TASKBAR Bars[MAX_TASKBARS];
    ULONG Count;
    ULONG Trays;
} TASKBAR_SCAN;

static BOOL g_TrayShown;

static BOOL CALLBACK
CountArea(HMONITOR Monitor, HDC Dc, LPRECT Rect, LPARAM Param)
{
    DISPLAY_AREAS *Areas = (DISPLAY_AREAS *)Param;
    ULONG Index;

    for (Index = 0; Index < Areas->Count; Index++)
    {
        if (EqualRect(&Areas->Rect[Index], Rect))
            return TRUE;
    }
    if (Areas->Count < ARRAYSIZE(Areas->Rect))
        Areas->Rect[Areas->Count++] = *Rect;
    return TRUE;
}

/* A taskbar goes on each display area: displays duplicated over one area share it */
static ULONG
CountDisplayAreas(void)
{
    DISPLAY_AREAS Areas;

    ZeroMemory(&Areas, sizeof(Areas));
    EnumDisplayMonitors(NULL, NULL, CountArea, (LPARAM)&Areas);
    return Areas.Count;
}

static VOID CALLBACK
TrayShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[64];

    if (Object != OBJID_WINDOW || !GetClassNameW(Window, Class, ARRAYSIZE(Class)) ||
        wcscmp(Class, L"Shell_SecondaryTrayWnd"))
    {
        return;
    }
    g_TrayShown = TRUE;
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static BOOL CALLBACK
FindTaskSwitch(HWND Window, LPARAM Param)
{
    WCHAR Class[64];

    if (GetClassNameW(Window, Class, ARRAYSIZE(Class)) && !wcscmp(Class, L"MSTaskSwWClass"))
    {
        *(HWND *)Param = Window;
        return FALSE;
    }
    return TRUE;
}

static BOOL CALLBACK
ScanTaskbar(HWND Window, LPARAM Param)
{
    TASKBAR_SCAN *Scan = (TASKBAR_SCAN *)Param;
    TASKBAR *Bar;
    WCHAR Class[64];

    if (!GetClassNameW(Window, Class, ARRAYSIZE(Class)) || !IsWindowVisible(Window) ||
        (wcscmp(Class, L"Shell_TrayWnd") && wcscmp(Class, L"Shell_SecondaryTrayWnd")))
    {
        return TRUE;
    }
    Scan->Trays++;
    if (Scan->Count == ARRAYSIZE(Scan->Bars))
        return FALSE;
    Bar = &Scan->Bars[Scan->Count];
    Bar->TaskSwitch = NULL;
    Bar->Monitor = MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST);
    EnumChildWindows(Window, FindTaskSwitch, (LPARAM)&Bar->TaskSwitch);
    if (Bar->TaskSwitch != NULL)
        Scan->Count++;
    return TRUE;
}

static BOOL
MultiMonitorTaskbars(void)
{
    DWORD Value = 1, Size = sizeof(Value);

    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced",
                     L"MMTaskbarEnabled", RRF_RT_REG_DWORD, NULL, &Value, &Size) != ERROR_SUCCESS)
    {
        return TRUE;
    }
    return Value != 0;
}

static VOID
ScanTaskbars(TASKBAR_SCAN *Scan, ULONG Expected)
{
    MSG Msg;

    for (;;)
    {
        g_TrayShown = FALSE;
        ZeroMemory(Scan, sizeof(*Scan));
        EnumWindows(ScanTaskbar, (LPARAM)Scan);
        if (Scan->Trays >= Expected)
            return;
        while (!g_TrayShown && GetMessageW(&Msg, NULL, 0, 0) > 0)
            DispatchMessageW(&Msg);
        if (!g_TrayShown)
            return;
    }
}

static VOID
TestDisplay(const TASKBAR_SCAN *Scan, ULONG Target, UINT ShellHook)
{
    MONITORINFO Info = { sizeof(Info) };
    const TASKBAR *Bar;
    HWND Window;
    RECT Answer;
    LRESULT Claimed;
    ULONG Index, Answers = 0;

    ok(GetMonitorInfoW(Scan->Bars[Target].Monitor, &Info), "taskbar %lu is on no display\n", Target);
    /* The shell is not told about a tool window, so the taskbars learn of it from the messages below alone */
    Window = CreateWindowExW(WS_EX_TOOLWINDOW, L"MinimizeTargetWindow", L"MinimizeTarget", WS_OVERLAPPEDWINDOW,
                             Info.rcWork.left + 40, Info.rcWork.top + 40, 320, 200, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (Window == NULL)
        return;
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    ok(MonitorFromWindow(Window, MONITOR_DEFAULTTONULL) == Scan->Bars[Target].Monitor,
       "the window is not on the display of taskbar %lu\n", Target);

    for (Index = 0; Index < Scan->Count; Index++)
        SendMessageW(Scan->Bars[Index].TaskSwitch, ShellHook, HSHELL_WINDOWCREATED, (LPARAM)Window);

    for (Index = 0; Index < Scan->Count; Index++)
    {
        Bar = &Scan->Bars[Index];
        SetRectEmpty(&Answer);
        Claimed = SendMessageW(Bar->TaskSwitch, WM_KLUDGEMINRECT, (WPARAM)Window, (LPARAM)&Answer);
        if (Claimed)
            Answers++;
        if (Bar->Monitor == Scan->Bars[Target].Monitor)
        {
            ok(Claimed != 0, "the taskbar of the window's display did not give its button\n");
            ok(!Claimed || MonitorFromRect(&Answer, MONITOR_DEFAULTTONULL) == Bar->Monitor,
               "the taskbar of the window's display gave %s, off that display\n", wine_dbgstr_rect(&Answer));
        }
        else
        {
            ok(Claimed == 0, "the taskbar of another display claimed a window on display %lu, at %s\n", Target,
               wine_dbgstr_rect(&Answer));
        }
    }
    ok(Answers == 1, "%lu taskbars gave a button for a window on display %lu\n", Answers, Target);
    for (Index = 0; Index < Scan->Count; Index++)
        SendMessageW(Scan->Bars[Index].TaskSwitch, ShellHook, HSHELL_WINDOWDESTROYED, (LPARAM)Window);
    DestroyWindow(Window);
}

START_TEST(MinimizeTarget)
{
    WNDCLASSW Class = { 0 };
    TASKBAR_SCAN Scan;
    HWINEVENTHOOK Hook;
    ULONG Monitors, Index;
    UINT ShellHook;

    Monitors = CountDisplayAreas();
    if (!FindWindowW(L"Shell_TrayWnd", NULL) || Monitors < 2 || !MultiMonitorTaskbars())
    {
        skip("no taskbar on each of several displays\n");
        return;
    }
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MinimizeTargetWindow";
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());
    ShellHook = RegisterWindowMessageW(L"SHELLHOOK");

    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, TrayShown, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed: %lu\n", GetLastError());
    ScanTaskbars(&Scan, Monitors);
    ok(Scan.Trays == Monitors, "%lu taskbars for %lu displays\n", Scan.Trays, Monitors);
    if (Scan.Count != Scan.Trays)
    {
        /* The secondary taskbars of Windows 11 have none */
        skip("%lu of %lu taskbars have no MSTaskSwWClass window\n", Scan.Trays - Scan.Count, Scan.Trays);
        Scan.Count = 0;
    }
    for (Index = 0; Index < Scan.Count; Index++)
        TestDisplay(&Scan, Index, ShellHook);
    if (Hook != NULL)
        UnhookWinEvent(Hook);
    UnregisterClassW(L"MinimizeTargetWindow", GetModuleHandleW(NULL));
}
