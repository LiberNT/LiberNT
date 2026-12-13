/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS Win32k subsystem
 * PURPOSE:          Layered window support
 * FILE:             win32ss/user/ntuser/layered.c
 * PROGRAMER:
 */

#include <win32k.h>
DBG_DEFAULT_CHANNEL(UserMisc);


typedef struct _LRD_PROP
{ 
   COLORREF Key;
   BYTE     Alpha;
   BYTE     is_Layered;
   BYTE     PixelAlpha;
   BYTE     UpdateLayered;
   BYTE     InputTransparent;
   BYTE     KeepsContent;
   DWORD    Flags;
   SIZE     Size;
   HBITMAP  hbmPicture;
   HBITMAP  hbmBeneath;
   HWND     hwndPainter;
   BYTE     PainterFound;
} LRD_PROP, *PLRD_PROP;

PWND g_UpdateLayeredDrawWnd = NULL;

static PLRD_PROP
IntGetLayeredProp(PWND pWnd, BOOL Create)
{
   PLRD_PROP pLrdProp = UserGetProp(pWnd, AtomLayer, TRUE);

   if (pLrdProp || !Create)
      return pLrdProp;
   pLrdProp = ExAllocatePoolWithTag(PagedPool, sizeof(LRD_PROP), USERTAG_REDIRECT);
   if (!pLrdProp)
      return NULL;
   RtlZeroMemory(pLrdProp, sizeof(*pLrdProp));
   if (!UserSetProp(pWnd,
                    AtomLayer,
                    (HANDLE)pLrdProp,
                    TRUE))
   {
      ExFreePoolWithTag(pLrdProp, USERTAG_REDIRECT);
      return NULL;
   }
   return pLrdProp;
}

static VOID
IntLayeredFreeBitmap(HBITMAP *phbm)
{
   if (*phbm)
   {
      GreSetObjectOwner(*phbm, GDI_OBJ_HMGR_POWNED);
      GreDeleteObject(*phbm);
      *phbm = NULL;
   }
}

static HDC
IntLayeredOpenBitmap(HDC hdcLike, HBITMAP hbm, HBITMAP *phbmOld)
{
   HDC hdc = NtGdiCreateCompatibleDC(hdcLike);

   if (!hdc)
      return NULL;
   *phbmOld = (HBITMAP)NtGdiSelectBitmap(hdc, hbm);
   if (*phbmOld)
      return hdc;
   IntGdiDeleteDC(hdc, FALSE);
   return NULL;
}

static VOID
IntLayeredCloseBitmap(HDC hdc, HBITMAP hbmOld)
{
   NtGdiSelectBitmap(hdc, hbmOld);
   IntGdiDeleteDC(hdc, FALSE);
}

static HDC
IntLayeredGetDC(PWND pWnd)
{
   HDC hdc;

   ASSERT(UserIsEnteredExclusive());
   ASSERT(g_UpdateLayeredDrawWnd == NULL);
   g_UpdateLayeredDrawWnd = pWnd;
   hdc = UserGetDCEx(pWnd, NULL, DCX_WINDOW | DCX_CACHE);
   if (!hdc)
      g_UpdateLayeredDrawWnd = NULL;
   return hdc;
}

static VOID
IntLayeredReleaseDC(PWND pWnd, HDC hdc)
{
   ASSERT(g_UpdateLayeredDrawWnd == pWnd);
   UserReleaseDC(pWnd, hdc, FALSE);
   g_UpdateLayeredDrawWnd = NULL;
   DceResetActiveDCEs(pWnd);
}

static PLRD_PROP
IntLayeredGetPicture(PWND pWnd)
{
   PLRD_PROP pLrdProp;

   if (!(pWnd->ExStyle & WS_EX_LAYERED) || IntCompositionIsEnabled())
      return NULL;
   pLrdProp = IntGetLayeredProp(pWnd, FALSE);
   return pLrdProp && pLrdProp->UpdateLayered && pLrdProp->hbmPicture ? pLrdProp : NULL;
}

/* Without composition a layered window shows nothing before it gets its attributes or its picture,
   and while a window beneath it paints */
BOOL FASTCALL
IntLayeredHasNoContent(PWND pWnd)
{
   PLRD_PROP pLrdProp;

   if (!(pWnd->ExStyle & WS_EX_LAYERED) || IntCompositionIsEnabled())
      return FALSE;
   pLrdProp = IntGetLayeredProp(pWnd, FALSE);
   return !pLrdProp || pLrdProp->hwndPainter || (!pLrdProp->is_Layered && !pLrdProp->UpdateLayered && !pLrdProp->KeepsContent);
}

VOID FASTCALL
IntLayeredOnStyleChange(PWND pWnd)
{
   PLRD_PROP pLrdProp;

   SetLayeredStatus(pWnd, 0);
   if ((pWnd->ExStyle & WS_EX_LAYERED) && IntIsWindowVisible(pWnd))
   {
      pLrdProp = IntGetLayeredProp(pWnd, TRUE);
      if (pLrdProp)
         pLrdProp->KeepsContent = TRUE;
   }
   DceResetActiveDCEs(pWnd);
}

