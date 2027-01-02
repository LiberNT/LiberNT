/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the font DrawCaption writes the caption text in
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define BITS_WIDTH 400
#define BITS_HEIGHT 40

static const WCHAR Title[] = L"Caption text written by DrawCaption";

static VOID
InkBox(const DWORD *Bits, DWORD Background, RECT *Box)
{
    LONG X, Y;

    SetRect(Box, BITS_WIDTH, BITS_HEIGHT, -1, -1);
    for (Y = 0; Y < BITS_HEIGHT; Y++)
        for (X = 0; X < BITS_WIDTH; X++)
            if ((Bits[Y * BITS_WIDTH + X] & 0xffffff) != Background)
            {
                if (X < Box->left) Box->left = X;
                if (X > Box->right) Box->right = X;
                if (Y < Box->top) Box->top = Y;
                if (Y > Box->bottom) Box->bottom = Y;
            }
}

static DWORD
DibColor(COLORREF Color)
{
    return (GetRValue(Color) << 16) | (GetGValue(Color) << 8) | GetBValue(Color);
}

static VOID
TestCaptionFont(HWND Window, HDC Dc, DWORD *Bits, UINT Flags, const LOGFONTW *Logical, PCSTR Name)
{
    COLORREF Back = GetSysColor(COLOR_ACTIVECAPTION);
    RECT Caption = { 0, 0, BITS_WIDTH, BITS_HEIGHT };
    RECT Drawn, Expected;
    HGDIOBJ Before, After, Old;
    HBRUSH Brush;
    HFONT Font;

    Brush = CreateSolidBrush(Back);
    FillRect(Dc, &Caption, Brush);
    DeleteObject(Brush);
    Before = GetCurrentObject(Dc, OBJ_FONT);
    ok(DrawCaption(Window, Dc, &Caption, Flags), "%s: DrawCaption failed\n", Name);
    GdiFlush();
    After = GetCurrentObject(Dc, OBJ_FONT);
    ok(After == Before, "%s: DrawCaption left the font %p selected instead of %p\n", Name, After, Before);
    InkBox(Bits, DibColor(Back), &Drawn);
    ok(Drawn.right > Drawn.left, "%s: DrawCaption wrote no text\n", Name);

    Brush = CreateSolidBrush(Back);
    FillRect(Dc, &Caption, Brush);
    DeleteObject(Brush);
    Font = CreateFontIndirectW(Logical);
    ok(Font != NULL, "%s: CreateFontIndirectW failed\n", Name);
    Old = SelectObject(Dc, Font);
    SetBkMode(Dc, TRANSPARENT);
    SetTextColor(Dc, GetSysColor(COLOR_CAPTIONTEXT));
    TextOutW(Dc, 10, 4, Title, (INT)wcslen(Title));
    GdiFlush();
    SelectObject(Dc, Old);
    DeleteObject(Font);
    InkBox(Bits, DibColor(Back), &Expected);

    ok(abs((Drawn.right - Drawn.left) - (Expected.right - Expected.left)) <= 1,
       "%s: the caption text is %ld pixels wide, %ld in the caption font\n",
       Name, Drawn.right - Drawn.left, Expected.right - Expected.left);
    ok(abs((Drawn.bottom - Drawn.top) - (Expected.bottom - Expected.top)) <= 1,
       "%s: the caption text is %ld pixels high, %ld in the caption font\n",
       Name, Drawn.bottom - Drawn.top, Expected.bottom - Expected.top);
}

START_TEST(DrawCaptionFont)
{
    NONCLIENTMETRICSW Metrics;
    BITMAPINFO Info;
    DWORD *Bits = NULL;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    HWND Window;
    HDC Dc;

    Metrics.cbSize = sizeof(Metrics);
    ok(SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0),
       "SPI_GETNONCLIENTMETRICS failed with %lu\n", GetLastError());

    Window = CreateWindowExW(0, L"STATIC", Title, WS_OVERLAPPEDWINDOW, 0, 0, 300, 200, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Window)
        return;

    Dc = CreateCompatibleDC(NULL);
    ZeroMemory(&Info, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = BITS_WIDTH;
    Info.bmiHeader.biHeight = -BITS_HEIGHT;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Bitmap != NULL, "CreateDIBSection failed with %lu\n", GetLastError());
    if (!Bitmap)
    {
        DeleteDC(Dc);
        DestroyWindow(Window);
        return;
    }
    Old = SelectObject(Dc, Bitmap);

    TestCaptionFont(Window, Dc, Bits, DC_ACTIVE | DC_TEXT, &Metrics.lfCaptionFont, "caption");
    TestCaptionFont(Window, Dc, Bits, DC_ACTIVE | DC_TEXT | DC_SMALLCAP, &Metrics.lfSmCaptionFont, "small caption");

    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    DestroyWindow(Window);
}
