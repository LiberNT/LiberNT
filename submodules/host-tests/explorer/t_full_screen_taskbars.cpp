/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A full-screen window lowers the taskbar of its own display only, and the desktop lowers none
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "traywndhost.h"
#include "base/shell/explorer/taskswnd.cpp"

#define SHELL_THREAD 1
#define DESKTOP_THREAD 2
#define APP_THREAD 3
#define SHELL_HOOK_MESSAGE 0xC123
#define TIMER_COUNT 16

struct HOST_WINDOW
{
    const WCHAR *Class;
    RECT Rect;
    DWORD Thread;
    BOOL Visible, Topmost, NonRude;
    CMessageMap *Map;
    HWND Above, Below;
};

static HOST_WINDOW Windows[8];
static UINT WindowCount;
static HWND Top, Foreground, NextForeground;
static const RECT Monitors[2] = {{0, 0, 1280, 800}, {1280, 0, 2304, 768}};
static const RECT Screen = {0, 0, 2304, 800};
static struct { HWND Window; UINT_PTR Id; } Timers[TIMER_COUNT];
static BOOL AppBarsFullScreen[2];

static HOST_WINDOW *Get(HWND Window)
{
    ULONG_PTR Index = (ULONG_PTR)Window / 0x10;

    return Index != 0 && Index <= WindowCount && (ULONG_PTR)Window % 0x10 == 0 ? &Windows[Index - 1] : NULL;
}

static void Unlink(HWND Window)
{
    HOST_WINDOW *Entry = Get(Window);

    if (Entry->Above)
        Get(Entry->Above)->Below = Entry->Below;
    else
        Top = Entry->Below;
    if (Entry->Below)
        Get(Entry->Below)->Above = Entry->Above;
    Entry->Above = Entry->Below = NULL;
}

static void LinkBelow(HWND Window, HWND Above)
{
    HOST_WINDOW *Entry = Get(Window);

    Entry->Above = Above;
    Entry->Below = Above ? Get(Above)->Below : Top;
    if (Entry->Below)
        Get(Entry->Below)->Above = Window;
    if (Above)
        Get(Above)->Below = Window;
    else
        Top = Window;
}

static void Place(HWND Window, HWND After)
{
    HOST_WINDOW *Entry = Get(Window);
    HWND Above = NULL, Next;

    Unlink(Window);
    if (After == HWND_TOPMOST)
        Entry->Topmost = TRUE;
    else if (After == HWND_NOTOPMOST || After == HWND_BOTTOM)
        Entry->Topmost = FALSE;
    if (After == HWND_BOTTOM)
    {
        for (Next = Top; Next; Next = Get(Next)->Below)
            Above = Next;
    }
    else if (Get(After))
    {
        Above = After;
        Entry->Topmost = Get(After)->Topmost;
    }
    else if (!Entry->Topmost)
    {
        for (Next = Top; Next && Get(Next)->Topmost; Next = Get(Next)->Below)
            Above = Next;
    }
    LinkBelow(Window, Above);
}

static HWND AddWindow(const WCHAR *Class, const RECT &Rect, DWORD Thread, BOOL Visible, CMessageMap *Map)
{
    HWND Window = (HWND)(ULONG_PTR)(++WindowCount * 0x10);

    Windows[WindowCount - 1] = {Class, Rect, Thread, Visible, FALSE, FALSE, Map, NULL, NULL};
    LinkBelow(Window, NULL);
    Place(Window, HWND_TOP);
    return Window;
}

static BOOL IsAbove(HWND Upper, HWND Lower)
{
    for (; Upper; Upper = Get(Upper)->Below)
    {
        if (Upper == Lower)
            return TRUE;
    }
    return FALSE;
}

static UINT MonitorOf(const RECT &Rect)
{
    LONG Best = -1;
    UINT Index, Found = 0;

    for (Index = 0; Index < _countof(Monitors); ++Index)
    {
        LONG Width = min(Rect.right, Monitors[Index].right) - max(Rect.left, Monitors[Index].left);
        LONG Height = min(Rect.bottom, Monitors[Index].bottom) - max(Rect.top, Monitors[Index].top);
        LONG Area = Width > 0 && Height > 0 ? Width * Height : 0;

        if (Area > Best)
        {
            Best = Area;
            Found = Index;
        }
    }
    return Found;
}

