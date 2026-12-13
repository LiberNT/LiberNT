/*
 * PROJECT:     LiberNT GDI32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     User-mode printer drivers and printer device contexts
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <precomp.h>
#include <ntumpd.h>

#define NDEBUG
#include <debug.h>

static PUMPDEV gpumpdList;

static
BOOL
UMPD_bIsLoadedDriverLocked(
    _In_opt_ PUMPDEV pumpd)
{
    PUMPDEV pumpdCurrent;

    for (pumpdCurrent = gpumpdList; pumpdCurrent; pumpdCurrent = pumpdCurrent->pumpdNext)
    {
        if (pumpdCurrent == pumpd)
        {
            ASSERT(pumpd->Sig == PDEV_UMPD_ID);
            ASSERT(pumpd->dwDriverCount > 0);
            return TRUE;
        }
    }

    return FALSE;
}

static
BOOL
UMPD_bReferenceDriver(
    _In_opt_ PUMPDEV pumpd)
{
    BOOL bLoaded;

    RtlEnterCriticalSection(&semLocal);
    bLoaded = UMPD_bIsLoadedDriverLocked(pumpd);
    if (bLoaded)
        pumpd->dwDriverCount++;
    RtlLeaveCriticalSection(&semLocal);

    return bLoaded;
}

static
VOID
UMPD_vReleaseDriver(
    _In_ PUMPDEV pumpd)
{
    PUMPDEV *ppumpd;
    PFN_DrvDisableDriver pfnDisableDriver;
    BOOL bFree;

    RtlEnterCriticalSection(&semLocal);
    ASSERT(UMPD_bIsLoadedDriverLocked(pumpd));
    bFree = (--pumpd->dwDriverCount == 0);
    if (bFree)
    {
        for (ppumpd = &gpumpdList; *ppumpd; ppumpd = &(*ppumpd)->pumpdNext)
        {
            if (*ppumpd == pumpd)
            {
                *ppumpd = pumpd->pumpdNext;
                break;
            }
        }
    }
    RtlLeaveCriticalSection(&semLocal);

    if (!bFree)
        return;

    pfnDisableDriver = (PFN_DrvDisableDriver)pumpd->apfn[INDEX_DrvDisableDriver];
    if (pfnDisableDriver)
        pfnDisableDriver();

    FreeLibrary(pumpd->hModule);
    HEAP_free(pumpd->pdi5Info);
    HEAP_free(pumpd);
}

static
PDRIVER_INFO_5W
UMPD_pdi5GetDriverInfo(
    _In_ HANDLE hPrinter)
{
    PDRIVER_INFO_5W pdi5;
    DWORD cbNeeded = 0;

    fpGetPrinterDriverW(hPrinter, NULL, 5, NULL, 0, &cbNeeded);
    if (cbNeeded < sizeof(DRIVER_INFO_5W))
        return NULL;

    pdi5 = HEAP_alloc(cbNeeded);
    if (!pdi5)
        return NULL;

    if (!fpGetPrinterDriverW(hPrinter, NULL, 5, (PBYTE)pdi5, cbNeeded, &cbNeeded) || !pdi5->pDriverPath)
    {
        HEAP_free(pdi5);
        return NULL;
    }

    return pdi5;
}

static
PUMPDEV
UMPD_pLoadDriver(
    _In_ HANDLE hPrinter)
{
    PDRIVER_INFO_5W pdi5;
    PUMPDEV pumpd;
    HMODULE hModule;
    PFN_DrvQueryDriverInfo pfnQueryDriverInfo;
    PFN_DrvEnableDriver pfnEnableDriver;
    DRVENABLEDATA ded;
    DWORD dwUserMode = 0, cbNeeded = 0;
    ULONG i;

    pdi5 = UMPD_pdi5GetDriverInfo(hPrinter);
    if (!pdi5)
        return NULL;

    RtlEnterCriticalSection(&semLocal);
    for (pumpd = gpumpdList; pumpd; pumpd = pumpd->pumpdNext)
    {
        if (_wcsicmp(pumpd->pdi5Info->pDriverPath, pdi5->pDriverPath) == 0)
        {
            pumpd->dwDriverCount++;
            break;
        }
    }
    RtlLeaveCriticalSection(&semLocal);

    if (pumpd)
    {
        HEAP_free(pdi5);
        return pumpd;
    }

    hModule = LoadLibraryExW(pdi5->pDriverPath, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!hModule)
    {
        DPRINT1("Could not load printer driver %S (error %lu)\n", pdi5->pDriverPath, GetLastError());
        HEAP_free(pdi5);
        return NULL;
    }

    pfnQueryDriverInfo = (PFN_DrvQueryDriverInfo)GetProcAddress(hModule, "DrvQueryDriverInfo");
    pfnEnableDriver = (PFN_DrvEnableDriver)GetProcAddress(hModule, "DrvEnableDriver");
    RtlZeroMemory(&ded, sizeof(ded));

    /* TODO: kernel-mode printer drivers, which do not report DRVQUERY_USERMODE */
    if (!pfnQueryDriverInfo || !pfnEnableDriver ||
        !pfnQueryDriverInfo(DRVQUERY_USERMODE, &dwUserMode, sizeof(dwUserMode), &cbNeeded) || !dwUserMode ||
        !pfnEnableDriver(DDI_DRIVER_VERSION_NT5_01, sizeof(ded), &ded) || (ded.c && !ded.pdrvfn))
    {
        DPRINT1("%S is not a usable user-mode printer driver\n", pdi5->pDriverPath);
        FreeLibrary(hModule);
        HEAP_free(pdi5);
        SetLastError(ERROR_UNKNOWN_PRINTER_DRIVER);
        return NULL;
    }

    pumpd = RtlAllocateHeap(hProcessHeap, HEAP_ZERO_MEMORY, sizeof(*pumpd));
    if (!pumpd)
    {
        FreeLibrary(hModule);
        HEAP_free(pdi5);
        return NULL;
    }

    pumpd->Sig = PDEV_UMPD_ID;
    pumpd->pdi5Info = pdi5;
    pumpd->hModule = hModule;
    pumpd->dwDriverAttributes = pdi5->dwDriverAttributes;
    pumpd->dwConfigVersion = pdi5->dwConfigVersion;
    pumpd->dwDriverCount = 1;

    for (i = 0; i < ded.c; i++)
    {
        if (ded.pdrvfn[i].iFunc < INDEX_LAST)
            pumpd->apfn[ded.pdrvfn[i].iFunc] = (PVOID)ded.pdrvfn[i].pfn;
    }

    if (!pumpd->apfn[INDEX_DrvEnablePDEV] || !pumpd->apfn[INDEX_DrvCompletePDEV] ||
        !pumpd->apfn[INDEX_DrvDisablePDEV] || !pumpd->apfn[INDEX_DrvEnableSurface] ||
        !pumpd->apfn[INDEX_DrvDisableSurface])
    {
        DPRINT1("%S lacks a required DDI function\n", pdi5->pDriverPath);
        FreeLibrary(hModule);
        HEAP_free(pdi5);
        HEAP_free(pumpd);
        SetLastError(ERROR_UNKNOWN_PRINTER_DRIVER);
        return NULL;
    }

    RtlEnterCriticalSection(&semLocal);
    pumpd->pumpdNext = gpumpdList;
    gpumpdList = pumpd;
    RtlLeaveCriticalSection(&semLocal);

    return pumpd;
}

