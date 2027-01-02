/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A blit drawn run by run gets the same pixels as one drawn pixel by pixel
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "subsystems/win/win32k/win32kbase/eng/engblt.c"
#include <hostrt.h>
#include <string.h>

enum { Width = 301, Height = 7, Stride = Width * 4 + 12, PaletteCount = 9 };

typedef struct _TEST_PALETTE
{
    W32K_PALETTE Palette;
    ULONG Entries[256];
} TEST_PALETTE;

static const ULONG Formats[] = { BMF_1BPP, BMF_4BPP, BMF_8BPP, BMF_16BPP, BMF_24BPP, BMF_32BPP };
static UCHAR TargetBits[Height * Stride], SourceBits[Height * Stride], MaskBits[Height * Stride], PatternBits[16 * 64];
static UCHAR Before[Height * Stride], Expected[Height * Stride];
static TEST_PALETTE Palettes[PaletteCount];
static ULONG Random = 0x12345678;
/* The next blits are of a monochrome source in two colors on a 32 bpp target */
static BOOLEAN MonoToColor;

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

static VOID Fill(PUCHAR Bits, SIZE_T Size)
{
    while (Size-- != 0)
        *Bits++ = (UCHAR)(NextRandom() >> 11);
}

static VOID InitSurface(SURFOBJ *Surface, ULONG Format, PVOID Bits, LONG SurfaceWidth, LONG SurfaceHeight, LONG Delta, BOOLEAN BottomUp)
{
    memset(Surface, 0, sizeof(*Surface));
    Surface->sizlBitmap.cx = SurfaceWidth;
    Surface->sizlBitmap.cy = SurfaceHeight;
    Surface->iBitmapFormat = Format;
    Surface->pvBits = Bits;
    Surface->pvScan0 = BottomUp ? (PUCHAR)Bits + (SurfaceHeight - 1) * Delta : Bits;
    Surface->lDelta = BottomUp ? -Delta : Delta;
}

static VOID InitPalettes(VOID)
{
    static const ULONG Masks[][4] = {
        { PAL_BGR, 0, 0, 0 }, { PAL_RGB, 0, 0, 0 }, { PAL_BITFIELDS, 0xF800, 0x07E0, 0x001F },
        { PAL_BITFIELDS, 0x7C00, 0x03E0, 0x001F }, { PAL_BITFIELDS, 0xFFC00000, 0x003FF000, 0x00000FFC },
        { PAL_BITFIELDS, 0x000F, 0x00F0, 0 } };
    static const ULONG Counts[] = { 2, 16, 256 };
    ULONG Index, Entry;

    for (Index = 0; Index < PaletteCount; Index++)
    {
        W32K_PALETTE *Palette = &Palettes[Index].Palette;

        if (Index < RTL_NUMBER_OF(Masks))
        {
            Palette->Mode = Masks[Index][0];
            Palette->Red = Masks[Index][1];
            Palette->Green = Masks[Index][2];
            Palette->Blue = Masks[Index][3];
            continue;
        }
        Palette->Mode = PAL_INDEXED;
        Palette->Count = Counts[Index - RTL_NUMBER_OF(Masks)];
        Palette->Entries = Palettes[Index].Entries;
        for (Entry = 0; Entry < Palette->Count; Entry++)
            Palette->Entries[Entry] = NextRandom() & 0x00FFFFFF;
    }
}

static VOID InitXlate(PW32K_XLATE Xlate)
{
    static ULONG One;

    W32kEngInitXlate(Xlate, &Palettes[Below(PaletteCount)].Palette, &Palettes[Below(PaletteCount)].Palette);
    if (Below(8) == 0)
    {
        One = NextRandom() & 1;
        Xlate->XlateObj.flXlate = XO_TO_MONO;
        Xlate->XlateObj.pulXlate = &One;
    }
}

