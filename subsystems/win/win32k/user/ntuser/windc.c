/*
 * PROJECT:         ReactOS Win32k subsystem
 * LICENSE:         GPL - See COPYING in the top level directory
 * FILE:            win32ss/user/ntuser/windc.c
 * PURPOSE:         Window DC management
 * COPYRIGHT:       Copyright 2007 ReactOS Team
 */

#include <win32k.h>
DBG_DEFAULT_CHANNEL(UserDce);

/* GLOBALS *******************************************************************/

/* NOTE: I think we should store this per window station (including GDI objects) */
/* Answer: No, use the DCE pMonitor to compare with! */

static LIST_ENTRY LEDce;
static INT DCECount = 0; // Count of DCE in system.

#define DCX_CACHECOMPAREMASK (DCX_CLIPSIBLINGS | DCX_CLIPCHILDREN | \
                              DCX_NORESETATTRS | DCX_LOCKWINDOWUPDATE | \
                              DCX_LAYEREDWIN | DCX_CACHE | DCX_WINDOW | \
                              DCX_PARENTCLIP)

/* FUNCTIONS *****************************************************************/

CODE_SEG("INIT")
NTSTATUS
NTAPI
InitDCEImpl(VOID)
{
    InitializeListHead(&LEDce);
    return STATUS_SUCCESS;
}

//
// This should be moved to dc.c or dcutil.c.
//
HDC FASTCALL
DceCreateDisplayDC(VOID)
{
  UNICODE_STRING DriverName = RTL_CONSTANT_STRING(L"DISPLAY");

  if (!co_IntGraphicsCheck(TRUE))
    KeBugCheckEx(VIDEO_DRIVER_INIT_FAILURE, 0, 0, 0, USER_VERSION);

  return IntGdiCreateDC(&DriverName, NULL, NULL, NULL, FALSE);
}

/* Returns the DCE pointer from the HDC handle */
DCE*
FASTCALL
DceGetDceFromDC(HDC hdc)
{
    PLIST_ENTRY ListEntry;
    DCE* dce;

    ListEntry = LEDce.Flink;
    while (ListEntry != &LEDce)
    {
        dce = CONTAINING_RECORD(ListEntry, DCE, List);
        ListEntry = ListEntry->Flink;
        if (dce->hDC == hdc)
            return dce;
    }

    return NULL;
}

/* SetPixelFormat turns a normal cached window DC into a persistent OpenGL DC.
 * Close the exact present/composition token recorded at GetDC time before the
 * ICD starts retaining the handle; ReleaseDC may otherwise be delayed until
 * context teardown. The caller holds the USER lock. */
VOID
FASTCALL
DceReleaseCompositionDc(HDC hdc)
{
    DCE *dce = DceGetDceFromDC(hdc);
    UCHAR State;

    if (dce == NULL || dce->CompositionDcState == COMPOSITION_DC_NONE)
        return;

    State = dce->CompositionDcState;
    dce->CompositionDcState = COMPOSITION_DC_NONE;
    IntCompositionDcRelease(dce->pwndOrg, State);
}

static
PREGION FASTCALL
DceGetVisRgn(PWND Window, ULONG Flags, HWND hWndChild, ULONG CFlags)
{
    PREGION Rgn;

    ASSERT(UserIsEntered());
    if (IntLayeredHidesDrawing(Window))
        return IntSysCreateRectpRgn(0, 0, 0, 0);
    Rgn = VIS_ComputeVisibleRegion( Window,
                                    0 == (Flags & DCX_WINDOW),
                                    0 != (Flags & DCX_CLIPCHILDREN),
                                    0 != (Flags & DCX_CLIPSIBLINGS));
    /* Caller expects a non-null region */
    if (!Rgn)
        Rgn = IntSysCreateRectpRgn(0, 0, 0, 0);
    return Rgn;
}

PDCE FASTCALL
DceAllocDCE(PWND Window OPTIONAL, DCE_TYPE Type)
{
  PDCE pDce;

  pDce = ExAllocatePoolWithTag(PagedPool, sizeof(DCE), USERTAG_DCE);
  if(!pDce)
        return NULL;

  pDce->hDC = DceCreateDisplayDC();
  if (!pDce->hDC)
  {
      ExFreePoolWithTag(pDce, USERTAG_DCE);
      return NULL;
  }
  ASSERT(UserIsEnteredExclusive());
  DCECount++;
  TRACE("Alloc DCE's! %d\n",DCECount);
  pDce->hwndCurrent = (Window ? UserHMGetHandle(Window) : NULL);
  pDce->pwndOrg  = Window;
  pDce->pwndClip = Window;
  pDce->hrgnClip = NULL;
  pDce->prgnClip = NULL;
  pDce->hrgnSavedVis = NULL;
  pDce->ppiOwner = NULL;
  pDce->CompositionDcState = COMPOSITION_DC_NONE;

  InsertTailList(&LEDce, &pDce->List);

  DCU_SetDcUndeletable(pDce->hDC);

  if (Type == DCE_WINDOW_DC || Type == DCE_CLASS_DC) // Window DCE have ownership.
  {
     pDce->ptiOwner = GetW32ThreadInfo();
  }
  else
  {
     TRACE("FREE DCATTR!!!! NOT DCE_WINDOW_DC!!!!! hDC-> %p\n", pDce->hDC);
     GreSetDCOwner(pDce->hDC, GDI_OBJ_HMGR_NONE);
     pDce->ptiOwner = NULL;
  }

  if (Type == DCE_CACHE_DC)
  {
     pDce->DCXFlags = DCX_CACHE | DCX_DCEEMPTY;
  }
  else
  {
     pDce->DCXFlags = DCX_DCEBUSY;
     if (Window)
     {
        if (Type == DCE_WINDOW_DC)
        {
          if (Window->style & WS_CLIPCHILDREN) pDce->DCXFlags |= DCX_CLIPCHILDREN;
          if (Window->style & WS_CLIPSIBLINGS) pDce->DCXFlags |= DCX_CLIPSIBLINGS;
        }
     }
  }
  return(pDce);
}

static VOID
DceGetSurfaceOrigin(_Out_ PPOINTL Origin)
{
  Origin->x = 0;
  Origin->y = 0;
  if (gpmdev != NULL && gpmdev->ppdevGlobal != NULL)
     *Origin = gpmdev->ppdevGlobal->ptlOrigion;
}

/* The screen rectangle a window DC draws in; the desktop window's coordinates are screen coordinates */
static VOID
DceGetDrawableRect(_In_ PWND Window,
                   _In_ ULONG Flags,
                   _Out_ PRECTL Rect)
{
  ASSERT(Window != NULL);
  if (UserIsDesktopWindow(Window))
  {
     Rect->left = 0;
     Rect->top = 0;
     Rect->right = Window->rcClient.right - Window->rcClient.left;
     Rect->bottom = Window->rcClient.bottom - Window->rcClient.top;
  }
  else if (Flags & DCX_WINDOW)
  {
     *Rect = Window->rcWindow;
  }
  else
  {
     *Rect = Window->rcClient;
  }
}

