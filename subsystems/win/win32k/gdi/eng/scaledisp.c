/*
 * PROJECT:     LiberNT Win32k subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shows a duplicated desktop on a display that lacks its size, in front of that display's driver
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

/* INCLUDES *******************************************************************/

#include <win32k.h>
#define NDEBUG
#include <debug.h>
#include <libernt/displayscale.h>

#define TAG_SCALE 'lcSG'
#define SCALE_HOOKS (HOOK_COPYBITS | HOOK_SYNCHRONIZE)

typedef struct _SCALEDEV
{
    HDEV hdev;
    ULONG iBitmapFormat;
    SIZEL szlDesktop;
    SIZEL szlScreen;
    RECTL rclPicture;
    /* The surface the multi-display desktop copies to, and a device context of this display draws on */
    HSURF hsurf;
    /* The unscaled picture and the screen's content made from it */
    HSURF hsurfDesktop;
    SURFOBJ *psoDesktop;
    HSURF hsurfPicture;
    SURFOBJ *psoPicture;
    CLIPOBJ *pco;
    /* The display's own driver */
    DRIVER_FUNCTIONS pfn;
    DHPDEV dhpdevScreen;
    BOOL bScreenEnabled;
    SURFOBJ *psoScreen;
} SCALEDEV, *PSCALEDEV;

static PSCALEDEV
ScaleDevice(
    _In_ SURFOBJ *pso)
{
    PSCALEDEV pscale = (PSCALEDEV)pso->dhpdev;

    ASSERT(pscale != NULL);
    ASSERT(pso->dhsurf == (DHSURF)pscale);
    ASSERT(pscale->psoScreen != NULL);
    ASSERT(pscale->psoScreen->dhpdev == pscale->dhpdevScreen);
    return pscale;
}

static BOOL
ScaleOwnsSurface(
    _In_ const SURFOBJ *pso)
{
    return pso->dhsurf != NULL && pso->dhsurf == (DHSURF)pso->dhpdev;
}

static FLONG
ScaleScreenHooks(
    _In_ PSCALEDEV pscale)
{
    return CONTAINING_RECORD(pscale->psoScreen, SURFACE, SurfObj)->flags;
}

static BOOL
ScaleShow(
    _In_ PSCALEDEV pscale,
    _In_ const RECTL *prclDesktop)
{
    RECTL rclSource = { 0, 0, pscale->szlDesktop.cx, pscale->szlDesktop.cy };
    RECTL rclPart;
    POINTL ptlPart;

    MultiScaleRect(&pscale->szlDesktop, &pscale->rclPicture, prclDesktop, &rclPart);
    ASSERT(rclPart.left >= pscale->rclPicture.left && rclPart.right <= pscale->rclPicture.right);
    ASSERT(rclPart.top >= pscale->rclPicture.top && rclPart.bottom <= pscale->rclPicture.bottom);
    if (pscale->iBitmapFormat == BMF_32BPP)
    {
        MultiScaleBits(pscale->psoDesktop->pvScan0, pscale->psoDesktop->lDelta, &pscale->szlDesktop,
                       pscale->psoPicture->pvScan0, pscale->psoPicture->lDelta, &pscale->rclPicture, &rclPart);
    }
    else
    {
        pscale->pco->rclBounds = rclPart;
        pscale->pco->iDComplexity = DC_RECT;
        if (!EngStretchBlt(pscale->psoPicture, pscale->psoDesktop, NULL, pscale->pco, NULL, NULL, NULL,
                           &pscale->rclPicture, &rclSource, NULL, COLORONCOLOR))
        {
            return FALSE;
        }
    }
    ptlPart.x = rclPart.left;
    ptlPart.y = rclPart.top;
    if ((ScaleScreenHooks(pscale) & HOOK_COPYBITS) && pscale->pfn.CopyBits != NULL)
        return pscale->pfn.CopyBits(pscale->psoScreen, pscale->psoPicture, NULL, NULL, &rclPart, &ptlPart);
    return EngCopyBits(pscale->psoScreen, pscale->psoPicture, NULL, NULL, &rclPart, &ptlPart);
}