static
PUMDHPDEV_DATA
UMPD_pumdhpdev(
    _In_opt_ DHPDEV dhpdev)
{
    PUMDHPDEV_DATA pumdhpdev = (PUMDHPDEV_DATA)dhpdev;

    if (!pumdhpdev || !pumdhpdev->pUMPDev || ((PUMPDEV)pumdhpdev->pUMPDev)->Sig != PDEV_UMPD_ID)
        return NULL;

    return pumdhpdev;
}

static
INT
UMPD_iEnablePDEV(
    _In_ PUMPDPKTHEAD pkt,
    _Out_ PUMPDRET_ENABLEPDEV pret)
{
    PUMPDPKT_ENABLEPDEV p = (PUMPDPKT_ENABLEPDEV)pkt;
    PUMPDEV pumpd = (PUMPDEV)pkt->humpd;
    PFN_DrvEnablePDEV pfnEnablePDEV;
    PUMDHPDEV_DATA pumdhpdev;
    DHPDEV dhpdev;

    if (pkt->Size < (INT)(FIELD_OFFSET(UMPDPKT_ENABLEPDEV, DevMode) + max(p->cjDevMode, sizeof(DEVMODEW))))
        return GDI_ERROR;

    if (!UMPD_bReferenceDriver(pumpd))
        return GDI_ERROR;

    pumdhpdev = RtlAllocateHeap(hProcessHeap, HEAP_ZERO_MEMORY, sizeof(*pumdhpdev));
    if (!pumdhpdev)
    {
        UMPD_vReleaseDriver(pumpd);
        return GDI_ERROR;
    }

    p->wszLogAddress[UMPD_MAX_NAME - 1] = UNICODE_NULL;
    p->wszDeviceName[UMPD_MAX_NAME - 1] = UNICODE_NULL;

    pfnEnablePDEV = (PFN_DrvEnablePDEV)pumpd->apfn[INDEX_DrvEnablePDEV];
    dhpdev = pfnEnablePDEV(&p->DevMode,
                           p->wszLogAddress[0] ? p->wszLogAddress : NULL,
                           min(p->cPatterns, HS_DDI_MAX),
                           pret->ahsurfPatterns,
                           sizeof(GDIINFO),
                           (PULONG)&pret->GdiInfo,
                           sizeof(DEVINFO),
                           &pret->DevInfo,
                           p->hdev,
                           p->wszDeviceName,
                           p->hDriver);
    if (!dhpdev)
    {
        HEAP_free(pumdhpdev);
        UMPD_vReleaseDriver(pumpd);
        pret->dhpdev = NULL;
        return 0;
    }

    pumdhpdev->pUMPDev = pumpd;
    pumdhpdev->dhpdev = dhpdev;
    pret->dhpdev = (DHPDEV)pumdhpdev;
    return 0;
}

