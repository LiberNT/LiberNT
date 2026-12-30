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
   LIST_ENTRY Entry;
   PWND     pWnd;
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
   ULONG    Changes;
   BYTE     Aside;
   BYTE     DrawFailed;
} LRD_PROP, *PLRD_PROP;

typedef struct _LAYERED_PAINTER
{
   struct _LAYERED_PAINTER *Next;
   HWND hWnd;
   BOOL Change;
} LAYERED_PAINTER, *PLAYERED_PAINTER;

PWND g_UpdateLayeredDrawWnd = NULL;
static LIST_ENTRY g_LayeredProps = { &g_LayeredProps, &g_LayeredProps };
static PLAYERED_PAINTER g_LayeredPainters = NULL;
static BOOL g_LayeredSkipPictures = FALSE;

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
   pLrdProp->pWnd = pWnd;
   if (!UserSetProp(pWnd,
                    AtomLayer,
                    (HANDLE)pLrdProp,
                    TRUE))
   {
      ExFreePoolWithTag(pLrdProp, USERTAG_REDIRECT);
      return NULL;
   }
   ASSERT(UserIsEnteredExclusive());
   InsertTailList(&g_LayeredProps, &pLrdProp->Entry);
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

/* The compositor blends top-level windows. A child window is blended into the picture of its top-level window here */
static BOOL
IntLayeredIsComposed(PWND pWnd)
{
   return IntCompositionIsEnabled() && UserIsDesktopWindow(pWnd->spwndParent);
}

static PLRD_PROP
IntLayeredGetPicture(PWND pWnd)
{
   PLRD_PROP pLrdProp;

   if (!(pWnd->ExStyle & WS_EX_LAYERED) || IntLayeredIsComposed(pWnd))
      return NULL;
   pLrdProp = IntGetLayeredProp(pWnd, FALSE);
   return pLrdProp && pLrdProp->UpdateLayered && pLrdProp->hbmPicture ? pLrdProp : NULL;
}

/* A layered window that the compositor does not blend shows nothing before it gets its attributes or its picture,
   and while a window beneath it paints or changes */
BOOL FASTCALL
IntLayeredHasNoContent(PWND pWnd)
{
   PLRD_PROP pLrdProp;

   if (!(pWnd->ExStyle & WS_EX_LAYERED) || IntLayeredIsComposed(pWnd))
      return FALSE;
   pLrdProp = IntGetLayeredProp(pWnd, FALSE);
   return !pLrdProp || pLrdProp->Aside || (g_LayeredSkipPictures && pLrdProp->UpdateLayered) ||
          (!pLrdProp->is_Layered && !pLrdProp->UpdateLayered && !pLrdProp->KeepsContent);
}

static BOOL
IntLayeredHidesOwnDrawing(PWND pWnd)
{
   return pWnd != g_UpdateLayeredDrawWnd && (IntIsUpdateLayeredWindow(pWnd) || IntLayeredHasNoContent(pWnd));
}

/* Nothing that is drawn in a window reaches its top-level window when the picture of the window, or of a child window
   that contains it, comes from UpdateLayeredWindow */
BOOL FASTCALL
IntLayeredHidesChildDrawing(PWND pWnd)
{
   PWND Root = UserGetAncestor(pWnd, GA_ROOT);

   for (; Root && pWnd && pWnd != Root; pWnd = pWnd->spwndParent)
   {
      if (IntLayeredHidesOwnDrawing(pWnd))
         return TRUE;
   }
   return FALSE;
}

