/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The engine callbacks of user-mode printer drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/*
 * TODO: user-mode printer drivers. These services hand the engine to a printer
 * driver running in a user process on the objects the kernel lent it; LiberNT
 * lends none yet (NtGdiSetPUMPDOBJ fails), so every call names an object that
 * does not exist and fails.
 */

#include "engfullp.h"

BOOL
APIENTRY
NtGdiBRUSHOBJ_DeleteRbrush(
    BRUSHOBJ *pbo,
    BRUSHOBJ *pboB)
{
    UNREFERENCED_PARAMETER(pbo);
    UNREFERENCED_PARAMETER(pboB);
    return FALSE;
}

HANDLE
APIENTRY
NtGdiBRUSHOBJ_hGetColorTransform(
    BRUSHOBJ *pbo)
{
    UNREFERENCED_PARAMETER(pbo);
    return NULL;
}

PVOID
APIENTRY
NtGdiBRUSHOBJ_pvAllocRbrush(
    BRUSHOBJ *pbo,
    ULONG cj)
{
    UNREFERENCED_PARAMETER(pbo);
    UNREFERENCED_PARAMETER(cj);
    return NULL;
}

PVOID
APIENTRY
NtGdiBRUSHOBJ_pvGetRbrush(
    BRUSHOBJ *pbo)
{
    UNREFERENCED_PARAMETER(pbo);
    return NULL;
}

ULONG
APIENTRY
NtGdiBRUSHOBJ_ulGetBrushColor(
    BRUSHOBJ *pbo)
{
    UNREFERENCED_PARAMETER(pbo);
    return 0;
}

BOOL
APIENTRY
NtGdiCLIPOBJ_bEnum(
    CLIPOBJ *pco,
    ULONG cj,
    ULONG *pul)
{
    UNREFERENCED_PARAMETER(pco);
    UNREFERENCED_PARAMETER(cj);
    UNREFERENCED_PARAMETER(pul);
    return FALSE;
}

ULONG
APIENTRY
NtGdiCLIPOBJ_cEnumStart(
    CLIPOBJ *pco,
    BOOL bAll,
    ULONG iType,
    ULONG iDirection,
    ULONG cLimit)
{
    UNREFERENCED_PARAMETER(pco);
    UNREFERENCED_PARAMETER(bAll);
    UNREFERENCED_PARAMETER(iType);
    UNREFERENCED_PARAMETER(iDirection);
    UNREFERENCED_PARAMETER(cLimit);
    return 0;
}

PATHOBJ *
APIENTRY
NtGdiCLIPOBJ_ppoGetPath(
    CLIPOBJ *pco)
{
    UNREFERENCED_PARAMETER(pco);
    return NULL;
}

BOOL
APIENTRY
NtGdiEngAlphaBlend(
    SURFOBJ *psoDest,
    SURFOBJ *psoSrc,
    CLIPOBJ *pco,
    XLATEOBJ *pxlo,
    RECTL *prclDest,
    RECTL *prclSrc,
    BLENDOBJ *pBlendObj)
{
    UNREFERENCED_PARAMETER(psoDest);
    UNREFERENCED_PARAMETER(psoSrc);
    UNREFERENCED_PARAMETER(pco);
    UNREFERENCED_PARAMETER(pxlo);
    UNREFERENCED_PARAMETER(prclDest);
    UNREFERENCED_PARAMETER(prclSrc);
    UNREFERENCED_PARAMETER(pBlendObj);
    return FALSE;
}

BOOL
APIENTRY
NtGdiEngAssociateSurface(
    HSURF hsurf,
    HDEV hdev,
    FLONG flHooks)
{
    UNREFERENCED_PARAMETER(hsurf);
    UNREFERENCED_PARAMETER(hdev);
    UNREFERENCED_PARAMETER(flHooks);
    return FALSE;
}

