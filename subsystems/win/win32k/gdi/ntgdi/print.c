/*
 * PROJECT:         ReactOS win32 kernel mode subsystem
 * LICENSE:         GPL - See COPYING in the top level directory
 * FILE:            win32ss/gdi/ntgdi/print.c
 * PURPOSE:         Print functions
 * PROGRAMMER:
 */

#include <win32k.h>
#include <libernt/dwmframe.h>

#define NDEBUG
#include <debug.h>

static
PPDEVOBJ
IntPrinterBeginCall(
    _In_ HDC hdc,
    _Out_ PSURFACE *ppsurf)
{
    PDC pdc;
    PPDEVOBJ ppdev;
    PSURFACE psurf;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    *ppsurf = NULL;

    pdc = DC_LockDc(hdc);
    if (!pdc)
    {
        EngSetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }

    ppdev = pdc->ppdev;
    psurf = pdc->dclevel.pSurface;
    if (!ppdev || !(ppdev->flFlags & PDEV_PRINTER) || pdc->dctype != DCTYPE_DIRECT || !psurf)
    {
        DC_UnlockDc(pdc);
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    ASSERT(psurf == ppdev->pSurface);
    PDEVOBJ_vReference(ppdev);
    SURFACE_ShareLockByPointer(psurf);
    DC_UnlockDc(pdc);

    *ppsurf = psurf;
    return ppdev;
}

static
VOID
IntPrinterEndCall(
    _In_ PPDEVOBJ ppdev,
    _In_ PSURFACE psurf)
{
    SURFACE_ShareUnlockSurface(psurf);
    PDEVOBJ_vRelease(ppdev);
}

static
INT
IntPrinterEndDoc(
    _In_ HDC hdc,
    _In_ FLONG fl)
{
    PPDEVOBJ ppdev;
    PSURFACE psurf;
    BOOL bRet = TRUE;

    ppdev = IntPrinterBeginCall(hdc, &psurf);
    if (!ppdev)
        return 0;

    if (ppdev->pfn.EndDoc)
        bRet = ppdev->pfn.EndDoc(&psurf->SurfObj, fl);

    IntPrinterEndCall(ppdev, psurf);
    return bRet;
}

INT
APIENTRY
NtGdiAbortDoc(HDC  hDC)
{
    return IntPrinterEndDoc(hDC, ED_ABORTDOC);
}

INT
APIENTRY
NtGdiEndDoc(HDC  hDC)
{
    return IntPrinterEndDoc(hDC, 0);
}

INT
APIENTRY
NtGdiEndPage(HDC  hDC)
{
    PPDEVOBJ ppdev;
    PSURFACE psurf;
    BOOL bRet = TRUE;

    ppdev = IntPrinterBeginCall(hDC, &psurf);
    if (!ppdev)
        return 0;

    if (ppdev->pfn.SendPage)
        bRet = ppdev->pfn.SendPage(&psurf->SurfObj);

    IntPrinterEndCall(ppdev, psurf);
    return bRet;
}

INT
FASTCALL
IntGdiEscape(PDC    dc,
             INT    Escape,
             INT    InSize,
             LPCSTR InData,
             LPVOID OutData)
{
  if (Escape == QUERYESCSUPPORT)
    return FALSE;

  UNIMPLEMENTED;
  return SP_ERROR;
}

INT
APIENTRY
NtGdiEscape(HDC  hDC,
            INT  Escape,
            INT  InSize,
            LPCSTR  InData,
            LPVOID  OutData)
{
  PDC dc;
  INT ret;

  dc = DC_LockDc(hDC);
  if (dc == NULL)
  {
    EngSetLastError(ERROR_INVALID_HANDLE);
    return SP_ERROR;
  }

  /* TODO: FIXME: Don't pass umode buffer to an Int function */
  ret = IntGdiEscape(dc, Escape, InSize, InData, OutData);

  DC_UnlockDc( dc );
  return ret;
}

INT
APIENTRY
NtGdiExtEscape(
   HDC    hDC,
   IN OPTIONAL PWCHAR pDriver,
   IN INT nDriver,
   INT    Escape,
   INT    InSize,
   OPTIONAL LPSTR UnsafeInData,
   INT    OutSize,
   OPTIONAL LPSTR  UnsafeOutData)
{
   LPVOID   SafeInData = NULL;
   LPVOID   SafeOutData = NULL;
   NTSTATUS Status = STATUS_SUCCESS;
   INT      Result = -1;
   PPDEVOBJ ppdev;
   PSURFACE psurf, psurfDevice;

   /* These escapes mutate compositor/display ownership state and are an
    * internal win32k -> CDD channel. Letting an arbitrary ExtEscape caller
    * issue them can hide the cursor, suppress scan-out, or replace DWM's
    * vblank event. The compositor invokes the driver directly in
    * composition.c, so no legitimate user-mode caller needs this path. */
   if (Escape == CDD_ESCAPE_SUPPRESS_CURSOR ||
       Escape == CDD_ESCAPE_MIRROR_DROP ||
       Escape == CDD_ESCAPE_PRESENT_SOURCE)
   {
      EngSetLastError(ERROR_ACCESS_DENIED);
      return 0;
   }

   if (Escape == DWM_ESCAPE_MIRROR_FRAME &&
       (!IntCompositionIsAttachedProcess() || hDC == NULL || pDriver != NULL))
   {
      EngSetLastError(ERROR_ACCESS_DENIED);
      return 0;
   }

   if (Escape == DWM_ESCAPE_PRESENT_BITMAP &&
       (!IntCompositionIsAttachedProcess() || hDC == NULL || pDriver != NULL ||
        InSize != sizeof(DWM_PRESENT_BITMAP) || OutSize != 0))
   {
      EngSetLastError(ERROR_ACCESS_DENIED);
      return 0;
   }

   /* Validate input parameters */
   if ((InSize < 0) || (OutSize < 0) || (UnsafeInData == NULL && InSize != 0))
   {
      EngSetLastError(ERROR_INVALID_PARAMETER);
      return -1;
   }

   if (hDC == NULL)
   {
      if (pDriver)
      {
         /* FIXME : Get the pdev from its name */
         UNIMPLEMENTED;
         return -1;
      }

      ppdev = EngpGetPDEV(NULL);
      if (!ppdev)
      {
         EngSetLastError(ERROR_BAD_DEVICE);
         return -1;
      }

      /* We're using the primary surface of the pdev. Lock it */
      EngAcquireSemaphore(ppdev->hsemDevLock);

      psurf = ppdev->pSurface;
      if (!psurf)
      {
         EngReleaseSemaphore(ppdev->hsemDevLock);
         PDEVOBJ_vRelease(ppdev);
         return 0;
      }
      SURFACE_ShareLockByPointer(psurf);
   }
   else
   {
      PDC pDC = DC_LockDc(hDC);
      if (pDC == NULL)
      {
         EngSetLastError(ERROR_INVALID_HANDLE);
         return -1;
      }

      /* Get the PDEV from the DC */
      ppdev = pDC->ppdev;
      PDEVOBJ_vReference(ppdev);

      EngAcquireSemaphore(ppdev->hsemDevLock);

      /* Check if we have a surface */
      psurf = pDC->dclevel.pSurface;
      /* A display DC that has not drawn since a mode switch still holds the surface of the old mode */
      if (pDC->dctype == DCTYPE_DIRECT && !(pDC->fs & DC_REDIRECTION))
         psurf = ppdev->pSurface;
      if (!psurf)
      {
         EngReleaseSemaphore(ppdev->hsemDevLock);
         PDEVOBJ_vRelease(ppdev);
         DC_UnlockDc(pDC);
         return 0;
      }
      SURFACE_ShareLockByPointer(psurf);

      /* We're done with the DC */
      DC_UnlockDc(pDC);
   }

   /* See if we actually have a driver function to call */
   if (ppdev->DriverFunctions.Escape == NULL)
   {
      Result = 0;
      goto Exit;
   }

   if (InSize)
   {
      SafeInData = ExAllocatePoolWithTag(PagedPool, InSize, GDITAG_TEMP);
      if (SafeInData == NULL)
      {
         EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
         goto Exit;
      }
      _SEH2_TRY
      {
         ProbeForRead(UnsafeInData, InSize, 1);
         RtlCopyMemory(SafeInData, UnsafeInData, InSize);
      }
      _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
      {
         Status = _SEH2_GetExceptionCode();
         SetLastNtError(Status);
         _SEH2_YIELD(goto Exit);
      }
      _SEH2_END;
   }

   if (OutSize)
   {
      if (UnsafeOutData != NULL)
      {
         _SEH2_TRY
         {
            ProbeForWrite(UnsafeOutData, OutSize, 1);
         }
         _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
         {
            Status = _SEH2_GetExceptionCode();
            SetLastNtError(Status);
            _SEH2_YIELD(goto Exit);
         }
         _SEH2_END;
      }

      SafeOutData = ExAllocatePoolZero(PagedPool, OutSize, GDITAG_TEMP);
      if (SafeOutData == NULL)
      {
         EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
         goto Exit;
      }
   }

   if (Escape == DWM_ESCAPE_PRESENT_BITMAP)
   {
      const DWM_PRESENT_BITMAP *Request = SafeInData;
      PSURFACE Source = SURFACE_ShareLockSurface((HBITMAP)Request->Bitmap);
      CDD_PRESENT_SOURCE Input;

      Result = 0;
      if (Source == NULL)
         goto Exit;
      /* No software cursor exclusion or format conversion is bypassed. */
      if (Source != psurf && Source->SurfObj.iType == STYPE_BITMAP &&
          Source->SurfObj.iBitmapFormat == BMF_32BPP &&
          Source->SurfObj.pvScan0 != NULL && Source->SurfObj.lDelta > 0 &&
          Source->SurfObj.sizlBitmap.cy > 0 &&
          (ULONGLONG)Source->SurfObj.lDelta * Source->SurfObj.sizlBitmap.cy <=
              Source->SurfObj.cjBits &&
          psurf == ppdev->pSurface &&
          (ppdev->flFlags & PDEV_HARDWARE_POINTER) &&
          !(ppdev->flFlags & (PDEV_SOFTWARE_POINTER | PDEV_DISABLED)) &&
          !(ppdev->devinfo.flGraphicsCaps & GCAPS_PANNING))
      {
         Input.Bits = (ULONG_PTR)Source->SurfObj.pvScan0;
         Input.Width = Source->SurfObj.sizlBitmap.cx;
         Input.Height = Source->SurfObj.sizlBitmap.cy;
         Input.Pitch = Source->SurfObj.lDelta;
         Input.Rect = Request->Rect;
         Input.MoveCount = min(Request->MoveCount, DWM_PRESENT_MAX_MOVES);
         RtlCopyMemory(Input.Moves, Request->Moves, Input.MoveCount * sizeof(Input.Moves[0]));
         Result = ppdev->DriverFunctions.Escape(&psurf->SurfObj,
                     CDD_ESCAPE_PRESENT_SOURCE, sizeof(Input), &Input, 0, NULL);
      }
      SURFACE_ShareUnlockSurface(Source);
      goto Exit;
   }

   /* The bitmap of a memory DC or of a composed window is not the driver's, so the driver gets its own surface */
   psurfDevice = psurf->SurfObj.dhpdev == ppdev->dhpdev ? psurf : ppdev->pSurface;
   if (psurfDevice == NULL)
   {
      Result = 0;
      goto Exit;
   }
   ASSERT(psurfDevice->SurfObj.dhpdev == ppdev->dhpdev);

   /* A compositor that detached since the check above has had its copy dropped under this lock */
   if (Escape == DWM_ESCAPE_MIRROR_FRAME && !IntCompositionIsAttachedProcess())
   {
      EngSetLastError(ERROR_ACCESS_DENIED);
      Result = 0;
      goto Exit;
   }

   /* Finally call the driver */
   Result = ppdev->DriverFunctions.Escape(
         &psurfDevice->SurfObj,
         Escape,
         InSize,
         SafeInData,
         OutSize,
         SafeOutData);
   if (Escape == DWM_ESCAPE_MIRROR_FRAME && Result > 0)
   {
      ASSERT(SafeInData != NULL && (ULONG)InSize >= sizeof(DWM_MIRROR_FRAME));
      IntCompositionScreenReadServed(((const DWM_MIRROR_FRAME *)SafeInData)->ReadRequest);
   }

   if (OutSize != 0 && UnsafeOutData != NULL && SafeOutData != NULL)
   {
      _SEH2_TRY
      {
         RtlCopyMemory(UnsafeOutData, SafeOutData, OutSize);
      }
      _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
      {
         Status = _SEH2_GetExceptionCode();
         SetLastNtError(Status);
         Result = -1;
      }
      _SEH2_END;
   }

Exit:
   SURFACE_ShareUnlockSurface(psurf);
   EngReleaseSemaphore(ppdev->hsemDevLock);
   PDEVOBJ_vRelease(ppdev);

   if (SafeInData != NULL)
   {
      ExFreePoolWithTag(SafeInData, GDITAG_TEMP);
   }

   if (SafeOutData != NULL)
   {
      ExFreePoolWithTag(SafeOutData, GDITAG_TEMP);
   }

   return Result;
}

INT
APIENTRY
NtGdiStartDoc(
    IN HDC hdc,
    IN DOCINFOW *pdi,
    OUT BOOL *pbBanding,
    IN INT iJob)
{
    WCHAR awcDocName[MAX_PATH];
    PCWSTR pwszUserDocName = NULL;
    PPDEVOBJ ppdev;
    PSURFACE psurf;
    BOOL bRet = TRUE;
    ULONG i;

    awcDocName[0] = UNICODE_NULL;

    _SEH2_TRY
    {
        ProbeForWrite(pbBanding, sizeof(BOOL), 1);
        if (pdi)
        {
            ProbeForRead(pdi, sizeof(DOCINFOW), 1);
            pwszUserDocName = pdi->lpszDocName;
        }

        if (pwszUserDocName)
        {
            ProbeForRead(pwszUserDocName, (MAX_PATH - 1) * sizeof(WCHAR), sizeof(WCHAR));
            for (i = 0; i < MAX_PATH - 1 && pwszUserDocName[i]; i++)
                awcDocName[i] = pwszUserDocName[i];
            awcDocName[i] = UNICODE_NULL;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        SetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return 0);
    }
    _SEH2_END;

    ppdev = IntPrinterBeginCall(hdc, &psurf);
    if (!ppdev)
        return 0;

    if (ppdev->pfn.StartDoc)
        bRet = ppdev->pfn.StartDoc(&psurf->SurfObj, pwszUserDocName ? awcDocName : NULL, (DWORD)iJob);

    IntPrinterEndCall(ppdev, psurf);

    if (!bRet)
        return 0;

    _SEH2_TRY
    {
        /* TODO: banding through DrvStartBanding/DrvNextBand */
        *pbBanding = FALSE;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        SetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return 0);
    }
    _SEH2_END;

    return 1;
}

INT
APIENTRY
NtGdiStartPage(HDC  hDC)
{
    PPDEVOBJ ppdev;
    PSURFACE psurf;
    BOOL bRet = TRUE;

    ppdev = IntPrinterBeginCall(hDC, &psurf);
    if (!ppdev)
        return 0;

    if (ppdev->pfn.StartPage)
        bRet = ppdev->pfn.StartPage(&psurf->SurfObj);

    IntPrinterEndCall(ppdev, psurf);
    return bRet;
}
/* EOF */
