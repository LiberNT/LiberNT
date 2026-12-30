/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verifies pure-GDI Classic HiDPI edges, controls, and metrics
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 * COPYRIGHT:   Copyright 2026 Earzu Chan
 */

#include "precomp.h"

typedef INT (WINAPI *PGETSYSTEMMETRICSFORDPI)(INT, UINT);
typedef BOOL (WINAPI *PADJUSTWINDOWRECTEXFORDPI)(LPRECT, DWORD, BOOL, DWORD, UINT);
typedef UINT (WINAPI *PGETDPIFORWINDOW)(HWND);
typedef BOOL (WINAPI *PISTHEMEACTIVE)(VOID);

static BOOL
PixelsAllInSet(const DWORD *Pixels, INT Width, INT Height, const COLORREF *Allowed, UINT AllowedCount)
{
    INT i;
    UINT k;

    for (i = 0; i < Width * Height; i++)
    {
        COLORREF PixelRgb = Pixels[i] & 0x00FFFFFF;
        COLORREF Swapped = RGB(GetBValue(PixelRgb), GetGValue(PixelRgb), GetRValue(PixelRgb));
        BOOL Found = FALSE;

        for (k = 0; k < AllowedCount; k++)
        {
            if (Swapped == (Allowed[k] & 0x00FFFFFF))
            {
                Found = TRUE;
                break;
            }
        }
        if (!Found)
            return FALSE;
    }
    return TRUE;
}

static void
TestDiagonalInsets(HDC MemDc, LONG Inset)
{
    const struct
    {
        UINT Edge, Flags;
        RECT Input, Expected;
        BOOL Success;
    } Cases[] =
    {
        { EDGE_RAISED, BF_DIAGONAL_ENDTOPLEFT,     {2, 2, 20, 20}, {2 + Inset, 2, 20, 20 - Inset}, TRUE },
        { EDGE_SUNKEN, BF_DIAGONAL_ENDTOPRIGHT,    {2, 2, 20, 20}, {2 + Inset, 2 + Inset, 20, 20}, TRUE },
        { EDGE_RAISED, BF_DIAGONAL_ENDBOTTOMLEFT,  {2, 2, 20, 20}, {2, 2, 20 - Inset, 20 - Inset}, TRUE },
        { EDGE_SUNKEN, BF_DIAGONAL_ENDBOTTOMRIGHT, {2, 2, 20, 20}, {2, 2 + Inset, 20 - Inset, 20}, TRUE },
        { EDGE_RAISED, BF_DIAGONAL_ENDTOPRIGHT,    {0, 0, 16, 31}, {Inset, 2 * Inset - 1, 16, 31}, TRUE },
        { EDGE_RAISED, BF_DIAGONAL_ENDTOPRIGHT,    {0, 0, 31, 16}, {2 * Inset - 1, Inset, 31, 16}, TRUE },
        { EDGE_SUNKEN, BF_DIAGONAL_ENDBOTTOMLEFT,  {2, 2, 3, 20},  {2, 2, 2, 2}, TRUE },
        { EDGE_RAISED, BF_DIAGONAL_ENDTOPLEFT,     {2, 2, 2, 20},  {2, 2, 2, 20}, TRUE },
        { BDR_OUTER,   BF_DIAGONAL_ENDTOPLEFT,     {2, 2, 20, 20}, {2, 2, 20, 20}, FALSE },
        { BDR_OUTER,   BF_DIAGONAL_ENDTOPLEFT | BF_FLAT,
                                                   {2, 2, 20, 20}, {2 + Inset / 2, 2, 20, 20 - Inset / 2}, TRUE }
    };
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        RECT Rc = Cases[i].Input;
        BOOL Result = DrawEdge(MemDc, &Rc, Cases[i].Edge, Cases[i].Flags | BF_ADJUST);
        ok(Result == Cases[i].Success, "DrawEdge case %u returned %d\n", i, Result);
        ok(EqualRect(&Rc, &Cases[i].Expected), "DrawEdge case %u got (%ld,%ld,%ld,%ld)\n",
           i, Rc.left, Rc.top, Rc.right, Rc.bottom);
    }
}

