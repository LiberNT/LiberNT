/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display that cannot join the desktop leaves no trace on its device or its driver, and one that takes the desktop gets its mode set.
 *              The last use of a removed device asks for the update that frees it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntifs.h>
#include "subsystems/win/win32k/gdi/eng/pdevobj.c"
#include <hostrt.h>

typedef enum { FailDriver, FailMemory, FailEnable, FailSurface, FailDirectDraw, FailDesktop, FailCount } FAILURE;

static FAILURE Failure;
static LONG Held;
static ULONG Enabled, Disabled, Surfaces, Updates;
static LDEVOBJ Driver;
static SURFACE Surface;
static GRAPHICS_DEVICE Present, Joining;
static PDEVOBJ Global;

PMDEVOBJ gpmdev;
PGDI_HANDLE_TABLE GdiHandleTable;
HSURF gahsurfHatch[HS_DDI_MAX];
DRVFN gpDxFuncs[DXG_INDEX_DxDdEnumLockedSurfaceRect + 1];

VOID NTAPI UserQueueDisplayConfigurationUpdate(VOID) { HOST_CHECK(Held == 0); Updates++; }
PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }
VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE Semaphore) { Held++; }
VOID NTAPI EngAcquireSemaphoreShared(HSEMAPHORE Semaphore) { Held++; }
VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE Semaphore) { Held--; }
HSEMAPHORE APIENTRY EngCreateSemaphore(VOID) { return Failure == FailMemory ? NULL : (HSEMAPHORE)&Held; }
VOID APIENTRY EngDeleteSemaphore(HSEMAPHORE Semaphore) { HOST_CHECK(Semaphore == (HSEMAPHORE)&Held); }
VOID APIENTRY EngUnloadImage(HANDLE Module) { HOST_CHECK(Module == &Driver); Driver.cRefs--; }
VOID NTAPI SURFACE_vMoveRedirection(PPDEVOBJ ppdevOld, PPDEVOBJ ppdevNew) { }
VOID NTAPI GDIOBJ_vReferenceObjectByPointer(POBJ pobj) { }
VOID NTAPI GDIOBJ_vDereferenceObject(POBJ pobj) { }
PGDIOBJ NTAPI GDIOBJ_ShareLockObj(HGDIOBJ Object, DWORD Type) { return (PGDIOBJ)Object; }
VOID NTAPI EngpReleasePointer(PPDEVOBJ ppdev) { }
PPDEVOBJ MultiScreenDevice(PPDEVOBJ ppdev) { return ppdev; }
DWORD EngpGetDisplayDriverAccelerationLevel(PGRAPHICS_DEVICE pGraphicsDevice) { return 0; }
UINT NTAPI UserGetSystemDpi(VOID) { return 96; }
BOOL NTAPI LDEVOBJ_bCaptureScreenMode(PGRAPHICS_DEVICE pGraphicsDevice, const DEVMODEW *pdm, PDEVMODEW *ppdm) { return FALSE; }

/* A display that works holds the driver too */
PLDEVOBJ NTAPI LDEVOBJ_pLoadDriver(PWSTR Name, ULONG Type)
{
    if (Failure == FailDriver)
        return NULL;
    Driver.cRefs++;
    return &Driver;
}

/* Only the desktop of several displays has an internal driver, and it comes last */
PLDEVOBJ NTAPI LDEVOBJ_pLoadInternal(PFN_DrvEnableDriver Enable, ULONG Type)
{
    HOST_CHECK(Failure == FailDesktop && Type == LDEV_DEVICE_META);
    return NULL;
}

static DHPDEV APIENTRY EnablePdev(DEVMODEW *Mode, LPWSTR Address, ULONG Patterns, HSURF *Surfs, ULONG CapsSize, ULONG *Caps,
                                  ULONG InfoSize, DEVINFO *Info, HDEV Hdev, LPWSTR Name, HANDLE Device)
{
    HOST_CHECK(Joining.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP);
    if (Failure == FailEnable)
        return NULL;
    Enabled++;
    return (DHPDEV)&Enabled;
}

