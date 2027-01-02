/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Coordinates and clip regions of mirrored device contexts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef struct _MAPPING
{
    LONG Width, WindowExtent, ViewportExtent, WindowOrigin, ViewportOrigin;
    LONG Device[2];
    LONG Logical[2];
} MAPPING;

/* Device[]: logical 0 and 10. Logical[]: device 30 and 31 */
static const MAPPING Mappings[] =
{
    { 100, 1, 1, 0, 0, { 99, 89 }, { 69, 68 } },
    { 101, 1, 1, 0, 0, { 100, 90 }, { 70, 69 } },
    { 100, 1, 1, -7, 0, { 92, 82 }, { 62, 61 } },
    { 100, 1, 1, 7, 0, { 106, 96 }, { 76, 75 } },
    { 100, 1, 1, 7, 5, { 101, 91 }, { 71, 70 } },
    { 100, 1, 1, -7, -5, { 97, 87 }, { 67, 66 } },
    { 100, 1, 2, 0, 0, { 98, 78 }, { 34, 33 } },
    { 101, 1, 2, 0, 0, { 100, 80 }, { 35, 34 } },
    { 100, 1, -2, 0, 0, { 98, 118 }, { -34, -33 } },
    { 101, 1, -2, 0, 0, { 100, 120 }, { -35, -34 } },
    { 100, 1, -3, 0, 0, { 99, 129 }, { -23, -23 } },
    { 101, 1, -3, 0, 0, { 99, 129 }, { -23, -23 } },
    { 100, 2, 1, 0, 0, { 99, 94 }, { 138, 136 } },
    { 100, 3, 1, 0, 0, { 99, 96 }, { 207, 204 } },
    { 100, 3, 2, 0, 0, { 99, 92 }, { 103, 101 } },
    { 101, 3, 2, 0, 0, { 100, 93 }, { 105, 103 } },
    { 100, -1, 2, 0, 0, { 98, 118 }, { -34, -33 } },
    { 100, -3, 2, 0, 0, { 99, 105 }, { -103, -101 } },
    { 101, -3, 2, 0, 0, { 100, 107 }, { -105, -103 } },
    { 100, 7, 3, 0, 0, { 99, 95 }, { 161, 159 } },
    { 101, 7, -3, 0, 0, { 100, 104 }, { -163, -161 } },
    { 100, -7, -3, 0, 0, { 99, 95 }, { 161, 159 } },
};

static HDC
CreateMirroredDc(_In_ LONG Width, _In_ DWORD Layout, _Out_ HBITMAP *Bitmap)
{
    HDC Dc = CreateCompatibleDC(NULL);

    *Bitmap = CreateBitmap(Width, 50, 1, 32, NULL);
    ok(Dc != NULL && *Bitmap != NULL, "no memory DC\n");
    SelectObject(Dc, *Bitmap);
    SetLayout(Dc, Layout);
    return Dc;
}

static VOID
TestMappings(VOID)
{
    const MAPPING *Map;
    POINT Device[2], Logical[2];
    HBITMAP Bitmap;
    ULONG Index;
    HDC Dc;

    for (Index = 0; Index < _countof(Mappings); Index++)
    {
        Map = &Mappings[Index];
        winetest_push_context("width %ld, extents %ld/%ld, origins %ld %ld", Map->Width, Map->WindowExtent,
                              Map->ViewportExtent, Map->WindowOrigin, Map->ViewportOrigin);
        Dc = CreateMirroredDc(Map->Width, LAYOUT_RTL, &Bitmap);
        SetWindowExtEx(Dc, Map->WindowExtent, 1, NULL);
        SetViewportExtEx(Dc, Map->ViewportExtent, 1, NULL);
        SetWindowOrgEx(Dc, Map->WindowOrigin, 0, NULL);
        SetViewportOrgEx(Dc, Map->ViewportOrigin, 0, NULL);
        ZeroMemory(Logical, sizeof(Logical));
        Logical[1].x = 10;
        ok(LPtoDP(Dc, Logical, 2), "LPtoDP failed\n");
        ok_long(Logical[0].x, Map->Device[0]);
        ok_long(Logical[1].x, Map->Device[1]);
        ZeroMemory(Device, sizeof(Device));
        Device[0].x = 30;
        Device[1].x = 31;
        ok(DPtoLP(Dc, Device, 2), "DPtoLP failed\n");
        ok_long(Device[0].x, Map->Logical[0]);
        ok_long(Device[1].x, Map->Logical[1]);
        DeleteDC(Dc);
        DeleteObject(Bitmap);
        winetest_pop_context();
    }
}

