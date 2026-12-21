/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GDI engine stretching, transparent and alpha blits, gradients and parallelograms
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "engfullp.h"

typedef struct _W32K_STRETCH
{
    RECTL Target;
    LONG SourceLeft;
    LONG SourceTop;
    LONG SourceWidth;
    LONG SourceHeight;
    BOOLEAN MirrorX;
    BOOLEAN MirrorY;
} W32K_STRETCH, *PW32K_STRETCH;

static
BOOLEAN
W32kIsDrawable(
    _In_opt_ SURFOBJ *Surface)
{
    return Surface != NULL && Surface->pvScan0 != NULL && W32kEngBitsPerPixel(Surface->iBitmapFormat) != 0;
}

static
BOOLEAN
W32kPrepareStretch(
    _In_ const RECTL *Target,
    _In_ const RECTL *Source,
    _Out_ PW32K_STRETCH Stretch)
{
    BOOLEAN TargetFlipX = Target->left > Target->right, TargetFlipY = Target->top > Target->bottom;
    BOOLEAN SourceFlipX = Source->left > Source->right, SourceFlipY = Source->top > Source->bottom;

    Stretch->Target.left = min(Target->left, Target->right);
    Stretch->Target.right = max(Target->left, Target->right);
    Stretch->Target.top = min(Target->top, Target->bottom);
    Stretch->Target.bottom = max(Target->top, Target->bottom);
    Stretch->SourceLeft = min(Source->left, Source->right);
    Stretch->SourceTop = min(Source->top, Source->bottom);
    Stretch->SourceWidth = max(Source->left, Source->right) - Stretch->SourceLeft;
    Stretch->SourceHeight = max(Source->top, Source->bottom) - Stretch->SourceTop;
    Stretch->MirrorX = TargetFlipX != SourceFlipX;
    Stretch->MirrorY = TargetFlipY != SourceFlipY;
    return Stretch->Target.left < Stretch->Target.right && Stretch->Target.top < Stretch->Target.bottom &&
           Stretch->SourceWidth > 0 && Stretch->SourceHeight > 0;
}

static
BOOLEAN
W32kStretchSource(
    _In_ const W32K_STRETCH *Stretch,
    _In_ SURFOBJ *Source,
    _In_ LONG X,
    _In_ LONG Y,
    _Out_ PLONG SourceX,
    _Out_ PLONG SourceY)
{
    LONG Width = Stretch->Target.right - Stretch->Target.left;
    LONG Height = Stretch->Target.bottom - Stretch->Target.top;
    LONG Dx = X - Stretch->Target.left, Dy = Y - Stretch->Target.top;

    if (Stretch->MirrorX)
        Dx = Width - 1 - Dx;
    if (Stretch->MirrorY)
        Dy = Height - 1 - Dy;
    *SourceX = Stretch->SourceLeft + (LONG)(((LONGLONG)Dx * Stretch->SourceWidth) / Width);
    *SourceY = Stretch->SourceTop + (LONG)(((LONGLONG)Dy * Stretch->SourceHeight) / Height);
    return *SourceX >= 0 && *SourceY >= 0 && *SourceX < Source->sizlBitmap.cx && *SourceY < Source->sizlBitmap.cy;
}

static
BOOLEAN
W32kBlendSource(
    _In_ const W32K_STRETCH *Stretch,
    _In_ SURFOBJ *Source,
    _In_ LONG X,
    _In_ LONG Y,
    _Out_ PLONG SourceX,
    _Out_ PLONG SourceY)
{
    LONG Width = Stretch->Target.right - Stretch->Target.left;
    LONG Height = Stretch->Target.bottom - Stretch->Target.top;
    LONG Dx = X - Stretch->Target.left, Dy = Y - Stretch->Target.top;

    ASSERT(Width > 0);
    ASSERT(Height > 0);
    if (Stretch->MirrorX)
        Dx = Width - 1 - Dx;
    if (Stretch->MirrorY)
        Dy = Height - 1 - Dy;
    *SourceX = Stretch->SourceLeft + (LONG)(((2 * (LONGLONG)Dx + 1) * Stretch->SourceWidth) / (2 * (LONGLONG)Width));
    *SourceY = Stretch->SourceTop + (LONG)(((2 * (LONGLONG)Dy + 1) * Stretch->SourceHeight) / (2 * (LONGLONG)Height));
    return *SourceX >= 0 && *SourceY >= 0 && *SourceX < Source->sizlBitmap.cx && *SourceY < Source->sizlBitmap.cy;
}