BOOL
APIENTRY
NtGdiEngBitBlt(
    SURFOBJ *psoDst,
    SURFOBJ *psoSrc,
    SURFOBJ *psoMask,
    CLIPOBJ *pco,
    XLATEOBJ *pxlo,
    RECTL *prclDst,
    POINTL *pptlSrc,
    POINTL *pptlMask,
    BRUSHOBJ *pbo,
    POINTL *pptlBrush,
    ROP4 rop4)
{
    UNREFERENCED_PARAMETER(psoDst);
    UNREFERENCED_PARAMETER(psoSrc);
    UNREFERENCED_PARAMETER(psoMask);
    UNREFERENCED_PARAMETER(pco);
    UNREFERENCED_PARAMETER(pxlo);
    UNREFERENCED_PARAMETER(prclDst);
    UNREFERENCED_PARAMETER(pptlSrc);
    UNREFERENCED_PARAMETER(pptlMask);
    UNREFERENCED_PARAMETER(pbo);
    UNREFERENCED_PARAMETER(pptlBrush);
    UNREFERENCED_PARAMETER(rop4);
    return FALSE;
}

BOOL
APIENTRY
NtGdiEngCheckAbort(
    SURFOBJ *pso)
{
    UNREFERENCED_PARAMETER(pso);
    return FALSE;
}

FD_GLYPHSET *
APIENTRY
NtGdiEngComputeGlyphSet(
    INT nCodePage,
    INT nFirstChar,
    INT cChars)
{
    UNREFERENCED_PARAMETER(nCodePage);
    UNREFERENCED_PARAMETER(nFirstChar);
    UNREFERENCED_PARAMETER(cChars);
    return NULL;
}

BOOL
APIENTRY
NtGdiEngCopyBits(
    SURFOBJ *psoDst,
    SURFOBJ *psoSrc,
    CLIPOBJ *pco,
    XLATEOBJ *pxlo,
    RECTL *prclDst,
    POINTL *pptlSrc)
{
    UNREFERENCED_PARAMETER(psoDst);
    UNREFERENCED_PARAMETER(psoSrc);
    UNREFERENCED_PARAMETER(pco);
    UNREFERENCED_PARAMETER(pxlo);
    UNREFERENCED_PARAMETER(prclDst);
    UNREFERENCED_PARAMETER(pptlSrc);
    return FALSE;
}

HBITMAP
APIENTRY
NtGdiEngCreateBitmap(
    SIZEL sizl,
    LONG lWidth,
    ULONG iFormat,
    FLONG fl,
    PVOID pvBits)
{
    UNREFERENCED_PARAMETER(sizl);
    UNREFERENCED_PARAMETER(lWidth);
    UNREFERENCED_PARAMETER(iFormat);
    UNREFERENCED_PARAMETER(fl);
    UNREFERENCED_PARAMETER(pvBits);
    return NULL;
}

CLIPOBJ *
APIENTRY
NtGdiEngCreateClip(VOID)
{
    return NULL;
}

HBITMAP
APIENTRY
NtGdiEngCreateDeviceBitmap(
    DHSURF dhsurf,
    SIZEL sizl,
    ULONG iFormatCompat)
{
    UNREFERENCED_PARAMETER(dhsurf);
    UNREFERENCED_PARAMETER(sizl);
    UNREFERENCED_PARAMETER(iFormatCompat);
    return NULL;
}

HSURF
APIENTRY
NtGdiEngCreateDeviceSurface(
    DHSURF dhsurf,
    SIZEL sizl,
    ULONG iFormatCompat)
{
    UNREFERENCED_PARAMETER(dhsurf);
    UNREFERENCED_PARAMETER(sizl);
    UNREFERENCED_PARAMETER(iFormatCompat);
    return NULL;
}

HPALETTE
APIENTRY
NtGdiEngCreatePalette(
    ULONG iMode,
    ULONG cColors,
    ULONG *pulColors,
    FLONG flRed,
    FLONG flGreen,
    FLONG flBlue)
{
    PULONG Colors = NULL;
    HPALETTE Handle;
    PVOID Object;

    PAGED_CODE();

    if (iMode == PAL_INDEXED)
    {
        if (cColors == 0 || cColors > 256)
            return NULL;
        Colors = ExAllocatePoolWithTag(PagedPool, cColors * sizeof(ULONG), W32K_TAG_DRAW);
        if (Colors == NULL)
            return NULL;
        _SEH2_TRY
        {
            ProbeForRead(pulColors, cColors * sizeof(ULONG), sizeof(ULONG));
            RtlCopyMemory(Colors, pulColors, cColors * sizeof(ULONG));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            ExFreePoolWithTag(Colors, W32K_TAG_DRAW);
            _SEH2_YIELD(return NULL);
        }
        _SEH2_END;
    }
    Handle = EngCreatePalette(iMode, cColors, Colors, flRed, flGreen, flBlue);
    if (Colors != NULL)
        ExFreePoolWithTag(Colors, W32K_TAG_DRAW);
    if (Handle == NULL)
        return NULL;
    Object = W32kReferenceGdiHandle(Handle, W32kGdiTypePalette);
    if (Object == NULL)
        return NULL;
    W32kSetGdiOwner(Object, PsGetCurrentProcessId());
    W32kDereferenceGdiObject(Object);
    return Handle;
}