static VOID APIENTRY
DceSetDrawable( PWND Window OPTIONAL,
                HDC hDC,
                ULONG Flags,
                BOOL SetClipOrigin)
{
  RECTL rect = {0,0,0,0};
  POINTL SurfaceOrigin;

  if (Window)
     DceGetDrawableRect(Window, Flags, &rect);
  DceGetSurfaceOrigin(&SurfaceOrigin);

  /* Set DC Origin and Window Rectangle */
  GreSetDCOrg( hDC, rect.left - SurfaceOrigin.x, rect.top - SurfaceOrigin.y, &rect);
}


static VOID
DceFreeClipCopy(PDCE Dce)
{
   if (Dce->prgnClip)
   {
      REGION_Delete(Dce->prgnClip);
      Dce->prgnClip = NULL;
   }
}

static VOID
DceCaptureClip(PDCE Dce)
{
   PREGION Clip;

   DceFreeClipCopy(Dce);
   if (!Dce->hrgnClip)
      return;

   /* A different process can change the z-order while this DC is painting. */
   Clip = REGION_LockRgn(Dce->hrgnClip);
   if (Clip)
   {
      Dce->prgnClip = IntSysCreateRectpRgn(0, 0, 0, 0);
      if (Dce->prgnClip && !REGION_bCopy(Dce->prgnClip, Clip))
         DceFreeClipCopy(Dce);
      REGION_UnlockRgn(Clip);
   }
}

static VOID FASTCALL
DceDeleteClipRgn(DCE* Dce)
{
   DceFreeClipCopy(Dce);
   Dce->DCXFlags &= ~(DCX_EXCLUDERGN | DCX_INTERSECTRGN);

   if (Dce->DCXFlags & DCX_KEEPCLIPRGN )
   {
      Dce->DCXFlags &= ~DCX_KEEPCLIPRGN;
   }
   else if (Dce->hrgnClip != NULL)
   {
      GreDeleteObject(Dce->hrgnClip);
   }

   Dce->hrgnClip = NULL;

   /* Make it dirty so that the vis rgn gets recomputed next time */
   Dce->DCXFlags |= DCX_DCEDIRTY;
   IntGdiSetHookFlags(Dce->hDC, DCHF_INVALIDATEVISRGN);
}

/* LockWindowUpdate: the single system-wide update-locked window. Drawing
 * into it (or its children) gets an empty visible region unless the caller
 * passes DCX_LOCKWINDOWUPDATE (the drag artists). */
PWND gspwndLockUpdate = NULL;

BOOL FASTCALL
IntIsLockUpdateSuppressed(PWND Wnd, ULONG DcxFlags)
{
   if (gspwndLockUpdate == NULL || Wnd == NULL)
      return FALSE;
   if (DcxFlags & DCX_LOCKWINDOWUPDATE)
      return FALSE;
   return (Wnd == gspwndLockUpdate ||
           IntIsChildWindow(gspwndLockUpdate, Wnd));
}

static PDESKTOP
DceGetDesktop(_In_ PDCE Dce)
{
   PTHREADINFO pti;

   if (Dce->DCXFlags & DCX_CREATEDC)
   {
      ASSERT(Dce->ptiOwner == NULL);
      if (Dce->ppiOwner != NULL && IntCompositionIsCompositorProcess(Dce->ppiOwner->peProcess))
         return gpdeskInputDesktop;
      return (Dce->pwndOrg != NULL) ? Dce->pwndOrg->head.rpdesk : NULL;
   }
   pti = (Dce->ptiOwner != NULL) ? Dce->ptiOwner : PsGetCurrentThreadWin32Thread();
   if (pti == NULL)
      return NULL;
   /* The compositor presents the input desktop, whatever desktop its own threads are on */
   if (IntCompositionIsCompositorProcess(pti->ppi->peProcess))
      return gpdeskInputDesktop;
   return pti->rpdesk;
}

VOID FASTCALL
DceUpdateVisRgn(DCE *Dce, PWND Window, ULONG Flags)
{
   PREGION RgnVisible = NULL;
   ULONG DcxFlags;
   PWND DesktopWindow;

   if (IntIsLockUpdateSuppressed(Window, Flags))
   {
      RgnVisible = IntSysCreateRectpRgn(0, 0, 0, 0);
      Dce->DCXFlags &= ~DCX_DCEDIRTY;
      GdiSelectVisRgn(Dce->hDC, RgnVisible);
      if (RgnVisible != NULL)
         REGION_Delete(RgnVisible);
      return;
   }

   if (Flags & DCX_PARENTCLIP)
   {
      PWND Parent;

      Parent = Window->spwndParent;
      if (!Parent)
      {
         RgnVisible = NULL;
         goto noparent;
      }

      if (Parent->style & WS_CLIPSIBLINGS)
      {
         DcxFlags = DCX_CLIPSIBLINGS |
                    (Flags & ~(DCX_CLIPCHILDREN | DCX_WINDOW));
      }
      else
      {
         DcxFlags = Flags & ~(DCX_CLIPSIBLINGS | DCX_CLIPCHILDREN | DCX_WINDOW);
      }
      RgnVisible = DceGetVisRgn(Parent, DcxFlags, UserHMGetHandle(Window), Flags);
   }
   else if (Window == NULL)
   {
      PDESKTOP pdesk = DceGetDesktop(Dce);

      DesktopWindow = (pdesk != NULL) ? pdesk->pDeskInfo->spwnd : NULL;
      if (pdesk == NULL || pdesk != gpdeskInputDesktop || ScreenDeviceContext == NULL)
      {
         RgnVisible = IntSysCreateRectpRgn(0, 0, 0, 0);
      }
      else if (!(Dce->DCXFlags & DCX_CREATEDC) && DesktopWindow != NULL)
      {
         RgnVisible = IntSysCreateRectpRgnIndirect(&DesktopWindow->rcWindow);
      }
      else
      {
         RgnVisible = NULL;
      }
   }
   else
   {
      RgnVisible = DceGetVisRgn(Window, Flags, 0, 0);
   }

noparent:
   if ((Flags & DCX_INTERSECTRGN) || ((Flags & DCX_EXCLUDERGN) && Dce->hrgnClip))
   {
      INT Mode = (Flags & DCX_INTERSECTRGN) ? RGN_AND : RGN_DIFF;

      if (!Dce->prgnClip || !RgnVisible ||
          IntGdiCombineRgn(RgnVisible, RgnVisible, Dce->prgnClip, Mode) == ERROR)
      {
         if (RgnVisible)
            REGION_SetRectRgn(RgnVisible, 0, 0, 0, 0);
         else
            RgnVisible = IntSysCreateRectpRgn(0, 0, 0, 0);
      }
   }

   Dce->DCXFlags &= ~DCX_DCEDIRTY;
   if (RgnVisible != NULL)
   {
      POINTL SurfaceOrigin;

      DceGetSurfaceOrigin(&SurfaceOrigin);
      REGION_bOffsetRgn(RgnVisible, -SurfaceOrigin.x, -SurfaceOrigin.y);
   }
   GdiSelectVisRgn(Dce->hDC, RgnVisible);
   /* Tell GDI driver */
   if (Window)
       IntEngWindowChanged(Window, WOC_RGN_CLIENT);

   if (RgnVisible != NULL)
   {
      REGION_Delete(RgnVisible);
   }
}