/* Puts back what the window covers. Call it before the window moves, hides or changes its place in the Z-order */
VOID FASTCALL
IntLayeredLeaveScreen(PWND pWnd)
{
   PLRD_PROP pLrdProp = IntLayeredGetPicture(pWnd);
   HBITMAP hbmOld;
   HDC hdc, hdcBeneath;

   if (!pLrdProp || !pLrdProp->hbmBeneath)
      return;
   hdc = IntLayeredGetDC(pWnd);
   if (hdc)
   {
      hdcBeneath = IntLayeredOpenBitmap(hdc, pLrdProp->hbmBeneath, &hbmOld);
      if (hdcBeneath)
      {
         NtGdiBitBlt(hdc, 0, 0, pLrdProp->Size.cx, pLrdProp->Size.cy, hdcBeneath, 0, 0, SRCCOPY, CLR_INVALID, 0);
         IntLayeredCloseBitmap(hdcBeneath, hbmOld);
      }
      IntLayeredReleaseDC(pWnd, hdc);
   }
   IntLayeredFreeBitmap(&pLrdProp->hbmBeneath);
}

/* TODO: the copy of the screen beneath is only renewed for windows that paint between BeginPaint and EndPaint */
static BOOL
IntLayeredCopyBeneath(PLRD_PROP pLrdProp, HDC hdc)
{
   HBITMAP hbm, hbmOld;
   HDC hdcBeneath;
   BOOL Ret = FALSE;

   hbm = NtGdiCreateCompatibleBitmap(hdc, pLrdProp->Size.cx, pLrdProp->Size.cy);
   if (!hbm)
      return FALSE;
   hdcBeneath = IntLayeredOpenBitmap(hdc, hbm, &hbmOld);
   if (hdcBeneath)
   {
      Ret = NtGdiBitBlt(hdcBeneath, 0, 0, pLrdProp->Size.cx, pLrdProp->Size.cy, hdc, 0, 0, SRCCOPY, CLR_INVALID, 0);
      IntLayeredCloseBitmap(hdcBeneath, hbmOld);
   }
   if (!Ret || !GreSetObjectOwner(hbm, GDI_OBJ_HMGR_PUBLIC))
   {
      GreDeleteObject(hbm);
      return FALSE;
   }
   pLrdProp->hbmBeneath = hbm;
   return TRUE;
}

static BOOL
IntLayeredBlend(PLRD_PROP pLrdProp, HDC hdc, HDC hdcPicture)
{
   BLENDFUNCTION Blend = { AC_SRC_OVER, 0, pLrdProp->Alpha, pLrdProp->PixelAlpha ? AC_SRC_ALPHA : 0 };
   LONG cx = pLrdProp->Size.cx, cy = pLrdProp->Size.cy;

   if (pLrdProp->Flags & ULW_ALPHA)
      return NtGdiAlphaBlend(hdc, 0, 0, cx, cy, hdcPicture, 0, 0, cx, cy, Blend, 0);
   if (pLrdProp->Flags & ULW_COLORKEY)
      return NtGdiTransparentBlt(hdc, 0, 0, cx, cy, hdcPicture, 0, 0, cx, cy, pLrdProp->Key);
   return NtGdiBitBlt(hdc, 0, 0, cx, cy, hdcPicture, 0, 0, SRCCOPY, CLR_INVALID, 0);
}

static BOOL
IntLayeredCompose(PLRD_PROP pLrdProp, HDC hdc, HDC hdcPicture, HDC hdcBeneath)
{
   const DWORD Both = ULW_ALPHA | ULW_COLORKEY;
   LONG cx = pLrdProp->Size.cx, cy = pLrdProp->Size.cy;
   HBITMAP hbmKeyed, hbmOld;
   HDC hdcKeyed;
   BOOL Ret = FALSE;

   if (!NtGdiBitBlt(hdc, 0, 0, cx, cy, hdcBeneath, 0, 0, SRCCOPY, CLR_INVALID, 0))
      return FALSE;
   if ((pLrdProp->Flags & Both) != Both || pLrdProp->PixelAlpha)
      return IntLayeredBlend(pLrdProp, hdc, hdcPicture);

   hbmKeyed = NtGdiCreateCompatibleBitmap(hdcBeneath, cx, cy);
   if (!hbmKeyed)
      return FALSE;
   hdcKeyed = IntLayeredOpenBitmap(hdcBeneath, hbmKeyed, &hbmOld);
   if (hdcKeyed)
   {
      Ret = NtGdiBitBlt(hdcKeyed, 0, 0, cx, cy, hdcBeneath, 0, 0, SRCCOPY, CLR_INVALID, 0) &&
            NtGdiTransparentBlt(hdcKeyed, 0, 0, cx, cy, hdcPicture, 0, 0, cx, cy, pLrdProp->Key) &&
            IntLayeredBlend(pLrdProp, hdc, hdcKeyed);
      IntLayeredCloseBitmap(hdcKeyed, hbmOld);
   }
   GreDeleteObject(hbmKeyed);
   return Ret;
}