static
BOOLEAN
W32kTargetBounds(
    _In_ SURFOBJ *Target,
    _In_ const RECTL *Rect,
    _Out_ PRECTL Bounds)
{
    RECTL Surface = {0, 0, Target->sizlBitmap.cx, Target->sizlBitmap.cy};

    return W32kEngIntersectRect(Bounds, Rect, &Surface);
}

static
BOOLEAN
W32kRopUsesSource(
    _In_ ULONG Rop3)
{
    return (((Rop3 >> 2) ^ Rop3) & 0x33) != 0;
}

static
BOOLEAN
W32kRopUsesPattern(
    _In_ ULONG Rop3)
{
    return (((Rop3 >> 4) ^ Rop3) & 0x0F) != 0;
}

static
ULONG
W32kApplyRop3Full(
    _In_ ULONG Rop3,
    _In_ ULONG Pattern,
    _In_ ULONG Source,
    _In_ ULONG Destination)
{
    ULONG Result = 0, Index;

    for (Index = 0; Index < 8; Index++)
    {
        if (Rop3 & (1UL << Index))
        {
            Result |= ((Index & 4) ? Pattern : ~Pattern) & ((Index & 2) ? Source : ~Source) &
                      ((Index & 1) ? Destination : ~Destination);
        }
    }
    return Result;
}

ENGAPI
BOOL
APIENTRY
EngStretchBltROP(
    _In_ SURFOBJ *Target,
    _In_ SURFOBJ *Source,
    _In_opt_ SURFOBJ *Mask,
    _In_opt_ CLIPOBJ *Clip,
    _In_opt_ XLATEOBJ *Xlate,
    _In_opt_ COLORADJUSTMENT *Adjustment,
    _In_ POINTL *HalftoneOrigin,
    _In_ RECTL *TargetRect,
    _In_ RECTL *SourceRect,
    _When_(Mask, _In_) POINTL *MaskPoint,
    _In_ ULONG Mode,
    _In_opt_ BRUSHOBJ *Brush,
    _In_ DWORD Rop4)
{
    W32K_STRETCH Stretch;
    RECTL Bounds, Rect;
    ULONG State = 0, Bits, Mask32;
    UCHAR Foreground = (UCHAR)(Rop4 & 0xFF), Background = (UCHAR)((Rop4 >> 8) & 0xFF);
    LONG X, Y;

    UNREFERENCED_PARAMETER(Adjustment);
    UNREFERENCED_PARAMETER(HalftoneOrigin);
    /* FIXME: every stretch mode samples the nearest source pixel; HALFTONE does not average */
    UNREFERENCED_PARAMETER(Mode);

    if (!W32kIsDrawable(Target) || TargetRect == NULL || SourceRect == NULL)
        return FALSE;
    if ((W32kRopUsesSource(Foreground) || W32kRopUsesSource(Background)) && !W32kIsDrawable(Source))
        return FALSE;
    if (Mask != NULL && (MaskPoint == NULL || Mask->iBitmapFormat != BMF_1BPP || Mask->pvScan0 == NULL))
        return FALSE;
    if (!W32kPrepareStretch(TargetRect, SourceRect, &Stretch))
        return TRUE;
    if (!W32kTargetBounds(Target, &Stretch.Target, &Bounds))
        return TRUE;

    Bits = W32kEngBitsPerPixel(Target->iBitmapFormat);
    Mask32 = Bits >= 32 ? MAXULONG : (1UL << Bits) - 1;
    while (W32kEngClipNext(Clip, &Bounds, CD_RIGHTDOWN, &State, &Rect))
    {
        for (Y = Rect.top; Y < Rect.bottom; Y++)
        {
            for (X = Rect.left; X < Rect.right; X++)
            {
                LONG SourceX, SourceY;
                ULONG Rop3 = Foreground, Pattern = 0, Color = 0;

                if (!W32kStretchSource(&Stretch, Source, X, Y, &SourceX, &SourceY))
                    continue;
                if (Mask != NULL && Foreground != Background)
                {
                    LONG MaskX = MaskPoint->x + (SourceX - Stretch.SourceLeft);
                    LONG MaskY = MaskPoint->y + (SourceY - Stretch.SourceTop);

                    if (MaskX < 0 || MaskY < 0 || MaskX >= Mask->sizlBitmap.cx || MaskY >= Mask->sizlBitmap.cy ||
                        W32kEngGetPixel(Mask, MaskX, MaskY) == 0)
                        Rop3 = Background;
                }
                if (Brush != NULL && W32kRopUsesPattern(Rop3))
                {
                    if (W32kEngBrushTransparent(Brush, NULL, X, Y))
                        continue;
                    Pattern = W32kEngBrushColor(Brush, NULL, X, Y);
                }
                if (W32kRopUsesSource(Rop3))
                    Color = W32kEngTranslate(Xlate, W32kEngGetPixel(Source, SourceX, SourceY));
                W32kEngPutPixel(Target, X, Y,
                                W32kApplyRop3Full(Rop3, Pattern, Color, W32kEngGetPixel(Target, X, Y)) & Mask32);
            }
        }
    }
    Target->iUniq++;
    return TRUE;
}

