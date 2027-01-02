/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GDI engine palettes and the color translation between surfaces
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "engp.h"

#define W32K_PALETTE_MAX_ENTRIES 0x10000UL

static
ULONG
W32kMaskShift(
    _In_ FLONG Mask)
{
    ULONG Shift = 0;

    if (Mask == 0)
        return 0;
    while ((Mask & 1) == 0)
    {
        Mask >>= 1;
        Shift++;
    }
    return Shift;
}

static
ULONG
W32kMaskWidth(
    _In_ FLONG Mask)
{
    ULONG Width = 0;

    for (Mask >>= W32kMaskShift(Mask); Mask & 1; Mask >>= 1)
        Width++;
    return Width;
}

/* A narrow channel repeats its upper bits below them */
static
UCHAR
W32kExpandChannel(
    _In_ ULONG Color,
    _In_ FLONG Mask)
{
    ULONG Width = W32kMaskWidth(Mask);
    ULONG Value = (Color & Mask) >> W32kMaskShift(Mask);

    if (Width >= 8)
        return (UCHAR)(Value >> (Width - 8));
    Value <<= 8 - Width;
    return (UCHAR)(Value | (Value >> Width));
}

static
ULONG
W32kPackChannel(
    _In_ UCHAR Channel,
    _In_ FLONG Mask)
{
    ULONG Width = W32kMaskWidth(Mask);
    ULONG Value = Channel;

    Value = Width >= 8 ? Value << (Width - 8) : Value >> (8 - Width);
    return Value << W32kMaskShift(Mask);
}

/* Pixels copied to a palette of 256 colors are looked up by the upper five bits of each channel and the middle of the rest */
static
ULONG
W32kCopiedColor(
    _In_ const W32K_PALETTE *Source,
    _In_ const W32K_PALETTE *Destination,
    _In_ ULONG Rgb)
{
    if (Source->Mode == PAL_INDEXED || (Source->Flags & W32K_PALETTE_SOLID_COLOR) || Destination->Mode != PAL_INDEXED ||
        Destination->Count != 256)
    {
        return Rgb;
    }
    return (Rgb & 0x00F8F8F8) | 0x00040404;
}

static
ULONG
W32kNearestEntry(
    _In_ const W32K_PALETTE *Palette,
    _In_ ULONG Rgb)
{
    ULONG Best = 0, BestDistance = MAXULONG, Index;
    LONG Red = GetRValue(Rgb), Green = GetGValue(Rgb), Blue = GetBValue(Rgb);

    for (Index = 0; Index < Palette->Count; Index++)
    {
        ULONG Entry = Palette->Entries[Index];
        LONG Dr = Red - GetRValue(Entry), Dg = Green - GetGValue(Entry), Db = Blue - GetBValue(Entry);
        ULONG Distance = (ULONG)(Dr * Dr + Dg * Dg + Db * Db);

        if (Distance < BestDistance)
        {
            BestDistance = Distance;
            Best = Index;
            if (Distance == 0)
                break;
        }
    }
    return Best;
}

static
ULONG
W32kPaletteToRgb(
    _In_ const W32K_PALETTE *Palette,
    _In_ ULONG Color)
{
    switch (Palette->Mode)
    {
        case PAL_INDEXED:
            return Color < Palette->Count ? Palette->Entries[Color] & 0x00FFFFFF : 0;
        case PAL_RGB:
            return Color & 0x00FFFFFF;
        case PAL_BGR:
            return RGB((Color >> 16) & 0xFF, (Color >> 8) & 0xFF, Color & 0xFF);
        case PAL_BITFIELDS:
            return RGB(W32kExpandChannel(Color, Palette->Red), W32kExpandChannel(Color, Palette->Green),
                       W32kExpandChannel(Color, Palette->Blue));
        default:
            ASSERT(FALSE);
            return 0;
    }
}

