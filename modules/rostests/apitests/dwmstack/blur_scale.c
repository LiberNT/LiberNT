/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the resolution the compositor filters a glass blur at
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <math.h>
#include "../../../../base/system/dwm/material.h"

#define BAND_ROWS 1000

/* The texels the five layers of a progressive blur read for each pixel of the band: two passes of 3 Sigma either side,
 * two texels a read, over the rows the layer shows in and the rows those reach */
static double
ProgressiveReads(ULONG Strength)
{
    double Reads = 0.0;
    ULONG Layer;

    for (Layer = 0; Layer < 5; ++Layer)
    {
        double Sigma = Strength / (double)(1u << (4 - Layer));
        ULONG Halvings = DwmGaussianHalvings(Sigma, DWM_PROGRESSIVE_HALVINGS);
        ULONG Radius = (ULONG)ceil(3.0 * Sigma / (1u << Halvings));
        LONG First, End;

        DwmProgressiveLayerRows(Layer, BAND_ROWS, TRUE, &First, &End);
        Reads += 2.0 * (1 + 2 * ((Radius + 1) / 2)) / (1u << (2 * Halvings)) * (End - First) / BAND_ROWS;
    }
    return Reads;
}

/* Every row where the gradient of a layer is not zero is in the rows of that layer, from either side */
static VOID
TestLayerRows(VOID)
{
    static const LONG Extents[] = { 1, 4, 5, 76, 88, 148 };
    ULONG Index, Layer, Side;

    for (Index = 0; Index < _countof(Extents); ++Index)
    {
        for (Layer = 0; Layer < 5; ++Layer)
        {
            for (Side = 0; Side < 2; ++Side)
            {
                LONG First, End, Row, Missed = 0;

                DwmProgressiveLayerRows(Layer, Extents[Index], Side, &First, &End);
                for (Row = 0; Row < Extents[Index]; ++Row)
                {
                    double Fraction = (Side ? Row + 0.5 : Extents[Index] - Row - 0.5) / Extents[Index];
                    BOOL Shows = Fraction > Layer * 0.2 && (Layer >= 3 || Fraction < (Layer + 3) * 0.2);

                    Missed += Shows && (Row < First || Row >= End);
                }
                ok(First >= 0 && End <= Extents[Index] && !Missed,
                   "Layer %lu of a %ld row band from side %lu misses %ld rows in %ld to %ld\n", Layer, Extents[Index], Side,
                   Missed, First, End);
            }
        }
    }
}

START_TEST(blur_scale)
{
    ULONG Radius;

    for (Radius = 1; Radius <= 64; ++Radius)
    {
        ULONG Scale = DwmGaussianScale(Radius);
        ULONG Filtered = (Radius + Scale - 1) / Scale;
        double Reads = 2.0 * (1 + 2 * ((Filtered + 1) / 2)) / (Scale * Scale);

        ok(Scale == 1 || Filtered >= 6, "radius %lu is filtered at 1/%lu with only %lu texels: the grid shows\n",
           Radius, Scale, Filtered);
        if (Radius >= 24)
            ok(Reads <= 3.0, "radius %lu reads %.1f texels for each pixel it covers\n", Radius, Reads);
    }
    ok(ProgressiveReads(48) <= 4.0, "the band behind the dock reads %.1f texels for each of its pixels\n",
       ProgressiveReads(48));
    TestLayerRows();
}