BOOL FASTCALL
IntLayeredDraw(PWND pWnd)
{
   PLRD_PROP pLrdProp = IntLayeredGetPicture(pWnd);
   HBITMAP hbmBuffer, hbmOldBuffer, hbmOldPicture, hbmOldBeneath;
   HDC hdc, hdcBuffer = NULL, hdcPicture = NULL, hdcBeneath = NULL;
   BOOL Ret = FALSE;

   if (!pLrdProp || pLrdProp->hwndPainter || !IntIsWindowVisible(pWnd))
      return TRUE;
   hdc = IntLayeredGetDC(pWnd);
   if (!hdc)
      return FALSE;
   hbmBuffer = NtGdiCreateCompatibleBitmap(hdc, pLrdProp->Size.cx, pLrdProp->Size.cy);
   if (hbmBuffer && (pLrdProp->hbmBeneath || IntLayeredCopyBeneath(pLrdProp, hdc)))
   {
      hdcBuffer = IntLayeredOpenBitmap(hdc, hbmBuffer, &hbmOldBuffer);
      hdcPicture = IntLayeredOpenBitmap(hdc, pLrdProp->hbmPicture, &hbmOldPicture);
      hdcBeneath = IntLayeredOpenBitmap(hdc, pLrdProp->hbmBeneath, &hbmOldBeneath);
      if (hdcBuffer && hdcPicture && hdcBeneath &&
          IntLayeredCompose(pLrdProp, hdcBuffer, hdcPicture, hdcBeneath))
      {
         Ret = NtGdiBitBlt(hdc, 0, 0, pLrdProp->Size.cx, pLrdProp->Size.cy, hdcBuffer, 0, 0, SRCCOPY, CLR_INVALID, 0);
      }
   }
   if (hdcBeneath)
      IntLayeredCloseBitmap(hdcBeneath, hbmOldBeneath);
   if (hdcPicture)
      IntLayeredCloseBitmap(hdcPicture, hbmOldPicture);
   if (hdcBuffer)
      IntLayeredCloseBitmap(hdcBuffer, hbmOldBuffer);
   if (hbmBuffer)
      GreDeleteObject(hbmBuffer);
   IntLayeredReleaseDC(pWnd, hdc);
   return Ret;
}

/* The layered windows above what can be seen of a window step aside while it paints, so that it can paint beneath them */
VOID FASTCALL
IntLayeredPaintBegin(PWND pWnd)
{
   PWND Root, Window;
   PLRD_PROP pLrdProp;
   PREGION VisRgn;
   BOOL Found = FALSE;
   RECTL Rect;

   if (IntCompositionIsEnabled())
      return;
   Root = UserGetAncestor(pWnd, GA_ROOT);
   if (!Root || !Root->spwndParent || !IntIsWindowVisible(pWnd))
      return;
   for (Window = Root->spwndParent->spwndChild; Window && Window != Root; Window = Window->spwndNext)
   {
      pLrdProp = IntLayeredGetPicture(Window);
      if (!pLrdProp || pLrdProp->hwndPainter || !IntIsWindowVisible(Window) ||
          !RECTL_bIntersectRect(&Rect, &Window->rcWindow, &pWnd->rcWindow))
      {
         continue;
      }
      pLrdProp->hwndPainter = UserHMGetHandle(pWnd);
      pLrdProp->PainterFound = TRUE;
      Found = TRUE;
   }
   if (!Found)
      return;

   /* None of them clips this region, because a layered window has no content while it has a painter */
   VisRgn = VIS_ComputeVisibleRegion(pWnd, FALSE, FALSE, FALSE);
   for (Window = Root->spwndParent->spwndChild; Window && Window != Root; Window = Window->spwndNext)
   {
      pLrdProp = IntLayeredGetPicture(Window);
      if (!pLrdProp || !pLrdProp->PainterFound)
         continue;
      ASSERT(pLrdProp->hwndPainter == UserHMGetHandle(pWnd));
      pLrdProp->PainterFound = FALSE;
      if (!VisRgn || !REGION_RectInRegion(VisRgn, &Window->rcWindow))
         pLrdProp->hwndPainter = NULL;
   }
   if (VisRgn)
      REGION_Delete(VisRgn);
   for (Window = Root->spwndParent->spwndChild; Window && Window != Root; Window = Window->spwndNext)
   {
      pLrdProp = IntLayeredGetPicture(Window);
      if (!pLrdProp || pLrdProp->hwndPainter != UserHMGetHandle(pWnd))
         continue;
      IntLayeredLeaveScreen(Window);
      DceResetActiveDCEs(Window);
   }
}