static INT FASTCALL
DceReleaseDC(DCE* dce, BOOL EndPaint)
{
   if (DCX_DCEBUSY != (dce->DCXFlags & (DCX_INDESTROY | DCX_DCEEMPTY | DCX_DCEBUSY)))
   {
      return 0;
   }

   if (dce->CompositionDcState != COMPOSITION_DC_NONE)
   {
      UCHAR State = dce->CompositionDcState;
      dce->CompositionDcState = COMPOSITION_DC_NONE;
      IntCompositionDcRelease(dce->pwndOrg, State);
   }

   /* Undo any compositor redirect before a CACHE DC is cleaned/cached, so the
    * backing-surface ref is released and does not outlive the window. GL windows
    * are the exception: they hold this DC handle (fb->Hdc) across frames and
    * present via SetDIBitsToDevice on it, so keeping it redirected is what lands
    * their SwapBuffers output in the backing. */
   if (dce->DCXFlags & DCX_CACHE)
   {
      if (!IntCompositionIsGLWindow(dce->pwndOrg))
         IntCompositionUnredirectDC(dce->hDC);
   }

   if ((dce->DCXFlags & (DCX_INTERSECTRGN | DCX_EXCLUDERGN)) &&
         ((dce->DCXFlags & DCX_CACHE) || EndPaint))
   {
      DceDeleteClipRgn(dce);
   }

   /* Restore visibility after removing the paint clip. A retained redirected
    * DC needs backing-relative clipping, including for CS_OWNDC windows. */
   if (EndPaint)
   {
      PDC dc = DC_LockDc(dce->hDC);
      BOOL bRedirected = dc && (dc->fs & DC_REDIRECTION);

      if (dc) DC_UnlockDc(dc);
      if (bRedirected)
         IntCompositionRedirectDC(dce->pwndOrg, dce->hDC, dce->DCXFlags, dce->hrgnClip, TRUE);
      else
         DceUpdateVisRgn(dce, dce->pwndOrg, dce->DCXFlags);
   }

   if (dce->DCXFlags & DCX_CACHE)
   {
      if (!(dce->DCXFlags & DCX_NORESETATTRS))
      {
         // Clean the DC
         if (!IntGdiCleanDC(dce->hDC)) return 0;

         if (dce->DCXFlags & DCX_DCEDIRTY)
         {
           /* Don't keep around invalidated entries
            * because SetDCState() disables hVisRgn updates
            * by removing dirty bit. */
           dce->hwndCurrent = 0;
           dce->pwndOrg  = NULL;
           dce->pwndClip = NULL;
           dce->DCXFlags &= DCX_CACHE;
           dce->DCXFlags |= DCX_DCEEMPTY;
         }
      }
      dce->DCXFlags &= ~DCX_DCEBUSY;
      TRACE("Exit!!!!! DCX_CACHE!!!!!!   hDC-> %p \n", dce->hDC);
      if (!GreSetDCOwner(dce->hDC, GDI_OBJ_HMGR_NONE))
         return 0;
      dce->ptiOwner = NULL; // Reset ownership.
      dce->ppiOwner = NULL;

#if 0 // Need to research and fix before this is a "growing" issue.
      if (++DCECache > 32)
      {
         ListEntry = LEDce.Flink;
         while (ListEntry != &LEDce)
         {
            pDCE = CONTAINING_RECORD(ListEntry, DCE, List);
            ListEntry = ListEntry->Flink;
            if (!(pDCE->DCXFlags & DCX_DCEBUSY))
            {  /* Free the unused cache DCEs. */
               DceFreeDCE(pDCE, TRUE);
            }
         }
      }
#endif
   }
   return 1; // Released!
}