extern "C"
{
BOOL WINAPI IsWindow(HWND Window) { return Get(Window) != NULL; }
BOOL WINAPI IsWindowVisible(HWND Window) { return Get(Window) && Get(Window)->Visible; }
HWND WINAPI GetDesktopWindow(void) { return (HWND)0x1000; }
HWND WINAPI GetForegroundWindow(void) { return Foreground; }
HWND WINAPI GetParent(HWND) { return NULL; }
UINT WINAPI RegisterWindowMessageW(LPCWSTR) { return SHELL_HOOK_MESSAGE; }
int WINAPI GetSystemMetrics(int) { return 0; }
int ros_dbg_log(enum __wine_debug_class, struct __wine_debug_channel *, const char *, const char *, int, const char *, ...) { return 0; }
HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }
LPVOID WINAPI HeapAlloc(HANDLE, DWORD, SIZE_T Size) { return calloc(1, Size); }
BOOL WINAPI HeapFree(HANDLE, DWORD, LPVOID Memory) { free(Memory); return TRUE; }
VOID WINAPI EnterCriticalSection(CRITICAL_SECTION *) { }
VOID WINAPI LeaveCriticalSection(CRITICAL_SECTION *) { }

HANDLE WINAPI GetPropW(HWND Window, LPCWSTR Name)
{
    return Get(Window) && !wcscmp(Name, L"NonRudeHWND") && Get(Window)->NonRude ? (HANDLE)1 : NULL;
}

BOOL WINAPI SetPropW(HWND Window, LPCWSTR Name, HANDLE Data)
{
    if (!wcscmp(Name, L"NonRudeHWND"))
        Get(Window)->NonRude = Data != NULL;
    return TRUE;
}

DWORD WINAPI GetWindowThreadProcessId(HWND Window, LPDWORD Process)
{
    if (Process)
        *Process = Get(Window) ? Get(Window)->Thread : 0;
    return Get(Window) ? Get(Window)->Thread : 0;
}

LONG WINAPI GetWindowLongW(HWND Window, int Index)
{
    return Index == GWL_EXSTYLE && Get(Window)->Topmost ? WS_EX_TOPMOST : 0;
}

LONG_PTR WINAPI GetWindowLongPtrW(HWND Window, int Index) { return GetWindowLongW(Window, Index); }

BOOL WINAPI GetWindowRect(HWND Window, LPRECT Rect)
{
    *Rect = Get(Window)->Rect;
    return TRUE;
}

int WINAPI GetClassNameW(HWND Window, LPWSTR Name, int Count)
{
    int Length = (int)wcslen(Get(Window)->Class);

    CHECK(Length < Count);
    wcscpy(Name, Get(Window)->Class);
    return Length;
}

HWND WINAPI GetWindow(HWND Window, UINT Command)
{
    CHECK(Command == GW_HWNDPREV);
    return Get(Window)->Above;
}

BOOL WINAPI SetWindowPos(HWND Window, HWND After, int, int, int, int, UINT Flags)
{
    CHECK((Flags & (SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER)) == (SWP_NOMOVE | SWP_NOSIZE));
    Place(Window, After);
    if (After == HWND_BOTTOM && NextForeground)
    {
        Foreground = NextForeground;
        NextForeground = NULL;
    }
    return TRUE;
}

VOID WINAPI SwitchToThisWindow(HWND Window, BOOL) { Foreground = Window; }

BOOL WINAPI EnumWindows(WNDENUMPROC Callback, LPARAM Parameter)
{
    HWND Window;

    for (Window = Top; Window; Window = Get(Window)->Below)
    {
        if (!Callback(Window, Parameter))
            return FALSE;
    }
    return TRUE;
}

BOOL WINAPI EnumDisplayMonitors(HDC, LPCRECT, MONITORENUMPROC Callback, LPARAM Parameter)
{
    for (UINT Index = 0; Index < _countof(Monitors); ++Index)
    {
        RECT Rect = Monitors[Index];

        if (!Callback((HMONITOR)(ULONG_PTR)(Index + 1), NULL, &Rect, Parameter))
            return FALSE;
    }
    return TRUE;
}

HMONITOR WINAPI MonitorFromWindow(HWND Window, DWORD)
{
    return Get(Window) ? (HMONITOR)(ULONG_PTR)(MonitorOf(Get(Window)->Rect) + 1) : (HMONITOR)1;
}