NTSTATUS
APIENTRY
NtGdiEngDeleteClip(
    CLIPOBJ *pco)
{
    UNREFERENCED_PARAMETER(pco);
    return STATUS_NOT_SUPPORTED;
}

BOOL
APIENTRY
NtGdiEngDeletePalette(
    HPALETTE hPal)
{
    UNREFERENCED_PARAMETER(hPal);
    return FALSE;
}

NTSTATUS
APIENTRY
NtGdiEngDeletePath(
    PATHOBJ *ppo)
{
    UNREFERENCED_PARAMETER(ppo);
    return STATUS_NOT_SUPPORTED;
}

BOOL
APIENTRY
NtGdiEngDeleteSurface(
    HSURF hsurf)
{
    UNREFERENCED_PARAMETER(hsurf);
    return FALSE;
}

BOOL
APIENTRY
NtGdiEngEraseSurface(
    SURFOBJ *pso,
    RECTL *prcl,
    ULONG iColor)
{
    UNREFERENCED_PARAMETER(pso);
    UNREFERENCED_PARAMETER(prcl);
    UNREFERENCED_PARAMETER(iColor);
    return FALSE;
}

BOOL
APIENTRY
NtGdiEngFillPath(
    SURFOBJ *pso,
    PATHOBJ *ppo,
    CLIPOBJ *pco,
    BRUSHOBJ *pbo,
    POINTL *pptlBrushOrg,
    MIX mix,
    FLONG flOptions)
{
    UNREFERENCED_PARAMETER(pso);
    UNREFERENCED_PARAMETER(ppo);
    UNREFERENCED_PARAMETER(pco);
    UNREFERENCED_PARAMETER(pbo);
    UNREFERENCED_PARAMETER(pptlBrushOrg);
    UNREFERENCED_PARAMETER(mix);
    UNREFERENCED_PARAMETER(flOptions);
    return FALSE;
}

BOOL
APIENTRY
NtGdiEngGradientFill(
    SURFOBJ *psoDest,
    CLIPOBJ *pco,
    XLATEOBJ *pxlo,
    TRIVERTEX *pVertex,
    ULONG nVertex,
    PVOID pMesh,
    ULONG nMesh,
    RECTL *prclExtents,
    POINTL *pptlDitherOrg,
    ULONG ulMode)
{
    UNREFERENCED_PARAMETER(psoDest);
    UNREFERENCED_PARAMETER(pco);
    UNREFERENCED_PARAMETER(pxlo);
    UNREFERENCED_PARAMETER(pVertex);
    UNREFERENCED_PARAMETER(nVertex);
    UNREFERENCED_PARAMETER(pMesh);
    UNREFERENCED_PARAMETER(nMesh);
    UNREFERENCED_PARAMETER(prclExtents);
    UNREFERENCED_PARAMETER(pptlDitherOrg);
    UNREFERENCED_PARAMETER(ulMode);
    return FALSE;
}

BOOL
APIENTRY
NtGdiEngLineTo(
    SURFOBJ *pso,
    CLIPOBJ *pco,
    BRUSHOBJ *pbo,
    LONG x1,
    LONG y1,
    LONG x2,
    LONG y2,
    RECTL *prclBounds,
    MIX mix)
{
    UNREFERENCED_PARAMETER(pso);
    UNREFERENCED_PARAMETER(pco);
    UNREFERENCED_PARAMETER(pbo);
    UNREFERENCED_PARAMETER(x1);
    UNREFERENCED_PARAMETER(y1);
    UNREFERENCED_PARAMETER(x2);
    UNREFERENCED_PARAMETER(y2);
    UNREFERENCED_PARAMETER(prclBounds);
    UNREFERENCED_PARAMETER(mix);
    return FALSE;
}

