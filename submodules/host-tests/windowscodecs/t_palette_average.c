/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The average color of a palette entry does not depend on the number of its pixels
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/windowscodecs/palette.c"
#include <hostcheck.h>

static struct histogram Histogram;

static void CheckAverage(int Red, int Green, int Blue)
{
    static const unsigned Counts[] = { 2, 1000, 17000000, 17100000, 33177600, 100000000, 2000000000, 0xffffffff };
    unsigned Expected, Color, i;

    memset(&Histogram, 0, sizeof(Histogram));
    Expected = 0xff000000 | (Red * 8 + 4) << 16 | (Green * 4 + 2) << 8 | (Blue * 8 + 4);
    for (i = 0; i < ARRAY_SIZE(Counts); i++)
    {
        Histogram.data[Red][Green][Blue] = Counts[i];
        Color = histogram_color(&Histogram, 0, R_COUNT - 1, 0, G_COUNT - 1, 0, B_COUNT - 1);
        HOST_CHECK_MSG(Color == Expected, "%u pixels: 0x%08x, expected 0x%08x", Counts[i], Color, Expected);
    }
}

int main(void)
{
    unsigned Color;

    CheckAverage(31, 63, 31);
    CheckAverage(0, 0, 0);
    CheckAverage(31, 0, 0);
    CheckAverage(0, 63, 0);
    CheckAverage(0, 0, 31);
    CheckAverage(6, 8, 2);

    memset(&Histogram, 0, sizeof(Histogram));
    Histogram.data[31][63][31] = 20000000;
    Histogram.data[29][61][29] = 20000000;
    Color = histogram_color(&Histogram, 29, 31, 61, 63, 29, 31);
    HOST_CHECK_MSG(Color == 0xfff4faf4, "two colors: 0x%08x", Color);
    return HOST_CHECK_DONE();
}
