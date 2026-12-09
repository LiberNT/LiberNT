/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the compositor blurs system backdrops and casts window shadows
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>

#define PATTERN_LEFT 120
#define PATTERN_TOP 120
#define PATTERN_WIDTH 512
#define PATTERN_HEIGHT 256
#define EDGE_X (PATTERN_LEFT + PATTERN_WIDTH / 2)

static LRESULT CALLBACK
EffectsWindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_ERASEBKGND)
        return 1;
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        RECT Rect;
        HDC Dc = BeginPaint(Window, &Paint);
        LONG_PTR Mode = GetWindowLongPtrW(Window, GWLP_USERDATA);

        GetClientRect(Window, &Rect);
        if (Mode == 0)
        {
            FillRect(Dc, &Rect, GetStockObject(WHITE_BRUSH));
            Rect.right /= 2;
            FillRect(Dc, &Rect, GetStockObject(BLACK_BRUSH));
        }
        else if (Mode == 1)
        {
            FillRect(Dc, &Rect, GetStockObject(WHITE_BRUSH));
        }
        else
        {
            FillRect(Dc, &Rect, GetStockObject(BLACK_BRUSH));
        }
        EndPaint(Window, &Paint);
        return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static void
Compose(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
    DwmFlush();
    DwmFlush();
}

static BYTE
ScreenRed(LONG X, LONG Y)
{
    HDC Screen = GetDC(NULL);
    COLORREF Color = Screen ? GetPixel(Screen, X, Y) : CLR_INVALID;

    if (Screen)
        ReleaseDC(NULL, Screen);
    ok(Color != CLR_INVALID, "screen pixel (%ld, %ld) cannot be read\n", X, Y);
    return GetRValue(Color);
}

static HWND
CreateEffectsWindow(PCWSTR ClassName, DWORD ExStyle, DWORD Style, LONG Left, LONG Top,
                    LONG Width, LONG Height, HWND Owner, LONG_PTR Mode)
{
    HWND Window = CreateWindowExW(ExStyle, ClassName, L"composition effects", Style,
                                  Left, Top, Width, Height, Owner, NULL, GetModuleHandleW(NULL), NULL);
    BOOL Disabled = TRUE;

    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (Window == NULL)
        return NULL;
    SetWindowLongPtrW(Window, GWLP_USERDATA, Mode);
    ok_hr(DwmSetWindowAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &Disabled, sizeof(Disabled)), S_OK);
    return Window;
}

static void
CheckTransientBackdropBlur(HWND Pattern, HWND Glass)
{
    static const MARGINS SheetOfGlass = {-1, -1, -1, -1};
    DWORD Backdrop = DWMSBT_TRANSIENTWINDOW;
    BYTE Far0, Near0, Near1, Far1;

    ok_hr(DwmExtendFrameIntoClientArea(Glass, &SheetOfGlass), S_OK);
    ok_hr(DwmSetWindowAttribute(Glass, DWMWA_SYSTEMBACKDROP_TYPE, &Backdrop, sizeof(Backdrop)), S_OK);
    ShowWindow(Pattern, SW_SHOWNOACTIVATE);
    ShowWindow(Glass, SW_SHOW);
    SetForegroundWindow(Glass);
    RedrawWindow(Pattern, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    RedrawWindow(Glass, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    Compose();

    Far0 = ScreenRed(EDGE_X - 64, PATTERN_TOP + 128);
    Near0 = ScreenRed(EDGE_X - 4, PATTERN_TOP + 128);
    Near1 = ScreenRed(EDGE_X + 4, PATTERN_TOP + 128);
    Far1 = ScreenRed(EDGE_X + 64, PATTERN_TOP + 128);
    ok(Far0 < Near0 && Near0 < Near1 && Near1 < Far1,
       "transient backdrop does not blur the black/white edge behind it: %u, %u, %u, %u\n",
       Far0, Near0, Near1, Far1);
    ok(Near1 - Near0 < Far1 - Far0,
       "transient backdrop shows the edge behind it unblurred: %u, %u, %u, %u\n",
       Far0, Near0, Near1, Far1);
}

static void
TestTransientBackdropBlur(PCWSTR ClassName)
{
    HWND Pattern, Glass = NULL;

    Pattern = CreateEffectsWindow(ClassName, WS_EX_TOPMOST | WS_EX_TOOLWINDOW, WS_POPUP,
                                  PATTERN_LEFT, PATTERN_TOP, PATTERN_WIDTH, PATTERN_HEIGHT, NULL, 0);
    if (Pattern)
        Glass = CreateEffectsWindow(ClassName, WS_EX_TOPMOST | WS_EX_TOOLWINDOW, WS_POPUP,
                                    EDGE_X - 96, PATTERN_TOP + 64, 192, 128, Pattern, 2);
    if (Glass)
    {
        CheckTransientBackdropBlur(Pattern, Glass);
        DestroyWindow(Glass);
    }
    if (Pattern)
        DestroyWindow(Pattern);
    Compose();
}

static void
CheckActiveWindowShadow(HWND Background, HWND Framed)
{
    RECT Rect;
    BYTE Below, Away;

    ShowWindow(Background, SW_SHOWNOACTIVATE);
    ShowWindow(Framed, SW_SHOW);
    SetForegroundWindow(Framed);
    RedrawWindow(Background, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    RedrawWindow(Framed, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
    Compose();

    ok(GetWindowRect(Framed, &Rect), "GetWindowRect failed: %lu\n", GetLastError());
    ok(Rect.bottom + 64 < PATTERN_TOP + PATTERN_HEIGHT, "window bottom %ld leaves no background below it\n",
       Rect.bottom);
    Below = ScreenRed((Rect.left + Rect.right) / 2, Rect.bottom + 2);
    Away = ScreenRed((Rect.left + Rect.right) / 2, Rect.bottom + 64);
    ok(Away >= 247, "background 64 pixels below the window is %u, expected white\n", Away);
    ok(Below + 8 < Away, "active window casts no shadow below its frame: %u, background %u\n", Below, Away);
}

static void
TestActiveWindowShadow(PCWSTR ClassName)
{
    HWND Background, Framed = NULL;

    Background = CreateEffectsWindow(ClassName, WS_EX_TOPMOST | WS_EX_TOOLWINDOW, WS_POPUP,
                                     PATTERN_LEFT, PATTERN_TOP, PATTERN_WIDTH, PATTERN_HEIGHT, NULL, 1);
    if (Background)
        Framed = CreateEffectsWindow(ClassName, WS_EX_TOPMOST, WS_OVERLAPPEDWINDOW,
                                     PATTERN_LEFT + 128, PATTERN_TOP + 32, 256, 128, NULL, 1);
    if (Framed)
    {
        CheckActiveWindowShadow(Background, Framed);
        DestroyWindow(Framed);
    }
    if (Background)
        DestroyWindow(Background);
    Compose();
}

START_TEST(composition_effects)
{
    static const WCHAR ClassName[] = L"DwmStackCompositionEffects";
    WNDCLASSW Class = {0};
    BOOL Enabled = FALSE;

    SetProcessDPIAware();
    if (FAILED(DwmIsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("desktop composition is not enabled\n");
        return;
    }
    Class.lpfnWndProc = EffectsWindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (PCWSTR)IDC_ARROW);
    Class.lpszClassName = ClassName;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    TestTransientBackdropBlur(ClassName);
    TestActiveWindowShadow(ClassName);

    UnregisterClassW(ClassName, Class.hInstance);
}
