/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A window keeps its picture when a display change replaces its surfaces
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include "subsystems/win/win32k/user/ntuser/composition.c"
#include <hostrt.h>

#define SIDE 4
#define PIXELS (SIDE * SIDE)
#define BACK 0x00112233
#define FRONT 0x00445566
#define BLANK 0x00FFFFFF
#define MAX_BITMAPS 16

typedef struct _BITMAP_SLOT
{
    SURFACE Surface;
    ULONG Pixels[PIXELS * 4];
    BOOL Live;
    LONG Locks;
} BITMAP_SLOT;

static union { MDEVOBJ Mdev; UCHAR Space[sizeof(MDEVOBJ) + 2 * sizeof(MDEVDISPLAY)]; } Desktop;
static BITMAP_SLOT Bitmaps[MAX_BITMAPS];
static WND Window, DesktopWindow;
static THREADINFO Thread;
static PROCESSINFO Process;
static UCHAR Owner;
static PDEVOBJ Display;
static DC Screen;
static LFONT Font;
static BRUSH White;
static UCHAR SectionTag;
static ULONG Refusals, Sections;

PMDEVOBJ gpmdev;
HDC ScreenDeviceContext = (HDC)&Screen;
HDC hSystemBM;
POBJECT_TYPE MmSectionObjectType;

static BITMAP_SLOT *Slot(PVOID Object)
{
    return CONTAINING_RECORD(Object, BITMAP_SLOT, Surface);
}

static BOOL IsBitmap(PVOID Object)
{
    return (ULONG_PTR)Object >= (ULONG_PTR)Bitmaps && (ULONG_PTR)Object < (ULONG_PTR)(Bitmaps + MAX_BITMAPS);
}

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }
BOOL FASTCALL UserIsEntered(VOID) { return TRUE; }
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return TRUE; }
BOOL UserDpiIsVirtualWindow(PWND Wnd) { return FALSE; }
PWND FASTCALL co_GetDesktopWindow(PWND pWnd) { return &DesktopWindow; }
PWND FASTCALL UserGetInputDesktopWindow(VOID) { return &DesktopWindow; }
VOID FASTCALL DceResetActiveDCEs(PWND Window) {}
HGDIOBJ FASTCALL IntGetSysColorBrush(INT Object) { return (HGDIOBJ)&White; }
VOID NTAPI EBRUSHOBJ_vInit(EBRUSHOBJ *pebo, PBRUSH pbrush, struct _SURFACE *psurf, COLORREF crBackgroundClr,
                           COLORREF crForegroundClr, PPALETTE ppalDC) {}
VOID NTAPI EBRUSHOBJ_vCleanup(EBRUSHOBJ *pebo) {}
VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE hsem) {}
VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE hsem) {}
VOID NTAPI PDEVOBJ_vRelease(PPDEVOBJ ppdev) { --ppdev->cPdevRefs; }
PGDIOBJ NTAPI GDIOBJ_LockObject(HGDIOBJ hobj, UCHAR objt) { return hobj; }
VOID NTAPI GDIOBJ_vUnlockObject(POBJ pobj) {}

PGDIOBJ NTAPI GDIOBJ_ShareLockObj(HGDIOBJ hobj, DWORD ObjectType)
{
    if (IsBitmap(hobj))
        Slot(hobj)->Locks++;
    return hobj;
}

VOID NTAPI GDIOBJ_vDereferenceObject(POBJ pobj)
{
    if (IsBitmap(pobj))
        Slot(pobj)->Locks--;
}

BOOL APIENTRY EngDeleteSurface(HSURF hsurf)
{
    HOST_CHECK(Slot(hsurf)->Live && Slot(hsurf)->Locks == 0);
    Slot(hsurf)->Live = FALSE;
    memset(Slot(hsurf)->Pixels, 0xDD, sizeof(Slot(hsurf)->Pixels));
    return TRUE;
}

