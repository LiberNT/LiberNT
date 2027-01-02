/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Glyphs drawn by rows get the same pixels as glyphs drawn pixel by pixel
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/eng/engtext.c"
#include <hostrt.h>
#include <string.h>

static ULONG Random = 0x12345678;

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

static VOID InitSurface(SURFOBJ *Surface, ULONG Format, PVOID Bits, LONG SurfaceWidth, LONG SurfaceHeight, LONG Delta)
{
    memset(Surface, 0, sizeof(*Surface));
    Surface->sizlBitmap.cx = SurfaceWidth;
    Surface->sizlBitmap.cy = SurfaceHeight;
    Surface->iBitmapFormat = Format;
    Surface->pvBits = Bits;
    Surface->pvScan0 = Bits;
    Surface->lDelta = Delta;
}

enum { Width = 90, Height = 40, Stride = Width * 4, GlyphWidth = 40, GlyphHeight = 30 };

static UCHAR Bits[Height * Stride], Expected[Height * Stride];

/* A clip of several rectangles has a hole in its bounds: two columns with a gap between them, above a full row */
static VOID InitClip(PW32K_CLIP Clip, UCHAR Complexity)
{
    RECTL Bounds;

    memset(Clip, 0, sizeof(*Clip));
    Bounds.left = Below(Width);
    Bounds.top = Below(Height);
    Bounds.right = Bounds.left + Below(Width);
    Bounds.bottom = Bounds.top + Below(Height);
    Clip->ClipObj.iDComplexity = Complexity;
    Clip->ClipObj.rclBounds = Bounds;
    Clip->Rects = Clip->Inline;
    if (Complexity != DC_COMPLEX)
        return;
    Clip->Count = 3;
    Clip->Inline[0] = Clip->Inline[1] = Clip->Inline[2] = Bounds;
    Clip->Inline[0].bottom = Clip->Inline[1].bottom = Clip->Inline[2].top = (Bounds.top + Bounds.bottom + 1) / 2;
    Clip->Inline[0].right = Bounds.left + (Bounds.right - Bounds.left) / 3;
    Clip->Inline[1].left = Bounds.right - (Bounds.right - Bounds.left) / 3;
}

/* Gray glyphs of one string over a surface whose color changes now and then */
static VOID TestGrayText(ULONG Format, UCHAR Complexity)
{
    enum { Glyphs = 3, Size = 12 };
    union
    {
        GLYPHBITS Glyph;
        UCHAR Bytes[sizeof(GLYPHBITS) + (Size + 1) / 2 * Size];
    } Storage[Glyphs];
    GLYPHDEF Definitions[Glyphs];
    GLYPHPOS Positions[Glyphs];
    static UCHAR Covered[Height][Width];
    ULONG Color = NextRandom() & 0x00FFFFFF, Index, Byte;
    SURFOBJ Surface, Wanted;
    W32K_STRING String;
    W32K_CLIP Clip;
    LONG X, Y;

    if (Format == BMF_16BPP)
        Color &= 0xFFFF;
    InitSurface(&Surface, Format, Bits, Width, Height, Stride);
    InitSurface(&Wanted, Format, Expected, Width, Height, Stride);
    memset(Bits, 0, sizeof(Bits));
    for (Y = 0; Y < Height; Y++)
        for (X = 0; X < Width; X++)
            W32kEngPutPixel(&Surface, X, Y, Below(4) && X != 0 ? W32kEngGetPixel(&Surface, X - 1, Y)
                                                                : NextRandom() & (Format == BMF_16BPP ? 0xFFFF : 0x00FFFFFF));
    memcpy(Expected, Bits, sizeof(Bits));
    InitClip(&Clip, Complexity);
    memset(Covered, 0, sizeof(Covered));
    memset(&String, 0, sizeof(String));
    String.StrObj.cGlyphs = Glyphs;
    String.StrObj.pgp = Positions;
    String.Glyphs = Positions;
    String.StrObj.rclBkGround.left = -Size;
    String.StrObj.rclBkGround.top = -Size;
    String.StrObj.rclBkGround.right = Width + Size;
    String.StrObj.rclBkGround.bottom = Height + Size;
    for (Index = 0; Index < Glyphs; Index++)
    {
        for (Byte = 0; Byte < sizeof(Storage[Index]); Byte++)
            Storage[Index].Bytes[Byte] = (UCHAR)(NextRandom() >> 7);
        Storage[Index].Glyph.ptlOrigin.x = Storage[Index].Glyph.ptlOrigin.y = 0;
        Storage[Index].Glyph.sizlBitmap.cx = Storage[Index].Glyph.sizlBitmap.cy = Size;
        Definitions[Index].pgb = &Storage[Index].Glyph;
        Positions[Index].hg = Index;
        Positions[Index].pgdf = &Definitions[Index];
        Positions[Index].ptl.x = Below(Width + Size) - Size;
        Positions[Index].ptl.y = Below(Height + Size) - Size;
        for (Y = 0; Y < Size; Y++)
        {
            for (X = 0; X < Size; X++)
            {
                LONG Column = Positions[Index].ptl.x + X, Line = Positions[Index].ptl.y + Y;
                UCHAR Pair = Storage[Index].Glyph.aj[Y * ((Size + 1) / 2) + X / 2];

                if (Column >= 0 && Column < Width && Line >= 0 && Line < Height)
                    Covered[Line][Column] |= (X & 1) ? (Pair & 0x0F) : (Pair >> 4);
            }
        }
    }
    for (Y = 0; Y < Height; Y++)
        for (X = 0; X < Width; X++)
            if (Covered[Y][X] != 0 && W32kEngClipContains(&Clip.ClipObj, X, Y))
                W32kEngPutPixel(&Wanted, X, Y, W32kMixPixel(&Wanted, NULL, Color, W32kEngGetPixel(&Wanted, X, Y), Covered[Y][X]));
    HOST_CHECK(W32kDrawGrayGlyphs(&Surface, &Clip.ClipObj, &String.StrObj, Color));
    HOST_CHECK_MSG(memcmp(Bits, Expected, sizeof(Bits)) == 0, "gray text, format %u, clip %u", Format, Complexity);
}