static VOID
CheckClip(_In_ HDC Dc, _In_ PCSTR Step, _In_ LONG Left, _In_ LONG Top, _In_ LONG Right, _In_ LONG Bottom)
{
    HRGN Region = CreateRectRgn(0, 0, 0, 0);
    RECT Box;

    ok(GetClipRgn(Dc, Region) == 1, "%s: no clip region\n", Step);
    GetRgnBox(Region, &Box);
    ok(Box.left == Left && Box.top == Top && Box.right == Right && Box.bottom == Bottom,
       "%s: the clip region is %s\n", Step, wine_dbgstr_rect(&Box));
    DeleteObject(Region);
}

static VOID
TestClip(_In_ DWORD Layout)
{
    static const COLORREF Colors[2] = { RGB(0, 0, 0), RGB(255, 255, 255) };
    HRGN Region = CreateRectRgn(-9, -9, 130, 20);
    HRGN Part = CreateRectRgn(10, 5, 30, 20);
    HBITMAP Bitmap;
    LONG x;
    HDC Dc;

    winetest_push_context("layout %lu", Layout);
    Dc = CreateMirroredDc(100, Layout, &Bitmap);

    ok_int(IntersectClipRect(Dc, -5, -5, 8, 8), COMPLEXREGION);
    CheckClip(Dc, "a rectangle over the first corner", -5, -5, 8, 8);
    SelectClipRgn(Dc, NULL);
    ok_int(IntersectClipRect(Dc, 90, 5, 120, 60), COMPLEXREGION);
    CheckClip(Dc, "a rectangle over the last corner", 90, 5, 120, 60);
    SelectClipRgn(Dc, NULL);
    ok_int(IntersectClipRect(Dc, 120, 5, 130, 60), COMPLEXREGION);
    CheckClip(Dc, "a rectangle outside", 120, 5, 130, 60);
    SelectClipRgn(Dc, NULL);
    ok_int(ExcludeClipRect(Dc, 90, 0, 120, 60), COMPLEXREGION);
    CheckClip(Dc, "a rectangle left out", 0, 0, 90, 50);

    ok_int(SelectClipRgn(Dc, Region), SIMPLEREGION);
    CheckClip(Dc, "SelectClipRgn", -9, -9, 130, 20);
    SelectClipRgn(Dc, NULL);
    ok_int(ExtSelectClipRgn(Dc, Region, RGN_AND), SIMPLEREGION);
    CheckClip(Dc, "RGN_AND", -9, -9, 130, 20);
    SelectClipRgn(Dc, NULL);
    ok_int(ExtSelectClipRgn(Dc, Region, RGN_OR), SIMPLEREGION);
    CheckClip(Dc, "RGN_OR", -9, -9, 130, 50);
    SelectClipRgn(Dc, NULL);
    ok_int(ExtSelectClipRgn(Dc, Region, RGN_DIFF), SIMPLEREGION);
    CheckClip(Dc, "RGN_DIFF", 0, 20, 100, 50);

    SelectClipRgn(Dc, NULL);
    PatBlt(Dc, 0, 0, 100, 50, BLACKNESS);
    ok_int(SelectClipRgn(Dc, Part), SIMPLEREGION);
    PatBlt(Dc, 0, 0, 100, 50, WHITENESS);
    SelectClipRgn(Dc, NULL);
    for (x = 0; x < 100; x++)
        ok(GetPixel(Dc, x, 10) == Colors[x >= 10 && x < 30], "column %ld is %#lx\n", x, GetPixel(Dc, x, 10));

    DeleteDC(Dc);
    DeleteObject(Bitmap);
    DeleteObject(Part);
    DeleteObject(Region);
    winetest_pop_context();
}

START_TEST(MirroredMapping)
{
    TestMappings();
    TestClip(0);
    TestClip(LAYOUT_RTL);
}
