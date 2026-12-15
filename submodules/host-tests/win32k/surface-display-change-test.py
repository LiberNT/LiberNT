#!/usr/bin/env python3
"""
PROJECT:     LiberNT host-native tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     A window surface that outlives a display change is freed by its driver, never through a freed PDEV
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
"""

import argparse
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ENG = "subsystems/win/win32k/gdi/eng/"
BATCH = "subsystems/win/win32k/gdi/ntgdi/gdibatch.c"

HARNESS = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>

#define _In_
#define _In_opt_
#define _Inout_
#define _Out_
#define _In_reads_(x)
#define CODE_SEG(x)
#define NTAPI
#define APIENTRY
#define FASTCALL
#define FORCEINLINE static inline
#define VOID void
#define TRUE 1
#define FALSE 0
#define TRACE(...)
#define DPRINT1(...)
#define UNREFERENCED_PARAMETER(x) (void)(x)
#define STATUS_SUCCESS 0
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define NT_SUCCESS(s) ((s) >= 0)
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define RtlCopyMemory memcpy
#define PagedPool 0
#define GDITAG_MDEV 1
#define GDITAG_DEVMODE 2
#define GDITAG_PDEV 3
#define GDITAG_SURFACE_REDIRECTION 4
#define LDEV_DEVICE_DISPLAY 1
#define LDEV_DEVICE_META 2
#define PDEV_UMPD 1
#define PDEV_DISABLED 2
#define STYPE_DEVBITMAP 3
#define STYPE_BITMAP 0
#define BMF_USERMEM 1
#define BMF_KMSECTION 2
#define BMF_POOLALLOC 4
#define REDIRECTION_SURFACE 0x800
#define DRIVER_CREATED_SURFACE 0x200000
#define GDI_OBJ_HMGR_PUBLIC 0
#define DISPLAY_DEVICE_ATTACHED_TO_DESKTOP 1
#define WINDDI_MAX_BROADCAST_CONTEXT 64

typedef int BOOL, LONG, NTSTATUS, *PLONG;
typedef unsigned char BOOLEAN;
typedef unsigned int ULONG, UINT, DWORD, FLONG;
typedef uintptr_t ULONG_PTR;
typedef void *PVOID, *HANDLE, *HDEV, *DHPDEV, *DHSURF, *HSURF, *HBITMAP, *HDC;
typedef struct { LONG cx, cy; } SIZEL;
typedef struct { LONG x, y; } POINTL;
typedef struct { LONG left, top, right, bottom; } RECT, *PRECT;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { int Owner; int Exists; } SEMAPHORE, *HSEMAPHORE;
typedef struct { int Unused; } BASEOBJECT, *POBJ, PALETTE, *PPALETTE, DEVMODEW, *PDEVMODEW, GDIINFO, DEVINFO, EDD_DIRECTDRAW_GLOBAL;
typedef struct { DWORD StateFlags; } GRAPHICS_DEVICE, *PGRAPHICS_DEVICE;
typedef struct { DHSURF dhsurf; HSURF hsurf; DHPDEV dhpdev; HDEV hdev; void *pvBits; unsigned iType, fjBitmap; } SURFOBJ;
typedef struct _SURFACE { BASEOBJECT BaseObject; SURFOBJ SurfObj; FLONG flags; PPALETTE ppal; HANDLE hDIBSection, hSecure; DWORD dwOffset; } SURFACE, *PSURFACE;
typedef struct { UINT NumDirtyRects; PRECT DirtyRect; UINT NumContexts; HANDLE hContext[WINDDI_MAX_BROADCAST_CONTEXT + 1]; } CDDDXGK_REDIRBITMAPPRESENTINFO;
typedef VOID (*PFN_DrvDeleteDeviceBitmapEx)(DHSURF);
typedef BOOLEAN (*PFN_DrvAccumulateD3DDirtyRect)(SURFOBJ *, CDDDXGK_REDIRBITMAPPRESENTINFO *);
typedef struct
{
    VOID (*DeleteDeviceBitmap)(DHSURF);
    PFN_DrvDeleteDeviceBitmapEx DeleteDeviceBitmapEx;
    PFN_DrvAccumulateD3DDirtyRect AccumulateD3DDirtyRect;
    VOID (*CompletePDEV)(DHPDEV, HDEV);
    VOID (*DisableSurface)(DHPDEV);
    VOID (*DisablePDEV)(DHPDEV);
    PVOID MovePointer;
} DRIVER_FUNCTIONS;
typedef struct _PDEVOBJ
{
    struct _PDEVOBJ *ppdevNext;
    LONG cPdevRefs;
    FLONG flFlags;
    HSEMAPHORE hsemPointer, hsemDevLock;
    PDEVMODEW pdmwDev;
    EDD_DIRECTDRAW_GLOBAL *pEDDgpl;
    PVOID pldev, hSpooler, pfnMovePointer, pfnAsyncMovePointer;
    DHPDEV dhpdev;
    PSURFACE pSurface;
    PPALETTE ppalSurf;
    GDIINFO gdiinfo;
    DEVINFO devinfo;
    PGRAPHICS_DEVICE pGraphicsDevice;
    DWORD dwAccelerationLevel;
    POINTL ptlOrigion;
    union { DRIVER_FUNCTIONS pfn, DriverFunctions; };
} PDEVOBJ, *PPDEVOBJ;
typedef struct { PPDEVOBJ ppdev; } MDEVDISPLAY;
typedef struct { ULONG cDev; PPDEVOBJ ppdevGlobal; MDEVDISPLAY dev[4]; } MDEVOBJ, *PMDEVOBJ;

