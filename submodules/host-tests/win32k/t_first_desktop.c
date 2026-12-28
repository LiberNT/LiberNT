/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The first desktop of a session switches the sources of its displays on, whatever the session before left off
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#define ExAllocatePoolZero AllocatePool
static PVOID AllocatePool(POOL_TYPE Type, SIZE_T Size, ULONG Tag);
#include "subsystems/win/win32k/gdi/eng/mdevobj.c"
#undef ExAllocatePoolZero
#include <hostrt.h>

#define DISPLAY_COUNT 3

static GRAPHICS_DEVICE Devices[DISPLAY_COUNT];
static PDEVOBJ Pdevs[DISPLAY_COUNT];
static DEVMODEW Modes[DISPLAY_COUNT];
static BOOL Joins[DISPLAY_COUNT], New[DISPLAY_COUNT], On[DISPLAY_COUNT];
static ULONG Switched[DISPLAY_COUNT], FailPdev, FailDesktop;

/* The desktop grows with each display after the first, and only that allocation can fail here */
static PVOID
AllocatePool(POOL_TYPE Type, SIZE_T Size, ULONG Tag)
{
    if (Tag == GDITAG_MDEV && FailDesktop != 0 && Size == sizeof(MDEVOBJ) + (FailDesktop + 1) * sizeof(MDEVDISPLAY))
        return NULL;
    return ExAllocatePoolZero(Type, Size, Tag);
}

static ULONG Index(PGRAPHICS_DEVICE pGraphicsDevice) { return (ULONG)(pGraphicsDevice - Devices); }

/* How the source of the displays in FailMask does not go on, the first time or each time */
typedef enum { NotKnown, NotSent, FailsAfter, Failures } FAILURE;
static FAILURE Failure;
static ULONG FailMask, Failing;
static BOOL FailOnce;

BOOL
UserSetDisplayOnDesktop(PGRAPHICS_DEVICE pGraphicsDevice, BOOL bOnDesktop)
{
    ULONG i = Index(pGraphicsDevice);
    BOOL Fails = (Failing >> i) & 1;

    Switched[i]++;
    if (!bOnDesktop)
    {
        HOST_CHECK(pGraphicsDevice->bSourceOnToJoin);
        pGraphicsDevice->bSourceOnToJoin = FALSE;
        On[i] = FALSE;
        return TRUE;
    }
    if (FailOnce)
        Failing &= ~(1 << i);
    if (!pGraphicsDevice->bSourceOnToJoin)
    {
        if (Fails && Failure == NotKnown && !pGraphicsDevice->bSourceLeftOn)
            return FALSE;
        pGraphicsDevice->bSourceOnToJoin = !On[i] || pGraphicsDevice->bSourceLeftOn;
        pGraphicsDevice->bSourceLeftOn = FALSE;
    }
    if (Fails && Failure == NotSent)
        return FALSE;
    On[i] = TRUE;
    return !(Fails && Failure == FailsAfter);
}

PGRAPHICS_DEVICE NTAPI
EngpFindGraphicsDevice(PUNICODE_STRING pustrDevice, ULONG iDevNum)
{
    if (pustrDevice)
        return &Devices[1];
    return iDevNum < DISPLAY_COUNT ? &Devices[iDevNum] : NULL;
}

BOOL EngpFirstDisplayJoins(PGRAPHICS_DEVICE pGraphicsDevice) { return Joins[Index(pGraphicsDevice)]; }
BOOL EngpIsDisplayAttached(PGRAPHICS_DEVICE pGraphicsDevice) { return Joins[Index(pGraphicsDevice)]; }
BOOL EngpIsNewDisplay(PGRAPHICS_DEVICE pGraphicsDevice) { return New[Index(pGraphicsDevice)]; }
DWORD EngpGetDisplayDriverAccelerationLevel(PGRAPHICS_DEVICE pGraphicsDevice) { return 0; }
BOOL EngpBuildDetachedModeList(PGRAPHICS_DEVICE pGraphicsDevice, BOOL bRefresh) { return FALSE; }
BOOLEAN SpiIsPortableChassis(VOID) { return FALSE; }