BOOL FASTCALL
IntLayeredHidesDrawing(PWND pWnd)
{
   PWND Root = UserGetAncestor(pWnd, GA_ROOT);

   return (Root && IntLayeredHidesOwnDrawing(Root)) || IntLayeredHidesChildDrawing(pWnd);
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

/* Puts back what the window covers */
static VOID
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

/* TODO: a window beneath that draws outside BeginPaint and EndPaint does not renew this copy, and while one paints
   between them the layered window is off the screen */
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

/* Draws the window to the screen, or the given part of it to another DC */
static BOOL
IntLayeredRender(PWND pWnd, PLRD_PROP pLrdProp, HDC hdcDest, const RECTL *Part)
{
   HBITMAP hbmBuffer, hbmOldBuffer, hbmOldPicture, hbmOldBeneath;
   HDC hdc, hdcBuffer = NULL, hdcPicture = NULL, hdcBeneath = NULL;
   BOOL Ret = FALSE;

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
         Ret = NtGdiBitBlt(hdcDest ? hdcDest : hdc, 0, 0, Part->right - Part->left, Part->bottom - Part->top,
                           hdcBuffer, Part->left, Part->top, SRCCOPY, CLR_INVALID, 0);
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

BOOL FASTCALL
IntLayeredDraw(PWND pWnd)
{
   PLRD_PROP pLrdProp = IntLayeredGetPicture(pWnd);
   RECTL Whole = { 0 };

   if (!pLrdProp || pLrdProp->Aside || !IntIsWindowVisible(pWnd))
      return TRUE;
   Whole.right = pLrdProp->Size.cx;
   Whole.bottom = pLrdProp->Size.cy;
   return IntLayeredRender(pWnd, pLrdProp, NULL, &Whole);
}

/* The screen does not show a window that has stepped aside, so PrintWindow gets its picture from here */
PWND FASTCALL
IntLayeredGetAside(PWND pWnd)
{
   PLRD_PROP pLrdProp;

   for (; pWnd; pWnd = pWnd->spwndParent)
   {
      pLrdProp = IntLayeredGetPicture(pWnd);
      if (pLrdProp && pLrdProp->Aside)
         return pWnd;
   }
   return NULL;
}

BOOL FASTCALL
IntLayeredPrintAside(PWND pWnd, HDC hdcDest, const RECTL *Part)
{
   PLRD_PROP pLrdProp = IntLayeredGetPicture(pWnd);
   BOOL Ret;

   ASSERT(pLrdProp && pLrdProp->Aside && pLrdProp->hbmBeneath == NULL);
   Ret = IntLayeredRender(pWnd, pLrdProp, hdcDest, Part);
   IntLayeredFreeBitmap(&pLrdProp->hbmBeneath);
   return Ret;
}

BOOL FASTCALL
IntLayeredMergePrint(PWND pWnd)
{
   PLRD_PROP pLrdProp = IntLayeredGetPicture(pWnd);
   PSURFACE psurf;
   BOOL Ret;

   if (!pLrdProp)
      return IntCompositionMergePrint(pWnd, NULL);
   IntLayeredChangeBegin(pWnd);
   psurf = SURFACE_ShareLockSurface(pLrdProp->hbmPicture);
   Ret = psurf && IntCompositionMergePrint(pWnd, psurf);
   if (psurf)
      SURFACE_ShareUnlockSurface(psurf);
   IntLayeredChangeEnd(pWnd);
   return Ret;
}

static PLAYERED_PAINTER *
IntLayeredFindPainter(HWND hWnd, BOOL Change)
{
   PLAYERED_PAINTER *Link;

   for (Link = &g_LayeredPainters; *Link; Link = &(*Link)->Next)
   {
      if ((*Link)->hWnd == hWnd && (*Link)->Change == Change)
         return Link;
   }
   return NULL;
}

static VOID
IntLayeredAddPainter(HWND hWnd, BOOL Change)
{
   PLAYERED_PAINTER Painter = ExAllocatePoolWithTag(PagedPool, sizeof(*Painter), USERTAG_REDIRECT);

   if (!Painter)
      return;
   Painter->hWnd = hWnd;
   Painter->Change = Change;
   Painter->Next = g_LayeredPainters;
   g_LayeredPainters = Painter;
}

static BOOL
IntLayeredRemovePainter(HWND hWnd, BOOL Change)
{
   PLAYERED_PAINTER *Link = IntLayeredFindPainter(hWnd, Change), Painter;

   if (!Link)
      return FALSE;
   Painter = *Link;
   *Link = Painter->Next;
   ExFreePoolWithTag(Painter, USERTAG_REDIRECT);
   return TRUE;
}

/* A window is also above the ones that contain it */
static BOOL
IntLayeredIsAbove(PWND pWnd, PWND Lower)
{
   PWND Upper, Other;

   for (Upper = pWnd; Upper; Upper = Upper->spwndParent)
   {
      if (Upper == Lower)
         return Upper != pWnd;
      for (Other = Lower; Other && Other->spwndParent != Upper->spwndParent; Other = Other->spwndParent);
      if (!Other)
         continue;
      while (Upper && Upper != Other)
         Upper = Upper->spwndNext;
      return Upper && Other != pWnd;
   }
   return FALSE;
}

static BOOL
IntLayeredOverlaps(PWND pWnd, PWND Lower)
{
   RECTL Rect;

   if (IntCompositionIsEnabled() && UserGetAncestor(pWnd, GA_ROOT) != UserGetAncestor(Lower, GA_ROOT))
      return FALSE;
   return IntIsWindowVisible(Lower) && RECTL_bIntersectRect(&Rect, &pWnd->rcWindow, &Lower->rcWindow) &&
          IntLayeredIsAbove(pWnd, Lower);
}

static BOOL
IntLayeredHasPainterBeneath(PWND pWnd)
{
   PLAYERED_PAINTER Painter;
   PREGION VisRgn;
   BOOL Ret = FALSE;
   PWND Window;

   ASSERT(!g_LayeredSkipPictures);
   for (Painter = g_LayeredPainters; Painter && !Ret; Painter = Painter->Next)
   {
      Window = ValidateHwndNoErr(Painter->hWnd);
      if (!Window || !IntLayeredOverlaps(pWnd, Window))
         continue;
      g_LayeredSkipPictures = TRUE;
      VisRgn = IntCompositionComputeVisibleRegion(Window, FALSE, FALSE, FALSE);
      g_LayeredSkipPictures = FALSE;
      if (VisRgn)
      {
         Ret = REGION_RectInRegion(VisRgn, &pWnd->rcWindow);
         REGION_Delete(VisRgn);
      }
   }
   return Ret;
}

static PLRD_PROP
IntLayeredGetEntryPicture(PLIST_ENTRY Entry)
{
   return IntLayeredGetPicture(CONTAINING_RECORD(Entry, LRD_PROP, Entry)->pWnd);
}

static BOOL
IntLayeredMustStepAside(PLRD_PROP pLrdProp)
{
   PLIST_ENTRY Entry;
   PLRD_PROP Lower;

   /* Only the compositor can show a protected window without letting others read it */
   if (pLrdProp->Changes || IntGetWindowDisplayAffinity(pLrdProp->pWnd) != WDA_NONE)
      return TRUE;
   if (!IntIsWindowVisible(pLrdProp->pWnd))
      return FALSE;
   for (Entry = g_LayeredProps.Flink; Entry != &g_LayeredProps; Entry = Entry->Flink)
   {
      Lower = IntLayeredGetEntryPicture(Entry);
      if (Lower && Lower->Aside && IntLayeredOverlaps(pLrdProp->pWnd, Lower->pWnd))
         return TRUE;
   }
   return IntLayeredHasPainterBeneath(pLrdProp->pWnd);
}

static PLRD_PROP
IntLayeredGetHighestLeaving(VOID)
{
   PLRD_PROP pLrdProp, Highest = NULL;
   PLIST_ENTRY Entry;

   for (Entry = g_LayeredProps.Flink; Entry != &g_LayeredProps; Entry = Entry->Flink)
   {
      pLrdProp = IntLayeredGetEntryPicture(Entry);
      if (pLrdProp && pLrdProp->Aside && pLrdProp->hbmBeneath &&
          (!Highest || IntLayeredIsAbove(pLrdProp->pWnd, Highest->pWnd)))
      {
         Highest = pLrdProp;
      }
   }
   return Highest;
}

/* Takes the layered windows off the screen that cover a window which paints or changes, at its current place.
   A layered window takes along those above it that overlap it. The highest one leaves first, because its copy of
   the screen shows the ones beneath it */
VOID FASTCALL
IntLayeredStepAside(VOID)
{
   PLRD_PROP pLrdProp;
   PLIST_ENTRY Entry;
   BOOL Found;

   ASSERT(UserIsEnteredExclusive());
   do
   {
      Found = FALSE;
      for (Entry = g_LayeredProps.Flink; Entry != &g_LayeredProps; Entry = Entry->Flink)
      {
         pLrdProp = IntLayeredGetEntryPicture(Entry);
         if (pLrdProp && !pLrdProp->Aside && IntLayeredMustStepAside(pLrdProp))
            pLrdProp->Aside = Found = TRUE;
      }
   } while (Found);
   while ((pLrdProp = IntLayeredGetHighestLeaving()))
   {
      IntLayeredLeaveScreen(pLrdProp->pWnd);
      ASSERT(pLrdProp->hbmBeneath == NULL);
      DceResetActiveDCEs(pLrdProp->pWnd);
   }
}

/* A window waits for the ones beneath it, so that it copies and covers their new pictures */
static VOID
IntLayeredReturn(VOID)
{
   PLRD_PROP pLrdProp;
   PLIST_ENTRY Entry;
   BOOL Found;

   do
   {
      Found = FALSE;
      for (Entry = g_LayeredProps.Flink; Entry != &g_LayeredProps; Entry = Entry->Flink)
      {
         pLrdProp = IntLayeredGetEntryPicture(Entry);
         if (!pLrdProp || !pLrdProp->Aside || IntLayeredMustStepAside(pLrdProp))
            continue;
         ASSERT(pLrdProp->hbmBeneath == NULL);
         pLrdProp->Aside = FALSE;
         DceResetActiveDCEs(pLrdProp->pWnd);
         pLrdProp->DrawFailed = !IntLayeredDraw(pLrdProp->pWnd);
         Found = TRUE;
      }
   } while (Found);
}

VOID FASTCALL
IntLayeredPaintBegin(PWND pWnd)
{
   if (!IntIsWindowVisible(pWnd))
      return;
   if (!IntLayeredFindPainter(UserHMGetHandle(pWnd), FALSE))
      IntLayeredAddPainter(UserHMGetHandle(pWnd), FALSE);
   IntLayeredStepAside();
}

VOID FASTCALL
IntLayeredPaintEnd(HWND hWnd)
{
   ASSERT(UserIsEnteredExclusive());
   IntLayeredRemovePainter(hWnd, FALSE);
   IntLayeredReturn();
}

/* Call it before a window moves, hides, gets a new picture or changes its place in the Z-order, and
   IntLayeredChangeEnd afterwards. The calls can be nested */
VOID FASTCALL
IntLayeredChangeBegin(PWND pWnd)
{
   PLRD_PROP pLrdProp = IntGetLayeredProp(pWnd, FALSE);

   IntLayeredAddPainter(UserHMGetHandle(pWnd), TRUE);
   if (pLrdProp)
      pLrdProp->Changes++;
   IntLayeredStepAside();
}

VOID FASTCALL
IntLayeredChangeEnd(PWND pWnd)
{
   PLRD_PROP pLrdProp = IntGetLayeredProp(pWnd, FALSE);

   IntLayeredStepAside();
   IntLayeredRemovePainter(UserHMGetHandle(pWnd), TRUE);
   if (pLrdProp && pLrdProp->Changes)
      pLrdProp->Changes--;
   IntLayeredReturn();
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
   pLrdProp->Aside = FALSE;
}

/* The compositor stopped: the window shows its picture from now on */
VOID FASTCALL
IntLayeredKeepPicture(PWND pWnd, PSURFACE psurf)
{
   PLRD_PROP pLrdProp = IntGetLayeredProp(pWnd, FALSE);
   PSURFACE psurfPicture;
   RECTL Whole = { 0 };
   HBITMAP hbm;
   BOOL Ret;

   ASSERT(UserIsEnteredExclusive());
   ASSERT(!IntCompositionIsEnabled());
   /* Windows 11 drops a protected picture together with the compositor */
   if (!psurf || !IntIsUpdateLayeredWindow(pWnd) || IntGetWindowDisplayAffinity(pWnd) != WDA_NONE)
      return;
   ASSERT(pLrdProp->hbmPicture == NULL);
   ASSERT(pLrdProp->hbmBeneath == NULL);
   Whole.right = psurf->SurfObj.sizlBitmap.cx;
   Whole.bottom = psurf->SurfObj.sizlBitmap.cy;
   hbm = GreCreateBitmapEx(Whole.right, Whole.bottom, 0, psurf->SurfObj.iBitmapFormat, 0, 0, NULL, 0);
   psurfPicture = hbm ? SURFACE_ShareLockSurface(hbm) : NULL;
   if (!psurfPicture)
      return;
   SURFACE_vSetPalette(psurfPicture, psurf->ppal);
   Ret = IntCompositionCopySurface(psurfPicture, psurf, &Whole);
   SURFACE_ShareUnlockSurface(psurfPicture);
   if (!Ret || !GreSetObjectOwner(hbm, GDI_OBJ_HMGR_PUBLIC))
   {
      GreDeleteObject(hbm);
      return;
   }
   pLrdProp->hbmPicture = hbm;
   pLrdProp->Size.cx = Whole.right;
   pLrdProp->Size.cy = Whole.bottom;
   pLrdProp->Aside = TRUE;
}

/* The compositor runs again and shows the pictures of the top-level windows */
VOID FASTCALL
IntLayeredRestorePictures(VOID)
{
   PLIST_ENTRY Entry;
   PLRD_PROP pLrdProp;
   HBITMAP hbmOld;
   RECTL Whole = { 0 };
   HDC hdc;

   ASSERT(UserIsEnteredExclusive());
   ASSERT(IntCompositionIsEnabled());
   for (Entry = g_LayeredProps.Flink; Entry != &g_LayeredProps; Entry = Entry->Flink)
   {
      pLrdProp = CONTAINING_RECORD(Entry, LRD_PROP, Entry);
      if (!pLrdProp->hbmPicture || !IntLayeredIsComposed(pLrdProp->pWnd))
         continue;
      Whole.right = pLrdProp->Size.cx;
      Whole.bottom = pLrdProp->Size.cy;
      hdc = IntLayeredOpenBitmap(NULL, pLrdProp->hbmPicture, &hbmOld);
      if (!hdc || !IntCompositionCopyLayeredBits(pLrdProp->pWnd, hdc, &Whole, 0, 0))
         ERR("The picture of window %p is lost\n", pLrdProp->pWnd);
      if (hdc)
         IntLayeredCloseBitmap(hdc, hbmOld);
      IntLayeredFreePicture(pLrdProp);
      DceResetActiveDCEs(pLrdProp->pWnd);
   }
}

VOID FASTCALL
IntLayeredOnWindowDestroy(PWND pWnd)
{
   PLRD_PROP pLrdProp = IntGetLayeredProp(pWnd, FALSE);

   while (IntLayeredRemovePainter(UserHMGetHandle(pWnd), FALSE) || IntLayeredRemovePainter(UserHMGetHandle(pWnd), TRUE));
   if (pLrdProp)
   {
      IntLayeredFreePicture(pLrdProp);
      UserRemoveProp(pWnd, AtomLayer, TRUE);
      RemoveEntryList(&pLrdProp->Entry);
      ExFreePoolWithTag(pLrdProp, USERTAG_REDIRECT);
   }
   IntLayeredReturn();
}

BOOL FASTCALL
IntLayeredIsInputTransparent(PWND pWnd, LONG x, LONG y)
{
   PLRD_PROP pLrdProp;
   PSURFACE Surface;
   BOOL Composed, ColorKey, Transparent = FALSE;

   ASSERT(pWnd != NULL);
   if (!(pWnd->ExStyle & WS_EX_LAYERED))
      return FALSE;
   if (pWnd->ExStyle & WS_EX_TRANSPARENT)
      return TRUE;

   ASSERT(UserIsEntered());
   ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
   pLrdProp = UserGetProp(pWnd, AtomLayer, TRUE);
   if (!pLrdProp)
      return FALSE;
   if (pLrdProp->InputTransparent)
      return TRUE;
   if (!pLrdProp->UpdateLayered)
      return FALSE;
   ColorKey = !!(pLrdProp->Flags & ULW_COLORKEY);
   if (!ColorKey && !pLrdProp->PixelAlpha)
      return FALSE;

   ASSERT(pLrdProp->pWnd == pWnd);
   ASSERT(!pLrdProp->PixelAlpha || (pLrdProp->Flags & ULW_ALPHA));
   Composed = IntLayeredIsComposed(pWnd);
   if (Composed)
      Surface = IntCompositionGetRedirectSurface(pWnd);
   else if (pLrdProp->hbmPicture)
      Surface = SURFACE_ShareLockSurface(pLrdProp->hbmPicture);
   else
      return FALSE;
   if (!Surface)
      return FALSE;

   if (UserDpiIsVirtualWindow(pWnd))
   {
      x = UserDpiToLogical(x) - UserDpiToLogical(pWnd->rcWindow.left);
      y = UserDpiToLogical(y) - UserDpiToLogical(pWnd->rcWindow.top);
   }
   else
   {
      x -= pWnd->rcWindow.left;
      y -= pWnd->rcWindow.top;
   }
   if (Surface->SurfObj.iBitmapFormat == BMF_32BPP && Surface->SurfObj.pvScan0 &&
       x >= 0 && x < Surface->SurfObj.sizlBitmap.cx &&
       y >= 0 && y < Surface->SurfObj.sizlBitmap.cy)
   {
      const ULONG *Row = (const ULONG *)((PBYTE)Surface->SurfObj.pvScan0 + (LONG_PTR)y * Surface->SurfObj.lDelta);
      ULONG Pixel = Row[x];
      COLORREF Key = pLrdProp->Key;
      Transparent = (pLrdProp->PixelAlpha && !(Pixel & 0xff000000)) ||
                    (ColorKey && (Pixel & 0x00ffffff) == RGB(GetBValue(Key), GetGValue(Key), GetRValue(Key)));
   }
   if (!Composed)
      SURFACE_ShareUnlockSurface(Surface);
   return Transparent;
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

   if (!pLrdProp)
   {
      EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
      return FALSE;
   }
   if (info->hdcSrc && !(hbmPicture = IntLayeredCreatePicture(pLrdProp, info, Size)))
   {
      EngSetLastError(ERROR_GEN_FAILURE);
      return FALSE;
   }

   IntLayeredChangeBegin(pWnd);
   co_WinPosSetWindowPosSilent(pWnd, NewRect->left, NewRect->top, NewRect->right - NewRect->left,
                               NewRect->bottom - NewRect->top, flags);
   if (!hbmPicture && !pLrdProp->UpdateLayered)
   {
      IntLayeredChangeEnd(pWnd);
      return TRUE;
   }

   ASSERT(pLrdProp->hbmBeneath == NULL);
   Old = *pLrdProp;
   if (hbmPicture)
   {
      pLrdProp->hbmPicture = hbmPicture;
      pLrdProp->Size = *Size;
   }
   IntSetUpdateLayeredAttributes(pWnd, info);
   pLrdProp->DrawFailed = FALSE;
   IntLayeredChangeEnd(pWnd);
   if (!pLrdProp->DrawFailed)
   {
      if (hbmPicture)
         IntLayeredFreeBitmap(&Old.hbmPicture);
      return TRUE;
   }

   IntLayeredChangeBegin(pWnd);
   ASSERT(pLrdProp->hbmBeneath == NULL);
   if (hbmPicture)
      IntLayeredFreeBitmap(&pLrdProp->hbmPicture);
   Old.Aside = pLrdProp->Aside;
   Old.Changes = pLrdProp->Changes;
   Old.Entry = pLrdProp->Entry;
   *pLrdProp = Old;
   co_WinPosSetWindowPosSilent(pWnd, OldRect->left, OldRect->top, OldRect->right - OldRect->left,
                               OldRect->bottom - OldRect->top, flags);
   IntLayeredChangeEnd(pWnd);
   EngSetLastError(ERROR_GEN_FAILURE);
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

   if (!IntLayeredIsComposed(pWnd))
   {
      Size.cx = Rect.right;
      Size.cy = Rect.bottom;
      return IntLayeredUpdatePicture(pWnd, info, &Size, &OldWindow, &Window, flags);
   }
   if (info->hdcSrc && !IntCompositionCanHoldSize(Window.right - Window.left, Window.bottom - Window.top))
   {
      EngSetLastError(ERROR_GEN_FAILURE);
      return FALSE;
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
