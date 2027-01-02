/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Drawing on the surface of a DC: device colors, brushes, clipping and the fill services
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "draw.h"
#include "dibinfo.h"

typedef struct _W32K_POLYPATBLT
{
    INT Left;
    INT Top;
    INT Width;
    INT Height;
    HBRUSH Brush;
} W32K_POLYPATBLT, *PW32K_POLYPATBLT;

static W32K_PALETTE W32kRgbPalette = { .Mode = PAL_RGB, .Flags = W32K_PALETTE_SOLID_COLOR };
static W32K_PALETTE W32kDdb16Palette = { .Mode = PAL_BITFIELDS, .Red = 0xF800, .Green = 0x07E0, .Blue = 0x001F };
static W32K_PALETTE W32kDdb32Palette = { .Mode = PAL_BGR };

#define W32K_HATCH_COUNT (HS_DIAGCROSS + 1)

static const UCHAR W32kHatchBits[W32K_HATCH_COUNT][8][4] =
{
    { { 0x00 }, { 0x00 }, { 0x00 }, { 0xFF }, { 0x00 }, { 0x00 }, { 0x00 }, { 0x00 } },
    { { 0x08 }, { 0x08 }, { 0x08 }, { 0x08 }, { 0x08 }, { 0x08 }, { 0x08 }, { 0x08 } },
    { { 0x80 }, { 0x40 }, { 0x20 }, { 0x10 }, { 0x08 }, { 0x04 }, { 0x02 }, { 0x01 } },
    { { 0x01 }, { 0x02 }, { 0x04 }, { 0x08 }, { 0x10 }, { 0x20 }, { 0x40 }, { 0x80 } },
    { { 0x08 }, { 0x08 }, { 0x08 }, { 0xFF }, { 0x08 }, { 0x08 }, { 0x08 }, { 0x08 } },
    { { 0x81 }, { 0x42 }, { 0x24 }, { 0x18 }, { 0x18 }, { 0x24 }, { 0x42 }, { 0x81 } },
};

#define W32K_HATCH_SURFACE(Index)                                                                   \
    {                                                                                               \
        .sizlBitmap = { 8, 8 }, .cjBits = sizeof(W32kHatchBits[Index]),                            \
        .pvBits = (PVOID)W32kHatchBits[Index], .pvScan0 = (PVOID)W32kHatchBits[Index],              \
        .lDelta = sizeof(W32kHatchBits[Index][0]), .iBitmapFormat = BMF_1BPP, .iType = STYPE_BITMAP, \
        .fjBitmap = BMF_TOPDOWN                                                                     \
    }

static SURFOBJ W32kHatchSurfaces[W32K_HATCH_COUNT] =
{
    W32K_HATCH_SURFACE(HS_HORIZONTAL),
    W32K_HATCH_SURFACE(HS_VERTICAL),
    W32K_HATCH_SURFACE(HS_FDIAGONAL),
    W32K_HATCH_SURFACE(HS_BDIAGONAL),
    W32K_HATCH_SURFACE(HS_CROSS),
    W32K_HATCH_SURFACE(HS_DIAGCROSS),
};

/* A 4 or 8 bpp DDB has no color table of its own: its indices are those of the default color table */
static
HPALETTE
W32kCreateIndexedDdbPalette(
    _In_ ULONG BitCount)
{
    W32K_DIB_INFO Info;

    ASSERT(BitCount == 4 || BitCount == 8);

    RtlZeroMemory(&Info.Info.bmiHeader, sizeof(Info.Info.bmiHeader));
    Info.Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Info.Info.bmiHeader.biBitCount = (WORD)BitCount;
    Info.Info.bmiHeader.biClrUsed = 1UL << BitCount;
    RtlCopyMemory(Info.Info.bmiColors, W32kDefaultColorTable(BitCount), Info.Info.bmiHeader.biClrUsed * sizeof(RGBQUAD));
    return W32kCreateDibPalette(&Info.Info, NULL);
}

static
PW32K_PALETTE
W32kDrawSurfacePalette(
    _Inout_ PW32K_DRAW Draw)
{
    PW32K_PALETTE Palette = &Draw->Local.Palette;
    PULONG Entries = Palette->Storage;
    PW32K_PDEV Pdev = W32K_SURFACE_OF(Draw->Surface)->Pdev;
    PW32K_BITMAP Bitmap = Draw->Bitmap;

    if (Bitmap != NULL && Bitmap->Palette != NULL)
    {
        Draw->Referenced = W32kEngReferencePalette(Bitmap->Palette);
        if (Draw->Referenced != NULL)
            return Draw->Referenced;
    }
    if (Pdev != NULL && Pdev->Palette != NULL)
    {
        Draw->Referenced = W32kEngReferencePalette(Pdev->Palette);
        if (Draw->Referenced != NULL)
            return Draw->Referenced;
    }
    if (Bitmap != NULL && !Bitmap->Dib.Present && (Bitmap->Info.bmBitsPixel == 4 || Bitmap->Info.bmBitsPixel == 8))
    {
        ASSERT(Draw->Created == NULL);
        Draw->Created = W32kCreateIndexedDdbPalette(Bitmap->Info.bmBitsPixel);
        Draw->Referenced = W32kEngReferencePalette(Draw->Created);
        if (Draw->Referenced != NULL)
            return Draw->Referenced;
    }
    RtlZeroMemory(&Draw->Local, sizeof(Draw->Local));
    Palette->Entries = Entries;
    switch (Draw->Surface->iBitmapFormat)
    {
        case BMF_1BPP:
            Palette->Mode = PAL_INDEXED;
            Palette->Flags = W32K_PALETTE_MONO_DDB;
            Palette->Count = 2;
            Entries[0] = RGB(0, 0, 0);
            Entries[1] = RGB(0xFF, 0xFF, 0xFF);
            break;
        case BMF_16BPP:
            /* FIXME: 16 bpp DIB sections with BI_BITFIELDS masks other than 5-6-5 */
            Palette->Mode = PAL_BITFIELDS;
            Palette->Red = 0xF800;
            Palette->Green = 0x07E0;
            Palette->Blue = 0x001F;
            break;
        case BMF_4BPP:
        case BMF_8BPP:
            /* TODO: the system palette of an indexed device surface */
            Palette->Mode = PAL_INDEXED;
            Palette->Count = 2;
            Entries[0] = RGB(0, 0, 0);
            Entries[1] = RGB(0xFF, 0xFF, 0xFF);
            break;
        default:
            Palette->Mode = PAL_BGR;
            break;
    }
    return Palette;
}

static
VOID
W32kDrawReleaseLimit(
    _Inout_ PW32K_DRAW Draw)
{
    if (Draw->Limited)
        W32kRgnFree(&Draw->Limit);
    Draw->Limited = FALSE;
}

BOOLEAN
W32kDrawBegin(
    _In_ PW32K_DC Dc,
    _Out_ PW32K_DRAW Draw,
    _In_opt_ const RECTL *Limit)
{
    const W32K_RGN *Region;
    RECT Rect;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(Dc->Lock != 0);
    RtlZeroMemory(Draw, FIELD_OFFSET(W32K_DRAW, Local));
    Draw->Dc = Dc;
    if (Dc->Surface == NULL || Dc->Kind == W32kDcInfo)
        return FALSE;
    Draw->Surface = &Dc->Surface->SurfObj;
    if (Dc->Bitmap != NULL && &Dc->Bitmap->Surface.SurfObj == Draw->Surface)
        Draw->Bitmap = Dc->Bitmap;
    if (Draw->Surface->pvScan0 == NULL && !(Dc->Surface->Hooks & (HOOK_BITBLT | HOOK_TEXTOUT)))
        return FALSE;
    W32kDcReadAttr(Dc, &Draw->Attr);
    Region = W32kDcClipRegion(Dc);
    if (Limit != NULL)
    {
        Rect.left = Limit->left;
        Rect.top = Limit->top;
        Rect.right = Limit->right;
        Rect.bottom = Limit->bottom;
        W32kRgnInitialize(&Draw->Limit);
        Draw->Limited = TRUE;
        if (!W32kRgnCombineRect(&Draw->Limit, Region, &Rect, RGN_AND))
        {
            W32kDrawReleaseLimit(Draw);
            return FALSE;
        }
        Region = &Draw->Limit;
    }
    if (Region->Count == 0)
    {
        W32kDrawReleaseLimit(Draw);
        return FALSE;
    }
    RtlZeroMemory(&Draw->Clip, sizeof(Draw->Clip));
    Draw->Clip.ClipObj.rclBounds.left = Region->Extents.left;
    Draw->Clip.ClipObj.rclBounds.top = Region->Extents.top;
    Draw->Clip.ClipObj.rclBounds.right = Region->Extents.right;
    Draw->Clip.ClipObj.rclBounds.bottom = Region->Extents.bottom;
    Draw->Clip.ClipObj.iDComplexity = Region->Count == 1 ? DC_RECT : DC_COMPLEX;
    Draw->Clip.ClipObj.iFComplexity = Region->Count == 1 ? FC_RECT : FC_RECT4;
    Draw->Clip.ClipObj.iMode = TC_RECTANGLES;
    C_ASSERT(sizeof(RECT) == sizeof(RECTL));
    Draw->Clip.Rects = (PRECTL)W32kRgnRects(Region);
    Draw->Clip.Count = Region->Count;
    if (W32kOpenScreenSurface(Draw->Surface, &Draw->Clip.ClipObj.rclBounds))
        Draw->Opened = Draw->Surface;
    Draw->Palette = W32kDrawSurfacePalette(Draw);
    Draw->Drawn.left = MAXLONG;
    Draw->Drawn.top = MAXLONG;
    Draw->Drawn.right = MINLONG;
    Draw->Drawn.bottom = MINLONG;
    Draw->Active = TRUE;
    return TRUE;
}

