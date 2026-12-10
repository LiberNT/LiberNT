/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a console process started from the foreground console brings its message box to the front
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <wincon.h>

#define CHILD_FOREGROUND     0
#define CHILD_BACKGROUND     1
#define CHILD_NO_BOX         2
#define CHILD_CONSOLE_FRONT  3

static DWORD g_BoxThreadId;

static DWORD WINAPI BoxThread(LPVOID Param)
{
    g_BoxThreadId = GetCurrentThreadId();
    MessageBoxW(NULL, L"ForegroundConsoleMessageBox", L"ForegroundConsoleMessageBox", MB_OK);
    return 0;
}

static BOOL CALLBACK FindBox(HWND hwnd, LPARAM Param)
{
    if (IsWindowVisible(hwnd))
    {
        *(HWND *)Param = hwnd;
        return FALSE;
    }
    return TRUE;
}

static int RunChild(void)
{
    HANDLE Thread;
    HWND Box = NULL, Foreground = NULL;
    int i, Result = CHILD_NO_BOX;

    Thread = CreateThread(NULL, 0, BoxThread, NULL, 0, NULL);
    if (!Thread)
        return CHILD_NO_BOX;
    for (i = 0; i < 100 && !Box; i++)
    {
        Sleep(50);
        if (g_BoxThreadId)
            EnumThreadWindows(g_BoxThreadId, FindBox, (LPARAM)&Box);
    }
    if (Box)
    {
        Sleep(300);
        Foreground = GetForegroundWindow();
        Result = (Foreground == Box) ? CHILD_FOREGROUND :
                 (Foreground && Foreground == GetConsoleWindow()) ? CHILD_CONSOLE_FRONT : CHILD_BACKGROUND;
        PostMessageW(Box, WM_COMMAND, IDOK, 0);
    }
    WaitForSingleObject(Thread, 5000);
    CloseHandle(Thread);
    return Result;
}

static DWORD RunCase(const char *Program, DWORD Flags, WORD Show)
{
    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi = { 0 };
    char CmdLine[MAX_PATH + 64];
    DWORD Code = 0xdeadbeef;

    sprintf(CmdLine, "\"%s\" ForegroundConsoleMessageBox child", Program);
    if (Show != (WORD)-1)
    {
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = Show;
    }
    if (!CreateProcessA(NULL, CmdLine, NULL, NULL, FALSE, Flags, NULL, NULL, &si, &pi))
    {
        ok(0, "CreateProcessA failed, error %lu\n", GetLastError());
        return Code;
    }
    WaitForSingleObject(pi.hProcess, 30000);
    GetExitCodeProcess(pi.hProcess, &Code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return Code;
}

START_TEST(ForegroundConsoleMessageBox)
{
    char **test_argv;
    int argc = winetest_get_mainargs(&test_argv);
    DWORD Code;

    if (argc >= 3 && !strcmp(test_argv[2], "child"))
        ExitProcess(RunChild());

    if (!GetConsoleWindow())
    {
        skip("The test process has no console\n");
        return;
    }
    trace("foreground %p, console %p\n", GetForegroundWindow(), GetConsoleWindow());

    Code = RunCase(test_argv[0], 0, (WORD)-1);
    ok(Code == CHILD_FOREGROUND, "Message box of a process sharing the console: result %lu\n", Code);

    Code = RunCase(test_argv[0], CREATE_NEW_CONSOLE, (WORD)-1);
    ok(Code == CHILD_FOREGROUND, "Message box of a process with a new console: result %lu\n", Code);

    Code = RunCase(test_argv[0], CREATE_NEW_CONSOLE, SW_SHOWMINNOACTIVE);
    ok(Code == CHILD_FOREGROUND, "Message box of a process with a minimized new console: result %lu\n", Code);

    Code = RunCase(test_argv[0], 0, (WORD)-1);
    ok(Code == CHILD_FOREGROUND, "Message box of a second process sharing the console: result %lu\n", Code);
}
