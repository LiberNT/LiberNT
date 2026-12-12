/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for SetWindowTheme
 * PROGRAMMERS:     Giannis Adamopoulos
 */

#include <apitest.h>
#include <stdio.h>
#include <windows.h>
#include <uxtheme.h>

void TestParams(HWND hwnd)
{
    HRESULT hr;

    hr = SetWindowTheme(0, NULL, NULL);
    ok (hr == E_HANDLE, "Expected E_HANDLE got 0x%lx error\n", hr);

    hr = SetWindowTheme((HWND)(ULONG_PTR)0xdeaddeaddeaddeadULL, NULL, NULL);
    ok (hr == E_HANDLE, "Expected E_HANDLE got 0x%lx error\n", hr);

    hr = SetWindowTheme(hwnd, NULL, NULL);
    ok (hr == S_OK, "Expected S_OK got 0x%lx error\n", hr);

    hr = SetWindowTheme(hwnd, L"none", L"none");
    ok (hr == S_OK, "Expected S_OK got 0x%lx error\n", hr);

    hr = SetWindowTheme(hwnd, NULL, L"none");
    ok (hr == S_OK, "Expected S_OK got 0x%lx error\n", hr);

    hr = SetWindowTheme(hwnd, L"none", NULL);
    ok (hr == S_OK, "Expected S_OK got 0x%lx error\n", hr);

    hr = SetWindowTheme(hwnd, L"", L"");
    ok (hr == S_OK, "Expected S_OK got 0x%lx error\n", hr);
}

void TestTheme(HWND hwnd)
{
    HRESULT hr;
    HTHEME htheme1, htheme2;

    hr = SetWindowTheme(hwnd, NULL, NULL);
    ok (hr == S_OK, "Expected S_OK got 0x%lx error\n", hr);

    htheme1 = OpenThemeData(hwnd, L"Toolbar");
    if (IsThemeActive())
        ok (htheme1 != NULL, "OpenThemeData failed\n");
    else
        skip("Theme not active\n");

    hr = SetWindowTheme(hwnd, L"", L"");
    ok (hr == S_OK, "Expected S_OK got 0x%lx error\n", hr);

    htheme2 = OpenThemeData(hwnd, L"Toolbar");
    ok (htheme2 == NULL, "Expected OpenThemeData to fail\n");

    hr = SetWindowTheme(hwnd, L"TrayNotify", L"");
    ok (hr == S_OK, "Expected S_OK got 0x%lx error\n", hr);

    htheme2 = OpenThemeData(hwnd, L"Toolbar");
    ok (htheme2 == NULL, "Expected OpenThemeData to fail\n");

    hr = SetWindowTheme(hwnd, L"TrayNotify", NULL);
    ok (hr == S_OK, "Expected S_OK got 0x%lx error\n", hr);

    htheme2 = OpenThemeData(hwnd, L"Toolbar");
    if (IsThemeActive())
    {
        ok (htheme2 != NULL, "OpenThemeData failed\n");
        ok(htheme1 != htheme2, "Expected different theme data\n");
    }
    else
    {
        skip("Theme not active\n");
    }
}

START_TEST(SetWindowTheme)
{
    HWND hwnd;

    hwnd = CreateWindowW(L"button", L"Test window", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 200, 200, 0, NULL, NULL, NULL);
    ok (hwnd != NULL, "Expected CreateWindowW to succeed\n");

    TestParams(hwnd);
    TestTheme(hwnd);

    DestroyWindow(hwnd);
}

START_TEST(WindowThemeAttribute)
{
    WNDCLASSW Class = {0};
    WTA_OPTIONS Options = {WTNCA_NODRAWICON | WTNCA_NODRAWCAPTION, WTNCA_VALIDBITS};
    HWND Window;
    RECT Bounds, Frame = {0};
    LPARAM Point;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    Class.lpszClassName = L"ThemeAttributeTest";
    ok(RegisterClassW(&Class) != 0, "Could not register test class\n");
    Window = CreateWindowW(Class.lpszClassName, L"Title", WS_OVERLAPPEDWINDOW, 100, 100, 460, 180,
                           NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "Could not create test window\n");
    if (Window)
    {
        AdjustWindowRectEx(&Frame, WS_OVERLAPPEDWINDOW, FALSE, 0);
        GetWindowRect(Window, &Bounds);
        Point = MAKELPARAM(Bounds.left - Frame.left + 4,
                          Bounds.top - Frame.top - GetSystemMetrics(SM_CYCAPTION) / 2);
        ok_eq_int(SetWindowThemeAttribute(NULL, WTA_NONCLIENT, &Options, sizeof(Options)), E_FAIL);
        ok_eq_int(SetWindowThemeAttribute(Window, 0, &Options, sizeof(Options)), E_INVALIDARG);
        ok_eq_int(SetWindowThemeAttribute(Window, WTA_NONCLIENT, &Options, sizeof(DWORD)), E_INVALIDARG);
        ok_eq_int(SetWindowThemeAttribute(Window, WTA_NONCLIENT, NULL, 0), E_INVALIDARG);
        ok_eq_int(SendMessageW(Window, WM_NCHITTEST, 0, Point), HTSYSMENU);
        ok_eq_int(SetWindowThemeAttribute(Window, WTA_NONCLIENT, &Options, sizeof(Options)), S_OK);
        ok_eq_int(SendMessageW(Window, WM_NCHITTEST, 0, Point), HTSYSMENU);
        Options.dwFlags = Options.dwMask = WTNCA_NOSYSMENU;
        ok_eq_int(SetWindowThemeAttribute(Window, WTA_NONCLIENT, &Options, sizeof(Options)), S_OK);
        ok(SendMessageW(Window, WM_NCHITTEST, 0, Point) != HTSYSMENU, "System menu still active\n");
        Options.dwFlags = Options.dwMask = 0;
        ok_eq_int(SetWindowThemeAttribute(Window, WTA_NONCLIENT, &Options, sizeof(Options)), S_OK);
        ok(SendMessageW(Window, WM_NCHITTEST, 0, Point) != HTSYSMENU, "Empty mask cleared other flags\n");
        Options.dwMask = WTNCA_NOSYSMENU;
        ok_eq_int(SetWindowThemeAttribute(Window, WTA_NONCLIENT, &Options, sizeof(Options)), S_OK);
        ok_eq_int(SendMessageW(Window, WM_NCHITTEST, 0, Point), HTSYSMENU);
        ok_eq_int(GetWindowTextLengthW(Window), 5);
        ok((GetWindowLongW(Window, GWL_STYLE) & WS_SYSMENU) != 0, "Window style changed\n");
        DestroyWindow(Window);
    }
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
