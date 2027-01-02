/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that composited theme text writes the alpha channel
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>
#include <vssym32.h>

#define WIDTH  120
#define HEIGHT 40

static void
DrawInto(HTHEME Theme, HDC Dc, DWORD *Bits, DWORD Background, COLORREF Color, DWORD Flags, RECT Rect)
{
    DTTOPTS Options = { sizeof(Options) };
    unsigned int i;
    HRESULT hr;

    for (i = 0; i < WIDTH * HEIGHT; i++)
        Bits[i] = Background;
    Options.dwFlags = DTT_COMPOSITED | DTT_TEXTCOLOR;
    Options.crText = Color;
    hr = DrawThemeTextEx(Theme, Dc, BP_PUSHBUTTON, PBS_NORMAL, L"Cancel", -1, Flags, &Rect, &Options);
    ok(hr == S_OK, "DrawThemeTextEx returned %#lx\n", hr);
    GdiFlush();
}

static void
Draw(HTHEME Theme, HDC Dc, DWORD *Bits, DWORD Background, COLORREF Color)
{
    RECT Rect = { 0, 0, WIDTH, HEIGHT };

    DrawInto(Theme, Dc, Bits, Background, Color, DT_CENTER | DT_VCENTER | DT_SINGLELINE, Rect);
}

static unsigned int
CountCovered(const DWORD *Bits, int Left, int Right)
{
    unsigned int Count = 0;
    int x, y;

    for (y = 0; y < HEIGHT; y++)
    {
        for (x = Left; x < Right; x++)
        {
            if (Bits[y * WIDTH + x] >> 24)
                Count++;
        }
    }
    return Count;
}

static void
TestRectangles(HTHEME Theme, HDC Dc, DWORD *Bits)
{
    static const RECT Right = { 60, 5, WIDTH, HEIGHT }, Narrow = { 30, 10, 32, 12 };
    unsigned int Count;

    DrawInto(Theme, Dc, Bits, 0, RGB(255, 255, 255), DT_LEFT | DT_SINGLELINE, Right);
    Count = CountCovered(Bits, 58, WIDTH);
    ok(Count > 20, "%u pixels in the rectangle\n", Count);
    Count = CountCovered(Bits, 0, 58);
    ok(Count == 0, "%u pixels left of the rectangle\n", Count);

    DrawInto(Theme, Dc, Bits, 0, RGB(255, 255, 255), DT_LEFT | DT_SINGLELINE, Narrow);
    Count = CountCovered(Bits, 0, WIDTH);
    ok(Count <= 4, "%u pixels with clipping\n", Count);
    DrawInto(Theme, Dc, Bits, 0, RGB(255, 255, 255), DT_LEFT | DT_SINGLELINE | DT_NOCLIP, Narrow);
    Count = CountCovered(Bits, 0, WIDTH);
    ok(Count <= 4, "%u pixels with DT_NOCLIP\n", Count);
}