static
ULONG
W32kPaletteFromRgb(
    _In_ const W32K_PALETTE *Palette,
    _In_ ULONG Rgb)
{
    switch (Palette->Mode)
    {
        case PAL_INDEXED:
            return W32kNearestEntry(Palette, Rgb);
        case PAL_RGB:
            return Rgb & 0x00FFFFFF;
        case PAL_BGR:
            return ((ULONG)GetRValue(Rgb) << 16) | ((ULONG)GetGValue(Rgb) << 8) | GetBValue(Rgb);
        case PAL_BITFIELDS:
            return W32kPackChannel(GetRValue(Rgb), Palette->Red) | W32kPackChannel(GetGValue(Rgb), Palette->Green) |
                   W32kPackChannel(GetBValue(Rgb), Palette->Blue);
        default:
            ASSERT(FALSE);
            return 0;
    }
}

ULONG
NTAPI
W32kEngPaletteToRgb(
    _In_ PW32K_PALETTE Palette,
    _In_ ULONG Color)
{
    ASSERT(Palette != NULL);
    return W32kPaletteToRgb(Palette, Color);
}

ULONG
NTAPI
W32kEngPaletteFromRgb(
    _In_ PW32K_PALETTE Palette,
    _In_ COLORREF Rgb)
{
    ASSERT(Palette != NULL);
    return W32kPaletteFromRgb(Palette, Rgb);
}

ENGAPI
HPALETTE
APIENTRY
EngCreatePalette(
    _In_ ULONG Mode,
    _In_ ULONG Count,
    _In_ ULONG *Colors,
    _In_ FLONG Red,
    _In_ FLONG Green,
    _In_ FLONG Blue)
{
    PW32K_PALETTE Palette;
    HANDLE Handle;
    SIZE_T Size;

    PAGED_CODE();

    switch (Mode)
    {
        case PAL_INDEXED:
            if (Count == 0 || Count > W32K_PALETTE_MAX_ENTRIES)
                return NULL;
            break;
        case PAL_BITFIELDS:
        case PAL_RGB:
        case PAL_BGR:
            Count = 0;
            break;
        default:
            /* TODO: CMYK palettes (PAL_CMYK) */
            return NULL;
    }

    Size = FIELD_OFFSET(W32K_PALETTE, Storage) + (SIZE_T)max(Count, 1) * sizeof(ULONG);
    Palette = W32kCreateGdiObject(W32kGdiTypePalette, Size, W32K_GDI_CREATE_PUBLIC | W32K_GDI_CREATE_ENGINE, &Handle);
    if (Palette == NULL)
        return NULL;

    Palette->Mode = Mode;
    Palette->Count = Count;
    Palette->Entries = Palette->Storage;
    Palette->Red = Mode == PAL_BITFIELDS ? Red : 0;
    Palette->Green = Mode == PAL_BITFIELDS ? Green : 0;
    Palette->Blue = Mode == PAL_BITFIELDS ? Blue : 0;
    if (Count != 0)
    {
        if (Colors != NULL)
            RtlCopyMemory(Palette->Entries, Colors, Count * sizeof(ULONG));
        else
            RtlZeroMemory(Palette->Entries, Count * sizeof(ULONG));
    }

    W32kDereferenceGdiObject(Palette);
    return (HPALETTE)Handle;
}

ENGAPI
BOOL
APIENTRY
EngDeletePalette(
    _In_ _Post_ptr_invalid_ HPALETTE Palette)
{
    PAGED_CODE();
    return W32kDeleteEngineObject((HANDLE)Palette, W32kGdiTypePalette);
}

PW32K_PALETTE
NTAPI
W32kEngReferencePalette(
    _In_opt_ HPALETTE Palette)
{
    PAGED_CODE();
    return Palette != NULL ? W32kReferenceGdiHandle((HANDLE)Palette, W32kGdiTypePalette) : NULL;
}

ENGAPI
ULONG
APIENTRY
PALOBJ_cGetColors(
    _In_ PALOBJ *PalObj,
    _In_ ULONG Start,
    _In_ ULONG Count,
    _Out_writes_(Count) ULONG *Colors)
{
    PW32K_PALETTE Palette;
    ULONG Copied;

    if (PalObj == NULL || Colors == NULL)
        return 0;
    Palette = W32K_PALETTE_OF(PalObj);
    if (Start >= Palette->Count)
        return 0;
    Copied = min(Count, Palette->Count - Start);
    RtlCopyMemory(Colors, &Palette->Entries[Start], Copied * sizeof(ULONG));
    return Copied;
}