BOOLEAN
W32kDrawBeginSource(
    _In_ PW32K_DC Dc,
    _Out_ PW32K_DRAW Draw)
{
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(Dc->Lock != 0);
    RtlZeroMemory(Draw, FIELD_OFFSET(W32K_DRAW, Local));
    Draw->Dc = Dc;
    if (Dc->Surface == NULL || Dc->Kind == W32kDcInfo)
        return FALSE;
    Draw->Surface = &Dc->Surface->SurfObj;
    if (Dc->Bitmap != NULL && &Dc->Bitmap->Surface.SurfObj == Draw->Surface)
        Draw->Bitmap = Dc->Bitmap;
    W32kDcReadAttr(Dc, &Draw->Attr);
    if (W32kOpenScreenSurface(Draw->Surface, NULL))
        Draw->Opened = Draw->Surface;
    Draw->Palette = W32kDrawSurfacePalette(Draw);
    Draw->Drawn.left = MAXLONG;
    Draw->Drawn.top = MAXLONG;
    Draw->Drawn.right = MINLONG;
    Draw->Drawn.bottom = MINLONG;
    Draw->Active = TRUE;
    return TRUE;
}

static
VOID
W32kDrawBeginWithoutDc(
    _In_ PW32K_SURFACE Surface,
    _In_opt_ PW32K_BITMAP Bitmap,
    _Out_ PW32K_DRAW Draw)
{
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(Surface->Header.References > 0);
    ASSERT(Bitmap == NULL || &Bitmap->Surface == Surface);
    RtlZeroMemory(Draw, FIELD_OFFSET(W32K_DRAW, Local));
    Draw->Bitmap = Bitmap;
    Draw->Surface = &Surface->SurfObj;
    Draw->Attr.TextColor = RGB(0, 0, 0);
    Draw->Attr.BackgroundColor = RGB(0xFF, 0xFF, 0xFF);
    Draw->Palette = W32kDrawSurfacePalette(Draw);
    Draw->Drawn.left = MAXLONG;
    Draw->Drawn.top = MAXLONG;
    Draw->Drawn.right = MINLONG;
    Draw->Drawn.bottom = MINLONG;
    Draw->Active = TRUE;
}

VOID
W32kDrawBeginSurface(
    _In_ PW32K_SURFACE Surface,
    _Out_ PW32K_DRAW Draw)
{
    W32kDrawBeginWithoutDc(Surface, NULL, Draw);
}

VOID
W32kDrawBeginBitmap(
    _In_ PW32K_BITMAP Bitmap,
    _Out_ PW32K_DRAW Draw)
{
    ASSERT(Bitmap != NULL);
    W32kDrawBeginWithoutDc(&Bitmap->Surface, Bitmap, Draw);
}

BOOLEAN
W32kDrawIsMonoDdb(
    _In_ const W32K_DRAW *Draw)
{
    if (Draw->Surface->iBitmapFormat != BMF_1BPP)
        return FALSE;
    return Draw->Bitmap == NULL || Draw->Bitmap->Palette == NULL;
}

VOID
W32kDrawInitXlate(
    _In_ PW32K_DRAW Target,
    _In_ PW32K_DRAW Source,
    _Out_ PW32K_XLATE Xlate)
{
    BOOLEAN SourceMono = W32kDrawIsMonoDdb(Source);
    BOOLEAN TargetMono = W32kDrawIsMonoDdb(Target);

    ASSERT(Target->Active);
    ASSERT(Source->Active);
    if (SourceMono && !TargetMono)
    {
        RtlZeroMemory(Xlate, FIELD_OFFSET(W32K_XLATE, Table));
        Xlate->Table[0] = W32kDrawColor(Target, Target->Attr.TextColor);
        Xlate->Table[1] = W32kDrawColor(Target, Target->Attr.BackgroundColor);
        Xlate->XlateObj.flXlate = XO_TABLE;
        Xlate->XlateObj.iSrcType = PAL_INDEXED;
        Xlate->XlateObj.iDstType = Target->Palette->Mode;
        Xlate->XlateObj.cEntries = 2;
        Xlate->XlateObj.pulXlate = Xlate->Table;
        Xlate->SourcePalette = Source->Palette;
        Xlate->DestinationPalette = Target->Palette;
        return;
    }
    if (TargetMono && !SourceMono)
    {
        RtlZeroMemory(Xlate, FIELD_OFFSET(W32K_XLATE, Table));
        Xlate->Table[0] = W32kDrawColor(Source, Source->Attr.BackgroundColor);
        Xlate->XlateObj.flXlate = XO_TO_MONO;
        Xlate->XlateObj.iSrcType = Source->Palette->Mode;
        Xlate->XlateObj.iDstType = PAL_INDEXED;
        Xlate->XlateObj.cEntries = 1;
        Xlate->XlateObj.pulXlate = Xlate->Table;
        Xlate->SourcePalette = Source->Palette;
        Xlate->DestinationPalette = Target->Palette;
        return;
    }
    W32kEngInitXlate(Xlate, Source->Palette, Target->Palette);
}

/* A monochrome DDB takes the white of the source as 1 and every other color as 0 */
VOID
W32kDrawInitDibXlate(
    _In_ PW32K_DRAW Target,
    _In_opt_ PW32K_PALETTE Source,
    _Out_ PW32K_XLATE Xlate)
{
    ULONG White;

    ASSERT(Target->Active);
    if (Source == NULL || !W32kDrawIsMonoDdb(Target))
    {
        W32kEngInitXlate(Xlate, Source, Target->Palette);
        return;
    }
    White = W32kEngPaletteFromRgb(Source, RGB(0xFF, 0xFF, 0xFF));
    RtlZeroMemory(Xlate, FIELD_OFFSET(W32K_XLATE, Table));
    Xlate->Table[0] = White;
    Xlate->XlateObj.flXlate = XO_TO_MONO;
    Xlate->XlateObj.iSrcType = Source->Mode;
    Xlate->XlateObj.iDstType = PAL_INDEXED;
    Xlate->XlateObj.cEntries = 1;
    Xlate->XlateObj.pulXlate = Xlate->Table;
    Xlate->SourcePalette = Source;
    Xlate->DestinationPalette = Target->Palette;
}

BOOLEAN
W32kDrawStretch(
    _Inout_ PW32K_DRAW Draw,
    _In_ SURFOBJ *Source,
    _In_opt_ SURFOBJ *Mask,
    _In_opt_ POINTL *MaskPoint,
    _In_opt_ XLATEOBJ *Xlate,
    _In_ RECTL *Target,
    _In_ RECTL *SourceRect,
    _In_opt_ PW32K_BRUSH Brush,
    _In_ ROP4 Rop4,
    _In_ BOOLEAN Dib)
{
    PW32K_PDEV Pdev = W32kEngBlitDevice(Draw->Surface, Source, HOOK_STRETCHBLTROP);
    PFN_DrvStretchBltROP DrvStretchBltROP;
    POINTL Origin;
    ULONG Mode;
    BOOL Result;

    ASSERT(Draw->Active);
    ASSERT(Mask == NULL || MaskPoint != NULL);
    Origin.x = Draw->Attr.BrushOrigin.x;
    Origin.y = Draw->Attr.BrushOrigin.y;
    if (Draw->Dc != NULL)
    {
        Origin.x += Draw->Dc->Origin.x;
        Origin.y += Draw->Dc->Origin.y;
    }
    Mode = Draw->Attr.StretchBltMode != 0 ? Draw->Attr.StretchBltMode : BLACKONWHITE;
    if (Pdev != NULL &&
        (DrvStretchBltROP = (PFN_DrvStretchBltROP)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvStretchBltROP)) != NULL)
    {
        EngAcquireSemaphore(Pdev->Lock);
        Result = DrvStretchBltROP(Draw->Surface, Source, Mask, &Draw->Clip.ClipObj, Xlate, NULL, &Origin, Target,
                                  SourceRect, MaskPoint, Mode, Brush != NULL ? &Brush->BrushObj : NULL, Rop4);
        EngReleaseSemaphore(Pdev->Lock);
    }
    else
    {
        Result = W32kEngStretch(Draw->Surface, Source, Mask, &Draw->Clip.ClipObj, Xlate, Target, SourceRect, MaskPoint,
                                Mode, Brush != NULL ? &Brush->BrushObj : NULL, &Origin, Rop4, Dib);
    }
    if (Result)
        W32kDrawAddBounds(Draw, Target);
    return Result != FALSE;
}