HDC FASTCALL
UserGetDCEx(PWND Wnd OPTIONAL, HANDLE ClipRegion, ULONG Flags)
{
   PWND Parent;
   ULONG DcxFlags;
   DCE* Dce = NULL;
   BOOL UpdateClipOrigin = FALSE;
   BOOL bUpdateVisRgn = TRUE;
   HDC hDC = NULL;
   PPROCESSINFO ppi;
   PLIST_ENTRY ListEntry;

   Flags &= ~DCX_CREATEDC;

   if (NULL == Wnd)
   {
      Flags &= ~DCX_USESTYLE;
      Flags |= DCX_CACHE;
   }

   if (Flags & DCX_PARENTCLIP) Flags |= DCX_CACHE;

   // When GetDC is called with hWnd nz, DCX_CACHE & _WINDOW are clear w _USESTYLE set.
   if (Flags & DCX_USESTYLE)
   {
      Flags &= ~(DCX_CLIPCHILDREN | DCX_CLIPSIBLINGS | DCX_PARENTCLIP);
      if (!(Flags & DCX_WINDOW)) // Not window rectangle
      {
         if (Wnd->pcls->style & CS_PARENTDC)
         {
            Flags |= DCX_PARENTCLIP;
         }

         if (!(Flags & DCX_CACHE) && // Not on the cheap wine list.
             !(Wnd->pcls->style & CS_OWNDC) )
         {
            if (!(Wnd->pcls->style & CS_CLASSDC))
            // The window is not POWNED or has any CLASS, so we are looking for cheap wine.
               Flags |= DCX_CACHE;
            else
            {
               if (Wnd->pcls->pdce) hDC = ((PDCE)Wnd->pcls->pdce)->hDC;
               TRACE("We have CLASS!!\n");
            }
         }

         if (Wnd->style & WS_CLIPSIBLINGS)
         {
            Flags |= DCX_CLIPSIBLINGS;
         }

         if (Wnd->style & WS_CLIPCHILDREN &&
             !(Wnd->style & WS_MINIMIZE))
         {
            Flags |= DCX_CLIPCHILDREN;
         }
         /* If minized with icon in the set, we are forced to be cheap! */
         if (Wnd->style & WS_MINIMIZE && Wnd->pcls->spicn)
         {
            Flags |= DCX_CACHE;
         }
      }
      else
      {
         if (Wnd->style & WS_CLIPSIBLINGS) Flags |= DCX_CLIPSIBLINGS;
         Flags |= DCX_CACHE;
      }
   }

   if (Flags & DCX_WINDOW) Flags &= ~DCX_CLIPCHILDREN;

   if (Flags & DCX_NOCLIPCHILDREN)
   {
      Flags |= DCX_CACHE;
      Flags &= ~(DCX_PARENTCLIP | DCX_CLIPCHILDREN);
   }

   Parent = (Wnd ? Wnd->spwndParent : NULL);

   if (NULL == Wnd || !(Wnd->style & WS_CHILD) || NULL == Parent)
   {
      Flags &= ~DCX_PARENTCLIP;
      Flags |= DCX_CLIPSIBLINGS;
   }

   /* It seems parent clip is ignored when clipping siblings or children */
   if (Flags & (DCX_CLIPSIBLINGS | DCX_CLIPCHILDREN)) Flags &= ~DCX_PARENTCLIP;

   if (Flags & DCX_PARENTCLIP)
   {
      if ((Wnd->style & WS_VISIBLE) &&
          (Parent->style & WS_VISIBLE))
      {
         Flags &= ~DCX_CLIPCHILDREN;
         if (Parent->style & WS_CLIPSIBLINGS)
         {
            Flags |= DCX_CLIPSIBLINGS;
         }
      }
   }

   // Window nz, check to see if we still own this or it is just cheap wine tonight.
   if (!(Flags & DCX_CACHE))
   {
      if ( Wnd->head.pti != GetW32ThreadInfo())
         Flags |= DCX_CACHE; // Ah~ Not Powned! Forced to be cheap~
   }

   DcxFlags = Flags & DCX_CACHECOMPAREMASK;

   if (Flags & DCX_CACHE)
   { // Scan the cheap wine list for our match.
      DCE* DceEmpty = NULL;
      DCE* DceUnused = NULL;
      KeEnterCriticalRegion();
      ListEntry = LEDce.Flink;
      while (ListEntry != &LEDce)
      {
         Dce = CONTAINING_RECORD(ListEntry, DCE, List);
         ListEntry = ListEntry->Flink;
//
// The way I understand this, you can have more than one DC per window.
// Only one Owned if one was requested and saved and one Cached.
//
         if ((Dce->DCXFlags & (DCX_CACHE | DCX_DCEBUSY)) == DCX_CACHE)
         {
            DceUnused = Dce;
            if (Dce->DCXFlags & DCX_DCEEMPTY)
            {
               DceEmpty = Dce;
            }
            else if (Dce->hwndCurrent == (Wnd ? UserHMGetHandle(Wnd) : NULL) &&
                     ((Dce->DCXFlags & DCX_CACHECOMPAREMASK) == DcxFlags))
            {
               UpdateClipOrigin = TRUE;
               break;
            }
         }
         Dce = NULL; // Loop issue?
      }
      KeLeaveCriticalRegion();

      Dce = (DceEmpty == NULL) ? DceUnused : DceEmpty;

      if (Dce == NULL)
      {
         Dce = DceAllocDCE(NULL, DCE_CACHE_DC);
      }
      if (Dce == NULL) return NULL;

      Dce->hwndCurrent = (Wnd ? UserHMGetHandle(Wnd) : NULL);
      Dce->pwndOrg = Dce->pwndClip = Wnd;
   }
   else // If we are here, we are POWNED or having CLASS.
   {
      PDCE DceClass = NULL;

      KeEnterCriticalRegion();
      ListEntry = LEDce.Flink;
      while (ListEntry != &LEDce)
      {
          Dce = CONTAINING_RECORD(ListEntry, DCE, List);
          ListEntry = ListEntry->Flink;

          // Skip Cache DCE entries.
          if (!(Dce->DCXFlags & DCX_CACHE))
          {
             if (Dce != Wnd->pcls->pdce)
             {
                if (Dce->hwndCurrent == UserHMGetHandle(Wnd))
                {
                   bUpdateVisRgn = FALSE;
                   break;
                }
             }
             else if (hDC ? (Dce->hDC == hDC) : (Dce->hwndCurrent == UserHMGetHandle(Wnd)))
             {
                DceClass = Dce;
             }
          }
          Dce = NULL; // Loop issue?
      }
      KeLeaveCriticalRegion();

      if (Dce == NULL && DceClass != NULL)
      {
         Dce = DceClass;
         bUpdateVisRgn = (Dce->hwndCurrent != UserHMGetHandle(Wnd));
         if (bUpdateVisRgn)
         {
            Dce->DCXFlags &= ~(DCX_INTERSECTRGN | DCX_EXCLUDERGN | DCX_KEEPCLIPRGN);
            DceFreeClipCopy(Dce);
            Dce->hrgnClip = NULL;
         }
         Dce->hwndCurrent = UserHMGetHandle(Wnd);
         Dce->pwndOrg = Dce->pwndClip = Wnd;
      }

      if (Dce == NULL)
      {
         return(NULL);
      }

      if ( (Flags & (DCX_INTERSECTRGN|DCX_EXCLUDERGN)) &&
           (Dce->DCXFlags & (DCX_INTERSECTRGN|DCX_EXCLUDERGN)) )
      {
         DceDeleteClipRgn(Dce);
      }
   }
// First time use hax, need to use DceAllocDCE during window display init.
   if (NULL == Dce)
   {
      return(NULL);
   }

   if (!GreIsHandleValid(Dce->hDC))
   {
      ERR("FIXME: Got DCE with invalid hDC! %p\n", Dce->hDC);
      Dce->hDC = DceCreateDisplayDC();
      /* FIXME: Handle error */
   }

   if (!(Flags & (DCX_INTERSECTRGN | DCX_EXCLUDERGN)) && !ClipRegion &&
       Dce->hrgnClip && !(Dce->DCXFlags & DCX_CACHE))
   {
      Flags |= Dce->DCXFlags & (DCX_INTERSECTRGN | DCX_EXCLUDERGN | DCX_KEEPCLIPRGN);
   }

   Dce->DCXFlags = Flags | DCX_DCEBUSY;
   Dce->CompositionDcState = COMPOSITION_DC_NONE;

   /*
    * Bump it up! This prevents the random errors in wine dce tests and with
    * proper bits set in DCX_CACHECOMPAREMASK.
    * Reference:
    *   https://reactos.org/archives/public/ros-dev/2008-July/010498.html
    *   https://reactos.org/archives/public/ros-dev/2008-July/010499.html
    */
   RemoveEntryList(&Dce->List);
   InsertHeadList(&LEDce, &Dce->List);

   /* Introduced in rev 6691 and modified later. */
   if ( (Flags & DCX_INTERSECTUPDATE) && !ClipRegion )
   {
      Flags |= DCX_INTERSECTRGN | DCX_KEEPCLIPRGN;
      Dce->DCXFlags |= DCX_INTERSECTRGN | DCX_KEEPCLIPRGN;
      ClipRegion = Wnd->hrgnUpdate;
      bUpdateVisRgn = TRUE;
   }

   if (ClipRegion == HRGN_WINDOW)
   {
      if (!(Flags & DCX_WINDOW))
      {
         Dce->hrgnClip = NtGdiCreateRectRgn(
             Wnd->rcClient.left,
             Wnd->rcClient.top,
             Wnd->rcClient.right,
             Wnd->rcClient.bottom);
      }
      else
      {
          Dce->hrgnClip = NtGdiCreateRectRgn(
              Wnd->rcWindow.left,
              Wnd->rcWindow.top,
              Wnd->rcWindow.right,
              Wnd->rcWindow.bottom);
      }
      Dce->DCXFlags &= ~DCX_KEEPCLIPRGN;
      bUpdateVisRgn = TRUE;
   }
   else if (ClipRegion != NULL)
   {
      if (Dce->hrgnClip != NULL)
      {
         ERR("Should not be called!!\n");
         GreDeleteObject(Dce->hrgnClip);
         Dce->hrgnClip = NULL;
      }
      Dce->hrgnClip = ClipRegion;
      bUpdateVisRgn = TRUE;
   }

   if (ClipRegion && (Flags & (DCX_INTERSECTRGN | DCX_EXCLUDERGN)))
      DceCaptureClip(Dce);

   if (IntGdiSetHookFlags(Dce->hDC, DCHF_VALIDATEVISRGN)) bUpdateVisRgn = TRUE;

   DceSetDrawable(Wnd, Dce->hDC, Flags, UpdateClipOrigin);

   if (bUpdateVisRgn) DceUpdateVisRgn(Dce, Wnd, Flags);

   /* When composition is enabled, redirect this window DC into its top-level
    * ancestor's backing surface (no-op otherwise). */
   IntCompositionRedirectDC(Wnd, Dce->hDC, Dce->DCXFlags, Dce->hrgnClip, bUpdateVisRgn);
   if (Dce->DCXFlags & DCX_CACHE)
      Dce->CompositionDcState = IntCompositionDcAcquire(Wnd);

   if (Dce->DCXFlags & DCX_CACHE)
   {
      TRACE("ENTER!!!!!! DCX_CACHE!!!!!!   hDC-> %p\n", Dce->hDC);
      // Need to set ownership so Sync dcattr will work.
      GreSetDCOwner(Dce->hDC, GDI_OBJ_HMGR_POWNED);
      Dce->ptiOwner = GetW32ThreadInfo(); // Set the temp owning
   }

   if ( Wnd &&
        Wnd->ExStyle & WS_EX_LAYOUTRTL &&
       !(Flags & DCX_KEEPLAYOUT) )
   {
      NtGdiSetLayout(Dce->hDC, -1, LAYOUT_RTL);
   }

   if (Dce->DCXFlags & DCX_PROCESSOWNED)
   {
      ppi = PsGetCurrentProcessWin32Process();
      ppi->W32PF_flags |= W32PF_OWNDCCLEANUP;
      Dce->ptiOwner = NULL;
      Dce->ppiOwner = ppi;
   }

   return(Dce->hDC);
}

