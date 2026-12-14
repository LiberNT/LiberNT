/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A window surface is created by the driver of a display when the desktop has several displays
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntifs.h>
#include "subsystems/win/win32k/user/ntuser/composition.c"
#include <hostrt.h>

#define SHARE 77
#define SIZE 16

static union { MDEVOBJ Mdev; UCHAR Space[sizeof(MDEVOBJ) + 2 * sizeof(MDEVDISPLAY)]; } Desktop;
static PDEVOBJ Side, Main, Meta;
static DC Screen;
static LFONT Font;
static SURFACE Shared, Section;
static UCHAR Pixels[SIZE * SIZE * sizeof(ULONG)];
static DHPDEV Creator;
static LONG SharedLocks, SharedBitmaps;

PMDEVOBJ gpmdev;
HDC ScreenDeviceContext = (HDC)&Screen;
HDC hSystemBM;
POBJECT_TYPE MmSectionObjectType;

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }
BOOL FASTCALL UserIsEntered(VOID) { return TRUE; }
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return TRUE; }
PGDIOBJ NTAPI GDIOBJ_LockObject(HGDIOBJ hobj, UCHAR objt) { return hobj; }
VOID NTAPI GDIOBJ_vUnlockObject(POBJ pobj) { HOST_CHECK(pobj == &Screen.BaseObject); }
PPDEVOBJ NTAPI MultiPrimaryDisplay(PMDEVOBJ pmdev) { return pmdev->dev[pmdev->cDev - 1].ppdev; }

VOID NTAPI PDEVOBJ_vRelease(PPDEVOBJ ppdev)
{
    HOST_CHECK(ppdev->cPdevRefs > 1);
    --ppdev->cPdevRefs;
}

PGDIOBJ NTAPI GDIOBJ_ShareLockObj(HGDIOBJ hobj, DWORD ObjectType)
{
    SharedLocks += (PVOID)hobj == &Shared;
    return hobj;
}

VOID NTAPI GDIOBJ_vDereferenceObject(POBJ pobj)
{
    SharedLocks -= (PVOID)pobj == &Shared;
}

BOOL APIENTRY EngDeleteSurface(HSURF hsurf)
{
    SharedBitmaps -= (PVOID)hsurf == &Shared;
    return TRUE;
}

HBITMAP NTAPI GreCreateBitmapEx(ULONG nWidth, ULONG nHeight, ULONG cjWidthBytes, ULONG iFormat, USHORT fjBitmap,
                                ULONG cjSizeImage, PVOID pvBits, FLONG flags)
{
    return (HBITMAP)&Section;
}

BOOL NTAPI GreSetBitmapOwner(HBITMAP hbmp, ULONG ulOwner) { return TRUE; }

NTSTATUS NTAPI ZwCreateSection(PHANDLE SectionHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                               PLARGE_INTEGER MaximumSize, ULONG Protection, ULONG Attributes, HANDLE FileHandle)
{
    *SectionHandle = &Section;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object, POBJECT_HANDLE_INFORMATION HandleInformation)
{
    *Object = Handle;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle) { return STATUS_SUCCESS; }

NTSTATUS NTAPI MmMapViewInSystemSpace(PVOID SectionObject, PVOID *MappedBase, PSIZE_T ViewSize)
{
    HOST_CHECK(*ViewSize == sizeof(Pixels));
    *MappedBase = Pixels;
    return STATUS_SUCCESS;
}

static HBITMAP Create(DHPDEV dhpdev, SIZEL Size, HANDLE *Share, PVOID Bits)
{
    Creator = dhpdev;
    Shared.SurfObj.pvScan0 = Bits;
    Shared.SurfObj.lDelta = Size.cx * (LONG)sizeof(ULONG);
    Shared.SurfObj.cjBits = Size.cx * Size.cy * sizeof(ULONG);
    *Share = UlongToHandle(SHARE);
    ++SharedBitmaps;
    return (HBITMAP)&Shared;
}

static HBITMAP APIENTRY CreateShared(DHPDEV dhpdev, SIZEL sizl, ULONG iFormat, DWORD Flags, DHSURF dhsurfGroup,
                                     DWORD DxFormat, DWORD SubresourceIndex, HANDLE *phSharedSurface)
{
    HOST_CHECK(iFormat == BMF_32BPP && Flags == CDBEX_REDIRECTION);
    return Create(dhpdev, sizl, phSharedSurface, Pixels);
}

static HBITMAP APIENTRY CreateUnmapped(DHPDEV dhpdev, SIZEL sizl, ULONG iFormat, DWORD Flags, DHSURF dhsurfGroup,
                                       DWORD DxFormat, DWORD SubresourceIndex, HANDLE *phSharedSurface)
{
    return Create(dhpdev, sizl, phSharedSurface, NULL);
}

