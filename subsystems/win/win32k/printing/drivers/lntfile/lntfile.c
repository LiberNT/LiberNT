/*
 * PROJECT:     LiberNT Print to File printer driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     User-mode printer graphics DLL
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winnls.h>
#include <winddi.h>

#include "lntfile.h"

#define LNTFILE_BITS_PIXEL  24

typedef struct _LNTFILE_PDEV
{
    HDEV hdev;
    HANDLE hPrinter;
    HPALETTE hpal;
    HSURF hsurf;
    SIZEL sizlPage;
} LNTFILE_PDEV, *PLNTFILE_PDEV;

static VOID
LntFilePageSize(const DEVMODEW* pdm, PLONG pcx, PLONG pcy)
{
    const LNTFILE_PAPER* pPaper = NULL;
    LONG cx = 0, cy = 0, lTemp;

    if (LNTFILE_DM_HAS(pdm, dmPaperSize) && (pdm->dmFields & DM_PAPERSIZE))
        pPaper = LntFileFindPaper(pdm->dmPaperSize);

    if (pPaper)
    {
        cx = pPaper->cx;
        cy = pPaper->cy;
    }
    else if (LNTFILE_DM_HAS(pdm, dmPaperWidth) &&
             (pdm->dmFields & (DM_PAPERWIDTH | DM_PAPERLENGTH)) == (DM_PAPERWIDTH | DM_PAPERLENGTH) &&
             pdm->dmPaperWidth > 0 && pdm->dmPaperLength > 0)
    {
        cx = pdm->dmPaperWidth;
        cy = pdm->dmPaperLength;
    }
    else
    {
        pPaper = LntFileDefaultPaper();
        cx = pPaper->cx;
        cy = pPaper->cy;
    }

    if (LNTFILE_DM_HAS(pdm, dmOrientation) && (pdm->dmFields & DM_ORIENTATION) &&
        pdm->dmOrientation == DMORIENT_LANDSCAPE)
    {
        lTemp = cx;
        cx = cy;
        cy = lTemp;
    }

    *pcx = cx;
    *pcy = cy;
}

static VOID
LntFileFillGdiInfo(PGDIINFO pgi, LONG cxTenthMm, LONG cyTenthMm, LONG cx, LONG cy)
{
    ZeroMemory(pgi, sizeof(*pgi));

    pgi->ulVersion = GDI_DRIVER_VERSION;
    pgi->ulTechnology = DT_RASPRINTER;
    pgi->ulHorzSize = (cxTenthMm + 5) / 10;
    pgi->ulVertSize = (cyTenthMm + 5) / 10;
    pgi->ulHorzRes = cx;
    pgi->ulVertRes = cy;
    pgi->cBitsPixel = LNTFILE_BITS_PIXEL;
    pgi->cPlanes = 1;
    pgi->ulNumColors = (ULONG)-1;
    pgi->ulLogPixelsX = LNTFILE_RESOLUTION;
    pgi->ulLogPixelsY = LNTFILE_RESOLUTION;
    pgi->flTextCaps = TC_RA_ABLE;
    pgi->ulDACRed = 8;
    pgi->ulDACGreen = 8;
    pgi->ulDACBlue = 8;
    pgi->ulAspectX = LNTFILE_RESOLUTION;
    pgi->ulAspectY = LNTFILE_RESOLUTION;
    pgi->ulAspectXY = (LNTFILE_RESOLUTION * 14142 + 5000) / 10000;
    pgi->xStyleStep = 1;
    pgi->yStyleStep = 1;
    pgi->denStyleStep = LNTFILE_RESOLUTION / 50;
    pgi->szlPhysSize.cx = cx;
    pgi->szlPhysSize.cy = cy;

    pgi->ciDevice.Red.x = 6400;
    pgi->ciDevice.Red.y = 3300;
    pgi->ciDevice.Red.Y = 0;
    pgi->ciDevice.Green.x = 3000;
    pgi->ciDevice.Green.y = 6000;
    pgi->ciDevice.Green.Y = 0;
    pgi->ciDevice.Blue.x = 1500;
    pgi->ciDevice.Blue.y = 600;
    pgi->ciDevice.Blue.Y = 0;
    pgi->ciDevice.AlignmentWhite.x = 3127;
    pgi->ciDevice.AlignmentWhite.y = 3290;
    pgi->ciDevice.AlignmentWhite.Y = 0;
    pgi->ciDevice.RedGamma = 20000;
    pgi->ciDevice.GreenGamma = 20000;
    pgi->ciDevice.BlueGamma = 20000;

    pgi->ulDevicePelsDPI = LNTFILE_RESOLUTION;
    pgi->ulPrimaryOrder = PRIMARY_ORDER_CBA;
    pgi->ulHTPatternSize = HT_PATSIZE_4x4_M;
    pgi->ulHTOutputFormat = HT_FORMAT_24BPP;
    pgi->flHTFlags = HT_FLAG_HAS_BLACK_DYE;
}

static VOID
LntFileSetFont(LOGFONTW* plf, LONG lPoints, BYTE bPitchAndFamily, PCWSTR pwszFaceName)
{
    ZeroMemory(plf, sizeof(*plf));
    plf->lfHeight = -MulDiv(lPoints, LNTFILE_RESOLUTION, 72);
    plf->lfWeight = FW_NORMAL;
    plf->lfCharSet = ANSI_CHARSET;
    plf->lfOutPrecision = OUT_DEFAULT_PRECIS;
    plf->lfClipPrecision = CLIP_DEFAULT_PRECIS;
    plf->lfQuality = DEFAULT_QUALITY;
    plf->lfPitchAndFamily = bPitchAndFamily;
    lstrcpynW(plf->lfFaceName, pwszFaceName, LF_FACESIZE);
}

DHPDEV APIENTRY
DrvEnablePDEV(DEVMODEW* pdm,
              LPWSTR pwszLogAddress,
              ULONG cPat,
              HSURF* phsurfPatterns,
              ULONG cjCaps,
              ULONG* pdevcaps,
              ULONG cjDevInfo,
              DEVINFO* pdi,
              HDEV hdev,
              LPWSTR pwszDeviceName,
              HANDLE hDriver)
{
    PLNTFILE_PDEV ppdev;
    GDIINFO gi;
    DEVINFO di;
    LONG cxTenthMm, cyTenthMm;
    ULONG i;

    UNREFERENCED_PARAMETER(pwszLogAddress);
    UNREFERENCED_PARAMETER(hdev);
    UNREFERENCED_PARAMETER(pwszDeviceName);

    if (!pdm || !pdevcaps || !pdi || pdm->dmSize < FIELD_OFFSET(DEVMODEW, dmFields) + sizeof(pdm->dmFields))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    ppdev = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*ppdev));
    if (!ppdev)
        return NULL;

    LntFilePageSize(pdm, &cxTenthMm, &cyTenthMm);
    ppdev->hPrinter = hDriver;
    ppdev->sizlPage.cx = MulDiv(cxTenthMm, LNTFILE_RESOLUTION, 254);
    ppdev->sizlPage.cy = MulDiv(cyTenthMm, LNTFILE_RESOLUTION, 254);

    ppdev->hpal = EngCreatePalette(PAL_BITFIELDS, 0, NULL, 0xFF0000, 0x00FF00, 0x0000FF);
    if (!ppdev->hpal)
    {
        HeapFree(GetProcessHeap(), 0, ppdev);
        return NULL;
    }

    LntFileFillGdiInfo(&gi, cxTenthMm, cyTenthMm, ppdev->sizlPage.cx, ppdev->sizlPage.cy);

    ZeroMemory(&di, sizeof(di));
    LntFileSetFont(&di.lfDefaultFont, 10, FIXED_PITCH | FF_MODERN, L"Courier New");
    LntFileSetFont(&di.lfAnsiVarFont, 10, VARIABLE_PITCH | FF_SWISS, L"Arial");
    LntFileSetFont(&di.lfAnsiFixFont, 10, FIXED_PITCH | FF_MODERN, L"Courier New");
    di.iDitherFormat = BMF_24BPP;
    di.hpalDefault = ppdev->hpal;

    CopyMemory(pdevcaps, &gi, min(cjCaps, sizeof(gi)));
    CopyMemory(pdi, &di, min(cjDevInfo, sizeof(di)));

    for (i = 0; phsurfPatterns && i < cPat; i++)
        phsurfPatterns[i] = NULL;

    return (DHPDEV)ppdev;
}

VOID APIENTRY
DrvCompletePDEV(DHPDEV dhpdev, HDEV hdev)
{
    ((PLNTFILE_PDEV)dhpdev)->hdev = hdev;
}

VOID APIENTRY
DrvDisablePDEV(DHPDEV dhpdev)
{
    PLNTFILE_PDEV ppdev = (PLNTFILE_PDEV)dhpdev;

    if (ppdev->hpal)
        EngDeletePalette(ppdev->hpal);
    HeapFree(GetProcessHeap(), 0, ppdev);
}

HSURF APIENTRY
DrvEnableSurface(DHPDEV dhpdev)
{
    PLNTFILE_PDEV ppdev = (PLNTFILE_PDEV)dhpdev;
    HBITMAP hbm;
    LONG lDelta;

    lDelta = ((ppdev->sizlPage.cx * LNTFILE_BITS_PIXEL + 31) & ~31) / 8;
    hbm = EngCreateBitmap(ppdev->sizlPage, lDelta, BMF_24BPP, BMF_TOPDOWN, NULL);
    if (!hbm)
        return NULL;

    if (!EngAssociateSurface((HSURF)hbm, ppdev->hdev, 0))
    {
        EngDeleteSurface((HSURF)hbm);
        return NULL;
    }

    /* FIXME: the page starts black until the surface can be erased from user mode */
    ppdev->hsurf = (HSURF)hbm;
    return ppdev->hsurf;
}

