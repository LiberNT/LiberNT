/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Extreme coordinates and sizes, and copies of a bitmap onto itself
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

#define SIDE 40

static ULONG *s_Bits;
static ULONG *s_OtherBits;

static HDC
MakeDc(ULONG **Bits, HBITMAP *Bitmap)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), SIDE, -SIDE, 1, 32, BI_RGB } };
    HDC Dc = CreateCompatibleDC(NULL);

    *Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)Bits, NULL, 0);
    SelectObject(Dc, *Bitmap);
    return Dc;
}

static void
Fill(ULONG *Bits)
{
    ULONG Index;

    for (Index = 0; Index < SIDE * SIDE; Index++)
        Bits[Index] = Index * 0x010305;
}

static ULONG
Differ(void)
{
    ULONG Index, Count = 0;

    GdiFlush();
    for (Index = 0; Index < SIDE * SIDE; Index++)
        Count += (s_Bits[Index] & 0xffffff) != (s_OtherBits[Index] & 0xffffff);
    return Count;
}

static void
TestStretchLimits(HDC Dc, HDC Other)
{
    /* The two rectangles, the result and how many pixels change */
    static const struct
    {
        INT Rects[8];
        BOOL Result;
        ULONG Changed;
    } Cases[] =
    {
        { { 0, 0, 10, 10, 0, 0, 10, 10 }, TRUE, 100 },
        { { 0, 0, 80, 10, 0, 0, 40, 10 }, TRUE, 400 },
        { { 0, 0, 8000, 10, 0, 0, 40, 10 }, TRUE, 400 },
        { { 0, 0, 0x7fff, 10, 0, 0, 40, 10 }, TRUE, 400 },
        { { 0, 0, 0x8000, 10, 0, 0, 40, 10 }, TRUE, 0 },
        { { 0, 0, 0x8000, 10, 0, 0, 0x8000, 10 }, TRUE, 400 },
        { { 0, 0, 0x8001, 10, 0, 0, 0x8001, 10 }, TRUE, 400 },
        { { SIDE, 0, -0x8001, 10, 0, 0, 40, 10 }, TRUE, 0 },
        { { 0, 0, 10, 0x8000, 0, 0, 10, 40 }, TRUE, 0 },
        { { 0, 0, 10, 0x8001, 0, 0, 10, 40 }, TRUE, 0 },
        { { 0, 0, 40, 10, 0, 0, 0x8001, 10 }, TRUE, 0 },
        { { 0, 0, 40, 10, 0, 0, 0x7fff, 10 }, TRUE, 0 },
        { { -0x8000, 0, 0x8010, 10, 0, 0, 40, 10 }, TRUE, 0 },
        { { 0, 0, 0x7fff, 10, 0, 0, 10, 10 }, TRUE, 400 },
        { { 0, 0, 20000, 10, 0, 0, 0x8001, 10 }, TRUE, 0 },
        { { 0, 0, 20000, 10, 0, 0, 0x8000, 10 }, TRUE, 0 },
        { { 0, 0, 20000, 10, 0, 0, 0x7fff, 10 }, TRUE, 240 },
        { { 0, 0, 20000, 10, 0, 0, 20001, 10 }, TRUE, 400 },
        { { 0, 0, 10, 20000, 0, 0, 10, 0x8000 }, TRUE, 0 },
        { { 0, 0, 10, 20000, 0, 0, 10, 0x7fff }, TRUE, 240 },
        { { 0, 0, 100, 10, 0, 0, 200, 10 }, TRUE, 200 },
        { { 0, 0, 0x8001, 10, 0, 0, 20, 20 }, TRUE, 0 },
        { { 0, 0, 0x8001, 10, 0, 0, 40, 10 }, TRUE, 0 },
        { { 0, 0, INT_MIN, 10, 1, 0, -1, 10 }, FALSE, 0 },
        { { 0, 0, 10, INT_MIN, 0, 1, 10, -1 }, FALSE, 0 },
        { { 0, 0, INT_MIN, INT_MIN, 1, 1, -1, -1 }, FALSE, 0 },
        { { 0, 0, 10, 10, 1, 0, INT_MIN, 10 }, TRUE, 0 },
        { { 0, 0, -1, 10, 1, 0, INT_MIN, 10 }, TRUE, 0 },
        { { 0, 0, INT_MAX, 10, 1, 0, 1, 10 }, FALSE, 0 },
        { { 0, 0, 100000, 10, 0, 0, 40, 10 }, TRUE, 0 },
        { { 0, 0, 100000000, 10, 0, 0, 40, 10 }, TRUE, 0 },
        { { -50000000, 0, 100000000, 10, 0, 0, 40, 10 }, TRUE, 0 },
    };
    ULONG Index, Changed, Pixel;
    DWORD Error;
    BOOL Ret;

    for (Index = 0; Index < _countof(Cases); Index++)
    {
        const INT *C = Cases[Index].Rects;

        Fill(s_OtherBits);
        memset(s_Bits, 0xff, SIDE * SIDE * 4);
        SetLastError(0xdeadbeef);
        Ret = StretchBlt(Dc, C[0], C[1], C[2], C[3], Other, C[4], C[5], C[6], C[7], SRCCOPY);
        Error = GetLastError();
        GdiFlush();
        for (Pixel = Changed = 0; Pixel < SIDE * SIDE; Pixel++)
            Changed += (s_Bits[Pixel] & 0xffffff) != 0xffffff;
        ok(Ret == Cases[Index].Result && Error == 0xdeadbeef, "stretch %lu: %d, error %lu\n", Index, Ret, Error);
        ok(Changed == Cases[Index].Changed, "stretch %lu: %lu pixels, expected %lu\n", Index, Changed, Cases[Index].Changed);
    }
}

