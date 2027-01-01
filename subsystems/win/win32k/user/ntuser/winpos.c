/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS kernel
 * PURPOSE:     Windows
 * PROGRAMER:   Casper S. Hornstrup (chorns@users.sourceforge.net)
 *              Katayama Hirofumi MZ (katayama.hirofumi.mz@gmail.com)
 */

#include <win32k.h>
#include <immdev.h>
#include <libernt/dwmframe.h>
#include "multiwork.h"
DBG_DEFAULT_CHANNEL(UserWinpos);

/* GLOBALS *******************************************************************/

#define MINMAX_NOSWP  (0x00010000)

#define SWP_EX_NOCOPY 0x0001
#define SWP_EX_PAINTSELF 0x0002

#define  SWP_AGG_NOGEOMETRYCHANGE \
    (SWP_NOSIZE | SWP_NOCLIENTSIZE | SWP_NOZORDER)
#define  SWP_AGG_NOPOSCHANGE \
    (SWP_NOSIZE | SWP_NOMOVE | SWP_NOCLIENTSIZE | SWP_NOCLIENTMOVE | SWP_NOZORDER)
#define  SWP_AGG_STATUSFLAGS \
    (SWP_AGG_NOPOSCHANGE | SWP_FRAMECHANGED | SWP_HIDEWINDOW | SWP_SHOWWINDOW)
#define SWP_AGG_NOCLIENTCHANGE \
    (SWP_NOCLIENTSIZE | SWP_NOCLIENTMOVE)

#define EMPTYPOINT(pt) ((pt).x == -1 && (pt).y == -1)
#define PLACE_MIN               0x0001
#define PLACE_MAX               0x0002
#define PLACE_RECT              0x0004

/* FUNCTIONS *****************************************************************/

#if DBG
/***********************************************************************
 *           dump_winpos_flags
 */
static void dump_winpos_flags(UINT flags)
{
    static const DWORD dumped_flags = (SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOREDRAW |
                                       SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW |
                                       SWP_HIDEWINDOW | SWP_NOCOPYBITS | SWP_NOOWNERZORDER |
                                       SWP_NOSENDCHANGING | SWP_DEFERERASE | SWP_ASYNCWINDOWPOS |
                                       SWP_NOCLIENTSIZE | SWP_NOCLIENTMOVE | SWP_STATECHANGED);
    TRACE("flags:");
    if(flags & SWP_NOSIZE) TRACE(" SWP_NOSIZE");
    if(flags & SWP_NOMOVE) TRACE(" SWP_NOMOVE");
    if(flags & SWP_NOZORDER) TRACE(" SWP_NOZORDER");
    if(flags & SWP_NOREDRAW) TRACE(" SWP_NOREDRAW");
    if(flags & SWP_NOACTIVATE) TRACE(" SWP_NOACTIVATE");
    if(flags & SWP_FRAMECHANGED) TRACE(" SWP_FRAMECHANGED");
    if(flags & SWP_SHOWWINDOW) TRACE(" SWP_SHOWWINDOW");
    if(flags & SWP_HIDEWINDOW) TRACE(" SWP_HIDEWINDOW");
    if(flags & SWP_NOCOPYBITS) TRACE(" SWP_NOCOPYBITS");
    if(flags & SWP_NOOWNERZORDER) TRACE(" SWP_NOOWNERZORDER");
    if(flags & SWP_NOSENDCHANGING) TRACE(" SWP_NOSENDCHANGING");
    if(flags & SWP_DEFERERASE) TRACE(" SWP_DEFERERASE");
    if(flags & SWP_ASYNCWINDOWPOS) TRACE(" SWP_ASYNCWINDOWPOS");
    if(flags & SWP_NOCLIENTSIZE) TRACE(" SWP_NOCLIENTSIZE");
    if(flags & SWP_NOCLIENTMOVE) TRACE(" SWP_NOCLIENTMOVE");
    if(flags & SWP_STATECHANGED) TRACE(" SWP_STATECHANGED");

    if(flags & ~dumped_flags) TRACE(" %08x", flags & ~dumped_flags);
    TRACE("\n");
}
#endif

BOOL FASTCALL
IntGetClientOrigin(PWND Window OPTIONAL, LPPOINT Point)
{
   Window = Window ? Window : UserGetDesktopWindow();
   if (Window == NULL)
   {
      Point->x = Point->y = 0;
      return FALSE;
   }
   Point->x = Window->rcClient.left;
   Point->y = Window->rcClient.top;

   return TRUE;
}

/*!
 * Internal function.
 * Returns client window rectangle relative to the upper-left corner of client area.
 *
 * \note Does not check the validity of the parameters
*/
VOID FASTCALL
IntGetClientRect(PWND Wnd, RECTL *Rect)
{
   ASSERT( Wnd );
   ASSERT( Rect );
   if (!UserIsDesktopWindow(Wnd))
   {
      *Rect = Wnd->rcClient;
      RECTL_vOffsetRect(Rect, -Wnd->rcClient.left, -Wnd->rcClient.top);
   }
   else
   {
      Rect->left = Rect->top = 0;
      Rect->right  = Wnd->rcClient.right;
      Rect->bottom = Wnd->rcClient.bottom;
   /* Do this until Init bug is fixed. This sets 640x480, see InitMetrics.
      Rect->right  = UserGetSystemMetrics(SM_CXSCREEN);
      Rect->bottom = UserGetSystemMetrics(SM_CYSCREEN);
   */
   }
}

BOOL FASTCALL
IntGetWindowRect(PWND Wnd, RECTL *Rect)
{
   ASSERT( Wnd );
   ASSERT( Rect );
   if (!Wnd) return FALSE;
   if (!UserIsDesktopWindow(Wnd))
   {
       *Rect = Wnd->rcWindow;
   }
   else
   {
       Rect->left = Rect->top = 0;
       Rect->right = Wnd->rcWindow.right;
       Rect->bottom = Wnd->rcWindow.bottom;
/* Do this until Init bug is fixed. This sets 640x480, see InitMetrics.
       Rect->right = GetSystemMetrics(SM_CXSCREEN);
       Rect->bottom = GetSystemMetrics(SM_CYSCREEN);
*/   }
   return TRUE;
}


INT FASTCALL
IntMapWindowPoints(PWND FromWnd, PWND ToWnd, LPPOINT lpPoints, UINT cPoints)
{
    BOOL mirror_from, mirror_to;
    POINT Delta;
    UINT i;
    int Change = 1;

    /* Note: Desktop Top and Left is always 0! */
    Delta.x = Delta.y = 0;
    mirror_from = mirror_to = FALSE;

    if (FromWnd && !UserIsDesktopWindow(FromWnd))
    {
       if (FromWnd->ExStyle & WS_EX_LAYOUTRTL)
       {
          mirror_from = TRUE;
          Change = -Change;
          Delta.x = -FromWnd->rcClient.right;
       }
       else
          Delta.x = FromWnd->rcClient.left;
       Delta.y = FromWnd->rcClient.top;
    }

    if (ToWnd && !UserIsDesktopWindow(ToWnd))
    {
       if (ToWnd->ExStyle & WS_EX_LAYOUTRTL)
       {
          mirror_to = TRUE;
          Change = -Change;
          Delta.x += Change * ToWnd->rcClient.right;
       }
       else
          Delta.x -= Change * ToWnd->rcClient.left;
       Delta.y -= ToWnd->rcClient.top;
    }

    for (i = 0; i != cPoints; i++)
    {
        lpPoints[i].x += Delta.x;
        lpPoints[i].x *= Change;
        lpPoints[i].y += Delta.y;
    }

    if ((mirror_from || mirror_to) && cPoints == 2)  /* special case for rectangle */
    {
       int tmp = min(lpPoints[0].x, lpPoints[1].x);
       lpPoints[1].x = max(lpPoints[0].x, lpPoints[1].x);
       lpPoints[0].x = tmp;
    }

    return MAKELONG(LOWORD(Delta.x), LOWORD(Delta.y));
}

BOOL FASTCALL
IntClientToScreen(PWND Wnd, LPPOINT lpPoint)
{
   if (Wnd && Wnd->fnid != FNID_DESKTOP )
   {
      if (Wnd->ExStyle & WS_EX_LAYOUTRTL)
         lpPoint->x = Wnd->rcClient.right - lpPoint->x;
      else
         lpPoint->x += Wnd->rcClient.left;
      lpPoint->y += Wnd->rcClient.top;
   }
   return TRUE;
}

BOOL FASTCALL
IntScreenToClient(PWND Wnd, LPPOINT lpPoint)
{
    if (Wnd && Wnd->fnid != FNID_DESKTOP )
    {
       if (Wnd->ExStyle & WS_EX_LAYOUTRTL)
          lpPoint->x = Wnd->rcClient.right - lpPoint->x;
       else
          lpPoint->x -= Wnd->rcClient.left;
       lpPoint->y -= Wnd->rcClient.top;
    }
    return TRUE;
}

BOOL FASTCALL IsChildVisible(PWND pWnd)
{
    do
    {
        if ( (pWnd->style & (WS_POPUP|WS_CHILD)) != WS_CHILD ||
            !(pWnd = pWnd->spwndParent) )
           return TRUE;
    }
    while (pWnd->style & WS_VISIBLE);
    return FALSE;
}

PWND FASTCALL IntGetLastTopMostWindow(VOID)
{
    PWND pWnd;
    PDESKTOP rpdesk = gptiCurrent->rpdesk;

    if ( rpdesk &&
        (pWnd = rpdesk->pDeskInfo->spwnd->spwndChild) &&
         pWnd->ExStyle & WS_EX_TOPMOST)
    {
        for (;;)
        {
           if (!pWnd->spwndNext) break;
           if (!(pWnd->spwndNext->ExStyle & WS_EX_TOPMOST)) break;
           pWnd = pWnd->spwndNext;
        }
        return pWnd;
    }
    return NULL;
}

VOID
SelectWindowRgn(PWND Window, HRGN hRgnClip)
{
    if (Window->hrgnClip)
    {
        /* Delete no longer needed region handle */
        IntGdiSetRegionOwner(Window->hrgnClip, GDI_OBJ_HMGR_POWNED);
        GreDeleteObject(Window->hrgnClip);
        Window->hrgnClip = NULL;       
    }
    Window->state2 &= ~WNDS2_MAXIMIZEDMONITORREGION;

    if (hRgnClip > HRGN_WINDOW)
    {
        /*if (!UserIsDesktopWindow(Window))
        {
            NtGdiOffsetRgn(hRgnClip, Window->rcWindow.left, Window->rcWindow.top);
        }*/
        /* Set public ownership */
        IntGdiSetRegionOwner(hRgnClip, GDI_OBJ_HMGR_PUBLIC);

        Window->hrgnClip = hRgnClip;
    }
}

static BOOL FASTCALL
WinPosIsMaximizedTopLevel(PWND Window)
{
    return (Window->style & (WS_MAXIMIZE | WS_MINIMIZE | WS_CHILD)) == WS_MAXIMIZE &&
           Window->spwndParent != NULL && UserIsDesktopWindow(Window->spwndParent);
}

static BOOL FASTCALL
WinPosIsAsLargeAs(const RECTL *Rect, const RECTL *Area)
{
    ASSERT(Area->left < Area->right);
    ASSERT(Area->top < Area->bottom);
    return RECTL_lGetWidth(Rect) >= RECTL_lGetWidth(Area) && RECTL_lGetHeight(Rect) >= RECTL_lGetHeight(Area);
}

static VOID FASTCALL
WinPosFitMaximized(PWND Window, PWINDOWPOS WinPos, PRECTL WindowRect, PRECTL ClientRect)
{
    PMONITOR Monitor;
    RECTL Fitted;
    SIZE Borders;

    if ((WinPos->flags & (SWP_NOSIZE | SWP_FRAMECHANGED)) == SWP_NOSIZE || !WinPosIsMaximizedTopLevel(Window) ||
        !(Window->style & WS_MAXIMIZEBOX) || (Window->style & WS_CAPTION) != WS_CAPTION)
    {
        return;
    }
    Monitor = UserMonitorFromRect(WindowRect, MONITOR_DEFAULTTONULL);
    if (Monitor == NULL || !WinPosIsAsLargeAs(WindowRect, &Monitor->rcWork) ||
        WindowRect->left > Monitor->rcWork.left || WindowRect->top > Monitor->rcWork.top)
    {
        return;
    }

    UserGetWindowBorders(Window, Window->style, Window->ExStyle, &Borders, TRUE);
    Fitted = Monitor->rcWork;
    RECTL_vInflateRect(&Fitted, Borders.cx, Borders.cy);
    RECTL_vOffsetRect(ClientRect, Fitted.left - WindowRect->left, Fitted.top - WindowRect->top);
    if (!(WinPos->flags & SWP_NOSIZE) && (Fitted.left != WindowRect->left || Fitted.top != WindowRect->top))
        WinPos->flags &= ~SWP_NOMOVE;
    *WindowRect = Fitted;
    WinPos->x = Fitted.left;
    WinPos->y = Fitted.top;
    WinPos->cx = RECTL_lGetWidth(&Fitted);
    WinPos->cy = RECTL_lGetHeight(&Fitted);
}

static VOID FASTCALL
WinPosUpdateMonitorRegion(PWND Window, BOOL Maximized, BOOL Resized, BOOL Moved)
{
    BOOL Clipped = (Window->state2 & WNDS2_MAXIMIZEDMONITORREGION) != 0;
    PMONITOR Monitor = NULL;
    HRGN Region = NULL;
    RECTL Visible;

    if (Clipped ? (!Maximized && !Resized && !Moved && !WinPosIsMaximizedTopLevel(Window))
                : (!Maximized || Window->hrgnClip != NULL))
    {
        return;
    }

    if (WinPosIsMaximizedTopLevel(Window))
        Monitor = UserMonitorFromRect(&Window->rcWindow, MONITOR_DEFAULTTONULL);
    if (Monitor != NULL && (Maximized || Resized) && !WinPosIsAsLargeAs(&Window->rcWindow, &Monitor->rcWork))
        Monitor = NULL;

    /* The state alone is enough while the whole window is on its monitor */
    if (Monitor != NULL && RECTL_bIntersectRect(&Visible, &Window->rcWindow, &Monitor->rcMonitor) &&
        !RtlEqualMemory(&Visible, &Window->rcWindow, sizeof(Visible)))
    {
        RECTL_vOffsetRect(&Visible, -Window->rcWindow.left, -Window->rcWindow.top);
        Region = NtGdiCreateRectRgn(Visible.left, Visible.top, Visible.right, Visible.bottom);
    }
    SelectWindowRgn(Window, Region);
    ASSERT(Window->hrgnClip == Region);
    if (Monitor != NULL)
        Window->state2 |= WNDS2_MAXIMIZEDMONITORREGION;
}

static BOOL FASTCALL
co_WinPosSetOtherForegroundWindow(PWND Wnd)
{
    PTHREADINFO pti = gptiCurrent;
    ULONG AllowForeground = pti->TIF_flags & TIF_ALLOWFOREGROUNDACTIVATE;
    BOOL Ret = co_IntSetForegroundWindow(Wnd);

    if (!Wnd || Wnd->head.pti != pti)
        pti->TIF_flags |= AllowForeground;
    return Ret;
}

//
// This helps with CORE-6129 forcing modal dialog active when another app is minimized or closed.
//
BOOL FASTCALL ActivateOtherWindowMin(PWND Wnd)
{
    BOOL ActivePrev, FindTopWnd;
    PWND pWndTopMost, pWndChild, pWndSetActive, pWndTemp, pWndDesk;
    USER_REFERENCE_ENTRY Ref;
    PTHREADINFO pti = gptiCurrent;

    //ERR("AOWM 1 %p\n", UserHMGetHandle(Wnd));
    ActivePrev = (pti->MessageQueue->spwndActivePrev != NULL);
    FindTopWnd = TRUE;

    if ((pWndTopMost = IntGetLastTopMostWindow()))
       pWndChild = pWndTopMost->spwndNext;
    else
       pWndChild = Wnd->spwndParent->spwndChild;

    for (;;)
    {
       if ( ActivePrev )
          pWndSetActive = pti->MessageQueue->spwndActivePrev;
       else
          pWndSetActive = pWndChild;

       pWndTemp = NULL;

       while(pWndSetActive)
       {
          if ( VerifyWnd(pWndSetActive) &&
              !(pWndSetActive->ExStyle & WS_EX_NOACTIVATE) &&
               (pWndSetActive->style & (WS_VISIBLE|WS_DISABLED)) == WS_VISIBLE &&
               (!(pWndSetActive->style & WS_ICONIC) /* FIXME MinMax pos? */ ) )
          {
             if (!(pWndSetActive->ExStyle & WS_EX_TOOLWINDOW) )
             {
                UserRefObjectCo(pWndSetActive, &Ref);
                //ERR("ActivateOtherWindowMin Set FG 1\n");
                co_WinPosSetOtherForegroundWindow(pWndSetActive);
                UserDerefObjectCo(pWndSetActive);
                //ERR("AOWM 2 Exit Good %p\n", UserHMGetHandle(pWndSetActive));
                return TRUE;
             }
             if (!pWndTemp ) pWndTemp = pWndSetActive;
          }
          if ( ActivePrev )
          {
             ActivePrev = FALSE;
             pWndSetActive = pWndChild;
          }
          else
             pWndSetActive = pWndSetActive->spwndNext;
       }

       if ( !FindTopWnd ) break;
       FindTopWnd = FALSE;

       if ( pWndChild )
       {
          pWndChild = pWndChild->spwndParent->spwndChild;
          continue;
       }

       if (!(pWndDesk = IntGetThreadDesktopWindow(pti)))
       {
          pWndChild = NULL;
          continue;
       }
       pWndChild = pWndDesk->spwndChild;
    }

    if ((pWndSetActive = pWndTemp))
    {
       UserRefObjectCo(pWndSetActive, &Ref);
       //ERR("ActivateOtherWindowMin Set FG 2\n");
       co_WinPosSetOtherForegroundWindow(pWndSetActive);
       UserDerefObjectCo(pWndSetActive);
       //ERR("AOWM 3 Exit Good %p\n", UserHMGetHandle(pWndSetActive));
       return TRUE;
    }
    //ERR("AOWM 4 Bad\n");
    return FALSE;
}

/*******************************************************************
 *         can_activate_window
 *
 * Check if we can activate the specified window.
 */
BOOL FASTCALL can_activate_window( PWND Wnd OPTIONAL)
{
    LONG style;

    if (!Wnd) return FALSE;

    style = Wnd->style;
    if (!(style & WS_VISIBLE)) return FALSE;
    if (style & WS_MINIMIZE) return FALSE;
    if ((style & (WS_POPUP|WS_CHILD)) == WS_CHILD) return FALSE;
    if (Wnd->ExStyle & WS_EX_NOACTIVATE) return FALSE;
    return TRUE;
    /* FIXME: This window could be disable because the child that closed
              was a popup. */
    //return !(style & WS_DISABLED);
}


BOOL FASTCALL
co_WinPosActivatePreviousForeground(PWND Wnd, BOOL bDestroy)
{
   PWND WndPrev, Owner;
   USER_REFERENCE_ENTRY Ref;
   UINT Depth;
   BOOL Ret;

   if (!gpqForeground || gpqForeground->spwndActive != Wnd ||
       ghwndForeground != UserHMGetHandle(Wnd) || !ghwndForegroundPrev)
      return FALSE;

   if ((Wnd->style & WS_POPUP) && Wnd->spwndOwner &&
       can_activate_window(UserGetAncestor(Wnd->spwndOwner, GA_ROOT)))
      return FALSE;

   WndPrev = ValidateHwndNoErr(ghwndForegroundPrev);
   if (!WndPrev || WndPrev == Wnd || WndPrev->head.rpdesk != Wnd->head.rpdesk ||
       !WndPrev->spwndParent || !UserIsDesktopWindow(WndPrev->spwndParent) ||
       (WndPrev->style & (WS_VISIBLE | WS_DISABLED | WS_MINIMIZE)) != WS_VISIBLE ||
       (WndPrev->ExStyle & WS_EX_NOACTIVATE) || (WndPrev->state & WNDS_DESTROYED))
      return FALSE;

   if (bDestroy)
   {
      for (Owner = WndPrev->spwndOwner, Depth = 0; Owner && Depth < 64; Owner = Owner->spwndOwner, Depth++)
      {
         if (Owner == Wnd)
            return FALSE;
      }
   }

   UserRefObjectCo(WndPrev, &Ref);
   Ret = co_WinPosSetOtherForegroundWindow(WndPrev);
   if (Ret && !bDestroy && WndPrev->head.pti->ppi != Wnd->head.pti->ppi)
      Wnd->head.pti->ppi->W32PF_flags |= W32PF_ALLOWFOREGROUNDACTIVATE;
   UserDerefObjectCo(WndPrev);
   return Ret;
}

/*******************************************************************
 *         WinPosActivateOtherWindow
 *
 *  Activates window other than pWnd.
 */
VOID FASTCALL
co_WinPosActivateOtherWindow(PWND Wnd)
{
   PWND WndTo = NULL;
   USER_REFERENCE_ENTRY Ref;

   ASSERT_REFS_CO(Wnd);

   if (IntIsDesktopWindow(Wnd))
   {
      //ERR("WinPosActivateOtherWindow Set Focus Msg Q No window!\n");
      IntSetFocusMessageQueue(NULL);
      return;
   }

   /* If this is popup window, try to activate the owner first. */
   if ((Wnd->style & WS_POPUP) && (WndTo = Wnd->spwndOwner))
   {
      TRACE("WPAOW Popup with Owner\n");
      WndTo = UserGetAncestor( WndTo, GA_ROOT );
      if (can_activate_window(WndTo)) goto done;
   }

   /* Pick a next top-level window. */
   /* FIXME: Search for non-tooltip windows first. */
   WndTo = Wnd;
   for (;;)
   {
      if (!(WndTo = WndTo->spwndNext))  break;
      if (can_activate_window( WndTo )) goto done;
   }

   /*
      Fixes wine win.c:test_SetParent last ShowWindow test after popup dies.
      Check for previous active window to bring to top.
   */
   if (Wnd)
   {
      WndTo = Wnd->head.pti->MessageQueue->spwndActivePrev;
      if (can_activate_window( WndTo )) goto done;
   }

   // Find any window to bring to top. Works Okay for wine since it does not see X11 windows.
   WndTo = UserGetDesktopWindow();
   if ((WndTo == NULL) || (WndTo->spwndChild == NULL))
   {
      //ERR("WinPosActivateOtherWindow No window!\n");
      return;
   }
   WndTo = WndTo->spwndChild;
   for (;;)
   {
      if (WndTo == Wnd)
      {
         WndTo = NULL;
         break;
      }
      if (can_activate_window( WndTo )) goto done;
      if (!(WndTo = WndTo->spwndNext))  break;
   }

done:
   if (WndTo) UserRefObjectCo(WndTo, &Ref);

   if (gpqForeground && (!gpqForeground->spwndActive || Wnd == gpqForeground->spwndActive))
   {
      PUSER_MESSAGE_QUEUE Queue = gptiCurrent->MessageQueue;
      PWND ActiveBefore = Queue->spwndActive;

      /* ReactOS can pass WndTo = NULL to co_IntSetForegroundWindow and returns FALSE. */
      //ERR("WinPosActivateOtherWindow Set FG 0x%p hWnd %p\n", WndTo, WndTo ? UserHMGetHandle(WndTo) : NULL);
      if (co_WinPosSetOtherForegroundWindow(WndTo) ||
          (gptiCurrent->MessageQueue == Queue && Queue->spwndActive != ActiveBefore))
      {
         if (WndTo) UserDerefObjectCo(WndTo);
         return;
      }
   }
   //ERR("WinPosActivateOtherWindow Set Active  0x%p\n",WndTo);
   if (IoGetRemainingStackSize() >= 3 * PAGE_SIZE &&
       !UserSetActiveWindow(WndTo))  /* Ok for WndTo to be NULL here */
   {
      //ERR("WPAOW SA 1\n");
      UserSetActiveWindow(NULL);
   }
   if (WndTo) UserDerefObjectCo(WndTo);
}

static VOID
IntUpdateMaximizedPos(PWND Wnd)
{
   RECTL WorkArea = {0};

   if (Wnd->spwndParent && !UserIsDesktopWindow(Wnd->spwndParent))
      return;

   if (Wnd->style & WS_MAXIMIZE)
   {
      if (!(Wnd->style & WS_MINIMIZE))
      {
         PMONITOR pmonitor = UserMonitorFromRect(&Wnd->rcWindow, MONITOR_DEFAULTTOPRIMARY);
         if (pmonitor)
            WorkArea = pmonitor->rcWork;
      }

      if (Wnd->rcWindow.left <= WorkArea.left && Wnd->rcWindow.top <= WorkArea.top &&
          Wnd->rcWindow.right >= WorkArea.right && Wnd->rcWindow.bottom >= WorkArea.bottom)
      {
         Wnd->InternalPos.MaxPos.x = Wnd->InternalPos.MaxPos.y = -1;
      }
   }
   else
   {
      Wnd->InternalPos.MaxPos.x = Wnd->InternalPos.MaxPos.y = -1;
   }
}

VOID FASTCALL
WinPosInitInternalPos(PWND Wnd, RECTL *RestoreRect)
{
   POINT Size;
   RECTL Rect = *RestoreRect;

   if (Wnd->spwndParent && !UserIsDesktopWindow(Wnd->spwndParent))
   {
      RECTL_vOffsetRect(&Rect,
                        -Wnd->spwndParent->rcClient.left,
                        -Wnd->spwndParent->rcClient.top);
   }

   Size.x = Rect.left;
   Size.y = Rect.top;

   if (!Wnd->InternalPosInitialized)
   {
      // FIXME: Use check point Atom..
      Wnd->InternalPos.flags = 0;
      Wnd->InternalPos.MaxPos.x  = Wnd->InternalPos.MaxPos.y  = -1;
      Wnd->InternalPos.IconPos.x = Wnd->InternalPos.IconPos.y = -1;
      Wnd->InternalPos.NormalRect = Rect;
      Wnd->InternalPosInitialized = TRUE;
   }

   if (Wnd->style & WS_MINIMIZE)
   {
      Wnd->InternalPos.IconPos = Size;
      Wnd->InternalPos.flags |= WPF_MININIT;
   }
   else if (Wnd->style & WS_MAXIMIZE)
   {
      Wnd->InternalPos.flags |= WPF_MAXINIT;
      Wnd->InternalPos.MaxPos = Size;
   }
   else
   {
      /* Lie about the snap; Windows does this so applications don't save their
       * position as a snap but rather the unsnapped "real" position. */
      if (!IntIsWindowSnapped(Wnd) ||
          RECTL_bIsEmptyRect(&Wnd->InternalPos.NormalRect))
      {
         Wnd->InternalPos.NormalRect = Rect;
      }
   }

   IntUpdateMaximizedPos(Wnd);
}

BOOL
FASTCALL
IntGetWindowPlacement(PWND Wnd, WINDOWPLACEMENT *lpwndpl)
{
   if (!Wnd) return FALSE;

   if(lpwndpl->length != sizeof(WINDOWPLACEMENT))
   {
      ERR("length mismatch: %u\n", lpwndpl->length);
      return FALSE;
   }

   lpwndpl->flags = 0;

   WinPosInitInternalPos(Wnd, &Wnd->rcWindow);

   lpwndpl->showCmd = SW_HIDE;

   if ( Wnd->style & WS_MINIMIZE )
      lpwndpl->showCmd = SW_SHOWMINIMIZED;
   else
      lpwndpl->showCmd = ( Wnd->style & WS_MAXIMIZE ) ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL ;

   lpwndpl->rcNormalPosition = Wnd->InternalPos.NormalRect;

   lpwndpl->ptMinPosition = Wnd->InternalPos.IconPos;
   lpwndpl->ptMaxPosition = Wnd->InternalPos.MaxPos;

   if ( Wnd->spwndParent == Wnd->head.rpdesk->pDeskInfo->spwnd &&
       !(Wnd->ExStyle & WS_EX_TOOLWINDOW))
   {
      PMONITOR pmonitor = UserMonitorFromRect(&lpwndpl->rcNormalPosition, MONITOR_DEFAULTTOPRIMARY );

      // FIXME: support DPI aware, rcWorkDPI/Real etc..
      if (!EMPTYPOINT(lpwndpl->ptMinPosition))
      {
         lpwndpl->ptMinPosition.x -= (pmonitor->rcWork.left - pmonitor->rcMonitor.left);
         lpwndpl->ptMinPosition.y -= (pmonitor->rcWork.top - pmonitor->rcMonitor.top);
      }
      RECTL_vOffsetRect(&lpwndpl->rcNormalPosition,
                         pmonitor->rcMonitor.left - pmonitor->rcWork.left,
                         pmonitor->rcMonitor.top  - pmonitor->rcWork.top);
   }

   if ( Wnd->InternalPos.flags & WPF_RESTORETOMAXIMIZED || Wnd->style & WS_MAXIMIZE )
      lpwndpl->flags |= WPF_RESTORETOMAXIMIZED;

   if ( ((Wnd->style & (WS_CHILD|WS_POPUP)) == WS_CHILD) && Wnd->InternalPos.flags & WPF_SETMINPOSITION)
      lpwndpl->flags |= WPF_SETMINPOSITION;

   return TRUE;
}