VOID APIENTRY
DrvDisableSurface(DHPDEV dhpdev)
{
    PLNTFILE_PDEV ppdev = (PLNTFILE_PDEV)dhpdev;

    if (ppdev->hsurf)
    {
        EngDeleteSurface(ppdev->hsurf);
        ppdev->hsurf = NULL;
    }
}

BOOL APIENTRY
DrvStartDoc(SURFOBJ* pso, LPWSTR pwszDocName, DWORD dwJobId)
{
    UNREFERENCED_PARAMETER(pso);
    UNREFERENCED_PARAMETER(pwszDocName);
    UNREFERENCED_PARAMETER(dwJobId);

    /* TODO: open the output for the document */
    return TRUE;
}

BOOL APIENTRY
DrvEndDoc(SURFOBJ* pso, FLONG fl)
{
    UNREFERENCED_PARAMETER(pso);
    UNREFERENCED_PARAMETER(fl);

    /* TODO: close the output of the document */
    return TRUE;
}

BOOL APIENTRY
DrvStartPage(SURFOBJ* pso)
{
    UNREFERENCED_PARAMETER(pso);

    /* TODO: clear the page */
    return TRUE;
}

BOOL APIENTRY
DrvSendPage(SURFOBJ* pso)
{
    UNREFERENCED_PARAMETER(pso);

    /* TODO: write the page to the output */
    return TRUE;
}

