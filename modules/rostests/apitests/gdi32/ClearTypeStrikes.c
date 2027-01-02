/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which fonts ClearType smooths, whatever embedded bitmap strikes they carry
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static INT TextColoursFringed(HFONT Font, PCWSTR Text, PBOOL Fringed)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 200, -50, 1, 32, BI_RGB } };
    RECT Rect = { 0, 0, 200, 50 };
    DWORD Seen[64];
    PDWORD Bits;
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    INT Count = 0, i, j;

    *Fringed = FALSE;
    if (!Bitmap || !Bits)
    {
        DeleteDC(Dc);
        return -1;
    }
    SelectObject(Dc, Bitmap);
    FillRect(Dc, &Rect, GetStockObject(WHITE_BRUSH));
    SelectObject(Dc, Font);
    TextOutW(Dc, 2, 2, Text, lstrlenW(Text));
    GdiFlush();
    for (i = 0; i < 200 * 50; i++)
    {
        DWORD Pixel = Bits[i] & 0xFFFFFF;

        if (GetRValue(Pixel) != GetGValue(Pixel) || GetGValue(Pixel) != GetBValue(Pixel))
            *Fringed = TRUE;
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

static INT TextColours(HFONT Font, PCWSTR Text)
{
    BOOL Fringed;

    return TextColoursFringed(Font, Text, &Fringed);
}

static INT SessionSmoothedColours(LONG Height, PBOOL Fringed)
{
    LOGFONTW Logical = { Height, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                         CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Tahoma" };
    HFONT Font = CreateFontIndirectW(&Logical);
    INT Colours = TextColoursFringed(Font, L"Type the name", Fringed);

    DeleteObject(Font);
    return Colours;
}

static VOID TestSessionSmoothing(VOID)
{
    BOOL Fringed;
    INT Colours;

    ok(SystemParametersInfoW(SPI_SETFONTSMOOTHINGTYPE, 0, (PVOID)FE_FONTSMOOTHINGSTANDARD, 0), "Setting standard smoothing failed\n");
    Colours = SessionSmoothedColours(-24, &Fringed);
    ok(Colours > 2, "Standard smoothing draws %d colours instead of grey levels\n", Colours);
    ok(!Fringed, "Standard smoothing draws coloured fringes\n");

    ok(SystemParametersInfoW(SPI_SETFONTSMOOTHING, FALSE, NULL, 0), "Turning smoothing off failed\n");
    Colours = SessionSmoothedColours(-26, &Fringed);
    ok(Colours == 2, "Text without smoothing draws %d colours instead of 2\n", Colours);

    ok(SystemParametersInfoW(SPI_SETFONTSMOOTHING, TRUE, NULL, 0), "Turning smoothing on failed\n");
    ok(SystemParametersInfoW(SPI_SETFONTSMOOTHINGTYPE, 0, (PVOID)FE_FONTSMOOTHINGCLEARTYPE, 0), "Setting ClearType failed\n");
    Colours = SessionSmoothedColours(-28, &Fringed);
    ok(Colours > 8, "ClearType draws %d colours instead of smoothed text\n", Colours);
    ok(Fringed, "ClearType draws no coloured fringes\n");
}

START_TEST(ClearTypeStrikes)
{
    static const LONG Heights[] = { -11, -13 };
    static const LONG GlyphHeights[] = { 9, 12, 16, 24, 40 };
    static const BYTE Qualities[] = { ANTIALIASED_QUALITY, CLEARTYPE_QUALITY, CLEARTYPE_NATURAL_QUALITY };
    BOOL Smoothing = FALSE;
    UINT Type = 0, i, j;

    for (i = 0; i < ARRAYSIZE(Heights); i++)
    {
        LOGFONTW Logical = { Heights[i], 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"MS Shell Dlg" };
        HFONT Font = CreateFontIndirectW(&Logical);
        INT Colours = TextColours(Font, L"Type the name of a program");

        ok(Colours > 8, "ClearType MS Shell Dlg at %ld px draws %d colours instead of smoothed text\n", -Heights[i], Colours);
        DeleteObject(Font);
    }
    for (i = 0; i < ARRAYSIZE(GlyphHeights); i++)
    {
        for (j = 0; j < ARRAYSIZE(Qualities); j++)
        {
            LOGFONTW Logical = { GlyphHeights[i], 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, Qualities[j], DEFAULT_PITCH | FF_DONTCARE,
                                 L"Marlett" };
            HFONT Font = CreateFontIndirectW(&Logical);
            INT Colours = TextColours(Font, L"rs");

            ok(Colours == 2, "Marlett at %ld px with quality %u draws %d colours instead of 2\n", GlyphHeights[i],
               Qualities[j], Colours);
            DeleteObject(Font);
        }
    }
    SystemParametersInfoW(SPI_GETFONTSMOOTHING, 0, &Smoothing, 0);
    SystemParametersInfoW(SPI_GETFONTSMOOTHINGTYPE, 0, &Type, 0);
    if (Smoothing && Type == FE_FONTSMOOTHINGCLEARTYPE)
    {
        INT Colours = TextColours((HFONT)GetStockObject(DEFAULT_GUI_FONT), L"Type the name of a program");

        ok(Colours > 8, "The stock dialog font draws %d colours under ClearType instead of smoothed text\n", Colours);
        TestSessionSmoothing();
    }
    else
        skip("ClearType is not the system font smoothing\n");
}
