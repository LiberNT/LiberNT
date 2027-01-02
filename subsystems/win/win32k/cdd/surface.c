/*
 * PROJECT:     LiberNT Canonical Display Driver (cdd.dll)
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The primary surface over the scan-out of the display device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "cdd.h"

#define RCDD_SURFACE_HOOKS (HOOK_BITBLT | HOOK_COPYBITS | HOOK_SYNCHRONIZE | \
                            HOOK_TEXTOUT | HOOK_LINETO | HOOK_PAINT | HOOK_PLGBLT | \
                            HOOK_STROKEPATH | \
                            HOOK_FILLPATH | HOOK_STROKEANDFILLPATH | HOOK_STRETCHBLT | \
                            HOOK_STRETCHBLTROP | HOOK_ALPHABLEND | HOOK_TRANSPARENTBLT | \
                            HOOK_GRADIENTFILL)

/* The display device counts its mappings: every successful map is unmapped once */
static BOOL
RcddMapScanout(
   HANDLE Driver,
   VIDEO_MEMORY_INFORMATION *Scanout)
{
   VIDEO_MEMORY Request;
   DWORD Returned = 0;

   RtlZeroMemory(Scanout, sizeof(*Scanout));
   Request.RequestedVirtualAddress = NULL;
   return EngDeviceIoControl(Driver, IOCTL_VIDEO_MAP_VIDEO_MEMORY, &Request, sizeof(Request), Scanout,
                             sizeof(*Scanout), &Returned) == 0 &&
          Returned >= sizeof(*Scanout) &&
          Scanout->FrameBufferBase != NULL;
}

static VOID
RcddUnmapScanout(
   HANDLE Driver,
   PVOID Base)
{
   VIDEO_MEMORY Request;
   DWORD Returned;

   ASSERT(Base != NULL);
   Request.RequestedVirtualAddress = Base;
   EngDeviceIoControl(Driver, IOCTL_VIDEO_UNMAP_VIDEO_MEMORY, &Request, sizeof(Request), NULL, 0, &Returned);
}

static BOOL
RcddScanoutHoldsPrimary(
   const RCDD_PDEV *Pdev,
   const VIDEO_MEMORY_INFORMATION *Scanout)
{
   return Pdev->ScreenDelta >= (ULONGLONG)Pdev->ScreenWidth * 4 &&
          (ULONGLONG)Pdev->ScreenDelta * Pdev->ScreenHeight <= Scanout->FrameBufferLength;
}

/* The device may commit another stride than its list gave; another size than the PDEV's cannot be drawn */
static BOOL
RcddAdoptCommittedStride(
   PRCDD_PDEV Pdev)
{
   VIDEO_MODE_INFORMATION Committed;
   DWORD Returned = 0;

   RtlZeroMemory(&Committed, sizeof(Committed));
   if (EngDeviceIoControl(Pdev->hDriver, IOCTL_VIDEO_QUERY_CURRENT_MODE, NULL, 0, &Committed, sizeof(Committed),
                          &Returned) != 0)
   {
      return TRUE;
   }
   if (Returned < sizeof(Committed) ||
       Committed.VisScreenWidth != Pdev->ScreenWidth ||
       Committed.VisScreenHeight != Pdev->ScreenHeight)
   {
      return FALSE;
   }
   if (Committed.ScreenStride != 0)
      Pdev->ScreenDelta = Committed.ScreenStride;
   return TRUE;
}

/* GDI draws straight into the scan-out; the hooks only tell the driver which parts changed */
static HSURF
RcddCreatePrimary(
   PRCDD_PDEV Pdev)
{
   HSURF Surface;
   SIZEL Size;

   ASSERT(Pdev->ScreenPtr != NULL);
   ASSERT(Pdev->BitsPerPixel == 32);
   ASSERT(Pdev->hSurfEng == NULL);

   Size.cx = Pdev->ScreenWidth;
   Size.cy = Pdev->ScreenHeight;
   Surface = (HSURF)EngCreateBitmap(Size, Pdev->ScreenDelta, BMF_32BPP, BMF_TOPDOWN, Pdev->ScreenPtr);
   if (Surface == NULL)
      return NULL;
   if (!EngAssociateSurface(Surface, Pdev->hDevEng, RCDD_SURFACE_HOOKS))
   {
      EngDeleteSurface(Surface);
      return NULL;
   }
   return Surface;
}