static DRVFN LntFileDrvFn[] =
{
    { INDEX_DrvEnablePDEV, (PFN)DrvEnablePDEV },
    { INDEX_DrvCompletePDEV, (PFN)DrvCompletePDEV },
    { INDEX_DrvDisablePDEV, (PFN)DrvDisablePDEV },
    { INDEX_DrvEnableSurface, (PFN)DrvEnableSurface },
    { INDEX_DrvDisableSurface, (PFN)DrvDisableSurface },
    { INDEX_DrvStartDoc, (PFN)DrvStartDoc },
    { INDEX_DrvEndDoc, (PFN)DrvEndDoc },
    { INDEX_DrvStartPage, (PFN)DrvStartPage },
    { INDEX_DrvSendPage, (PFN)DrvSendPage },
};

BOOL APIENTRY
DrvQueryDriverInfo(DWORD dwMode, PVOID pBuffer, DWORD cbBuf, PDWORD pcbNeeded)
{
    if (dwMode != DRVQUERY_USERMODE || !pcbNeeded)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    *pcbNeeded = sizeof(DWORD);
    if (!pBuffer || cbBuf < sizeof(DWORD))
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    *(PDWORD)pBuffer = TRUE;
    return TRUE;
}

BOOL APIENTRY
DrvEnableDriver(ULONG iEngineVersion, ULONG cj, PDRVENABLEDATA pded)
{
    if (iEngineVersion < DDI_DRIVER_VERSION_NT5 || !pded || cj < sizeof(DRVENABLEDATA))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    pded->iDriverVersion = DDI_DRIVER_VERSION_NT5_01;
    pded->c = ARRAYSIZE(LntFileDrvFn);
    pded->pdrvfn = LntFileDrvFn;
    return TRUE;
}