HBITMAP NTAPI GreCreateBitmapEx(ULONG nWidth, ULONG nHeight, ULONG cjWidthBytes, ULONG iFormat, USHORT fjBitmap,
                                ULONG cjSizeImage, PVOID pvBits, FLONG flags)
{
    ULONG Index;

    for (Index = 0; Index < MAX_BITMAPS; ++Index)
    {
        if (!Bitmaps[Index].Live)
        {
            RtlZeroMemory(&Bitmaps[Index], sizeof(Bitmaps[Index]));
            Bitmaps[Index].Live = TRUE;
            Bitmaps[Index].Surface.SurfObj.sizlBitmap.cx = nWidth;
            Bitmaps[Index].Surface.SurfObj.sizlBitmap.cy = nHeight;
            Bitmaps[Index].Surface.SurfObj.lDelta = cjWidthBytes;
            Bitmaps[Index].Surface.SurfObj.pvBits = Bitmaps[Index].Pixels;
            *(PPALETTE *)&Bitmaps[Index].Surface.ppal = (PPALETTE)&White;
            return (HBITMAP)&Bitmaps[Index].Surface;
        }
    }
    return NULL;
}

BOOL NTAPI GreSetBitmapOwner(HBITMAP hbmp, ULONG ulOwner) { return TRUE; }

NTSTATUS NTAPI ZwCreateSection(PHANDLE SectionHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                               PLARGE_INTEGER MaximumSize, ULONG Protection, ULONG Attributes, HANDLE FileHandle)
{
    if (Refusals != 0)
    {
        --Refusals;
        return STATUS_COMMITMENT_LIMIT;
    }
    ++Sections;
    *SectionHandle = &SectionTag;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object, POBJECT_HANDLE_INFORMATION HandleInformation)
{
    *Object = Handle;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    if (Object == &SectionTag)
        --Sections;
    return 1;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle) { return STATUS_SUCCESS; }

static UCHAR ViewSpace[PIXELS * 4 * sizeof(ULONG)];

NTSTATUS NTAPI MmMapViewInSystemSpace(PVOID SectionObject, PVOID *MappedBase, PSIZE_T ViewSize)
{
    HOST_CHECK(*ViewSize <= sizeof(ViewSpace));
    *MappedBase = ViewSpace;
    return STATUS_SUCCESS;
}

BOOL APIENTRY IntEngBitBlt(SURFOBJ *psoTrg, SURFOBJ *psoSrc, SURFOBJ *psoMask, CLIPOBJ *pco, XLATEOBJ *pxlo, RECTL *prclTrg,
                           POINTL *pptlSrc, POINTL *pptlMask, BRUSHOBJ *pbo, POINTL *pptlBrush, ROP4 Rop4)
{
    LONG x, y;

    for (y = prclTrg->top; y < prclTrg->bottom; ++y)
    {
        for (x = prclTrg->left; x < prclTrg->right; ++x)
        {
            PULONG Target = (PULONG)((PUCHAR)psoTrg->pvBits + y * psoTrg->lDelta) + x;

            *Target = psoSrc == NULL ? BLANK :
                ((PULONG)((PUCHAR)psoSrc->pvBits + (y - prclTrg->top + pptlSrc->y) * psoSrc->lDelta))[x - prclTrg->left + pptlSrc->x];
        }
    }
    return TRUE;
}

static VOID Paint(PSURFACE Surface, ULONG Color)
{
    LONG Index;

    for (Index = 0; Index < Surface->SurfObj.sizlBitmap.cx * Surface->SurfObj.sizlBitmap.cy; ++Index)
        ((PULONG)Surface->SurfObj.pvBits)[Index] = Color + Index;
}

static BOOL Shows(PSURFACE Surface, ULONG Color)
{
    LONG Index;

    for (Index = 0; Index < PIXELS; ++Index)
    {
        if (((PULONG)Surface->SurfObj.pvBits)[Index] != (Color == BLANK ? BLANK : Color + Index))
            return FALSE;
    }
    return TRUE;
}

static ULONG LiveBitmaps(VOID)
{
    ULONG Index, Count = 0;

    for (Index = 0; Index < MAX_BITMAPS; ++Index)
        Count += Bitmaps[Index].Live;
    return Count;
}