BOOL WINAPI GetMonitorInfoW(HMONITOR Monitor, LPMONITORINFO Info)
{
    Info->rcMonitor = Info->rcWork = Monitors[(ULONG_PTR)Monitor - 1];
    return TRUE;
}

BOOL WINAPI UnionRect(LPRECT Result, const RECT *A, const RECT *B)
{
    *Result = {min(A->left, B->left), min(A->top, B->top), max(A->right, B->right), max(A->bottom, B->bottom)};
    return TRUE;
}

BOOL WINAPI IntersectRect(LPRECT Result, const RECT *A, const RECT *B)
{
    *Result = {max(A->left, B->left), max(A->top, B->top), min(A->right, B->right), min(A->bottom, B->bottom)};
    if (Result->left < Result->right && Result->top < Result->bottom)
        return TRUE;
    *Result = {};
    return FALSE;
}

BOOL WINAPI EqualRect(const RECT *A, const RECT *B)
{
    return A->left == B->left && A->top == B->top && A->right == B->right && A->bottom == B->bottom;
}

LRESULT WINAPI SendMessageW(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    LRESULT Result = 0;

    if (Get(Window) && Get(Window)->Map)
        Get(Window)->Map->ProcessWindowMessage(Window, Message, wParam, lParam, Result, 0);
    return Result;
}

UINT_PTR WINAPI SetTimer(HWND Window, UINT_PTR Id, UINT, TIMERPROC)
{
    UINT Index, Free = TIMER_COUNT;

    for (Index = 0; Index < TIMER_COUNT; ++Index)
    {
        if (Timers[Index].Window == Window && Timers[Index].Id == Id)
            return Id;
        if (!Timers[Index].Window && Free == TIMER_COUNT)
            Free = Index;
    }
    CHECK(Free < TIMER_COUNT);
    Timers[Free] = {Window, Id};
    return Id;
}

BOOL WINAPI KillTimer(HWND Window, UINT_PTR Id)
{
    for (UINT Index = 0; Index < TIMER_COUNT; ++Index)
    {
        if (Timers[Index].Window == Window && Timers[Index].Id == Id)
        {
            Timers[Index] = {};
            return TRUE;
        }
    }
    return FALSE;
}
}

class CHostTray : public CTrayWindow
{
public:
    STDMETHODIMP NotifyFullScreenToAppBars(HMONITOR hMonitor, BOOL bFullOpening) override
    {
        AppBarsFullScreen[(ULONG_PTR)hMonitor - 1] = bFullOpening;
        return S_OK;
    }
};

/* Never destroyed: the taskbar buttons hold references to their taskbar until the process ends */
static CComObject<CHostTray> &MainTray = *new CComObject<CHostTray>;
static CComObject<CSecondaryTrayWindow> &SideTray = *new CComObject<CSecondaryTrayWindow>;
static CComObject<CTaskSwitchWnd> &MainSwitch = *new CComObject<CTaskSwitchWnd>;
static CComObject<CTaskSwitchWnd> &SideSwitch = *new CComObject<CTaskSwitchWnd>;
static HWND Trays[2], Desktop;

static struct
{
    HWND m_hWnd;

    void Create(HWND, LPCRECT, const WCHAR *Name, DWORD, DWORD)
    {
        m_hWnd = AddWindow(Name, Screen, DESKTOP_THREAD, TRUE, NULL);
    }

    HRESULT Initialize()
    {
        const WCHAR *szProgmanWindowName = L"Progman";
#define ChangeWindowMessageFilterEx(Window, Message, Action, Status)
#include "desktop_create.inc"
#undef ChangeWindowMessageFilterEx
        return S_OK;
    }
} Browser;

static CTaskSwitchWnd *Switches[] = {&MainSwitch, &SideSwitch};

/* win32k names no window when the activated one has no task button */
static void SendActivated()
{
    for (UINT Index = 0; Index < _countof(Switches); ++Index)
    {
        BOOL Handled = TRUE;

        Switches[Index]->OnShellHook(SHELL_HOOK_MESSAGE, HSHELL_WINDOWACTIVATED, 0, Handled);
    }
}

static void Activate(HWND Window)
{
    Foreground = Window;
    SendActivated();
}

