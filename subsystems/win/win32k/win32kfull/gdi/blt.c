/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Bit block transfers between DCs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bltcoords.h"
#include "dibinfo.h"
#include "pathp.h"

#define W32K_ROP_FLAGS (NOMIRRORBITMAP | CAPTUREBLT)
#define W32K_MAX_STRETCH_EXTENT 127999999
#define W32K_MAX_SCALED_EXTENT 32768

static
BOOLEAN
W32kRop3UsesSource(
    _In_ ULONG Rop3)
{
    return ((Rop3 >> 2) & 0x33) != (Rop3 & 0x33);
}

static
BOOLEAN
W32kRop3UsesPattern(
    _In_ ULONG Rop3)
{
    return ((Rop3 >> 4) & 0x0F) != (Rop3 & 0x0F);
}

static
BOOLEAN
W32kExtentIsHuge(
    _In_ LONG Extent)
{
    return Extent < -W32K_MAX_STRETCH_EXTENT || Extent > W32K_MAX_STRETCH_EXTENT;
}

static
BOOLEAN
W32kInDeviceSpace(
    _In_ LONG Coordinate)
{
    return Coordinate >= MINLONG32 / 16 && Coordinate <= MAXLONG32 / 16;
}

static
BOOLEAN
W32kBltInDeviceSpace(
    _In_ const W32K_BLT_COORDS *Coords)
{
    return W32kInDeviceSpace(Coords->x) && W32kInDeviceSpace(Coords->y) &&
           W32kInDeviceSpace(Coords->x + Coords->width) && W32kInDeviceSpace(Coords->y + Coords->height);
}

/* The ends of an oversized span are added with 32-bit wraparound and ordered after the addition */
static
VOID
W32kWrapSpan(
    _In_ LONG Start,
    _In_ LONG Extent,
    _Out_ PLONG First,
    _Out_ PLONG Last)
{
    LONG End = (LONG)((ULONG)Start + (ULONG)Extent);

    if (End < Start)
    {
        *First = (LONG)((ULONG)End + 1);
        *Last = (LONG)((ULONG)Start + 1);
    }
    else
    {
        *First = Start;
        *Last = End;
    }
}

static
BOOLEAN
W32kSpansOverlap(
    _In_ LONG First,
    _In_ LONG Last,
    _In_ LONG Start,
    _In_ LONG End)
{
    return First < Last && First < End && Last > Start;
}

static
BOOLEAN
W32kWrappedSpanReaches(
    _In_ LONG Start,
    _In_ LONG Extent,
    _In_ LONG Origin,
    _In_ LONG ClipStart,
    _In_ LONG ClipEnd)
{
    LONG First, Last;

    W32kWrapSpan((LONG)((ULONG)Start + (ULONG)Origin), Extent, &First, &Last);
    return W32kSpansOverlap(First, Last, ClipStart, ClipEnd);
}

static
BOOLEAN
W32kStretchSourceRejected(
    _In_ LONG X,
    _In_ LONG Width,
    _In_ LONG Y,
    _In_ LONG Height,
    _In_ const SIZEL *Size)
{
    LONG Left, Right, Top, Bottom;

    W32kWrapSpan(X, Width, &Left, &Right);
    W32kWrapSpan(Y, Height, &Top, &Bottom);
    if ((LONG)((ULONG)Right - (ULONG)Left) <= W32K_MAX_STRETCH_EXTENT &&
        (LONG)((ULONG)Bottom - (ULONG)Top) <= W32K_MAX_STRETCH_EXTENT)
    {
        return FALSE;
    }
    return W32kSpansOverlap(Left, Right, 0, Size->cx) && W32kSpansOverlap(Top, Bottom, 0, Size->cy);
}

/* A DIB span wider than the limit or away from the DIB fails the call */
static
BOOLEAN
W32kDibSpanAccepted(
    _In_ LONG Start,
    _In_ LONG Extent,
    _In_ LONG Size)
{
    LONG First, Last;

    W32kWrapSpan(Start, Extent, &First, &Last);
    return (LONG)((ULONG)Last - (ULONG)First) <= W32K_MAX_STRETCH_EXTENT && W32kSpansOverlap(First, Last, 0, Size);
}

static
LONGLONG
W32kFloorDivide(
    _In_ LONGLONG Value,
    _In_ LONGLONG Divisor)
{
    LONGLONG Quotient = Value / Divisor;

    ASSERT(Divisor > 0);
    return Value % Divisor < 0 ? Quotient - 1 : Quotient;
}

/* A growing or equal stretch keeps only the target pixels whose sample lies on the source surface */
static
BOOLEAN
W32kClipStretchSpan(
    _Inout_ PLONG Target0,
    _Inout_ PLONG Target1,
    _Inout_ PLONG Source0,
    _Inout_ PLONG Source1,
    _In_ LONG Size)
{
    BOOLEAN TargetFlip = *Target0 > *Target1, SourceFlip = *Source0 > *Source1;
    LONGLONG TargetFirst = min(*Target0, *Target1), TargetLast = max(*Target0, *Target1);
    LONGLONG SourceFirst = min(*Source0, *Source1), SourceLast = max(*Source0, *Source1);
    LONGLONG TargetSize = TargetLast - TargetFirst, SourceSize = SourceLast - SourceFirst;
    LONGLONG KeptFirst = max(SourceFirst, 0), KeptLast = min(SourceLast, (LONGLONG)Size), First, Last;

    if (TargetSize <= 0 || SourceSize <= 0 || (SourceFirst >= 0 && SourceLast <= Size))
        return TRUE;
    if (KeptFirst >= KeptLast)
        return FALSE;
    /* A shrinking span stays whole: the engine skips the cells whose sample lies outside the surface */
    if (TargetSize < SourceSize)
        return TRUE;

    First = TargetFirst - W32kFloorDivide(-(2 * (KeptFirst - SourceFirst) * TargetSize - SourceSize), 2 * SourceSize);
    Last = TargetFirst + W32kFloorDivide((KeptLast - SourceFirst) * TargetSize, SourceSize);
    if (First >= Last)
        return FALSE;
    ASSERT(First >= TargetFirst);
    ASSERT(Last <= TargetLast);
    *Target0 = (LONG)(TargetFlip ? Last : First);
    *Target1 = (LONG)(TargetFlip ? First : Last);
    *Source0 = (LONG)(SourceFlip ? KeptLast : KeptFirst);
    *Source1 = (LONG)(SourceFlip ? KeptFirst : KeptLast);
    return TRUE;
}

static
VOID
W32kBltLogicalToSurface(
    _In_ PW32K_DRAW Draw,
    _In_ INT X,
    _In_ INT Y,
    _In_ INT Width,
    _In_ INT Height,
    _Out_ PW32K_BLT_COORDS Coords)
{
    POINT Points[2];

    Points[0].x = X;
    Points[0].y = Y;
    Points[1].x = X + Width;
    Points[1].y = Y + Height;
    W32kDrawLogicalToSurface(Draw, Points, 2);
    Coords->x = Points[0].x;
    Coords->y = Points[0].y;
    Coords->width = Points[1].x - Points[0].x;
    Coords->height = Points[1].y - Points[0].y;
    if ((Draw->Attr.Layout & LAYOUT_RTL) && (Draw->Attr.Layout & LAYOUT_BITMAPORIENTATIONPRESERVED))
    {
        Coords->x += Coords->width;
        Coords->width = -Coords->width;
    }
}

static
BOOLEAN
W32kBltIntersect(
    _Out_ PRECT Result,
    _In_ const RECT *First,
    _In_ const RECT *Second)
{
    Result->left = max(First->left, Second->left);
    Result->top = max(First->top, Second->top);
    Result->right = min(First->right, Second->right);
    Result->bottom = min(First->bottom, Second->bottom);
    return Result->left < Result->right && Result->top < Result->bottom;
}

/* A source is read wherever its surface has pixels, also outside the visible region of its DC */
static
BOOLEAN
W32kBltSourceVisible(
    _In_ PW32K_DRAW Source,
    _Inout_ PW32K_BLT_COORDS Coords)
{
    RECT Bounds, Area;

    W32kBltBoundingRect(&Coords->visrect, Coords->x, Coords->y, Coords->width, Coords->height);
    Area.left = 0;
    Area.top = 0;
    Area.right = Source->Surface->sizlBitmap.cx;
    Area.bottom = Source->Surface->sizlBitmap.cy;
    Bounds = Coords->visrect;
    return W32kBltIntersect(&Coords->visrect, &Bounds, &Area);
}

static
VOID
W32kBltEngineRect(
    _In_ const W32K_BLT_COORDS *Coords,
    _Out_ RECTL *Rect)
{
    Rect->left = Coords->x;
    Rect->right = Coords->x + Coords->width;
    if (Coords->width < 0)
    {
        Rect->left++;
        Rect->right++;
    }
    Rect->top = Coords->y;
    Rect->bottom = Coords->y + Coords->height;
    if (Coords->height < 0)
    {
        Rect->top++;
        Rect->bottom++;
    }
}

static
BOOL
W32kBltSurfaceLocked(
    _Inout_ PW32K_DRAW Target,
    _In_ SURFOBJ *Source,
    _In_opt_ SURFOBJ *Mask,
    _In_opt_ const POINTL *MaskOrigin,
    _In_ PW32K_XLATE Xlate,
    _Inout_ PW32K_BLT_COORDS Dst,
    _Inout_ PW32K_BLT_COORDS Src,
    _In_ ROP4 Rop4,
    _In_ BOOLEAN Dib)
{
    W32K_BRUSH Brush;
    PW32K_BRUSH Pattern = NULL;
    RECTL TargetRect, SourceRect;
    POINTL SourcePoint, MaskPoint;
    LONG TargetLeft = min(Dst->x, Dst->x + Dst->width);
    LONG TargetTop = min(Dst->y, Dst->y + Dst->height);

    ASSERT(Dst->width != 0);
    ASSERT(Dst->height != 0);
    ASSERT(Src->width != 0);
    ASSERT(Src->height != 0);
    ASSERT(Mask == NULL || MaskOrigin != NULL);
    ASSERT(Rop4 <= 0xFFFF);
    if (Dst->width == Src->width && Dst->height == Src->height && !W32kBltIntersectVisRectangles(Dst, Src))
        return TRUE;
    if (W32kRop3UsesPattern(Rop4 & 0xFF) || W32kRop3UsesPattern(Rop4 >> 8))
    {
        if (!W32kDrawRealizeBrush(Target, Target->Dc->Brush, &Brush))
            return TRUE;
        Pattern = &Brush;
    }

    if (Dst->width == Src->width && Dst->height == Src->height)
    {
        TargetRect.left = Dst->visrect.left;
        TargetRect.top = Dst->visrect.top;
        TargetRect.right = Dst->visrect.right;
        TargetRect.bottom = Dst->visrect.bottom;
        SourcePoint.x = Src->visrect.left;
        SourcePoint.y = Src->visrect.top;
        if (Mask != NULL)
        {
            /* FIXME: the mask of a mirrored blit is read unmirrored */
            MaskPoint.x = MaskOrigin->x + (TargetRect.left - TargetLeft);
            MaskPoint.y = MaskOrigin->y + (TargetRect.top - TargetTop);
        }
        return W32kDrawMaskBlt(Target, &TargetRect, Source, &SourcePoint, Mask, Mask != NULL ? &MaskPoint : NULL,
                               &Xlate->XlateObj, Pattern, Rop4);
    }

    W32kBltEngineRect(Dst, &TargetRect);
    W32kBltEngineRect(Src, &SourceRect);
    /* TODO: clip masked stretches too, moving the mask origin with the source */
    if (Mask != NULL)
    {
        MaskPoint = *MaskOrigin;
    }
    else if (!W32kClipStretchSpan(&TargetRect.left, &TargetRect.right, &SourceRect.left, &SourceRect.right,
                                  Source->sizlBitmap.cx) ||
             !W32kClipStretchSpan(&TargetRect.top, &TargetRect.bottom, &SourceRect.top, &SourceRect.bottom,
                                  Source->sizlBitmap.cy))
    {
        return TRUE;
    }
    return W32kDrawStretch(Target, Source, Mask, Mask != NULL ? &MaskPoint : NULL, &Xlate->XlateObj, &TargetRect,
                           &SourceRect, Pattern, Rop4, Dib);
}