VOID FASTCALL
IntLayeredPaintEnd(HWND hWnd)
{
   PWND Desktop = UserGetDesktopWindow(), Window;
   PLRD_PROP pLrdProp;

   for (Window = Desktop ? Desktop->spwndChild : NULL; Window; Window = Window->spwndNext)
   {
      pLrdProp = (Window->ExStyle & WS_EX_LAYERED) ? IntGetLayeredProp(Window, FALSE) : NULL;
      if (!pLrdProp || pLrdProp->hwndPainter != hWnd)
         continue;
      pLrdProp->hwndPainter = NULL;
      DceResetActiveDCEs(Window);
      IntLayeredDraw(Window);
   }
}

/* The picture of a DIB section must not be one too: other processes draw it, and they cannot reach its memory */
static HBITMAP
IntLayeredCreatePictureBitmap(HDC hdcSrc, const SIZE *Size)
{
   PSURFACE psurf, psurfSrc;
   HBITMAP hbm;
   PDC pdc;

   if (Size->cx <= 0 || Size->cy <= 0 || Size->cx > MAXLONG / 32)
      return NULL;
   pdc = DC_LockDc(hdcSrc);
   if (!pdc)
      return NULL;
   psurfSrc = pdc->dclevel.pSurface;
   if (pdc->dctype != DCTYPE_MEMORY || !psurfSrc || !psurfSrc->hSecure)
   {
      DC_UnlockDc(pdc);
      return NtGdiCreateCompatibleBitmap(hdcSrc, Size->cx, Size->cy);
   }
   hbm = GreCreateBitmapEx(Size->cx, Size->cy, 0, psurfSrc->SurfObj.iBitmapFormat, 0, 0, NULL, 0);
   psurf = hbm ? SURFACE_ShareLockSurface(hbm) : NULL;
   if (psurf)
   {
      ASSERT(!psurf->hSecure);
      SURFACE_vSetPalette(psurf, psurfSrc->ppal);
      SURFACE_ShareUnlockSurface(psurf);
   }
   DC_UnlockDc(pdc);
   return hbm;
}

static HBITMAP
IntLayeredCreatePicture(PLRD_PROP pLrdProp, const UPDATELAYEREDWINDOWINFO *info, const SIZE *Size)
{
   RECTL Rect = { 0, 0, Size->cx, Size->cy };
   HBITMAP hbm, hbmOld, hbmOldPrevious;
   HDC hdcPicture, hdcPrevious;
   BOOL Ret = FALSE;

   hbm = IntLayeredCreatePictureBitmap(info->hdcSrc, Size);
   if (!hbm)
      return NULL;
   hdcPicture = IntLayeredOpenBitmap(info->hdcSrc, hbm, &hbmOld);
   if (hdcPicture)
   {
      Ret = TRUE;
      if (info->prcDirty && pLrdProp->hbmPicture &&
          pLrdProp->Size.cx == Size->cx && pLrdProp->Size.cy == Size->cy)
      {
         hdcPrevious = IntLayeredOpenBitmap(info->hdcSrc, pLrdProp->hbmPicture, &hbmOldPrevious);
         Ret = hdcPrevious &&
               NtGdiBitBlt(hdcPicture, 0, 0, Size->cx, Size->cy, hdcPrevious, 0, 0, SRCCOPY, CLR_INVALID, 0);
         if (hdcPrevious)
            IntLayeredCloseBitmap(hdcPrevious, hbmOldPrevious);
         if (!RECTL_bIntersectRect(&Rect, &Rect, info->prcDirty))
            RECTL_vSetEmptyRect(&Rect);
      }
      if (Ret && !RECTL_bIsEmptyRect(&Rect))
         Ret = NtGdiBitBlt(hdcPicture, Rect.left, Rect.top, Rect.right - Rect.left, Rect.bottom - Rect.top,
                           info->hdcSrc, Rect.left + (info->pptSrc ? info->pptSrc->x : 0),
                           Rect.top + (info->pptSrc ? info->pptSrc->y : 0), SRCCOPY, CLR_INVALID, 0);
      IntLayeredCloseBitmap(hdcPicture, hbmOld);
   }
   if (Ret && GreSetObjectOwner(hbm, GDI_OBJ_HMGR_PUBLIC))
      return hbm;
   GreDeleteObject(hbm);
   return NULL;
}

static VOID
IntLayeredFreePicture(PLRD_PROP pLrdProp)
{
   IntLayeredFreeBitmap(&pLrdProp->hbmPicture);
   IntLayeredFreeBitmap(&pLrdProp->hbmBeneath);
}

VOID FASTCALL
IntLayeredOnWindowDestroy(PWND pWnd)
{
   PLRD_PROP pLrdProp = IntGetLayeredProp(pWnd, FALSE);

   if (!pLrdProp)
      return;
   IntLayeredFreePicture(pLrdProp);
   UserRemoveProp(pWnd, AtomLayer, TRUE);
   ExFreePoolWithTag(pLrdProp, USERTAG_REDIRECT);
}