ENGAPI
BOOL
APIENTRY
EngStretchBlt(
    _In_ SURFOBJ *Target,
    _In_ SURFOBJ *Source,
    _In_opt_ SURFOBJ *Mask,
    _In_opt_ CLIPOBJ *Clip,
    _In_opt_ XLATEOBJ *Xlate,
    _In_opt_ COLORADJUSTMENT *Adjustment,
    _In_ POINTL *HalftoneOrigin,
    _In_ RECTL *TargetRect,
    _In_ RECTL *SourceRect,
    _When_(Mask, _In_) POINTL *MaskPoint,
    _In_ ULONG Mode)
{
    return EngStretchBltROP(Target, Source, Mask, Clip, Xlate, Adjustment, HalftoneOrigin, TargetRect, SourceRect,
                            MaskPoint, Mode, NULL, Mask != NULL ? 0xAACC : 0xCCCC);
}

ENGAPI
BOOL
APIENTRY
EngTransparentBlt(
    _Inout_ SURFOBJ *Target,
    _In_ SURFOBJ *Source,
    _In_opt_ CLIPOBJ *Clip,
    _In_opt_ XLATEOBJ *Xlate,
    _In_ RECTL *TargetRect,
    _In_ RECTL *SourceRect,
    _In_ ULONG TransparentColor,
    _In_ ULONG Reserved)
{
    W32K_STRETCH Stretch;
    RECTL Bounds, Rect;
    ULONG State = 0, ColorMask;
    LONG X, Y;

    UNREFERENCED_PARAMETER(Reserved);

    if (!W32kIsDrawable(Target) || !W32kIsDrawable(Source) || TargetRect == NULL || SourceRect == NULL)
        return FALSE;
    if (!W32kPrepareStretch(TargetRect, SourceRect, &Stretch) || !W32kTargetBounds(Target, &Stretch.Target, &Bounds))
        return TRUE;
    ColorMask = Source->iBitmapFormat == BMF_32BPP ? 0x00FFFFFF : MAXULONG;
    TransparentColor &= ColorMask;

    while (W32kEngClipNext(Clip, &Bounds, CD_RIGHTDOWN, &State, &Rect))
    {
        for (Y = Rect.top; Y < Rect.bottom; Y++)
        {
            for (X = Rect.left; X < Rect.right; X++)
            {
                LONG SourceX, SourceY;
                ULONG Color;

                if (!W32kStretchSource(&Stretch, Source, X, Y, &SourceX, &SourceY))
                    continue;
                Color = W32kEngGetPixel(Source, SourceX, SourceY) & ColorMask;
                if (Color == TransparentColor)
                    continue;
                W32kEngPutPixel(Target, X, Y, W32kEngTranslate(Xlate, Color));
            }
        }
    }
    Target->iUniq++;
    return TRUE;
}

