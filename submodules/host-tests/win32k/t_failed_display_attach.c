/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display the driver cannot enable stays off the desktop and does not hold the display locks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/gdi/eng/pdevobj.c"
#include <hostrt.h>

static ULONG Loads, Unloads, Disables;
static BOOL EnablePdev, NoSemaphore;
static LDEVOBJ Driver;
static UCHAR Semaphore;

DRVFN gpDxFuncs[DXG_INDEX_DxDdIoctl + 1];
HSURF gahsurfHatch[HS_DDI_MAX];

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }
UINT FASTCALL UserGetSystemDpi(VOID) { return 96; }
HSEMAPHORE APIENTRY EngCreateSemaphore(VOID) { return NoSemaphore ? NULL : (HSEMAPHORE)&Semaphore; }
VOID APIENTRY EngDeleteSemaphore(HSEMAPHORE hsem) { }
VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE hsem) { }
VOID NTAPI EngAcquireSemaphoreShared(HSEMAPHORE hsem) { }
VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE hsem) { }
DWORD EngpGetDisplayDriverAccelerationLevel(PGRAPHICS_DEVICE pGraphicsDevice) { return 0; }
VOID NTAPI EngpReleasePointer(PPDEVOBJ ppdev) { }
VOID FASTCALL SURFACE_vMoveRedirection(PPDEVOBJ From, PPDEVOBJ To) { }
BOOL NTAPI LDEVOBJ_bCaptureScreenMode(PGRAPHICS_DEVICE pGraphicsDevice, const DEVMODEW *pdm, PDEVMODEW *ppdmScreen) { return FALSE; }
PGDIOBJ NTAPI GDIOBJ_ShareLockObj(HGDIOBJ hObj, DWORD ObjectType) { return NULL; }
PLDEVOBJ NTAPI LDEVOBJ_pLoadDriver(PWSTR Name, ULONG Type) { Loads++; return &Driver; }
VOID APIENTRY EngUnloadImage(HANDLE Module) { HOST_CHECK(Module == (HANDLE)&Driver); Unloads++; }

static DHPDEV APIENTRY DriverEnablePDEV(DEVMODEW *pdm, LPWSTR Address, ULONG cPat, HSURF *phsurf, ULONG cjCaps, ULONG *pCaps,
                                        ULONG cjInfo, DEVINFO *pInfo, HDEV hdev, LPWSTR Name, HANDLE hDriver)
{
    return EnablePdev ? (DHPDEV)&Driver : NULL;
}
static VOID APIENTRY DriverCompletePDEV(DHPDEV dhpdev, HDEV hdev) { }
static VOID APIENTRY DriverDisablePDEV(DHPDEV dhpdev) { Disables++; }
static HSURF APIENTRY DriverEnableSurface(DHPDEV dhpdev) { return NULL; }

static VOID Run(const char *Case, BOOL Allocate, BOOL Enable)
{
    static struct { MDEVOBJ Mdev; MDEVDISPLAY Extra[2]; } Desktop;
    GRAPHICS_DEVICE Device = { 0 };
    PPDEVOBJ Display = (PPDEVOBJ)&Desktop;
    PMDEVOBJ Current = &Desktop.Mdev;
    DEVMODEW Mode = { 0 };
    PDEVOBJ Global = { 0 };
    BOOL Attached;

    Loads = Unloads = Disables = 0;
    EnablePdev = Enable;
    NoSemaphore = !Allocate;
    gppdevList = NULL;
    Driver.pfn.EnablePDEV = DriverEnablePDEV;
    Driver.pfn.CompletePDEV = DriverCompletePDEV;
    Driver.pfn.DisablePDEV = DriverDisablePDEV;
    Driver.pfn.EnableSurface = DriverEnableSurface;
    Global.cPdevRefs = 1;
    Current->cDev = 1;
    Current->ppdevGlobal = &Global;
    Current->dev[0].ppdev = &Global;
    Mode.dmSize = sizeof(Mode);
    Mode.dmPelsWidth = 800;
    Mode.dmPelsHeight = 600;

    Attached = PDEVOBJ_bAttachDisplay(&Current, &Device, &Mode, &Display);
    HOST_CHECK_MSG(!Attached && Display == NULL, "%s: the display was attached", Case);
    HOST_CHECK_MSG(Current == &Desktop.Mdev && Current->cDev == 1, "%s: the desktop changed", Case);
    HOST_CHECK_MSG(!(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP), "%s: the display is still marked as attached", Case);
    HOST_CHECK_MSG(Loads == 1 && Unloads == 1, "%s: %u loads and %u unloads of the driver", Case, Loads, Unloads);
    HOST_CHECK_MSG(Disables == Enable, "%s: the device was disabled %u times", Case, Disables);
    HOST_CHECK_MSG(gppdevList == NULL && Global.cPdevRefs == 1, "%s: a PDEV was left behind", Case);
}

static ULONG Enables;
static BOOL ModeWorks;

static BOOL APIENTRY DriverAssertMode(DHPDEV dhpdev, BOOL bEnable)
{
    if (bEnable && ++Enables > 1000)
        HostFail("a mode that never comes back is set without end");
    return !bEnable || ModeWorks;
}

static VOID RunSwitch(VOID)
{
    GRAPHICS_DEVICE Device = { 0 };
    EDD_DIRECTDRAW_GLOBAL DirectDraw = { 0 };
    DEVMODEW Mode = { 0 }, Current = { 0 };
    PDEVOBJ Display = { 0 };
    BOOL Switched;

    Loads = Unloads = 0;
    Driver.pfn.AssertMode = DriverAssertMode;
    EnablePdev = NoSemaphore = FALSE;
    Mode.dmSize = Current.dmSize = sizeof(Mode);
    Mode.dmPelsWidth = 800;
    Device.StateFlags = DISPLAY_DEVICE_ATTACHED_TO_DESKTOP;
    Display.cPdevRefs = 1;
    Display.pGraphicsDevice = &Device;
    Display.pdmwDev = &Current;
    Display.pldev = &Driver;
    Display.pfn = Driver.pfn;
    Display.pEDDgpl = &DirectDraw;
    gppdevList = &Display;

    Switched = PDEVOBJ_bSwitchMode(&Display, &Mode);
    HOST_CHECK_MSG(!Switched, "the mode was switched");
    HOST_CHECK_MSG(Enables != 0, "the old mode was not set");
    HOST_CHECK_MSG(Display.flFlags & PDEV_DISABLED, "a display without a mode counts as enabled");
    HOST_CHECK_MSG(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP, "the display left the desktop");
    HOST_CHECK(Loads == Unloads && Display.cPdevRefs == 1);

    ModeWorks = TRUE;
    PDEVOBJ_vEnableDisplay(&Display);
    HOST_CHECK_MSG(!(Display.flFlags & PDEV_DISABLED), "the display was not enabled later");
}

int main(void)
{
    Run("no memory", FALSE, FALSE);
    Run("no PDEV", TRUE, FALSE);
    Run("no surface", TRUE, TRUE);
    RunSwitch();
    return HOST_CHECK_DONE();
}
