/*
 * PROJECT:     LiberNT Canonical Display Driver (cdd.dll)
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Driver entry point, DDI dispatch table and PDEV lifetime.
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif193@gmail.com>
 */

#include "cdd.h"
#include <wdmsec.h>
#include "../include/w32kcdd.h"

static VOID
RcddDeleteDisplayLocks(
   PRCDD_PDEV ppdev)
{
   while (ppdev->DisplayTileLockCount != 0)
   {
      ULONG Index = --ppdev->DisplayTileLockCount;

      EngDeleteSemaphore(ppdev->DisplayTileLocks[Index]);
      ppdev->DisplayTileLocks[Index] = NULL;
   }
}

static BOOL
RcddInitDisplayLocks(
   PRCDD_PDEV ppdev)
{
   ULONG Index;

   ppdev->DisplayTileWidth = max(ppdev->ScreenWidth >> 3, 1);
   ppdev->DisplayTileHeight = max(ppdev->ScreenHeight >> 3, 1);
   KeInitializeSemaphore(&ppdev->DisplayLockWaitSemaphore, 0, MAXLONG);
   KeInitializeMutex(&ppdev->DisplayLockWaitMutex, 0);

   for (Index = 0; Index < RCDD_DISPLAY_TILE_COUNT; Index++)
   {
      ppdev->DisplayTileLocks[Index] = EngCreateSemaphore();
      if (ppdev->DisplayTileLocks[Index] == NULL)
      {
         RcddDeleteDisplayLocks(ppdev);
         return FALSE;
      }

      ppdev->DisplayTileLockCount++;
   }

   return TRUE;
}

/*
 * The GDI display DDI table. win32k retrieves this from RcddEnableDriver and
 * calls each hook by INDEX_*, so the C symbol names are private (Rcdd*). cdd is
 * a non-accelerated driver: every draw hook punts straight to the GDI engine
 * rasterizer. The hooks exist ONLY to learn which rectangles changed and drive
 * an explicit WDDM dirty-rect present — every primitive that can touch the
 * primary is hooked, so every completed frame has explicit damage.
 */
static const DRVFN gaRcddDriverFunctions[] =
{
   {INDEX_DrvEnablePDEV, (PFN)RcddEnablePDEV},
   {INDEX_DrvCompletePDEV, (PFN)RcddCompletePDEV},
   {INDEX_DrvDisablePDEV, (PFN)RcddDisablePDEV},
   {INDEX_DrvEnableSurface, (PFN)RcddEnableSurface},
   {INDEX_DrvDisableSurface, (PFN)RcddDisableSurface},
   {INDEX_DrvAssertMode, (PFN)RcddAssertMode},
   {INDEX_DrvGetModes, (PFN)RcddGetModes},
   {INDEX_DrvSetPointerShape, (PFN)RcddSetPointerShape},
   {INDEX_DrvMovePointer, (PFN)RcddMovePointer},
   {INDEX_DrvBitBlt, (PFN)RcddBitBlt},
   {INDEX_DrvCopyBits, (PFN)RcddCopyBits},
   {INDEX_DrvSynchronizeSurface, (PFN)RcddSynchronizeSurface},
   {INDEX_DrvTextOut, (PFN)RcddTextOut},
   {INDEX_DrvLineTo, (PFN)RcddLineTo},
   {INDEX_DrvPaint, (PFN)RcddPaint},
   {INDEX_DrvPlgBlt, (PFN)RcddPlgBlt},
   {INDEX_DrvStrokePath, (PFN)RcddStrokePath},
   {INDEX_DrvFillPath, (PFN)RcddFillPath},
   {INDEX_DrvStrokeAndFillPath, (PFN)RcddStrokeAndFillPath},
   {INDEX_DrvStretchBlt, (PFN)RcddStretchBlt},
   {INDEX_DrvStretchBltROP, (PFN)RcddStretchBltROP},
   {INDEX_DrvAlphaBlend, (PFN)RcddAlphaBlend},
   {INDEX_DrvTransparentBlt, (PFN)RcddTransparentBlt},
   {INDEX_DrvGradientFill, (PFN)RcddGradientFill},
   {INDEX_DrvCreateDeviceBitmapEx, (PFN)RcddCreateDeviceBitmapEx},
   {INDEX_DrvDeleteDeviceBitmapEx, (PFN)RcddDeleteDeviceBitmapEx},
   {INDEX_DrvSynchronizeRedirectionBitmaps, (PFN)RcddSynchronizeRedirectionBitmaps},
   {INDEX_DrvAccumulateD3DDirtyRect, (PFN)RcddAccumulateD3DDirtyRect},
   {INDEX_DrvLockDisplayArea, (PFN)RcddLockDisplayArea},
   {INDEX_DrvUnlockDisplayArea, (PFN)RcddUnlockDisplayArea},
   {INDEX_DrvEscape, (PFN)RcddEscape},
};