static VOID TestGlyph(ULONG Format, ULONG Rop2, UCHAR Complexity)
{
    union
    {
        GLYPHBITS Glyph;
        UCHAR Bytes[sizeof(GLYPHBITS) + (GlyphWidth + 7) / 8 * GlyphHeight];
    } Storage;
    GLYPHDEF Definition = { &Storage.Glyph };
    GLYPHPOS Position = { 0, &Definition, { Below(Width + 40) - 20, Below(Height + 30) - 15 } };
    ULONG Color = NextRandom(), Index;
    SURFOBJ Surface, Wanted;
    W32K_CLIP Clip;
    LONG X, Y;

    for (Index = 0; Index < sizeof(Storage); Index++)
        Storage.Bytes[Index] = (UCHAR)(NextRandom() >> 7);
    for (Index = 0; Index < sizeof(Bits); Index++)
        Bits[Index] = Expected[Index] = (UCHAR)(NextRandom() >> 7);
    Storage.Glyph.sizlBitmap.cx = 1 + Below(GlyphWidth);
    Storage.Glyph.sizlBitmap.cy = 1 + Below(GlyphHeight);
    Storage.Glyph.ptlOrigin.x = Below(9) - 4;
    Storage.Glyph.ptlOrigin.y = Below(9) - 4;
    InitSurface(&Surface, Format, Bits, Width, Height, Stride);
    InitSurface(&Wanted, Format, Expected, Width, Height, Stride);
    InitClip(&Clip, Complexity);

    for (Y = 0; Y < Storage.Glyph.sizlBitmap.cy; Y++)
        for (X = 0; X < Storage.Glyph.sizlBitmap.cx; X++)
            if (Storage.Glyph.aj[Y * ((Storage.Glyph.sizlBitmap.cx + 7) / 8) + X / 8] & (0x80 >> (X & 7)))
                W32kPlotRop2(&Wanted, &Clip.ClipObj, Position.ptl.x + Storage.Glyph.ptlOrigin.x + X,
                             Position.ptl.y + Storage.Glyph.ptlOrigin.y + Y, Color, Rop2);
    W32kDrawGlyph(&Surface, &Clip.ClipObj, &Position, Color, Rop2);
    HOST_CHECK_MSG(memcmp(Bits, Expected, sizeof(Bits)) == 0, "format %u, rop %u, clip %u", Format, Rop2, Complexity);
}

int main(void)
{
    static const ULONG Formats[] = { BMF_32BPP, BMF_24BPP, BMF_16BPP, BMF_8BPP, BMF_4BPP, BMF_1BPP };
    static const UCHAR Complexities[] = { DC_TRIVIAL, DC_RECT, DC_COMPLEX };
    ULONG Round;

    for (Round = 0; Round < 6000; Round++)
        TestGlyph(Formats[Round % RTL_NUMBER_OF(Formats)], Below(3) == 0 ? 1 + Below(16) : R2_COPYPEN,
                  Complexities[Below(RTL_NUMBER_OF(Complexities))]);
    for (Round = 0; Round < 3000; Round++)
        TestGrayText(Formats[Round % 3], Complexities[Below(RTL_NUMBER_OF(Complexities))]);
    return HOST_CHECK_DONE();
}
