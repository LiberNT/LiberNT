/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the compositor blurs system backdrops and casts window shadows
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <libernt/dwmframe.h>

#define PATTERN_LEFT 120
#define PATTERN_TOP 120
#define PATTERN_WIDTH 512
#define PATTERN_HEIGHT 256
#define EDGE_X (PATTERN_LEFT + PATTERN_WIDTH / 2)
#define PERSONALIZE_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"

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
        else if (Mode == 3)
        {
            HBRUSH Brush = CreateSolidBrush(RGB(255, 0, 0));

            FillRect(Dc, &Rect, Brush);
            DeleteObject(Brush);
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

static LRESULT CALLBACK
OwnCaptionWindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_NCCALCSIZE && WParam)
    {
        NCCALCSIZE_PARAMS *Params = (NCCALCSIZE_PARAMS *)LParam;
        LONG Top = Params->rgrc[0].top;
        LRESULT Result = DefWindowProcW(Window, Message, WParam, LParam);

        Params->rgrc[0].top = Top;
        return Result;
    }
    return EffectsWindowProc(Window, Message, WParam, LParam);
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

/* A style of the theme engine can replace the system material and the frame of a window with its own */
static BOOL
ThemeDrawsMaterial(HWND Window)
{
    if (GetPropW(Window, DWM_PROP_BACKDROP_GLASS) == NULL)
        return FALSE;
    skip("The active theme puts its own glass on the frame\n");
    return TRUE;
}

static void
ReadScreenColor(LONG X, LONG Y, BYTE Rgb[3])
{
    HDC Screen = GetDC(NULL);
    COLORREF Color = Screen ? GetPixel(Screen, X, Y) : CLR_INVALID;

    if (Screen)
        ReleaseDC(NULL, Screen);
    ok(Color != CLR_INVALID, "screen pixel (%ld, %ld) cannot be read\n", X, Y);
    Rgb[0] = GetRValue(Color);
    Rgb[1] = GetGValue(Color);
    Rgb[2] = GetBValue(Color);
}

static BOOL
ReadTransparency(DWORD *Value)
{
    DWORD Size = sizeof(*Value);

    return RegGetValueW(HKEY_CURRENT_USER, PERSONALIZE_KEY, L"EnableTransparency",
                        RRF_RT_REG_DWORD, NULL, Value, &Size) == ERROR_SUCCESS;
}

static void
WriteTransparency(BOOL Present, DWORD Value)
{
    DWORD_PTR Reply;

    if (Present)
        ok_long(RegSetKeyValueW(HKEY_CURRENT_USER, PERSONALIZE_KEY, L"EnableTransparency",
                                REG_DWORD, &Value, sizeof(Value)), ERROR_SUCCESS);
    else
        RegDeleteKeyValueW(HKEY_CURRENT_USER, PERSONALIZE_KEY, L"EnableTransparency");
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet",
                        SMTO_ABORTIFHUNG, 5000, &Reply);
    Compose();
}

