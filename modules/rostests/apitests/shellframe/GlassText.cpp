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
    SetTextColor(Dc, RGB(1, 2, 3));
    SetBkMode(Dc, OPAQUE);
    ComposeGlassText(Dc, Text, Box, Font, Ink, DT_SINGLELINE | DT_VCENTER | DT_CENTER, 0);
    GdiFlush();
    ok(GetTextColor(Dc) == RGB(1, 2, 3), "Composing a coverage mask changed the destination text color\n");
    ok(GetBkMode(Dc) == OPAQUE, "Composing a coverage mask changed the destination background mode\n");
    {
        HDC Mono = CreateCompatibleDC(NULL);
        HBITMAP Bitmap = CreateBitmap(64, 24, 1, 1, NULL);
        HGDIOBJ Old = SelectObject(Mono, Bitmap);

        SetTextColor(Mono, RGB(255, 255, 255));
        ComposeGlassText(Mono, Text, Box, Font, Ink, DT_SINGLELINE | DT_VCENTER | DT_CENTER, 0);
        ok(GetTextColor(Mono) == RGB(255, 255, 255), "The fallback changed the destination text color\n");
        SelectObject(Mono, Old);
        DeleteObject(Bitmap);
        DeleteDC(Mono);
    }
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

static VOID
TestCanvasText(HDC Dc, const BYTE *Pixels, HFONT Font, HFONT Smooth, PCWSTR Text)
{
    const COLORREF Ink[] = { RGB(255, 255, 255), RGB(204, 204, 204), RGB(112, 223, 176), RGB(27, 27, 27),
                             RGB(255, 255, 255), RGB(255, 255, 255), RGB(255, 255, 255), RGB(0x61, 0x61, 0x61) };
    const BYTE Back[] = { 32, 43, 43, 243, 43, 0, 0, 0xFB };
    const BOOL Glass[] = { TRUE, TRUE, TRUE, TRUE, FALSE, TRUE, FALSE, FALSE };
    RECT Box = { 0, 0, 64, 24 };
    HDC Plain = CreateCompatibleDC(NULL);
    PBYTE Drawn = NULL;
    HBITMAP Target = Plain ? CreateSurface(Plain, &Drawn) : NULL;
    HGDIOBJ OldTarget, OldFont;
    Gdiplus::GdiplusStartupInput Input;
    ULONG_PTR Token = 0;

    if (!Target || Gdiplus::GdiplusStartup(&Token, &Input, NULL) != Gdiplus::Ok)
    {
        ok(0, "The reference surface or GDI+ could not be created\n");
        if (Target)
            DeleteObject(Target);
        if (Plain)
            DeleteDC(Plain);
        return;
    }
    OldTarget = SelectObject(Plain, Target);
    OldFont = SelectObject(Plain, Smooth);
    SetBkMode(Plain, TRANSPARENT);
    for (UINT Pass = 0; Pass < _countof(Ink); Pass++)
    {
        ULONG Wrong = 0, Partial = 0, Clear = 0;
        BYTE Base = Back[Pass];
        RECT Line = Box;
        BOOL Dark = GetRValue(Ink[Pass]) * 299 + GetGValue(Ink[Pass]) * 587 + GetBValue(Ink[Pass]) * 114 < 128000;
        {
            Canvas Frame(Dc, Box);

            if (Glass[Pass])
                Frame.Fill(Box, SHELLFRAME_TRANSPARENT);
            Frame.Fill(Box, RGB(Base, Base, Base));
            if (Pass == 1)
                IntersectClipRect(Frame.Dc(), 0, 0, 32, 24);
            if (Pass == 2)
                ExcludeClipRect(Frame.Dc(), 18, 5, 42, 18);
            Frame.Text(Text, Box, Font, Ink[Pass], DT_SINGLELINE | DT_VCENTER | DT_CENTER);
            SelectClipRgn(Frame.Dc(), NULL);
        }
        for (LONG Index = 0; Index < 64 * 24; Index++)
        {
            Drawn[Index * 4] = Drawn[Index * 4 + 1] = Drawn[Index * 4 + 2] = Base;
            Drawn[Index * 4 + 3] = 255;
        }
        if (Pass == 1)
            IntersectClipRect(Plain, 0, 0, 32, 24);
        if (Pass == 2)
            ExcludeClipRect(Plain, 18, 5, 42, 18);
        SetTextColor(Plain, Ink[Pass]);
        SelectObject(Plain, Dark ? Font : Smooth);
        DrawTextW(Plain, Text, -1, &Line, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
        SelectObject(Plain, Smooth);
        SelectClipRgn(Plain, NULL);
        GdiFlush();
        for (LONG Index = 0; Index < 64 * 24; Index++)
        {
            const BYTE *Pixel = Pixels + Index * 4, *Expected = Drawn + Index * 4;
            LONG Mean = (Expected[0] + Expected[1] + Expected[2] + 1) / 3;

            Partial += (Expected[0] != Base || Expected[1] != Base || Expected[2] != Base) &&
                       (Expected[0] != GetBValue(Ink[Pass]) || Expected[1] != GetGValue(Ink[Pass]) ||
                        Expected[2] != GetRValue(Ink[Pass]));
            if (Dark)
                Wrong += Pixel[0] != Pixel[1] || Pixel[1] != Pixel[2] || abs(Pixel[0] - Mean) > 1;
            else
                Wrong += Pixel[0] != Expected[0] || Pixel[1] != Expected[1] || Pixel[2] != Expected[2];
            Clear += Glass[Pass] && Pixel[3] != 255;
        }
        if (Dark)
            ok(Partial && !Wrong,
               "Canvas ink %#lx over %u differs in %lu pixels from the neutral grey of ClearType DrawTextW, %lu "
               "partially covered\n", Ink[Pass], Base, Wrong, Partial);
        else
            ok(Partial && !Wrong, "Canvas ink %#lx over %u differs from DrawTextW in %lu pixels, %lu partially covered\n",
               Ink[Pass], Base, Wrong, Partial);
        ok(!Clear, "Canvas ink %#lx left %lu pixels of the opaque surface translucent\n", Ink[Pass], Clear);
    }
    {
        ULONG Wrong = 0, Partial = 0;
        RECT Line = Box;
        {
            Canvas Frame(Dc, Box);

            Frame.Fill(Box, SHELLFRAME_TRANSPARENT);
            Frame.Text(Text, Box, Font, RGB(255, 255, 255), DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        }
        FillRect(Plain, &Box, (HBRUSH)GetStockObject(WHITE_BRUSH));
        SetTextColor(Plain, RGB(0, 0, 0));
        DrawTextW(Plain, Text, -1, &Line, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
        GdiFlush();
        for (LONG Index = 0; Index < 64 * 24; Index++)
        {
            const BYTE *Pixel = Pixels + Index * 4, *Source = Drawn + Index * 4;
            BYTE C = (BYTE)(255 - min(Source[0], min(Source[1], Source[2])));

            Partial += C && C < 255;
            Wrong += Pixel[0] != C || Pixel[1] != C || Pixel[2] != C || Pixel[3] != C;
        }
        ok(Partial && !Wrong,
           "White canvas text on transparent black differs from its premultiplied coverage in %lu pixels, %lu partially "
           "covered\n", Wrong, Partial);
    }
    Gdiplus::GdiplusShutdown(Token);
    SelectObject(Plain, OldFont);
    SelectObject(Plain, OldTarget);
    DeleteObject(Target);
    DeleteDC(Plain);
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
    TestCanvasText(Dc, Pixels, Font, Smooth, Text);
    DeleteObject(Smooth);
    DeleteObject(Font);
    DeleteDC(Mask);
    DeleteDC(Dc);
    DeleteObject(Reference);
    DeleteObject(Surface);
}
