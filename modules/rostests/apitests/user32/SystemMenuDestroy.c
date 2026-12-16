/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Destroying a system-menu owner during WM_INITMENUPOPUP must not crash menu tracking
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include "precomp.h"

static HWND g_OwnerWindow;
static UINT g_InitPopupCount;
static UINT g_DestroyMessageCount;
static BOOL g_DestroyWindowResult;

static LRESULT CALLBACK
SystemMenuDestroyProc(HWND hwnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_INITMENUPOPUP)
    {
        g_InitPopupCount++;
        if (g_InitPopupCount == 1)
            g_DestroyWindowResult = DestroyWindow(hwnd);
        return 0;
    }

    if (Message == WM_DESTROY)
        g_DestroyMessageCount++;

    return DefWindowProcW(hwnd, Message, wParam, lParam);
}

START_TEST(SystemMenuDestroy)
{
    static const WCHAR ClassName[] = L"SystemMenuDestroyTestClass";
    WNDCLASSW Class;
    HWND Window;
    LRESULT Result;
    BOOL IsWindowResult;

    ZeroMemory(&Class, sizeof(Class));
    Class.lpfnWndProc = SystemMenuDestroyProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = ClassName;
    UnregisterClassW(ClassName, Class.hInstance);
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());

    g_InitPopupCount = 0;
    g_DestroyMessageCount = 0;
    g_DestroyWindowResult = FALSE;

    Window = CreateWindowExW(0,
                             ClassName,
                             L"system menu owner destruction test",
                             WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             100, 100, 240, 160,
                             NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
    {
        skip("no test window\n");
        return;
    }
    g_OwnerWindow = Window;

    Result = SendMessageW(Window, WM_SYSCOMMAND, SC_KEYMENU, ' ');
    IsWindowResult = IsWindow(g_OwnerWindow);

    ok(g_InitPopupCount == 1, "got %u WM_INITMENUPOPUP messages\n", g_InitPopupCount);
    ok(g_DestroyWindowResult, "DestroyWindow returned %d, error %lu\n",
       g_DestroyWindowResult, GetLastError());
    ok(g_DestroyMessageCount == 1, "got %u WM_DESTROY messages\n", g_DestroyMessageCount);
    ok(!IsWindowResult, "owner window still exists after system-menu tracking\n");
    ok(Result == 0, "WM_SYSCOMMAND/SC_KEYMENU returned %Id\n", (ptrdiff_t)Result);

    if (IsWindowResult)
        DestroyWindow(g_OwnerWindow);
    UnregisterClassW(ClassName, Class.hInstance);
}