static BOOLEAN APIENTRY EnableDirectDraw(HDEV Hdev, BOOLEAN Enable) { return Failure != FailDirectDraw; }
static VOID APIENTRY CompletePdev(DHPDEV Dhpdev, HDEV Hdev) { }
static VOID APIENTRY DisablePdev(DHPDEV Dhpdev) { Disabled++; }
static VOID APIENTRY DisableSurface(DHPDEV Dhpdev) { Surfaces--; }

static HSURF APIENTRY EnableSurface(DHPDEV Dhpdev)
{
    if (Failure == FailSurface)
        return NULL;
    Surfaces++;
    return (HSURF)&Surface;
}

static BOOL APIENTRY AssertMode(DHPDEV Dhpdev, BOOL Enable)
{
    HOST_CHECK(!Enable);
    return TRUE;
}

/* The device was unplugged and is back, and a program kept a DC on it: its PDEV is still open, but the device lost its mode */
static VOID TestMoveToOpenPdev(PDEVMODEW Mode)
{
    static GDI_HANDLE_TABLE Table;
    static PDEVOBJ Open;
    static SURFACE Shown;
    static MDEVOBJ Desktop[2];
    DEVMODEW MainMode = *Mode;

    Failure = FailCount;
    GdiHandleTable = &Table;
    gpmdev = Desktop;
    Desktop->cDev = 1;
    Desktop->ppdevGlobal = Desktop->dev[0].ppdev = &Global;
    Global.pSurface = &Shown;
    Global.pdmwDev = &MainMode;
    Global.pldev = &Driver;
    Global.pfn = Driver.pfn;
    Global.pGraphicsDevice = &Present;
    Present.StateFlags = DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE;
    Joining.StateFlags = 0;
    Mode->dmLogPixels = (WORD)UserGetSystemDpi();
    Mode->dmFields |= DM_LOGPIXELS;
    Open.cPdevRefs = 1;
    Open.pGraphicsDevice = &Joining;
    Open.pdmwDev = Mode;
    Open.pSurface = &Surface;
    Open.pldev = &Driver;
    Open.pfn = Driver.pfn;
    gppdevList = &Open;
    Enabled = 0;
    HOST_CHECK(PDEVOBJ_bMoveToDisplay(&Global, &Joining, Mode));
    HOST_CHECK(Global.pGraphicsDevice == &Joining && Present.StateFlags == 0);
    HOST_CHECK_MSG(Enabled == 1, "the mode is set %u times on the display that takes the desktop", Enabled);
    HOST_CHECK((Open.flFlags & PDEV_DISABLED) && Open.cPdevRefs == 1);
}

static VOID TestLastUse(BOOL Removed)
{
    PPDEVOBJ ppdev = PDEVOBJ_AllocPDEV();

    Driver.cRefs++;
    ppdev->pldev = &Driver;
    ppdev->pfn = Driver.pfn;
    ppdev->pGraphicsDevice = &Joining;
    Joining.bRemoved = Removed;
    gppdevList = ppdev;
    Updates = 0;
    PDEVOBJ_vReference(ppdev);
    PDEVOBJ_vRelease(ppdev);
    HOST_CHECK(Updates == 0 && gppdevList == ppdev);
    PDEVOBJ_vRelease(ppdev);
    HOST_CHECK(gppdevList == NULL && Held == 0);
    /* A printer or a metafile has no graphics device */
    ppdev = PDEVOBJ_AllocPDEV();
    Driver.cRefs++;
    ppdev->pldev = &Driver;
    ppdev->pfn = Driver.pfn;
    gppdevList = ppdev;
    PDEVOBJ_vRelease(ppdev);
    HOST_CHECK(gppdevList == NULL && Held == 0);
    HOST_CHECK_MSG(Updates == (ULONG)Removed, "%u updates after the last use of a device that %s", Updates, Removed ? "was removed" : "is there");
    Joining.bRemoved = FALSE;
}