static HSURF
RcddEnableHandOverSurface(
   PRCDD_PDEV Pdev)
{
   HSURF Surface;

   if (!RcddDxgkEnableSource(Pdev))
      return NULL;
   Surface = Pdev->ScreenPtr != NULL ? RcddCreatePrimary(Pdev) : NULL;
   if (Surface == NULL)
      RcddDxgkDisableSource(Pdev);
   return Surface;
}

static HSURF
RcddEnableBridgeSurface(
   PRCDD_PDEV Pdev)
{
   VIDEO_MEMORY_INFORMATION Scanout;
   HSURF Surface = NULL;

   if (!RcddSetMode(Pdev) || !RcddMapScanout(Pdev->hDriver, &Scanout))
      return NULL;

   Pdev->ScreenPtr = Scanout.FrameBufferBase;
   if (RcddAdoptCommittedStride(Pdev) && RcddScanoutHoldsPrimary(Pdev, &Scanout))
      Surface = RcddCreatePrimary(Pdev);
   if (Surface == NULL)
   {
      RcddUnmapScanout(Pdev->hDriver, Pdev->ScreenPtr);
      Pdev->ScreenPtr = NULL;
   }
   return Surface;
}

HSURF APIENTRY
RcddEnableSurface(
   IN DHPDEV dhpdev)
{
   PRCDD_PDEV Pdev = (PRCDD_PDEV)dhpdev;
   HSURF Surface;

   ASSERT(Pdev != NULL);
   ASSERT(Pdev->hSurfEng == NULL);
   ASSERT(Pdev->ScreenPtr == NULL);

   if (Pdev->BitsPerPixel != 32)
      return NULL;
   Surface = Pdev->DxgkAdapter != NULL ? RcddEnableHandOverSurface(Pdev) : RcddEnableBridgeSurface(Pdev);
   Pdev->hSurfEng = Surface;
   return Surface;
}

VOID APIENTRY
RcddDisableSurface(
   IN DHPDEV dhpdev)
{
   PRCDD_PDEV Pdev = (PRCDD_PDEV)dhpdev;

   ASSERT(Pdev != NULL);

   KeWaitForSingleObject(&Pdev->CaptureMutex, Executive, KernelMode, FALSE, NULL);
   Pdev->ScreenMirrorValid = FALSE;
   Pdev->ScreenMirrorProbed = FALSE;
   if (Pdev->CaptureSurface != NULL)
   {
      EngUnlockSurface(Pdev->CaptureSurface);
      Pdev->CaptureSurface = NULL;
   }
   if (Pdev->CaptureBitmap != NULL)
   {
      EngDeleteSurface(Pdev->CaptureBitmap);
      Pdev->CaptureBitmap = NULL;
   }
   KeReleaseMutex(&Pdev->CaptureMutex, FALSE);

   if (Pdev->hSurfEng != NULL)
   {
      EngDeleteSurface(Pdev->hSurfEng);
      Pdev->hSurfEng = NULL;
   }

   if (Pdev->DxgkAdapter != NULL)
   {
      RcddDxgkDisableSource(Pdev);
      return;
   }
   if (Pdev->ScreenPtr != NULL)
   {
      RcddUnmapScanout(Pdev->hDriver, Pdev->ScreenPtr);
      Pdev->ScreenPtr = NULL;
   }
}

/* A mode set may move the scan-out: the primary follows it with its pixels, else it stays where it is */
VOID
RcddRemapSurface(
   IN PRCDD_PDEV ppdev)
{
   VIDEO_MEMORY_INFORMATION Scanout;
   PVOID Previous = ppdev->ScreenPtr;

   if (ppdev->DxgkAdapter != NULL || ppdev->hSurfEng == NULL || Previous == NULL)
      return;
   if (!RcddMapScanout(ppdev->hDriver, &Scanout))
      return;

   if (Scanout.FrameBufferBase == Previous || !RcddScanoutHoldsPrimary(ppdev, &Scanout))
   {
      RcddUnmapScanout(ppdev->hDriver, Scanout.FrameBufferBase);
      return;
   }
   RtlCopyMemory(Scanout.FrameBufferBase, Previous, (SIZE_T)ppdev->ScreenDelta * ppdev->ScreenHeight);
   if (!EngModifySurface(ppdev->hSurfEng, ppdev->hDevEng, RCDD_SURFACE_HOOKS, 0, NULL, Scanout.FrameBufferBase,
                         (LONG)ppdev->ScreenDelta, NULL))
   {
      RcddUnmapScanout(ppdev->hDriver, Scanout.FrameBufferBase);
      return;
   }
   ppdev->ScreenPtr = Scanout.FrameBufferBase;
   RcddUnmapScanout(ppdev->hDriver, Previous);
}