static
VOID
W32kPaletteMasks(
    _In_ const W32K_PALETTE *Palette,
    _Out_writes_(3) FLONG Masks[3])
{
    ASSERT(Palette->Mode != PAL_INDEXED);

    Masks[0] = Palette->Mode == PAL_BITFIELDS ? Palette->Red : (Palette->Mode == PAL_RGB ? 0x000000FF : 0x00FF0000);
    Masks[1] = Palette->Mode == PAL_BITFIELDS ? Palette->Green : 0x0000FF00;
    Masks[2] = Palette->Mode == PAL_BITFIELDS ? Palette->Blue : (Palette->Mode == PAL_RGB ? 0x00FF0000 : 0x000000FF);
}

/* Colors that need no translation are copied whole, which keeps the alpha of 32-bit pixels */
static
BOOLEAN
W32kSamePaletteFormat(
    _In_ const W32K_PALETTE *Source,
    _In_ const W32K_PALETTE *Destination)
{
    FLONG SourceMasks[3], DestinationMasks[3];

    if (Source == Destination)
        return TRUE;
    if (Source->Mode == PAL_INDEXED || Destination->Mode == PAL_INDEXED)
        return Source->Mode == Destination->Mode && Source->Count == Destination->Count &&
               RtlCompareMemory(Source->Entries, Destination->Entries, Source->Count * sizeof(ULONG)) ==
                   Source->Count * sizeof(ULONG);
    W32kPaletteMasks(Source, SourceMasks);
    W32kPaletteMasks(Destination, DestinationMasks);
    return SourceMasks[0] == DestinationMasks[0] && SourceMasks[1] == DestinationMasks[1] &&
           SourceMasks[2] == DestinationMasks[2];
}

VOID
NTAPI
W32kEngInitXlate(
    _Out_ PW32K_XLATE Xlate,
    _In_opt_ PW32K_PALETTE Source,
    _In_opt_ PW32K_PALETTE Destination)
{
    ULONG Index;

    RtlZeroMemory(Xlate, FIELD_OFFSET(W32K_XLATE, Table));
    Xlate->XlateObj.iUniq = 0;
    Xlate->SourcePalette = Source;
    Xlate->DestinationPalette = Destination;

    if (Source == NULL || Destination == NULL || W32kSamePaletteFormat(Source, Destination))
    {
        Xlate->XlateObj.flXlate = XO_TRIVIAL;
        Xlate->XlateObj.iSrcType = Source != NULL ? Source->Mode : 0;
        Xlate->XlateObj.iDstType = Destination != NULL ? Destination->Mode : 0;
        return;
    }

    Xlate->XlateObj.iSrcType = Source->Mode;
    Xlate->XlateObj.iDstType = Destination->Mode;
    if (Source->Mode == PAL_INDEXED && Source->Count <= RTL_NUMBER_OF(Xlate->Table))
    {
        for (Index = 0; Index < Source->Count; Index++)
            Xlate->Table[Index] = W32kPaletteFromRgb(Destination, W32kPaletteToRgb(Source, Index));
        Xlate->XlateObj.flXlate = XO_TABLE;
        Xlate->XlateObj.cEntries = Source->Count;
        Xlate->XlateObj.pulXlate = Xlate->Table;
    }
}

ULONG
NTAPI
W32kEngTranslate(
    _In_opt_ XLATEOBJ *XlateObj,
    _In_ ULONG Color)
{
    PW32K_XLATE Xlate;

    if (XlateObj == NULL || (XlateObj->flXlate & XO_TRIVIAL))
        return Color;
    if (XlateObj->flXlate & XO_TO_MONO)
    {
        ASSERT(XlateObj->pulXlate != NULL);
        return Color == XlateObj->pulXlate[0] ? 1 : 0;
    }
    if (XlateObj->flXlate & XO_TABLE)
        return Color < XlateObj->cEntries ? XlateObj->pulXlate[Color] : 0;

    Xlate = CONTAINING_RECORD(XlateObj, W32K_XLATE, XlateObj);
    ASSERT(Xlate->SourcePalette != NULL);
    ASSERT(Xlate->DestinationPalette != NULL);
    return W32kPaletteFromRgb(Xlate->DestinationPalette,
                              W32kCopiedColor(Xlate->SourcePalette, Xlate->DestinationPalette,
                                              W32kPaletteToRgb(Xlate->SourcePalette, Color)));
}