static VOID Change(const char *Case, BOOL FrontValid, BOOL BackDirty, ULONG FailedAllocations, BOOL HideMeanwhile,
                   ULONG ExpectedBack, ULONG ExpectedFront)
{
    REDIRECT_ENTRY *Entry = &g_Redirects[0];
    WND_REDIRECT *Redirect = &Entry->Redirect;
    ULONG Generation;

    IntCompositionFreeSurface(Redirect, FALSE);
    RtlZeroMemory(Entry, sizeof(*Entry));
    HOST_CHECK_MSG(LiveBitmaps() == 0 && Sections == 0, "%s: %u bitmaps and %u sections left before", Case, LiveBitmaps(), Sections);
    Window.style = WS_VISIBLE;
    Entry->Wnd = g_RedirectWnds[0] = &Window;
    g_RedirectHighWater = 1;
    HOST_CHECK(IntCompositionEnsureSurface(&Window, Redirect) != NULL);
    Paint(Redirect->psurf, BACK);
    Paint(Redirect->psurfFront, BackDirty ? FRONT : BACK);
    Redirect->FrontValid = FrontValid;
    Redirect->BackDirtyValid = BackDirty;
    Generation = Redirect->Generation;

    Refusals = FailedAllocations;
    IntCompositionOnDisplayChangeBegin();
    HOST_CHECK_MSG(Redirect->psurf == NULL && Redirect->psurfFront == NULL, "%s: the old surfaces are gone during the change", Case);
    if (HideMeanwhile)
        Window.style = 0;
    IntCompositionOnDisplayChangeEnd();
    HOST_CHECK(Refusals == 0 && Display.cPdevRefs == 1);

    if (HideMeanwhile)
    {
        HOST_CHECK_MSG(LiveBitmaps() == 0 && Sections == 0, "%s: %u bitmaps and %u sections left", Case, LiveBitmaps(), Sections);
        return;
    }
    HOST_CHECK_MSG(LiveBitmaps() == 2 && Sections == 2, "%s: %u bitmaps and %u sections", Case, LiveBitmaps(), Sections);
    HOST_CHECK_MSG(Redirect->psurf != NULL && Shows(Redirect->psurf, ExpectedBack), "%s: the back buffer starts with %x", Case,
                   Redirect->psurf ? *(PULONG)Redirect->psurf->SurfObj.pvBits : 0);
    HOST_CHECK_MSG(Redirect->Generation != Generation, "%s: the compositor has to take the new surface", Case);
    HOST_CHECK_MSG(!!Redirect->FrontValid == (ExpectedFront != 0), "%s: front valid %d", Case, Redirect->FrontValid);
    if (ExpectedFront != 0)
    {
        HOST_CHECK_MSG(Shows(Redirect->psurfFront, ExpectedFront), "%s: the front buffer starts with %x", Case,
                       *(PULONG)Redirect->psurfFront->SurfObj.pvBits);
        HOST_CHECK_MSG(Redirect->BaseUpdateId != 0 && Redirect->BaseDirtyRect.right == SIDE && Redirect->BaseDirtyRect.bottom == SIDE,
                       "%s: the whole front buffer is published", Case);
    }
    HOST_CHECK_MSG(Redirect->BackDirtyValid, "%s: the back buffer is published again", Case);
}

int main(void)
{
    Font.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_FONT_TYPE;
    Screen.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_DC_TYPE;
    Screen.dclevel.plfnt = &Font;
    Screen.ppdev = &Display;
    Display.cPdevRefs = 1;
    gpmdev = &Desktop.Mdev;
    gpmdev->cDev = 1;
    gpmdev->ppdevGlobal = gpmdev->dev[0].ppdev = &Display;
    Process.peProcess = (PEPROCESS)&Owner;
    Thread.ppi = &Process;
    Window.head.pti = &Thread;
    Window.spwndParent = &DesktopWindow;
    RECTL_vSetRect(&Window.rcWindow, 0, 0, SIDE, SIDE);
    Window.rcClient = Window.rcWindow;
    gbCompositionEnabled = TRUE;

    Change("a window at rest", TRUE, FALSE, 0, FALSE, BACK, BACK);
    Change("a window with a newer picture not shown yet", TRUE, TRUE, 0, FALSE, BACK, FRONT);
    Change("a window never shown", FALSE, TRUE, 0, FALSE, BACK, 0);
    Change("no memory for the picture", TRUE, FALSE, 1, FALSE, BLANK, 0);
    Change("a window hidden meanwhile", TRUE, TRUE, 0, TRUE, 0, 0);
    return HOST_CHECK_DONE();
}