static
BOOLEAN
W32kBltTargetVisible(
    _In_ PW32K_DRAW Target,
    _Inout_ PW32K_BLT_COORDS Dst)
{
    RECT Bounds;

    W32kBltBoundingRect(&Bounds, Dst->x, Dst->y, Dst->width, Dst->height);
    return W32kBltIntersect(&Dst->visrect, &Bounds, &W32kDcClipRegion(Target->Dc)->Extents);
}

static
BOOL
W32kStretchBltLocked(
    _Inout_ PW32K_DRAW Target,
    _Inout_ PW32K_DRAW Source,
    _In_ INT TargetX,
    _In_ INT TargetY,
    _In_ INT TargetWidth,
    _In_ INT TargetHeight,
    _In_ INT SourceX,
    _In_ INT SourceY,
    _In_ INT SourceWidth,
    _In_ INT SourceHeight,
    _In_ DWORD Rop)
{
    const RECT *Clip = &W32kDcClipRegion(Target->Dc)->Extents;
    W32K_BLT_COORDS Dst, Src;
    W32K_XLATE Xlate;

    /* FIXME: the rules of oversized extents are known with the identity mapping only */
    if (W32kExtentIsHuge(TargetWidth) || W32kExtentIsHuge(TargetHeight))
    {
        return !W32kWrappedSpanReaches(TargetX, TargetWidth, Target->Dc->Origin.x, Clip->left, Clip->right) ||
               !W32kWrappedSpanReaches(TargetY, TargetHeight, Target->Dc->Origin.y, Clip->top, Clip->bottom);
    }
    if (W32kExtentIsHuge(SourceWidth) || W32kExtentIsHuge(SourceHeight))
    {
        return !W32kStretchSourceRejected(SourceX, SourceWidth, SourceY, SourceHeight, &Source->Surface->sizlBitmap);
    }
    if (!W32kInDeviceSpace(TargetX) || !W32kInDeviceSpace(TargetY) || !W32kInDeviceSpace(SourceX) ||
        !W32kInDeviceSpace(SourceY))
    {
        return TRUE;
    }
    /* Paired negative extents copy without the mirror shift when nothing is stretched */
    if (TargetWidth == SourceWidth && TargetHeight == SourceHeight && (TargetWidth < 0 || TargetHeight < 0) &&
        !((Target->Attr.Layout | Source->Attr.Layout) & LAYOUT_RTL))
    {
        if (TargetWidth < 0)
        {
            TargetX += TargetWidth;
            SourceX += SourceWidth;
            TargetWidth = SourceWidth = -TargetWidth;
        }
        if (TargetHeight < 0)
        {
            TargetY += TargetHeight;
            SourceY += SourceHeight;
            TargetHeight = SourceHeight = -TargetHeight;
        }
    }
    W32kBltLogicalToSurface(Target, TargetX, TargetY, TargetWidth, TargetHeight, &Dst);
    W32kBltLogicalToSurface(Source, SourceX, SourceY, SourceWidth, SourceHeight, &Src);
    if (Dst.width == 0 || Dst.height == 0 || Src.width == 0 || Src.height == 0)
        return TRUE;
    if (!W32kBltInDeviceSpace(&Dst) || !W32kBltInDeviceSpace(&Src))
        return TRUE;
    /* A picture that changes its size is not drawn when it is this large before or after */
    if ((Dst.width != Src.width || Dst.height != Src.height) &&
        (abs(Dst.width) >= W32K_MAX_SCALED_EXTENT || abs(Dst.height) >= W32K_MAX_SCALED_EXTENT ||
         abs(Src.width) >= W32K_MAX_SCALED_EXTENT || abs(Src.height) >= W32K_MAX_SCALED_EXTENT))
        return TRUE;
    if (!W32kBltTargetVisible(Target, &Dst))
        return TRUE;
    if (!W32kBltSourceVisible(Source, &Src))
        return TRUE;
    W32kDrawInitXlate(Target, Source, &Xlate);
    return W32kBltSurfaceLocked(Target, Source->Surface, NULL, NULL, &Xlate, &Dst, &Src,
                                (ROP4)((((Rop >> 16) & 0xFF) << 8) | ((Rop >> 16) & 0xFF)), FALSE);
}

static
BOOL
W32kStretchBlt(
    _In_ HDC TargetHandle,
    _In_ INT TargetX,
    _In_ INT TargetY,
    _In_ INT TargetWidth,
    _In_ INT TargetHeight,
    _In_ HDC SourceHandle,
    _In_ INT SourceX,
    _In_ INT SourceY,
    _In_ INT SourceWidth,
    _In_ INT SourceHeight,
    _In_ DWORD Rop,
    _In_ COLORREF BackColor,
    _In_ BOOLEAN Plain)
{
    W32K_CAPTURE Capture;
    W32K_DRAW Target, Source;
    PW32K_DC TargetDc, SourceDc;
    BOOL Result = TRUE;
    BOOLEAN NoMirror = (Rop & NOMIRRORBITMAP) != 0;
    /* StretchBlt reads the bitmap of a window alone */
    BOOLEAN Composed = Plain && (Rop & ~W32K_ROP_FLAGS) == SRCCOPY && TargetHandle != SourceHandle;

    if (Rop & CAPTUREBLT)
        Plain = FALSE;
    Rop &= ~W32K_ROP_FLAGS;
    if (!W32kRop3UsesSource((Rop >> 16) & 0xFF))
        return NtGdiPatBlt(TargetHandle, TargetX, TargetY, TargetWidth, TargetHeight, Rop);
    W32kMergeFramesUnderRect(TargetHandle, TargetX, TargetY, TargetWidth, TargetHeight);
    if (Composed)
        W32kBeginWindowCapture(&Capture, SourceHandle, NULL);
    else
        W32kBeginCapture(&Capture, SourceHandle);
    if (!W32kLockDcPair(TargetHandle, SourceHandle, &TargetDc, &SourceDc))
    {
        W32kEndCapture(&Capture);
        return FALSE;
    }
    if (!W32kDrawBegin(TargetDc, &Target, NULL))
    {
        W32kUnlockDcPair(TargetDc, SourceDc);
        W32kEndCapture(&Capture);
        return TRUE;
    }
    if (W32kDrawBeginCapture(&Capture, SourceDc, &Source))
    {
        /* BitBlt between a mirrored source and a mirrored target keeps the logical order whatever the flags say */
        if (Plain && (Source.Attr.Layout & LAYOUT_RTL))
            Target.Attr.Layout &= ~LAYOUT_BITMAPORIENTATIONPRESERVED;
        else if (NoMirror)
            Target.Attr.Layout |= LAYOUT_BITMAPORIENTATIONPRESERVED;
        Source.Attr.Layout &= ~LAYOUT_BITMAPORIENTATIONPRESERVED;
        if (BackColor != CLR_INVALID)
            Source.Attr.BackgroundColor = BackColor;
        Result = W32kStretchBltLocked(&Target, &Source, TargetX, TargetY, TargetWidth, TargetHeight, SourceX,
                                      SourceY, SourceWidth, SourceHeight, Rop);
        W32kDrawEnd(&Source);
    }
    else
    {
        Result = FALSE;
    }
    W32kDrawEnd(&Target);
    W32kUnlockDcPair(TargetDc, SourceDc);
    W32kEndCapture(&Capture);
    return Result;
}

BOOL
APIENTRY
NtGdiStretchBlt(
    _In_ HDC TargetHandle,
    _In_ INT TargetX,
    _In_ INT TargetY,
    _In_ INT TargetWidth,
    _In_ INT TargetHeight,
    _In_opt_ HDC SourceHandle,
    _In_ INT SourceX,
    _In_ INT SourceY,
    _In_ INT SourceWidth,
    _In_ INT SourceHeight,
    _In_ DWORD Rop,
    _In_ DWORD BackColor)
{
    return W32kStretchBlt(TargetHandle, TargetX, TargetY, TargetWidth, TargetHeight, SourceHandle, SourceX, SourceY,
                          SourceWidth, SourceHeight, Rop, BackColor, FALSE);
}

BOOL
APIENTRY
NtGdiBitBlt(
    _In_ HDC TargetHandle,
    _In_ INT TargetX,
    _In_ INT TargetY,
    _In_ INT Width,
    _In_ INT Height,
    _In_opt_ HDC SourceHandle,
    _In_ INT SourceX,
    _In_ INT SourceY,
    _In_ DWORD Rop,
    _In_ DWORD BackColor,
    _In_ FLONG Flags)
{
    UNREFERENCED_PARAMETER(Flags);
    return W32kStretchBlt(TargetHandle, TargetX, TargetY, Width, Height, SourceHandle, SourceX, SourceY, Width, Height,
                          Rop, BackColor, TRUE);
}

/* RLE8 bits copied unstretched to a two-color surface keep the low bit of each index: only index 0 is translated,
   and the pixels the bits skip count as zero */