BOOL FASTCALL
IntLayeredIsInputTransparent(PWND pWnd)
{
   PLRD_PROP pLrdProp;

   if (!(pWnd->ExStyle & WS_EX_LAYERED))
      return FALSE;

   pLrdProp = UserGetProp(pWnd, AtomLayer, TRUE);
   return pLrdProp && pLrdProp->InputTransparent;
}

BOOL FASTCALL
GetLayeredStatus(PWND pWnd)
{
   PLRD_PROP pLrdProp = UserGetProp(pWnd, AtomLayer, TRUE);
   if (pLrdProp)
   {
      return pLrdProp->is_Layered;
   }
   return FALSE;
}

BOOL FASTCALL
SetLayeredStatus(PWND pWnd, BYTE set)
{
   PLRD_PROP pLrdProp = IntGetLayeredProp(pWnd, FALSE);
   if (pLrdProp)
   {
      pLrdProp->is_Layered = set;
      if (!set)
      {
         pLrdProp->PixelAlpha = FALSE;
         pLrdProp->UpdateLayered = FALSE;
         pLrdProp->Flags = 0;
         pLrdProp->InputTransparent = FALSE;
         pLrdProp->KeepsContent = FALSE;
         IntLayeredFreePicture(pLrdProp);
      }
      return TRUE;
   }
   return FALSE;
}

/* For the dwm compositor: a layered window's constant alpha / colorkey / flags
 * (LWA_ALPHA / LWA_COLORKEY). Returns FALSE for a non-layered window. */
BOOL FASTCALL
IntCompositionGetLayered(PWND pWnd, BYTE *pAlpha, COLORREF *pKey, DWORD *pFlags)
{
   PLRD_PROP p;
   if (!(pWnd->ExStyle & WS_EX_LAYERED))
      return FALSE;
   p = IntGetLayeredProp(pWnd, FALSE);
   if (!p || (!p->is_Layered && !p->UpdateLayered))
      return FALSE;
   *pAlpha = p->Alpha;
   *pKey = p->Key;
   *pFlags = p->Flags;
   if (p->PixelAlpha)
      *pFlags |= DWM_WINDOW_PREMULTIPLIED_ALPHA;
   return TRUE;
}

BOOL FASTCALL
IntSetLayeredWindowAttributes(PWND pWnd,
                              COLORREF crKey,
                              BYTE bAlpha,
                              DWORD dwFlags)
{
   PLRD_PROP pLrdProp;
   INT was_Layered;
   COLORREF oldKey;
   BYTE oldAlpha;
   BYTE oldPixelAlpha;
   BYTE oldUpdateLayered;
   DWORD oldFlags;

   if (!(pWnd->ExStyle & WS_EX_LAYERED) )
   {
      ERR("Not a Layered Window!\n");
      return FALSE;
   }

   pLrdProp = IntGetLayeredProp(pWnd, TRUE);
   if (!pLrdProp)
   {
      ERR("failed to allocate LRD_PROP\n");
      return FALSE;
   }

   if (pLrdProp)
   {
      was_Layered = pLrdProp->is_Layered;
      oldKey = pLrdProp->Key;
      oldAlpha = pLrdProp->Alpha;
      oldPixelAlpha = pLrdProp->PixelAlpha;
      oldUpdateLayered = pLrdProp->UpdateLayered;
      oldFlags = pLrdProp->Flags;

      pLrdProp->Key = crKey;

      if (dwFlags & LWA_ALPHA)
      {
         pLrdProp->Alpha = bAlpha;
      }
      else
      {
         if (!pLrdProp->is_Layered) pLrdProp->Alpha = 0;
      }

      pLrdProp->Flags = dwFlags;
      pLrdProp->PixelAlpha = FALSE;
      pLrdProp->UpdateLayered = FALSE;
      pLrdProp->is_Layered = 1;
      pLrdProp->InputTransparent = (dwFlags & LWA_ALPHA) && bAlpha == 0;
  
      if (!was_Layered || oldUpdateLayered)
      {
         IntLayeredFreePicture(pLrdProp);
         DceResetActiveDCEs(pWnd);
         co_UserRedrawWindow(pWnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME |
                             (oldUpdateLayered ? RDW_ALLCHILDREN : 0));
      }

      if (!was_Layered || oldKey != pLrdProp->Key ||
          oldAlpha != pLrdProp->Alpha || oldPixelAlpha != pLrdProp->PixelAlpha ||
          oldUpdateLayered != pLrdProp->UpdateLayered || oldFlags != pLrdProp->Flags)
      {
         IntCompositionDamageWindowMetadata(pWnd);
      }
   }
   // FIXME: Now set some bits to the Window DC!!!!
   return TRUE;
}

