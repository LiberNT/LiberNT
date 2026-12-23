/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the alignment of text when the layout of a DC changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CX 300
#define CY 40
#define PLACE 100

static DWORD *Bits;

static void
CheckPlace(HDC Dc, const char *Step, UINT Align, BOOL Mirrored)
{
    static const WCHAR Text[] = L"HHHH";
    RECT All = { 0, 0, CX, CY };
    INT x, y, First = CX, Last = -1, Left, Edge = Mirrored ? CX - PLACE : PLACE;
    SIZE Size;

    FillRect(Dc, &All, GetStockObject(WHITE_BRUSH));
    ok(GetTextExtentPoint32W(Dc, Text, 4, &Size), "no size\n");
    ok(ExtTextOutW(Dc, PLACE, 5, 0, NULL, Text, 4, NULL), "not drawn\n");
    GdiFlush();
    for (y = 0; y < CY; y++)
    {
        for (x = 0; x < CX; x++)
        {
            if ((Bits[y * CX + x] & 0xffffff) == 0xffffff)
                continue;
            First = min(First, x);
            Last = max(Last, x);
        }
    }
    if ((Align & TA_CENTER) == TA_CENTER)
        Left = Edge - Size.cx / 2;
    else
        Left = ((Align & TA_RIGHT) != 0) != Mirrored ? Edge - Size.cx : Edge;
    ok(First >= Left - 2 && Last <= Left + Size.cx + 2, "%s, align %#x: text from %d to %d instead of %d to %ld\n",
       Step, Align, First, Last, Left, Left + Size.cx);
    ok(GetTextAlign(Dc) == Align, "%s, align %#x: GetTextAlign returned %#x\n", Step, Align, GetTextAlign(Dc));
}

START_TEST(LayoutTextAlign)
{
    static const UINT Aligns[] = { TA_LEFT, TA_RIGHT, TA_CENTER };
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), CX, -CY, 1, 32, BI_RGB } };
    HBITMAP Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    UINT i, j;

    ok(Bitmap != NULL, "no bitmap\n");
    if (!Bitmap)
        return;
    for (i = 0; i < ARRAYSIZE(Aligns); i++)
    {
        HDC Dc = CreateCompatibleDC(NULL);
        HGDIOBJ Old = SelectObject(Dc, Bitmap);

        SetTextAlign(Dc, Aligns[i]);
        CheckPlace(Dc, "plain", Aligns[i], FALSE);
        SetLayout(Dc, LAYOUT_RTL);
        CheckPlace(Dc, "mirrored", Aligns[i], TRUE);
        SetLayout(Dc, LAYOUT_RTL);
        CheckPlace(Dc, "mirrored again", Aligns[i], TRUE);
        SetLayout(Dc, 0);
        CheckPlace(Dc, "plain again", Aligns[i], FALSE);
        SetLayout(Dc, LAYOUT_RTL);
        CheckPlace(Dc, "mirrored a second time", Aligns[i], TRUE);
        for (j = 0; j < ARRAYSIZE(Aligns); j++)
        {
            SetLayout(Dc, LAYOUT_RTL);
            SetTextAlign(Dc, Aligns[j]);
            CheckPlace(Dc, "aligned while mirrored", Aligns[j], TRUE);
            SetLayout(Dc, 0);
            CheckPlace(Dc, "aligned while mirrored, now plain", Aligns[j], FALSE);
        }
        SelectObject(Dc, Old);
        DeleteDC(Dc);
    }
    DeleteObject(Bitmap);
}