BOOLEAN
W32kDrawAlphaBlend(
    _Inout_ PW32K_DRAW Draw,
    _In_ SURFOBJ *Source,
    _In_opt_ XLATEOBJ *Xlate,
    _In_ RECTL *Target,
    _In_ RECTL *SourceRect,
    _In_ BLENDFUNCTION Function)
{
    PW32K_PDEV Pdev = W32kEngBlitDevice(Draw->Surface, Source, HOOK_ALPHABLEND);
    PFN_DrvAlphaBlend DrvAlphaBlend;
    BLENDOBJ Blend;
    BOOL Result;

    ASSERT(Draw->Active);
    ASSERT(Target->left <= Target->right);
    ASSERT(Target->top <= Target->bottom);
    if (Target->left == Target->right || Target->top == Target->bottom)
        return TRUE;
    Blend.BlendFunction = Function;
    if (Pdev != NULL &&
        (DrvAlphaBlend = (PFN_DrvAlphaBlend)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvAlphaBlend)) != NULL)
    {
        EngAcquireSemaphore(Pdev->Lock);
        Result = DrvAlphaBlend(Draw->Surface, Source, &Draw->Clip.ClipObj, Xlate, Target, SourceRect, &Blend);
        EngReleaseSemaphore(Pdev->Lock);
    }
    else
    {
        Result = EngAlphaBlend(Draw->Surface, Source, &Draw->Clip.ClipObj, Xlate, Target, SourceRect, &Blend);
    }
    if (Result)
        W32kDrawAddBounds(Draw, Target);
    return Result != FALSE;
}

BOOLEAN
W32kDrawTransparentBlt(
    _Inout_ PW32K_DRAW Draw,
    _In_ SURFOBJ *Source,
    _In_opt_ XLATEOBJ *Xlate,
    _In_ RECTL *Target,
    _In_ RECTL *SourceRect,
    _In_ ULONG TransparentColor)
{
    PW32K_PDEV Pdev = W32kEngBlitDevice(Draw->Surface, Source, HOOK_TRANSPARENTBLT);
    PFN_DrvTransparentBlt DrvTransparentBlt;
    BOOL Result;

    ASSERT(Draw->Active);
    ASSERT(Target->left < Target->right);
    ASSERT(Target->top < Target->bottom);
    ASSERT(SourceRect->left < SourceRect->right);
    ASSERT(SourceRect->top < SourceRect->bottom);
    if (Pdev != NULL &&
        (DrvTransparentBlt = (PFN_DrvTransparentBlt)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvTransparentBlt)) != NULL)
    {
        EngAcquireSemaphore(Pdev->Lock);
        Result = DrvTransparentBlt(Draw->Surface, Source, &Draw->Clip.ClipObj, Xlate, Target, SourceRect,
                                   TransparentColor, 0);
        EngReleaseSemaphore(Pdev->Lock);
    }
    else
    {
        Result = EngTransparentBlt(Draw->Surface, Source, &Draw->Clip.ClipObj, Xlate, Target, SourceRect,
                                   TransparentColor, 0);
    }
    if (Result)
        W32kDrawAddBounds(Draw, Target);
    return Result != FALSE;
}

BOOLEAN
W32kDrawGradientFill(
    _Inout_ PW32K_DRAW Draw,
    _In_reads_(VertexCount) TRIVERTEX *Vertices,
    _In_ ULONG VertexCount,
    _In_ PVOID Mesh,
    _In_ ULONG MeshCount,
    _In_ RECTL *Extents,
    _In_ ULONG Mode)
{
    PW32K_SURFACE Surface = W32K_SURFACE_OF(Draw->Surface);
    PFN_DrvGradientFill DrvGradientFill;
    W32K_XLATE Xlate;
    POINTL DitherOrigin;
    BOOL Result;

    ASSERT(Draw->Active);
    ASSERT(VertexCount != 0);
    ASSERT(MeshCount != 0);
    ASSERT(Mode <= GRADIENT_FILL_TRIANGLE);
    /* A monochrome bitmap keeps its pixels */
    if (W32kDrawIsMonoDdb(Draw))
    {
        W32kDrawAddBounds(Draw, Extents);
        return TRUE;
    }
    W32kEngInitXlate(&Xlate, &W32kRgbPalette, Draw->Palette);
    DitherOrigin.x = Draw->Dc != NULL ? Draw->Dc->Origin.x : 0;
    DitherOrigin.y = Draw->Dc != NULL ? Draw->Dc->Origin.y : 0;
    if ((Surface->Hooks & HOOK_GRADIENTFILL) && Surface->Pdev != NULL &&
        (DrvGradientFill = (PFN_DrvGradientFill)W32K_PDEV_FUNCTION(Surface->Pdev, INDEX_DrvGradientFill)) != NULL)
    {
        EngAcquireSemaphore(Surface->Pdev->Lock);
        Result = DrvGradientFill(Draw->Surface, &Draw->Clip.ClipObj, &Xlate.XlateObj, Vertices, VertexCount, Mesh,
                                 MeshCount, Extents, &DitherOrigin, Mode);
        EngReleaseSemaphore(Surface->Pdev->Lock);
    }
    else
    {
        Result = EngGradientFill(Draw->Surface, &Draw->Clip.ClipObj, &Xlate.XlateObj, Vertices, VertexCount, Mesh,
                                 MeshCount, Extents, &DitherOrigin, Mode);
    }
    W32kDrawAddBounds(Draw, Extents);
    return Result != FALSE;
}

BOOLEAN
W32kDrawPlgBlt(
    _Inout_ PW32K_DRAW Draw,
    _In_ SURFOBJ *Source,
    _In_opt_ SURFOBJ *Mask,
    _In_opt_ POINTL *MaskPoint,
    _In_opt_ XLATEOBJ *Xlate,
    _In_ POINTFIX *Points,
    _In_ RECTL *SourceRect,
    _In_ const RECTL *Bounds)
{
    PW32K_PDEV Pdev = W32kEngBlitDevice(Draw->Surface, Source, HOOK_PLGBLT);
    PFN_DrvPlgBlt DrvPlgBlt;
    POINTL Origin;
    ULONG Mode;
    BOOL Result;

    ASSERT(Draw->Active);
    ASSERT(Mask == NULL || MaskPoint != NULL);
    Origin.x = Draw->Attr.BrushOrigin.x;
    Origin.y = Draw->Attr.BrushOrigin.y;
    if (Draw->Dc != NULL)
    {
        Origin.x += Draw->Dc->Origin.x;
        Origin.y += Draw->Dc->Origin.y;
    }
    Mode = Draw->Attr.StretchBltMode != 0 ? Draw->Attr.StretchBltMode : BLACKONWHITE;
    if (Pdev != NULL &&
        (DrvPlgBlt = (PFN_DrvPlgBlt)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvPlgBlt)) != NULL)
    {
        EngAcquireSemaphore(Pdev->Lock);
        Result = DrvPlgBlt(Draw->Surface, Source, Mask, &Draw->Clip.ClipObj, Xlate, NULL, &Origin, Points, SourceRect,
                           MaskPoint, Mode);
        EngReleaseSemaphore(Pdev->Lock);
    }
    else
    {
        Result = EngPlgBlt(Draw->Surface, Source, Mask, &Draw->Clip.ClipObj, Xlate, NULL, &Origin, Points, SourceRect,
                           MaskPoint, Mode);
    }
    if (Result)
        W32kDrawAddBounds(Draw, Bounds);
    return Result != FALSE;
}

VOID
W32kDrawEnd(
    _Inout_ PW32K_DRAW Draw)
{
    BOOLEAN Changed;

    if (!Draw->Active)
        return;
    Changed = Draw->Drawn.left < Draw->Drawn.right && Draw->Drawn.top < Draw->Drawn.bottom;
    ASSERT(!Changed || Draw->Opened == NULL || Draw->Opened == Draw->Surface);
    if (Draw->Opened != NULL)
        W32kCloseScreenSurface(Draw->Opened, Changed ? &Draw->Drawn : NULL);
    else if (Changed)
        W32kEngFlushSurface(Draw->Surface, &Draw->Drawn);
    Draw->Opened = NULL;
    if (Changed)
    {
        Draw->Surface->iUniq++;
        W32kCompositionSurfaceDrawn(Draw->Surface, &Draw->Drawn);
        if (Draw->Dc != NULL && Draw->Dc->BoundsEnabled && !Draw->GeometryBounds)
        {
            Draw->Dc->Bounds.left = min(Draw->Dc->Bounds.left, Draw->Drawn.left - Draw->Dc->Origin.x);
            Draw->Dc->Bounds.top = min(Draw->Dc->Bounds.top, Draw->Drawn.top - Draw->Dc->Origin.y);
            Draw->Dc->Bounds.right = max(Draw->Dc->Bounds.right, Draw->Drawn.right - Draw->Dc->Origin.x);
            Draw->Dc->Bounds.bottom = max(Draw->Dc->Bounds.bottom, Draw->Drawn.bottom - Draw->Dc->Origin.y);
        }
    }
    if (Draw->Referenced != NULL)
        W32kDereferenceGdiObject(Draw->Referenced);
    Draw->Referenced = NULL;
    if (Draw->Created != NULL)
        EngDeletePalette(Draw->Created);
    Draw->Created = NULL;
    W32kFreeScratchPatterns(Draw);
    W32kDrawReleaseLimit(Draw);
    Draw->Active = FALSE;
}