static
INT
UMPD_iCallDhpdev(
    _In_ PUMPDPKTHEAD pkt,
    _Out_ PUMPDRET_VALUE pret)
{
    PUMPDPKT_DHPDEV p = (PUMPDPKT_DHPDEV)pkt;
    PUMDHPDEV_DATA pumdhpdev;
    PUMPDEV pumpd;

    if (pkt->Size < (INT)sizeof(*p))
        return GDI_ERROR;

    pumdhpdev = UMPD_pumdhpdev(p->dhpdev);
    if (!pumdhpdev)
        return GDI_ERROR;

    pumpd = pumdhpdev->pUMPDev;

    switch (pkt->Index)
    {
        case INDEX_DrvCompletePDEV:
            ((PFN_DrvCompletePDEV)pumpd->apfn[INDEX_DrvCompletePDEV])(pumdhpdev->dhpdev, p->hdev);
            break;

        case INDEX_DrvEnableSurface:
            pret->hsurf = ((PFN_DrvEnableSurface)pumpd->apfn[INDEX_DrvEnableSurface])(pumdhpdev->dhpdev);
            break;

        case INDEX_DrvDisableSurface:
            ((PFN_DrvDisableSurface)pumpd->apfn[INDEX_DrvDisableSurface])(pumdhpdev->dhpdev);
            break;

        case INDEX_DrvDisablePDEV:
            ((PFN_DrvDisablePDEV)pumpd->apfn[INDEX_DrvDisablePDEV])(pumdhpdev->dhpdev);
            pumdhpdev->pUMPDev = NULL;
            HEAP_free(pumdhpdev);
            UMPD_vReleaseDriver(pumpd);
            break;

        default:
            return GDI_ERROR;
    }

    return 0;
}

