/*
 * PROJECT:     LiberNT Win32 Graphical Subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     User-mode printer driver devices
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <win32k.h>
#include <ntumpd.h>
DBG_DEFAULT_CHANNEL(EngPDev);

LRESULT
APIENTRY
co_UserCBClientPrinterThunk(
    PVOID pkt,
    INT InSize,
    PVOID pvOutData,
    INT OutSize);

typedef struct _UMPD_CONTEXT
{
    LIST_ENTRY leLink;
    PPDEVOBJ ppdev;
    PEPROCESS Process;
    HUMPD humpd;
    HANDLE hSpool;
    WCHAR awcDeviceName[UMPD_MAX_NAME];
    WCHAR awcLogAddress[UMPD_MAX_NAME];
} UMPD_CONTEXT, *PUMPD_CONTEXT;

static LIST_ENTRY gleUmpdContexts;
static HSEMAPHORE ghsemUmpd;

CODE_SEG("INIT")
NTSTATUS
NTAPI
InitUMPDImpl(VOID)
{
    InitializeListHead(&gleUmpdContexts);
    ghsemUmpd = EngCreateSemaphore();
    if (!ghsemUmpd)
        return STATUS_INSUFFICIENT_RESOURCES;
    return STATUS_SUCCESS;
}

VOID
NTAPI
FreeUMPDImpl(VOID)
{
    if (ghsemUmpd)
    {
        ASSERT(IsListEmpty(&gleUmpdContexts));
        EngDeleteSemaphore(ghsemUmpd);
        ghsemUmpd = NULL;
    }
}

static
PUMPD_CONTEXT
UMPD_pctxFindLocked(
    _In_opt_ PPDEVOBJ ppdev,
    _In_opt_ DHPDEV dhpdev)
{
    PLIST_ENTRY ple;
    PUMPD_CONTEXT pctx;
    PEPROCESS Process = PsGetCurrentProcess();

    ASSERT(ppdev || dhpdev);

    for (ple = gleUmpdContexts.Flink; ple != &gleUmpdContexts; ple = ple->Flink)
    {
        pctx = CONTAINING_RECORD(ple, UMPD_CONTEXT, leLink);
        ASSERT(pctx->ppdev);
        ASSERT(pctx->ppdev->flFlags & PDEV_UMPD);

        if (pctx->Process != Process)
            continue;

        if (ppdev ? (pctx->ppdev == ppdev) : (pctx->ppdev->dhpdev == dhpdev))
            return pctx;
    }

    return NULL;
}

static
BOOL
UMPD_bGetCallContext(
    _In_opt_ PPDEVOBJ ppdev,
    _In_opt_ DHPDEV dhpdev,
    _Out_ HUMPD *phumpd)
{
    PUMPD_CONTEXT pctx;
    BOOL bFound;

    *phumpd = NULL;

    if (PsIsThreadTerminating(PsGetCurrentThread()))
        return FALSE;

    EngAcquireSemaphoreShared(ghsemUmpd);
    pctx = UMPD_pctxFindLocked(ppdev, dhpdev);
    bFound = (pctx != NULL);
    if (bFound)
        *phumpd = pctx->humpd;
    EngReleaseSemaphore(ghsemUmpd);

    return bFound;
}

static
BOOL
UMPD_bCallback(
    _Inout_ PUMPDPKTHEAD pHead,
    _In_ ULONG cjIn,
    _In_ ULONG iIndex,
    _In_opt_ HUMPD humpd,
    _Out_writes_bytes_(cjOut) PVOID pvOut,
    _In_ ULONG cjOut)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(cjIn >= sizeof(UMPDPKTHEAD));
    ASSERT(cjIn <= MAXLONG);
    ASSERT(cjOut <= UMPD_MAX_RETURN_SIZE);
    ASSERT(iIndex < INDEX_LAST);

    pHead->Size = (INT)cjIn;
    pHead->Index = (INT)iIndex;
    pHead->RetSize = (INT)cjOut;
    pHead->Reserved = 0;
    pHead->humpd = humpd;

    RtlZeroMemory(pvOut, cjOut);
    return co_UserCBClientPrinterThunk(pHead, (INT)cjIn, pvOut, (INT)cjOut) == 0;
}

static
VOID
UMPD_vCopyName(
    _Out_writes_(UMPD_MAX_NAME) PWSTR pwszDest,
    _In_opt_ PCWSTR pwszSource)
{
    pwszDest[0] = UNICODE_NULL;
    if (pwszSource)
        RtlStringCchCopyW(pwszDest, UMPD_MAX_NAME, pwszSource);
}

static
DHPDEV
APIENTRY
UMPD_DrvEnablePDEV(
    _In_ DEVMODEW *pdm,
    _In_ LPWSTR pwszLogAddress,
    _In_ ULONG cPat,
    _Out_writes_opt_(cPat) HSURF *phsurfPatterns,
    _In_ ULONG cjCaps,
    _Out_writes_bytes_(cjCaps) ULONG *pdevcaps,
    _In_ ULONG cjDevInfo,
    _Out_writes_bytes_(cjDevInfo) DEVINFO *pdi,
    _In_ HDEV hdev,
    _In_ LPWSTR pwszDeviceName,
    _In_ HANDLE hDriver)
{
    PPDEVOBJ ppdev = (PPDEVOBJ)hdev;
    PUMPDPKT_ENABLEPDEV pkt;
    PUMPDRET_ENABLEPDEV pret;
    PUMPD_CONTEXT pctx;
    UMPDPKT_DHPDEV pktDisable;
    UMPDRET_VALUE retDisable;
    PPALETTE ppal;
    HUMPD humpd = NULL;
    DHPDEV dhpdev = NULL;
    ULONG cjDevMode, cjIn, i;

    UNREFERENCED_PARAMETER(pwszLogAddress);
    UNREFERENCED_PARAMETER(pwszDeviceName);
    UNREFERENCED_PARAMETER(hDriver);

    ASSERT(ppdev);
    ASSERT(ppdev->flFlags & PDEV_UMPD);
    ASSERT(pdm);
    ASSERT(pdevcaps);
    ASSERT(pdi);

    cjDevMode = (ULONG)pdm->dmSize + pdm->dmDriverExtra;
    cjIn = FIELD_OFFSET(UMPDPKT_ENABLEPDEV, DevMode) + max(cjDevMode, sizeof(DEVMODEW));

    pkt = ExAllocatePoolZero(PagedPool, cjIn, GDITAG_UMPD);
    if (!pkt)
        return NULL;

    pret = ExAllocatePoolZero(PagedPool, sizeof(*pret), GDITAG_UMPD);
    if (!pret)
    {
        ExFreePoolWithTag(pkt, GDITAG_UMPD);
        return NULL;
    }

    EngAcquireSemaphoreShared(ghsemUmpd);
    pctx = UMPD_pctxFindLocked(ppdev, NULL);
    if (pctx)
    {
        humpd = pctx->humpd;
        pkt->hDriver = pctx->hSpool;
        UMPD_vCopyName(pkt->wszDeviceName, pctx->awcDeviceName);
        UMPD_vCopyName(pkt->wszLogAddress, pctx->awcLogAddress);
    }
    EngReleaseSemaphore(ghsemUmpd);

    if (!pctx || PsIsThreadTerminating(PsGetCurrentThread()))
    {
        ExFreePoolWithTag(pret, GDITAG_UMPD);
        ExFreePoolWithTag(pkt, GDITAG_UMPD);
        return NULL;
    }

    pkt->hdev = hdev;
    pkt->cPatterns = min(cPat, HS_DDI_MAX);
    pkt->cjDevMode = cjDevMode;
    RtlCopyMemory(&pkt->DevMode, pdm, cjDevMode);

    if (UMPD_bCallback(&pkt->Head, cjIn, INDEX_DrvEnablePDEV, humpd, pret, sizeof(*pret)) &&
        pret->dhpdev)
    {
        dhpdev = pret->dhpdev;

        ppal = PALETTE_ShareLockPalette(pret->DevInfo.hpalDefault);
        if (ppal)
        {
            PALETTE_ShareUnlockPalette(ppal);

            RtlZeroMemory(pdevcaps, cjCaps);
            RtlCopyMemory(pdevcaps, &pret->GdiInfo, min(cjCaps, sizeof(GDIINFO)));
            RtlZeroMemory(pdi, cjDevInfo);
            RtlCopyMemory(pdi, &pret->DevInfo, min(cjDevInfo, sizeof(DEVINFO)));

            /* TODO: take the driver's own hatch pattern surfaces once they are validated */
            for (i = 0; phsurfPatterns && i < cPat; i++)
                phsurfPatterns[i] = NULL;
        }
        else
        {
            ERR("User-mode printer driver returned an invalid default palette %p\n", pret->DevInfo.hpalDefault);

            RtlZeroMemory(&pktDisable, sizeof(pktDisable));
            pktDisable.dhpdev = dhpdev;
            pktDisable.hdev = hdev;
            UMPD_bCallback(&pktDisable.Head, sizeof(pktDisable), INDEX_DrvDisablePDEV, humpd,
                           &retDisable, sizeof(retDisable));
            dhpdev = NULL;
        }
    }

    ExFreePoolWithTag(pret, GDITAG_UMPD);
    ExFreePoolWithTag(pkt, GDITAG_UMPD);
    return dhpdev;
}