ULONG
W32kDrawColor(
    _In_ PW32K_DRAW Draw,
    _In_ COLORREF Color)
{
    PW32K_PALETTE Logical;
    W32K_XLATE Xlate;
    ULONG Bits, Index = LOWORD(Color);
    COLORREF Rgb = Color & 0x00FFFFFF;

    ASSERT(Draw->Active);
    if ((Color >> 16) == 0x10FF)
    {
        Bits = W32kEngBitsPerPixel(Draw->Surface->iBitmapFormat);
        if (Draw->Palette == NULL || Draw->Palette->Mode != PAL_INDEXED || Bits > 8)
            return 0;
        Index = LOBYTE(Index);
        return Index < (1UL << Bits) ? Index : 0;
    }
    if (Color & 0x01000000)
    {
        ASSERT(Draw->Dc == NULL || Draw->Dc->Lock != 0);
        Logical = Draw->Dc != NULL ? Draw->Dc->Palette : W32kGetStockGdiObject(DEFAULT_PALETTE);
        Rgb = 0;
        if (Logical != NULL)
        {
            W32kAcquirePaletteLock(FALSE);
            if (Logical->Count != 0)
                Rgb = Logical->Entries[Index < Logical->Count ? Index : 0] & 0x00FFFFFF;
            W32kReleasePaletteLock(FALSE);
            if (Draw->Dc == NULL)
                W32kDereferenceGdiObject(Logical);
        }
    }
    W32kEngInitXlate(&Xlate, &W32kRgbPalette, Draw->Palette);
    return W32kEngTranslate(&Xlate.XlateObj, Rgb);
}

VOID
W32kDrawLogicalToSurface(
    _In_ PW32K_DRAW Draw,
    _Inout_updates_(Count) PPOINT Points,
    _In_ ULONG Count)
{
    ULONG Index;

    W32kDcLogicalToDevice(&Draw->Attr, &Draw->Dc->World, Points, Count);
    for (Index = 0; Index < Count; Index++)
    {
        Points[Index].x += Draw->Dc->Origin.x;
        Points[Index].y += Draw->Dc->Origin.y;
    }
}

VOID
W32kDrawLogicalRect(
    _In_ PW32K_DRAW Draw,
    _In_ const RECT *Logical,
    _Out_ PRECTL Surface)
{
    POINT Points[2];

    Points[0].x = Logical->left;
    Points[0].y = Logical->top;
    Points[1].x = Logical->right;
    Points[1].y = Logical->bottom;
    W32kDrawLogicalToSurface(Draw, Points, 2);
    /* A mirrored layout maps an edge to the last pixel of the span, not to the one after it */
    if ((Draw->Attr.Layout & LAYOUT_RTL) && (Points[0].x > Points[1].x) == (Logical->left < Logical->right))
    {
        Points[0].x++;
        Points[1].x++;
    }
    Surface->left = min(Points[0].x, Points[1].x);
    Surface->right = max(Points[0].x, Points[1].x);
    Surface->top = min(Points[0].y, Points[1].y);
    Surface->bottom = max(Points[0].y, Points[1].y);
}

VOID
W32kDrawAddBounds(
    _Inout_ PW32K_DRAW Draw,
    _In_ const RECTL *Rect)
{
    RECTL Clipped;

    if (!W32kEngIntersectRect(&Clipped, Rect, &Draw->Clip.ClipObj.rclBounds))
        return;
    Draw->Drawn.left = min(Draw->Drawn.left, Clipped.left);
    Draw->Drawn.top = min(Draw->Drawn.top, Clipped.top);
    Draw->Drawn.right = max(Draw->Drawn.right, Clipped.right);
    Draw->Drawn.bottom = max(Draw->Drawn.bottom, Clipped.bottom);
}

static
VOID
W32kDrawInitPatternTable(
    _In_ PW32K_DRAW Draw,
    _Out_ PW32K_XLATE Xlate,
    _In_ ULONG Count)
{
    ASSERT(Count != 0);
    ASSERT(Count <= RTL_NUMBER_OF(Xlate->Table));
    Xlate->XlateObj.flXlate = XO_TABLE;
    Xlate->XlateObj.iSrcType = PAL_INDEXED;
    Xlate->XlateObj.iDstType = Draw->Palette->Mode;
    Xlate->XlateObj.cEntries = Count;
    Xlate->XlateObj.pulXlate = Xlate->Table;
}

/* The colors of a pattern on the target: palette indices through the DC palette, a monochrome DDB through the text and
 * background colors, others through the palette of the pattern, which lives as long as the brush. A two-color target gets
 * a dithered copy of the pattern */
static
BOOLEAN
W32kDrawRealizePattern(
    _Inout_ PW32K_DRAW Draw,
    _In_ PW32K_GDI_BRUSH Brush,
    _Inout_ PW32K_BRUSH Realized)
{
    PW32K_BITMAP Pattern = Brush->Pattern;
    PW32K_XLATE Xlate = &Realized->PatternXlate;
    SURFOBJ *Surface = &Pattern->Surface.SurfObj;
    ULONG Format = Surface->iBitmapFormat;
    BOOLEAN TwoColors = Draw->Surface->iBitmapFormat == BMF_1BPP;
    COLORREF Colors[256];
    PW32K_PALETTE Logical;
    PW32K_PALETTE Source;
    ULONG Index, Count;

    ASSERT(Draw->Active);
    ASSERT(Draw->Dc == NULL || Draw->Dc->Lock != 0);
    Realized->Pattern = Surface;
    Realized->BrushObj.iSolidColor = 0xFFFFFFFF;
    RtlZeroMemory(Xlate, FIELD_OFFSET(W32K_XLATE, Table));
    if (Brush->Flags & W32K_BRUSH_PAL_INDICES)
    {
        ASSERT(Brush->PaletteIndices == NULL);
        Xlate->XlateObj.flXlate = XO_TRIVIAL;
        return Draw->Palette->Mode == PAL_INDEXED;
    }
    if (Brush->PaletteIndices != NULL && (Format == BMF_1BPP || Format == BMF_4BPP || Format == BMF_8BPP))
    {
        Count = min(Brush->PaletteIndexCount, (ULONG)RTL_NUMBER_OF(Colors));
        Logical = Draw->Dc != NULL ? Draw->Dc->Palette : W32kGetStockGdiObject(DEFAULT_PALETTE);
        ASSERT(Logical != NULL);
        W32kAcquirePaletteLock(FALSE);
        for (Index = 0; Index < Count; Index++)
            Colors[Index] = Logical->Count != 0 ? Logical->Entries[Brush->PaletteIndices[Index] % Logical->Count] : 0;
        W32kReleasePaletteLock(FALSE);
        if (Draw->Dc == NULL)
            W32kDereferenceGdiObject(Logical);
        if (TwoColors && W32kDitherPatternBrush(Draw, Surface, NULL, Colors, Count, Realized))
            return TRUE;
        for (Index = 0; Index < Count; Index++)
            Xlate->Table[Index] = W32kDrawColor(Draw, Colors[Index] & 0x00FFFFFF);
        W32kDrawInitPatternTable(Draw, Xlate, Count);
        return TRUE;
    }
    if (Format == BMF_1BPP && Pattern->Palette == NULL)
    {
        if (TwoColors && W32kHalftoneMonoBrush(Draw, Surface, Realized))
            return TRUE;
        Xlate->Table[0] = W32kDrawColor(Draw, Draw->Attr.TextColor);
        Xlate->Table[1] = W32kDrawColor(Draw, Draw->Attr.BackgroundColor);
        W32kDrawInitPatternTable(Draw, Xlate, 2);
        return TRUE;
    }
    if (Pattern->Palette != NULL)
    {
        Source = W32kEngReferencePalette(Pattern->Palette);
        if (Source != NULL)
        {
            ASSERT(Source->Header.References > 1);
            W32kDereferenceGdiObject(Source);
        }
    }
    else
    {
        ASSERT(Format == BMF_16BPP || Format == BMF_24BPP || Format == BMF_32BPP);
        Source = Format == BMF_16BPP ? &W32kDdb16Palette : &W32kDdb32Palette;
    }
    if (Source == NULL)
        return FALSE;
    if (TwoColors && W32kDitherPatternBrush(Draw, Surface, Source, NULL, 0, Realized))
        return TRUE;
    W32kEngInitXlate(Xlate, Source, Draw->Palette);
    return TRUE;
}

