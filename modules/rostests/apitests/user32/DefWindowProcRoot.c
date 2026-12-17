/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test DefWindowProc on windows that have no root window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CLASSNAME L"DefWindowProcRoot"
#define ALT_DOWN ((LPARAM)(KF_ALTDOWN << 16) | 1)

static ULONG s_Close, s_KeyMenu;
static HWND s_CloseWindow, s_KeyMenuWindow;

static LRESULT CALLBACK RootProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_SYSCOMMAND)
    {
        if ((wParam & 0xfff0) == SC_CLOSE)
        {
            s_Close++;
            s_CloseWindow = hWnd;
        }
        else if ((wParam & 0xfff0) == SC_KEYMENU)
        {
            s_KeyMenu++;
            s_KeyMenuWindow = hWnd;
        }
        return 0;
    }
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static VOID EmptyQueue(VOID)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

/* Alt+F4 closes the active window, Alt and F10 open the menu of the root window */
static VOID TestKeys(PCSTR Name, HWND hWnd, HWND hActive, HWND hRoot)
{
    LRESULT Result;

    ok(GetActiveWindow() == hActive, "%s: window %p is active, not %p\n", Name, GetActiveWindow(), hActive);
    s_Close = s_KeyMenu = 0;
    s_CloseWindow = s_KeyMenuWindow = NULL;

    Result = DefWindowProcW(hWnd, WM_SYSKEYDOWN, VK_F4, ALT_DOWN);
    ok(Result == 0, "%s: Alt+F4 returned %Id\n", Name, (ptrdiff_t)Result);
    EmptyQueue();
    ok(s_Close == (hActive ? 1 : 0), "%s: %lu SC_CLOSE\n", Name, s_Close);
    ok(s_CloseWindow == hActive, "%s: SC_CLOSE to %p, not %p\n", Name, s_CloseWindow, hActive);

    Result = DefWindowProcW(hWnd, WM_SYSKEYDOWN, VK_MENU, ALT_DOWN);
    ok(Result == 0, "%s: Alt down returned %Id\n", Name, (ptrdiff_t)Result);
    Result = DefWindowProcW(hWnd, WM_SYSKEYUP, VK_MENU, ALT_DOWN);
    ok(Result == 0, "%s: Alt up returned %Id\n", Name, (ptrdiff_t)Result);
    ok(s_KeyMenu == (hRoot ? 1 : 0), "%s: %lu SC_KEYMENU after Alt\n", Name, s_KeyMenu);
    ok(s_KeyMenuWindow == hRoot, "%s: SC_KEYMENU to %p, not %p\n", Name, s_KeyMenuWindow, hRoot);

    s_KeyMenu = 0;
    s_KeyMenuWindow = NULL;
    Result = DefWindowProcW(hWnd, WM_SYSKEYDOWN, VK_F10, 1);
    ok(Result == 0, "%s: F10 down returned %Id\n", Name, (ptrdiff_t)Result);
    Result = DefWindowProcW(hWnd, WM_SYSKEYUP, VK_F10, 1);
    ok(Result == 0, "%s: F10 up returned %Id\n", Name, (ptrdiff_t)Result);
    ok(s_KeyMenu == (hRoot ? 1 : 0), "%s: %lu SC_KEYMENU after F10\n", Name, s_KeyMenu);
    ok(s_KeyMenuWindow == hRoot, "%s: SC_KEYMENU after F10 to %p, not %p\n", Name, s_KeyMenuWindow, hRoot);
}

START_TEST(DefWindowProcRoot)
{
    WNDCLASSW Class = { 0 };
    HWND hTop, hChild, hOther, hMessage, hMessageRoot;

    Class.lpfnWndProc = RootProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASSNAME;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    hTop = CreateWindowExW(0, CLASSNAME, L"", WS_OVERLAPPEDWINDOW, 0, 0, 200, 200, NULL, NULL, Class.hInstance, NULL);
    hChild = CreateWindowExW(0, CLASSNAME, L"", WS_CHILD, 0, 0, 50, 50, hTop, NULL, Class.hInstance, NULL);
    hOther = CreateWindowExW(0, CLASSNAME, L"", WS_OVERLAPPEDWINDOW, 0, 0, 200, 200, NULL, NULL, Class.hInstance, NULL);
    hMessage = CreateWindowExW(0, CLASSNAME, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, Class.hInstance, NULL);
    ok(hTop && hChild && hOther && hMessage, "No windows: %p %p %p %p\n", hTop, hChild, hOther, hMessage);
    hMessageRoot = GetAncestor(hMessage, GA_PARENT);
    ok(hMessageRoot != NULL, "The message window has no parent\n");

    TestKeys("inactive top", hTop, NULL, hTop);
    TestKeys("inactive desktop", GetDesktopWindow(), NULL, NULL);
    TestKeys("inactive message root", hMessageRoot, NULL, NULL);

    ShowWindow(hTop, SW_SHOW);
    SetActiveWindow(hTop);
    EmptyQueue();

    TestKeys("top", hTop, hTop, hTop);
    TestKeys("child", hChild, hTop, hTop);
    TestKeys("other", hOther, hTop, hOther);
    TestKeys("message", hMessage, hTop, hMessage);
    TestKeys("desktop", GetDesktopWindow(), hTop, NULL);
    TestKeys("message root", hMessageRoot, hTop, NULL);

    SetClassLongPtrW(hTop, GCL_STYLE, CS_NOCLOSE);
    s_Close = 0;
    ok(DefWindowProcW(hTop, WM_SYSKEYDOWN, VK_F4, ALT_DOWN) == 0, "Alt+F4 did not return 0\n");
    EmptyQueue();
    ok(s_Close == 0, "%lu SC_CLOSE to a class with CS_NOCLOSE\n", s_Close);

    DestroyWindow(hMessage);
    DestroyWindow(hOther);
    DestroyWindow(hTop);
    UnregisterClassW(CLASSNAME, Class.hInstance);
}