static
VOID
W32kRle8ToMonochrome(
    _Inout_ PW32K_DIB_SOURCE Dib,
    _Inout_ PW32K_XLATE Xlate)
{
    ULONG Zero = W32kEngTranslate(&Xlate->XlateObj, 0) & 1, Index;
    LONG X, Y;

    ASSERT(Dib->Clipped);
    ASSERT(Dib->Surface->iBitmapFormat == BMF_8BPP);
    for (Y = 0; Y < Dib->Surface->sizlBitmap.cy; Y++)
    {
        for (X = 0; X < Dib->Surface->sizlBitmap.cx; X++)
        {
            if (!W32kRgnPtIn(&Dib->Runs, X, Y))
                W32kEngPutPixel(Dib->Surface, X, Y, 2);
        }
    }
    C_ASSERT(RTL_NUMBER_OF(Xlate->Table) == 256);
    Xlate->Table[0] = Zero;
    for (Index = 1; Index < RTL_NUMBER_OF(Xlate->Table); Index++)
        Xlate->Table[Index] = Index & 1;
    Xlate->XlateObj.flXlate = XO_TABLE;
    Xlate->XlateObj.cEntries = RTL_NUMBER_OF(Xlate->Table);
    Xlate->XlateObj.pulXlate = Xlate->Table;
}

INT
APIENTRY
NtGdiStretchDIBitsInternal(
    _In_ HDC Handle,
    _In_ INT TargetX,
    _In_ INT TargetY,
    _In_ INT TargetWidth,
    _In_ INT TargetHeight,
    _In_ INT SourceX,
    _In_ INT SourceY,
    _In_ INT SourceWidth,
    _In_ INT SourceHeight,
    _In_reads_bytes_opt_(MaxBits) LPBYTE Bits,
    _In_reads_bytes_opt_(MaxInfo) LPBITMAPINFO Info,
    _In_ DWORD ColorUse,
    _In_ DWORD Rop,
    _In_ UINT MaxInfo,
    _In_ UINT MaxBits,
    _In_opt_ HANDLE ColorTransform)
{
    W32K_DIB_SOURCE Dib;
    W32K_BLT_COORDS Dst, Src;
    W32K_DRAW Target;
    W32K_XLATE Xlate;
    PW32K_PALETTE Palette = NULL;
    PW32K_DC Dc;
    POINT Points[2];
    const BITMAPINFOHEADER *Header = &Dib.Info.Info.bmiHeader;
    const RECT *Clip;
    INT Lines = 0;
    LONG Height, Accepted;
    BOOLEAN Rle8, Unstretched;
    BOOL Opened;

    UNREFERENCED_PARAMETER(ColorTransform);
    if (Bits == NULL || Info == NULL)
        return 0;
    if (ColorUse == DIB_PAL_COLORS)
        Palette = W32kReferenceDcPalette(Handle);
    Opened = ColorUse <= DIB_PAL_INDICES &&
             W32kCaptureDibInfo(&Dib.Info, Info, ColorUse, MaxInfo, W32K_DIB_ALLOW_COMPRESSION);
    Rle8 = Opened && Header->biCompression == BI_RLE8;
    Opened = Opened && W32kOpenCapturedDibSource(&Dib, ColorUse, Palette, Bits, MaxBits, 0);
    if (Palette != NULL)
        W32kDereferenceGdiObject(Palette);
    if (!Opened)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    /* The vertical source span counts from the last scan line, whatever the orientation of the DIB */
    Height = abs(Header->biHeight);
    if (!W32kDibSpanAccepted(SourceX, SourceWidth, Header->biWidth) ||
        !W32kDibSpanAccepted((LONG)((ULONG)Height - (ULONG)SourceY - (ULONG)SourceHeight), SourceHeight, Height))
    {
        W32kCloseDibSource(&Dib);
        return 0;
    }
    Accepted = (Rop & ~NOMIRRORBITMAP) == SRCCOPY ? Height : Header->biHeight;
    /* An unstretched copy counts the scan lines up to the end of its source span */
    if ((Rop & ~NOMIRRORBITMAP) == SRCCOPY && TargetWidth == SourceWidth && TargetHeight == SourceHeight &&
        SourceWidth > 0 && SourceHeight > 0 && (LONGLONG)SourceY + SourceHeight < Height)
    {
        Accepted = (LONG)max((LONGLONG)SourceY + SourceHeight, 0);
    }
    W32kMergeFramesUnderRect(Handle, TargetX, TargetY, TargetWidth, TargetHeight);
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
    {
        W32kCloseDibSource(&Dib);
        return 0;
    }
    if (!W32kDrawBegin(Dc, &Target, NULL))
    {
        Lines = W32kDcRecordsMetafile(Dc) ? Accepted : 0;
        W32kUnlockDc(Dc);
        W32kCloseDibSource(&Dib);
        return Lines;
    }

    /* FIXME: the rules of oversized extents are known with the identity mapping only */
    if (W32kExtentIsHuge(TargetWidth) || W32kExtentIsHuge(TargetHeight))
    {
        Clip = &W32kDcClipRegion(Dc)->Extents;
        if (W32kWrappedSpanReaches(TargetX, TargetWidth, Dc->Origin.x, Clip->left, Clip->right) &&
            W32kWrappedSpanReaches(TargetY, TargetHeight, Dc->Origin.y, Clip->top, Clip->bottom))
        {
            Accepted = 0;
        }
        goto NothingDrawn;
    }
    if (!W32kInDeviceSpace(TargetX) || !W32kInDeviceSpace(TargetY) || !W32kInDeviceSpace(SourceX) ||
        !W32kInDeviceSpace(SourceY) || W32kExtentIsHuge(SourceWidth) || W32kExtentIsHuge(SourceHeight) ||
        (SourceWidth < 0 && (SourceX + SourceWidth < 0 || SourceX > Header->biWidth)) ||
        (SourceHeight < 0 && (SourceY + SourceHeight < 0 || SourceY > Height)))
    {
        goto NothingDrawn;
    }

    Points[0].x = TargetX;
    Points[0].y = TargetY;
    Points[1].x = TargetX + TargetWidth;
    Points[1].y = TargetY + TargetHeight;
    W32kDrawLogicalToSurface(&Target, Points, 2);
    Dst.x = Points[0].x;
    Dst.y = Points[0].y;
    Dst.width = Points[1].x - Points[0].x;
    Dst.height = Points[1].y - Points[0].y;
    if ((Target.Attr.Layout & LAYOUT_RTL) && (Rop & NOMIRRORBITMAP))
    {
        Dst.x += Dst.width;
        Dst.width = -Dst.width;
    }
    Rop &= ~NOMIRRORBITMAP;
    Src.x = SourceX;
    Src.y = SourceY;
    Src.width = SourceWidth;
    Src.height = SourceHeight;
    if (!W32kBltInDeviceSpace(&Dst))
        goto NothingDrawn;
    Unstretched = SourceX == 0 && SourceY == 0 && SourceWidth == Dst.width && SourceHeight == Dst.height;

    if (W32kBltDibSource(&Dst, &Src, Header, Rop, &Lines))
        Lines = Accepted;
    else
        goto Done;
    if (W32kBltTargetVisible(&Target, &Dst))
    {
        W32kDrawInitDibXlate(&Target, Dib.Palette, &Xlate);
        if (Rle8 && Unstretched && Target.Surface->iBitmapFormat == BMF_1BPP)
            W32kRle8ToMonochrome(&Dib, &Xlate);
        if (Dib.Clipped && Unstretched && Rop == SRCCOPY)
        {
            if (W32kBltIntersectVisRectangles(&Dst, &Src) &&
                !W32kBltRuns(&Target, &Dib, &Dst.visrect, &Src.visrect, 0, &Xlate.XlateObj))
            {
                Lines = 0;
            }
        }
        else if (!W32kBltSurfaceLocked(&Target, Dib.Surface, NULL, NULL, &Xlate, &Dst, &Src,
                                       (ROP4)((((Rop >> 16) & 0xFF) << 8) | ((Rop >> 16) & 0xFF)), TRUE))
        {
            Lines = 0;
        }
    }
    goto Done;

NothingDrawn:
    Lines = Accepted;
Done:
    W32kDrawEnd(&Target);
    W32kUnlockDc(Dc);
    W32kCloseDibSource(&Dib);
    return Lines;
}

/* A driver's surface, or one a driver draws for the engine, is read through that driver */
static
BOOLEAN
W32kIsPlainBitmap(
    _In_ SURFOBJ *Surface)
{
    return Surface->pvScan0 != NULL && W32kEngBitsPerPixel(Surface->iBitmapFormat) != 0 &&
           W32kEngBlitDevice(Surface, NULL, HOOK_BITBLT) == NULL;
}

COLORREF
APIENTRY
NtGdiGetPixel(
    _In_ HDC hdc,
    _In_ INT x,
    _In_ INT y)
{
    SIZEL Extent = { 1, 1 };
    RECTL Target = { 0, 0, 1, 1 };
    POINTL SourcePoint;
    HPALETTE PaletteHandle;
    PW32K_PALETTE Palette;
    W32K_XLATE Xlate;
    W32K_CAPTURE Capture;
    W32K_DRAW Draw;
    SURFOBJ *Surface = NULL;
    HSURF Handle = NULL;
    ULONG Pixel = 0;
    COLORREF Color = CLR_INVALID;
    POINT Point;
    PW32K_DC Dc;

    Point.x = x;
    Point.y = y;
    W32kBeginWindowCapture(&Capture, hdc, &Point);
    Dc = W32kLockDcQuiet(hdc);
    if (Dc == NULL)
    {
        W32kEndCapture(&Capture);
        return CLR_INVALID;
    }
    if (!W32kDrawBegin(Dc, &Draw, NULL))
    {
        W32kUnlockDc(Dc);
        W32kEndCapture(&Capture);
        return CLR_INVALID;
    }
    W32kDrawLogicalToSurface(&Draw, &Point, 1);
    if (Point.x < 0 || Point.y < 0 || Point.x >= Draw.Surface->sizlBitmap.cx ||
        Point.y >= Draw.Surface->sizlBitmap.cy || !W32kRgnPtIn(W32kDcClipRegion(Dc), Point.x, Point.y))
    {
        W32kDrawEnd(&Draw);
        W32kUnlockDc(Dc);
        W32kEndCapture(&Capture);
        return CLR_INVALID;
    }
    if (W32kRgnPtIn(&Capture.Hidden, Point.x, Point.y))
    {
        W32kDrawEnd(&Draw);
        W32kUnlockDc(Dc);
        W32kEndCapture(&Capture);
        return RGB(0, 0, 0);
    }
    if (W32kIsPictureOf(&Capture, Draw.Surface))
    {
        Color = W32kCapturedPixel(&Capture, Draw.Surface, &Point);
        W32kDrawEnd(&Draw);
        W32kUnlockDc(Dc);
        W32kEndCapture(&Capture);
        return Color;
    }
    if (W32kIsPlainBitmap(Draw.Surface))
    {
        ASSERT(Draw.Palette != NULL);
        Color = W32kEngPaletteToRgb(Draw.Palette, W32kEngGetPixel(Draw.Surface, Point.x, Point.y));
        W32kDrawEnd(&Draw);
        W32kUnlockDc(Dc);
        W32kEndCapture(&Capture);
        ASSERT((Color & 0xFF000000) == 0);
        return Color;
    }
    PaletteHandle = EngCreatePalette(PAL_RGB, 0, NULL, 0, 0, 0);
    Palette = PaletteHandle != NULL ? W32kEngReferencePalette(PaletteHandle) : NULL;
    Handle = (HSURF)EngCreateBitmap(Extent, sizeof(ULONG), BMF_32BPP, BMF_TOPDOWN, &Pixel);
    Surface = Handle != NULL ? EngLockSurface(Handle) : NULL;
    if (Palette != NULL && Surface != NULL)
    {
        W32kEngInitXlate(&Xlate, Draw.Palette, Palette);
        SourcePoint.x = Point.x;
        SourcePoint.y = Point.y;
        if (W32kEngSurfaceBitBlt(Surface, Draw.Surface, NULL, NULL, &Xlate.XlateObj, &Target, &SourcePoint, NULL, NULL,
                                 NULL, 0xCCCC))
        {
            Color = Pixel & 0x00FFFFFF;
        }
    }
    if (Surface != NULL)
        EngUnlockSurface(Surface);
    if (Handle != NULL)
        EngDeleteSurface(Handle);
    if (Palette != NULL)
        W32kDereferenceGdiObject(Palette);
    if (PaletteHandle != NULL)
        EngDeletePalette(PaletteHandle);
    W32kDrawEnd(&Draw);
    W32kUnlockDc(Dc);
    W32kEndCapture(&Capture);
    return Color;
}