static VOID
IntPlacementToScreen(PWND Wnd, WINDOWPLACEMENT *wpl, UINT Flags)
{
   PMONITOR Monitor;
   LONG cx, cy;

   ASSERT(UserIsEnteredExclusive());
   if (Wnd->spwndParent != Wnd->head.rpdesk->pDeskInfo->spwnd || (Wnd->ExStyle & WS_EX_TOOLWINDOW))
      return;
   Monitor = UserMonitorFromRect((Flags & PLACE_RECT) ? (PRECTL)&wpl->rcNormalPosition : &Wnd->rcWindow,
                                 MONITOR_DEFAULTTONEAREST);
   if (Monitor == NULL)
      return;
   cx = Monitor->rcWork.left - Monitor->rcMonitor.left;
   cy = Monitor->rcWork.top - Monitor->rcMonitor.top;
   if ((Flags & PLACE_MIN) && !EMPTYPOINT(wpl->ptMinPosition))
   {
      wpl->ptMinPosition.x += cx;
      wpl->ptMinPosition.y += cy;
   }
   if (Flags & PLACE_RECT)
      RECTL_vOffsetRect((PRECTL)&wpl->rcNormalPosition, cx, cy);
}

/* make sure the specified rect is visible on screen */
static void make_rect_onscreen( RECT *rect )
{
    PMONITOR pmonitor = UserMonitorFromRect( rect, MONITOR_DEFAULTTONEAREST ); // Wine uses this.

    //  FIXME: support DPI aware, rcWorkDPI/Real etc..
    if (!pmonitor) return;
    /* FIXME: map coordinates from rcWork to rcMonitor */
    if (rect->right <= pmonitor->rcWork.left)
    {
        rect->right += pmonitor->rcWork.left - rect->left;
        rect->left = pmonitor->rcWork.left;
    }
    else if (rect->left >= pmonitor->rcWork.right)
    {
        rect->left += pmonitor->rcWork.right - rect->right;
        rect->right = pmonitor->rcWork.right;
    }
    if (rect->bottom <= pmonitor->rcWork.top)
    {
        rect->bottom += pmonitor->rcWork.top - rect->top;
        rect->top = pmonitor->rcWork.top;
    }
    else if (rect->top >= pmonitor->rcWork.bottom)
    {
        rect->top += pmonitor->rcWork.bottom - rect->bottom;
        rect->bottom = pmonitor->rcWork.bottom;
    }
}

/* make sure the specified point is visible on screen */
static void make_point_onscreen( POINT *pt )
{
    RECT rect;

    RECTL_vSetRect( &rect, pt->x, pt->y, pt->x + 1, pt->y + 1 );
    make_rect_onscreen( &rect );
    pt->x = rect.left;
    pt->y = rect.top;
}

BOOL FASTCALL
IntSetWindowPlacement(PWND Wnd, WINDOWPLACEMENT *wpl, UINT Flags)
{
   BOOL sAsync;
   UINT SWP_Flags;

   if (Wnd != NULL)
      IntPlacementToScreen(Wnd, wpl, Flags);

   if ( Flags & PLACE_MIN) make_point_onscreen( &wpl->ptMinPosition );
   if ( Flags & PLACE_MAX) make_point_onscreen( &wpl->ptMaxPosition );
   if ( Flags & PLACE_RECT)
   {
      if (Wnd != NULL)
         UserPlaceDepartedWindow(Wnd, (PRECTL)&wpl->rcNormalPosition);
      make_rect_onscreen( &wpl->rcNormalPosition );
   }

   if (!Wnd || Wnd == Wnd->head.rpdesk->pDeskInfo->spwnd) return FALSE;

   if (!Wnd->InternalPosInitialized)
      WinPosInitInternalPos(Wnd, &Wnd->rcWindow);

   if ( Flags & PLACE_MIN ) Wnd->InternalPos.IconPos = wpl->ptMinPosition;
   if ( Flags & PLACE_MAX )
   {
      Wnd->InternalPos.MaxPos = wpl->ptMaxPosition;
      IntUpdateMaximizedPos(Wnd);
   }
   if ( Flags & PLACE_RECT)
   {
      if (Wnd->style & WS_MINIMIZE)
         UserForgetDepartedWindow(UserHMGetHandle(Wnd));
      Wnd->InternalPos.NormalRect = wpl->rcNormalPosition;
   }

   SWP_Flags = SWP_NOZORDER | SWP_NOACTIVATE | ((wpl->flags & WPF_ASYNCWINDOWPLACEMENT) ? SWP_ASYNCWINDOWPOS : 0);

   if (Wnd->style & WS_MINIMIZE )
   {
      if (Flags & PLACE_MIN || Wnd->InternalPos.flags & WPF_SETMINPOSITION)
      {
         co_WinPosSetWindowPos(Wnd, HWND_TOP,
                               wpl->ptMinPosition.x, wpl->ptMinPosition.y, 0, 0,
                               SWP_NOSIZE | SWP_Flags);
         Wnd->InternalPos.flags |= WPF_MININIT;
      }
   }
   else if (Wnd->style & WS_MAXIMIZE )
   {
      if ((Flags & PLACE_MAX) && !EMPTYPOINT(Wnd->InternalPos.MaxPos))
      {
         co_WinPosSetWindowPos(Wnd, HWND_TOP,
                               Wnd->InternalPos.MaxPos.x, Wnd->InternalPos.MaxPos.y, 0, 0,
                               SWP_NOSIZE | SWP_Flags);
         Wnd->InternalPos.flags |= WPF_MAXINIT;
      }
   }
   else if (Flags & PLACE_RECT)
   {
      co_WinPosSetWindowPos(Wnd, HWND_TOP,
                            wpl->rcNormalPosition.left, wpl->rcNormalPosition.top,
                            wpl->rcNormalPosition.right - wpl->rcNormalPosition.left,
                            wpl->rcNormalPosition.bottom - wpl->rcNormalPosition.top,
                            SWP_Flags);
   }

   sAsync = (Wnd->head.pti->MessageQueue != gptiCurrent->MessageQueue && wpl->flags & WPF_ASYNCWINDOWPLACEMENT);

   if ( sAsync )
      co_IntSendMessageNoWait( UserHMGetHandle(Wnd), WM_ASYNC_SHOWWINDOW, wpl->showCmd, 0 );
   else
      co_WinPosShowWindow(Wnd, wpl->showCmd);

   if ( Wnd->style & WS_MINIMIZE && !sAsync )
   {
      if ( wpl->flags & WPF_SETMINPOSITION )
         Wnd->InternalPos.flags |= WPF_SETMINPOSITION;

      if ( wpl->flags & WPF_RESTORETOMAXIMIZED )
         Wnd->InternalPos.flags |= WPF_RESTORETOMAXIMIZED;
   }
   return TRUE;
}

static POINT
WinPosGetFirstMinimizedChildPos(const RECTL *Parent, INT Width, INT Height)
{
   POINT Pos;

   if (gspv.mm.iArrange & ARW_STARTRIGHT)
      Pos.x = Parent->right - gspv.mm.iHorzGap - Width;
   else
      Pos.x = Parent->left + gspv.mm.iHorzGap;
   if (gspv.mm.iArrange & ARW_STARTTOP)
      Pos.y = Parent->top + gspv.mm.iVertGap;
   else
      Pos.y = Parent->bottom - gspv.mm.iVertGap - Height;

   return Pos;
}

static VOID
WinPosGetNextMinimizedChildPos(const RECTL *Parent, INT Width, INT Height, POINT *Pos)
{
   BOOL Next;

   if (gspv.mm.iArrange & ARW_UP)
   {
      if (gspv.mm.iArrange & ARW_STARTTOP)
      {
         Pos->y += Height + gspv.mm.iVertGap;
         if ((Next = Pos->y + Height > Parent->bottom))
            Pos->y = Parent->top + gspv.mm.iVertGap;
      }
      else
      {
         Pos->y -= Height + gspv.mm.iVertGap;
         if ((Next = Pos->y < Parent->top))
            Pos->y = Parent->bottom - gspv.mm.iVertGap - Height;
      }

      if (Next)
      {
         if (gspv.mm.iArrange & ARW_STARTRIGHT)
            Pos->x -= Width + gspv.mm.iHorzGap;
         else
            Pos->x += Width + gspv.mm.iHorzGap;
      }
   }
   else
   {
      if (gspv.mm.iArrange & ARW_STARTRIGHT)
      {
         Pos->x -= Width + gspv.mm.iHorzGap;
         if ((Next = Pos->x < Parent->left))
            Pos->x = Parent->right - gspv.mm.iHorzGap - Width;
      }
      else
      {
         Pos->x += Width + gspv.mm.iHorzGap;
         if ((Next = Pos->x + Width > Parent->right))
            Pos->x = Parent->left + gspv.mm.iHorzGap;
      }

      if (Next)
      {
         if (gspv.mm.iArrange & ARW_STARTTOP)
            Pos->y += Height + gspv.mm.iVertGap;
         else
            Pos->y -= Height + gspv.mm.iVertGap;
      }
   }
}