static
UCHAR
W32kBlendChannel(
    _In_ ULONG Source,
    _In_ ULONG Destination,
    _In_ ULONG InverseAlpha)
{
    ULONG Value = Source + (Destination * InverseAlpha + 127) / 255;

    return (UCHAR)min(Value, 255);
}

static
ULONG
W32kBlendPixel(
    _In_ ULONG Source,
    _In_ ULONG Destination,
    _In_ const BLENDFUNCTION *Function)
{
    ULONG Constant = Function->SourceConstantAlpha;
    ULONG Channels[4], Alpha, Inverse, Index, Result = 0;

    for (Index = 0; Index < 4; Index++)
        Channels[Index] = (((Source >> (Index * 8)) & 0xFF) * Constant + 127) / 255;

    if (Function->AlphaFormat & AC_SRC_ALPHA)
        Alpha = Channels[3];
    else
        Alpha = Constant;
    Inverse = 255 - Alpha;

    for (Index = 0; Index < 4; Index++)
        Result |= (ULONG)W32kBlendChannel(Channels[Index], (Destination >> (Index * 8)) & 0xFF, Inverse) << (Index * 8);
    return Result;
}

ENGAPI
BOOL
APIENTRY
EngAlphaBlend(
    _Inout_ SURFOBJ *Target,
    _In_ SURFOBJ *Source,
    _In_opt_ CLIPOBJ *Clip,
    _In_opt_ XLATEOBJ *Xlate,
    _In_ RECTL *TargetRect,
    _In_ RECTL *SourceRect,
    _In_ BLENDOBJ *Blend)
{
    W32K_STRETCH Stretch;
    PW32K_XLATE Palettes = NULL;
    RECTL Bounds, Rect;
    ULONG State = 0;
    LONG X, Y;
    BOOLEAN Direct;

    if (!W32kIsDrawable(Target) || !W32kIsDrawable(Source) || TargetRect == NULL || SourceRect == NULL || Blend == NULL)
        return FALSE;
    if (Blend->BlendFunction.BlendOp != AC_SRC_OVER)
        return FALSE;
    if ((Blend->BlendFunction.AlphaFormat & AC_SRC_ALPHA) && Source->iBitmapFormat != BMF_32BPP)
        return FALSE;
    Direct = Target->iBitmapFormat == BMF_32BPP || Target->iBitmapFormat == BMF_24BPP;
    if (!Direct)
    {
        if (Xlate == NULL)
            return FALSE;
        Palettes = CONTAINING_RECORD(Xlate, W32K_XLATE, XlateObj);
        if (Palettes->SourcePalette == NULL || Palettes->DestinationPalette == NULL)
            return FALSE;
    }
    if (TargetRect->left > TargetRect->right || TargetRect->top > TargetRect->bottom)
        return FALSE;
    if (!W32kPrepareStretch(TargetRect, SourceRect, &Stretch) || !W32kTargetBounds(Target, &Stretch.Target, &Bounds))
        return TRUE;

    while (W32kEngClipNext(Clip, &Bounds, CD_RIGHTDOWN, &State, &Rect))
    {
        for (Y = Rect.top; Y < Rect.bottom; Y++)
        {
            for (X = Rect.left; X < Rect.right; X++)
            {
                LONG SourceX, SourceY;
                ULONG Color, Alpha;

                if (!W32kBlendSource(&Stretch, Source, X, Y, &SourceX, &SourceY))
                    continue;
                Color = W32kEngGetPixel(Source, SourceX, SourceY);
                Alpha = (Blend->BlendFunction.AlphaFormat & AC_SRC_ALPHA) ? (Color & 0xFF000000) : 0xFF000000;
                if (Direct)
                {
                    Color = (W32kEngTranslate(Xlate, Color) & 0x00FFFFFF) | Alpha;
                    W32kEngPutPixel(Target, X, Y,
                                    W32kBlendPixel(Color, W32kEngGetPixel(Target, X, Y), &Blend->BlendFunction));
                    continue;
                }
                ASSERT(Palettes != NULL);
                Color = (W32kEngPaletteToRgb(Palettes->SourcePalette, Color) & 0x00FFFFFF) | Alpha;
                Color = W32kBlendPixel(Color,
                                       W32kEngPaletteToRgb(Palettes->DestinationPalette, W32kEngGetPixel(Target, X, Y)),
                                       &Blend->BlendFunction);
                W32kEngPutPixel(Target, X, Y, W32kEngPaletteFromRgb(Palettes->DestinationPalette, Color & 0x00FFFFFF));
            }
        }
    }
    Target->iUniq++;
    return TRUE;
}