/***********************************************************************
 *           DceFreeDCE
 */
void FASTCALL
DceFreeDCE(PDCE pdce, BOOLEAN Force)
{
  BOOL Hit = FALSE;

  ASSERT(pdce != NULL);
  if (NULL == pdce) return;

  if (pdce->CompositionDcState != COMPOSITION_DC_NONE)
  {
     UCHAR State = pdce->CompositionDcState;
     pdce->CompositionDcState = COMPOSITION_DC_NONE;
     IntCompositionDcRelease(pdce->pwndOrg, State);
  }

  pdce->DCXFlags |= DCX_INDESTROY;

  if (Force &&
      GreGetObjectOwner(pdce->hDC) != GDI_OBJ_HMGR_POWNED)
  {
     TRACE("Change ownership for DCE! -> %p\n" , pdce);
     // NOTE: Windows sets W32PF_OWNDCCLEANUP and moves on.
     if (GreIsHandleValid(pdce->hDC))
     {
         GreSetDCOwner(pdce->hDC, GDI_OBJ_HMGR_POWNED);
     }
     else
     {
         ERR("Attempted to change ownership of an DCEhDC %p currently being destroyed!!!\n",
             pdce->hDC);
         Hit = TRUE;
     }
  }
  else
  {
     if (GreGetObjectOwner(pdce->hDC) == GDI_OBJ_HMGR_PUBLIC)
        GreSetDCOwner(pdce->hDC, GDI_OBJ_HMGR_POWNED);
  }

  if (!Hit) IntGdiDeleteDC(pdce->hDC, TRUE);

  DceFreeClipCopy(pdce);
  if (pdce->hrgnClip && !(pdce->DCXFlags & DCX_KEEPCLIPRGN))
  {
      GreDeleteObject(pdce->hrgnClip);
      pdce->hrgnClip = NULL;
  }

  RemoveEntryList(&pdce->List);

  ExFreePoolWithTag(pdce, USERTAG_DCE);

  ASSERT(UserIsEnteredExclusive());
  DCECount--;
  TRACE("Freed DCE's! %d \n", DCECount);
}

/***********************************************************************
 *           DceFreeWindowDCE
 *
 * Remove owned DCE and reset unreleased cache DCEs.
 */
void FASTCALL
DceFreeWindowDCE(PWND Window)
{
  PDCE pDCE;
  PLIST_ENTRY ListEntry;

  if (DCECount <= 0)
  {
     ERR("FreeWindowDCE No Entry! %d\n",DCECount);
     return;
  }

  ListEntry = LEDce.Flink;
  while (ListEntry != &LEDce)
  {
     pDCE = CONTAINING_RECORD(ListEntry, DCE, List);
     ListEntry = ListEntry->Flink;
     if ((pDCE->DCXFlags & DCX_CREATEDC) && pDCE->pwndOrg == Window)
     {
        ASSERT(pDCE->hwndCurrent == NULL);
        pDCE->pwndOrg = NULL;
        if (GreIsHandleValid(pDCE->hDC))
           DceUpdateVisRgn(pDCE, NULL, pDCE->DCXFlags);
        continue;
     }
     if ( pDCE->hwndCurrent == UserHMGetHandle(Window) &&
          !(pDCE->DCXFlags & DCX_DCEEMPTY) )
     {
        /* The window is going away: undo any compositor redirect now so the
         * backing-surface reference cannot outlive it (non-busy cache DCEs
         * below are emptied without a DceReleaseDC; GL windows skip the
         * release-time unredirect). */
        if (GreIsHandleValid(pDCE->hDC))
           IntCompositionUnredirectDC(pDCE->hDC);

        if (!(pDCE->DCXFlags & DCX_CACHE)) /* Owned or Class DCE */
        {
           if (pDCE == Window->pcls->pdce)
           {
              if (pDCE->DCXFlags & (DCX_INTERSECTRGN | DCX_EXCLUDERGN))
                 DceDeleteClipRgn(pDCE);
              pDCE->hwndCurrent = 0;
              pDCE->pwndOrg = pDCE->pwndClip = NULL;
           }
           else
           {
              DceFreeDCE(pDCE, FALSE);
              continue;
           }
        }
        else
        {
           if (pDCE->DCXFlags & DCX_DCEBUSY) /* Shared cache DCE */
           {
              /* FIXME: AFAICS we are doing the right thing here so
               * this should be a TRACE. But this is best left as an ERR
               * because the 'application error' is likely to come from
               * another part of Wine (i.e. it's our fault after all).
               * We should change this to TRACE when ReactOS is more stable
               * (for 1.0?).
               */
              ERR("[%p] GetDC() without ReleaseDC()!\n", UserHMGetHandle(Window));
              DceReleaseDC(pDCE, FALSE);
           }
           pDCE->DCXFlags |= DCX_DCEEMPTY;
           pDCE->hwndCurrent = 0;
           pDCE->pwndOrg = pDCE->pwndClip = NULL;
        }
     }
  }
}

