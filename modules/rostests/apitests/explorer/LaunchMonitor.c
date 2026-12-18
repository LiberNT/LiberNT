/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a program opens on the monitor it is started from
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <exdisp.h>
#include <servprov.h>
#include <strsafe.h>

#define TWM_OPENSTARTMENU (WM_USER + 260)
#define MAX_TASKBARS      8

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

static WCHAR g_Program[MAX_PATH], g_Link[MAX_PATH];
static UINT g_ShellHook;
static HANDLE g_Explorer;
static HWND g_Listener;

static BOOL CALLBACK
FindTaskSwitch(HWND Window, LPARAM Param)
{
    TASKBAR *Bar = (TASKBAR *)Param;
    WCHAR Class[64];

    if (!GetClassNameW(Window, Class, ARRAYSIZE(Class)) || wcscmp(Class, L"MSTaskSwWClass"))
        return TRUE;
    Bar->TaskSwitch = Window;
    Bar->Toolbar = FindWindowExW(Window, NULL, TOOLBARCLASSNAMEW, NULL);
    return FALSE;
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
    if ((!Main && wcscmp(Class, L"Shell_SecondaryTrayWnd")) || Scan->Count == ARRAYSIZE(Scan->Bars))
        return TRUE;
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

static VOID CALLBACK
WindowShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    if (Object == OBJID_WINDOW)
        PostMessageW(NULL, WM_NULL, 0, 0);
}

static HWND
WaitForWindow(PCWSTR Class)
{
    HWND Window;
    MSG Msg;

    while ((Window = FindWindowW(Class, NULL)) == NULL || !IsWindowVisible(Window))
    {
        if (GetMessageW(&Msg, NULL, 0, 0) <= 0)
            return NULL;
        DispatchMessageW(&Msg);
    }
    return Window;
}

/* DefWindowProc passes an application command on to the shell hook windows, after everything that was posted before */
static VOID
WaitForTaskbars(const TASKBAR_SCAN *Scan)
{
    static WORD Request;
    ULONG Index;

    for (Index = 0; Index < Scan->Count; Index++)
    {
        LPARAM Command = MAKELPARAM(++Request, 0xFFF);
        BOOL Answered = FALSE;
        MSG Msg;

        ok(PostMessageW(Scan->Bars[Index].Tray, WM_APPCOMMAND, (WPARAM)g_Listener, Command), "PostMessageW failed: %lu\n",
           GetLastError());
        while (!Answered && MsgWaitForMultipleObjects(1, &g_Explorer, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
        {
            while (!Answered && PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            {
                Answered = Msg.hwnd == g_Listener && Msg.message == g_ShellHook && Msg.wParam == HSHELL_APPCOMMAND &&
                           Msg.lParam == Command;
                DispatchMessageW(&Msg);
            }
        }
        ok(Answered, "taskbar %lu did not answer\n", Index);
    }
}

static VOID
TellTaskbars(const TASKBAR_SCAN *Scan, WPARAM Code, HWND Window)
{
    ULONG Index;

    for (Index = 0; Index < Scan->Count; Index++)
        PostMessageW(Scan->Bars[Index].TaskSwitch, g_ShellHook, Code, (LPARAM)Window);
    WaitForTaskbars(Scan);
}

static VOID
CloseProgram(const TASKBAR_SCAN *Scan, HWND Window)
{
    DWORD ProcessId = 0;
    HANDLE Process;

    GetWindowThreadProcessId(Window, &ProcessId);
    Process = OpenProcess(SYNCHRONIZE, FALSE, ProcessId);
    ok(Process != NULL, "no process of the window: %lu\n", GetLastError());
    PostMessageW(Window, WM_CLOSE, 0, 0);
    if (Process != NULL)
    {
        WaitForSingleObject(Process, INFINITE);
        CloseHandle(Process);
    }
    TellTaskbars(Scan, HSHELL_WINDOWDESTROYED, Window);
}

static VOID
CheckProgram(const TASKBAR_SCAN *Scan, PCSTR Name, HMONITOR Expected)
{
    HWND Window = WaitForWindow(L"LaunchMonitorWindow");
    MONITORINFO Info = { sizeof(Info) };
    RECT Rect;

    GetWindowRect(Window, &Rect);
    GetMonitorInfoW(Expected, &Info);
    ok(MonitorFromWindow(Window, MONITOR_DEFAULTTONULL) == Expected, "%s: the window is at %s, its monitor at %s\n", Name,
       wine_dbgstr_rect(&Rect), wine_dbgstr_rect(&Info.rcMonitor));
    CloseProgram(Scan, Window);
}

static BOOL
Execute(PCWSTR File, PCWSTR Verb, ULONG Mask, HWND Owner, HMONITOR Monitor)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info) };
    BOOL Result;

    Info.fMask = Mask | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    Info.hwnd = Owner;
    Info.lpVerb = Verb;
    Info.lpFile = File;
    Info.nShow = SW_SHOWNORMAL;
    Info.hMonitor = Monitor;
    Result = ShellExecuteExW(&Info);
    ok(Result, "starting %ls with mask %#lx failed: %lu\n", File, Mask, GetLastError());
    if (Result && (Mask & SEE_MASK_NOCLOSEPROCESS) && Info.hProcess != NULL)
        CloseHandle(Info.hProcess);
    return Result;
}