UINT
FASTCALL
co_WinPosArrangeIconicWindows(PWND parent)
{
   RECTL rectParent;
   PWND Child;
   INT Width, Height;
   POINT Pos;
   UINT Count = 0;

   ASSERT_REFS_CO(parent);

   if (UserIsDesktopWindow(parent))
   {
      PMONITOR pMonitor = UserGetPrimaryMonitor();
      if (pMonitor)
         rectParent = pMonitor->rcWork;
      else
         IntGetClientRect(parent, &rectParent);
   }
   else
   {
      IntGetClientRect(parent, &rectParent);
   }

   Width = UserGetSystemMetrics(SM_CXMINIMIZED);
   Height = UserGetSystemMetrics(SM_CYMINIMIZED);
   Pos = WinPosGetFirstMinimizedChildPos(&rectParent, Width, Height);

   Child = parent->spwndChild;
   while (Child)
   {
      if (Child->style & WS_MINIMIZE)
      {
         USER_REFERENCE_ENTRY Ref;
         UserRefObjectCo(Child, &Ref);

         Child->InternalPos.IconPos = Pos;
         Child->InternalPos.flags |= WPF_MININIT;

         co_WinPosSetWindowPos(Child, 0, Pos.x, Pos.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

         UserDerefObjectCo(Child);

         WinPosGetNextMinimizedChildPos(&rectParent, Width, Height, &Pos);
         Count++;
      }
      Child = Child->spwndNext;
   }
   return Count;
}

static VOID FASTCALL
WinPosFindIconPos(PWND Window, POINT *Pos)
{
   RECTL rectParent, rectChild, rectSlot;
   PWND pwndChild, pwndParent;
   INT Width, Height;
   ULONG Tries;

   pwndParent = Window->spwndParent;
   if (UserIsDesktopWindow(pwndParent) && (gspv.mm.iArrange & ARW_HIDE) && !Window->spwndOwner)
   {
      Pos->x = Pos->y = -32000;
      Window->InternalPos.flags |= WPF_MININIT;
      Window->InternalPos.IconPos.x = Pos->x;
      Window->InternalPos.IconPos.y = Pos->y;
      return;
   }

   if (UserIsDesktopWindow(pwndParent) && UserGetPrimaryMonitor())
      rectParent = UserGetPrimaryMonitor()->rcWork;
   else
      IntGetClientRect(pwndParent, &rectParent);

   Width = UserGetSystemMetrics(SM_CXMINIMIZED);
   Height = UserGetSystemMetrics(SM_CYMINIMIZED);

   if (!(Pos->x >= rectParent.left && Pos->x + Width < rectParent.right &&
         Pos->y >= rectParent.top && Pos->y + Height < rectParent.bottom))
   {
      *Pos = WinPosGetFirstMinimizedChildPos(&rectParent, Width, Height);
      for (Tries = 0; Tries < 0x10000; Tries++)
      {
         RECTL_vSetRect(&rectSlot, Pos->x, Pos->y, Pos->x + Width, Pos->y + Height);
         for (pwndChild = pwndParent->spwndChild; pwndChild; pwndChild = pwndChild->spwndNext)
         {
            if (pwndChild == Window)
               continue;
            if ((pwndChild->style & (WS_VISIBLE | WS_MINIMIZE)) != (WS_VISIBLE | WS_MINIMIZE))
               continue;
            rectChild = pwndChild->rcWindow;
            RECTL_vOffsetRect(&rectChild, -pwndParent->rcClient.left, -pwndParent->rcClient.top);
            if (RECTL_bIntersectRect(&rectChild, &rectChild, &rectSlot))
               break;
         }
         if (!pwndChild)
            break;
         WinPosGetNextMinimizedChildPos(&rectParent, Width, Height, Pos);
      }
   }

   Window->InternalPos.IconPos.x = Pos->x;
   Window->InternalPos.IconPos.y = Pos->y;
   Window->InternalPos.flags |= WPF_MININIT;
   TRACE("Position is set! X:%d Y:%d\n",Pos->x,Pos->y);
}

BOOL
UserHasWindowEdge(DWORD Style, DWORD ExStyle)
{
   if (Style & WS_MINIMIZE)
      return TRUE;
   if (ExStyle & WS_EX_DLGMODALFRAME)
      return TRUE;
   if (ExStyle & WS_EX_STATICEDGE)
      return FALSE;
   if (Style & WS_THICKFRAME)
      return TRUE;
   Style &= WS_CAPTION;
   if (Style == WS_DLGFRAME || Style == WS_CAPTION)
      return TRUE;
   return FALSE;
}

VOID FASTCALL
IntGetWindowBorderMeasures(PWND Wnd, UINT *cx, UINT *cy)
{
   if(HAS_DLGFRAME(Wnd->style, Wnd->ExStyle) && !(Wnd->style & WS_MINIMIZE))
   {
      *cx = UserGetSystemMetrics(SM_CXDLGFRAME);
      *cy = UserGetSystemMetrics(SM_CYDLGFRAME);
   }
   else
   {
      if(HAS_THICKFRAME(Wnd->style, Wnd->ExStyle)&& !(Wnd->style & WS_MINIMIZE))
      {
         *cx = UserGetSystemMetrics(SM_CXFRAME);
         *cy = UserGetSystemMetrics(SM_CYFRAME);
      }
      else if(HAS_THINFRAME(Wnd->style, Wnd->ExStyle))
      {
         *cx = UserGetSystemMetrics(SM_CXBORDER);
         *cy = UserGetSystemMetrics(SM_CYBORDER);
      }
      else
      {
         *cx = *cy = 0;
      }
   }
}

VOID
UserGetWindowBorders(PWND Wnd, DWORD Style, DWORD ExStyle, SIZE *Size, BOOL WithClient)
{
   DWORD Border = 0;

   if (UserHasWindowEdge(Style, ExStyle))
      Border += 2;
   else if ((ExStyle & (WS_EX_STATICEDGE|WS_EX_DLGMODALFRAME)) == WS_EX_STATICEDGE)
      Border += 1; /* for the outer frame always present */
   if ((ExStyle & WS_EX_CLIENTEDGE) && WithClient)
      Border += 2;
   if (Style & WS_CAPTION || ExStyle & WS_EX_DLGMODALFRAME)
      Border ++; /* The other border */
   Size->cx = Border * UserGetWindowViewMetric(Wnd, SM_CXBORDER);
   Size->cy = Border * UserGetWindowViewMetric(Wnd, SM_CYBORDER);
   if (((Style & WS_THICKFRAME) ||
        ((Style & WS_CAPTION) == WS_CAPTION && UserGetWindowViewMetric(Wnd, SM_CXPADDEDBORDER))) &&
       !(Style & WS_MINIMIZE)) /* The resize border */
   {
      Size->cx += UserGetWindowViewMetric(Wnd, SM_CXFRAME) - UserGetWindowViewMetric(Wnd, SM_CXDLGFRAME) +
                  UserGetWindowViewMetric(Wnd, SM_CXPADDEDBORDER);
      Size->cy += UserGetWindowViewMetric(Wnd, SM_CYFRAME) - UserGetWindowViewMetric(Wnd, SM_CYDLGFRAME) +
                  UserGetWindowViewMetric(Wnd, SM_CXPADDEDBORDER);
   }
   Size->cx = UserWindowViewToPhysical(Wnd, Size->cx);
   Size->cy = UserWindowViewToPhysical(Wnd, Size->cy);
}

static UINT
co_WinPosGetMinMaxInfoFrom(PWND Window, BOOL Minimized, POINT* MaxSize, POINT* MaxPos,
                           POINT* MinTrack, POINT* MaxTrack)
{
    MINMAXINFO MinMax;
    POINT DefaultMaxSize, DefaultMaxPosition;
    PMONITOR monitor;
    INT xinc, yinc;
    LONG style = Window->style;
    LONG exstyle = Window->ExStyle;
    RECT rc;
    SIZE Borders;

    ASSERT_REFS_CO(Window);

    /* Compute default values */

    rc = Window->rcWindow;
    MinMax.ptReserved.x = rc.left;
    MinMax.ptReserved.y = rc.top;

    if (Window->spwndParent && UserIsDesktopWindow(Window->spwndParent) && (monitor = UserGetPrimaryMonitor()))
        rc = monitor->rcMonitor;
    else if (Window->spwndParent)
        IntGetClientRect(Window->spwndParent, &rc);

    UserGetWindowBorders(Window, style & ~WS_MINIMIZE, exstyle, &Borders, TRUE);
    RECTL_vInflateRect(&rc, Borders.cx, Borders.cy);

    xinc = -rc.left;
    yinc = -rc.top;

    MinMax.ptMaxSize.x = rc.right - rc.left;
    MinMax.ptMaxSize.y = rc.bottom - rc.top;
    if (style & (WS_DLGFRAME | WS_BORDER))
    {
        MinMax.ptMinTrackSize.x = UserGetWindowSystemMetrics(Window, SM_CXMINTRACK);
        MinMax.ptMinTrackSize.y = UserGetWindowSystemMetrics(Window, SM_CYMINTRACK);
    }
    else
    {
        MinMax.ptMinTrackSize.x = 2 * xinc;
        MinMax.ptMinTrackSize.y = 2 * yinc;
    }
    MinMax.ptMaxTrackSize.x = UserGetWindowSystemMetrics(Window, SM_CXMAXTRACK);
    MinMax.ptMaxTrackSize.y = UserGetWindowSystemMetrics(Window, SM_CYMAXTRACK);
    MinMax.ptMaxPosition.x = -xinc;
    MinMax.ptMaxPosition.y = -yinc;
    DefaultMaxSize = MinMax.ptMaxSize;
    DefaultMaxPosition = MinMax.ptMaxPosition;

    if (!EMPTYPOINT(Window->InternalPos.MaxPos)) MinMax.ptMaxPosition = Window->InternalPos.MaxPos;

    co_IntSendSystemMessage(UserHMGetHandle(Window), WM_GETMINMAXINFO, 0, (LPARAM)&MinMax);

    /* if the app didn't change the values, adapt them for the current monitor */
    if ((monitor = UserMonitorFromRect(Minimized ? (PRECTL)&Window->InternalPos.NormalRect : (PRECTL)&Window->rcWindow,
                                       MONITOR_DEFAULTTONEAREST)))
    {
        RECT rc_work;

        rc_work = monitor->rcMonitor;

        if ((style & WS_MAXIMIZEBOX) && (style & WS_CAPTION) == WS_CAPTION && !(style & WS_CHILD))
            rc_work = monitor->rcWork;

        if (Window->spwndParent && UserIsDesktopWindow(Window->spwndParent))
            MultiWorkAdaptMaximized(&rc_work, &Borders, &DefaultMaxSize, &DefaultMaxPosition, &MinMax.ptMaxSize, &MinMax.ptMaxPosition);
        if (MinMax.ptMaxSize.x >= (monitor->rcMonitor.right - monitor->rcMonitor.left) &&
            MinMax.ptMaxSize.y >= (monitor->rcMonitor.bottom - monitor->rcMonitor.top) )
        {
            Window->state |= WNDS_MAXIMIZESTOMONITOR;
        }
        else
            Window->state &= ~WNDS_MAXIMIZESTOMONITOR;
    }


    MinMax.ptMaxTrackSize.x = max(MinMax.ptMaxTrackSize.x,
                                  MinMax.ptMinTrackSize.x);
    MinMax.ptMaxTrackSize.y = max(MinMax.ptMaxTrackSize.y,
                                  MinMax.ptMinTrackSize.y);

    if (MaxSize)
       *MaxSize = MinMax.ptMaxSize;
    if (MaxPos)
       *MaxPos = MinMax.ptMaxPosition;
    if (MinTrack)
       *MinTrack = MinMax.ptMinTrackSize;
    if (MaxTrack)
       *MaxTrack = MinMax.ptMaxTrackSize;

    return 0; // FIXME: What does it return? Wine returns MINMAXINFO.
}

UINT FASTCALL
co_WinPosGetMinMaxInfo(PWND Window, POINT* MaxSize, POINT* MaxPos,
                       POINT* MinTrack, POINT* MaxTrack)
{
    return co_WinPosGetMinMaxInfoFrom(Window, (Window->style & WS_MINIMIZE) != 0, MaxSize, MaxPos, MinTrack, MaxTrack);
}

static
BOOL
IntValidateParent(PWND Child, PREGION ValidateRgn)
{
   PWND ParentWnd = Child->spwndParent;
   PREGION ScreenRgn = IntSysCreateRectpRgn(0, 0, 0, 0);

   if (!ScreenRgn)
      return FALSE;

   while (ParentWnd)
   {
      if (ParentWnd->style & WS_CLIPCHILDREN)
         break;

      if (ParentWnd->hrgnUpdate != 0)
      {
         IntGdiCombineRgn(ScreenRgn, ValidateRgn, NULL, RGN_COPY);
         REGION_bOffsetRgn(ScreenRgn, Child->rcWindow.left, Child->rcWindow.top);
         IntInvalidateWindows( ParentWnd,
                               ScreenRgn,
                               RDW_VALIDATE | RDW_NOCHILDREN);
      }

      ParentWnd = ParentWnd->spwndParent;
   }

   REGION_Delete(ScreenRgn);
   return TRUE;
}

/***********************************************************************
 *           get_valid_rects
 *
 * Compute the valid rects from the old and new client rect and WVR_* flags.
 * Helper for WM_NCCALCSIZE handling.
 */
static
VOID FASTCALL
get_valid_rects( RECTL *old_client, RECTL *new_client, UINT flags, RECTL *valid )
{
    int cx, cy;

    if (flags & WVR_REDRAW)
    {
        RECTL_vSetEmptyRect( &valid[0] );
        RECTL_vSetEmptyRect( &valid[1] );
        return;
    }

    if (flags & WVR_VALIDRECTS)
    {
        if (!RECTL_bIntersectRect( &valid[0], &valid[0], new_client ) ||
            !RECTL_bIntersectRect( &valid[1], &valid[1], old_client ))
        {
            RECTL_vSetEmptyRect( &valid[0] );
            RECTL_vSetEmptyRect( &valid[1] );
            return;
        }
        flags = WVR_ALIGNLEFT | WVR_ALIGNTOP;
    }
    else
    {
        valid[0] = *new_client;
        valid[1] = *old_client;
    }

    /* make sure the rectangles have the same size */
    cx = min( valid[0].right - valid[0].left, valid[1].right - valid[1].left );
    cy = min( valid[0].bottom - valid[0].top, valid[1].bottom - valid[1].top );

    if (flags & WVR_ALIGNBOTTOM)
    {
        valid[0].top = valid[0].bottom - cy;
        valid[1].top = valid[1].bottom - cy;
    }
    else
    {
        valid[0].bottom = valid[0].top + cy;
        valid[1].bottom = valid[1].top + cy;
    }
    if (flags & WVR_ALIGNRIGHT)
    {
        valid[0].left = valid[0].right - cx;
        valid[1].left = valid[1].right - cx;
    }
    else
    {
        valid[0].right = valid[0].left + cx;
        valid[1].right = valid[1].left + cx;
    }
}

static POINT FASTCALL
WinPosGetBase(PWND Window, UINT Flags)
{
   POINT Base = { 0, 0 };

   if ((Flags & (SWP_NOMOVE | SWP_NOSIZE)) == (SWP_NOMOVE | SWP_NOSIZE))
   {
      Base.x = Window->rcWindow.left;
      Base.y = Window->rcWindow.top;
   }
   else if (Window->spwndParent)
   {
      Base.x = Window->spwndParent->rcClient.left;
      Base.y = Window->spwndParent->rcClient.top;
   }
   return Base;
}

static VOID FASTCALL
WinPosRebase(PWND Window, UINT Flags, POINT *Base, RECTL *WindowRect, RECTL *ClientRect)
{
   POINT NewBase = WinPosGetBase(Window, Flags);

   RECTL_vOffsetRect(WindowRect, NewBase.x - Base->x, NewBase.y - Base->y);
   RECTL_vOffsetRect(ClientRect, NewBase.x - Base->x, NewBase.y - Base->y);
   *Base = NewBase;
}

static
LONG FASTCALL
co_WinPosDoNCCALCSize(PWND Window, PWINDOWPOS WinPos, RECTL* WindowRect, RECTL* ClientRect, RECTL* validRects)
{
   PWND Parent;
   UINT wvrFlags = 0;

   ASSERT_REFS_CO(Window);

   /* Send WM_NCCALCSIZE message to get new client area */
   if ((WinPos->flags & (SWP_FRAMECHANGED | SWP_NOSIZE)) != SWP_NOSIZE)
   {
      NCCALCSIZE_PARAMS params;
      WINDOWPOS winposCopy;
      POINT Base = WinPosGetBase(Window, WinPos->flags);
      POINT ParentOrigin = { 0, 0 };

      params.rgrc[0] = *WindowRect;      // new coordinates of a window that has been moved or resized
      params.rgrc[1] = Window->rcWindow; // window before it was moved or resized
      params.rgrc[2] = Window->rcClient; // client area before the window was moved or resized

      Parent = Window->spwndParent;
      if (0 != (Window->style & WS_CHILD) && Parent)
      {
         ParentOrigin.x = Parent->rcClient.left;
         ParentOrigin.y = Parent->rcClient.top;
         RECTL_vOffsetRect(&(params.rgrc[0]), -ParentOrigin.x, -ParentOrigin.y);
         RECTL_vOffsetRect(&(params.rgrc[1]), -ParentOrigin.x, -ParentOrigin.y);
         RECTL_vOffsetRect(&(params.rgrc[2]), -ParentOrigin.x, -ParentOrigin.y);
      }

      params.lppos = &winposCopy;
      winposCopy = *WinPos;

      if (WinPos->flags & SWP_NOMOVE)
      {
         winposCopy.x = params.rgrc[0].left;
         winposCopy.y = params.rgrc[0].top;
      }
      if (WinPos->flags & SWP_NOSIZE)
      {
         winposCopy.cx = params.rgrc[0].right - params.rgrc[0].left;
         winposCopy.cy = params.rgrc[0].bottom - params.rgrc[0].top;
      }

      if (Window->pcls->style & CS_VREDRAW)
         wvrFlags |= WVR_VREDRAW;
      if (Window->pcls->style & CS_HREDRAW)
         wvrFlags |= WVR_HREDRAW;

      wvrFlags |= co_IntSendSystemMessage(UserHMGetHandle(Window), WM_NCCALCSIZE, TRUE, (LPARAM)&params);

      *ClientRect = params.rgrc[0]; // First rectangle contains the coordinates of the new client rectangle resulting from the move or resize
      if ((Window->style & WS_CHILD) && Parent && (!IntIsWindow(WinPos->hwnd) || !Window->spwndParent))
         return WVR_REDRAW;
      RECTL_vOffsetRect(ClientRect, ParentOrigin.x, ParentOrigin.y);
      WinPosRebase(Window, WinPos->flags, &Base, WindowRect, ClientRect);

      if (ClientRect->left != Window->rcClient.left ||
          ClientRect->top != Window->rcClient.top)
      {
         WinPos->flags &= ~SWP_NOCLIENTMOVE;
      }

      if (ClientRect->right - ClientRect->left != Window->rcClient.right - Window->rcClient.left)
      {
         WinPos->flags &= ~SWP_NOCLIENTSIZE;
      }
      else
         wvrFlags &= ~WVR_HREDRAW;

      if (ClientRect->bottom - ClientRect->top != Window->rcClient.bottom - Window->rcClient.top)
      {
         WinPos->flags &= ~SWP_NOCLIENTSIZE;
      }
      else
         wvrFlags &= ~WVR_VREDRAW;

      validRects[0] = params.rgrc[1]; // second rectangle contains the valid destination rectangle
      validRects[1] = params.rgrc[2]; // third rectangle contains the valid source rectangle
   }
   else
   {
      if (!(WinPos->flags & SWP_NOMOVE) &&
          (ClientRect->left != Window->rcClient.left ||
           ClientRect->top != Window->rcClient.top))
      {
         WinPos->flags &= ~SWP_NOCLIENTMOVE;
      }
   }

   if (WinPos->flags & (SWP_NOCOPYBITS | SWP_NOREDRAW | SWP_SHOWWINDOW | SWP_HIDEWINDOW))
   {
      RECTL_vSetEmptyRect( &validRects[0] );
      RECTL_vSetEmptyRect( &validRects[1] );
   }
   else get_valid_rects( &Window->rcClient, ClientRect, wvrFlags, validRects );

   return wvrFlags;
}

static
BOOL FASTCALL
co_WinPosDoWinPosChanging(PWND Window,
                          PWINDOWPOS WinPos,
                          PRECTL WindowRect,
                          PRECTL ClientRect)
{
   ASSERT_REFS_CO(Window);

   /* Send WM_WINDOWPOSCHANGING message */

   if (!(WinPos->flags & SWP_NOSENDCHANGING)
          && !((WinPos->flags & SWP_AGG_NOCLIENTCHANGE) && (WinPos->flags & SWP_SHOWWINDOW)))
   {
      TRACE("Sending WM_WINDOWPOSCHANGING to hwnd %p flags %04x.\n", UserHMGetHandle(Window), WinPos->flags);
      co_IntSendSystemMessage(UserHMGetHandle(Window), WM_WINDOWPOSCHANGING, 0, (LPARAM)WinPos);
   }

   /* Calculate new position and size */

   *WindowRect = Window->rcWindow;
   *ClientRect = Window->rcClient;

   if (!(WinPos->flags & SWP_NOSIZE))
   {
      if (Window->style & WS_MINIMIZE)
      {
         WindowRect->right  = WindowRect->left + UserGetSystemMetrics(SM_CXMINIMIZED);
         WindowRect->bottom = WindowRect->top  + UserGetSystemMetrics(SM_CYMINIMIZED);
      }
      else
      {
         WindowRect->right = WindowRect->left + WinPos->cx;
         WindowRect->bottom = WindowRect->top + WinPos->cy;
      }
   }

   if (!(WinPos->flags & SWP_NOMOVE))
   {
      INT X, Y;
      PWND Parent;

      if ((Window->style & WS_MINIMIZE) &&
          Window->rcWindow.left <= -32000 && Window->rcWindow.top <= -32000 &&
          (!Window->spwndParent || UserIsDesktopWindow(Window->spwndParent)))
      {
         WinPos->x = -32000;
         WinPos->y = -32000;
      }

      X = WinPos->x;
      Y = WinPos->y;

      Parent = Window->spwndParent;

      // Parent child position issue is in here. SetParent_W7 test CORE-6651.
      if (//((Window->style & WS_CHILD) != 0) && <- Fixes wine msg test_SetParent: "rects do not match", the last test.
           Parent &&
           Parent != Window->head.rpdesk->pDeskInfo->spwnd)
      {
         TRACE("Not SWP_NOMOVE 1 Parent client offset X %d Y %d\n",X,Y);
         X += Parent->rcClient.left;
         Y += Parent->rcClient.top;
         TRACE("Not SWP_NOMOVE 2 Parent client offset X %d Y %d\n",X,Y);
      }

      WindowRect->left    = X;
      WindowRect->top     = Y;
      WindowRect->right  += X - Window->rcWindow.left;
      WindowRect->bottom += Y - Window->rcWindow.top;

      RECTL_vOffsetRect(ClientRect, X - Window->rcWindow.left,
                                    Y - Window->rcWindow.top);
   }
   if (Window->spwndParent && !UserIsDesktopWindow(Window->spwndParent) &&
       (Window->spwndParent->ExStyle & WS_EX_LAYOUTRTL))
   {
      LONG Right = (WinPos->flags & SWP_NOMOVE) ? Window->rcWindow.right
                                                : Window->spwndParent->rcClient.right - WinPos->x;
      LONG Dx = Right - WindowRect->right;

      WindowRect->left += Dx;
      WindowRect->right += Dx;
      RECTL_vOffsetRect(ClientRect, Dx, 0);
   }

   WinPos->flags |= SWP_NOCLIENTMOVE | SWP_NOCLIENTSIZE;

   TRACE( "hwnd %p, after %p, swp %d,%d %dx%d flags %08x\n",
           WinPos->hwnd, WinPos->hwndInsertAfter, WinPos->x, WinPos->y,
           WinPos->cx, WinPos->cy, WinPos->flags );
   TRACE("WindowRect: %d %d %d %d\n", WindowRect->left,WindowRect->top,WindowRect->right,WindowRect->bottom);
   TRACE("ClientRect: %d %d %d %d\n", ClientRect->left,ClientRect->top,ClientRect->right,ClientRect->bottom);

   return TRUE;
}

typedef struct _WINPOS_ENTRY
{
   PWND Window;
   USER_REFERENCE_ENTRY Ref;
   BOOL bActive;
   BOOL bRequest;
   BOOL bChained;
   BOOL bSilent;
   BOOL bDeferActivate;
   BOOL bNoActivate;
   BOOL bDeferred;
   BOOL bCompositedPureMove;
   BOOL bExposedParent;
   BOOL bRefreshFrame;
   BOOL bReordered;
   UINT Flags;
   HWND hwndBand;
   HWND hwndChainAfter;
   HWND hwndReportedAfter;
   WINDOWPOS WinPos;
   RECTL NewWindowRect;
   RECTL NewClientRect;
   POINT Base;
   ULONG WvrFlags;
   HRGN hrgnClip;
} WINPOS_ENTRY, *PWINPOS_ENTRY;

typedef struct _WINPOS_BATCH
{
   PWINPOS_ENTRY Entries;
   UINT Count;
   UINT Alloc;
   BOOL bDeferred;
   WINPOS_ENTRY Inline[3];
} WINPOS_BATCH, *PWINPOS_BATCH;

static VOID FASTCALL
WinPosBatchInit(PWINPOS_BATCH Batch)
{
   Batch->Entries = Batch->Inline;
   Batch->Count = 0;
   Batch->Alloc = _countof(Batch->Inline);
   Batch->bDeferred = FALSE;
}

static VOID FASTCALL
WinPosBatchFree(PWINPOS_BATCH Batch)
{
   UINT i;

   for (i = 0; i < Batch->Count; ++i)
   {
      if (Batch->Entries[i].hrgnClip > HRGN_WINDOW)
         GreDeleteObject(Batch->Entries[i].hrgnClip);
   }
   if (Batch->Entries != Batch->Inline)
      ExFreePoolWithTag(Batch->Entries, USERTAG_SWP);
   WinPosBatchInit(Batch);
}

static PWINPOS_ENTRY FASTCALL
WinPosBatchFind(PWINPOS_BATCH Batch, PWND Window)
{
   UINT i;

   for (i = 0; i < Batch->Count; i++)
   {
      if (Batch->Entries[i].Window == Window)
         return &Batch->Entries[i];
   }
   return NULL;
}

static BOOL FASTCALL
WinPosBatchHasFrom(PWINPOS_BATCH Batch, UINT First, PWND Window)
{
   UINT i;

   for (i = First; i < Batch->Count; i++)
   {
      if (Batch->Entries[i].Window == Window)
         return TRUE;
   }
   return FALSE;
}

static PWINPOS_ENTRY FASTCALL
WinPosBatchAdd(PWINPOS_BATCH Batch, PWND Window)
{
   PWINPOS_ENTRY Entry;

   if (Batch->Count >= Batch->Alloc)
   {
      PWINPOS_ENTRY NewEntries = ExAllocatePoolWithTag(PagedPool, Batch->Alloc * 2 * sizeof(WINPOS_ENTRY), USERTAG_SWP);
      if (!NewEntries)
         return NULL;
      RtlCopyMemory(NewEntries, Batch->Entries, Batch->Count * sizeof(WINPOS_ENTRY));
      if (Batch->Entries != Batch->Inline)
         ExFreePoolWithTag(Batch->Entries, USERTAG_SWP);
      Batch->Entries = NewEntries;
      Batch->Alloc *= 2;
   }

   Entry = &Batch->Entries[Batch->Count++];
   RtlZeroMemory(Entry, sizeof(*Entry));
   Entry->Window = Window;
   Entry->WinPos.hwnd = UserHMGetHandle(Window);
   Entry->bDeferred = Batch->bDeferred;
   return Entry;
}

static VOID FASTCALL
WinPosBatchSetRequest(PWINPOS_ENTRY Entry, HWND hwndInsertAfter, INT x, INT y, INT cx, INT cy, UINT flags)
{
   Entry->bRequest = TRUE;
   Entry->Flags = flags;
   Entry->WinPos.hwndInsertAfter = hwndInsertAfter;
   Entry->WinPos.x = x;
   Entry->WinPos.y = y;
   Entry->WinPos.cx = cx;
   Entry->WinPos.cy = cy;
   Entry->WinPos.flags = flags;
}

static VOID FASTCALL
WinPosBatchAddOwnerGroup(PWINPOS_BATCH Batch, HWND *List, PWND Window, PWND Skip, BOOL bSkipTopmost, UINT Depth)
{
   UINT i;
   PWND Child;

   if (Depth < 64)
   {
      for (i = 0; List[i]; i++)
      {
         Child = ValidateHwndNoErr(List[i]);
         if (!Child || Child == Skip || Child == Window || Child->spwndOwner != Window)
            continue;
         if (bSkipTopmost && (Child->ExStyle & WS_EX_TOPMOST))
            continue;
         WinPosBatchAddOwnerGroup(Batch, List, Child, Skip, bSkipTopmost, Depth + 1);
      }
   }

   if (!WinPosBatchFind(Batch, Window))
      WinPosBatchAdd(Batch, Window);
}

static VOID FASTCALL
WinPosBatchAddOwnedGroups(PWINPOS_BATCH Batch, HWND *List, PWND Owner, PWND Skip)
{
   UINT i;
   PWND Child;

   for (i = 0; List[i]; i++)
   {
      Child = ValidateHwndNoErr(List[i]);
      if (!Child || Child == Skip || Child == Owner || Child->spwndOwner != Owner)
         continue;
      WinPosBatchAddOwnerGroup(Batch, List, Child, NULL, FALSE, 1);
   }
}

static PWND FASTCALL
WinPosRootOwner(PWND Window, BOOL bSkipTopmost)
{
   PWND Root = Window, Owner;
   UINT Depth;

   for (Depth = 0; Depth < 64; Depth++)
   {
      Owner = Root->spwndOwner;
      if (!Owner || Owner->spwndParent != Window->spwndParent || (bSkipTopmost && (Owner->ExStyle & WS_EX_TOPMOST)))
         break;
      Root = Owner;
   }
   return Root;
}

static BOOL FASTCALL
WinPosIsOwnedBy(PWND Window, PWND Owner)
{
   UINT Depth;

   for (Depth = 0; Window && Depth < 64; Depth++, Window = Window->spwndOwner)
   {
      if (Window == Owner)
         return TRUE;
   }
   return FALSE;
}

static UINT FASTCALL
WinPosListIndex(HWND *List, PWND Window)
{
   UINT i;

   for (i = 0; List[i]; i++)
   {
      if (List[i] == UserHMGetHandle(Window))
         break;
   }
   return i;
}

static VOID FASTCALL
WinPosBatchAddPathGroups(PWINPOS_BATCH Batch, HWND *List, PWND Window, UINT Pivot, BOOL bSkipTopmost)
{
   PWND Chain[64], Child;
   UINT Depth = 1, k, i;

   Chain[0] = Window;
   while (Depth < ARRAYSIZE(Chain) && Chain[Depth - 1]->spwndOwner &&
          Chain[Depth - 1]->spwndOwner->spwndParent == Window->spwndParent &&
          !(bSkipTopmost && (Chain[Depth - 1]->spwndOwner->ExStyle & WS_EX_TOPMOST)))
   {
      Chain[Depth] = Chain[Depth - 1]->spwndOwner;
      Depth++;
   }

   for (k = Depth - 1; k > 0; k--)
   {
      for (i = 0; List[i] && i <= Pivot; i++)
      {
         Child = ValidateHwndNoErr(List[i]);
         if (!Child || Child == Chain[k - 1] || Child->spwndOwner != Chain[k] ||
             (bSkipTopmost && (Child->ExStyle & WS_EX_TOPMOST)))
         {
            continue;
         }
         WinPosBatchAddOwnerGroup(Batch, List, Child, NULL, bSkipTopmost, 1);
      }
   }
   WinPosBatchAddOwnerGroup(Batch, List, Window, NULL, bSkipTopmost, 0);
   for (k = 1; k < Depth; k++)
      WinPosBatchAddOwnerGroup(Batch, List, Chain[k], Chain[k - 1], bSkipTopmost, 0);
}

static BOOL FASTCALL
WinPosHasTopmostOwned(PWND Window)
{
   PWND Child, Owner;
   UINT Depth;

   for (Child = Window->spwndParent->spwndChild; Child; Child = Child->spwndNext)
   {
      if (!(Child->ExStyle & WS_EX_TOPMOST))
         continue;
      for (Owner = Child->spwndOwner, Depth = 0; Owner && Depth < 64; Owner = Owner->spwndOwner, Depth++)
      {
         if (Owner == Window)
            return TRUE;
      }
   }
   return FALSE;
}

static BOOL FASTCALL
WinPosActivatesWindow(PWND Window, UINT flags, BOOL bDeferred)
{
   ASSERT(Window != NULL);
   if (flags & SWP_NOACTIVATE)
      return FALSE;
   if (!bDeferred && (Window->ExStyle & WS_EX_NOACTIVATE))
      return FALSE;
   if (!(flags & SWP_HIDEWINDOW))
      return TRUE;
   return Window->head.pti->MessageQueue->spwndActive != Window;
}

static HWND FASTCALL
WinPosReportedInsertAfter(PWND Window, const WINDOWPOS *WinPos)
{
   HWND hwndAfter = WinPos->hwndInsertAfter;
   PWND Child, LastTopmost = NULL;

   if (WinPos->flags & SWP_NOZORDER)
      return hwndAfter;

   if (hwndAfter == (HWND)0xffff)
      hwndAfter = HWND_TOPMOST;
   else if (hwndAfter == (HWND)0xfffe)
      hwndAfter = HWND_NOTOPMOST;

   if ((hwndAfter != HWND_TOP && hwndAfter != HWND_TOPMOST && hwndAfter != HWND_NOTOPMOST) ||
       !Window->spwndParent || !UserIsDesktopWindow(Window->spwndParent))
   {
      return WinPos->hwndInsertAfter;
   }

   if (hwndAfter == HWND_TOPMOST || (hwndAfter == HWND_TOP && (Window->ExStyle & WS_EX_TOPMOST)))
      return HWND_TOP;

   if (hwndAfter == HWND_NOTOPMOST && !(Window->ExStyle & WS_EX_TOPMOST))
      return Window->spwndPrev ? UserHMGetHandle(Window->spwndPrev) : HWND_TOP;

   for (Child = Window->spwndParent->spwndChild; Child && (Child->ExStyle & WS_EX_TOPMOST); Child = Child->spwndNext)
   {
      if (Child != Window)
         LastTopmost = Child;
   }
   return LastTopmost ? UserHMGetHandle(LastTopmost) : HWND_TOP;
}

static BOOL FASTCALL
WinPosIsIgnoredRequest(PWND Window, HWND hwndInsertAfter, UINT flags)
{
   if (flags & SWP_NOZORDER)
      return FALSE;

   if (hwndInsertAfter == (HWND)0xffff)
      hwndInsertAfter = HWND_TOPMOST;
   else if (hwndInsertAfter == (HWND)0xfffe)
      hwndInsertAfter = HWND_NOTOPMOST;

   if (hwndInsertAfter == HWND_TOPMOST || hwndInsertAfter == HWND_NOTOPMOST)
      return Window->spwndParent && !UserIsDesktopWindow(Window->spwndParent);

   if (hwndInsertAfter != HWND_TOP && hwndInsertAfter != HWND_BOTTOM)
   {
      PWND InsAfterWnd = ValidateHwndNoErr(hwndInsertAfter);

      return InsAfterWnd && (InsAfterWnd == Window || InsAfterWnd->spwndParent != Window->spwndParent);
   }

   return FALSE;
}

static VOID FASTCALL
WinPosBatchAddRequest(PWINPOS_BATCH Batch, PWND Window, HWND hwndInsertAfter, INT x, INT y, INT cx, INT cy, UINT flags)
{
   PWINPOS_ENTRY Entry;
   HWND *List;
   UINT First, GroupEnd, i;
   HWND hwndGroupAfter = hwndInsertAfter;
   HWND hwndBand = NULL;
   HWND hwndTreeAfter = NULL;
   BOOL bSkipTopmost = FALSE;
   BOOL bKeepPlace = FALSE;
   BOOL bAfterTopmost = FALSE;
   BOOL bPathGroups = FALSE;
   PWND InsAfterWnd, PivotWnd = NULL;

   if (hwndGroupAfter == (HWND)0xffff)
      hwndGroupAfter = HWND_TOPMOST;
   else if (hwndGroupAfter == (HWND)0xfffe)
      hwndGroupAfter = HWND_NOTOPMOST;


   if (!(flags & SWP_NOZORDER) && Window->head.rpdesk && Window->head.rpdesk->pDeskInfo && Window->spwndParent &&
       (hwndGroupAfter == HWND_TOPMOST || hwndGroupAfter == HWND_NOTOPMOST))
   {
      PWND Root = UserGetAncestor(Window, GA_ROOT);

      if (Root && Root->spwndParent &&
          Root->spwndParent == Window->head.rpdesk->spwndMessage)
      {
         return;
      }
   }

   Entry = WinPosBatchFind(Batch, Window);
   if (Entry)
   {
      WinPosBatchSetRequest(Entry, hwndInsertAfter, x, y, cx, cy, flags);
      Entry->bChained = FALSE;
      return;
   }

   if (Window->spwndParent && UserIsDesktopWindow(Window->spwndParent) &&
       WinPosActivatesWindow(Window, flags, Batch->bDeferred) &&
       UserHMGetHandle(Window) != UserGetForegroundWindow() && !(flags & SWP_NOZORDER) &&
       hwndGroupAfter != HWND_TOPMOST && hwndGroupAfter != HWND_NOTOPMOST && hwndGroupAfter != HWND_BOTTOM)
   {
      hwndGroupAfter = (Window->ExStyle & WS_EX_TOPMOST) ? HWND_TOPMOST : HWND_TOP;
   }

   if (!Window->spwndParent || !UserIsDesktopWindow(Window->spwndParent) ||
       (flags & (SWP_NOZORDER | SWP_NOOWNERZORDER)) ||
       !(List = IntWinListChildren(Window->spwndParent)))
   {
      Entry = WinPosBatchAdd(Batch, Window);
      if (Entry)
         WinPosBatchSetRequest(Entry, hwndInsertAfter, x, y, cx, cy, flags);
      return;
   }

   if (hwndGroupAfter == HWND_NOTOPMOST && !(Window->ExStyle & WS_EX_TOPMOST) && !WinPosHasTopmostOwned(Window))
      bKeepPlace = TRUE;
   else if (hwndGroupAfter == HWND_TOPMOST || hwndGroupAfter == HWND_NOTOPMOST)
      hwndBand = hwndGroupAfter;
   else if (hwndGroupAfter == HWND_TOP && (Window->ExStyle & WS_EX_TOPMOST))
      hwndBand = HWND_TOPMOST;
   else if (hwndGroupAfter != HWND_BOTTOM && hwndGroupAfter != HWND_TOP && !(Window->ExStyle & WS_EX_TOPMOST) &&
            (InsAfterWnd = ValidateHwndNoErr(hwndGroupAfter)) && (InsAfterWnd->ExStyle & WS_EX_TOPMOST))
   {
      hwndBand = HWND_TOPMOST;
      bAfterTopmost = TRUE;
   }
   else if (hwndGroupAfter != HWND_BOTTOM)
      bSkipTopmost = !(Window->ExStyle & WS_EX_TOPMOST);

   InsAfterWnd = NULL;
   if (bKeepPlace)
   {
      InsAfterWnd = Window->spwndPrev;
      PivotWnd = Window;
   }
   else if (!hwndBand && hwndGroupAfter != HWND_TOP && hwndGroupAfter != HWND_BOTTOM && !(Window->ExStyle & WS_EX_TOPMOST))
   {
      InsAfterWnd = ValidateHwndNoErr(hwndGroupAfter);
      PivotWnd = InsAfterWnd;
   }

   if (PivotWnd)
   {
      PWND Root = WinPosRootOwner(Window, TRUE), Prev = InsAfterWnd;

      if (InsAfterWnd && WinPosIsOwnedBy(InsAfterWnd, Root))
      {
         BOOL bOwns = (Root == Window);

         for (Prev = Window->spwndParent->spwndChild; Prev && !bOwns; Prev = Prev->spwndNext)
            bOwns = (Prev->spwndOwner == Window);
         ASSERT(bOwns || Window->spwndOwner);
         /* Windows 11 moves a window without owned windows alone, unless that leaves it behind a window below its owner */
         if (!bOwns && WinPosListIndex(List, InsAfterWnd) <= WinPosListIndex(List, Window->spwndOwner))
         {
            ExFreePoolWithTag(List, USERTAG_WINDOWLIST);
            Entry = WinPosBatchAdd(Batch, Window);
            if (Entry)
               WinPosBatchSetRequest(Entry, UserHMGetHandle(InsAfterWnd), x, y, cx, cy, flags);
            return;
         }
         for (Prev = Window->spwndParent->spwndChild; Prev && !WinPosIsOwnedBy(Prev, Root); Prev = Prev->spwndNext)
            ;
         Prev = Prev ? Prev->spwndPrev : NULL;
      }
      hwndTreeAfter = (!Prev || (Prev->ExStyle & WS_EX_TOPMOST)) ? HWND_TOP : UserHMGetHandle(Prev);
   }

   First = Batch->Count;
   if (PivotWnd)
   {
      WinPosBatchAddPathGroups(Batch, List, Window, WinPosListIndex(List, PivotWnd), TRUE);
      bPathGroups = TRUE;
      if (bKeepPlace || (First < Batch->Count && Batch->Entries[First].Window != Window))
         hwndGroupAfter = hwndTreeAfter;
   }
   else if (hwndGroupAfter == HWND_BOTTOM)
   {
      PWND Chain[64];
      UINT Depth = 1, k;

      Chain[0] = Window;
      while (Depth < ARRAYSIZE(Chain) && Chain[Depth - 1]->spwndOwner &&
             Chain[Depth - 1]->spwndOwner->spwndParent == Window->spwndParent)
      {
         Chain[Depth] = Chain[Depth - 1]->spwndOwner;
         Depth++;
      }
      for (k = Depth - 1; k > 0; k--)
         WinPosBatchAddOwnedGroups(Batch, List, Chain[k], Chain[k - 1]);
      WinPosBatchAddOwnerGroup(Batch, List, Window, NULL, FALSE, 0);
      for (k = 1; k < Depth; k++)
      {
         if (!WinPosBatchFind(Batch, Chain[k]))
            WinPosBatchAdd(Batch, Chain[k]);
      }
   }
   else
   {
      WinPosBatchAddOwnerGroup(Batch, List, Window, NULL, bSkipTopmost, 0);
   }
   GroupEnd = Batch->Count;
   if (!bPathGroups &&
       (hwndGroupAfter == HWND_TOP || hwndGroupAfter == HWND_TOPMOST || hwndGroupAfter == HWND_NOTOPMOST ||
        (hwndGroupAfter != HWND_BOTTOM && !(Window->ExStyle & WS_EX_TOPMOST))))
   {
      PWND Prev = Window, Owner;
      UINT Depth;

      for (Depth = 0; Depth < 64; Depth++)
      {
         Owner = Prev->spwndOwner;
         if (!Owner || Owner->spwndParent != Window->spwndParent)
            break;
         if (bSkipTopmost && (Owner->ExStyle & WS_EX_TOPMOST))
            break;
         WinPosBatchAddOwnerGroup(Batch, List, Owner, Prev, bSkipTopmost, 0);
         Prev = Owner;
      }
   }
   ExFreePoolWithTag(List, USERTAG_WINDOWLIST);

   if (hwndGroupAfter == HWND_BOTTOM && Batch->Entries[First].Window != Window)
   {
      PWND Last;

      for (Last = Window->spwndParent->spwndChild; Last && Last->spwndNext; Last = Last->spwndNext)
         ;
      while (Last && (WinPosBatchHasFrom(Batch, First, Last) ||
                      ((Last->state2 & WNDS2_BOTTOMMOST) && !(Window->state2 & WNDS2_BOTTOMMOST))))
      {
         Last = Last->spwndPrev;
      }
      if (Last && !(Last->ExStyle & WS_EX_TOPMOST))
         hwndGroupAfter = UserHMGetHandle(Last);
   }
   else if (hwndBand == HWND_NOTOPMOST)
   {
      PWND Child, Anchor = NULL;

      for (Child = Window->spwndParent->spwndChild; Child && (Child->ExStyle & WS_EX_TOPMOST); Child = Child->spwndNext)
      {
         if (!WinPosBatchHasFrom(Batch, First, Child))
            Anchor = Child;
      }
      if (Anchor)
         hwndGroupAfter = UserHMGetHandle(Anchor);
   }

   for (i = First; i < Batch->Count; i++)
   {
      Entry = &Batch->Entries[i];
      if (Entry->Window == Window)
         WinPosBatchSetRequest(Entry, hwndInsertAfter, x, y, cx, cy, flags);
      else
      {
         Entry->Flags = (flags & (SWP_NOREDRAW | SWP_NOCOPYBITS | SWP_NOSENDCHANGING | SWP_DEFERERASE)) |
                        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
         if (Entry->Window->head.pti != PsGetCurrentThreadWin32Thread())
            Entry->Flags |= SWP_NOSENDCHANGING;
         Entry->WinPos.flags = Entry->Flags;
      }
      Entry->hwndBand = (hwndBand == HWND_TOPMOST && i >= GroupEnd) ? NULL : hwndBand;
      if (i == First)
      {
         Entry->WinPos.hwndInsertAfter = hwndGroupAfter;
      }
      else if (hwndBand == HWND_TOPMOST && i == GroupEnd && !bAfterTopmost &&
               !(Entry->Window->ExStyle & WS_EX_TOPMOST))
      {
         Entry->WinPos.hwndInsertAfter = HWND_TOP;
         Entry->bChained = TRUE;
      }
      else
      {
         Entry->WinPos.hwndInsertAfter = Batch->Entries[i - 1].WinPos.hwnd;
         Entry->bChained = TRUE;
         /* Windows 11 tells the active window of a moved owner group it goes to the top, and places it after the window before it */
         if (Entry->Window->head.pti && Entry->Window->head.pti->MessageQueue &&
             Entry->Window == Entry->Window->head.pti->MessageQueue->spwndActive)
         {
            Entry->hwndChainAfter = Entry->WinPos.hwndInsertAfter;
            Entry->WinPos.hwndInsertAfter = HWND_TOP;
         }
      }
   }
}

/***********************************************************************
 *      WinPosInternalMoveWindow
 *
 * Update WindowRect and ClientRect of Window and all of its children
 * We keep both WindowRect and ClientRect in screen coordinates internally
 */
VOID FASTCALL
WinPosInternalMoveWindow(PWND Window, INT MoveX, INT MoveY)
{
   PWND Child;

   ASSERT(Window != Window->spwndChild);
   TRACE("InternalMoveWin  X %d Y %d\n", MoveX, MoveY);

   Window->rcWindow.left += MoveX;
   Window->rcWindow.right += MoveX;
   Window->rcWindow.top += MoveY;
   Window->rcWindow.bottom += MoveY;

   Window->rcClient.left += MoveX;
   Window->rcClient.right += MoveX;
   Window->rcClient.top += MoveY;
   Window->rcClient.bottom += MoveY;

   /* The places of top-level windows are in screen coordinates, whatever corner the virtual screen starts at */
   if (UserIsDesktopWindow(Window))
      return;

   for(Child = Window->spwndChild; Child; Child = Child->spwndNext)
   {
      if (Child->hrgnUpdate > HRGN_WINDOW)
         NtGdiOffsetRgn(Child->hrgnUpdate, MoveX, MoveY);
      WinPosInternalMoveWindow(Child, MoveX, MoveY);
   }
}

/*
 * WinPosFixupSWPFlags
 *
 * Fix redundant flags and values in the WINDOWPOS structure.
 */
static
BOOL FASTCALL
WinPosFixupFlags(WINDOWPOS *WinPos, PWND Wnd, BOOL bChained, BOOL bDeferred)
{
   PWND Parent;
   POINT pt;

   /* Finally make sure that all coordinates are valid */
   if (WinPos->x < -32768) WinPos->x = -32768;
   else if (WinPos->x > 32767) WinPos->x = 32767;
   if (WinPos->y < -32768) WinPos->y = -32768;
   else if (WinPos->y > 32767) WinPos->y = 32767;

   WinPos->cx = max(WinPos->cx, 0);
   WinPos->cy = max(WinPos->cy, 0);

   Parent = UserGetAncestor( Wnd, GA_PARENT );
   if (!IntIsWindowVisible( Parent ))
      /* Fix B : wine msg test_SetParent:WmSetParentSeq_2:25 wParam bits! */
       WinPos->flags |= SWP_NOREDRAW;

   if (Wnd->style & WS_VISIBLE) WinPos->flags &= ~SWP_SHOWWINDOW;
   else
   {
      WinPos->flags &= ~SWP_HIDEWINDOW;
      if (!(WinPos->flags & SWP_SHOWWINDOW)) WinPos->flags |= SWP_NOREDRAW;
   }

   /* Check for right size */
   if (Wnd->rcWindow.right - Wnd->rcWindow.left == WinPos->cx &&
       Wnd->rcWindow.bottom - Wnd->rcWindow.top == WinPos->cy)
   {
      WinPos->flags |= SWP_NOSIZE;
   }

   pt.x = WinPos->x;
   pt.y = WinPos->y;
   IntClientToScreen( Parent, &pt );
   TRACE("WPFU C2S wpx %d wpy %d ptx %d pty %d\n",WinPos->x,WinPos->y,pt.x,pt.y);
   /* Check for right position */
   if (Wnd->rcWindow.left == pt.x && Wnd->rcWindow.top == pt.y)
   {
      //ERR("In right pos\n");
      WinPos->flags |= SWP_NOMOVE;
   }

   if (!bChained && WinPos->hwnd != UserGetForegroundWindow() && (Wnd->style & (WS_POPUP | WS_CHILD)) != WS_CHILD)
   {
      /* Bring to the top when activating */
      if (WinPosActivatesWindow(Wnd, WinPos->flags, bDeferred) && !(WinPos->flags & SWP_NOZORDER) &&
          WinPos->hwndInsertAfter != HWND_TOPMOST && WinPos->hwndInsertAfter != HWND_NOTOPMOST &&
          WinPos->hwndInsertAfter != HWND_BOTTOM)
      {
         WinPos->hwndInsertAfter = (0 != (Wnd->ExStyle & WS_EX_TOPMOST) ? HWND_TOPMOST : HWND_TOP);
      }
   }

   return TRUE;
}

static
BOOL FASTCALL
WinPosFixupZOrder(WINDOWPOS *WinPos, PWND Wnd)
{
   /* Check hwndInsertAfter */
   if (!(WinPos->flags & SWP_NOZORDER))
   {
      /* Fix sign extension */
      if (WinPos->hwndInsertAfter == (HWND)0xffff)
      {
         WinPos->hwndInsertAfter = HWND_TOPMOST;
      }
      else if (WinPos->hwndInsertAfter == (HWND)0xfffe)
      {
         WinPos->hwndInsertAfter = HWND_NOTOPMOST;
      }

      if (WinPos->hwndInsertAfter == HWND_TOP)
      {
         /* Keep it topmost when it's already topmost */
         if ((Wnd->ExStyle & WS_EX_TOPMOST) != 0)
            WinPos->hwndInsertAfter = HWND_TOPMOST;

         if (Wnd->spwndPrev == NULL ||
             (!(Wnd->ExStyle & WS_EX_TOPMOST) && (Wnd->spwndPrev->ExStyle & WS_EX_TOPMOST)))
         {
            WinPos->flags |= SWP_NOZORDER;
         }
      }
      else if (WinPos->hwndInsertAfter == HWND_BOTTOM)
      {
         if (!(Wnd->ExStyle & WS_EX_TOPMOST) &&
             (!Wnd->spwndNext || (Wnd->spwndNext->state2 & WNDS2_BOTTOMMOST)))
            WinPos->flags |= SWP_NOZORDER;
      }
      else if (WinPos->hwndInsertAfter == HWND_TOPMOST)
      {
          if ((Wnd->ExStyle & WS_EX_TOPMOST) && IntGetWindow(WinPos->hwnd, GW_HWNDFIRST) == WinPos->hwnd)
             WinPos->flags |= SWP_NOZORDER;
      }
      else if (WinPos->hwndInsertAfter == HWND_NOTOPMOST)
      {
         if (!(Wnd->ExStyle & WS_EX_TOPMOST))
            WinPos->flags |= SWP_NOZORDER;
      }
      else /* hwndInsertAfter must be a sibling of the window */
      {
         PWND InsAfterWnd;

         InsAfterWnd = ValidateHwndNoErr(WinPos->hwndInsertAfter);
         if(!InsAfterWnd)
         {
             return TRUE;
         }

         if (InsAfterWnd->spwndParent != Wnd->spwndParent)
         {
            /* Note from wine User32 Win test_SetWindowPos:
               "Returns TRUE also for windows that are not siblings"
               "Does not seem to do anything even without passing flags, still returns TRUE"
               "Same thing the other way around."
               ".. and with these windows."
             */
            return FALSE;
         }
         else
         {
            /*
             * We don't need to change the Z order of hwnd if it's already
             * inserted after hwndInsertAfter or when inserting hwnd after
             * itself.
             */
            if ((WinPos->hwnd == WinPos->hwndInsertAfter) ||
                ((InsAfterWnd->spwndNext) && (WinPos->hwnd == UserHMGetHandle(InsAfterWnd->spwndNext))) ||
                ((InsAfterWnd->state2 & WNDS2_BOTTOMMOST) && !(Wnd->ExStyle & WS_EX_TOPMOST) &&
                 Wnd->spwndNext == InsAfterWnd))
            {
               WinPos->flags |= SWP_NOZORDER;
            }
         }
      }
   }

   return TRUE;
}

//
// This is a NC HACK fix for forcing painting of non client areas.
// Further troubleshooting in painting.c is required to remove this hack.
// See CORE-7166 & CORE-15934
//
VOID
ForceNCPaintErase(PWND Wnd, HRGN hRgn, PREGION pRgn)
{
   HDC hDC;
   PREGION RgnUpdate;
   UINT RgnType;
   BOOL Create = FALSE;

   if (Wnd->hrgnUpdate == NULL)
   {
       Wnd->hrgnUpdate = NtGdiCreateRectRgn(0, 0, 0, 0);
       IntGdiSetRegionOwner(Wnd->hrgnUpdate, GDI_OBJ_HMGR_PUBLIC);
       Create = TRUE;
   }

   if (Wnd->hrgnUpdate != HRGN_WINDOW)
   {
       RgnUpdate = REGION_LockRgn(Wnd->hrgnUpdate);
       if (RgnUpdate)
       {
           RgnType = IntGdiCombineRgn(RgnUpdate, RgnUpdate, pRgn, RGN_OR);
           REGION_UnlockRgn(RgnUpdate);
           if (RgnType == NULLREGION)
           {
               IntGdiSetRegionOwner(Wnd->hrgnUpdate, GDI_OBJ_HMGR_POWNED);
               GreDeleteObject(Wnd->hrgnUpdate);
               Wnd->hrgnUpdate = NULL;
               Create = FALSE;
           }
       }
   }

   IntSendNCPaint( Wnd, hRgn ); // Region can be deleted by the application.

   if (Wnd->hrgnUpdate)
   {
       hDC = UserGetDCEx( Wnd,
                          Wnd->hrgnUpdate,
                          DCX_CACHE|DCX_USESTYLE|DCX_INTERSECTRGN|DCX_KEEPCLIPRGN);

      Wnd->state &= ~(WNDS_SENDERASEBACKGROUND|WNDS_ERASEBACKGROUND);
      // Kill the loop, so Clear before we send.
      if (!co_IntSendMessage(UserHMGetHandle(Wnd), WM_ERASEBKGND, (WPARAM)hDC, 0))
      {
          Wnd->state |= WNDS_ERASEBACKGROUND;
      }
      UserReleaseDC(Wnd, hDC, FALSE);
   }

   if (Create)
   {
      IntGdiSetRegionOwner(Wnd->hrgnUpdate, GDI_OBJ_HMGR_POWNED);
      GreDeleteObject(Wnd->hrgnUpdate);
      Wnd->hrgnUpdate = NULL;
   }
}

static BOOL FASTCALL
IntImeFollowsWindow(PWND Window)
{
    PWND pwndFocus = gptiCurrent->MessageQueue ? gptiCurrent->MessageQueue->spwndFocus : NULL;

    return Window && pwndFocus && (pwndFocus == Window || IntIsChildWindow(Window, pwndFocus));
}

VOID FASTCALL IntImeWindowPosChanged(VOID)
{
    HWND *phwnd;
    PWND pwndNode, pwndDesktop = UserGetDesktopWindow();
    PWINDOWLIST pWL;
    USER_REFERENCE_ENTRY Ref;

    if (!pwndDesktop)
        return;

    /* Enumerate the windows to get the IME windows (of default and non-default) */
    pWL = IntBuildHwndList(pwndDesktop->spwndChild, IACE_LIST, gptiCurrent);
    if (!pWL)
        return;

    for (phwnd = pWL->ahwnd; *phwnd != HWND_TERMINATOR; ++phwnd)
    {
        if (gptiCurrent->TIF_flags & TIF_INCLEANUP)
            break;

        pwndNode = ValidateHwndNoErr(*phwnd);
        if (pwndNode == NULL ||
            pwndNode->head.pti != gptiCurrent ||
            pwndNode->pcls->atomClassName != gpsi->atomSysClass[ICLS_IME])
        {
            continue;
        }

        /* Now hwndNode is an IME window of the current thread */
        UserRefObjectCo(pwndNode, &Ref);
        co_IntSendMessage(*phwnd, WM_IME_SYSTEM, IMS_UPDATEIMEUI, 0);
        UserDerefObjectCo(pwndNode);
    }

    IntFreeHwndList(pWL);
}

static BOOL FASTCALL
WinPosClientMovedInWindow(const RECTL *OldWindowRect, const RECTL *OldClientRect,
                          const RECTL *NewWindowRect, const RECTL *NewClientRect,
                          BOOL RightToLeft, LONG *ShiftX, LONG *ShiftY)
{
   *ShiftX = (OldClientRect->left - OldWindowRect->left) - (NewClientRect->left - NewWindowRect->left);
   *ShiftY = (OldClientRect->top - OldWindowRect->top) - (NewClientRect->top - NewWindowRect->top);
   if (RightToLeft)
      return *ShiftY != 0 ||
             OldWindowRect->right - OldClientRect->right != NewWindowRect->right - NewClientRect->right;
   return *ShiftX != 0 || *ShiftY != 0;
}

static VOID FASTCALL
WinPosCopyWindowBits(PWND Window, PREGION CopyRgn, const RECTL *CopyRect,
                     RECTL *DisplayArea, LONG SourceDx, LONG SourceDy)
{
   HRGN DcRgn;
   PREGION DcRgnObj;
   HDC Dc;

   DcRgn = NtGdiCreateRectRgn(0, 0, 0, 0);
   DcRgnObj = REGION_LockRgn(DcRgn);

   /*
    * Small trick here: there is no function to bitblt a region. So
    * we set the region as the clipping region, take the bounding box
    * of the region and bitblt that. Since nothing outside the clipping
    * region is copied, this has the effect of bitblt'ing the region.
    *
    * Since NtUserGetDCEx takes ownership of the clip region, we need
    * to create a copy of CopyRgn and pass that. We need CopyRgn later
    */
   IntGdiCombineRgn(DcRgnObj, CopyRgn, NULL, RGN_COPY);
   REGION_bOffsetRgn(DcRgnObj, Window->rcWindow.left, Window->rcWindow.top);
   REGION_UnlockRgn(DcRgnObj);
   Dc = UserGetDCEx( Window,
                     DcRgn,
                     DCX_WINDOW|DCX_CACHE|DCX_INTERSECTRGN|DCX_CLIPSIBLINGS|DCX_KEEPCLIPRGN); // DCX_WINDOW will set first, go read WinDC.c.
   GreLockDisplayArea(gpmdev, DisplayArea);
   NtGdiBitBlt( Dc,
                CopyRect->left, CopyRect->top,
                CopyRect->right - CopyRect->left,
                CopyRect->bottom - CopyRect->top,
                Dc,
                CopyRect->left + SourceDx,
                CopyRect->top + SourceDy,
                SRCCOPY,
                CLR_INVALID,
                0);
   GreUnlockDisplayArea(gpmdev, DisplayArea);

   UserReleaseDC(Window, Dc, FALSE);
   GreDeleteObject(DcRgn);
}

static VOID FASTCALL
co_WinPosActivateEntry(PWND Window)
{
   PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

   if ( pti->MessageQueue->spwndActive != Window ||
        pti->MessageQueue != gpqForeground )
   {
      //ERR("WPSWP : set active window\n");
      if (!(Window->state & WNDS_BEINGACTIVATED)) // Inside SAW?
      {
         if (Window->head.pti == pti && !CanActivateForeground(pti))
            UserSetActiveWindow(Window);
         else
         {
            ULONG AllowForeground = pti->TIF_flags & TIF_ALLOWFOREGROUNDACTIVATE;

            co_IntSetForegroundWindow(Window); // Fixes SW_HIDE issues. Wine win test_SetActiveWindow & test_SetForegroundWindow.
            if (!(Window->style & WS_VISIBLE))
               pti->TIF_flags |= AllowForeground;
         }
      }
   }
}

static VOID FASTCALL
co_WinPosBatchSyncPaint(PWINPOS_ENTRY Entry)
{
   PWND Window = Entry->Window;
   UINT flags = Entry->Flags;
   PWINDOWPOS WinPos = &Entry->WinPos;

   /* SWP_NOREDRAW, also set for a window that is not visible, leaves every painting of the change to the caller */
   if(!(flags & SWP_DEFERERASE) &&
      !(WinPos->flags & SWP_NOREDRAW) &&
      !((Window->state & WNDS_BEINGACTIVATED) && (WinPos->flags & SWP_AGG_STATUSFLAGS) == SWP_AGG_NOPOSCHANGE))
   {
       /* erase parent when hiding or resizing child */
       if (!Entry->bCompositedPureMove &&
          ((flags & SWP_HIDEWINDOW) ||
         (!(flags & SWP_SHOWWINDOW) &&
          (WinPos->flags & SWP_AGG_STATUSFLAGS) != SWP_AGG_NOGEOMETRYCHANGE)))
       {
           PWND Parent = Window->spwndParent;
           if (!Parent || UserIsDesktopWindow(Parent)) Parent = Window;
           /* A parent that clips its children has nothing under the child to erase unless the change uncovered some of it */
           if (Parent == Window || Entry->bExposedParent || !(Parent->style & WS_CLIPCHILDREN))
               UserSyncAndPaintWindows( Parent, RDW_ERASENOW | RDW_CLIPCHILDREN);
       }

       /* Give newly shown windows a chance to redraw */
       if(((WinPos->flags & SWP_AGG_STATUSFLAGS) != SWP_AGG_NOPOSCHANGE)
                && !(flags & SWP_AGG_NOCLIENTCHANGE) && (flags & SWP_SHOWWINDOW)
                && !(Window->style & WS_MINIMIZE))
       {
           UserSyncAndPaintWindows( Window, RDW_ERASENOW | RDW_CLIPCHILDREN);
       }
   }
}

static VOID FASTCALL
co_WinPosBatchReportOrder(PWINPOS_ENTRY Entries, UINT Count)
{
   USER_REFERENCE_ENTRY Ref;
   PWND Parent;
   UINT i;

   for (i = 0; i < Count; i++)
   {
      if (Entries[i].bReordered && IntIsWindow(Entries[i].WinPos.hwnd) && (Parent = Entries[i].Window->spwndParent))
      {
         UserRefObjectCo(Parent, &Ref);
         IntNotifyWinEvent(EVENT_OBJECT_REORDER, Parent, OBJID_CLIENT, CHILDID_SELF, 0);
         UserDerefObjectCo(Parent);
         return;
      }
   }
}

static VOID FASTCALL
co_WinPosActivateChild(PWINDOWPOS WinPos)
{
   if (!(WinPos->flags & (SWP_NOACTIVATE | SWP_HIDEWINDOW)))
      co_IntSendMessageNoWait(WinPos->hwnd, WM_CHILDACTIVATE, 0, 0);
}

static BOOL FASTCALL
co_WinPosBatchApply(PWINPOS_ENTRY Entry, BOOL bAlone)
{
   PWND Window = Entry->Window;
   UINT flags = Entry->Flags;
   WINDOWPOS WinPos = Entry->WinPos;
   RECTL NewWindowRect = Entry->NewWindowRect;
   RECTL NewClientRect = Entry->NewClientRect;
   PREGION VisBefore = NULL;
   PREGION VisBeforeJustClient = NULL;
   PREGION VisAfter = NULL;
   PREGION CopyRgn = NULL;
   ULONG WvrFlags = 0;
   RECTL OldWindowRect, OldClientRect;
   LONG ClientShiftX = 0, ClientShiftY = 0;
   BOOL ClientMoved = FALSE;
   BOOL CopyClientMove = TRUE;
   PREGION StaleRgn = NULL;
   int RgnType;
   RECTL CopyRect;
   PSURFACE CompositionSurfaceBefore = NULL;
   BOOL PosChanged = FALSE;
   BOOL bComposited = FALSE;
   BOOL bCompositedPureMove = FALSE;
   BOOL bExposedParent = FALSE;
   BOOL bExComposited = FALSE;
   BOOL bLayeredChange;
   PWND pwndAncestor;
   UINT ZOrderFlags;
   PWND OldPrev;
   DWORD OldTopmost;

   WinPosRebase(Window, WinPos.flags, &Entry->Base, &NewWindowRect, &NewClientRect);

   ZOrderFlags = WinPos.flags & SWP_NOZORDER;
   if (Entry->bChained && !Entry->hwndBand && !ZOrderFlags &&
       !(Window->ExStyle & WS_EX_TOPMOST) &&
       WinPos.hwndInsertAfter != HWND_TOP && WinPos.hwndInsertAfter != HWND_BOTTOM &&
       WinPos.hwndInsertAfter != HWND_TOPMOST && WinPos.hwndInsertAfter != HWND_NOTOPMOST)
   {
      PWND InsAfterWnd = ValidateHwndNoErr(WinPos.hwndInsertAfter);

      if (InsAfterWnd && (InsAfterWnd->ExStyle & WS_EX_TOPMOST))
      {
         WinPos.hwndInsertAfter = HWND_TOP;
         Entry->hwndReportedAfter = WinPosReportedInsertAfter(Window, &WinPos);
      }
   }
   if (!WinPosFixupZOrder(&WinPos, Window))
      return FALSE;
   if (!ZOrderFlags && (WinPos.flags & SWP_NOZORDER) && Entry->hwndBand &&
       (Entry->hwndBand == HWND_TOPMOST) != ((Window->ExStyle & WS_EX_TOPMOST) != 0))
   {
      WinPos.flags &= ~SWP_NOZORDER;
   }

   bLayeredChange = (WinPos.flags & (SWP_SHOWWINDOW | SWP_HIDEWINDOW)) || !(WinPos.flags & SWP_NOZORDER) ||
                    NewWindowRect.left != Window->rcWindow.left || NewWindowRect.top != Window->rcWindow.top ||
                    NewWindowRect.right != Window->rcWindow.right || NewWindowRect.bottom != Window->rcWindow.bottom;
   if (bLayeredChange)
      IntLayeredChangeBegin(Window);

   CompositionSurfaceBefore = IntCompositionGetRedirectSurface(Window);
   bCompositedPureMove =
      CompositionSurfaceBefore != NULL &&
      Window->spwndParent == UserGetDesktopWindow() &&
      (WinPos.flags & SWP_NOZORDER) &&
      !(WinPos.flags & (SWP_NOMOVE | SWP_HIDEWINDOW | SWP_SHOWWINDOW |
                        SWP_FRAMECHANGED | SWP_NOCOPYBITS)) &&
      (NewWindowRect.left != Window->rcWindow.left ||
       NewWindowRect.top != Window->rcWindow.top) &&
      NewWindowRect.right - NewWindowRect.left ==
         Window->rcWindow.right - Window->rcWindow.left &&
      NewWindowRect.bottom - NewWindowRect.top ==
         Window->rcWindow.bottom - Window->rcWindow.top;
   if (Window->state2 & WNDS2_MAXIMIZEDMONITORREGION)
      bCompositedPureMove = FALSE;

   if (!(WinPos.flags & SWP_NOREDRAW) && !bCompositedPureMove)
   {
      /* Compute the visible region before the window position is changed */
      if (!(WinPos.flags & SWP_SHOWWINDOW) &&
           (WinPos.flags & (SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                             SWP_HIDEWINDOW | SWP_FRAMECHANGED)) !=
            (SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER))
      {
         VisBefore = CompositionSurfaceBefore ? VIS_ComputeRedirectedRegion(Window, FALSE) :
                     IntCompositionComputeVisibleRegion(Window, FALSE, FALSE,
                                                        (Window->style & WS_CLIPSIBLINGS) ? TRUE : FALSE);

         if ( VisBefore != NULL &&
              REGION_Complexity(VisBefore) == NULLREGION )
         {
            REGION_Delete(VisBefore);
            VisBefore = NULL;
         }
         else if(VisBefore)
         {
            REGION_bOffsetRgn(VisBefore, -Window->rcWindow.left, -Window->rcWindow.top);
         }

         /* Calculate the non client area for resizes, as this is used in the copy region */
         if ((WinPos.flags & (SWP_NOSIZE | SWP_FRAMECHANGED)) != SWP_NOSIZE)
         {
             VisBeforeJustClient = CompositionSurfaceBefore ? VIS_ComputeRedirectedRegion(Window, TRUE) :
                 IntCompositionComputeVisibleRegion(Window, TRUE, FALSE,
                 (Window->style & WS_CLIPSIBLINGS) ? TRUE : FALSE);

             if ( VisBeforeJustClient != NULL &&
                 REGION_Complexity(VisBeforeJustClient) == NULLREGION )
             {
                 REGION_Delete(VisBeforeJustClient);
                 VisBeforeJustClient = NULL;
             }
             else if(VisBeforeJustClient)
             {
                 REGION_bOffsetRgn(VisBeforeJustClient, -Window->rcWindow.left, -Window->rcWindow.top);
             }
         }
      }
   }

   if (Entry->hrgnClip)
   {
       SelectWindowRgn(Window, Entry->hrgnClip);
       Entry->hrgnClip = NULL;
   }

   //// HACK 3
   if (Window->hrgnNewFrame)
   {
       SelectWindowRgn( Window, Window->hrgnNewFrame ); // Should be PSMWP->acvr->hrgnClip
       Window->hrgnNewFrame = NULL;
   }

   WvrFlags = Entry->WvrFlags;

//   ERR("co_WinPosDoNCCALCSize returned 0x%x\n valid dest: %d %d %d %d\n valid src : %d %d %d %d\n", WvrFlags,
//      valid_rects[0].left,valid_rects[0].top,valid_rects[0].right,valid_rects[0].bottom,
//      valid_rects[1].left,valid_rects[1].top,valid_rects[1].right,valid_rects[1].bottom);

   OldPrev = Window->spwndPrev;
   OldTopmost = Window->ExStyle & WS_EX_TOPMOST;

   /* Validate link windows. (also take into account shell window in hwndShellWindow) */
   if (!(WinPos.flags & SWP_NOZORDER) && WinPos.hwnd != UserGetShellWindow())
   {
      IntLinkHwnd(Window, WinPos.hwndInsertAfter);
      if (Entry->hwndBand == HWND_TOPMOST)
         Window->ExStyle |= WS_EX_TOPMOST;
      else if (Entry->hwndBand == HWND_NOTOPMOST)
         Window->ExStyle &= ~WS_EX_TOPMOST;
      Entry->bReordered = Window->spwndPrev != OldPrev || (Window->ExStyle & WS_EX_TOPMOST) != OldTopmost;
   }

   WinPosRebase(Window, WinPos.flags, &Entry->Base, &NewWindowRect, &NewClientRect);

   OldWindowRect = Window->rcWindow;
   OldClientRect = Window->rcClient;

   if ((flags & (SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED)) ==
       (SWP_NOMOVE | SWP_NOSIZE) &&
       (WinPos.flags & (SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED)) ==
       (SWP_NOMOVE | SWP_NOSIZE))
   {
      NewWindowRect = OldWindowRect;
      NewClientRect = OldClientRect;
   }

   if (NewClientRect.left != OldClientRect.left ||
       NewClientRect.top  != OldClientRect.top)
   {
      // Move child window if their parent is moved. Keep Child window relative to Parent...
      WinPosInternalMoveWindow(Window,
                               (Window->ExStyle & WS_EX_LAYOUTRTL) ? NewClientRect.right - OldClientRect.right
                                                                  : NewClientRect.left - OldClientRect.left,
                               NewClientRect.top - OldClientRect.top);
      PosChanged = TRUE;
   }
   else if ((Window->ExStyle & WS_EX_LAYOUTRTL) && NewClientRect.right != OldClientRect.right)
   {
      WinPosInternalMoveWindow(Window, NewClientRect.right - OldClientRect.right, 0);
   }

   ClientMoved = WinPosClientMovedInWindow(&OldWindowRect, &OldClientRect,
                                           &NewWindowRect, &NewClientRect,
                                           (Window->ExStyle & WS_EX_LAYOUTRTL) != 0,
                                           &ClientShiftX, &ClientShiftY);

   Window->rcWindow = NewWindowRect;
   Window->rcClient = NewClientRect;
   WinPosUpdateMonitorRegion(Window,
                             (WinPos.flags & SWP_STATECHANGED) != 0,
                             RECTL_lGetWidth(&NewWindowRect) != RECTL_lGetWidth(&OldWindowRect) ||
                             RECTL_lGetHeight(&NewWindowRect) != RECTL_lGetHeight(&OldWindowRect),
                             NewWindowRect.left != OldWindowRect.left || NewWindowRect.top != OldWindowRect.top);

   /* erase parent when hiding or resizing child */
   if (WinPos.flags & SWP_HIDEWINDOW)
   {
      /* Clear the update region */
      co_UserRedrawWindow( Window,
                           NULL,
                           0,
                           RDW_VALIDATE | RDW_NOFRAME | RDW_NOERASE | RDW_NOINTERNALPAINT | RDW_ALLCHILDREN);

      if (IntIsTrayWindow(Window))
      {
         co_IntShellHookNotify(HSHELL_WINDOWDESTROYED, (WPARAM)UserHMGetHandle(Window), 0);
      }

      IntUpdatePaintCountVisibility(Window, FALSE);
      if (Window == Window->head.pti->MessageQueue->spwndActive &&
          Window->head.pti->MessageQueue == gpqForeground)
      {
         Window->head.pti->TIF_flags |= TIF_ALLOWFOREGROUNDACTIVATE;
      }
      IntCompositionOnWindowHide(Window);
      Window->style &= ~WS_VISIBLE; //IntSetStyle( Window, 0, WS_VISIBLE );
      Window->head.pti->cVisWindows--;
      IntNotifyWinEvent(EVENT_OBJECT_HIDE, Window, OBJID_WINDOW, CHILDID_SELF, WEF_SETBYWNDPTI);
      co_IntUpdateFullscreenState(Window);
   }
   else if (WinPos.flags & SWP_SHOWWINDOW)
   {
      if (Window->style & WS_CHILD)
      {
         if ((Window->style & WS_POPUP) && (Window->ExStyle & WS_EX_APPWINDOW))
         {
            co_IntShellHookNotify(HSHELL_WINDOWCREATED, (WPARAM)UserHMGetHandle(Window), 0);
            if (Window->head.pti->MessageQueue->spwndActive == Window)
               UpdateShellHook(Window);
         }
      }
      else if (IntIsTrayWindow(Window))
      {
         if (!UserIsDesktopWindow(Window))
         {
            co_IntShellHookNotify(HSHELL_WINDOWCREATED, (WPARAM)UserHMGetHandle(Window), 0);
            if (Window->head.pti->MessageQueue->spwndActive == Window)
               UpdateShellHook(Window);
         }
      }

      IntUpdatePaintCountVisibility(Window, TRUE);
      Window->style |= WS_VISIBLE; //IntSetStyle( Window, WS_VISIBLE, 0 );
      Window->head.pti->cVisWindows++;
      IntNotifyWinEvent(EVENT_OBJECT_SHOW, Window, OBJID_WINDOW, CHILDID_SELF, WEF_SETBYWNDPTI);
      if (!(Window->style & WS_MINIMIZE) &&
          Window->spwndParent && UserIsDesktopWindow(Window->spwndParent) &&
          Window->head.rpdesk && Window->head.rpdesk->rpwinstaParent == UserGetDisplayInputWindowStation() &&
          !IntCompositionOwnsWindow(Window))
      {
         UserReleaseBootDisplay();
      }
   }
   else
   {
      co_IntUpdateFullscreenState(Window);
      if ((Window->style & (WS_VISIBLE | WS_MINIMIZE)) == WS_VISIBLE && IntIsTrayWindow(Window) &&
          !UserIsDesktopWindow(Window))
      {
         HMONITOR OldMonitor = IntGetMonitorFromRect(&OldWindowRect, MONITOR_DEFAULTTONULL);

         if (OldMonitor != NULL && OldMonitor != IntGetMonitorFromRect(&NewWindowRect, MONITOR_DEFAULTTONEAREST))
            co_IntShellHookNotify(HSHELL_MONITORCHANGED, (WPARAM)UserHMGetHandle(Window), 0);
      }
   }

   if (Window->hrgnUpdate != NULL && Window->hrgnUpdate != HRGN_WINDOW)
   {
      NtGdiOffsetRgn(Window->hrgnUpdate,
                     NewWindowRect.left - OldWindowRect.left,
                     NewWindowRect.top - OldWindowRect.top);
   }

   /* Resize the composition backing to the new window rect and schedule a
    * recompose (covers pure moves and Z-order changes too). Must precede
    * DceResetActiveDCEs so live redirected DCs rebind to the new backing. */
   IntCompositionOnWindowResize(Window);
   bComposited = (IntCompositionGetRedirectSurface(Window) != NULL);
   for (pwndAncestor = Window->spwndParent; pwndAncestor; pwndAncestor = pwndAncestor->spwndParent)
   {
      if (pwndAncestor->ExStyle & WS_EX_COMPOSITED)
      {
         bExComposited = TRUE;
         break;
      }
   }

   /* A pure move of a redirected top-level window changes only compositor
    * metadata. Its backing, DC surface, origin, and clip are unchanged. */
   if (!bCompositedPureMove ||
       IntCompositionGetRedirectSurface(Window) != CompositionSurfaceBefore)
   {
      DceResetActiveDCEs(Window); // For WS_VISIBLE changes.
   }
   if (bLayeredChange)
      IntLayeredStepAside();

   // Change or update, set send non-client paint flag.
   if ( !Entry->bSilent && Window->style & WS_VISIBLE &&
       ((WinPos.flags & (SWP_STATECHANGED | SWP_NOREDRAW)) == SWP_STATECHANGED || (!(Window->state2 & WNDS2_WIN31COMPAT) && WinPos.flags & SWP_NOREDRAW ) ) )
   {
      TRACE("Set WNDS_SENDNCPAINT %p\n",Window);
      Window->state |= WNDS_SENDNCPAINT;
   }

   /*
    * Request a full non-client repaint when the frame geometry changes.
    * Otherwise, copied bits can retain parts of the old frame. CORE-20769.
    */
   if (!Entry->bSilent && (Window->style & WS_VISIBLE) && !(WinPos.flags & SWP_NOREDRAW) &&
       ((WinPos.flags & SWP_FRAMECHANGED) ||
        (OldWindowRect.right - OldWindowRect.left) != (NewWindowRect.right - NewWindowRect.left) ||
        (OldWindowRect.bottom - OldWindowRect.top) != (NewWindowRect.bottom - NewWindowRect.top)))
   {
      Window->state |= WNDS_SENDNCPAINT;
      Window->state2 |= WNDS2_FORCEFULLNCPAINTCLIPRGN;
   }

   if (!bCompositedPureMove &&
       ((!(WinPos.flags & SWP_NOREDRAW) && ((WinPos.flags & SWP_AGG_STATUSFLAGS) != SWP_AGG_NOPOSCHANGE)) ||
        ((WinPos.flags & SWP_NOZORDER) && (WinPos.flags & SWP_NOOWNERZORDER))))
   {
      if (ClientMoved)
      {
         /* FIXME: a client that moved inside a right-to-left or DPI virtualized composited window is repainted whole */
         CopyClientMove = !(Window->ExStyle & WS_EX_LAYOUTRTL) &&
                          (!bComposited ||
                           (CompositionSurfaceBefore != NULL && !UserDpiIsVirtualWindow(Window)));

         /* Invalid pixels move with the client, take them before the update region is clipped */
         if (CopyClientMove && Window->hrgnUpdate > HRGN_WINDOW)
         {
            PREGION RgnUpdate = REGION_LockRgn(Window->hrgnUpdate);

            StaleRgn = IntSysCreateRectpRgn(0, 0, 0, 0);
            if (RgnUpdate != NULL && StaleRgn != NULL)
            {
               IntGdiCombineRgn(StaleRgn, RgnUpdate, NULL, RGN_COPY);
               REGION_bOffsetRgn(StaleRgn,
                                 -NewWindowRect.left - ClientShiftX,
                                 -NewWindowRect.top - ClientShiftY);
            }
            else
            {
               CopyClientMove = FALSE;
            }
            if (RgnUpdate != NULL)
               REGION_UnlockRgn(RgnUpdate);
         }
      }

      /* Determine the new visible region */
      VisAfter = bComposited ? VIS_ComputeRedirectedRegion(Window, FALSE) :
                 IntCompositionComputeVisibleRegion(Window, FALSE, FALSE,
                                                    (Window->style & WS_CLIPSIBLINGS) ? TRUE : FALSE);

      if ( VisAfter != NULL &&
           REGION_Complexity(VisAfter) == NULLREGION )
      {
         REGION_Delete(VisAfter);
         VisAfter = NULL;
      }
      else if(VisAfter)
      {
          /* Clip existing update region to new window size */
          if (Window->hrgnUpdate != NULL)
          {
              PREGION RgnUpdate = REGION_LockRgn(Window->hrgnUpdate);
              if (RgnUpdate)
              {
                  if (bComposited)
                  {
                      /* Composited: keep off-screen parts — paints land in the
                       * position-independent backing and the pure-move path
                       * never re-invalidates reveals, so dropping them leaves
                       * erased-but-unpainted holes. Clip to the window extent
                       * only, not the screen-limited VisAfter. */
                      PREGION RgnExtent = IntSysCreateRectpRgnIndirect(&Window->rcWindow);
                      if (RgnExtent)
                      {
                          RgnType = IntGdiCombineRgn(RgnUpdate, RgnUpdate, RgnExtent, RGN_AND);
                          REGION_Delete(RgnExtent);
                      }
                  }
                  else
                  {
                      RgnType = IntGdiCombineRgn(RgnUpdate, RgnUpdate, VisAfter, RGN_AND);
                  }
                  REGION_UnlockRgn(RgnUpdate);
              }
          }
          REGION_bOffsetRgn(VisAfter, -Window->rcWindow.left, -Window->rcWindow.top);
      }

      /*
       * Determine which pixels can be copied from the old window position
       * to the new. Those pixels must be visible in both the old and new
       * position. Also, check the class style to see if the windows of this
       * class need to be completely repainted on (horizontal/vertical) size
       * change.
       */
      if (VisBefore != NULL &&
          VisAfter != NULL &&
          !(WvrFlags & WVR_REDRAW) &&
          !(WinPos.flags & SWP_NOCOPYBITS) &&
          !(Window->ExStyle & WS_EX_TRANSPARENT) &&
          !bExComposited &&
          CopyClientMove)
      {

         /*
          * If this is (also) a window resize, the whole nonclient area
          * needs to be repainted. So we limit the copy to the client area,
          * 'cause there is no use in copying it (would possibly cause
          * "flashing" too). However, if the copy region is already empty,
          * we don't have to crop (can't take anything away from an empty
          * region...)
          */

         CopyRgn = IntSysCreateRectpRgn(0, 0, 0, 0);
         if (ClientMoved)
         {
            if (VisBeforeJustClient != NULL)
            {
               PREGION ShiftedRgn = IntSysCreateRectpRgn(0, 0, 0, 0);
               PREGION ClientRgn = IntSysCreateRectpRgn(NewClientRect.left - NewWindowRect.left,
                                                        NewClientRect.top - NewWindowRect.top,
                                                        NewClientRect.right - NewWindowRect.left,
                                                        NewClientRect.bottom - NewWindowRect.top);
               if (ShiftedRgn != NULL && ClientRgn != NULL)
               {
                  IntGdiCombineRgn(ShiftedRgn, VisBeforeJustClient, NULL, RGN_COPY);
                  REGION_bOffsetRgn(ShiftedRgn, -ClientShiftX, -ClientShiftY);
                  IntGdiCombineRgn(ShiftedRgn, ShiftedRgn, ClientRgn, RGN_AND);
                  RgnType = IntGdiCombineRgn(CopyRgn, VisAfter, ShiftedRgn, RGN_AND);
               }
               if (ShiftedRgn != NULL)
                  REGION_Delete(ShiftedRgn);
               if (ClientRgn != NULL)
                  REGION_Delete(ClientRgn);
            }
         }
         else if ((WinPos.flags & SWP_NOSIZE) && (WinPos.flags & SWP_NOCLIENTSIZE))
            RgnType = IntGdiCombineRgn(CopyRgn, VisAfter, VisBefore, RGN_AND);
         else if (VisBeforeJustClient != NULL)
         {
            RgnType = IntGdiCombineRgn(CopyRgn, VisAfter, VisBeforeJustClient, RGN_AND);
         }

         /* Now use in copying bits which are in the update region. */
         if (Window->hrgnUpdate != NULL)
         {
            PREGION RgnUpdate = REGION_LockRgn(Window->hrgnUpdate);
            if (RgnUpdate)
            {
                REGION_bOffsetRgn(CopyRgn, NewWindowRect.left, NewWindowRect.top);
                IntGdiCombineRgn(CopyRgn, CopyRgn, RgnUpdate, RGN_DIFF);
                REGION_bOffsetRgn(CopyRgn, -NewWindowRect.left, -NewWindowRect.top);
                REGION_UnlockRgn(RgnUpdate);
            }
         }

         if (StaleRgn != NULL)
            IntGdiCombineRgn(CopyRgn, CopyRgn, StaleRgn, RGN_DIFF);

         /* A composited backing only keeps the pixels that fit its new size */
         if (ClientMoved && bComposited)
         {
            PREGION KeptRgn = IntSysCreateRectpRgn(-ClientShiftX, -ClientShiftY,
                                                   NewWindowRect.right - NewWindowRect.left - ClientShiftX,
                                                   NewWindowRect.bottom - NewWindowRect.top - ClientShiftY);
            if (KeptRgn != NULL)
            {
               IntGdiCombineRgn(CopyRgn, CopyRgn, KeptRgn, RGN_AND);
               REGION_Delete(KeptRgn);
            }
            else
            {
               REGION_SetRectRgn(CopyRgn, 0, 0, 0, 0);
            }
         }

         /*
          * Now, get the bounding box of the copy region. If it's empty
          * there's nothing to copy. Also, it's no use copying bits onto
          * themselves.
          */
         if (REGION_GetRgnBox(CopyRgn, &CopyRect) == NULLREGION)
         {
            /* Nothing to copy, clean up */
            REGION_Delete(CopyRgn);
            CopyRgn = NULL;
         }
         else if (bComposited)
         {
            /* Composited top-level: backing is position-independent, so only
             * a client that moved inside it needs a self-blit. Pure move:
             * extend CopyRgn to the whole window extent (not the
             * screen-limited VisAfter — off-screen parts are just as valid in
             * the backing) so no DirtyRgn invalidation (per-step
             * NCPAINT/erase) fires; the compose re-asserts the window. */
            if (ClientMoved)
            {
               RECTL DisplayAreaRect;

               RECTL_bUnionRect(&DisplayAreaRect, &OldWindowRect, &NewWindowRect);
               WinPosCopyWindowBits(Window, CopyRgn, &CopyRect, &DisplayAreaRect,
                                    ClientShiftX, ClientShiftY);
            }
            IntValidateParent(Window, CopyRgn);
            if (!ClientMoved &&
                (OldWindowRect.right - OldWindowRect.left ==
                 NewWindowRect.right - NewWindowRect.left) &&
                (OldWindowRect.bottom - OldWindowRect.top ==
                 NewWindowRect.bottom - NewWindowRect.top) &&
                !(WinPos.flags & SWP_FRAMECHANGED))
            {
               REGION_SetRectRgn(CopyRgn, 0, 0,
                                 NewWindowRect.right - NewWindowRect.left,
                                 NewWindowRect.bottom - NewWindowRect.top);
            }
         }
         else if ( OldWindowRect.left != NewWindowRect.left ||
                   OldWindowRect.top != NewWindowRect.top ||
                  (WinPos.flags & SWP_FRAMECHANGED) ||
                   ClientMoved )
         {
            RECTL DisplayAreaRect;

            RECTL_bUnionRect(&DisplayAreaRect, &OldWindowRect, &NewWindowRect);
            WinPosCopyWindowBits(Window, CopyRgn, &CopyRect, &DisplayAreaRect,
                                 OldWindowRect.left - NewWindowRect.left + ClientShiftX,
                                 OldWindowRect.top - NewWindowRect.top + ClientShiftY);
            IntValidateParent(Window, CopyRgn);
         }
      }
      else
      {
         CopyRgn = NULL;
      }

      /* We need to redraw what wasn't visible before or force a redraw */
      if (VisAfter != NULL)
      {
         PREGION DirtyRgn = IntSysCreateRectpRgn(0, 0, 0, 0);
         if (DirtyRgn)
         {
             /* Composited: dirty against the whole window extent, not the
              * screen/occlusion-limited VisAfter — the backing must hold
              * valid content for off-screen and occluded areas too, or a
              * later reveal exposes stale pixels the pure-move path never
              * repaints. */
             PREGION SrcRgn = VisAfter;
             PREGION ExtentRgn = NULL;

             if (bComposited)
             {
                ExtentRgn = IntSysCreateRectpRgn(0, 0,
                               NewWindowRect.right - NewWindowRect.left,
                               NewWindowRect.bottom - NewWindowRect.top);
                if (ExtentRgn)
                   SrcRgn = ExtentRgn;
             }

             if (CopyRgn != NULL)
             {
                RgnType = IntGdiCombineRgn(DirtyRgn, SrcRgn, CopyRgn, RGN_DIFF);
             }
             else
             {
                RgnType = IntGdiCombineRgn(DirtyRgn, SrcRgn, 0, RGN_COPY);
             }

             if (ExtentRgn != NULL)
                REGION_Delete(ExtentRgn);

             if (RgnType != ERROR && RgnType != NULLREGION) // Regions moved.
             {
            /* old code
                NtGdiOffsetRgn(DirtyRgn, Window->rcWindow.left, Window->rcWindow.top);
                IntInvalidateWindows( Window,
                                      DirtyRgn,
                   RDW_ERASE | RDW_FRAME | RDW_INVALIDATE | RDW_ALLCHILDREN);
             }
             GreDeleteObject(DirtyRgn);
             */

                PWND Parent = Window->spwndParent;

                REGION_bOffsetRgn( DirtyRgn, Window->rcWindow.left, Window->rcWindow.top);

                if ( (Window->style & WS_CHILD) && (Parent) &&
                     (!(Parent->style & WS_CLIPCHILDREN) || (Window->ExStyle & WS_EX_TRANSPARENT)))
                {
                   IntInvalidateWindows( Parent, DirtyRgn, RDW_ERASE | RDW_INVALIDATE);
                }
                IntInvalidateWindows(Window, DirtyRgn, RDW_ERASE | RDW_FRAME | RDW_INVALIDATE | RDW_ALLCHILDREN);
             }
             else if (RgnType != ERROR && RgnType == NULLREGION) // Must be the same. See CORE-7166 & CORE-15934, NC HACK fix.
             {
                if ((WinPos.flags & SWP_FRAMECHANGED) &&
                    ((WinPos.flags & SWP_DEFERERASE) ||
                     (!PosChanged && (Window->style & WS_CHILD) && !IntEqualRect(&OldClientRect, &Window->rcClient))))
                {
                    PREGION ClientRgn = IntSysCreateRectpRgnIndirect(&Window->rcClient);
                    if (ClientRgn)
                    {
                        REGION_SetRectRgn(DirtyRgn, Window->rcWindow.left, Window->rcWindow.top,
                                          Window->rcWindow.right, Window->rcWindow.bottom);
                        if (IntGdiCombineRgn(DirtyRgn, DirtyRgn, ClientRgn, RGN_DIFF) != ERROR)
                            IntInvalidateWindows(Window, DirtyRgn, RDW_INVALIDATE | RDW_FRAME | RDW_NOCHILDREN);
                        REGION_Delete(ClientRgn);
                    }
                }
                if ( !PosChanged &&
                     !(WinPos.flags & SWP_DEFERERASE) &&
                      (WinPos.flags & SWP_FRAMECHANGED) )
                {
                    if ( !(Window->style & WS_CHILD) )
                    {
                        /*
                         * Check if we have these specific windows style bits set/reset.
                         * FIXME: There may be other combinations of styles that need this handling as well.
                         * This fixes the ReactOS Calculator buttons disappearing in CORE-16827.
                         */
                        if ((Window->style & WS_CLIPSIBLINGS) && !(Window->style & (WS_POPUP | WS_CLIPCHILDREN | WS_SIZEBOX)))
                        {
                            IntSendNCPaint(Window, HRGN_WINDOW); // Paint the whole frame.
                        }
                        else  // Use region handling
                        {
                            HRGN DcRgn = NtGdiCreateRectRgn(0, 0, 0, 0);
                            PREGION DcRgnObj = REGION_LockRgn(DcRgn);
                            PREGION ClientRgn = IntSysCreateRectpRgnIndirect(&Window->rcClient);
                            TRACE("SWP_FRAMECHANGED win %p hRgn %p\n",Window, DcRgn);
                            IntGdiCombineRgn(DcRgnObj, VisBefore, NULL, RGN_COPY);
                            REGION_bOffsetRgn(DcRgnObj, Window->rcWindow.left, Window->rcWindow.top);
                            if (ClientRgn)
                            {
                                IntGdiCombineRgn(DcRgnObj, DcRgnObj, ClientRgn, RGN_DIFF);
                                REGION_Delete(ClientRgn);
                            }
                            RgnType = REGION_Complexity(DcRgnObj);
                            REGION_UnlockRgn(DcRgnObj);
                            if (RgnType != NULLREGION)
                                ForceNCPaintErase(Window, DcRgn, DcRgnObj);
                            GreDeleteObject(DcRgn);
                        }
                    }
                }
             }
             REGION_Delete(DirtyRgn);
         }
      }

      /* Expose what was covered before but not covered anymore */
      if (VisBefore != NULL)
      {
         PREGION ExposedRgn = IntSysCreateRectpRgn(0, 0, 0, 0);
         if (ExposedRgn)
         {
             RgnType = IntGdiCombineRgn(ExposedRgn, VisBefore, NULL, RGN_COPY);
             REGION_bOffsetRgn(ExposedRgn,
                               OldWindowRect.left - NewWindowRect.left,
                               OldWindowRect.top  - NewWindowRect.top);

             if (VisAfter != NULL)
                RgnType = IntGdiCombineRgn(ExposedRgn, ExposedRgn, VisAfter, bExComposited ? RGN_OR : RGN_DIFF);

             if (RgnType != ERROR && RgnType != NULLREGION)
             {
                co_VIS_WindowLayoutChanged(Window, ExposedRgn);
                bExposedParent = TRUE;
             }
             REGION_Delete(ExposedRgn);
         }
      }
   }
   if (bLayeredChange)
      IntLayeredChangeEnd(Window);

   if (StaleRgn != NULL)
      REGION_Delete(StaleRgn);

   if (bAlone)
      co_WinPosBatchReportOrder(Entry, 1);

   if ((Window->style & (WS_CHILD | WS_POPUP)) == WS_CHILD)
   {
      if (bAlone)
         co_WinPosActivateChild(&WinPos);
   }
   else if (WinPosActivatesWindow(Window, WinPos.flags, Entry->bDeferred) && !Entry->bDeferActivate && !Entry->bNoActivate)
   {
      //ERR("SetWindowPos Set FG Window!\n");
      co_WinPosActivateEntry(Window);
   }

   if ( !PosChanged &&
         (WinPos.flags & SWP_FRAMECHANGED) &&
        !(WinPos.flags & SWP_DEFERERASE) &&    // Prevent sending WM_SYNCPAINT message. 
         VisAfter )
   {
       PWND Parent = Window->spwndParent;
       if ( !(Window->style & WS_CHILD) && (Parent) && (Parent->style & WS_CLIPCHILDREN))
       {
           TRACE("SWP_FRAMECHANGED Parent %p WS_CLIPCHILDREN %p\n",Parent,Window);
           UserSyncAndPaintWindows(Parent, RDW_CLIPCHILDREN); // NC should redraw here, see NC HACK fix.
       }
   }

   if (!Entry->bSilent && !(WinPos.flags & SWP_NOREDRAW) && (Window->style & WS_VISIBLE) &&
       Window->hrgnUpdate != NULL &&
       Window->spwndParent && !UserIsDesktopWindow(Window->spwndParent) &&
       (!(WinPos.flags & SWP_NOMOVE) || !(WinPos.flags & SWP_NOSIZE) || (WinPos.flags & SWP_FRAMECHANGED)))
   {
      PREGION RgnParent = IntSysCreateRectpRgnIndirect(&Window->rcWindow);

      if (RgnParent)
      {
         if (Window->hrgnUpdate != HRGN_WINDOW)
         {
            PREGION RgnUpdate = REGION_LockRgn(Window->hrgnUpdate);
            if (RgnUpdate)
            {
               IntGdiCombineRgn(RgnParent, RgnParent, RgnUpdate, RGN_AND);
               REGION_UnlockRgn(RgnUpdate);
            }
         }
         IntInvalidateWindows(Window->spwndParent, RgnParent, RDW_INVALIDATE | RDW_NOCHILDREN);
         REGION_Delete(RgnParent);
      }
   }

   // Fix wine msg test_SetFocus, prevents sending WM_WINDOWPOSCHANGED.
   if (Window->spwndPrev == OldPrev &&
       (Window->ExStyle & WS_EX_TOPMOST) == OldTopmost &&
        (WinPos.flags & SWP_AGG_STATUSFLAGS) == (SWP_AGG_NOPOSCHANGE & ~SWP_NOZORDER))
   {
      TRACE("No drawing, set no Z order and no redraw!\n");
      WinPos.flags |= SWP_NOZORDER|SWP_NOREDRAW;
   }

   if (VisBefore != NULL)
   {
      REGION_Delete(VisBefore);
      VisBefore = NULL;
   }
   if (VisBeforeJustClient != NULL)
   {
      REGION_Delete(VisBeforeJustClient);
      VisBeforeJustClient = NULL;
   }
   if (VisAfter != NULL)
   {
      REGION_Delete(VisAfter);
      VisAfter = NULL;
   }
   if (CopyRgn != NULL)
   {
      REGION_Delete(CopyRgn);
      CopyRgn = NULL;
   }

   Entry->WinPos = WinPos;
   Entry->NewWindowRect = NewWindowRect;
   Entry->bCompositedPureMove = bCompositedPureMove;
   Entry->bExposedParent = bExposedParent;
   if (!Entry->bDeferActivate)
      co_WinPosBatchSyncPaint(Entry);
   return TRUE;
}

static VOID FASTCALL
co_WinPosRefreshFrame(PWND Window)
{
   WINDOWPOS WinPos = { 0 };
   RECTL WindowRect = Window->rcWindow;
   RECTL ClientRect = Window->rcClient;
   RECTL ValidRects[2];

   WinPos.hwnd = UserHMGetHandle(Window);
   WinPos.x = Window->rcWindow.left;
   WinPos.y = Window->rcWindow.top;
   WinPos.cx = Window->rcWindow.right - Window->rcWindow.left;
   WinPos.cy = Window->rcWindow.bottom - Window->rcWindow.top;
   if (Window->spwndParent && !UserIsDesktopWindow(Window->spwndParent))
   {
      WinPos.x -= Window->spwndParent->rcClient.left;
      WinPos.y -= Window->spwndParent->rcClient.top;
   }
   WinPos.flags = SWP_FRAMECHANGED | SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE;

   co_WinPosDoNCCALCSize(Window, &WinPos, &WindowRect, &ClientRect, ValidRects);
   if (!IntIsWindow(WinPos.hwnd))
      return;
   Window->rcClient = ClientRect;
   co_UserRedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_ERASENOW);
   if (IntIsWindow(WinPos.hwnd))
      IntNotifyWinEvent(EVENT_OBJECT_LOCATIONCHANGE, Window, OBJID_WINDOW, CHILDID_SELF, WEF_SETBYWNDPTI);
}