DHPDEV
APIENTRY
ScaleEnablePDEV(
    _In_ PDEVMODEW pdm,
    _In_ LPWSTR pwszLogAddress,
    _In_ ULONG cPat,
    _In_reads_opt_(cPat) HSURF *phsurfPatterns,
    _In_ ULONG cjCaps,
    _Out_writes_bytes_(cjCaps) PULONG pdevcaps,
    _In_ ULONG cjDevInfo,
    _Out_writes_bytes_(cjDevInfo) PDEVINFO pdi,
    _In_ HDEV hdev,
    _In_ LPWSTR pwszDeviceName,
    _In_ HANDLE hDriver)
{
    PPDEVOBJ ppdev = (PPDEVOBJ)hdev;
    PDEVMODEW pdmScreen;
    PSCALEDEV pscale;

    if (cjCaps < sizeof(GDIINFO) || cjDevInfo < sizeof(DEVINFO) ||
        !LDEVOBJ_bCaptureScreenMode(ppdev->pGraphicsDevice, pdm, &pdmScreen))
    {
        return NULL;
    }
    pdmScreen->dmLogPixels = pdm->dmLogPixels;
    pscale = EngAllocMem(FL_ZERO_MEMORY, sizeof(*pscale), TAG_SCALE);
    if (pscale != NULL)
    {
        pscale->pfn = ppdev->pldev->pfn;
        pscale->dhpdevScreen = pscale->pfn.EnablePDEV(pdmScreen, pwszLogAddress, cPat, phsurfPatterns, cjCaps, pdevcaps,
                                                      cjDevInfo, pdi, hdev, pwszDeviceName, hDriver);
        if (pscale->dhpdevScreen == NULL)
        {
            EngFreeMem(pscale);
            pscale = NULL;
        }
    }
    ExFreePoolWithTag(pdmScreen, GDITAG_DEVMODE);
    if (pscale == NULL)
        return NULL;

    pscale->iBitmapFormat = pdi->iDitherFormat;
    pscale->szlScreen.cx = ((PGDIINFO)pdevcaps)->ulHorzRes;
    pscale->szlScreen.cy = ((PGDIINFO)pdevcaps)->ulVertRes;
    pscale->szlDesktop.cx = pdm->dmPelsWidth;
    pscale->szlDesktop.cy = pdm->dmPelsHeight;
    ASSERT(pscale->szlScreen.cx > 0 && pscale->szlScreen.cy > 0);
    ASSERT(pscale->szlDesktop.cx > 0 && pscale->szlDesktop.cy > 0);
    MultiScalePicture(&pscale->szlDesktop, &pscale->szlScreen, &pscale->rclPicture);
    ((PGDIINFO)pdevcaps)->ulHorzRes = pdm->dmPelsWidth;
    ((PGDIINFO)pdevcaps)->ulVertRes = pdm->dmPelsHeight;
    return (DHPDEV)pscale;
}

static VOID
APIENTRY
ScaleCompletePDEV(
    _In_ DHPDEV dhpdev,
    _In_ HDEV hdev)
{
    PSCALEDEV pscale = (PSCALEDEV)dhpdev;

    pscale->hdev = hdev;
    if (pscale->psoScreen != NULL)
        pscale->psoScreen->hdev = hdev;
    pscale->pfn.CompletePDEV(pscale->dhpdevScreen, hdev);
}

static VOID
APIENTRY
ScaleDisablePDEV(
    _In_ DHPDEV dhpdev)
{
    PSCALEDEV pscale = (PSCALEDEV)dhpdev;

    ASSERT(pscale->hsurf == NULL);
    ASSERT(!pscale->bScreenEnabled);
    pscale->pfn.DisablePDEV(pscale->dhpdevScreen);
    EngFreeMem(pscale);
}