/* The RGB value of a color a program gave: an entry of the DC palette, an index of the surface or a plain color */
static
COLORREF
W32kDrawResolveColor(
    _In_ PW32K_DRAW Draw,
    _In_ COLORREF Color)
{
    PW32K_PALETTE Logical;
    ULONG Index = Color & 0xFFFF;
    COLORREF Rgb = 0;

    if ((Color >> 16) == 0x10FF)
        return W32kEngPaletteToRgb(Draw->Palette, W32kDrawColor(Draw, Color)) & 0x00FFFFFF;
    if (!(Color & 0x01000000))
        return Color & 0x00FFFFFF;
    ASSERT(Draw->Dc == NULL || Draw->Dc->Lock != 0);
    Logical = Draw->Dc != NULL ? Draw->Dc->Palette : W32kGetStockGdiObject(DEFAULT_PALETTE);
    if (Logical == NULL)
        return 0;
    W32kAcquirePaletteLock(FALSE);
    if (Logical->Count != 0)
        Rgb = Logical->Entries[Index < Logical->Count ? Index : 0] & 0x00FFFFFF;
    W32kReleasePaletteLock(FALSE);
    if (Draw->Dc == NULL)
        W32kDereferenceGdiObject(Logical);
    return Rgb;
}

/* A pen or solid brush color a two-color surface lacks takes the entry the background color does not take */
ULONG
W32kDrawPaintColor(
    _In_ PW32K_DRAW Draw,
    _In_ COLORREF Color)
{
    ULONG Pixel = W32kDrawColor(Draw, Color), Index;
    COLORREF Rgb;

    if (Draw->Surface->iBitmapFormat != BMF_1BPP || (Color >> 16) == 0x10FF || Draw->Palette == NULL ||
        Draw->Palette->Mode != PAL_INDEXED)
    {
        return Pixel;
    }
    Rgb = W32kDrawResolveColor(Draw, Color);
    for (Index = 0; Index < 2; Index++)
    {
        if ((W32kEngPaletteToRgb(Draw->Palette, Index) & 0x00FFFFFF) == Rgb)
            return Index;
    }
    /* Only a plain color is taken for the background color: one from a palette with the same value is not */
    if (Color == W32kDrawResolveColor(Draw, Draw->Attr.BackgroundColor))
        return Pixel;
    return (W32kDrawColor(Draw, Draw->Attr.BackgroundColor) ^ 1) & 1;
}

BOOLEAN
W32kDrawRealizeBrush(
    _Inout_ PW32K_DRAW Draw,
    _In_opt_ PW32K_GDI_BRUSH Brush,
    _Out_ PW32K_BRUSH Realized)
{
    COLORREF Color, Rgb;

    RtlZeroMemory(Realized, sizeof(*Realized));
    if (Brush == NULL || Brush->Style == BS_NULL)
        return FALSE;
    Color = (Brush->Flags & W32K_BRUSH_DC) ? Draw->Attr.BrushColor : Brush->Color;
    Realized->Rgb = Color;
    Realized->BrushObj.iSolidColor = W32kDrawPaintColor(Draw, Color);
    if (Brush->Style == BS_PATTERN || Brush->Style == BS_DIBPATTERN || Brush->Style == BS_DIBPATTERNPT)
    {
        return Brush->Pattern != NULL && W32kDrawRealizePattern(Draw, Brush, Realized);
    }
    else if (Brush->Style == BS_HATCHED)
    {
        ASSERT(Brush->Hatch < W32K_HATCH_COUNT);
        Realized->Pattern = &W32kHatchSurfaces[Brush->Hatch];
        Realized->PatternXlate.Table[1] = Realized->BrushObj.iSolidColor;
        /* A monochrome target always shows the hatch of a brush whose color is not the background color */
        if (Draw->Surface->iBitmapFormat == BMF_1BPP &&
            W32kDrawResolveColor(Draw, Color) != W32kDrawResolveColor(Draw, Draw->Attr.BackgroundColor))
            Realized->PatternXlate.Table[0] = Realized->BrushObj.iSolidColor ^ 1;
        else
            Realized->PatternXlate.Table[0] = W32kDrawColor(Draw, Draw->Attr.BackgroundColor);
        W32kDrawInitPatternTable(Draw, &Realized->PatternXlate, 2);
        if (Draw->Attr.BackgroundMode == TRANSPARENT)
            Realized->PatternMask = Realized->Pattern;
        Realized->BrushObj.iSolidColor = 0xFFFFFFFF;
    }
    else if (!(Brush->Flags & W32K_BRUSH_PEN) && (Color >> 16) != 0x10FF && W32kDrawIsMonoDdb(Draw))
    {
        Rgb = W32kDrawResolveColor(Draw, Color);
        if (Rgb != RGB(0, 0, 0) && Rgb != RGB(0xFF, 0xFF, 0xFF))
            W32kDitherSolidBrush(Draw, Rgb, Realized);
    }
    return TRUE;
}

BOOLEAN
W32kDrawBlt(
    _Inout_ PW32K_DRAW Draw,
    _In_ RECTL *Target,
    _In_opt_ SURFOBJ *Source,
    _In_opt_ POINTL *SourcePoint,
    _In_opt_ XLATEOBJ *Xlate,
    _In_opt_ PW32K_BRUSH Brush,
    _In_ ROP4 Rop4)
{
    return W32kDrawMaskBlt(Draw, Target, Source, SourcePoint, NULL, NULL, Xlate, Brush, Rop4);
}

BOOLEAN
W32kDrawMaskBlt(
    _Inout_ PW32K_DRAW Draw,
    _In_ RECTL *Target,
    _In_opt_ SURFOBJ *Source,
    _In_opt_ POINTL *SourcePoint,
    _In_opt_ SURFOBJ *Mask,
    _In_opt_ POINTL *MaskPoint,
    _In_opt_ XLATEOBJ *Xlate,
    _In_opt_ PW32K_BRUSH Brush,
    _In_ ROP4 Rop4)
{
    POINTL Origin;
    BOOL Result;

    ASSERT(Draw->Active);
    ASSERT(Mask == NULL || MaskPoint != NULL);
    if (Target->left >= Target->right || Target->top >= Target->bottom)
        return TRUE;
    Origin.x = Draw->Attr.BrushOrigin.x;
    Origin.y = Draw->Attr.BrushOrigin.y;
    if (Draw->Dc != NULL)
    {
        Origin.x += Draw->Dc->Origin.x;
        Origin.y += Draw->Dc->Origin.y;
    }
    Result = W32kEngSurfaceBitBlt(Draw->Surface, Source, Mask, &Draw->Clip.ClipObj, Xlate, Target, SourcePoint,
                                  MaskPoint, Brush != NULL ? &Brush->BrushObj : NULL, &Origin, Rop4);
    if (Result)
        W32kDrawAddBounds(Draw, Target);
    return Result != FALSE;
}

BOOLEAN
W32kDrawText(
    _Inout_ PW32K_DRAW Draw,
    _In_ STROBJ *StrObj,
    _In_ FONTOBJ *FontObj,
    _In_ PW32K_BRUSH Foreground)
{
    PW32K_SURFACE Surface = W32K_SURFACE_OF(Draw->Surface);
    PFN_DrvTextOut DrvTextOut;
    POINTL Origin = { 0, 0 };
    BOOL Result;

    ASSERT(Draw->Active);
    if ((Surface->Hooks & HOOK_TEXTOUT) && Surface->Pdev != NULL &&
        (DrvTextOut = (PFN_DrvTextOut)W32K_PDEV_FUNCTION(Surface->Pdev, INDEX_DrvTextOut)) != NULL)
    {
        EngAcquireSemaphore(Surface->Pdev->Lock);
        Result = DrvTextOut(Draw->Surface, StrObj, FontObj, &Draw->Clip.ClipObj, NULL, NULL, &Foreground->BrushObj,
                            NULL, &Origin, (R2_COPYPEN << 8) | R2_COPYPEN);
        EngReleaseSemaphore(Surface->Pdev->Lock);
    }
    else
    {
        Result = EngTextOut(Draw->Surface, StrObj, FontObj, &Draw->Clip.ClipObj, NULL, NULL, &Foreground->BrushObj,
                            NULL, &Origin, (R2_COPYPEN << 8) | R2_COPYPEN);
    }
    if (Result)
        W32kDrawAddBounds(Draw, &StrObj->rclBkGround);
    return Result != FALSE;
}

typedef struct _W32K_SUBPIXEL_XLATES
{
    W32K_XLATE Read;
    W32K_XLATE Write;
} W32K_SUBPIXEL_XLATES, *PW32K_SUBPIXEL_XLATES;

#define W32K_SUBPIXEL_LEVELS 6

