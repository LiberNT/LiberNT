/*
 * COPYRIGHT:        GNU GPL, See COPYING in the top level directory
 * PROJECT:          ReactOS kernel
 * PURPOSE:          Bit blit functions
 * FILE:             win32ss/gdi/ntgdi/bitblt.c
 * PROGRAMER:        Unknown
 */

#include <win32k.h>
DBG_DEFAULT_CHANNEL(GdiBlt);

#define IntRop3UsesSource(Rop) (((((Rop) << 2) ^ (Rop)) & 0xCC0000) != 0)

static
LONGLONG
IntFloorDiv(
    _In_ LONGLONG Numerator,
    _In_ LONGLONG Denominator)
{
    LONGLONG Quotient = Numerator / Denominator;

    ASSERT(Denominator != 0);
    if ((Numerator % Denominator) != 0 && ((Numerator < 0) != (Denominator < 0)))
        Quotient--;
    return Quotient;
}

static
VOID
IntMapExcludedSpan(
    _In_ LONG DeviceLow,
    _In_ LONG DeviceHigh,
    _In_ LONG DeviceOrigin,
    _In_ LONGLONG DeviceExtent,
    _In_ INT DestOrigin,
    _In_ INT DestExtent,
    _Out_ PLONGLONG Low,
    _Out_ PLONGLONG High)
{
    LONGLONG A = ((LONGLONG)DeviceLow - DeviceOrigin) * DestExtent;
    LONGLONG B = ((LONGLONG)DeviceHigh - DeviceOrigin) * DestExtent;

    ASSERT(DeviceExtent != 0);
    *Low = DestOrigin + min(IntFloorDiv(A, DeviceExtent), IntFloorDiv(B, DeviceExtent));
    *High = DestOrigin + max(-IntFloorDiv(-A, DeviceExtent), -IntFloorDiv(-B, DeviceExtent));
}

typedef struct _GDI_CAPTURE_MAP
{
    POINTL Origin;
    LONGLONG Width;
    LONGLONG Height;
    INT xDest;
    INT yDest;
    INT cxDest;
    INT cyDest;
} GDI_CAPTURE_MAP, *PGDI_CAPTURE_MAP;

static
BOOL
IntGdiMapCaptureRect(
    _In_ PVOID Context,
    _In_ const RECTL *prclScreen,
    _Out_ PRECTL prclDest)
{
    PGDI_CAPTURE_MAP Map = Context;
    LONGLONG Left, Top, Right, Bottom;

    IntMapExcludedSpan(prclScreen->left, prclScreen->right, Map->Origin.x, Map->Width, Map->xDest, Map->cxDest, &Left, &Right);
    IntMapExcludedSpan(prclScreen->top, prclScreen->bottom, Map->Origin.y, Map->Height, Map->yDest, Map->cyDest, &Top, &Bottom);
    ASSERT(Left <= Right);
    ASSERT(Top <= Bottom);
    prclDest->left = (LONG)Left;
    prclDest->top = (LONG)Top;
    prclDest->right = (LONG)Right;
    prclDest->bottom = (LONG)Bottom;
    return Left < Right && Top < Bottom;
}

static
VOID
IntGdiBlackOutExcluded(
    _In_ HDC hdcDest,
    _In_ INT xDest,
    _In_ INT yDest,
    _In_ INT cxDest,
    _In_ INT cyDest,
    _In_ HDC hdcSrc,
    _In_ INT xSrc,
    _In_ INT ySrc,
    _In_ INT cxSrc,
    _In_ INT cySrc,
    _In_ PREGION prgnExcluded)
{
    POINTL aptSrc[2];
    RECTL rclSrc, rcl;
    LONGLONG Width, Height, Left, Top, Right, Bottom;
    GDI_CAPTURE_MAP Map;
    PREGION prgnRestore;
    PDC pdcSrc;
    ULONG Index;

    ASSERT(prgnExcluded != NULL);
    if (cxSrc == 0 || cySrc == 0 || cxDest == 0 || cyDest == 0)
        return;

    pdcSrc = DC_LockDc(hdcSrc);
    if (pdcSrc == NULL)
        return;
    aptSrc[0].x = xSrc;
    aptSrc[0].y = ySrc;
    aptSrc[1].x = xSrc + cxSrc;
    aptSrc[1].y = ySrc + cySrc;
    IntLPtoDP(pdcSrc, aptSrc, 2);
    for (Index = 0; Index < RTL_NUMBER_OF(aptSrc); Index++)
    {
        aptSrc[Index].x += pdcSrc->ptlDCOrig.x;
        aptSrc[Index].y += pdcSrc->ptlDCOrig.y;
    }
    DC_UnlockDc(pdcSrc);

    Width = (LONGLONG)aptSrc[1].x - aptSrc[0].x;
    Height = (LONGLONG)aptSrc[1].y - aptSrc[0].y;
    if (Width == 0 || Height == 0)
        return;
    rclSrc.left = aptSrc[0].x;
    rclSrc.top = aptSrc[0].y;
    rclSrc.right = aptSrc[1].x;
    rclSrc.bottom = aptSrc[1].y;
    RECTL_vMakeWellOrdered(&rclSrc);

    ASSERT(prgnExcluded->rdh.nCount == 0 || prgnExcluded->Buffer != NULL);
    for (Index = 0; Index < prgnExcluded->rdh.nCount; Index++)
    {
        if (!RECTL_bIntersectRect(&rcl, &prgnExcluded->Buffer[Index], &rclSrc))
            continue;
        IntMapExcludedSpan(rcl.left, rcl.right, aptSrc[0].x, Width, xDest, cxDest, &Left, &Right);
        IntMapExcludedSpan(rcl.top, rcl.bottom, aptSrc[0].y, Height, yDest, cyDest, &Top, &Bottom);
        ASSERT(Left <= Right);
        ASSERT(Top <= Bottom);
        NtGdiPatBlt(hdcDest, (INT)Left, (INT)Top, (INT)(Right - Left), (INT)(Bottom - Top), BLACKNESS);
    }

    /* A WDA_EXCLUDEFROMCAPTURE window is left out: its area shows the windows under it */
    prgnRestore = UserCaptureExcludeFromCaptureRegion(hdcSrc);
    if (prgnRestore != NULL)
    {
        Map.Origin = aptSrc[0];
        Map.Width = Width;
        Map.Height = Height;
        Map.xDest = xDest;
        Map.yDest = yDest;
        Map.cxDest = cxDest;
        Map.cyDest = cyDest;
        UserCaptureRestoreExcluded(hdcDest, &rclSrc, prgnRestore, IntGdiMapCaptureRect, &Map);
        REGION_Delete(prgnRestore);
    }
}

static
LONG
IntMapPlgCoordinate(
    _In_ LONG Origin,
    _In_ LONG AxisU,
    _In_ LONG AxisV,
    _In_ LONGLONG U,
    _In_ LONGLONG Width,
    _In_ LONGLONG V,
    _In_ LONGLONG Height)
{
    LONGLONG Value = Origin + (U * AxisU) / Width + (V * AxisV) / Height;

    ASSERT(Width != 0);
    ASSERT(Height != 0);
    return (LONG)max(min(Value, (LONGLONG)MAXLONG), -(LONGLONG)MAXLONG - 1);
}

/* PlgBlt maps the source rectangle onto a parallelogram, so each excluded rectangle becomes one too */
static
VOID
IntGdiBlackOutExcludedPlg(
    _In_ HDC hdcDest,
    _In_reads_(3) const POINTL *Target,
    _In_ HDC hdcSrc,
    _In_ INT xSrc,
    _In_ INT ySrc,
    _In_ INT cxSrc,
    _In_ INT cySrc,
    _In_ PREGION prgnExcluded)
{
    static const ULONG Count = 4;
    POINTL aptSrc[2];
    POINT Corners[4];
    RECTL rclSrc, rcl;
    LONGLONG Width, Height;
    HBRUSH hbrBlack = StockObjects[BLACK_BRUSH];
    HRGN hrgn;
    PDC pdcSrc;
    ULONG Index;

    ASSERT(prgnExcluded != NULL);
    ASSERT(Target != NULL);
    if (cxSrc == 0 || cySrc == 0)
        return;

    pdcSrc = DC_LockDc(hdcSrc);
    if (pdcSrc == NULL)
        return;
    aptSrc[0].x = xSrc;
    aptSrc[0].y = ySrc;
    aptSrc[1].x = xSrc + cxSrc;
    aptSrc[1].y = ySrc + cySrc;
    IntLPtoDP(pdcSrc, aptSrc, 2);
    for (Index = 0; Index < RTL_NUMBER_OF(aptSrc); Index++)
    {
        aptSrc[Index].x += pdcSrc->ptlDCOrig.x;
        aptSrc[Index].y += pdcSrc->ptlDCOrig.y;
    }
    DC_UnlockDc(pdcSrc);

    Width = (LONGLONG)aptSrc[1].x - aptSrc[0].x;
    Height = (LONGLONG)aptSrc[1].y - aptSrc[0].y;
    if (Width == 0 || Height == 0)
        return;
    rclSrc.left = aptSrc[0].x;
    rclSrc.top = aptSrc[0].y;
    rclSrc.right = aptSrc[1].x;
    rclSrc.bottom = aptSrc[1].y;
    RECTL_vMakeWellOrdered(&rclSrc);

    ASSERT(prgnExcluded->rdh.nCount == 0 || prgnExcluded->Buffer != NULL);
    for (Index = 0; Index < prgnExcluded->rdh.nCount; Index++)
    {
        LONGLONG U[4], V[4];
        ULONG Corner;

        if (!RECTL_bIntersectRect(&rcl, &prgnExcluded->Buffer[Index], &rclSrc))
            continue;

        U[0] = U[3] = (LONGLONG)rcl.left - aptSrc[0].x;
        U[1] = U[2] = (LONGLONG)rcl.right - aptSrc[0].x;
        V[0] = V[1] = (LONGLONG)rcl.top - aptSrc[0].y;
        V[2] = V[3] = (LONGLONG)rcl.bottom - aptSrc[0].y;
        for (Corner = 0; Corner < Count; Corner++)
        {
            Corners[Corner].x = IntMapPlgCoordinate(Target[0].x, Target[1].x - Target[0].x, Target[2].x - Target[0].x,
                                                    U[Corner], Width, V[Corner], Height);
            Corners[Corner].y = IntMapPlgCoordinate(Target[0].y, Target[1].y - Target[0].y, Target[2].y - Target[0].y,
                                                    U[Corner], Width, V[Corner], Height);
        }

        hrgn = GreCreatePolyPolygonRgn(Corners, &Count, 1, ALTERNATE);
        if (hrgn == NULL)
            continue;
        NtGdiFillRgn(hdcDest, hrgn, hbrBlack);
        /* The polygon fill leaves out its right and bottom edges */
        NtGdiFrameRgn(hdcDest, hrgn, hbrBlack, 1, 1);
        GreDeleteObject(hrgn);
    }
}

typedef enum _GDI_COPY_KIND
{
    GdiCopyStretch,
    GdiCopyBitBlt,
    GdiCopyMask,
} GDI_COPY_KIND;

static
BOOL
IntGdiStretchBlt(
    _In_ HDC hDCDest,
    _In_ INT XOriginDest,
    _In_ INT YOriginDest,
    _In_ INT WidthDest,
    _In_ INT HeightDest,
    _In_ HDC hDCSrc,
    _In_ INT XOriginSrc,
    _In_ INT YOriginSrc,
    _In_ INT WidthSrc,
    _In_ INT HeightSrc,
    _In_ DWORD dwRop3,
    _In_ DWORD dwBackColor,
    _In_ GDI_COPY_KIND Kind);

/* A mapping that mirrors the x axis gives the last pixel of a span and not the one after it */
static
VOID
IntCloseMirroredSpan(
    _In_ PDC pdc,
    _In_ LONG Width,
    _Inout_ PRECTL prcl)
{
    if ((pdc->pdcattr->dwLayout & LAYOUT_RTL) && (prcl->left > prcl->right) == (Width > 0))
    {
        prcl->left++;
        prcl->right++;
    }
}

/* A copy without mirroring lands one pixel beside the rectangle, as on Windows 11 */
static
VOID
IntCloseUnmirroredSpan(
    _In_ PDC pdc,
    _In_ LONG Width,
    _Inout_ PRECTL prcl)
{
    if ((pdc->pdcattr->dwLayout & LAYOUT_RTL) && (prcl->left > prcl->right) == (Width > 0))
    {
        LONG Left = prcl->left;
        LONG Shift = (Width < 0) ? 2 : 0;

        prcl->left = prcl->right + Shift;
        prcl->right = Left + Shift;
    }
}

static
VOID
IntSwapSpan(
    _Inout_ PRECTL prcl)
{
    LONG Left = prcl->left;

    prcl->left = prcl->right;
    prcl->right = Left;
}

static
BOOL
IntIsMirroredDC(
    _In_opt_ HDC hdc)
{
    PDC pdc = (hdc != NULL) ? DC_LockDc(hdc) : NULL;
    BOOL Mirrored;

    if (pdc == NULL)
        return FALSE;
    Mirrored = (pdc->pdcattr->dwLayout & LAYOUT_RTL) != 0;
    DC_UnlockDc(pdc);
    return Mirrored;
}

