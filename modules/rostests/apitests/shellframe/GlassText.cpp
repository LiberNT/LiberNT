/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that shellframe draws glass text with its coverage as alpha and opaque over content
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shellframe.h"
#include <apitest.h>

using namespace ShellFrame;

static HBITMAP
CreateSurface(HDC Dc, PBYTE *Bits)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 64, -24, 1, 32, BI_RGB } };

    return CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)Bits, NULL, 0);
}

START_TEST(GlassText)
{
    static const WCHAR Text[] = L"WMHI";
    const COLORREF Ink = RGB(0x1B, 0x1B, 0x1B), Content = RGB(0xC8, 0xD0, 0xE0);
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
    LOGFONTW Face;
    HDC Dc = CreateCompatibleDC(NULL), Mask = CreateCompatibleDC(NULL);
    PBYTE Pixels = NULL, Coverage = NULL;
    HBITMAP Surface = CreateSurface(Dc, &Pixels), Reference = CreateSurface(Mask, &Coverage);
    HFONT Font;
    RECT Box = { 0, 0, 64, 24 };
    ULONG Full = 0, Partial = 0, Wrong = 0, Covered = 0;

    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
    Face = Metrics.lfMessageFont;
    Face.lfHeight = -20;
    Face.lfQuality = ANTIALIASED_QUALITY;
    Font = CreateFontIndirectW(&Face);
    ok(Surface && Reference && Font, "The test surfaces could not be created\n");
    if (!Surface || !Reference || !Font)
        return;
    SelectObject(Dc, Surface);
    SelectObject(Mask, Reference);
    for (LONG X = 32; X < 64; X++)
    {
        for (LONG Y = 0; Y < 24; Y++)
        {
            PBYTE Pixel = Pixels + (Y * 64 + X) * 4;

            Pixel[0] = GetBValue(Content);
            Pixel[1] = GetGValue(Content);
            Pixel[2] = GetRValue(Content);
        }
    }
    SelectObject(Mask, Font);
    FillRect(Mask, &Box, (HBRUSH)GetStockObject(WHITE_BRUSH));
    SetBkMode(Mask, TRANSPARENT);
    SetTextColor(Mask, RGB(0, 0, 0));
    DrawTextW(Mask, Text, -1, &Box, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
    GdiFlush();
    ComposeGlassText(Dc, Text, Box, Font, Ink, DT_SINGLELINE | DT_VCENTER | DT_CENTER, 0);
    GdiFlush();
    for (LONG Y = 0; Y < 24; Y++)
    {
        for (LONG X = 0; X < 64; X++)
        {
            const BYTE *Pixel = Pixels + (Y * 64 + X) * 4, *Source = Coverage + (Y * 64 + X) * 4;
            UINT C = 255 - min(Source[0], min(Source[1], Source[2]));
            BOOL Over = X >= 32;

            Covered += C != 0;
            Full += C == 255 && !Over && Pixel[3] == 255 && Pixel[0] == GetBValue(Ink);
            Partial += C && C < 255 && !Over && Pixel[3] == C;
            if (!Over)
                Wrong += Pixel[3] != C || Pixel[0] != (BYTE)((GetBValue(Ink) * C + 127) / 255);
            else if (C)
                Wrong += Pixel[3] != 255 || Pixel[0] < GetBValue(Ink) || Pixel[0] > GetBValue(Content);
            else
                Wrong += Pixel[0] != GetBValue(Content);
        }
    }
    ok(Covered > 0, "The text covers no pixel\n");
    ok(Full > 0, "No fully covered pixel over the glass shows the opaque ink\n");
    ok(Partial > 0, "No partly covered pixel over the glass carries its coverage as alpha\n");
    ok(Wrong == 0, "%lu pixels differ from the ink with its coverage as alpha over the glass and opaque over the content\n",
       Wrong);
    DeleteObject(Font);
    DeleteDC(Mask);
    DeleteDC(Dc);
    DeleteObject(Reference);
    DeleteObject(Surface);
}

START_TEST(GlassTextContent)
{
    static const WCHAR Text[] = L"WMHI";
    const COLORREF Ink = RGB(0x1B, 0x1B, 0x1B), Content = RGB(0xC8, 0xD0, 0xE0);
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
    LOGFONTW Face;
    HDC Dc = CreateCompatibleDC(NULL), Mask = CreateCompatibleDC(NULL);
    PBYTE Pixels = NULL, Coverage = NULL;
    HBITMAP Surface = CreateSurface(Dc, &Pixels), Reference = CreateSurface(Mask, &Coverage);
    HFONT Font, Smooth;
    RECT Box = { 0, 0, 64, 24 };
    ULONG Covered = 0, Wrong = 0;

    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
    Face = Metrics.lfMessageFont;
    Face.lfHeight = -20;
    Face.lfQuality = CLEARTYPE_QUALITY;
    Font = CreateFontIndirectW(&Face);
    Face.lfQuality = ANTIALIASED_QUALITY;
    Smooth = CreateFontIndirectW(&Face);
    ok(Surface && Reference && Font && Smooth, "The test surfaces could not be created\n");
    if (!Surface || !Reference || !Font || !Smooth)
        return;
    SelectObject(Dc, Surface);
    SelectObject(Mask, Reference);
    for (LONG Index = 0; Index < 64 * 24; Index++)
    {
        Pixels[Index * 4] = GetBValue(Content);
        Pixels[Index * 4 + 1] = GetGValue(Content);
        Pixels[Index * 4 + 2] = GetRValue(Content);
        Pixels[Index * 4 + 3] = 255;
    }
    SelectObject(Mask, Smooth);
    FillRect(Mask, &Box, (HBRUSH)GetStockObject(WHITE_BRUSH));
    SetBkMode(Mask, TRANSPARENT);
    SetTextColor(Mask, RGB(0, 0, 0));
    DrawTextW(Mask, Text, -1, &Box, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
    GdiFlush();
    ComposeGlassText(Dc, Text, Box, Font, Ink, DT_SINGLELINE | DT_VCENTER | DT_CENTER, 0);
    GdiFlush();
    for (LONG Index = 0; Index < 64 * 24; Index++)
    {
        const BYTE *Pixel = Pixels + Index * 4, *Source = Coverage + Index * 4;
        UINT C = 255 - min(Source[0], min(Source[1], Source[2]));
        LONG Blue = (LONG)((GetBValue(Ink) * C + GetBValue(Content) * (255 - C) + 127) / 255);
        LONG Green = (LONG)((GetGValue(Ink) * C + GetGValue(Content) * (255 - C) + 127) / 255);
        LONG Red = (LONG)((GetRValue(Ink) * C + GetRValue(Content) * (255 - C) + 127) / 255);

        Covered += C != 0;
        Wrong += Pixel[3] != 255 || abs(Pixel[0] - Blue) > 1 || abs(Pixel[1] - Green) > 1 || abs(Pixel[2] - Red) > 1;
    }
    ok(Covered > 0, "The text covers no pixel\n");
    ok(Wrong == 0, "%lu pixels of glass text over an opaque plate differ from the same greyscale coverage the glass gets\n",
       Wrong);
    DeleteObject(Smooth);
    DeleteObject(Font);
    DeleteDC(Mask);
    DeleteDC(Dc);
    DeleteObject(Reference);
    DeleteObject(Surface);
}
