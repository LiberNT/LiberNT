/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Task Manager small window layout rules
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include "small_layout.h"

static void
CheckRail(int ClientHeight, int Dpi)
{
    int Top = MulDiv(46, Dpi, 96), Pitch = MulDiv(40, Dpi, 96), Gap = MulDiv(4, Dpi, 96);
    int Settings = ClientHeight - MulDiv(8, Dpi, 96) - MulDiv(36, Dpi, 96);
    int ItemTop, ItemBottom, Previous = Top, Glyph, i;

    for (i = 0; i < 8; i++)
    {
        TmRailItemSpan(i, 8, Top, Settings, Pitch, Gap, &ItemTop, &ItemBottom);
        Glyph = 2 * TmRailGlyphHalf(ItemBottom - ItemTop, MulDiv(8, Dpi, 96));
        ok(ItemTop >= Previous, "%d px at %d DPI: page %d starts at %d, above %d\n", ClientHeight, Dpi, i, ItemTop, Previous);
        ok(ItemBottom > ItemTop, "%d px at %d DPI: page %d is empty\n", ClientHeight, Dpi, i);
        ok(Glyph > 0 && Glyph <= ItemBottom - ItemTop, "%d px at %d DPI: page %d has a %d px glyph\n", ClientHeight, Dpi, i, Glyph);
        Previous = ItemBottom;
    }
    ok(Previous <= Settings, "%d px at %d DPI: the last page ends at %d, Settings starts at %d\n", ClientHeight, Dpi, Previous, Settings);
}

START_TEST(small_layout)
{
    static const int Widths[] = { 320, 120, 80, 110, 100, 100 };
    static const int Minimums[] = { 200, 70, 60, 80, 80, 80 };
    int Fitted[6], Total, Sum, i;

    ok_int(TmFrameSize(640, 1920), 640);
    ok_int(TmFrameSize(640, 600), 600);
    ok_int(TmFrameSize(640, 0), 640);

    ok_int(TmRailItemPitch(400, 8, 40), 40);
    ok_int(TmRailItemPitch(280, 8, 40), 35);
    ok_int(TmRailItemPitch(100, 8, 40), 12);
    ok_int(TmRailItemPitch(-5, 8, 40), 1);
    CheckRail(560, 96);
    CheckRail(400, 96);
    CheckRail(432, 144);
    CheckRail(360, 144);
    CheckRail(320, 192);

    ok_int(TmClampScroll(50, 300, 400), 0);
    ok_int(TmClampScroll(500, 500, 400), 100);
    ok_int(TmClampScroll(-5, 500, 400), 0);
    ok_int(TmClampScroll(60, 500, 400), 60);

    ok_int(TmStatsHeight(158, 160, 10, 0), 160);
    ok_int(TmStatsHeight(158, 160, 10, 1), 328);

    ok_int(TmCardRows(4, 202, 54, 68, 8), 2);
    ok_int(TmCardRows(1, 900, 54, 68, 8), 1);
    ok_int(TmCardRows(4, 20, 54, 68, 8), 1);

    Total = TmFitColumns(Widths, Minimums, 6, 1000, Fitted);
    ok_int(Total, 830);
    for (i = 0; i < 6; i++)
        ok_int(Fitted[i], Widths[i]);

    Total = TmFitColumns(Widths, Minimums, 6, 588, Fitted);
    ok_int(Total, 588);
    for (i = Sum = 0; i < 6; i++)
    {
        ok(Fitted[i] >= Minimums[i] && Fitted[i] <= Widths[i], "column %d is %d wide\n", i, Fitted[i]);
        Sum += Fitted[i];
    }
    ok_int(Sum, 588);

    Total = TmFitColumns(Widths, Minimums, 6, 300, Fitted);
    ok_int(Total, 570);
    for (i = 0; i < 6; i++)
        ok_int(Fitted[i], Minimums[i]);
}
