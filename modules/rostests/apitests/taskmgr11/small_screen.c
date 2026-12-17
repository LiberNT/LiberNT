/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Task Manager on a 640x480 screen
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <winreg.h>
#include <shlwapi.h>

static HWND Frame;

static BOOL CALLBACK
FindFrame(HWND Window, LPARAM ProcessId)
{
    WCHAR Title[64];
    DWORD Owner;

    GetWindowThreadProcessId(Window, &Owner);
    if (Owner != (DWORD)ProcessId || GetWindow(Window, GW_OWNER) ||
        !GetWindowTextW(Window, Title, _countof(Title)) || wcscmp(Title, L"Task Manager"))
    {
        return TRUE;
    }
    Frame = Window;
    return FALSE;
}

static BOOL CALLBACK
CheckChild(HWND Window, LPARAM Param)
{
    RECT Client, Child;

    if (GetParent(Window) != Frame || !IsWindowVisible(Window))
        return TRUE;
    GetClientRect(Frame, &Client);
    GetWindowRect(Window, &Child);
    MapWindowPoints(NULL, Frame, (POINT *)&Child, 2);
    ok(Child.left >= 0 && Child.top >= 0 && Child.right <= Client.right && Child.bottom <= Client.bottom,
       "a child at (%ld,%ld)-(%ld,%ld) leaves the %ldx%ld client area\n",
       Child.left, Child.top, Child.right, Child.bottom, Client.right, Client.bottom);
    ok(Child.right > Child.left && Child.bottom > Child.top, "a visible child is empty\n");
    (*(int *)Param)++;
    return TRUE;
}

#define STARTUP_LIMIT 60000
#define EXIT_LIMIT 60000
#define DESKTOP_NAME L"taskmgr11_small_screen"
#define SETTINGS_KEY L"Software\\ReactOS\\TaskMgr11"
#define KEPT_KEY L"Software\\ReactOS\\TaskMgr11_small_screen"

static BOOL
Start(PROCESS_INFORMATION *Process)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR Path[MAX_PATH];
    DWORD Wait;

    Frame = NULL;
    Startup.lpDesktop = (LPWSTR)DESKTOP_NAME;
    GetSystemDirectoryW(Path, _countof(Path));
    wcscat(Path, L"\\taskmgr11.exe");
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, Process))
    {
        skip("taskmgr11.exe did not start, error %lu\n", GetLastError());
        return FALSE;
    }
    Wait = WaitForInputIdle(Process->hProcess, STARTUP_LIMIT);
    ok(Wait == 0, "Task Manager %s\n", Wait == WAIT_TIMEOUT ? "did not finish starting" : "ended early");
    if (Wait == 0)
    {
        EnumWindows(FindFrame, Process->dwProcessId);
        ok(Frame != NULL, "Task Manager has no window\n");
    }
    return TRUE;
}

static VOID
Stop(PROCESS_INFORMATION *Process)
{
    ok(TerminateProcess(Process->hProcess, 0), "TerminateProcess failed, error %lu\n", GetLastError());
    ok_long(WaitForSingleObject(Process->hProcess, EXIT_LIMIT), WAIT_OBJECT_0);
    CloseHandle(Process->hThread);
    CloseHandle(Process->hProcess);
}

static VOID
CheckWorkArea(const RECT *Work, const char *When)
{
    MONITORINFO Monitor = { sizeof(Monitor) };
    RECT Current;

    ok(SystemParametersInfoW(SPI_GETWORKAREA, 0, &Current, 0), "SPI_GETWORKAREA failed, error %lu\n", GetLastError());
    ok(EqualRect(&Current, Work), "%s: the work area is (%ld,%ld)-(%ld,%ld), expected (%ld,%ld)-(%ld,%ld)\n", When,
       Current.left, Current.top, Current.right, Current.bottom, Work->left, Work->top, Work->right, Work->bottom);
    ok(GetMonitorInfoW(MonitorFromRect(Work, MONITOR_DEFAULTTOPRIMARY), &Monitor), "GetMonitorInfo failed\n");
    ok(EqualRect(&Monitor.rcWork, Work), "%s: the monitor's work area is (%ld,%ld)-(%ld,%ld)\n", When,
       Monitor.rcWork.left, Monitor.rcWork.top, Monitor.rcWork.right, Monitor.rcWork.bottom);
}