static void
TestMirrored(HTHEME Theme, HDC Dc, DWORD *Bits)
{
    static const RECT Rect = { 60, 5, WIDTH, HEIGHT };
    static DWORD Plain[WIDTH * HEIGHT];
    unsigned int Count, Same = 0, Flipped = 0;
    int First[2] = { WIDTH, WIDTH }, Last[2] = { -1, -1 };
    int x, y;
    DWORD Layout;

    DrawInto(Theme, Dc, Bits, 0, RGB(255, 255, 255), DT_LEFT | DT_SINGLELINE, Rect);
    memcpy(Plain, Bits, sizeof(Plain));
    Layout = SetLayout(Dc, LAYOUT_RTL);
    ok(Layout != GDI_ERROR, "SetLayout failed\n");
    DrawInto(Theme, Dc, Bits, 0, RGB(255, 255, 255), DT_LEFT | DT_SINGLELINE, Rect);
    SetLayout(Dc, Layout);

    Count = CountCovered(Bits, 0, 62);
    ok(Count > 20, "%u pixels in the mirrored rectangle\n", Count);
    Count = CountCovered(Bits, 62, WIDTH);
    ok(Count == 0, "%u pixels outside the mirrored rectangle\n", Count);

    for (y = 0; y < HEIGHT; y++)
    {
        for (x = 0; x < WIDTH; x++)
        {
            if (Plain[y * WIDTH + x] >> 24)
            {
                First[0] = min(First[0], x);
                Last[0] = max(Last[0], x);
            }
            if (Bits[y * WIDTH + x] >> 24)
            {
                First[1] = min(First[1], x);
                Last[1] = max(Last[1], x);
            }
        }
    }
    trace("plain %d to %d, mirrored %d to %d\n", First[0], Last[0], First[1], Last[1]);
    ok(Last[1] - First[1] == Last[0] - First[0], "the text is from %d to %d, not as wide as from %d to %d\n",
       First[1], Last[1], First[0], Last[0]);
    ok(Last[1] > 50, "the text ends at %d, not at the right edge\n", Last[1]);
    for (y = 0; y < HEIGHT; y++)
    {
        for (x = 0; x <= Last[0] - First[0] && First[1] + x < WIDTH; x++)
        {
            DWORD Wanted = Plain[y * WIDTH + First[0] + x];

            if (Last[1] < 0)
                continue;
            if (Bits[y * WIDTH + First[1] + x] != Wanted)
                Same++;
            if (Bits[y * WIDTH + Last[1] - x] != Wanted)
                Flipped++;
        }
    }
    trace("%u pixels differ, %u when flipped\n", Same, Flipped);
    ok(Same < Flipped, "%u pixels differ, %u when flipped\n", Same, Flipped);
}

START_TEST(CompositedText)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 32, BI_RGB } };
    unsigned int i, Covered, Solid, Bad, Changed;
    HBITMAP Bitmap;
    HTHEME Theme;
    HGDIOBJ Old;
    DWORD *Bits;
    HDC Dc;

    Theme = OpenThemeData(NULL, L"Button");
    if (!Theme)
    {
        skip("No active theme\n");
        return;
    }
    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Bitmap != NULL, "no bitmap\n");
    Old = SelectObject(Dc, Bitmap);

    Draw(Theme, Dc, Bits, 0, RGB(255, 0, 0));
    for (i = 0, Covered = 0, Solid = 0, Bad = 0; i < WIDTH * HEIGHT; i++)
    {
        BYTE Alpha = Bits[i] >> 24;
        BYTE Red = Bits[i] >> 16;

        if (Alpha)
            Covered++;
        if (Alpha > 200)
            Solid++;
        if (Red > Alpha || (Bits[i] & 0xFFFF))
            Bad++;
    }
    ok(Covered > 20, "%u pixels have an alpha\n", Covered);
    ok(Covered < WIDTH * HEIGHT / 4, "%u pixels have an alpha\n", Covered);
    ok(Solid > 0, "no nearly opaque pixel\n");
    ok(Bad == 0, "%u pixels are not premultiplied red\n", Bad);
    ok(Bits[0] == 0, "corner %#lx\n", Bits[0]);

    Draw(Theme, Dc, Bits, 0xFF0000FF, RGB(255, 255, 255));
    for (i = 0, Bad = 0, Changed = 0; i < WIDTH * HEIGHT; i++)
    {
        if ((Bits[i] >> 24) != 0xFF)
            Bad++;
        if (Bits[i] != 0xFF0000FF)
            Changed++;
    }
    ok(Bad == 0, "%u pixels lost their opacity\n", Bad);
    ok(Changed > 20, "%u pixels changed\n", Changed);
    ok(Bits[0] == 0xFF0000FF, "corner %#lx\n", Bits[0]);

    TestRectangles(Theme, Dc, Bits);
    TestMirrored(Theme, Dc, Bits);

    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    CloseThemeData(Theme);
}