static VOID TestTranslation(VOID)
{
    ULONG Colors[W32K_ENG_RUN], Wanted[W32K_ENG_RUN], From, To, Round, Index, Wrong;
    W32K_XLATE Xlate;

    for (From = 0; From < PaletteCount; From++)
        for (To = 0; To < PaletteCount; To++)
        {
            W32kEngInitXlate(&Xlate, &Palettes[From].Palette, &Palettes[To].Palette);
            Wrong = 0;
            for (Round = 0; Round < 60; Round++)
            {
                for (Index = 0; Index < W32K_ENG_RUN; Index++)
                {
                    Colors[Index] = (Round & 1) ? NextRandom() & 0x1FF : NextRandom();
                    Wanted[Index] = W32kEngTranslate(&Xlate.XlateObj, Colors[Index]);
                }
                W32kEngTranslateRun(&Xlate.XlateObj, Colors, W32K_ENG_RUN);
                Wrong += memcmp(Colors, Wanted, sizeof(Colors)) != 0;
            }
            HOST_CHECK_MSG(Wrong == 0, "palette %u to %u: %u runs differ", From, To, Wrong);
        }
}

/* What a blit means, a pixel at a time, from a source nobody has drawn on yet */
static VOID DrawExpected(SURFOBJ *Target, SURFOBJ *Source, SURFOBJ *Mask, XLATEOBJ *Xlate, const RECTL *Rect, const POINTL *From,
                         const POINTL *MaskFrom, BRUSHOBJ *Brush, const POINTL *Origin, ROP4 Rop4)
{
    LONG X, Y;

    for (Y = Rect->top; Y < Rect->bottom; Y++)
        for (X = Rect->left; X < Rect->right; X++)
        {
            UCHAR Rop3 = (UCHAR)Rop4;
            ULONG Color = 0, Pattern;

            if (Mask != NULL && W32kEngGetPixel(Mask, MaskFrom->x + X - Rect->left, MaskFrom->y + Y - Rect->top) == 0)
                Rop3 = (UCHAR)(Rop4 >> 8);
            if (W32kRopUsesPattern(Rop3) && W32kEngBrushTransparent(Brush, Origin, X, Y))
                continue;
            Pattern = W32kRopUsesPattern(Rop3) ? W32kEngBrushColor(Brush, Origin, X, Y) : 0;
            if (Source != NULL && W32kRopUsesSource(Rop3))
                Color = W32kEngTranslate(Xlate, W32kEngGetPixel(Source, From->x + X - Rect->left, From->y + Y - Rect->top));
            W32kEngPutPixel(Target, X, Y, W32kApplyRop3(Rop3, Pattern, Color, W32kEngGetPixel(Target, X, Y)));
        }
}

