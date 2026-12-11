/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that ClearType text is drawn from the outlines, never from a font's embedded bitmap strikes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static INT TextColours(HFONT Font)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 200, -20, 1, 32, BI_RGB } };
    RECT Rect = { 0, 0, 200, 20 };
    DWORD Seen[64];
    PDWORD Bits;
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    INT Count = 0, i, j;

    if (!Bitmap || !Bits)
    {
        DeleteDC(Dc);
        return -1;
    }
    SelectObject(Dc, Bitmap);
    FillRect(Dc, &Rect, GetStockObject(WHITE_BRUSH));
    SelectObject(Dc, Font);
    TextOutW(Dc, 2, 2, L"Type the name of a program", 26);
    GdiFlush();
    for (i = 0; i < 200 * 20; i++)
    {
        DWORD Pixel = Bits[i] & 0xFFFFFF;

        for (j = 0; j < Count && Seen[j] != Pixel; j++)
        {
        }
        if (j == Count && Count < ARRAYSIZE(Seen))
            Seen[Count++] = Pixel;
    }
    DeleteDC(Dc);
    DeleteObject(Bitmap);
    return Count;
}

START_TEST(ClearTypeStrikes)
{
    static const LONG Heights[] = { -11, -13 };
    BOOL Smoothing = FALSE;
    UINT Type = 0, i;

    for (i = 0; i < ARRAYSIZE(Heights); i++)
    {
        LOGFONTW Logical = { Heights[i], 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"MS Shell Dlg" };
        HFONT Font = CreateFontIndirectW(&Logical);
        INT Colours = TextColours(Font);

        ok(Colours > 8, "ClearType MS Shell Dlg at %ld px draws %d colours instead of smoothed text\n", -Heights[i], Colours);
        DeleteObject(Font);
    }
    SystemParametersInfoW(SPI_GETFONTSMOOTHING, 0, &Smoothing, 0);
    SystemParametersInfoW(SPI_GETFONTSMOOTHINGTYPE, 0, &Type, 0);
    if (Smoothing && Type == FE_FONTSMOOTHINGCLEARTYPE)
    {
        INT Colours = TextColours((HFONT)GetStockObject(DEFAULT_GUI_FONT));

        ok(Colours > 8, "The stock dialog font draws %d colours under ClearType instead of smoothed text\n", Colours);
    }
    else
        skip("ClearType is not the system font smoothing\n");
}