static
VOID
UMPD_vCallDhpdev(
    _In_ ULONG iIndex,
    _In_ DHPDEV dhpdev,
    _In_opt_ HDEV hdev,
    _Out_ PUMPDRET_VALUE pret)
{
    UMPDPKT_DHPDEV pkt;
    HUMPD humpd;

    RtlZeroMemory(pret, sizeof(*pret));

    if (!UMPD_bGetCallContext((PPDEVOBJ)hdev, dhpdev, &humpd))
        return;

    RtlZeroMemory(&pkt, sizeof(pkt));
    pkt.dhpdev = dhpdev;
    pkt.hdev = hdev;
    if (!UMPD_bCallback(&pkt.Head, sizeof(pkt), iIndex, humpd, pret, sizeof(*pret)))
        RtlZeroMemory(pret, sizeof(*pret));
}

static
VOID
APIENTRY
UMPD_DrvCompletePDEV(
    _In_ DHPDEV dhpdev,
    _In_ HDEV hdev)
{
    UMPDRET_VALUE ret;

    ASSERT(hdev);
    UMPD_vCallDhpdev(INDEX_DrvCompletePDEV, dhpdev, hdev, &ret);
}

static
VOID
APIENTRY
UMPD_DrvDisablePDEV(
    _In_ DHPDEV dhpdev)
{
    UMPDRET_VALUE ret;

    UMPD_vCallDhpdev(INDEX_DrvDisablePDEV, dhpdev, NULL, &ret);
}

