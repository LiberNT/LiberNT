/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A window that draws its own caption gets the decoration's caption buttons where its title bar would put them
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <libernt/dwmframe.h>
#include <libernt/lnttheme.h>

typedef HRESULT(WINAPI *PFN_APPLY)(PCWSTR);
typedef HRESULT(WINAPI *PFN_FLUSH)(VOID);
typedef HRESULT(WINAPI *PFN_CLEAR)(VOID);

#define DIP(x) MulDiv((x), (int)Dpi, 96)

static LRESULT CALLBACK
ClientCaptionProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    LRESULT Result = 0;

    if (DwmDefWindowProc(Window, Message, WParam, LParam, &Result))
        return Result;
    if (Message == WM_CREATE)
    {
        MARGINS Margins = { 0, 0, 48, 0 };

        DwmExtendFrameIntoClientArea(Window, &Margins);
        return 0;
    }
    if (Message == WM_NCCALCSIZE && WParam)
    {
        NCCALCSIZE_PARAMS *Params = (NCCALCSIZE_PARAMS *)LParam;
        LONG Top = Params->rgrc[0].top;

        DefWindowProcW(Window, Message, WParam, LParam);
        Params->rgrc[0].top = Top;
        if (IsZoomed(Window))
            Params->rgrc[0].top += GetSystemMetrics(SM_CYSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
        return 0;
    }
    if (Message == WM_ERASEBKGND)
    {
        RECT Client;
        HBRUSH Brush = CreateSolidBrush(RGB(238, 244, 252));

        GetClientRect(Window, &Client);
        FillRect((HDC)WParam, &Client, Brush);
        Client.bottom = 48;
        FillRect((HDC)WParam, &Client, GetStockObject(BLACK_BRUSH));
        DeleteObject(Brush);
        return 1;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static BOOL
ReadBounds(HWND Window, RECT *Bounds)
{
    SetRectEmpty(Bounds);
    return SUCCEEDED(DwmGetWindowAttribute(Window, DWMWA_CAPTION_BUTTON_BOUNDS, Bounds, sizeof(*Bounds)));
}

START_TEST(ClientCaptionButtons)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    WNDCLASSW Class = { 0 };
    WINDOWINFO Info = { sizeof(Info) };
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    BOOL NoTransition = TRUE;
    RECT Shown, Relaid, Themed;
    HWND Window;
    UINT Dpi;

    if (!IsThemeActive() || !pApply || !pClear)
    {
        skip("Visual styles or the theme engine are not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpfnWndProc = ClientCaptionProc;
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = L"LiberNTClientCaptionButtons";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"Client caption", WS_OVERLAPPEDWINDOW, 100, 80, 600,
                             400, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "The window could not be created: %lu\n", GetLastError());
    if (!Window)
        goto Done;
    SetWindowPos(Window, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    DwmSetWindowAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransition, sizeof(NoTransition));
    ShowWindow(Window, SW_SHOW);
    UpdateWindow(Window);
    Dpi = GetDpiForWindow(Window);
    GetWindowInfo(Window, &Info);
    ok(Info.rcClient.top == Info.rcWindow.top, "The client starts %ld below the window top instead of at it\n",
       Info.rcClient.top - Info.rcWindow.top);
    ok(ReadBounds(Window, &Shown), "The caption button bounds could not be read\n");
    ok(Shown.top == DIP(8) && Shown.bottom == DIP(8) + DIP(32),
       "The caption buttons span y %ld to %ld instead of 8 to 40 in the 48 pixel chrome bar\n", Shown.top, Shown.bottom);
    ok(Shown.right == Info.rcWindow.right - Info.rcWindow.left - (LONG)Info.cxWindowBorders - DIP(8),
       "The caption buttons end at x %ld instead of 8 inside the visible right edge at %ld\n", Shown.right,
       Info.rcWindow.right - Info.rcWindow.left - (LONG)Info.cxWindowBorders);
    ok(Shown.right - Shown.left == 3 * DIP(40) + 2 * DIP(2),
       "The caption buttons are %ld wide instead of three 40 pixel buttons 2 apart\n", Shown.right - Shown.left);

    {
        PFN_FLUSH pFlush = (PFN_FLUSH)GetProcAddress(GetModuleHandleW(L"dwmapi.dll"), "DwmFlush");
        LONG X, Y, First = -1, Last = -1;
        HDC Screen;
        COLORREF Back;

        if (pFlush)
        {
            pFlush();
            pFlush();
        }
        Screen = GetDC(NULL);
        Back = GetPixel(Screen, Info.rcWindow.left + Shown.right - DIP(3), Info.rcWindow.top + Shown.top + DIP(3));
        for (Y = Info.rcWindow.top + Shown.top; Y < Info.rcWindow.top + DIP(48); Y++)
        {
            for (X = Info.rcWindow.left + Shown.right - DIP(30); X < Info.rcWindow.left + Shown.right - DIP(10); X++)
            {
                COLORREF Color = GetPixel(Screen, X, Y);

                if (abs(GetRValue(Color) - GetRValue(Back)) + abs(GetGValue(Color) - GetGValue(Back)) +
                        abs(GetBValue(Color) - GetBValue(Back)) > 120)
                {
                    if (First < 0)
                        First = Y - Info.rcWindow.top;
                    Last = Y - Info.rcWindow.top;
                }
            }
        }
        ok(First >= 0 && abs((First + Last) - 2 * DIP(24)) <= 2,
           "The close glyph is drawn from y %ld to %ld instead of centred at 24\n", First, Last);
        ok(Last - First + 1 == DIP(12), "The close glyph is %ld pixels tall instead of the unscaled 12 of Dismiss16Regular\n",
           Last - First + 1);
        {
            LONG Left = MAXLONG, Right = -1, Top = MAXLONG, Bottom = -1;
            LONG From = Info.rcWindow.left + Shown.left + DIP(40) + DIP(2);

            for (Y = Info.rcWindow.top + Shown.top; Y < Info.rcWindow.top + Shown.bottom; Y++)
            {
                for (X = From; X < From + DIP(40); X++)
                {
                    COLORREF Color = GetPixel(Screen, X, Y);

                    if (abs(GetRValue(Color) - GetRValue(Back)) + abs(GetGValue(Color) - GetGValue(Back)) +
                            abs(GetBValue(Color) - GetBValue(Back)) > 120)
                    {
                        Left = min(Left, X);
                        Right = max(Right, X);
                        Top = min(Top, Y);
                        Bottom = max(Bottom, Y);
                    }
                }
            }
            ok(Right - Left + 1 == DIP(12) && Bottom - Top + 1 == DIP(12),
               "The maximize glyph is %ldx%ld instead of the spec's 12 pixel Square16Regular\n", Right - Left + 1,
               Bottom - Top + 1);
        }
        ReleaseDC(NULL, Screen);
    }

    SetWindowPos(Window, NULL, 0, 0, 640, 420, SWP_NOMOVE | SWP_NOZORDER | SWP_FRAMECHANGED);
    SetWindowPos(Window, NULL, 0, 0, 600, 400, SWP_NOMOVE | SWP_NOZORDER | SWP_FRAMECHANGED);
    RedrawWindow(Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
    ReadBounds(Window, &Relaid);
    ok(EqualRect(&Relaid, &Shown), "After a relayout the caption buttons moved from %ld,%ld to %ld,%ld\n", Shown.left,
       Shown.top, Relaid.left, Relaid.top);
    SendMessageW(Window, WM_THEMECHANGED, 0, 0);
    RedrawWindow(Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
    ReadBounds(Window, &Themed);
    ok(EqualRect(&Themed, &Shown), "After a theme change the caption buttons moved from %ld,%ld to %ld,%ld\n",
       Shown.left, Shown.top, Themed.left, Themed.top);
    {
        MONITORINFO Monitor = { sizeof(Monitor) };
        RECT Zoomed;
        LONG Overhang;

        ShowWindow(Window, SW_MAXIMIZE);
        RedrawWindow(Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
        GetWindowInfo(Window, &Info);
        GetMonitorInfoW(MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST), &Monitor);
        Overhang = Monitor.rcWork.top - Info.rcWindow.top;
        ReadBounds(Window, &Zoomed);
        ok(Zoomed.top == Overhang + DIP(8) && Zoomed.bottom == Overhang + DIP(40) &&
               Zoomed.right - Zoomed.left == 3 * DIP(40) + 2 * DIP(2),
           "Maximized, the caption buttons span y %ld to %ld and are %ld wide instead of 8 to 40 below the visible top "
           "at %ld\n",
           Zoomed.top, Zoomed.bottom, Zoomed.right - Zoomed.left, Overhang);
    }
    DestroyWindow(Window);

Done:
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
}

static LRESULT CALLBACK
CaptionTitleProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_ERASEBKGND)
    {
        RECT Client;

        GetClientRect(Window, &Client);
        FillRect((HDC)WParam, &Client, GetStockObject(WHITE_BRUSH));
        return 1;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static HICON
SolidIcon(INT Size)
{
    static const BYTE Mask[32 * 4] = { 0 };
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), Size, -Size, 1, 32, BI_RGB } };
    ICONINFO Icon = { TRUE };
    DWORD *Bits = NULL;
    HICON Result;

    if (Size > 32)
        return NULL;
    Icon.hbmColor = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    Icon.hbmMask = CreateBitmap(Size, Size, 1, 1, Mask);
    if (!Icon.hbmColor || !Icon.hbmMask || !Bits)
        return NULL;
    for (INT i = 0; i < Size * Size; i++)
        Bits[i] = 0xFFFF0000;
    Result = CreateIconIndirect(&Icon);
    DeleteObject(Icon.hbmColor);
    DeleteObject(Icon.hbmMask);
    return Result;
}

static COLORREF
StrongestInk(const DWORD *Bits, LONG Width, LONG Height, COLORREF *Back)
{
    COLORREF Ink;
    LONG Best = -1;

    *Back = RGB((Bits[0] >> 16) & 0xFF, (Bits[0] >> 8) & 0xFF, Bits[0] & 0xFF);
    Ink = *Back;
    for (LONG i = 0; i < Width * Height; i++)
    {
        COLORREF Color = RGB((Bits[i] >> 16) & 0xFF, (Bits[i] >> 8) & 0xFF, Bits[i] & 0xFF);
        LONG Contrast = abs(GetRValue(Color) - GetRValue(*Back)) + abs(GetGValue(Color) - GetGValue(*Back)) +
                        abs(GetBValue(Color) - GetBValue(*Back));

        if (Contrast > Best)
        {
            Best = Contrast;
            Ink = Color;
        }
    }
    return Ink;
}

static VOID
CheckDecorationClose(HWND Window)
{
    TITLEBARINFOEX Bar = { sizeof(Bar) };
    BITMAPINFO Format = { { sizeof(BITMAPINFOHEADER) } };
    RECT Button, Part;
    LONG Width, Height;
    DWORD *Bits = NULL;
    COLORREF Back, Screen, Drawn;
    HBITMAP Bitmap;
    HTHEME Theme;
    HGDIOBJ Old;
    HDC Desktop, Memory;
    HBRUSH Fill;

    SendMessageW(Window, WM_GETTITLEBARINFOEX, 0, (LPARAM)&Bar);
    Button = Bar.rgrect[5];
    Width = Button.right - Button.left;
    Height = Button.bottom - Button.top;
    ok(Width > 0 && Height > 0, "The close button has no rectangle\n");
    if (Width <= 0 || Height <= 0)
        return;
    Format.bmiHeader.biWidth = Width;
    Format.bmiHeader.biHeight = -Height;
    Format.bmiHeader.biPlanes = 1;
    Format.bmiHeader.biBitCount = 32;
    Desktop = GetDC(NULL);
    Memory = CreateCompatibleDC(Desktop);
    Bitmap = CreateDIBSection(Desktop, &Format, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    Old = SelectObject(Memory, Bitmap);
    BitBlt(Memory, 0, 0, Width, Height, Desktop, Button.left, Button.top, SRCCOPY);
    GdiFlush();
    Screen = StrongestInk(Bits, Width, Height, &Back);
    Theme = OpenThemeDataEx(Window, L"WINDOW", OTD_NONCLIENT);
    SetRect(&Part, 0, 0, Width, Height);
    Fill = CreateSolidBrush(Back);
    FillRect(Memory, &Part, Fill);
    DeleteObject(Fill);
    ok(Theme && SUCCEEDED(DrawThemeBackground(Theme, Memory, WP_CLOSEBUTTON,
                                              GetForegroundWindow() == Window ? CBS_NORMAL : 5, &Part, NULL)),
       "The decoration's close button could not be drawn\n");
    GdiFlush();
    Drawn = StrongestInk(Bits, Width, Height, &Back);
    if (Theme)
        CloseThemeData(Theme);
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Desktop);
    ok(abs(GetRValue(Screen) - GetRValue(Drawn)) <= 2 && abs(GetGValue(Screen) - GetGValue(Drawn)) <= 2 &&
           abs(GetBValue(Screen) - GetBValue(Drawn)) <= 2,
       "The Earzu frame's close glyph is inked 0x%06lx instead of the decoration's 0x%06lx\n", Screen, Drawn);
}

START_TEST(CaptionTitle)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    PFN_FLUSH pFlush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    WNDCLASSW Class = { 0 };
    WINDOWINFO Info = { sizeof(Info) };
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    LONG Left = MAXLONG, Top = MAXLONG, Right = -1, Bottom = -1, X, Y, Gap = 0, Title = 0, OriginX, OriginY;
    HICON Icon;
    HWND Window;
    HDC Screen;
    UINT Dpi;

    if (!IsThemeActive() || !pApply || !pClear || !pFlush)
    {
        skip("Visual styles, DWM or the theme engine are not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    Icon = SolidIcon(16);
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpfnWndProc = CaptionTitleProc;
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = L"LiberNTCaptionTitle";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"MMMM", WS_OVERLAPPEDWINDOW, 100, 80, 600, 400, NULL,
                             NULL, Class.hInstance, NULL);
    ok(Window != NULL && Icon != NULL, "The window or its icon could not be created: %lu\n", GetLastError());
    if (!Window || !Icon)
        goto Done;
    SendMessageW(Window, WM_SETICON, ICON_SMALL, (LPARAM)Icon);
    SendMessageW(Window, WM_SETICON, ICON_BIG, (LPARAM)Icon);
    ShowWindow(Window, SW_SHOW);
    UpdateWindow(Window);
    RedrawWindow(Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
    Dpi = GetDpiForWindow(Window);
    GetWindowInfo(Window, &Info);
    pFlush();
    pFlush();
    OriginX = Info.rcWindow.left + (LONG)Info.cxWindowBorders;
    OriginY = Info.rcWindow.top + (LONG)Info.cyWindowBorders;
    Screen = GetDC(NULL);
    for (Y = 0; Y < DIP(40); Y++)
    {
        for (X = 0; X < DIP(80); X++)
        {
            COLORREF Color = GetPixel(Screen, OriginX + X, OriginY + Y);

            if (Color == RGB(255, 0, 0))
            {
                Left = min(Left, X);
                Right = max(Right, X + 1);
                Top = min(Top, Y);
                Bottom = max(Bottom, Y + 1);
            }
            else if (Y >= DIP(12) && Y < DIP(28) && GetRValue(Color) + GetGValue(Color) + GetBValue(Color) < 3 * 128)
            {
                if (X >= DIP(30) && X < DIP(40))
                    Gap++;
                else if (X >= DIP(40) && X < DIP(44))
                    Title++;
            }
        }
    }
    ReleaseDC(NULL, Screen);
    ok(Left == DIP(14) && Top == DIP(12) && Right == DIP(30) && Bottom == DIP(28),
       "The window icon covers %ld,%ld-%ld,%ld instead of the spec's 16 pixel icon at 14,12 in the 40 pixel title bar\n",
       Left, Top, Right, Bottom);
    ok(Gap == 0, "%ld dark pixels are drawn in the 10 pixel gap between the icon and the title\n", Gap);
    ok(Title > 0, "The title does not start at 40, after the 14 pixel padding, the icon and the 10 pixel gap\n");
    CheckDecorationClose(Window);
    DestroyWindow(Window);

Done:
    if (Icon)
        DestroyIcon(Icon);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
}

static LONG
Luma(COLORREF Color)
{
    return (GetRValue(Color) * 299 + GetGValue(Color) * 587 + GetBValue(Color) * 114) / 1000;
}

static LONG
CloseGlyphLuma(HWND Window, PFN_FLUSH pFlush)
{
    WINDOWINFO Info = { sizeof(Info) };
    RECT Bounds;
    HDC Screen;
    LONG Back, Ink = -1, Best = -1, X, Y, Left, Top, Height;

    RedrawWindow(Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    pFlush();
    pFlush();
    GetWindowInfo(Window, &Info);
    if (!ReadBounds(Window, &Bounds))
        return -1;
    Height = Bounds.bottom - Bounds.top;
    Left = Info.rcWindow.left + Bounds.right - Height * 5 / 4;
    Top = Info.rcWindow.top + Bounds.top;
    Screen = GetDC(NULL);
    Back = Luma(GetPixel(Screen, Left + 3, Top + 3));
    for (Y = Top + Height / 4; Y < Top + Height * 3 / 4; Y++)
    {
        for (X = Left + Height * 3 / 8; X < Left + Height * 7 / 8; X++)
        {
            LONG Value = Luma(GetPixel(Screen, X, Y));

            if (abs(Value - Back) > Best)
            {
                Best = abs(Value - Back);
                Ink = Value;
            }
        }
    }
    ReleaseDC(NULL, Screen);
    return Ink;
}

START_TEST(ThemeChangePlates)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    PFN_FLUSH pFlush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    WNDCLASSW Class = { 0 };
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    LONG Light, Written, Changed;
    HWND Window;
    HKEY Key;

    if (!IsThemeActive() || !pApply || !pClear || !pFlush)
    {
        skip("Visual styles, DWM or the theme engine are not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpfnWndProc = ClientCaptionProc;
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = L"LiberNTThemeChangePlates";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"Theme change", WS_OVERLAPPEDWINDOW, 100, 80, 600, 400,
                             NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "The window could not be created: %lu\n", GetLastError());
    if (!Window)
        goto Done;
    ShowWindow(Window, SW_SHOW);
    UpdateWindow(Window);
    Light = CloseGlyphLuma(Window, pFlush);
    ok(Light >= 0 && Light < 128, "The Earzu close glyph reads luma %ld instead of the dark text-1 ink\n", Light);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, KEY_SET_VALUE, &Key) == ERROR_SUCCESS)
    {
        RegSetValueExW(Key, LNT_THEME_VALUE_DECORATION, 0, REG_SZ, (const BYTE *)L"earzu-dark", sizeof(L"earzu-dark"));
        RegCloseKey(Key);
    }
    Written = CloseGlyphLuma(Window, pFlush);
    ok(Written >= 0 && Written < 128,
       "A decoration written without WM_THEMECHANGED already switched the composed close glyph to luma %ld\n", Written);
    SendMessageTimeoutW(HWND_BROADCAST, WM_THEMECHANGED, 0, 0, SMTO_ABORTIFHUNG, 2000, NULL);
    Changed = CloseGlyphLuma(Window, pFlush);
    ok(Changed >= 128, "After WM_THEMECHANGED the composed close glyph reads luma %ld instead of Earzu Dark's light ink\n",
       Changed);
    DestroyWindow(Window);

Done:
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
}

typedef HRESULT(WINAPI *PFN_SET_ATTRIBUTE)(HWND, DWORD, LPCVOID, DWORD);

static PFN_FLUSH OrderFlush;
static PFN_SET_ATTRIBUTE OrderSetAttribute;
static BOOL OrderMeasure;
static LONG OrderLuma;

static LRESULT CALLBACK
ThemeOrderProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_THEMECHANGED && OrderMeasure && OrderLuma < 0)
    {
        const BOOL DarkMode = TRUE;

        /* A window that does not ask for dark mode keeps a light caption and its dark glyphs */
        OrderSetAttribute(Window, DWMWA_USE_IMMERSIVE_DARK_MODE, &DarkMode, sizeof(DarkMode));
        /* Under the engine's hold a screen read gets the frame from before the change */
        RemovePropW(GetDesktopWindow(), DWM_PROP_COMPOSITION_HOLD);
        OrderLuma = CloseGlyphLuma(Window, OrderFlush);
    }
    return ClientCaptionProc(Window, Message, WParam, LParam);
}