/* A source that is off has no current mode to report, so it has to be on before its mode is read */
static VOID
CheckOn(PGRAPHICS_DEVICE pGraphicsDevice)
{
    HOST_CHECK_MSG(On[Index(pGraphicsDevice)] || gpmdev != NULL || (Failure == NotSent && ((Failing >> Index(pGraphicsDevice)) & 1)), "display %u is asked for its mode with its source off", Index(pGraphicsDevice));
}

NTSTATUS
EngpGetDisplayDriverParameters(PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW pdm)
{
    return STATUS_UNSUCCESSFUL;
}

BOOL
LDEVOBJ_bProbeAndCaptureDevmode(PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW pdmRequested, PDEVMODEW *ppdmSelected, BOOL bSearchClosestMode)
{
    CheckOn(pGraphicsDevice);
    *ppdmSelected = ExAllocatePoolZero(PagedPool, sizeof(DEVMODEW), GDITAG_DEVMODE);
    (*ppdmSelected)->dmSize = sizeof(DEVMODEW);
    (*ppdmSelected)->dmPelsWidth = 1024;
    (*ppdmSelected)->dmPelsHeight = 768;
    (*ppdmSelected)->dmBitsPerPel = 32;
    (*ppdmSelected)->dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    return TRUE;
}

PPDEVOBJ
PDEVOBJ_Create(PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW pdm, ULONG dwAccelerationLevel, ULONG ldevtype)
{
    CheckOn(pGraphicsDevice);
    pGraphicsDevice->StateFlags |= DISPLAY_DEVICE_ATTACHED_TO_DESKTOP;
    if (FailPdev & (1 << Index(pGraphicsDevice)))
        return NULL;
    Pdevs[Index(pGraphicsDevice)].pGraphicsDevice = pGraphicsDevice;
    Pdevs[Index(pGraphicsDevice)].pdmwDev = &Modes[Index(pGraphicsDevice)];
    RtlCopyMemory(&Modes[Index(pGraphicsDevice)], pdm, sizeof(DEVMODEW));
    return &Pdevs[Index(pGraphicsDevice)];
}

VOID NTAPI PDEVOBJ_vRelease(PPDEVOBJ ppdev) { }
PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }

VOID
MultiDisplayRect(PPDEVOBJ ppdev, PRECTL prcl)
{
    prcl->left = ppdev->pdmwDev->dmPosition.x;
    prcl->top = ppdev->pdmwDev->dmPosition.y;
    prcl->right = prcl->left + ppdev->pdmwDev->dmPelsWidth;
    prcl->bottom = prcl->top + ppdev->pdmwDev->dmPelsHeight;
}