static BOOL
APIENTRY
ScaleAssertMode(
    _In_ DHPDEV dhpdev,
    _In_ BOOL bEnable)
{
    PSCALEDEV pscale = (PSCALEDEV)dhpdev;
    BOOL bSuccess = pscale->pfn.AssertMode == NULL || pscale->pfn.AssertMode(pscale->dhpdevScreen, bEnable);

    /* The driver may have mapped the surface anew, which associates it again */
    if (pscale->psoScreen != NULL)
        pscale->psoScreen->dhpdev = pscale->dhpdevScreen;
    return bSuccess;
}

static VOID
APIENTRY
ScaleDisableSurface(
    _In_ DHPDEV dhpdev)
{
    PSCALEDEV pscale = (PSCALEDEV)dhpdev;

    if (pscale->hsurf != NULL)
        EngDeleteSurface(pscale->hsurf);
    pscale->hsurf = NULL;
    if (pscale->pco != NULL)
        EngDeleteClip(pscale->pco);
    pscale->pco = NULL;
    if (pscale->psoPicture != NULL)
        EngUnlockSurface(pscale->psoPicture);
    pscale->psoPicture = NULL;
    if (pscale->hsurfPicture != NULL)
        EngDeleteSurface(pscale->hsurfPicture);
    pscale->hsurfPicture = NULL;
    if (pscale->psoDesktop != NULL)
        EngUnlockSurface(pscale->psoDesktop);
    pscale->psoDesktop = NULL;
    if (pscale->hsurfDesktop != NULL)
        EngDeleteSurface(pscale->hsurfDesktop);
    pscale->hsurfDesktop = NULL;
    if (pscale->psoScreen != NULL)
        EngUnlockSurface(pscale->psoScreen);
    pscale->psoScreen = NULL;
    if (pscale->bScreenEnabled)
        pscale->pfn.DisableSurface(pscale->dhpdevScreen);
    pscale->bScreenEnabled = FALSE;
}

static SURFOBJ *
ScaleCreateShadow(
    _In_ PSCALEDEV pscale,
    _In_ SIZEL szl,
    _Out_ HSURF *phsurf)
{
    SURFOBJ *pso;

    /* A zeroed bitmap keeps the area beside the picture black */
    *phsurf = (HSURF)EngCreateBitmap(szl, 0, pscale->iBitmapFormat, BMF_TOPDOWN, NULL);
    if (*phsurf == NULL || !EngAssociateSurface(*phsurf, pscale->hdev, 0))
        return NULL;
    pso = EngLockSurface(*phsurf);
    if (pso != NULL && pso->pvScan0 == NULL)
    {
        EngUnlockSurface(pso);
        return NULL;
    }
    return pso;
}

static HSURF
APIENTRY
ScaleEnableSurface(
    _In_ DHPDEV dhpdev)
{
    PSCALEDEV pscale = (PSCALEDEV)dhpdev;
    RECTL rclScreen = { 0, 0, pscale->szlScreen.cx, pscale->szlScreen.cy };
    POINTL ptlScreen = { 0, 0 };
    HSURF hsurfScreen;

    ASSERT(pscale->hsurf == NULL);
    hsurfScreen = pscale->pfn.EnableSurface(pscale->dhpdevScreen);
    if (hsurfScreen == NULL)
        return NULL;
    pscale->bScreenEnabled = TRUE;
    pscale->psoScreen = EngLockSurface(hsurfScreen);
    pscale->pco = EngCreateClip();
    pscale->psoDesktop = ScaleCreateShadow(pscale, pscale->szlDesktop, &pscale->hsurfDesktop);
    pscale->psoPicture = ScaleCreateShadow(pscale, pscale->szlScreen, &pscale->hsurfPicture);
    if (pscale->psoScreen != NULL && pscale->pco != NULL && pscale->psoDesktop != NULL && pscale->psoPicture != NULL)
    {
        /* Associating the surface gave it this driver's device handle instead of its own driver's */
        pscale->psoScreen->dhpdev = pscale->dhpdevScreen;
        pscale->hsurf = EngCreateDeviceSurface((DHSURF)pscale, pscale->szlDesktop, pscale->iBitmapFormat);
    }
    if (pscale->hsurf == NULL ||
        !EngModifySurface(pscale->hsurf, pscale->hdev, SCALE_HOOKS, 0, (DHSURF)pscale, pscale->psoDesktop->pvScan0,
                          pscale->psoDesktop->lDelta, NULL))
    {
        ScaleDisableSurface(dhpdev);
        return NULL;
    }
    if ((ScaleScreenHooks(pscale) & HOOK_COPYBITS) && pscale->pfn.CopyBits != NULL)
        pscale->pfn.CopyBits(pscale->psoScreen, pscale->psoPicture, NULL, NULL, &rclScreen, &ptlScreen);
    else
        EngCopyBits(pscale->psoScreen, pscale->psoPicture, NULL, NULL, &rclScreen, &ptlScreen);
    return pscale->hsurf;
}

