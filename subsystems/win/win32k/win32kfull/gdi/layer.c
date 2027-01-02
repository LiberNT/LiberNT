/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The picture UpdateLayeredWindow gives a redirected window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "draw.h"

/* The part of Area the source covers; Offset is what turns a target coordinate into a source coordinate */
static
BOOLEAN
W32kClipLayerAxis(
    _Inout_ PLONG First,
    _Inout_ PLONG Last,
    _In_ LONGLONG Offset,
    _In_ LONG TargetSize,
    _In_ LONG SourceSize)
{
    LONGLONG Low = max(max((LONGLONG)*First, 0), -Offset);
    LONGLONG High = min(min((LONGLONG)*Last, (LONGLONG)TargetSize), (LONGLONG)SourceSize - Offset);

    if (Low >= High)
        return FALSE;
    ASSERT(Low >= 0 && High <= TargetSize);
    ASSERT(Low + Offset >= 0 && High + Offset <= SourceSize);
    *First = (LONG)Low;
    *Last = (LONG)High;
    return TRUE;
}

/* The pixels are replaced with their alpha and not blended: the compositor blends them. Rect is in window coordinates, SourcePoint is what lands on the top left corner of the window */
static
BOOLEAN
W32kDrawLayer(
    _Inout_ PW32K_SURFACE Surface,
    _In_ const RECT *Rect,
    _In_ HDC SourceHandle,
    _In_ POINT SourcePoint)
{
    W32K_CAPTURE Capture;
    W32K_DRAW Target, Source;
    BOOLEAN Result = FALSE;
    LONGLONG OffsetX, OffsetY;
    W32K_XLATE Xlate;
    POINTL From;
    PW32K_DC Dc;
    RECTL Area;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());
    ASSERT(Surface->SurfObj.iBitmapFormat == BMF_32BPP);

    W32kBeginCapture(&Capture, SourceHandle);
    Dc = W32kLockDc(SourceHandle);
    if (Dc == NULL)
    {
        W32kEndCapture(&Capture);
        return FALSE;
    }
    if (W32kDrawBeginCapture(&Capture, Dc, &Source))
    {
        W32kDrawBeginSurface(Surface, &Target);
        W32kDrawLogicalToSurface(&Source, &SourcePoint, 1);
        OffsetX = SourcePoint.x;
        OffsetY = SourcePoint.y;
        Area.left = Rect->left;
        Area.top = Rect->top;
        Area.right = Rect->right;
        Area.bottom = Rect->bottom;
        Result = TRUE;
        if (W32kClipLayerAxis(&Area.left, &Area.right, OffsetX, Surface->SurfObj.sizlBitmap.cx,
                              Source.Surface->sizlBitmap.cx) &&
            W32kClipLayerAxis(&Area.top, &Area.bottom, OffsetY, Surface->SurfObj.sizlBitmap.cy,
                              Source.Surface->sizlBitmap.cy))
        {
            From.x = (LONG)(Area.left + OffsetX);
            From.y = (LONG)(Area.top + OffsetY);
            W32kDrawInitXlate(&Target, &Source, &Xlate);
            Result = W32kEngSurfaceBitBlt(Target.Surface, Source.Surface, NULL, NULL, &Xlate.XlateObj, &Area, &From,
                                          NULL, NULL, NULL, 0xCCCC) != FALSE;
            if (Result)
                Target.Drawn = Area;
        }
        W32kDrawEnd(&Target);
        W32kDrawEnd(&Source);
    }
    W32kUnlockDc(Dc);
    W32kEndCapture(&Capture);
    return Result;
}

/* Takes over the reference to the surface */
BOOL
W32kUpdateLayerPicture(
    _In_ PVOID Surface,
    _In_ const RECT *Rect,
    _In_ HDC SourceDc,
    _In_ POINT SourcePoint)
{
    BOOL Result = W32kDrawLayer(Surface, Rect, SourceDc, SourcePoint);

    W32kDereferenceGdiObject(Surface);
    return Result;
}
