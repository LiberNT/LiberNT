/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the painting parameters of BeginBufferedPaint
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include <apitest.h>

#include <wingdi.h>
#include <winuser.h>
#include <uxtheme.h>

#define CX 60
#define CY 30
#define BACKGROUND 0x000000FF

static const RECT Target = { 7, 4, 37, 20 };
static const RECT Exclude = { 10, 6, 15, 12 };

typedef struct _SURFACE
{
    HDC Dc;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    DWORD *Bits;
} SURFACE;

static BOOL
CreateSurface(_Out_ SURFACE *Surface, _In_ DWORD Layout)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), CX, -CY, 1, 32, BI_RGB } };
    UINT i;

    Surface->Dc = CreateCompatibleDC(NULL);
    Surface->Bitmap = CreateDIBSection(Surface->Dc, &Info, DIB_RGB_COLORS, (PVOID *)&Surface->Bits, NULL, 0);
    if (Surface->Dc == NULL || Surface->Bitmap == NULL)
    {
        DeleteObject(Surface->Bitmap);
        DeleteDC(Surface->Dc);
        return FALSE;
    }
    Surface->Old = SelectObject(Surface->Dc, Surface->Bitmap);
    for (i = 0; i < CX * CY; i++)
        Surface->Bits[i] = BACKGROUND;
    SetLayout(Surface->Dc, Layout);
    return TRUE;
}

static VOID
DeleteSurface(_In_ SURFACE *Surface)
{
    SelectObject(Surface->Dc, Surface->Old);
    DeleteObject(Surface->Bitmap);
    DeleteDC(Surface->Dc);
}

static UINT
CountWrongPixels(_In_ const SURFACE *Surface, _In_ BOOL Mirrored, _In_opt_ const RECT *Hole, _In_ DWORD Painted)
{
    UINT Count = 0;
    POINT Point;
    DWORD Expected;

    GdiFlush();
    for (Point.y = 0; Point.y < CY; Point.y++)
    {
        for (Point.x = 0; Point.x < CX; Point.x++)
        {
            Expected = PtInRect(&Target, Point) && !(Hole && PtInRect(Hole, Point)) ? Painted : BACKGROUND;
            Count += ((Surface->Bits[Point.y * CX + (Mirrored ? CX - 1 - Point.x : Point.x)] ^ Expected) & 0xFFFFFF) != 0;
        }
    }
    return Count;
}

static VOID
TestDrawing(_In_ BP_BUFFERFORMAT Format, _In_ BOOL Mirrored, _In_ BOOL UseExclude, _In_ BOOL UseBlend)
{
    RECT Hole = Exclude;
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 0x80, 0 };
    BP_PAINTPARAMS Params = { sizeof(Params), BPPF_ERASE, UseExclude ? &Hole : NULL, UseBlend ? &Blend : NULL };
    SURFACE Surface;
    HPAINTBUFFER Buffer;
    HDC Dc = NULL;
    HRGN Region;
    HRESULT Result;
    COLORREF Color;
    UINT Wrong;
    INT Clipped;

    if (!CreateSurface(&Surface, Mirrored ? LAYOUT_RTL : 0))
    {
        skip("no surface\n");
        return;
    }

    Buffer = BeginBufferedPaint(Surface.Dc, &Target, Format, &Params, &Dc);
    ok(Buffer != NULL && Dc != NULL, "format %d, mirrored %d, exclude %d, blend %d: no buffer\n",
       Format, Mirrored, UseExclude, UseBlend);
    if (Buffer == NULL || Dc == NULL)
    {
        DeleteSurface(&Surface);
        return;
    }

    if (Format == BPBF_DIB || Format == BPBF_TOPDOWNDIB)
    {
        Color = GetPixel(Dc, Exclude.left, Exclude.top);
        ok(Color == 0, "format %d, mirrored %d, exclude %d, blend %d: erased color %#lx\n",
           Format, Mirrored, UseExclude, UseBlend, Color);
    }

    SetRect(&Hole, 0, 0, CX, CY);
    Blend.SourceConstantAlpha = 0;
    FillRect(Dc, &Target, GetStockObject(WHITE_BRUSH));
    Color = GetPixel(Dc, Exclude.left, Exclude.top);
    ok(Color == RGB(255, 255, 255), "format %d, mirrored %d, exclude %d, blend %d: buffer color %#lx\n",
       Format, Mirrored, UseExclude, UseBlend, Color);

    Result = EndBufferedPaint(Buffer, TRUE);
    ok(Result == S_OK, "format %d, mirrored %d, exclude %d, blend %d: EndBufferedPaint returned %#lx\n",
       Format, Mirrored, UseExclude, UseBlend, Result);
    Wrong = CountWrongPixels(&Surface, Mirrored, UseExclude ? &Exclude : NULL, UseBlend ? 0x8080FF : 0xFFFFFF);
    ok(Wrong == 0, "format %d, mirrored %d, exclude %d, blend %d: %u wrong pixels\n",
       Format, Mirrored, UseExclude, UseBlend, Wrong);

    Region = CreateRectRgn(0, 0, 0, 0);
    Clipped = GetClipRgn(Surface.Dc, Region);
    ok(Clipped == 0, "format %d, mirrored %d, exclude %d, blend %d: GetClipRgn returned %d\n",
       Format, Mirrored, UseExclude, UseBlend, Clipped);
    DeleteObject(Region);
    DeleteSurface(&Surface);
}

