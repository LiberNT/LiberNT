/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS Win32k subsystem
 * PURPOSE:          GDI stretch blt functions
 * FILE:             win32ss/gdi/eng/stretchblt.c
 * PROGRAMERS:       Jason Filby
 *                   Doug Lyons
 */

#include <win32k.h>

#define NDEBUG
#include <debug.h>

/***************************************************************************************************************************
  We want to receive and send the flip state along to existing functions without changing their parameter lists.
  So a way that we can do this is to use the DestRect to carry this information along with it.
  Since there are four values, we can use their relative positions (coordinates) to indicate the four flip conditions.
  if delta-x == 0 then there can be no Left-to-Right flip. If delta-y == 0 there can be no Top-to-Bottom flip.
  So we can set the four flip conditions based on BOOLEAN flags as follows:

  We will use internal bits bTopToBottom and bLeftToRight as follows:

  !bTopToBottom && !bLeftToRight means no flips      therefore left < right and top < bottom (normal well-formed rectangle)
  bTopToBottom means there is a Top-To-Bottom flip   therefore left < right and top > bottom
  bLeftToRight means there is a Left-To-Right flip   therefore left > right and top < bottom
  bLeftToRight && bTopToBottom means both flips      therefore left > right and top > bottom
****************************************************************************************************************************/

typedef BOOLEAN (APIENTRY *PSTRETCHRECTFUNC)(SURFOBJ* OutputObj,
                                            SURFOBJ* InputObj,
                                            SURFOBJ* Mask,
                                            XLATEOBJ* ColorTranslation,
                                            RECTL* OutputRect,
                                            RECTL* InputRect,
                                            POINTL* MaskOrigin,
                                            BRUSHOBJ* pbo,
                                            POINTL* BrushOrigin,
                                            ULONG Mode,
                                            ROP4 Rop4,
                                            const RECTL* ClipRect,
                                            BOOLEAN bStraightNearOne);

static BOOLEAN APIENTRY
CallDibStretchBlt(SURFOBJ* psoDest,
                  SURFOBJ* psoSource,
                  SURFOBJ* Mask,
                  XLATEOBJ* ColorTranslation,
                  RECTL* OutputRect,
                  RECTL* InputRect,
                  POINTL* MaskOrigin,
                  BRUSHOBJ* pbo,
                  POINTL* BrushOrigin,
                  ULONG Mode,
                  ROP4 Rop4,
                  const RECTL* ClipRect,
                  BOOLEAN bStraightNearOne)
{
    POINTL RealBrushOrigin;
    SURFOBJ* psoPattern;
    BOOL bResult;

    DPRINT("Entering CallDibStretchBlt: psoSource cx/cy (%d/%d), psoDest cx/cy (%d/%d) OutputRect: (%d,%d)-(%d,%d)\n",
           psoSource->sizlBitmap.cx, psoSource->sizlBitmap.cy,
           psoDest->sizlBitmap.cx, psoDest->sizlBitmap.cy,
           OutputRect->left, OutputRect->top, OutputRect->right, OutputRect->bottom);

    if (BrushOrigin == NULL)
    {
        RealBrushOrigin.x = RealBrushOrigin.y = 0;
    }
    else
    {
        RealBrushOrigin = *BrushOrigin;
    }

    /* Pattern brush */
    if (ROP4_USES_PATTERN(Rop4) && pbo && pbo->iSolidColor == 0xFFFFFFFF)
    {
        psoPattern = BRUSHOBJ_psoPattern(pbo);

        if (!psoPattern) return FALSE;
    }
    else
    {
        psoPattern = NULL;
    }

    bResult = DibFunctionsForBitmapFormat[psoDest->iBitmapFormat].DIB_StretchBlt(psoDest, psoSource, Mask, psoPattern, OutputRect, InputRect, MaskOrigin, pbo, &RealBrushOrigin, ColorTranslation, Mode, Rop4, ClipRect, bStraightNearOne);

    return bResult;
}



/* Source span [*plFirst, *plLast), relative to the input, that the AND/OR stretch modes combine into
   cell k, and the pixel *plSample it samples; a cell is drawn only when that pixel is inside the surface.
   A shrinking StretchBlt axis takes the samples after the previous cell up to its own sample, counted
   from the far edge when mirrored; StretchDIBits splits the span evenly. An axis that does not shrink
   keeps one pixel per cell and returns FALSE, leaving its mirroring to the stretch. */