static
VOID
W32kInitChannelPath(
    _Out_ PW32K_CHANNEL_PATH Path,
    _In_ FLONG Source,
    _In_ FLONG Destination)
{
    ULONG From = W32kMaskWidth(Source), To = W32kMaskWidth(Destination);

    Path->Mask = Source;
    Path->Down = W32kMaskShift(Source);
    Path->WidenUp = From >= 8 ? 0 : 8 - From;
    Path->WidenDown = From >= 8 ? From - 8 : 0;
    Path->Repeat = From >= 8 ? 31 : From;
    Path->PackUp = To >= 8 ? To - 8 : 0;
    Path->PackDown = To >= 8 ? 0 : 8 - To;
    Path->Up = W32kMaskShift(Destination);
    /* A channel that gets no wider keeps its upper bits: one mask and one shift */
    Path->Kept = To <= From && To <= 8 && Path->Down + From >= Path->Up + To && Path->Down + From - Path->Up - To < 32 &&
                 (Source >> Path->Down) == (FLONG)((1ULL << From) - 1);
    Path->KeptDown = Path->Kept ? Path->Down + From - Path->Up - To : 0;
    Path->KeptMask = Path->Kept && To != 0 ? Source & ~((1UL << (Path->Down + From - To)) - 1) : 0;
}

W32K_PIXEL_STEP
FORCEINLINE
ULONG
W32kMoveChannel(
    _In_ const W32K_CHANNEL_PATH *Path,
    _In_ ULONG Color)
{
    ULONG Value = (((Color & Path->Mask) >> Path->Down) << Path->WidenUp) >> Path->WidenDown;

    Value = (Value | (Value >> Path->Repeat)) & 0xFF;
    return ((Value << Path->PackUp) >> Path->PackDown) << Path->Up;
}

/* The nearest entry of a palette takes a search: the colors of a run seldom differ much */
#define W32K_NEAREST_CACHE 32

static
VOID
W32kTranslateRunToEntries(
    _In_ XLATEOBJ *Xlate,
    _Inout_updates_(Count) PULONG Colors,
    _In_ LONG Count)
{
    ULONG Keys[W32K_NEAREST_CACHE], Values[W32K_NEAREST_CACHE], Slot, Used = 0;
    LONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        Slot = (Colors[Index] ^ (Colors[Index] >> 5) ^ (Colors[Index] >> 11) ^ (Colors[Index] >> 19)) %
               W32K_NEAREST_CACHE;
        if (!(Used & (1UL << Slot)) || Keys[Slot] != Colors[Index])
        {
            Used |= 1UL << Slot;
            Keys[Slot] = Colors[Index];
            Values[Slot] = W32kEngTranslate(Xlate, Colors[Index]);
        }
        Colors[Index] = Values[Slot];
    }
}

