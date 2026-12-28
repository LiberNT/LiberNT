/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that Task Manager puts its tray icon back for a new taskbar
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <shellapi.h>

#define START_LIMIT 60000
#define TRAY_ID 1

static HWND Frame;

static BOOL CALLBACK
FindFrame(HWND Window, LPARAM ProcessId)
{
    WCHAR Class[64];
    DWORD Owner;

    GetWindowThreadProcessId(Window, &Owner);
    if (Owner != (DWORD)ProcessId || !GetClassNameW(Window, Class, _countof(Class)) ||
        wcscmp(Class, L"TaskManager11Frame"))
    {
        return TRUE;
    }
    Frame = Window;
    return FALSE;
}

static BOOL
Notify(DWORD Message)
{
    NOTIFYICONDATAW Icon = { sizeof(Icon) };

    Icon.hWnd = Frame;
    Icon.uID = TRAY_ID;
    if (Message == NIM_MODIFY)
    {
        Icon.uFlags = NIF_TIP;
        wcscpy(Icon.szTip, L"Test");
    }
    return Shell_NotifyIconW(Message, &Icon);
}

START_TEST(tray_icon)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Path[MAX_PATH];

    if (!FindWindowW(L"Shell_TrayWnd", NULL))
    {
        skip("No taskbar\n");
        return;
    }
    GetSystemDirectoryW(Path, _countof(Path));
    wcscat(Path, L"\\taskmgr.exe");
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        skip("taskmgr.exe did not start, error %lu\n", GetLastError());
        return;
    }
    ok_long(WaitForInputIdle(Process.hProcess, START_LIMIT), 0);
    EnumWindows(FindFrame, Process.dwProcessId);
    ok(Frame != NULL, "Task Manager has no window\n");
    if (Frame)
    {
        SendMessageW(Frame, WM_NULL, 0, 0);
        ok(Notify(NIM_MODIFY), "Task Manager has no tray icon\n");
        ok(Notify(NIM_DELETE), "the tray icon was not deleted\n");
        ok(!Notify(NIM_MODIFY), "the tray icon is still there\n");
        SendMessageW(Frame, RegisterWindowMessageW(L"TaskbarCreated"), 0, 0);
        ok(Notify(NIM_MODIFY), "Task Manager did not put its tray icon back\n");
        Notify(NIM_DELETE);
    }
    TerminateProcess(Process.hProcess, 0);
    WaitForSingleObject(Process.hProcess, INFINITE);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}
