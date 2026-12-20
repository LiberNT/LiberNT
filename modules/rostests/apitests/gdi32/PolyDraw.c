/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test PolyDraw with many closed figures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define SIZE 64

static VOID TestCount(HDC hdc, ULONG Count, BOOL Bezier)
{
    POINT *Points, Position;
    BYTE *Types;
    ULONG i;
    BOOL Result;

    Points = HeapAlloc(GetProcessHeap(), 0, Count * sizeof(*Points));
    Types = HeapAlloc(GetProcessHeap(), 0, Count);
    ok(Points && Types, "Out of memory\n");
    if (!Points || !Types)
        return;
    for (i = 0; i < Count; i++)
    {
        Points[i].x = (i & 1) ? SIZE - 1 : 0;
        Points[i].y = i % SIZE;
        Types[i] = PT_LINETO | PT_CLOSEFIGURE;
    }
    if (Bezier)
    {
        for (i = 0; i < 3; i++)
        {
            Points[i].x = 20 * i;
            Points[i].y = 10 + i;
            Types[i] = PT_BEZIERTO;
        }
    }

    PatBlt(hdc, 0, 0, SIZE, SIZE, WHITENESS);
    MoveToEx(hdc, 5, 5, NULL);
    SetLastError(0xdeadbeef);
    Result = PolyDraw(hdc, Points, Types, Count);
    ok(Result == TRUE, "%lu points: PolyDraw returned %d, error %lu\n", Count, Result, GetLastError());
    ok(GetPixel(hdc, 5, 5) == RGB(0, 0, 0), "%lu points: the start is 0x%lx\n", Count, GetPixel(hdc, 5, 5));
    ok(GetCurrentPositionEx(hdc, &Position), "GetCurrentPositionEx failed\n");
    ok(Position.x == Points[Count - 1].x && Position.y == Points[Count - 1].y,
       "%lu points: the position is %ld,%ld, not %ld,%ld\n", Count,
       Position.x, Position.y, Points[Count - 1].x, Points[Count - 1].y);

    HeapFree(GetProcessHeap(), 0, Points);
    HeapFree(GetProcessHeap(), 0, Types);
}

START_TEST(PolyDraw)
{
    static const ULONG Counts[] = { 1, 2, 100, 298, 299, 300, 301, 400, 1000, 5000, 20000 };
    HBITMAP hbm;
    HDC hdc;
    ULONG i;

    hdc = CreateCompatibleDC(NULL);
    hbm = CreateBitmap(SIZE, SIZE, 1, 32, NULL);
    ok(hdc && hbm, "No bitmap: %lu\n", GetLastError());
    hbm = SelectObject(hdc, hbm);

    for (i = 0; i < _countof(Counts); i++)
    {
        TestCount(hdc, Counts[i], FALSE);
        if (Counts[i] >= 4)
            TestCount(hdc, Counts[i], TRUE);
    }

    DeleteObject(SelectObject(hdc, hbm));
    DeleteDC(hdc);
}
