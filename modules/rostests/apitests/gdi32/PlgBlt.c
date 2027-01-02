/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for PlgBlt
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define KEEP 0x11223344

typedef struct _PB_SURFACE
{
    HDC Dc;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    PULONG Bits;
} PB_SURFACE;

static BOOL
CreateSurface(PB_SURFACE *Surface, LONG Width, LONG Height)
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
DestroySurface(PB_SURFACE *Surface)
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

START_TEST(PlgBlt)
{
    static const ULONG Identity[16] =
    {
        0x01, 0x02, 0x03, 0x04,
        0x05, 0x06, 0x07, 0x08,
        KEEP, KEEP, KEEP, KEEP,
        KEEP, KEEP, KEEP, KEEP,
    };
    static const ULONG Mirror[16] =
    {
        KEEP, 0x04, 0x03, 0x02,
        KEEP, 0x08, 0x07, 0x06,
        KEEP, KEEP, KEEP, KEEP,
        KEEP, KEEP, KEEP, KEEP,
    };
    static const ULONG Flip[16] =
    {
        KEEP, KEEP, KEEP, KEEP,
        0x05, 0x06, 0x07, 0x08,
        0x01, 0x02, 0x03, 0x04,
        KEEP, KEEP, KEEP, KEEP,
    };
    static const ULONG Rotate[16] =
    {
        0x05, 0x01, KEEP, KEEP,
        0x06, 0x02, KEEP, KEEP,
        0x07, 0x03, KEEP, KEEP,
        0x08, 0x04, KEEP, KEEP,
    };
    static const ULONG Masked[16] =
    {
        0x01, KEEP, 0x03, KEEP,
        0x05, KEEP, 0x07, KEEP,
        KEEP, KEEP, KEEP, KEEP,
        KEEP, KEEP, KEEP, KEEP,
    };
    POINT Points[3];
    PB_SURFACE Dst, Src;
    HBITMAP Mask;
    WORD MaskBits[2] = { 0xAA, 0xAA };
    ULONG i;
    BOOL Ret;

    ok(CreateSurface(&Dst, 4, 4), "dest surface\n");
    ok(CreateSurface(&Src, 4, 2), "source surface\n");
    for (i = 0; i < 8; i++)
        Src.Bits[i] = i + 1;

    Points[0].x = 0; Points[0].y = 0;
    Points[1].x = 4; Points[1].y = 0;
    Points[2].x = 0; Points[2].y = 2;
    Fill(Dst.Bits, 16, KEEP);
    SetLastError(0xDEADBEEF);
    Ret = PlgBlt(Dst.Dc, Points, Src.Dc, 0, 0, 4, 2, NULL, 0, 0);
    ok(Ret == TRUE, "identity returned %d\n", Ret);
    ok_err(0xDEADBEEF);
    CheckPixels("identity", Dst.Bits, Identity, 16);

    Points[0].x = 4; Points[0].y = 0;
    Points[1].x = 0; Points[1].y = 0;
    Points[2].x = 4; Points[2].y = 2;
    Fill(Dst.Bits, 16, KEEP);
    Ret = PlgBlt(Dst.Dc, Points, Src.Dc, 0, 0, 4, 2, NULL, 0, 0);
    ok(Ret == TRUE, "mirror returned %d\n", Ret);
    CheckPixels("mirror", Dst.Bits, Mirror, 16);

    Points[0].x = 0; Points[0].y = 2;
    Points[1].x = 4; Points[1].y = 2;
    Points[2].x = 0; Points[2].y = 0;
    Fill(Dst.Bits, 16, KEEP);
    Ret = PlgBlt(Dst.Dc, Points, Src.Dc, 0, 0, 4, 2, NULL, 0, 0);
    ok(Ret == TRUE, "flip returned %d\n", Ret);
    CheckPixels("flip", Dst.Bits, Flip, 16);

    Points[0].x = 2; Points[0].y = 0;
    Points[1].x = 2; Points[1].y = 4;
    Points[2].x = 0; Points[2].y = 0;
    Fill(Dst.Bits, 16, KEEP);
    Ret = PlgBlt(Dst.Dc, Points, Src.Dc, 0, 0, 4, 2, NULL, 0, 0);
    ok(Ret == TRUE, "rotate returned %d\n", Ret);
    CheckPixels("rotate", Dst.Bits, Rotate, 16);

    Mask = CreateBitmap(4, 2, 1, 1, MaskBits);
    ok(Mask != NULL, "mask\n");
    Points[0].x = 0; Points[0].y = 0;
    Points[1].x = 4; Points[1].y = 0;
    Points[2].x = 0; Points[2].y = 2;
    Fill(Dst.Bits, 16, KEEP);
    Ret = PlgBlt(Dst.Dc, Points, Src.Dc, 0, 0, 4, 2, Mask, 0, 0);
    ok(Ret == TRUE, "masked returned %d\n", Ret);
    CheckPixels("masked", Dst.Bits, Masked, 16);
    DeleteObject(Mask);

    SetLastError(0xDEADBEEF);
    Ret = PlgBlt(Dst.Dc, Points, NULL, 0, 0, 4, 2, NULL, 0, 0);
    ok(Ret == FALSE, "NULL source returned %d\n", Ret);
    ok_err(0xDEADBEEF);

    DestroySurface(&Src);
    DestroySurface(&Dst);
}