BOOL FASTCALL
IntIsUpdateLayeredWindow(_In_ PWND pWnd)
{
   PLRD_PROP p;

   if (!(pWnd->ExStyle & WS_EX_LAYERED))
      return FALSE;
   p = IntGetLayeredProp(pWnd, FALSE);
   return p != NULL && p->UpdateLayered;
}

static BOOL
IntSetUpdateLayeredAttributes(PWND pWnd, const UPDATELAYEREDWINDOWINFO *info)
{
   PLRD_PROP pLrdProp = IntGetLayeredProp(pWnd, TRUE);
   DWORD Flags = info->dwFlags & (ULW_COLORKEY | ULW_ALPHA);
   BYTE Alpha = (Flags & ULW_ALPHA) ? info->pblend->SourceConstantAlpha : 255;
   BYTE PixelAlpha = (Flags & ULW_ALPHA) && (info->pblend->AlphaFormat & AC_SRC_ALPHA);
   BOOL Changed;

   if (!pLrdProp)
      return FALSE;
   Changed = !pLrdProp->UpdateLayered || pLrdProp->Key != info->crKey ||
             pLrdProp->Alpha != Alpha || pLrdProp->PixelAlpha != PixelAlpha ||
             pLrdProp->Flags != Flags;
   pLrdProp->Key = info->crKey;
   pLrdProp->Alpha = Alpha;
   pLrdProp->PixelAlpha = PixelAlpha;
   pLrdProp->UpdateLayered = TRUE;
   pLrdProp->Flags = Flags;
   pLrdProp->InputTransparent = (Flags & ULW_ALPHA) && Alpha == 0;
   if (Changed)
      IntCompositionDamageWindowMetadata(pWnd);
   return TRUE;
}

/* A failed update leaves the window with its old picture, attributes and place */
static BOOL
IntLayeredUpdatePicture(PWND pWnd, const UPDATELAYEREDWINDOWINFO *info, const SIZE *Size,
                        const RECT *OldRect, const RECT *NewRect, DWORD flags)
{
   PLRD_PROP pLrdProp = IntGetLayeredProp(pWnd, TRUE);
   HBITMAP hbmPicture = NULL;
   LRD_PROP Old;

   if (!pLrdProp || (info->hdcSrc && !(hbmPicture = IntLayeredCreatePicture(pLrdProp, info, Size))))
   {
      EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
      return FALSE;
   }

   co_WinPosSetWindowPosSilent(pWnd, NewRect->left, NewRect->top, NewRect->right - NewRect->left,
                               NewRect->bottom - NewRect->top, flags);
   if (!hbmPicture && !pLrdProp->UpdateLayered)
      return TRUE;

   if (hbmPicture)
      IntLayeredLeaveScreen(pWnd);
   Old = *pLrdProp;
   if (hbmPicture)
   {
      IntLayeredFreeBitmap(&pLrdProp->hbmBeneath);
      pLrdProp->hbmPicture = hbmPicture;
      pLrdProp->Size = *Size;
   }
   IntSetUpdateLayeredAttributes(pWnd, info);
   DceResetActiveDCEs(pWnd);
   if (IntLayeredDraw(pWnd))
   {
      if (hbmPicture)
         IntLayeredFreeBitmap(&Old.hbmPicture);
      return TRUE;
   }

   IntLayeredLeaveScreen(pWnd);
   IntLayeredFreeBitmap(&pLrdProp->hbmBeneath);
   if (hbmPicture)
      IntLayeredFreeBitmap(&pLrdProp->hbmPicture);
   Old.hbmBeneath = NULL;
   *pLrdProp = Old;
   DceResetActiveDCEs(pWnd);
   co_WinPosSetWindowPosSilent(pWnd, OldRect->left, OldRect->top, OldRect->right - OldRect->left,
                               OldRect->bottom - OldRect->top, flags);
   IntLayeredDraw(pWnd);
   EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
   return FALSE;
}