void FASTCALL
DceFreeClassDCE(PDCE pdceClass)
{
   PDCE pDCE;
   PLIST_ENTRY ListEntry;

   ListEntry = LEDce.Flink;
   while (ListEntry != &LEDce)
   {
       pDCE = CONTAINING_RECORD(ListEntry, DCE, List);
       ListEntry = ListEntry->Flink;
       if (pDCE == pdceClass)
       {
          DceFreeDCE(pDCE, TRUE); // Might have gone cheap!
       }
   }
}

void FASTCALL
DceFreeThreadDCE(PTHREADINFO pti)
{
   PDCE pDCE;
   PLIST_ENTRY ListEntry;

   ListEntry = LEDce.Flink;
   while (ListEntry != &LEDce)
   {
       pDCE = CONTAINING_RECORD(ListEntry, DCE, List);
       ListEntry = ListEntry->Flink;
       if (pDCE->ptiOwner == pti)
       {
          if (pDCE->DCXFlags & DCX_CACHE)
          {
             DceFreeDCE(pDCE, TRUE);
          }
       }
   }
}

BOOL FASTCALL
DceRegisterCreateDC(HDC hdc)
{
   PDCE pDce;
   PTHREADINFO pti;

   ASSERT(hdc != NULL);
   pDce = ExAllocatePoolZero(PagedPool, sizeof(DCE), USERTAG_DCE);
   if (pDce == NULL)
      return FALSE;

   UserEnterExclusive();
   pti = PsGetCurrentThreadWin32Thread();
   pDce->hDC = hdc;
   pDce->pwndOrg = (pti != NULL && pti->rpdesk != NULL) ? pti->rpdesk->pDeskInfo->spwnd : NULL;
   pDce->ppiOwner = PsGetCurrentProcessWin32Process();
   pDce->DCXFlags = DCX_CREATEDC;
   pDce->CompositionDcState = COMPOSITION_DC_NONE;
   ASSERT(pDce->hwndCurrent == NULL && pDce->ptiOwner == NULL);
   InsertTailList(&LEDce, &pDce->List);
   DCECount++;
   DceUpdateVisRgn(pDce, NULL, pDce->DCXFlags);
   UserLeave();
   return TRUE;
}

static VOID
DceRemoveCreateDC(_In_ PDCE pDce)
{
   ASSERT(UserIsEnteredExclusive());
   ASSERT(pDce->DCXFlags & DCX_CREATEDC);
   ASSERT(pDce->CompositionDcState == COMPOSITION_DC_NONE);
   ASSERT(DCECount > 0);
   RemoveEntryList(&pDce->List);
   DCECount--;
   ExFreePoolWithTag(pDce, USERTAG_DCE);
}

VOID FASTCALL
DceUnregisterCreateDC(HDC hdc)
{
   PDCE pDCE;
   PLIST_ENTRY ListEntry;

   UserEnterExclusive();
   ListEntry = LEDce.Flink;
   while (ListEntry != &LEDce)
   {
      pDCE = CONTAINING_RECORD(ListEntry, DCE, List);
      ListEntry = ListEntry->Flink;
      if ((pDCE->DCXFlags & DCX_CREATEDC) && pDCE->hDC == hdc)
      {
         DceRemoveCreateDC(pDCE);
         break;
      }
   }
   UserLeave();
}

VOID FASTCALL
DceFreeProcessCreateDCs(PPROCESSINFO ppi)
{
   PDCE pDCE;
   PLIST_ENTRY ListEntry;

   ASSERT(UserIsEnteredExclusive());
   ListEntry = LEDce.Flink;
   while (ListEntry != &LEDce)
   {
      pDCE = CONTAINING_RECORD(ListEntry, DCE, List);
      ListEntry = ListEntry->Flink;
      if ((pDCE->DCXFlags & DCX_CREATEDC) && pDCE->ppiOwner == ppi)
         DceRemoveCreateDC(pDCE);
   }
}

/* The input desktop changed: the display DCs of every desktop take the visibility of their desktop */
VOID FASTCALL
DceUpdateDesktopVisRgns(VOID)
{
   PDCE pDCE;
   PDC pdc;
   PWND pWnd;
   BOOL bRedirected;
   PLIST_ENTRY ListEntry;

   ASSERT(UserIsEnteredExclusive());
   ListEntry = LEDce.Flink;
   while (ListEntry != &LEDce)
   {
      pDCE = CONTAINING_RECORD(ListEntry, DCE, List);
      ListEntry = ListEntry->Flink;
      if (pDCE->DCXFlags & (DCX_DCEEMPTY | DCX_INDESTROY))
         continue;
      if (!(pDCE->DCXFlags & (DCX_DCEBUSY | DCX_CREATEDC)))
         continue;
      pdc = DC_LockDcAnyOwner(pDCE->hDC);
      if (pdc == NULL)
         continue;
      bRedirected = !!(pdc->fs & DC_REDIRECTION);
      DC_UnlockDc(pdc);
      if (bRedirected)
         continue;
      if (pDCE->hwndCurrent == NULL)
      {
         if (!(pDCE->DCXFlags & DCX_PARENTCLIP))
            DceUpdateVisRgn(pDCE, NULL, pDCE->DCXFlags);
         continue;
      }
      pWnd = UserGetWindowObject(pDCE->hwndCurrent);
      if (pWnd != NULL)
         DceUpdateVisRgn(pDCE, pWnd, pDCE->DCXFlags);
   }
}

VOID FASTCALL
DceUnredirectAllDCs(VOID)
{
   PDCE pDCE;
   PLIST_ENTRY ListEntry;

   ListEntry = LEDce.Flink;
   while (ListEntry != &LEDce)
   {
      pDCE = CONTAINING_RECORD(ListEntry, DCE, List);
      ListEntry = ListEntry->Flink;
      if (GreIsHandleValid(pDCE->hDC))
      {
         IntCompositionUnredirectDC(pDCE->hDC);
         if (!(pDCE->DCXFlags & (DCX_DCEEMPTY | DCX_INDESTROY)) &&
             pDCE->hwndCurrent != NULL)
         {
            PWND pWnd = UserGetWindowObject(pDCE->hwndCurrent);
            if (pWnd != NULL)
                DceUpdateVisRgn(pDCE, pWnd, pDCE->DCXFlags);
         }
      }
   }
}

/* Composition just turned on: retarget every live DC — including long-held
 * ones (the SW OpenGL implementation keeps its window DC across frames) —
 * into the owning window's backing surface. Inverse of DceUnredirectAllDCs. */