static BOOLEAN
IntStretchCombineSpan(LONG k, LONG cIn, LONG cT, BOOLEAN bMirror, BOOL bFullSource,
                      LONG *plFirst, LONG *plLast, LONG *plSample)
{
    LONG kk;

    ASSERT(k >= 0 && k < cT && cT <= cIn);
    if (cT == cIn && !bFullSource)
    {
        *plFirst = k;
        *plLast = k + 1;
        *plSample = k;
        return FALSE;
    }
    *plSample = DIB_StretchSample(k, cIn, cT, bMirror, !bFullSource);
    if (bFullSource)
    {
        kk = bMirror ? (cT - 1 - k) : k;
        *plFirst = (kk * cIn) / cT;
        *plLast = ((kk + 1) * cIn) / cT;
        if (*plLast <= *plFirst)
            *plLast = *plFirst + 1;
        return TRUE;
    }
    if (bMirror)
    {
        *plFirst = DIB_StretchSample(k, cIn, cT, TRUE, TRUE);
        *plLast = k ? DIB_StretchSample(k - 1, cIn, cT, TRUE, TRUE) : cIn;
    }
    else
    {
        *plFirst = k ? DIB_StretchSample(k - 1, cIn, cT, FALSE, TRUE) + 1 : 0;
        *plLast = DIB_StretchSample(k, cIn, cT, FALSE, TRUE) + 1;
    }
    ASSERT(*plFirst < *plLast);
    return TRUE;
}

/*
 * @implemented
 */
