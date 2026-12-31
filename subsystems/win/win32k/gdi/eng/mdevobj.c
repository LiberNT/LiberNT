/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS kernel
 * PURPOSE:          Support for meta devices
 * FILE:             win32ss/gdi/eng/mdevobj.c
 * PROGRAMER:        Hervé Poussineau
 */

#include <win32k.h>
#define NDEBUG
#include <debug.h>
#include "multilayout.h"
DBG_DEFAULT_CHANNEL(EngMDev);

PMDEVOBJ gpmdev = NULL; /* FIXME: should be stored in gpDispInfo->pmdev */

VOID
MDEVOBJ_vEnable(
    _Inout_ PMDEVOBJ pmdev)
{
    ULONG i;

    for (i = 0; i < pmdev->cDev; i++)
    {
        PDEVOBJ_vEnableDisplay(pmdev->dev[i].ppdev);
    }
}

BOOL
MDEVOBJ_bDisable(
    _Inout_ PMDEVOBJ pmdev)
{
    BOOL bSuccess = TRUE;
    ULONG i, j;

    for (i = 0; i < pmdev->cDev; i++)
    {
        if (!PDEVOBJ_bDisableDisplay(pmdev->dev[i].ppdev))
        {
            bSuccess = FALSE;
            break;
        }
    }

    if (!bSuccess)
    {
        /* Failed to disable all PDEVs. Reenable those we have disabled */
        for (j = 0; j < i; j++)
        {
            PDEVOBJ_vEnableDisplay(pmdev->dev[j].ppdev);
        }
    }

    return bSuccess;
}

static
PPDEVOBJ
MDEVOBJ_CreateFallbackPdev(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ const DEVMODEW *pdmRefused,
    _In_ DWORD dwAccelerationLevel)
{
    PDEVMODEW pdmListed, pdmCaptured;
    PPDEVOBJ ppdev;
    DEVMODEW dm;
    ULONG i;

    for (i = pGraphicsDevice->cDevModes; i > 0; i--)
    {
        pdmListed = pGraphicsDevice->pDevModeList[i - 1].pdm;
        ASSERT(pdmListed != NULL);
        if (pdmListed->dmPelsWidth == pdmRefused->dmPelsWidth &&
            pdmListed->dmPelsHeight == pdmRefused->dmPelsHeight &&
            pdmListed->dmBitsPerPel == pdmRefused->dmBitsPerPel &&
            pdmListed->dmDisplayFrequency == pdmRefused->dmDisplayFrequency)
        {
            continue;
        }

        RtlZeroMemory(&dm, sizeof(dm));
        dm.dmSize = sizeof(dm);
        dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY;
        dm.dmPelsWidth = pdmListed->dmPelsWidth;
        dm.dmPelsHeight = pdmListed->dmPelsHeight;
        dm.dmBitsPerPel = pdmListed->dmBitsPerPel;
        dm.dmDisplayFrequency = pdmListed->dmDisplayFrequency;
        if (!LDEVOBJ_bProbeAndCaptureDevmode(pGraphicsDevice, &dm, &pdmCaptured, FALSE))
            continue;

        ppdev = PDEVOBJ_Create(pGraphicsDevice, pdmCaptured, dwAccelerationLevel, LDEV_DEVICE_DISPLAY);
        ExFreePoolWithTag(pdmCaptured, GDITAG_DEVMODE);
        if (ppdev)
        {
            ERR("'%S' cannot use its stored mode %lux%lux%lu, using %lux%lux%lu\n",
                pGraphicsDevice->szWinDeviceName,
                pdmRefused->dmPelsWidth, pdmRefused->dmPelsHeight, pdmRefused->dmBitsPerPel,
                dm.dmPelsWidth, dm.dmPelsHeight, dm.dmBitsPerPel);
            return ppdev;
        }
    }

    return NULL;
}

static BOOL
MDEVOBJ_bDisplayJoins(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice)
{
    return (pGraphicsDevice->StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) ? EngpFirstDisplayJoins(pGraphicsDevice)
                                                                         : EngpIsDisplayAttached(pGraphicsDevice);
}