static
COLORREF
W32kPixelRgb(
    _In_ PW32K_DC Dc,
    _In_ COLORREF Color)
{
    PW32K_PALETTE Palette = Dc->Palette;
    ULONG Index = LOWORD(Color), Entry = 0;

    if (!(Color & 0x01000000))
        return Color & 0x00FFFFFF;
    ASSERT(Palette != NULL);
    W32kAcquirePaletteLock(FALSE);
    if (Palette->Count != 0)
        Entry = Palette->Entries[Index < Palette->Count ? Index : 0];
    W32kReleasePaletteLock(FALSE);
    return Entry & 0x00FFFFFF;
}

static
ULONG
W32kPixelValue(
    _In_ PW32K_DRAW Draw,
    _In_ COLORREF Color,
    _Out_ COLORREF *Result)
{
    PW32K_PALETTE Palette = Draw->Palette;
    ULONG Bits, Pixel;

    if ((Color & 0x01000000) || (Color >> 16) != 0x10FF)
    {
        Pixel = W32kDrawColor(Draw, W32kPixelRgb(Draw->Dc, Color));
        *Result = W32kEngPaletteToRgb(Palette, Pixel) & 0x00FFFFFF;
        return Pixel;
    }
    Bits = W32kEngBitsPerPixel(Draw->Surface->iBitmapFormat);
    if (Palette->Mode != PAL_INDEXED || Bits > 8)
    {
        *Result = 0;
        return 0;
    }
    Pixel = LOWORD(Color) & 0xFF;
    if (Pixel >= (1UL << Bits))
        Pixel = 0;
    *Result = 0;
    W32kAcquirePaletteLock(FALSE);
    if (Pixel < Palette->Count)
        *Result = Palette->Entries[Pixel] & 0x00FFFFFF;
    W32kReleasePaletteLock(FALSE);
    return Pixel;
}

COLORREF
APIENTRY
NtGdiSetPixel(
    _In_ HDC hdc,
    _In_ INT x,
    _In_ INT y,
    _In_ COLORREF crColor)
{
    W32K_BRUSH Brush;
    W32K_DRAW Draw;
    RECTL Target;
    POINT Point;
    COLORREF Color;
    ULONG Rop3;
    PW32K_DC Dc;

    W32kMergeFramesUnderRect(hdc, x, y, 1, 1);
    Dc = W32kLockDcQuiet(hdc);
    if (Dc == NULL)
        return CLR_INVALID;
    if (W32kDcRecordsMetafile(Dc))
    {
        W32kMetafilePixel(Dc, x, y);
        W32kUnlockDc(Dc);
        return CLR_INVALID;
    }
    if (Dc->Bitmap != NULL &&
        W32K_GDI_HANDLE_INDEX(Dc->Bitmap->Surface.Header.Handle) == W32K_GDI_FIRST_STOCK_HANDLE + W32K_DEFAULT_BITMAP)
    {
        W32kUnlockDc(Dc);
        return CLR_INVALID;
    }
    if (!W32kDrawBegin(Dc, &Draw, NULL))
    {
        W32kUnlockDc(Dc);
        return CLR_INVALID;
    }
    RtlZeroMemory(&Brush, sizeof(Brush));
    Brush.BrushObj.iSolidColor = W32kPixelValue(&Draw, crColor, &Color);
    Brush.Rgb = Color;
    Point.x = x;
    Point.y = y;
    W32kDrawLogicalToSurface(&Draw, &Point, 1);
    if (Point.x < 0 || Point.y < 0 || Point.x >= Draw.Surface->sizlBitmap.cx ||
        Point.y >= Draw.Surface->sizlBitmap.cy || !W32kRgnPtIn(W32kDcClipRegion(Dc), Point.x, Point.y))
    {
        Color = CLR_INVALID;
    }
    else
    {
        Target.left = Point.x;
        Target.top = Point.y;
        Target.right = Point.x + 1;
        Target.bottom = Point.y + 1;
        Rop3 = W32kEngRop2ToRop3(Draw.Attr.Rop2);
        (VOID)W32kDrawBlt(&Draw, &Target, NULL, NULL, NULL, &Brush, (Rop3 << 8) | Rop3);
    }
    W32kDrawEnd(&Draw);
    W32kUnlockDc(Dc);
    return Color;
}

static
BOOL
W32kTouchDibRows(
    _In_ const VOID *Bits,
    _In_ ULONGLONG Size)
{
    volatile const UCHAR *Byte = Bits;
    ULONGLONG Offset;
    BOOL Readable = TRUE;

    if (Size == 0)
        return TRUE;
    if (Size > MAXULONG_PTR - (ULONG_PTR)Bits)
        return FALSE;
    _SEH2_TRY
    {
        ProbeForRead(Bits, (SIZE_T)Size, 1);
        for (Offset = 0; Offset < Size; Offset += PAGE_SIZE - ((ULONG_PTR)(Byte + Offset) & (PAGE_SIZE - 1)))
            (VOID)Byte[Offset];
        (VOID)Byte[Size - 1];
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Readable = FALSE;
    }
    _SEH2_END;
    return Readable;
}

