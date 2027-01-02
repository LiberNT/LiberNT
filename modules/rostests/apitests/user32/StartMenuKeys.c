/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the keys that open the Start menu: the Windows key alone and Ctrl+Esc
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

static const WCHAR g_ClassName[] = L"StartMenuKeys";
static UINT g_ShellMessage;
static UINT g_TaskLists;
static HWND g_Destroyed;
static BOOL g_Done;

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == g_ShellMessage && msg != 0)
    {
        if (wParam == HSHELL_TASKMAN)
            g_TaskLists++;
        else if (wParam == HSHELL_WINDOWDESTROYED)
            g_Destroyed = (HWND)lParam;
        return 0;
    }
    if (msg == WM_APP)
    {
        g_Done = TRUE;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void TestReserved(UINT Modifiers, UINT Key, BOOL Reserved)
{
    BOOL Registered;
    DWORD Error;

    SetLastError(0xdeadbeef);
    Registered = RegisterHotKey(NULL, 1, Modifiers, Key);
    Error = GetLastError();
    if (Reserved)
    {
        ok(!Registered, "modifiers %x key %x: registered\n", Modifiers, Key);
        ok(Error == ERROR_HOTKEY_ALREADY_REGISTERED, "modifiers %x key %x: error %lu\n", Modifiers, Key, Error);
    }
    else
    {
        ok(Registered, "modifiers %x key %x: not registered, error %lu\n", Modifiers, Key, Error);
    }
    if (Registered)
        UnregisterHotKey(NULL, 1);
}

static void SendKey(WORD Key, BOOL Up)
{
    INPUT Input = { INPUT_KEYBOARD };

    Input.ki.wVk = Key;
    Input.ki.wScan = (WORD)MapVirtualKeyW(Key, MAPVK_VK_TO_VSC);
    Input.ki.dwFlags = (Up ? KEYEVENTF_KEYUP : 0) | (Key == VK_LWIN || Key == VK_RWIN ? KEYEVENTF_EXTENDEDKEY : 0);
    ok(SendInput(1, &Input, sizeof(Input)) == 1, "SendInput failed with %lu\n", GetLastError());
}

/* Everything the keys sent is queued before the message that ends the wait */
static void DispatchQueued(HWND hwnd)
{
    MSG msg;

    g_Done = FALSE;
    ok(PostMessageW(hwnd, WM_APP, 0, 0), "PostMessageW failed with %lu\n", GetLastError());
    while (!g_Done && GetMessageW(&msg, NULL, 0, 0) > 0)
        DispatchMessageW(&msg);
}

static BOOL IsShellInformed(HWND hwnd)
{
    HWND Other = CreateWindowExW(0, g_ClassName, L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 300, 100, 200, 100, NULL, NULL,
                                 GetModuleHandleW(NULL), NULL);

    ok(Other != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    DestroyWindow(Other);
    DispatchQueued(hwnd);
    return Other != NULL && g_Destroyed == Other;
}

static void ExpectTaskLists(HWND hwnd, const char *Keys, UINT Expected)
{
    DispatchQueued(hwnd);
    ok(g_TaskLists == Expected, "%s: the shell was asked for the task list %u times, not %u\n", Keys, g_TaskLists, Expected);
    g_TaskLists = 0;
}

START_TEST(StartMenuKeys)
{
    WNDCLASSW wc = { 0 };
    HWND hwnd;

    TestReserved(MOD_WIN, 0, TRUE);
    TestReserved(MOD_CONTROL, VK_ESCAPE, TRUE);
    TestReserved(MOD_CONTROL | MOD_SHIFT, VK_ESCAPE, TRUE);
    TestReserved(MOD_WIN, 'L', TRUE);
    TestReserved(MOD_WIN | MOD_SHIFT, 0, FALSE);
    TestReserved(MOD_WIN | MOD_CONTROL, 0, FALSE);
    TestReserved(MOD_WIN, VK_LWIN, FALSE);
    TestReserved(MOD_WIN, VK_RWIN, FALSE);
    TestReserved(MOD_CONTROL, 0, FALSE);
    TestReserved(MOD_ALT, 0, FALSE);
    TestReserved(MOD_SHIFT, 0, FALSE);
    TestReserved(MOD_ALT, VK_ESCAPE, FALSE);

    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = g_ClassName;
    ok(RegisterClassW(&wc) != 0, "RegisterClassW failed with %lu\n", GetLastError());
    hwnd = CreateWindowExW(0, g_ClassName, L"", WS_POPUP, 0, 0, 10, 10, NULL, NULL, wc.hInstance, NULL);
    ok(hwnd != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    g_ShellMessage = RegisterWindowMessageW(L"SHELLHOOK");
    ok(RegisterShellHookWindow(hwnd), "RegisterShellHookWindow failed with %lu\n", GetLastError());
    if (!IsShellInformed(hwnd))
    {
        skip("Shell hook windows are not told of anything here\n");
        DestroyWindow(hwnd);
        return;
    }
    ExpectTaskLists(hwnd, "nothing", 0);

    SendKey(VK_LWIN, FALSE);
    ExpectTaskLists(hwnd, "left Windows key held", 0);
    SendKey(VK_LWIN, TRUE);
    ExpectTaskLists(hwnd, "left Windows key", 1);

    SendKey(VK_RWIN, FALSE);
    SendKey(VK_RWIN, TRUE);
    ExpectTaskLists(hwnd, "right Windows key", 1);

    SendKey(VK_LWIN, FALSE);
    SendKey(VK_LWIN, FALSE);
    SendKey(VK_LWIN, TRUE);
    ExpectTaskLists(hwnd, "repeated Windows key", 1);

    SendKey(VK_LWIN, FALSE);
    SendKey(VK_F24, FALSE);
    SendKey(VK_F24, TRUE);
    SendKey(VK_LWIN, TRUE);
    ExpectTaskLists(hwnd, "Windows key with another key", 0);

    SendKey(VK_SHIFT, FALSE);
    SendKey(VK_LWIN, FALSE);
    SendKey(VK_LWIN, TRUE);
    SendKey(VK_SHIFT, TRUE);
    ExpectTaskLists(hwnd, "Windows key with Shift", 0);

    SendKey(VK_CONTROL, FALSE);
    SendKey(VK_ESCAPE, FALSE);
    SendKey(VK_ESCAPE, TRUE);
    SendKey(VK_CONTROL, TRUE);
    ExpectTaskLists(hwnd, "Ctrl+Esc", 1);

    DeregisterShellHookWindow(hwnd);
    DestroyWindow(hwnd);
    UnregisterClassW(g_ClassName, wc.hInstance);
}