static void
TestClassicVectorControls(BOOL Classic)
{
    static const UINT CaptionKinds[] =
    {
        DFCS_CAPTIONCLOSE, DFCS_CAPTIONMIN, DFCS_CAPTIONMAX, DFCS_CAPTIONRESTORE, DFCS_CAPTIONHELP
    };
    static const UINT ScrollKinds[] =
    {
        DFCS_SCROLLUP, DFCS_SCROLLDOWN, DFCS_SCROLLLEFT, DFCS_SCROLLRIGHT,
        DFCS_SCROLLCOMBOBOX, DFCS_SCROLLSIZEGRIP, DFCS_SCROLLSIZEGRIPRIGHT
    };
    static const UINT ButtonKinds[] =
    {
        DFCS_BUTTONPUSH, DFCS_BUTTONCHECK, DFCS_BUTTONCHECK | DFCS_CHECKED,
        DFCS_BUTTON3STATE | DFCS_CHECKED, DFCS_BUTTONRADIO, DFCS_BUTTONRADIO | DFCS_CHECKED
    };
    static const UINT MenuKinds[] =
    {
        DFCS_MENUARROW, DFCS_MENUARROWUP, DFCS_MENUARROWDOWN,
        DFCS_MENUARROWRIGHT, DFCS_MENUBULLET, DFCS_MENUCHECK
    };
    BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), 64, -64, 1, 32, BI_RGB } };
    DWORD *Bits = NULL;
    HBITMAP Dib;
    HDC MemDc;
    HBITMAP OldBmp;
    RECT Rc;
    COLORREF Palette[12];
    UINT i;

    MemDc = CreateCompatibleDC(NULL);
    ok(MemDc != NULL, "CreateCompatibleDC failed\n");
    if (!MemDc)
        return;

    Dib = CreateDIBSection(MemDc, &bi, DIB_RGB_COLORS, (VOID **)&Bits, NULL, 0);
    ok(Dib != NULL && Bits != NULL, "CreateDIBSection failed\n");
    if (!Dib || !Bits)
    {
        DeleteDC(MemDc);
        return;
    }
    OldBmp = (HBITMAP)SelectObject(MemDc, Dib);

    Palette[0] = GetSysColor(COLOR_BTNFACE);
    Palette[1] = GetSysColor(COLOR_BTNHIGHLIGHT);
    Palette[2] = GetSysColor(COLOR_BTNSHADOW);
    Palette[3] = GetSysColor(COLOR_3DDKSHADOW);
    Palette[4] = GetSysColor(COLOR_3DLIGHT);
    Palette[5] = GetSysColor(COLOR_BTNTEXT);
    Palette[6] = GetSysColor(COLOR_WINDOW);
    Palette[7] = GetSysColor(COLOR_WINDOWFRAME);
    Palette[8] = GetSysColor(COLOR_MENU);
    Palette[9] = RGB(0, 0, 0);
    Palette[10] = RGB(255, 255, 255);
    Palette[11] = RGB(128, 128, 128);

    for (i = 0; i < ARRAYSIZE(CaptionKinds); i++)
    {
        SetRect(&Rc, 0, 0, 64, 64);
        FillRect(MemDc, &Rc, GetSysColorBrush(COLOR_BTNFACE));
        SetRect(&Rc, 8, 8, 56, 56);
        ok(DrawFrameControl(MemDc, &Rc, DFC_CAPTION, CaptionKinds[i]),
           "DrawFrameControl DFC_CAPTION kind %#x failed\n", CaptionKinds[i]);
        GdiFlush();
        ok(PixelsAllInSet(Bits, 64, 64, Palette, ARRAYSIZE(Palette)),
           "Caption kind %#x produced non-palette anti-aliased pixels (classic=%d)\n",
           CaptionKinds[i], Classic);
    }

    for (i = 0; i < ARRAYSIZE(ScrollKinds); i++)
    {
        SetRect(&Rc, 0, 0, 64, 64);
        FillRect(MemDc, &Rc, GetSysColorBrush(COLOR_BTNFACE));
        SetRect(&Rc, 8, 8, 56, 56);
        ok(DrawFrameControl(MemDc, &Rc, DFC_SCROLL, ScrollKinds[i]),
           "DrawFrameControl DFC_SCROLL kind %#x failed\n", ScrollKinds[i]);
        GdiFlush();
        ok(PixelsAllInSet(Bits, 64, 64, Palette, ARRAYSIZE(Palette)),
           "Scroll kind %#x produced non-palette pixels\n", ScrollKinds[i]);
    }

    for (i = 0; i < ARRAYSIZE(ButtonKinds); i++)
    {
        SetRect(&Rc, 0, 0, 64, 64);
        FillRect(MemDc, &Rc, GetSysColorBrush(COLOR_BTNFACE));
        SetRect(&Rc, 8, 8, 56, 56);
        ok(DrawFrameControl(MemDc, &Rc, DFC_BUTTON, ButtonKinds[i]),
           "DrawFrameControl DFC_BUTTON kind %#x failed\n", ButtonKinds[i]);
        GdiFlush();
        ok(PixelsAllInSet(Bits, 64, 64, Palette, ARRAYSIZE(Palette)),
           "Button kind %#x produced non-palette pixels\n", ButtonKinds[i]);
    }

    for (i = 0; i < ARRAYSIZE(MenuKinds); i++)
    {
        SetRect(&Rc, 0, 0, 64, 64);
        FillRect(MemDc, &Rc, (HBRUSH)GetStockObject(WHITE_BRUSH));
        SetRect(&Rc, 8, 8, 56, 56);
        ok(DrawFrameControl(MemDc, &Rc, DFC_MENU, MenuKinds[i]),
           "DrawFrameControl DFC_MENU kind %#x failed\n", MenuKinds[i]);
        GdiFlush();
        ok(PixelsAllInSet(Bits, 64, 64, Palette, ARRAYSIZE(Palette)),
           "Menu kind %#x produced non-palette anti-aliased pixels\n", MenuKinds[i]);
    }

    SetRect(&Rc, 4, 4, 60, 60);
    ok(DrawEdge(MemDc, &Rc, EDGE_RAISED, BF_RECT | BF_ADJUST), "DrawEdge BF_ADJUST failed\n");
    ok(Rc.left > 4 && Rc.right < 60 && (Rc.left - 4) == (60 - Rc.right),
       "DrawEdge BF_ADJUST asymmetric: (%ld,%ld,%ld,%ld)\n", Rc.left, Rc.top, Rc.right, Rc.bottom);

    TestDiagonalInsets(MemDc, Rc.left - 4);
    SelectObject(MemDc, OldBmp);
    DeleteObject(Dib);
    DeleteDC(MemDc);
}

