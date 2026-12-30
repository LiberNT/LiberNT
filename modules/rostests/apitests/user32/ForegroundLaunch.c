/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the foreground right passes to processes started by a process that holds it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <wincon.h>

#define LAUNCH_HAS_CONSOLE          0x01
#define LAUNCH_CONSOLE_FOREGROUND   0x02
#define LAUNCH_WINDOW_FOREGROUND    0x04
#define LAUNCH_WINDOW_ACTIVE        0x08
#define LAUNCH_GRANDCHILD_STARTED   0x10
#define LAUNCH_GRANDCHILD_EXITED    0x20
#define LAUNCH_ALL_CHILD            0x3f
#define LAUNCH_FAILED               0x80000000

static const char ClassName[] = "ForegroundLaunchClass";

static HWND ShowTestWindow(void)
{
    WNDCLASSA Class = { 0 };
    HWND Window;

    Class.lpfnWndProc = DefWindowProcA;
    Class.hInstance = GetModuleHandleA(NULL);
    Class.lpszClassName = ClassName;
    RegisterClassA(&Class);
    Window = CreateWindowExA(0, ClassName, "ForegroundLaunch", WS_OVERLAPPEDWINDOW, 100, 100, 200, 150,
                             NULL, NULL, Class.hInstance, NULL);
    if (Window)
        ShowWindow(Window, SW_SHOW);
    return Window;
}

static DWORD RunSelf(const char *Program, const char *Mode, DWORD Flags)
{
    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi = { 0 };
    char CmdLine[MAX_PATH + 64];
    DWORD Code = LAUNCH_FAILED;

    wsprintfA(CmdLine, "\"%s\" ForegroundLaunch %s", Program, Mode);
    if (!CreateProcessA(NULL, CmdLine, NULL, NULL, FALSE, Flags, NULL, NULL, &si, &pi))
        return LAUNCH_FAILED;
    if (WaitForSingleObject(pi.hProcess, 20000) == WAIT_OBJECT_0)
        GetExitCodeProcess(pi.hProcess, &Code);
    else
        TerminateProcess(pi.hProcess, LAUNCH_FAILED);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return Code;
}

static DWORD RunGrandchild(void)
{
    HWND Window = ShowTestWindow();
    DWORD Result = 0;

    if (Window && GetForegroundWindow() == Window)
        Result |= LAUNCH_WINDOW_FOREGROUND;
    if (Window && GetActiveWindow() == Window)
        Result |= LAUNCH_WINDOW_ACTIVE;
    if (Window)
        DestroyWindow(Window);
    return Result;
}

static DWORD RunChild(const char *Program)
{
    HWND Console = GetConsoleWindow();
    HWND Window;
    DWORD Result = 0;
    DWORD Grandchild;

    if (Console)
        Result |= LAUNCH_HAS_CONSOLE;
    if (Console && GetForegroundWindow() == Console)
        Result |= LAUNCH_CONSOLE_FOREGROUND;
    Window = ShowTestWindow();
    if (Window && GetForegroundWindow() == Window)
        Result |= LAUNCH_WINDOW_FOREGROUND;
    if (Window && GetActiveWindow() == Window)
        Result |= LAUNCH_WINDOW_ACTIVE;
    Grandchild = RunSelf(Program, "grandchild", 0);
    if (Grandchild != LAUNCH_FAILED)
    {
        Result |= LAUNCH_GRANDCHILD_STARTED;
        Result |= Grandchild << 8;
        Result |= LAUNCH_GRANDCHILD_EXITED;
    }
    if (Window)
        DestroyWindow(Window);
    return Result;
}

START_TEST(ForegroundLaunch)
{
    char **test_argv;
    int argc = winetest_get_mainargs(&test_argv);
    HWND Window;
    DWORD Code;

    if (argc >= 3 && !strcmp(test_argv[2], "newconsole"))
        ExitProcess(RunChild(test_argv[0]));
    if (argc >= 3 && !strcmp(test_argv[2], "grandchild"))
        ExitProcess(RunGrandchild());

    Window = ShowTestWindow();
    ok(Window != NULL, "CreateWindowEx failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    ok(GetForegroundWindow() == Window, "the test window is not foreground: %p\n", GetForegroundWindow());

    Code = RunSelf(test_argv[0], "newconsole", CREATE_NEW_CONSOLE);
    ok(Code != LAUNCH_FAILED, "the child did not run\n");
    if (Code == LAUNCH_FAILED)
    {
        DestroyWindow(Window);
        return;
    }
    ok((Code & LAUNCH_ALL_CHILD) == LAUNCH_ALL_CHILD, "child result %#lx\n", Code);
    ok(Code & LAUNCH_HAS_CONSOLE, "the child has no console\n");
    ok(Code & LAUNCH_CONSOLE_FOREGROUND, "the new console window of the child is not foreground\n");
    ok(Code & LAUNCH_WINDOW_FOREGROUND, "the window of the child is not foreground\n");
    ok(Code & LAUNCH_WINDOW_ACTIVE, "the window of the child is not active\n");
    ok(Code & LAUNCH_GRANDCHILD_EXITED, "the grandchild did not run\n");
    ok((Code >> 8) & LAUNCH_WINDOW_FOREGROUND, "the window of the grandchild is not foreground\n");
    ok((Code >> 8) & LAUNCH_WINDOW_ACTIVE, "the window of the grandchild is not active\n");
    DestroyWindow(Window);
}
