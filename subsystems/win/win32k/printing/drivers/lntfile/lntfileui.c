/*
 * PROJECT:     LiberNT Print to File printer driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Printer configuration module (capabilities and DEVMODE handling)
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winnls.h>
#include <winuser.h>
#include <winspool.h>
#include <winddiui.h>
#include <strsafe.h>

#include "lntfile.h"

#define LNTFILE_DM_HAS(pdm, field) \
    ((DWORD)(pdm)->dmSize >= FIELD_OFFSET(DEVMODEW, field) + sizeof((pdm)->field))

static const LNTFILE_PAPER*
LntFileDefaultPaper(VOID)
{
    WCHAR wszPaper[8];
    WORD wPaperSize = DMPAPER_LETTER;

    if (GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_IPAPERSIZE, wszPaper, ARRAYSIZE(wszPaper)))
    {
        switch (_wtoi(wszPaper))
        {
            case 5:
                wPaperSize = DMPAPER_LEGAL;
                break;

            case 8:
                wPaperSize = DMPAPER_A3;
                break;

            case 9:
                wPaperSize = DMPAPER_A4;
                break;
        }
    }

    return LntFileFindPaper(wPaperSize);
}

static VOID
LntFileSetPaper(PDEVMODEW pDevMode, const LNTFILE_PAPER* pPaper)
{
    pDevMode->dmPaperSize = pPaper->wPaperSize;
    pDevMode->dmPaperWidth = (SHORT)pPaper->cx;
    pDevMode->dmPaperLength = (SHORT)pPaper->cy;
    StringCchCopyW(pDevMode->dmFormName, ARRAYSIZE(pDevMode->dmFormName), pPaper->pwszName);
}

static VOID
LntFileDefaultDevMode(PDEVMODEW pDevMode, PCWSTR pwszDeviceName)
{
    ZeroMemory(pDevMode, sizeof(*pDevMode));

    if (pwszDeviceName)
        StringCchCopyW(pDevMode->dmDeviceName, ARRAYSIZE(pDevMode->dmDeviceName), pwszDeviceName);

    pDevMode->dmSpecVersion = DM_SPECVERSION;
    pDevMode->dmDriverVersion = LNTFILE_DRIVER_VERSION;
    pDevMode->dmSize = sizeof(DEVMODEW);
    pDevMode->dmDriverExtra = 0;
    pDevMode->dmFields = LNTFILE_DEVMODE_FIELDS;
    pDevMode->dmOrientation = DMORIENT_PORTRAIT;
    pDevMode->dmScale = 100;
    pDevMode->dmCopies = 1;
    pDevMode->dmDefaultSource = LNTFILE_BIN;
    pDevMode->dmPrintQuality = LNTFILE_RESOLUTION;
    pDevMode->dmColor = DMCOLOR_COLOR;
    pDevMode->dmYResolution = LNTFILE_RESOLUTION;
    pDevMode->dmTTOption = DMTT_BITMAP;
    pDevMode->dmCollate = DMCOLLATE_FALSE;
    LntFileSetPaper(pDevMode, LntFileDefaultPaper());
}

static const LNTFILE_PAPER*
LntFileFindPaperByName(PCWSTR pwszName)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(LntFilePapers); i++)
    {
        if (!_wcsicmp(LntFilePapers[i].pwszName, pwszName))
            return &LntFilePapers[i];
    }

    return NULL;
}

static VOID
LntFileMergeDevMode(PDEVMODEW pDevMode, const DEVMODEW* pIn)
{
    const LNTFILE_PAPER* pPaper = NULL;
    WCHAR wszFormName[CCHFORMNAME];

    if (!pIn || pIn->dmSize < FIELD_OFFSET(DEVMODEW, dmOrientation))
        return;

    if ((pIn->dmFields & DM_ORIENTATION) && LNTFILE_DM_HAS(pIn, dmOrientation) &&
        (pIn->dmOrientation == DMORIENT_PORTRAIT || pIn->dmOrientation == DMORIENT_LANDSCAPE))
    {
        pDevMode->dmOrientation = pIn->dmOrientation;
    }

    if ((pIn->dmFields & DM_PAPERSIZE) && LNTFILE_DM_HAS(pIn, dmPaperSize))
        pPaper = LntFileFindPaper(pIn->dmPaperSize);

    if (!pPaper && (pIn->dmFields & DM_FORMNAME) && LNTFILE_DM_HAS(pIn, dmFormName))
    {
        StringCchCopyNW(wszFormName, ARRAYSIZE(wszFormName), pIn->dmFormName, ARRAYSIZE(pIn->dmFormName));
        pPaper = LntFileFindPaperByName(wszFormName);
    }

    if (pPaper)
        LntFileSetPaper(pDevMode, pPaper);
    /* TODO: custom paper sizes given by dmPaperWidth and dmPaperLength */

    if ((pIn->dmFields & DM_SCALE) && LNTFILE_DM_HAS(pIn, dmScale) &&
        pIn->dmScale >= 1 && pIn->dmScale <= 1000)
    {
        pDevMode->dmScale = pIn->dmScale;
    }

    if ((pIn->dmFields & DM_COPIES) && LNTFILE_DM_HAS(pIn, dmCopies) &&
        pIn->dmCopies >= 1 && pIn->dmCopies <= LNTFILE_MAX_COPIES)
    {
        pDevMode->dmCopies = pIn->dmCopies;
    }

    if ((pIn->dmFields & DM_COLOR) && LNTFILE_DM_HAS(pIn, dmColor) &&
        (pIn->dmColor == DMCOLOR_COLOR || pIn->dmColor == DMCOLOR_MONOCHROME))
    {
        pDevMode->dmColor = pIn->dmColor;
    }

    if ((pIn->dmFields & DM_COLLATE) && LNTFILE_DM_HAS(pIn, dmCollate) &&
        (pIn->dmCollate == DMCOLLATE_TRUE || pIn->dmCollate == DMCOLLATE_FALSE))
    {
        pDevMode->dmCollate = pIn->dmCollate;
    }
}