static BOOL
APIENTRY
EngStretchBltROPInternal(
    IN SURFOBJ  *psoDest,
    IN SURFOBJ  *psoSource,
    IN SURFOBJ  *Mask,
    IN CLIPOBJ  *ClipRegion,
    IN XLATEOBJ  *ColorTranslation,
    IN COLORADJUSTMENT  *pca,
    IN POINTL  *BrushOrigin,
    IN RECTL  *prclDest,
    IN RECTL  *prclSrc,
    IN POINTL  *MaskOrigin,
    IN ULONG  Mode,
    IN BRUSHOBJ *pbo,
    IN ROP4 Rop4,
    IN BOOL bFullSource)
{
    RECTL              InputRect;
    RECTL              OutputRect;
    POINTL             Translate;
    INTENG_ENTER_LEAVE EnterLeaveSource;
    INTENG_ENTER_LEAVE EnterLeaveDest;
    SURFOBJ*           psoInput;
    SURFOBJ*           psoOutput;
    PSTRETCHRECTFUNC   BltRectFunc;
    BOOLEAN            Ret = TRUE;
    POINTL             AdjustedBrushOrigin;
    BOOL               UsesSource = ROP4_USES_SOURCE(Rop4);
    HBITMAP            hbmCombined = NULL;
    SURFOBJ*           psoCombined = NULL;
    HBITMAP            hbmEmptyCells = NULL;
    SURFOBJ*           psoEmptyCells = NULL;

    BYTE               clippingType;
    RECTL              ClipRect;
    RECT_ENUM          RectEnum;
    BOOL               EnumMore;
    ULONG              Direction;
    RECTL              CombinedRect;
    RECTL              FullOutputRect, FullInputRect, Output, Input;
    unsigned           i;


    LONG cxSrc, cySrc, cxDest, cyDest;
    BOOLEAN bLeftToRight, bTopToBottom;
    LONG lTmp;

    DPRINT("Entering EngStretchBltROP: prclSrc: (%d/%d)-(%d/%d) prclDest: (%d,%d)-(%d,%d)\n",
           prclSrc->left, prclSrc->top, prclSrc->right, prclSrc->bottom,
           prclDest->left, prclDest->top, prclDest->right, prclDest->bottom);

    cxSrc = prclSrc->right - prclSrc->left;
    cySrc = prclSrc->bottom - prclSrc->top;
    cxDest = prclDest->right - prclDest->left;
    cyDest = prclDest->bottom - prclDest->top;

    /* Here we do the tests and set our conditions */
    if (((cxSrc < 0) && (cxDest < 0)) || ((cxSrc >= 0) && (cxDest >= 0)))
        bLeftToRight = FALSE;
    else
        bLeftToRight = TRUE;

    if (((cySrc < 0) && (cyDest < 0)) || ((cySrc >= 0) && (cyDest >= 0)))
        bTopToBottom = FALSE;
    else
        bTopToBottom = TRUE;

    /* Make Well Ordered to start */
    OutputRect = *prclDest;
    RECTL_vMakeWellOrdered(&OutputRect);
    *prclDest = OutputRect;

    if (Rop4 == ROP4_NOOP)
    {
        /* Copy destination onto itself: nop */
        return TRUE;
    }


    /* Determine clipping type */
    if (ClipRegion == (CLIPOBJ *) NULL)
    {
        clippingType = DC_TRIVIAL;
    }
    else
    {
        clippingType = ClipRegion->iDComplexity;
    }

    OutputRect = *prclDest;
    if (OutputRect.right < OutputRect.left)
    {
        OutputRect.left = prclDest->right;
        OutputRect.right = prclDest->left;
    }
    if (OutputRect.bottom < OutputRect.top)
    {
        OutputRect.top = prclDest->bottom;
        OutputRect.bottom = prclDest->top;
    }

    if (UsesSource)
    {
        if (NULL == prclSrc)
        {
            return FALSE;
        }
        InputRect = *prclSrc;

        if (! IntEngEnter(&EnterLeaveSource, psoSource, &InputRect, TRUE,
                          &Translate, &psoInput))
        {
            return FALSE;
        }

        InputRect.left += Translate.x;
        InputRect.right += Translate.x;
        InputRect.top += Translate.y;
        InputRect.bottom += Translate.y;

        /* For the AND/OR stretch modes a shrink must combine all covered
           source pixels instead of point-sampling them. Pre-combine into a
           temporary bitmap and continue with that as the source. */
        if (((Mode == BLACKONWHITE) || (Mode == WHITEONBLACK)) &&
            (psoInput != NULL) &&
            (cxSrc > 0) && (cySrc > 0) && (cxDest != 0) && (cyDest != 0) &&
            ((cxSrc > abs(cxDest)) || (cySrc > abs(cyDest))))
        {
            LONG cxIn = InputRect.right - InputRect.left;
            LONG cyIn = InputRect.bottom - InputRect.top;
            LONG cxT = min(cxIn, abs(cxDest));
            LONG cyT = min(cyIn, abs(cyDest));

            if ((cxT > 0) && (cyT > 0) && (cxIn > 0) && (cyIn > 0))
            {
                SIZEL sizl;
                sizl.cx = cxT;
                sizl.cy = cyT;
                hbmCombined = (HBITMAP)EngCreateBitmap(sizl, 0,
                                                       psoInput->iBitmapFormat,
                                                       BMF_TOPDOWN, NULL);
                if (hbmCombined)
                    psoCombined = EngLockSurface((HSURF)hbmCombined);

                if (psoCombined)
                {
                    PFN_DIB_GetPixel fnGet =
                        DibFunctionsForBitmapFormat[psoInput->iBitmapFormat].DIB_GetPixel;
                    PFN_DIB_PutPixel fnPut =
                        DibFunctionsForBitmapFormat[psoCombined->iBitmapFormat].DIB_PutPixel;
                    LONG x, y, sx, sy, sx0, sx1, sy0, sy1, sxs, sys;
                    BOOLEAN bBakedX = FALSE, bBakedY = FALSE;
                    ULONG ulAcc;

                    for (y = 0; y < cyT; y++)
                    {
                        bBakedY = IntStretchCombineSpan(y, cyIn, cyT, bTopToBottom, bFullSource, &sy0, &sy1, &sys);
                        sys += InputRect.top;
                        for (x = 0; x < cxT; x++)
                        {
                            bBakedX = IntStretchCombineSpan(x, cxIn, cxT, bLeftToRight, bFullSource, &sx0, &sx1, &sxs);
                            sxs += InputRect.left;

                            ulAcc = (Mode == BLACKONWHITE) ? ~0ul : 0ul;
                            for (sy = InputRect.top + sy0; sy < InputRect.top + sy1; sy++)
                            {
                                if (sy < 0 || sy >= psoInput->sizlBitmap.cy)
                                    continue;
                                for (sx = InputRect.left + sx0; sx < InputRect.left + sx1; sx++)
                                {
                                    if (sx < 0 || sx >= psoInput->sizlBitmap.cx)
                                        continue;
                                    if (Mode == BLACKONWHITE)
                                        ulAcc &= fnGet(psoInput, sx, sy);
                                    else
                                        ulAcc |= fnGet(psoInput, sx, sy);
                                }
                            }
                            fnPut(psoCombined, x, y, ulAcc);

                            /* A cell whose sample lies outside the surface is not drawn */
                            if (Mask == NULL &&
                                (sxs < 0 || sxs >= psoInput->sizlBitmap.cx || sys < 0 || sys >= psoInput->sizlBitmap.cy))
                            {
                                if (!psoEmptyCells)
                                {
                                    hbmEmptyCells = (HBITMAP)EngCreateBitmap(sizl, 0, BMF_1BPP, BMF_TOPDOWN, NULL);
                                    if (hbmEmptyCells)
                                        psoEmptyCells = EngLockSurface((HSURF)hbmEmptyCells);
                                    if (psoEmptyCells)
                                        RtlZeroMemory(psoEmptyCells->pvBits, psoEmptyCells->cjBits);
                                }
                                if (psoEmptyCells)
                                    DIB_1BPP_PutPixel(psoEmptyCells, x, y, 1);
                            }
                        }
                    }

                    /* Continue the operation with the combined bitmap; a combined axis is already in destination order */
                    psoInput = psoCombined;
                    if (psoEmptyCells)
                        Mask = psoEmptyCells;
                    InputRect.left = 0;
                    InputRect.top = 0;
                    InputRect.right = cxT;
                    InputRect.bottom = cyT;
                    if (bBakedX)
                        bLeftToRight = FALSE;
                    if (bBakedY)
                        bTopToBottom = FALSE;
                }
                else if (hbmCombined)
                {
                    EngDeleteSurface((HSURF)hbmCombined);
                    hbmCombined = NULL;
                }
            }
        }
    }
    else
    {
        InputRect.left = 0;
        InputRect.right = OutputRect.right - OutputRect.left;
        InputRect.top = 0;
        InputRect.bottom = OutputRect.bottom - OutputRect.top;
        psoInput = NULL;
    }

    /* The DIB stretch samples the whole rectangles and only draws the clipped pixels */
    FullOutputRect = OutputRect;
    FullInputRect = InputRect;
    OutputRect.left = max(OutputRect.left, 0);
    OutputRect.right = min(OutputRect.right, psoDest->sizlBitmap.cx);
    OutputRect.top = max(OutputRect.top, 0);
    OutputRect.bottom = min(OutputRect.bottom, psoDest->sizlBitmap.cy);
    if (NULL != ClipRegion)
    {
        OutputRect.left = max(OutputRect.left, ClipRegion->rclBounds.left);
        OutputRect.right = min(OutputRect.right, ClipRegion->rclBounds.right);
        OutputRect.top = max(OutputRect.top, ClipRegion->rclBounds.top);
        OutputRect.bottom = min(OutputRect.bottom, ClipRegion->rclBounds.bottom);
    }

    /* Check for degenerate case: if height or width of OutputRect is 0 pixels there's
       nothing to do */
    if (OutputRect.right <= OutputRect.left || OutputRect.bottom <= OutputRect.top)
    {
        if (psoCombined) EngUnlockSurface(psoCombined);
        if (hbmCombined) EngDeleteSurface((HSURF)hbmCombined);
        if (psoEmptyCells) EngUnlockSurface(psoEmptyCells);
        if (hbmEmptyCells) EngDeleteSurface((HSURF)hbmEmptyCells);
        if (UsesSource)
        {
            IntEngLeave(&EnterLeaveSource);
        }
        return TRUE;
    }

    if (! IntEngEnter(&EnterLeaveDest, psoDest, &OutputRect, FALSE, &Translate, &psoOutput))
    {
        if (psoCombined) EngUnlockSurface(psoCombined);
        if (hbmCombined) EngDeleteSurface((HSURF)hbmCombined);
        if (psoEmptyCells) EngUnlockSurface(psoEmptyCells);
        if (hbmEmptyCells) EngDeleteSurface((HSURF)hbmEmptyCells);
        if (UsesSource)
        {
            IntEngLeave(&EnterLeaveSource);
        }
        return FALSE;
    }

    OutputRect.left += Translate.x;
    OutputRect.right += Translate.x;
    OutputRect.top += Translate.y;
    OutputRect.bottom += Translate.y;
    FullOutputRect.left += Translate.x;
    FullOutputRect.right += Translate.x;
    FullOutputRect.top += Translate.y;
    FullOutputRect.bottom += Translate.y;

    if (BrushOrigin)
    {
        AdjustedBrushOrigin.x = BrushOrigin->x + Translate.x;
        AdjustedBrushOrigin.y = BrushOrigin->y + Translate.y;
    }
    else
    {
        AdjustedBrushOrigin = Translate;
    }

    BltRectFunc = CallDibStretchBlt;

    /* The DIB stretch takes a flipped destination as a reversed rectangle */
    if (bLeftToRight)
    {
        lTmp = FullOutputRect.left;
        FullOutputRect.left = FullOutputRect.right;
        FullOutputRect.right = lTmp;
    }
    if (bTopToBottom)
    {
        lTmp = FullOutputRect.top;
        FullOutputRect.top = FullOutputRect.bottom;
        FullOutputRect.bottom = lTmp;
    }

    DPRINT("bLeftToRight is '%d' and bTopToBottom is '%d'.\n", bLeftToRight, bTopToBottom);

    switch (clippingType)
    {
        case DC_TRIVIAL:
            Output = FullOutputRect;
            Input = FullInputRect;
            Ret = (*BltRectFunc)(psoOutput, psoInput, Mask,
                         ColorTranslation, &Output, &Input, MaskOrigin,
                         pbo, &AdjustedBrushOrigin, Mode, Rop4, &OutputRect, !bFullSource);
            break;
        case DC_RECT:
            // Clip the blt to the clip rectangle
            ClipRect.left = ClipRegion->rclBounds.left + Translate.x;
            ClipRect.right = ClipRegion->rclBounds.right + Translate.x;
            ClipRect.top = ClipRegion->rclBounds.top + Translate.y;
            ClipRect.bottom = ClipRegion->rclBounds.bottom + Translate.y;
            if (RECTL_bIntersectRect(&CombinedRect, &OutputRect, &ClipRect))
            {
                Output = FullOutputRect;
                Input = FullInputRect;
                Ret = (*BltRectFunc)(psoOutput, psoInput, Mask,
                           ColorTranslation,
                           &Output,
                           &Input,
                           MaskOrigin,
                           pbo,
                           &AdjustedBrushOrigin,
                           Mode,
                           Rop4,
                           &CombinedRect,
                           !bFullSource);
            }
            break;
        case DC_COMPLEX:
            if (psoOutput == psoInput)
            {
                if (OutputRect.top < InputRect.top)
                {
                    Direction = OutputRect.left < InputRect.left ?
                                CD_RIGHTDOWN : CD_LEFTDOWN;
                }
                else
                {
                    Direction = OutputRect.left < InputRect.left ?
                                CD_RIGHTUP : CD_LEFTUP;
                }
            }
            else
            {
                Direction = CD_ANY;
            }
            CLIPOBJ_cEnumStart(ClipRegion, FALSE, CT_RECTANGLES, Direction, 0);
            do
            {
                EnumMore = CLIPOBJ_bEnum(ClipRegion,(ULONG) sizeof(RectEnum),
                                         (PVOID) &RectEnum);
                for (i = 0; i < RectEnum.c; i++)
                {
                    ClipRect.left = RectEnum.arcl[i].left + Translate.x;
                    ClipRect.right = RectEnum.arcl[i].right + Translate.x;
                    ClipRect.top = RectEnum.arcl[i].top + Translate.y;
                    ClipRect.bottom = RectEnum.arcl[i].bottom + Translate.y;
                    if (RECTL_bIntersectRect(&CombinedRect, &OutputRect, &ClipRect))
                    {
                        Output = FullOutputRect;
                        Input = FullInputRect;
                        Ret = (*BltRectFunc)(psoOutput, psoInput, Mask,
                                   ColorTranslation,
                                   &Output,
                                   &Input,
                                   MaskOrigin,
                                   pbo,
                                   &AdjustedBrushOrigin,
                                   Mode,
                                   Rop4,
                                   &CombinedRect,
                                   !bFullSource);
                    }
                }
            }
            while (EnumMore);
            break;
    }

    IntEngLeave(&EnterLeaveDest);
    if (psoCombined) EngUnlockSurface(psoCombined);
    if (hbmCombined) EngDeleteSurface((HSURF)hbmCombined);
    if (psoEmptyCells) EngUnlockSurface(psoEmptyCells);
    if (hbmEmptyCells) EngDeleteSurface((HSURF)hbmEmptyCells);
    if (UsesSource)
    {
        IntEngLeave(&EnterLeaveSource);
    }

    return Ret;
}