static
BOOLEAN
W32kIsTopDownRle(
    _In_ const BITMAPINFO *User,
    _In_ UINT MaxInfo)
{
    BITMAPINFOHEADER Header;

    PAGED_CODE();

    if (User == NULL || (MaxInfo != 0 && MaxInfo < sizeof(Header)))
        return FALSE;
    _SEH2_TRY
    {
        ProbeForRead(User, sizeof(Header), 1);
        Header = *(const BITMAPINFOHEADER *)User;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    return Header.biSize >= sizeof(Header) && Header.biHeight < 0 &&
           (Header.biCompression == BI_RLE4 || Header.biCompression == BI_RLE8);
}

INT
APIENTRY
NtGdiSetDIBitsToDeviceInternal(
    _In_ HDC hDC,
    _In_ INT xDst,
    _In_ INT yDst,
    _In_ DWORD cx,
    _In_ DWORD cy,
    _In_ INT xSrc,
    _In_ INT ySrc,
    _In_ DWORD iStartScan,
    _In_ DWORD cNumScan,
    _In_reads_bytes_(cjMaxBits) LPBYTE pInitBits,
    _In_reads_bytes_(cjMaxInfo) LPBITMAPINFO pbmi,
    _In_ DWORD iUsage,
    _In_ UINT cjMaxBits,
    _In_ UINT cjMaxInfo,
    _In_ BOOL bTransformCoordinates,
    _In_opt_ HANDLE hcmXform)
{
    W32K_DIB_SOURCE Dib;
    const BITMAPINFOHEADER *Header = &Dib.Info.Info.bmiHeader;
    W32K_BLT_COORDS Dst, Src;
    PW32K_PALETTE Palette = NULL;
    PW32K_BITMAP Bitmap;
    W32K_DRAW Target;
    W32K_XLATE Xlate;
    PW32K_DC Dc;
    RECT Rect, Visible;
    RECTL TargetRect;
    POINTL SourcePoint;
    POINT Point;
    UINT Height, Rows;
    BOOL TopDown, Opened, Compressed;
    INT Lines;

    UNREFERENCED_PARAMETER(bTransformCoordinates);
    if (hcmXform != NULL)
    {
        /* FIXME: the gdi32 client passes the target bitmap of SetDIBits in the color transform argument */
        Bitmap = W32kReferenceBitmap((HBITMAP)hcmXform);
        if (Bitmap != NULL)
        {
            Lines = W32kSetDIBitsToBitmap(hDC, Bitmap, iStartScan, cNumScan, pInitBits, pbmi, iUsage, 0);
            W32kDereferenceGdiObject(Bitmap);
            return Lines;
        }
        if (W32K_GDI_HANDLE_TYPE(hcmXform) == W32kGdiTypeBitmap)
            return 0;
        /* TODO: ICM color transforms */
    }
    if (pInitBits == NULL || cNumScan == 0)
        return 0;
    if (!W32kCaptureDibInfo(&Dib.Info, pbmi, iUsage, cjMaxInfo,
                            W32K_DIB_ALLOW_COMPRESSION | W32K_DIB_ANY_HEIGHT | W32K_DIB_ANY_RLE_SIZE))
    {
        /* Any other bad header leaves the last error alone */
        if (W32kIsTopDownRle(pbmi, cjMaxInfo))
            W32kSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    Compressed = Header->biCompression == BI_RLE4 || Header->biCompression == BI_RLE8;
    if (Compressed)
    {
        /* compressed sources ignore the scan range; only an empty one draws nothing */
        ASSERT(Header->biHeight > 0);
        iStartScan = 0;
        cNumScan = (DWORD)Header->biHeight;
    }

    TopDown = Header->biHeight < 0;
    Height = TopDown ? (UINT)(-(LONGLONG)Header->biHeight) : (UINT)Header->biHeight;
    if (!TopDown)
    {
        if (iStartScan >= Height)
            return 0;
        if (cNumScan > Height - iStartScan)
            cNumScan = Height - iStartScan;
    }
    else if (cNumScan > (UINT)Header->biHeight - iStartScan)
    {
        /* top-down sources limit the lines by the negative height taken as unsigned */
        cNumScan = (UINT)Header->biHeight - iStartScan;
    }

    Src.x = xSrc;
    Src.y = (INT)(iStartScan + cNumScan - (UINT)(ySrc + (INT)cy));
    Src.width = (INT)cx;
    Src.height = (INT)cy;
    if (Src.y > 0 && !Compressed)
    {
        if (!TopDown)
        {
            if ((UINT)Src.y >= cNumScan)
                return 0;
            cNumScan -= (UINT)Src.y;
            Src.y = 0;
        }
        else if ((UINT)Src.y >= cNumScan)
        {
            return (INT)cNumScan;
        }
    }
    Lines = (INT)cNumScan;
    Rows = TopDown ? min(cNumScan, Height) : cNumScan;

    if (!Compressed && ((ULONG_PTR)pInitBits & (sizeof(ULONG) - 1)) &&
        !W32kTouchDibRows(pInitBits, (ULONGLONG)cNumScan * W32kDibStride(Header->biWidth, Header->biBitCount)))
    {
        return 0;
    }
    if (iUsage == DIB_PAL_COLORS)
    {
        Palette = W32kReferenceDcPalette(hDC);
        if (Palette == NULL)
            return 0;
    }
    Opened = W32kOpenCapturedDibSource(&Dib, iUsage, Palette, pInitBits, cjMaxBits, Rows);
    if (Palette != NULL)
        W32kDereferenceGdiObject(Palette);
    if (!Opened)
        return 0;

    Src.visrect.left = Src.x;
    Src.visrect.top = Src.y;
    Src.visrect.right = Src.x + (INT)cx;
    Src.visrect.bottom = Src.y + (INT)cy;
    Rect.left = 0;
    Rect.top = 0;
    Rect.right = Header->biWidth;
    Rect.bottom = (INT)Rows;
    if (!W32kBltIntersect(&Src.visrect, &Src.visrect, &Rect))
    {
        W32kCloseDibSource(&Dib);
        return Lines;
    }

    W32kMergeFramesUnderRect(hDC, xDst, yDst, (INT)cx, (INT)cy);
    Dc = W32kLockDc(hDC);
    if (Dc == NULL)
    {
        W32kCloseDibSource(&Dib);
        return 0;
    }
    if (!W32kDrawBegin(Dc, &Target, NULL))
    {
        W32kUnlockDc(Dc);
        W32kCloseDibSource(&Dib);
        return Lines;
    }
    Point.x = xDst;
    Point.y = yDst;
    W32kDrawLogicalToSurface(&Target, &Point, 1);
    Dst.x = Point.x;
    Dst.y = Point.y;
    Dst.width = (INT)cx;
    Dst.height = (INT)cy;
    if (Target.Attr.Layout & LAYOUT_RTL)
        Dst.x -= (INT)cx - 1;
    if (W32kBltTargetVisible(&Target, &Dst))
    {
        W32kOffsetRect(&Src.visrect, Dst.x - Src.x, Dst.y - Src.y);
        if (W32kBltIntersect(&Visible, &Src.visrect, &Dst.visrect))
        {
            Src.visrect = Dst.visrect = Visible;
            W32kOffsetRect(&Src.visrect, Src.x - Dst.x, Src.y - Dst.y);
            W32kDrawInitDibXlate(&Target, Dib.Palette, &Xlate);
            TargetRect.left = Dst.visrect.left;
            TargetRect.top = Dst.visrect.top;
            TargetRect.right = Dst.visrect.right;
            TargetRect.bottom = Dst.visrect.bottom;
            SourcePoint.x = Src.visrect.left;
            SourcePoint.y = Src.visrect.top;
            if (Dib.Clipped)
            {
                if (!W32kBltRuns(&Target, &Dib, &Dst.visrect, &Src.visrect, 0, &Xlate.XlateObj))
                    Lines = 0;
            }
            else if (!W32kDrawBlt(&Target, &TargetRect, Dib.Surface, &SourcePoint, &Xlate.XlateObj, NULL, 0xCCCC))
            {
                Lines = 0;
            }
        }
    }
    W32kDrawEnd(&Target);
    W32kUnlockDc(Dc);
    W32kCloseDibSource(&Dib);
    return Lines;
}

/* Per-pixel alpha needs a 32 bpp source laid out as blue, green, red and alpha bytes */
static
BOOLEAN
W32kAlphaSourceFormat(
    _In_ const W32K_DRAW *Source)
{
    const W32K_PALETTE *Palette = Source->Palette;

    if (Source->Surface->iBitmapFormat != BMF_32BPP)
        return FALSE;
    if (Palette == NULL || Palette->Mode == PAL_BGR)
        return TRUE;
    return Palette->Mode == PAL_BITFIELDS && Palette->Red == 0x00FF0000 && Palette->Green == 0x0000FF00 &&
           Palette->Blue == 0x000000FF;
}

static
BOOL
W32kAlphaBlendSurfaceLocked(
    _Inout_ PW32K_DRAW Target,
    _Inout_ PW32K_DRAW Source,
    _In_ const W32K_BLT_COORDS *TargetCoords,
    _In_ const W32K_BLT_COORDS *SourceCoords,
    _In_ BLENDFUNCTION Function)
{
    W32K_BLT_COORDS Dst = *TargetCoords, Src = *SourceCoords;
    W32K_XLATE Xlate;
    RECTL TargetRect, SourceRect;

    ASSERT(Dst.width != 0);
    ASSERT(Dst.height != 0);
    ASSERT(Src.width != 0);
    ASSERT(Src.height != 0);
    if ((Function.AlphaFormat & AC_SRC_ALPHA) && !W32kAlphaSourceFormat(Source))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!W32kBltIntersectVisRectangles(&Dst, &Src))
        return TRUE;
    W32kDrawInitXlate(Target, Source, &Xlate);
    if (Dst.width == Src.width && Dst.height == Src.height)
    {
        TargetRect.left = Dst.visrect.left;
        TargetRect.top = Dst.visrect.top;
        TargetRect.right = Dst.visrect.right;
        TargetRect.bottom = Dst.visrect.bottom;
        SourceRect.left = Src.visrect.left;
        SourceRect.top = Src.visrect.top;
        SourceRect.right = Src.visrect.right;
        SourceRect.bottom = Src.visrect.bottom;
    }
    else
    {
        /* FIXME: mirrored blending (negative extents after mapping) is drawn unmirrored */
        TargetRect.left = min(Dst.x, Dst.x + Dst.width);
        TargetRect.top = min(Dst.y, Dst.y + Dst.height);
        TargetRect.right = max(Dst.x, Dst.x + Dst.width);
        TargetRect.bottom = max(Dst.y, Dst.y + Dst.height);
        SourceRect.left = min(Src.x, Src.x + Src.width);
        SourceRect.top = min(Src.y, Src.y + Src.height);
        SourceRect.right = max(Src.x, Src.x + Src.width);
        SourceRect.bottom = max(Src.y, Src.y + Src.height);
    }
    return W32kDrawAlphaBlend(Target, Source->Surface, &Xlate.XlateObj, &TargetRect, &SourceRect, Function);
}

static
BOOLEAN
W32kBltSourceInside(
    _In_ PW32K_DRAW Source,
    _In_ const W32K_BLT_COORDS *Src)
{
    if (Src->x < 0 || Src->y < 0 || Src->width < 0 || Src->height < 0)
        return FALSE;
    return (LONGLONG)Src->x + Src->width <= Source->Surface->sizlBitmap.cx &&
           (LONGLONG)Src->y + Src->height <= Source->Surface->sizlBitmap.cy;
}

/* Orders the span that a mirrored layout turned around and returns whether it did */
static
BOOLEAN
W32kBltCloseMirroredSpan(
    _In_ const W32K_DRAW *Draw,
    _Inout_ PW32K_BLT_COORDS Coords)
{
    if (!(Draw->Attr.Layout & LAYOUT_RTL) || Coords->width >= 0)
        return FALSE;
    Coords->x += Coords->width + 1;
    Coords->width = -Coords->width;
    return TRUE;
}

/* A copy of the source rectangle with its columns turned around */
static
HSURF
W32kCreateMirroredCopy(
    _In_ SURFOBJ *Source,
    _In_ const W32K_BLT_COORDS *Src,
    _Outptr_result_maybenull_ SURFOBJ **Copy)
{
    SIZEL Size = { Src->width, Src->height };
    RECTL Target, Rect;
    HSURF Handle;

    ASSERT(Src->width > 0);
    ASSERT(Src->height > 0);
    *Copy = NULL;
    Handle = (HSURF)EngCreateBitmap(Size, (LONG)W32kEngStride(Source->iBitmapFormat, Size.cx), Source->iBitmapFormat,
                                    BMF_TOPDOWN, NULL);
    if (Handle == NULL)
        return NULL;
    *Copy = EngLockSurface(Handle);
    if (*Copy != NULL)
    {
        Target.left = Size.cx;
        Target.top = 0;
        Target.right = 0;
        Target.bottom = Size.cy;
        Rect.left = Src->x;
        Rect.top = Src->y;
        Rect.right = Src->x + Src->width;
        Rect.bottom = Src->y + Src->height;
        if (W32kEngStretch(*Copy, Source, NULL, NULL, NULL, &Target, &Rect, NULL, COLORONCOLOR, NULL, NULL, 0xCCCC, FALSE))
            return Handle;
        EngUnlockSurface(*Copy);
        *Copy = NULL;
    }
    EngDeleteSurface(Handle);
    return NULL;
}

BOOL
APIENTRY
NtGdiAlphaBlend(
    _In_ HDC TargetHandle,
    _In_ LONG TargetX,
    _In_ LONG TargetY,
    _In_ LONG TargetWidth,
    _In_ LONG TargetHeight,
    _In_ HDC SourceHandle,
    _In_ LONG SourceX,
    _In_ LONG SourceY,
    _In_ LONG SourceWidth,
    _In_ LONG SourceHeight,
    _In_ BLENDFUNCTION Function,
    _In_opt_ HANDLE ColorTransform)
{
    W32K_CAPTURE Capture;
    W32K_DRAW Target, Source;
    W32K_BLT_COORDS Dst, Src;
    PW32K_DC TargetDc, SourceDc;
    SURFOBJ *Mirrored = NULL, *Unmirrored;
    HSURF MirroredHandle = NULL;
    BOOLEAN Mirror;
    BOOL Result = TRUE;

    UNREFERENCED_PARAMETER(ColorTransform);
    if (SourceHandle == NULL)
        return FALSE;
    W32kMergeFramesUnderRect(TargetHandle, TargetX, TargetY, TargetWidth, TargetHeight);
    W32kBeginCapture(&Capture, SourceHandle);
    if (!W32kLockDcPair(TargetHandle, SourceHandle, &TargetDc, &SourceDc))
    {
        W32kEndCapture(&Capture);
        return FALSE;
    }
    if (!W32kDrawBegin(TargetDc, &Target, NULL))
    {
        W32kUnlockDcPair(TargetDc, SourceDc);
        W32kEndCapture(&Capture);
        return TRUE;
    }
    if (!W32kDrawBeginCapture(&Capture, SourceDc, &Source))
    {
        W32kDrawEnd(&Target);
        W32kUnlockDcPair(TargetDc, SourceDc);
        W32kEndCapture(&Capture);
        return FALSE;
    }

    Source.Attr.Layout &= ~LAYOUT_BITMAPORIENTATIONPRESERVED;
    W32kBltLogicalToSurface(&Target, TargetX, TargetY, TargetWidth, TargetHeight, &Dst);
    W32kBltLogicalToSurface(&Source, SourceX, SourceY, SourceWidth, SourceHeight, &Src);
    Mirror = W32kBltCloseMirroredSpan(&Target, &Dst) != W32kBltCloseMirroredSpan(&Source, &Src);
    if (SourceWidth < 0 || SourceHeight < 0 || !W32kBltSourceInside(&Source, &Src) || TargetWidth < 0 ||
        TargetHeight < 0)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        Result = FALSE;
    }
    else if (TargetDc == SourceDc && Src.x + Src.width > Dst.x && Src.x < Dst.x + Dst.width &&
             Src.y + Src.height > Dst.y && Src.y < Dst.y + Dst.height)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        Result = FALSE;
    }
    else if (Dst.width != 0 && Dst.height != 0 && Src.width != 0 && Src.height != 0 &&
             W32kBltTargetVisible(&Target, &Dst) && W32kBltSourceVisible(&Source, &Src))
    {
        Unmirrored = Source.Surface;
        if (Mirror)
        {
            MirroredHandle = W32kCreateMirroredCopy(Unmirrored, &Src, &Mirrored);
            Src.x = 0;
            Src.y = 0;
            W32kBltBoundingRect(&Src.visrect, 0, 0, Src.width, Src.height);
        }
        if (Mirror && MirroredHandle == NULL)
        {
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            Result = FALSE;
        }
        else
        {
            if (Mirror)
                Source.Surface = Mirrored;
            Result = W32kAlphaBlendSurfaceLocked(&Target, &Source, &Dst, &Src, Function);
            Source.Surface = Unmirrored;
        }
        if (MirroredHandle != NULL)
        {
            EngUnlockSurface(Mirrored);
            EngDeleteSurface(MirroredHandle);
        }
    }

    W32kDrawEnd(&Source);
    W32kDrawEnd(&Target);
    W32kUnlockDcPair(TargetDc, SourceDc);
    W32kEndCapture(&Capture);
    return Result;
}