VOID FASTCALL
DceRedirectDCs(_In_opt_ PWND Window)
{
   PDCE pDCE;
   PWND pWnd;
   PLIST_ENTRY ListEntry;

   ListEntry = LEDce.Flink;
   while (ListEntry != &LEDce)
   {
      pDCE = CONTAINING_RECORD(ListEntry, DCE, List);
      ListEntry = ListEntry->Flink;
      if (pDCE->DCXFlags & (DCX_DCEEMPTY | DCX_INDESTROY))
         continue;
      if (!pDCE->hwndCurrent || !GreIsHandleValid(pDCE->hDC))
         continue;
      pWnd = UserGetWindowObject(pDCE->hwndCurrent);
      if (pWnd == NULL || (Window != NULL && Window != pWnd && !IntIsChildWindow(Window, pWnd)))
         continue;
      IntCompositionRedirectDC(pWnd, pDCE->hDC, pDCE->DCXFlags, pDCE->hrgnClip, TRUE);
      IntGdiSetHookFlags(pDCE->hDC, DCHF_VALIDATEVISRGN);
   }
}

VOID FASTCALL
DceEmptyCache(VOID)
{
   PDCE pDCE;

   ASSERT(UserIsEnteredExclusive());
   while (!IsListEmpty(&LEDce))
   {
      pDCE = CONTAINING_RECORD(RemoveHeadList(&LEDce), DCE, List);
      ASSERT(pDCE->CompositionDcState == COMPOSITION_DC_NONE);
      DceFreeClipCopy(pDCE);
      ExFreePoolWithTag(pDCE, USERTAG_DCE);
      DCECount--;
   }
   ASSERT(DCECount == 0);
}

VOID FASTCALL
DceResetActiveDCEs(PWND Window)
{
   DCE *pDCE;
   PDC dc;
   PWND CurrentWindow;
   INT DeltaX;
   INT DeltaY;
   BOOL bRedirected;
   BOOL bForeign;
   PLIST_ENTRY ListEntry;

   if (NULL == Window)
   {
      return;
   }

   ListEntry = LEDce.Flink;
   while (ListEntry != &LEDce)
   {
      pDCE = CONTAINING_RECORD(ListEntry, DCE, List);
      ListEntry = ListEntry->Flink;
      if (0 == (pDCE->DCXFlags & (DCX_DCEEMPTY|DCX_INDESTROY)))
      {
         if (UserHMGetHandle(Window) == pDCE->hwndCurrent)
         {
            CurrentWindow = Window;
         }
         else
         {
            if (!pDCE->hwndCurrent)
            {
               if (Window == UserGetInputDesktopWindow() && !(pDCE->DCXFlags & DCX_PARENTCLIP))
                  DceUpdateVisRgn(pDCE, NULL, pDCE->DCXFlags);
               continue;
            }
            CurrentWindow = UserGetWindowObject(pDCE->hwndCurrent);
            if (NULL == CurrentWindow)
            {
               continue;
            }
         }

         bForeign = FALSE;
         dc = DC_LockDc(pDCE->hDC);
         if (dc == NULL)
         {
            ASSERT(UserIsEnteredExclusive());
            dc = DC_LockDcAnyOwner(pDCE->hDC);
            if (dc == NULL)
            {
               continue;
            }
            bForeign = TRUE;
         }
         bRedirected = !!(dc->fs & DC_REDIRECTION);
         if (bRedirected)
         {
            RECTL rcOld = dc->erclWindow;

            DC_UnlockDc(dc);

            /* Visibility can change without replacing the backing or moving
             * its origin, for example after SetWindowRgn. Revalidate the clip
             * of every affected retained DC, as in the ordinary path below. */
            if (Window == CurrentWindow ||
                IntIsChildWindow(Window, CurrentWindow))
            {
               PRECTL prcNew = (pDCE->DCXFlags & DCX_WINDOW) ? &CurrentWindow->rcWindow : &CurrentWindow->rcClient;

               if (!bForeign &&
                   (pDCE->DCXFlags & (DCX_INTERSECTRGN | DCX_EXCLUDERGN)) &&
                   (rcOld.right - rcOld.left != prcNew->right - prcNew->left ||
                    rcOld.bottom - rcOld.top != prcNew->bottom - prcNew->top))
               {
                  DceDeleteClipRgn(pDCE);
               }
               IntCompositionRedirectDC(CurrentWindow, pDCE->hDC, pDCE->DCXFlags, pDCE->hrgnClip, TRUE);
            }
            continue;
         }
         if (Window == CurrentWindow || IntIsChildWindow(Window, CurrentWindow))
         {
            RECTL rcDrawable;
            POINTL SurfaceOrigin;

            DceGetDrawableRect(CurrentWindow, pDCE->DCXFlags, &rcDrawable);
            DceGetSurfaceOrigin(&SurfaceOrigin);
            DeltaX = rcDrawable.left - SurfaceOrigin.x - dc->ptlDCOrig.x;
            DeltaY = rcDrawable.top - SurfaceOrigin.y - dc->ptlDCOrig.y;
            dc->ptlDCOrig.x = rcDrawable.left - SurfaceOrigin.x;
            dc->ptlDCOrig.y = rcDrawable.top - SurfaceOrigin.y;
            DC_vSetBrushOrigin(dc, dc->dclevel.ptlBrushOrigin.x, dc->dclevel.ptlBrushOrigin.y);

            if (NULL != dc->dclevel.prgnClip)
            {
               /* The application clip region is DC-relative and follows
                  the window; only the RAO region needs a rebuild */
               dc->fs |= DC_DIRTY_RAO;
            }
            if (pDCE->prgnClip)
               REGION_bOffsetRgn(pDCE->prgnClip, DeltaX, DeltaY);
            if (!bForeign && pDCE->hrgnClip)
               NtGdiOffsetRgn(pDCE->hrgnClip, DeltaX, DeltaY);
         }
         DC_UnlockDc(dc);

         DceUpdateVisRgn(pDCE, CurrentWindow, pDCE->DCXFlags);
         if (!bForeign)
            IntGdiSetHookFlags(pDCE->hDC, DCHF_VALIDATEVISRGN);
      }
   }
}

HWND FASTCALL
IntWindowFromDC(HDC hDc)
{
  return IntWindowFromDCEx(hDc, 0);
}

HWND FASTCALL
IntWindowFromDCEx(HDC hDc, DWORD RequiredFlags)
{
  DCE *Dce;
  PLIST_ENTRY ListEntry;
  HWND Ret = NULL;

  ListEntry = LEDce.Flink;
  while (ListEntry != &LEDce)
  {
      Dce = CONTAINING_RECORD(ListEntry, DCE, List);
      ListEntry = ListEntry->Flink;
      if (Dce->hDC == hDc)
      {
         if ((Dce->DCXFlags & DCX_INDESTROY) || (Dce->DCXFlags & RequiredFlags) != RequiredFlags)
            Ret = NULL;
         else if ((Dce->DCXFlags & DCX_CACHE) && !(Dce->DCXFlags & DCX_DCEBUSY))
            Ret = NULL;
         else if (!Dce->hwndCurrent &&
                  (Dce->DCXFlags & (DCX_CACHE | DCX_WINDOW | DCX_DCEBUSY)) ==
                  (DCX_CACHE | DCX_WINDOW | DCX_DCEBUSY))
            Ret = IntGetDesktopWindow();
         else
            Ret = Dce->hwndCurrent;
         break;
      }
  }
  return Ret;
}

