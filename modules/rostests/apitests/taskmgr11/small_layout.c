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
    int Top, Bottom, Previous = 0, Smallest = ClientHeight, Overlaps = 0, i;

    for (i = -1; i <= 8; i++)
    {
        TmRailItemSpan(i, 8, ClientHeight, Dpi, &Top, &Bottom);
        if (Top < Previous)
            Overlaps++;
        if (Bottom - Top < Smallest)
            Smallest = Bottom - Top;
        Previous = Bottom;
    }
    ok(Overlaps == 0 && Previous <= ClientHeight && Smallest >= 16,
       "%d px at %d DPI: %d overlaps, the last button ends at %d, the lowest button has %d px\n",
       ClientHeight, Dpi, Overlaps, Previous, Smallest);
    ok(TmRailGlyphHalf(Smallest, MulDiv(8, Dpi, 96)) >= 8, "%d px at %d DPI: the glyphs are too small\n", ClientHeight, Dpi);
}

static void
CheckSpan(LONG Start, LONG End, int Low, int High, LONG NewStart, LONG NewEnd)
{
    TmFitSpan(&Start, &End, 640, Low, High);
    ok(Start == NewStart && End == NewEnd, "got %ld-%ld in %d-%d, expected %ld-%ld\n", Start, End, Low, High, NewStart, NewEnd);
}

static void
CheckPage(int Width, int Dpi)
{
    LONG HeaderLeft, HeaderRight, PageLeft, PageRight;
    int Expanded;

    for (Expanded = 0; Expanded <= 1; Expanded++)
    {
        TmHeaderSpan(Expanded, Width, Dpi, &HeaderLeft, &HeaderRight);
        TmPageSpan(Expanded, Width, Dpi, &PageLeft, &PageRight);
        ok(HeaderLeft > 0 && HeaderRight - HeaderLeft >= 320 && HeaderRight <= Width &&
           PageLeft == HeaderLeft && PageRight - PageLeft >= 320 && PageRight <= Width,
           "%d px at %d DPI, %s: the header is at %ld-%ld, the page at %ld-%ld\n", Width, Dpi,
           Expanded ? "expanded" : "collapsed", HeaderLeft, HeaderRight, PageLeft, PageRight);
    }
}

START_TEST(small_layout)
{
    static const int Widths[] = { 320, 120, 80, 110, 100, 100 };
    static const int Minimums[] = { 200, 70, 60, 80, 80, 80 };
    int Fitted[6], Total, Sum, Top, Bottom, Dpi, i;

    ok_int(TmFrameSize(640, 1920), 640);
    ok_int(TmFrameSize(640, 600), 600);
    ok_int(TmFrameSize(640, 0), 640);

    CheckSpan(100, 740, 0, 1280, 100, 740);
    CheckSpan(0, 904, 0, 640, 0, 640);
    CheckSpan(900, 1540, 0, 1280, 640, 1280);
    CheckSpan(5000, 5904, -640, 0, -640, 0);
    CheckSpan(-5000, -4000, 48, 1920, 48, 1048);
    CheckSpan(10, 5, 0, 1280, 10, 650);

    TmRailItemSpan(-1, 8, 560, 96, &Top, &Bottom);
    ok(Top == 4 && Bottom == 40, "menu button at %d-%d\n", Top, Bottom);
    TmRailItemSpan(7, 8, 560, 96, &Top, &Bottom);
    ok(Top == 326 && Bottom == 362, "last page at %d-%d\n", Top, Bottom);
    TmRailItemSpan(8, 8, 560, 96, &Top, &Bottom);
    ok(Top == 516 && Bottom == 552, "Settings at %d-%d\n", Top, Bottom);
    for (Dpi = 96; Dpi <= 480; Dpi += 24)
    {
        for (i = 200; i <= 2160; i += 8)
            CheckRail(i, Dpi);
        for (i = 624; i <= 3840; i += 8)
            CheckPage(i, Dpi);
    }
    ok_int(TmRailWidth(0, 640, 96), 48);
    ok_int(TmRailWidth(1, 640, 96), 170);
    ok_int(TmRailWidth(1, 704, 96), 210);
    ok_int(TmRailWidth(1, 640, 384), 192);
    ok_int(TmRailWidth(1, 640, 480), 240);
    ok_int(TmRailWidth(1, 3840, 480), 1050);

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