static void
TestRleLimits(HDC Dc)
{
    static const LONG Sizes[][2] = { { 65536, 65537 }, { 65536, 65536 }, { 0x7fffffff, 2 }, { 0x7ffffffc, 0x7ffffffc } };
    static BYTE Runs[] = { 10, 0x77, 0, 0, 10, 0x77, 0, 1 };
    struct
    {
        BITMAPINFOHEADER Header;
        RGBQUAD Colors[256];
    } Info;
    HBITMAP Bitmap = CreateBitmap(SIDE, SIDE, 1, 32, NULL), Made;
    ULONG Index;
    DWORD Error;
    int Ret;

    for (Index = 0; Index < _countof(Sizes); Index++)
    {
        memset(&Info, 0, sizeof(Info));
        Info.Header.biSize = sizeof(Info.Header);
        Info.Header.biWidth = Sizes[Index][0];
        Info.Header.biHeight = Sizes[Index][1];
        Info.Header.biPlanes = 1;
        Info.Header.biBitCount = 8;
        Info.Header.biCompression = BI_RLE8;
        Info.Header.biSizeImage = sizeof(Runs);
        SetLastError(0xdeadbeef);
        Ret = SetDIBits(Dc, Bitmap, 0, Sizes[Index][1], Runs, (BITMAPINFO *)&Info, DIB_RGB_COLORS);
        Error = GetLastError();
        todo_if(is_reactos()) ok(Ret == Sizes[Index][1], "rle %lu: SetDIBits %d, error %lu\n", Index, Ret, Error);
        SetLastError(0xdeadbeef);
        Ret = SetDIBitsToDevice(Dc, 0, 0, SIDE, SIDE, 0, 0, 0, Sizes[Index][1], Runs, (BITMAPINFO *)&Info, DIB_RGB_COLORS);
        Error = GetLastError();
        todo_if(is_reactos()) ok(Ret == Sizes[Index][1], "rle %lu: SetDIBitsToDevice %d, error %lu\n", Index, Ret, Error);
        SetLastError(0xdeadbeef);
        Ret = StretchDIBits(Dc, 0, 0, SIDE, SIDE, 0, 0, SIDE, SIDE, Runs, (BITMAPINFO *)&Info, DIB_RGB_COLORS, SRCCOPY);
        Error = GetLastError();
        todo_if(is_reactos()) ok(Ret == Sizes[Index][1], "rle %lu: StretchDIBits %d, error %lu\n", Index, Ret, Error);
        SetLastError(0xdeadbeef);
        Made = CreateDIBitmap(Dc, &Info.Header, CBM_INIT, Runs, (BITMAPINFO *)&Info, DIB_RGB_COLORS);
        Error = GetLastError();
        ok(!Made && Error == ERROR_INVALID_PARAMETER, "rle %lu: CreateDIBitmap %p, error %lu\n", Index, Made, Error);
        DeleteObject(Made);
        SetLastError(0xdeadbeef);
        Made = CreateCompatibleBitmap(Dc, Sizes[Index][0], Sizes[Index][1]);
        Error = GetLastError();
        ok(!Made && Error == 0xdeadbeef, "rle %lu: CreateCompatibleBitmap %p, error %lu\n", Index, Made, Error);
        DeleteObject(Made);
    }
    DeleteObject(Bitmap);
}

