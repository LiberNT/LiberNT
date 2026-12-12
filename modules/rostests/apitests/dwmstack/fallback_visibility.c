/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that a desktop window remains visible when composition is unavailable
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>

#define FALLBACK_X      140
#define FALLBACK_Y      120
#define FALLBACK_WIDTH  180
#define FALLBACK_HEIGHT 120
#define FALLBACK_COLOR  RGB(0, 128, 255)

static const WCHAR FallbackClass[] = L"DwmFallbackVisibility";

static LRESULT CALLBACK
FallbackWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = BeginPaint(Window, &Paint);
        HBRUSH Brush = CreateSolidBrush(FALLBACK_COLOR);

        FillRect(Dc, &Paint.rcPaint, Brush);
        DeleteObject(Brush);
        EndPaint(Window, &Paint);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

START_TEST(fallback_visibility)
{
    WNDCLASSW Class = {0};
    HWND Window;
    RECT Rect;
    POINT Center;
    HDC Screen;
    COLORREF Pixel;
    BOOL CompositionEnabled = FALSE;
    HRESULT Hr;
    HRESULT FlushHr;

    Class.lpfnWndProc = FallbackWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = FallbackClass;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());

    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
                             FallbackClass,
                             L"fallback visibility probe",
                             WS_POPUP,
                             FALLBACK_X,
                             FALLBACK_Y,
                             FALLBACK_WIDTH,
                             FALLBACK_HEIGHT,
                             NULL,
                             NULL,
                             Class.hInstance,
                             NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (Window == NULL)
    {
        UnregisterClassW(FallbackClass, Class.hInstance);
        return;
    }

    ShowWindow(Window, SW_SHOW);
    UpdateWindow(Window);
    FlushHr = DwmFlush();
    Hr = DwmIsCompositionEnabled(&CompositionEnabled);
    ok(SUCCEEDED(Hr), "DwmIsCompositionEnabled failed, hr %#lx\n", Hr);
    trace("DwmIsCompositionEnabled = %d\n", CompositionEnabled);
    if (CompositionEnabled)
        ok(SUCCEEDED(FlushHr), "DwmFlush did not reach a composed frame, hr %#lx\n", FlushHr);
    else
        ok(FlushHr == DWM_E_COMPOSITIONDISABLED, "DwmFlush returned %#lx with composition disabled\n", FlushHr);

    GetClientRect(Window, &Rect);
    Center.x = (Rect.left + Rect.right) / 2;
    Center.y = (Rect.top + Rect.bottom) / 2;
    ClientToScreen(Window, &Center);
    Screen = GetDC(NULL);
    ok(Screen != NULL, "GetDC(NULL) failed\n");
    Pixel = Screen ? GetPixel(Screen, Center.x, Center.y) : CLR_INVALID;
    if (Screen)
        ReleaseDC(NULL, Screen);

    ok(Pixel == FALLBACK_COLOR,
       "desktop window is not on the screen after frame synchronization (composition %d, pixel %#lx, flush %#lx)\n",
       CompositionEnabled,
       Pixel,
       FlushHr);
    trace("desktop window pixel %#lx after frame synchronization (composition %d, flush %#lx)\n",
          Pixel,
          CompositionEnabled,
          FlushHr);

    DestroyWindow(Window);
    UnregisterClassW(FallbackClass, Class.hInstance);
}