static
INT
UMPD_iCallSurface(
    _In_ PUMPDPKTHEAD pkt,
    _Out_ PUMPDRET_VALUE pret)
{
    PUMPDPKT_SURFOBJ p = (PUMPDPKT_SURFOBJ)pkt;
    PUMDHPDEV_DATA pumdhpdev;
    PUMPDEV pumpd;
    PVOID pfn;
    SURFOBJ so;

    if (pkt->Size < (INT)sizeof(*p))
        return GDI_ERROR;

    pumdhpdev = UMPD_pumdhpdev(p->so.dhpdev);
    if (!pumdhpdev)
        return GDI_ERROR;

    pumpd = pumdhpdev->pUMPDev;
    pfn = pumpd->apfn[pkt->Index];
    if (!pfn)
    {
        pret->bRet = FALSE;
        return 0;
    }

    so = p->so;
    so.dhpdev = pumdhpdev->dhpdev;
    p->wszDocName[UMPD_MAX_NAME - 1] = UNICODE_NULL;

    switch (pkt->Index)
    {
        case INDEX_DrvStartDoc:
            pret->bRet = ((PFN_DrvStartDoc)pfn)(&so, p->wszDocName[0] ? p->wszDocName : NULL, p->dwJobId);
            break;

        case INDEX_DrvEndDoc:
            pret->bRet = ((PFN_DrvEndDoc)pfn)(&so, p->fl);
            break;

        case INDEX_DrvStartPage:
            pret->bRet = ((PFN_DrvStartPage)pfn)(&so);
            break;

        case INDEX_DrvSendPage:
            pret->bRet = ((PFN_DrvSendPage)pfn)(&so);
            break;

        default:
            return GDI_ERROR;
    }

    return 0;
}

INT
WINAPI
GdiPrinterThunk(
    _In_ PUMPDPKTHEAD pkt,
    _Out_writes_bytes_(cjOut) PVOID pvOut,
    _In_ INT cjOut)
{
    if (!pkt || !pvOut || pkt->Size < (INT)sizeof(UMPDPKTHEAD) || cjOut < (INT)sizeof(UMPDRET_VALUE))
        return GDI_ERROR;

    RtlZeroMemory(pvOut, cjOut);

    switch (pkt->Index)
    {
        case INDEX_DrvEnablePDEV:
            if (cjOut < (INT)sizeof(UMPDRET_ENABLEPDEV))
                return GDI_ERROR;
            return UMPD_iEnablePDEV(pkt, pvOut);

        case INDEX_DrvCompletePDEV:
        case INDEX_DrvDisablePDEV:
        case INDEX_DrvEnableSurface:
        case INDEX_DrvDisableSurface:
            return UMPD_iCallDhpdev(pkt, pvOut);

        case INDEX_DrvStartDoc:
        case INDEX_DrvEndDoc:
        case INDEX_DrvStartPage:
        case INDEX_DrvSendPage:
            return UMPD_iCallSurface(pkt, pvOut);

        default:
            /* TODO: the other DDI functions a user-mode printer driver may implement */
            DPRINT1("Printer driver call %d is not handled\n", pkt->Index);
            return GDI_ERROR;
    }
}

static
PWSTR
UMPD_pwszDuplicate(
    _In_opt_ PCWSTR pwsz)
{
    SIZE_T cb;
    PWSTR pwszCopy;

    if (!pwsz)
        return NULL;

    cb = (wcslen(pwsz) + 1) * sizeof(WCHAR);
    pwszCopy = HEAP_alloc(cb);
    if (pwszCopy)
        RtlCopyMemory(pwszCopy, pwsz, cb);

    return pwszCopy;
}

static
PDEVMODEW
UMPD_pdmGetDevMode(
    _In_ HANDLE hPrinter,
    _In_ PWSTR pwszDevice,
    _In_opt_ PDEVMODEW pdmInit)
{
    PDEVMODEW pdm;
    LONG cjDevMode;

    if (pdmInit)
    {
        if (pdmInit->dmSize < FIELD_OFFSET(DEVMODEW, dmFields) + sizeof(pdmInit->dmFields))
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return NULL;
        }

        cjDevMode = pdmInit->dmSize + pdmInit->dmDriverExtra;
        pdm = HEAP_alloc(cjDevMode);
        if (pdm)
            RtlCopyMemory(pdm, pdmInit, cjDevMode);
        return pdm;
    }

    cjDevMode = fpDocumentPropertiesW(NULL, hPrinter, pwszDevice, NULL, NULL, 0);
    if (cjDevMode < (LONG)(FIELD_OFFSET(DEVMODEW, dmFields) + sizeof(pdmInit->dmFields)))
        return NULL;

    pdm = HEAP_alloc(cjDevMode);
    if (!pdm)
        return NULL;

    if (fpDocumentPropertiesW(NULL, hPrinter, pwszDevice, pdm, NULL, DM_OUT_BUFFER) != IDOK)
    {
        HEAP_free(pdm);
        return NULL;
    }

    return pdm;
}