static
BOOL
W32kDrawIconBitmap(
    _Inout_ PW32K_DRAW Target,
    _In_ const W32K_BLT_COORDS *TargetCoords,
    _In_ PW32K_BITMAP Bitmap,
    _In_ LONG Top,
    _In_ LONG Width,
    _In_ LONG Height,
    _In_ ULONG Rop3)
{
    W32K_DRAW Source;
    W32K_BLT_COORDS Dst = *TargetCoords, Src;
    W32K_XLATE Xlate;
    BOOL Result = TRUE;

    W32kDrawBeginBitmap(Bitmap, &Source);
    Src.x = 0;
    Src.y = Top;
    Src.width = Width;
    Src.height = Height;
    if (W32kBltSourceVisible(&Source, &Src))
    {
        W32kDrawInitXlate(Target, &Source, &Xlate);
        Result = W32kBltSurfaceLocked(Target, Source.Surface, NULL, NULL, &Xlate, &Dst, &Src, (ROP4)((Rop3 << 8) | Rop3),
                                      FALSE);
    }
    W32kDrawEnd(&Source);
    return Result;
}

static
BOOL
W32kDrawIconAlpha(
    _Inout_ PW32K_DRAW Target,
    _In_ const W32K_BLT_COORDS *TargetCoords,
    _In_ const W32K_ICON_FRAME *Frame)
{
    W32K_DRAW Source;
    W32K_BLT_COORDS Src;
    BLENDFUNCTION Function;
    BOOL Result = FALSE;

    if (Target->Bitmap != NULL && Target->Dc->Kind == W32kDcMemory && Target->Bitmap->Info.bmBitsPixel <= 8)
        return FALSE;
    Function.BlendOp = AC_SRC_OVER;
    Function.BlendFlags = 0;
    Function.SourceConstantAlpha = 0xFF;
    Function.AlphaFormat = AC_SRC_ALPHA;
    W32kDrawBeginBitmap(Frame->Alpha, &Source);
    Src.x = 0;
    Src.y = 0;
    Src.width = Frame->Width;
    Src.height = Frame->Height;
    if (W32kBltSourceInside(&Source, &Src) && W32kBltSourceVisible(&Source, &Src))
        Result = W32kAlphaBlendSurfaceLocked(Target, &Source, TargetCoords, &Src, Function);
    W32kDrawEnd(&Source);
    return Result;
}

/* The bounds of what a DC draws, in surface coordinates */
BOOLEAN
W32kGetDcSurfaceBounds(
    _In_ HDC Handle,
    _Out_ PRECT Bounds,
    _Out_ PPOINT ScreenOffset)
{
    W32K_DRAW Target;
    PW32K_DC Dc;
    BOOLEAN Result = FALSE;

    RtlZeroMemory(Bounds, sizeof(*Bounds));
    RtlZeroMemory(ScreenOffset, sizeof(*ScreenOffset));
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    if (W32kDrawBegin(Dc, &Target, NULL))
    {
        *Bounds = W32kDcClipRegion(Dc)->Extents;
        *ScreenOffset = Dc->ScreenOffset;
        Result = Bounds->left < Bounds->right && Bounds->top < Bounds->bottom;
        W32kDrawEnd(&Target);
    }
    W32kUnlockDc(Dc);
    return Result;
}

/* Copies a rectangle of a bitmap onto a rectangle of the DC's surface, stretched and clipped by the DC and by Limit */
BOOL
W32kDrawBitmapOnSurface(
    _In_ HDC Handle,
    _In_ PW32K_BITMAP Bitmap,
    _In_ const RECT *Target,
    _In_ const RECT *Source,
    _In_opt_ const RECT *Limit)
{
    W32K_DRAW Draw, SourceDraw;
    W32K_BLT_COORDS Dst, Src;
    W32K_XLATE Xlate;
    PW32K_DC Dc;
    BOOL Result = TRUE;

    ASSERT(Target->left <= Target->right);
    ASSERT(Target->top <= Target->bottom);
    ASSERT(Source->left <= Source->right);
    ASSERT(Source->top <= Source->bottom);

    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    C_ASSERT(sizeof(RECT) == sizeof(RECTL));
    if (!W32kDrawBegin(Dc, &Draw, (const RECTL *)Limit))
    {
        W32kUnlockDc(Dc);
        return TRUE;
    }
    /* FIXME: a stretched wallpaper is sampled, not halftoned */
    Draw.Attr.StretchBltMode = COLORONCOLOR;
    RtlZeroMemory(&Dst, sizeof(Dst));
    Dst.x = Target->left;
    Dst.y = Target->top;
    Dst.width = Target->right - Target->left;
    Dst.height = Target->bottom - Target->top;
    if (Dst.width != 0 && Dst.height != 0 && W32kBltTargetVisible(&Draw, &Dst))
    {
        W32kDrawBeginBitmap(Bitmap, &SourceDraw);
        RtlZeroMemory(&Src, sizeof(Src));
        Src.x = Source->left;
        Src.y = Source->top;
        Src.width = Source->right - Source->left;
        Src.height = Source->bottom - Source->top;
        if (Src.width != 0 && Src.height != 0 && W32kBltSourceVisible(&SourceDraw, &Src))
        {
            W32kDrawInitXlate(&Draw, &SourceDraw, &Xlate);
            Result = W32kBltSurfaceLocked(&Draw, SourceDraw.Surface, NULL, NULL, &Xlate, &Dst, &Src,
                                          (ROP4)((((SRCCOPY >> 16) & 0xFF) << 8) | ((SRCCOPY >> 16) & 0xFF)), FALSE);
        }
        W32kDrawEnd(&SourceDraw);
    }
    W32kDrawEnd(&Draw);
    W32kUnlockDc(Dc);
    return Result;
}

BOOL
W32kDrawIconFrame(
    _In_ HDC Handle,
    _In_ INT X,
    _In_ INT Y,
    _In_ INT Width,
    _In_ INT Height,
    _In_ const W32K_ICON_FRAME *Frame,
    _In_opt_ PW32K_GDI_BRUSH Brush,
    _In_ UINT Flags)
{
    W32K_DRAW Target;
    W32K_BLT_COORDS Dst;
    W32K_BRUSH Realized;
    RECTL Rect;
    PW32K_DC Dc;
    BOOL Result = TRUE;

    ASSERT(Frame->Mask != NULL);
    ASSERT(Frame->Width > 0);
    ASSERT(Frame->Height > 0);
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return FALSE;
    if (!W32kDrawBegin(Dc, &Target, NULL))
    {
        W32kUnlockDc(Dc);
        return TRUE;
    }
    Target.Attr.TextColor = RGB(0, 0, 0);
    Target.Attr.BackgroundColor = RGB(0xFF, 0xFF, 0xFF);
    Target.Attr.StretchBltMode = COLORONCOLOR;
    if (Flags & DI_NOMIRROR)
        Target.Attr.Layout |= LAYOUT_BITMAPORIENTATIONPRESERVED;
    W32kBltLogicalToSurface(&Target, X, Y, Width, Height, &Dst);
    if (Dst.width == 0 || Dst.height == 0 || !W32kBltTargetVisible(&Target, &Dst))
    {
        W32kDrawEnd(&Target);
        W32kUnlockDc(Dc);
        return TRUE;
    }

    if (Brush != NULL && W32kDrawRealizeBrush(&Target, Brush, &Realized))
    {
        Rect.left = Dst.visrect.left;
        Rect.top = Dst.visrect.top;
        Rect.right = Dst.visrect.right;
        Rect.bottom = Dst.visrect.bottom;
        W32kDrawBlt(&Target, &Rect, NULL, NULL, NULL, &Realized, (ROP4)((((PATCOPY >> 16) & 0xFF) << 8) | ((PATCOPY >> 16) & 0xFF)));
    }
    if (Frame->Alpha != NULL && (Flags & DI_IMAGE) && W32kDrawIconAlpha(&Target, &Dst, Frame))
    {
        W32kDrawEnd(&Target);
        W32kUnlockDc(Dc);
        return TRUE;
    }
    if (Flags & DI_MASK)
    {
        Result = W32kDrawIconBitmap(&Target, &Dst, Frame->Mask, 0, Frame->Width, Frame->Height,
                                    (Flags & DI_IMAGE) ? (SRCAND >> 16) : (SRCCOPY >> 16));
    }
    if (Flags & DI_IMAGE)
    {
        if (Frame->Color != NULL)
        {
            Result = W32kDrawIconBitmap(&Target, &Dst, Frame->Color, 0, Frame->Width, Frame->Height,
                                        (Flags & DI_MASK) ? (SRCINVERT >> 16) : (SRCCOPY >> 16)) && Result;
        }
        else
        {
            Result = W32kDrawIconBitmap(&Target, &Dst, Frame->Mask, Frame->Height, Frame->Width, Frame->Height,
                                        (Flags & DI_MASK) ? (SRCINVERT >> 16) : (SRCCOPY >> 16)) && Result;
        }
    }
    W32kDrawEnd(&Target);
    W32kUnlockDc(Dc);
    return Result;
}

