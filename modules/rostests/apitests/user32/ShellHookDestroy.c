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
    HWND hwndHook, hwndParent, hwnd;
    char **argv;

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

    DeregisterShellHookWindow(hwndHook);
    DestroyWindow(hwndHook);
}