SURFOBJ *
APIENTRY
NtGdiEngLockSurface(
    HSURF hsurf)
{
    UNREFERENCED_PARAMETER(hsurf);
    return NULL;
}

BOOL
APIENTRY
NtGdiEngMarkBandingSurface(
    HSURF hsurf)
{
    UNREFERENCED_PARAMETER(hsurf);
    return FALSE;
}

BOOL
APIENTRY
NtGdiEngPaint(
    SURFOBJ *pso,
    CLIPOBJ *pco,
    BRUSHOBJ *pbo,
    POINTL *pptlBrushOrg,
    MIX mix)
{
    UNREFERENCED_PARAMETER(pso);
    UNREFERENCED_PARAMETER(pco);
    UNREFERENCED_PARAMETER(pbo);
    UNREFERENCED_PARAMETER(pptlBrushOrg);
    UNREFERENCED_PARAMETER(mix);
    return FALSE;
}

BOOL
APIENTRY
NtGdiEngPlgBlt(
    SURFOBJ *psoTrg,
    SURFOBJ *psoSrc,
    SURFOBJ *psoMsk,
    CLIPOBJ *pco,
    XLATEOBJ *pxlo,
    COLORADJUSTMENT *pca,
    POINTL *pptlBrushOrg,
    POINTFIX *pptfxDest,
    RECTL *prclSrc,
    POINTL *pptlMask,
    ULONG iMode)
{
    UNREFERENCED_PARAMETER(psoTrg);
    UNREFERENCED_PARAMETER(psoSrc);
    UNREFERENCED_PARAMETER(psoMsk);
    UNREFERENCED_PARAMETER(pco);
    UNREFERENCED_PARAMETER(pxlo);
    UNREFERENCED_PARAMETER(pca);
    UNREFERENCED_PARAMETER(pptlBrushOrg);
    UNREFERENCED_PARAMETER(pptfxDest);
    UNREFERENCED_PARAMETER(prclSrc);
    UNREFERENCED_PARAMETER(pptlMask);
    UNREFERENCED_PARAMETER(iMode);
    return FALSE;
}

BOOL
APIENTRY
NtGdiEngStretchBlt(
    SURFOBJ *psoDest,
    SURFOBJ *psoSrc,
    SURFOBJ *psoMask,
    CLIPOBJ *pco,
    XLATEOBJ *pxlo,
    COLORADJUSTMENT *pca,
    POINTL *pptlHTOrg,
    RECTL *prclDest,
    RECTL *prclSrc,
    POINTL *pptlMask,
    ULONG iMode)
{
    UNREFERENCED_PARAMETER(psoDest);
    UNREFERENCED_PARAMETER(psoSrc);
    UNREFERENCED_PARAMETER(psoMask);
    UNREFERENCED_PARAMETER(pco);
    UNREFERENCED_PARAMETER(pxlo);
    UNREFERENCED_PARAMETER(pca);
    UNREFERENCED_PARAMETER(pptlHTOrg);
    UNREFERENCED_PARAMETER(prclDest);
    UNREFERENCED_PARAMETER(prclSrc);
    UNREFERENCED_PARAMETER(pptlMask);
    UNREFERENCED_PARAMETER(iMode);
    return FALSE;
}

BOOL
APIENTRY
NtGdiEngStretchBltROP(
    SURFOBJ *psoTrg,
    SURFOBJ *psoSrc,
    SURFOBJ *psoMask,
    CLIPOBJ *pco,
    XLATEOBJ *pxlo,
    COLORADJUSTMENT *pca,
    POINTL *pptlBrushOrg,
    RECTL *prclTrg,
    RECTL *prclSrc,
    POINTL *pptlMask,
    ULONG iMode,
    BRUSHOBJ *pbo,
    ROP4 rop4)
{
    UNREFERENCED_PARAMETER(psoTrg);
    UNREFERENCED_PARAMETER(psoSrc);
    UNREFERENCED_PARAMETER(psoMask);
    UNREFERENCED_PARAMETER(pco);
    UNREFERENCED_PARAMETER(pxlo);
    UNREFERENCED_PARAMETER(pca);
    UNREFERENCED_PARAMETER(pptlBrushOrg);
    UNREFERENCED_PARAMETER(prclTrg);
    UNREFERENCED_PARAMETER(prclSrc);
    UNREFERENCED_PARAMETER(pptlMask);
    UNREFERENCED_PARAMETER(iMode);
    UNREFERENCED_PARAMETER(pbo);
    UNREFERENCED_PARAMETER(rop4);
    return FALSE;
}

