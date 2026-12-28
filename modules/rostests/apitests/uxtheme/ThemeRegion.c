/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The region a theme gives to a window without composition is reported to child windows only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <uxtheme.h>

static UINT g_Changing, g_CalcSize, g_Changed;

static LRESULT CALLBACK
WindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    switch (Message)
    {
        case WM_WINDOWPOSCHANGING:
            ++g_Changing;
            break;
        case WM_NCCALCSIZE:
            ++g_CalcSize;
            break;
        case WM_WINDOWPOSCHANGED:
            ++g_Changed;
            break;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void
ResetCounts(void)
{
    g_Changing = g_CalcSize = g_Changed = 0;
}

static void
CheckCounts(const char *Name, const char *Step, UINT CalcSize)
{
    ok(g_Changing == 1, "%s, %s: %u WM_WINDOWPOSCHANGING, expected 1\n", Name, Step, g_Changing);
    ok(g_CalcSize == CalcSize, "%s, %s: %u WM_NCCALCSIZE, expected %u\n", Name, Step, g_CalcSize, CalcSize);
    ok(g_Changed == 1, "%s, %s: %u WM_WINDOWPOSCHANGED, expected 1\n", Name, Step, g_Changed);
}

static void
TestWindow(const char *Name, DWORD Style, HWND Parent, UINT RegionCalcSize)
{
    const UINT Flags = SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE;
    RECT Before, After;
    HWND Window;
    HRGN Region;
    int Ret;

    Window = CreateWindowExW(0, L"ThemeRegionTest", L"", Style, 10, 20, 300, 200, Parent, NULL, NULL, NULL);
    ok(Window != NULL, "%s: CreateWindowExW failed: %lu\n", Name, GetLastError());
    if (!Window)
        return;

    ResetCounts();
    SetWindowPos(Window, NULL, 0, 0, 0, 0, Flags | SWP_NOSIZE | SWP_FRAMECHANGED);
    CheckCounts(Name, "new frame", RegionCalcSize);

    ResetCounts();
    SetWindowPos(Window, NULL, 0, 0, 340, 230, Flags);
    CheckCounts(Name, "new size", RegionCalcSize);

    GetClientRect(Window, &Before);
    ResetCounts();
    SetWindowPos(Window, NULL, 0, 0, 0, 0, Flags | SWP_NOSIZE | SWP_FRAMECHANGED);
    CheckCounts(Name, "same size", 1);
    GetClientRect(Window, &After);
    ok(EqualRect(&Before, &After), "%s: client area %s, expected %s\n",
       Name, wine_dbgstr_rect(&After), wine_dbgstr_rect(&Before));

    Region = CreateRectRgn(0, 0, 200, 100);
    ResetCounts();
    Ret = SetWindowRgn(Window, Region, FALSE);
    ok(Ret != 0, "%s: SetWindowRgn failed\n", Name);
    CheckCounts(Name, "own region", 1);

    DestroyWindow(Window);
}

START_TEST(ThemeRegion)
{
    WNDCLASSW Class = { 0 };
    BOOL Composed = TRUE;
    HWND Parent;

    SetEnvironmentVariableW(L"__COMPAT_LAYER", L"DISABLEDWM");

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"ThemeRegionTest";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    DwmIsCompositionEnabled(&Composed);
    trace("composition %d, theme %d\n", Composed, IsAppThemed());

    TestWindow("caption", WS_OVERLAPPEDWINDOW, NULL, 1);
    TestWindow("no caption", WS_POPUP | WS_BORDER, NULL, 1);

    Parent = CreateWindowExW(0, L"static", L"", WS_POPUP, 0, 0, 500, 400, NULL, NULL, NULL, NULL);
    ok(Parent != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    TestWindow("child caption", WS_CHILD | WS_CAPTION, Parent, IsAppThemed() ? 2 : 1);
    DestroyWindow(Parent);

    UnregisterClassW(L"ThemeRegionTest", GetModuleHandleW(NULL));
}