static
HSURF
APIENTRY
UMPD_DrvEnableSurface(
    _In_ DHPDEV dhpdev)
{
    UMPDRET_VALUE ret;
    PSURFACE psurf;
    HSURF hsurf = NULL;

    UMPD_vCallDhpdev(INDEX_DrvEnableSurface, dhpdev, NULL, &ret);
    if (!ret.hsurf)
        return NULL;

    psurf = SURFACE_ShareLockSurface(ret.hsurf);
    if (psurf)
    {
        if (psurf->SurfObj.dhpdev == dhpdev &&
            psurf->SurfObj.hdev &&
            (((PPDEVOBJ)psurf->SurfObj.hdev)->flFlags & PDEV_UMPD))
        {
            hsurf = ret.hsurf;
        }
        SURFACE_ShareUnlockSurface(psurf);
    }

    if (!hsurf)
        ERR("User-mode printer driver returned surface %p that is not associated with its device\n", ret.hsurf);

    return hsurf;
}

static
VOID
APIENTRY
UMPD_DrvDisableSurface(
    _In_ DHPDEV dhpdev)
{
    UMPDRET_VALUE ret;

    UMPD_vCallDhpdev(INDEX_DrvDisableSurface, dhpdev, NULL, &ret);
}

static
BOOL
UMPD_bCallSurface(
    _In_ ULONG iIndex,
    _In_ SURFOBJ *pso,
    _In_opt_ PCWSTR pwszDocName,
    _In_ DWORD dwJobId,
    _In_ FLONG fl)
{
    PUMPDPKT_SURFOBJ pkt;
    UMPDRET_VALUE ret;
    HUMPD humpd;
    BOOL bRet;

    ASSERT(pso);

    if (!UMPD_bGetCallContext(NULL, pso->dhpdev, &humpd))
        return FALSE;

    pkt = ExAllocatePoolZero(PagedPool, sizeof(*pkt), GDITAG_UMPD);
    if (!pkt)
        return FALSE;

    pkt->so = *pso;
    if (!(pso->fjBitmap & BMF_USERMEM))
    {
        /* TODO: map the bits of a kernel-memory surface into the driver's process */
        pkt->so.pvBits = NULL;
        pkt->so.pvScan0 = NULL;
    }
    pkt->dwJobId = dwJobId;
    pkt->fl = fl;
    UMPD_vCopyName(pkt->wszDocName, pwszDocName);

    bRet = UMPD_bCallback(&pkt->Head, sizeof(*pkt), iIndex, humpd, &ret, sizeof(ret)) && ret.bRet;

    ExFreePoolWithTag(pkt, GDITAG_UMPD);
    return bRet;
}