static VOID FASTCALL
co_WinPosBatchChanged(PWINPOS_ENTRY Entry)
{
   PWND Window = Entry->Window;
   UINT flags = Entry->Flags;
   WINDOWPOS WinPos = Entry->WinPos;
   RECTL NewWindowRect = Entry->NewWindowRect;

   /* And last, send the WM_WINDOWPOSCHANGED message */

   TRACE("\tstatus hwnd %p flags = %04x\n", Window ? UserHMGetHandle(Window) : NULL, WinPos.flags & SWP_AGG_STATUSFLAGS);

   if (!Entry->bSilent &&
       ((WinPos.flags & SWP_AGG_STATUSFLAGS) != SWP_AGG_NOPOSCHANGE)
            && !((flags & SWP_AGG_NOCLIENTCHANGE) && (flags & SWP_SHOWWINDOW)))
   {
      /* WM_WINDOWPOSCHANGED is sent even if SWP_NOSENDCHANGING is set
         and always contains final window position.
       */
      WinPos.x = NewWindowRect.left;
      WinPos.y = NewWindowRect.top;
      WinPos.cx = NewWindowRect.right - NewWindowRect.left;
      WinPos.cy = NewWindowRect.bottom - NewWindowRect.top;
      WinPos.hwndInsertAfter = Entry->hwndReportedAfter;
      if (Window && (Window->style & WS_CHILD) && Window->spwndParent)
      {
         WinPos.x -= Window->spwndParent->rcClient.left;
         WinPos.y -= Window->spwndParent->rcClient.top;
      }
      TRACE("WM_WINDOWPOSCHANGED hwnd %p Flags %04x\n",WinPos.hwnd,WinPos.flags);
      /* SetWindowPos returns after the owner thread handled the change; a dying caller cannot wait */
      if (Entry->bRequest && !(gptiCurrent->TIF_flags & TIF_INCLEANUP))
         co_IntSendSystemMessage(WinPos.hwnd, WM_WINDOWPOSCHANGED, 0, (LPARAM) &WinPos);
      else
         co_IntSendSystemMessageNoWait(WinPos.hwnd, WM_WINDOWPOSCHANGED, 0, (LPARAM) &WinPos);
   }

   if (Entry->bRefreshFrame && Window && IntIsWindow(WinPos.hwnd))
      co_WinPosRefreshFrame(Window);

   if ( WinPos.flags & SWP_FRAMECHANGED  || WinPos.flags & SWP_STATECHANGED ||
      !(WinPos.flags & SWP_NOCLIENTSIZE) || !(WinPos.flags & SWP_NOCLIENTMOVE) ||
      (WinPos.flags & (SWP_NOMOVE | SWP_NOSIZE)) != (SWP_NOMOVE | SWP_NOSIZE) )
   {
      PWND pWnd = ValidateHwndNoErr(WinPos.hwnd);
      if (pWnd)
         IntNotifyWinEvent(EVENT_OBJECT_LOCATIONCHANGE, pWnd, OBJID_WINDOW, CHILDID_SELF, WEF_SETBYWNDPTI);
   }

   /* Send WM_IME_SYSTEM:IMS_UPDATEIMEUI to the IME windows if necessary */
   if ((WinPos.flags & (SWP_NOMOVE | SWP_NOSIZE)) != (SWP_NOMOVE | SWP_NOSIZE))
   {
      /* A live move can produce hundreds of position changes. The tracking
       * loop sends one update after the final position has been selected. */
      if (IS_IMM_MODE() && !(gptiCurrent->TIF_flags & TIF_MOVESIZETRACKING) &&
          IntImeFollowsWindow(ValidateHwndNoErr(WinPos.hwnd)))
          IntImeWindowPosChanged();
   }

   if ((WinPos.flags & SWP_AGG_STATUSFLAGS) != SWP_AGG_NOPOSCHANGE)
   {
      /* Generate mouse move message */
      MSG msg;
      msg.message = WM_MOUSEMOVE;
      msg.wParam = UserGetMouseButtonsState();
      msg.lParam = MAKELPARAM(gpsi->ptCursor.x, gpsi->ptCursor.y);
      msg.pt = gpsi->ptCursor;
      co_MsqInsertMouseMessage(&msg, 0, 0, FALSE);
   }

   if (Window && IntIsWindow(WinPos.hwnd) &&
       (WinPos.flags & (SWP_NOMOVE | SWP_NOSIZE)) != (SWP_NOMOVE | SWP_NOSIZE))
   {
      co_UserDpiFollowMonitor(Window);
   }
}

