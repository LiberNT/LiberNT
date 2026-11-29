/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that a thread ending inside the hit test of WindowFromPoint leaves its process releasable
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include "precomp.h"

#define TEST_LEFT 120
#define TEST_TOP 120
#define TEST_SIZE 160

static LRESULT CALLBACK ChildProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_NCHITTEST)
        ExitThread(0);
    return DefWindowProcW(hWnd, Message, wParam, lParam);
}

static HDESK TestDesktop;

static DWORD WINAPI HitTestThread(LPVOID Parameter)
{
    WNDCLASSW ParentClass = { 0 };
    WNDCLASSW Class = { 0 };
    HWND Parent;
    HWND Child;
    POINT Point = { TEST_LEFT + TEST_SIZE / 2, TEST_TOP + TEST_SIZE / 2 };
    MSG Message;
    ULONG Attempt;

    UNREFERENCED_PARAMETER(Parameter);
    if (!SetThreadDesktop(TestDesktop) || !SwitchDesktop(TestDesktop))
        return 6;
    Class.lpfnWndProc = ChildProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"WindowFromPointExitChild";
    RegisterClassW(&Class);
    ParentClass.lpfnWndProc = DefWindowProcW;
    ParentClass.hInstance = Class.hInstance;
    ParentClass.lpszClassName = L"WindowFromPointExitParent";
    RegisterClassW(&ParentClass);

    Parent = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, ParentClass.lpszClassName, L"", WS_POPUP | WS_VISIBLE,
                             TEST_LEFT, TEST_TOP, TEST_SIZE, TEST_SIZE, NULL, NULL, Class.hInstance, NULL);
    if (!Parent)
        return 2;
    Child = CreateWindowExW(0, Class.lpszClassName, L"", WS_CHILD | WS_VISIBLE,
                            0, 0, TEST_SIZE, TEST_SIZE, Parent, NULL, Class.hInstance, NULL);
    if (!Child)
        return 3;
    for (Attempt = 0; Attempt < 60; Attempt++)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        WindowFromPoint(Point);
        SetWindowPos(Parent, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        Sleep(250);
    }
    return 4;
}

static VOID RunChild(VOID)
{
    HANDLE Thread;
    DWORD ExitCode = 1;

    HDESK InputDesktop;

    InputDesktop = OpenInputDesktop(0, FALSE, DESKTOP_SWITCHDESKTOP);
    TestDesktop = CreateDesktopW(L"LiberNTWindowFromPointExit", NULL, NULL, 0, GENERIC_ALL, NULL);
    if (!InputDesktop || !TestDesktop)
        ExitProcess(7);
    Thread = CreateThread(NULL, 0, HitTestThread, NULL, 0, NULL);
    if (!Thread)
        ExitProcess(5);
    WaitForSingleObject(Thread, 20000);
    GetExitCodeThread(Thread, &ExitCode);
    CloseHandle(Thread);
    SwitchDesktop(InputDesktop);
    ExitProcess(ExitCode);
}

static BOOL IsProcessReferenced(DWORD ProcessId, const FILETIME *CreationTime)
{
    FILETIME Creation, Exit, Kernel, User;
    HANDLE Process;
    BOOL Same = FALSE;

    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, ProcessId);
    if (!Process)
        return FALSE;
    if (GetProcessTimes(Process, &Creation, &Exit, &Kernel, &User))
        Same = CompareFileTime(&Creation, CreationTime) == 0;
    CloseHandle(Process);
    return Same;
}

START_TEST(WindowFromPointExit)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    FILETIME Creation, Exit, Kernel, User;
    CHAR CommandLine[MAX_PATH + 64];
    DWORD ExitCode = 1;
    DWORD Waited;
    BOOL Referenced = TRUE;
    char **Argv;

    if (winetest_get_mainargs(&Argv) >= 3 && !strcmp(Argv[2], "child"))
        RunChild();

    snprintf(CommandLine, sizeof(CommandLine), "\"%s\" WindowFromPointExit child", Argv[0]);
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        skip("CreateProcessA failed with %lu\n", GetLastError());
        return;
    }
    ok(WaitForSingleObject(Process.hProcess, 30000) == WAIT_OBJECT_0, "The child did not end\n");
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    if (ExitCode == 6 || ExitCode == 7)
    {
        skip("The child could not make and switch to its own desktop (%lu)\n", ExitCode);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
        return;
    }
    ok(ExitCode == 0, "The hit-test thread ended with %lu\n", ExitCode);
    ok(GetProcessTimes(Process.hProcess, &Creation, &Exit, &Kernel, &User), "GetProcessTimes failed with %lu\n", GetLastError());
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);

    for (Waited = 0; Waited <= 5000; Waited += 100)
    {
        Referenced = IsProcessReferenced(Process.dwProcessId, &Creation);
        if (!Referenced)
            break;
        Sleep(100);
    }
    trace("child %lu referenced=%d after %lu ms\n", Process.dwProcessId, Referenced, Waited);
    ok(!Referenced, "The ended child is still referenced after %lu ms\n", Waited);
}