BOOL FASTCALL
IntUpdateLayeredWindowI( PWND pWnd,
                         UPDATELAYEREDWINDOWINFO *info )
{
   PWND Parent;
   RECT Window, Client, OldWindow, Rect;
   SIZE Offset, Size;
   BOOL ret = FALSE;
   DWORD flags = SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW;

   Window = pWnd->rcWindow;
   Client = pWnd->rcClient;

   Parent = pWnd->spwndParent;
   if (pWnd->style & WS_CHILD && Parent)
   {
      RECTL_vOffsetRect(&Window, - Parent->rcClient.left, - Parent->rcClient.top);
      RECTL_vOffsetRect(&Client, - Parent->rcClient.left, - Parent->rcClient.top);
   }
   OldWindow = Window;

   if (info->pptDst)
   {
      Offset.cx = info->pptDst->x - Window.left;
      Offset.cy = info->pptDst->y - Window.top;
      RECTL_vOffsetRect( &Client, Offset.cx, Offset.cy );
      RECTL_vOffsetRect( &Window, Offset.cx, Offset.cy );
      flags &= ~SWP_NOMOVE;
   }
   if (info->psize)
   {
      Offset.cx = info->psize->cx - (Window.right  - Window.left);
      Offset.cy = info->psize->cy - (Window.bottom - Window.top);
      if (info->psize->cx <= 0 || info->psize->cy <= 0)
      {
          ERR("Update Layered Invalid Parameters\n");
          EngSetLastError( ERROR_INVALID_PARAMETER );
          return FALSE;
      }
      if ((info->dwFlags & ULW_EX_NORESIZE) && (Offset.cx || Offset.cy))
      {
          ERR("Wrong Size\n");
          EngSetLastError( ERROR_INCORRECT_SIZE );
          return FALSE;
      }
      Client.right  += Offset.cx;
      Client.bottom += Offset.cy;
      Window.right  += Offset.cx;
      Window.bottom += Offset.cy;
      flags &= ~SWP_NOSIZE;
   }

   Rect = Window;
   RECTL_vOffsetRect( &Rect, -Window.left, -Window.top );
   if (UserDpiIsVirtualWindow(pWnd))
   {
      RECT Logical = Window;

      if ((pWnd->style & WS_CHILD) && Parent)
         RECTL_vOffsetRect(&Logical, Parent->rcClient.left, Parent->rcClient.top);
      UserDpiRectToLogical(&Logical);
      Rect.right = Logical.right - Logical.left;
      Rect.bottom = Logical.bottom - Logical.top;
   }

   if (!IntCompositionIsEnabled())
   {
      Size.cx = Rect.right;
      Size.cy = Rect.bottom;
      return IntLayeredUpdatePicture(pWnd, info, &Size, &OldWindow, &Window, flags);
   }

   co_WinPosSetWindowPosSilent(pWnd, Window.left, Window.top, Window.right - Window.left, Window.bottom - Window.top, flags);

   if (info->hdcSrc)
   {
      HDC hdc;
      LONG SrcX, SrcY;

      TRACE("H %d W %d\n",Rect.bottom - Rect.top,Rect.right - Rect.left);

      if (info->prcDirty)
         RECTL_bIntersectRect( &Rect, &Rect, info->prcDirty );

      SrcX = Rect.left + (info->pptSrc ? info->pptSrc->x : 0);
      SrcY = Rect.top + (info->pptSrc ? info->pptSrc->y : 0);

      ASSERT(g_UpdateLayeredDrawWnd == NULL);
      g_UpdateLayeredDrawWnd = pWnd;
      hdc = UserGetDCEx(pWnd, NULL, DCX_WINDOW | DCX_CACHE);

      ret = IntCompositionCopyLayeredBits(pWnd, info->hdcSrc, (PRECTL)&Rect, SrcX, SrcY) ||
            NtGdiStretchBlt(hdc,
                            Rect.left,
                            Rect.top,
                            Rect.right - Rect.left,
                            Rect.bottom - Rect.top,
                            info->hdcSrc,
                            SrcX,
                            SrcY,
                            Rect.right - Rect.left,
                            Rect.bottom - Rect.top,
                            SRCCOPY,
                            0);

      UserReleaseDC(pWnd, hdc, FALSE);
      g_UpdateLayeredDrawWnd = NULL;
      if (ret && !IntSetUpdateLayeredAttributes(pWnd, info))
      {
         EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
         ret = FALSE;
      }
      if (ret)
      {
         IntLayeredFreePicture(IntGetLayeredProp(pWnd, FALSE));
         DceResetActiveDCEs(pWnd);
      }
   }
   else
   {
      ret = TRUE;
      if (IntIsUpdateLayeredWindow(pWnd) && !IntSetUpdateLayeredAttributes(pWnd, info))
      {
         EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
         ret = FALSE;
      }
   }

   return ret;
}


/*
 * @implemented
 */