START_TEST(ThemeChangeOrder)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    PFN_FLUSH pFlush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    WNDCLASSW Class = { 0 };
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    LONG Light;
    HWND Window;

    OrderSetAttribute = (PFN_SET_ATTRIBUTE)GetProcAddress(GetModuleHandleW(L"dwmapi.dll"), "DwmSetWindowAttribute");
    if (!IsThemeActive() || !pApply || !pClear || !pFlush || !OrderSetAttribute)
    {
        skip("Visual styles, DWM or the theme engine are not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpfnWndProc = ThemeOrderProc;
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = L"LiberNTThemeChangeOrder";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"Theme order", WS_OVERLAPPEDWINDOW, 100, 80, 600, 400,
                             NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "The window could not be created: %lu\n", GetLastError());
    if (!Window)
        goto Done;
    ShowWindow(Window, SW_SHOW);
    UpdateWindow(Window);
    Light = CloseGlyphLuma(Window, pFlush);
    ok(Light >= 0 && Light < 128, "The Earzu close glyph reads luma %ld instead of the dark text-1 ink\n", Light);
    OrderFlush = pFlush;
    OrderLuma = -1;
    OrderMeasure = TRUE;
    ok(pApply(L"org.libernt.earzudark") == S_OK, "The Earzu Dark global theme could not be applied\n");
    OrderMeasure = FALSE;
    ok(OrderLuma >= 128,
       "When an application window hears WM_THEMECHANGED, DWM still composes the old close glyph (luma %ld)\n",
       OrderLuma);
    DestroyWindow(Window);

Done:
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
}
