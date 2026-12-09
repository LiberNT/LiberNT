/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the shell hears of the destruction of a window that is not visible
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define MAX_SHELL_MESSAGES 256

static const WCHAR g_ClassName[] = L"ShellHookDestroy";
static const WCHAR g_ChildClassName[] = L"ShellHookDestroyChild";
static const WCHAR g_ReadyName[] = L"ShellHookDestroyReady";
static const WCHAR g_ExitName[] = L"ShellHookDestroyExit";

static UINT g_uShellMsg;
static UINT g_cShell;
static WPARAM g_ShellCode[MAX_SHELL_MESSAGES];
static HWND g_ShellWnd[MAX_SHELL_MESSAGES];

static LRESULT CALLBACK HookWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == g_uShellMsg && msg)
    {
        if (g_cShell < MAX_SHELL_MESSAGES)
        {
            g_ShellCode[g_cShell] = wParam;
            g_ShellWnd[g_cShell] = (HWND)lParam;
            g_cShell++;
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static BOOL IsReported(WPARAM Code, HWND hwnd)
{
    UINT i;

    for (i = 0; i < g_cShell; i++)
    {
        if (g_ShellCode[i] == Code && g_ShellWnd[i] == hwnd)
            return TRUE;
    }
    return FALSE;
}

static BOOL IsReportedDestroyed(HWND hwnd)
{
    return IsReported(HSHELL_WINDOWDESTROYED, hwnd);
}

static HWND CreateTestWindow(DWORD dwExStyle, DWORD dwStyle, HWND hwndParent)
{
    HWND hwnd = CreateWindowExW(dwExStyle, g_ClassName, L"ShellHookDestroy", dwStyle, 100, 100, 200, 100, hwndParent,
                                NULL, GetModuleHandleW(NULL), NULL);

    ok(hwnd != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    return hwnd;
}

static void WaitForShell(void)
{
    HWND hwnd = CreateTestWindow(0, WS_OVERLAPPEDWINDOW | WS_VISIBLE, NULL);
    MSG msg;

    if (!hwnd)
        return;
    DestroyWindow(hwnd);
    while (!IsReportedDestroyed(hwnd) && GetMessageW(&msg, NULL, 0, 0))
        DispatchMessageW(&msg);
}

static void StartOver(void)
{
    WaitForShell();
    g_cShell = 0;
}

static void CheckReport(const char *pszName, HWND hwnd, BOOL fExpected)
{
    WaitForShell();
    ok(IsReportedDestroyed(hwnd) == fExpected, "%s: the shell was %s that the window is destroyed\n", pszName,
       fExpected ? "not told" : "told");
    g_cShell = 0;
}

static void TestDestroy(const char *pszName, DWORD dwExStyle, DWORD dwStyle, BOOL fOwned, BOOL fExpected)
{
    HWND hwndOwner = NULL, hwnd;

    if (fOwned)
    {
        hwndOwner = CreateTestWindow(0, WS_OVERLAPPEDWINDOW | WS_VISIBLE, NULL);
        StartOver();
    }
    hwnd = CreateTestWindow(dwExStyle, dwStyle, hwndOwner);
    if (hwnd)
    {
        DestroyWindow(hwnd);
        CheckReport(pszName, hwnd, fExpected);
    }
    if (hwndOwner)
    {
        DestroyWindow(hwndOwner);
        StartOver();
    }
}

static void TestCreate(const char *pszName, DWORD dwExStyle, DWORD dwStyle, BOOL fExpected)
{
    HWND hwnd = CreateTestWindow(dwExStyle, dwStyle, NULL);

    if (!hwnd)
        return;
    WaitForShell();
    ok(IsReported(HSHELL_WINDOWCREATED, hwnd) == fExpected, "%s: the shell was %s that the window is created\n",
       pszName, fExpected ? "not told" : "told");
    g_cShell = 0;
    DestroyWindow(hwnd);
    StartOver();
}

static HWND CreateOwner(DWORD dwExStyle, DWORD dwStyle)
{
    HWND hwnd = CreateTestWindow(dwExStyle, dwStyle, NULL);

    StartOver();
    return hwnd;
}

static void CheckShown(const char *pszName, const char *pszStep, WPARAM Code, HWND hwnd, BOOL fExpected)
{
    WaitForShell();
    ok(IsReported(Code, hwnd) == fExpected, "%s, %s: the shell was %s\n", pszName, pszStep,
       fExpected ? "not told" : "told");
    g_cShell = 0;
}

static void TestOwned(const char *pszName, DWORD dwOwnerExStyle, DWORD dwOwnerStyle)
{
    HWND hwndOwner, hwnd;

    hwndOwner = CreateOwner(dwOwnerExStyle, dwOwnerStyle);
    if (!hwndOwner)
        return;
    hwnd = CreateTestWindow(0, WS_OVERLAPPEDWINDOW, hwndOwner);
    if (hwnd)
    {
        DestroyWindow(hwnd);
        CheckShown(pszName, "destroyed never shown", HSHELL_WINDOWDESTROYED, hwnd, FALSE);
    }
    hwnd = CreateTestWindow(0, WS_OVERLAPPEDWINDOW | WS_VISIBLE, hwndOwner);
    if (hwnd)
    {
        CheckShown(pszName, "created", HSHELL_WINDOWCREATED, hwnd, FALSE);
        ShowWindow(hwnd, SW_HIDE);
        CheckShown(pszName, "hidden", HSHELL_WINDOWDESTROYED, hwnd, FALSE);
        ShowWindow(hwnd, SW_SHOWNA);
        CheckShown(pszName, "shown again", HSHELL_WINDOWCREATED, hwnd, FALSE);
        DestroyWindow(hwnd);
        CheckShown(pszName, "destroyed", HSHELL_WINDOWDESTROYED, hwnd, FALSE);
    }
    DestroyWindow(hwndOwner);
    StartOver();
}

static void ChangeWindows(HWND *phwndNever, HWND *phwnd)
{
    *phwndNever = CreateTestWindow(0, WS_OVERLAPPEDWINDOW, NULL);
    if (*phwndNever)
        DestroyWindow(*phwndNever);
    *phwnd = CreateTestWindow(0, WS_OVERLAPPEDWINDOW | WS_VISIBLE, NULL);
    if (*phwnd)
    {
        ShowWindow(*phwnd, SW_HIDE);
        ShowWindow(*phwnd, SW_SHOWNA);
        DestroyWindow(*phwnd);
    }
}

static void CheckNothingTold(const char *pszName, HWND hwndNever, HWND hwnd)
{
    WaitForShell();
    ok(!IsReported(HSHELL_WINDOWDESTROYED, hwndNever), "%s: the shell was told of a window never shown\n", pszName);
    ok(!IsReported(HSHELL_WINDOWCREATED, hwnd), "%s: the shell was told of a created window\n", pszName);
    ok(!IsReported(HSHELL_WINDOWDESTROYED, hwnd), "%s: the shell was told of a destroyed window\n", pszName);
    g_cShell = 0;
}

static void TestNotHidingMinimized(const MINIMIZEDMETRICS *pHiding)
{
    MINIMIZEDMETRICS mm = *pHiding;
    HWND hwndNever, hwnd;

    mm.iArrange &= ~ARW_HIDE;
    ok(SystemParametersInfoW(SPI_SETMINIMIZEDMETRICS, sizeof(mm), &mm, 0), "SPI_SETMINIMIZEDMETRICS failed\n");
    ChangeWindows(&hwndNever, &hwnd);
    mm = *pHiding;
    ok(SystemParametersInfoW(SPI_SETMINIMIZEDMETRICS, sizeof(mm), &mm, 0), "SPI_SETMINIMIZEDMETRICS failed\n");
    CheckNothingTold("minimized windows shown", hwndNever, hwnd);
}

static void TestNoTaskman(void)
{
    HWND hwndTaskman = GetTaskmanWindow(), hwndNever, hwnd;

    ok(hwndTaskman != NULL, "no taskman window\n");
    SetTaskmanWindow(NULL);
    ok(GetTaskmanWindow() == NULL, "the taskman window was not cleared\n");
    ChangeWindows(&hwndNever, &hwnd);
    SetTaskmanWindow(hwndTaskman);
    ok(GetTaskmanWindow() == hwndTaskman, "the taskman window was not restored\n");
    CheckNothingTold("no taskman window", hwndNever, hwnd);
}

static DWORD WINAPI SetTaskmanThread(LPVOID pParam)
{
    SetLastError(0xdeadbeef);
    if (SetTaskmanWindow((HWND)pParam))
        return 0;
    return GetLastError();
}

static DWORD SetTaskmanInProcess(HWND hwnd)
{
    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    char szCommand[MAX_PATH + 64];
    char **argv;
    DWORD dwExit = 0xdeadbeef;

    winetest_get_mainargs(&argv);
    sprintf(szCommand, "\"%s\" ShellHookDestroy taskman %Iu", argv[0], (UINT_PTR)hwnd);
    if (!CreateProcessA(NULL, szCommand, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
    {
        skip("cannot start the child process, error %lu\n", GetLastError());
        return dwExit;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &dwExit);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return dwExit;
}

static void CheckTaskmanSet(const char *pszName, HWND hwnd, BOOL fExpected, DWORD dwError, HWND hwndExpected)
{
    ULONG_PTR Ret;

    SetLastError(0xdeadbeef);
    Ret = (ULONG_PTR)SetTaskmanWindow(hwnd);
    ok(Ret == (ULONG_PTR)fExpected, "%s: SetTaskmanWindow returned %Iu\n", pszName, (UINT_PTR)Ret);
    ok(GetLastError() == dwError, "%s: error %lu, expected %lu\n", pszName, GetLastError(), dwError);
    ok(GetTaskmanWindow() == hwndExpected, "%s: taskman window %p, expected %p\n", pszName, GetTaskmanWindow(),
       hwndExpected);
}

static void TestTaskmanReplace(void)
{
    HWND hwndSaved = GetTaskmanWindow(), hwndA, hwndB, hwndGone;
    HANDLE hThread;
    DWORD dwExit = 0xdeadbeef;

    hwndA = CreateTestWindow(WS_EX_TOOLWINDOW, WS_POPUP, NULL);
    hwndB = CreateTestWindow(WS_EX_TOOLWINDOW, WS_POPUP, NULL);
    hwndGone = CreateTestWindow(WS_EX_TOOLWINDOW, WS_POPUP, NULL);
    if (!hwndA || !hwndB || !hwndGone)
        return;
    DestroyWindow(hwndGone);

    CheckTaskmanSet("clear", NULL, TRUE, 0xdeadbeef, NULL);
    CheckTaskmanSet("destroyed window", hwndGone, FALSE, ERROR_INVALID_WINDOW_HANDLE, NULL);
    CheckTaskmanSet("first window", hwndA, TRUE, 0xdeadbeef, hwndA);
    CheckTaskmanSet("second window", hwndB, FALSE, ERROR_ACCESS_DENIED, hwndA);
    CheckTaskmanSet("same window again", hwndA, FALSE, ERROR_ACCESS_DENIED, hwndA);

    hThread = CreateThread(NULL, 0, SetTaskmanThread, hwndB, 0, NULL);
    ok(hThread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (hThread)
    {
        WaitForSingleObject(hThread, INFINITE);
        GetExitCodeThread(hThread, &dwExit);
        CloseHandle(hThread);
        ok(dwExit == ERROR_ACCESS_DENIED, "another thread: error %lu\n", dwExit);
    }
    ok(GetTaskmanWindow() == hwndA, "another thread: taskman window %p\n", GetTaskmanWindow());
    dwExit = SetTaskmanInProcess(hwndB);
    ok(dwExit == ERROR_ACCESS_DENIED, "another process: error %lu\n", dwExit);
    ok(GetTaskmanWindow() == hwndA, "another process: taskman window %p\n", GetTaskmanWindow());

    DestroyWindow(hwndA);
    ok(GetTaskmanWindow() == NULL, "the destroyed taskman window is still %p\n", GetTaskmanWindow());
    CheckTaskmanSet("after the first window is destroyed", hwndB, TRUE, 0xdeadbeef, hwndB);

    SetTaskmanWindow(NULL);
    SetTaskmanWindow(hwndSaved);
    ok(GetTaskmanWindow() == hwndSaved, "the taskman window was not restored\n");
    DestroyWindow(hwndB);
}

static void TestEligibility(const MINIMIZEDMETRICS *pHiding)
{
    TestOwned("owned by a visible window", 0, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
    TestOwned("owned by a hidden window", 0, WS_OVERLAPPEDWINDOW);
    TestOwned("owned by a visible tool window", WS_EX_TOOLWINDOW, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
    TestOwned("owned by a hidden tool window", WS_EX_TOOLWINDOW, WS_OVERLAPPEDWINDOW);
    TestNotHidingMinimized(pHiding);
    TestNoTaskman();
}

static void TestHidden(void)
{
    HWND hwnd;

    hwnd = CreateTestWindow(0, WS_OVERLAPPEDWINDOW | WS_VISIBLE, NULL);
    if (hwnd)
    {
        ShowWindow(hwnd, SW_HIDE);
        StartOver();
        DestroyWindow(hwnd);
        CheckReport("hidden with ShowWindow", hwnd, TRUE);
    }

    hwnd = CreateTestWindow(0, WS_OVERLAPPEDWINDOW | WS_VISIBLE, NULL);
    if (hwnd)
    {
        SetWindowLongPtrW(hwnd, GWL_STYLE, GetWindowLongPtrW(hwnd, GWL_STYLE) & ~WS_VISIBLE);
        ok(!IsWindowVisible(hwnd), "the window is visible\n");
        DestroyWindow(hwnd);
        CheckReport("WS_VISIBLE cleared in the style", hwnd, TRUE);
    }
}

static void RunChild(BOOL fShown)
{
    WNDCLASSW wc = { 0 };
    HANDLE hReady, hExit;
    HWND hwnd;

    hReady = OpenEventW(EVENT_MODIFY_STATE, FALSE, g_ReadyName);
    hExit = OpenEventW(SYNCHRONIZE, FALSE, g_ExitName);
    if (!hReady || !hExit)
        ExitProcess(1);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = g_ChildClassName;
    RegisterClassW(&wc);
    hwnd = CreateWindowExW(0, g_ChildClassName, g_ChildClassName, WS_OVERLAPPEDWINDOW | (fShown ? WS_VISIBLE : 0), 100,
                           100, 200, 100, NULL, NULL, wc.hInstance, NULL);
    if (hwnd && fShown)
        SetWindowLongPtrW(hwnd, GWL_STYLE, GetWindowLongPtrW(hwnd, GWL_STYLE) & ~WS_VISIBLE);
    SetEvent(hReady);
    WaitForSingleObject(hExit, INFINITE);
    ExitProcess(0);
}

static void TestProcessExit(const char *pszName, const char *pszMode)
{
    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    char szCommand[MAX_PATH + 64];
    char **argv;
    HANDLE hReady, hExit;
    HWND hwnd;

    winetest_get_mainargs(&argv);
    hReady = CreateEventW(NULL, FALSE, FALSE, g_ReadyName);
    hExit = CreateEventW(NULL, FALSE, FALSE, g_ExitName);
    ok(hReady != NULL && hExit != NULL, "CreateEventW failed with %lu\n", GetLastError());
    sprintf(szCommand, "\"%s\" ShellHookDestroy %s", argv[0], pszMode);
    if (!hReady || !hExit || !CreateProcessA(NULL, szCommand, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
    {
        skip("%s: cannot start the child process, error %lu\n", pszName, GetLastError());
    }
    else
    {
        HANDLE ahWait[2] = { hReady, pi.hProcess };

        ok(WaitForMultipleObjects(2, ahWait, FALSE, INFINITE) == WAIT_OBJECT_0, "%s: the child process ended early\n",
           pszName);
        hwnd = FindWindowW(g_ChildClassName, g_ChildClassName);
        ok(hwnd != NULL, "%s: no window of the child process\n", pszName);
        ok(!IsWindowVisible(hwnd), "%s: the window is visible\n", pszName);
        StartOver();
        SetEvent(hExit);
        WaitForSingleObject(pi.hProcess, INFINITE);
        ok(!IsWindow(hwnd), "%s: the window outlived its process\n", pszName);
        CheckReport(pszName, hwnd, TRUE);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    if (hReady)
        CloseHandle(hReady);
    if (hExit)
        CloseHandle(hExit);
}

START_TEST(ShellHookDestroy)
{
    WNDCLASSW wc = { 0 };
    MINIMIZEDMETRICS mm = { sizeof(mm) };
    INT iArrange;
    HWND hwndHook, hwndParent, hwnd, hwndTaskman = NULL;
    char **argv;

    if (winetest_get_mainargs(&argv) >= 4 && !strcmp(argv[2], "taskman"))
    {
        HWND hwndChild = (HWND)(ULONG_PTR)_strtoui64(argv[3], NULL, 10);

        SetLastError(0xdeadbeef);
        ExitProcess(SetTaskmanWindow(hwndChild) ? 0 : GetLastError());
    }
    if (winetest_get_mainargs(&argv) >= 3)
        RunChild(!strcmp(argv[2], "shown"));

    wc.lpfnWndProc = HookWndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.lpszClassName = g_ClassName;
    ok(RegisterClassW(&wc) != 0, "RegisterClassW failed with %lu\n", GetLastError());

    hwndHook = CreateWindowExW(WS_EX_TOOLWINDOW, g_ClassName, L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL, wc.hInstance, NULL);
    ok(hwndHook != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    g_uShellMsg = RegisterWindowMessageW(L"SHELLHOOK");
    if (!hwndHook || !g_uShellMsg || !RegisterShellHookWindow(hwndHook))
    {
        skip("Cannot register a shell hook window\n");
        if (hwndHook)
            DestroyWindow(hwndHook);
        return;
    }
    ok(SystemParametersInfoW(SPI_GETMINIMIZEDMETRICS, sizeof(mm), &mm, 0), "SPI_GETMINIMIZEDMETRICS failed\n");
    iArrange = mm.iArrange;
    if (!(iArrange & ARW_HIDE))
    {
        mm.iArrange |= ARW_HIDE;
        ok(SystemParametersInfoW(SPI_SETMINIMIZEDMETRICS, sizeof(mm), &mm, 0), "SPI_SETMINIMIZEDMETRICS failed\n");
    }
    if (!GetTaskmanWindow())
    {
        hwndTaskman = CreateWindowExW(WS_EX_TOOLWINDOW, g_ClassName, L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL,
                                      wc.hInstance, NULL);
        ok(hwndTaskman != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
        SetTaskmanWindow(hwndTaskman);
        ok(GetTaskmanWindow() == hwndTaskman, "SetTaskmanWindow failed\n");
    }
    StartOver();

    TestDestroy("visible", 0, WS_OVERLAPPEDWINDOW | WS_VISIBLE, FALSE, TRUE);
    TestDestroy("never shown", 0, WS_OVERLAPPEDWINDOW, FALSE, TRUE);
    TestDestroy("popup never shown", 0, WS_POPUP, FALSE, TRUE);
    TestDestroy("app window with an owner, never shown", WS_EX_APPWINDOW, WS_POPUP | WS_CAPTION, TRUE, TRUE);
    TestDestroy("app and tool window never shown", WS_EX_APPWINDOW | WS_EX_TOOLWINDOW, WS_OVERLAPPEDWINDOW, FALSE, TRUE);
    TestHidden();
    TestDestroy("tool window", WS_EX_TOOLWINDOW, WS_OVERLAPPEDWINDOW | WS_VISIBLE, FALSE, FALSE);
    TestDestroy("tool window never shown", WS_EX_TOOLWINDOW, WS_OVERLAPPEDWINDOW, FALSE, FALSE);
    TestDestroy("window with an owner, never shown", 0, WS_POPUP | WS_CAPTION, TRUE, FALSE);
    TestDestroy("no-activate window", WS_EX_NOACTIVATE, WS_OVERLAPPEDWINDOW | WS_VISIBLE, FALSE, FALSE);
    TestDestroy("no-activate window never shown", WS_EX_NOACTIVATE, WS_OVERLAPPEDWINDOW, FALSE, FALSE);
    TestDestroy("no-activate app window", WS_EX_NOACTIVATE | WS_EX_APPWINDOW, WS_OVERLAPPEDWINDOW | WS_VISIBLE, FALSE,
                TRUE);
    TestCreate("visible window", 0, WS_OVERLAPPEDWINDOW | WS_VISIBLE, TRUE);
    TestCreate("no-activate window", WS_EX_NOACTIVATE, WS_OVERLAPPEDWINDOW | WS_VISIBLE, FALSE);
    TestCreate("no-activate app window", WS_EX_NOACTIVATE | WS_EX_APPWINDOW, WS_OVERLAPPEDWINDOW | WS_VISIBLE, TRUE);

    hwndParent = CreateTestWindow(0, WS_OVERLAPPEDWINDOW | WS_VISIBLE, NULL);
    StartOver();
    hwnd = CreateTestWindow(0, WS_CHILD, hwndParent);
    if (hwnd)
    {
        DestroyWindow(hwnd);
        CheckReport("child window never shown", hwnd, FALSE);
    }
    if (hwndParent)
        DestroyWindow(hwndParent);
    StartOver();

    hwnd = CreateTestWindow(0, 0, HWND_MESSAGE);
    if (hwnd)
    {
        DestroyWindow(hwnd);
        CheckReport("message-only window", hwnd, FALSE);
    }

    TestProcessExit("process exit, WS_VISIBLE cleared in the style", "shown");
    TestProcessExit("process exit, never shown", "hidden");
    TestEligibility(&mm);
    TestTaskmanReplace();

    DeregisterShellHookWindow(hwndHook);
    DestroyWindow(hwndHook);
    if (hwndTaskman)
        DestroyWindow(hwndTaskman);
    if (!(iArrange & ARW_HIDE))
    {
        mm.iArrange = iArrange;
        SystemParametersInfoW(SPI_SETMINIMIZEDMETRICS, sizeof(mm), &mm, 0);
    }
}