static void
TestJustification(HDC Dc)
{
    static const INT Cases[][4] = { { 1, 1, 100, 3 }, { -1, 1, INT_MIN, 1 }, { -1, 1, INT_MIN, -1 }, { -1, 1, INT_MAX, 1 },
                                    { 1, -1, INT_MIN, -1 }, { 1, 1, INT_MIN, -1 }, { 1, 30000, INT_MAX, 7 } };
    static const INT Breaks[][7] =
    {
        { 100, 28, 4, 7, 11, 14, 18 },
        { 100, -28, -4, -7, -11, -14, -18 },
        { 7, 3, 2, 5, 7, 9, 12 },
        { -7, 3, -2, -5, -7, -9, -12 },
        { -3, 7, 0, -1, -1, -1, -2 },
        { 3, 7, 0, 1, 1, 2, 2 },
        { -1, 2, 0, -1, -1, -2, -2 },
        { 1, 2, 1, 1, 2, 2, 3 },
        { -1, 5, 0, 0, -1, -1, -1 },
        { 1, 5, 0, 0, 1, 1, 1 },
        { -9, 5, -2, -3, -5, -7, -9 },
        { -7, 2, -3, -7, -10, -14, -17 },
        { 17, 3, 6, 11, 17, 23, 28 },
        { -1, -1, 1, 2, 3, 4, 5 },
        { -5, -3, 2, 3, 5, 7, 8 },
        { -5, 0, 0, 0, 0, 0, 0 },
        { -100, 1, -4, -8, -12, -16, -20 },
        { 134217728, 1, -4, -8, -12, -16, -20 },
        { 268435456, 7, 0, 0, 0, 0, 0 },
    };
    static const LONG Extents[] = { 98, 31, 31, 31, 31, 31, 0 };
    INT Natural[11], Positions[11];
    ULONG Index, Break;
    DWORD Error;
    SIZE Size;
    BOOL Ret;

    SetMapMode(Dc, MM_ANISOTROPIC);
    for (Index = 0; Index < _countof(Cases); Index++)
    {
        SetWindowExtEx(Dc, Cases[Index][0], 1, NULL);
        SetViewportExtEx(Dc, Cases[Index][1], 1, NULL);
        SetLastError(0xdeadbeef);
        Ret = SetTextJustification(Dc, Cases[Index][2], Cases[Index][3]);
        Error = GetLastError();
        Size.cx = Size.cy = 0;
        GetTextExtentPoint32W(Dc, L"a b c", 5, &Size);
        ok(Ret && Error == 0xdeadbeef, "justification %lu: %d, error %lu\n", Index, Ret, Error);
        ok(Size.cx == Extents[Index], "justification %lu: extent %ld, expected %ld\n", Index, Size.cx, Extents[Index]);
    }
    SetWindowExtEx(Dc, 1, 1, NULL);
    SetViewportExtEx(Dc, 1, 1, NULL);
    SetTextJustification(Dc, 0, 0);
    GetTextExtentExPointW(Dc, L"a b c d e f", 11, 0, NULL, Natural, &Size);
    for (Index = 0; Index < _countof(Breaks); Index++)
    {
        const INT *C = Breaks[Index];

        SetTextJustification(Dc, C[0], C[1]);
        Ret = GetTextExtentExPointW(Dc, L"a b c d e f", 11, 0, NULL, Positions, &Size);
        ok(Ret, "breaks %lu: no extent\n", Index);
        for (Break = 0; Break < 5; Break++)
            Positions[Break] = Positions[Break * 2 + 1] - Natural[Break * 2 + 1];
        ok(!memcmp(Positions, C + 2, 5 * sizeof(INT)), "breaks %lu: %d %d %d %d %d\n", Index, Positions[0], Positions[1], Positions[2],
           Positions[3], Positions[4]);
    }
    SetTextJustification(Dc, 0, 0);
    SetMapMode(Dc, MM_TEXT);
}

static void
TestIsotropic(HDC Dc)
{
    static const INT Cases[][4] = { { 10, 1000, 40, 40 }, { 1000, 10, 40, 40 }, { 10, 1000, -40, 40 }, { 1000, 10, 40, -40 },
                                    { 1, 32000, 5, 5 }, { -32000, 1, 5, 5 } };
    ULONG Index;
    static const SIZE Expected[] = { { 0, 40 }, { 40, 0 }, { 0, 40 }, { 40, 0 }, { 0, 5 }, { 5, 0 } };
    SIZE Size;

    for (Index = 0; Index < _countof(Cases); Index++)
    {
        SetMapMode(Dc, MM_ISOTROPIC);
        SetWindowExtEx(Dc, Cases[Index][0], Cases[Index][1], NULL);
        SetViewportExtEx(Dc, Cases[Index][2], Cases[Index][3], NULL);
        GetViewportExtEx(Dc, &Size);
        ok(Size.cx == Expected[Index].cx && Size.cy == Expected[Index].cy, "isotropic %lu: %ld,%ld, expected %ld,%ld\n", Index,
           Size.cx, Size.cy, Expected[Index].cx, Expected[Index].cy);
        ok(Arc(Dc, 0, 0, 100, 100, 0, 0, 50, 50), "isotropic %lu: no arc\n", Index);
        SetMapMode(Dc, MM_TEXT);
    }
}