/* The two colors are mixed in light */
static
ULONG
W32kDrawBlendChannel(
    _In_ ULONG Back,
    _In_ ULONG Fore,
    _In_ ULONG Level,
    _In_reads_(256) const UCHAR *Linear,
    _In_reads_(256) const UCHAR *Curve)
{
    static const USHORT Shares[W32K_SUBPIXEL_LEVELS + 1] = { 0, 171, 341, 512, 683, 853, 1024 };
    ULONG Share;

    ASSERT(Back <= 0xFF);
    ASSERT(Fore <= 0xFF);
    ASSERT(Level <= W32K_SUBPIXEL_LEVELS);
    if (Level == 0 || Back == Fore)
        return Back;
    if (Level == W32K_SUBPIXEL_LEVELS)
        return Fore;
    /* The share of the lighter color, in 1024ths */
    Share = Shares[(Fore > Back) ? Level : W32K_SUBPIXEL_LEVELS - Level];
    return Curve[(Linear[max(Back, Fore)] * Share + Linear[min(Back, Fore)] * (1024 - Share) + 512) / 1024];
}

/* Every level covers its own color and the ones next to it, zero to two for each. Three levels fit together when
 * five such parts add up to them. */
static
BOOLEAN
W32kDrawLevelsFit(
    _In_ LONG First,
    _In_ LONG Middle,
    _In_ LONG Last)
{
    LONG Fall = First - Middle, NextFall = Middle - Last;

    if (Fall < -2 || Fall > 2 || NextFall < -2 || NextFall > 2)
        return FALSE;
    return max(0, Fall) + max(0, NextFall) <= First && First <= min(2, 2 + Fall) + min(2, 2 + NextFall) + 2;
}

/* The nearest levels that fit together, the first ones of several */
static
ULONG
W32kDrawFitLevels(
    _In_ ULONG Levels)
{
    LONG Red = (Levels >> 16) & 0xFF, Green = (Levels >> 8) & 0xFF, Blue = Levels & 0xFF, R, G, B;
    LONG Distance, Best = MAXLONG;
    ULONG Result = 0;

    ASSERT(Red <= W32K_SUBPIXEL_LEVELS);
    ASSERT(Green <= W32K_SUBPIXEL_LEVELS);
    ASSERT(Blue <= W32K_SUBPIXEL_LEVELS);
    if (W32kDrawLevelsFit(Red, Green, Blue))
        return Levels;
    for (R = 0; R <= W32K_SUBPIXEL_LEVELS; R++)
    {
        for (G = 0; G <= W32K_SUBPIXEL_LEVELS; G++)
        {
            for (B = 0; B <= W32K_SUBPIXEL_LEVELS; B++)
            {
                Distance = (R - Red) * (R - Red) + (G - Green) * (G - Green) + (B - Blue) * (B - Blue);
                if (Distance >= Best || !W32kDrawLevelsFit(R, G, B))
                    continue;
                Best = Distance;
                Result = ((ULONG)R << 16) | ((ULONG)G << 8) | (ULONG)B;
            }
        }
    }
    ASSERT(Best != MAXLONG);
    return Result;
}

#define W32K_LEVEL_STEPS (W32K_SUBPIXEL_LEVELS + 1)
#define W32K_LEVEL_KNOWN 0x80000000UL

/* W32kDrawFitLevels searches all levels: what it finds is kept, every thread finds the same */
static
ULONG
W32kDrawFittedLevels(
    _In_ ULONG Levels)
{
    static ULONG Fitted[W32K_LEVEL_STEPS * W32K_LEVEL_STEPS * W32K_LEVEL_STEPS];
    ULONG Index = (((Levels >> 16) & 0xFF) * W32K_LEVEL_STEPS + ((Levels >> 8) & 0xFF)) * W32K_LEVEL_STEPS + (Levels & 0xFF);
    ULONG Result;

    ASSERT(Index < RTL_NUMBER_OF(Fitted));
    Result = ReadULongNoFence(&Fitted[Index]);
    if (!(Result & W32K_LEVEL_KNOWN))
    {
        Result = W32kDrawFitLevels(Levels) | W32K_LEVEL_KNOWN;
        WriteULongNoFence(&Fitted[Index], Result);
    }
    return Result & ~W32K_LEVEL_KNOWN;
}

/* (Coverage * W32K_SUBPIXEL_LEVELS + 0x7F) / 0xFF of each color, in one multiplication of three lanes of 21 bits */
FORCEINLINE
ULONG
W32kDrawLevelsOf(
    _In_ ULONG Coverage)
{
    ULONG64 Lanes = (Coverage & 0xFF) | ((ULONG64)(Coverage & 0xFF00) << 13) | ((ULONG64)(Coverage & 0xFF0000) << 26);

    Lanes = Lanes * (W32K_SUBPIXEL_LEVELS * 0x101) + 0x8080 * (1 | (1ULL << 21) | (1ULL << 42));
    return (ULONG)((Lanes >> 16) & 0x1F) | (ULONG)((Lanes >> 29) & 0x1F00) | (ULONG)((Lanes >> 42) & 0x1F0000);
}

C_ASSERT((W32K_SUBPIXEL_LEVELS * 0x101) * 0xFF + 0x8080 < (1 << 21));

/* Where the glyphs of a string overlap their levels add up */
static
W32K_PIXEL_LOOP
VOID
W32kDrawMergeSubpixelGlyph(
    _Inout_ PULONG Levels,
    _In_ const RECTL *Box,
    _In_ const W32K_SUBPIXEL_GLYPH *Glyph)
{
    SIZE_T Pitch = (SIZE_T)(Box->right - Box->left);
    LONG X, Y;
    ULONG Shift;

    for (Y = max(0, Box->top - Glyph->Origin.y); Y < Glyph->Size.cy && Glyph->Origin.y + Y < Box->bottom; Y++)
    {
        const ULONG *Source = Glyph->Coverage + (SIZE_T)Y * (SIZE_T)Glyph->Size.cx;
        PULONG Row = Levels + (SIZE_T)(Glyph->Origin.y + Y - Box->top) * Pitch;

        for (X = max(0, Box->left - Glyph->Origin.x); X < Glyph->Size.cx && Glyph->Origin.x + X < Box->right; X++)
        {
            PULONG Target = &Row[Glyph->Origin.x + X - Box->left];
            ULONG Sum;

            if ((Source[X] & 0x00FFFFFF) == 0)
                continue;
            Sum = W32kDrawLevelsOf(Source[X]) + *Target;
            if (*Target != 0)
            {
                ULONG Full = 0;

                for (Shift = 0; Shift < 24; Shift += 8)
                    Full |= min((Sum >> Shift) & 0xFF, W32K_SUBPIXEL_LEVELS) << Shift;
                Sum = Full;
            }
            *Target = W32kDrawFittedLevels(Sum);
        }
    }
}

/* Blends Part, in the coordinates of the target; the levels are those of Box, which holds it */
static
VOID
W32kDrawBlendSubpixelRows(
    _Inout_ SURFOBJ *Target,
    _In_ const RECTL *Part,
    _In_ const RECTL *Box,
    _In_ const ULONG *Levels,
    _In_ ULONG Fore,
    _In_reads_(256) const UCHAR *Linear,
    _In_reads_(256) const UCHAR *Curve)
{
    UCHAR Mixed[3][W32K_LEVEL_STEPS];
    ULONG MixedBack = 0, Valid = 0, Channel;
    LONG X, Y;

    ASSERT(Target->iBitmapFormat == BMF_32BPP);
    ASSERT(Part->left >= Box->left && Part->right <= Box->right);
    ASSERT(Part->top >= Box->top && Part->bottom <= Box->bottom);
    ASSERT(Part->left >= 0 && Part->right <= Target->sizlBitmap.cx);
    ASSERT(Part->top >= 0 && Part->bottom <= Target->sizlBitmap.cy);
    for (Y = Part->top; Y < Part->bottom; Y++)
    {
        PULONG Row = (PULONG)((PUCHAR)Target->pvScan0 + (LONG_PTR)Y * Target->lDelta);
        const ULONG *Level = Levels + (SIZE_T)(Y - Box->top) * (SIZE_T)(Box->right - Box->left) + (Part->left - Box->left);

        for (X = Part->left; X < Part->right; X++, Level++)
        {
            ULONG Back, Blend = 0;

            if (*Level == 0)
                continue;
            Back = Row[X];
            /* Most text lies on one color: its mixtures are worked out once */
            if (Back != MixedBack)
            {
                MixedBack = Back;
                Valid = 0;
            }
            for (Channel = 0; Channel < 3; Channel++)
            {
                ULONG Shift = Channel * 8, Step = (*Level >> Shift) & 0xFF, Known = 1UL << (Channel * W32K_LEVEL_STEPS + Step);

                if (!(Valid & Known))
                {
                    Mixed[Channel][Step] = (UCHAR)W32kDrawBlendChannel((Back >> Shift) & 0xFF, (Fore >> Shift) & 0xFF, Step,
                                                                      Linear, Curve);
                    Valid |= Known;
                }
                Blend |= (ULONG)Mixed[Channel][Step] << Shift;
            }
            /* A pixel too thinly covered to change its color keeps its alpha */
            if (Blend != (Back & 0x00FFFFFF))
                Row[X] = Blend;
        }
    }
}

