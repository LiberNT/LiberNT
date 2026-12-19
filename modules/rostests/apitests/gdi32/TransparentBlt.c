/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for GdiTransparentBlt
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define KEEP 0x11223344
#define KEY RGB(0xFF, 0x00, 0xFF)

typedef struct _TB_SURFACE
{
    HDC Dc;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    PULONG Bits;
} TB_SURFACE;

static BOOL
CreateSurface(TB_SURFACE *Surface, LONG Width, LONG Height)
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
DestroySurface(TB_SURFACE *Surface)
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
CheckRow(PCSTR Name, const ULONG *Bits, const ULONG *Expected, ULONG Count)
{
    ULONG i;

    for (i = 0; i < Count; i++)
        ok(Bits[i] == Expected[i], "%s: pixel %lu is 0x%08lx, expected 0x%08lx\n", Name, i, Bits[i], Expected[i]);
}

static VOID
Test_Basic(VOID)
{
    static const ULONG Copy[4] = { 0x00102030, KEEP, 0x00405060, KEEP };
    static const ULONG Stretch[4] = { 0x00102030, 0x00102030, KEEP, KEEP };
    static const ULONG Alpha[4] = { KEEP, 0x00405060, KEEP, KEEP };
    TB_SURFACE Dst, Src;
    BOOL Ret;

    ok(CreateSurface(&Dst, 4, 1), "dest surface\n");
    ok(CreateSurface(&Src, 4, 1), "source surface\n");

    Fill(Dst.Bits, 4, KEEP);
    Src.Bits[0] = 0x00102030;
    Src.Bits[1] = 0x00FF00FF;
    Src.Bits[2] = 0x00405060;
    Src.Bits[3] = 0x00FF00FF;
    SetLastError(0xDEADBEEF);
    Ret = GdiTransparentBlt(Dst.Dc, 0, 0, 4, 1, Src.Dc, 0, 0, 4, 1, KEY);
    ok(Ret == TRUE, "copy returned %d\n", Ret);
    ok_err(0xDEADBEEF);
    CheckRow("copy", Dst.Bits, Copy, 4);

    Fill(Dst.Bits, 4, KEEP);
    Src.Bits[0] = 0x00102030;
    Src.Bits[1] = 0x00FF00FF;
    Ret = GdiTransparentBlt(Dst.Dc, 0, 0, 4, 1, Src.Dc, 0, 0, 2, 1, KEY);
    ok(Ret == TRUE, "stretch returned %d\n", Ret);
    CheckRow("stretch", Dst.Bits, Stretch, 4);

    /* the alpha byte takes no part in the comparison and is not copied */
    Fill(Dst.Bits, 4, KEEP);
    Src.Bits[0] = 0xFFFF00FF;
    Src.Bits[1] = 0x80405060;
    Src.Bits[2] = 0x00FF00FF;
    Src.Bits[3] = 0x01FF00FF;
    Ret = GdiTransparentBlt(Dst.Dc, 0, 0, 4, 1, Src.Dc, 0, 0, 4, 1, KEY);
    ok(Ret == TRUE, "alpha returned %d\n", Ret);
    CheckRow("alpha", Dst.Bits, Alpha, 4);

    DestroySurface(&Src);
    DestroySurface(&Dst);
}