static
ULONG
W32kVertexColor(
    _In_ SURFOBJ *Target,
    _In_ XLATEOBJ *Xlate,
    _In_ ULONG Red,
    _In_ ULONG Green,
    _In_ ULONG Blue,
    _In_ ULONG Alpha)
{
    ULONG Color;

    ASSERT(Red <= 0xFFFF);
    ASSERT(Green <= 0xFFFF);
    ASSERT(Blue <= 0xFFFF);
    ASSERT(Alpha <= 0xFFFF);
    /* FIXME: 16 and 8 bpp targets are not dithered */
    Color = W32kEngTranslate(Xlate, RGB((BYTE)(Red >> 8), (BYTE)(Green >> 8), (BYTE)(Blue >> 8)));
    /* a 32 bpp target with color masks gets no alpha */
    if (Target->iBitmapFormat == BMF_32BPP && Xlate != NULL && !(Xlate->iDstType & (PAL_BITFIELDS | PAL_INDEXED)))
        Color = (Color & 0x00FFFFFF) | ((Alpha >> 8) << 24);
    return Color;
}

static
ULONG
W32kRectChannel(
    _In_ ULONG First,
    _In_ ULONG Second,
    _In_ LONGLONG Position,
    _In_ LONGLONG Length)
{
    ASSERT(Length > 0);
    ASSERT(Position >= 0);
    ASSERT(Position < Length);
    return (ULONG)(((LONGLONG)First * (Length - Position) + (LONGLONG)Second * Position) / Length);
}

static
VOID
W32kGradientRect(
    _In_ SURFOBJ *Target,
    _In_opt_ CLIPOBJ *Clip,
    _In_ XLATEOBJ *Xlate,
    _In_ const TRIVERTEX *First,
    _In_ const TRIVERTEX *Second,
    _In_ BOOLEAN Vertical,
    _In_ const RECTL *Extents)
{
    const TRIVERTEX *Start = First, *End = Second;
    RECTL Area, Bounds, Rect;
    ULONG State = 0;
    LONG X, Y;

    Area.left = min(First->x, Second->x);
    Area.right = max(First->x, Second->x);
    Area.top = min(First->y, Second->y);
    Area.bottom = max(First->y, Second->y);
    if (Vertical ? First->y > Second->y : First->x > Second->x)
    {
        Start = Second;
        End = First;
    }
    if (!W32kEngIntersectRect(&Bounds, &Area, Extents) || !W32kTargetBounds(Target, &Bounds, &Bounds))
        return;

    while (W32kEngClipNext(Clip, &Bounds, CD_RIGHTDOWN, &State, &Rect))
    {
        for (Y = Rect.top; Y < Rect.bottom; Y++)
        {
            for (X = Rect.left; X < Rect.right; X++)
            {
                LONGLONG Length = Vertical ? (LONGLONG)End->y - Start->y : (LONGLONG)End->x - Start->x;
                LONGLONG Position = Vertical ? (LONGLONG)Y - Start->y : (LONGLONG)X - Start->x;

                W32kEngPutPixel(Target, X, Y,
                                W32kVertexColor(Target, Xlate,
                                                W32kRectChannel(Start->Red, End->Red, Position, Length),
                                                W32kRectChannel(Start->Green, End->Green, Position, Length),
                                                W32kRectChannel(Start->Blue, End->Blue, Position, Length),
                                                W32kRectChannel(Start->Alpha, End->Alpha, Position, Length)));
            }
        }
    }
}

