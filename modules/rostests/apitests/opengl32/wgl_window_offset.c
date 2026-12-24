/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Verify decorated WGL window client alignment on desktop composition
 * COPYRIGHT:   Copyright 2026 Earzu Chan <contact@earzuchan.me>
 */

#include <windows.h>
#include <GL/gl.h>
#include <wine/test.h>

typedef HRESULT (WINAPI *PFN_DWM_FLUSH)(void);
typedef BOOL (WINAPI *PFN_SET_PROCESS_DPI_AWARE)(void);
typedef BOOL (WINAPI *PFN_SET_PROCESS_DPI_AWARENESS_CONTEXT)(HANDLE);
typedef BOOL (WINAPI *PFN_WGL_SWAP_INTERVAL_EXT)(int);

static void pump_messages(DWORD ms)
{
    DWORD start = GetTickCount();
    do
    {
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(5);
    } while (GetTickCount() - start < ms);
}

static BOOL color_near(COLORREF actual, BYTE r, BYTE g, BYTE b)
{
    int dr = (int)GetRValue(actual) - (int)r;
    int dg = (int)GetGValue(actual) - (int)g;
    int db = (int)GetBValue(actual) - (int)b;
    return dr >= -6 && dr <= 6 && dg >= -6 && dg <= 6 && db >= -6 && db <= 6;
}

