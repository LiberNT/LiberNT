/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Themed WM_NCHITTEST reports the client where it covers the caption
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>

static BOOL g_ClientCaption;

static LRESULT CALLBACK
HitTestWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_NCCALCSIZE && wParam && g_ClientCaption)
    {
        NCCALCSIZE_PARAMS *Params = (NCCALCSIZE_PARAMS *)lParam;
        LONG Top = Params->rgrc[0].top;

        DefWindowProcW(Window, Message, wParam, lParam);
        Params->rgrc[0].top = Top;
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static LRESULT
icon_hit_test(BOOL ClientCaption)
{
    RECT Frame = { 0, 0, 0, 0 }, WindowRect;
    POINT Point;
    LRESULT Hit;
    HWND Window;

    g_ClientCaption = ClientCaption;
    Window = CreateWindowExW(0, L"NonClientHitTest", L"Hit test", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             100, 100, 400, 300, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return HTERROR;

    AdjustWindowRectEx(&Frame, WS_OVERLAPPEDWINDOW, FALSE, 0);
    GetWindowRect(Window, &WindowRect);
    if (ClientCaption)
    {
        POINT Origin = { 0, 0 };

        SetWindowPos(Window, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        ClientToScreen(Window, &Origin);
        ok(Origin.y == WindowRect.top, "client top %ld, window top %ld\n", Origin.y, WindowRect.top);
    }
    Point.x = WindowRect.left - Frame.left + 4;
    Point.y = WindowRect.top - Frame.top - GetSystemMetrics(SM_CYCAPTION) / 2;
    Hit = SendMessageW(Window, WM_NCHITTEST, 0, MAKELPARAM(Point.x, Point.y));
    DestroyWindow(Window);
    return Hit;
}

START_TEST(NonClientHitTest)
{
    WNDCLASSW Class = { 0 };
    LRESULT Hit;

    Class.lpfnWndProc = HitTestWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = L"NonClientHitTest";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());

    Hit = icon_hit_test(FALSE);
    ok(Hit == HTSYSMENU, "caption icon hit %ld, expected HTSYSMENU\n", (LONG)Hit);

    Hit = icon_hit_test(TRUE);
    ok(Hit == HTCLIENT, "client over the caption icon hit %ld, expected HTCLIENT\n", (LONG)Hit);

    UnregisterClassW(L"NonClientHitTest", GetModuleHandleW(NULL));
}

static void wait_caption_paint(void)
{
    ULONGLONG until = GetTickCount64() + 800;
    MSG msg;

    do
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        MsgWaitForMultipleObjects(0, NULL, FALSE, 20, QS_ALLINPUT);
    } while (GetTickCount64() < until);
}

static int measure_caption_red(HDC dc, const char *name, const RECT *rect)
{
    int visits = 0, red = 0;
    LONG x, y;

    for (y = rect->top + 2; y < rect->bottom - 2; y += 2)
        for (x = rect->left + 2; x < rect->right - 2; x += 2)
        {
            COLORREF color = GetPixel(dc, x, y);
            if (color == CLR_INVALID)
                continue;
            red += GetRValue(color) > GetGValue(color) + 35 &&
                   GetRValue(color) > GetBValue(color) + 35;
            ++visits;
        }
    trace("%s red=%d samples=%d\n", name, red, visits);
    return visits > 25 ? red * 100 / visits : -1;
}

START_TEST(ContextHelpCaption)
{
    WNDCLASSW cls = {0};
    RECT close, help;
    WINDOWINFO wi = {sizeof(wi)};
    POINT before;
    HWND window;
    HDC dc;
    LONG x, y;
    int red;
    BOOL dark = TRUE, cursor_saved;
    HRESULT hr;

    if (!winetest_interactive)
    {
        skip("Requires an interactive desktop at 100%% scale\n");
        return;
    }

    cls.lpfnWndProc = DefWindowProcW;
    cls.hInstance = GetModuleHandleW(NULL);
    cls.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    cls.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    cls.lpszClassName = L"ContextHelpCaptionFixture";
    if (!RegisterClassW(&cls))
    {
        ok(FALSE, "RegisterClassW returned %lu\n", GetLastError());
        return;
    }

    window = CreateWindowExW(WS_EX_CONTEXTHELP | WS_EX_DLGMODALFRAME, cls.lpszClassName,
                             L"Context help caption", WS_POPUP | WS_CAPTION | WS_SYSMENU,
                             246, 180, 480, 300, NULL, NULL, cls.hInstance, NULL);
    if (!window)
    {
        ok(FALSE, "CreateWindowExW returned %lu\n", GetLastError());
        UnregisterClassW(cls.lpszClassName, cls.hInstance);
        return;
    }

    hr = DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    ok(hr == S_OK, "Dark mode request returned %#lx\n", hr);
    ShowWindow(window, SW_SHOWNORMAL);
    cursor_saved = GetCursorPos(&before);
    SetCursorPos(475, 350);
    wait_caption_paint();
    ok(GetForegroundWindow() == window, "The fixture must own the foreground\n");
    ok(GetDpiForWindow(window) == 96, "Expected 100%% scale\n");
    if (!GetWindowInfo(window, &wi))
    {
        ok(FALSE, "GetWindowInfo failed with %lu\n", GetLastError());
        goto cleanup;
    }

    SetRectEmpty(&close);
    SetRectEmpty(&help);
    for (y = wi.rcWindow.top; y < wi.rcClient.top; ++y)
        for (x = wi.rcWindow.right - 160; x < wi.rcWindow.right; ++x)
        {
            RECT pixel = {x, y, x + 1, y + 1};
            LRESULT hit = SendMessageW(window, WM_NCHITTEST, 0, MAKELPARAM(x, y));
            if (hit == HTCLOSE)
                UnionRect(&close, &close, &pixel);
            else if (hit == HTHELP)
                UnionRect(&help, &help, &pixel);
        }
    trace("help=%ldx%ld close=%ldx%ld gap=%ld\n",
          help.right-help.left, help.bottom-help.top, close.right-close.left, close.bottom-close.top,
          close.left-help.right);
    ok(!IsRectEmpty(&help), "Missing Help hit area\n");
    ok(!IsRectEmpty(&close), "Missing Close hit area\n");
    ok(!IsRectEmpty(&help) && help.right <= close.left, "Help must be left of Close\n");
    if (IsRectEmpty(&close) || IsRectEmpty(&help))
        goto cleanup;

    dc = GetDC(NULL);
    if (!dc)
    {
        ok(FALSE, "GetDC failed\n");
        goto cleanup;
    }
    red = measure_caption_red(dc, "close at rest", &close);
    ok(red == 0, "Close showed red at rest or its paint could not be sampled (%d%% red)\n", red);
    measure_caption_red(dc, "help at rest", &help);
    SetCursorPos((close.left + close.right) / 2, (close.top + close.bottom) / 2);
    wait_caption_paint();
    red = measure_caption_red(dc, "close hovered", &close);
    ok(red > 50, "Hovered Close did not show a red highlight (%d%% red)\n", red);
    ReleaseDC(NULL, dc);

cleanup:
    DestroyWindow(window);
    if (cursor_saved)
        SetCursorPos(before.x, before.y);
    UnregisterClassW(cls.lpszClassName, cls.hInstance);
}
