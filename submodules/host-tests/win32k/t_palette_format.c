/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Two palettes with the same channel masks copy a pixel whole, however each of them was described
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kbase/eng/engpal.c"
#include <hostrt.h>
#include <string.h>

typedef struct { ULONG Mode; FLONG Red, Green, Blue; } FORMAT;

static ULONG Translate(FORMAT From, FORMAT To, ULONG Color, BOOL *Trivial)
{
    W32K_PALETTE Source, Destination;
    W32K_XLATE Xlate;

    memset(&Source, 0, sizeof(Source));
    memset(&Destination, 0, sizeof(Destination));
    Source.Mode = From.Mode;
    Source.Red = From.Red;
    Source.Green = From.Green;
    Source.Blue = From.Blue;
    Destination.Mode = To.Mode;
    Destination.Red = To.Red;
    Destination.Green = To.Green;
    Destination.Blue = To.Blue;
    W32kEngInitXlate(&Xlate, &Source, &Destination);
    *Trivial = (Xlate.XlateObj.flXlate & XO_TRIVIAL) != 0;
    HOST_CHECK(Xlate.XlateObj.iSrcType == From.Mode);
    HOST_CHECK(Xlate.XlateObj.iDstType == To.Mode);
    return XLATEOBJ_iXlate(&Xlate.XlateObj, Color);
}

int main(void)
{
    static const FORMAT Bgr = { PAL_BGR }, Rgb = { PAL_RGB };
    static const FORMAT BgrMasks = { PAL_BITFIELDS, 0x00FF0000, 0x0000FF00, 0x000000FF };
    static const FORMAT RgbMasks = { PAL_BITFIELDS, 0x000000FF, 0x0000FF00, 0x00FF0000 };
    static const FORMAT High = { PAL_BITFIELDS, 0xF800, 0x07E0, 0x001F };
    static const FORMAT *Same[][2] = { { &Bgr, &Bgr }, { &Bgr, &BgrMasks }, { &BgrMasks, &Bgr }, { &BgrMasks, &BgrMasks },
                                       { &Rgb, &RgbMasks }, { &RgbMasks, &Rgb }, { &High, &High } };
    static const FORMAT *Different[][2] = { { &Bgr, &Rgb }, { &Rgb, &BgrMasks }, { &RgbMasks, &Bgr }, { &RgbMasks, &BgrMasks } };
    ULONG Index;
    BOOL Trivial;

    /* The byte outside the masks is the alpha of a 32-bit image */
    for (Index = 0; Index < RTL_NUMBER_OF(Same); Index++)
    {
        HOST_CHECK(Translate(*Same[Index][0], *Same[Index][1], 0x43102030, &Trivial) == 0x43102030);
        HOST_CHECK(Trivial);
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Different); Index++)
    {
        HOST_CHECK((Translate(*Different[Index][0], *Different[Index][1], 0x43102030, &Trivial) & 0x00FFFFFF) == 0x00302010);
        HOST_CHECK(!Trivial);
    }
    HOST_CHECK(Translate(Bgr, High, 0x00FF0000, &Trivial) == 0xF800);
    HOST_CHECK(!Trivial);
    return HOST_CHECK_DONE();
}
