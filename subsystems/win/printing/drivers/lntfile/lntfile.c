/*
 * PROJECT:     LiberNT Print to File printer driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     User-mode printer graphics DLL
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define USERMODE_DRIVER

#include <assert.h>
#include <stdarg.h>
#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winnls.h>
#include <winspool.h>
#include <winddi.h>
#include <strsafe.h>

#include "lntfile.h"

#define LNTFILE_BITS_PIXEL      24
#define LNTFILE_OBJ_CATALOG     1
#define LNTFILE_OBJ_PAGES       2
#define LNTFILE_OBJS_PER_PAGE   4
#define LNTFILE_RLE_MAX_RUN     128
#define LNTFILE_WRITE_BUFFER    0x10000

typedef struct _LNTFILE_DOCUMENT
{
    LONG References;
    BOOL bWriteFailed;
    ULONGLONG cbWritten;
    DWORD cjBuffered;
    ULONG cPages;
    ULONG cOffsets;
    ULONGLONG* pullOffsets;
    BYTE ajBuffer[LNTFILE_WRITE_BUFFER];
} LNTFILE_DOCUMENT, *PLNTFILE_DOCUMENT;

typedef struct _LNTFILE_PDEV
{
    HDEV hdev;
    HANDLE hPrinter;
    HPALETTE hpal;
    HSURF hsurf;
    SIZEL sizlPage;
    PLNTFILE_DOCUMENT pDoc;
    BOOL bResumed;
} LNTFILE_PDEV, *PLNTFILE_PDEV;

static VOID LntFileResetDoc(PLNTFILE_PDEV ppdev);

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

    LntFileResetDoc(ppdev);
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

static VOID
LntFileWritePrinter(PLNTFILE_PDEV ppdev, const VOID* pv, DWORD cb)
{
    DWORD cbDone = 0;

    if (!EngWritePrinter(ppdev->hPrinter, (LPVOID)pv, cb, &cbDone) || cbDone != cb)
        ppdev->pDoc->bWriteFailed = TRUE;
}

static BOOL
LntFileFlush(PLNTFILE_PDEV ppdev)
{
    assert(ppdev->pDoc->cjBuffered <= LNTFILE_WRITE_BUFFER);

    if (!ppdev->pDoc->bWriteFailed && ppdev->pDoc->cjBuffered)
        LntFileWritePrinter(ppdev, ppdev->pDoc->ajBuffer, ppdev->pDoc->cjBuffered);

    ppdev->pDoc->cjBuffered = 0;
    return !ppdev->pDoc->bWriteFailed;
}

static VOID
LntFileWrite(PLNTFILE_PDEV ppdev, const VOID* pv, DWORD cb)
{
    if (ppdev->pDoc->bWriteFailed || !cb)
        return;

    assert(ppdev->pDoc);

    if (cb > LNTFILE_WRITE_BUFFER - ppdev->pDoc->cjBuffered && !LntFileFlush(ppdev))
        return;

    if (cb >= LNTFILE_WRITE_BUFFER)
        LntFileWritePrinter(ppdev, pv, cb);
    else
    {
        CopyMemory(ppdev->pDoc->ajBuffer + ppdev->pDoc->cjBuffered, pv, cb);
        ppdev->pDoc->cjBuffered += cb;
    }

    ppdev->pDoc->cbWritten += cb;
}

static VOID
LntFileWritef(PLNTFILE_PDEV ppdev, PCSTR pszFormat, ...)
{
    CHAR szBuffer[256];
    size_t cchRemaining;
    va_list args;

    va_start(args, pszFormat);
    if (FAILED(StringCchVPrintfExA(szBuffer, ARRAYSIZE(szBuffer), NULL, &cchRemaining, 0, pszFormat, args)))
        ppdev->pDoc->bWriteFailed = TRUE;
    else
        LntFileWrite(ppdev, szBuffer, (DWORD)(ARRAYSIZE(szBuffer) - cchRemaining));
    va_end(args);
}

static BOOL
LntFileBeginObject(PLNTFILE_PDEV ppdev, ULONG iObject)
{
    ULONGLONG* pullOffsets;
    ULONG cOffsets;

    if (iObject >= ppdev->pDoc->cOffsets)
    {
        cOffsets = max(iObject + 1, ppdev->pDoc->cOffsets * 2);
        pullOffsets = ppdev->pDoc->pullOffsets ?
            HeapReAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, ppdev->pDoc->pullOffsets, cOffsets * sizeof(ULONGLONG)) :
            HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, cOffsets * sizeof(ULONGLONG));
        if (!pullOffsets)
        {
            ppdev->pDoc->bWriteFailed = TRUE;
            return FALSE;
        }

        ppdev->pDoc->pullOffsets = pullOffsets;
        ppdev->pDoc->cOffsets = cOffsets;
    }

    ppdev->pDoc->pullOffsets[iObject] = ppdev->pDoc->cbWritten;
    LntFileWritef(ppdev, "%lu 0 obj\n", iObject);
    return !ppdev->pDoc->bWriteFailed;
}

static VOID
LntFileResetDoc(PLNTFILE_PDEV ppdev)
{
    PLNTFILE_DOCUMENT pDoc = ppdev->pDoc;

    ppdev->pDoc = NULL;
    ppdev->bResumed = FALSE;
    if (pDoc && InterlockedDecrement(&pDoc->References) == 0)
    {
        if (pDoc->pullOffsets)
            HeapFree(GetProcessHeap(), 0, pDoc->pullOffsets);
        HeapFree(GetProcessHeap(), 0, pDoc);
    }
}

BOOL APIENTRY
DrvResetPDEV(DHPDEV dhpdevOld, DHPDEV dhpdevNew)
{
    PLNTFILE_PDEV pOld = (PLNTFILE_PDEV)dhpdevOld;
    PLNTFILE_PDEV pNew = (PLNTFILE_PDEV)dhpdevNew;

    if (pNew->pDoc)
    {
        SetLastError(ERROR_INVALID_PRINTER_STATE);
        return FALSE;
    }
    if (pOld->pDoc)
    {
        InterlockedIncrement(&pOld->pDoc->References);
        pNew->pDoc = pOld->pDoc;
        pNew->bResumed = TRUE;
    }
    return TRUE;
}

static DWORD
LntFileRunLengthEncode(const BYTE* pjIn, DWORD cjIn, PBYTE pjOut)
{
    DWORD iIn = 0, cjOut = 0, cRun;

    while (iIn < cjIn)
    {
        cRun = 1;
        while (iIn + cRun < cjIn && cRun < LNTFILE_RLE_MAX_RUN && pjIn[iIn + cRun] == pjIn[iIn])
            cRun++;

        if (cRun > 1)
        {
            pjOut[cjOut++] = (BYTE)(257 - cRun);
            pjOut[cjOut++] = pjIn[iIn];
            iIn += cRun;
            continue;
        }

        while (iIn + cRun < cjIn && cRun < LNTFILE_RLE_MAX_RUN &&
               (iIn + cRun + 1 >= cjIn || pjIn[iIn + cRun] != pjIn[iIn + cRun + 1]))
        {
            cRun++;
        }

        pjOut[cjOut++] = (BYTE)(cRun - 1);
        CopyMemory(&pjOut[cjOut], &pjIn[iIn], cRun);
        cjOut += cRun;
        iIn += cRun;
    }

    return cjOut;
}

static BOOL
LntFileWritePageImage(PLNTFILE_PDEV ppdev, SURFOBJ* pso)
{
    PBYTE pjRow, pjRle;
    const BYTE* pjScan;
    DWORD cjRow, cjRleMax, cjRle;
    ULONGLONG cbStart;
    ULONG iObject;
    LONG x, y;

    cjRow = (DWORD)pso->sizlBitmap.cx * 3;
    cjRleMax = cjRow + cjRow / LNTFILE_RLE_MAX_RUN + 2;
    pjRow = HeapAlloc(GetProcessHeap(), 0, cjRow);
    pjRle = HeapAlloc(GetProcessHeap(), 0, cjRleMax);
    if (!pjRow || !pjRle)
    {
        if (pjRow)
            HeapFree(GetProcessHeap(), 0, pjRow);
        if (pjRle)
            HeapFree(GetProcessHeap(), 0, pjRle);
        ppdev->pDoc->bWriteFailed = TRUE;
        return FALSE;
    }

    iObject = LNTFILE_OBJ_PAGES + 1 + ppdev->pDoc->cPages * LNTFILE_OBJS_PER_PAGE + 2;
    LntFileBeginObject(ppdev, iObject);
    LntFileWritef(ppdev,
                  "<< /Type /XObject /Subtype /Image /Width %ld /Height %ld /ColorSpace /DeviceRGB "
                  "/BitsPerComponent 8 /Filter /RunLengthDecode /Length %lu 0 R >>\nstream\n",
                  pso->sizlBitmap.cx, pso->sizlBitmap.cy, iObject + 1);
    cbStart = ppdev->pDoc->cbWritten;

    for (y = 0; y < pso->sizlBitmap.cy && !ppdev->pDoc->bWriteFailed; y++)
    {
        pjScan = (const BYTE*)pso->pvScan0 + (LONG_PTR)y * pso->lDelta;
        for (x = 0; x < pso->sizlBitmap.cx; x++)
        {
            pjRow[x * 3] = pjScan[x * 3 + 2];
            pjRow[x * 3 + 1] = pjScan[x * 3 + 1];
            pjRow[x * 3 + 2] = pjScan[x * 3];
        }

        cjRle = LntFileRunLengthEncode(pjRow, cjRow, pjRle);
        LntFileWrite(ppdev, pjRle, cjRle);
    }

    pjRle[0] = LNTFILE_RLE_MAX_RUN;
    LntFileWrite(ppdev, pjRle, 1);

    HeapFree(GetProcessHeap(), 0, pjRow);
    HeapFree(GetProcessHeap(), 0, pjRle);

    cbStart = ppdev->pDoc->cbWritten - cbStart;
    LntFileWritef(ppdev, "\nendstream\nendobj\n");
    LntFileBeginObject(ppdev, iObject + 1);
    LntFileWritef(ppdev, "%I64u\nendobj\n", cbStart);
    return !ppdev->pDoc->bWriteFailed;
}

BOOL APIENTRY
DrvStartDoc(SURFOBJ* pso, LPWSTR pwszDocName, DWORD dwJobId)
{
    PLNTFILE_PDEV ppdev = (PLNTFILE_PDEV)pso->dhpdev;

    UNREFERENCED_PARAMETER(pwszDocName);
    UNREFERENCED_PARAMETER(dwJobId);

    if (ppdev->bResumed)
    {
        ppdev->bResumed = FALSE;
        return !ppdev->pDoc->bWriteFailed;
    }

    LntFileResetDoc(ppdev);
    ppdev->pDoc = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*ppdev->pDoc));
    if (!ppdev->pDoc)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    ppdev->pDoc->References = 1;

    /* TODO: put the document name in the document information dictionary */
    LntFileWritef(ppdev, "%%PDF-1.4\n%%\xE2\xE3\xCF\xD3\n");
    return !ppdev->pDoc->bWriteFailed;
}