/* A display stored as a duplicate of one whose size it lacks shows the desktop scaled again */
static BOOL
MDEVOBJ_bStoredDuplicateMode(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _Out_ PDEVMODEW *ppdm)
{
    PGRAPHICS_DEVICE pgdOther;
    PDEVMODEW pdmOther;
    DEVMODEW dm, dmOther;
    ULONG iDevNum;

    RtlZeroMemory(&dm, sizeof(dm));
    if (!NT_SUCCESS(EngpGetDisplayDriverParameters(pGraphicsDevice, &dm)) || dm.dmPelsWidth == 0 ||
        dm.dmPelsHeight == 0 || dm.dmBitsPerPel == 0 || !LDEVOBJ_bCaptureScaledMode(pGraphicsDevice, &dm, ppdm))
    {
        return FALSE;
    }
    for (iDevNum = 0; (pgdOther = EngpFindGraphicsDevice(NULL, iDevNum)) != NULL; iDevNum++)
    {
        RtlZeroMemory(&dmOther, sizeof(dmOther));
        if (pgdOther == pGraphicsDevice || !MDEVOBJ_bDisplayJoins(pgdOther) ||
            !NT_SUCCESS(EngpGetDisplayDriverParameters(pgdOther, &dmOther)) || dmOther.dmPosition.x != dm.dmPosition.x ||
            dmOther.dmPosition.y != dm.dmPosition.y || dmOther.dmPelsWidth != dm.dmPelsWidth ||
            dmOther.dmPelsHeight != dm.dmPelsHeight ||
            !LDEVOBJ_bProbeAndCaptureDevmode(pgdOther, &dmOther, &pdmOther, TRUE))
        {
            continue;
        }
        if (pdmOther->dmPelsWidth == dm.dmPelsWidth && pdmOther->dmPelsHeight == dm.dmPelsHeight)
        {
            ExFreePoolWithTag(pdmOther, GDITAG_DEVMODE);
            return TRUE;
        }
        ExFreePoolWithTag(pdmOther, GDITAG_DEVMODE);
    }
    ExFreePoolWithTag(*ppdm, GDITAG_DEVMODE);
    *ppdm = NULL;
    return FALSE;
}