static BOOL
APIENTRY
ScaleCopyBits(
    _Inout_ SURFOBJ *psoDest,
    _In_ SURFOBJ *psoSrc,
    _In_opt_ CLIPOBJ *pco,
    _In_opt_ XLATEOBJ *pxlo,
    _In_ PRECTL prclDest,
    _In_ PPOINTL pptlSrc)
{
    PSCALEDEV pscale;
    RECTL rcl, rclDesktop;

    if (ScaleOwnsSurface(psoSrc))
        psoSrc = ScaleDevice(psoSrc)->psoDesktop;
    if (!ScaleOwnsSurface(psoDest))
        return EngCopyBits(psoDest, psoSrc, pco, pxlo, prclDest, pptlSrc);
    pscale = ScaleDevice(psoDest);
    RECTL_vSetRect(&rclDesktop, 0, 0, pscale->szlDesktop.cx, pscale->szlDesktop.cy);
    if (!RECTL_bIntersectRect(&rcl, prclDest, &rclDesktop))
        return TRUE;
    return EngCopyBits(pscale->psoDesktop, psoSrc, pco, pxlo, prclDest, pptlSrc) && ScaleShow(pscale, &rcl);
}

static VOID
APIENTRY
ScaleSynchronizeSurface(
    _In_ SURFOBJ *pso,
    _In_opt_ RECTL *prcl,
    _In_ FLONG fl)
{
    PSCALEDEV pscale = ScaleDevice(pso);
    RECTL rclDesktop = { 0, 0, pscale->szlDesktop.cx, pscale->szlDesktop.cy };
    RECTL rcl, rclScreen;

    /* The engine drew on the unscaled picture itself */
    if ((fl & DSS_FLUSH_EVENT) && prcl != NULL && RECTL_bIntersectRect(&rcl, prcl, &rclDesktop))
        ScaleShow(pscale, &rcl);
    if (!(ScaleScreenHooks(pscale) & HOOK_SYNCHRONIZE) || pscale->pfn.SynchronizeSurface == NULL)
        return;
    if (prcl != NULL)
    {
        if (!RECTL_bIntersectRect(&rcl, prcl, &rclDesktop))
            return;
        MultiScaleRect(&pscale->szlDesktop, &pscale->rclPicture, &rcl, &rclScreen);
    }
    pscale->pfn.SynchronizeSurface(pscale->psoScreen, prcl != NULL ? &rclScreen : NULL, fl);
}

static VOID
ScalePointerPosition(
    _In_ PSCALEDEV pscale,
    _Inout_ POINTL *pptl)
{
    /* A negative x removes the pointer */
    if (pptl->x >= 0)
        MultiScalePoint(&pscale->szlDesktop, &pscale->rclPicture, pptl);
}