static
PSURFACE
IntCreateMirroredCopy(
    _In_ PSURFACE psurfSrc,
    _In_ PRECTL prclSrc)
{
    RECTL rclCopy = { prclSrc->right - prclSrc->left, 0, 0, prclSrc->bottom - prclSrc->top };
    RECTL rclSrc = *prclSrc;
    PSURFACE psurf;

    ASSERT(rclCopy.left > 0);
    ASSERT(rclCopy.bottom > 0);
    psurf = SURFACE_AllocSurface(STYPE_BITMAP, rclCopy.left, rclCopy.bottom,
                                 psurfSrc->SurfObj.iBitmapFormat, 0, 0, 0, NULL);
    if (psurf == NULL)
        return NULL;
    SURFACE_vSetPalette(psurf, psurfSrc->ppal);
    if (!IntEngStretchBlt(&psurf->SurfObj, &psurfSrc->SurfObj, NULL, NULL, NULL, NULL, &rclCopy, &rclSrc,
                          NULL, NULL, NULL, COLORONCOLOR, ROP4_FROM_INDEX(R3_OPINDEX_SRCCOPY), FALSE))
    {
        GDIOBJ_vDeleteObject(&psurf->BaseObject);
        return NULL;
    }
    return psurf;
}

static
BOOL
IntGdiAlphaBlend(
    HDC hDCDest,
    LONG XOriginDest,
    LONG YOriginDest,
    LONG WidthDest,
    LONG HeightDest,
    HDC hDCSrc,
    LONG XOriginSrc,
    LONG YOriginSrc,
    LONG WidthSrc,
    LONG HeightSrc,
    BLENDFUNCTION BlendFunc,
    HANDLE hcmXform)
{
    PDC DCDest;
    PDC DCSrc;
    HDC ahDC[2];
    PGDIOBJ apObj[2];
    SURFACE *BitmapDest, *BitmapSrc, *BitmapMirrored = NULL;
    RECTL DestRect, SourceRect;
    BOOL bResult, bMirror = FALSE;
    EXLATEOBJ exlo;
    BLENDOBJ BlendObj;
    BlendObj.BlendFunction = BlendFunc;

    IntCompositionPrepareScreenRead(hDCSrc);

    if (WidthDest < 0 || HeightDest < 0 || WidthSrc < 0 || HeightSrc < 0)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if ((hDCDest == NULL) || (hDCSrc == NULL))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    TRACE("Locking DCs\n");
    ahDC[0] = hDCDest;
    ahDC[1] = hDCSrc ;
    if (!GDIOBJ_bLockMultipleObjects(2, (HGDIOBJ*)ahDC, apObj, GDIObjType_DC_TYPE))
    {
        WARN("Invalid dc handle (dest=0x%p, src=0x%p) passed to NtGdiAlphaBlend\n", hDCDest, hDCSrc);
        EngSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    DCDest = apObj[0];
    DCSrc = apObj[1];

    if (DCSrc->dctype == DCTYPE_INFO || DCDest->dctype == DCTYPE_INFO)
    {
        GDIOBJ_vUnlockObject(&DCSrc->BaseObject);
        GDIOBJ_vUnlockObject(&DCDest->BaseObject);
        /* Yes, Windows really returns TRUE in this case */
        return TRUE;
    }

    DestRect.left   = XOriginDest;
    DestRect.top    = YOriginDest;
    DestRect.right  = XOriginDest + WidthDest;
    DestRect.bottom = YOriginDest + HeightDest;
    IntLPtoDP(DCDest, (LPPOINT)&DestRect, 2);
    if (DCDest->pdcattr->dwLayout & LAYOUT_BITMAPORIENTATIONPRESERVED)
        IntCloseUnmirroredSpan(DCDest, WidthDest, &DestRect);
    else
        IntCloseMirroredSpan(DCDest, WidthDest, &DestRect);
    if ((DCDest->pdcattr->dwLayout & LAYOUT_RTL) && DestRect.left > DestRect.right)
    {
        IntSwapSpan(&DestRect);
        bMirror = !bMirror;
    }

    DestRect.left   += DCDest->ptlDCOrig.x;
    DestRect.top    += DCDest->ptlDCOrig.y;
    DestRect.right  += DCDest->ptlDCOrig.x;
    DestRect.bottom += DCDest->ptlDCOrig.y;

    if (DCDest->fs & (DC_ACCUM_APP|DC_ACCUM_WMGR))
    {
       IntUpdateBoundsRect(DCDest, &DestRect);
    }

    SourceRect.left   = XOriginSrc;
    SourceRect.top    = YOriginSrc;
    SourceRect.right  = XOriginSrc + WidthSrc;
    SourceRect.bottom = YOriginSrc + HeightSrc;
    IntLPtoDP(DCSrc, (LPPOINT)&SourceRect, 2);
    IntCloseMirroredSpan(DCSrc, WidthSrc, &SourceRect);
    if ((DCSrc->pdcattr->dwLayout & LAYOUT_RTL) && SourceRect.left > SourceRect.right)
    {
        IntSwapSpan(&SourceRect);
        bMirror = !bMirror;
    }

    SourceRect.left   += DCSrc->ptlDCOrig.x;
    SourceRect.top    += DCSrc->ptlDCOrig.y;
    SourceRect.right  += DCSrc->ptlDCOrig.x;
    SourceRect.bottom += DCSrc->ptlDCOrig.y;

    if ((SourceRect.left > SourceRect.right) ||
        (SourceRect.top > SourceRect.bottom))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        bResult = FALSE;
        goto unlock;
    }

    if (!DestRect.right ||
        !DestRect.bottom ||
        !SourceRect.right ||
        !SourceRect.bottom)
    {
        GDIOBJ_vUnlockObject(&DCSrc->BaseObject);
        GDIOBJ_vUnlockObject(&DCDest->BaseObject);
        return TRUE;
    }

    /* Prepare DCs for blit */
    TRACE("Preparing DCs for blit\n");
    DC_vPrepareDCsForBlit(DCDest, &DestRect, DCSrc, &SourceRect);

    /* Determine surfaces to be used in the bitblt */
    BitmapDest = DCDest->dclevel.pSurface;
    if (!BitmapDest)
    {
        bResult = FALSE ;
        goto leave ;
    }

    BitmapSrc = DCSrc->dclevel.pSurface;
    if (!BitmapSrc)
    {
        bResult = FALSE;
        goto leave;
    }

    if ((BlendFunc.AlphaFormat & AC_SRC_ALPHA) &&
        ((BitmapSrc->SurfObj.iBitmapFormat != BMF_32BPP) ||
         !BitmapSrc->ppal ||
         (BitmapSrc->ppal->RedMask != 0x00ff0000) ||
         (BitmapSrc->ppal->GreenMask != 0x0000ff00) ||
         (BitmapSrc->ppal->BlueMask != 0x000000ff)))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        bResult = FALSE;
        goto leave;
    }

    /* The source rect must lie entirely within the source surface */
    if ((SourceRect.left < 0) || (SourceRect.top < 0) ||
        (SourceRect.right > BitmapSrc->SurfObj.sizlBitmap.cx) ||
        (SourceRect.bottom > BitmapSrc->SurfObj.sizlBitmap.cy))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        bResult = FALSE;
        goto leave;
    }

    /* Source and destination must not overlap */
    if (BitmapDest == BitmapSrc)
    {
        RECTL rclOverlap;
        if (RECTL_bIntersectRect(&rclOverlap, &DestRect, &SourceRect))
        {
            EngSetLastError(ERROR_INVALID_PARAMETER);
            bResult = FALSE;
            goto leave;
        }
    }

    if (bMirror && !RECTL_bIsEmptyRect(&SourceRect))
    {
        BitmapMirrored = IntCreateMirroredCopy(BitmapSrc, &SourceRect);
        if (BitmapMirrored == NULL)
        {
            EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            bResult = FALSE;
            goto leave;
        }
        BitmapSrc = BitmapMirrored;
        SourceRect.right -= SourceRect.left;
        SourceRect.bottom -= SourceRect.top;
        SourceRect.left = SourceRect.top = 0;
    }

    /* Create the XLATEOBJ. */
    EXLATEOBJ_vInitXlateFromDCs(&exlo, DCSrc, DCDest);

    /* Perform the alpha blend operation */
    TRACE("Performing the alpha blend\n");
    bResult = IntEngAlphaBlend(&BitmapDest->SurfObj,
                               &BitmapSrc->SurfObj,
                               (CLIPOBJ *)&DCDest->co,
                               &exlo.xlo,
                               &DestRect,
                               &SourceRect,
                               &BlendObj);

    EXLATEOBJ_vCleanup(&exlo);
    if (BitmapMirrored != NULL)
        GDIOBJ_vDeleteObject(&BitmapMirrored->BaseObject);
leave :
    TRACE("Finishing blit\n");
    DC_vFinishBlit(DCDest, DCSrc);
unlock:
    GDIOBJ_vUnlockObject(&DCSrc->BaseObject);
    GDIOBJ_vUnlockObject(&DCDest->BaseObject);

    return bResult;
}


