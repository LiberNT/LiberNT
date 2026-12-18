/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that shellframe can mark smooth drawing as glass content
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shellframe.h"
#include <apitest.h>

using namespace ShellFrame;

static VOID
TestOrientation(LONG Height)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 40, Height, 1, 32, BI_RGB } };
    PVOID Bits = NULL;
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    RECT Pill = { 2, 1, 38, 9 };
    const BYTE *Pixels = (const BYTE *)Bits;
    ULONG Opaque = 0, Partial = 0, Painted = 0;

    SelectObject(Dc, Bitmap);
    FillRoundSmooth(Dc, Pill, 4.0f, RGB(0xFA, 0xFC, 0xFE));
    for (LONG Y = 0; Y < 20; Y++)
    {
        LONG Row = Height < 0 ? Y : 19 - Y;

        for (LONG X = 0; X < 40; X++)
        {
            BYTE Alpha = Pixels[(Row * 40 + X) * 4 + 3];

            Partial += Alpha != 0 && Alpha != 255;
            Painted += Y >= 10 && Alpha != 0;
        }
    }
    ok(Partial == 0, "%s DIB: %lu edge pixels keep a partial alpha after a smooth fill\n", Height < 0 ? "Top-down" : "Bottom-up",
       Partial);
    ok(Painted == 0, "%s DIB: %lu pixels below the shape gained alpha\n", Height < 0 ? "Top-down" : "Bottom-up", Painted);
    MarkGlassContent(Dc, Pill);
    for (ULONG Index = 0; Index < 40 * 20; Index++)
        Opaque += Pixels[Index * 4 + 3] != 0;
    ok(Opaque == 0, "%s DIB: %lu pixels stay opaque after marking the shape as glass content\n",
       Height < 0 ? "Top-down" : "Bottom-up", Opaque);
    DeleteDC(Dc);
    DeleteObject(Bitmap);
}

START_TEST(GlassContent)
{
    Gdiplus::GdiplusStartupInput Input;
    ULONG_PTR Token = 0;
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 40, -20, 1, 32, BI_RGB } };
    PVOID Bits = NULL;
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    RECT Pill = { 2, 2, 38, 18 };
    const BYTE *Pixels = (const BYTE *)Bits;
    ULONG Opaque = 0;

    Gdiplus::GdiplusStartup(&Token, &Input, NULL);
    SelectObject(Dc, Bitmap);
    FillRoundSmooth(Dc, Pill, 8.0f, RGB(0xFA, 0xFC, 0xFE));
    ok(Pixels[(10 * 40 + 20) * 4 + 3] == 255, "A smooth fill leaves alpha %u at its centre\n", Pixels[(10 * 40 + 20) * 4 + 3]);
    MarkGlassContent(Dc, Pill);
    for (ULONG Index = 0; Index < 40 * 20; Index++)
        Opaque += Pixels[Index * 4 + 3] != 0;
    ok(Opaque == 0, "%lu pixels stay opaque after marking the pill as glass content\n", Opaque);
    {
        RECT Whole = { 0, 0, 40, 20 };
        Gdiplus::Graphics *Long = new Gdiplus::Graphics(Dc);
        Gdiplus::SolidBrush Brush(Gdiplus::Color(255, 10, 10, 10));
        HBRUSH Glass = CreateSolidBrush(RGB(0xEE, 0xF5, 0xFE));

        Long->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        FillRect(Dc, &Whole, Glass);
        DeleteObject(Glass);
        Long->Flush(Gdiplus::FlushIntentionSync);
        FillRoundSmooth(Dc, Pill, 8.0f, RGB(0xFA, 0xFC, 0xFE));
        MarkGlassContent(Dc, Pill);
        Long->FillRectangle(&Brush, 4, 6, 3, 3);
        delete Long;
        Opaque = 0;
        for (ULONG Index = 0; Index < 40 * 20; Index++)
        {
            LONG X = Index % 40, Y = Index / 40;

            Opaque += Pixels[Index * 4 + 3] != 0 && !(X >= 4 && X < 7 && Y >= 6 && Y < 9);
        }
        ok(Opaque == 0, "%lu pixels turn opaque again once the canvas graphics flushes\n", Opaque);
    }
    DeleteDC(Dc);
    DeleteObject(Bitmap);
    TestOrientation(-20);
    TestOrientation(20);
    Gdiplus::GdiplusShutdown(Token);
}