static int Checks, Failures;
static void check(int ok, const char *what)
{
    Checks++;
    if (!ok)
    {
        printf("FAILED: %s\n", what);
        Failures++;
    }
}
#define ASSERT(x) ((x) ? (void)0 : check(0, "ASSERT(" #x ")"))

static int Freed, Accumulated, Stale, Foreign, FailPool, Entries;
static SEMAPHORE PdevSemaphore = { 0, 1 }, RedirectionSemaphore;
static HSEMAPHORE ghsemPDEV = &PdevSemaphore;
static PPDEVOBJ gppdevList;
static struct { int DevCaps; int flDeviceUniq; } HandleTable, *GdiHandleTable = &HandleTable;
static int Screen;

static void drivercall(void) { check(RedirectionSemaphore.Owner == 0, "no redirection lock is held across a driver call"); }
static VOID cddDelete(DHSURF dhsurf) { (void)dhsurf; drivercall(); Freed++; }
static BOOLEAN cddAccumulate(SURFOBJ *pso, CDDDXGK_REDIRBITMAPPRESENTINFO *p) { (void)pso; (void)p; drivercall(); Accumulated++; return TRUE; }
static VOID otherDelete(DHSURF dhsurf) { (void)dhsurf; Foreign++; }
static VOID staleDelete(DHSURF dhsurf) { (void)dhsurf; Stale++; }
static BOOLEAN staleAccumulate(SURFOBJ *pso, CDDDXGK_REDIRBITMAPPRESENTINFO *p) { (void)pso; (void)p; Stale++; return FALSE; }
static VOID complete(DHPDEV d, HDEV h) { (void)d; (void)h; }
static VOID disable(DHPDEV d) { (void)d; }

static const DRIVER_FUNCTIONS Cdd = { otherDelete, cddDelete, cddAccumulate, complete, disable, disable, NULL };
static const DRIVER_FUNCTIONS Meta = { NULL, NULL, NULL, complete, disable, disable, NULL };
static const DRIVER_FUNCTIONS Plain = { otherDelete, NULL, NULL, complete, disable, disable, NULL };
static const DRIVER_FUNCTIONS *NextDriver = &Cdd;

