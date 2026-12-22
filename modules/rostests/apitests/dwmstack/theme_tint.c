/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a theme glass tints with its colorization while the window paints its backdrop key
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <libernt/dwmframe.h>

typedef HRESULT (WINAPI *PFN_DWM_FLUSH)(VOID);
typedef HRESULT (WINAPI *PFN_DWM_IS_COMPOSITION_ENABLED)(BOOL *);

#define TINT_KEY    RGB(200, 210, 220)
#define TINT_COLOR  RGB(40, 120, 230)
#define TINT_BACK   RGB(120, 120, 120)
#define TINT_ALPHA  160
#define TINT_GLOW   RGB(40, 80, 120)

static LRESULT CALLBACK
TintWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = BeginPaint(Window, &Paint);
        HBRUSH Brush = CreateSolidBrush((COLORREF)GetWindowLongPtrW(Window, GWLP_USERDATA));

        FillRect(Dc, &Paint.rcPaint, Brush);
        DeleteObject(Brush);
        EndPaint(Window, &Paint);
        return 0;
    }
    if (Message == WM_ERASEBKGND)
        return 1;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static BYTE
TintExpected(BYTE Tint, BYTE Back)
{
    return (BYTE)((Tint * TINT_ALPHA + Back * (255 - TINT_ALPHA) + 127) / 255);
}

static BYTE
GlowExpected(BYTE Back, BYTE Glow)
{
    return (BYTE)((Back * 127.5 + Back * Glow) / 255.0 + 0.5);
}

START_TEST(theme_tint)
{
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    PFN_DWM_IS_COMPOSITION_ENABLED IsCompositionEnabled =
        DwmApi ? (PFN_DWM_IS_COMPOSITION_ENABLED)GetProcAddress(DwmApi, "DwmIsCompositionEnabled") : NULL;
    PFN_DWM_FLUSH Flush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    WNDCLASSW Class = { 0 };
    BOOL Enabled = FALSE;
    HWND Back = NULL, Glass = NULL;
    COLORREF Seen, Want;
    HDC Screen;

    if (!IsCompositionEnabled || !Flush || FAILED(IsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return;
    }
    Class.lpfnWndProc = TintWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmThemeTint";
    RegisterClassW(&Class);
    Back = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmThemeTint", L"", WS_POPUP, 250, 250, 300, 200, NULL,
                           NULL, Class.hInstance, NULL);
    Glass = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmThemeTint", L"", WS_POPUP, 300, 300, 200, 100, NULL,
                            NULL, Class.hInstance, NULL);
    ok(Back && Glass, "Creating the windows failed\n");
    if (!Back || !Glass)
        goto Cleanup;
    SetWindowLongPtrW(Back, GWLP_USERDATA, (LONG_PTR)TINT_BACK);
    SetWindowLongPtrW(Glass, GWLP_USERDATA, (LONG_PTR)TINT_KEY);
    ok(SetPropW(Glass, DWM_PROP_SYSTEM_BACKDROP_TYPE, (HANDLE)(ULONG_PTR)DWM_BACKDROP_TRANSIENT) &&
           SetPropW(Glass, DWM_PROP_BACKDROP_REGION, (HANDLE)(ULONG_PTR)DWM_BACKDROP_REGION_WINDOW) &&
           SetPropW(Glass, DWM_PROP_BACKDROP_COLOR, (HANDLE)(ULONG_PTR)(TINT_KEY + 1)) &&
           SetPropW(Glass, DWM_PROP_BACKDROP_COLORIZATION, (HANDLE)(ULONG_PTR)(TINT_COLOR + 1)) &&
           SetPropW(Glass, DWM_PROP_BACKDROP_OPACITY, (HANDLE)(ULONG_PTR)(TINT_ALPHA + 1)) &&
           SetPropW(Glass, DWM_PROP_BACKDROP_GLASS, (HANDLE)(ULONG_PTR)DWM_BACKDROP_GLASS(0, 100)),
       "The theme glass props could not be set\n");
    ShowWindow(Back, SW_SHOWNOACTIVATE);
    UpdateWindow(Back);
    ShowWindow(Glass, SW_SHOWNOACTIVATE);
    UpdateWindow(Glass);
    GdiFlush();
    ok(Flush() == S_OK, "DwmFlush failed\n");

    Screen = GetDC(NULL);
    Seen = GetPixel(Screen, 400, 350);
    ReleaseDC(NULL, Screen);
    Want = RGB(TintExpected(GetRValue(TINT_COLOR), GetRValue(TINT_BACK)),
               TintExpected(GetGValue(TINT_COLOR), GetGValue(TINT_BACK)),
               TintExpected(GetBValue(TINT_COLOR), GetBValue(TINT_BACK)));
    ok(abs(GetRValue(Seen) - GetRValue(Want)) <= 1 && abs(GetGValue(Seen) - GetGValue(Want)) <= 1 &&
           abs(GetBValue(Seen) - GetBValue(Want)) <= 1,
       "A theme glass painting its key 0x%06lx with colorization 0x%06lx at opacity %u shows 0x%06lx instead of "
       "0x%06lx\n", (ULONG)TINT_KEY, (ULONG)TINT_COLOR, TINT_ALPHA, Seen, Want);

    ok(SetPropW(Glass, DWM_PROP_BACKDROP_COLORIZATION, (HANDLE)(ULONG_PTR)(TINT_GLOW + 1)) &&
           SetPropW(Glass, DWM_PROP_BACKDROP_OPACITY, (HANDLE)(ULONG_PTR)1) &&
           SetPropW(Glass, DWM_PROP_BACKDROP_GLASS,
                    (HANDLE)(ULONG_PTR)(DWM_BACKDROP_GLASS(0, 50) | DWM_BACKDROP_GLASS_GLOW)),
       "The glow glass props could not be set\n");
    SetWindowPos(Glass, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    RedrawWindow(Glass, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    GdiFlush();
    ok(Flush() == S_OK, "DwmFlush failed\n");
    Screen = GetDC(NULL);
    Seen = GetPixel(Screen, 400, 350);
    ReleaseDC(NULL, Screen);
    Want = RGB(GlowExpected(GetRValue(TINT_BACK), GetRValue(TINT_GLOW)),
               GlowExpected(GetGValue(TINT_BACK), GetGValue(TINT_GLOW)),
               GlowExpected(GetBValue(TINT_BACK), GetBValue(TINT_GLOW)));
    ok(abs(GetRValue(Seen) - GetRValue(Want)) <= 1 && abs(GetGValue(Seen) - GetGValue(Want)) <= 1 &&
           abs(GetBValue(Seen) - GetBValue(Want)) <= 1,
       "A glass glowing in 0x%06lx shows 0x%06lx instead of 0x%06lx\n", (ULONG)TINT_GLOW, Seen, Want);

Cleanup:
    if (Glass)
        DestroyWindow(Glass);
    if (Back)
        DestroyWindow(Back);
    UnregisterClassW(L"DwmThemeTint", GetModuleHandleW(NULL));
}