static
BOOLEAN
W32kDcHoldsDefaultBitmap(
    _In_ PW32K_DC Dc)
{
    ASSERT(Dc->Lock != 0);
    return Dc->Bitmap != NULL &&
           W32K_GDI_HANDLE_INDEX(Dc->Bitmap->Surface.Header.Handle) == W32K_GDI_FIRST_STOCK_HANDLE + W32K_DEFAULT_BITMAP;
}

static
PW32K_BITMAP
W32kReferenceMask(
    _In_ HBITMAP Handle)
{
    PW32K_BITMAP Mask = W32kReferenceBitmap(Handle);

    if (Mask == NULL)
        return NULL;
    if (Mask->Surface.SurfObj.iBitmapFormat != BMF_1BPP || Mask->Surface.SurfObj.pvScan0 == NULL)
    {
        W32kDereferenceGdiObject(Mask);
        return NULL;
    }
    return Mask;
}

static
BOOLEAN
W32kMaskInside(
    _In_ const SURFOBJ *Mask,
    _In_ INT X,
    _In_ INT Y,
    _In_ INT Width,
    _In_ INT Height)
{
    LONGLONG Right, Bottom;

    if (Width == 0 || Height == 0)
        return TRUE;
    if (X < 0 || Y < 0)
        return FALSE;
    Right = (LONGLONG)X + (Width < 0 ? -(LONGLONG)Width : Width);
    Bottom = (LONGLONG)Y + (Height < 0 ? -(LONGLONG)Height : Height);
    return Right <= Mask->sizlBitmap.cx && Bottom <= Mask->sizlBitmap.cy;
}

static
BOOL
W32kMaskBltLocked(
    _Inout_ PW32K_DRAW Target,
    _Inout_ PW32K_DRAW Source,
    _In_ INT TargetX,
    _In_ INT TargetY,
    _In_ INT Width,
    _In_ INT Height,
    _In_ INT SourceX,
    _In_ INT SourceY,
    _In_opt_ SURFOBJ *Mask,
    _In_ INT MaskX,
    _In_ INT MaskY,
    _In_ ULONG Foreground,
    _In_ ULONG Background)
{
    W32K_BLT_COORDS Dst, Src;
    W32K_XLATE Xlate;
    POINTL MaskOrigin;

    ASSERT(Foreground <= 0xFF);
    ASSERT(Background <= 0xFF);
    ASSERT(Mask == NULL || Foreground != Background);
    Source->Attr.Layout &= ~LAYOUT_BITMAPORIENTATIONPRESERVED;
    if (Mask == NULL)
        Target->Attr.Layout &= ~LAYOUT_BITMAPORIENTATIONPRESERVED;
    W32kBltLogicalToSurface(Target, TargetX, TargetY, Width, Height, &Dst);
    W32kBltLogicalToSurface(Source, SourceX, SourceY, Width, Height, &Src);
    if (Dst.width == 0 || Dst.height == 0 || Src.width == 0 || Src.height == 0)
        return TRUE;
    if (!W32kBltTargetVisible(Target, &Dst))
        return TRUE;
    if (W32kRop3UsesSource(Foreground) || W32kRop3UsesSource(Background))
    {
        if (!W32kBltSourceVisible(Source, &Src))
            return TRUE;
    }
    else
    {
        W32kBltBoundingRect(&Src.visrect, Src.x, Src.y, Src.width, Src.height);
    }
    W32kDrawInitXlate(Target, Source, &Xlate);
    MaskOrigin.x = MaskX;
    MaskOrigin.y = MaskY;
    return W32kBltSurfaceLocked(Target, Source->Surface, Mask, &MaskOrigin, &Xlate, &Dst, &Src,
                                (ROP4)(Foreground | (Background << 8)), FALSE);
}

BOOL
APIENTRY
NtGdiMaskBlt(
    _In_ HDC TargetHandle,
    _In_ INT TargetX,
    _In_ INT TargetY,
    _In_ INT Width,
    _In_ INT Height,
    _In_ HDC SourceHandle,
    _In_ INT SourceX,
    _In_ INT SourceY,
    _In_opt_ HBITMAP MaskHandle,
    _In_ INT MaskX,
    _In_ INT MaskY,
    _In_ DWORD Rop4,
    _In_ DWORD BackColor)
{
    ULONG Foreground = (Rop4 >> 16) & 0xFF;
    ULONG Background = (Rop4 >> 24) & 0xFF;
    PW32K_BITMAP Mask = NULL;
    W32K_CAPTURE Capture;
    W32K_DRAW Target, Source;
    PW32K_DC TargetDc, SourceDc;
    BOOL Result;

    UNREFERENCED_PARAMETER(BackColor);
    /* a source DC is required even by a ROP4 that reads no source */
    if (SourceHandle == NULL)
        return FALSE;
    if (Foreground != Background && MaskHandle != NULL)
    {
        Mask = W32kReferenceMask(MaskHandle);
        if (Mask == NULL)
        {
            W32kSetLastError(ERROR_INVALID_HANDLE);
            return FALSE;
        }
    }
    else
    {
        /* without a mask the foreground ROP3 applies everywhere */
        Background = Foreground;
    }

    W32kMergeFramesUnderRect(TargetHandle, TargetX, TargetY, Width, Height);
    if (Mask == NULL && Foreground == ((SRCCOPY >> 16) & 0xFF) && TargetHandle != SourceHandle)
        W32kBeginWindowCapture(&Capture, SourceHandle, NULL);
    else
        W32kBeginCapture(&Capture, SourceHandle);
    if (!W32kLockDcPair(TargetHandle, SourceHandle, &TargetDc, &SourceDc))
    {
        if (Mask != NULL)
            W32kDereferenceGdiObject(Mask);
        W32kEndCapture(&Capture);
        return FALSE;
    }
    if (Mask != NULL && !W32kDcRecordsMetafile(TargetDc) &&
        !W32kMaskInside(&Mask->Surface.SurfObj, MaskX, MaskY, Width, Height))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        Result = FALSE;
    }
    else if (W32kDcHoldsDefaultBitmap(SourceDc))
    {
        Result = FALSE;
    }
    else if (!W32kDrawBegin(TargetDc, &Target, NULL))
    {
        Result = TRUE;
    }
    else
    {
        if (W32kDrawBeginCapture(&Capture, SourceDc, &Source))
        {
            Result = W32kMaskBltLocked(&Target, &Source, TargetX, TargetY, Width, Height, SourceX, SourceY,
                                       Mask != NULL ? &Mask->Surface.SurfObj : NULL, MaskX, MaskY, Foreground,
                                       Background);
            W32kDrawEnd(&Source);
        }
        else
        {
            Result = FALSE;
        }
        W32kDrawEnd(&Target);
    }
    W32kUnlockDcPair(TargetDc, SourceDc);
    if (Mask != NULL)
        W32kDereferenceGdiObject(Mask);
    W32kEndCapture(&Capture);
    return Result;
}

static
VOID
W32kBltOrderedRect(
    _In_ const W32K_BLT_COORDS *Coords,
    _Out_ PRECTL Rect)
{
    Rect->left = min(Coords->x, Coords->x + Coords->width);
    Rect->right = max(Coords->x, Coords->x + Coords->width);
    Rect->top = min(Coords->y, Coords->y + Coords->height);
    Rect->bottom = max(Coords->y, Coords->y + Coords->height);
}

BOOL
APIENTRY
NtGdiTransparentBlt(
    _In_ HDC TargetHandle,
    _In_ INT TargetX,
    _In_ INT TargetY,
    _In_ INT TargetWidth,
    _In_ INT TargetHeight,
    _In_ HDC SourceHandle,
    _In_ INT SourceX,
    _In_ INT SourceY,
    _In_ INT SourceWidth,
    _In_ INT SourceHeight,
    _In_ COLORREF TransparentColor)
{
    W32K_CAPTURE Capture;
    W32K_DRAW Target, Source;
    W32K_BLT_COORDS Dst, Src;
    W32K_XLATE Xlate;
    PW32K_DC TargetDc, SourceDc, Probe;
    RECTL TargetRect, SourceRect;
    BOOL Result = TRUE;

    if (TargetWidth <= 0 || TargetHeight <= 0 || SourceWidth <= 0 || SourceHeight <= 0 || SourceHandle == NULL)
        return FALSE;
    Probe = W32kReferenceDc(SourceHandle);
    if (Probe == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kDereferenceGdiObject(Probe);
    W32kMergeFramesUnderRect(TargetHandle, TargetX, TargetY, TargetWidth, TargetHeight);
    W32kBeginCapture(&Capture, SourceHandle);
    if (!W32kLockDcPair(TargetHandle, SourceHandle, &TargetDc, &SourceDc))
    {
        W32kEndCapture(&Capture);
        return FALSE;
    }
    if (!W32kDrawBegin(TargetDc, &Target, NULL))
    {
        W32kUnlockDcPair(TargetDc, SourceDc);
        W32kEndCapture(&Capture);
        return TRUE;
    }
    if (!W32kDrawBeginCapture(&Capture, SourceDc, &Source))
    {
        W32kDrawEnd(&Target);
        W32kUnlockDcPair(TargetDc, SourceDc);
        W32kEndCapture(&Capture);
        return FALSE;
    }

    /* A mirrored layout moves the rectangles but never turns the picture around */
    Target.Attr.Layout &= ~LAYOUT_BITMAPORIENTATIONPRESERVED;
    Source.Attr.Layout &= ~LAYOUT_BITMAPORIENTATIONPRESERVED;
    W32kBltLogicalToSurface(&Target, TargetX, TargetY, TargetWidth, TargetHeight, &Dst);
    W32kBltLogicalToSurface(&Source, SourceX, SourceY, SourceWidth, SourceHeight, &Src);
    (VOID)W32kBltCloseMirroredSpan(&Target, &Dst);
    (VOID)W32kBltCloseMirroredSpan(&Source, &Src);
    /* FIXME: a mapping with a negative scale is drawn unmirrored */
    W32kBltOrderedRect(&Dst, &TargetRect);
    W32kBltOrderedRect(&Src, &SourceRect);
    Src.x = SourceRect.left;
    Src.y = SourceRect.top;
    Src.width = SourceRect.right - SourceRect.left;
    Src.height = SourceRect.bottom - SourceRect.top;
    if (!W32kBltSourceInside(&Source, &Src))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        Result = FALSE;
    }
    else if (TargetDc == SourceDc && SourceRect.left < TargetRect.right && TargetRect.left < SourceRect.right &&
             SourceRect.top < TargetRect.bottom && TargetRect.top < SourceRect.bottom)
    {
        Result = FALSE;
    }
    else if (TargetRect.left < TargetRect.right && TargetRect.top < TargetRect.bottom && Src.width != 0 &&
             Src.height != 0)
    {
        W32kDrawInitXlate(&Target, &Source, &Xlate);
        Result = W32kDrawTransparentBlt(&Target, Source.Surface, &Xlate.XlateObj, &TargetRect, &SourceRect,
                                        W32kDrawColor(&Source, TransparentColor));
    }

    W32kDrawEnd(&Source);
    W32kDrawEnd(&Target);
    W32kUnlockDcPair(TargetDc, SourceDc);
    W32kEndCapture(&Capture);
    return Result;
}

