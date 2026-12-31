/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A screen DC is clipped to the display's current size, also while it still has the old surface
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntifs.h>
#include "subsystems/win/win32k/user/ntuser/composition.c"
#include "subsystems/win/win32k/gdi/ntgdi/region.c"
#define DbgDefaultChannel DbgClipChannel
#include "subsystems/win/win32k/gdi/ntgdi/cliprgn.c"
#undef DbgDefaultChannel
#include "subsystems/win/win32k/gdi/ntgdi/dclife.c"
#include <hostrt.h>
#include <stdlib.h>

static PDEVOBJ Display;
static SURFACE Small, Large;
static DC Dc;
static DC_ATTR DcAttr;
static LFONT Font;
static PSURFACE ReturnTo;
static GDI_HANDLE_TABLE HandleTable;
PGDI_HANDLE_TABLE GdiHandleTable = &HandleTable;

POBJ NTAPI GDIOBJ_AllocateObject(UCHAR Type, ULONG Size, FLONG Flags)
{
    return calloc(1, Size);
}

HGDIOBJ NTAPI GDIOBJ_hInsertObject(POBJ Obj, ULONG Owner)
{
    Obj->hHmgr = (HGDIOBJ)(ULONG_PTR)0x40001;
    return Obj->hHmgr;
}

VOID NTAPI GDIOBJ_vDeleteObject(POBJ Obj)
{
    REGION_vCleanup(Obj);
    free(Obj);
}

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag) { return calloc(1, NumberOfBytes); }
VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag) { free(P); }
VOID NTAPI GDIOBJ_vUnlockObject(POBJ Obj) { }
VOID NTAPI GDIOBJ_vDereferenceObject(POBJ Obj) { }
VOID NTAPI GDIOBJ_vSetObjectAttr(POBJ Obj, PVOID Attribute) { }
VOID APIENTRY EngSetLastError(ULONG Error) { }
VOID FASTCALL IntEngUpdateClipRegion(XCLIPOBJ *Clip, ULONG Count, const RECTL *Rects, const RECTL *Bounds) { }
BOOL NTAPI MouseSafetyOnDrawStart(PPDEVOBJ ppdev, LONG x1, LONG y1, LONG x2, LONG y2) { return TRUE; }
VOID FASTCALL DC_vUpdateFillBrush(PDC pdc) { }
VOID FASTCALL DC_vUpdateLineBrush(PDC pdc) { }
VOID FASTCALL DC_vUpdateTextBrush(PDC pdc) { }
PSURFACE NTAPI PDEVOBJ_pSurface(PPDEVOBJ ppdev) { return ppdev->pSurface; }

PSIZEL NTAPI PDEVOBJ_sizl(PPDEVOBJ ppdev, PSIZEL psizl)
{
    psizl->cx = ppdev->gdiinfo.ulHorzRes;
    psizl->cy = ppdev->gdiinfo.ulVertRes;
    return psizl;
}

static VOID SetDisplay(PSURFACE Surface)
{
    Display.pSurface = Surface;
    Display.gdiinfo.ulHorzRes = Surface->SurfObj.sizlBitmap.cx;
    Display.gdiinfo.ulVertRes = Surface->SurfObj.sizlBitmap.cy;
}

/* The display changes while the drawing thread waits for the device lock */
VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE Semaphore)
{
    if (ReturnTo != NULL)
        SetDisplay(ReturnTo);
    ReturnTo = NULL;
}

static VOID SetUp(PSURFACE Own, PSURFACE Current)
{
    memset(&Dc, 0, sizeof(Dc));
    memset(&DcAttr, 0, sizeof(DcAttr));
    Dc.BaseObject.hHmgr = (HGDIOBJ)GDILoObjType_LO_DC_TYPE;
    Font.BaseObject.hHmgr = (HGDIOBJ)GDILoObjType_LO_FONT_TYPE;
    Dc.dclevel.plfnt = &Font;
    Dc.dctype = DCTYPE_DIRECT;
    Dc.fs = DC_DIRTY_RAO;
    Dc.ppdev = &Display;
    Dc.pdcattr = &DcAttr;
    Dc.dclevel.pSurface = Own;
    Dc.prgnVis = IntSysCreateRectpRgn(0, 0, 5000, 5000);
    SetDisplay(Current);
}

static VOID CheckClip(const char *Tag, PSURFACE Surface)
{
    SIZEL Size = Surface->SurfObj.sizlBitmap;

    HOST_CHECK_MSG(Dc.erclClip.left == 0 && Dc.erclClip.top == 0 && Dc.erclClip.right == Size.cx && Dc.erclClip.bottom == Size.cy,
                   "%s: the clip is %d,%d-%d,%d on a surface of %dx%d", Tag, (int)Dc.erclClip.left, (int)Dc.erclClip.top,
                   (int)Dc.erclClip.right, (int)Dc.erclClip.bottom, (int)Size.cx, (int)Size.cy);
}

PGDIOBJ NTAPI GDIOBJ_LockObject(HGDIOBJ Object, UCHAR Type)
{
    return Object == (HGDIOBJ)&Dc ? &Dc.BaseObject : NULL;
}

int main(void)
{
    Small.SurfObj.sizlBitmap.cx = 800;
    Small.SurfObj.sizlBitmap.cy = 600;
    Large.SurfObj.sizlBitmap.cx = 1280;
    Large.SurfObj.sizlBitmap.cy = 1024;

    SetUp(&Small, &Large);
    CLIPPING_UpdateGCRegion(&Dc);
    CheckClip("larger display, before drawing", &Large);
    DC_vPrepareDCsForBlit(&Dc, NULL, NULL, NULL);
    HOST_CHECK_MSG(Dc.dclevel.pSurface == &Large, "The DC did not take the larger surface");
    CheckClip("larger display, drawing", &Large);

    SetUp(&Large, &Small);
    CLIPPING_UpdateGCRegion(&Dc);
    CheckClip("smaller display, before drawing", &Small);
    DC_vPrepareDCsForBlit(&Dc, NULL, NULL, NULL);
    HOST_CHECK_MSG(Dc.dclevel.pSurface == &Small, "The DC did not take the smaller surface");
    CheckClip("smaller display, drawing", &Small);

    SetUp(&Small, &Large);
    CLIPPING_UpdateGCRegion(&Dc);
    SetDisplay(&Small);
    DC_vPrepareDCsForBlit(&Dc, NULL, NULL, NULL);
    CheckClip("old surface back before drawing", &Small);

    SetUp(&Small, &Large);
    ReturnTo = &Small;
    DC_vPrepareDCsForBlit(&Dc, NULL, NULL, NULL);
    HOST_CHECK_MSG(Dc.dclevel.pSurface == &Small, "The DC left the surface of the display");
    CheckClip("old surface back at the device lock", &Small);

    /* A window DC that drew into the picture of a large window goes back to the screen */
    SetUp(&Large, &Small);
    Dc.fs |= DC_REDIRECTION;
    CLIPPING_UpdateGCRegion(&Dc);
    HOST_CHECK_MSG(Dc.erclClip.right == 5000 && !(Dc.fs & DC_DIRTY_RAO), "The DC of a window is clipped to the screen");
    IntCompositionUnredirectDC((HDC)&Dc);
    HOST_CHECK_MSG(Dc.dclevel.pSurface == &Small && !(Dc.fs & DC_REDIRECTION), "The DC did not go back to the screen");
    DC_vPrepareDCsForBlit(&Dc, NULL, NULL, NULL);
    CheckClip("back from composition", &Small);
    return HOST_CHECK_DONE();
}