BOOL APIENTRY
NtGdiAlphaBlend(
    HDC hDCDest,
    LONG XOriginDest,
    LONG YOriginDest,
    LONG WidthDest,
    LONG HeightDest,
    HDC hDCSrc,
    LONG XOriginSrc,
    LONG YOriginSrc,
    LONG WidthSrc,
    LONG HeightSrc,
    BLENDFUNCTION BlendFunc,
    HANDLE hcmXform)
{
    PREGION prgnExcluded = UserCaptureExcludedRegion(hDCSrc);
    BOOL Ret;

    IntCompositionMergeRect(hDCDest, XOriginDest, YOriginDest, WidthDest, HeightDest);
    Ret = IntGdiAlphaBlend(hDCDest, XOriginDest, YOriginDest, WidthDest, HeightDest,
                           hDCSrc, XOriginSrc, YOriginSrc, WidthSrc, HeightSrc, BlendFunc, hcmXform);
    if (prgnExcluded != NULL)
    {
        if (Ret)
            IntGdiBlackOutExcluded(hDCDest, XOriginDest, YOriginDest, WidthDest, HeightDest,
                                   hDCSrc, XOriginSrc, YOriginSrc, WidthSrc, HeightSrc, prgnExcluded);
        REGION_Delete(prgnExcluded);
    }
    return Ret;
}
BOOL APIENTRY
NtGdiBitBlt(
    HDC hDCDest,
    INT XDest,
    INT YDest,
    INT Width,
    INT Height,
    HDC hDCSrc,
    INT XSrc,
    INT YSrc,
    DWORD dwRop,
    IN DWORD crBackColor,
    IN FLONG fl)
{

    IntCompositionMergeRect(hDCDest, XDest, YDest, Width, Height);
    IntCompositionPrepareScreenRead(hDCSrc);

    BOOL bRtl = FALSE;
    BOOL bScaledDest = FALSE;
    PDC pdcPeek;

    /* An RTL or scaled (e.g. MM_ANISOTROPIC DPI-virtualized) destination needs
     * the mirroring/scaling-capable stretch path rather than 1:1 IntEngBitBlt. */
    pdcPeek = DC_LockDc(hDCDest);
    if (!pdcPeek)
    {
        EngSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    bRtl = (pdcPeek->pdcattr->dwLayout & LAYOUT_RTL) != 0;
    bScaledDest = (hDCSrc != NULL) &&
                  (pdcPeek->pdcattr->iMapMode != MM_TEXT ||
                   pdcPeek->pdcattr->iGraphicsMode == GM_ADVANCED);
    DC_UnlockDc(pdcPeek);

    if (!bRtl && IntRop3UsesSource(dwRop & 0x00FF0000))
        bRtl = IntIsMirroredDC(hDCSrc);

    if ((dwRop & CAPTUREBLT) || bRtl || bScaledDest)
    {
       return IntGdiStretchBlt(hDCDest,
                               XDest,
                               YDest,
                               Width,
                               Height,
                               hDCSrc,
                               XSrc,
                               YSrc,
                               Width,
                               Height,
                               dwRop,
                               crBackColor,
                               (dwRop & CAPTUREBLT) ? GdiCopyStretch : GdiCopyBitBlt);
    }

    dwRop = dwRop & ~(NOMIRRORBITMAP|CAPTUREBLT);

    /* Forward to NtGdiMaskBlt */
    // TODO: What's fl for? LOL not to send this to MaskBit!
    return NtGdiMaskBlt(hDCDest,
                        XDest,
                        YDest,
                        Width,
                        Height,
                        hDCSrc,
                        XSrc,
                        YSrc,
                        NULL,
                        0,
                        0,
                        MAKEROP4(dwRop, dwRop),
                        crBackColor);
}

static
BOOL
IntGdiTransparentBlt(
    HDC hdcDst,
    INT xDst,
    INT yDst,
    INT cxDst,
    INT cyDst,
    HDC hdcSrc,
    INT xSrc,
    INT ySrc,
    INT cxSrc,
    INT cySrc,
    COLORREF TransColor)
{
    PDC DCDest, DCSrc;
    HDC ahDC[2];
    PGDIOBJ apObj[2];
    RECTL rcDest, rcSrc;
    SURFACE *BitmapDest, *BitmapSrc = NULL;
    ULONG TransparentColor = 0;
    BOOL Ret = FALSE;
    EXLATEOBJ exlo;

    IntCompositionPrepareScreenRead(hdcSrc);

    if ((hdcDst == NULL) || (hdcSrc == NULL))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    TRACE("Locking DCs\n");
    ahDC[0] = hdcDst;
    ahDC[1] = hdcSrc ;
    if (!GDIOBJ_bLockMultipleObjects(2, (HGDIOBJ*)ahDC, apObj, GDIObjType_DC_TYPE))
    {
        WARN("Invalid dc handle (dest=0x%p, src=0x%p) passed to NtGdiAlphaBlend\n", hdcDst, hdcSrc);
        EngSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    DCDest = apObj[0];
    DCSrc = apObj[1];

    if (DCSrc->dctype == DCTYPE_INFO || DCDest->dctype == DCTYPE_INFO)
    {
        GDIOBJ_vUnlockObject(&DCSrc->BaseObject);
        GDIOBJ_vUnlockObject(&DCDest->BaseObject);
        /* Yes, Windows really returns TRUE in this case */
        return TRUE;
    }

    rcDest.left   = xDst;
    rcDest.top    = yDst;
    rcDest.right  = rcDest.left + cxDst;
    rcDest.bottom = rcDest.top + cyDst;
    IntLPtoDP(DCDest, (LPPOINT)&rcDest, 2);
    IntCloseMirroredSpan(DCDest, cxDst, &rcDest);
    if ((DCDest->pdcattr->dwLayout & LAYOUT_RTL) && rcDest.left > rcDest.right)
        IntSwapSpan(&rcDest);

    rcDest.left   += DCDest->ptlDCOrig.x;
    rcDest.top    += DCDest->ptlDCOrig.y;
    rcDest.right  += DCDest->ptlDCOrig.x;
    rcDest.bottom += DCDest->ptlDCOrig.y;

    rcSrc.left   = xSrc;
    rcSrc.top    = ySrc;
    rcSrc.right  = rcSrc.left + cxSrc;
    rcSrc.bottom = rcSrc.top + cySrc;
    IntLPtoDP(DCSrc, (LPPOINT)&rcSrc, 2);
    IntCloseMirroredSpan(DCSrc, cxSrc, &rcSrc);
    if ((DCSrc->pdcattr->dwLayout & LAYOUT_RTL) && rcSrc.left > rcSrc.right)
        IntSwapSpan(&rcSrc);

    rcSrc.left   += DCSrc->ptlDCOrig.x;
    rcSrc.top    += DCSrc->ptlDCOrig.y;
    rcSrc.right  += DCSrc->ptlDCOrig.x;
    rcSrc.bottom += DCSrc->ptlDCOrig.y;

    if (DCDest->fs & (DC_ACCUM_APP|DC_ACCUM_WMGR))
    {
       IntUpdateBoundsRect(DCDest, &rcDest);
    }

    /* Prepare for blit */
    DC_vPrepareDCsForBlit(DCDest, &rcDest, DCSrc, &rcSrc);

    BitmapDest = DCDest->dclevel.pSurface;
    if (!BitmapDest)
    {
        goto done;
    }

    BitmapSrc = DCSrc->dclevel.pSurface;
    if (!BitmapSrc)
    {
        goto done;
    }

    /* Translate Transparent (RGB) Color to the source palette */
    EXLATEOBJ_vInitialize(&exlo, &gpalRGB, BitmapSrc->ppal, 0, 0, 0);
    TransparentColor = XLATEOBJ_iXlate(&exlo.xlo, (ULONG)TransColor);
    EXLATEOBJ_vCleanup(&exlo);

    EXLATEOBJ_vInitXlateFromDCs(&exlo, DCSrc, DCDest);

    Ret = IntEngTransparentBlt(&BitmapDest->SurfObj, &BitmapSrc->SurfObj,
        (CLIPOBJ *)&DCDest->co, &exlo.xlo, &rcDest, &rcSrc,
        TransparentColor, 0);

    EXLATEOBJ_vCleanup(&exlo);

done:
    DC_vFinishBlit(DCDest, DCSrc);
    GDIOBJ_vUnlockObject(&DCDest->BaseObject);
    GDIOBJ_vUnlockObject(&DCSrc->BaseObject);

    return Ret;
}

BOOL APIENTRY
NtGdiTransparentBlt(
    HDC hdcDst,
    INT xDst,
    INT yDst,
    INT cxDst,
    INT cyDst,
    HDC hdcSrc,
    INT xSrc,
    INT ySrc,
    INT cxSrc,
    INT cySrc,
    COLORREF TransColor)
{
    PREGION prgnExcluded = UserCaptureExcludedRegion(hdcSrc);
    BOOL Ret;

    IntCompositionMergeRect(hdcDst, xDst, yDst, cxDst, cyDst);
    Ret = IntGdiTransparentBlt(hdcDst, xDst, yDst, cxDst, cyDst, hdcSrc, xSrc, ySrc, cxSrc, cySrc, TransColor);
    if (prgnExcluded != NULL)
    {
        if (Ret)
            IntGdiBlackOutExcluded(hdcDst, xDst, yDst, cxDst, cyDst, hdcSrc, xSrc, ySrc, cxSrc, cySrc, prgnExcluded);
        REGION_Delete(prgnExcluded);
    }
    return Ret;
}

VOID
IntGdiCompositeChrome(PSURFACE Chrome, PSURFACE Backing, const POINTL *Origin)
{
    SURFOBJ *Dst = &Chrome->SurfObj;
    SURFOBJ *Src = &Backing->SurfObj;
    LONG x, y;

    ASSERT(Src->iBitmapFormat == BMF_32BPP);
    ASSERT(Origin->x >= 0 && Origin->x <= Src->sizlBitmap.cx - Dst->sizlBitmap.cx);
    ASSERT(Origin->y >= 0 && Origin->y <= Src->sizlBitmap.cy - Dst->sizlBitmap.cy);
    for (y = 0; y < Dst->sizlBitmap.cy; ++y)
    {
        PULONG Row = (PULONG)((PUCHAR)Dst->pvScan0 + (LONG_PTR)y * Dst->lDelta);
        PULONG Base = (PULONG)((PUCHAR)Src->pvScan0 + (LONG_PTR)(Origin->y + y) * Src->lDelta) + Origin->x;
        for (x = 0; x < Dst->sizlBitmap.cx; ++x)
        {
            ULONG Alpha = Row[x] >> 24;
            if (!Alpha)
                Row[x] = Base[x];
            else if (Alpha != 255)
            {
                ULONG Shift, Pixel = 0;
                for (Shift = 0; Shift < 32; Shift += 8)
                {
                    ULONG Channel = ((Row[x] >> Shift) & 255) + (((Base[x] >> Shift) & 255) * (255 - Alpha) + 127) / 255;
                    Pixel |= min(255UL, Channel) << Shift;
                }
                Row[x] = Pixel;
            }
        }
    }
}

static
BOOL
IntGdiMaskBlt(
    HDC hdcDest,
    INT nXDest,
    INT nYDest,
    INT nWidth,
    INT nHeight,
    HDC hdcSrc,
    INT nXSrc,
    INT nYSrc,
    HBITMAP hbmMask,
    INT xMask,
    INT yMask,
    DWORD dwRop4,
    IN DWORD crBackColor,
    PSURFACE Chrome,
    PSURFACE Backing)
{
    PDC DCDest;
    PDC DCSrc = NULL;
    HDC ahDC[2];
    PGDIOBJ apObj[2];
    PDC_ATTR pdcattr = NULL;
    SURFACE *BitmapDest, *BitmapSrc = NULL, *psurfMask = NULL;
    RECTL DestRect, SourceRect;
    POINTL SourcePoint, MaskPoint;
    BOOL Status = FALSE;
    EXLATEOBJ exlo;
    XLATEOBJ *XlateObj = NULL;
    BOOL UsesSource, UsesPattern;
    ROP4 rop4;

    IntCompositionPrepareScreenRead(hdcSrc);

    rop4 = WIN32_ROP4_TO_ENG_ROP4(dwRop4);

    if (!hdcDest)
    {
        return FALSE;
    }

    UsesSource = ROP4_USES_SOURCE(rop4);
    UsesPattern = ROP4_USES_PATTERN(rop4);
    if (!hdcSrc && (UsesSource || UsesPattern))
        return FALSE;

    /* Check if we need a mask and have a mask bitmap */
    if (ROP4_USES_MASK(rop4) && (hbmMask != NULL))
    {
        /* Reference the mask bitmap */
        psurfMask = SURFACE_ShareLockSurface(hbmMask);
        if (psurfMask == NULL)
        {
            EngSetLastError(ERROR_INVALID_HANDLE);
            return FALSE;
        }

        /* Make sure the mask bitmap is 1 BPP */
        if (gajBitsPerFormat[psurfMask->SurfObj.iBitmapFormat] != 1)
        {
            SURFACE_ShareUnlockSurface(psurfMask);
            EngSetLastError(ERROR_INVALID_HANDLE);
            return FALSE;
        }
    }
    else
    {
        /* We use NULL, if we need a mask, the Eng function will take care of
           that and use the brushobject to get a mask */
        psurfMask = NULL;
    }

    MaskPoint.x = xMask;
    MaskPoint.y = yMask;

    /* Take care of source and destination bitmap */
    TRACE("Locking DCs\n");
    ahDC[0] = hdcDest;
    ahDC[1] = UsesSource ? hdcSrc : NULL;
    if (!GDIOBJ_bLockMultipleObjects(2, (HGDIOBJ*)ahDC, apObj, GDIObjType_DC_TYPE))
    {
        WARN("Invalid dc handle (dest=0x%p, src=0x%p) passed to NtGdiMaskBlt\n", hdcDest, hdcSrc);
        if(psurfMask) SURFACE_ShareUnlockSurface(psurfMask);
        return FALSE;
    }
    DCDest = apObj[0];
    DCSrc = apObj[1];

    ASSERT(DCDest);
    if (NULL == DCDest)
    {
        if(DCSrc) DC_UnlockDc(DCSrc);
        WARN("Invalid destination dc handle (0x%p) passed to NtGdiMaskBlt\n", hdcDest);
        if(psurfMask) SURFACE_ShareUnlockSurface(psurfMask);
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (DCDest->dctype == DCTYPE_INFO)
    {
        if(DCSrc) DC_UnlockDc(DCSrc);
        DC_UnlockDc(DCDest);
        /* Yes, Windows really returns TRUE in this case */
        if(psurfMask) SURFACE_ShareUnlockSurface(psurfMask);
        return TRUE;
    }

    if (UsesSource)
    {
        ASSERT(DCSrc);
        if (DCSrc->dctype == DCTYPE_INFO)
        {
            DC_UnlockDc(DCDest);
            DC_UnlockDc(DCSrc);
            /* Yes, Windows really returns TRUE in this case */
            if(psurfMask) SURFACE_ShareUnlockSurface(psurfMask);
            return TRUE;
        }
    }

    pdcattr = DCDest->pdcattr;

    DestRect.left   = nXDest;
    DestRect.top    = nYDest;
    DestRect.right  = nXDest + nWidth;
    DestRect.bottom = nYDest + nHeight;
    IntLPtoDP(DCDest, (LPPOINT)&DestRect, 2);

    DestRect.left   += DCDest->ptlDCOrig.x;
    DestRect.top    += DCDest->ptlDCOrig.y;
    DestRect.right  += DCDest->ptlDCOrig.x;
    DestRect.bottom += DCDest->ptlDCOrig.y;

    if (DCDest->fs & (DC_ACCUM_APP|DC_ACCUM_WMGR))
    {
       IntUpdateBoundsRect(DCDest, &DestRect);
    }

    SourcePoint.x = nXSrc;
    SourcePoint.y = nYSrc;

    if (UsesSource)
    {
        IntLPtoDP(DCSrc, (LPPOINT)&SourcePoint, 1);

        SourcePoint.x += DCSrc->ptlDCOrig.x;
        SourcePoint.y += DCSrc->ptlDCOrig.y;
        /* Calculate Source Rect */
        SourceRect.left = SourcePoint.x;
        SourceRect.top = SourcePoint.y;
        SourceRect.right = SourcePoint.x + DestRect.right - DestRect.left;
        SourceRect.bottom = SourcePoint.y + DestRect.bottom - DestRect.top ;
    }
    else
    {
        SourceRect.left = 0;
        SourceRect.top = 0;
        SourceRect.right = 0;
        SourceRect.bottom = 0;
    }

    /* Prepare blit */
    DC_vPrepareDCsForBlit(DCDest, &DestRect, DCSrc, &SourceRect);

    if (pdcattr->ulDirty_ & (DIRTY_FILL | DC_BRUSH_DIRTY))
        DC_vUpdateFillBrush(DCDest);

    /* Determine surfaces to be used in the bitblt */
    BitmapDest = DCDest->dclevel.pSurface;
    if (!BitmapDest)
    {
        /* FIXME: a memory DC holding the shared default bitmap is not drawn to */
        Status = (DCDest->dctype == DCTYPE_MEMORY);
        goto cleanup;
    }

    if (UsesSource)
    {
        BitmapSrc = DCSrc->dclevel.pSurface;
        if (!BitmapSrc && DCSrc->dctype == DCTYPE_MEMORY)
            BitmapSrc = psurfDefaultBitmap;
        if (!BitmapSrc)
            goto cleanup;

        if (Chrome && BitmapSrc == Backing && BitmapSrc != BitmapDest)
        {
            const POINTL Origin = {0, 0};

            IntGdiCompositeChrome(Chrome, Backing, &Origin);
            BitmapSrc = Chrome;
        }

        /* Create the XLATEOBJ. */
        EXLATEOBJ_vInitXlateFromDCsEx(&exlo, DCSrc, DCDest, crBackColor);
        XlateObj = &exlo.xlo;
    }

    TRACE("DestRect: (%d,%d)-(%d,%d) and SourcePoint is (%d,%d)\n",
          DestRect.left, DestRect.top, DestRect.right, DestRect.bottom,
          SourcePoint.x, SourcePoint.y);

    TRACE("nWidth is '%d' and nHeight is '%d'.\n", nWidth, nHeight);

    /* Fix BitBlt so that it will not flip left to right */
    if ((DestRect.left > DestRect.right) && (nWidth < 0))
    {
        SourcePoint.x += nWidth;
        nWidth = -nWidth;
    }

    /* Fix BitBlt so that it will not flip top to bottom */
    if ((DestRect.top > DestRect.bottom) && (nHeight < 0))
    {
        SourcePoint.y += nHeight;
        nHeight = -nHeight;
    }

    /* Make Well Ordered so that we don't flip either way */
    RECTL_vMakeWellOrdered(&DestRect);

    /* Perform the bitblt operation */
    Status = IntEngBitBlt(&BitmapDest->SurfObj,
                          BitmapSrc ? &BitmapSrc->SurfObj : NULL,
                          psurfMask ? &psurfMask->SurfObj : NULL,
                          (CLIPOBJ *)&DCDest->co,
                          XlateObj,
                          &DestRect,
                          &SourcePoint,
                          &MaskPoint,
                          &DCDest->eboFill.BrushObject,
                          &DCDest->ptlFillOrigin,
                          rop4);

    if (UsesSource)
        EXLATEOBJ_vCleanup(&exlo);
cleanup:
    DC_vFinishBlit(DCDest, DCSrc);
    if (UsesSource)
    {
        DC_UnlockDc(DCSrc);
    }
    DC_UnlockDc(DCDest);
    if(psurfMask) SURFACE_ShareUnlockSurface(psurfMask);

    if (!Status)
        EngSetLastError(ERROR_INVALID_PARAMETER);

    return Status;
}

/* The pixels that a copy without a mask takes from the surface of its source */
static BOOL
IntGdiGetSourceArea(HDC hdcDest, INT nXDest, INT nYDest, INT nWidth, INT nHeight, HDC hdcSrc, INT nXSrc, INT nYSrc,
                    RECTL *Area)
{
    RECTL Dest = {nXDest, nYDest, nXDest + nWidth, nYDest + nHeight};
    POINTL Source = {nXSrc, nYSrc};
    PDC pdc;

    pdc = DC_LockDc(hdcDest);
    if (!pdc)
        return FALSE;
    IntLPtoDP(pdc, (PPOINTL)&Dest, 2);
    DC_UnlockDc(pdc);
    pdc = DC_LockDc(hdcSrc);
    if (!pdc)
        return FALSE;
    IntLPtoDP(pdc, &Source, 1);
    RECTL_vSetRect(Area, Source.x + pdc->ptlDCOrig.x, Source.y + pdc->ptlDCOrig.y,
                   Source.x + pdc->ptlDCOrig.x + Dest.right - Dest.left,
                   Source.y + pdc->ptlDCOrig.y + Dest.bottom - Dest.top);
    DC_UnlockDc(pdc);
    return TRUE;
}

BOOL APIENTRY
NtGdiMaskBlt(
    HDC hdcDest,
    INT nXDest,
    INT nYDest,
    INT nWidth,
    INT nHeight,
    HDC hdcSrc,
    INT nXSrc,
    INT nYSrc,
    HBITMAP hbmMask,
    INT xMask,
    INT yMask,
    DWORD dwRop4,
    IN DWORD crBackColor)
{
    IntCompositionMergeRect(hdcDest, nXDest, nYDest, nWidth, nHeight);
    PREGION prgnExcluded = NULL;
    BOOL Ret;

    /* TODO: mirror a copy with a mask */
    if (!ROP4_USES_MASK(WIN32_ROP4_TO_ENG_ROP4(dwRop4)) &&
        (IntIsMirroredDC(hdcDest) ||
         (IntRop3UsesSource(dwRop4 & 0x00FF0000) && IntIsMirroredDC(hdcSrc))))
    {
        return IntGdiStretchBlt(hdcDest, nXDest, nYDest, nWidth, nHeight, hdcSrc, nXSrc, nYSrc, nWidth, nHeight,
                                dwRop4 & 0x00FFFFFF, crBackColor, GdiCopyMask);
    }

    if (IntRop3UsesSource(dwRop4 & 0x00FF0000) || IntRop3UsesSource((dwRop4 >> 8) & 0x00FF0000))
        prgnExcluded = UserCaptureExcludedRegion(hdcSrc);

    PSURFACE Backing = NULL, Chrome = NULL;
    RECTL Area;
    if (hdcSrc && hdcSrc != hdcDest && !hbmMask && (dwRop4 & 0x00FFFFFF) == SRCCOPY)
    {
        BOOL Known = IntGdiGetSourceArea(hdcDest, nXDest, nYDest, nWidth, nHeight, hdcSrc, nXSrc, nYSrc, &Area);

        Chrome = IntCompositionReadChrome(hdcSrc, NULL, Known ? &Area : NULL, FALSE, &Backing, NULL);
    }
    Ret = IntGdiMaskBlt(hdcDest, nXDest, nYDest, nWidth, nHeight, hdcSrc, nXSrc, nYSrc,
                        hbmMask, xMask, yMask, dwRop4, crBackColor, Chrome, Backing);
    if (Chrome)
    {
        SURFACE_ShareUnlockSurface(Chrome);
        GDIOBJ_vDereferenceObject(&Backing->BaseObject);
    }

    if (prgnExcluded != NULL)
    {
        if (Ret)
            IntGdiBlackOutExcluded(hdcDest, nXDest, nYDest, nWidth, nHeight,
                                   hdcSrc, nXSrc, nYSrc, nWidth, nHeight, prgnExcluded);
        REGION_Delete(prgnExcluded);
    }
    return Ret;
}

BOOL
NTAPI
GreStretchBltMask(
    HDC hDCDest,
    INT XOriginDest,
    INT YOriginDest,
    INT WidthDest,
    INT HeightDest,
    HDC hDCSrc,
    INT XOriginSrc,
    INT YOriginSrc,
    INT WidthSrc,
    INT HeightSrc,
    DWORD dwRop4,
    IN DWORD dwBackColor,
    HDC hDCMask,
    INT XOriginMask,
    INT YOriginMask,
    BOOL bNoMirror,
    GDI_COPY_KIND Kind,
    PSURFACE Chrome,
    PSURFACE Backing);

BOOL
FASTCALL
IntGdiCopyWindowContent(HDC hdcDest, INT cx, INT cy, HDC hdcSrc, INT xSrc, INT ySrc)
{
    PSURFACE Backing, Content = IntCompositionReadChrome(hdcSrc, NULL, NULL, TRUE, &Backing, NULL);
    BOOL Ret;

    if (!Content)
        return FALSE;
    if (IntIsMirroredDC(hdcSrc))
        Ret = GreStretchBltMask(hdcDest, 0, 0, cx, cy, hdcSrc, xSrc, ySrc, cx, cy, MAKEROP4(SRCCOPY, SRCCOPY), CLR_INVALID,
                                NULL, 0, 0, FALSE, GdiCopyBitBlt, Content, Backing);
    else
        Ret = IntGdiMaskBlt(hdcDest, 0, 0, cx, cy, hdcSrc, xSrc, ySrc, NULL, 0, 0, SRCCOPY, CLR_INVALID, Content,
                            Backing);
    SURFACE_ShareUnlockSurface(Content);
    GDIOBJ_vDereferenceObject(&Backing->BaseObject);
    return Ret;
}

static
BOOL
IntGdiPlgBlt(
    IN HDC hdcTrg,
    IN const POINTL *pptlTrg,
    IN HDC hdcSrc,
    IN INT xSrc,
    IN INT ySrc,
    IN INT cxSrc,
    IN INT cySrc,
    IN HBITMAP hbmMask,
    IN INT xMask,
    IN INT yMask,
    IN DWORD crBackColor)
{
    PDC DCDest;
    PDC DCSrc;
    HDC ahDC[2];
    PGDIOBJ apObj[2];
    SURFACE *BitmapDest;
    SURFACE *BitmapSrc;
    SURFACE *BitmapMask = NULL;
    POINTL TargetLogical[3];
    POINTL SourcePoints[3];
    POINTFIX TargetTransformed[3];
    POINTFIX TargetCorners[4];
    POINTFIX TargetPoints[3];
    POINTL MaskPoint;
    POINTL BrushOrigin;
    RECTL DestRect;
    RECTL SourceRect;
    XFORMOBJ xform;
    EXLATEOBJ exlo;
    LONGLONG Coordinate;
    LONGLONG SourceRight;
    LONGLONG SourceBottom;
    LONGLONG MinimumLong;
    LONG MinX;
    LONG MinY;
    LONG MaxX;
    LONG MaxY;
    BOOL FlipX;
    BOOL FlipY;
    BOOL Result = FALSE;
    BOOL XlateInitialized = FALSE;
    ULONG Index;

    IntCompositionPrepareScreenRead(hdcSrc);

    MinimumLong = -((LONGLONG)MAXLONG) - 1;
    SourceRight = (LONGLONG)xSrc + cxSrc;
    SourceBottom = (LONGLONG)ySrc + cySrc;
    if (hdcTrg == NULL || hdcSrc == NULL || pptlTrg == NULL ||
        cxSrc == 0 || cySrc == 0 ||
        SourceRight < MinimumLong || SourceRight > MAXLONG ||
        SourceBottom < MinimumLong || SourceBottom > MAXLONG)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    SourcePoints[1].x = (LONG)SourceRight;
    SourcePoints[2].y = (LONG)SourceBottom;

    RtlCopyMemory(TargetLogical, pptlTrg, sizeof(TargetLogical));

    if (hbmMask != NULL)
    {
        BitmapMask = SURFACE_ShareLockSurface(hbmMask);
        if (BitmapMask == NULL ||
            BitmapMask->SurfObj.iBitmapFormat != BMF_1BPP)
        {
            if (BitmapMask != NULL)
                SURFACE_ShareUnlockSurface(BitmapMask);
            EngSetLastError(ERROR_INVALID_HANDLE);
            return FALSE;
        }
    }

    ahDC[0] = hdcTrg;
    ahDC[1] = hdcSrc;
    if (!GDIOBJ_bLockMultipleObjects(2,
                                     (HGDIOBJ *)ahDC,
                                     apObj,
                                     GDIObjType_DC_TYPE))
    {
        if (BitmapMask != NULL)
            SURFACE_ShareUnlockSurface(BitmapMask);
        EngSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    DCDest = apObj[0];
    DCSrc = apObj[1];

    if (DCDest->dctype == DCTYPE_INFO || DCSrc->dctype == DCTYPE_INFO)
    {
        Result = TRUE;
        goto Cleanup;
    }

    XFORMOBJ_vInit(&xform, DC_pmxWorldToDevice(DCDest));
    if (!XFORMOBJ_bApplyXform(&xform,
                              XF_LTOFX,
                              ARRAYSIZE(TargetLogical),
                              TargetLogical,
                              TargetTransformed))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        goto Cleanup;
    }

    for (Index = 0; Index < ARRAYSIZE(TargetTransformed); ++Index)
    {
        Coordinate = (LONGLONG)TargetTransformed[Index].x +
                     ((LONGLONG)DCDest->ptlDCOrig.x + ((DCDest->pdcattr->dwLayout & LAYOUT_RTL) ? 1 : 0)) * 16 - 8;
        if (Coordinate < MinimumLong || Coordinate > MAXLONG)
        {
            EngSetLastError(ERROR_INVALID_PARAMETER);
            goto Cleanup;
        }
        TargetCorners[Index].x = (LONG)Coordinate;

        Coordinate = (LONGLONG)TargetTransformed[Index].y +
                     (LONGLONG)DCDest->ptlDCOrig.y * 16 - 8;
        if (Coordinate < MinimumLong || Coordinate > MAXLONG)
        {
            EngSetLastError(ERROR_INVALID_PARAMETER);
            goto Cleanup;
        }
        TargetCorners[Index].y = (LONG)Coordinate;
    }

    Coordinate = (LONGLONG)TargetCorners[1].x +
                 TargetCorners[2].x - TargetCorners[0].x;
    if (Coordinate < MinimumLong || Coordinate > MAXLONG)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        goto Cleanup;
    }
    TargetCorners[3].x = (LONG)Coordinate;
    Coordinate = (LONGLONG)TargetCorners[1].y +
                 TargetCorners[2].y - TargetCorners[0].y;
    if (Coordinate < MinimumLong || Coordinate > MAXLONG)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        goto Cleanup;
    }
    TargetCorners[3].y = (LONG)Coordinate;

    SourcePoints[0].x = xSrc;
    SourcePoints[0].y = ySrc;
    SourcePoints[1].y = ySrc;
    SourcePoints[2].x = xSrc;
    if (!IntLPtoDP(DCSrc, SourcePoints, ARRAYSIZE(SourcePoints)))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        goto Cleanup;
    }
    for (Index = 0; Index < ARRAYSIZE(SourcePoints); ++Index)
    {
        Coordinate = (LONGLONG)SourcePoints[Index].x +
                     DCSrc->ptlDCOrig.x + ((DCSrc->pdcattr->dwLayout & LAYOUT_RTL) ? 1 : 0);
        if (Coordinate < MinimumLong || Coordinate > MAXLONG)
        {
            EngSetLastError(ERROR_INVALID_PARAMETER);
            goto Cleanup;
        }
        SourcePoints[Index].x = (LONG)Coordinate;
        Coordinate = (LONGLONG)SourcePoints[Index].y +
                     DCSrc->ptlDCOrig.y;
        if (Coordinate < MinimumLong || Coordinate > MAXLONG)
        {
            EngSetLastError(ERROR_INVALID_PARAMETER);
            goto Cleanup;
        }
        SourcePoints[Index].y = (LONG)Coordinate;
    }

    /* The source DC may scale, translate, or reflect, but not rotate/shear. */
    if (SourcePoints[1].y != SourcePoints[0].y ||
        SourcePoints[2].x != SourcePoints[0].x ||
        SourcePoints[1].x == SourcePoints[0].x ||
        SourcePoints[2].y == SourcePoints[0].y)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        goto Cleanup;
    }

    FlipX = SourcePoints[1].x < SourcePoints[0].x;
    FlipY = SourcePoints[2].y < SourcePoints[0].y;
    SourceRect.left = min(SourcePoints[0].x, SourcePoints[1].x);
    SourceRect.right = max(SourcePoints[0].x, SourcePoints[1].x);
    SourceRect.top = min(SourcePoints[0].y, SourcePoints[2].y);
    SourceRect.bottom = max(SourcePoints[0].y, SourcePoints[2].y);

    if (FlipX && FlipY)
    {
        TargetPoints[0] = TargetCorners[3];
        TargetPoints[1] = TargetCorners[2];
        TargetPoints[2] = TargetCorners[1];
    }
    else if (FlipX)
    {
        TargetPoints[0] = TargetCorners[1];
        TargetPoints[1] = TargetCorners[0];
        TargetPoints[2] = TargetCorners[3];
    }
    else if (FlipY)
    {
        TargetPoints[0] = TargetCorners[2];
        TargetPoints[1] = TargetCorners[3];
        TargetPoints[2] = TargetCorners[0];
    }
    else
    {
        TargetPoints[0] = TargetCorners[0];
        TargetPoints[1] = TargetCorners[1];
        TargetPoints[2] = TargetCorners[2];
    }

    MinX = min(min(TargetCorners[0].x, TargetCorners[1].x),
               min(TargetCorners[2].x, TargetCorners[3].x));
    MinY = min(min(TargetCorners[0].y, TargetCorners[1].y),
               min(TargetCorners[2].y, TargetCorners[3].y));
    MaxX = max(max(TargetCorners[0].x, TargetCorners[1].x),
               max(TargetCorners[2].x, TargetCorners[3].x));
    MaxY = max(max(TargetCorners[0].y, TargetCorners[1].y),
               max(TargetCorners[2].y, TargetCorners[3].y));
    DestRect.left = FXTOLFLOOR(MinX);
    DestRect.top = FXTOLFLOOR(MinY);
    DestRect.right = FXTOLCEILING(MaxX);
    DestRect.bottom = FXTOLCEILING(MaxY);
    if (DestRect.right < MAXLONG)
        DestRect.right++;
    if (DestRect.bottom < MAXLONG)
        DestRect.bottom++;

    if (DCDest->fs & (DC_ACCUM_APP | DC_ACCUM_WMGR))
        IntUpdateBoundsRect(DCDest, &DestRect);

    DC_vPrepareDCsForBlit(DCDest, &DestRect, DCSrc, &SourceRect);
    BitmapDest = DCDest->dclevel.pSurface;
    BitmapSrc = DCSrc->dclevel.pSurface;
    if (BitmapDest == NULL || BitmapSrc == NULL)
    {
        DC_vFinishBlit(DCDest, DCSrc);
        goto Cleanup;
    }

    EXLATEOBJ_vInitXlateFromDCsEx(&exlo, DCSrc, DCDest, crBackColor);
    XlateInitialized = TRUE;
    MaskPoint.x = xMask;
    MaskPoint.y = yMask;
    BrushOrigin = DCDest->ptlFillOrigin;
    Result = IntEngPlgBlt(&BitmapDest->SurfObj,
                          &BitmapSrc->SurfObj,
                          BitmapMask != NULL ? &BitmapMask->SurfObj : NULL,
                          (CLIPOBJ *)&DCDest->co,
                          &exlo.xlo,
                          &DCDest->dclevel.ca,
                          &BrushOrigin,
                          TargetPoints,
                          &SourceRect,
                          BitmapMask != NULL ? &MaskPoint : NULL,
                          DCDest->pdcattr->jStretchBltMode);
    DC_vFinishBlit(DCDest, DCSrc);

