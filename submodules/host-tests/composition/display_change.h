/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A window, its buffers and a display for the tests of display changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ntifs.h>
#include "subsystems/win/win32k/user/ntuser/composition.c"
#include "subsystems/win/win32k/gdi/ntgdi/rect.c"
#include <hostrt.h>

#define CX 16
#define CY 8
#define PIXELS (CX * CY)
#define ROOM (2 * PIXELS)
#define BUFFERS 16
#define SHARE 77

typedef struct _BUFFER
{
    SURFACE Surface;
    ULONG Pixels[ROOM];
    BOOL Used;
    BOOL Device;
} BUFFER;

static BUFFER Buffers[BUFFERS];
static union { MDEVOBJ Mdev; UCHAR Space[sizeof(MDEVOBJ) + sizeof(MDEVDISPLAY)]; } Displays;
static PDEVOBJ Display;
static DC Screen;
static LFONT Font;
static PROCESSINFO Process;
static THREADINFO Thread;
static WND Desktop, Window;
static BOOL RefuseBuffers, RefuseCopies, HeldDc, HeldDirect;
static PSURFACE HeldSurface;
static ULONG BuffersMade, DrawAfterUnlock, DrawBeforeReset;
static LONG SyncResult;

PMDEVOBJ gpmdev;
HDC ScreenDeviceContext = (HDC)&Screen;
HDC hSystemBM;
POBJECT_TYPE MmSectionObjectType;

PEPROCESS NTAPI PsGetCurrentProcess(VOID) { return (PEPROCESS)&Process; }
PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return &Process; }
PVOID NTAPI PsGetCurrentThreadWin32Thread(VOID) { return &Thread; }
BOOL FASTCALL UserIsEntered(VOID) { return TRUE; }
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return TRUE; }
PWND FASTCALL co_GetDesktopWindow(PWND pWnd) { return &Desktop; }
BOOL FASTCALL UserDpiIsVirtualWindow(PWND Wnd) { return FALSE; }
PGDIOBJ NTAPI GDIOBJ_LockObject(HGDIOBJ hobj, UCHAR objt) { return hobj; }
PGDIOBJ NTAPI GDIOBJ_LockObjectAnyOwner(HGDIOBJ hobj, UCHAR objt) { return hobj; }
VOID NTAPI GDIOBJ_vUnlockObject(POBJ pobj) { }
VOID NTAPI PDEVOBJ_vRelease(PPDEVOBJ ppdev) { --ppdev->cPdevRefs; }
VOID NTAPI EngAcquireSemaphore(HSEMAPHORE hsem) { }
VOID NTAPI EngReleaseSemaphore(HSEMAPHORE hsem);
LONG NTAPI GreSynchronizeRedirectionBitmaps(PMDEVOBJ pmdev, UINT64 *puiFenceId) { return SyncResult; }

static BUFFER *Take(BOOL Device)
{
    ULONG Index;

    BuffersMade++;
    for (Index = 0; Index < BUFFERS; Index++)
    {
        if (Buffers[Index].Used)
            continue;
        RtlZeroMemory(&Buffers[Index], sizeof(Buffers[Index]));
        Buffers[Index].Used = TRUE;
        Buffers[Index].Device = Device;
        Buffers[Index].Surface.SurfObj.pvScan0 = Buffers[Index].Pixels;
        Buffers[Index].Surface.SurfObj.pvBits = Buffers[Index].Pixels;
        Buffers[Index].Surface.SurfObj.lDelta = CX * sizeof(ULONG);
        Buffers[Index].Surface.SurfObj.cjBits = sizeof(Buffers[Index].Pixels);
        return &Buffers[Index];
    }
    HostFail("out of buffers");
}

static BUFFER *BufferOfPixels(PVOID Pixels) { return CONTAINING_RECORD(Pixels, BUFFER, Pixels); }

PGDIOBJ NTAPI GDIOBJ_ShareLockObj(HGDIOBJ hobj, DWORD ObjectType) { return hobj; }
VOID NTAPI GDIOBJ_vDereferenceObject(POBJ pobj) { }

BOOL APIENTRY EngDeleteSurface(HSURF hsurf)
{
    BUFFER *Buffer = (BUFFER *)hsurf;

    HOST_CHECK(Buffer->Used);
    Buffer->Used = FALSE;
    RtlFillMemory(Buffer->Pixels, sizeof(Buffer->Pixels), 0xDD);
    return TRUE;
}

NTSTATUS NTAPI ZwCreateSection(PHANDLE SectionHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                               PLARGE_INTEGER MaximumSize, ULONG Protection, ULONG Attributes, HANDLE FileHandle)
{
    if (RefuseBuffers)
        return STATUS_NO_MEMORY;
    *SectionHandle = Take(FALSE);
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
    *MappedBase = ((BUFFER *)SectionObject)->Pixels;
    return STATUS_SUCCESS;
}

HBITMAP NTAPI GreCreateBitmapEx(ULONG nWidth, ULONG nHeight, ULONG cjWidthBytes, ULONG iFormat, USHORT fjBitmap,
                                ULONG cjSizeImage, PVOID pvBits, FLONG flags)
{
    return (HBITMAP)BufferOfPixels(pvBits);
}

BOOL NTAPI GreSetBitmapOwner(HBITMAP hbmp, ULONG ulOwner) { return TRUE; }

static HBITMAP APIENTRY CreateShared(DHPDEV dhpdev, SIZEL sizl, ULONG iFormat, DWORD Flags, DHSURF dhsurfGroup,
                                     DWORD DxFormat, DWORD SubresourceIndex, HANDLE *phSharedSurface)
{
    if (RefuseBuffers)
        return NULL;
    *phSharedSurface = UlongToHandle(SHARE);
    return (HBITMAP)Take(TRUE);
}