BOOL
APIENTRY
NtGdiEngStrokeAndFillPath(
    SURFOBJ *pso,
    PATHOBJ *ppo,
    CLIPOBJ *pco,
    XFORMOBJ *pxo,
    BRUSHOBJ *pboStroke,
    LINEATTRS *plineattrs,
    BRUSHOBJ *pboFill,
    POINTL *pptlBrushOrg,
    MIX mix,
    FLONG flOptions)
{
    UNREFERENCED_PARAMETER(pso);
    UNREFERENCED_PARAMETER(ppo);
    UNREFERENCED_PARAMETER(pco);
    UNREFERENCED_PARAMETER(pxo);
    UNREFERENCED_PARAMETER(pboStroke);
    UNREFERENCED_PARAMETER(plineattrs);
    UNREFERENCED_PARAMETER(pboFill);
    UNREFERENCED_PARAMETER(pptlBrushOrg);
    UNREFERENCED_PARAMETER(mix);
    UNREFERENCED_PARAMETER(flOptions);
    return FALSE;
}

BOOL
APIENTRY
NtGdiEngStrokePath(
    SURFOBJ *pso,
    PATHOBJ *ppo,
    CLIPOBJ *pco,
    XFORMOBJ *pxo,
    BRUSHOBJ *pbo,
    POINTL *pptlBrushOrg,
    LINEATTRS *plineattrs,
    MIX mix)
{
    UNREFERENCED_PARAMETER(pso);
    UNREFERENCED_PARAMETER(ppo);
    UNREFERENCED_PARAMETER(pco);
    UNREFERENCED_PARAMETER(pxo);
    UNREFERENCED_PARAMETER(pbo);
    UNREFERENCED_PARAMETER(pptlBrushOrg);
    UNREFERENCED_PARAMETER(plineattrs);
    UNREFERENCED_PARAMETER(mix);
    return FALSE;
}

BOOL
APIENTRY
NtGdiEngTextOut(
    SURFOBJ *pso,
    STROBJ *pstro,
    FONTOBJ *pfo,
    CLIPOBJ *pco,
    RECTL *prclExtra,
    RECTL *prclOpaque,
    BRUSHOBJ *pboFore,
    BRUSHOBJ *pboOpaque,
    POINTL *pptlOrg,
    MIX mix)
{
    UNREFERENCED_PARAMETER(pso);
    UNREFERENCED_PARAMETER(pstro);
    UNREFERENCED_PARAMETER(pfo);
    UNREFERENCED_PARAMETER(pco);
    UNREFERENCED_PARAMETER(prclExtra);
    UNREFERENCED_PARAMETER(prclOpaque);
    UNREFERENCED_PARAMETER(pboFore);
    UNREFERENCED_PARAMETER(pboOpaque);
    UNREFERENCED_PARAMETER(pptlOrg);
    UNREFERENCED_PARAMETER(mix);
    return FALSE;
}

BOOL
APIENTRY
NtGdiEngTransparentBlt(
    SURFOBJ *psoDst,
    SURFOBJ *psoSrc,
    CLIPOBJ *pco,
    XLATEOBJ *pxlo,
    RECTL *prclDst,
    RECTL *prclSrc,
    ULONG iTransColor,
    ULONG ulReserved)
{
    UNREFERENCED_PARAMETER(psoDst);
    UNREFERENCED_PARAMETER(psoSrc);
    UNREFERENCED_PARAMETER(pco);
    UNREFERENCED_PARAMETER(pxlo);
    UNREFERENCED_PARAMETER(prclDst);
    UNREFERENCED_PARAMETER(prclSrc);
    UNREFERENCED_PARAMETER(iTransColor);
    UNREFERENCED_PARAMETER(ulReserved);
    return FALSE;
}

NTSTATUS
APIENTRY
NtGdiEngUnlockSurface(
    SURFOBJ *pso)
{
    UNREFERENCED_PARAMETER(pso);
    return STATUS_NOT_SUPPORTED;
}

ULONG
APIENTRY
NtGdiFONTOBJ_cGetAllGlyphHandles(
    FONTOBJ *pfo,
    HGLYPH *phg)
{
    UNREFERENCED_PARAMETER(pfo);
    UNREFERENCED_PARAMETER(phg);
    return 0;
}