BOOL APIENTRY
DrvEndDoc(SURFOBJ* pso, FLONG fl)
{
    PLNTFILE_PDEV ppdev = (PLNTFILE_PDEV)pso->dhpdev;
    ULONGLONG cbXref;
    ULONG i, cObjects;
    BOOL bRet;

    if (!ppdev->pDoc)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (fl & ED_ABORTDOC)
    {
        LntFileResetDoc(ppdev);
        return TRUE;
    }

    cObjects = LNTFILE_OBJ_PAGES + 1 + ppdev->pDoc->cPages * LNTFILE_OBJS_PER_PAGE;

    LntFileBeginObject(ppdev, LNTFILE_OBJ_PAGES);
    LntFileWritef(ppdev, "<< /Type /Pages /Kids [");
    for (i = 0; i < ppdev->pDoc->cPages; i++)
        LntFileWritef(ppdev, " %lu 0 R", LNTFILE_OBJ_PAGES + 1 + i * LNTFILE_OBJS_PER_PAGE);
    LntFileWritef(ppdev, " ] /Count %lu >>\nendobj\n", ppdev->pDoc->cPages);

    LntFileBeginObject(ppdev, LNTFILE_OBJ_CATALOG);
    LntFileWritef(ppdev, "<< /Type /Catalog /Pages %lu 0 R >>\nendobj\n", LNTFILE_OBJ_PAGES);

    cbXref = ppdev->pDoc->cbWritten;
    LntFileWritef(ppdev, "xref\n0 %lu\n0000000000 65535 f \n", cObjects);
    for (i = 1; i < cObjects && !ppdev->pDoc->bWriteFailed; i++)
        LntFileWritef(ppdev, "%010I64u 00000 n \n", ppdev->pDoc->pullOffsets[i]);
    LntFileWritef(ppdev, "trailer\n<< /Size %lu /Root %lu 0 R >>\nstartxref\n%I64u\n%%%%EOF\n",
                  cObjects, LNTFILE_OBJ_CATALOG, cbXref);

    bRet = LntFileFlush(ppdev);
    LntFileResetDoc(ppdev);
    return bRet;
}

