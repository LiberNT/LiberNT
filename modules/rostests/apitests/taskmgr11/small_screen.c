/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Task Manager on a 640x480 screen
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>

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

START_TEST(small_screen)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Path[MAX_PATH];
    MINMAXINFO Info;
    RECT Rect;
    DWORD Wait;
    int Children = 0;
    HDC Screen = GetDC(NULL);
    int Dpi = GetDeviceCaps(Screen, LOGPIXELSX);

    ReleaseDC(NULL, Screen);
    if (Dpi != 96)
    {
        skip("the sizes are for 96 DPI, this desktop has %d\n", Dpi);
        return;
    }
    GetSystemDirectoryW(Path, _countof(Path));
    wcscat(Path, L"\\taskmgr11.exe");
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        skip("taskmgr11.exe did not start, error %lu\n", GetLastError());
        return;
    }
    Wait = WaitForInputIdle(Process.hProcess, STARTUP_LIMIT);
    ok(Wait == 0, "Task Manager %s\n", Wait == WAIT_TIMEOUT ? "did not finish starting" : "ended early");
    if (Wait == 0)
    {
        EnumWindows(FindFrame, Process.dwProcessId);
        ok(Frame != NULL, "Task Manager has no window\n");
    }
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
    TerminateProcess(Process.hProcess, 0);
    WaitForSingleObject(Process.hProcess, INFINITE);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}