BOOL
APIENTRY
EngStretchBltROP(
    IN SURFOBJ  *psoDest,
    IN SURFOBJ  *psoSource,
    IN SURFOBJ  *Mask,
    IN CLIPOBJ  *ClipRegion,
    IN XLATEOBJ  *ColorTranslation,
    IN COLORADJUSTMENT  *pca,
    IN POINTL  *BrushOrigin,
    IN RECTL  *prclDest,
    IN RECTL  *prclSrc,
    IN POINTL  *MaskOrigin,
    IN ULONG  Mode,
    IN BRUSHOBJ *pbo,
    IN ROP4 Rop4)
{
    return EngStretchBltROPInternal(psoDest,
                                    psoSource,
                                    Mask,
                                    ClipRegion,
                                    ColorTranslation,
                                    pca,
                                    BrushOrigin,
                                    prclDest,
                                    prclSrc,
                                    MaskOrigin,
                                    Mode,
                                    pbo,
                                    Rop4,
                                    FALSE);
}

/*
 * @implemented
 */
BOOL
APIENTRY
EngStretchBlt(
    IN SURFOBJ  *psoDest,
    IN SURFOBJ  *psoSource,
    IN SURFOBJ  *Mask,
    IN CLIPOBJ  *ClipRegion,
    IN XLATEOBJ  *ColorTranslation,
    IN COLORADJUSTMENT  *pca,
    IN POINTL  *BrushOrigin,
    IN RECTL  *prclDest,
    IN RECTL  *prclSrc,
    IN POINTL  *MaskOrigin,
    IN ULONG  Mode)
{
    return EngStretchBltROP(
        psoDest,
        psoSource,
        Mask,
        ClipRegion,
        ColorTranslation,
        pca,
        BrushOrigin,
        prclDest,
        prclSrc,
        MaskOrigin,
        Mode,
        NULL,
        ROP4_FROM_INDEX(R3_OPINDEX_SRCCOPY));
}