BOOL APIENTRY IntEngBitBlt(SURFOBJ *psoTrg, SURFOBJ *psoSrc, SURFOBJ *psoMask, CLIPOBJ *pco, XLATEOBJ *pxlo, RECTL *prclTrg,
                           POINTL *pptlSrc, POINTL *pptlMask, BRUSHOBJ *pbo, POINTL *pptlBrush, ROP4 Rop4)
{
    LONG x, y;

    HOST_CHECK(Rop4 == ROP4_SRCCOPY && prclTrg->right <= CX && prclTrg->bottom <= CY);
    HOST_CHECK(BufferOfPixels(psoSrc->pvScan0)->Used && BufferOfPixels(psoTrg->pvScan0)->Used);
    HOST_CHECK(prclTrg->left == pptlSrc->x && prclTrg->top == pptlSrc->y);
    if (RefuseCopies)
        return FALSE;
    for (y = prclTrg->top; y < prclTrg->bottom; y++)
    {
        for (x = prclTrg->left; x < prclTrg->right; x++)
            ((PULONG)psoTrg->pvScan0)[y * CX + x] = ((PULONG)psoSrc->pvScan0)[y * CX + x];
    }
    return TRUE;
}

static ULONG Different(PSURFACE Surface, ULONG Color)
{
    ULONG Index, Count = 0;
    PULONG Pixels;

    if (Surface == NULL)
        return PIXELS;
    Pixels = Surface->SurfObj.pvScan0;
    for (Index = 0; Index < PIXELS; Index++)
        Count += Pixels[Index] != Color;
    return Count;
}

static VOID Fill(PSURFACE Surface, ULONG Color)
{
    PULONG Pixels;
    ULONG Index;

    if (Surface == NULL)
        HostFail("no buffer to draw to");
    Pixels = Surface->SurfObj.pvScan0;
    for (Index = 0; Index < PIXELS; Index++)
        Pixels[Index] = Color;
}

/* A program draws with a DC that it got before the change; it needs the lock of the display, not the one of the windows */
static VOID Draw(ULONG Color)
{
    const RECTL All = {0, 0, CX, CY};

    HOST_CHECK(HeldSurface != NULL);
    Fill(HeldSurface, Color);
    IntCompositionDamageBacking(HeldSurface, &All);
}

VOID NTAPI EngReleaseSemaphore(HSEMAPHORE hsem)
{
    if (DrawAfterUnlock != 0 && --DrawAfterUnlock == 0)
        Draw(0x778899);
}

PWND FASTCALL ValidateHwndNoErr(HWND Handle) { return NULL; }

VOID FASTCALL DceRedirectDCs(PWND Wnd)
{
    REDIRECT_ENTRY *Entry;

    if (!HeldDc)
        return;
    if (DrawBeforeReset != 0 && --DrawBeforeReset == 0)
        Draw(0x778899);
    IntCompositionRedirectDC(Wnd, NULL, DCX_WINDOW, NULL, TRUE);
    Entry = IntCompositionFind(Wnd);
    HeldSurface = Entry != NULL ? Entry->Redirect.psurf : NULL;
    HeldDirect = HeldSurface == NULL;
}

/* A DC that draws to the display stays there */
VOID FASTCALL DceResetActiveDCEs(PWND Wnd)
{
    if (!HeldDirect)
        DceRedirectDCs(Wnd);
}

static ULONG UsedBuffers(VOID)
{
    ULONG Index, Count = 0;

    for (Index = 0; Index < BUFFERS; Index++)
        Count += Buffers[Index].Used;
    return Count;
}

static PWND_REDIRECT Open(BOOL Device)
{
    Font.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_FONT_TYPE;
    Screen.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)GDILoObjType_LO_DC_TYPE;
    Screen.dclevel.plfnt = &Font;
    RtlZeroMemory(Buffers, sizeof(Buffers));
    RtlZeroMemory(g_Redirects, sizeof(g_Redirects[0]));
    Display.cPdevRefs = 1;
    Display.dhpdev = (DHPDEV)&Display;
    Display.DriverFunctions.CreateDeviceBitmapEx = CreateShared;
    gpmdev = &Displays.Mdev;
    gpmdev->cDev = 1;
    gpmdev->ppdevGlobal = &Display;
    gpmdev->dev[0].ppdev = &Display;
    Screen.ppdev = &Display;
    Thread.ppi = &Process;
    Window.head.pti = &Thread;
    Window.spwndParent = &Desktop;
    Window.style = WS_POPUP | WS_VISIBLE;
    Window.rcWindow.left = Window.rcClient.left = 100;
    Window.rcWindow.top = Window.rcClient.top = 50;
    Window.rcWindow.right = Window.rcClient.right = 100 + CX;
    Window.rcWindow.bottom = Window.rcClient.bottom = 50 + CY;
    g_Redirects[0].Wnd = g_RedirectWnds[0] = &Window;
    g_RedirectHighWater = 1;
    g_DwmGpuOutputs[0].Window = Device ? (PVOID)&Desktop : NULL;
    gbCompositionEnabled = g_DwmAttached = TRUE;
    g_LostPicturesOwed = FALSE;
    RefuseBuffers = RefuseCopies = HeldDc = HeldDirect = FALSE;
    DrawAfterUnlock = DrawBeforeReset = 0;
    SyncResult = 0;
    HOST_CHECK(IntCompositionEnsureSurface(&Window, &g_Redirects[0].Redirect) != NULL);
    HOST_CHECK((g_Redirects[0].Redirect.BackGlobalShare == SHARE) == Device);
    return &g_Redirects[0].Redirect;
}