static void
CheckMaterialResizeBorder(HWND Lower, HWND Framed)
{
    static const MARGINS SheetOfGlass = {-1, -1, -1, -1};
    DWORD Backdrop = DWMSBT_MAINWINDOW;
    RECT Window;
    POINT Origin = {0, 0};
    LONG Y;
    BYTE Border[3], Upper[3], Below[3], Material[3], SolidBorder[3], Solid[3];
    DWORD Saved = 1;
    BOOL Present = ReadTransparency(&Saved);

    ok_hr(DwmExtendFrameIntoClientArea(Framed, &SheetOfGlass), S_OK);
    ok_hr(DwmSetWindowAttribute(Framed, DWMWA_SYSTEMBACKDROP_TYPE, &Backdrop, sizeof(Backdrop)), S_OK);
    SetWindowPos(Framed, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    ShowWindow(Lower, SW_SHOWNOACTIVATE);
    ShowWindow(Framed, SW_SHOW);
    SetForegroundWindow(Framed);
    RedrawWindow(Lower, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    RedrawWindow(Framed, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
    Compose();
    if (ThemeDrawsMaterial(Framed))
        return;

    ok(GetWindowRect(Framed, &Window), "GetWindowRect failed: %lu\n", GetLastError());
    ClientToScreen(Framed, &Origin);
    ok(Origin.y == Window.top, "client starts at %ld, window at %ld\n", Origin.y, Window.top);
    ok(Origin.x - Window.left >= 4, "window has a %ld pixel left frame\n", Origin.x - Window.left);
    Y = (Window.top + Window.bottom) / 2;
    ReadScreenColor(Window.left + 2, Y, Border);
    ReadScreenColor((Window.left + Window.right) / 2, Y, Material);
    ReadScreenColor(Window.left + 2, (Window.top + Y) / 2, Upper);
    ReadScreenColor(Window.left + 2, (Window.bottom + Y) / 2, Below);
    ok(abs(Border[0] - Upper[0]) <= 2 && abs(Border[1] - Upper[1]) <= 2 && abs(Border[2] - Upper[2]) <= 2 &&
           abs(Border[0] - Below[0]) <= 2 && abs(Border[1] - Below[1]) <= 2 && abs(Border[2] - Below[2]) <= 2,
       "resize border is not one solid frame color: %u, %u, %u over %u, %u, %u over %u, %u, %u\n", Upper[0], Upper[1],
       Upper[2], Border[0], Border[1], Border[2], Below[0], Below[1], Below[2]);

    /* A frame color can be close to the material: without transparency effects the material turns solid and the border stays */
    WriteTransparency(TRUE, 0);
    ReadScreenColor(Window.left + 2, Y, SolidBorder);
    ReadScreenColor((Window.left + Window.right) / 2, Y, Solid);
    WriteTransparency(Present, Saved);
    ok(abs(Material[0] - Solid[0]) > 4 || abs(Material[1] - Solid[1]) > 4 || abs(Material[2] - Solid[2]) > 4,
       "the material %u, %u, %u does not turn solid without transparency effects: %u, %u, %u\n",
       Material[0], Material[1], Material[2], Solid[0], Solid[1], Solid[2]);
    ok(abs(Border[0] - SolidBorder[0]) <= 2 && abs(Border[1] - SolidBorder[1]) <= 2 && abs(Border[2] - SolidBorder[2]) <= 2,
       "resize border follows the backdrop material: %u, %u, %u, without transparency effects %u, %u, %u\n",
       Border[0], Border[1], Border[2], SolidBorder[0], SolidBorder[1], SolidBorder[2]);
}

static void
TestMaterialResizeBorder(PCWSTR ClassName, PCWSTR FramedClassName)
{
    HWND Lower, Framed = NULL;

    Lower = CreateEffectsWindow(ClassName, WS_EX_TOPMOST | WS_EX_TOOLWINDOW, WS_POPUP,
                                PATTERN_LEFT, PATTERN_TOP, PATTERN_WIDTH, PATTERN_HEIGHT, NULL, 3);
    if (Lower)
        Framed = CreateEffectsWindow(FramedClassName, WS_EX_TOPMOST, WS_OVERLAPPEDWINDOW,
                                     PATTERN_LEFT + 96, PATTERN_TOP + 48, 288, 160, NULL, 2);
    if (Framed)
    {
        CheckMaterialResizeBorder(Lower, Framed);
        DestroyWindow(Framed);
    }
    if (Lower)
        DestroyWindow(Lower);
    Compose();
}

static void
CheckThemeGlassBorder(HWND Lower, HWND Framed)
{
    static const MARGINS TopOnly = {0, 0, 40, 0};
    RECT Window;
    LONG Y;
    BYTE OverRed[3], OverWhite[3];

    ok_hr(DwmExtendFrameIntoClientArea(Framed, &TopOnly), S_OK);
    SetWindowPos(Framed, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    ShowWindow(Lower, SW_SHOWNOACTIVATE);
    ShowWindow(Framed, SW_SHOW);
    SetForegroundWindow(Framed);
    RedrawWindow(Lower, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    RedrawWindow(Framed, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
    Compose();
    if (GetPropW(Framed, DWM_PROP_UXTHEME_BACKDROP_TYPE) != (HANDLE)(ULONG_PTR)DWM_BACKDROP_TRANSIENT)
    {
        skip("The active theme does not make its frames of glass\n");
        return;
    }

    ok(GetWindowRect(Framed, &Window), "GetWindowRect failed: %lu\n", GetLastError());
    Y = (Window.top + Window.bottom) / 2;
    ReadScreenColor(Window.left + 4, Y, OverRed);
    SetWindowLongPtrW(Lower, GWLP_USERDATA, 1);
    RedrawWindow(Lower, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    Compose();
    ReadScreenColor(Window.left + 4, Y, OverWhite);
    ok(OverWhite[1] > OverRed[1] + 4 && OverWhite[2] > OverRed[2] + 4,
       "the glass border of an own-caption window is %u, %u, %u over red and %u, %u, %u over white\n",
       OverRed[0], OverRed[1], OverRed[2], OverWhite[0], OverWhite[1], OverWhite[2]);
}

static void
TestThemeGlassBorder(PCWSTR ClassName, PCWSTR FramedClassName)
{
    HWND Lower, Framed = NULL;

    Lower = CreateEffectsWindow(ClassName, WS_EX_TOPMOST | WS_EX_TOOLWINDOW, WS_POPUP,
                                PATTERN_LEFT, PATTERN_TOP, PATTERN_WIDTH, PATTERN_HEIGHT, NULL, 3);
    if (Lower)
        Framed = CreateEffectsWindow(FramedClassName, WS_EX_TOPMOST, WS_OVERLAPPEDWINDOW,
                                     PATTERN_LEFT + 96, PATTERN_TOP + 48, 288, 160, NULL, 2);
    if (Framed)
    {
        CheckThemeGlassBorder(Lower, Framed);
        DestroyWindow(Framed);
    }
    if (Lower)
        DestroyWindow(Lower);
    Compose();
}

static BOOL
NeutralColor(const BYTE Rgb[3])
{
    return abs(Rgb[0] - Rgb[2]) <= 4 && abs(Rgb[1] - Rgb[2]) <= 4;
}

static void
CheckMaterialTransparencyOff(HWND Framed)
{
    static const MARGINS SheetOfGlass = {-1, -1, -1, -1};
    DWORD Backdrop = DWMSBT_MAINWINDOW, Saved = 1;
    BOOL Present = ReadTransparency(&Saved);
    RECT Window;
    LONG X, Y;
    BYTE On[3], Off[3];

    ok_hr(DwmExtendFrameIntoClientArea(Framed, &SheetOfGlass), S_OK);
    ok_hr(DwmSetWindowAttribute(Framed, DWMWA_SYSTEMBACKDROP_TYPE, &Backdrop, sizeof(Backdrop)), S_OK);
    ShowWindow(Framed, SW_SHOW);
    SetForegroundWindow(Framed);
    RedrawWindow(Framed, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
    if (ThemeDrawsMaterial(Framed))
        return;
    WriteTransparency(TRUE, 1);

    ok(GetWindowRect(Framed, &Window), "GetWindowRect failed: %lu\n", GetLastError());
    X = (Window.left + Window.right) / 2;
    Y = (Window.top + Window.bottom) / 2;
    ReadScreenColor(X, Y, On);
    ok(!NeutralColor(On), "material with transparency effects on shows the solid %u, %u, %u\n",
       On[0], On[1], On[2]);

    WriteTransparency(TRUE, 0);
    ReadScreenColor(X, Y, Off);
    ok(NeutralColor(Off), "material with transparency effects off shows %u, %u, %u\n",
       Off[0], Off[1], Off[2]);

    WriteTransparency(Present, Saved);
}

static void
CheckDarkMicaTint(HWND Framed)
{
    static const MARGINS SheetOfGlass = {-1, -1, -1, -1};
    DWORD Backdrop = DWMSBT_MAINWINDOW;
    BOOL Dark = TRUE;
    RECT Window;
    BYTE Mica[3];
    LONG Luma;

    ok_hr(DwmSetWindowAttribute(Framed, DWMWA_USE_IMMERSIVE_DARK_MODE, &Dark, sizeof(Dark)), S_OK);
    ok_hr(DwmExtendFrameIntoClientArea(Framed, &SheetOfGlass), S_OK);
    ok_hr(DwmSetWindowAttribute(Framed, DWMWA_SYSTEMBACKDROP_TYPE, &Backdrop, sizeof(Backdrop)), S_OK);
    ShowWindow(Framed, SW_SHOW);
    SetForegroundWindow(Framed);
    RedrawWindow(Framed, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
    Compose();
    if (ThemeDrawsMaterial(Framed))
        return;

    ok(GetWindowRect(Framed, &Window), "GetWindowRect failed: %lu\n", GetLastError());
    ReadScreenColor((Window.left + Window.right) / 2, (Window.top + Window.bottom) / 2, Mica);
    Luma = (30 * Mica[0] + 59 * Mica[1] + 11 * Mica[2] + 50) / 100;
    ok(Mica[0] >= 25 && Mica[1] >= 25 && Mica[2] >= 25,
       "dark Mica lets more than a fifth of the wallpaper through: %u, %u, %u\n", Mica[0], Mica[1], Mica[2]);
    ok(Luma >= 29 && Luma <= 35, "dark Mica luminosity is %ld: %u, %u, %u\n", Luma, Mica[0], Mica[1], Mica[2]);
}

static void
TestDarkMicaTint(PCWSTR FramedClassName)
{
    HWND Framed = CreateEffectsWindow(FramedClassName, WS_EX_TOPMOST, WS_OVERLAPPEDWINDOW,
                                      PATTERN_LEFT + 96, PATTERN_TOP + 48, 288, 160, NULL, 2);

    if (Framed)
    {
        CheckDarkMicaTint(Framed);
        DestroyWindow(Framed);
    }
    Compose();
}

static void
TestMaterialTransparencyOff(PCWSTR FramedClassName)
{
    HWND Framed = CreateEffectsWindow(FramedClassName, WS_EX_TOPMOST, WS_OVERLAPPEDWINDOW,
                                      PATTERN_LEFT + 96, PATTERN_TOP + 48, 288, 160, NULL, 2);

    if (Framed)
    {
        CheckMaterialTransparencyOff(Framed);
        DestroyWindow(Framed);
    }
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
    if (GetPropW(Framed, DWM_PROP_RESIZE_ONLY_FRAME) == NULL)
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
    static const WCHAR FramedClassName[] = L"DwmStackCompositionOwnCaption";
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

    Class.lpfnWndProc = OwnCaptionWindowProc;
    Class.lpszClassName = FramedClassName;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());
    TestMaterialResizeBorder(ClassName, FramedClassName);
    TestThemeGlassBorder(ClassName, FramedClassName);
    TestMaterialTransparencyOff(FramedClassName);
    TestDarkMicaTint(FramedClassName);
    UnregisterClassW(FramedClassName, Class.hInstance);

    UnregisterClassW(ClassName, Class.hInstance);
}