static VOID
TestShellExecute(const TASKBAR_SCAN *Scan, HMONITOR Monitor, HMONITOR Other)
{
    MONITORINFO Info = { sizeof(Info) };
    HWND Owner;

    if (Execute(g_Program, NULL, SEE_MASK_HMONITOR, NULL, Monitor))
        CheckProgram(Scan, "program", Monitor);
    if (Execute(g_Link, NULL, SEE_MASK_HMONITOR, NULL, Monitor))
        CheckProgram(Scan, "shortcut", Monitor);
    if (Execute(g_Link, NULL, SEE_MASK_HMONITOR | SEE_MASK_NOCLOSEPROCESS, NULL, Monitor))
        CheckProgram(Scan, "shortcut with a process handle", Monitor);
    if (Execute(g_Link, NULL, SEE_MASK_HMONITOR | SEE_MASK_INVOKEIDLIST, NULL, Monitor))
        CheckProgram(Scan, "shortcut by its menu", Monitor);

    GetMonitorInfoW(Monitor, &Info);
    Owner = CreateWindowExW(0, L"static", L"LaunchMonitor owner", WS_POPUP, Info.rcMonitor.left + 50, Info.rcMonitor.top + 50, 100,
                            100, NULL, NULL, NULL, NULL);
    ok(Owner != NULL, "no owner window: %lu\n", GetLastError());
    if (Execute(g_Link, NULL, 0, Owner, NULL))
        CheckProgram(Scan, "shortcut with an owner window", Monitor);
    if (Execute(g_Link, NULL, SEE_MASK_HMONITOR, Owner, Other))
        CheckProgram(Scan, "shortcut with an owner window on another monitor", Other);
    DestroyWindow(Owner);
}

static VOID
TestStartMenu(const TASKBAR_SCAN *Scan, const TASKBAR *Bar)
{
    WCHAR Name[MAX_PATH];
    HWND Menu, Edit;

    SendMessageW(Bar->Tray, TWM_OPENSTARTMENU, 0, 0);
    Menu = FindWindowW(L"StartMenu2", NULL);
    if (Menu == NULL || !IsWindowVisible(Menu))
    {
        skip("this Start menu has no search box\n");
        return;
    }
    ok(MonitorFromWindow(Menu, MONITOR_DEFAULTTONULL) == Bar->Monitor, "the Start menu is on another monitor\n");
    Edit = FindWindowExW(Menu, NULL, L"EDIT", NULL);
    ok(Edit != NULL, "the Start menu has no search box\n");
    StringCchCopyW(Name, ARRAYSIZE(Name), wcsrchr(g_Link, L'\\') + 1);
    *wcsrchr(Name, L'.') = UNICODE_NULL;
    SendMessageW(Edit, WM_SETTEXT, 0, (LPARAM)Name);
    SendMessageW(Edit, WM_KEYDOWN, VK_RETURN, 0);
    CheckProgram(Scan, Bar->Main ? "Start menu of the main taskbar" : "Start menu of another taskbar", Bar->Monitor);
}

static INT
CheckedButton(const TASKBAR *Bar)
{
    INT Index, Count = (INT)SendMessageW(Bar->Toolbar, TB_BUTTONCOUNT, 0, 0);

    for (Index = 0; Index < Count; Index++)
    {
        LRESULT State = SendMessageW(Bar->Toolbar, TB_GETSTATE, Index, 0);

        if (State != -1 && (State & TBSTATE_CHECKED))
            return Index;
    }
    return -1;
}