BOOL APIENTRY
IntEngStretchBlt(SURFOBJ *psoDest,
                 SURFOBJ *psoSource,
                 SURFOBJ *MaskSurf,
                 CLIPOBJ *ClipRegion,
                 XLATEOBJ *ColorTranslation,
                 COLORADJUSTMENT *pca,
                 RECTL *DestRect,
                 RECTL *SourceRect,
                 POINTL *pMaskOrigin,
                 BRUSHOBJ *pbo,
                 POINTL *BrushOrigin,
                 ULONG Mode,
                 DWORD Rop4,
                 BOOL bFullSource)
{
    BOOLEAN ret;
    POINTL MaskOrigin = {0, 0};
    SURFACE *psurfDest;
    //SURFACE *psurfSource = NULL;
    RECTL InputClippedRect;
    RECTL InputRect, InputRectFull;
    RECTL OutputRect;
    BOOL UsesSource = ROP4_USES_SOURCE(Rop4);
    LONG InputClWidth, InputClHeight, InputWidth, InputHeight;
    LONG lTmp, cxSrc, cySrc, cxDest, cyDest;
    BOOLEAN bTopToBottom, bLeftToRight;
    RECTL rclBounds;

    DPRINT("Source cx/cy (%d/%d) and Destination cx/cy (%d/%d).\n",
            psoSource->sizlBitmap.cx, psoSource->sizlBitmap.cy, psoDest->sizlBitmap.cx, psoDest->sizlBitmap.cy);

    DPRINT("Source lDelta is '%d' and Destination lDelta is '%d'.\n",
            psoSource->lDelta, psoDest->lDelta);

    ASSERT(psoDest);
    //ASSERT(psoSource); // FIXME!
    ASSERT(DestRect);
    ASSERT(SourceRect);
    //ASSERT(!RECTL_bIsEmptyRect(SourceRect)); // FIXME!

    /* If no clip object is given, use trivial one */
    if (!ClipRegion)
    {
        DPRINT("Using trivial clip region.\n");
        ClipRegion = (CLIPOBJ *)&gxcoTrivial;
    }
    else
    {
        DPRINT("ClipRegion->rclBounds is (%d,%d)-(%d,%d).\n",
           ClipRegion->rclBounds.left, ClipRegion->rclBounds.top,
           ClipRegion->rclBounds.right, ClipRegion->rclBounds.bottom);
    }

    psurfDest = CONTAINING_RECORD(psoDest, SURFACE, SurfObj);

    /* Sanity check */
    ASSERT(IS_VALID_ROP4(Rop4));

    cxSrc = SourceRect->right - SourceRect->left;
    cySrc = SourceRect->bottom - SourceRect->top;
    cxDest = DestRect->right - DestRect->left;
    cyDest = DestRect->bottom - DestRect->top;

    /* A reversed rectangle mirrors its axis; both rectangles cover [min, max) */
    bLeftToRight = (cxSrc < 0) != (cxDest < 0);
    bTopToBottom = (cySrc < 0) != (cyDest < 0);
    RECTL_vMakeWellOrdered(DestRect);
    RECTL_vMakeWellOrdered(SourceRect);
    OutputRect = *DestRect;

    DPRINT("bTopToBottom is '%d' and bLeftToRight is '%d'.\n", bTopToBottom, bLeftToRight);

    /* Unmirrored equal-size copies are plain blits */
    if (!bLeftToRight && !bTopToBottom &&
        (DestRect->right - DestRect->left) == (SourceRect->right - SourceRect->left) &&
        (DestRect->bottom - DestRect->top) == (SourceRect->bottom - SourceRect->top))
    {
        return IntEngBitBlt(psoDest,
                            psoSource,
                            MaskSurf,
                            ClipRegion,
                            ColorTranslation,
                            DestRect,
                            (PPOINTL)SourceRect,
                            pMaskOrigin,
                            pbo,
                            BrushOrigin,
                            Rop4);
    }

    DPRINT("SourceRect: (%d,%d)-(%d,%d) and DestRect: (%d,%d)-(%d,%d)\n",
                SourceRect->left, SourceRect->top, SourceRect->right, SourceRect->bottom,
                DestRect->left, DestRect->top, DestRect->right, DestRect->bottom);

    InputClippedRect = *DestRect;
    if (InputClippedRect.right < InputClippedRect.left)
    {
        InputClippedRect.left = DestRect->right;
        InputClippedRect.right = DestRect->left;
    }
    if (InputClippedRect.bottom < InputClippedRect.top)
    {
        InputClippedRect.top = DestRect->bottom;
        InputClippedRect.bottom = DestRect->top;
    }

    if (UsesSource && NULL == psoSource)
    {
        DPRINT("Returning FALSE.\n");
        return FALSE;
    }
    InputRect = *SourceRect;
    InputRectFull = InputRect;

    if (InputRect.right < InputRect.left ||
            InputRect.bottom < InputRect.top)
    {
        DPRINT("Returning TRUE.\n");
        /* Everything clipped away, nothing to do */
        return TRUE;
    }

    DPRINT("InputRect: (%d,%d)-(%d,%d) and InputClippedRect: (%d,%d)-(%d,%d)\n",
        InputRect.left, InputRect.top, InputRect.right, InputRect.bottom,
        InputClippedRect.left, InputClippedRect.top, InputClippedRect.right, InputClippedRect.bottom);

    rclBounds.left = 0;
    rclBounds.top = 0;
    rclBounds.right = psoDest->sizlBitmap.cx;
    rclBounds.bottom = psoDest->sizlBitmap.cy;
    if (ClipRegion->iDComplexity != DC_TRIVIAL &&
        !RECTL_bIntersectRect(&rclBounds, &rclBounds, &ClipRegion->rclBounds))
    {
        DPRINT("Returning TRUE.\n");
        return TRUE;
    }

    {
        if (!RECTL_bIntersectRect(&OutputRect, &InputClippedRect, &rclBounds))
        {
            DPRINT("Returning TRUE.\n");
            return TRUE;
        }

        DPRINT("InputClippedRect: (%d,%d)-(%d,%d) and OutputRect: (%d,%d)-(%d,%d)\n",
               InputClippedRect.left, InputClippedRect.top, InputClippedRect.right, InputClippedRect.bottom,
               OutputRect.left, OutputRect.top, OutputRect.right, OutputRect.bottom);

        /* Update source rect */
        InputClWidth = InputClippedRect.right - InputClippedRect.left;
        InputClHeight = InputClippedRect.bottom - InputClippedRect.top;
        InputWidth = InputRect.right - InputRect.left;
        InputHeight = InputRect.bottom - InputRect.top;

        if (bLeftToRight)
        {
            InputRect.right -= (InputWidth * (OutputRect.left - InputClippedRect.left)) / InputClWidth;
            InputRect.left += (InputWidth * (InputClippedRect.right - OutputRect.right)) / InputClWidth;
        }
        else
        {
            InputRect.left += (InputWidth * (OutputRect.left - InputClippedRect.left)) / InputClWidth;
            InputRect.right -= (InputWidth * (InputClippedRect.right - OutputRect.right)) / InputClWidth;
        }

        if (bTopToBottom)
        {
            InputRect.bottom -= (InputHeight * (OutputRect.top - InputClippedRect.top)) / InputClHeight;
            InputRect.top += (InputHeight * (InputClippedRect.bottom - OutputRect.bottom)) / InputClHeight;
        }
        else
        {
            InputRect.top += (InputHeight * (OutputRect.top - InputClippedRect.top)) / InputClHeight;
            InputRect.bottom -= (InputHeight * (InputClippedRect.bottom - OutputRect.bottom)) / InputClHeight;
        }
    }


    DPRINT("InputRect: (%d,%d)-(%d,%d) and OutputRect: (%d,%d)-(%d,%d)\n",
           InputRect.left, InputRect.top, InputRect.right, InputRect.bottom,
           OutputRect.left, OutputRect.top, OutputRect.right, OutputRect.bottom);

    if (pMaskOrigin != NULL)
    {
        MaskOrigin.x = pMaskOrigin->x;
        MaskOrigin.y = pMaskOrigin->y;
    }

    /* No success yet */
    ret = FALSE;

    if (UsesSource)
    {
        //psurfSource = CONTAINING_RECORD(psoSource, SURFACE, SurfObj);
    }

    /* Call the driver's DrvStretchBlt if available */
    if (psurfDest->flags & HOOK_STRETCHBLTROP)
    {
        DPRINT("About to call GDIDEVFUNCS(psoDest).StretchBltROP.\n");
        /* Drv->StretchBltROP (look at http://www.osronline.com/ddkx/graphics/ddifncs_0z3b.htm ) */
        ret = GDIDEVFUNCS(psoDest).StretchBltROP(psoDest,
                                                 psoSource,
                                                 MaskSurf,
                                                 ClipRegion,
                                                 ColorTranslation,
                                                 pca,
                                                 BrushOrigin,
                                                 &OutputRect,
                                                 &InputRect,
                                                 &MaskOrigin,
                                                 Mode,
                                                 pbo,
                                                 Rop4);
    }
    else if (UsesSource && psoSource &&
             (CONTAINING_RECORD(psoSource, SURFACE, SurfObj)->flags & HOOK_STRETCHBLTROP))
    {
        ret = GDIDEVFUNCS(psoSource).StretchBltROP(psoDest,
                                                   psoSource,
                                                   MaskSurf,
                                                   ClipRegion,
                                                   ColorTranslation,
                                                   pca,
                                                   BrushOrigin,
                                                   &OutputRect,
                                                   &InputRect,
                                                   &MaskOrigin,
                                                   Mode,
                                                   pbo,
                                                   Rop4);
    }

    if (! ret)
    {
        /* The engine samples the whole rectangles and clips the output itself */
        OutputRect = InputClippedRect;
        InputRect = InputRectFull;

        /* set OutputRect to follow flip */
        if (bLeftToRight)
        {
            lTmp = OutputRect.left;
            OutputRect.left = OutputRect.right;
            OutputRect.right = lTmp;
        }

        if (bTopToBottom)
        {
            lTmp = OutputRect.top;
            OutputRect.top = OutputRect.bottom;
            OutputRect.bottom = lTmp;
        }

        DPRINT("Calling EngStretchBltROP: InputRect: (%d,%d)-(%d,%d) and OutputRect: (%d,%d)-(%d,%d)\n",
               InputRect.left, InputRect.top, InputRect.right, InputRect.bottom,
               OutputRect.left, OutputRect.top, OutputRect.right, OutputRect.bottom);

        ret = EngStretchBltROPInternal(psoDest,
                                       psoSource,
                                       MaskSurf,
                                       ClipRegion,
                                       ColorTranslation,
                                       pca,
                                       BrushOrigin,
                                       &OutputRect,
                                       &InputRect,
                                       &MaskOrigin,
                                       Mode,
                                       pbo,
                                       Rop4,
                                       bFullSource);
    }

    return ret;
}