/* The first desktop of a session leaves a display out that cannot be set up; the display can join later */
static VOID TestFailedCreation(PDEVMODEW Mode)
{
    PPDEVOBJ ppdev;
    ULONG Flags;

    for (Failure = 0; Failure < FailDesktop; Failure++)
    {
        for (Flags = 0; Flags <= DISPLAY_DEVICE_ATTACHED_TO_DESKTOP; Flags += DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)
        {
            Joining.StateFlags = Flags;
            Driver.cRefs = 1;
            HOST_CHECK(PDEVOBJ_Create(&Joining, Mode, 0, LDEV_DEVICE_DISPLAY) == NULL);
            HOST_CHECK_MSG(Joining.StateFlags == Flags, "creation, failure %u: flags %#lx, were %#lx", Failure, Joining.StateFlags, Flags);
            HOST_CHECK(gppdevList == NULL && Driver.cRefs == 1);
        }
    }
    Joining.StateFlags = 0;
    Failure = FailCount;
    Driver.cRefs = 1;
    ppdev = PDEVOBJ_Create(&Joining, Mode, 0, LDEV_DEVICE_DISPLAY);
    HOST_CHECK(ppdev != NULL && gppdevList == ppdev);
    HOST_CHECK_MSG(Joining.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP, "a display that was set up is not on the desktop");
    gppdevList = NULL;
    Joining.StateFlags = 0;
}

int main(void)
{
    MDEVOBJ *Desktop, *Before;
    PPDEVOBJ Added;
    DEVMODEW Mode;
    ULONG Flags;

    gpDxFuncs[DXG_INDEX_DxDdEnableDirectDraw].pfn = (PFN)EnableDirectDraw;
    Driver.pfn.EnablePDEV = EnablePdev;
    Driver.pfn.CompletePDEV = CompletePdev;
    Driver.pfn.DisablePDEV = DisablePdev;
    Driver.pfn.EnableSurface = EnableSurface;
    Driver.pfn.DisableSurface = DisableSurface;
    Driver.pfn.AssertMode = AssertMode;
    for (Failure = 0; Failure < FailCount; Failure++)
    {
        for (Flags = 0; Flags <= DISPLAY_DEVICE_REMOVABLE; Flags += DISPLAY_DEVICE_REMOVABLE)
        {
            Desktop = Before = ExAllocatePoolZero(PagedPool, sizeof(*Desktop) + sizeof(MDEVDISPLAY), GDITAG_MDEV);
            Global.pGraphicsDevice = &Present;
            Global.cPdevRefs = 2;
            Desktop->cDev = 1;
            Desktop->ppdevGlobal = Desktop->dev[0].ppdev = &Global;
            Joining.StateFlags = Flags;
            Enabled = Disabled = Surfaces = 0;
            Driver.cRefs = 1;
            RtlZeroMemory(&Mode, sizeof(Mode));
            Mode.dmSize = sizeof(Mode);
            Mode.dmPelsWidth = 1024;
            Mode.dmPelsHeight = 768;
            Mode.dmBitsPerPel = 32;
            HOST_CHECK(!PDEVOBJ_bAttachDisplay(&Desktop, &Joining, &Mode, &Added));
            HOST_CHECK(Desktop == Before && Desktop->cDev == 1 && Added == NULL && Global.cPdevRefs == 2);
            HOST_CHECK_MSG(Joining.StateFlags == Flags, "failure %u: flags %#lx, were %#lx", Failure, Joining.StateFlags, Flags);
            HOST_CHECK_MSG(Driver.cRefs == 1, "failure %u: the driver has %d references left of 1", Failure, (int)Driver.cRefs);
            HOST_CHECK(gppdevList == NULL && Enabled == Disabled && Surfaces == 0 && Held == 0);
            ExFreePoolWithTag(Desktop, GDITAG_MDEV);
        }
    }
    TestFailedCreation(&Mode);
    TestLastUse(FALSE);
    TestLastUse(TRUE);
    TestMoveToOpenPdev(&Mode);
    return HOST_CHECK_DONE();
}