static
BOOL
APIENTRY
UMPD_DrvStartDoc(
    _In_ SURFOBJ *pso,
    _In_ LPWSTR pwszDocName,
    _In_ DWORD dwJobId)
{
    return UMPD_bCallSurface(INDEX_DrvStartDoc, pso, pwszDocName, dwJobId, 0);
}

static
BOOL
APIENTRY
UMPD_DrvEndDoc(
    _In_ SURFOBJ *pso,
    _In_ FLONG fl)
{
    return UMPD_bCallSurface(INDEX_DrvEndDoc, pso, NULL, 0, fl);
}

static
BOOL
APIENTRY
UMPD_DrvStartPage(
    _In_ SURFOBJ *pso)
{
    return UMPD_bCallSurface(INDEX_DrvStartPage, pso, NULL, 0, 0);
}

static
BOOL
APIENTRY
UMPD_DrvSendPage(
    _In_ SURFOBJ *pso)
{
    return UMPD_bCallSurface(INDEX_DrvSendPage, pso, NULL, 0, 0);
}

static DRVFN gaUmpdDrvFn[] =
{
    { INDEX_DrvEnablePDEV, (PFN)UMPD_DrvEnablePDEV },
    { INDEX_DrvCompletePDEV, (PFN)UMPD_DrvCompletePDEV },
    { INDEX_DrvDisablePDEV, (PFN)UMPD_DrvDisablePDEV },
    { INDEX_DrvEnableSurface, (PFN)UMPD_DrvEnableSurface },
    { INDEX_DrvDisableSurface, (PFN)UMPD_DrvDisableSurface },
    { INDEX_DrvStartDoc, (PFN)UMPD_DrvStartDoc },
    { INDEX_DrvEndDoc, (PFN)UMPD_DrvEndDoc },
    { INDEX_DrvStartPage, (PFN)UMPD_DrvStartPage },
    { INDEX_DrvSendPage, (PFN)UMPD_DrvSendPage },
    /* TODO: DrvEscape, DrvResetPDEV and the drawing functions a user-mode printer driver may hook */
};

static
BOOL
APIENTRY
UMPD_DrvEnableDriver(
    _In_ ULONG iEngineVersion,
    _In_ ULONG cj,
    _Inout_bytecount_(cj) PDRVENABLEDATA pded)
{
    UNREFERENCED_PARAMETER(iEngineVersion);

    if (cj < sizeof(DRVENABLEDATA))
        return FALSE;

    pded->iDriverVersion = DDI_DRIVER_VERSION_NT5_01;
    pded->c = ARRAYSIZE(gaUmpdDrvFn);
    pded->pdrvfn = gaUmpdDrvFn;
    return TRUE;
}

PLDEVOBJ
NTAPI
UMPD_pldevLoad(VOID)
{
    return LDEVOBJ_pLoadInternal(UMPD_DrvEnableDriver, LDEV_DEVICE_PRINTER);
}