static HBITMAP APIENTRY RefuseShared(DHPDEV dhpdev, SIZEL sizl, ULONG iFormat, DWORD Flags, DHSURF dhsurfGroup,
                                     DWORD DxFormat, DWORD SubresourceIndex, HANDLE *phSharedSurface)
{
    Creator = dhpdev;
    return NULL;
}

static VOID SetDisplay(PPDEVOBJ ppdev, PFN_DrvCreateDeviceBitmapEx pfnCreate, ULONG flFlags)
{
    ppdev->cPdevRefs = 1;
    ppdev->dhpdev = (DHPDEV)ppdev;
    ppdev->flFlags = flFlags;
    ppdev->DriverFunctions.CreateDeviceBitmapEx = pfnCreate;
}

static VOID Run(const char *Case, PFN_DrvCreateDeviceBitmapEx SideCreate, ULONG SideFlags, PFN_DrvCreateDeviceBitmapEx MainCreate,
                ULONG MainFlags, BOOL Several, BOOL DeviceBacked, PPDEVOBJ ExpectedCreator, BOOL ExpectedShared)
{
    HBITMAP Bitmap;
    PVOID SectionObject, View;
    SIZE_T ViewSize;
    ULONG Share = 1;
    PSURFACE Surface;

    SetDisplay(&Side, SideCreate, SideFlags);
    SetDisplay(&Main, MainCreate, MainFlags);
    SetDisplay(&Meta, NULL, 0);
    gpmdev = &Desktop.Mdev;
    gpmdev->cDev = Several ? 2 : 1;
    gpmdev->ppdevGlobal = Several ? &Meta : &Main;
    gpmdev->dev[0].ppdev = Several ? &Side : &Main;
    gpmdev->dev[1].ppdev = &Main;
    Screen.ppdev = gpmdev->ppdevGlobal;
    Creator = NULL;
    SharedLocks = SharedBitmaps = 0;

    Surface = IntCompositionCreateSharedBuffer(SIZE, SIZE, DeviceBacked, &Bitmap, &SectionObject, &View, &ViewSize, &Share);
    HOST_CHECK_MSG(Creator == (DHPDEV)ExpectedCreator, "%s: the driver asked last", Case);
    HOST_CHECK_MSG(Share == (ExpectedShared ? SHARE : 0), "%s: share %u", Case, Share);
    HOST_CHECK_MSG(Surface == (ExpectedShared ? &Shared : &Section), "%s: the surface", Case);
    HOST_CHECK_MSG((SectionObject != NULL) == !ExpectedShared, "%s: section %p", Case, SectionObject);
    HOST_CHECK_MSG(SharedLocks == ExpectedShared && SharedBitmaps == ExpectedShared, "%s: %d locks, %d bitmaps", Case, SharedLocks, SharedBitmaps);
    HOST_CHECK_MSG(Side.cPdevRefs == 1 && Main.cPdevRefs == 1 && Meta.cPdevRefs == 1, "%s: references %d %d %d", Case,
                   Side.cPdevRefs, Main.cPdevRefs, Meta.cPdevRefs);
}

int main(void)
{
    Font.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_FONT_TYPE;
    Screen.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_DC_TYPE;
    Screen.dclevel.plfnt = &Font;

    Run("one display", CreateShared, 0, CreateShared, 0, FALSE, TRUE, &Main, TRUE);
    Run("one display without shared bitmaps", CreateShared, 0, NULL, 0, FALSE, TRUE, NULL, FALSE);
    Run("one display, bitmap without pixels", CreateShared, 0, CreateUnmapped, 0, FALSE, TRUE, &Main, FALSE);
    Run("several displays", CreateShared, 0, CreateShared, 0, TRUE, TRUE, &Main, TRUE);
    Run("several displays, none with shared bitmaps", NULL, 0, NULL, 0, TRUE, TRUE, NULL, FALSE);
    Run("several displays, no compositor output", CreateShared, 0, CreateShared, 0, TRUE, FALSE, NULL, FALSE);
    Run("several displays, main one without shared bitmaps", CreateShared, 0, NULL, 0, TRUE, TRUE, &Side, TRUE);
    Run("several displays, main one refuses", CreateShared, 0, RefuseShared, 0, TRUE, TRUE, &Side, TRUE);
    Run("several displays, main one gives no pixels", CreateShared, 0, CreateUnmapped, 0, TRUE, TRUE, &Side, TRUE);
    Run("several displays, main one disabled", CreateShared, 0, CreateShared, PDEV_DISABLED, TRUE, TRUE, &Side, TRUE);
    Run("several displays, all refuse", RefuseShared, 0, RefuseShared, 0, TRUE, TRUE, &Side, FALSE);
    Run("main one refuses, other one disabled", CreateShared, PDEV_DISABLED, RefuseShared, 0, TRUE, TRUE, &Main, FALSE);
    return HOST_CHECK_DONE();
}