static
LONG
W32kTriangleEdge(
    _In_ LONG Y,
    _In_ const TRIVERTEX *From,
    _In_ const TRIVERTEX *To)
{
    LONGLONG Height = (LONGLONG)To->y - From->y;

    ASSERT(Height > 0);
    /* follow the edge from its right end so that both directions round alike */
    if (To->x > From->x)
        return (LONG)(To->x + ((LONGLONG)Y - To->y) * ((LONGLONG)To->x - From->x) / Height);
    return (LONG)(From->x + ((LONGLONG)Y - From->y) * ((LONGLONG)To->x - From->x) / Height);
}

/* 16-bit channels times weights of this size stay inside 64 bits */
#define W32K_TRIANGLE_AREA_LIMIT (1LL << 45)
#define W32K_VERTEX_LIMIT (1L << 27)

static
BOOLEAN
W32kVertexInRange(
    _In_ const TRIVERTEX *Vertex)
{
    return Vertex->x >= -W32K_VERTEX_LIMIT && Vertex->x < W32K_VERTEX_LIMIT && Vertex->y >= -W32K_VERTEX_LIMIT &&
           Vertex->y < W32K_VERTEX_LIMIT;
}

static
ULONG
W32kTriangleChannel(
    _In_ ULONG A,
    _In_ ULONG B,
    _In_ ULONG C,
    _In_ LONGLONG Wa,
    _In_ LONGLONG Wb,
    _In_ LONGLONG Area)
{
    LONGLONG Value;

    ASSERT(Area > 0);
    ASSERT(Area < W32K_TRIANGLE_AREA_LIMIT);
    ASSERT(Wa >= 0);
    ASSERT(Wb >= 0);
    ASSERT(Wa + Wb <= Area);
    Value = ((LONGLONG)A * Wa + (LONGLONG)B * Wb + (LONGLONG)C * (Area - Wa - Wb)) / Area;
    ASSERT(Value >= 0);
    ASSERT(Value <= 0xFFFF);
    return (ULONG)Value;
}

static
BOOLEAN
W32kGradientTriangle(
    _In_ SURFOBJ *Target,
    _In_opt_ CLIPOBJ *Clip,
    _In_ XLATEOBJ *Xlate,
    _In_ const TRIVERTEX *First,
    _In_ const TRIVERTEX *Second,
    _In_ const TRIVERTEX *Third,
    _In_ const RECTL *Extents)
{
    const TRIVERTEX *A = First, *B = Second, *C = Third, *Swap;
    LONGLONG Area, Scaled, Sign;
    RECTL Box, Bounds, Rect;
    ULONG State = 0, Shift = 0;
    LONG X, Y;

    if (A->y > B->y)
    {
        Swap = A;
        A = B;
        B = Swap;
    }
    if (B->y > C->y)
    {
        Swap = B;
        B = C;
        C = Swap;
    }
    if (A->y > B->y)
    {
        Swap = A;
        A = B;
        B = Swap;
    }
    ASSERT(A->y <= B->y);
    ASSERT(B->y <= C->y);
    if (!W32kVertexInRange(A) || !W32kVertexInRange(B) || !W32kVertexInRange(C))
    {
        /* FIXME: triangles with vertices beyond the 28-bit device space are not drawn */
        return TRUE;
    }

    Box.left = min(A->x, min(B->x, C->x));
    Box.right = max(A->x, max(B->x, C->x));
    Box.top = A->y;
    Box.bottom = C->y;
    if (!W32kEngIntersectRect(&Bounds, &Box, Extents) || !W32kTargetBounds(Target, &Bounds, &Bounds))
        return TRUE;

    Area = ((LONGLONG)C->y - B->y) * ((LONGLONG)C->x - A->x) - ((LONGLONG)C->x - B->x) * ((LONGLONG)C->y - A->y);
    Sign = Area < 0 ? -1 : 1;
    /* FIXME: triangles too large for exact 64-bit weights are shaded with weights of reduced precision */
    while (Area * Sign >= (W32K_TRIANGLE_AREA_LIMIT << Shift))
        Shift++;
    Scaled = (Area * Sign) >> Shift;
    while (W32kEngClipNext(Clip, &Bounds, CD_RIGHTDOWN, &State, &Rect))
    {
        /* a triangle without area that still covers some of the target cannot be shaded */
        if (Area == 0)
            return FALSE;
        for (Y = Rect.top; Y < Rect.bottom; Y++)
        {
            LONG Near = Y < B->y ? W32kTriangleEdge(Y, A, B) : W32kTriangleEdge(Y, B, C);
            LONG Far = W32kTriangleEdge(Y, A, C);
            LONG Left = max(Rect.left, min(Near, Far));
            LONG Right = min(Rect.right, max(Near, Far));

            for (X = Left; X < Right; X++)
            {
                LONGLONG Wa = ((LONGLONG)B->y - C->y) * ((LONGLONG)X - C->x) - ((LONGLONG)B->x - C->x) * ((LONGLONG)Y - C->y);
                LONGLONG Wb = ((LONGLONG)C->y - A->y) * ((LONGLONG)X - C->x) - ((LONGLONG)C->x - A->x) * ((LONGLONG)Y - C->y);

                Wa = (Wa * Sign) >> Shift;
                Wb = (Wb * Sign) >> Shift;

                W32kEngPutPixel(Target, X, Y,
                                W32kVertexColor(Target, Xlate,
                                                W32kTriangleChannel(A->Red, B->Red, C->Red, Wa, Wb, Scaled),
                                                W32kTriangleChannel(A->Green, B->Green, C->Green, Wa, Wb, Scaled),
                                                W32kTriangleChannel(A->Blue, B->Blue, C->Blue, Wa, Wb, Scaled),
                                                W32kTriangleChannel(A->Alpha, B->Alpha, C->Alpha, Wa, Wb, Scaled)));
            }
        }
    }
    return TRUE;
}

