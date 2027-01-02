/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test for the widths of a range of glyphs, with and without a list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

START_TEST(GlyphRangeWidths)
{
    static const UINT Starts[] = { 3, 36, 70 }, Counts[] = { 1, 2, 7 };
    WORD Glyphs[7], Letter;
    ABC Range[7], List[7];
    INT RangeWidths[7], ListWidths[7];
    UINT Start, Count, i;
    HDC Dc = CreateCompatibleDC(NULL);
    HFONT Font = CreateFontW(-24, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, 0, 0, 0, L"Tahoma");
    HGDIOBJ Old = SelectObject(Dc, Font);

    for (Start = 0; Start < _countof(Starts); Start++)
    {
        for (Count = 0; Count < _countof(Counts); Count++)
        {
            for (i = 0; i < Counts[Count]; i++)
                Glyphs[i] = (WORD)(Starts[Start] + i);
            memset(Range, 0x55, sizeof(Range));
            memset(List, 0xAA, sizeof(List));
            ok(GetCharABCWidthsI(Dc, Starts[Start], Counts[Count], NULL, Range), "%u, %u: no ABC widths\n", Starts[Start], Counts[Count]);
            ok(GetCharABCWidthsI(Dc, 0, Counts[Count], Glyphs, List), "%u, %u: no ABC widths of the list\n", Starts[Start], Counts[Count]);
            ok(!memcmp(Range, List, Counts[Count] * sizeof(ABC)), "%u, %u: other ABC widths\n", Starts[Start], Counts[Count]);
            if (Counts[Count] < _countof(Range))
                ok(Range[Counts[Count]].abcB == 0x55555555, "%u, %u: written behind the end\n", Starts[Start], Counts[Count]);

            memset(RangeWidths, 0x55, sizeof(RangeWidths));
            memset(ListWidths, 0xAA, sizeof(ListWidths));
            ok(GetCharWidthI(Dc, Starts[Start], Counts[Count], NULL, RangeWidths), "%u, %u: no widths\n", Starts[Start], Counts[Count]);
            ok(GetCharWidthI(Dc, 0, Counts[Count], Glyphs, ListWidths), "%u, %u: no widths of the list\n", Starts[Start], Counts[Count]);
            ok(!memcmp(RangeWidths, ListWidths, Counts[Count] * sizeof(INT)), "%u, %u: other widths\n", Starts[Start], Counts[Count]);
        }
    }

    ok(GetGlyphIndicesW(Dc, L"W", 1, &Letter, 0) == 1, "no glyph\n");
    memset(Range, 0, sizeof(Range));
    GetCharABCWidthsI(Dc, Letter, 1, NULL, Range);
    GetCharABCWidthsW(Dc, L'W', L'W', List);
    ok(Range[0].abcB > 10 && Range[0].abcB == List[0].abcB, "the letter is %u wide, not %u\n", Range[0].abcB, List[0].abcB);

    SelectObject(Dc, Old);
    DeleteObject(Font);
    DeleteDC(Dc);
}