BOOL
APIENTRY
NtUserGetLayeredWindowAttributes(
    HWND hwnd,
    COLORREF *pcrKey,
    BYTE *pbAlpha,
    DWORD *pdwFlags)
{
   PLRD_PROP pLrdProp;
   PWND pWnd;
   BOOL Ret = FALSE;

   TRACE("Enter NtUserGetLayeredWindowAttributes\n");
   UserEnterShared();

   if (!(pWnd = UserGetWindowObject(hwnd)) ||
       !(pWnd->ExStyle & WS_EX_LAYERED) )
   {
      ERR("Not a Layered Window!\n");
      goto Exit;
   }

   pLrdProp = UserGetProp(pWnd, AtomLayer, TRUE);

   if (!pLrdProp)
   {
      TRACE("No Prop!\n");
      goto Exit;
   }

   if (pLrdProp->is_Layered == 0)
   {
      goto Exit;
   }

   _SEH2_TRY
   {
      if (pcrKey)
      {
          ProbeForWrite(pcrKey, sizeof(*pcrKey), 1);
          *pcrKey = pLrdProp->Key;
      }
      if (pbAlpha)
      {
          ProbeForWrite(pbAlpha, sizeof(*pbAlpha), 1);
          *pbAlpha = pLrdProp->Alpha;
      }
      if (pdwFlags)
      {
          ProbeForWrite(pdwFlags, sizeof(*pdwFlags), 1);
          *pdwFlags = pLrdProp->Flags;
      }
   }
   _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
   {
      SetLastNtError(_SEH2_GetExceptionCode());
      _SEH2_YIELD(goto Exit);
   }
   _SEH2_END;

   Ret = TRUE;

Exit:
   TRACE("Leave NtUserGetLayeredWindowAttributes, ret=%i\n", Ret);
   UserLeave();
   return Ret;
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserSetLayeredWindowAttributes(HWND hwnd,
			   COLORREF crKey,
			   BYTE bAlpha,
			   DWORD dwFlags)
{
   PWND pWnd;
   BOOL Ret = FALSE;

   TRACE("Enter NtUserSetLayeredWindowAttributes\n");
   UserEnterExclusive();

   if (!(pWnd = UserGetWindowObject(hwnd)) ||
       !(pWnd->ExStyle & WS_EX_LAYERED) )
   {
      ERR("Not a Layered Window!\n");
      goto Exit;
   }

   Ret = IntSetLayeredWindowAttributes(pWnd, crKey, bAlpha, dwFlags);
Exit:
   TRACE("Leave NtUserSetLayeredWindowAttributes, ret=%i\n", Ret);
   UserLeave();
   return Ret;
}

/*
 * @implemented
 */
BOOL
APIENTRY
NtUserUpdateLayeredWindow(
   HWND hwnd,
   HDC hdcDst,
   POINT *pptDst,
   SIZE *psize,
   HDC hdcSrc,
   POINT *pptSrc,
   COLORREF crKey,
   BLENDFUNCTION *pblend,
   DWORD dwFlags,
   RECT *prcDirty)
{
   UPDATELAYEREDWINDOWINFO info;
   POINT Dst, Src; 
   SIZE Size = { 0, 0 };
   RECT Dirty;
   BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, 0 };
   PWND pWnd;
   BOOL Ret = FALSE;

   TRACE("Enter NtUserUpdateLayeredWindow\n");
   UserEnterExclusive();

   if (!(pWnd = UserGetWindowObject(hwnd)))
   {
      goto Exit;
   }

   _SEH2_TRY
   {
      if (pptDst)
      {
         ProbeForRead(pptDst, sizeof(POINT), 1);
         Dst = *pptDst;
      }
      if (pptSrc)
      {
         ProbeForRead(pptSrc, sizeof(POINT), 1);
         Src = *pptSrc;
      }
      if (psize)
      {
         ProbeForRead(psize, sizeof(SIZE), 1);
         Size = *psize;
      }
      if (pblend)
      {
         ProbeForRead(pblend, sizeof(BLENDFUNCTION), 1);
         blend = *pblend;
      }
      if (prcDirty)
      {
         ProbeForRead(prcDirty, sizeof(RECT), 1);
         Dirty = *prcDirty;
      }
   }
   _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
   {
      EngSetLastError( ERROR_INVALID_PARAMETER );
      _SEH2_YIELD(goto Exit);
   }
   _SEH2_END;

   if ( GetLayeredStatus(pWnd) ||
        dwFlags & ~(ULW_COLORKEY | ULW_ALPHA | ULW_OPAQUE | ULW_EX_NORESIZE) ||
       !(pWnd->ExStyle & WS_EX_LAYERED) )
   {
      ERR("Layered Window Invalid Parameters\n");
      EngSetLastError( ERROR_INVALID_PARAMETER );
      goto Exit;
   }

   if (UserDpiIsVirtualCaller())
   {
      INT X = pptDst ? Dst.x : 0, Y = pptDst ? Dst.y : 0;

      UserDpiWindowPosToPhysical(pWnd, &X, &Y, (PINT)&Size.cx, (PINT)&Size.cy,
                                 (pptDst ? 0 : SWP_NOMOVE) | (psize ? 0 : SWP_NOSIZE));
      Dst.x = X;
      Dst.y = Y;
   }

   info.cbSize   = sizeof(info);
   info.hdcDst   = hdcDst;
   info.pptDst   = pptDst? &Dst : NULL;
   info.psize    = psize ? &Size : NULL;
   info.hdcSrc   = hdcSrc;
   info.pptSrc   = pptSrc ? &Src : NULL;
   info.crKey    = crKey;
   info.pblend   = &blend;
   info.dwFlags  = dwFlags;
   info.prcDirty = prcDirty ? &Dirty : NULL;
   Ret = IntUpdateLayeredWindowI( pWnd, &info );
Exit:
   TRACE("Leave NtUserUpdateLayeredWindow, ret=%i\n", Ret);
   UserLeave();
   return Ret;
}

/* EOF */