ENGAPI
BOOL
APIENTRY
EngGradientFill(
    _Inout_ SURFOBJ *Target,
    _In_ CLIPOBJ *Clip,
    _In_opt_ XLATEOBJ *Xlate,
    _In_reads_(VertexCount) TRIVERTEX *Vertices,
    _In_ ULONG VertexCount,
    _In_ PVOID Mesh,
    _In_ ULONG MeshCount,
    _In_ RECTL *Extents,
    _In_ POINTL *DitherOrigin,
    _In_ ULONG Mode)
{
    ULONG Index;
    BOOL Result = TRUE;

    UNREFERENCED_PARAMETER(DitherOrigin);

    if (!W32kIsDrawable(Target) || Vertices == NULL || Mesh == NULL || Extents == NULL)
        return FALSE;

    for (Index = 0; Index < MeshCount; Index++)
    {
        if (Mode == GRADIENT_FILL_RECT_H || Mode == GRADIENT_FILL_RECT_V)
        {
            const GRADIENT_RECT *Rect = &((const GRADIENT_RECT *)Mesh)[Index];

            if (Rect->UpperLeft >= VertexCount || Rect->LowerRight >= VertexCount)
                return FALSE;
            W32kGradientRect(Target, Clip, Xlate, &Vertices[Rect->UpperLeft], &Vertices[Rect->LowerRight],
                             Mode == GRADIENT_FILL_RECT_V, Extents);
        }
        else if (Mode == GRADIENT_FILL_TRIANGLE)
        {
            const GRADIENT_TRIANGLE *Triangle = &((const GRADIENT_TRIANGLE *)Mesh)[Index];

            if (Triangle->Vertex1 >= VertexCount || Triangle->Vertex2 >= VertexCount ||
                Triangle->Vertex3 >= VertexCount)
                return FALSE;
            if (!W32kGradientTriangle(Target, Clip, Xlate, &Vertices[Triangle->Vertex1], &Vertices[Triangle->Vertex2],
                                      &Vertices[Triangle->Vertex3], Extents))
            {
                Result = FALSE;
            }
        }
        else
        {
            return FALSE;
        }
    }
    Target->iUniq++;
    return Result;
}