static inline void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static inline BOOL IsListEmpty(PLIST_ENTRY h) { return h->Flink == h; }
static inline void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
static inline void RemoveEntryList(PLIST_ENTRY e) { e->Blink->Flink = e->Flink; e->Flink->Blink = e->Blink; }
static int InterlockedIncrement(LONG *p) { return ++*p; }
static int InterlockedDecrement(LONG *p) { return --*p; }
static HSEMAPHORE EngCreateSemaphore(void) { RedirectionSemaphore.Exists = 1; return &RedirectionSemaphore; }
static void EngDeleteSemaphore(HSEMAPHORE h) { if (h) h->Exists = 0; }
static void EngAcquireSemaphore(HSEMAPHORE h)
{
    if (!h)
        return;
    check(h->Exists, "the lock exists");
    check(h != &RedirectionSemaphore || h->Owner == 0, "the redirection lock is not taken twice");
    h->Owner++;
}
#define EngAcquireSemaphoreShared EngAcquireSemaphore
static void EngReleaseSemaphore(HSEMAPHORE h) { if (h) { check(h->Owner > 0, "a held lock is released"); h->Owner--; } }
static PVOID ExAllocatePoolZero(int Type, size_t cb, int Tag) { (void)Type; (void)cb; (void)Tag; return calloc(1, sizeof(MDEVOBJ)); }
static PVOID ExAllocatePoolWithTag(int Type, size_t cb, int Tag)
{
    (void)Type; (void)Tag;
    if (FailPool)
        return NULL;
    Entries++;
    return malloc(cb);
}
static void ExFreePoolWithTag(PVOID p, int Tag)
{
    if (Tag == GDITAG_PDEV)
    {
        PPDEVOBJ ppdev = p;
        memset(ppdev, 0, sizeof(*ppdev));
        ppdev->cPdevRefs = 1000;
        ppdev->DriverFunctions.DeleteDeviceBitmap = staleDelete;
        ppdev->DriverFunctions.DeleteDeviceBitmapEx = staleDelete;
        ppdev->DriverFunctions.AccumulateD3DDirtyRect = staleAccumulate;
        return;
    }
    Entries -= Tag == GDITAG_SURFACE_REDIRECTION;
    free(p);
}
#define EngpReleasePointer(p) (void)(p)
#define EngUnloadImage(p) (void)(p)
#define UMPD_vDeleteContext(p) (void)(p)
#define EngUnmapSectionView(a, b, c) (void)0
#define EngUnsecureMem(a) (void)0
#define EngFreeUserMem(a) (void)0
#define EngFreeSectionMem(a, b) 1
#define EngFreeMem(a) (void)0
#define PALETTE_ShareUnlockPalette(p) (void)(p)
#define EngMovePointer NULL
#define PDEVOBJ_vSuspendDirectDraw(p) (void)(p)
#define PDEVOBJ_vResumeDirectDraw(p) (void)(p)
#define PDEVOBJ_vSwitchDirectDraw(a, b) (void)0
#define PDEVOBJ_vGetDeviceCaps(p, c) (void)(p)
#define MultiDetachDisplays(d) (void)(d)
#define EngpGetDisplayDriverAccelerationLevel(g) 0
#define GDIOBJ_vSetObjectOwner(o, w) (void)(o)
#define SURFACE_UnlockSurface(p) (void)(p)
#define SURFACE_ShareUnlockSurface(p) (void)(p)
#define SURFACE_ShareLockSurface(h) ((PSURFACE)(h))
#define PDEVOBJ_vReference(p) ((p)->cPdevRefs++)
#define PDEVOBJ_pSurface(p) ((p)->pSurface)

static PSURFACE SURFACE_AllocSurface(int t, LONG cx, LONG cy, ULONG f, int a, int b, int c, PVOID p)
{
    PSURFACE psurf = calloc(1, sizeof(*psurf));
    (void)t; (void)cx; (void)cy; (void)f; (void)a; (void)b; (void)c; (void)p;
    psurf->SurfObj.hsurf = psurf;
    return psurf;
}

static PPDEVOBJ PDEVOBJ_Create(PGRAPHICS_DEVICE pgd, PDEVMODEW pdm, ULONG Level, ULONG Type)
{
    PPDEVOBJ ppdev = calloc(1, sizeof(*ppdev));
    (void)pdm; (void)Level;
    ppdev->cPdevRefs = 1;
    ppdev->pSurface = calloc(1, sizeof(SURFACE));
    ppdev->pGraphicsDevice = pgd;
    ppdev->dhpdev = ppdev->pSurface;
    ppdev->pfn = Type == LDEV_DEVICE_META ? Meta : *NextDriver;
    return ppdev;
}
#define PDEVOBJ_CreateOrReuse(a, b, c, d, e) PDEVOBJ_Create(a, b, c, d)