BOOL
APIENTRY
NtGdiGradientFill(
    _In_ HDC Handle,
    _In_reads_(VertexCount) PTRIVERTEX Vertices,
    _In_ ULONG VertexCount,
    _In_ PVOID Mesh,
    _In_ ULONG MeshCount,
    _In_ ULONG Mode)
{
    ULONG Indices = Mode == GRADIENT_FILL_TRIANGLE ? 3 : 2;
    ULONGLONG WideVertexBytes, WideMeshBytes;
    SIZE_T VertexBytes, MeshBytes, Index;
    PTRIVERTEX Captured = NULL;
    PULONG CapturedMesh = NULL;
    PPOINT Points = NULL;
    W32K_DRAW Draw;
    RECTL Extents;
    PW32K_DC Dc;
    BOOL Result = FALSE, Copied = TRUE;

    if (Vertices == NULL || VertexCount == 0 || Mesh == NULL || MeshCount == 0 || Mode > GRADIENT_FILL_TRIANGLE)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    WideVertexBytes = (ULONGLONG)VertexCount * max(sizeof(TRIVERTEX), sizeof(POINT));
    WideMeshBytes = (ULONGLONG)MeshCount * Indices * sizeof(ULONG);
    if (WideVertexBytes != (SIZE_T)WideVertexBytes || WideMeshBytes != (SIZE_T)WideMeshBytes)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    VertexBytes = (SIZE_T)VertexCount * sizeof(TRIVERTEX);
    MeshBytes = (SIZE_T)WideMeshBytes;
    Captured = ExAllocatePoolWithTag(PagedPool, VertexBytes, W32K_TAG_GDIFULL);
    CapturedMesh = ExAllocatePoolWithTag(PagedPool, MeshBytes, W32K_TAG_GDIFULL);
    Points = ExAllocatePoolWithTag(PagedPool, (SIZE_T)VertexCount * sizeof(POINT), W32K_TAG_GDIFULL);
    if (Captured == NULL || CapturedMesh == NULL || Points == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        Copied = FALSE;
    }
    else
    {
        _SEH2_TRY
        {
            ProbeForRead(Vertices, VertexBytes, sizeof(ULONG));
            ProbeForRead(Mesh, MeshBytes, sizeof(ULONG));
            RtlCopyMemory(Captured, Vertices, VertexBytes);
            RtlCopyMemory(CapturedMesh, Mesh, MeshBytes);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            W32kSetLastError(ERROR_NOACCESS);
            Copied = FALSE;
        }
        _SEH2_END;
    }

    if (Copied)
    {
        /* an index past the vertex array fails without an error */
        for (Index = 0; Index < (SIZE_T)MeshCount * Indices; Index++)
        {
            if (CapturedMesh[Index] >= VertexCount)
            {
                Copied = FALSE;
                break;
            }
        }
    }
    if (Copied)
    {
        W32kMergeFramesUnder(Handle, NULL);
        Dc = W32kLockDc(Handle);
        if (Dc == NULL)
        {
            W32kSetLastError(ERROR_INVALID_HANDLE);
        }
        else
        {
            if (!W32kDrawBegin(Dc, &Draw, NULL))
            {
                Result = TRUE;
            }
            else
            {
                for (Index = 0; Index < VertexCount; Index++)
                {
                    Points[Index].x = Captured[Index].x;
                    Points[Index].y = Captured[Index].y;
                }
                W32kDrawLogicalToSurface(&Draw, Points, VertexCount);
                Extents.left = MAXLONG;
                Extents.top = MAXLONG;
                Extents.right = MINLONG;
                Extents.bottom = MINLONG;
                for (Index = 0; Index < VertexCount; Index++)
                {
                    Captured[Index].x = Points[Index].x;
                    Captured[Index].y = Points[Index].y;
                    Extents.left = min(Extents.left, Points[Index].x);
                    Extents.top = min(Extents.top, Points[Index].y);
                    Extents.right = max(Extents.right, Points[Index].x);
                    Extents.bottom = max(Extents.bottom, Points[Index].y);
                }
                ASSERT(Extents.left <= Extents.right);
                ASSERT(Extents.top <= Extents.bottom);
                Result = W32kDrawGradientFill(&Draw, Captured, VertexCount, CapturedMesh, MeshCount, &Extents, Mode);
                W32kDrawEnd(&Draw);
            }
            W32kUnlockDc(Dc);
        }
    }

    if (Points != NULL)
        ExFreePoolWithTag(Points, W32K_TAG_GDIFULL);
    if (CapturedMesh != NULL)
        ExFreePoolWithTag(CapturedMesh, W32K_TAG_GDIFULL);
    if (Captured != NULL)
        ExFreePoolWithTag(Captured, W32K_TAG_GDIFULL);
    return Result;
}

static
BOOL
W32kPlgBltLocked(
    _Inout_ PW32K_DRAW Target,
    _Inout_ PW32K_DRAW Source,
    _In_ const POINT *Points,
    _In_ INT SourceX,
    _In_ INT SourceY,
    _In_ INT Width,
    _In_ INT Height,
    _In_opt_ SURFOBJ *Mask,
    _In_ INT MaskX,
    _In_ INT MaskY)
{
    W32K_BLT_COORDS Dst, Src;
    W32K_XLATE Xlate;
    POINT Device[3];
    POINTFIX Fixed[3];
    POINTL MaskOrigin;
    RECTL SourceRect, Bounds;
    ULONG Index;

    RtlCopyMemory(Device, Points, sizeof(Device));
    Source->Attr.Layout &= ~LAYOUT_BITMAPORIENTATIONPRESERVED;
    W32kDrawLogicalToSurface(Target, Device, 3);
    W32kBltLogicalToSurface(Source, SourceX, SourceY, Width, Height, &Src);
    if (Src.width == 0 || Src.height == 0)
        return TRUE;
    W32kDrawInitXlate(Target, Source, &Xlate);
    MaskOrigin.x = MaskX;
    MaskOrigin.y = MaskY;

    if (Device[1].y == Device[0].y && Device[2].x == Device[0].x)
    {
        /* a parallelogram along the axes is a stretch, mirrored like one */
        Dst.x = Device[0].x;
        Dst.y = Device[0].y;
        Dst.width = Device[1].x - Device[0].x;
        Dst.height = Device[2].y - Device[0].y;
        if (Dst.width == 0 || Dst.height == 0)
            return TRUE;
        if (!W32kBltTargetVisible(Target, &Dst) || !W32kBltSourceVisible(Source, &Src))
            return TRUE;
        return W32kBltSurfaceLocked(Target, Source->Surface, Mask, &MaskOrigin, &Xlate, &Dst, &Src,
                                    Mask != NULL ? 0xAACC : 0xCCCC, FALSE);
    }

    W32kBltOrderedRect(&Src, &SourceRect);
    Bounds.left = MAXLONG;
    Bounds.top = MAXLONG;
    Bounds.right = MINLONG;
    Bounds.bottom = MINLONG;
    for (Index = 0; Index < 3; Index++)
    {
        Fixed[Index].x = (FIX)((LONGLONG)Device[Index].x * 16);
        Fixed[Index].y = (FIX)((LONGLONG)Device[Index].y * 16);
        Bounds.left = min(Bounds.left, Device[Index].x);
        Bounds.top = min(Bounds.top, Device[Index].y);
        Bounds.right = max(Bounds.right, Device[Index].x);
        Bounds.bottom = max(Bounds.bottom, Device[Index].y);
    }
    Bounds.left = min(Bounds.left, Device[1].x + Device[2].x - Device[0].x);
    Bounds.top = min(Bounds.top, Device[1].y + Device[2].y - Device[0].y);
    Bounds.right = max(Bounds.right, Device[1].x + Device[2].x - Device[0].x);
    Bounds.bottom = max(Bounds.bottom, Device[1].y + Device[2].y - Device[0].y);
    return W32kDrawPlgBlt(Target, Source->Surface, Mask, Mask != NULL ? &MaskOrigin : NULL, &Xlate.XlateObj, Fixed,
                          &SourceRect, &Bounds);
}

BOOL
APIENTRY
NtGdiPlgBlt(
    _In_ HDC TargetHandle,
    _In_reads_(3) LPPOINT Points,
    _In_ HDC SourceHandle,
    _In_ INT SourceX,
    _In_ INT SourceY,
    _In_ INT Width,
    _In_ INT Height,
    _In_opt_ HBITMAP MaskHandle,
    _In_ INT MaskX,
    _In_ INT MaskY,
    _In_ DWORD BackColor)
{
    POINT Captured[3];
    PW32K_BITMAP Mask = NULL;
    W32K_CAPTURE Capture;
    W32K_DRAW Target, Source;
    PW32K_DC TargetDc, SourceDc;
    BOOL Result;

    UNREFERENCED_PARAMETER(BackColor);
    if (SourceHandle == NULL)
        return FALSE;
    if (Points == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForRead(Points, sizeof(Captured), sizeof(ULONG));
        RtlCopyMemory(Captured, Points, sizeof(Captured));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastError(ERROR_NOACCESS);
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    if (MaskHandle != NULL)
    {
        Mask = W32kReferenceMask(MaskHandle);
        if (Mask == NULL)
        {
            W32kSetLastError(ERROR_INVALID_HANDLE);
            return FALSE;
        }
    }

    W32kMergeFramesUnder(TargetHandle, NULL);
    W32kBeginCapture(&Capture, SourceHandle);
    if (!W32kLockDcPair(TargetHandle, SourceHandle, &TargetDc, &SourceDc))
    {
        if (Mask != NULL)
            W32kDereferenceGdiObject(Mask);
        W32kEndCapture(&Capture);
        return FALSE;
    }
    if (!W32kDrawBegin(TargetDc, &Target, NULL))
    {
        Result = TRUE;
    }
    else
    {
        if (W32kDrawBeginCapture(&Capture, SourceDc, &Source))
        {
            Result = W32kPlgBltLocked(&Target, &Source, Captured, SourceX, SourceY, Width, Height,
                                      Mask != NULL ? &Mask->Surface.SurfObj : NULL, MaskX, MaskY);
            W32kDrawEnd(&Source);
        }
        else
        {
            Result = FALSE;
        }
        W32kDrawEnd(&Target);
    }
    W32kUnlockDcPair(TargetDc, SourceDc);
    if (Mask != NULL)
        W32kDereferenceGdiObject(Mask);
    W32kEndCapture(&Capture);
    return Result;
}