static void
TestOverlap(HDC Dc, HDC Other)
{
    static const INT Cases[][8] =
    {
        { 5, 5, 30, 30, 0, 0, 20, 20 },
        { 0, 0, 20, 20, 5, 5, 30, 30 },
        { 0, 0, 30, 30, 5, 5, 20, 20 },
        { SIDE - 1, 0, -SIDE, SIDE, 0, 0, SIDE, SIDE },
        { 0, 0, SIDE, SIDE, 0, 0, SIDE, SIDE },
        { 3, 2, 30, 30, 0, 0, 30, 30 },
    };
    ULONG Index, Kind;
    HDC Copy;
    HBITMAP CopyBitmap;
    ULONG *CopyBits;
    HRGN Region, Part;
    BOOL Ret;

    Copy = MakeDc(&CopyBits, &CopyBitmap);
    for (Kind = 0; Kind < 2; Kind++)
    {
        for (Index = 0; Index < _countof(Cases); Index++)
        {
            const INT *C = Cases[Index];

            if (Kind == 1 && C[2] < 0)
                continue;
            Fill(s_Bits);
            Fill(s_OtherBits);
            Fill(CopyBits);
            SetStretchBltMode(Dc, COLORONCOLOR);
            SetStretchBltMode(Other, COLORONCOLOR);
            if (Kind == 0)
            {
                Ret = StretchBlt(Dc, C[0], C[1], C[2], C[3], Dc, C[4], C[5], C[6], C[7], SRCCOPY) &&
                      StretchBlt(Other, C[0], C[1], C[2], C[3], Copy, C[4], C[5], C[6], C[7], SRCCOPY);
            }
            else
            {
                Ret = GdiTransparentBlt(Dc, C[0], C[1], C[2], C[3], Dc, C[4], C[5], C[6], C[7], 0x123456) &&
                      GdiTransparentBlt(Other, C[0], C[1], C[2], C[3], Copy, C[4], C[5], C[6], C[7], 0x123456);
            }
            if (Kind == 0)
                ok(Ret && Differ() == 0, "stretch onto itself %lu: %d, %lu pixels differ\n", Index, Ret, Differ());
            else
                ok(!Ret, "transparent copy onto itself %lu: %d\n", Index, Ret);
        }
    }

    Region = CreateRectRgn(0, 0, 0, 0);
    for (Index = 0; Index < SIDE; Index += 8)
    {
        Part = CreateRectRgn(Index, (Index / 8) % 2, Index + 8, SIDE);
        CombineRgn(Region, Region, Part, RGN_OR);
        DeleteObject(Part);
    }
    SelectClipRgn(Dc, Region);
    SelectClipRgn(Other, Region);
    for (Index = 0; Index < 9; Index++)
    {
        INT X = (INT)(Index % 3) * 5, Y = (INT)(Index / 3) * 5;

        Fill(s_Bits);
        Fill(s_OtherBits);
        Fill(CopyBits);
        BitBlt(Dc, X, Y, 30, 30, Dc, 5, 5, SRCCOPY);
        BitBlt(Other, X, Y, 30, 30, Copy, 5, 5, SRCCOPY);
        ok(Differ() == 0, "copy by %d,%d: %lu pixels differ\n", X - 5, Y - 5, Differ());
    }
    SelectClipRgn(Dc, NULL);
    SelectClipRgn(Other, NULL);
    DeleteObject(Region);
    DeleteDC(Copy);
    DeleteObject(CopyBitmap);
}

START_TEST(ExtremeValues)
{
    const char *Name;
    char **Arguments;
    int Count;
    HBITMAP Bitmap, OtherBitmap;
    HDC Dc = MakeDc(&s_Bits, &Bitmap), Other = MakeDc(&s_OtherBits, &OtherBitmap);

    Count = winetest_get_mainargs(&Arguments);
    /* A name on the command line runs one of them alone */
    Name = (Count >= 3) ? Arguments[2] : NULL;
    if (!Name || !strcmp(Name, "isotropic"))
        TestIsotropic(Dc);
    if (!Name || !strcmp(Name, "justification"))
        TestJustification(Dc);
    if (!Name || !strcmp(Name, "overlap"))
        TestOverlap(Dc, Other);
    if (!Name || !strcmp(Name, "stretch"))
        TestStretchLimits(Dc, Other);
    if (!Name || !strcmp(Name, "rle"))
        TestRleLimits(Dc);
    DeleteDC(Dc);
    DeleteDC(Other);
    DeleteObject(Bitmap);
    DeleteObject(OtherBitmap);
}