PMDEVOBJ
MDEVOBJ_Create(
    _In_opt_ PUNICODE_STRING pustrDeviceName,
    _In_opt_ PDEVMODEW pdm)
{
    PMDEVOBJ pmdev = NULL;
    PPDEVOBJ ppdev;
    PGRAPHICS_DEVICE pGraphicsDevice;
    DEVMODEW dmDefault;
    PDEVMODEW localPdm;
    DEVMODEW dmRefused;
    ULONG iDevNum = 0;
    ULONG dwAccelerationLevel = 0;
    ULONG iPass = 0;
    BOOL bNewDisplay = FALSE;
    FLONG StateFlags;

    TRACE("MDEVOBJ_Create('%wZ' '%dx%dx%d (%d Hz)')\n",
        pustrDeviceName,
        pdm ? pdm->dmPelsWidth : 0,
        pdm ? pdm->dmPelsHeight : 0,
        pdm ? pdm->dmBitsPerPel : 0,
        pdm ? pdm->dmDisplayFrequency : 0);

    pmdev = ExAllocatePoolZero(PagedPool, sizeof(MDEVOBJ) + sizeof(MDEVDISPLAY), GDITAG_MDEV);
    if (!pmdev)
    {
        ERR("Failed to allocate memory for MDEV\n");
        return NULL;
    }

    pmdev->cDev = 0;

    while (TRUE)
    {
        /* Get the right graphics devices: either the specified one, or all of them (one after one) */
        if (pustrDeviceName)
            pGraphicsDevice = (iDevNum == 0) ? EngpFindGraphicsDevice(pustrDeviceName, 0) : NULL;
        else
            pGraphicsDevice = EngpFindGraphicsDevice(NULL, iDevNum);
        iDevNum++;

        if (!pGraphicsDevice)
        {
            TRACE("Done enumeration of graphic devices (DeviceName '%wZ' iDevNum %d)\n", pustrDeviceName, iDevNum);
            if (pustrDeviceName || ++iPass > (pmdev->cDev == 0 ? 2 : 1))
                break;
            iDevNum = 0;
            continue;
        }

        if (!pustrDeviceName && iPass == 2)
        {
            if (!(pGraphicsDevice->StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE))
                continue;
            bNewDisplay = FALSE;
        }
        else if (!pustrDeviceName)
        {
            if (!MDEVOBJ_bDisplayJoins(pGraphicsDevice))
                continue;
            bNewDisplay = EngpIsNewDisplay(pGraphicsDevice);
            if (bNewDisplay != (iPass == 1))
                continue;
        }

        if (!pdm)
        {
            /* No settings requested. Provide nothing and LDEVOBJ_bProbeAndCaptureDevmode
             * will read default settings from registry */
            RtlZeroMemory(&dmDefault, sizeof(dmDefault));
            dmDefault.dmSize = sizeof(dmDefault);
        }

        /* The session that had the display before can have switched its source off */
        if (gpmdev == NULL && !UserSetDisplayOnDesktop(pGraphicsDevice, TRUE))
        {
            WARN("The source of '%S' did not go on\n", pGraphicsDevice->szWinDeviceName);
            if (!pustrDeviceName && iPass != 2)
            {
                if (pGraphicsDevice->bSourceOnToJoin)
                    (VOID)UserSetDisplayOnDesktop(pGraphicsDevice, FALSE);
                continue;
            }
            /* The desktop needs this display, whatever its source was before */
            pGraphicsDevice->bSourceLeftOn = !pGraphicsDevice->bSourceOnToJoin;
            (VOID)UserSetDisplayOnDesktop(pGraphicsDevice, TRUE);
        }
        dwAccelerationLevel = EngpGetDisplayDriverAccelerationLevel(pGraphicsDevice);

        StateFlags = pGraphicsDevice->StateFlags;
        /* Get or create a PDEV for these settings */
        if ((!pdm && !bNewDisplay && MDEVOBJ_bStoredDuplicateMode(pGraphicsDevice, &localPdm)) ||
            LDEVOBJ_bProbeAndCaptureDevmode(pGraphicsDevice, pdm ? pdm : &dmDefault, &localPdm, !pdm))
        {
            if (bNewDisplay)
            {
                DEVMODEW dmNew;
                PDEVMODEW pdmNew;

                RtlCopyMemory(&dmNew, localPdm, sizeof(dmNew));
                dmNew.dmSize = sizeof(dmNew);
                dmNew.dmDriverExtra = 0;
                if (MDEVOBJ_bNewDisplayMode(pmdev, pGraphicsDevice, &dmNew) &&
                    LDEVOBJ_bProbeAndCaptureDevmode(pGraphicsDevice, &dmNew, &pdmNew, FALSE))
                {
                    ExFreePoolWithTag(localPdm, GDITAG_DEVMODE);
                    localPdm = pdmNew;
                }
            }
            ppdev = PDEVOBJ_Create(pGraphicsDevice, localPdm, dwAccelerationLevel, LDEV_DEVICE_DISPLAY);
            RtlZeroMemory(&dmRefused, sizeof(dmRefused));
            dmRefused.dmPelsWidth = localPdm->dmPelsWidth;
            dmRefused.dmPelsHeight = localPdm->dmPelsHeight;
            dmRefused.dmBitsPerPel = localPdm->dmBitsPerPel;
            dmRefused.dmDisplayFrequency = localPdm->dmDisplayFrequency;
            ExFreePoolWithTag(localPdm, GDITAG_DEVMODE);
            if (!ppdev && !pdm)
                ppdev = MDEVOBJ_CreateFallbackPdev(pGraphicsDevice, &dmRefused, dwAccelerationLevel);
        }
        else
        {
            ppdev = NULL;
        }

        if (ppdev)
        {
            if (!pdm)
                EngpRememberStartMode(pGraphicsDevice, ppdev->pdmwDev);

            /* Great. We have a found a matching PDEV. Store it in MDEV */
            if (pmdev->cDev >= 1)
            {
                /* We have to reallocate MDEV to add space for the new display */
                PMDEVOBJ pmdevBigger = ExAllocatePoolZero(PagedPool, sizeof(MDEVOBJ) + (pmdev->cDev + 1) * sizeof(MDEVDISPLAY), GDITAG_MDEV);
                if (!pmdevBigger)
                {
                    WARN("Failed to allocate memory for MDEV. Skipping display '%S'\n", pGraphicsDevice->szWinDeviceName);
                    PDEVOBJ_vRelease(ppdev);
                    pGraphicsDevice->StateFlags = StateFlags;
                    if (gpmdev == NULL && pGraphicsDevice->bSourceOnToJoin)
                        (VOID)UserSetDisplayOnDesktop(pGraphicsDevice, FALSE);
                    continue;
                }
                else
                {
                    /* Copy existing data */
                    RtlCopyMemory(pmdevBigger, pmdev, sizeof(MDEVOBJ) + pmdev->cDev * sizeof(MDEVDISPLAY));
                    ExFreePoolWithTag(pmdev, GDITAG_MDEV);
                    pmdev = pmdevBigger;
                }
            }

            TRACE("Adding '%S' to MDEV %p\n", pGraphicsDevice->szWinDeviceName, pmdev);
            pmdev->dev[pmdev->cDev].ppdev = ppdev;
            pmdev->cDev++;
            if (gpmdev == NULL)
                pGraphicsDevice->bSourceOnToJoin = FALSE;
        }
        else
        {
            WARN("Failed to add '%S' to MDEV %p\n", pGraphicsDevice->szWinDeviceName, pmdev);
            if (gpmdev == NULL && pGraphicsDevice->bSourceOnToJoin)
                (VOID)UserSetDisplayOnDesktop(pGraphicsDevice, FALSE);
        }
    }

    if (pmdev->cDev == 0)
    {
        TRACE("Failed to add any device to MDEV. Returning NULL\n");
        MDEVOBJ_vDestroy(pmdev);
        return NULL;
    }

    TRACE("Returning new MDEV %p with %d devices\n", pmdev, pmdev->cDev);
    return pmdev;
}