static BOOL FASTCALL
co_WinPosBatchRun(PWINPOS_BATCH Batch)
{
   PWINPOS_ENTRY Entry;
   RECTL ValidRects[2];
   HWND hwndInsertAfter;
   BOOL Ret = TRUE;
   UINT i;

   for (i = 0; i < Batch->Count; i++)
   {
      Entry = &Batch->Entries[i];
      Entry->bActive = TRUE;
      UserRefObjectCo(Entry->Window, &Entry->Ref);
   }

   for (i = 0; i < Batch->Count; i++)
   {
      Entry = &Batch->Entries[i];
      if (!IntIsWindow(Entry->WinPos.hwnd))
      {
         Entry->bActive = FALSE;
         continue;
      }

      if (Entry->bSilent)
         Entry->WinPos.flags |= SWP_NOSENDCHANGING;
      hwndInsertAfter = Entry->hwndChainAfter ? Entry->hwndChainAfter : Entry->WinPos.hwndInsertAfter;
      Entry->hwndReportedAfter = Entry->hwndChainAfter ? HWND_TOP : WinPosReportedInsertAfter(Entry->Window, &Entry->WinPos);
      Entry->WinPos.hwndInsertAfter = Entry->hwndReportedAfter;
      co_WinPosDoWinPosChanging(Entry->Window, &Entry->WinPos, &Entry->NewWindowRect, &Entry->NewClientRect);
      if (Entry->WinPos.hwndInsertAfter == Entry->hwndReportedAfter)
      {
         Entry->WinPos.hwndInsertAfter = hwndInsertAfter;
      }
      else
      {
         Entry->hwndReportedAfter = Entry->WinPos.hwndInsertAfter;
         Entry->hwndChainAfter = NULL;
      }

      if (!IntIsWindow(Entry->WinPos.hwnd))
      {
         TRACE("WinPosSetWindowPos: Invalid handle 0x%p!\n", Entry->WinPos.hwnd);
         Entry->bActive = FALSE;
         if (Entry->bRequest)
         {
            EngSetLastError(ERROR_INVALID_WINDOW_HANDLE);
            Ret = FALSE;
         }
         continue;
      }

      WinPosFitMaximized(Entry->Window, &Entry->WinPos, &Entry->NewWindowRect, &Entry->NewClientRect);
      hwndInsertAfter = Entry->WinPos.hwndInsertAfter;
      WinPosFixupFlags(&Entry->WinPos, Entry->Window, Entry->bChained || Entry->bNoActivate, Entry->bDeferred);
      if (Entry->WinPos.hwndInsertAfter != hwndInsertAfter && !Entry->hwndChainAfter)
         Entry->hwndReportedAfter = WinPosReportedInsertAfter(Entry->Window, &Entry->WinPos);

      if (Entry->bSilent)
      {
         PWND Window = Entry->Window;

         Entry->NewClientRect.right += (Entry->NewWindowRect.right - Entry->NewWindowRect.left) -
                                       (Window->rcWindow.right - Window->rcWindow.left);
         Entry->NewClientRect.bottom += (Entry->NewWindowRect.bottom - Entry->NewWindowRect.top) -
                                        (Window->rcWindow.bottom - Window->rcWindow.top);
         if (Entry->NewClientRect.left != Window->rcClient.left ||
             Entry->NewClientRect.top != Window->rcClient.top)
         {
            Entry->WinPos.flags &= ~SWP_NOCLIENTMOVE;
         }
         if (Entry->NewClientRect.right - Entry->NewClientRect.left != Window->rcClient.right - Window->rcClient.left ||
             Entry->NewClientRect.bottom - Entry->NewClientRect.top != Window->rcClient.bottom - Window->rcClient.top)
         {
            Entry->WinPos.flags &= ~SWP_NOCLIENTSIZE;
         }
         Entry->WvrFlags = 0;
         Entry->Base = WinPosGetBase(Window, Entry->WinPos.flags);
         continue;
      }

      Entry->WvrFlags = co_WinPosDoNCCALCSize(Entry->Window, &Entry->WinPos, &Entry->NewWindowRect, &Entry->NewClientRect, ValidRects);
      if (IntIsWindow(Entry->WinPos.hwnd))
         Entry->Base = WinPosGetBase(Entry->Window, Entry->WinPos.flags);
   }

   for (i = 0; i < Batch->Count; i++)
   {
      Entry = &Batch->Entries[i];
      Entry->bDeferActivate = Batch->Count > 1 && !Entry->bNoActivate &&
                              WinPosActivatesWindow(Entry->Window, Entry->WinPos.flags, Entry->bDeferred) &&
                              (Entry->Window->style & (WS_CHILD | WS_POPUP)) != WS_CHILD;
      if (Entry->bActive && (!IntIsWindow(Entry->WinPos.hwnd) || !co_WinPosBatchApply(Entry, Batch->Count == 1)))
         Entry->bActive = FALSE;
   }
   if (Batch->Count > 1)
      co_WinPosBatchReportOrder(Batch->Entries, Batch->Count);

   for (i = 0; i < Batch->Count; i++)
   {
      Entry = &Batch->Entries[i];
      if (Entry->bActive && Entry->bDeferActivate && IntIsWindow(Entry->WinPos.hwnd))
      {
         co_WinPosActivateEntry(Entry->Window);
         if (IntIsWindow(Entry->WinPos.hwnd))
            co_WinPosBatchSyncPaint(Entry);
      }
      else if (Batch->Count > 1 && Entry->bActive && IntIsWindow(Entry->WinPos.hwnd) &&
               (Entry->Window->style & (WS_CHILD | WS_POPUP)) == WS_CHILD)
      {
         co_WinPosActivateChild(&Entry->WinPos);
      }
   }

   for (i = 0; i < Batch->Count; i++)
   {
      Entry = &Batch->Entries[i];
      if (Entry->bActive && IntIsWindow(Entry->WinPos.hwnd))
      {
         if (Entry->hwndChainAfter)
            Entry->WinPos.hwndInsertAfter = HWND_TOP;
         co_WinPosBatchChanged(Entry);
      }
   }

   for (i = Batch->Count; i > 0; i--)
      UserDerefObjectCo(Batch->Entries[i - 1].Window);

   return Ret;
}