static ULONG
APIENTRY
ScaleSetPointerShape(
    _In_ SURFOBJ *pso,
    _In_opt_ SURFOBJ *psoMask,
    _In_opt_ SURFOBJ *psoColor,
    _In_opt_ XLATEOBJ *pxlo,
    _In_ LONG xHot,
    _In_ LONG yHot,
    _In_ LONG x,
    _In_ LONG y,
    _In_opt_ RECTL *prcl,
    _In_ FLONG fl)
{
    PSCALEDEV pscale = ScaleDevice(pso);
    POINTL ptl = { x, y };

    if (pscale->pfn.SetPointerShape == NULL || pscale->pfn.MovePointer == NULL)
        return SPS_DECLINE;
    ScalePointerPosition(pscale, &ptl);
    return pscale->pfn.SetPointerShape(pscale->psoScreen, psoMask, psoColor, pxlo, xHot, yHot, ptl.x, ptl.y, prcl, fl);
}

static VOID
APIENTRY
ScaleMovePointer(
    _In_ SURFOBJ *pso,
    _In_ LONG x,
    _In_ LONG y,
    _In_opt_ RECTL *prcl)
{
    PSCALEDEV pscale = ScaleDevice(pso);
    POINTL ptl = { x, y };

    if (pscale->pfn.MovePointer == NULL)
        return;
    ScalePointerPosition(pscale, &ptl);
    pscale->pfn.MovePointer(pscale->psoScreen, ptl.x, ptl.y, prcl);
}

static ULONG
APIENTRY
ScaleEscape(
    _In_ SURFOBJ *pso,
    _In_ ULONG iEsc,
    _In_ ULONG cjIn,
    _In_reads_bytes_opt_(cjIn) PVOID pvIn,
    _In_ ULONG cjOut,
    _Out_writes_bytes_opt_(cjOut) PVOID pvOut)
{
    PSCALEDEV pscale = ScaleDevice(pso);

    if (pscale->pfn.Escape == NULL)
        return 0;
    return pscale->pfn.Escape(pscale->psoScreen, iEsc, cjIn, pvIn, cjOut, pvOut);
}

static const DRVFN gScaleDrvFn[] =
{
    { INDEX_DrvEnablePDEV,         (PFN) ScaleEnablePDEV         },
    { INDEX_DrvCompletePDEV,       (PFN) ScaleCompletePDEV       },
    { INDEX_DrvDisablePDEV,        (PFN) ScaleDisablePDEV        },
    { INDEX_DrvEnableSurface,      (PFN) ScaleEnableSurface      },
    { INDEX_DrvDisableSurface,     (PFN) ScaleDisableSurface     },
    { INDEX_DrvAssertMode,         (PFN) ScaleAssertMode         },
    { INDEX_DrvCopyBits,           (PFN) ScaleCopyBits           },
    { INDEX_DrvSynchronizeSurface, (PFN) ScaleSynchronizeSurface },
    { INDEX_DrvSetPointerShape,    (PFN) ScaleSetPointerShape    },
    { INDEX_DrvMovePointer,        (PFN) ScaleMovePointer        },
    { INDEX_DrvEscape,             (PFN) ScaleEscape             },
};

/* The display's own functions would get the scaling driver's handles, so none of them stays */
VOID
NTAPI
ScaleSetDriverFunctions(
    _Inout_ PPDEVOBJ ppdev)
{
    ULONG i;

    RtlZeroMemory(&ppdev->apfn, sizeof(ppdev->apfn));
    for (i = 0; i < RTL_NUMBER_OF(gScaleDrvFn); i++)
        ppdev->apfn[gScaleDrvFn[i].iFunc] = (PVOID)gScaleDrvFn[i].pfn;
}

/* A display shows the desktop scaled while it duplicates one whose size it lacks */
BOOL
NTAPI
PDEVOBJ_bIsScaled(
    _In_ PPDEVOBJ ppdev)
{
    return ppdev->DriverFunctions.EnablePDEV == ScaleEnablePDEV;
}