static VOID
Test_Parameters(VOID)
{
    static const struct
    {
        INT DstX, DstY, DstCx, DstCy, SrcX, SrcY, SrcCx, SrcCy;
        BOOL Result;
        DWORD Error;
    } Tests[] =
    {
        { 0, 0, 4, 1, 0, 0, 4, 1, TRUE, 0xDEADBEEF },
        { 0, 0, -4, 1, 0, 0, 4, 1, FALSE, 0xDEADBEEF },
        { 0, 0, 4, -1, 0, 0, 4, 1, FALSE, 0xDEADBEEF },
        { 0, 0, 4, 1, 0, 0, -4, 1, FALSE, 0xDEADBEEF },
        { 0, 0, 4, 1, 0, 0, 4, -1, FALSE, 0xDEADBEEF },
        { 0, 0, 0, 1, 0, 0, 4, 1, FALSE, 0xDEADBEEF },
        { 0, 0, 4, 1, 0, 0, 0, 1, FALSE, 0xDEADBEEF },
        { 0, 0, 4, 1, 1, 0, 4, 1, FALSE, ERROR_INVALID_PARAMETER },
        { 0, 0, 4, 1, -1, 0, 4, 1, FALSE, ERROR_INVALID_PARAMETER },
        { 0, 0, 4, 1, 0, 1, 4, 1, FALSE, ERROR_INVALID_PARAMETER },
        { 2, 0, 4, 1, 0, 0, 4, 1, TRUE, 0xDEADBEEF },
        { -2, 0, 4, 1, 0, 0, 4, 1, TRUE, 0xDEADBEEF },
        { 8, 0, 4, 1, 0, 0, 4, 1, TRUE, 0xDEADBEEF },
    };
    TB_SURFACE Dst, Src;
    ULONG i;
    BOOL Ret;

    ok(CreateSurface(&Dst, 4, 1), "dest surface\n");
    ok(CreateSurface(&Src, 4, 1), "source surface\n");
    Fill(Src.Bits, 4, 0x00102030);

    for (i = 0; i < _countof(Tests); i++)
    {
        SetLastError(0xDEADBEEF);
        Ret = GdiTransparentBlt(Dst.Dc, Tests[i].DstX, Tests[i].DstY, Tests[i].DstCx, Tests[i].DstCy, Src.Dc,
                                Tests[i].SrcX, Tests[i].SrcY, Tests[i].SrcCx, Tests[i].SrcCy, KEY);
        ok(Ret == Tests[i].Result, "test %lu: returned %d\n", i, Ret);
        ok(GetLastError() == Tests[i].Error, "test %lu: error %lu\n", i, GetLastError());
    }

    Fill(Dst.Bits, 4, KEEP);
    Ret = GdiTransparentBlt(Dst.Dc, 2, 0, 4, 1, Src.Dc, 0, 0, 4, 1, KEY);
    ok(Ret == TRUE, "clipped returned %d\n", Ret);
    ok(Dst.Bits[0] == KEEP && Dst.Bits[1] == KEEP, "clipped: left pixels 0x%08lx 0x%08lx\n", Dst.Bits[0], Dst.Bits[1]);
    ok(Dst.Bits[2] == 0x00102030 && Dst.Bits[3] == 0x00102030, "clipped: right pixels 0x%08lx 0x%08lx\n",
       Dst.Bits[2], Dst.Bits[3]);

    SetLastError(0xDEADBEEF);
    Ret = GdiTransparentBlt(Dst.Dc, 0, 0, 4, 1, NULL, 0, 0, 4, 1, KEY);
    ok(Ret == FALSE, "NULL source returned %d\n", Ret);
    ok_err(0xDEADBEEF);

    SetLastError(0xDEADBEEF);
    Ret = GdiTransparentBlt((HDC)0x123456, 0, 0, 4, 1, Src.Dc, 0, 0, 4, 1, KEY);
    ok(Ret == FALSE, "invalid dest returned %d\n", Ret);
    ok_err(ERROR_INVALID_HANDLE);

    SetLastError(0xDEADBEEF);
    Ret = GdiTransparentBlt(Dst.Dc, 0, 0, 4, 1, (HDC)0x123456, 0, 0, 4, 1, KEY);
    ok(Ret == FALSE, "invalid source returned %d\n", Ret);
    ok_err(ERROR_INVALID_PARAMETER);

    DestroySurface(&Src);
    DestroySurface(&Dst);
}

static VOID
Test_Palette(VOID)
{
    struct
    {
        BITMAPINFOHEADER Header;
        RGBQUAD Colors[4];
    } Info = {{sizeof(BITMAPINFOHEADER), 4, -1, 1, 8, BI_RGB, 0, 0, 0, 4, 0},
              {{0x30, 0x20, 0x10, 0}, {0xFF, 0x00, 0xFF, 0}, {0x60, 0x50, 0x40, 0}, {0xFE, 0x01, 0xFE, 0}}};
    static const ULONG Exact[4] = { 0x00102030, KEEP, 0x00405060, 0x00FE01FE };
    static const ULONG Index[4] = { 0x00102030, 0x00FF00FF, 0x00405060, KEEP };
    TB_SURFACE Dst;
    HDC SrcDc;
    HBITMAP SrcBitmap;
    HGDIOBJ Old;
    PBYTE Bits;
    BOOL Ret;

    ok(CreateSurface(&Dst, 4, 1), "dest surface\n");
    SrcDc = CreateCompatibleDC(NULL);
    SrcBitmap = CreateDIBSection(SrcDc, (PBITMAPINFO)&Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    ok(SrcBitmap != NULL, "8 bpp source\n");
    Old = SelectObject(SrcDc, SrcBitmap);
    Bits[0] = 0;
    Bits[1] = 1;
    Bits[2] = 2;
    Bits[3] = 3;

    /* the key is a color, compared with the color of each source pixel */
    Fill(Dst.Bits, 4, KEEP);
    Ret = GdiTransparentBlt(Dst.Dc, 0, 0, 4, 1, SrcDc, 0, 0, 4, 1, KEY);
    ok(Ret == TRUE, "8 bpp returned %d\n", Ret);
    CheckRow("8 bpp", Dst.Bits, Exact, 4);

    /* a key with no exact entry selects the nearest entry */
    Fill(Dst.Bits, 4, KEEP);
    Ret = GdiTransparentBlt(Dst.Dc, 0, 0, 4, 1, SrcDc, 0, 0, 4, 1, RGB(0xFE, 0x02, 0xFD));
    ok(Ret == TRUE, "8 bpp nearest returned %d\n", Ret);
    CheckRow("8 bpp nearest", Dst.Bits, Index, 4);

    SelectObject(SrcDc, Old);
    DeleteObject(SrcBitmap);
    DeleteDC(SrcDc);
    DestroySurface(&Dst);
}

START_TEST(TransparentBlt)
{
    Test_Basic();
    Test_Parameters();
    Test_Palette();
}
