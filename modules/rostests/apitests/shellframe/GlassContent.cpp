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
TestFrameCoverage(HDC Dc, const ULONG *Pixels)
{
    RECT Bounds = { 2, 1, 38, 19 }, Local = { 0, 0, 36, 18 };
    RECT Circle = { 1, 1, 17, 17 }, Pill = { 19, 2, 35, 16 };
    ULONG Partial[2] = {}, Wrong = 0;
    BYTE Coverage[20][40] = {};

    SetPixelV(Dc, 2, 9, RGB(1, 2, 3));
    IntersectClipRect(Dc, 3, 1, 37, 19);
    {
        Canvas Frame(Dc, Bounds);

        Frame.Fill(Local, SHELLFRAME_TRANSPARENT);
        Frame.FillRound(Circle, 8.0f, RGB(255, 255, 255));
        Frame.FillRound(Pill, 4.0f, RGB(255, 255, 255));
    }
    GdiFlush();
    for (LONG Y = 1; Y < 19; Y++)
    {
        for (LONG X = 3; X < 37; X++)
        {
            ULONG Pixel = Pixels[Y * 40 + X];
            ULONG Alpha = Pixel >> 24;

            Coverage[Y][X] = GetBValue(Pixel);
            Wrong += Pixel != Alpha * 0x01010101u;
            Partial[X >= 20] += Alpha > 0 && Alpha < 255;
        }
    }
    ok(Partial[0] && Partial[1], "The circle has %lu partial pixels and the rounded box has %lu\n", Partial[0], Partial[1]);
    ok(!Wrong, "%lu white edge pixels lost their coverage on transparent glass\n", Wrong);
    ok(Pixels[9 * 40 + 11] == 0xFFFFFFFF && Pixels[9 * 40 + 29] == 0xFFFFFFFF, "The solid centers changed\n");
    ok(Pixels[1 * 40 + 3] == 0 && Pixels[9 * 40 + 20] == 0, "Glass outside the shapes is no longer clear\n");
    ok((Pixels[9 * 40 + 2] & 0xFFFFFF) == 0x010203, "The frame wrote outside the paint clip\n");
    {
        Canvas Frame(Dc, Bounds);

        Frame.Fill(Local, SHELLFRAME_TRANSPARENT);
        Frame.GlassFill(Local, 0.0f, RGB(255, 255, 255), 128);
        Frame.FillRound(Circle, 8.0f, RGB(0, 0, 0));
    }
    GdiFlush();
    Wrong = 0;
    for (LONG Y = 1; Y < 19; Y++)
    {
        for (LONG X = 3; X < 20; X++)
        {
            ULONG Pixel = Pixels[Y * 40 + X];
            LONG Alpha = Pixel >> 24, White = GetBValue(Pixel);
            LONG Expected = (128 * (255 - Coverage[Y][X]) + 127) / 255;

            Wrong += abs(White - Expected) > 1 || abs(Alpha - Expected - Coverage[Y][X]) > 1;
        }
    }
    ok(!Wrong, "%lu pixels lost the translucent fill under the dark shape\n", Wrong);
    for (int Pass = 0; Pass < 2; Pass++)
    {
        RECT Left = { 0, 0, 9, 18 }, Right = { 9, 0, 36, 18 };
        {
            Canvas Frame(Dc, Bounds);

            Frame.Fill(Local, SHELLFRAME_TRANSPARENT);
            Frame.Fill(Left, Pass ? SHELLFRAME_TRANSPARENT : RGB(255, 255, 255));
            Frame.Fill(Right, Pass ? RGB(255, 255, 255) : SHELLFRAME_TRANSPARENT);
            Frame.FillRound(Circle, 8.0f, RGB(255, 255, 255));
        }
        GdiFlush();
        Wrong = 0;
        for (LONG Y = 1; Y < 19; Y++)
        {
            for (LONG X = 3; X < 20; X++)
            {
                ULONG Alpha = (X < 11) == (Pass == 0) ? 255 : Coverage[Y][X];

                Wrong += Pixels[Y * 40 + X] != Alpha * 0x01010101u;
            }
        }
        ok(!Wrong, "%lu wrong pixels where the circle straddles the %s plate\n", Wrong, Pass ? "right" : "left");
    }
    {
        Canvas Frame(Dc, Bounds);

        Frame.Fill(Local, RGB(0, 0, 0));
        Frame.GlassFill(Pill, 4.0f, RGB(255, 255, 255), 128, 1.0f);
    }
    GdiFlush();
    ok(Pixels[3 * 40 + 29] == 0x80808080 && Pixels[4 * 40 + 29] == 0 && Pixels[9 * 40 + 29] == 0,
       "The one-pixel glass border produced %#lx at the rim, %#lx inside and %#lx at the center\n",
       Pixels[3 * 40 + 29], Pixels[4 * 40 + 29], Pixels[9 * 40 + 29]);
    {
        Canvas Frame(Dc, Bounds);

        Frame.Fill(Local, SHELLFRAME_TRANSPARENT);
        ExcludeClipRect(Frame.Dc(), 5, 4, 14, 12);
        Frame.Fill(Local, RGB(1, 2, 3));
        SelectClipRgn(Frame.Dc(), NULL);
    }
    GdiFlush();
    Wrong = 0;
    for (LONG Y = 1; Y < 19; Y++)
    {
        for (LONG X = 3; X < 37; X++)
        {
            BOOL Hole = X >= 7 && X < 16 && Y >= 5 && Y < 13;

            Wrong += Pixels[Y * 40 + X] != (Hole ? 0 : 0xFF010203u);
        }
    }
    ok(!Wrong, "The clipped opaque fill on glass changed %lu pixels incorrectly\n", Wrong);
    SelectClipRgn(Dc, NULL);
}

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
        Long->SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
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
    TestFrameCoverage(Dc, (const ULONG *)Bits);
    DeleteDC(Dc);
    DeleteObject(Bitmap);
    TestOrientation(-20);
    TestOrientation(20);
    Gdiplus::GdiplusShutdown(Token);
}