static VOID
TestPixelAlpha(_In_ BP_BUFFERFORMAT Format)
{
    static const BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    BP_PAINTPARAMS Params = { sizeof(Params), 0, NULL, &Blend };
    SURFACE Surface;
    HPAINTBUFFER Buffer;
    RGBQUAD *Bits;
    HDC Dc;
    HRESULT Result;
    UINT Wrong;
    INT Stride, i;

    if (!CreateSurface(&Surface, 0))
    {
        skip("no surface\n");
        return;
    }

    Buffer = BeginBufferedPaint(Surface.Dc, &Target, Format, &Params, &Dc);
    ok(Buffer != NULL, "format %d: no buffer\n", Format);
    Result = GetBufferedPaintBits(Buffer, &Bits, &Stride);
    ok(Result == S_OK, "format %d: GetBufferedPaintBits returned %#lx\n", Format, Result);
    if (Result == S_OK)
    {
        for (i = 0; i < Stride * (Target.bottom - Target.top); i++)
            ((DWORD *)Bits)[i] = 0;
    }
    Result = EndBufferedPaint(Buffer, TRUE);
    ok(Result == S_OK, "format %d: EndBufferedPaint returned %#lx\n", Format, Result);
    Wrong = CountWrongPixels(&Surface, FALSE, NULL, BACKGROUND);
    ok(Wrong == 0, "format %d: %u pixels are not transparent\n", Format, Wrong);
    DeleteSurface(&Surface);
}

static VOID
TestInvalid(_In_ DWORD Size, _In_opt_ const RECT *Hole)
{
    BP_PAINTPARAMS Params = { Size, 0, Hole, NULL };
    SURFACE Surface;
    HPAINTBUFFER Buffer;
    HDC Dc = (HDC)(ULONG_PTR)0xdeadbeef;

    if (!CreateSurface(&Surface, 0))
    {
        skip("no surface\n");
        return;
    }

    Buffer = BeginBufferedPaint(Surface.Dc, &Target, BPBF_TOPDOWNDIB, &Params, &Dc);
    ok(Buffer == NULL, "size %lu, exclude %s: got a buffer\n", Size, wine_dbgstr_rect(Hole));
    ok(Dc == NULL, "size %lu, exclude %s: got dc %p\n", Size, wine_dbgstr_rect(Hole), Dc);
    if (Buffer != NULL)
        EndBufferedPaint(Buffer, FALSE);
    DeleteSurface(&Surface);
}

START_TEST(BufferedPaintParams)
{
    static const RECT Invalid[] = { { 0, 0, 0, 0 }, { 10, 6, 10, 12 }, { 10, 6, 15, 6 }, { 15, 6, 10, 12 }, { 10, 12, 15, 6 } };
    HRESULT Result;
    INT Format, i;

    Result = BufferedPaintInit();
    ok(Result == S_OK, "BufferedPaintInit returned %#lx\n", Result);

    for (Format = BPBF_COMPATIBLEBITMAP; Format <= BPBF_TOPDOWNMONODIB; Format++)
    {
        for (i = 0; i < 8; i++)
            TestDrawing(Format, (i & 4) != 0, (i & 1) != 0, (i & 2) != 0);
    }
    TestPixelAlpha(BPBF_DIB);
    TestPixelAlpha(BPBF_TOPDOWNDIB);

    TestInvalid(0, NULL);
    TestInvalid(sizeof(BP_PAINTPARAMS) - 1, NULL);
    TestInvalid(sizeof(BP_PAINTPARAMS) + 1, NULL);
    for (i = 0; i < _countof(Invalid); i++)
        TestInvalid(sizeof(BP_PAINTPARAMS), &Invalid[i]);

    BufferedPaintUnInit();
}