/*
 * RcddEnableDriver
 *
 * The GDI entry point. win32k's loader gets its address from the request
 * IOCTL_GDI_DISPLAY_DRIVER_ENTRY to \Device\Cdd and calls it to obtain the
 * DDI version and the function table.
 */
BOOL APIENTRY
RcddEnableDriver(
   ULONG iEngineVersion,
   ULONG cj,
   PDRVENABLEDATA pded)
{
   UNREFERENCED_PARAMETER(iEngineVersion);

   if (cj < sizeof(*pded))
      return FALSE;
   RcddDxgkInitialize();
   pded->iDriverVersion = DDI_DRIVER_VERSION_NT5;
   pded->c = RTL_NUMBER_OF(gaRcddDriverFunctions);
   pded->pdrvfn = (DRVFN *)gaRcddDriverFunctions;
   return TRUE;
}

static const GUID GUID_CDD_DRIVER_CLASS = { 0xa57f9624, 0x6c8d, 0x4d54, { 0x9a, 0x7e, 0x42, 0x54, 0xcc, 0xe9, 0x42, 0xec } };

static DRIVER_DISPATCH RcddDispatchOpenClose;
static DRIVER_DISPATCH RcddDispatchInternalControl;

static NTSTATUS NTAPI
RcddDispatchOpenClose(
   PDEVICE_OBJECT DeviceObject,
   PIRP Irp)
{
   UNREFERENCED_PARAMETER(DeviceObject);

   Irp->IoStatus.Status = STATUS_SUCCESS;
   Irp->IoStatus.Information = 0;
   IoCompleteRequest(Irp, IO_NO_INCREMENT);
   return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
RcddDispatchInternalControl(
   PDEVICE_OBJECT DeviceObject,
   PIRP Irp)
{
   PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
   NTSTATUS Status;

   UNREFERENCED_PARAMETER(DeviceObject);
   ASSERT(Stack->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL);

   Irp->IoStatus.Information = 0;
   if (Stack->Parameters.DeviceIoControl.IoControlCode != IOCTL_GDI_DISPLAY_DRIVER_ENTRY ||
       Irp->RequestorMode != KernelMode)
   {
      Status = STATUS_INVALID_DEVICE_REQUEST;
   }
   else if (Irp->UserBuffer == NULL ||
            Stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(PFN_DrvEnableDriver))
   {
      Status = STATUS_BUFFER_TOO_SMALL;
   }
   else
   {
      *(PFN_DrvEnableDriver *)Irp->UserBuffer = RcddEnableDriver;
      Irp->IoStatus.Information = sizeof(PFN_DrvEnableDriver);
      Status = STATUS_SUCCESS;
   }

   Irp->IoStatus.Status = Status;
   IoCompleteRequest(Irp, IO_NO_INCREMENT);
   return Status;
}

/*
 * DriverEntry
 *
 * The window manager loads cdd as a demand-start driver, once for every
 * session, and asks its device for the GDI entry point.
 */
NTSTATUS NTAPI
DriverEntry(
   PDRIVER_OBJECT DriverObject,
   PUNICODE_STRING RegistryPath)
{
   UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Cdd");
   PDEVICE_OBJECT DeviceObject;
   NTSTATUS Status;

   PAGED_CODE();
   UNREFERENCED_PARAMETER(RegistryPath);
   ASSERT(DriverObject != NULL);

   DriverObject->MajorFunction[IRP_MJ_CREATE] = RcddDispatchOpenClose;
   DriverObject->MajorFunction[IRP_MJ_CLOSE] = RcddDispatchOpenClose;
   DriverObject->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = RcddDispatchInternalControl;

   RcddDxgkInitialize();
   Status = IoCreateDeviceSecure(DriverObject, 0, &Name, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE,
                                 &SDDL_DEVOBJ_KERNEL_ONLY, &GUID_CDD_DRIVER_CLASS, &DeviceObject);
   if (!NT_SUCCESS(Status))
      return Status;

   DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
   return STATUS_SUCCESS;
}

/*
 * RcddEnablePDEV
 *
 * Returns a description of the physical device's characteristics to GDI. The
 * mode (width/height/bpp, GDIINFO/DEVINFO) is queried from the WDDM display
 * device behind \Device\VideoN (dxgkrnl).
 */
DHPDEV APIENTRY
RcddEnablePDEV(
   IN DEVMODEW *pdm,
   IN LPWSTR pwszLogAddress,
   IN ULONG cPat,
   OUT HSURF *phsurfPatterns,
   IN ULONG cjCaps,
   OUT ULONG *pdevcaps,
   IN ULONG cjDevInfo,
   OUT DEVINFO *pdi,
   IN HDEV hdev,
   IN LPWSTR pwszDeviceName,
   IN HANDLE hDriver)
{
   PRCDD_PDEV ppdev;
   GDIINFO GdiInfo;
   DEVINFO DevInfo;

   UNREFERENCED_PARAMETER(pwszLogAddress);
   UNREFERENCED_PARAMETER(cPat);
   UNREFERENCED_PARAMETER(phsurfPatterns);
   UNREFERENCED_PARAMETER(hdev);
   UNREFERENCED_PARAMETER(pwszDeviceName);

   ppdev = EngAllocMem(FL_ZERO_MEMORY, sizeof(RCDD_PDEV), ALLOC_TAG);
   if (ppdev == NULL)
   {
      return NULL;
   }

   ppdev->hDriver = hDriver;
   ppdev->DxgkAdapter = RcddDxgkGetAdapter(hDriver);
   if (ppdev->DxgkAdapter == NULL && W32kWddmHandOverEngineInterface() != NULL)
   {
      EngFreeMem(ppdev);
      return NULL;
   }
   KeInitializeMutex(&ppdev->PointerMutex, 0);
   KeInitializeMutex(&ppdev->CaptureMutex, 0);

   RtlZeroMemory(&GdiInfo, sizeof(GdiInfo));
   RtlZeroMemory(&DevInfo, sizeof(DevInfo));

   if (!RcddInitScreenInfo(ppdev, pdm, &GdiInfo, &DevInfo))
   {
      EngFreeMem(ppdev);
      return NULL;
   }

   if (!RcddInitDisplayLocks(ppdev))
   {
      RcddDisableHardwarePointer(ppdev);
      EngFreeMem(ppdev);
      return NULL;
   }

   InitializeListHead(&ppdev->RedirectionBitmapList);
   ppdev->RedirectionLock = EngCreateSemaphore();
   if (ppdev->RedirectionLock == NULL)
   {
      RcddDeleteDisplayLocks(ppdev);
      RcddDisableHardwarePointer(ppdev);
      EngFreeMem(ppdev);
      return NULL;
   }

   if (!RcddInitDefaultPalette(ppdev, &DevInfo))
   {
      EngDeleteSemaphore(ppdev->RedirectionLock);
      ppdev->RedirectionLock = NULL;
      RcddDeleteDisplayLocks(ppdev);
      RcddDisableHardwarePointer(ppdev);
      EngFreeMem(ppdev);
      return NULL;
   }

   RtlCopyMemory(pdi, &DevInfo, min(cjDevInfo, sizeof(DevInfo)));
   RtlCopyMemory(pdevcaps, &GdiInfo, min(cjCaps, sizeof(GdiInfo)));

   return (DHPDEV)ppdev;
}

/*
 * RcddCompletePDEV
 *
 * Stores the GDI handle (hdev) of the physical device in the PDEV. The driver
 * retains this handle for use when calling GDI services.
 */
VOID APIENTRY
RcddCompletePDEV(
   IN DHPDEV dhpdev,
   IN HDEV hdev)
{
   ((PRCDD_PDEV)dhpdev)->hDevEng = hdev;
}

/*
 * RcddDisablePDEV
 *
 * Releases the resources allocated in RcddEnablePDEV. If a surface has been
 * enabled RcddDisableSurface will already have been called.
 */
VOID APIENTRY
RcddDisablePDEV(
   IN DHPDEV dhpdev)
{
   PRCDD_PDEV ppdev = (PRCDD_PDEV)dhpdev;

   if (ppdev->DefaultPalette)
   {
      EngDeletePalette(ppdev->DefaultPalette);
   }

   RcddDisableHardwarePointer(ppdev);
   RcddDeleteDisplayLocks(ppdev);
   if (ppdev->RedirectionLock != NULL)
   {
      EngAcquireSemaphore(ppdev->RedirectionLock);
      if (ppdev->RedirectionBitmapCount != 0)
      {
         ppdev->RedirectionPdevRetired = TRUE;
         EngReleaseSemaphore(ppdev->RedirectionLock);
         return;
      }
      EngReleaseSemaphore(ppdev->RedirectionLock);
      EngDeleteSemaphore(ppdev->RedirectionLock);
      ppdev->RedirectionLock = NULL;
   }

   EngFreeMem(dhpdev);
}