BOOL
APIENTRY
NtGdiEngStretchBlt(
    IN SURFOBJ  *psoDest,
    IN SURFOBJ  *psoSource,
    IN SURFOBJ  *Mask,
    IN CLIPOBJ  *ClipRegion,
    IN XLATEOBJ  *ColorTranslation,
    IN COLORADJUSTMENT  *pca,
    IN POINTL  *BrushOrigin,
    IN RECTL  *prclDest,
    IN RECTL  *prclSrc,
    IN POINTL  *MaskOrigin,
    IN ULONG  Mode)
{
    UNREFERENCED_PARAMETER(psoDest);
    UNREFERENCED_PARAMETER(psoSource);
    UNREFERENCED_PARAMETER(Mask);
    UNREFERENCED_PARAMETER(ClipRegion);
    UNREFERENCED_PARAMETER(ColorTranslation);
    UNREFERENCED_PARAMETER(pca);
    UNREFERENCED_PARAMETER(BrushOrigin);
    UNREFERENCED_PARAMETER(prclDest);
    UNREFERENCED_PARAMETER(prclSrc);
    UNREFERENCED_PARAMETER(MaskOrigin);
    UNREFERENCED_PARAMETER(Mode);

    /* TODO: convert the objects of a user-mode printer driver to the kernel's own */
    UNIMPLEMENTED;
    return FALSE;
}

/* EOF */