W32K_PIXEL_LOOP
VOID
NTAPI
W32kEngTranslateRun(
    _In_opt_ XLATEOBJ *XlateObj,
    _Inout_updates_(Count) PULONG Colors,
    _In_ LONG Count)
{
    FLONG SourceMasks[3], DestinationMasks[3];
    W32K_CHANNEL_PATH Red, Green, Blue;
    const ULONG *Table;
    PW32K_XLATE Xlate;
    LONG Index;

    ASSERT(Count > 0);
    ASSERT(Count <= W32K_ENG_RUN);
    if (XlateObj == NULL || (XlateObj->flXlate & XO_TRIVIAL))
        return;
    Table = XlateObj->pulXlate;
    if (XlateObj->flXlate & XO_TO_MONO)
    {
        ULONG One = Table[0];

        for (Index = 0; Index < Count; Index++)
            Colors[Index] = Colors[Index] == One;
        return;
    }
    if (XlateObj->flXlate & XO_TABLE)
    {
        if (XlateObj->cEntries == 2)
        {
            ULONG Zero = Table[0], Change = Table[0] ^ Table[1];

            for (Index = 0; Index < Count; Index++)
                Colors[Index] = Colors[Index] < 2 ? Zero ^ (Change & (0 - Colors[Index])) : 0;
            return;
        }
        for (Index = 0; Index < Count; Index++)
            Colors[Index] = Colors[Index] < XlateObj->cEntries ? Table[Colors[Index]] : 0;
        return;
    }
    Xlate = CONTAINING_RECORD(XlateObj, W32K_XLATE, XlateObj);
    ASSERT(Xlate->SourcePalette != NULL);
    ASSERT(Xlate->DestinationPalette != NULL);
    if (Xlate->SourcePalette->Mode == PAL_INDEXED || Xlate->DestinationPalette->Mode == PAL_INDEXED)
    {
        W32kTranslateRunToEntries(XlateObj, Colors, Count);
        return;
    }
    if (!Xlate->PathsKnown)
    {
        W32kPaletteMasks(Xlate->SourcePalette, SourceMasks);
        W32kPaletteMasks(Xlate->DestinationPalette, DestinationMasks);
        for (Index = 0; Index < 3; Index++)
            W32kInitChannelPath(&Xlate->Paths[Index], SourceMasks[Index], DestinationMasks[Index]);
        Xlate->PathsKnown = TRUE;
    }
    Red = Xlate->Paths[0];
    Green = Xlate->Paths[1];
    Blue = Xlate->Paths[2];
    if (Red.Kept && Green.Kept && Blue.Kept)
    {
        for (Index = 0; Index < Count; Index++)
        {
            Colors[Index] = ((Colors[Index] & Red.KeptMask) >> Red.KeptDown) |
                            ((Colors[Index] & Green.KeptMask) >> Green.KeptDown) |
                            ((Colors[Index] & Blue.KeptMask) >> Blue.KeptDown);
        }
        return;
    }
    for (Index = 0; Index < Count; Index++)
    {
        Colors[Index] = W32kMoveChannel(&Red, Colors[Index]) | W32kMoveChannel(&Green, Colors[Index]) |
                        W32kMoveChannel(&Blue, Colors[Index]);
    }
}

ENGAPI
ULONG
APIENTRY
XLATEOBJ_iXlate(
    _In_ XLATEOBJ *XlateObj,
    _In_ ULONG Color)
{
    return W32kEngTranslate(XlateObj, Color);
}

ENGAPI
ULONG *
APIENTRY
XLATEOBJ_piVector(
    _In_ XLATEOBJ *XlateObj)
{
    if (XlateObj == NULL || !(XlateObj->flXlate & XO_TABLE))
        return NULL;
    return XlateObj->pulXlate;
}

ENGAPI
ULONG
APIENTRY
XLATEOBJ_cGetPalette(
    _In_ XLATEOBJ *XlateObj,
    _In_ ULONG Which,
    _In_ ULONG Count,
    _Out_writes_opt_(Count) ULONG *Colors)
{
    PW32K_XLATE Xlate;
    PW32K_PALETTE Palette;
    ULONG Copied;

    if (XlateObj == NULL)
        return 0;
    Xlate = CONTAINING_RECORD(XlateObj, W32K_XLATE, XlateObj);

    switch (Which)
    {
        case XO_SRCPALETTE:
        case XO_SRCBITFIELDS:
            Palette = Xlate->SourcePalette;
            break;
        case XO_DESTPALETTE:
        case XO_DESTDCPALETTE:
        case XO_DESTBITFIELDS:
            Palette = Xlate->DestinationPalette;
            break;
        default:
            return 0;
    }
    if (Palette == NULL)
        return 0;

    if (Which == XO_SRCBITFIELDS || Which == XO_DESTBITFIELDS)
    {
        if (Palette->Mode != PAL_BITFIELDS || Colors == NULL || Count < 3)
            return 0;
        Colors[0] = Palette->Red;
        Colors[1] = Palette->Green;
        Colors[2] = Palette->Blue;
        return 3;
    }

    if (Palette->Mode != PAL_INDEXED)
        return 0;
    if (Colors == NULL)
        return Palette->Count;
    Copied = min(Count, Palette->Count);
    RtlCopyMemory(Colors, Palette->Entries, Copied * sizeof(ULONG));
    return Copied;
}

ENGAPI
HANDLE
APIENTRY
XLATEOBJ_hGetColorTransform(
    _In_ XLATEOBJ *XlateObj)
{
    UNREFERENCED_PARAMETER(XlateObj);
    return NULL;
}