ULONG
APIENTRY
NtGdiFONTOBJ_cGetGlyphs(
    FONTOBJ *pfo,
    ULONG iMode,
    ULONG cGlyph,
    HGLYPH *phg,
    PVOID *ppvGlyph)
{
    UNREFERENCED_PARAMETER(pfo);
    UNREFERENCED_PARAMETER(iMode);
    UNREFERENCED_PARAMETER(cGlyph);
    UNREFERENCED_PARAMETER(phg);
    UNREFERENCED_PARAMETER(ppvGlyph);
    return 0;
}

PFD_GLYPHATTR
APIENTRY
NtGdiFONTOBJ_pQueryGlyphAttrs(
    FONTOBJ *pfo,
    ULONG iMode)
{
    UNREFERENCED_PARAMETER(pfo);
    UNREFERENCED_PARAMETER(iMode);
    return NULL;
}

FD_GLYPHSET *
APIENTRY
NtGdiFONTOBJ_pfdg(
    FONTOBJ *pfo)
{
    UNREFERENCED_PARAMETER(pfo);
    return NULL;
}

IFIMETRICS *
APIENTRY
NtGdiFONTOBJ_pifi(
    FONTOBJ *pfo)
{
    UNREFERENCED_PARAMETER(pfo);
    return NULL;
}

PVOID
APIENTRY
NtGdiFONTOBJ_pvTrueTypeFontFile(
    FONTOBJ *pfo,
    ULONG *pcjFile)
{
    UNREFERENCED_PARAMETER(pfo);
    UNREFERENCED_PARAMETER(pcjFile);
    return NULL;
}

XFORMOBJ *
APIENTRY
NtGdiFONTOBJ_pxoGetXform(
    FONTOBJ *pfo)
{
    UNREFERENCED_PARAMETER(pfo);
    return NULL;
}

NTSTATUS
APIENTRY
NtGdiFONTOBJ_vGetInfo(
    FONTOBJ *pfo,
    ULONG cjSize,
    FONTINFO *pfi)
{
    UNREFERENCED_PARAMETER(pfo);
    UNREFERENCED_PARAMETER(cjSize);
    UNREFERENCED_PARAMETER(pfi);
    return STATUS_NOT_SUPPORTED;
}

/* TODO: the halftone 8 bpp palettes; they need no lent object, but the halftone engine is not written */
LONG
APIENTRY
NtGdiHT_Get8BPPFormatPalette(
    LPPALETTEENTRY pPaletteEntry,
    USHORT RedGamma,
    USHORT GreenGamma,
    USHORT BlueGamma)
{
    UNREFERENCED_PARAMETER(pPaletteEntry);
    UNREFERENCED_PARAMETER(RedGamma);
    UNREFERENCED_PARAMETER(GreenGamma);
    UNREFERENCED_PARAMETER(BlueGamma);
    return 0;
}

LONG
APIENTRY
NtGdiHT_Get8BPPMaskPalette(
    LPPALETTEENTRY pPaletteEntry,
    BOOL Use8BPPMaskPal,
    BYTE CMYMask,
    USHORT RedGamma,
    USHORT GreenGamma,
    USHORT BlueGamma)
{
    UNREFERENCED_PARAMETER(pPaletteEntry);
    UNREFERENCED_PARAMETER(Use8BPPMaskPal);
    UNREFERENCED_PARAMETER(CMYMask);
    UNREFERENCED_PARAMETER(RedGamma);
    UNREFERENCED_PARAMETER(GreenGamma);
    UNREFERENCED_PARAMETER(BlueGamma);
    return 0;
}

BOOL
APIENTRY
NtGdiPATHOBJ_bEnum(
    PATHOBJ *ppo,
    PATHDATA *ppd)
{
    UNREFERENCED_PARAMETER(ppo);
    UNREFERENCED_PARAMETER(ppd);
    return FALSE;
}

BOOL
APIENTRY
NtGdiPATHOBJ_bEnumClipLines(
    PATHOBJ *ppo,
    ULONG cb,
    CLIPLINE *pcl)
{
    UNREFERENCED_PARAMETER(ppo);
    UNREFERENCED_PARAMETER(cb);
    UNREFERENCED_PARAMETER(pcl);
    return FALSE;
}