static VOID
TestPinned(const TASKBAR_SCAN *Scan)
{
    INT Buttons[MAX_TASKBARS];
    HWND Window;
    ULONG Index;

    if (!Execute(g_Program, L"taskbarpin", SEE_MASK_INVOKEIDLIST, NULL, NULL))
        return;
    WaitForTaskbars(Scan);
    if (Execute(g_Program, NULL, 0, NULL, NULL) && (Window = WaitForWindow(L"LaunchMonitorWindow")) != NULL)
    {
        TellTaskbars(Scan, HSHELL_WINDOWCREATED, Window);
        TellTaskbars(Scan, HSHELL_WINDOWACTIVATED, Window);
        for (Index = 0; Index < Scan->Count; Index++)
            Buttons[Index] = CheckedButton(&Scan->Bars[Index]);
        CloseProgram(Scan, Window);
        for (Index = 0; Index < Scan->Count; Index++)
        {
            const TASKBAR *Bar = &Scan->Bars[Index];
            BOOL Pinned = Buttons[Index] >= 0 && SendMessageW(Bar->Toolbar, TB_GETSTATE, Buttons[Index], 0) != -1;

            ok(Pinned, "taskbar %lu has no button for the pinned program\n", Index);
            if (!Pinned)
                continue;
            PostMessageW(Bar->TaskSwitch, WM_COMMAND, MAKEWPARAM(Buttons[Index], BN_CLICKED), (LPARAM)Bar->Toolbar);
            CheckProgram(Scan, Bar->Main ? "pinned on the main taskbar" : "pinned on another taskbar", Bar->Monitor);
        }
    }
    Execute(g_Program, L"taskbarunpin", SEE_MASK_INVOKEIDLIST, NULL, NULL);
}

static IShellView *
DesktopView(VOID)
{
    IShellBrowser *Browser = NULL;
    IDispatch *Dispatch = NULL;
    IShellWindows *Windows;
    IShellView *View = NULL;
    VARIANT Folder, Root;
    LONG Window;

    if (FAILED(CoCreateInstance(&CLSID_ShellWindows, NULL, CLSCTX_LOCAL_SERVER, &IID_IShellWindows, (void **)&Windows)))
        return NULL;
    V_VT(&Folder) = VT_I4;
    V_I4(&Folder) = CSIDL_DESKTOP;
    V_VT(&Root) = VT_EMPTY;
    IShellWindows_FindWindowSW(Windows, &Folder, &Root, SWC_DESKTOP, &Window, SWFO_NEEDDISPATCH, &Dispatch);
    IShellWindows_Release(Windows);
    if (Dispatch == NULL)
        return NULL;
    IUnknown_QueryService((IUnknown *)Dispatch, &SID_STopLevelBrowser, &IID_IShellBrowser, (void **)&Browser);
    IDispatch_Release(Dispatch);
    if (Browser == NULL)
        return NULL;
    IShellBrowser_QueryActiveShellView(Browser, &View);
    IShellBrowser_Release(Browser);
    return View;
}

/* The desktop covers every monitor: what it opens goes to the one the mouse is on */
static VOID
TestDesktop(const TASKBAR_SCAN *Scan, const HMONITOR *Monitors, ULONG Count)
{
    IShellView *View = DesktopView();
    LPITEMIDLIST Item = NULL;
    WCHAR Link[MAX_PATH];
    HWND Window = NULL, List;
    HRESULT Result;
    ULONG Index;

    ok(View != NULL, "no desktop view\n");
    if (View == NULL)
        return;
    IShellView_GetWindow(View, &Window);
    List = FindWindowExW(Window, NULL, WC_LISTVIEWW, NULL);
    ok(List != NULL, "the desktop has no list of icons\n");
    SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, Link);
    StringCchCatW(Link, ARRAYSIZE(Link), wcsrchr(g_Link, L'\\'));
    ok(CopyFileW(g_Link, Link, FALSE), "CopyFileW failed: %lu\n", GetLastError());
    SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW | SHCNF_FLUSH, Link, NULL);
    Result = SHParseDisplayName(Link, NULL, &Item, 0, NULL);
    ok(Result == S_OK, "SHParseDisplayName returned %#lx\n", Result);
    for (Index = 0; Item != NULL && List != NULL && Index < Count; Index++)
    {
        MONITORINFO Info = { sizeof(Info) };

        Result = IShellView_SelectItem(View, ILFindLastID(Item), SVSI_SELECT | SVSI_FOCUSED | SVSI_DESELECTOTHERS | SVSI_ENSUREVISIBLE);
        ok(Result == S_OK, "SelectItem returned %#lx\n", Result);
        if (Result != S_OK)
            break;
        GetMonitorInfoW(Monitors[Index], &Info);
        ok(SetCursorPos((Info.rcMonitor.left + Info.rcMonitor.right) / 2, (Info.rcMonitor.top + Info.rcMonitor.bottom) / 2),
           "SetCursorPos failed: %lu\n", GetLastError());
        PostMessageW(List, WM_KEYDOWN, VK_RETURN, 0);
        CheckProgram(Scan, (Info.dwFlags & MONITORINFOF_PRIMARY) ? "desktop with the mouse on the main monitor"
                                                                 : "desktop with the mouse on another monitor", Monitors[Index]);
    }
    DeleteFileW(Link);
    SHChangeNotify(SHCNE_DELETE, SHCNF_PATHW | SHCNF_FLUSH, Link, NULL);
    ILFree(Item);
    IShellView_Release(View);
}

