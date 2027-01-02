/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Subpixel text gets the pixels that one sum per color and one mixture per pixel give
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/gdi/draw.c"
#include <hostrt.h>
#include <string.h>

static ULONG Random = 0x2545F491;

static ULONG NextRandom(VOID)
{
    Random ^= Random << 13;
    Random ^= Random >> 17;
    Random ^= Random << 5;
    return Random;
}

static LONG Below(LONG Limit)
{
    return (LONG)((NextRandom() >> 3) % (ULONG)Limit);
}

enum { Width = 64, Height = 24, GlyphWidth = 20, GlyphHeight = 18, GlyphCount = 5 };

static ULONG Coverage[GlyphCount][GlyphWidth * GlyphHeight];
static ULONG Levels[Width * Height], WantedLevels[Width * Height];
static ULONG Bits[Width * Height], WantedBits[Width * Height];
static UCHAR Linear[256], Curve[256];

static VOID TestLevels(VOID)
{
    ULONG Value, Channel;

    for (Value = 0; Value < 256; Value++)
    {
        ULONG Level = (Value * W32K_SUBPIXEL_LEVELS + 0x7F) / 0xFF;

        for (Channel = 0; Channel < 24; Channel += 8)
            HOST_CHECK(W32kDrawLevelsOf(Value << Channel) == Level << Channel);
        HOST_CHECK(W32kDrawLevelsOf(0xFF000000 | Value * 0x010101) == Level * 0x010101);
        HOST_CHECK(W32kDrawLevelsOf(Value << 16 | (255 - Value)) ==
                   (Level << 16 | ((255 - Value) * W32K_SUBPIXEL_LEVELS + 0x7F) / 0xFF));
    }
}

static VOID TestString(VOID)
{
    RECTL Box = { Below(12) - 4, Below(8) - 3, 0, 0 }, Part;
    W32K_SUBPIXEL_GLYPH Glyphs[GlyphCount];
    ULONG Index, Channel, Fore = NextRandom() & 0x00FFFFFF;
    SURFOBJ Surface;
    LONG X, Y;

    Box.right = Box.left + 1 + Below(Width);
    Box.bottom = Box.top + 1 + Below(Height);
    memset(Levels, 0, sizeof(Levels));
    memset(WantedLevels, 0, sizeof(WantedLevels));
    for (Index = 0; Index < GlyphCount; Index++)
    {
        PW32K_SUBPIXEL_GLYPH Glyph = &Glyphs[Index];

        Glyph->Size.cx = 1 + Below(GlyphWidth);
        Glyph->Size.cy = 1 + Below(GlyphHeight);
        Glyph->Origin.x = Box.left + Below(Width + 20) - 15;
        Glyph->Origin.y = Box.top + Below(Height + 20) - 15;
        Glyph->Coverage = Coverage[Index];
        for (X = 0; X < Glyph->Size.cx * Glyph->Size.cy; X++)
            Coverage[Index][X] = Below(3) ? NextRandom() : 0;
        for (Y = 0; Y < Glyph->Size.cy; Y++)
        {
            for (X = 0; X < Glyph->Size.cx; X++)
            {
                LONG Column = Glyph->Origin.x + X, Line = Glyph->Origin.y + Y;
                ULONG Source = Coverage[Index][Y * Glyph->Size.cx + X], Sum = 0;
                PULONG Wanted;

                if (Column < Box.left || Column >= Box.right || Line < Box.top || Line >= Box.bottom || !(Source & 0x00FFFFFF))
                    continue;
                Wanted = &WantedLevels[(Line - Box.top) * (Box.right - Box.left) + Column - Box.left];
                for (Channel = 0; Channel < 24; Channel += 8)
                {
                    ULONG Level = (((Source >> Channel) & 0xFF) * W32K_SUBPIXEL_LEVELS + 0x7F) / 0xFF;

                    Sum |= min(Level + ((*Wanted >> Channel) & 0xFF), W32K_SUBPIXEL_LEVELS) << Channel;
                }
                *Wanted = W32kDrawFitLevels(Sum);
            }
        }
        W32kDrawMergeSubpixelGlyph(Levels, &Box, Glyph);
    }
    HOST_CHECK(memcmp(Levels, WantedLevels, sizeof(Levels)) == 0);

    Part.left = max(Box.left, 0);
    Part.top = max(Box.top, 0);
    Part.right = min(Box.right, Width);
    Part.bottom = min(Box.bottom, Height);
    if (Part.left >= Part.right || Part.top >= Part.bottom)
        return;
    memset(&Surface, 0, sizeof(Surface));
    Surface.sizlBitmap.cx = Width;
    Surface.sizlBitmap.cy = Height;
    Surface.iBitmapFormat = BMF_32BPP;
    Surface.pvScan0 = Bits;
    Surface.lDelta = Width * sizeof(ULONG);
    for (Index = 0; Index < Width * Height; Index++)
        Bits[Index] = Below(4) && Index != 0 ? Bits[Index - 1] : NextRandom() & (Below(8) ? MAXULONG : 0);
    memcpy(WantedBits, Bits, sizeof(Bits));
    for (Y = Part.top; Y < Part.bottom; Y++)
    {
        for (X = Part.left; X < Part.right; X++)
        {
            ULONG Level = WantedLevels[(Y - Box.top) * (Box.right - Box.left) + X - Box.left], Blend = 0;
            PULONG Pixel = &WantedBits[Y * Width + X];

            for (Channel = 0; Channel < 24; Channel += 8)
                Blend |= W32kDrawBlendChannel((*Pixel >> Channel) & 0xFF, (Fore >> Channel) & 0xFF, (Level >> Channel) & 0xFF,
                                              Linear, Curve) << Channel;
            if (Blend != (*Pixel & 0x00FFFFFF))
                *Pixel = Blend;
        }
    }
    W32kDrawBlendSubpixelRows(&Surface, &Part, &Box, Levels, Fore, Linear, Curve);
    HOST_CHECK(memcmp(Bits, WantedBits, sizeof(Bits)) == 0);
}

int main(void)
{
    ULONG Index;

    for (Index = 0; Index < 256; Index++)
    {
        Linear[Index] = (UCHAR)(Index * Index / 255);
        Curve[Index] = (UCHAR)(255 - (255 - Index) * (255 - Index) / 255);
    }
    TestLevels();
    for (Index = 0; Index < 4000; Index++)
        TestString();
    return HOST_CHECK_DONE();
}