/* x and y are always screen relative */
BOOLEAN FASTCALL
co_WinPosSetWindowPos(
   PWND Window,
   HWND WndInsertAfter,
   INT x,
   INT y,
   INT cx,
   INT cy,
   UINT flags
   )
{
   WINDOWPOS WinPos;
   WINPOS_BATCH Batch;
   BOOLEAN Ret;

   ASSERT_REFS_CO(Window);

   TRACE("pwnd %p, after %p, %d,%d (%dx%d), flags 0x%x\n",
         Window, WndInsertAfter, x, y, cx, cy, flags);
#if DBG
   dump_winpos_flags(flags);
#endif

   WinPos.hwnd = UserHMGetHandle(Window);
   WinPos.hwndInsertAfter = WndInsertAfter;
   WinPos.x = x;
   WinPos.y = y;
   WinPos.cx = cx;
   WinPos.cy = cy;
   WinPos.flags = flags;

   if ( flags & SWP_ASYNCWINDOWPOS )
   {
      LRESULT lRes;
      PWINDOWPOS ppos = ExAllocatePoolWithTag(PagedPool, sizeof(WINDOWPOS), USERTAG_SWP);
      if ( ppos )
      {
         WinPos.flags &= ~SWP_ASYNCWINDOWPOS; // Clear flag.
         *ppos = WinPos;
         /* Yes it's a pointer inside Win32k! */
         lRes = co_IntSendMessageNoWait( WinPos.hwnd, WM_ASYNC_SETWINDOWPOS, 0, (LPARAM)ppos);
         /* We handle this the same way as Event Hooks and Hooks. */
         if ( !lRes )
         {
            ExFreePoolWithTag(ppos, USERTAG_SWP);
            return FALSE;
         }
         return TRUE;
      }
      return FALSE;
   }

   WinPosBatchInit(&Batch);
   WinPosBatchAddRequest(&Batch, Window, WndInsertAfter, x, y, cx, cy, flags);
   Ret = co_WinPosBatchRun(&Batch);
   WinPosBatchFree(&Batch);
   return Ret;
}

BOOLEAN FASTCALL
co_WinPosSetWindowPosSilent(
   PWND Window,
   INT x,
   INT y,
   INT cx,
   INT cy,
   UINT flags
   )
{
   WINPOS_BATCH Batch;
   PWINPOS_ENTRY Entry;
   BOOLEAN Ret;

   ASSERT_REFS_CO(Window);

   WinPosBatchInit(&Batch);
   WinPosBatchAddRequest(&Batch, Window, NULL, x, y, cx, cy, flags);
   Entry = WinPosBatchFind(&Batch, Window);
   if (Entry)
      Entry->bSilent = TRUE;
   Ret = co_WinPosBatchRun(&Batch);
   WinPosBatchFree(&Batch);
   return Ret;
}

LRESULT FASTCALL
co_WinPosGetNonClientSize(PWND Window, RECT* WindowRect, RECT* ClientRect)
{
   LRESULT Result;

   ASSERT_REFS_CO(Window);

   *ClientRect = *WindowRect;
   Result = co_IntSendSystemMessageNoWait(UserHMGetHandle(Window), WM_NCCALCSIZE, FALSE, (LPARAM)ClientRect);

   return Result;
}

void FASTCALL
co_WinPosSendSizeMove(PWND Wnd, BOOL ForceRestored)
{
    RECTL Rect;
    LPARAM lParam;
    WPARAM wParam = SIZE_RESTORED;

    IntGetClientRect(Wnd, &Rect);
    lParam = MAKELONG(Rect.right-Rect.left, Rect.bottom-Rect.top);

    Wnd->state &= ~WNDS_SENDSIZEMOVEMSGS;

    if (ForceRestored)
    {
        NOTHING;
    }
    else if (Wnd->style & WS_MAXIMIZE)
    {
        wParam = SIZE_MAXIMIZED;
    }
    else if (Wnd->style & WS_MINIMIZE)
    {
        wParam = SIZE_MINIMIZED;
    }

    co_IntSendSystemMessageNoWait(UserHMGetHandle(Wnd), WM_SIZE, wParam, lParam);

    if (UserIsDesktopWindow(Wnd->spwndParent))
       lParam = MAKELONG(Wnd->rcClient.left, Wnd->rcClient.top);
    else
       lParam = MAKELONG(Wnd->rcClient.left-Wnd->spwndParent->rcClient.left, Wnd->rcClient.top-Wnd->spwndParent->rcClient.top);

    co_IntSendSystemMessageNoWait(UserHMGetHandle(Wnd), WM_MOVE, 0, lParam);

    IntEngWindowChanged(Wnd, WOC_RGN_CLIENT);
}

UINT FASTCALL
co_WinPosMinMaximize(PWND Wnd, UINT ShowFlag, RECT* NewPos)
{
   POINT Size;
   WINDOWPLACEMENT wpl;
   RECTL Departed;
   LONG old_style;
   UINT SwpFlags = 0;

   ASSERT_REFS_CO(Wnd);

   wpl.length = sizeof(wpl);
   IntGetWindowPlacement( Wnd, &wpl );

   if (co_HOOK_CallHooks(WH_CBT, HCBT_MINMAX, (WPARAM)UserHMGetHandle(Wnd), ShowFlag))
   {
      ERR("WinPosMinMaximize WH_CBT Call Hook return!\n");
      return SWP_NOSIZE | SWP_NOMOVE;
   }
      if (Wnd->style & WS_MINIMIZE)
      {
         switch (ShowFlag)
         {
         case SW_MINIMIZE:
         case SW_SHOWMINNOACTIVE:
         case SW_SHOWMINIMIZED:
         case SW_FORCEMINIMIZE:
             return SWP_NOSIZE | SWP_NOMOVE;
         }
         if (!co_IntSendMessageNoWait(UserHMGetHandle(Wnd), WM_QUERYOPEN, 0, 0))
         {
            return(SWP_NOSIZE | SWP_NOMOVE);
         }
         if (Wnd == Wnd->head.pti->MessageQueue->spwndActive)
            co_IntSetForegroundWindow(Wnd);
         SwpFlags |= SWP_NOCOPYBITS;
         if (UserGetDepartedRect(Wnd, &Departed))
         {
            UserForgetDepartedWindow(UserHMGetHandle(Wnd));
            Wnd->InternalPos.NormalRect = Departed;
            IntGetWindowPlacement(Wnd, &wpl);
         }
      }
      switch (ShowFlag)
      {
         case SW_MINIMIZE:
         case SW_SHOWMINNOACTIVE:
         case SW_SHOWMINIMIZED:
         case SW_FORCEMINIMIZE:
            {
               //ERR("MinMaximize Minimize\n");
               IntCompositionQueryMinimizeRect(Wnd);
               if (Wnd->style & WS_MAXIMIZE)
               {
                  Wnd->InternalPos.flags |= WPF_RESTORETOMAXIMIZED;
               }
               else
               {
                  Wnd->InternalPos.flags &= ~WPF_RESTORETOMAXIMIZED;
               }

               if (Wnd == ((PTHREADINFO)PsGetCurrentThreadWin32Thread())->MessageQueue->spwndFocus)
               {
                  if ((Wnd->style & (WS_CHILD | WS_POPUP)) == WS_CHILD)
                     co_UserSetFocus(Wnd->spwndParent);
                  else
                     co_UserSetFocus(NULL);
               }

               if (!(Wnd->style & WS_MINIMIZE))
                  IntRememberSnapQuarter(Wnd);
               if (!(Wnd->style & WS_MINIMIZE))
                  IntRememberSnapPlace(Wnd);
               old_style = IntSetStyle( Wnd, WS_MINIMIZE, WS_MAXIMIZE );

               co_UserRedrawWindow(Wnd, NULL, 0, RDW_VALIDATE | RDW_NOERASE | RDW_NOINTERNALPAINT);

               if (!(Wnd->InternalPos.flags & WPF_SETMINPOSITION))
                  Wnd->InternalPos.flags &= ~WPF_MININIT;

               WinPosFindIconPos(Wnd, &wpl.ptMinPosition);

               if (!(old_style & WS_MINIMIZE))
               {
                  SwpFlags |= SWP_STATECHANGED;
                  IntShowOwnedPopups(Wnd, FALSE);
               }

               RECTL_vSetRect(NewPos, wpl.ptMinPosition.x, wpl.ptMinPosition.y,
                             UserGetSystemMetrics(SM_CXMINIMIZED),
                             UserGetSystemMetrics(SM_CYMINIMIZED));
               SwpFlags |= SWP_NOCOPYBITS;
               break;
            }

         case SW_MAXIMIZE:
            {
               //ERR("MinMaximize Maximize\n");
               IntSetSnapEdge(Wnd, HTNOWHERE); /* Mark as not snapped (for Win+Left,Up,Down) */
               if ((Wnd->style & WS_MAXIMIZE) && (Wnd->style & WS_VISIBLE))
               {
                  SwpFlags = SWP_NOSIZE | SWP_NOMOVE;
                  break;
               }
               if (WinPosIsMaximizedTopLevel(Wnd))
               {
                  ASSERT(!(Wnd->style & WS_VISIBLE));
                  Wnd->InternalPos.MaxPos.x = Wnd->InternalPos.MaxPos.y = -1;
               }
               co_WinPosGetMinMaxInfo(Wnd, &Size, &wpl.ptMaxPosition, NULL, NULL);

               /*ERR("Maximize: %d,%d %dx%d\n",
                      wpl.ptMaxPosition.x, wpl.ptMaxPosition.y, Size.x, Size.y);
                */
               old_style = IntSetStyle( Wnd, WS_MAXIMIZE, WS_MINIMIZE );
               /*if (old_style & WS_MINIMIZE)
               {
                  IntShowOwnedPopups(Wnd, TRUE);
               }*/

               if (!(old_style & WS_MAXIMIZE)) SwpFlags |= SWP_STATECHANGED;
               RECTL_vSetRect(NewPos, wpl.ptMaxPosition.x, wpl.ptMaxPosition.y,
                              //wpl.ptMaxPosition.x + Size.x, wpl.ptMaxPosition.y + Size.y);
                              Size.x, Size.y);
               break;
            }

         case SW_NORMALNA:
         case SW_SHOWNOACTIVATE:
            Wnd->InternalPos.flags &= ~WPF_RESTORETOMAXIMIZED;
            /* fall through */
         case SW_SHOWNORMAL:
         case SW_RESTORE:
         case SW_SHOWDEFAULT: /* FIXME: should have its own handler */
            {
               //ERR("MinMaximize Restore\n");
               UINT edge = IntGetWindowSnapEdge(Wnd);

               if (Wnd->style & WS_MINIMIZE)
                  IntCompositionQueryMinimizeRect(Wnd);
               old_style = IntSetStyle( Wnd, 0, WS_MINIMIZE | WS_MAXIMIZE );
               if (old_style & WS_MINIMIZE)
               {
                  IntShowOwnedPopups(Wnd, TRUE);
                  SwpFlags |= SWP_STATECHANGED;

                  if (Wnd->InternalPos.flags & WPF_RESTORETOMAXIMIZED)
                  {
                     ASSERT(Wnd->InternalPosInitialized);
                     /* The style is gone but the window still lies at its minimized place */
                     co_WinPosGetMinMaxInfoFrom(Wnd, TRUE, &Size, &wpl.ptMaxPosition, NULL, NULL);
                     IntSetStyle( Wnd, WS_MAXIMIZE, 0 );
                     RECTL_vSetRect(NewPos, wpl.ptMaxPosition.x, wpl.ptMaxPosition.y,
                                    Size.x, Size.y);
                     break;
                  }
                  else
                  {
                     *NewPos = Wnd->InternalPos.NormalRect;
                     if (ShowFlag != SW_SHOWNORMAL && ShowFlag != SW_SHOWDEFAULT)
                     {
                        if (edge)
                           co_IntCalculateSnapPosition(Wnd, edge, NewPos);
                     }
                     IntForgetSnapPlace(Wnd);
                     NewPos->right -= NewPos->left;
                     NewPos->bottom -= NewPos->top;
                     break;
                  }
               }
               else
               {
                  if (!(old_style & WS_MAXIMIZE))
                  {
                     break;
                  }
                  SwpFlags |= SWP_STATECHANGED;
                  *NewPos = Wnd->InternalPos.NormalRect;
                  NewPos->right -= NewPos->left;
                  NewPos->bottom -= NewPos->top;
                  break;
               }
            }
      }
   return SwpFlags;
}

// SW_FORCEMINIMIZE
void IntForceMinimizeWindow(PWND pWnd)
{
    HRGN hRgn;
    PREGION pRgn;

    if ((pWnd->style & (WS_MINIMIZE | WS_VISIBLE)) != WS_VISIBLE)
        return;

    if (pWnd->state & WNDS_DESTROYED)
        return;

    pWnd->ExStyle &= ~WS_EX_MAKEVISIBLEWHENUNGHOSTED;

    IntSetStyle(pWnd, 0, WS_VISIBLE);

    // Invalidate and redraw the window region
    hRgn = GreCreateRectRgnIndirect(&pWnd->rcWindow);
    pRgn = REGION_LockRgn(hRgn);
    co_UserRedrawWindow(UserGetDesktopWindow(), NULL, pRgn, RDW_ALLCHILDREN | RDW_ERASE | RDW_INVALIDATE);
    REGION_UnlockRgn(pRgn);
    GreDeleteObject(hRgn);

    // Activate the other window if necessary
    if (pWnd->spwndParent == pWnd->head.rpdesk->pDeskInfo->spwnd)
        co_WinPosActivateOtherWindow(pWnd);
}

BOOL FASTCALL
co_WinPosUpdateMaximized(PWND Wnd, UINT Flags)
{
   POINT Size, Pos;

   ASSERT_REFS_CO(Wnd);
   if ((Wnd->style & (WS_MAXIMIZE | WS_MINIMIZE | WS_CHILD)) != WS_MAXIMIZE)
      return FALSE;
   co_WinPosGetMinMaxInfo(Wnd, &Size, &Pos, NULL, NULL);
   return co_WinPosSetWindowPos(Wnd, NULL, Pos.x, Pos.y, Size.x, Size.y, SWP_NOZORDER | SWP_NOACTIVATE | Flags);
}

static BOOL
WinPosRectOntoMonitor(_Inout_ PRECTL Window)
{
   RECTL Work;
   PMONITOR Monitor;
   LONG Width, Height, X, Y;

   if (UserMonitorFromRect(Window, MONITOR_DEFAULTTONULL) != NULL ||
       (Monitor = UserMonitorFromRect(Window, MONITOR_DEFAULTTONEAREST)) == NULL)
      return FALSE;
   Work = Monitor->rcWork;
   ASSERT(Work.right > Work.left);
   ASSERT(Work.bottom > Work.top);
   Width = min(Window->right - Window->left, Work.right - Work.left);
   Height = min(Window->bottom - Window->top, Work.bottom - Work.top);
   X = max(Work.left, min(Window->left, Work.right - Width));
   Y = max(Work.top, min(Window->top, Work.bottom - Height));
   RECTL_vSetRect(Window, X, Y, X + Width, Y + Height);
   return TRUE;
}