BOOL APIENTRY
DrvStartPage(SURFOBJ* pso)
{
    PLNTFILE_PDEV ppdev = (PLNTFILE_PDEV)pso->dhpdev;

    if (!ppdev->pDoc || !pso->pvBits)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    FillMemory(pso->pvBits, pso->cjBits, 0xFF);
    return TRUE;
}

BOOL APIENTRY
DrvSendPage(SURFOBJ* pso)
{
    PLNTFILE_PDEV ppdev = (PLNTFILE_PDEV)pso->dhpdev;
    ULONG iPage;
    ULONG cxPoints100, cyPoints100;

    if (!ppdev->pDoc || !pso->pvScan0 || pso->iBitmapFormat != BMF_24BPP)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    /* TODO: honor dmCopies and dmCollate */
    iPage = LNTFILE_OBJ_PAGES + 1 + ppdev->pDoc->cPages * LNTFILE_OBJS_PER_PAGE;
    cxPoints100 = MulDiv(pso->sizlBitmap.cx, 7200, LNTFILE_RESOLUTION);
    cyPoints100 = MulDiv(pso->sizlBitmap.cy, 7200, LNTFILE_RESOLUTION);

    LntFileBeginObject(ppdev, iPage);
    LntFileWritef(ppdev,
                  "<< /Type /Page /Parent %lu 0 R /MediaBox [0 0 %lu.%02lu %lu.%02lu] "
                  "/Resources << /XObject << /Im0 %lu 0 R >> >> /Contents %lu 0 R >>\nendobj\n",
                  LNTFILE_OBJ_PAGES, cxPoints100 / 100, cxPoints100 % 100, cyPoints100 / 100, cyPoints100 % 100,
                  iPage + 2, iPage + 1);

    LntFileBeginObject(ppdev, iPage + 1);
    {
        CHAR szContent[96];
        size_t cchRemaining;

        if (FAILED(StringCchPrintfExA(szContent, ARRAYSIZE(szContent), NULL, &cchRemaining, 0,
                                      "q %lu.%02lu 0 0 %lu.%02lu 0 0 cm /Im0 Do Q\n",
                                      cxPoints100 / 100, cxPoints100 % 100, cyPoints100 / 100, cyPoints100 % 100)))
        {
            ppdev->pDoc->bWriteFailed = TRUE;
            return FALSE;
        }

        LntFileWritef(ppdev, "<< /Length %lu >>\nstream\n", (ULONG)(ARRAYSIZE(szContent) - cchRemaining));
        LntFileWrite(ppdev, szContent, (DWORD)(ARRAYSIZE(szContent) - cchRemaining));
        LntFileWritef(ppdev, "endstream\nendobj\n");
    }

    if (!LntFileWritePageImage(ppdev, pso) || !LntFileFlush(ppdev))
        return FALSE;

    ppdev->pDoc->cPages++;
    return TRUE;
}

static DRVFN LntFileDrvFn[] =
{
    { INDEX_DrvEnablePDEV, (PFN)DrvEnablePDEV },
    { INDEX_DrvCompletePDEV, (PFN)DrvCompletePDEV },
    { INDEX_DrvDisablePDEV, (PFN)DrvDisablePDEV },
    { INDEX_DrvResetPDEV, (PFN)DrvResetPDEV },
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