INT FASTCALL
UserReleaseDC(PWND Window, HDC hDc, BOOL EndPaint)
{
  PDCE dce;
  PLIST_ENTRY ListEntry;
  INT nRet = 0;
  BOOL Hit = FALSE;

  TRACE("%p %p\n", Window, hDc);
  ListEntry = LEDce.Flink;
  while (ListEntry != &LEDce)
  {
     dce = CONTAINING_RECORD(ListEntry, DCE, List);
     ListEntry = ListEntry->Flink;
     if (dce->hDC == hDc)
     {
        Hit = TRUE;
        break;
     }
  }

  if ( Hit && (dce->DCXFlags & DCX_DCEBUSY) &&
       ((dce->DCXFlags & DCX_CACHE) || dce->hwndCurrent))
  {
     nRet = DceReleaseDC(dce, EndPaint);
  }

  return nRet;
}

HDC FASTCALL
UserGetWindowDC(PWND Wnd)
{
  return UserGetDCEx(Wnd, 0, DCX_USESTYLE | DCX_WINDOW);
}

HWND FASTCALL
UserGethWnd( HDC hdc, PWNDOBJ *pwndo)
{
  EWNDOBJ* Clip;
  PWND Wnd;
  HWND hWnd;

  hWnd = IntWindowFromDC(hdc);

  if (hWnd && (Wnd = UserGetWindowObject(hWnd)))
  {
     Clip = (EWNDOBJ*)UserGetProp(Wnd, AtomWndObj, TRUE);

     if ( Clip && Clip->Hwnd == hWnd )
     {
        if (pwndo) *pwndo = (PWNDOBJ)Clip;
     }
  }
  return hWnd;
}

HDC APIENTRY
NtUserGetDCEx(HWND hWnd OPTIONAL, HANDLE ClipRegion, ULONG Flags)
{
  PWND Wnd=NULL;
  HDC Ret = NULL;

  TRACE("Enter NtUserGetDCEx: hWnd %p, ClipRegion %p, Flags %x.\n",
      hWnd, ClipRegion, Flags);
  UserEnterExclusive();

  if (hWnd && !(Wnd = UserGetWindowObject(hWnd)))
  {
      goto Exit; // Return NULL
  }
  if (Wnd && (HRGN)ClipRegion > HRGN_WINDOW && (Flags & (DCX_INTERSECTRGN | DCX_EXCLUDERGN)) &&
      UserDpiIsVirtualCaller())
  {
      PREGION Region = REGION_LockRgn(ClipRegion), Physical = NULL, Target;
      HRGN hPhysical = NULL;

      if (Region)
      {
          Physical = UserDpiCreatePhysicalRegion(Region);
          REGION_UnlockRgn(Region);
      }
      if (Physical)
      {
          hPhysical = NtGdiCreateRectRgn(0, 0, 0, 0);
          Target = hPhysical ? REGION_LockRgn(hPhysical) : NULL;
          if (Target)
          {
              IntGdiCombineRgn(Target, Physical, NULL, RGN_COPY);
              REGION_UnlockRgn(Target);
          }
          REGION_Delete(Physical);
      }
      if (hPhysical)
      {
          if (!(Flags & DCX_KEEPCLIPRGN))
              GreDeleteObject(ClipRegion);
          ClipRegion = hPhysical;
          Flags &= ~DCX_KEEPCLIPRGN;
      }
  }
  Ret = UserGetDCEx(Wnd, ClipRegion, Flags);
  if (Ret != NULL && Wnd != NULL && (Flags & DCX_WINDOW) &&
      Wnd->spwndParent == UserGetDesktopWindow() && UserDpiIsVirtualWindow(Wnd))
  {
      UserDpiBeginUserWindowDC(Wnd, Ret);
  }

Exit:
  TRACE("Leave NtUserGetDCEx, ret=%p\n", Ret);
  UserLeave();
  return Ret;
}

/*
 * NtUserGetWindowDC
 *
 * The NtUserGetWindowDC function retrieves the device context (DC) for the
 * entire window, including title bar, menus, and scroll bars. A window device
 * context permits painting anywhere in a window, because the origin of the
 * device context is the upper-left corner of the window instead of the client
 * area.
 *
 * Status
 *    @implemented
 */
HDC APIENTRY
NtUserGetWindowDC(HWND hWnd)
{
  return NtUserGetDCEx(hWnd, 0, DCX_USESTYLE | DCX_WINDOW);
}

HDC APIENTRY
NtUserGetDC(HWND hWnd)
{
 TRACE("NtUGetDC -> %p:%x\n", hWnd, !hWnd ? DCX_CACHE | DCX_WINDOW : DCX_USESTYLE);

  return NtUserGetDCEx(hWnd, NULL, NULL == hWnd ? DCX_CACHE | DCX_WINDOW : DCX_USESTYLE);
}

/*!
 * Select logical palette into device context.
 * \param	hDC 				handle to the device context
 * \param	hpal				handle to the palette
 * \param	ForceBackground 	If this value is FALSE the logical palette will be copied to the device palette only when the application
 * 								is in the foreground. If this value is TRUE then map the colors in the logical palette to the device
 * 								palette colors in the best way.
 * \return	old palette
 *
 * \todo	implement ForceBackground == TRUE
*/
HPALETTE
APIENTRY
NtUserSelectPalette(HDC  hDC,
              HPALETTE  hpal,
       BOOL  ForceBackground)
{
    HPALETTE oldPal;
    UserEnterExclusive();
    // Implement window checks
    oldPal = GdiSelectPalette( hDC, hpal, ForceBackground);
    UserLeave();
    return oldPal;
}

/*
 * LockWindowUpdate: lock (hWnd != NULL) or unlock (hWnd == NULL) drawing to
 * one window system-wide. While locked, DCs for the window and its children
 * get an empty visible region (except DCX_LOCKWINDOWUPDATE callers — the
 * drag artists); the unlock invalidates the window so suppressed drawing is
 * repainted.
 *
 * @implemented
 */
BOOL APIENTRY
NtUserLockWindowUpdate(HWND hWnd)
{
   PWND Wnd = NULL;
   BOOL Ret = TRUE;

   UserEnterExclusive();

   if (hWnd != NULL)
   {
      Wnd = UserGetWindowObject(hWnd);
      if (Wnd == NULL)
      {
         Ret = FALSE;
         goto Exit;
      }

      /* Only one window can be update-locked at a time. */
      if (gspwndLockUpdate != NULL)
      {
         Ret = (gspwndLockUpdate == Wnd);
         goto Exit;
      }

      gspwndLockUpdate = Wnd;
      DceResetActiveDCEs(Wnd);
   }
   else if (gspwndLockUpdate != NULL)
   {
      PWND Old = gspwndLockUpdate;

      gspwndLockUpdate = NULL;
      DceResetActiveDCEs(Old);
      co_UserRedrawWindow(Old, NULL, NULL,
                          RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
   }

Exit:
   UserLeave();
   return Ret;
}

/* EOF */