ENGAPI
BOOL
APIENTRY
EngPlgBlt(
    _In_ SURFOBJ *Target,
    _In_ SURFOBJ *Source,
    _In_opt_ SURFOBJ *Mask,
    _In_ CLIPOBJ *Clip,
    _In_opt_ XLATEOBJ *Xlate,
    _In_opt_ COLORADJUSTMENT *Adjustment,
    _In_opt_ POINTL *BrushOrigin,
    _In_ POINTFIX *Points,
    _In_ RECTL *SourceRect,
    _When_(Mask, _In_) POINTL *MaskPoint,
    _In_ __in_data_source(USER_MODE) ULONG Mode)
{
    LONGLONG Ax, Ay, Ux, Uy, Vx, Vy, Determinant;
    LONG SourceWidth, SourceHeight, X, Y;
    RECTL Box, Bounds, Rect;
    ULONG State = 0;

    UNREFERENCED_PARAMETER(Adjustment);
    UNREFERENCED_PARAMETER(BrushOrigin);
    UNREFERENCED_PARAMETER(Mode);

    if (!W32kIsDrawable(Target) || !W32kIsDrawable(Source) || Points == NULL || SourceRect == NULL)
        return FALSE;
    if (Mask != NULL && (MaskPoint == NULL || Mask->iBitmapFormat != BMF_1BPP || Mask->pvScan0 == NULL))
        return FALSE;

    SourceWidth = SourceRect->right - SourceRect->left;
    SourceHeight = SourceRect->bottom - SourceRect->top;
    if (SourceWidth <= 0 || SourceHeight <= 0)
        return TRUE;

    Ax = Points[0].x;
    Ay = Points[0].y;
    Ux = (LONGLONG)Points[1].x - Ax;
    Uy = (LONGLONG)Points[1].y - Ay;
    Vx = (LONGLONG)Points[2].x - Ax;
    Vy = (LONGLONG)Points[2].y - Ay;
    Determinant = Ux * Vy - Uy * Vx;
    if (Determinant == 0)
        return TRUE;

    Box.left = (LONG)(min(min(Ax, Ax + Ux), min(Ax + Vx, Ax + Ux + Vx)) >> 4);
    Box.top = (LONG)(min(min(Ay, Ay + Uy), min(Ay + Vy, Ay + Uy + Vy)) >> 4);
    Box.right = (LONG)((max(max(Ax, Ax + Ux), max(Ax + Vx, Ax + Ux + Vx)) + 15) >> 4);
    Box.bottom = (LONG)((max(max(Ay, Ay + Uy), max(Ay + Vy, Ay + Uy + Vy)) + 15) >> 4);
    if (!W32kTargetBounds(Target, &Box, &Bounds))
        return TRUE;

    while (W32kEngClipNext(Clip, &Bounds, CD_RIGHTDOWN, &State, &Rect))
    {
        for (Y = Rect.top; Y < Rect.bottom; Y++)
        {
            for (X = Rect.left; X < Rect.right; X++)
            {
                LONGLONG Px = (LONGLONG)X * 16 + 8 - Ax, Py = (LONGLONG)Y * 16 + 8 - Ay;
                LONGLONG U = Px * Vy - Py * Vx;
                LONGLONG V = Ux * Py - Uy * Px;
                LONG SourceX, SourceY;

                if (Determinant < 0)
                {
                    U = -U;
                    V = -V;
                }
                if (U < 0 || V < 0 || U >= (Determinant < 0 ? -Determinant : Determinant) ||
                    V >= (Determinant < 0 ? -Determinant : Determinant))
                    continue;

                SourceX = SourceRect->left + (LONG)(U * SourceWidth / (Determinant < 0 ? -Determinant : Determinant));
                SourceY = SourceRect->top + (LONG)(V * SourceHeight / (Determinant < 0 ? -Determinant : Determinant));
                if (SourceX < 0 || SourceY < 0 || SourceX >= Source->sizlBitmap.cx || SourceY >= Source->sizlBitmap.cy)
                    continue;
                if (Mask != NULL)
                {
                    LONG MaskX = MaskPoint->x + (SourceX - SourceRect->left);
                    LONG MaskY = MaskPoint->y + (SourceY - SourceRect->top);

                    if (MaskX < 0 || MaskY < 0 || MaskX >= Mask->sizlBitmap.cx || MaskY >= Mask->sizlBitmap.cy ||
                        W32kEngGetPixel(Mask, MaskX, MaskY) == 0)
                        continue;
                }
                W32kEngPutPixel(Target, X, Y, W32kEngTranslate(Xlate, W32kEngGetPixel(Source, SourceX, SourceY)));
            }
        }
    }
    Target->iUniq++;
    return TRUE;
}