static VOID PDEVOBJ_vRelease(PPDEVOBJ ppdev);
static VOID MDEVOBJ_vDestroy(PMDEVOBJ pmdev)
{
    ULONG i;
    for (i = 0; i < pmdev->cDev; i++)
        PDEVOBJ_vRelease(pmdev->dev[i].ppdev);
    if (pmdev->cDev > 1)
        PDEVOBJ_vRelease(pmdev->ppdevGlobal);
    free(pmdev);
}

@FUNCTIONS@

static GRAPHICS_DEVICE Devices[3];

static PMDEVOBJ desktop(const DRIVER_FUNCTIONS *First)
{
    PMDEVOBJ pmdev = calloc(1, sizeof(*pmdev));
    NextDriver = First;
    pmdev->cDev = 1;
    pmdev->dev[0].ppdev = pmdev->ppdevGlobal = PDEVOBJ_Create(&Devices[0], NULL, 0, LDEV_DEVICE_DISPLAY);
    return pmdev;
}

static void attach(PMDEVOBJ *ppmdev, int Device, const DRIVER_FUNCTIONS *Driver)
{
    PPDEVOBJ ppdev;
    NextDriver = Driver;
    check(PDEVOBJ_bAttachDisplay(ppmdev, &Devices[Device], NULL, &ppdev), "a display is attached");
}

static void detach(PMDEVOBJ *ppmdev, int Index)
{
    PPDEVOBJ ppdev;
    check(PDEVOBJ_bDetachDisplay(ppmdev, (*ppmdev)->dev[Index].ppdev, &ppdev), "a display is detached");
}

static PSURFACE surface(PPDEVOBJ ppdev)
{
    SIZEL Size = { 64, 64 };
    PSURFACE psurf = (PSURFACE)EngpCreateDeviceBitmap((DHSURF)&Screen, Size, 6, REDIRECTION_SURFACE);
    check(psurf != NULL, "a surface is created");
    psurf->SurfObj.hdev = (HDEV)ppdev;
    psurf->SurfObj.dhpdev = ppdev->dhpdev;
    return psurf;
}

static void reset(void) { Freed = Accumulated = Stale = Foreign = 0; }

static void live(const char *Name, PSURFACE psurf, PMDEVOBJ pmdev)
{
    ULONG i;
    int Known = psurf->SurfObj.hdev == (HDEV)pmdev->ppdevGlobal;
    for (i = 0; i < pmdev->cDev; i++)
        Known |= psurf->SurfObj.hdev == (HDEV)pmdev->dev[i].ppdev;
    printf("-- %s\n", Name);
    check(Known, "the surface belongs to a display of the desktop");
}

static void finish(const char *Name, PSURFACE psurf, int Drawn)
{
    printf("-- %s\n", Name);
    reset();
    check(DxgkEngAddRedirBitmapD3DDirtyRgn((ULONG_PTR)psurf, NULL, 0, NULL, 0) == Drawn, "a present reaches the driver that made the surface");
    check(Accumulated == Drawn, "the driver notes the present once");
    SURFACE_vCleanup(psurf);
    check(Freed == Drawn, "the driver frees the surface once");
    check(Stale == 0, "no freed PDEV is used");
    check(Foreign == 0, "no other driver gets the surface");
    free(psurf);
}