static VOID
LntFileMergePrinterDevMode(PDEVMODEW pDevMode, HANDLE hPrinter)
{
    DWORD cbNeeded = 0;
    PPRINTER_INFO_2W pInfo2;

    if (!hPrinter)
        return;

    if (GetPrinterW(hPrinter, 2, NULL, 0, &cbNeeded) || GetLastError() != ERROR_INSUFFICIENT_BUFFER)
        return;

    pInfo2 = HeapAlloc(GetProcessHeap(), 0, cbNeeded);
    if (!pInfo2)
        return;

    if (GetPrinterW(hPrinter, 2, (PBYTE)pInfo2, cbNeeded, &cbNeeded))
        LntFileMergeDevMode(pDevMode, pInfo2->pDevMode);

    HeapFree(GetProcessHeap(), 0, pInfo2);
}

static DWORD
LntFileCopyNames(PVOID pOutput, DWORD cchName, DWORD cNames, PCWSTR (*pfnName)(DWORD))
{
    DWORD i;
    PWSTR pwszOut = pOutput;

    if (pwszOut)
    {
        for (i = 0; i < cNames; i++)
        {
            ZeroMemory(&pwszOut[i * cchName], cchName * sizeof(WCHAR));
            StringCchCopyW(&pwszOut[i * cchName], cchName, pfnName(i));
        }
    }

    return cNames;
}

static PCWSTR
LntFilePaperName(DWORD Index)
{
    return LntFilePapers[Index].pwszName;
}

static PCWSTR
LntFileBinName(DWORD Index)
{
    UNREFERENCED_PARAMETER(Index);
    return LNTFILE_BIN_NAME;
}

DWORD WINAPI
DrvDeviceCapabilities(HANDLE hPrinter, PWSTR pDeviceName, WORD iDevCap, PVOID pOutput, PDEVMODEW pDevMode)
{
    DWORD i;

    UNREFERENCED_PARAMETER(hPrinter);
    UNREFERENCED_PARAMETER(pDeviceName);
    UNREFERENCED_PARAMETER(pDevMode);

    switch (iDevCap)
    {
        case DC_FIELDS:
            return LNTFILE_DEVMODE_FIELDS;

        case DC_PAPERS:
            if (pOutput)
            {
                for (i = 0; i < ARRAYSIZE(LntFilePapers); i++)
                    ((PWORD)pOutput)[i] = LntFilePapers[i].wPaperSize;
            }
            return ARRAYSIZE(LntFilePapers);

        case DC_PAPERNAMES:
        case DC_MEDIAREADY:
            return LntFileCopyNames(pOutput, LNTFILE_PAPER_NAME_CHARS, ARRAYSIZE(LntFilePapers), LntFilePaperName);

        case DC_PAPERSIZE:
            if (pOutput)
            {
                for (i = 0; i < ARRAYSIZE(LntFilePapers); i++)
                {
                    ((PPOINT)pOutput)[i].x = LntFilePapers[i].cx;
                    ((PPOINT)pOutput)[i].y = LntFilePapers[i].cy;
                }
            }
            return ARRAYSIZE(LntFilePapers);

        case DC_MINEXTENT:
            return MAKELONG(1480, 2100);

        case DC_MAXEXTENT:
            return MAKELONG(2970, 4200);

        case DC_BINS:
            if (pOutput)
                *(PWORD)pOutput = LNTFILE_BIN;
            return 1;

        case DC_BINNAMES:
            return LntFileCopyNames(pOutput, LNTFILE_BIN_NAME_CHARS, 1, LntFileBinName);

        case DC_DUPLEX:
        case DC_STAPLE:
            return 0;

        case DC_SIZE:
            return sizeof(DEVMODEW);

        case DC_EXTRA:
            return 0;

        case DC_VERSION:
            return DM_SPECVERSION;

        case DC_DRIVER:
            return LNTFILE_DRIVER_VERSION;

        case DC_ENUMRESOLUTIONS:
            if (pOutput)
            {
                ((PLONG)pOutput)[0] = LNTFILE_RESOLUTION;
                ((PLONG)pOutput)[1] = LNTFILE_RESOLUTION;
            }
            return 1;

        case DC_FILEDEPENDENCIES:
        case DC_PERSONALITY:
        case DC_MEDIATYPES:
        case DC_MEDIATYPENAMES:
            return 0;

        case DC_TRUETYPE:
            return DCTT_BITMAP;

        case DC_ORIENTATION:
            return LNTFILE_ORIENTATION;

        case DC_COPIES:
            return LNTFILE_MAX_COPIES;

        case DC_COLLATE:
        case DC_COLORDEVICE:
            return 1;

        case DC_NUP:
            if (pOutput)
                *(PDWORD)pOutput = 1;
            return 1;
    }

    /* TODO: DC_EMF_COMPLIANT and DC_DATATYPE_PRODUCED once the driver spools EMF */
    SetLastError(ERROR_NOT_SUPPORTED);
    return GDI_ERROR;
}