HDC
WINAPI
UMPD_hCreatePrinterDC(
    _In_ PUNICODE_STRING pustrDevice,
    _In_opt_ LPCWSTR pwszOutput,
    _In_opt_ PDEVMODEW pdmInit,
    _In_ ULONG iType)
{
    HANDLE hPrinter = NULL;
    PDEVMODEW pdm;
    PUMPDEV pumpd;
    PLDC pldc;
    HDC hdc;
    HUMPD humpdPrevious = NULL, humpdUnused = NULL;
    UNICODE_STRING ustrOutput;
    PVOID pUMdhpdev = NULL;

    if (!pustrDevice || !pustrDevice->Buffer || !pustrDevice->Length)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    if (!ghSpooler && !LoadTheSpoolerDrv())
        return NULL;

    if (!fpOpenPrinterW(pustrDevice->Buffer, &hPrinter, NULL))
        return NULL;

    pdm = UMPD_pdmGetDevMode(hPrinter, pustrDevice->Buffer, pdmInit);
    pldc = RtlAllocateHeap(hProcessHeap, HEAP_ZERO_MEMORY, sizeof(*pldc));
    pumpd = (pdm && pldc) ? UMPD_pLoadDriver(hPrinter) : NULL;
    if (!pumpd)
    {
        if (pldc)
            HEAP_free(pldc);
        if (pdm)
            HEAP_free(pdm);
        fpClosePrinter(hPrinter);
        return NULL;
    }

    if (pwszOutput)
        RtlInitUnicodeString(&ustrOutput, pwszOutput);

    NtGdiSetPUMPDOBJ((HUMPD)pumpd, TRUE, &humpdPrevious, NULL);
    hdc = NtGdiOpenDCW(pustrDevice,
                       pdm,
                       pwszOutput ? &ustrOutput : NULL,
                       iType,
                       FALSE,
                       hPrinter,
                       &pUMdhpdev);
    NtGdiSetPUMPDOBJ(humpdPrevious, TRUE, &humpdUnused, NULL);
    ASSERT(humpdUnused == (HUMPD)pumpd);

    if (!hdc)
    {
        UMPD_vReleaseDriver(pumpd);
        HEAP_free(pldc);
        HEAP_free(pdm);
        fpClosePrinter(hPrinter);
        return NULL;
    }

    ASSERT(GDI_HANDLE_GET_TYPE(hdc) == GDILoObjType_LO_ALTDC_TYPE);

    pldc->hDC = hdc;
    pldc->iType = LDC_LDC;
    pldc->hPrinter = hPrinter;
    pldc->pwszPort = UMPD_pwszDuplicate(pwszOutput);
    pldc->pdm = pdm;
    pldc->pUMPDev = pumpd;
    pldc->pUMdhpdev = pUMdhpdev;
    GdiSetLDC(hdc, pldc);

    return hdc;
}

BOOL
WINAPI
UMPD_bDeletePrinterDC(
    _In_ HDC hdc,
    _In_ PLDC pldc)
{
    ASSERT(pldc);
    ASSERT(pldc->hDC == hdc);
    ASSERT(pldc->iType != LDC_EMFLDC);

    GdiSetLDC(hdc, NULL);
    if (!NtGdiDeleteObjectApp(hdc))
    {
        GdiSetLDC(hdc, pldc);
        return FALSE;
    }

    if (pldc->hPrinter)
        fpClosePrinter(pldc->hPrinter);
    if (pldc->pUMPDev)
        UMPD_vReleaseDriver(pldc->pUMPDev);
    if (pldc->pwszPort)
        HEAP_free(pldc->pwszPort);
    if (pldc->pdm)
        HEAP_free(pldc->pdm);
    HEAP_free(pldc);

    return TRUE;
}
