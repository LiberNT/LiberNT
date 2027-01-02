/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests which pixels the inside of a polygon and of a path covers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define SIDE 48

static ULONG *s_Bits;

static
BOOLEAN
IsLeftOf(
    _In_ const POINT *From,
    _In_ const POINT *To,
    _In_ LONG X,
    _In_ LONG Y)
{
    const POINT *Upper = From->y < To->y ? From : To, *Lower = From->y < To->y ? To : From;

    if (Y < Upper->y || Y >= Lower->y)
        return FALSE;
    return ((LONGLONG)Lower->x - Upper->x) * ((LONGLONG)Y - Upper->y) <=
           ((LONGLONG)X - Upper->x) * ((LONGLONG)Lower->y - Upper->y);
}

/* The middle of a pixel has whole coordinates, and a pixel on a left or upper edge belongs to the shape */
static
BOOLEAN
IsInside(
    _In_reads_(Count) const POINT *Points,
    _In_ ULONG Count,
    _In_ BOOL Winding,
    _In_ LONG X,
    _In_ LONG Y)
{
    LONG Depth = 0;
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        const POINT *Next = &Points[(i + 1) % Count];

        if (IsLeftOf(&Points[i], Next, X, Y))
            Depth += !Winding || Next->y > Points[i].y ? 1 : -1;
    }
    return Winding ? Depth != 0 : (Depth & 1) != 0;
}

static
void
Compare(
    _In_ PCSTR Name,
    _In_reads_(Count) const POINT *Points,
    _In_ ULONG Count,
    _In_ BOOL Winding)
{
    LONG X, Y, Missing = 0, Extra = 0;

    GdiFlush();
    for (Y = 0; Y < SIDE; Y++)
    {
        for (X = 0; X < SIDE; X++)
        {
            BOOLEAN Expected = IsInside(Points, Count, Winding, X, Y), Drawn = (s_Bits[Y * SIDE + X] & 0xffffff) != 0;

            Missing += Expected && !Drawn;
            Extra += !Expected && Drawn;
        }
    }
    ok(!Missing && !Extra, "%s, %lu points from %ld,%ld %ld,%ld %ld,%ld: %ld pixels missing, %ld too many\n", Name, Count,
       Points[0].x, Points[0].y, Points[1].x, Points[1].y, Points[2].x, Points[2].y, Missing, Extra);
    ZeroMemory(s_Bits, SIDE * SIDE * sizeof(*s_Bits));
}

static
void
TestShape(
    _In_ HDC Dc,
    _In_ HBRUSH Brush,
    _In_reads_(Count) const POINT *Points,
    _In_ ULONG Count,
    _In_ BOOL Regions)
{
    BOOL Winding;
    HRGN Region;

    for (Winding = FALSE; Winding <= TRUE; Winding++)
    {
        SetPolyFillMode(Dc, Winding ? WINDING : ALTERNATE);

        ok(Polygon(Dc, Points, Count), "Polygon failed\n");
        Compare("Polygon", Points, Count, Winding);

        BeginPath(Dc);
        Polyline(Dc, Points, Count);
        CloseFigure(Dc);
        EndPath(Dc);
        ok(FillPath(Dc), "FillPath failed\n");
        Compare("FillPath", Points, Count, Winding);
        if (!Regions)
            continue;

        BeginPath(Dc);
        Polyline(Dc, Points, Count);
        CloseFigure(Dc);
        EndPath(Dc);
        Region = PathToRegion(Dc);
        ok(Region != NULL, "PathToRegion failed\n");
        FillRgn(Dc, Region, Brush);
        DeleteObject(Region);
        Compare("PathToRegion", Points, Count, Winding);

        Region = CreatePolygonRgn(Points, Count, Winding ? WINDING : ALTERNATE);
        ok(Region != NULL, "CreatePolygonRgn failed\n");
        FillRgn(Dc, Region, Brush);
        DeleteObject(Region);
        Compare("CreatePolygonRgn", Points, Count, Winding);
    }
}

START_TEST(PolygonFill)
{
    static const POINT Star[] = { { 24, 2 }, { 36, 45 }, { 3, 17 }, { 45, 18 }, { 9, 44 } };
    static const POINT Arrow[] = { { 4, 24 }, { 21, 5 }, { 21, 15 }, { 43, 11 }, { 43, 36 }, { 21, 31 }, { 21, 43 } };
    static const POINT Large[][3] =
    {
        { { -9000, 3 }, { 9000, 40 }, { -9000, 9000 } },
        { { 24, -30000 }, { 30000, 30000 }, { -30000, 29000 } },
        { { -1000000, -900000 }, { 1000000, 1000020 }, { -1000000, 1000000 } },
        { { -60000000, -60000000 }, { 60000000, 60000010 }, { -60000000, 60000000 } },
    };
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), SIDE, -SIDE, 1, 32, BI_RGB } };
    HBITMAP Bitmap, OldBitmap;
    HBRUSH Brush, OldBrush;
    HPEN OldPen;
    POINT Triangle[3];
    LONG i;
    HDC Dc;

    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&s_Bits, NULL, 0);
    ok(Bitmap != NULL, "CreateDIBSection failed\n");
    OldBitmap = SelectObject(Dc, Bitmap);
    OldPen = SelectObject(Dc, GetStockObject(NULL_PEN));
    Brush = CreateSolidBrush(RGB(0xff, 0, 0));
    OldBrush = SelectObject(Dc, Brush);
    ZeroMemory(s_Bits, SIDE * SIDE * sizeof(*s_Bits));

    TestShape(Dc, Brush, Star, ARRAYSIZE(Star), TRUE);
    TestShape(Dc, Brush, Arrow, ARRAYSIZE(Arrow), TRUE);
    for (i = 0; i <= 40; i++)
    {
        Triangle[0].x = 2 + i;
        Triangle[0].y = 3;
        Triangle[1].x = 44;
        Triangle[1].y = 43 - i / 2;
        Triangle[2].x = 5 + i / 3;
        Triangle[2].y = 40 - i / 5;
        TestShape(Dc, Brush, Triangle, ARRAYSIZE(Triangle), TRUE);
        Triangle[2].y = 3 + i;
        TestShape(Dc, Brush, Triangle, ARRAYSIZE(Triangle), TRUE);
    }

    for (i = 0; i < ARRAYSIZE(Large); i++)
        TestShape(Dc, Brush, Large[i], ARRAYSIZE(Large[i]), Large[i][0].x > -60000000);

    DeleteObject(SelectObject(Dc, OldBrush));
    SelectObject(Dc, OldPen);
    DeleteObject(SelectObject(Dc, OldBitmap));
    DeleteDC(Dc);
}