static void ElapseValidationTimers()
{
    for (UINT Index = 0; Index < _countof(Switches); ++Index)
    {
        BOOL Handled = TRUE;

        CHECK(KillTimer(Switches[Index]->m_hWnd, TIMER_ID_VALIDATE_RUDE_APP));
        Switches[Index]->OnTimer(WM_TIMER, TIMER_ID_VALIDATE_RUDE_APP, 0, Handled);
    }
}

static void CheckTrays(HWND CoveredBy0, HWND CoveredBy1)
{
    HWND Covers[] = {CoveredBy0, CoveredBy1};

    for (UINT Index = 0; Index < _countof(Trays); ++Index)
    {
        CHECK(Get(Trays[Index])->Topmost == !Covers[Index]);
        CHECK(!Covers[Index] || IsAbove(Covers[Index], Trays[Index]));
        CHECK(AppBarsFullScreen[Index] == (Covers[Index] != NULL));
    }
}

static void TestDisplay(UINT Monitor, BOOL LateForeground)
{
    HWND Window = AddWindow(L"Static", Monitors[Monitor], APP_THREAD, TRUE, NULL);
    HWND CoveredBy0 = Monitor == 0 ? Window : NULL, CoveredBy1 = Monitor == 1 ? Window : NULL;

    if (LateForeground)
    {
        SendActivated();
        CheckTrays(NULL, NULL);
        Foreground = Window;
        ElapseValidationTimers();
    }
    else
    {
        Activate(Window);
    }
    CheckTrays(CoveredBy0, CoveredBy1);
    ElapseValidationTimers();
    CheckTrays(CoveredBy0, CoveredBy1);
    Get(Window)->Visible = FALSE;
    Activate(Desktop);
    CheckTrays(NULL, NULL);
    ElapseValidationTimers();
    CheckTrays(NULL, NULL);
    Unlink(Window);
    --WindowCount;
}

static void TestSwitchAway(UINT Monitor)
{
    HWND Window = AddWindow(L"Static", Monitors[Monitor], APP_THREAD, TRUE, NULL);

    NextForeground = Desktop;
    Activate(Window);
    CHECK(NextForeground == NULL);
    CHECK(Foreground == Desktop);
    SendActivated();
    CHECK(Foreground == Desktop);
    CheckTrays(NULL, NULL);
    Unlink(Window);
    --WindowCount;
}

int main()
{
    HWND First, Second;

    g_TaskbarSettings.sr.AlwaysOnTop = TRUE;
    CHECK(Browser.Initialize() == S_OK);
    Desktop = Browser.m_hWnd;
    Trays[0] = AddWindow(L"Shell_TrayWnd", {0, 760, 1280, 800}, SHELL_THREAD, TRUE, &MainTray);
    Trays[1] = AddWindow(L"Shell_SecondaryTrayWnd", {1280, 728, 2304, 768}, SHELL_THREAD, TRUE, &SideTray);
    MainTray.m_hWnd = Trays[0];
    SideTray.m_hWnd = Trays[1];
    MainSwitch.m_hWnd = AddWindow(L"MSTaskSwWClass", {}, SHELL_THREAD, FALSE, &MainSwitch);
    SideSwitch.m_hWnd = AddWindow(L"MSTaskSwWClass", {}, SHELL_THREAD, FALSE, &SideSwitch);
    MainSwitch.m_Tray = &MainTray;
    SideSwitch.m_Tray = &SideTray;
    SideTray.m_Primary = &MainTray;
    Place(Trays[0], HWND_TOPMOST);
    Place(Trays[1], HWND_TOPMOST);

    Activate(Desktop);
    CheckTrays(NULL, NULL);
    TestDisplay(1, FALSE);
    TestDisplay(0, FALSE);
    TestDisplay(1, TRUE);
    TestDisplay(0, TRUE);
    TestSwitchAway(1);
    TestSwitchAway(0);

    First = AddWindow(L"Static", Monitors[0], APP_THREAD, TRUE, NULL);
    Second = AddWindow(L"Static", Monitors[1], APP_THREAD, TRUE, NULL);
    Activate(Second);
    CheckTrays(First, Second);
    Get(First)->Visible = FALSE;
    Activate(Second);
    CheckTrays(NULL, Second);
    Get(Second)->Visible = FALSE;
    Activate(Desktop);
    CheckTrays(NULL, NULL);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