BOOL
NTAPI
UMPD_bCreateContext(
    _In_ PPDEVOBJ ppdev,
    _In_ HANDLE hSpool,
    _In_ PUNICODE_STRING pustrDevice,
    _In_opt_ PUNICODE_STRING pustrLogAddr)
{
    PUMPD_CONTEXT pctx;
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

    ASSERT(ppdev);
    ASSERT(ppdev->flFlags & PDEV_UMPD);
    ASSERT(hSpool);
    ASSERT(pustrDevice);
    ASSERT((pustrDevice->Length % sizeof(WCHAR)) == 0);
    ASSERT(pustrDevice->Length <= pustrDevice->MaximumLength);

    if (!pti || !pti->pUMPDObj)
    {
        ERR("No user-mode printer driver is registered for this thread\n");
        return FALSE;
    }

    pctx = ExAllocatePoolZero(PagedPool, sizeof(*pctx), GDITAG_UMPD);
    if (!pctx)
        return FALSE;

    pctx->ppdev = ppdev;
    pctx->Process = PsGetCurrentProcess();
    pctx->humpd = (HUMPD)pti->pUMPDObj;
    pctx->hSpool = hSpool;
    RtlStringCchCopyNW(pctx->awcDeviceName, UMPD_MAX_NAME, pustrDevice->Buffer, pustrDevice->Length / sizeof(WCHAR));
    if (pustrLogAddr && pustrLogAddr->Buffer)
    {
        ASSERT((pustrLogAddr->Length % sizeof(WCHAR)) == 0);
        RtlStringCchCopyNW(pctx->awcLogAddress, UMPD_MAX_NAME, pustrLogAddr->Buffer, pustrLogAddr->Length / sizeof(WCHAR));
    }

    EngAcquireSemaphore(ghsemUmpd);
    ASSERT(UMPD_pctxFindLocked(ppdev, NULL) == NULL);
    InsertTailList(&gleUmpdContexts, &pctx->leLink);
    EngReleaseSemaphore(ghsemUmpd);

    return TRUE;
}

VOID
NTAPI
UMPD_vDeleteContext(
    _In_ PPDEVOBJ ppdev)
{
    PLIST_ENTRY ple;
    PUMPD_CONTEXT pctx, pctxFound = NULL;

    ASSERT(ppdev);
    ASSERT(ppdev->flFlags & PDEV_UMPD);

    EngAcquireSemaphore(ghsemUmpd);
    for (ple = gleUmpdContexts.Flink; ple != &gleUmpdContexts; ple = ple->Flink)
    {
        pctx = CONTAINING_RECORD(ple, UMPD_CONTEXT, leLink);
        if (pctx->ppdev == ppdev)
        {
            RemoveEntryList(&pctx->leLink);
            pctxFound = pctx;
            break;
        }
    }
    EngReleaseSemaphore(ghsemUmpd);

    if (pctxFound)
        ExFreePoolWithTag(pctxFound, GDITAG_UMPD);
}

BOOL
NTAPI
UMPD_bIsCurrentProcessDevice(
    _In_ PPDEVOBJ ppdev)
{
    BOOL bFound;

    ASSERT(ppdev);

    EngAcquireSemaphoreShared(ghsemUmpd);
    bFound = (UMPD_pctxFindLocked(ppdev, NULL) != NULL);
    EngReleaseSemaphore(ghsemUmpd);

    return bFound;
}

__kernel_entry
BOOL
APIENTRY
NtGdiSetPUMPDOBJ(
    _In_opt_ HUMPD humpd,
    _In_ BOOL bStoreID,
    _Inout_opt_ HUMPD *phumpd,
    _Out_opt_ BOOL *pbWOW64)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
    HUMPD humpdPrevious;
    HUMPD humpdRestore = NULL;

    if (!pti)
        return FALSE;

    _SEH2_TRY
    {
        if (phumpd)
        {
            ProbeForWrite(phumpd, sizeof(*phumpd), sizeof(PVOID));
            if (!bStoreID)
                humpdRestore = *phumpd;
        }

        if (pbWOW64)
        {
            ProbeForWrite(pbWOW64, sizeof(*pbWOW64), sizeof(BOOL));
            /* TODO: report a 32-bit caller once WoW64 processes can host user-mode printer drivers */
            *pbWOW64 = FALSE;
        }

        humpdPrevious = (HUMPD)pti->pUMPDObj;
        pti->pUMPDObj = bStoreID ? (PVOID)humpd : (PVOID)humpdRestore;

        if (phumpd && bStoreID)
            *phumpd = humpdPrevious;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        SetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;

    return TRUE;
}