static VOID
CheckInside(const RECT *Work, const char *When)
{
    RECT Rect;

    GetWindowRect(Frame, &Rect);
    ok(Rect.left >= Work->left && Rect.top >= Work->top && Rect.right <= Work->right && Rect.bottom <= Work->bottom,
       "%s: the window is at (%ld,%ld)-(%ld,%ld), the work area is (%ld,%ld)-(%ld,%ld)\n", When,
       Rect.left, Rect.top, Rect.right, Rect.bottom, Work->left, Work->top, Work->right, Work->bottom);
}

static VOID
CheckSmallSize(VOID)
{
    PROCESS_INFORMATION Process;
    MINMAXINFO Info;
    RECT Rect;
    int Children = 0;

    if (!Start(&Process))
        return;
    if (Frame)
    {
        ZeroMemory(&Info, sizeof(Info));
        SendMessageW(Frame, WM_GETMINMAXINFO, 0, (LPARAM)&Info);
        ok(Info.ptMinTrackSize.x <= 640, "the window cannot be narrower than %ld\n", Info.ptMinTrackSize.x);
        ok(Info.ptMinTrackSize.y <= 432, "the window cannot be lower than %ld\n", Info.ptMinTrackSize.y);

        ShowWindow(Frame, SW_SHOWNORMAL);
        ok(SetWindowPos(Frame, NULL, 0, 0, 640, 432, SWP_NOZORDER | SWP_NOACTIVATE),
           "SetWindowPos failed, error %lu\n", GetLastError());
        GetWindowRect(Frame, &Rect);
        ok(Rect.right - Rect.left == 640 && Rect.bottom - Rect.top == 432,
           "the window became %ldx%ld\n", Rect.right - Rect.left, Rect.bottom - Rect.top);
        EnumChildWindows(Frame, CheckChild, (LPARAM)&Children);
        ok(Children == 2, "%d visible children, expected the page and the search box\n", Children);
    }
    Stop(&Process);
}

static VOID
CheckSavedPlacement(HKEY Key, const RECT *Work, LONG Left, LONG Top, LONG Width, LONG Height, BOOL Fits)
{
    PROCESS_INFORMATION Process;
    WINDOWPLACEMENT Saved = { sizeof(Saved) };
    WINDOWPLACEMENT Current = { sizeof(Current) };
    MONITORINFO Monitor = { sizeof(Monitor) };
    LONG Error;

    Saved.showCmd = SW_SHOWNORMAL;
    SetRect(&Saved.rcNormalPosition, Left, Top, Left + Width, Top + Height);
    Error = RegSetValueExW(Key, L"Placement", 0, REG_BINARY, (const BYTE *)&Saved, sizeof(Saved));
    ok_long(Error, ERROR_SUCCESS);
    CheckWorkArea(Work, "before the start");
    if (!Start(&Process))
        return;
    if (Frame)
    {
        ok(GetMonitorInfoW(MonitorFromRect(&Saved.rcNormalPosition, MONITOR_DEFAULTTONEAREST), &Monitor),
           "GetMonitorInfo failed\n");
        CheckInside(&Monitor.rcWork, Fits ? "a saved window that fits" : "a saved window that does not fit");
        ok(GetWindowPlacement(Frame, &Current), "GetWindowPlacement failed, error %lu\n", GetLastError());
        if (Fits)
        {
            ok(EqualRect(&Current.rcNormalPosition, &Saved.rcNormalPosition), "the window moved to (%ld,%ld)-(%ld,%ld)\n",
               Current.rcNormalPosition.left, Current.rcNormalPosition.top,
               Current.rcNormalPosition.right, Current.rcNormalPosition.bottom);
        }
    }
    CheckWorkArea(Work, "after the start");
    Stop(&Process);
}

static BOOL CALLBACK
FindLeftmostChild(HWND Window, LPARAM Param)
{
    RECT Child;

    if (GetParent(Window) == Frame && IsWindowVisible(Window))
    {
        GetWindowRect(Window, &Child);
        MapWindowPoints(NULL, Frame, (POINT *)&Child, 2);
        if (Child.left < *(LONG *)Param)
            *(LONG *)Param = Child.left;
    }
    return TRUE;
}