START_TEST(ClassicHiDpi)
{
    HMODULE User32 = GetModuleHandleW(L"user32.dll");
    HMODULE UxTheme = LoadLibraryW(L"uxtheme.dll");
    PGETSYSTEMMETRICSFORDPI pGetSystemMetricsForDpi;
    PADJUSTWINDOWRECTEXFORDPI pAdjustWindowRectExForDpi;
    PGETDPIFORWINDOW pGetDpiForWindow;
    PISTHEMEACTIVE pIsThemeActive;
    BOOL Classic;
    RECT Rc96, Rc192;

    pGetSystemMetricsForDpi = (PGETSYSTEMMETRICSFORDPI)GetProcAddress(User32, "GetSystemMetricsForDpi");
    pAdjustWindowRectExForDpi = (PADJUSTWINDOWRECTEXFORDPI)GetProcAddress(User32, "AdjustWindowRectExForDpi");
    pGetDpiForWindow = (PGETDPIFORWINDOW)GetProcAddress(User32, "GetDpiForWindow");
    pIsThemeActive = UxTheme ? (PISTHEMEACTIVE)GetProcAddress(UxTheme, "IsThemeActive") : NULL;

    ok(pGetSystemMetricsForDpi && pAdjustWindowRectExForDpi && pGetDpiForWindow,
       "Missing user32 DPI APIs\n");
    if (!pGetSystemMetricsForDpi || !pAdjustWindowRectExForDpi || !pGetDpiForWindow)
    {
        if (UxTheme)
            FreeLibrary(UxTheme);
        return;
    }

    Classic = !pIsThemeActive || !pIsThemeActive();

    if (Classic)
    {
        ok_int(pGetSystemMetricsForDpi(SM_CXBORDER, 96), 1);
        ok_int(pGetSystemMetricsForDpi(SM_CXBORDER, 192), 2);
        ok_int(pGetSystemMetricsForDpi(SM_CXEDGE, 96), 2);
        ok_int(pGetSystemMetricsForDpi(SM_CXEDGE, 192), 4);
        ok_int(pGetSystemMetricsForDpi(SM_CXDLGFRAME, 96), 3);
        ok_int(pGetSystemMetricsForDpi(SM_CXDLGFRAME, 192), 6);
        ok_int(pGetSystemMetricsForDpi(SM_CXPADDEDBORDER, 96), 0);
        ok_int(pGetSystemMetricsForDpi(SM_CXPADDEDBORDER, 192), 0);

        SetRect(&Rc96, 0, 0, 100, 100);
        SetRect(&Rc192, 0, 0, 100, 100);
        ok(pAdjustWindowRectExForDpi(&Rc96, WS_OVERLAPPEDWINDOW, FALSE, WS_EX_CLIENTEDGE, 96),
           "AdjustWindowRectExForDpi 96 failed\n");
        ok(pAdjustWindowRectExForDpi(&Rc192, WS_OVERLAPPEDWINDOW, FALSE, WS_EX_CLIENTEDGE, 192),
           "AdjustWindowRectExForDpi 192 failed\n");
        ok((-Rc192.left) == 2 * (-Rc96.left) && (Rc192.right - 100) == 2 * (Rc96.right - 100),
           "Classic 192 DPI border width %ld != 2 * 96 DPI width %ld\n",
           -Rc192.left, -Rc96.left);
    }

    TestClassicVectorControls(Classic);

    if (UxTheme)
        FreeLibrary(UxTheme);
}
