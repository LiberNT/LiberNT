/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for GdiGradientFill
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define KEEP 0x11223344

typedef struct _GF_SURFACE
{
    HDC Dc;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    PULONG Bits;
} GF_SURFACE;

static BOOL
CreateSurface(GF_SURFACE *Surface, LONG Width, LONG Height)
{
    BITMAPINFO Info = {{sizeof(BITMAPINFOHEADER), 0, 0, 1, 32, BI_RGB}};

    Info.bmiHeader.biWidth = Width;
    Info.bmiHeader.biHeight = -Height;
    Surface->Dc = CreateCompatibleDC(NULL);
    Surface->Bitmap = CreateDIBSection(Surface->Dc, &Info, DIB_RGB_COLORS, (PVOID *)&Surface->Bits, NULL, 0);
    if (Surface->Dc == NULL || Surface->Bitmap == NULL)
        return FALSE;
    Surface->Old = SelectObject(Surface->Dc, Surface->Bitmap);
    return TRUE;
}

static VOID
DestroySurface(GF_SURFACE *Surface)
{
    SelectObject(Surface->Dc, Surface->Old);
    DeleteObject(Surface->Bitmap);
    DeleteDC(Surface->Dc);
}

static VOID
Fill(PULONG Bits, ULONG Count, ULONG Value)
{
    ULONG i;

    for (i = 0; i < Count; i++)
        Bits[i] = Value;
}

static VOID
CheckPixels(PCSTR Name, const ULONG *Bits, const ULONG *Expected, ULONG Count)
{
    ULONG i;

    for (i = 0; i < Count; i++)
        ok(Bits[i] == Expected[i], "%s: pixel %lu is 0x%08lx, expected 0x%08lx\n", Name, i, Bits[i], Expected[i]);
}