/* Every start: which display is primary, which ones join or are new, which sources the session before left off */
static VOID
TestStart(ULONG Primary, ULONG JoinMask, ULONG NewMask, ULONG OffMask)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\\\.\\DISPLAY2");
    ULONG i, Present = 0;
    PMDEVOBJ pmdev;

    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        Devices[i].StateFlags = i == Primary ? DISPLAY_DEVICE_PRIMARY_DEVICE : 0;
        Joins[i] = (JoinMask >> i) & 1;
        New[i] = i != Primary && ((NewMask >> i) & 1);
        On[i] = !((OffMask >> i) & 1);
        Switched[i] = 0;
        Devices[i].bSourceOnToJoin = Devices[i].bSourceLeftOn = FALSE;
    }
    Failing = FailMask;
    gpmdev = NULL;
    pmdev = MDEVOBJ_Create(NULL, NULL);
    HOST_CHECK(pmdev != NULL || FailPdev != 0);
    for (i = 0; pmdev != NULL && i < pmdev->cDev; i++)
        Present |= 1 << Index(pmdev->dev[i].ppdev->pGraphicsDevice);
    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        HOST_CHECK(!Devices[i].bSourceOnToJoin && !Devices[i].bSourceLeftOn);
        /* Such a display is on the first desktop only when that has no other one */
        HOST_CHECK_MSG(!(Present & Failing & (1 << i)) || (Present == (1u << i) && i == Primary),
                       "primary %u, joining 0x%x, new 0x%x, off 0x%x, failure %u of 0x%x: display %u is on the desktop", Primary, JoinMask, NewMask,
                       OffMask, Failure, FailMask, i);
        HOST_CHECK_MSG(!(Devices[i].StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) == !(Present & (1 << i)) || (FailPdev & (1 << i)),
                       "display %u is %s the desktop, its flags are %#lx", i, (Present & (1 << i)) ? "on" : "off", Devices[i].StateFlags);
        if (Present & (1 << i))
        {
            HOST_CHECK_MSG(On[i] || (Failure == NotSent && ((Failing >> i) & 1)), "primary %u, joining 0x%x, new 0x%x, off 0x%x: display %u is dark on the desktop", Primary, JoinMask, NewMask,
                           OffMask, i);
        }
        else
        {
            /* The only display there is gets its source on without knowing how it was */
            HOST_CHECK_MSG(On[i] == !((OffMask >> i) & 1) || (pmdev == NULL && i == Primary && ((FailMask >> i) & 1)),
                           "primary %u, joining 0x%x, new 0x%x, off 0x%x: display %u did not get on the desktop and its source is %s", Primary,
                           JoinMask, NewMask, OffMask, i, On[i] ? "on" : "off");
        }
        if (!(Present & (1 << i)) && FailPdev == 0 && FailDesktop == 0 && FailMask == 0)
        {
            HOST_CHECK_MSG(Switched[i] == 0,
                           "primary %u, joining 0x%x, new 0x%x, off 0x%x: display %u, which stays off the desktop, was switched", Primary, JoinMask,
                           NewMask, OffMask, i);
        }
    }

    /* A desktop that is there switches its sources itself */
    gpmdev = pmdev;
    if (pmdev != NULL)
    {
        RtlZeroMemory(Switched, sizeof(Switched));
        pmdev = MDEVOBJ_Create(&Name, NULL);
        HOST_CHECK(Switched[0] == 0 && Switched[1] == 0 && Switched[2] == 0);
        if (pmdev != NULL)
            MDEVOBJ_vDestroy(pmdev);
        pmdev = gpmdev;
        gpmdev = NULL;
        pmdev->ppdevGlobal = pmdev->dev[0].ppdev;
        MDEVOBJ_vDestroy(pmdev);
    }
}

int
main(void)
{
    ULONG Primary, JoinMask, NewMask, OffMask;

    for (FailDesktop = 1; FailDesktop < DISPLAY_COUNT; FailDesktop++)
        for (Primary = 0; Primary < DISPLAY_COUNT; Primary++)
            for (JoinMask = 0; JoinMask < 8; JoinMask++)
                for (OffMask = 0; OffMask < 8; OffMask++)
                    TestStart(Primary, JoinMask, 0, OffMask);
    FailDesktop = 0;
    for (FailPdev = 0; FailPdev < 8; FailPdev++)
        for (Primary = 0; Primary < DISPLAY_COUNT; Primary++)
            for (JoinMask = 0; JoinMask < 8; JoinMask++)
                for (NewMask = 0; NewMask < 8; NewMask++)
                    for (OffMask = 0; OffMask < 8; OffMask++)
                        TestStart(Primary, JoinMask, NewMask, OffMask);
    for (FailPdev = 0; FailPdev < 8; FailPdev++)
        for (Primary = 0; Primary < DISPLAY_COUNT; Primary++)
            for (JoinMask = 0; JoinMask < 8; JoinMask++)
                for (NewMask = 0; NewMask < 8; NewMask++)
                    for (OffMask = 0; OffMask < 8; OffMask++)
                        for (FailMask = 1; FailMask < 8; FailMask++)
                            for (Failure = 0; Failure < Failures; Failure++)
                                for (FailOnce = 0; FailOnce < 2; FailOnce++)
                                    TestStart(Primary, JoinMask, NewMask, OffMask);
    return HOST_CHECK_DONE();
}