BOOL
NTAPI
MDEVOBJ_bNewDisplayMode(
    _In_ PMDEVOBJ pmdev,
    _Inout_ PGRAPHICS_DEVICE pGraphicsDevice,
    _Inout_ PDEVMODEW pdm)
{
    RECTL arcl[MULTI_LAYOUT_MAX_DISPLAYS];
    MULTI_LAYOUT_MODE Main, Listed, Best;
    PDEVMODEW pdmListed;
    POINTL ptl;
    ULONG i, cDev, BestScore = 0;
    BOOL bDuplicate = SpiIsPortableChassis();

    ASSERT(pmdev != NULL);
    ASSERT(pdm->dmSize == sizeof(DEVMODEW) && pdm->dmDriverExtra == 0);
    RtlZeroMemory(&Main, sizeof(Main));
    RtlZeroMemory(&Best, sizeof(Best));
    cDev = min(pmdev->cDev, MULTI_LAYOUT_MAX_DISPLAYS);
    for (i = 0; i < cDev; i++)
    {
        MultiDisplayRect(pmdev->dev[i].ppdev, &arcl[i]);
        if (arcl[i].left == 0 && arcl[i].top == 0)
        {
            Main.Width = arcl[i].right;
            Main.Height = arcl[i].bottom;
            Main.Frequency = pmdev->dev[i].ppdev->pdmwDev->dmDisplayFrequency;
        }
    }
    Main.BitsPerPel = pdm->dmBitsPerPel;
    for (i = 0; bDuplicate && Main.Width != 0 && BestScore < MULTI_LAYOUT_BEST_CLONE &&
                EngpBuildDetachedModeList(pGraphicsDevice, FALSE) &&
                NT_SUCCESS(EngpCaptureListedMode(pGraphicsDevice, i, TRUE, 0, &pdmListed)); i++)
    {
        Listed.Width = (LONG)pdmListed->dmPelsWidth;
        Listed.Height = (LONG)pdmListed->dmPelsHeight;
        Listed.BitsPerPel = pdmListed->dmBitsPerPel;
        Listed.Frequency = pdmListed->dmDisplayFrequency;
        Listed.Interlaced = (pdmListed->dmFields & DM_DISPLAYFLAGS) && (pdmListed->dmDisplayFlags & DM_INTERLACED);
        if (MultiLayoutBetterCloneMode(&Listed, &Main, &BestScore))
            Best = Listed;
        ExFreePoolWithTag(pdmListed, GDITAG_DEVMODE);
    }
    if (BestScore != 0)
    {
        ASSERT(Best.Width == Main.Width && Best.Height == Main.Height);
        pdm->dmPelsWidth = (DWORD)Best.Width;
        pdm->dmPelsHeight = (DWORD)Best.Height;
        pdm->dmDisplayFrequency = Best.Frequency;
        pdm->dmDisplayFlags = Best.Interlaced ? DM_INTERLACED : 0;
        pdm->dmFields |= DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY | DM_DISPLAYFLAGS;
    }
    (VOID)MultiLayoutPlaceNew(arcl, cDev, (LONG)pdm->dmPelsWidth, (LONG)pdm->dmPelsHeight, bDuplicate, &ptl);
    pdm->dmPosition = ptl;
    pdm->dmFields |= DM_POSITION;
    return (pdm->dmFields & (DM_PELSWIDTH | DM_PELSHEIGHT)) == (DM_PELSWIDTH | DM_PELSHEIGHT);
}

VOID
MDEVOBJ_vDestroy(
    _Inout_ PMDEVOBJ pmdev)
{
    ULONG i;

    for (i = 0; i < pmdev->cDev; i++)
    {
        PDEVOBJ_vRelease(pmdev->dev[i].ppdev);
    }

    if (pmdev->cDev > 1)
        PDEVOBJ_vRelease(pmdev->ppdevGlobal);

    ExFreePoolWithTag(pmdev, GDITAG_MDEV);
}