static VOID
Test_Parameters(VOID)
{
    GRADIENT_RECT Rect[] = { { 0, 0 }, { 0, 1 }, { 2, 3 } };
    GRADIENT_TRIANGLE Tri[] = { { 0, 0, 0 }, { 0, 1, 2 }, { 0, 2, 1 }, { 0, 1, 3 } };
    TRIVERTEX Vt[3] = { { 2, 2, 0xff00, 0x0000, 0x0000, 0x8000 },
                        { 10, 10, 0x0000, 0xff00, 0x0000, 0x8000 },
                        { 20, 10, 0x0000, 0x0000, 0xff00, 0xff00 } };
    GF_SURFACE Surface;
    BOOL Ret;

    ok(CreateSurface(&Surface, 20, 20), "surface\n");

#define CHECK(Call, Expected, Error) \
    SetLastError(0xDEADBEEF); \
    Ret = Call; \
    ok(Ret == (Expected), "%s returned %d\n", #Call, Ret); \
    ok(GetLastError() == (Error), "%s: error %lu\n", #Call, GetLastError())

    CHECK(GdiGradientFill(Surface.Dc, Vt, 3, Rect, 1, GRADIENT_FILL_RECT_H), TRUE, 0xDEADBEEF);
    CHECK(GdiGradientFill(Surface.Dc, Vt, 3, Rect, 1, 3), FALSE, ERROR_INVALID_PARAMETER);
    CHECK(GdiGradientFill((HDC)0xdead, Vt, 3, Rect, 1, GRADIENT_FILL_RECT_H), FALSE, ERROR_INVALID_PARAMETER);
    CHECK(GdiGradientFill(NULL, NULL, 0, Rect, 1, GRADIENT_FILL_RECT_H), FALSE, ERROR_INVALID_PARAMETER);
    CHECK(GdiGradientFill(Surface.Dc, NULL, 0, Rect, 1, GRADIENT_FILL_RECT_H), FALSE, ERROR_INVALID_PARAMETER);
    CHECK(GdiGradientFill(Surface.Dc, NULL, 3, Rect, 1, GRADIENT_FILL_RECT_H), FALSE, ERROR_INVALID_PARAMETER);
    CHECK(GdiGradientFill(Surface.Dc, Vt, 3, NULL, 0, GRADIENT_FILL_RECT_H), FALSE, ERROR_INVALID_PARAMETER);
    CHECK(GdiGradientFill(Surface.Dc, Vt, 3, NULL, 1, GRADIENT_FILL_RECT_H), FALSE, ERROR_INVALID_PARAMETER);
    CHECK(GdiGradientFill(Surface.Dc, Vt, 3, Rect, 0, GRADIENT_FILL_RECT_H), FALSE, ERROR_INVALID_PARAMETER);
    CHECK(GdiGradientFill(Surface.Dc, Vt, 3, Rect, 3, GRADIENT_FILL_RECT_H), FALSE, 0xDEADBEEF);
    Rect[2].UpperLeft = Rect[2].LowerRight = 1;
    CHECK(GdiGradientFill(Surface.Dc, Vt, 3, Rect, 3, GRADIENT_FILL_RECT_H), TRUE, 0xDEADBEEF);
    CHECK(GdiGradientFill(Surface.Dc, Vt, 1, Rect, 1, GRADIENT_FILL_RECT_H), TRUE, 0xDEADBEEF);
    CHECK(GdiGradientFill(Surface.Dc, Vt, 1, Tri, 0, GRADIENT_FILL_TRIANGLE), FALSE, ERROR_INVALID_PARAMETER);
    CHECK(GdiGradientFill(Surface.Dc, Vt, 1, Tri, 1, GRADIENT_FILL_TRIANGLE), TRUE, 0xDEADBEEF);
    CHECK(GdiGradientFill(Surface.Dc, Vt, 3, Tri, 2, GRADIENT_FILL_TRIANGLE), TRUE, 0xDEADBEEF);
    CHECK(GdiGradientFill(Surface.Dc, Vt, 3, Tri, 3, GRADIENT_FILL_TRIANGLE), TRUE, 0xDEADBEEF);
    CHECK(GdiGradientFill(Surface.Dc, Vt, 3, Tri, 4, GRADIENT_FILL_TRIANGLE), FALSE, 0xDEADBEEF);
    Tri[3].Vertex3 = 1;
    CHECK(GdiGradientFill(Surface.Dc, Vt, 3, Tri, 4, GRADIENT_FILL_TRIANGLE), FALSE, 0xDEADBEEF);
    Tri[3].Vertex3 = 0;
    CHECK(GdiGradientFill(Surface.Dc, Vt, 3, Tri, 4, GRADIENT_FILL_TRIANGLE), FALSE, 0xDEADBEEF);
    Tri[3].Vertex1 = Tri[3].Vertex2 = Tri[3].Vertex3 = 1;
    CHECK(GdiGradientFill(Surface.Dc, Vt, 3, Tri, 4, GRADIENT_FILL_TRIANGLE), TRUE, 0xDEADBEEF);

#undef CHECK

    DestroySurface(&Surface);
}

static VOID
Test_Rect(VOID)
{
    static const ULONG Horizontal[6] = { KEEP, 0x00000000, 0x003f0000, 0x007f0000, 0x00bf0000, KEEP };
    static const ULONG Vertical[6] = { KEEP, 0x00000000, 0x00003f00, 0x00007f00, 0x0000bf00, KEEP };
    static const ULONG Alpha[6] = { KEEP, 0x00000000, 0x3f000000, 0x7f000000, 0xbf000000, KEEP };
    static const ULONG Reversed[6] = { KEEP, 0x00000000, 0x003f0000, 0x007f0000, 0x00bf0000, KEEP };
    TRIVERTEX Vt[2] = { { 1, 1, 0x0000, 0x0000, 0x0000, 0x0000 }, { 5, 5, 0xff00, 0xff00, 0xff00, 0xff00 } };
    GRADIENT_RECT Rect = { 0, 1 };
    GRADIENT_RECT Swapped = { 1, 0 };
    GF_SURFACE Row, Column;
    ULONG Vertices[6];
    ULONG i;
    BOOL Ret;

    ok(CreateSurface(&Row, 6, 6), "row surface\n");
    ok(CreateSurface(&Column, 6, 6), "column surface\n");

    Vt[1].Green = Vt[1].Blue = Vt[1].Alpha = 0;
    Fill(Row.Bits, 36, KEEP);
    Ret = GdiGradientFill(Row.Dc, Vt, 2, &Rect, 1, GRADIENT_FILL_RECT_H);
    ok(Ret == TRUE, "horizontal returned %d\n", Ret);
    CheckPixels("horizontal row 1", &Row.Bits[6], Horizontal, 6);
    CheckPixels("horizontal row 4", &Row.Bits[24], Horizontal, 6);
    ok(Row.Bits[0 * 6 + 2] == KEEP, "horizontal: row 0 drawn 0x%08lx\n", Row.Bits[2]);
    ok(Row.Bits[5 * 6 + 2] == KEEP, "horizontal: row 5 drawn 0x%08lx\n", Row.Bits[32]);

    Vt[1].Red = 0;
    Vt[1].Green = 0xff00;
    Fill(Column.Bits, 36, KEEP);
    Ret = GdiGradientFill(Column.Dc, Vt, 2, &Rect, 1, GRADIENT_FILL_RECT_V);
    ok(Ret == TRUE, "vertical returned %d\n", Ret);
    for (i = 0; i < 6; i++)
        Vertices[i] = Column.Bits[i * 6 + 2];
    CheckPixels("vertical column 2", Vertices, Vertical, 6);

    Vt[1].Green = 0;
    Vt[1].Alpha = 0xff00;
    Fill(Row.Bits, 36, KEEP);
    Ret = GdiGradientFill(Row.Dc, Vt, 2, &Rect, 1, GRADIENT_FILL_RECT_H);
    ok(Ret == TRUE, "alpha returned %d\n", Ret);
    CheckPixels("alpha row 1", &Row.Bits[6], Alpha, 6);

    /* a rectangle whose vertices are given in reverse order */
    Vt[1].Alpha = 0;
    Vt[1].Red = 0xff00;
    Fill(Row.Bits, 36, KEEP);
    Ret = GdiGradientFill(Row.Dc, Vt, 2, &Swapped, 1, GRADIENT_FILL_RECT_H);
    ok(Ret == TRUE, "swapped returned %d\n", Ret);
    CheckPixels("swapped row 1", &Row.Bits[6], Reversed, 6);

    /* the vertices are logical coordinates */
    SetViewportOrgEx(Row.Dc, 1, 0, NULL);
    Fill(Row.Bits, 36, KEEP);
    Ret = GdiGradientFill(Row.Dc, Vt, 2, &Rect, 1, GRADIENT_FILL_RECT_H);
    ok(Ret == TRUE, "offset returned %d\n", Ret);
    ok(Row.Bits[6 + 1] == KEEP, "offset: pixel 1 is 0x%08lx\n", Row.Bits[7]);
    ok(Row.Bits[6 + 2] == 0x00000000, "offset: pixel 2 is 0x%08lx\n", Row.Bits[8]);
    ok(Row.Bits[6 + 5] == 0x00bf0000, "offset: pixel 5 is 0x%08lx\n", Row.Bits[11]);
    SetViewportOrgEx(Row.Dc, 0, 0, NULL);

    DestroySurface(&Column);
    DestroySurface(&Row);
}

static VOID
Test_Triangle(VOID)
{
    static const ULONG Coverage[16] =
    {
        1, 1, 1, 1,
        1, 1, 1, 0,
        1, 1, 0, 0,
        1, 0, 0, 0,
    };
    TRIVERTEX Vt[3] = { { 0, 0, 0x8000, 0x0000, 0x0000, 0x0000 },
                        { 4, 0, 0x8000, 0x0000, 0x0000, 0x0000 },
                        { 0, 4, 0x8000, 0x0000, 0x0000, 0x0000 } };
    GRADIENT_TRIANGLE Tri = { 0, 1, 2 };
    GF_SURFACE Surface;
    ULONG i;
    BOOL Ret;

    ok(CreateSurface(&Surface, 4, 4), "surface\n");
    Fill(Surface.Bits, 16, KEEP);
    Ret = GdiGradientFill(Surface.Dc, Vt, 3, &Tri, 1, GRADIENT_FILL_TRIANGLE);
    ok(Ret == TRUE, "triangle returned %d\n", Ret);
    for (i = 0; i < 16; i++)
    {
        ok(Surface.Bits[i] == (Coverage[i] ? 0x00800000 : KEEP), "triangle: pixel %lu,%lu is 0x%08lx\n", i % 4, i / 4,
           Surface.Bits[i]);
    }

    Vt[1].Red = 0x0000;
    Vt[1].Blue = 0xff00;
    Fill(Surface.Bits, 16, KEEP);
    Ret = GdiGradientFill(Surface.Dc, Vt, 3, &Tri, 1, GRADIENT_FILL_TRIANGLE);
    ok(Ret == TRUE, "shaded returned %d\n", Ret);
    ok(Surface.Bits[0] == 0x00800000, "shaded: pixel 0,0 is 0x%08lx\n", Surface.Bits[0]);
    ok(Surface.Bits[1] == 0x0060003f, "shaded: pixel 1,0 is 0x%08lx\n", Surface.Bits[1]);
    ok(Surface.Bits[3] == 0x002000bf, "shaded: pixel 3,0 is 0x%08lx\n", Surface.Bits[3]);
    ok(Surface.Bits[4] == 0x00800000, "shaded: pixel 0,1 is 0x%08lx\n", Surface.Bits[4]);

    DestroySurface(&Surface);
}

START_TEST(GradientFill)
{
    Test_Parameters();
    Test_Rect();
    Test_Triangle();
}
