/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Task Manager recognition of Windows Explorer and of the shell process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <winreg.h>
#include <winuser.h>
#include <undocuser.h>
#include "shell_restart.h"

#define DESKTOP_NAME L"taskmgr_shell_restart"

static DWORD WINAPI
DesktopThread(PVOID Param)
{
    DWORD Self = GetCurrentProcessId();
    HWND Window, Shell;

    if (!SetThreadDesktop((HDESK)Param))
    {
        skip("SetThreadDesktop failed, error %lu\n", GetLastError());
        return 0;
    }

    ok(GetShellWindow() == NULL, "a new desktop has a shell window\n");
    ok(!TmIsShellProcess(Self), "a desktop without a shell window has a shell process\n");
    ok(!TmIsShellProcess(0), "process 0 is the shell without a shell window\n");

    Window = CreateWindowExW(0, L"Static", L"Folder", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 100, 100,
                             NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowEx failed, error %lu\n", GetLastError());
    ok(!TmIsShellProcess(Self), "a process with an ordinary window is the shell\n");

    Shell = CreateWindowExW(0, L"Static", L"Shell", WS_POPUP, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    ok(Shell != NULL, "CreateWindowEx failed, error %lu\n", GetLastError());
    ok(SetShellWindow(Shell), "SetShellWindow failed, error %lu\n", GetLastError());
    ok(TmIsShellProcess(Self), "the owner of the shell window is not the shell\n");
    ok(!TmIsShellProcess(Self + 4), "another process is the shell\n");
    ok(!TmRestartExplorer(Self), "a shell that is not Explorer was restarted\n");

    DestroyWindow(Shell);
    ok(!TmIsShellProcess(Self), "the process is still the shell without its window\n");
    DestroyWindow(Window);
    return 0;
}

static VOID
CheckImage(PCWSTR Path, BOOL IsExplorer)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;

    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Info))
    {
        ok(FALSE, "%ls was not started, error %lu\n", Path, GetLastError());
        return;
    }
    ok(TmIsExplorerProcess(Info.dwProcessId) == IsExplorer, "%ls: expected %d\n", Path, IsExplorer);
    if (!IsExplorer)
    {
        ok(!TmRestartExplorer(Info.dwProcessId), "%ls was restarted\n", Path);
        ok_long(WaitForSingleObject(Info.hProcess, 0), WAIT_TIMEOUT);
    }
    TerminateProcess(Info.hProcess, 0);
    WaitForSingleObject(Info.hProcess, INFINITE);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

static VOID
TestImages(VOID)
{
    WCHAR Explorer[MAX_PATH], Other[MAX_PATH], Directory[MAX_PATH];

    ok(!TmIsExplorerProcess(0), "process 0 is Explorer\n");
    ok(!TmIsExplorerProcess(GetCurrentProcessId()), "this test is Explorer\n");

    if (!TmGetExplorerPath(Explorer, ARRAYSIZE(Explorer)))
    {
        ok(FALSE, "no path for Explorer\n");
        return;
    }
    CheckImage(Explorer, TRUE);

    GetSystemDirectoryW(Other, ARRAYSIZE(Other));
    lstrcatW(Other, L"\\cmd.exe");
    CheckImage(Other, FALSE);

    /* The same name in another directory */
    GetTempPathW(ARRAYSIZE(Directory), Directory);
    lstrcatW(Directory, L"taskmgr_shell_restart");
    CreateDirectoryW(Directory, NULL);
    lstrcpyW(Other, Directory);
    lstrcatW(Other, L"\\explorer.exe");
    if (CopyFileW(Explorer, Other, FALSE))
    {
        CheckImage(Other, FALSE);
        DeleteFileW(Other);
    }
    else
    {
        skip("CopyFile failed, error %lu\n", GetLastError());
    }
    RemoveDirectoryW(Directory);
}

START_TEST(shell_restart)
{
    HDESK Desktop;
    HANDLE Thread;

    TestImages();

    Desktop = CreateDesktopW(DESKTOP_NAME, NULL, NULL, 0, GENERIC_ALL, NULL);
    if (!Desktop)
    {
        skip("CreateDesktop failed, error %lu\n", GetLastError());
        return;
    }
    Thread = CreateThread(NULL, 0, DesktopThread, Desktop, 0, NULL);
    ok(Thread != NULL, "CreateThread failed, error %lu\n", GetLastError());
    if (Thread)
    {
        ok_long(WaitForSingleObject(Thread, INFINITE), WAIT_OBJECT_0);
        CloseHandle(Thread);
    }
    CloseDesktop(Desktop);
}