int main(void)
{
    PMDEVOBJ pmdev;
    PSURFACE First, Second;
    SIZEL Size = { 64, 64 };

@INIT@
    pmdev = desktop(&Cdd);
    First = surface(pmdev->ppdevGlobal);
    attach(&pmdev, 1, &Cdd);
    live("the only display got a second one", First, pmdev);
    finish("freed after the second display came", First, 1);

    First = surface(pmdev->dev[0].ppdev);
    Second = surface(pmdev->dev[1].ppdev);
    detach(&pmdev, 1);
    live("the surface of the display that stays", First, pmdev);
    live("the surface of the display that left", Second, pmdev);
    finish("freed after the other display left", First, 1);
    finish("freed after its own display left", Second, 1);

    attach(&pmdev, 1, &Cdd);
    attach(&pmdev, 2, &Cdd);
    First = surface(pmdev->dev[0].ppdev);
    Second = surface(pmdev->dev[2].ppdev);
    detach(&pmdev, 0);
    live("one of three displays left", First, pmdev);
    finish("freed after one of three displays left", First, 1);
    finish("the surface of a display that stays among three", Second, 1);
    MDEVOBJ_vDestroy(pmdev);

    pmdev = desktop(&Plain);
    attach(&pmdev, 1, &Plain);
    attach(&pmdev, 2, &Cdd);
    First = surface(pmdev->dev[2].ppdev);
    detach(&pmdev, 0);
    finish("a display without such surfaces left", First, 1);
    First = surface(pmdev->dev[1].ppdev);
    detach(&pmdev, 1);
    finish("no display is left whose driver knows the surface", First, 0);
    MDEVOBJ_vDestroy(pmdev);

    pmdev = desktop(&Cdd);
    First = surface(pmdev->ppdevGlobal);
    MDEVOBJ_vDestroy(pmdev);
    finish("the session ends before the surface is freed", First, 0);

    FailPool = @POOL@;
    First = (PSURFACE)EngpCreateDeviceBitmap((DHSURF)&Screen, Size, 6, REDIRECTION_SURFACE);
    check((First == NULL) == FailPool, "no surface without its list entry");
    FailPool = 0;
    check(Entries == 0, "every list entry is freed");
    check(PdevSemaphore.Owner == 0 && RedirectionSemaphore.Owner == 0, "no lock is left held");
@FREE@
    printf("surface display change: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
"""


def function(text, name):
    match = re.search(r"^(?:CODE_SEG\(\"INIT\"\)\n)?(?:static\s*)?(?:FORCEINLINE\s*)?(?:VOID|BOOL|BOOLEAN|NTSTATUS|HBITMAP|PFN_\w+)\s+(?:(?:NTAPI|APIENTRY|FASTCALL)\s+)?"
                      + name + r"\([^;{]*?\)\s*\n\{.*?^}\n", text, re.S | re.M)
    if not match:
        sys.exit(name + " was not found")
    return match.group(0)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", required=True, type=Path)
    parser.add_argument("--cc", required=True)
    args = parser.parse_args()
    surface, pdev, batch = ((args.root / name).read_text(encoding="latin-1") for name in (ENG + "surface.c", ENG + "pdevobj.c", BATCH))
    code = []
    tracked = "gRedirectionList;" in surface
    if tracked:
        code.append(re.search(r"^typedef struct _REDIRECTION_ENTRY\n.*?^static LIST_ENTRY gRedirectionList;\n", surface, re.S | re.M).group(0))
        code += [function(surface, name) for name in ("InitRedirectionSurfaces", "FreeRedirectionSurfaces", "SURFACE_vMoveRedirection",
                                                      "SURFACE_pfnAccumulateDirtyRect", "SURFACE_vDeleteRedirection")]
    code += [function(surface, name) for name in ("SURFACE_vCleanup", "EngpCreateDeviceBitmap")]
    code += [function(pdev, name) for name in ("PDEVOBJ_vDeletePDEV", "PDEVOBJ_vDisableDriver", "PDEVOBJ_vRelease", "SwitchPointer",
                                               "PDEVOBJ_bDynamicModeChange", "PDEVOBJ_bAttachDisplay", "PDEVOBJ_bDetachDisplay")]
    code.append(function(batch, "DxgkEngAddRedirBitmapD3DDirtyRgn"))
    source_text = (HARNESS.replace("@FUNCTIONS@", "\n".join(code))
                   .replace("@INIT@", '    check(NT_SUCCESS(InitRedirectionSurfaces()), "the list is set up");' if tracked else "")
                   .replace("@FREE@", "    FreeRedirectionSurfaces();" if tracked else "")
                   .replace("@POOL@", "1" if tracked else "0"))
    with tempfile.TemporaryDirectory() as folder:
        source = Path(folder) / "surface.c"
        program = Path(folder) / "surface"
        source.write_text(source_text, encoding="latin-1")
        subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Werror", "-Wno-unused-function", "-Wno-unused-variable", "-o", program, source], check=True)
        return subprocess.run([program]).returncode


if __name__ == "__main__":
    sys.exit(main())
