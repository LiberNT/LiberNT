/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the shell's rounded shapes have smooth, symmetric edges and stay inside their rectangle
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#include <windows.h>
#include <math.h>
#include <libernt/roundshape.h>

#define SHAPE_PAD 3
#define SHAPE_SAMPLES 16
#define SHAPE_TOLERANCE 40
#define SHAPE_FILL_TOLERANCE 8

typedef struct _SURFACE
{
    HDC Dc;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    DWORD *Bits;
    int Width;
    int Height;
} SURFACE;

static BOOL
CreateSurface(SURFACE *Surface, int Width, int Height)
{
    BITMAPINFO Info;

    ZeroMemory(Surface, sizeof(*Surface));
    ZeroMemory(&Info, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = Width;
    Info.bmiHeader.biHeight = -Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    Surface->Dc = CreateCompatibleDC(NULL);
    if (Surface->Dc == NULL)
        return FALSE;
    Surface->Bitmap = CreateDIBSection(Surface->Dc, &Info, DIB_RGB_COLORS, (void **)&Surface->Bits, NULL, 0);
    if (Surface->Bitmap == NULL)
    {
        DeleteDC(Surface->Dc);
        return FALSE;
    }
    Surface->Old = SelectObject(Surface->Dc, Surface->Bitmap);
    Surface->Width = Width;
    Surface->Height = Height;
    return TRUE;
}

static void
DestroySurface(SURFACE *Surface)
{
    SelectObject(Surface->Dc, Surface->Old);
    DeleteObject(Surface->Bitmap);
    DeleteDC(Surface->Dc);
}

static double
TrueCoverage(int x, int y, int cx, int cy, int Radius)
{
    int Inside = 0, sx, sy;

    if (Radius < 0)
        Radius = 0;
    for (sy = 0; sy < SHAPE_SAMPLES; ++sy)
    {
        for (sx = 0; sx < SHAPE_SAMPLES; ++sx)
        {
            double px = x + (sx + 0.5) / SHAPE_SAMPLES, py = y + (sy + 0.5) / SHAPE_SAMPLES;
            double dx = 0.0, dy = 0.0;

            if (px < 0.0 || py < 0.0 || px > cx || py > cy)
                continue;
            if (px < Radius)
                dx = Radius - px;
            else if (px > cx - Radius)
                dx = px - (cx - Radius);
            if (py < Radius)
                dy = Radius - py;
            else if (py > cy - Radius)
                dy = py - (cy - Radius);
            if (dx * dx + dy * dy <= (double)Radius * Radius)
                Inside++;
        }
    }
    return (double)Inside / (SHAPE_SAMPLES * SHAPE_SAMPLES);
}

static void
CheckShape(const char *Name, int cx, int cy, int Radius, BOOL Outline)
{
    SURFACE Surface;
    RECT Rect = { SHAPE_PAD, SHAPE_PAD, SHAPE_PAD + cx, SHAPE_PAD + cy };
    int x, y, Over = 0, Worst = 0, Partial = 0, Outside = 0, MirrorX = 0, MirrorY = 0;

    if (!CreateSurface(&Surface, cx + 2 * SHAPE_PAD, cy + 2 * SHAPE_PAD))
    {
        skip("%s: no drawing surface\n", Name);
        return;
    }
    ZeroMemory(Surface.Bits, (SIZE_T)Surface.Width * Surface.Height * sizeof(DWORD));
    ShellFillRoundRect(Surface.Dc, &Rect, Radius, RGB(0, 0, 255), Outline ? RGB(255, 0, 0) : RGB(0, 0, 255));
    GdiFlush();

    for (y = -SHAPE_PAD; y < cy + SHAPE_PAD; ++y)
    {
        for (x = -SHAPE_PAD; x < cx + SHAPE_PAD; ++x)
        {
            DWORD Pixel = Surface.Bits[(y + SHAPE_PAD) * Surface.Width + x + SHAPE_PAD] & 0x00FFFFFF;
            DWORD MirroredX = Surface.Bits[(y + SHAPE_PAD) * Surface.Width + (cx - 1 - x) + SHAPE_PAD] & 0x00FFFFFF;
            DWORD MirroredY = Surface.Bits[((cy - 1 - y) + SHAPE_PAD) * Surface.Width + x + SHAPE_PAD] & 0x00FFFFFF;
            double Outer = TrueCoverage(x, y, cx, cy, Radius);
            double Inner = Outline ? TrueCoverage(x - 1, y - 1, cx - 2, cy - 2, Radius - 1) : Outer;
            int Red = (int)((Pixel >> 16) & 0xFF), Blue = (int)(Pixel & 0xFF);
            int ErrorRed = abs(Red - (int)(255.0 * (Outer - Inner) + 0.5));
            int ErrorBlue = abs(Blue - (int)(255.0 * Inner + 0.5));
            int Error = max(ErrorRed, ErrorBlue);

            if (Error > Worst)
                Worst = Error;
            if (Error > SHAPE_TOLERANCE)
                Over++;
            if (Outer > 0.02 && Outer < 0.98 && Pixel != 0 && Pixel != 0x0000FF && Pixel != 0xFF0000)
                Partial++;
            if (Outer == 0.0 && Pixel != 0)
                Outside++;
            if (Pixel != MirroredX)
                MirrorX++;
            if (Pixel != MirroredY)
                MirrorY++;
        }
    }
    ok(Over == 0, "%s: %d pixels are more than %d away from the true coverage (worst %d)\n",
       Name, Over, SHAPE_TOLERANCE, Worst);
    ok(Partial >= 2 * Radius, "%s: %d partly covered edge pixels, expected at least %d\n", Name, Partial, 2 * Radius);
    ok(Outside == 0, "%s: %d pixels drawn outside the shape\n", Name, Outside);
    ok(MirrorX == 0, "%s: %d pixels differ from their left-right mirror\n", Name, MirrorX);
    ok(MirrorY == 0, "%s: %d pixels differ from their top-bottom mirror\n", Name, MirrorY);
    DestroySurface(&Surface);
}

static void
CheckBackground(void)
{
    SURFACE Surface;
    RECT Rect = { SHAPE_PAD, SHAPE_PAD, SHAPE_PAD + 40, SHAPE_PAD + 40 };
    int x, y, Changed = 0, Unfilled = 0;

    if (!CreateSurface(&Surface, 40 + 2 * SHAPE_PAD, 40 + 2 * SHAPE_PAD))
    {
        skip("no drawing surface\n");
        return;
    }
    for (y = 0; y < Surface.Height; ++y)
        for (x = 0; x < Surface.Width; ++x)
            Surface.Bits[y * Surface.Width + x] = (DWORD)((x * 5) << 16 | (y * 5) << 8 | 0x40);
    ShellFillRoundRect(Surface.Dc, &Rect, 20, RGB(255, 255, 255), RGB(255, 255, 255));
    GdiFlush();
    for (y = -SHAPE_PAD; y < 40 + SHAPE_PAD; ++y)
    {
        for (x = -SHAPE_PAD; x < 40 + SHAPE_PAD; ++x)
        {
            DWORD Pixel = Surface.Bits[(y + SHAPE_PAD) * Surface.Width + x + SHAPE_PAD] & 0x00FFFFFF;
            DWORD Before = (DWORD)(((x + SHAPE_PAD) * 5) << 16 | ((y + SHAPE_PAD) * 5) << 8 | 0x40);
            double Coverage = TrueCoverage(x, y, 40, 40, 20);

            if (Coverage == 0.0 && Pixel != Before)
                Changed++;
            if (Coverage == 1.0 && (255 - (int)(Pixel & 0xFF) > SHAPE_FILL_TOLERANCE ||
                                    255 - (int)((Pixel >> 8) & 0xFF) > SHAPE_FILL_TOLERANCE ||
                                    255 - (int)((Pixel >> 16) & 0xFF) > SHAPE_FILL_TOLERANCE))
                Unfilled++;
        }
    }
    ok(Changed == 0, "%d background pixels outside the circle changed\n", Changed);
    ok(Unfilled == 0, "%d pixels inside the circle are more than %d away from the fill colour\n",
       Unfilled, SHAPE_FILL_TOLERANCE);
    DestroySurface(&Surface);
}

static void
CheckAlpha(void)
{
    SURFACE Surface;
    RECT Rect = { SHAPE_PAD, SHAPE_PAD, SHAPE_PAD + 76, SHAPE_PAD + 30 };
    int x, y, Clear = 0, Touched = 0;

    if (!CreateSurface(&Surface, 76 + 2 * SHAPE_PAD, 30 + 2 * SHAPE_PAD))
    {
        skip("no drawing surface\n");
        return;
    }
    ZeroMemory(Surface.Bits, Surface.Width * Surface.Height * sizeof(DWORD));
    ShellFillRoundRect(Surface.Dc, &Rect, 15, RGB(250, 250, 252), RGB(200, 200, 210));
    GdiFlush();
    for (y = -SHAPE_PAD; y < 30 + SHAPE_PAD; ++y)
    {
        for (x = -SHAPE_PAD; x < 76 + SHAPE_PAD; ++x)
        {
            DWORD Alpha = Surface.Bits[(y + SHAPE_PAD) * Surface.Width + x + SHAPE_PAD] >> 24;
            double Coverage = TrueCoverage(x, y, 76, 30, 15);

            if (Coverage == 1.0 && Alpha != 255)
                Clear++;
            if (Coverage == 0.0 && Alpha != 0)
                Touched++;
        }
    }
    ok(Clear == 0, "%d pixels inside the pill stay see-through on a per-pixel alpha surface\n", Clear);
    ok(Touched == 0, "%d pixels outside the pill lost their alpha\n", Touched);
    DestroySurface(&Surface);
}

START_TEST(RoundShapes)
{
    CheckShape("user picture circle", 28, 28, 14, FALSE);
    CheckShape("small circle", 12, 12, 6, FALSE);
    CheckShape("power pill", 76, 30, 15, TRUE);
    CheckShape("hot row", 180, 42, 6, TRUE);
    CheckShape("search box", 400, 40, 8, TRUE);
    CheckShape("odd pill", 31, 31, 15, TRUE);
    CheckBackground();
    CheckAlpha();
}