static BOOL
CreateProgramLink(VOID)
{
    IShellLinkW *Link;
    IPersistFile *File;
    HRESULT Result;

    if (FAILED(SHGetFolderPathW(NULL, CSIDL_PROGRAMS, NULL, SHGFP_TYPE_CURRENT, g_Link)) ||
        FAILED(StringCchCatW(g_Link, ARRAYSIZE(g_Link), L"\\LaunchMonitorProbe.lnk")))
    {
        return FALSE;
    }
    Result = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&Link);
    if (FAILED(Result))
        return FALSE;
    Result = IShellLinkW_SetPath(Link, g_Program);
    if (SUCCEEDED(Result))
        Result = IShellLinkW_QueryInterface(Link, &IID_IPersistFile, (void **)&File);
    if (SUCCEEDED(Result))
    {
        Result = IPersistFile_Save(File, g_Link, TRUE);
        IPersistFile_Release(File);
    }
    IShellLinkW_Release(Link);
    return SUCCEEDED(Result);
}

static BOOL CALLBACK
FindOther(HMONITOR Monitor, HDC Dc, LPRECT Rect, LPARAM Param)
{
    MONITORINFO Info = { sizeof(Info) };

    if (!GetMonitorInfoW(Monitor, &Info) || (Info.dwFlags & MONITORINFOF_PRIMARY))
        return TRUE;
    *(HMONITOR *)Param = Monitor;
    return FALSE;
}

START_TEST(LaunchMonitor)
{
    HMONITOR Main = MonitorFromPoint((POINT){ 0, 0 }, MONITOR_DEFAULTTOPRIMARY), Other = NULL;
    TASKBAR_SCAN Scan = { 0 };
    HWINEVENTHOOK Hook;
    DWORD ProcessId = 0;
    ULONG Index;

    EnumDisplayMonitors(NULL, NULL, FindOther, (LPARAM)&Other);
    if (Other == NULL)
    {
        skip("the desktop has one monitor\n");
        return;
    }
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    g_ShellHook = RegisterWindowMessageW(L"SHELLHOOK");
    GetModuleFileNameW(NULL, g_Program, ARRAYSIZE(g_Program));
    StringCchCopyW(wcsrchr(g_Program, L'\\') + 1, 32, L"explorer_apitest_window.exe");
    ok(GetFileAttributesW(g_Program) != INVALID_FILE_ATTRIBUTES, "%ls is missing\n", g_Program);
    ok(CreateProgramLink(), "no shortcut to the program\n");
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, WindowShown, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "no event hook: %lu\n", GetLastError());
    EnumWindows(ScanTaskbar, (LPARAM)&Scan);
    if (Scan.Count != 0)
    {
        g_Listener = CreateWindowExW(0, L"static", L"LaunchMonitor listener", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
        ok(g_Listener != NULL && RegisterShellHookWindow(g_Listener), "no shell hook window: %lu\n", GetLastError());
        GetWindowThreadProcessId(Scan.Bars[0].Tray, &ProcessId);
        g_Explorer = OpenProcess(SYNCHRONIZE, FALSE, ProcessId);
        ok(g_Explorer != NULL, "OpenProcess failed: %lu\n", GetLastError());
    }

    if (Hook != NULL && GetFileAttributesW(g_Program) != INVALID_FILE_ATTRIBUTES)
    {
        TestShellExecute(&Scan, Other, Main);
        TestShellExecute(&Scan, Main, Other);
        TestDesktop(&Scan, (const HMONITOR[]){ Main, Other }, 2);
        if (Scan.Count < 2)
            skip("%lu taskbars of this shell\n", Scan.Count);
        else if (g_Explorer != NULL)
        {
            for (Index = 0; Index < Scan.Count; Index++)
                TestStartMenu(&Scan, &Scan.Bars[Index]);
            TestPinned(&Scan);
        }
    }
    if (Hook != NULL)
        UnhookWinEvent(Hook);
    if (g_Listener != NULL)
    {
        DeregisterShellHookWindow(g_Listener);
        DestroyWindow(g_Listener);
    }
    if (g_Explorer != NULL)
        CloseHandle(g_Explorer);
    DeleteFileW(g_Link);
    CoUninitialize();
}