static VOID
CheckRailToggle(VOID)
{
    LONG Left[3] = { MAXLONG, MAXLONG, MAXLONG };
    int i, Children;

    for (i = 0; i < 3; i++)
    {
        if (i)
            SendMessageW(Frame, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(24, 16));
        Children = 0;
        EnumChildWindows(Frame, CheckChild, (LPARAM)&Children);
        ok(Children >= 1, "the page is not visible\n");
        EnumChildWindows(Frame, FindLeftmostChild, (LPARAM)&Left[i]);
    }
    ok(Left[1] != Left[0], "the menu button did not move the page from %ld\n", Left[0]);
    ok_long(Left[2], Left[0]);
}

static VOID
CheckChanges(const RECT *Work)
{
    PROCESS_INFORMATION Process;
    WINDOWPLACEMENT Placement = { sizeof(Placement) };
    LONG Height = Work->bottom - Work->top + 8;

    if (!Start(&Process))
        return;
    if (Frame)
    {
        ShowWindow(Frame, SW_SHOWNORMAL);
        SetWindowPos(Frame, NULL, Work->left, Work->top, 640, 432, SWP_NOZORDER | SWP_NOACTIVATE);
        CheckRailToggle();

        SetWindowPos(Frame, NULL, Work->left, Work->top, 640, Height, SWP_NOZORDER | SWP_NOACTIVATE);
        SendMessageW(Frame, WM_DISPLAYCHANGE, 32, MAKELPARAM(GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)));
        CheckInside(Work, "after a display change");

        SetWindowPos(Frame, NULL, Work->left, Work->top, 640, Height, SWP_NOZORDER | SWP_NOACTIVATE);
        SendMessageW(Frame, WM_SETTINGCHANGE, SPI_SETWORKAREA, 0);
        CheckInside(Work, "after a work area change");

        SetWindowPos(Frame, NULL, Work->left, Work->top, 640, Height, SWP_NOZORDER | SWP_NOACTIVATE);
        ShowWindow(Frame, SW_MAXIMIZE);
        ok(IsZoomed(Frame), "the window is not maximized\n");
        ok(GetWindowPlacement(Frame, &Placement), "GetWindowPlacement failed, error %lu\n", GetLastError());
        ok_long(Placement.rcNormalPosition.bottom - Placement.rcNormalPosition.top, Height);
        ShowWindow(Frame, SW_RESTORE);
        ok(!IsZoomed(Frame), "the window is still maximized\n");
        CheckInside(Work, "after restoring a maximized window");
    }
    Stop(&Process);
}

static VOID
CheckMovedWorkArea(HKEY Key, const RECT *Work)
{
    RECT Moved, Current;

    SetRect(&Moved, 80, 40, 720, 472);
    ok(SystemParametersInfoW(SPI_SETWORKAREA, 0, &Moved, 0), "SPI_SETWORKAREA failed, error %lu\n", GetLastError());
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &Current, 0);
    if (EqualRect(&Moved, &Current))
    {
        CheckSavedPlacement(Key, &Moved, 0, 0, 640, 432, TRUE);
        CheckSavedPlacement(Key, &Moved, 0, 0, 904, 592, FALSE);
        CheckSavedPlacement(Key, &Moved, 300, 200, 640, 432, FALSE);
    }
    else
    {
        skip("the work area is (%ld,%ld)-(%ld,%ld)\n", Current.left, Current.top, Current.right, Current.bottom);
    }
    Current = *Work;
    ok(SystemParametersInfoW(SPI_SETWORKAREA, 0, &Current, 0), "SPI_SETWORKAREA failed, error %lu\n", GetLastError());
}

