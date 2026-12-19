/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which taskbars show the button of a window when several displays have a taskbar
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

#define MAX_TASKBARS 16
#define PLACES 3

typedef struct _TASKBAR
{
    HWND Tray;
    HWND TaskSwitch;
    HWND Toolbar;
    HMONITOR Monitor;
    BOOL Main;
} TASKBAR;

typedef struct _TASKBAR_SCAN
{
    TASKBAR Bars[MAX_TASKBARS];
    ULONG Count;
} TASKBAR_SCAN;

static const WCHAR g_Key[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced";
static const WCHAR g_Value[] = L"MMTaskbarMode";
static UINT g_ShellHook;
static HANDLE g_Explorer;
static HWND g_Listener;

static BOOL CALLBACK
FindTaskSwitch(HWND Window, LPARAM Param)
{
    TASKBAR *Bar = (TASKBAR *)Param;
    WCHAR Class[64];

    if (GetClassNameW(Window, Class, ARRAYSIZE(Class)) && !wcscmp(Class, L"MSTaskSwWClass"))
    {
        Bar->TaskSwitch = Window;
        Bar->Toolbar = FindWindowExW(Window, NULL, TOOLBARCLASSNAMEW, NULL);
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
    BOOL Main;

    if (!IsWindowVisible(Window) || !GetClassNameW(Window, Class, ARRAYSIZE(Class)))
        return TRUE;
    Main = !wcscmp(Class, L"Shell_TrayWnd");
    if (!Main && wcscmp(Class, L"Shell_SecondaryTrayWnd"))
        return TRUE;
    if (Scan->Count == ARRAYSIZE(Scan->Bars))
        return FALSE;
    Bar = &Scan->Bars[Scan->Count];
    ZeroMemory(Bar, sizeof(*Bar));
    Bar->Tray = Window;
    Bar->Main = Main;
    Bar->Monitor = MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST);
    EnumChildWindows(Window, FindTaskSwitch, (LPARAM)Bar);
    if (Bar->Toolbar != NULL)
        Scan->Count++;
    return TRUE;
}

static VOID
SetPlaces(const TASKBAR_SCAN *Scan, DWORD Places)
{
    LSTATUS Status;
    ULONG Index;

    Status = RegSetKeyValueW(HKEY_CURRENT_USER, g_Key, g_Value, REG_DWORD, &Places, sizeof(Places));
    ok(Status == ERROR_SUCCESS, "RegSetKeyValueW returned %ld\n", Status);
    for (Index = 0; Index < Scan->Count; Index++)
    {
        if (Scan->Bars[Index].Main)
            SendMessageW(Scan->Bars[Index].Tray, WM_SETTINGCHANGE, 0, (LPARAM)L"TraySettings");
    }
}

static VOID
TellTaskbars(const TASKBAR_SCAN *Scan, WPARAM Code, HWND Window)
{
    ULONG Index;

    for (Index = 0; Index < Scan->Count; Index++)
        SendMessageW(Scan->Bars[Index].TaskSwitch, g_ShellHook, Code, (LPARAM)Window);
}

/* DefWindowProc passes an application command on to the shell hook windows, after everything that was posted before */
static BOOL
WaitForTaskbar(const TASKBAR *Bar)
{
    static WORD Request;
    LPARAM Command = MAKELPARAM(++Request, 0xFFF);
    MSG Msg;

    if (!PostMessageW(Bar->Tray, WM_APPCOMMAND, (WPARAM)g_Listener, Command))
        return FALSE;
    while (MsgWaitForMultipleObjects(1, &g_Explorer, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        {
            if (Msg.hwnd == g_Listener && Msg.message == g_ShellHook && Msg.wParam == HSHELL_APPCOMMAND &&
                Msg.lParam == Command)
            {
                return TRUE;
            }
            DispatchMessageW(&Msg);
        }
    }
    return FALSE;
}

static LONG
CountButtons(const TASKBAR *Bar)
{
    BOOL Answered = WaitForTaskbar(Bar);

    ok(Answered, "the taskbar did not answer\n");
    return Answered ? (LONG)SendMessageW(Bar->Toolbar, TB_BUTTONCOUNT, 0, 0) : -1;
}

/* The taskbar drops a notice about a window that is gone, and answers all the same */
static VOID
TestDroppedNotice(const TASKBAR_SCAN *Scan)
{
    HWND Gone = CreateWindowExW(0, L"TaskbarPlacesWindow", L"Gone", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    ULONG Index;

    ok(Gone != NULL && DestroyWindow(Gone), "no destroyed window, error %lu\n", GetLastError());
    for (Index = 0; Index < Scan->Count; Index++)
    {
        const TASKBAR *Bar = &Scan->Bars[Index];

        ok(GetWindowThreadProcessId(Bar->Tray, NULL) == GetWindowThreadProcessId(Bar->TaskSwitch, NULL),
           "the windows of the taskbar belong to different threads\n");
        ok(PostMessageW(Bar->TaskSwitch, g_ShellHook, HSHELL_WINDOWCREATED, (LPARAM)Gone),
           "PostMessageW failed: %lu\n", GetLastError());
        ok(WaitForTaskbar(Bar), "the taskbar did not answer after a dropped notice\n");
    }
}

/* Other programs' buttons come and go: the window's own button is the one that goes when the taskbar hears it is gone */
static VOID
CheckButtons(const TASKBAR_SCAN *Scan, DWORD Places, HMONITOR Monitor, HWND Window, PCSTR When)
{
    ULONG Index;

    for (Index = 0; Index < Scan->Count; Index++)
    {
        const TASKBAR *Bar = &Scan->Bars[Index];
        BOOL Expected = Places == 0 || (Places == 1 && Bar->Main) || Bar->Monitor == Monitor;
        LONG Shown = CountButtons(Bar);

        SendMessageW(Bar->TaskSwitch, g_ShellHook, HSHELL_WINDOWDESTROYED, (LPARAM)Window);
        Shown -= CountButtons(Bar);
        ok(Shown == Expected, "mode %lu, %s: the %s taskbar of %s display has %ld buttons for the window, expected %d\n",
           Places, When, Bar->Main ? "main" : "other", Bar->Monitor == Monitor ? "the window's" : "another",
           Shown, Expected);
    }
}

static VOID
MoveToTaskbar(HWND Window, const TASKBAR *Bar)
{
    MONITORINFO Info = { sizeof(Info) };

    ok(GetMonitorInfoW(Bar->Monitor, &Info), "the taskbar is on no display\n");
    SetWindowPos(Window, NULL, Info.rcWork.left + 40, Info.rcWork.top + 40, 320, 200, SWP_NOZORDER | SWP_NOACTIVATE);
    ok(MonitorFromWindow(Window, MONITOR_DEFAULTTONULL) == Bar->Monitor, "the window did not move to the display\n");
}

/* The window stays shown: the shell's own notices about it can only repeat what the taskbars were told here */
static VOID
TestPlaces(const TASKBAR_SCAN *Scan, DWORD Places, HWND Window)
{
    ULONG Index;

    for (Index = 0; Index < Scan->Count; Index++)
    {
        const TASKBAR *Bar = &Scan->Bars[Index], *Next = &Scan->Bars[(Index + 1) % Scan->Count];

        MoveToTaskbar(Window, Bar);
        SetPlaces(Scan, 0);
        TellTaskbars(Scan, HSHELL_WINDOWCREATED, Window);
        CheckButtons(Scan, 0, Bar->Monitor, Window, "before the setting changed");
        TellTaskbars(Scan, HSHELL_WINDOWCREATED, Window);
        SetPlaces(Scan, Places);
        CheckButtons(Scan, Places, Bar->Monitor, Window, "after the setting changed");

        TellTaskbars(Scan, HSHELL_WINDOWCREATED, Window);
        MoveToTaskbar(Window, Next);
        TellTaskbars(Scan, HSHELL_MONITORCHANGED, Window);
        CheckButtons(Scan, Places, Next->Monitor, Window, "moved");
        TellTaskbars(Scan, HSHELL_WINDOWCREATED, Window);
        CheckButtons(Scan, Places, Next->Monitor, Window, "told again");
    }
}

static ULONG
CountMonitorMessages(HWND Listener, HWND Window)
{
    ULONG Count = 0;
    MSG Msg;

    while (PeekMessageW(&Msg, Listener, g_ShellHook, g_ShellHook, PM_REMOVE))
    {
        if (Msg.wParam == HSHELL_MONITORCHANGED && (HWND)Msg.lParam == Window)
            Count++;
    }
    return Count;
}

static VOID
TestMonitorMessage(const TASKBAR_SCAN *Scan, HWND Window)
{
    HWND Listener = g_Listener;
    ULONG Count;
    RECT Rect;

    MoveToTaskbar(Window, &Scan->Bars[0]);
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    CountMonitorMessages(Listener, Window);

    GetWindowRect(Window, &Rect);
    SetWindowPos(Window, NULL, Rect.left + 10, Rect.top + 10, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    Count = CountMonitorMessages(Listener, Window);
    ok(Count == 0, "%lu messages for a move on the same display\n", Count);
    MoveToTaskbar(Window, &Scan->Bars[1]);
    Count = CountMonitorMessages(Listener, Window);
    ok(Count == 1, "%lu messages for a move to another display\n", Count);
    ShowWindow(Window, SW_HIDE);
    CountMonitorMessages(Listener, Window);
    MoveToTaskbar(Window, &Scan->Bars[0]);
    Count = CountMonitorMessages(Listener, Window);
    ok(Count == 0, "%lu messages for a hidden window\n", Count);

    TellTaskbars(Scan, HSHELL_WINDOWDESTROYED, Window);
}

static VOID CALLBACK
WindowShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
}

/* Explorer shows the other taskbars some time after a display joined the desktop */
static VOID
FindTaskbars(TASKBAR_SCAN *Scan)
{
    HWINEVENTHOOK Hook;
    DWORD ProcessId = 0, Enabled = 1, Size = sizeof(Enabled);
    MSG Msg;

    GetWindowThreadProcessId(FindWindowW(L"Shell_TrayWnd", NULL), &ProcessId);
    RegGetValueW(HKEY_CURRENT_USER, g_Key, L"MMTaskbarEnabled", RRF_RT_REG_DWORD, NULL, &Enabled, &Size);
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, WindowShown, ProcessId, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed: %lu\n", GetLastError());
    for (;;)
    {
        ZeroMemory(Scan, sizeof(*Scan));
        EnumWindows(ScanTaskbar, (LPARAM)Scan);
        if (Scan->Count >= 2 || ProcessId == 0 || !Enabled || Hook == NULL || GetSystemMetrics(SM_CMONITORS) < 2 ||
            GetMessageW(&Msg, NULL, 0, 0) <= 0)
        {
            break;
        }
        DispatchMessageW(&Msg);
    }
    if (Hook != NULL)
        UnhookWinEvent(Hook);
}

START_TEST(TaskbarPlaces)
{
    WNDCLASSW Class = { 0 };
    TASKBAR_SCAN Scan;
    DWORD ProcessId = 0, Saved = 0, Size = sizeof(Saved), Places;
    BOOL HasSaved, Listening;
    HWND Window;

    FindTaskbars(&Scan);
    if (Scan.Count < 2)
    {
        skip("no taskbar on each of several displays\n");
        return;
    }
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"TaskbarPlacesWindow";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());
    g_ShellHook = RegisterWindowMessageW(L"SHELLHOOK");
    HasSaved = RegGetValueW(HKEY_CURRENT_USER, g_Key, g_Value, RRF_RT_REG_DWORD, NULL, &Saved, &Size) == ERROR_SUCCESS;

    Window = CreateWindowExW(0, L"TaskbarPlacesWindow", L"TaskbarPlaces", WS_OVERLAPPEDWINDOW, 0, 0, 320, 200,
                             NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    g_Listener = CreateWindowExW(0, L"TaskbarPlacesWindow", L"Listener", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    Listening = g_Listener != NULL && RegisterShellHookWindow(g_Listener);
    ok(Listening, "no shell hook window, error %lu\n", GetLastError());
    GetWindowThreadProcessId(Scan.Bars[0].Tray, &ProcessId);
    g_Explorer = OpenProcess(SYNCHRONIZE, FALSE, ProcessId);
    ok(g_Explorer != NULL, "OpenProcess failed: %lu\n", GetLastError());
    if (Window != NULL && Listening && g_Explorer != NULL)
    {
        TestDroppedNotice(&Scan);
        ShowWindow(Window, SW_SHOWNOACTIVATE);
        for (Places = 0; Places < PLACES; Places++)
            TestPlaces(&Scan, Places, Window);
        TestMonitorMessage(&Scan, Window);
    }
    if (Listening)
        DeregisterShellHookWindow(g_Listener);
    if (g_Listener != NULL)
        DestroyWindow(g_Listener);
    if (Window != NULL)
        DestroyWindow(Window);
    if (g_Explorer != NULL)
        CloseHandle(g_Explorer);

    SetPlaces(&Scan, Saved);
    if (!HasSaved)
        RegDeleteKeyValueW(HKEY_CURRENT_USER, g_Key, g_Value);
    UnregisterClassW(L"TaskbarPlacesWindow", GetModuleHandleW(NULL));
}