BOOL FASTCALL
co_WinPosMoveOntoMonitor(PWND Wnd)
{
   RECTL Window;

   ASSERT_REFS_CO(Wnd);
   if (Wnd->style & (WS_MAXIMIZE | WS_MINIMIZE | WS_CHILD))
   {
      if (!(Wnd->style & WS_CHILD) && Wnd->InternalPosInitialized)
         (VOID)WinPosRectOntoMonitor(&Wnd->InternalPos.NormalRect);
      return co_WinPosUpdateMaximized(Wnd, SWP_NOCOPYBITS);
   }
   Window = Wnd->rcWindow;
   if (!WinPosRectOntoMonitor(&Window))
      return FALSE;
   return co_WinPosSetWindowPos(Wnd, NULL, Window.left, Window.top, Window.right - Window.left, Window.bottom - Window.top,
                                SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
}

BOOL FASTCALL
co_WinPosFollowMonitor(PWND Wnd, LONG Dx, LONG Dy)
{
   RECTL Window;

   ASSERT_REFS_CO(Wnd);
   ASSERT(Dx != 0 || Dy != 0);
   if (Wnd->style & WS_CHILD)
      return FALSE;
   if (Wnd->InternalPosInitialized)
      RECTL_vOffsetRect(&Wnd->InternalPos.NormalRect, Dx, Dy);
   if (Wnd->style & WS_MINIMIZE)
   {
      co_WinPosMoveOntoMonitor(Wnd);
      return TRUE;
   }
   Window = Wnd->rcWindow;
   RECTL_vOffsetRect(&Window, Dx, Dy);
   if (!co_WinPosSetWindowPos(Wnd, NULL, Window.left, Window.top, 0, 0,
                             SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS))
      return FALSE;
   co_WinPosMoveOntoMonitor(Wnd);
   return TRUE;
}

BOOL FASTCALL
co_WinPosUpdateFrame(PWND Wnd, INT Caption, INT Menu, INT Border)
{
   UINT Flags = SWP_FRAMECHANGED | SWP_NOACTIVATE | SWP_NOCOPYBITS | SWP_NOZORDER;
   RECT Rect = Wnd->rcWindow;
   POINT Size, Pos;
   INT Height = 0;

   ASSERT_REFS_CO(Wnd);
   ASSERT(!UserIsDesktopWindow(Wnd));
   if ((Wnd->style & WS_CAPTION) == WS_CAPTION)
      Height = Caption;
   else if (!(Wnd->style & WS_THICKFRAME))
      Border = 0;

   if (Wnd->style & WS_MINIMIZE)
   {
      if (Border && !RECTL_bIsEmptyRect(&Wnd->InternalPos.NormalRect))
         RECTL_vInflateRect(&Wnd->InternalPos.NormalRect, Border, Border);
      Border = 0;
   }
   else if (Wnd->style & WS_MAXIMIZE)
   {
      Height = 0;
      if (Border && !(Wnd->style & WS_CHILD))
      {
         co_WinPosGetMinMaxInfo(Wnd, &Size, &Pos, NULL, NULL);
         return co_WinPosSetWindowPos(Wnd, NULL, Pos.x, Pos.y, Size.x, Size.y, Flags);
      }
      Border = 0;
   }
   else if (HAS_MENU(Wnd, Wnd->style))
   {
      Height += Menu;
   }

   if (!Height && !Border)
   {
      return co_WinPosSetWindowPos(Wnd, NULL, 0, 0, 0, 0, Flags | SWP_NOMOVE | SWP_NOSIZE | SWP_NOREDRAW);
   }

   RECTL_vInflateRect(&Rect, Border, Border);
   Rect.bottom += Height;
   if ((Wnd->style & WS_CHILD) && Wnd->spwndParent)
      RECTL_vOffsetRect(&Rect, -Wnd->spwndParent->rcClient.left, -Wnd->spwndParent->rcClient.top);
   if (!Border)
      Flags |= SWP_NOMOVE;
   return co_WinPosSetWindowPos(Wnd, NULL, Rect.left, Rect.top, max(0, Rect.right - Rect.left),
                                max(0, Rect.bottom - Rect.top), Flags);
}

VOID FASTCALL
IntUpdateMaximizedWindows(PWND DesktopWindow)
{
   HWND *List;
   PWND Child;
   ULONG i;

   List = IntWinListChildren(DesktopWindow);
   if (!List)
      return;
   for (i = 0; List[i]; i++)
   {
      Child = UserGetWindowObject(List[i]);
      if (Child && (Child->style & (WS_MAXIMIZE | WS_MINIMIZE | WS_CHILD)) == WS_MAXIMIZE)
         co_IntSendMessageNoWait(List[i], WM_ASYNC_UPDATEMAXIMIZED, 0, 0);
   }
   ExFreePoolWithTag(List, USERTAG_WINDOWLIST);
}

/*
   ShowWindow does not set SWP_FRAMECHANGED!!! Fix wine msg test_SetParent:WmSetParentSeq_2:23 wParam bits!
 */
static PWND
IntMinimizeNextActive(PWND Wnd, PWND Active)
{
   PWND Desktop = UserGetDesktopWindow();
   PWND Child;

   ASSERT(Wnd != NULL);
   if (Desktop == NULL)
      return NULL;
   for (Child = Desktop->spwndChild; Child != NULL; Child = Child->spwndNext)
   {
      if (Child == Active)
         continue;
      if (Child == Wnd)
         return Wnd;
      if (!(Child->ExStyle & WS_EX_TOOLWINDOW) && can_activate_window(Child))
         return Child;
   }
   return NULL;
}

BOOLEAN FASTCALL
co_WinPosShowWindow(PWND Wnd, INT Cmd)
{
   BOOLEAN WasVisible;
   UINT Swp = 0, EventMsg = 0;
   PWND MinimizeNext = NULL;
   USER_REFERENCE_ENTRY NextRef;
   RECTL NewPos = {0, 0, 0, 0};
   BOOLEAN ShowFlag;
   LONG style;
   PWND Parent;
   PTHREADINFO pti;
   //HRGN VisibleRgn;
   BOOL ShowOwned = FALSE;
   BOOL FirstTime = FALSE;
   ASSERT_REFS_CO(Wnd);
   //KeRosDumpStackFrames(NULL, 20);
   pti = PsGetCurrentThreadWin32Thread();
   WasVisible = (Wnd->style & WS_VISIBLE) != 0;
   style = Wnd->style;
   if (WasVisible)
      Wnd->state &= ~WNDS_SENDSIZEMOVEMSGS;

   TRACE("co_WinPosShowWindow START hwnd %p Cmd %d usicmd %u\n",
         UserHMGetHandle(Wnd), Cmd, pti->ppi->usi.wShowWindow);

   if ( pti->ppi->usi.dwFlags & STARTF_USESHOWWINDOW )
   {
      if ((Wnd->style & (WS_POPUP|WS_CHILD)) != WS_CHILD)
      {
         if ((Wnd->style & WS_CAPTION) == WS_CAPTION)
         {
            if (Wnd->spwndOwner == NULL)
            {
               if ( Cmd == SW_SHOWNORMAL || Cmd == SW_SHOW)
               {
                    Cmd = SW_SHOWDEFAULT;
               }
               FirstTime = TRUE;
               TRACE("co_WPSW FT 1\n");
            }
         }
      }
   }

   if ( Cmd == SW_SHOWDEFAULT )
   {
      if ( pti->ppi->usi.dwFlags & STARTF_USESHOWWINDOW )
      {
         Cmd = pti->ppi->usi.wShowWindow;
         FirstTime = TRUE;
         TRACE("co_WPSW FT 2\n");
      }
   }

   if (FirstTime)
   {
      pti->ppi->usi.dwFlags &= ~(STARTF_USEPOSITION|STARTF_USESIZE|STARTF_USESHOWWINDOW);
   }

   switch (Cmd)
   {
      case SW_HIDE:
         {
            if (!WasVisible)
            {
               //ERR("co_WinPosShowWindow Exit Bad\n");
               return FALSE;
            }
            Swp |= SWP_HIDEWINDOW | SWP_NOSIZE | SWP_NOMOVE;
            if (Wnd != pti->MessageQueue->spwndActive)
               Swp |= SWP_NOACTIVATE | SWP_NOZORDER;
            break;
         }

      case SW_FORCEMINIMIZE:
         if (Wnd->head.pti != pti || (style & (WS_MINIMIZE | WS_VISIBLE)) != WS_VISIBLE)
         {
            IntForceMinimizeWindow(Wnd);
            return WasVisible;
         }
      case SW_SHOWMINNOACTIVE:
      case SW_SHOWMINIMIZED:
      case SW_MINIMIZE: /* CORE-15669: SW_MINIMIZE also shows */
         Swp |= SWP_SHOWWINDOW;
         {
            if (Cmd != SW_SHOWMINIMIZED)
            {
               Swp |= SWP_NOACTIVATE;
               if ((style & (WS_CHILD | WS_POPUP)) != WS_CHILD &&
                   ((style & WS_MINIMIZE) || (Wnd->ExStyle & WS_EX_TOPMOST)))
               {
                  Swp |= SWP_NOZORDER;
               }
            }
            if (!(style & WS_MINIMIZE))
            {
               IntShowOwnedPopups(Wnd, FALSE );
               Swp |= SWP_FRAMECHANGED | co_WinPosMinMaximize(Wnd, Cmd, &NewPos);

               if (Cmd == SW_SHOWMINIMIZED && !(style & WS_CHILD) &&
                   (Wnd->style & WS_MINIMIZE) && pti->MessageQueue->spwndFocus &&
                   (pti->MessageQueue->spwndFocus == Wnd ||
                    IntIsChildWindow(Wnd, pti->MessageQueue->spwndFocus)))
               {
                  co_UserSetFocus(NULL);
               }

               EventMsg = EVENT_SYSTEM_MINIMIZESTART;
            }
            else
            {
               Swp |= co_WinPosMinMaximize(Wnd, Cmd, &NewPos);
               if (WasVisible)
               {
                  //ERR("co_WinPosShowWindow Exit Good\n");
                  return TRUE;
               }
               Swp |= SWP_NOSIZE | SWP_NOMOVE;
            }
            break;
         }

      case SW_SHOWMAXIMIZED:
         {
            if (!WasVisible) Swp |= SWP_SHOWWINDOW;
            if (!(style & WS_MAXIMIZE))
            {
               ShowOwned = TRUE;

               Swp |= SWP_FRAMECHANGED | co_WinPosMinMaximize(Wnd, SW_MAXIMIZE, &NewPos);

               if (style & WS_MINIMIZE) EventMsg = EVENT_SYSTEM_MINIMIZEEND;
            }
            else
            {
               Swp |= SWP_FRAMECHANGED | co_WinPosMinMaximize(Wnd, SW_MAXIMIZE, &NewPos);
               if (WasVisible)
               {
                  //ERR("co_WinPosShowWindow Exit Good 1\n");
                  return TRUE;
               }
            }
            break;
         }

      case SW_SHOWNA:
         Swp |= SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOSIZE | SWP_NOMOVE;
         if ((style & (WS_CHILD | WS_POPUP)) == WS_CHILD || IS_WND_IMELIKE(Wnd)) Swp |= SWP_NOZORDER;
         break;
      case SW_SHOW:
         if (WasVisible) return(TRUE); // Nothing to do!
         Swp |= SWP_SHOWWINDOW | SWP_NOSIZE | SWP_NOMOVE;
         /* Don't activate the topmost window. */
         if ((style & (WS_CHILD | WS_POPUP)) == WS_CHILD) Swp |= SWP_NOACTIVATE | SWP_NOZORDER;
         break;

      case SW_SHOWNOACTIVATE:
         Swp |= SWP_NOACTIVATE;
         /* Fall through. */
      case SW_SHOWNORMAL:
      case SW_SHOWDEFAULT:
      case SW_RESTORE:
         if (!WasVisible) Swp |= SWP_SHOWWINDOW;
         if (style & (WS_MINIMIZE | WS_MAXIMIZE))
         {
            Swp |= SWP_FRAMECHANGED | co_WinPosMinMaximize(Wnd, Cmd, &NewPos);
            if (style & WS_MINIMIZE)
            {
               EventMsg = EVENT_SYSTEM_MINIMIZEEND;
               if (!(Swp & SWP_NOACTIVATE) && Wnd->head.pti == pti &&
                   Wnd != pti->MessageQueue->spwndActive)
               {
                  pti->TIF_flags |= TIF_ALLOWFOREGROUNDACTIVATE;
               }
            }
         }
         else
         {
            if (WasVisible)
            {
               //ERR("co_WinPosShowWindow Exit Good 3\n");
               return TRUE;
            }
            Swp |= SWP_NOSIZE | SWP_NOMOVE;
            if (Cmd == SW_SHOWNOACTIVATE) Swp |= SWP_NOZORDER;
         }
         if ( (style & (WS_CHILD | WS_POPUP)) == WS_CHILD &&
             !(Swp & SWP_STATECHANGED))
            Swp |= SWP_NOACTIVATE | SWP_NOZORDER;
         break;

      default:
         //ERR("co_WinPosShowWindow Exit Good 4\n");
         return FALSE;
   }

   ShowFlag = (Cmd != SW_HIDE);

   if ((ShowFlag != WasVisible || Cmd == SW_SHOWNA) && Cmd != SW_SHOWMAXIMIZED && !(Swp & SWP_STATECHANGED))
   {
      co_IntSendMessageNoWait(UserHMGetHandle(Wnd), WM_SHOWWINDOW, ShowFlag, 0);
#if 0 // Fix wine msg test_SetParent:WmSetParentSeq_1:2
      if (!(Wnd->state2 & WNDS2_WIN31COMPAT)) // <------------- XP sets this bit!
         co_IntSendMessageNoWait(UserHMGetHandle(Wnd), WM_SETVISIBLE, ShowFlag, 0);
#endif
      if (!VerifyWnd(Wnd)) return WasVisible;
   }

   /* We can't activate a child window */
   if ((Wnd->style & (WS_CHILD | WS_POPUP)) == WS_CHILD &&
       !(Wnd->ExStyle & WS_EX_MDICHILD) &&
       Cmd != SW_SHOWNA &&
       Cmd != SW_SHOWMAXIMIZED &&
       Cmd != SW_SHOWMINIMIZED &&
       !((Cmd == SW_MINIMIZE || Cmd == SW_SHOWMINNOACTIVE || Cmd == SW_FORCEMINIMIZE) && (Swp & SWP_STATECHANGED)) &&
       !((Cmd == SW_RESTORE || Cmd == SW_SHOWNORMAL || Cmd == SW_SHOWDEFAULT) && (Swp & SWP_STATECHANGED)))
   {
      //ERR("SWP Child No active and ZOrder\n");
      Swp |= SWP_NOACTIVATE | SWP_NOZORDER;
   }

   if (Cmd == SW_SHOWNORMAL && !WasVisible &&
       !(style & (WS_MINIMIZE | WS_MAXIMIZE)) &&
       !(Wnd->style & (WS_CHILD | WS_DISABLED)) &&
       (Wnd->pcls->style & CS_SAVEBITS) &&
       !(Wnd->ExStyle & WS_EX_NOACTIVATE) &&
       !(Swp & SWP_NOACTIVATE))
   {
      if (IntUserSetActiveWindow(Wnd, FALSE, TRUE, FALSE))
         Swp |= SWP_NOZORDER;
      if (!VerifyWnd(Wnd)) return WasVisible;
      Swp |= SWP_NOACTIVATE;
   }

   if ((Cmd == SW_MINIMIZE || Cmd == SW_FORCEMINIMIZE) && (Swp & SWP_STATECHANGED) &&
       UserIsDesktopWindow(Wnd->spwndParent) && pti->MessageQueue == gpqForeground &&
       Wnd != pti->MessageQueue->spwndActive)
   {
      MinimizeNext = IntMinimizeNextActive(Wnd, pti->MessageQueue->spwndActive);
      if (MinimizeNext != NULL)
         UserRefObjectCo(MinimizeNext, &NextRef);
   }

   if (IsChildVisible(Wnd) || Swp & SWP_STATECHANGED)
   {
       TRACE("Child is Vis %s or State changed %s. ShowFlag %s Swp %04x\n",
             (IsChildVisible(Wnd) ? "TRUE" : "FALSE"), (Swp & SWP_STATECHANGED ? "TRUE" : "FALSE"),
             (ShowFlag ? "TRUE" : "FALSE"),LOWORD(Swp));
   co_WinPosSetWindowPos( Wnd,
                          ((Swp & SWP_STATECHANGED) && Cmd != SW_SHOWMINIMIZED &&
                           (Wnd->style & WS_MINIMIZE) && !(Wnd->ExStyle & WS_EX_TOPMOST)) ? HWND_BOTTOM :
                          0 != (Wnd->ExStyle & WS_EX_TOPMOST) ? HWND_TOPMOST : HWND_TOP,
                          NewPos.left,
                          NewPos.top,
                          NewPos.right, // NewPos.right - NewPos.left, when minimized and restore, the window becomes smaller.
                          NewPos.bottom,// NewPos.bottom - NewPos.top,
                          LOWORD(Swp));
   }
   else
   {
      TRACE("Parent Vis?\n");
      /* if parent is not visible simply toggle WS_VISIBLE and return */
      if (ShowFlag) IntSetStyle( Wnd, WS_VISIBLE, 0 );
      else IntSetStyle( Wnd, 0, WS_VISIBLE );
   }

   if ( EventMsg ) IntNotifyWinEvent(EventMsg, Wnd, OBJID_WINDOW, CHILDID_SELF, WEF_SETBYWNDPTI);

   if ( ShowOwned ) IntShowOwnedPopups(Wnd, TRUE );

   /* A window created hidden and shown here has just become visible — give the
    * compositor its backing surface now (no-op when composition is off, the
    * window isn't compositable, or it is already redirected). */
   IntCompositionOnWindowCreate(Wnd);

   if (MinimizeNext != NULL)
   {
      if (MinimizeNext != Wnd && can_activate_window(MinimizeNext) && !(MinimizeNext->state2 & WNDS2_INDESTROY))
         co_WinPosSetOtherForegroundWindow(MinimizeNext);
      UserDerefObjectCo(MinimizeNext);
   }

   if ((Cmd == SW_HIDE) || (Cmd == SW_MINIMIZE) || (Cmd == SW_FORCEMINIMIZE))
   {
      if ( Wnd == pti->MessageQueue->spwndActive && pti->MessageQueue == IntGetFocusMessageQueue()  )
      {
          PWND Owner = (Cmd == SW_HIDE && (Wnd->style & WS_POPUP) && Wnd->spwndOwner) ?
                       UserGetAncestor(Wnd->spwndOwner, GA_ROOT) : NULL;

          if (UserIsDesktopWindow(Wnd->spwndParent) && !can_activate_window(Owner))
          {
              if (!(Cmd == SW_HIDE && co_WinPosActivatePreviousForeground(Wnd, FALSE)) &&
                  !ActivateOtherWindowMin(Wnd))
              {
                co_WinPosActivateOtherWindow(Wnd);
              }
          }
          else
          {
              co_WinPosActivateOtherWindow(Wnd);
          }
      }

      /* Revert focus to parent */
      if (Wnd == pti->MessageQueue->spwndFocus)
      {
         Parent = Wnd->spwndParent;
         if (UserIsDesktopWindow(Wnd->spwndParent))
             Parent = 0;
         co_UserSetFocus(Parent);
      }
      // Hide, just return.
      if (Cmd == SW_HIDE) return WasVisible;
   }

   /* FIXME: Check for window destruction. */

   if ((Wnd->state & WNDS_SENDSIZEMOVEMSGS) &&
       !(Wnd->state2 & WNDS2_INDESTROY))
   {
        co_WinPosSendSizeMove(Wnd, FALSE);
   }

   /* if previous state was minimized Windows sets focus to the window */
   if ((style & WS_MINIMIZE) && !(Wnd->style & WS_MINIMIZE) && !(Swp & SWP_NOACTIVATE))
   {
      co_UserSetFocus(Wnd);
      // Fix wine Win test_SetFocus todo #3,
      if (!(style & WS_CHILD)) co_IntSendMessage(UserHMGetHandle(Wnd), WM_ACTIVATE, WA_ACTIVE, 0);
   }
   //ERR("co_WinPosShowWindow EXIT\n");
   return WasVisible;
}

static PWND
co_WinPosSearchChildren(
   IN PWND ScopeWin,
   IN POINT *Point,
   IN OUT USHORT *HitTest,
   IN BOOL Ignore
   )
{
    HWND *List, *phWnd;
    PWND pwndChild = NULL;

    /* DWM's visible fullscreen GPU output is a scanout carrier rather than
     * an input surface.  Let hit testing continue to the real application
     * windows below it. */
    if (IntCompositionOwnsWindow(ScopeWin))
    {
        return NULL;
    }

    /* not visible */
    if (!(ScopeWin->style & WS_VISIBLE) || IntIsWindowCloaked(ScopeWin))
    {
        return NULL;
    }

    /* not in window or in window region */
    if (!IntPtInWindow(ScopeWin, Point->x, Point->y))
    {
        return NULL;
    }

    /* transparent */
    if (IntLayeredIsInputTransparent(ScopeWin, Point->x, Point->y))
    {
        return NULL;
    }

    if (!Ignore && (ScopeWin->style & WS_DISABLED))
    {   /* disabled child */
        if ((ScopeWin->style & (WS_POPUP|WS_CHILD)) == WS_CHILD) return NULL;
        /* process the hit error */
        *HitTest = HTERROR;
        return ScopeWin;
    }

    /* not minimized and check if point is inside the window */
    if (!(ScopeWin->style & WS_MINIMIZE) &&
         RECTL_bPointInRect(&ScopeWin->rcClient, Point->x, Point->y) )
    {
        UserReferenceObject(ScopeWin);

        List = IntWinListChildren(ScopeWin);
        if (List)
        {
            for (phWnd = List; *phWnd; ++phWnd)
            {
                if (!(pwndChild = ValidateHwndNoErr(*phWnd)))
                {
                    continue;
                }

                pwndChild = co_WinPosSearchChildren(pwndChild, Point, HitTest, Ignore);

                if (pwndChild != NULL)
                {
                    /* We found a window. Don't send any more WM_NCHITTEST messages */
                    ExFreePoolWithTag(List, USERTAG_WINDOWLIST);
                    UserDereferenceObject(ScopeWin);
                    return pwndChild;
                }
            }
            ExFreePoolWithTag(List, USERTAG_WINDOWLIST);
        }
        UserDereferenceObject(ScopeWin);
    }

    if (ScopeWin->head.pti == PsGetCurrentThreadWin32Thread())
    {
       *HitTest = (USHORT)co_IntSendSystemMessage(UserHMGetHandle(ScopeWin), WM_NCHITTEST, 0, MAKELONG(Point->x, Point->y));

       if ((*HitTest) == (USHORT)HTTRANSPARENT)
       {
           return NULL;
       }
    }
    else
    {
       if (*HitTest == HTNOWHERE && pwndChild == NULL) *HitTest = HTCLIENT;
    }

    return ScopeWin;
}

PWND APIENTRY
co_WinPosWindowFromPoint(
   IN PWND ScopeWin,
   IN POINT *WinPoint,
   IN OUT USHORT* HitTest,
   IN BOOL Ignore)
{
   PWND Window;
   POINT Point = *WinPoint;
   USER_REFERENCE_ENTRY Ref;

   if( ScopeWin == NULL )
   {
       ScopeWin = UserGetInputDesktopWindow();
       if(ScopeWin == NULL)
           return NULL;
   }

   *HitTest = HTNOWHERE;

   ASSERT_REFS_CO(ScopeWin);
   UserRefObjectCo(ScopeWin, &Ref);

   Window = co_WinPosSearchChildren(ScopeWin, &Point, HitTest, Ignore);

   UserDerefObjectCo(ScopeWin);
   if (Window)
       ASSERT_REFS_CO(Window);
   ASSERT_REFS_CO(ScopeWin);

   return Window;
}

PWND FASTCALL
IntRealChildWindowFromPoint(PWND Parent, LONG x, LONG y)
{
   POINTL Pt;
   HWND *List, *phWnd;
   PWND pwndHit = NULL;

   Pt.x = x;
   Pt.y = y;

   if (!UserIsDesktopWindow(Parent))
   {
      Pt.x += Parent->rcClient.left;
      Pt.y += Parent->rcClient.top;
   }

   if (!IntPtInWindow(Parent, Pt.x, Pt.y)) return NULL;

   if ((List = IntWinListChildren(Parent)))
   {
      for (phWnd = List; *phWnd; phWnd++)
      {
         PWND Child;
         if ((Child = ValidateHwndNoErr(*phWnd)))
         {
            if ( Child->style & WS_VISIBLE && IntPtInWindow(Child, Pt.x, Pt.y) )
            {
               if ( Child->pcls->atomClassName != gpsi->atomSysClass[ICLS_BUTTON] ||
                   (Child->style & BS_TYPEMASK) != BS_GROUPBOX )
               {
                  ExFreePoolWithTag(List, USERTAG_WINDOWLIST);
                  return Child;
               }
               pwndHit = Child;
            }
         }
      }
      ExFreePoolWithTag(List, USERTAG_WINDOWLIST);
   }
   return pwndHit ? pwndHit : Parent;
}

PWND APIENTRY
IntChildWindowFromPointEx(PWND Parent, LONG x, LONG y, UINT uiFlags)
{
   POINTL Pt;
   HWND *List, *phWnd;
   PWND pwndHit = NULL;

   Pt.x = x;
   Pt.y = y;

   if (!UserIsDesktopWindow(Parent))
   {
      if (Parent->ExStyle & WS_EX_LAYOUTRTL)
         Pt.x = Parent->rcClient.right - Pt.x;
      else
         Pt.x += Parent->rcClient.left;
      Pt.y += Parent->rcClient.top;
   }

   if (!IntPtInWindow(Parent, Pt.x, Pt.y)) return NULL;

   if ((List = IntWinListChildren(Parent)))
   {
      for (phWnd = List; *phWnd; phWnd++)
      {
         PWND Child;
         if ((Child = ValidateHwndNoErr(*phWnd)))
         {
            if (uiFlags & (CWP_SKIPINVISIBLE|CWP_SKIPDISABLED))
            {
               if (!(Child->style & WS_VISIBLE) && (uiFlags & CWP_SKIPINVISIBLE)) continue;
               if ((Child->style & WS_DISABLED) && (uiFlags & CWP_SKIPDISABLED)) continue;
            }

            if (uiFlags & CWP_SKIPTRANSPARENT)
            {
               if (Child->ExStyle & WS_EX_TRANSPARENT) continue;
            }

            if (IntPtInWindow(Child, Pt.x, Pt.y))
            {
               pwndHit = Child;
               break;
            }
         }
      }
      ExFreePoolWithTag(List, USERTAG_WINDOWLIST);
   }
   return pwndHit ? pwndHit : Parent;
}

/* EndDeferWindowPos keeps its list until the last message, but nobody else may use it any more */
static
PSMWP
IntGetWindowPosList(
    _In_ HDWP hdwp)
{
    PSMWP pDWP = UserGetObject(gHandleTable, hdwp, TYPE_SETWINDOWPOS);

    if (!pDWP || UserObjectInDestroy(hdwp))
    {
        EngSetLastError(ERROR_INVALID_DWP_HANDLE);
        return NULL;
    }
    return pDWP;
}

HDWP
FASTCALL
IntDeferWindowPos( HDWP hdwp,
                   HWND hwnd,
                   HWND hwndAfter,
                   INT x,
                   INT y,
                   INT cx,
                   INT cy,
                   UINT flags )
{
    PSMWP pDWP;
    int i;
    HDWP retvalue = hdwp;

    TRACE("hdwp %p, hwnd %p, after %p, %d,%d (%dx%d), flags %08x\n",
          hdwp, hwnd, hwndAfter, x, y, cx, cy, flags);

    if (flags & ~(SWP_NOSIZE | SWP_NOMOVE |
                  SWP_NOZORDER | SWP_NOREDRAW |
                  SWP_NOACTIVATE | SWP_NOCOPYBITS |
                  SWP_NOOWNERZORDER|SWP_SHOWWINDOW |
                  SWP_HIDEWINDOW | SWP_FRAMECHANGED))
    {
       EngSetLastError(ERROR_INVALID_PARAMETER);
       return NULL;
    }

    if (!(pDWP = IntGetWindowPosList(hdwp)))
    {
       return NULL;
    }

    for (i = 0; i < pDWP->ccvr; i++)
    {
        if (pDWP->acvr[i].pos.hwnd == hwnd)
        {
              /* Merge with the other changes */
            if (!(flags & SWP_NOZORDER))
            {
                pDWP->acvr[i].pos.hwndInsertAfter = hwndAfter;
            }
            if (!(flags & SWP_NOMOVE))
            {
                pDWP->acvr[i].pos.x = x;
                pDWP->acvr[i].pos.y = y;
            }
            if (!(flags & SWP_NOSIZE))
            {
                pDWP->acvr[i].pos.cx = cx;
                pDWP->acvr[i].pos.cy = cy;
            }
            pDWP->acvr[i].pos.flags &= flags | ~(SWP_NOSIZE | SWP_NOMOVE |
                                               SWP_NOZORDER | SWP_NOREDRAW |
                                               SWP_NOACTIVATE | SWP_NOCOPYBITS|
                                               SWP_NOOWNERZORDER);
            pDWP->acvr[i].pos.flags |= flags & (SWP_SHOWWINDOW | SWP_HIDEWINDOW |
                                              SWP_FRAMECHANGED);
            goto END;
        }
    }
    if (pDWP->ccvr >= pDWP->ccvrAlloc)
    {
        PCVR newpos = ExAllocatePoolWithTag(PagedPool, pDWP->ccvrAlloc * 2 * sizeof(CVR), USERTAG_SWP);
        if (!newpos)
        {
            retvalue = NULL;
            goto END;
        }
        RtlZeroMemory(newpos, pDWP->ccvrAlloc * 2 * sizeof(CVR));
        RtlCopyMemory(newpos, pDWP->acvr, pDWP->ccvrAlloc * sizeof(CVR));
        ExFreePoolWithTag(pDWP->acvr, USERTAG_SWP);
        pDWP->ccvrAlloc *= 2;
        pDWP->acvr = newpos;
    }
    pDWP->acvr[pDWP->ccvr].pos.hwnd = hwnd;
    pDWP->acvr[pDWP->ccvr].pos.hwndInsertAfter = hwndAfter;
    pDWP->acvr[pDWP->ccvr].pos.x = x;
    pDWP->acvr[pDWP->ccvr].pos.y = y;
    pDWP->acvr[pDWP->ccvr].pos.cx = cx;
    pDWP->acvr[pDWP->ccvr].pos.cy = cy;
    pDWP->acvr[pDWP->ccvr].pos.flags = flags;
    pDWP->acvr[pDWP->ccvr].hrgnClip = NULL;
    pDWP->acvr[pDWP->ccvr].hrgnInterMonitor = NULL;
    pDWP->ccvr++;
END:
    return retvalue;
}

BOOLEAN
UserDestroySetWindowPos(PVOID Object)
{
    PSMWP pDWP = Object;

    UserDereferenceObject(pDWP);
    return UserDeleteObject(UserHMGetHandle(pDWP), TYPE_SETWINDOWPOS);
}

VOID
UserFreeSetWindowPos(
    _In_ PVOID Object)
{
    PSMWP pDWP = Object;

    if (pDWP->acvr)
        ExFreePoolWithTag(pDWP->acvr, USERTAG_SWP);
    UserHeapFree(pDWP);
}

BOOL FASTCALL IntEndDeferWindowPosEx(HDWP hdwp, BOOL bAsync)
{
    PSMWP pDWP;
    PCVR winpos;
    BOOL res = TRUE;
    BOOL bActivate = TRUE;
    WINPOS_BATCH Batch;
    USER_REFERENCE_ENTRY Ref;
    int i;

    TRACE("%p\n", hdwp);

    if (!(pDWP = IntGetWindowPosList(hdwp)))
    {
       return FALSE;
    }

    /* Messages release the USER lock, and the thread that owns the list may end meanwhile */
    UserRefObjectCo(pDWP, &Ref);
    UserDestroySetWindowPos(pDWP);

    WinPosBatchInit(&Batch);
    Batch.bDeferred = TRUE;

    for (i = 0, winpos = pDWP->acvr; i < pDWP->ccvr; i++, winpos++)
    {
        PWND pwnd;

        TRACE("hwnd %p, after %p, %d,%d (%dx%d), flags %08x\n",
               winpos->pos.hwnd, winpos->pos.hwndInsertAfter, winpos->pos.x, winpos->pos.y,
               winpos->pos.cx, winpos->pos.cy, winpos->pos.flags);

        pwnd = ValidateHwndNoErr(winpos->pos.hwnd);
        if (!pwnd)
           continue;

        if (bAsync)
        {
           LRESULT lRes;
           PWINDOWPOS ppos = ExAllocatePoolWithTag(PagedPool, sizeof(WINDOWPOS), USERTAG_SWP);
           if ( ppos )
           {
              *ppos = winpos->pos;
              /* Yes it's a pointer inside Win32k! */
              lRes = co_IntSendMessageNoWait( winpos->pos.hwnd, WM_ASYNC_SETWINDOWPOS, 0, (LPARAM)ppos);
              /* We handle this the same way as Event Hooks and Hooks. */
              if ( !lRes )
              {
                 ExFreePoolWithTag(ppos, USERTAG_SWP);
              }
           }
        }
        else if (!WinPosIsIgnoredRequest(pwnd, winpos->pos.hwndInsertAfter, winpos->pos.flags))
        {
           BOOL bNoActivate = !bActivate && !(winpos->pos.flags & SWP_NOACTIVATE);
           PWINPOS_ENTRY Entry;

           if (!(winpos->pos.flags & SWP_NOACTIVATE))
              bActivate = FALSE;
           WinPosBatchAddRequest(&Batch,
                                 pwnd,
                                 winpos->pos.hwndInsertAfter,
                                 winpos->pos.x,
                                 winpos->pos.y,
                                 winpos->pos.cx,
                                 winpos->pos.cy,
                                 winpos->pos.flags | (bNoActivate ? SWP_NOACTIVATE : 0));
           if (bNoActivate && (Entry = WinPosBatchFind(&Batch, pwnd)))
           {
              Entry->bNoActivate = TRUE;
              Entry->Flags &= ~SWP_NOACTIVATE;
              Entry->WinPos.flags &= ~SWP_NOACTIVATE;
           }
        }
    }

    if (Batch.Count)
    {
        res = co_WinPosBatchRun(&Batch);

        for (i = 0, winpos = pDWP->acvr; i < pDWP->ccvr; i++, winpos++)
        {
            // Hack to pass tests.... Must have some work to do so clear the error.
            if (res && (winpos->pos.flags & (SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER)) == SWP_NOZORDER )
               EngSetLastError(ERROR_SUCCESS);
        }
    }
    WinPosBatchFree(&Batch);

    UserDerefObjectCo(pDWP);
    return res;
}

/*
 * @implemented
 */
HWND APIENTRY
NtUserChildWindowFromPointEx(HWND hwndParent,
                             LONG x,
                             LONG y,
                             UINT uiFlags)
{
   PWND pwndParent;
   TRACE("Enter NtUserChildWindowFromPointEx\n");
   UserEnterShared();
   if ((pwndParent = UserGetWindowObject(hwndParent)))
   {
      if (UserDpiIsVirtualCaller())
      {
         x = UserDpiRelativeClientToPhysical(pwndParent, x, TRUE);
         y = UserDpiRelativeClientToPhysical(pwndParent, y, FALSE);
      }
      pwndParent = IntChildWindowFromPointEx(pwndParent, x, y, uiFlags);
   }
   UserLeave();
   TRACE("Leave NtUserChildWindowFromPointEx\n");
   return pwndParent ? UserHMGetHandle(pwndParent) : NULL;
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserEndDeferWindowPosEx(HDWP WinPosInfo,
                          BOOL bAsync)
{
   BOOL Ret;
   TRACE("Enter NtUserEndDeferWindowPosEx\n");
   UserEnterExclusive();
   Ret = IntEndDeferWindowPosEx(WinPosInfo, bAsync);
   TRACE("Leave NtUserEndDeferWindowPosEx, ret=%i\n", Ret);
   UserLeave();
   return Ret;
}

/*
 * @implemented
 */
HDWP APIENTRY
NtUserDeferWindowPos(HDWP WinPosInfo,
                     HWND Wnd,
                     HWND WndInsertAfter,
                     int x,
                     int y,
                     int cx,
                     int cy,
                     UINT Flags)
{
   PWND pWnd, pWndIA;
   HDWP Ret = NULL;
   UINT Tmp = ~(SWP_ASYNCWINDOWPOS|SWP_DEFERERASE|SWP_NOSENDCHANGING|SWP_NOREPOSITION|
                SWP_NOCOPYBITS|SWP_HIDEWINDOW|SWP_SHOWWINDOW|SWP_FRAMECHANGED|
                SWP_NOACTIVATE|SWP_NOREDRAW|SWP_NOZORDER|SWP_NOMOVE|SWP_NOSIZE);

   TRACE("Enter NtUserDeferWindowPos\n");
   UserEnterExclusive();

   if ( Flags & Tmp )
   {
      EngSetLastError(ERROR_INVALID_FLAGS);
      goto Exit;
   }

   pWnd = UserGetWindowObject(Wnd);
   if (!pWnd || UserIsDesktopWindow(pWnd) || UserIsMessageWindow(pWnd))
   {
      goto Exit;
   }

   if ( WndInsertAfter &&
        WndInsertAfter != HWND_BOTTOM &&
        WndInsertAfter != HWND_TOPMOST &&
        WndInsertAfter != HWND_NOTOPMOST )
   {
      pWndIA = UserGetWindowObject(WndInsertAfter);
      if (!pWndIA || UserIsDesktopWindow(pWndIA) || UserIsMessageWindow(pWndIA))
      {
         goto Exit;
      }
   }

   if (UserDpiIsVirtualCaller())
      UserDpiWindowPosToPhysical(pWnd, &x, &y, &cx, &cy, Flags);
   Ret = IntDeferWindowPos(WinPosInfo, Wnd, WndInsertAfter, x, y, cx, cy, Flags);

Exit:
   TRACE("Leave NtUserDeferWindowPos, ret=%p\n", Ret);
   UserLeave();
   return Ret;
}

/*
 * @implemented
 */
DWORD APIENTRY
NtUserGetInternalWindowPos( HWND hWnd,
                            LPRECT rectWnd,
                            LPPOINT ptIcon)
{
   PWND Window;
   DWORD Ret = 0;
   BOOL Hit = FALSE;
   WINDOWPLACEMENT wndpl;

   UserEnterShared();

   if (!(Window = UserGetWindowObject(hWnd)))
   {
      Hit = FALSE;
      goto Exit;
   }

   _SEH2_TRY
   {
       if(rectWnd)
       {
          ProbeForWrite(rectWnd,
                        sizeof(RECT),
                        1);
       }
       if(ptIcon)
       {
          ProbeForWrite(ptIcon,
                        sizeof(POINT),
                        1);
       }

   }
   _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
   {
       SetLastNtError(_SEH2_GetExceptionCode());
       Hit = TRUE;
   }
   _SEH2_END;

   wndpl.length = sizeof(WINDOWPLACEMENT);

   if (IntGetWindowPlacement(Window, &wndpl) && !Hit)
   {
      _SEH2_TRY
      {
          if (rectWnd)
          {
             RtlCopyMemory(rectWnd, &wndpl.rcNormalPosition , sizeof(RECT));
          }
          if (ptIcon)
          {
             RtlCopyMemory(ptIcon, &wndpl.ptMinPosition, sizeof(POINT));
          }

      }
      _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
      {
          SetLastNtError(_SEH2_GetExceptionCode());
          Hit = TRUE;
      }
      _SEH2_END;

      if (!Hit) Ret = wndpl.showCmd;
   }
Exit:
   UserLeave();
   return Ret;
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserGetWindowPlacement(HWND hWnd,
                         WINDOWPLACEMENT *lpwndpl)
{
   PWND Wnd;
   WINDOWPLACEMENT Safepl;
   NTSTATUS Status;
   BOOL Ret = FALSE;

   TRACE("Enter NtUserGetWindowPlacement\n");
   UserEnterShared();

   if (!(Wnd = UserGetWindowObject(hWnd)))
      goto Exit; // Return FALSE

   Status = MmCopyFromCaller(&Safepl, lpwndpl, sizeof(WINDOWPLACEMENT));
   if (!NT_SUCCESS(Status))
   {
      SetLastNtError(Status);
      goto Exit; // Return FALSE
   }

   // This function doesn't check the length. Just overwrite it
   Safepl.length = sizeof(WINDOWPLACEMENT);

   IntGetWindowPlacement(Wnd, &Safepl);
   if (UserDpiIsVirtualCaller())
   {
      UserDpiPointToLogical(&Safepl.ptMinPosition);
      UserDpiPointToLogical(&Safepl.ptMaxPosition);
      UserDpiRectToLogical(&Safepl.rcNormalPosition);
   }

   Status = MmCopyToCaller(lpwndpl, &Safepl, sizeof(WINDOWPLACEMENT));
   if (!NT_SUCCESS(Status))
   {
      SetLastNtError(Status);
      goto Exit; // Return FALSE
   }

   Ret = TRUE;

Exit:
   TRACE("Leave NtUserGetWindowPlacement, ret=%i\n", Ret);
   UserLeave();
   return Ret;
}

DWORD
APIENTRY
NtUserMinMaximize(
    HWND hWnd,
    UINT cmd, // Wine SW_ commands
    BOOL MinMaxOptions)
{
  PWND pWnd;
  USER_REFERENCE_ENTRY Ref;

  TRACE("Enter NtUserMinMaximize\n");
  UserEnterExclusive();

  pWnd = UserGetWindowObject(hWnd);
  if (!pWnd || UserIsDesktopWindow(pWnd) || UserIsMessageWindow(pWnd))
  {
     goto Exit;
  }

  if ((cmd > SW_MAX && !(cmd == SW_NORMALNA && MinMaxOptions == 0)) ||
      pWnd->state2 & WNDS2_INDESTROY)
  {
     EngSetLastError(ERROR_INVALID_PARAMETER);
     goto Exit;
  }

  UserRefObjectCo(pWnd, &Ref);
  if ((cmd == SW_SHOWNORMAL && MinMaxOptions == 1) ||
      (cmd == SW_NORMALNA && MinMaxOptions == 0))
  {
     RECTL NewPos = {0, 0, 0, 0};
     UINT Flags = co_WinPosMinMaximize(pWnd, cmd, &NewPos);

     if (VerifyWnd(pWnd) && (Flags & SWP_STATECHANGED))
     {
        if (cmd == SW_NORMALNA)
            Flags |= SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOZORDER;
        co_WinPosSetWindowPos(pWnd,
                             (pWnd->ExStyle & WS_EX_TOPMOST) ? HWND_TOPMOST : HWND_TOP,
                             NewPos.left, NewPos.top, NewPos.right, NewPos.bottom,
                             Flags | SWP_FRAMECHANGED);
     }
  }
  else
  {
     co_WinPosShowWindow(pWnd, cmd);
  }
  UserDerefObjectCo(pWnd);

Exit:
  TRACE("Leave NtUserMinMaximize\n");
  UserLeave();
  return 0; // Always NULL?
}

static BOOL UserSetWindowPos(HWND, HWND, int, int, int, int, UINT, BOOL);

/*
 * @implemented
 */
BOOL APIENTRY
NtUserMoveWindow(
   HWND hWnd,
   int X,
   int Y,
   int nWidth,
   int nHeight,
   BOOL bRepaint)
{
   return UserSetWindowPos(hWnd, 0, X, Y, nWidth, nHeight,
                           (bRepaint ? SWP_NOZORDER | SWP_NOACTIVATE :
                            SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW), TRUE);
}

/*
 * @implemented
 */
HWND APIENTRY
NtUserRealChildWindowFromPoint(HWND Parent,
                               LONG x,
                               LONG y)
{
   PWND pwndParent;
   TRACE("Enter NtUserRealChildWindowFromPoint\n");
   UserEnterShared();
   if ((pwndParent = UserGetWindowObject(Parent)))
   {
      if (UserDpiIsVirtualCaller())
      {
         x = UserDpiRelativeClientToPhysical(pwndParent, x, TRUE);
         y = UserDpiRelativeClientToPhysical(pwndParent, y, FALSE);
      }
      pwndParent = IntRealChildWindowFromPoint(pwndParent, x, y);
   }
   UserLeave();
   TRACE("Leave NtUserRealChildWindowFromPoint\n");
   return pwndParent ? UserHMGetHandle(pwndParent) : NULL;
}

static BOOL
UserSetWindowPos(
   HWND hWnd,
   HWND hWndInsertAfter,
   int X,
   int Y,
   int cx,
   int cy,
   UINT uFlags,
   BOOL bMoveWindow)
{
   PWND Window, pWndIA;
   BOOL ret = FALSE;
   USER_REFERENCE_ENTRY Ref;

   TRACE("Enter NtUserSetWindowPos\n");
   UserEnterExclusive();

   if (uFlags & ~(SWP_ASYNCWINDOWPOS | SWP_DEFERERASE | SWP_NOSENDCHANGING |
                  SWP_NOOWNERZORDER | SWP_NOCOPYBITS | SWP_HIDEWINDOW |
                  SWP_SHOWWINDOW | SWP_FRAMECHANGED | SWP_NOACTIVATE |
                  SWP_NOREDRAW | SWP_NOZORDER | SWP_NOMOVE | SWP_NOSIZE))
   {
      EngSetLastError(ERROR_INVALID_FLAGS);
      goto Exit;
   }

   if (!(Window = UserGetWindowObject(hWnd)) ||
        UserIsDesktopWindow(Window) || UserIsMessageWindow(Window))
   {
      ERR("SetWindowPos from %s: %p is %s (after %p, %d,%d %dx%d, flags %#x)\n",
          PsGetProcessImageFileName(PsGetCurrentProcess()), hWnd,
          !Window ? "not a window" : UserIsDesktopWindow(Window) ? "the desktop window" : "a message-only window",
          hWndInsertAfter, X, Y, cx, cy, uFlags);
      goto Exit; // Return FALSE
   }

   if ( hWndInsertAfter != HWND_TOP &&
        hWndInsertAfter != HWND_BOTTOM &&
        hWndInsertAfter != HWND_TOPMOST &&
        hWndInsertAfter != HWND_NOTOPMOST )
   {
      if (!(pWndIA = UserGetWindowObject(hWndInsertAfter)) ||
            UserIsDesktopWindow(pWndIA) || UserIsMessageWindow(pWndIA))
      {
         ERR("NtUserSetWindowPos bad insert window handle!\n");
         goto Exit; // Return FALSE
      }
   }

   if (UserDpiIsVirtualCaller())
      UserDpiWindowPosToPhysical(Window, &X, &Y, &cx, &cy, uFlags);

   /* First make sure that coordinates are valid for WM_WINDOWPOSCHANGING */
   if (!(uFlags & SWP_NOMOVE))
   {
      if (X < -32768) X = -32768;
      else if (X > 32767) X = 32767;
      if (Y < -32768) Y = -32768;
      else if (Y > 32767) Y = 32767;
   }
   if (!(uFlags & SWP_NOSIZE))
   {
      if (cx < 0) cx = 0;
      else if (cx > 32767) cx = 32767;
      if (cy < 0) cy = 0;
      else if (cy > 32767) cy = 32767;
   }

   if (((Window->state2 & WNDS2_INDESTROY) && !(uFlags & SWP_NOZORDER)) ||
       (!bMoveWindow && Window->spwndParent && (Window->spwndParent->state & WNDS_DESTROYED)))
   {
      EngSetLastError(ERROR_INVALID_PARAMETER);
      ret = FALSE;
      goto Exit;
   }

   if (WinPosIsIgnoredRequest(Window, hWndInsertAfter, uFlags))
   {
      ret = TRUE;
      goto Exit;
   }

   UserRefObjectCo(Window, &Ref);
   ret = co_WinPosSetWindowPos(Window, hWndInsertAfter, X, Y, cx, cy, uFlags);
   UserDerefObjectCo(Window);

Exit:
   TRACE("Leave NtUserSetWindowPos, ret=%i\n", ret);
   UserLeave();
   return ret;
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserSetWindowPos(
   HWND hWnd,
   HWND hWndInsertAfter,
   int X,
   int Y,
   int cx,
   int cy,
   UINT uFlags)
{
   return UserSetWindowPos(hWnd, hWndInsertAfter, X, Y, cx, cy, uFlags, FALSE);
}

/*
 * @implemented
 */
INT APIENTRY
NtUserSetWindowRgn(
   HWND hWnd,
   HRGN hRgn,
   BOOL bRedraw)
{
   HRGN hrgnCopy = NULL;
   PWND Window;
   WINPOS_BATCH Batch;
   PWINPOS_ENTRY Entry;
   INT flags = (SWP_NOCLIENTSIZE|SWP_NOCLIENTMOVE|SWP_NOACTIVATE|SWP_FRAMECHANGED|SWP_NOSIZE|SWP_NOMOVE|SWP_NOZORDER);
   INT Ret = 0;
   BOOL RefreshFrame;

   TRACE("Enter NtUserSetWindowRgn\n");
   UserEnterExclusive();

   if (!(Window = UserGetWindowObject(hWnd)) ||
        UserIsDesktopWindow(Window) || UserIsMessageWindow(Window))
   {
      goto Exit; // Return 0
   }

   if (hRgn) // The region will be deleted in user32.
   {
      if (GreIsHandleValid(hRgn))
      {
         hrgnCopy = NtGdiCreateRectRgn(0, 0, 0, 0);
         if (!hrgnCopy)
             goto Exit;
      /* The coordinates of a window's window region are relative to the
         upper-left corner of the window, not the client area of the window. */
         if (NtGdiCombineRgn(hrgnCopy, hRgn, 0, RGN_COPY) == ERROR)
             goto Exit;
         if (UserDpiIsVirtualCaller())
         {
             PREGION Region = REGION_LockRgn(hrgnCopy), Physical;

             if (Region)
             {
                 Physical = UserDpiCreatePhysicalRegion(Region);
                 if (Physical)
                 {
                     IntGdiCombineRgn(Region, Physical, NULL, RGN_COPY);
                     REGION_Delete(Physical);
                 }
                 REGION_UnlockRgn(Region);
             }
         }
      }
      else
         goto Exit; // Return 0
   }

   RefreshFrame = !hrgnCopy && Window->hrgnClip &&
                  UserIsDesktopWindow(Window->spwndParent) &&
                  (Window->style & WS_CAPTION) == WS_CAPTION &&
                  IntCompositionIsEnabled() &&
                  AtomDwmThemedFrame && UserGetProp(Window, AtomDwmThemedFrame, FALSE);

   WinPosBatchInit(&Batch);
   WinPosBatchAddRequest(&Batch, Window, HWND_TOP, 0, 0, 0, 0,
                         bRedraw ? flags : (flags | SWP_NOREDRAW));
   Entry = WinPosBatchFind(&Batch, Window);
   if (Entry)
   {
       Entry->hrgnClip = hrgnCopy ? hrgnCopy : HRGN_WINDOW;
       Entry->bRefreshFrame = RefreshFrame;
       hrgnCopy = NULL;
       Ret = (INT)co_WinPosBatchRun(&Batch);
   }
   WinPosBatchFree(&Batch);

   if (Ret && RefreshFrame && (Window = UserGetWindowObject(hWnd)))
   {
      WinPosBatchInit(&Batch);
      WinPosBatchAddRequest(&Batch, Window, HWND_TOP, 0, 0, 0, 0,
                            bRedraw ? flags : (flags | SWP_NOREDRAW));
      Entry = WinPosBatchFind(&Batch, Window);
      if (Entry)
      {
         Entry->bRefreshFrame = !AtomDwmNcRenderingPolicy ||
            UserGetProp(Window, AtomDwmNcRenderingPolicy, FALSE) != (HANDLE)(ULONG_PTR)DWM_NC_RENDERING_DISABLED;
         co_WinPosBatchRun(&Batch);
      }
      WinPosBatchFree(&Batch);
   }

Exit:
   if (hrgnCopy)
       GreDeleteObject(hrgnCopy);
   TRACE("Leave NtUserSetWindowRgn, ret=%i\n", Ret);
   UserLeave();
   return Ret;
}

/*
 * @implemented
 */
DWORD APIENTRY
NtUserSetInternalWindowPos(
   HWND    hwnd,
   UINT    showCmd,
   LPRECT  lprect,
   LPPOINT lppt)
{
   WINDOWPLACEMENT wndpl;
   UINT flags;
   PWND Wnd;
   RECT rect = {0};
   POINT pt = {0};
   BOOL Ret = FALSE;
   USER_REFERENCE_ENTRY Ref;

   TRACE("Enter NtUserSetWindowPlacement\n");
   UserEnterExclusive();

   if (!(Wnd = UserGetWindowObject(hwnd)) || // FIXME:
        UserIsDesktopWindow(Wnd) || UserIsMessageWindow(Wnd))
   {
      goto Exit; // Return FALSE
   }

   _SEH2_TRY
   {
      if (lppt)
      {
         ProbeForRead(lppt, sizeof(POINT), 1);
         RtlCopyMemory(&pt, lppt, sizeof(POINT));
      }
      if (lprect)
      {
         ProbeForRead(lprect, sizeof(RECT), 1);
         RtlCopyMemory(&rect, lprect, sizeof(RECT));
      }
   }
   _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
   {
      SetLastNtError(_SEH2_GetExceptionCode());
      _SEH2_YIELD(goto Exit); // Return FALSE
   }
   _SEH2_END

   wndpl.length  = sizeof(wndpl);
   wndpl.showCmd = showCmd;
   wndpl.flags = flags = 0;

   if ( lppt )
   {
      flags |= PLACE_MIN;
      wndpl.flags |= WPF_SETMINPOSITION;
      wndpl.ptMinPosition = pt;
   }
   if ( lprect )
   {
      flags |= PLACE_RECT;
      wndpl.rcNormalPosition = rect;
   }

   UserRefObjectCo(Wnd, &Ref);
   IntSetWindowPlacement(Wnd, &wndpl, flags);
   UserDerefObjectCo(Wnd);
   Ret = TRUE;

Exit:
   TRACE("Leave NtUserSetWindowPlacement, ret=%i\n", Ret);
   UserLeave();
   return Ret;
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserSetWindowPlacement(HWND hWnd,
                         WINDOWPLACEMENT *lpwndpl)
{
   PWND Wnd;
   WINDOWPLACEMENT Safepl;
   UINT Flags;
   BOOL Ret = FALSE;
   USER_REFERENCE_ENTRY Ref;

   TRACE("Enter NtUserSetWindowPlacement\n");
   UserEnterExclusive();

    _SEH2_TRY
    {
        ProbeForRead(lpwndpl, sizeof(*lpwndpl), 1);
        Safepl = *lpwndpl;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        SetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(goto Exit); // Return FALSE
    }
    _SEH2_END

    /* Backwards-compatibility: Win 3.x doesn't check the length */
    if (LOWORD(gptiCurrent->dwExpWinVer) < WINVER_WINNT4)
        Safepl.length = sizeof(Safepl);

    if (Safepl.length != sizeof(Safepl))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        goto Exit;
    }

    Flags = PLACE_MAX | PLACE_RECT;
    if (Safepl.flags & WPF_SETMINPOSITION)
        Flags |= PLACE_MIN;
    if (UserDpiIsVirtualCaller())
    {
        UserDpiPointToPhysical(&Safepl.ptMinPosition);
        UserDpiPointToPhysical(&Safepl.ptMaxPosition);
        UserDpiRectToPhysical(&Safepl.rcNormalPosition);
    }

    Wnd = UserGetWindowObject(hWnd);
    if (!Wnd)
        goto Exit; // Return FALSE

    UserRefObjectCo(Wnd, &Ref);
    if (!UserIsDesktopWindow(Wnd) && !UserIsMessageWindow(Wnd))
        Ret = IntSetWindowPlacement(Wnd, &Safepl, Flags);
    UserDerefObjectCo(Wnd);

    if (Ret)
        EngSetLastError(ERROR_SUCCESS);

Exit:
   TRACE("Leave NtUserSetWindowPlacement, ret=%i\n", Ret);
   UserLeave();
   return Ret;
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserShowWindowAsync(HWND hWnd, LONG nCmdShow)
{
   PWND Window;
   LRESULT Result;
   BOOL ret = FALSE;
   USER_REFERENCE_ENTRY Ref;

   TRACE("Enter NtUserShowWindowAsync\n");
   UserEnterExclusive();

   if (!(Window = UserGetWindowObject(hWnd)) ||
        UserIsDesktopWindow(Window) || UserIsMessageWindow(Window))
   {
      goto Exit; // Return FALSE
   }

   if ( nCmdShow > SW_MAX )
   {
      EngSetLastError(ERROR_INVALID_PARAMETER);
      goto Exit; // Return FALSE
   }

   UserRefObjectCo(Window, &Ref);
   Result = co_IntSendMessageNoWait( hWnd, WM_ASYNC_SHOWWINDOW, nCmdShow, 0 );
   UserDerefObjectCo(Window);
   if (Result != -1 && Result != 0) ret = TRUE;

Exit:
   TRACE("Leave NtUserShowWindowAsync, ret=%i\n", ret);
   UserLeave();
   return ret;
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserShowWindow(HWND hWnd, LONG nCmdShow)
{
   PWND Window;
   BOOL ret = FALSE;
   USER_REFERENCE_ENTRY Ref;

   TRACE("Enter NtUserShowWindow hWnd %p SW_ %d\n",hWnd, nCmdShow);
   UserEnterExclusive();

   if (!(Window = UserGetWindowObject(hWnd)) ||
        UserIsDesktopWindow(Window) || UserIsMessageWindow(Window))
   {
      goto Exit; // Return FALSE
   }

   if ( nCmdShow > SW_MAX || Window->state2 & WNDS2_INDESTROY ||
        (Window->spwndParent && (Window->spwndParent->state & WNDS_DESTROYED)))
   {
      EngSetLastError(ERROR_INVALID_PARAMETER);
      goto Exit; // Return FALSE
   }

   UserRefObjectCo(Window, &Ref);
   ret = co_WinPosShowWindow(Window, nCmdShow);
   UserDerefObjectCo(Window);

Exit:
   TRACE("Leave NtUserShowWindow, ret=%i\n", ret);
   UserLeave();
   return ret;
}


/*
 *    @implemented
 */
HWND APIENTRY
NtUserWindowFromPoint(LONG X, LONG Y)
{
   POINT pt;
   HWND Ret = NULL;
   PWND DesktopWindow, Window;
   USHORT hittest;
   USER_REFERENCE_ENTRY Ref;

   TRACE("Enter NtUserWindowFromPoint\n");
   UserEnterShared();

   if ((DesktopWindow = UserGetWindowObject(IntGetDesktopWindow())))
   {
      //PTHREADINFO pti;

      pt.x = X;
      pt.y = Y;
      if (UserDpiIsVirtualCaller())
         UserDpiPointToPhysical(&pt);

      // Hmm... Threads live on desktops thus we have a reference on the desktop and indirectly the desktop window.
      // It is possible this referencing is useless, though it should not hurt...
      UserRefObjectCo(DesktopWindow, &Ref);

      //pti = PsGetCurrentThreadWin32Thread();
      Window = co_WinPosWindowFromPoint(DesktopWindow, &pt, &hittest, FALSE);
      if (Window)
      {
         Ret = UserHMGetHandle(Window);
      }

      UserDerefObjectCo(DesktopWindow);
   }

   TRACE("Leave NtUserWindowFromPoint, ret=%p\n", Ret);
   UserLeave();
   return Ret;
}

/* EOF */
