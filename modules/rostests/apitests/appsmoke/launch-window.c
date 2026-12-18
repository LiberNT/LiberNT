/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Launch an installed application and identify its visible main window.
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <wchar.h>

static const WCHAR *ExpectedImage, *ExpectedTitle;
static BOOL Found;

static BOOL CALLBACK
CheckWindow(HWND Window, LPARAM Context)
{
    WCHAR Title[256], Path[32768];
    DWORD Id, Length = ARRAYSIZE(Path);
    HANDLE Process;

    (void)Context;
    if (!IsWindowVisible(Window) || GetAncestor(Window, GA_ROOT) != Window ||
        !GetWindowTextW(Window, Title, ARRAYSIZE(Title)) || !wcsstr(Title, ExpectedTitle))
        return TRUE;

    if (!GetWindowThreadProcessId(Window, &Id))
        return TRUE;
    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Id);
    if (!Process)
        return TRUE;
    if (QueryFullProcessImageNameW(Process, 0, Path, &Length) && !_wcsicmp(Path, ExpectedImage))
    {
        wprintf(L"window=%ls\nimage=%ls\n", Title, Path);
        Found = TRUE;
    }
    CloseHandle(Process);
    return !Found;
}

static VOID CALLBACK
OnWindowEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child,
              DWORD Thread, DWORD Time)
{
    (void)Hook;
    (void)Event;
    (void)Thread;
    (void)Time;
    if (Window && Object == OBJID_WINDOW && Child == CHILDID_SELF)
        CheckWindow(Window, 0);
}

int wmain(int argc, WCHAR **argv)
{
    STARTUPINFOW Startup = {0};
    PROCESS_INFORMATION Process;
    HWINEVENTHOOK Hook;
    MSG Message;
    DWORD Wait;

    if (argc != 3)
    {
        fwprintf(stderr, L"Usage: launch-window.exe absolute-image-path title-substring\n");
        return 2;
    }
    ExpectedImage = argv[1];
    ExpectedTitle = argv[2];
    Startup.cb = sizeof(Startup);
    PeekMessageW(&Message, NULL, 0, 0, PM_NOREMOVE);
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_NAMECHANGE, NULL,
                           OnWindowEvent, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    if (!Hook)
    {
        fprintf(stderr, "SetWinEventHook failed (%lu)\n", GetLastError());
        return 1;
    }
    if (!CreateProcessW(ExpectedImage, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        fprintf(stderr, "CreateProcess failed (%lu)\n", GetLastError());
        UnhookWinEvent(Hook);
        return 1;
    }
    CloseHandle(Process.hThread);
    EnumWindows(CheckWindow, 0);
    while (!Found)
    {
        Wait = MsgWaitForMultipleObjects(1, &Process.hProcess, FALSE, INFINITE, QS_ALLINPUT);
        if (Wait != WAIT_OBJECT_0 + 1)
        {
            EnumWindows(CheckWindow, 0);
            if (!Found)
                fprintf(stderr, "Application exited or the wait failed before a matching window appeared\n");
            break;
        }
        while (!Found && PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    CloseHandle(Process.hProcess);
    UnhookWinEvent(Hook);
    return Found ? 0 : 1;
}