static VOID
CheckSaved(VOID)
{
    LONG Error, Width, Height;
    HKEY Key;
    RECT Work;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, SETTINGS_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);
    ok_long(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        return;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0);
    Width = Work.right - Work.left;
    Height = Work.bottom - Work.top;

    CheckSavedPlacement(Key, &Work, 0, 0, 640, min(432, Height), TRUE);
    CheckSavedPlacement(Key, &Work, 0, 0, Width + 200, Height + 100, FALSE);
    CheckSavedPlacement(Key, &Work, Width - 200, Height - 100, 640, min(432, Height), FALSE);
    CheckSavedPlacement(Key, &Work, 0, 0, 100, 50, FALSE);
    CheckChanges(&Work);
    CheckMovedWorkArea(Key, &Work);
    RegCloseKey(Key);
}

static LONG
CopySettings(LPCWSTR From, LPCWSTR To)
{
    DWORD Disposition;
    LONG Error;
    HKEY Key;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, To, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &Key, &Disposition);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (Disposition == REG_CREATED_NEW_KEY)
        Error = SHCopyKeyW(HKEY_CURRENT_USER, From, Key, 0);
    else
        Error = ERROR_ALREADY_EXISTS;
    RegCloseKey(Key);
    if (Error != ERROR_SUCCESS && Disposition == REG_CREATED_NEW_KEY)
        SHDeleteKeyW(HKEY_CURRENT_USER, To);
    return Error;
}

static BOOL
KeyExists(LPCWSTR Path)
{
    HKEY Key;
    LONG Error = RegOpenKeyExW(HKEY_CURRENT_USER, Path, 0, KEY_READ, &Key);

    if (Error == ERROR_SUCCESS)
        RegCloseKey(Key);
    return Error != ERROR_FILE_NOT_FOUND;
}

static VOID
RestoreSettings(BOOL Kept)
{
    LONG Error = ERROR_SUCCESS;

    if (KeyExists(SETTINGS_KEY))
        Error = SHDeleteKeyW(HKEY_CURRENT_USER, SETTINGS_KEY);
    ok_long(Error, ERROR_SUCCESS);
    if (Kept)
    {
        Error = CopySettings(KEPT_KEY, SETTINGS_KEY);
        ok_long(Error, ERROR_SUCCESS);
        if (Error == ERROR_SUCCESS)
            ok_long(SHDeleteKeyW(HKEY_CURRENT_USER, KEPT_KEY), ERROR_SUCCESS);
    }
    ok(KeyExists(SETTINGS_KEY) == Kept, "the settings key is %s\n", Kept ? "missing" : "left behind");
}

static BOOL
KeepSettings(BOOL *Kept)
{
    LONG Error;

    if (KeyExists(KEPT_KEY))
    {
        skip("HKCU\\%ls exists, an earlier run may have left the saved settings there\n", KEPT_KEY);
        return FALSE;
    }
    *Kept = KeyExists(SETTINGS_KEY);
    if (!*Kept)
        return TRUE;
    Error = CopySettings(SETTINGS_KEY, KEPT_KEY);
    ok_long(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    Error = SHDeleteKeyW(HKEY_CURRENT_USER, SETTINGS_KEY);
    ok_long(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
    {
        RestoreSettings(TRUE);
        return FALSE;
    }
    return TRUE;
}

START_TEST(small_screen)
{
    HDESK Desktop, OldDesktop = GetThreadDesktop(GetCurrentThreadId());
    HDC Screen = GetDC(NULL);
    int Dpi = GetDeviceCaps(Screen, LOGPIXELSX);
    BOOL Kept;

    ReleaseDC(NULL, Screen);
    if (Dpi != 96)
    {
        skip("the sizes are for 96 DPI, this desktop has %d\n", Dpi);
        return;
    }

    /* The shell sets the work area again when it lays out its taskbar; it sees no window or icon from another desktop */
    Desktop = CreateDesktopW(DESKTOP_NAME, NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Desktop != NULL, "CreateDesktop failed, error %lu\n", GetLastError());
    if (!Desktop)
        return;
    ok(SetThreadDesktop(Desktop), "SetThreadDesktop failed, error %lu\n", GetLastError());
    if (KeepSettings(&Kept))
    {
        CheckSmallSize();
        CheckSaved();
        RestoreSettings(Kept);
    }
    ok(SetThreadDesktop(OldDesktop), "SetThreadDesktop failed, error %lu\n", GetLastError());
    ok(CloseDesktop(Desktop), "CloseDesktop failed, error %lu\n", GetLastError());
}