NTSTATUS
APIENTRY
NtGdiPATHOBJ_vEnumStart(
    PATHOBJ *ppo)
{
    UNREFERENCED_PARAMETER(ppo);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtGdiPATHOBJ_vEnumStartClipLines(
    PATHOBJ *ppo,
    CLIPOBJ *pco,
    SURFOBJ *pso,
    LINEATTRS *pla)
{
    UNREFERENCED_PARAMETER(ppo);
    UNREFERENCED_PARAMETER(pco);
    UNREFERENCED_PARAMETER(pso);
    UNREFERENCED_PARAMETER(pla);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtGdiPATHOBJ_vGetBounds(
    PATHOBJ *ppo,
    PRECTFX prectfx)
{
    UNREFERENCED_PARAMETER(ppo);
    UNREFERENCED_PARAMETER(prectfx);
    return STATUS_NOT_SUPPORTED;
}

BOOL
APIENTRY
NtGdiSTROBJ_bEnum(
    STROBJ *pstro,
    ULONG *pc,
    PGLYPHPOS *ppgpos)
{
    UNREFERENCED_PARAMETER(pstro);
    UNREFERENCED_PARAMETER(pc);
    UNREFERENCED_PARAMETER(ppgpos);
    return FALSE;
}

BOOL
APIENTRY
NtGdiSTROBJ_bEnumPositionsOnly(
    STROBJ *pstro,
    ULONG *pc,
    PGLYPHPOS *ppgpos)
{
    UNREFERENCED_PARAMETER(pstro);
    UNREFERENCED_PARAMETER(pc);
    UNREFERENCED_PARAMETER(ppgpos);
    return FALSE;
}

BOOL
APIENTRY
NtGdiSTROBJ_bGetAdvanceWidths(
    STROBJ *pstro,
    ULONG iFirst,
    ULONG c,
    POINTQF *pptqD)
{
    UNREFERENCED_PARAMETER(pstro);
    UNREFERENCED_PARAMETER(iFirst);
    UNREFERENCED_PARAMETER(c);
    UNREFERENCED_PARAMETER(pptqD);
    return FALSE;
}

DWORD
APIENTRY
NtGdiSTROBJ_dwGetCodePage(
    STROBJ *pstro)
{
    UNREFERENCED_PARAMETER(pstro);
    return 0;
}

NTSTATUS
APIENTRY
NtGdiSTROBJ_vEnumStart(
    STROBJ *pstro)
{
    UNREFERENCED_PARAMETER(pstro);
    return STATUS_NOT_SUPPORTED;
}

BOOL
APIENTRY
NtGdiXFORMOBJ_bApplyXform(
    XFORMOBJ *pxo,
    ULONG iMode,
    ULONG cPoints,
    POINTL *pvIn,
    POINTL *pvOut)
{
    UNREFERENCED_PARAMETER(pxo);
    UNREFERENCED_PARAMETER(iMode);
    UNREFERENCED_PARAMETER(cPoints);
    UNREFERENCED_PARAMETER(pvIn);
    UNREFERENCED_PARAMETER(pvOut);
    return FALSE;
}

ULONG
APIENTRY
NtGdiXFORMOBJ_iGetXform(
    XFORMOBJ *pxo,
    XFORML *pxform)
{
    UNREFERENCED_PARAMETER(pxo);
    UNREFERENCED_PARAMETER(pxform);
    return 0;
}

ULONG
APIENTRY
NtGdiXLATEOBJ_cGetPalette(
    XLATEOBJ *pxlo,
    ULONG iPal,
    ULONG cPal,
    ULONG *pPal)
{
    UNREFERENCED_PARAMETER(pxlo);
    UNREFERENCED_PARAMETER(iPal);
    UNREFERENCED_PARAMETER(cPal);
    UNREFERENCED_PARAMETER(pPal);
    return 0;
}

HANDLE
APIENTRY
NtGdiXLATEOBJ_hGetColorTransform(
    XLATEOBJ *pxlo)
{
    UNREFERENCED_PARAMETER(pxlo);
    return NULL;
}

ULONG
APIENTRY
NtGdiXLATEOBJ_iXlate(
    XLATEOBJ *pxlo,
    ULONG iColor)
{
    UNREFERENCED_PARAMETER(pxlo);
    UNREFERENCED_PARAMETER(iColor);
    return 0;
}