C_ASSERT(3 * W32K_LEVEL_STEPS <= 32);

/* Text on a bitmap the engine draws itself is blended in place, when its pixels are in the order of the blend */
static
BOOLEAN
W32kDrawSubpixelInPlace(
    _Inout_ PW32K_DRAW Draw,
    _Inout_ PW32K_XLATE Xlate,
    _In_ const RECTL *Box,
    _In_ const ULONG *Levels,
    _In_ COLORREF Color,
    _In_reads_(256) const UCHAR *Linear,
    _In_reads_(256) const UCHAR *Curve)
{
    SURFOBJ *Surface = Draw->Surface;
    W32K_PALETTE Order;
    ULONG State = 0;
    RECTL Part;

    if (Surface->iBitmapFormat != BMF_32BPP || Surface->pvScan0 == NULL || Draw->Palette == NULL ||
        (W32K_SURFACE_OF(Surface)->Hooks & HOOK_BITBLT))
    {
        return FALSE;
    }
    RtlZeroMemory(&Order, sizeof(Order));
    Order.Mode = PAL_BGR;
    W32kEngInitXlate(Xlate, Draw->Palette, &Order);
    if (!(Xlate->XlateObj.flXlate & XO_TRIVIAL))
        return FALSE;
    while (W32kEngClipNext(&Draw->Clip.ClipObj, Box, CD_RIGHTDOWN, &State, &Part))
        W32kDrawBlendSubpixelRows(Surface, &Part, Box, Levels, W32kDrawColor(Draw, Color) & 0x00FFFFFF, Linear, Curve);
    Surface->iUniq++;
    W32kDrawAddBounds(Draw, Box);
    return TRUE;
}

BOOLEAN
W32kDrawSubpixelText(
    _Inout_ PW32K_DRAW Draw,
    _In_ const RECTL *Bounds,
    _In_reads_(Count) const W32K_SUBPIXEL_GLYPH *Glyphs,
    _In_ ULONG Count,
    _In_ COLORREF Color,
    _In_reads_(256) const UCHAR *Linear,
    _In_reads_(256) const UCHAR *Curve)
{
    PW32K_SUBPIXEL_XLATES Xlates;
    PW32K_PALETTE Palette = NULL;
    HPALETTE PaletteHandle;
    SURFOBJ *Temp = NULL;
    HSURF Handle = NULL;
    POINTL Corner, Zero = { 0, 0 };
    RECTL Box, Local;
    SIZEL Extent;
    ULONG Fore, Index;
    PULONG Levels;
    BOOLEAN Result = FALSE;

    ASSERT(Draw->Active);
    ASSERT(Count == 0 || Glyphs != NULL);
    Box.left = max(Bounds->left, max(Draw->Clip.ClipObj.rclBounds.left, 0));
    Box.top = max(Bounds->top, max(Draw->Clip.ClipObj.rclBounds.top, 0));
    Box.right = min(Bounds->right, min(Draw->Clip.ClipObj.rclBounds.right, Draw->Surface->sizlBitmap.cx));
    Box.bottom = min(Bounds->bottom, min(Draw->Clip.ClipObj.rclBounds.bottom, Draw->Surface->sizlBitmap.cy));
    if (Count == 0 || Box.left >= Box.right || Box.top >= Box.bottom)
        return TRUE;

    Xlates = ExAllocatePoolZero(PagedPool, sizeof(*Xlates), W32K_TAG_GDIFULL);
    if (Xlates == NULL)
        return FALSE;
    Extent.cx = Box.right - Box.left;
    Extent.cy = Box.bottom - Box.top;
    Levels = ExAllocatePoolZero(PagedPool, (SIZE_T)Extent.cx * (SIZE_T)Extent.cy * sizeof(ULONG), W32K_TAG_GDIFULL);
    if (Levels == NULL)
    {
        ExFreePoolWithTag(Xlates, W32K_TAG_GDIFULL);
        return FALSE;
    }
    for (Index = 0; Index < Count; Index++)
        W32kDrawMergeSubpixelGlyph(Levels, &Box, &Glyphs[Index]);
    if (W32kDrawSubpixelInPlace(Draw, &Xlates->Read, &Box, Levels, Color, Linear, Curve))
    {
        ExFreePoolWithTag(Levels, W32K_TAG_GDIFULL);
        ExFreePoolWithTag(Xlates, W32K_TAG_GDIFULL);
        return TRUE;
    }
    /* The order of a 32 bpp bitmap: its pixels are copied as they are, their alpha included */
    PaletteHandle = EngCreatePalette(PAL_BGR, 0, NULL, 0, 0, 0);
    if (PaletteHandle != NULL)
        Palette = W32kEngReferencePalette(PaletteHandle);
    if (Palette != NULL)
        Handle = (HSURF)EngCreateBitmap(Extent, Extent.cx * (LONG)sizeof(ULONG), BMF_32BPP, BMF_TOPDOWN, NULL);
    if (Handle != NULL)
        Temp = EngLockSurface(Handle);
    if (Temp != NULL)
    {
        W32kEngInitXlate(&Xlates->Read, Draw->Palette, Palette);
        W32kEngInitXlate(&Xlates->Write, Palette, Draw->Palette);
        Local.left = 0;
        Local.top = 0;
        Local.right = Extent.cx;
        Local.bottom = Extent.cy;
        Corner.x = Box.left;
        Corner.y = Box.top;
        /* The surface drawn on, not the composed screen its driver answers screen reads with */
        if (EngBitBlt(Temp, Draw->Surface, NULL, NULL, &Xlates->Read.XlateObj, &Local, &Corner, NULL, NULL, NULL, 0xCCCC))
        {
            Fore = W32kEngTranslate(&Xlates->Read.XlateObj, W32kDrawColor(Draw, Color)) & 0x00FFFFFF;
            W32kDrawBlendSubpixelRows(Temp, &Local, &Local, Levels, Fore, Linear, Curve);
            Result = W32kDrawBlt(Draw, &Box, Temp, &Zero, &Xlates->Write.XlateObj, NULL, 0xCCCC);
        }
    }

    if (Temp != NULL)
        EngUnlockSurface(Temp);
    if (Handle != NULL)
        EngDeleteSurface(Handle);
    if (Palette != NULL)
        W32kDereferenceGdiObject(Palette);
    if (PaletteHandle != NULL)
        EngDeletePalette(PaletteHandle);
    ExFreePoolWithTag(Levels, W32K_TAG_GDIFULL);
    ExFreePoolWithTag(Xlates, W32K_TAG_GDIFULL);
    return Result;
}

static
VOID
W32kDrawBrushOrigin(
    _In_ PW32K_DRAW Draw,
    _Out_ PPOINTL Origin)
{
    Origin->x = Draw->Attr.BrushOrigin.x;
    Origin->y = Draw->Attr.BrushOrigin.y;
    if (Draw->Dc != NULL)
    {
        Origin->x += Draw->Dc->Origin.x;
        Origin->y += Draw->Dc->Origin.y;
    }
}

static
VOID
W32kDrawPathBounds(
    _Inout_ PW32K_DRAW Draw,
    _In_ PATHOBJ *PathObj,
    _In_ LONG Extra)
{
    RECTFX Fix;
    RECTL Bounds;

    PATHOBJ_vGetBounds(PathObj, &Fix);
    Bounds.left = (Fix.xLeft >> 4) - Extra;
    Bounds.top = (Fix.yTop >> 4) - Extra;
    Bounds.right = ((Fix.xRight + 15) >> 4) + 1 + Extra;
    Bounds.bottom = ((Fix.yBottom + 15) >> 4) + 1 + Extra;
    W32kDrawAddBounds(Draw, &Bounds);
}

BOOLEAN
W32kDrawFillPath(
    _Inout_ PW32K_DRAW Draw,
    _In_ PATHOBJ *PathObj,
    _In_ PW32K_BRUSH Brush,
    _In_ MIX Mix,
    _In_ FLONG Options)
{
    PW32K_SURFACE Surface = W32K_SURFACE_OF(Draw->Surface);
    PFN_DrvFillPath DrvFillPath;
    POINTL Origin;
    BOOL Result;

    ASSERT(Draw->Active);
    W32kDrawBrushOrigin(Draw, &Origin);
    if ((Surface->Hooks & HOOK_FILLPATH) && Surface->Pdev != NULL &&
        (DrvFillPath = (PFN_DrvFillPath)W32K_PDEV_FUNCTION(Surface->Pdev, INDEX_DrvFillPath)) != NULL)
    {
        EngAcquireSemaphore(Surface->Pdev->Lock);
        Result = DrvFillPath(Draw->Surface, PathObj, &Draw->Clip.ClipObj, &Brush->BrushObj, &Origin, Mix, Options);
        EngReleaseSemaphore(Surface->Pdev->Lock);
    }
    else
    {
        Result = EngFillPath(Draw->Surface, PathObj, &Draw->Clip.ClipObj, &Brush->BrushObj, &Origin, Mix, Options);
    }
    if (Result)
        W32kDrawPathBounds(Draw, PathObj, 0);
    return Result != FALSE;
}