LONG WINAPI
DrvDocumentPropertySheets(PPROPSHEETUI_INFO pPSUIInfo, LPARAM lParam)
{
    DEVMODEW DevMode;
    PDOCUMENTPROPERTYHEADER pHeader;

    if (pPSUIInfo)
    {
        /* TODO: document property pages (paper, orientation, copies) */
        if (pPSUIInfo->Reason == PROPSHEETUI_REASON_SET_RESULT)
            pPSUIInfo->Result = ((PSETRESULT_INFO)lParam)->Result;

        return CPSUI_OK;
    }

    pHeader = (PDOCUMENTPROPERTYHEADER)lParam;
    if (!pHeader || pHeader->cbSize < sizeof(*pHeader))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return -1;
    }

    if (!pHeader->fMode || !pHeader->pdmOut)
        return sizeof(DEVMODEW);

    LntFileDefaultDevMode(&DevMode, pHeader->pszPrinterName);
    LntFileMergePrinterDevMode(&DevMode, pHeader->hPrinter);

    if (pHeader->fMode & DM_IN_BUFFER)
        LntFileMergeDevMode(&DevMode, pHeader->pdmIn);

    if (pHeader->fMode & DM_OUT_BUFFER)
    {
        if (pHeader->cbOut < sizeof(DEVMODEW))
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return -1;
        }

        CopyMemory(pHeader->pdmOut, &DevMode, sizeof(DEVMODEW));
    }

    return IDOK;
}

BOOL WINAPI
DrvConvertDevMode(LPWSTR pPrinterName, PDEVMODEW pdmIn, PDEVMODEW pdmOut, PLONG pcbNeeded, DWORD fMode)
{
    DEVMODEW DevMode;
    LONG cbOut;
    WORD dmSizeOut;

    if (!pcbNeeded)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (fMode == CDM_DRIVER_DEFAULT)
    {
        if (!pdmOut || *pcbNeeded < (LONG)sizeof(DEVMODEW))
        {
            *pcbNeeded = sizeof(DEVMODEW);
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }

        LntFileDefaultDevMode(pdmOut, pPrinterName);
        *pcbNeeded = sizeof(DEVMODEW);
        return TRUE;
    }

    if (fMode != CDM_CONVERT)
    {
        /* TODO: CDM_CONVERT351 */
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!pdmIn || !pdmOut ||
        pdmIn->dmSize < FIELD_OFFSET(DEVMODEW, dmFields) ||
        pdmOut->dmSize < FIELD_OFFSET(DEVMODEW, dmFields) ||
        pdmOut->dmSize > sizeof(DEVMODEW))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    cbOut = pdmOut->dmSize + pdmOut->dmDriverExtra;
    if (*pcbNeeded < cbOut)
    {
        *pcbNeeded = cbOut;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    LntFileDefaultDevMode(&DevMode, pPrinterName);
    LntFileMergeDevMode(&DevMode, pdmIn);

    dmSizeOut = pdmOut->dmSize;
    ZeroMemory(pdmOut, cbOut);
    CopyMemory(pdmOut, &DevMode, dmSizeOut);
    pdmOut->dmSize = dmSizeOut;
    pdmOut->dmDriverExtra = (WORD)(cbOut - dmSizeOut);
    *pcbNeeded = cbOut;
    return TRUE;
}

BOOL WINAPI
DevQueryPrintEx(PDEVQUERYPRINT_INFO pDQPInfo)
{
    if (!pDQPInfo || pDQPInfo->cbSize < sizeof(*pDQPInfo))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    pDQPInfo->cchNeeded = 0;
    return TRUE;
}

/* TODO: DrvDevicePropertySheets printer property pages */