__kernel_entry
HBITMAP
APIENTRY
NtGdiEngCreateBitmap(
    _In_ SIZEL sizl,
    _In_ LONG lWidth,
    _In_ ULONG iFormat,
    _In_ FLONG fl,
    _In_opt_ PVOID pvBits)
{
    PSURFACE psurf;
    HBITMAP hbmp;
    HANDLE hSecure;
    PVOID pvUserBits;
    ULONG cjMinWidth, cjWidth, cjBits;

    if (pvBits)
    {
        /* TODO: back the surface with the caller's memory, secured for the surface lifetime */
        EngSetLastError(ERROR_NOT_SUPPORTED);
        return NULL;
    }

    if (sizl.cx <= 0 || sizl.cy <= 0 || iFormat < BMF_1BPP || iFormat > BMF_32BPP ||
        !NT_SUCCESS(RtlULongMult((ULONG)sizl.cx, gajBitsPerFormat[iFormat], &cjMinWidth)) ||
        !NT_SUCCESS(RtlULongAdd(cjMinWidth, 31, &cjMinWidth)))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    cjMinWidth = (cjMinWidth & ~31UL) / 8;
    cjWidth = lWidth ? (ULONG)lWidth : cjMinWidth;
    if (lWidth < 0 || cjWidth < cjMinWidth || (cjWidth & 3) ||
        !NT_SUCCESS(RtlULongMult(cjWidth, (ULONG)sizl.cy, &cjBits)))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    /* The driver runs in this process and reads the page through pvBits */
    pvUserBits = EngAllocUserMem(cjBits, GDITAG_UMPD);
    if (!pvUserBits)
    {
        EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    hSecure = EngSecureMem(pvUserBits, cjBits);
    if (!hSecure)
    {
        EngFreeUserMem(pvUserBits);
        EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    psurf = SURFACE_AllocSurface(STYPE_BITMAP,
                                 sizl.cx,
                                 sizl.cy,
                                 iFormat,
                                 (fl & BMF_TOPDOWN) | BMF_USERMEM | BMF_NOZEROINIT,
                                 cjWidth,
                                 cjBits,
                                 pvUserBits);
    if (!psurf)
    {
        EngUnsecureMem(hSecure);
        EngFreeUserMem(pvUserBits);
        EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    ASSERT(psurf->SurfObj.pvBits == pvUserBits);
    ASSERT(psurf->SurfObj.cjBits == cjBits);
    psurf->hSecure = hSecure;
    hbmp = (HBITMAP)psurf->SurfObj.hsurf;
    psurf->flags = API_BITMAP;
    GDIOBJ_vSetObjectOwner(&psurf->BaseObject, GDI_OBJ_HMGR_POWNED);
    SURFACE_UnlockSurface(psurf);

    return hbmp;
}

__kernel_entry
BOOL
APIENTRY
NtGdiEngDeleteSurface(
    _In_ HSURF hsurf)
{
    if (GreGetObjectOwner(hsurf) != GDI_OBJ_HMGR_POWNED)
    {
        EngSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    return EngDeleteSurface(hsurf);
}

__kernel_entry
BOOL
APIENTRY
NtGdiEngAssociateSurface(
    _In_ HSURF hsurf,
    _In_ HDEV hdev,
    _In_ FLONG flHooks)
{
    if (!hdev || GreGetObjectOwner(hsurf) != GDI_OBJ_HMGR_POWNED)
    {
        EngSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    if (!PDEVOBJ_bIsUserModePrinterDevice(hdev))
    {
        EngSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    if (flHooks & HOOK_FLAGS)
        WARN("User-mode printer driver hooks 0x%lx are not called\n", flHooks & HOOK_FLAGS);

    /* FIXME: the hooked drawing functions are not thunked to the driver, the engine draws instead */
    return EngAssociateSurface(hsurf, hdev, 0);
}

/* EOF */