BOOLEAN
W32kDrawStrokePath(
    _Inout_ PW32K_DRAW Draw,
    _In_ PATHOBJ *PathObj,
    _In_ PW32K_BRUSH Brush,
    _In_ LINEATTRS *LineAttributes,
    _In_ MIX Mix)
{
    PW32K_SURFACE Surface = W32K_SURFACE_OF(Draw->Surface);
    PFN_DrvStrokePath DrvStrokePath;
    POINTL Origin;
    BOOL Result;

    ASSERT(Draw->Active);
    W32kDrawBrushOrigin(Draw, &Origin);
    if ((Surface->Hooks & HOOK_STROKEPATH) && Surface->Pdev != NULL &&
        (DrvStrokePath = (PFN_DrvStrokePath)W32K_PDEV_FUNCTION(Surface->Pdev, INDEX_DrvStrokePath)) != NULL)
    {
        EngAcquireSemaphore(Surface->Pdev->Lock);
        Result = DrvStrokePath(Draw->Surface, PathObj, &Draw->Clip.ClipObj, NULL, &Brush->BrushObj, &Origin,
                               LineAttributes, Mix);
        EngReleaseSemaphore(Surface->Pdev->Lock);
    }
    else
    {
        Result = EngStrokePath(Draw->Surface, PathObj, &Draw->Clip.ClipObj, NULL, &Brush->BrushObj, &Origin,
                               LineAttributes, Mix);
    }
    if (Result)
        W32kDrawPathBounds(Draw, PathObj, 1);
    return Result != FALSE;
}

COLORREF
W32kDrawNearestColor(
    _In_ PW32K_DRAW Draw,
    _In_ COLORREF Color)
{
    W32K_XLATE Xlate;
    ULONG Pixel;

    ASSERT(Draw->Active);
    Pixel = W32kDrawColor(Draw, Color);
    W32kEngInitXlate(&Xlate, Draw->Palette, &W32kRgbPalette);
    return W32kEngTranslate(&Xlate.XlateObj, Pixel) & 0x00FFFFFF;
}

BOOLEAN
W32kDrawSolidRect(
    _Inout_ PW32K_DRAW Draw,
    _In_ const RECTL *Rect,
    _In_ COLORREF Color)
{
    W32K_BRUSH Brush;
    RECTL Target = *Rect;

    RtlZeroMemory(&Brush, sizeof(Brush));
    Brush.Rgb = Color;
    Brush.BrushObj.iSolidColor = W32kDrawColor(Draw, Color);
    return W32kDrawBlt(Draw, &Target, NULL, NULL, NULL, &Brush, W32K_ROP4_PATCOPY);
}

static
BOOLEAN
W32kRopUsesPattern(
    _In_ ULONG Rop3)
{
    return ((Rop3 >> 4) & 0x0F) != (Rop3 & 0x0F);
}

static
BOOL
W32kPatBltLocked(
    _Inout_ PW32K_DRAW Draw,
    _In_opt_ PW32K_GDI_BRUSH Brush,
    _In_ INT Left,
    _In_ INT Top,
    _In_ INT Width,
    _In_ INT Height,
    _In_ ULONG Rop3)
{
    W32K_BRUSH Realized;
    RECT Logical;
    RECTL Target;

    if (Width == 0 || Height == 0)
        return TRUE;
    Logical.left = Left;
    Logical.top = Top;
    Logical.right = Left + Width;
    Logical.bottom = Top + Height;
    W32kDrawLogicalRect(Draw, &Logical, &Target);
    if (W32kRopUsesPattern(Rop3) && !W32kDrawRealizeBrush(Draw, Brush, &Realized))
        return TRUE;
    return W32kDrawBlt(Draw, &Target, NULL, NULL, NULL, W32kRopUsesPattern(Rop3) ? &Realized : NULL,
                       (ROP4)((Rop3 << 8) | Rop3));
}

BOOL
W32kFillDcBackground(
    _In_ HDC Handle,
    _In_opt_ const RECT *Device,
    _In_ ULONG_PTR Background)
{
    PW32K_GDI_BRUSH Brush;
    W32K_BRUSH Realized;
    W32K_DRAW Draw;
    RECTL Target;
    PW32K_DC Dc;
    BOOL Result = TRUE;

    Brush = W32kReferenceClassBrush(Background);
    if (Brush == NULL)
        return FALSE;
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
    {
        W32kDereferenceGdiObject(Brush);
        return FALSE;
    }
    if (W32kDrawBegin(Dc, &Draw, NULL))
    {
        if (Device != NULL)
        {
            Target.left = Device->left + Dc->Origin.x;
            Target.top = Device->top + Dc->Origin.y;
            Target.right = Device->right + Dc->Origin.x;
            Target.bottom = Device->bottom + Dc->Origin.y;
        }
        else
        {
            Target = Draw.Clip.ClipObj.rclBounds;
        }
        if (W32kDrawRealizeBrush(&Draw, Brush, &Realized))
            Result = W32kDrawBlt(&Draw, &Target, NULL, NULL, NULL, &Realized, W32K_ROP4_PATCOPY);
        W32kDrawEnd(&Draw);
    }
    W32kUnlockDc(Dc);
    W32kDereferenceGdiObject(Brush);
    return Result;
}

static
BOOLEAN
W32kIsPatBltRop(
    _In_ ULONG Rop3)
{
    return ((Rop3 >> 2) & 0x33) == (Rop3 & 0x33);
}

BOOL
APIENTRY
NtGdiPatBlt(
    _In_ HDC Handle,
    _In_ INT Left,
    _In_ INT Top,
    _In_ INT Width,
    _In_ INT Height,
    _In_ DWORD Rop)
{
    ULONG Rop3 = (Rop >> 16) & 0xFF;
    W32K_DRAW Draw;
    PW32K_DC Dc;
    BOOL Result = TRUE;

    if (!W32kIsPatBltRop(Rop3))
        return FALSE;
    W32kMergeFramesUnderRect(Handle, Left, Top, Width, Height);
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    if (W32kDrawBegin(Dc, &Draw, NULL))
    {
        Result = W32kPatBltLocked(&Draw, Dc->Brush, Left, Top, Width, Height, Rop3);
        W32kDrawEnd(&Draw);
    }
    W32kUnlockDc(Dc);
    return Result;
}

BOOL
APIENTRY
NtGdiPolyPatBlt(
    _In_ HDC Handle,
    _In_ DWORD Rop,
    _In_reads_(Count) PW32K_POLYPATBLT Rects,
    _In_ DWORD Count,
    _In_ DWORD Mode)
{
    ULONG Rop3 = (Rop >> 16) & 0xFF;
    PW32K_POLYPATBLT Captured;
    PW32K_GDI_BRUSH Brush;
    W32K_DRAW Draw;
    PW32K_DC Dc;
    BOOL Result = TRUE;
    DWORD Index;

    UNREFERENCED_PARAMETER(Mode);
    if (!W32kIsPatBltRop(Rop3) || Rects == NULL || Count == 0 || Count > MAXULONG / sizeof(W32K_POLYPATBLT))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Captured = ExAllocatePoolZero(PagedPool, Count * sizeof(W32K_POLYPATBLT), W32K_TAG_GDIFULL);
    if (Captured == NULL)
        return FALSE;
    _SEH2_TRY
    {
        ProbeForRead(Rects, Count * sizeof(W32K_POLYPATBLT), sizeof(ULONG));
        RtlCopyMemory(Captured, Rects, Count * sizeof(W32K_POLYPATBLT));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        ExFreePoolWithTag(Captured, W32K_TAG_GDIFULL);
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    W32kMergeFramesUnder(Handle, NULL);
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
    {
        ExFreePoolWithTag(Captured, W32K_TAG_GDIFULL);
        return FALSE;
    }
    if (W32kDrawBegin(Dc, &Draw, NULL))
    {
        for (Index = 0; Index < Count; Index++)
        {
            Brush = Captured[Index].Brush != NULL ? W32kReferenceBrush(Captured[Index].Brush) : NULL;
            if (!W32kPatBltLocked(&Draw, Brush != NULL ? Brush : Dc->Brush, Captured[Index].Left,
                                  Captured[Index].Top, Captured[Index].Width, Captured[Index].Height, Rop3))
                Result = FALSE;
            if (Brush != NULL)
                W32kDereferenceGdiObject(Brush);
        }
        W32kDrawEnd(&Draw);
    }
    W32kUnlockDc(Dc);
    ExFreePoolWithTag(Captured, W32K_TAG_GDIFULL);
    return Result;
}