static VOID TestBlit(ULONG Rop3, ULONG Background)
{
    SURFOBJ Target, Source, Mask, Pattern, PatternMask, Copy, Wanted;
    ULONG TargetFormat = Formats[Below(RTL_NUMBER_OF(Formats))], SourceFormat = Formats[Below(RTL_NUMBER_OF(Formats))];
    BOOLEAN Same = Below(3) == 0, Masked = Background != Rop3, BottomUp = (BOOLEAN)Below(2);
    W32K_BRUSH Brush;
    W32K_XLATE Xlate;
    RECTL Rect;
    POINTL From, MaskFrom, Origin;
    LONG Columns, Rows;

    memset(&Brush, 0, sizeof(Brush));
    Fill(TargetBits, sizeof(TargetBits));
    Fill(SourceBits, sizeof(SourceBits));
    Fill(MaskBits, sizeof(MaskBits));
    Fill(PatternBits, sizeof(PatternBits));
    if (MonoToColor)
    {
        TargetFormat = BMF_32BPP;
        SourceFormat = BMF_1BPP;
        Same = FALSE;
    }
    if (Same)
        SourceFormat = TargetFormat;
    memcpy(Before, Same ? TargetBits : SourceBits, sizeof(Before));
    memcpy(Expected, TargetBits, sizeof(Expected));
    InitSurface(&Target, TargetFormat, TargetBits, Width, Height, Stride, BottomUp);
    InitSurface(&Wanted, TargetFormat, Expected, Width, Height, Stride, BottomUp);
    InitSurface(&Source, SourceFormat, Same ? TargetBits : SourceBits, Width, Height, Stride, BottomUp);
    InitSurface(&Copy, SourceFormat, Before, Width, Height, Stride, BottomUp);
    InitSurface(&Mask, BMF_1BPP, MaskBits, Width, Height, Stride, FALSE);
    InitSurface(&Pattern, Formats[Below(RTL_NUMBER_OF(Formats))], PatternBits, 1 + Below(16), 1 + Below(16), 64, FALSE);
    InitSurface(&PatternMask, BMF_1BPP, PatternBits, Pattern.sizlBitmap.cx, Pattern.sizlBitmap.cy, 64, FALSE);
    InitXlate(&Xlate);
    if (MonoToColor)
        W32kEngInitXlate(&Xlate, &Palettes[PaletteCount - 3].Palette, &Palettes[0].Palette);
    InitXlate(&Brush.PatternXlate);
    Brush.BrushObj.iSolidColor = Below(3) == 0 ? (Below(2) ? NextRandom() >> 1 : (ULONG)Below(256) * 0x01010101 >> 1) : 0xFFFFFFFF;
    Brush.Pattern = &Pattern;
    Brush.PatternMask = Below(6) == 0 ? &PatternMask : NULL;

    Columns = 1 + Below(Below(2) ? Width : 20);
    Rows = 1 + Below(Height);
    Rect.left = Below(Width - Columns + 1);
    Rect.top = Below(Height - Rows + 1);
    Rect.right = Rect.left + Columns;
    Rect.bottom = Rect.top + Rows;
    From.x = Below(Width - Columns + 1);
    From.y = Below(3) == 0 ? Rect.top : Below(Height - Rows + 1);
    MaskFrom.x = Below(Width - Columns + 1);
    MaskFrom.y = Below(Height - Rows + 1);
    Origin.x = Below(64) - 32;
    Origin.y = Below(64) - 32;

    DrawExpected(&Wanted, &Copy, Masked ? &Mask : NULL, Same ? NULL : &Xlate.XlateObj, &Rect, &From, &MaskFrom,
                 &Brush.BrushObj, &Origin, (Background << 8) | Rop3);
    HOST_CHECK(EngBitBlt(&Target, &Source, Masked ? &Mask : NULL, NULL, Same ? NULL : &Xlate.XlateObj, &Rect, &From,
                         Masked ? &MaskFrom : NULL, &Brush.BrushObj, &Origin, (Background << 8) | Rop3));
    HOST_CHECK_MSG(memcmp(TargetBits, Expected, sizeof(TargetBits)) == 0,
                   "rop %02x%02x, format %u from %u, same %u, %d x %d at %d,%d from %d,%d, solid %x", Background, Rop3,
                   TargetFormat, SourceFormat, Same, Columns, Rows, Rect.left, Rect.top, From.x, From.y,
                   Brush.BrushObj.iSolidColor);
}

int main(void)
{
    static const UCHAR Common[] = { 0x00, 0x11, 0x33, 0x44, 0x55, 0x5A, 0x66, 0x88, 0xB8, 0xBB, 0xC0, 0xCC, 0xE2, 0xEE, 0xF0, 0xFB, 0xFF };
    ULONG Rop3, Round;

    InitPalettes();
    TestTranslation();
    for (Rop3 = 0; Rop3 < 256; Rop3++)
        for (Round = 0; Round < 30; Round++)
            TestBlit(Rop3, (Round & 3) == 3 ? (ULONG)Below(256) : Rop3);
    for (Rop3 = 0; Rop3 < RTL_NUMBER_OF(Common); Rop3++)
        for (Round = 0; Round < 400; Round++)
            TestBlit(Common[Rop3], (Round & 3) == 3 ? 0xAA : Common[Rop3]);
    MonoToColor = TRUE;
    HOST_CHECK(Palettes[PaletteCount - 3].Palette.Count == 2);
    for (Round = 0; Round < 1000; Round++)
        TestBlit(0xCC, 0xCC);
    return HOST_CHECK_DONE();
}