static void draw_banded_frame(int width, int height,
                              const BYTE top_rgb[3],
                              const BYTE left_rgb[3],
                              const BYTE right_rgb[3],
                              const BYTE bottom_rgb[3],
                              const BYTE center_rgb[3])
{
    const int band = 12;

    glViewport(0, 0, width, height);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_DITHER);
    glEnable(GL_SCISSOR_TEST);

    glScissor(0, 0, width, height);
    glClearColor(center_rgb[0] / 255.0f, center_rgb[1] / 255.0f, center_rgb[2] / 255.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glScissor(0, height - band, width, band);
    glClearColor(top_rgb[0] / 255.0f, top_rgb[1] / 255.0f, top_rgb[2] / 255.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glScissor(0, 0, width, band);
    glClearColor(bottom_rgb[0] / 255.0f, bottom_rgb[1] / 255.0f, bottom_rgb[2] / 255.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glScissor(0, band, band, height - 2 * band);
    glClearColor(left_rgb[0] / 255.0f, left_rgb[1] / 255.0f, left_rgb[2] / 255.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glScissor(width - band, band, band, height - 2 * band);
    glClearColor(right_rgb[0] / 255.0f, right_rgb[1] / 255.0f, right_rgb[2] / 255.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glDisable(GL_SCISSOR_TEST);
    glFinish();
}

static void verify_phase(HWND hwnd, HDC wgl_dc, PFN_DWM_FLUSH pDwmFlush,
                         const char *tag,
                         const BYTE top_rgb[3],
                         const BYTE left_rgb[3],
                         const BYTE right_rgb[3],
                         const BYTE bottom_rgb[3],
                         const BYTE center_rgb[3])
{
    RECT client, win_rect;
    POINT origin = {0, 0};
    HDC screen_dc;
    COLORREF px_top, px_left, px_right, px_bottom, px_center;
    int i, w, h;

    ok(GetClientRect(hwnd, &client), "%s: GetClientRect failed\n", tag);
    ok(ClientToScreen(hwnd, &origin), "%s: ClientToScreen failed\n", tag);
    ok(GetWindowRect(hwnd, &win_rect), "%s: GetWindowRect failed\n", tag);

    w = client.right - client.left;
    h = client.bottom - client.top;
    ok(w >= 120 && h >= 100, "%s: unexpected client size %dx%d\n", tag, w, h);
    ok(origin.y - win_rect.top >= 16, "%s: expected non-client caption offset, got %ld\n",
       tag, origin.y - win_rect.top);

    for (i = 0; i < 10; ++i)
    {
        draw_banded_frame(w, h, top_rgb, left_rgb, right_rgb, bottom_rgb, center_rgb);
        ok(SwapBuffers(wgl_dc), "%s: SwapBuffers(%d) failed: %lu\n", tag, i, GetLastError());
        if (pDwmFlush != NULL)
            (void)pDwmFlush();
        pump_messages(20);
    }

    screen_dc = GetDC(NULL);
    ok(screen_dc != NULL, "%s: GetDC(NULL) failed\n", tag);
    if (screen_dc == NULL)
        return;

    px_top = GetPixel(screen_dc, origin.x + w / 2, origin.y + 4);
    px_bottom = GetPixel(screen_dc, origin.x + w / 2, origin.y + h - 5);
    px_left = GetPixel(screen_dc, origin.x + 3, origin.y + h / 2);
    px_right = GetPixel(screen_dc, origin.x + w - 4, origin.y + h / 2);
    px_center = GetPixel(screen_dc, origin.x + w / 2, origin.y + h / 2);
    ReleaseDC(NULL, screen_dc);

    ok(color_near(px_top, top_rgb[0], top_rgb[1], top_rgb[2]),
       "%s top strip got (%u,%u,%u) expected (%u,%u,%u)\n", tag,
       GetRValue(px_top), GetGValue(px_top), GetBValue(px_top),
       top_rgb[0], top_rgb[1], top_rgb[2]);
    ok(color_near(px_bottom, bottom_rgb[0], bottom_rgb[1], bottom_rgb[2]),
       "%s bottom strip got (%u,%u,%u) expected (%u,%u,%u)\n", tag,
       GetRValue(px_bottom), GetGValue(px_bottom), GetBValue(px_bottom),
       bottom_rgb[0], bottom_rgb[1], bottom_rgb[2]);
    ok(color_near(px_left, left_rgb[0], left_rgb[1], left_rgb[2]),
       "%s left strip got (%u,%u,%u) expected (%u,%u,%u)\n", tag,
       GetRValue(px_left), GetGValue(px_left), GetBValue(px_left),
       left_rgb[0], left_rgb[1], left_rgb[2]);
    ok(color_near(px_right, right_rgb[0], right_rgb[1], right_rgb[2]),
       "%s right strip got (%u,%u,%u) expected (%u,%u,%u)\n", tag,
       GetRValue(px_right), GetGValue(px_right), GetBValue(px_right),
       right_rgb[0], right_rgb[1], right_rgb[2]);
    ok(color_near(px_center, center_rgb[0], center_rgb[1], center_rgb[2]),
       "%s center got (%u,%u,%u) expected (%u,%u,%u)\n", tag,
       GetRValue(px_center), GetGValue(px_center), GetBValue(px_center),
       center_rgb[0], center_rgb[1], center_rgb[2]);
}

static void verify_vsync_off_burst(HWND hwnd, HDC wgl_dc, PFN_DWM_FLUSH pDwmFlush,
                                   const char *tag,
                                   const BYTE top_rgb[3],
                                   const BYTE left_rgb[3],
                                   const BYTE right_rgb[3],
                                   const BYTE bottom_rgb[3],
                                   const BYTE center_rgb[3])
{
    PFN_WGL_SWAP_INTERVAL_EXT pSwapInterval =
        (PFN_WGL_SWAP_INTERVAL_EXT)wglGetProcAddress("wglSwapIntervalEXT");
    RECT client;
    POINT origin = {0, 0};
    HDC screen_dc;
    COLORREF px_top, px_left, px_right, px_bottom, px_center;
    int i, w, h;

    if (pSwapInterval != NULL)
        (void)pSwapInterval(0);

    ok(GetClientRect(hwnd, &client), "%s: GetClientRect failed\n", tag);
    ok(ClientToScreen(hwnd, &origin), "%s: ClientToScreen failed\n", tag);
    w = client.right - client.left;
    h = client.bottom - client.top;

    for (i = 0; i < 120; ++i)
    {
        draw_banded_frame(w, h, top_rgb, left_rgb, right_rgb, bottom_rgb, center_rgb);
        ok(SwapBuffers(wgl_dc), "%s: SwapBuffers(%d) failed: %lu\n", tag, i, GetLastError());
    }
    for (i = 0; i < 4; ++i)
    {
        if (pDwmFlush != NULL)
            (void)pDwmFlush();
        pump_messages(20);
    }

    screen_dc = GetDC(NULL);
    ok(screen_dc != NULL, "%s: GetDC(NULL) failed\n", tag);
    if (screen_dc == NULL)
        return;

    px_top = GetPixel(screen_dc, origin.x + w / 2, origin.y + 4);
    px_bottom = GetPixel(screen_dc, origin.x + w / 2, origin.y + h - 5);
    px_left = GetPixel(screen_dc, origin.x + 3, origin.y + h / 2);
    px_right = GetPixel(screen_dc, origin.x + w - 4, origin.y + h / 2);
    px_center = GetPixel(screen_dc, origin.x + w / 2, origin.y + h / 2);
    ReleaseDC(NULL, screen_dc);

    ok(color_near(px_top, top_rgb[0], top_rgb[1], top_rgb[2]),
       "%s top strip got (%u,%u,%u) expected (%u,%u,%u)\n", tag,
       GetRValue(px_top), GetGValue(px_top), GetBValue(px_top),
       top_rgb[0], top_rgb[1], top_rgb[2]);
    ok(color_near(px_bottom, bottom_rgb[0], bottom_rgb[1], bottom_rgb[2]),
       "%s bottom strip got (%u,%u,%u) expected (%u,%u,%u)\n", tag,
       GetRValue(px_bottom), GetGValue(px_bottom), GetBValue(px_bottom),
       bottom_rgb[0], bottom_rgb[1], bottom_rgb[2]);
    ok(color_near(px_left, left_rgb[0], left_rgb[1], left_rgb[2]),
       "%s left strip got (%u,%u,%u) expected (%u,%u,%u)\n", tag,
       GetRValue(px_left), GetGValue(px_left), GetBValue(px_left),
       left_rgb[0], left_rgb[1], left_rgb[2]);
    ok(color_near(px_right, right_rgb[0], right_rgb[1], right_rgb[2]),
       "%s right strip got (%u,%u,%u) expected (%u,%u,%u)\n", tag,
       GetRValue(px_right), GetGValue(px_right), GetBValue(px_right),
       right_rgb[0], right_rgb[1], right_rgb[2]);
    ok(color_near(px_center, center_rgb[0], center_rgb[1], center_rgb[2]),
       "%s center got (%u,%u,%u) expected (%u,%u,%u)\n", tag,
       GetRValue(px_center), GetGValue(px_center), GetBValue(px_center),
       center_rgb[0], center_rgb[1], center_rgb[2]);
}

START_TEST(wgl_window_offset)
{
    static const WCHAR cls_name[] = L"WglWindowOffsetTestClass";
    static const DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
    static const DWORD ex_style = WS_EX_TOPMOST | WS_EX_WINDOWEDGE;
    static const BYTE p1_top[3] = {224, 32, 32};
    static const BYTE p1_left[3] = {32, 216, 48};
    static const BYTE p1_right[3] = {224, 48, 208};
    static const BYTE p1_bottom[3] = {32, 80, 232};
    static const BYTE p1_center[3] = {224, 208, 32};
    static const BYTE p2_top[3] = {32, 208, 216};
    static const BYTE p2_left[3] = {232, 128, 32};
    static const BYTE p2_right[3] = {64, 216, 96};
    static const BYTE p2_bottom[3] = {216, 40, 96};
    static const BYTE p2_center[3] = {80, 96, 224};
    static const BYTE p3_top[3] = {48, 224, 128};
    static const BYTE p3_left[3] = {224, 96, 176};
    static const BYTE p3_right[3] = {96, 176, 232};
    static const BYTE p3_bottom[3] = {232, 200, 48};
    static const BYTE p3_center[3] = {128, 64, 208};

    WNDCLASSW wc = {0};
    PIXELFORMATDESCRIPTOR pfd = {sizeof(pfd), 1};
    RECT bounds = {0, 0, 240, 180};
    POINT saved_cursor = {0, 0};
    BOOL restore_cursor = GetCursorPos(&saved_cursor);
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    HMODULE dwmapi = LoadLibraryW(L"dwmapi.dll");
    PFN_DWM_FLUSH pDwmFlush = dwmapi ? (PFN_DWM_FLUSH)GetProcAddress(dwmapi, "DwmFlush") : NULL;
    HWND hwnd = NULL;
    HDC dc = NULL;
    HGLRC ctx = NULL;
    int fmt;

    if (user32 != NULL)
    {
        PFN_SET_PROCESS_DPI_AWARENESS_CONTEXT pSetCtx =
            (PFN_SET_PROCESS_DPI_AWARENESS_CONTEXT)GetProcAddress(user32, "SetProcessDpiAwarenessContext");
        PFN_SET_PROCESS_DPI_AWARE pSetAware =
            (PFN_SET_PROCESS_DPI_AWARE)GetProcAddress(user32, "SetProcessDPIAware");
        if (pSetCtx == NULL || !pSetCtx((HANDLE)(LONG_PTR)-4))
        {
            if (pSetAware != NULL)
                (void)pSetAware();
        }
    }

    wc.style = CS_OWNDC;
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.lpszClassName = cls_name;
    ok(RegisterClassW(&wc) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    AdjustWindowRectEx(&bounds, style, FALSE, ex_style);
    hwnd = CreateWindowExW(ex_style, cls_name, L"WGL Offset Test", style,
                           64, 64, bounds.right - bounds.left, bounds.bottom - bounds.top,
                           NULL, NULL, wc.hInstance, NULL);
    ok(hwnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (hwnd == NULL)
        goto done;

    dc = GetDC(hwnd);
    ok(dc != NULL, "GetDC failed\n");
    if (dc == NULL)
        goto done;

    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    fmt = ChoosePixelFormat(dc, &pfd);
    ok(fmt != 0 && SetPixelFormat(dc, fmt, &pfd), "SetPixelFormat failed: %lu\n", GetLastError());
    ctx = wglCreateContext(dc);
    ok(ctx != NULL && wglMakeCurrent(dc, ctx), "wglMakeCurrent failed: %lu\n", GetLastError());
    if (ctx == NULL)
        goto done;

    SetCursorPos(GetSystemMetrics(SM_CXSCREEN) - 8, GetSystemMetrics(SM_CYSCREEN) - 8);
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    UpdateWindow(hwnd);
    pump_messages(50);

    verify_phase(hwnd, dc, pDwmFlush, "initial_240x180",
                 p1_top, p1_left, p1_right, p1_bottom, p1_center);

    SetRect(&bounds, 0, 0, 320, 220);
    AdjustWindowRectEx(&bounds, style, FALSE, ex_style);
    ok(SetWindowPos(hwnd, NULL, 0, 0, bounds.right - bounds.left, bounds.bottom - bounds.top,
                    SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE),
       "SetWindowPos resize failed: %lu\n", GetLastError());
    pump_messages(50);

    verify_phase(hwnd, dc, pDwmFlush, "resized_320x220",
                 p2_top, p2_left, p2_right, p2_bottom, p2_center);

    verify_vsync_off_burst(hwnd, dc, pDwmFlush, "vsync_off_burst_320x220",
                           p3_top, p3_left, p3_right, p3_bottom, p3_center);

done:
    wglMakeCurrent(NULL, NULL);
    if (ctx != NULL)
        wglDeleteContext(ctx);
    if (dc != NULL)
        ReleaseDC(hwnd, dc);
    if (hwnd != NULL)
        DestroyWindow(hwnd);
    UnregisterClassW(cls_name, wc.hInstance);
    if (dwmapi != NULL)
        FreeLibrary(dwmapi);
    if (restore_cursor)
        SetCursorPos(saved_cursor.x, saved_cursor.y);
}