Cleanup:
    if (XlateInitialized)
        EXLATEOBJ_vCleanup(&exlo);
    DC_UnlockDc(DCSrc);
    DC_UnlockDc(DCDest);
    if (BitmapMask != NULL)
        SURFACE_ShareUnlockSurface(BitmapMask);
    return Result;
}

/* The target points are read from the caller once, so the black-out covers what was drawn */
BOOL
APIENTRY
NtGdiPlgBlt(
    IN HDC hdcTrg,
    IN LPPOINT pptlTrg,
    IN HDC hdcSrc,
    IN INT xSrc,
    IN INT ySrc,
    IN INT cxSrc,
    IN INT cySrc,
    IN HBITMAP hbmMask,
    IN INT xMask,
    IN INT yMask,
    IN DWORD crBackColor)
{
    POINTL Target[3];
    PREGION prgnExcluded;
    BOOL Ret;

    if (pptlTrg == NULL)
        return IntGdiPlgBlt(hdcTrg, NULL, hdcSrc, xSrc, ySrc, cxSrc, cySrc, hbmMask, xMask, yMask, crBackColor);

    _SEH2_TRY
    {
        ProbeForRead(pptlTrg, sizeof(Target), 1);
        RtlCopyMemory(Target, pptlTrg, sizeof(Target));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;

    IntCompositionMergeFrame(hdcTrg);
    prgnExcluded = UserCaptureExcludedRegion(hdcSrc);
    if (prgnExcluded != NULL && cxSrc > 0 && cySrc > 0)
    {
        /* Protected windows in the source are read through BitBlt first, which blacks out or leaves out each one */
        HDC hdcCopy = NtGdiCreateCompatibleDC(hdcSrc);
        HBITMAP hbmCopy = (hdcCopy != NULL) ? NtGdiCreateCompatibleBitmap(hdcSrc, cxSrc, cySrc) : NULL;
        HBITMAP hbmOld = (hbmCopy != NULL) ? NtGdiSelectBitmap(hdcCopy, hbmCopy) : NULL;
        BOOL Copied = FALSE;

        if (hbmOld != NULL && NtGdiBitBlt(hdcCopy, 0, 0, cxSrc, cySrc, hdcSrc, xSrc, ySrc, SRCCOPY, CLR_INVALID, 0))
        {
            Ret = IntGdiPlgBlt(hdcTrg, Target, hdcCopy, 0, 0, cxSrc, cySrc, hbmMask, xMask, yMask, crBackColor);
            Copied = TRUE;
        }
        if (hbmOld != NULL)
            NtGdiSelectBitmap(hdcCopy, hbmOld);
        if (hbmCopy != NULL)
            GreDeleteObject(hbmCopy);
        if (hdcCopy != NULL)
            NtGdiDeleteObjectApp(hdcCopy);
        if (Copied)
        {
            REGION_Delete(prgnExcluded);
            return Ret;
        }
    }

    Ret = IntGdiPlgBlt(hdcTrg, Target, hdcSrc, xSrc, ySrc, cxSrc, cySrc, hbmMask, xMask, yMask, crBackColor);
    if (prgnExcluded != NULL)
    {
        if (Ret)
            IntGdiBlackOutExcludedPlg(hdcTrg, Target, hdcSrc, xSrc, ySrc, cxSrc, cySrc, prgnExcluded);
        REGION_Delete(prgnExcluded);
    }
    return Ret;
}

static
BOOL
IntIsDeviceSpaceRect(
    _In_ const RECTL *prcl)
{
    return prcl->left >= MIN_COORD && prcl->left <= MAX_COORD &&
           prcl->top >= MIN_COORD && prcl->top <= MAX_COORD &&
           prcl->right >= MIN_COORD && prcl->right <= MAX_COORD &&
           prcl->bottom >= MIN_COORD && prcl->bottom <= MAX_COORD;
}

static
BOOL
IntStretchBltSpanReaches(
    _In_ LONG lStart,
    _In_ LONG lExtent,
    _In_ LONG lOrigin,
    _In_ LONG lClipStart,
    _In_ LONG lClipEnd)
{
    LONG lFirst, lLast;

    IntWrapStretchSpan((LONG)((ULONG)lStart + (ULONG)lOrigin), lExtent, &lFirst, &lLast);
    return IntStretchSpanOverlaps(lFirst, lLast, lClipStart, lClipEnd);
}

/* A source rectangle fails when one of its spans is wider than the limit and it overlaps the source surface */
static
BOOL
IntStretchBltSourceRejected(
    _In_ LONG xSrc,
    _In_ LONG cxSrc,
    _In_ LONG ySrc,
    _In_ LONG cySrc,
    _In_ const SIZEL *psizl)
{
    LONG xFirst, xLast, yFirst, yLast;

    IntWrapStretchSpan(xSrc, cxSrc, &xFirst, &xLast);
    IntWrapStretchSpan(ySrc, cySrc, &yFirst, &yLast);
    if (IntStretchSpanWidth(xFirst, xLast) <= MAX_STRETCH_EXTENT &&
        IntStretchSpanWidth(yFirst, yLast) <= MAX_STRETCH_EXTENT)
    {
        return FALSE;
    }
    return IntStretchSpanOverlaps(xFirst, xLast, 0, psizl->cx) &&
           IntStretchSpanOverlaps(yFirst, yLast, 0, psizl->cy);
}

/* A source span reaching outside the surface is clipped to it, and the clipped piece takes the matching
   share of the well-ordered destination span, whatever the mirroring; the piece keeps the orientation */
BOOL
IntClipStretchSourceSpan(
    _Inout_ LONG *plDst0,
    _Inout_ LONG *plDst1,
    _Inout_ LONG *plSrc0,
    _Inout_ LONG *plSrc1,
    _In_ LONG lSize)
{
    BOOL bDstFlip = (*plDst0 > *plDst1), bSrcFlip = (*plSrc0 > *plSrc1);
    LONGLONG d0 = bDstFlip ? *plDst1 : *plDst0, d1 = bDstFlip ? *plDst0 : *plDst1;
    LONGLONG s0 = bSrcFlip ? *plSrc1 : *plSrc0, s1 = bSrcFlip ? *plSrc0 : *plSrc1;
    LONGLONG cxDst = d1 - d0, cxSrc = s1 - s0, c0, c1, p0, p1;

    if (cxDst <= 0 || cxSrc <= 0 || (s0 >= 0 && s1 <= lSize))
        return TRUE;

    c0 = max(s0, 0);
    c1 = min(s1, (LONGLONG)lSize);
    if (c0 >= c1)
        return FALSE;

    /* A shrinking axis keeps the whole span; its cells whose sample lies outside the surface are not drawn */
    if (cxDst < cxSrc)
        return TRUE;

    p0 = d0 - IntFloorDiv(-(2 * (c0 - s0) * cxDst - cxSrc), 2 * cxSrc);
    p1 = d0 + IntFloorDiv((c1 - s0) * cxDst, cxSrc);
    if (p0 >= p1)
        return FALSE;
    ASSERT(p0 >= d0 && p1 <= d1);

    *plDst0 = (LONG)(bDstFlip ? p1 : p0);
    *plDst1 = (LONG)(bDstFlip ? p0 : p1);
    *plSrc0 = (LONG)(bSrcFlip ? c1 : c0);
    *plSrc1 = (LONG)(bSrcFlip ? c0 : c1);
    return TRUE;
}

BOOL
NTAPI
GreStretchBltMask(
    HDC hDCDest,
    INT XOriginDest,
    INT YOriginDest,
    INT WidthDest,
    INT HeightDest,
    HDC hDCSrc,
    INT XOriginSrc,
    INT YOriginSrc,
    INT WidthSrc,
    INT HeightSrc,
    DWORD dwRop4,
    IN DWORD dwBackColor,
    HDC hDCMask,
    INT XOriginMask,
    INT YOriginMask,
    BOOL bNoMirror,
    GDI_COPY_KIND Kind,
    PSURFACE Chrome,
    PSURFACE Backing)
{
    PDC DCDest;
    PDC DCSrc  = NULL;
    PDC DCMask = NULL;
    HDC ahDC[3];
    PGDIOBJ apObj[3];
    PDC_ATTR pdcattr;
    SURFACE *BitmapDest, *BitmapSrc = NULL;
    SURFACE *BitmapMask = NULL;
    RECTL DestRect;
    RECTL SourceRect;
    POINTL MaskPoint;
    BOOL Status = FALSE;
    EXLATEOBJ exlo;
    XLATEOBJ *XlateObj = NULL;
    POINTL BrushOrigin;
    BOOL UsesSource;
    BOOL UsesMask;
    ROP4 rop4;
    BOOL Case0000, Case0101, Case1010, CaseExcept;
    BOOL bHugeDest, bHugeSrc;
    BOOL bSampled;

    rop4 = WIN32_ROP4_TO_ENG_ROP4(dwRop4);

    UsesSource = ROP4_USES_SOURCE(rop4);
    UsesMask = ROP4_USES_MASK(rop4);

    if (0 == WidthDest || 0 == HeightDest || 0 == WidthSrc || 0 == HeightSrc)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return TRUE;
    }

    if (!hDCDest || (UsesSource && !hDCSrc) || (UsesMask && !hDCMask))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    ahDC[0] = hDCDest;
    ahDC[1] = UsesSource ? hDCSrc : NULL;
    ahDC[2] = UsesMask ? hDCMask : NULL;
    if (!GDIOBJ_bLockMultipleObjects(3, (HGDIOBJ*)ahDC, apObj, GDIObjType_DC_TYPE))
    {
        WARN("Invalid dc handle (dest=0x%p, src=0x%p) passed to GreStretchBltMask\n", hDCDest, hDCSrc);
        EngSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    DCDest = apObj[0];
    DCSrc = apObj[1];
    DCMask = apObj[2];

    if (DCDest->dctype == DCTYPE_INFO)
    {
        if(DCSrc) GDIOBJ_vUnlockObject(&DCSrc->BaseObject);
        if(DCMask) GDIOBJ_vUnlockObject(&DCMask->BaseObject);
        GDIOBJ_vUnlockObject(&DCDest->BaseObject);
        /* Yes, Windows really returns TRUE in this case */
        return TRUE;
    }

    if (UsesSource)
    {
        if (DCSrc->dctype == DCTYPE_INFO)
        {
            GDIOBJ_vUnlockObject(&DCDest->BaseObject);
            GDIOBJ_vUnlockObject(&DCSrc->BaseObject);
            if(DCMask) GDIOBJ_vUnlockObject(&DCMask->BaseObject);
            /* Yes, Windows really returns TRUE in this case */
            return TRUE;
        }
    }

    /* Oversized extents fail only when their wrapped spans reach the surface; otherwise nothing is drawn */
    /* FIXME: the span rules are measured with the identity mapping only */
    bHugeDest = WidthDest < -MAX_STRETCH_EXTENT || WidthDest > MAX_STRETCH_EXTENT ||
                HeightDest < -MAX_STRETCH_EXTENT || HeightDest > MAX_STRETCH_EXTENT;
    bHugeSrc = UsesSource &&
               (WidthSrc < -MAX_STRETCH_EXTENT || WidthSrc > MAX_STRETCH_EXTENT ||
                HeightSrc < -MAX_STRETCH_EXTENT || HeightSrc > MAX_STRETCH_EXTENT);
    if (bHugeDest)
    {
        if (DCDest->fs & DC_DIRTY_RAO)
            CLIPPING_UpdateGCRegion(DCDest);
        Status = !IntStretchBltSpanReaches(XOriginDest, WidthDest, DCDest->ptlDCOrig.x,
                                           DCDest->co.rclBounds.left, DCDest->co.rclBounds.right) ||
                 !IntStretchBltSpanReaches(YOriginDest, HeightDest, DCDest->ptlDCOrig.y,
                                           DCDest->co.rclBounds.top, DCDest->co.rclBounds.bottom);
    }
    else if (bHugeSrc)
    {
        Status = !DCSrc->dclevel.pSurface ||
                 !IntStretchBltSourceRejected(XOriginSrc, WidthSrc, YOriginSrc, HeightSrc,
                                              &DCSrc->dclevel.pSurface->SurfObj.sizlBitmap);
    }
    else
    {
        Status = TRUE;
    }

    if (bHugeDest || bHugeSrc ||
        XOriginDest < MIN_COORD || XOriginDest > MAX_COORD ||
        YOriginDest < MIN_COORD || YOriginDest > MAX_COORD ||
        XOriginSrc < MIN_COORD || XOriginSrc > MAX_COORD ||
        YOriginSrc < MIN_COORD || YOriginSrc > MAX_COORD)
    {
        goto unlock;
    }
    Status = FALSE;

    Case0000 = ((WidthDest < 0) && (HeightDest < 0) && (WidthSrc < 0) && (HeightSrc < 0));
    Case0101 = ((WidthDest < 0) && (HeightDest > 0) && (WidthSrc < 0) && (HeightSrc > 0));
    Case1010 = ((WidthDest > 0) && (HeightDest < 0) && (WidthSrc > 0) && (HeightSrc < 0));
    /* Paired negative extents copy without the mirror shift only when nothing is stretched */
    CaseExcept = (Case0000 || Case0101 || Case1010) &&
                 (abs(WidthDest) == abs(WidthSrc)) && (abs(HeightDest) == abs(HeightSrc)) &&
                 !((DCDest->pdcattr->dwLayout | (UsesSource ? DCSrc->pdcattr->dwLayout : 0)) & LAYOUT_RTL);

    pdcattr = DCDest->pdcattr;

    DestRect.left   = XOriginDest;
    DestRect.top    = YOriginDest;
    DestRect.right  = XOriginDest+WidthDest;
    DestRect.bottom = YOriginDest+HeightDest;

    /* Account for possible negative span values */
    if ((WidthDest < 0) && !CaseExcept)
    {
        DestRect.left++;
        DestRect.right++;
    }
    if ((HeightDest < 0) && !CaseExcept)
    {
        DestRect.top++;
        DestRect.bottom++;
    }

    IntLPtoDP(DCDest, (LPPOINT)&DestRect, 2);
    if (!IntIsDeviceSpaceRect(&DestRect))
    {
        Status = TRUE;
        goto unlock;
    }

    DestRect.left   += DCDest->ptlDCOrig.x;
    DestRect.top    += DCDest->ptlDCOrig.y;
    DestRect.right  += DCDest->ptlDCOrig.x;
    DestRect.bottom += DCDest->ptlDCOrig.y;

    /* LAYOUT_BITMAPORIENTATIONPRESERVED acts as a permanent NOMIRRORBITMAP */
    if (pdcattr->dwLayout & LAYOUT_BITMAPORIENTATIONPRESERVED)
        bNoMirror = TRUE;

    /* BitBlt from another mirrored DC and MaskBlt mirror nevertheless */
    if (Kind == GdiCopyMask || (Kind == GdiCopyBitBlt && UsesSource && (DCSrc->pdcattr->dwLayout & LAYOUT_RTL)))
        bNoMirror = FALSE;

    if (bNoMirror)
        IntCloseUnmirroredSpan(DCDest, WidthDest, &DestRect);
    else
        IntCloseMirroredSpan(DCDest, WidthDest, &DestRect);

    if (DCDest->fs & (DC_ACCUM_APP|DC_ACCUM_WMGR))
    {
       IntUpdateBoundsRect(DCDest, &DestRect);
    }

    SourceRect.left   = XOriginSrc;
    SourceRect.top    = YOriginSrc;
    SourceRect.right  = XOriginSrc+WidthSrc;
    SourceRect.bottom = YOriginSrc+HeightSrc;

    /* Account for possible negative span values */
    if ((WidthSrc < 0) && !CaseExcept)
    {
        SourceRect.left++;
        SourceRect.right++;
    }
    if ((HeightSrc < 0) && !CaseExcept)
    {
        SourceRect.top++;
        SourceRect.bottom++;
    }

    if (UsesSource)
    {
        IntLPtoDP(DCSrc, (LPPOINT)&SourceRect, 2);
        if (!IntIsDeviceSpaceRect(&SourceRect))
        {
            Status = TRUE;
            goto unlock;
        }
        IntCloseMirroredSpan(DCSrc, WidthSrc, &SourceRect);

        /* Two mirrored rectangles are a plain copy */
        if (!UsesMask && DestRect.left > DestRect.right && SourceRect.left > SourceRect.right)
        {
            IntSwapSpan(&DestRect);
            IntSwapSpan(&SourceRect);
        }

        SourceRect.left   += DCSrc->ptlDCOrig.x;
        SourceRect.top    += DCSrc->ptlDCOrig.y;
        SourceRect.right  += DCSrc->ptlDCOrig.x;
        SourceRect.bottom += DCSrc->ptlDCOrig.y;
    }

    /* bSampled is cleared when no destination pixel samples the source surface */
    /* TODO: clip masked stretches too, shifting the mask origin with the source */
    bSampled = !UsesSource || UsesMask || !DCSrc->dclevel.pSurface ||
               (IntClipStretchSourceSpan(&DestRect.left, &DestRect.right, &SourceRect.left, &SourceRect.right,
                                         DCSrc->dclevel.pSurface->SurfObj.sizlBitmap.cx) &&
                IntClipStretchSourceSpan(&DestRect.top, &DestRect.bottom, &SourceRect.top, &SourceRect.bottom,
                                         DCSrc->dclevel.pSurface->SurfObj.sizlBitmap.cy));

    BrushOrigin = DCDest->ptlFillOrigin;

    /* Only prepare Source and Dest, hdcMask represents a DIB */
    DC_vPrepareDCsForBlit(DCDest, &DestRect, DCSrc, &SourceRect);

    if (pdcattr->ulDirty_ & (DIRTY_FILL | DC_BRUSH_DIRTY))
        DC_vUpdateFillBrush(DCDest);

    /* Determine surfaces to be used in the bitblt */
    BitmapDest = DCDest->dclevel.pSurface;
    if (BitmapDest == NULL)
        goto failed;
    if (UsesSource)
    {
        BitmapSrc = DCSrc->dclevel.pSurface;
        if (BitmapSrc == NULL)
            goto failed;

        if (Chrome && BitmapSrc == Backing && BitmapSrc != BitmapDest)
        {
            const POINTL Origin = {0, 0};

            IntGdiCompositeChrome(Chrome, Backing, &Origin);
            BitmapSrc = Chrome;
        }

        /* Create the XLATEOBJ. */
        EXLATEOBJ_vInitXlateFromDCsEx(&exlo, DCSrc, DCDest, dwBackColor);
        XlateObj = &exlo.xlo;
    }

    /* Make mask surface for source surface */
    if (BitmapSrc && DCMask)
    {
        BitmapMask = DCMask->dclevel.pSurface;
        if (BitmapMask &&
            (BitmapMask->SurfObj.sizlBitmap.cx < WidthSrc ||
             BitmapMask->SurfObj.sizlBitmap.cy < HeightSrc))
        {
            WARN("%dx%d mask is smaller than %dx%d bitmap\n",
                    BitmapMask->SurfObj.sizlBitmap.cx, BitmapMask->SurfObj.sizlBitmap.cy,
                    WidthSrc, HeightSrc);
            EXLATEOBJ_vCleanup(&exlo);
            goto failed;
        }
        /* Create mask offset point */
        MaskPoint.x = XOriginMask;
        MaskPoint.y = YOriginMask;
        IntLPtoDP(DCMask, &MaskPoint, 1);
        MaskPoint.x += DCMask->ptlDCOrig.x;
        MaskPoint.y += DCMask->ptlDCOrig.y;
    }

    TRACE("Calling IntEngStrethBlt SourceRect: (%d,%d)-(%d,%d) and DestRect: (%d,%d)-(%d,%d).\n",
          SourceRect.left, SourceRect.top, SourceRect.right, SourceRect.bottom,
          DestRect.left, DestRect.top, DestRect.right, DestRect.bottom);

    /* Perform the bitblt operation */
    if (!bSampled)
    {
        Status = TRUE;
    }
    else if (!UsesSource && !UsesMask)
    {
        /* Pattern and destination rops involve no source, so there is
           nothing to stretch: this is a plain rect operation */
        RECTL rclDest = DestRect;
        RECTL_vMakeWellOrdered(&rclDest);
        Status = IntEngBitBlt(&BitmapDest->SurfObj,
                              NULL,
                              NULL,
                              (CLIPOBJ *)&DCDest->co,
                              NULL,
                              &rclDest,
                              NULL,
                              NULL,
                              &DCDest->eboFill.BrushObject,
                              &BrushOrigin,
                              rop4);
    }
    else
    {
        /* Note: StretchBlt does not apply the AND/OR stretch modes the way
           StretchDIBits does (32bpp shrinks point-sample on Windows), so
           the plain COLORONCOLOR path is used here */
        Status = IntEngStretchBlt(&BitmapDest->SurfObj,
                              BitmapSrc ? &BitmapSrc->SurfObj : NULL,
                              BitmapMask ? &BitmapMask->SurfObj : NULL,
                              (CLIPOBJ *)&DCDest->co,
                              XlateObj,
                              &DCDest->dclevel.ca,
                              &DestRect,
                              &SourceRect,
                              BitmapMask ? &MaskPoint : NULL,
                              &DCDest->eboFill.BrushObject,
                              &BrushOrigin,
                              pdcattr->jStretchBltMode,
                              rop4,
                              FALSE);
    }
    if (UsesSource)
    {
        EXLATEOBJ_vCleanup(&exlo);
    }

failed:
    DC_vFinishBlit(DCDest, DCSrc);
unlock:
    if (UsesSource)
    {
        DC_UnlockDc(DCSrc);
    }
    if (DCMask)
    {
        DC_UnlockDc(DCMask);
    }
    DC_UnlockDc(DCDest);

    return Status;
}


static
BOOL
IntGdiStretchBlt(
    _In_ HDC hDCDest,
    _In_ INT XOriginDest,
    _In_ INT YOriginDest,
    _In_ INT WidthDest,
    _In_ INT HeightDest,
    _In_ HDC hDCSrc,
    _In_ INT XOriginSrc,
    _In_ INT YOriginSrc,
    _In_ INT WidthSrc,
    _In_ INT HeightSrc,
    _In_ DWORD dwRop3,
    _In_ DWORD dwBackColor,
    _In_ GDI_COPY_KIND Kind)
{
    BOOL bNoMirror = (dwRop3 & NOMIRRORBITMAP) != 0;
    PREGION prgnExcluded = NULL;
    PSURFACE Chrome = NULL, Backing = NULL;
    BOOL Ret;

    IntCompositionMergeRect(hDCDest, XOriginDest, YOriginDest, WidthDest, HeightDest);
    IntCompositionPrepareScreenRead(hDCSrc);
    if (IntRop3UsesSource(dwRop3 & 0x00FF0000))
        prgnExcluded = UserCaptureExcludedRegion(hDCSrc);

    dwRop3 = dwRop3 & ~(NOMIRRORBITMAP|CAPTUREBLT);

    if (Kind != GdiCopyStretch && hDCSrc && hDCSrc != hDCDest && (dwRop3 & 0x00FFFFFF) == SRCCOPY)
        Chrome = IntCompositionReadChrome(hDCSrc, NULL, NULL, FALSE, &Backing, NULL);

    Ret = GreStretchBltMask(
                hDCDest,
                XOriginDest,
                YOriginDest,
                WidthDest,
                HeightDest,
                hDCSrc,
                XOriginSrc,
                YOriginSrc,
                WidthSrc,
                HeightSrc,
                MAKEROP4(dwRop3 & 0xFF0000, dwRop3),
                dwBackColor,
                NULL,
                0,
                0,
                bNoMirror,
                Kind,
                Chrome,
                Backing);
    if (Chrome)
    {
        SURFACE_ShareUnlockSurface(Chrome);
        GDIOBJ_vDereferenceObject(&Backing->BaseObject);
    }

    if (prgnExcluded != NULL)
    {
        if (Ret)
            IntGdiBlackOutExcluded(hDCDest, XOriginDest, YOriginDest, WidthDest, HeightDest,
                                   hDCSrc, XOriginSrc, YOriginSrc, WidthSrc, HeightSrc, prgnExcluded);
        REGION_Delete(prgnExcluded);
    }
    return Ret;
}

BOOL APIENTRY
NtGdiStretchBlt(
    HDC hDCDest,
    INT XOriginDest,
    INT YOriginDest,
    INT WidthDest,
    INT HeightDest,
    HDC hDCSrc,
    INT XOriginSrc,
    INT YOriginSrc,
    INT WidthSrc,
    INT HeightSrc,
    DWORD dwRop3,
    IN DWORD dwBackColor)
{
    return IntGdiStretchBlt(hDCDest, XOriginDest, YOriginDest, WidthDest, HeightDest,
                            hDCSrc, XOriginSrc, YOriginSrc, WidthSrc, HeightSrc,
                            dwRop3, dwBackColor, GdiCopyStretch);
}


BOOL FASTCALL
IntPatBlt(
    PDC pdc,
    INT XLeft,
    INT YLeft,
    INT Width,
    INT Height,
    DWORD dwRop3,
    PEBRUSHOBJ pebo)
{
    RECTL DestRect;
    SURFACE *psurf;
    POINTL BrushOrigin;
    BOOL ret;
    PBRUSH pbrush;

    ASSERT(pebo);
    pbrush = pebo->pbrush;
    ASSERT(pbrush);

    if (pbrush->flAttrs & BR_IS_NULL)
    {
        return TRUE;
    }

    if (Width >= 0)
    {
        DestRect.left = XLeft;
        DestRect.right = XLeft + Width;
    }
    else
    {
        DestRect.left = XLeft + Width;
        DestRect.right = XLeft;
    }

    if (Height >= 0)
    {
        DestRect.top = YLeft;
        DestRect.bottom = YLeft + Height;
    }
    else
    {
        DestRect.top = YLeft + Height;
        DestRect.bottom = YLeft;
    }

    IntLPtoDP(pdc, (LPPOINT)&DestRect, 2);

    if (DestRect.left > DestRect.right)
    {
        LONG lTmp = DestRect.left;
        DestRect.left = DestRect.right + 1;
        DestRect.right = lTmp + 1;
    }
    if (DestRect.top > DestRect.bottom)
    {
        LONG lTmp = DestRect.top;
        DestRect.top = DestRect.bottom + 1;
        DestRect.bottom = lTmp + 1;
    }

    DestRect.left   += pdc->ptlDCOrig.x;
    DestRect.top    += pdc->ptlDCOrig.y;
    DestRect.right  += pdc->ptlDCOrig.x;
    DestRect.bottom += pdc->ptlDCOrig.y;

    if (pdc->fs & (DC_ACCUM_APP|DC_ACCUM_WMGR))
    {
       IntUpdateBoundsRect(pdc, &DestRect);
    }

#ifdef _USE_DIBLIB_
    BrushOrigin.x = pdc->ptlFillOrigin.x + XLeft;
    BrushOrigin.y = pdc->ptlFillOrigin.y + YLeft;
#else
    BrushOrigin = pdc->ptlFillOrigin;
#endif

    DC_vPrepareDCsForBlit(pdc, &DestRect, NULL, NULL);

    psurf = pdc->dclevel.pSurface;
    ASSERT(psurf != NULL);

    ret = IntEngBitBlt(&psurf->SurfObj,
                       NULL,
                       NULL,
                       (CLIPOBJ *)&pdc->co,
                       NULL,
                       &DestRect,
                       NULL,
                       NULL,
                       &pebo->BrushObject,
                       &BrushOrigin,
                       WIN32_ROP3_TO_ENG_ROP4(dwRop3));

    DC_vFinishBlit(pdc, NULL);

    return ret;
}

BOOL FASTCALL
IntGdiPolyPatBlt(
    HDC hDC,
    DWORD dwRop,
    PPATRECT pRects,
    INT cRects,
    ULONG Reserved)
{
    INT i;
    PBRUSH pbrush;
    PDC pdc;
    EBRUSHOBJ eboFill;

    pdc = DC_LockDc(hDC);
    if (!pdc)
    {
        EngSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    if ((pdc->dctype == DCTYPE_INFO) || (pdc->dclevel.pSurface == NULL))
    {
        DC_UnlockDc(pdc);
        /* Yes, Windows really returns TRUE in this case */
        return TRUE;
    }

    for (i = 0; i < cRects; i++)
    {
        pbrush = BRUSH_ShareLockBrush(pRects->hBrush);

        /* Check if we could lock the brush */
        if (pbrush != NULL)
        {
            /* Initialize a brush object */
            EBRUSHOBJ_vInitFromDC(&eboFill, pbrush, pdc);
            if (pRects->hBrush == StockObjects[DC_BRUSH])
                EBRUSHOBJ_vSetSolidRGBColor(&eboFill, pdc->pdcattr->crBrushClr);

            IntPatBlt(
                pdc,
                pRects->r.left,
                pRects->r.top,
                pRects->r.right,
                pRects->r.bottom,
                dwRop,
                &eboFill);

            /* Cleanup the brush object and unlock the brush */
            EBRUSHOBJ_vCleanup(&eboFill);
            BRUSH_ShareUnlockBrush(pbrush);
        }
        pRects++;
    }

    DC_UnlockDc(pdc);

    return TRUE;
}

BOOL
APIENTRY
NtGdiPatBlt(
    _In_ HDC hdcDest,
    _In_ INT x,
    _In_ INT y,
    _In_ INT cx,
    _In_ INT cy,
    _In_ DWORD dwRop)
{
    BOOL bResult;
    PDC pdc;

    /* Convert the ROP3 to a ROP4 */
    dwRop = MAKEROP4(dwRop & 0xFF0000, dwRop);

    /* Check if the rop uses a source */
    if (WIN32_ROP4_USES_SOURCE(dwRop))
    {
        /* This is not possible */
        return FALSE;
    }

    IntCompositionMergeRect(hdcDest, x, y, cx, cy);
    /* Lock the DC */
    pdc = DC_LockDc(hdcDest);
    if (pdc == NULL)
    {
        EngSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    /* Check if the DC has no surface (empty mem or info DC) */
    if (pdc->dclevel.pSurface == NULL)
    {
        /* Nothing to do, Windows returns TRUE! */
        DC_UnlockDc(pdc);
        return TRUE;
    }

    /* Update the fill brush, if necessary */
    if (pdc->pdcattr->ulDirty_ & (DIRTY_FILL | DC_BRUSH_DIRTY))
        DC_vUpdateFillBrush(pdc);

    /* Call the internal function */
    bResult = IntPatBlt(pdc, x, y, cx, cy, dwRop, &pdc->eboFill);

    /* Unlock the DC and return the result */
    DC_UnlockDc(pdc);
    return bResult;
}

BOOL
APIENTRY
NtGdiPolyPatBlt(
    HDC hDC,
    DWORD dwRop,
    IN PPOLYPATBLT pRects,
    IN DWORD cRects,
    IN DWORD Mode)
{
    PPATRECT rb = NULL;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOL Ret;
    RECTL Bounds = {0, 0, 0, 0};
    DWORD i;

    if ((ULONG_PTR)cRects > MAXULONG_PTR / sizeof(PATRECT))
    {
        EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    if (cRects > 0)
    {
        rb = ExAllocatePoolWithTag(PagedPool, sizeof(PATRECT) * cRects, GDITAG_PLGBLT_DATA);
        if (!rb)
        {
            EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        _SEH2_TRY
        {
            ProbeForRead(pRects,
                cRects * sizeof(PATRECT),
                1);
            RtlCopyMemory(rb,
                pRects,
                cRects * sizeof(PATRECT));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(rb, GDITAG_PLGBLT_DATA);
            SetLastNtError(Status);
            return FALSE;
        }
    }

    for (i = 0; i < cRects; ++i)
    {
        RECTL Rect = {rb[i].r.left, rb[i].r.top, rb[i].r.left + rb[i].r.right, rb[i].r.top + rb[i].r.bottom};

        RECTL_vMakeWellOrdered(&Rect);
        RECTL_bUnionRect(&Bounds, &Bounds, &Rect);
    }
    if (cRects > 0)
        IntCompositionMergeFrameEx(hDC, &Bounds, FALSE);
    Ret = IntGdiPolyPatBlt(hDC, dwRop, rb, cRects, Mode);

    if (cRects > 0)
        ExFreePoolWithTag(rb, GDITAG_PLGBLT_DATA);

    return Ret;
}

static
BOOL
FASTCALL
REGION_LPTODP(
    _In_ PDC pdc,
    _Inout_ PREGION prgnDest,
    _In_ PREGION prgnSrc)
{
    if (IntGdiCombineRgn(prgnDest, prgnSrc, NULL, RGN_COPY) == ERROR)
        return FALSE;

    return REGION_bXformRgn(prgnDest, DC_pmxWorldToDevice(pdc));
}

BOOL
APIENTRY
IntGdiBitBltRgn(
    _In_ PDC pdc,
    _In_ PREGION prgn,
    _In_opt_ BRUSHOBJ *pbo,
    _In_opt_ POINTL *pptlBrush,
    _In_ ROP4 rop4)
{
    PREGION prgnClip;
    XCLIPOBJ xcoClip;
    BOOL bResult;
    NT_ASSERT((pdc != NULL) && (prgn != NULL));

    /* Check if we have a surface */
    if (pdc->dclevel.pSurface == NULL)
    {
        return TRUE;
    }

    /* Create an empty clip region */
    prgnClip = IntSysCreateRectpRgn(0, 0, 0, 0);
    if (prgnClip == NULL)
    {
        return FALSE;
    }

    /* Transform given region into device coordinates */
    if (!REGION_LPTODP(pdc, prgnClip, prgn))
    {
        REGION_Delete(prgnClip);
        return FALSE;
    }

    /* Intersect with the system or RAO region (these are (atm) without DC-origin) */
    if (pdc->prgnRao)
        IntGdiCombineRgn(prgnClip, prgnClip, pdc->prgnRao, RGN_AND);
    else
        IntGdiCombineRgn(prgnClip, prgnClip, pdc->prgnVis, RGN_AND);

    /* Now account for the DC-origin */
    if (!REGION_bOffsetRgn(prgnClip, pdc->ptlDCOrig.x, pdc->ptlDCOrig.y))
    {
        REGION_Delete(prgnClip);
        return FALSE;
    }

    if (pdc->fs & (DC_ACCUM_APP|DC_ACCUM_WMGR))
    {
        RECTL rcrgn;
        REGION_GetRgnBox(prgnClip, &rcrgn);
        IntUpdateBoundsRect(pdc, &rcrgn);
    }

    /* Prepare the DC */
    DC_vPrepareDCsForBlit(pdc, &prgnClip->rdh.rcBound, NULL, NULL);

    /* Initialize a clip object */
    IntEngInitClipObj(&xcoClip);
    IntEngUpdateClipRegion(&xcoClip,
                           prgnClip->rdh.nCount,
                           prgnClip->Buffer,
                           &prgnClip->rdh.rcBound);

    /* Call the Eng or Drv function */
    bResult = IntEngBitBlt(&pdc->dclevel.pSurface->SurfObj,
                           NULL,
                           NULL,
                           (CLIPOBJ *)&xcoClip,
                           NULL,
                           &prgnClip->rdh.rcBound,
                           NULL,
                           NULL,
                           pbo,
                           pptlBrush,
                           rop4);

    /* Cleanup */
    DC_vFinishBlit(pdc, NULL);
    REGION_Delete(prgnClip);
    IntEngFreeClipResources(&xcoClip);

    /* Return the result */
    return bResult;
}

BOOL
IntGdiFillRgn(
    _In_ PDC pdc,
    _In_ PREGION prgn,
    _In_opt_ PBRUSH pbrFill)
{
    PREGION prgnClip;
    XCLIPOBJ xcoClip;
    EBRUSHOBJ eboFill;
    BRUSHOBJ *pbo;
    BOOL bRet;
    DWORD rop2Fg;
    MIX mix;
    NT_ASSERT((pdc != NULL) && (prgn != NULL));

    if (pdc->dclevel.pSurface == NULL)
    {
        return TRUE;
    }

    prgnClip = IntSysCreateRectpRgn(0, 0, 0, 0);
    if (prgnClip == NULL)
    {
        return FALSE;
    }

    /* Transform region into device coordinates */
    if (!REGION_LPTODP(pdc, prgnClip, prgn))
    {
        REGION_Delete(prgnClip);
        return FALSE;
    }

    /* Intersect with the system or RAO region (these are (atm) without DC-origin) */
    if (pdc->prgnRao)
        IntGdiCombineRgn(prgnClip, prgnClip, pdc->prgnRao, RGN_AND);
    else
        IntGdiCombineRgn(prgnClip, prgnClip, pdc->prgnVis, RGN_AND);

    /* Now account for the DC-origin */
    if (!REGION_bOffsetRgn(prgnClip, pdc->ptlDCOrig.x, pdc->ptlDCOrig.y))
    {
        REGION_Delete(prgnClip);
        return FALSE;
    }

    if (pdc->fs & (DC_ACCUM_APP|DC_ACCUM_WMGR))
    {
        RECTL rcrgn;
        REGION_GetRgnBox(prgnClip, &rcrgn);
        IntUpdateBoundsRect(pdc, &rcrgn);
    }

    IntEngInitClipObj(&xcoClip);
    IntEngUpdateClipRegion(&xcoClip,
                           prgnClip->rdh.nCount,
                           prgnClip->Buffer,
                           &prgnClip->rdh.rcBound );

    /* Get the FG rop and create a MIX based on the BK mode */
    rop2Fg = FIXUP_ROP2(pdc->pdcattr->jROP2);
    mix = rop2Fg | (pdc->pdcattr->jBkMode == OPAQUE ? rop2Fg : R2_NOP) << 8;

    /* Prepare DC for blit */
    DC_vPrepareDCsForBlit(pdc, &prgnClip->rdh.rcBound, NULL, NULL);

    /* Check if we have a fill brush */
    if (pbrFill != NULL)
    {
        /* Initialize the brush object */
        /// \todo Check parameters
        EBRUSHOBJ_vInit(&eboFill, pbrFill, pdc->dclevel.pSurface, 0x00FFFFFF, 0, NULL);
        pbo = &eboFill.BrushObject;
    }
    else
    {
        /* Update the fill brush if needed */
        if (pdc->pdcattr->ulDirty_ & (DIRTY_FILL | DC_BRUSH_DIRTY))
            DC_vUpdateFillBrush(pdc);

        /* Use the DC brush object */
        pbo = &pdc->eboFill.BrushObject;
    }

    /* Call the internal function */
    bRet = IntEngPaint(&pdc->dclevel.pSurface->SurfObj,
                       (CLIPOBJ *)&xcoClip,
                       pbo,
                       &pdc->ptlFillOrigin,
                       mix);

    DC_vFinishBlit(pdc, NULL);
    REGION_Delete(prgnClip);
    IntEngFreeClipResources(&xcoClip);

    // Fill the region
    return bRet;
}

BOOL
FASTCALL
IntGdiPaintRgn(
    _In_ PDC pdc,
    _In_ PREGION prgn)
{
    return IntGdiFillRgn(pdc, prgn, NULL);
}

BOOL
APIENTRY
NtGdiFillRgn(
    _In_ HDC hdc,
    _In_ HRGN hrgn,
    _In_ HBRUSH hbrush)
{
    PDC pdc;
    PREGION prgn;
    PBRUSH pbrFill;
    BOOL bResult;

    IntCompositionMergeFrame(hdc);
    /* Lock the DC */
    pdc = DC_LockDc(hdc);
    if (pdc == NULL)
    {
        ERR("Failed to lock hdc %p\n", hdc);
        return FALSE;
    }

    /* Check if the DC has no surface (empty mem or info DC) */
    if (pdc->dclevel.pSurface == NULL)
    {
        DC_UnlockDc(pdc);
        return TRUE;
    }

    /* Lock the region */
    prgn = REGION_LockRgn(hrgn);
    if (prgn == NULL)
    {
        ERR("Failed to lock hrgn %p\n", hrgn);
        DC_UnlockDc(pdc);
        return FALSE;
    }

    /* Lock the brush */
    pbrFill = BRUSH_ShareLockBrush(hbrush);
    if (pbrFill == NULL)
    {
        ERR("Failed to lock hbrush %p\n", hbrush);
        REGION_UnlockRgn(prgn);
        DC_UnlockDc(pdc);
        return FALSE;
    }

    /* Call the internal function */
    bResult = IntGdiFillRgn(pdc, prgn, pbrFill);

    /* Cleanup locks */
    BRUSH_ShareUnlockBrush(pbrFill);
    REGION_UnlockRgn(prgn);
    DC_UnlockDc(pdc);

    return bResult;
}

BOOL
APIENTRY
NtGdiFrameRgn(
    _In_ HDC hdc,
    _In_ HRGN hrgn,
    _In_ HBRUSH hbrush,
    _In_ INT xWidth,
    _In_ INT yHeight)
{
    HRGN hrgnFrame;
    BOOL bResult;

    hrgnFrame = GreCreateFrameRgn(hrgn, xWidth, yHeight);
    if (hrgnFrame == NULL)
    {
        return FALSE;
    }

    bResult = NtGdiFillRgn(hdc, hrgnFrame, hbrush);

    GreDeleteObject(hrgnFrame);
    return bResult;
}

BOOL
APIENTRY
NtGdiInvertRgn(
    _In_ HDC hdc,
    _In_ HRGN hrgn)
{
    BOOL bResult;
    PDC pdc;
    PREGION prgn;

    IntCompositionMergeFrame(hdc);
    /* Lock the DC */
    pdc = DC_LockDc(hdc);
    if (pdc == NULL)
    {
        EngSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    /* Check if the DC has no surface (empty mem or info DC) */
    if (pdc->dclevel.pSurface == NULL)
    {
        /* Nothing to do, Windows returns TRUE! */
        DC_UnlockDc(pdc);
        return TRUE;
    }

    /* Lock the region */
    prgn = REGION_LockRgn(hrgn);
    if (prgn == NULL)
    {
        DC_UnlockDc(pdc);
        return FALSE;
    }

    /* Call the internal function */
    bResult = IntGdiBitBltRgn(pdc,
                              prgn,
                              NULL, // pbo
                              NULL, // pptlBrush,
                              ROP4_DSTINVERT);

    /* Unlock the region and DC and return the result */
    REGION_UnlockRgn(prgn);
    DC_UnlockDc(pdc);
    return bResult;
}

COLORREF
APIENTRY
NtGdiSetPixel(
    _In_ HDC hdc,
    _In_ INT x,
    _In_ INT y,
    _In_ COLORREF crColor)
{
    PDC pdc;
    ULONG iOldColor, iSolidColor;
    BOOL bResult;
    PEBRUSHOBJ pebo;
    ULONG ulDirty;
    EXLATEOBJ exlo;
    POINTL ptl;

    IntCompositionMergeRect(hdc, x, y, 1, 1);
    /* Lock the DC */
    pdc = DC_LockDc(hdc);
    if (!pdc)
    {
        return CLR_INVALID;
    }

    /* Check if the DC has no surface (empty mem or info DC) */
    if (pdc->dclevel.pSurface == NULL)
    {
        /* Fail! */
        DC_UnlockDc(pdc);
        return CLR_INVALID;
    }

    /* Fail if the transformed pixel lies outside the target surface. */
    ptl.x = x;
    ptl.y = y;
    IntLPtoDP(pdc, &ptl, 1);
    ptl.x += pdc->ptlDCOrig.x;
    ptl.y += pdc->ptlDCOrig.y;
    if ((ptl.x < 0) || (ptl.y < 0) ||
        (ptl.x >= pdc->dclevel.pSurface->SurfObj.sizlBitmap.cx) ||
        (ptl.y >= pdc->dclevel.pSurface->SurfObj.sizlBitmap.cy))
    {
        DC_UnlockDc(pdc);
        return CLR_INVALID;
    }

    if (pdc->fs & (DC_ACCUM_APP|DC_ACCUM_WMGR))
    {
       RECTL rcDst;

       RECTL_vSetRect(&rcDst, x, y, x+1, y+1);

       IntLPtoDP(pdc, (LPPOINT)&rcDst, 2);

       rcDst.left   += pdc->ptlDCOrig.x;
       rcDst.top    += pdc->ptlDCOrig.y;
       rcDst.right  += pdc->ptlDCOrig.x;
       rcDst.bottom += pdc->ptlDCOrig.y;

       IntUpdateBoundsRect(pdc, &rcDst);
    }

    /* Translate the color to the target format */
    iSolidColor = TranslateCOLORREF(pdc, crColor);
    if (((crColor & 0x10FF0000) == 0x10FF0000) &&
        !(pdc->dclevel.pSurface->ppal->flFlags & PAL_INDEXED))
    {
        iSolidColor = 0;
    }

    /* Use the DC's text brush, which is always a solid brush */
    pebo = &pdc->eboText;

    /* Save the old solid color and set the one for the pixel */
    iOldColor = EBRUSHOBJ_iSetSolidColor(pebo, iSolidColor);

    /* Save dirty flags and reset dirty text brush flag */
    ulDirty = pdc->pdcattr->ulDirty_;
    pdc->pdcattr->ulDirty_ &= ~DIRTY_TEXT;

    /* Honor the DC's ROP2 mix mode. */
    bResult = IntPatBlt(pdc, x, y, 1, 1,
                        (DWORD)gajRop2ToRop3[(pdc->pdcattr->jROP2 - 1) & 0xF] << 16,
                        pebo);

    /* Restore old text brush color and dirty flags */
    EBRUSHOBJ_iSetSolidColor(pebo, iOldColor);
    pdc->pdcattr->ulDirty_ = ulDirty;

    /// FIXME: we shouldn't dereference pSurface while the PDEV is not locked!
    /* Initialize an XLATEOBJ from the target surface to RGB without using BkColor */
    EXLATEOBJ_vInitialize(&exlo,
                          pdc->dclevel.pSurface->ppal,
                          &gpalRGB,
                          CLR_INVALID,
                          CLR_INVALID,
                          CLR_INVALID);

    /* Translate the color back to RGB */
    crColor = XLATEOBJ_iXlate(&exlo.xlo, iSolidColor);

    /* Cleanup and return the target format color */
    EXLATEOBJ_vCleanup(&exlo);

    /* Unlock the DC */
    DC_UnlockDc(pdc);

    /* Return the new RGB color or CLR_INVALID (-1) on failure */
    return bResult ? crColor : CLR_INVALID;
}

static
COLORREF
IntGdiGetPixel(
    _In_ HDC hdc,
    _In_ INT x,
    _In_ INT y)
{
    PDC pdc;
    ULONG ulRGBColor = CLR_INVALID;
    BOOL Prepared = FALSE;
    POINTL ptlSrc;
    RECT rcDest;
    PSURFACE psurfSrc, psurfDest, Chrome, Backing;

    ptlSrc.x = x;
    ptlSrc.y = y;
    Chrome = IntCompositionReadChrome(hdc, &ptlSrc, NULL, FALSE, &Backing, NULL);
    IntCompositionPrepareScreenRead(hdc);

    /* Lock the DC */
    pdc = DC_LockDc(hdc);
    if (!pdc)
    {
        if (Chrome)
        {
            SURFACE_ShareUnlockSurface(Chrome);
            GDIOBJ_vDereferenceObject(&Backing->BaseObject);
        }
        EngSetLastError(ERROR_INVALID_HANDLE);
        return CLR_INVALID;
    }

    /* Check if the DC has no surface (empty mem or info DC) */
    if (pdc->dclevel.pSurface == NULL)
    {
        /* Fail! */
        goto leave;
    }

    /* Get the logical coordinates */
    ptlSrc.x = x;
    ptlSrc.y = y;

    /* Translate coordinates to device coordinates */
    IntLPtoDP(pdc, &ptlSrc, 1);
    ptlSrc.x += pdc->ptlDCOrig.x;
    ptlSrc.y += pdc->ptlDCOrig.y;

    rcDest.left = ptlSrc.x;
    rcDest.top = ptlSrc.y;
    rcDest.right = ptlSrc.x + 1;
    rcDest.bottom = ptlSrc.y + 1;

    /* Prepare DC for blit */
    DC_vPrepareDCsForBlit(pdc, &rcDest, NULL, NULL);
    Prepared = TRUE;

    {
        PREGION prgnDC = pdc->prgnRao ? pdc->prgnRao : pdc->prgnVis;

        if (prgnDC &&
            !REGION_PtInRegion(prgnDC, ptlSrc.x - pdc->ptlDCOrig.x, ptlSrc.y - pdc->ptlDCOrig.y))
        {
            goto leave;
        }
    }

    /* Check if the pixel is outside the surface */
    psurfSrc = pdc->dclevel.pSurface;
    if ((ptlSrc.x >= psurfSrc->SurfObj.sizlBitmap.cx) ||
        (ptlSrc.y >= psurfSrc->SurfObj.sizlBitmap.cy) ||
        (ptlSrc.x < 0) ||
        (ptlSrc.y < 0))
    {
        /* Fail! */
        goto leave;
    }

    if (Chrome && psurfSrc == Backing)
    {
        IntGdiCompositeChrome(Chrome, Backing, &ptlSrc);
        psurfSrc = Chrome;
        ptlSrc.x = ptlSrc.y = 0;
    }

    /* Allocate a surface */
    psurfDest = SURFACE_AllocSurface(STYPE_BITMAP,
                                     1,
                                     1,
                                     BMF_32BPP,
                                     0,
                                     0,
                                     0,
                                     &ulRGBColor);
    if (psurfDest)
    {
        RECTL rclDest = {0, 0, 1, 1};
        EXLATEOBJ exlo;

        /* Translate from the source palette to RGB color without BkColor */
        EXLATEOBJ_vInitialize(&exlo,
                              pdc->dclevel.pSurface->ppal,
                              &gpalRGB,
                              CLR_INVALID,
                              CLR_INVALID,
                              CLR_INVALID);

        /* Call the copy bits function */
        IntEngCopyBits(&psurfDest->SurfObj,
                       &psurfSrc->SurfObj,
                       NULL,
                       &exlo.xlo,
                       &rclDest,
                       &ptlSrc);

        /* Cleanup the XLATEOBJ */
        EXLATEOBJ_vCleanup(&exlo);

        /* Delete the surface */
        GDIOBJ_vDeleteObject(&psurfDest->BaseObject);

        /* The top byte is zero */
        ulRGBColor &= 0x00FFFFFF;
    }

leave:

    /* GetPixel only read the surface. Release the prepared DC without
     * scheduling a new composition of an unchanged window or desktop. */
    if (Prepared)
        DC_vFinishRead(pdc);
    DC_UnlockDc(pdc);
    if (Chrome)
    {
        SURFACE_ShareUnlockSurface(Chrome);
        GDIOBJ_vDereferenceObject(&Backing->BaseObject);
    }

    /* Return the new RGB color or -1 on failure */
    return ulRGBColor;
}

COLORREF
APIENTRY
NtGdiGetPixel(
    _In_ HDC hdc,
    _In_ INT x,
    _In_ INT y)
{
    PREGION prgnExcluded;
    POINTL ptl;
    COLORREF Color;
    PDC pdc;

    prgnExcluded = UserCaptureExcludedRegion(hdc);
    Color = IntGdiGetPixel(hdc, x, y);
    if (prgnExcluded == NULL)
        return Color;

    pdc = (Color != CLR_INVALID) ? DC_LockDc(hdc) : NULL;
    if (pdc != NULL)
    {
        ptl.x = x;
        ptl.y = y;
        IntLPtoDP(pdc, &ptl, 1);
        ptl.x += pdc->ptlDCOrig.x;
        ptl.y += pdc->ptlDCOrig.y;
        DC_UnlockDc(pdc);
        if (REGION_PtInRegion(prgnExcluded, ptl.x, ptl.y))
        {
            PREGION prgnRestore = UserCaptureExcludeFromCaptureRegion(hdc);

            Color = RGB(0, 0, 0);
            if (prgnRestore != NULL)
            {
                if (REGION_PtInRegion(prgnRestore, ptl.x, ptl.y))
                    Color = UserCaptureExcludedPixel(ptl.x, ptl.y);
                REGION_Delete(prgnRestore);
            }
        }
    }
    REGION_Delete(prgnExcluded);
    return Color;
}
