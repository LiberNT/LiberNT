/*
 * COPYRIGHT:        See COPYING in the top level directory
 * COPYRIGHT:        Copyright 2026 Earzu Chan
 * PROJECT:          ReactOS kernel
 * PURPOSE:          Menus
 * FILE:             win32ss/user/ntuser/menu.c
 * PROGRAMER:        Thomas Weidenmueller (w3seek@users.sourceforge.net)
 */

#include <win32k.h>
#include <libernt/dwmframe.h>
DBG_DEFAULT_CHANNEL(UserMenu);

/* INTERNAL ******************************************************************/

BOOL FASTCALL UITOOLS95_DrawFrameMenu(HDC dc, LPRECT r, UINT uFlags); /* draw.c */

HFONT ghMenuFont = NULL;
HFONT ghMenuFontBold = NULL;
static SIZE MenuCharSize;

/* Use global popup window because there's no way 2 menus can
 * be tracked at the same time.  */
static HWND top_popup = NULL;
static HMENU top_popup_hmenu = NULL;

BOOL fInsideMenuLoop = FALSE;
BOOL fInEndMenu = FALSE;

/* internal popup menu window messages */

#define MM_SETMENUHANDLE        (WM_USER + 0)
#define MM_GETMENUHANDLE        (WM_USER + 1)

/* internal flags for menu tracking */

#define TF_ENDMENU              0x10000
#define TF_SUSPENDPOPUP         0x20000
#define TF_SKIPREMOVE           0x40000
#define TF_ENDED                0x80000


/* maximum allowed depth of any branch in the menu tree.
 * This value is slightly larger than in windows (25) to
 * stay on the safe side. */
#define MAXMENUDEPTH 30

#define MNS_STYLE_MASK (MNS_NOCHECK|MNS_MODELESS|MNS_DRAGDROP|MNS_AUTODISMISS|MNS_NOTIFYBYPOS|MNS_CHECKORBMP)

#define MENUITEMINFO_TYPE_MASK \
                (MFT_STRING | MFT_BITMAP | MFT_OWNERDRAW | MFT_SEPARATOR | \
                 MFT_MENUBARBREAK | MFT_MENUBREAK | MFT_RADIOCHECK | \
                 MFT_RIGHTORDER | MFT_RIGHTJUSTIFY /* same as MF_HELP */ )

#define TYPE_MASK  (MENUITEMINFO_TYPE_MASK | MF_POPUP | MF_SYSMENU)

#define STATE_MASK (~TYPE_MASK)

#define MENUITEMINFO_STATE_MASK (STATE_MASK & ~(MF_BYPOSITION | MF_MOUSESELECT))

#define MII_STATE_MASK (MFS_GRAYED|MFS_CHECKED|MFS_HILITE|MFS_DEFAULT)

#define IS_SYSTEM_MENU(MenuInfo)  \
	(!!((MenuInfo)->fFlags & MNF_SYSMENU))

#define IS_MAGIC_BITMAP(id) ((id) && ((INT_PTR)(id) < 12) && ((INT_PTR)(id) >= -1))
#define IS_STRING_ITEM(flags) (MF_STRING == MENU_ITEM_TYPE(flags))

/* Maximum number of menu items a menu can contain */
#define MAX_MENU_ITEMS (0x4000)
#define MAX_GOINTOSUBMENU (0x10)

/* Space between 2 columns */
#define MENU_COL_SPACE 4

#define MENU_ITEM_HBMP_SPACE (5)
#define MENU_BAR_ITEMS_SPACE (12)
#define SEPARATOR_HEIGHT (5)
#define MENU_TAB_SPACE (8)
#define MENU_THEME_CHECK_SIZE (16)
#define MENU_THEME_CHECK_MARGIN (3)
#define MENU_THEME_CHECKBG_RIGHT (6)
#define MENU_THEME_TEXT_LEFT (4)
#define MENU_THEME_TEXT_RIGHT (20)
#define MENU_THEME_ITEM_MARGIN (1)
#define MENU_THEME_SEPARATOR_HEIGHT (5)
#define MENU_THEME_SUBMENU_RIGHT (7)
#define MENU_THEME_SUBMENU_SIZE (9)
#define MENU_THEME_BARITEM_MARGIN (7)

typedef struct
{
  UINT  TrackFlags;
  PMENU CurrentMenu; /* current submenu (can be equal to hTopMenu)*/
  PMENU TopMenu;     /* initial menu */
  PWND  OwnerWnd;    /* where notifications are sent */
  HMENU hCurrentMenu;
  HMENU hTopMenu;
  HWND  hOwnerWnd;
  POINT Pt;
  USER_REFERENCE_ENTRY TopRef; /* holds TopMenu */
} MTRACKER;

static MTRACKER *pActiveTracker = NULL;
static PTHREADINFO ActiveTrackThread = NULL;
static UINT ActiveTrackFlags = 0;
static BOOL fTrackingExited = FALSE;

static BOOL FASTCALL MENU_ExitTracking(PWND pWnd, PMENU Menu, BOOL bPopup, UINT wFlags);
static VOID FASTCALL MENU_EndTracking(MTRACKER *pmt, UINT wFlags);

/* Internal MenuTrackMenu() flags */
#define TPM_INTERNAL            0xF0000000
#define TPM_BUTTONDOWN          0x40000000              /* menu was clicked before tracking */
#define TPM_POPUPMENU           0x20000000              /* menu is a popup menu */

#define ITEM_PREV               -1
#define ITEM_NEXT                1

#define UpdateMenuItemState(state, change) \
{\
  if((change) & MF_GRAYED) { \
    (state) |= MF_GRAYED; \
  } else { \
    (state) &= ~MF_GRAYED; \
  } /* Separate the two for test_menu_resource_layout.*/ \
  if((change) & MF_DISABLED) { \
    (state) |= MF_DISABLED; \
  } else { \
    (state) &= ~MF_DISABLED; \
  } \
  if((change) & MFS_CHECKED) { \
    (state) |= MFS_CHECKED; \
  } else { \
    (state) &= ~MFS_CHECKED; \
  } \
  if((change) & MFS_HILITE) { \
    (state) |= MFS_HILITE; \
  } else { \
    (state) &= ~MFS_HILITE; \
  } \
  if((change) & MFS_DEFAULT) { \
    (state) |= MFS_DEFAULT; \
  } else { \
    (state) &= ~MFS_DEFAULT; \
  } \
  if((change) & MF_MOUSESELECT) { \
    (state) |= MF_MOUSESELECT; \
  } else { \
    (state) &= ~MF_MOUSESELECT; \
  } \
}

#if 0
void FASTCALL
DumpMenuItemList(PMENU Menu, PITEM MenuItem)
{
   UINT cnt = 0, i = Menu->cItems;
   while(i)
   {
      if(MenuItem->lpstr.Length)
         DbgPrint(" %d. %wZ\n", ++cnt, &MenuItem->lpstr);
      else
         DbgPrint(" %d. NO TEXT dwTypeData==%d\n", ++cnt, (DWORD)MenuItem->lpstr.Buffer);
      DbgPrint("   fType=");
      if(MFT_BITMAP & MenuItem->fType)
         DbgPrint("MFT_BITMAP ");
      if(MFT_MENUBARBREAK & MenuItem->fType)
         DbgPrint("MFT_MENUBARBREAK ");
      if(MFT_MENUBREAK & MenuItem->fType)
         DbgPrint("MFT_MENUBREAK ");
      if(MFT_OWNERDRAW & MenuItem->fType)
         DbgPrint("MFT_OWNERDRAW ");
      if(MFT_RADIOCHECK & MenuItem->fType)
         DbgPrint("MFT_RADIOCHECK ");
      if(MFT_RIGHTJUSTIFY & MenuItem->fType)
         DbgPrint("MFT_RIGHTJUSTIFY ");
      if(MFT_SEPARATOR & MenuItem->fType)
         DbgPrint("MFT_SEPARATOR ");
      if(MFT_STRING & MenuItem->fType)
         DbgPrint("MFT_STRING ");
      DbgPrint("\n   fState=");
      if(MFS_DISABLED & MenuItem->fState)
         DbgPrint("MFS_DISABLED ");
      else
         DbgPrint("MFS_ENABLED ");
      if(MFS_CHECKED & MenuItem->fState)
         DbgPrint("MFS_CHECKED ");
      else
         DbgPrint("MFS_UNCHECKED ");
      if(MFS_HILITE & MenuItem->fState)
         DbgPrint("MFS_HILITE ");
      else
         DbgPrint("MFS_UNHILITE ");
      if(MFS_DEFAULT & MenuItem->fState)
         DbgPrint("MFS_DEFAULT ");
      if(MFS_GRAYED & MenuItem->fState)
         DbgPrint("MFS_GRAYED ");
      DbgPrint("\n   wId=%d\n", MenuItem->wID);
      MenuItem++;
      i--;
   }
   DbgPrint("Entries: %d\n", cnt);
   return;
}
#endif

#define FreeMenuText(Menu,MenuItem) \
{ \
  if((MENU_ITEM_TYPE((MenuItem)->fType) == MF_STRING) && \
           (MenuItem)->lpstr.Length) { \
    DesktopHeapFree(((PMENU)Menu)->head.rpdesk, (MenuItem)->lpstr.Buffer); \
  } \
}

PMENU FASTCALL
IntGetMenuObject(HMENU hMenu)
{
   PMENU Menu = UserGetMenuObject(hMenu);
   if (Menu)
      Menu->head.cLockObj++;

   return Menu;
}

PMENU FASTCALL VerifyMenu(PMENU pMenu)
{
   HMENU hMenu = NULL;
   PITEM pItem;
   ULONG Error;
   UINT i;
   if (!pMenu) return NULL;

   Error = EngGetLastError();

   _SEH2_TRY
   {
      hMenu = UserHMGetHandle(pMenu);
      pItem = pMenu->rgItems;
      if (pItem)
      {
         i = pItem[0].wID;
         pItem[0].wID = i;
      }
   }
   _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
   {
      ERR("Run away LOOP!\n");
      EngSetLastError(Error);
      _SEH2_YIELD(return NULL);
   }
   _SEH2_END

   if ( UserObjectInDestroy(hMenu))
   {
      ERR("Menu is marked for destruction!\n");
      pMenu = NULL;
   }
   EngSetLastError(Error);
   return pMenu;
}

BOOL
FASTCALL
IntIsMenu(HMENU Menu)
{
  if (UserGetMenuObject(Menu)) return TRUE;
  return FALSE;
}


PMENU WINAPI
IntGetMenu(HWND hWnd)
{
       PWND Wnd = ValidateHwndNoErr(hWnd);

       if (!Wnd)
               return NULL;

       return UserGetMenuObject(UlongToHandle(Wnd->IDMenu));
}

PMENU get_win_sys_menu( HWND hwnd )   
{
   PMENU ret = 0;
   WND *win = ValidateHwndNoErr( hwnd );        
   if (win)
   {
      ret = UserGetMenuObject(win->SystemMenu);
   }
   return ret;
}


BOOL IntDestroyMenu( PMENU pMenu, BOOL bRecurse)
{
    PMENU SubMenu;

    ASSERT(UserIsEnteredExclusive());
    if (pMenu->rgItems) /* recursively destroy submenus */
    {
       int i;
       ITEM *item = pMenu->rgItems;
       for (i = pMenu->cItems; i > 0; i--, item++)
       {
           SubMenu = item->spSubMenu;
           item->spSubMenu = NULL;

           /* Remove Item Text */
           FreeMenuText(pMenu,item);

           /* Remove Item Bitmap and set it for this process */
           if (item->hbmp && !(item->fState & MFS_HBMMENUBMP))
           {
              GreSetObjectOwner(item->hbmp, GDI_OBJ_HMGR_POWNED);
              item->hbmp = NULL;
           }

           /* Remove Item submenu */
           if (bRecurse && SubMenu)//VerifyMenu(SubMenu))
           {
              /* Release submenu since it was referenced when inserted */
              IntReleaseMenuObject(SubMenu);
              IntDestroyMenuObject(SubMenu, bRecurse);
           }
           else if (SubMenu)
           {
              IntReleaseSubMenu(SubMenu, FALSE);
           }
       }
       /* Free the Item */
       DesktopHeapFree(pMenu->head.rpdesk, pMenu->rgItems );
       pMenu->rgItems = NULL;
       pMenu->cItems = 0;
    }
    return TRUE;
}

/* Callback for the object manager */
BOOLEAN
UserDestroyMenuObject(PVOID Object)
{
    return IntDestroyMenuObject(Object, TRUE);
}

BOOL FASTCALL
IntDestroyMenuObject(PMENU Menu, BOOL bRecurse)
{
   ASSERT(UserIsEnteredExclusive());
   if (Menu)
   {
      PWND Window;

      if (PsGetCurrentProcessSessionId() == Menu->head.rpdesk->dwSessionId)
      {
         BOOL ret;
         if (Menu->hWnd)
         {
            Window = ValidateHwndNoErr(Menu->hWnd);
            if (Window)
            {
               //Window->IDMenu = 0; Only in Win9x!! wine win test_SetMenu test...

               /* DestroyMenu should not destroy system menu popup owner */
               if ((Menu->fFlags & (MNF_POPUP | MNF_SYSSUBMENU)) == MNF_POPUP)
               {
                  // Should we check it to see if it has Class?
                  ERR("FIXME Pop up menu window thing'ie\n");
                  //co_UserDestroyWindow( Window );
                  //Menu->hWnd = 0;
               }
            }
         }

         if (!UserMarkObjectDestroy(Menu)) return TRUE;

         /* Remove all menu items */
         IntDestroyMenu( Menu, bRecurse);

         ret = UserDeleteObject(UserHMGetHandle(Menu), TYPE_MENU);
         TRACE("IntDestroyMenuObject %d\n",ret);
         return ret;
      }
   }
   return FALSE;
}

BOOL
MenuUpdateFont(VOID)
{
  NONCLIENTMETRICSW ncm;
  HFONT hMenuFont, hMenuFontBold;
  HFONT hOldMenuFont, hOldMenuFontBold;

  ncm.cbSize = sizeof(ncm);
  if (!UserSystemParametersInfo(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0))
  {
    ERR("MenuUpdateFont(): SystemParametersInfo(SPI_GETNONCLIENTMETRICS) failed!\n");
    return FALSE;
  }

  hMenuFont = GreCreateFontIndirectW(&ncm.lfMenuFont);
  if (hMenuFont == NULL)
  {
    ERR("MenuUpdateFont(): CreateFontIndirectW(hMenuFont) failed!\n");
    return FALSE;
  }

  ncm.lfMenuFont.lfWeight = min(ncm.lfMenuFont.lfWeight + (FW_BOLD - FW_NORMAL), FW_HEAVY);
  hMenuFontBold = GreCreateFontIndirectW(&ncm.lfMenuFont);
  if (hMenuFontBold == NULL)
  {
    ERR("MenuUpdateFont(): CreateFontIndirectW(hMenuFontBold) failed!\n");
    GreDeleteObject(hMenuFont);
    return FALSE;
  }

  GreSetObjectOwner(hMenuFont, GDI_OBJ_HMGR_PUBLIC);
  GreSetObjectOwner(hMenuFontBold, GDI_OBJ_HMGR_PUBLIC);

  hOldMenuFont = ghMenuFont;
  hOldMenuFontBold = ghMenuFontBold;
  ghMenuFont = hMenuFont;
  ghMenuFontBold = hMenuFontBold;

  if (hOldMenuFont)
  {
    GreSetObjectOwner(hOldMenuFont, GDI_OBJ_HMGR_POWNED);
    GreDeleteObject(hOldMenuFont);
  }

  if (hOldMenuFontBold)
  {
    GreSetObjectOwner(hOldMenuFontBold, GDI_OBJ_HMGR_POWNED);
    GreDeleteObject(hOldMenuFontBold);
  }

  return TRUE;
}

BOOL
MenuInit(VOID)
{
  if (!ghMenuFont || !ghMenuFontBold)
  {
    if (!MenuUpdateFont())
      return FALSE;

    co_IntSetupOBM();
  }

  return TRUE;
}


/**********************************************************************
 *		MENU_depth
 *
 * detect if there are loops in the menu tree (or the depth is too large)
 */
int FASTCALL MENU_depth( PMENU pmenu, int depth)
{
    UINT i;
    ITEM *item;
    int subdepth;

    if (!pmenu) return depth;

    depth++;
    if( depth > MAXMENUDEPTH) return depth;
    item = pmenu->rgItems;
    subdepth = depth;
    for( i = 0; i < pmenu->cItems && subdepth <= MAXMENUDEPTH; i++, item++)
    {
        if( item->spSubMenu)//VerifyMenu(item->spSubMenu))
        {
            int bdepth = MENU_depth( item->spSubMenu, depth);
            if( bdepth > subdepth) subdepth = bdepth;
        }
        if( subdepth > MAXMENUDEPTH)
            TRACE("<- hmenu %p\n", item->spSubMenu);
    }
    return subdepth;
}


/******************************************************************************
 *
 *   UINT MenuGetStartOfNextColumn(
 *     PMENU Menu)
 *
 *****************************************************************************/

static UINT  MENU_GetStartOfNextColumn(
    PMENU  menu )
{
    PITEM pItem;
    UINT i;

    if(!menu)
	return NO_SELECTED_ITEM;

    i = menu->iItem + 1;
    if( i == NO_SELECTED_ITEM )
	return i;

    pItem = menu->rgItems;
    if (!pItem) return NO_SELECTED_ITEM;
 
    for( ; i < menu->cItems; ++i ) {
	if (pItem[i].fType & (MF_MENUBREAK | MF_MENUBARBREAK))
	    return i;
    }

    return NO_SELECTED_ITEM;
}

/******************************************************************************
 *
 *   UINT MenuGetStartOfPrevColumn(
 *     PMENU Menu)
 *
 *****************************************************************************/
static UINT  MENU_GetStartOfPrevColumn(
    PMENU  menu )
{
    UINT  i;
    PITEM pItem;

    if( !menu )
	return NO_SELECTED_ITEM;

    if( menu->iItem == 0 || menu->iItem == NO_SELECTED_ITEM )
	return NO_SELECTED_ITEM;

    pItem = menu->rgItems;
    if (!pItem) return NO_SELECTED_ITEM;

    /* Find the start of the column */

    for(i = menu->iItem; i != 0 &&
	 !(pItem[i].fType & (MF_MENUBREAK | MF_MENUBARBREAK));
	--i); /* empty */

    if(i == 0)
	return NO_SELECTED_ITEM;

    for(--i; i != 0; --i) {
	if (pItem[i].fType & (MF_MENUBREAK | MF_MENUBARBREAK))
	    break;
    }

    TRACE("ret %d.\n", i );

    return i;
}

/***********************************************************************
 *           MENU_FindItem
 *
 * Find a menu item. Return a pointer on the item, and modifies *hmenu
 * in case the item was in a sub-menu.
 */
PITEM FASTCALL MENU_FindItem( PMENU *pmenu, UINT *nPos, UINT wFlags )
{
    MENU *menu = *pmenu;
    ITEM *fallback = NULL;
    UINT fallback_pos = 0;
    UINT i;

    if (!menu) return NULL;

    if (wFlags & MF_BYPOSITION)
    {
        if (!menu->cItems) return NULL;
	if (*nPos >= menu->cItems) return NULL;
	return &menu->rgItems[*nPos];
    }
    else
    {
        PITEM item = menu->rgItems;
	for (i = 0; i < menu->cItems; i++, item++)
	{
	    if (item->spSubMenu)
	    {
		PMENU psubmenu = item->spSubMenu;//VerifyMenu(item->spSubMenu);
		PITEM subitem = MENU_FindItem( &psubmenu, nPos, wFlags );
		if (subitem)
		{
		    *pmenu = psubmenu;
		    return subitem;
		}
		else if (item->wID == *nPos)
		{
		    /* fallback to this item if nothing else found */
		    fallback_pos = i;
		    fallback = item;
		}
	    }
	    else if (item->wID == *nPos)
	    {
		*nPos = i;
		return item;
	    }
	}
    }

    if (fallback)
        *nPos = fallback_pos;

    return fallback;
}

/***********************************************************************
 *           MenuFindSubMenu
 *
 * Find a Sub menu. Return the position of the submenu, and modifies
 * *hmenu in case it is found in another sub-menu.
 * If the submenu cannot be found, NO_SELECTED_ITEM is returned.
 */
static UINT FASTCALL MENU_FindSubMenu(PMENU *menu, PMENU SubTarget )
{
    UINT i;
    PITEM item;

    item = ((PMENU)*menu)->rgItems;
    for (i = 0; i < ((PMENU)*menu)->cItems; i++, item++)
    {
        if (!item->spSubMenu)
           continue;
        else
        {
           if (item->spSubMenu == SubTarget)
           {
              return i;
           }
           else 
           {
              PMENU pSubMenu = item->spSubMenu;
              UINT pos = MENU_FindSubMenu( &pSubMenu, SubTarget );
              if (pos != NO_SELECTED_ITEM)
              {
                  *menu = pSubMenu;
                  return pos;
              }
           }
        }
    }
    return NO_SELECTED_ITEM;
}

/* A menu that was destroyed while it was in use goes with its last reference */
VOID
IntReleaseSubMenu(PMENU SubMenu, BOOL bDestroy)
{
    ASSERT(UserIsEnteredExclusive());
    bDestroy = bDestroy || UserObjectMarkedDestroy(UserHMGetHandle(SubMenu));
    IntReleaseMenuObject(SubMenu);
    if (bDestroy)
        IntDestroyMenuObject(SubMenu, TRUE);
}

VOID
IntDerefMenuObjectCo(PMENU Menu)
{
    BOOL Destroyed;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(Menu->head.cLockObj > 1);
    Destroyed = UserObjectMarkedDestroy(UserHMGetHandle(Menu));
    UserDerefObjectCo(Menu);
    if (Destroyed)
        IntDestroyMenuObject(Menu, TRUE);
}

static VOID
MENU_DestroyPopup(PWND pWnd)
{
    USER_REFERENCE_ENTRY Ref;

    UserRefObjectCo(pWnd, &Ref);
    IntNotifyWinEvent(EVENT_SYSTEM_MENUPOPUPEND, pWnd, OBJID_CLIENT, CHILDID_SELF, 0);
    if (!(pWnd->state2 & WNDS2_INDESTROY))
        co_UserDestroyWindow(pWnd);
    UserDerefObjectCo(pWnd);
}

static VOID
MENU_ReleaseCapture(VOID)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

    MsqSetStateWindow(pti, MSQ_STATE_MENUOWNER, NULL);
    pti->MessageQueue->QF_flags &= ~QF_CAPTURELOCKED;
    co_UserSetCapture(NULL);
}

static PITEM
MENU_ItemAt(PMENU Menu, UINT Index)
{
    if (Index >= Menu->cItems)
        return NULL;
    ASSERT(Menu->rgItems != NULL);
    return &Menu->rgItems[Index];
}

static BOOL
MENU_CopyItem(PMENU Menu, UINT Index, PITEM Item)
{
    PITEM Current = MENU_ItemAt(Menu, Index);

    if (!Current)
        return FALSE;
    *Item = *Current;
    return TRUE;
}

BOOL FASTCALL
IntRemoveMenuItem( PMENU pMenu, UINT nPos, UINT wFlags, BOOL bRecurse )
{
    PITEM item;
    PITEM newItems;

    TRACE("(menu=%p pos=%04x flags=%04x)\n",pMenu, nPos, wFlags);
    if (!(item = MENU_FindItem( &pMenu, &nPos, wFlags ))) return FALSE;

    /* Remove item */

    FreeMenuText(pMenu,item);
    if (item->spSubMenu)
       IntReleaseSubMenu(item->spSubMenu, bRecurse);
    if (pMenu->iItem != NO_SELECTED_ITEM)
    {
        if (pMenu->iItem == (INT)nPos)
            pMenu->iItem = NO_SELECTED_ITEM;
        else if (pMenu->iItem > (INT)nPos)
            pMenu->iItem--;
    }
    ////// Use cAlloced with inc's of 8's....
    if (--pMenu->cItems == 0)
    {
        DesktopHeapFree(pMenu->head.rpdesk, pMenu->rgItems );
        pMenu->rgItems = NULL;
    }
    else
    {
        while (nPos < pMenu->cItems)
        {
            *item = *(item+1);
            item++;
            nPos++;
        }
        newItems = DesktopHeapReAlloc(pMenu->head.rpdesk, pMenu->rgItems, pMenu->cItems * sizeof(ITEM));
        if (newItems)
        {
            pMenu->rgItems = newItems;
        }
    }
    return TRUE;
}

/**********************************************************************
 *         MENU_InsertItem
 *
 * Insert (allocate) a new item into a menu.
 */
ITEM *MENU_InsertItem( PMENU menu, UINT pos, UINT flags, PMENU *submenu, UINT *npos )
{
    ITEM *newItems;

    /* Find where to insert new item */

    if (flags & MF_BYPOSITION) {
        if (pos > menu->cItems)
            pos = menu->cItems;
    } else {
        if (!MENU_FindItem( &menu, &pos, flags ))
        {
            if (submenu) *submenu = menu;
            if (npos) *npos = pos;
            pos = menu->cItems;
        }
    }

    /* Make sure that MDI system buttons stay on the right side.
     * Note: XP treats only bitmap handles 1 - 6 as "magic" ones
     * regardless of their id.
     */
    while ( pos > 0 &&
           (INT_PTR)menu->rgItems[pos - 1].hbmp >= (INT_PTR)HBMMENU_SYSTEM &&
           (INT_PTR)menu->rgItems[pos - 1].hbmp <= (INT_PTR)HBMMENU_MBAR_CLOSE_D)
        pos--;

    TRACE("inserting at %u flags %x\n", pos, flags);

    /* Create new items array */

    newItems = DesktopHeapAlloc(menu->head.rpdesk, sizeof(ITEM) * (menu->cItems+1) );
    if (!newItems)
    {
        WARN("allocation failed\n" );
        return NULL;
    }
    if (menu->cItems > 0)
    {
       /* Copy the old array into the new one */
       if (pos > 0) RtlCopyMemory( newItems, menu->rgItems, pos * sizeof(ITEM) );
       if (pos < menu->cItems) RtlCopyMemory( &newItems[pos+1], &menu->rgItems[pos], (menu->cItems-pos)*sizeof(ITEM) );
       DesktopHeapFree(menu->head.rpdesk, menu->rgItems );
    }
    menu->rgItems = newItems;
    menu->cItems++;
    if (menu->iItem != NO_SELECTED_ITEM && menu->iItem >= (INT)pos)
        menu->iItem++;
    RtlZeroMemory( &newItems[pos], sizeof(*newItems) );
    menu->cyMenu = 0; /* force size recalculate */
    return &newItems[pos];
}

BOOL FASTCALL
IntInsertMenuItem(
    _In_ PMENU MenuObject,
    UINT uItem,
    BOOL fByPosition,
    PROSMENUITEMINFO ItemInfo,
    PUNICODE_STRING lpstr)
{
   PITEM MenuItem;
   PMENU SubMenu = NULL;

   NT_ASSERT(MenuObject != NULL);

   if (MAX_MENU_ITEMS <= MenuObject->cItems)
   {
      EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
      return FALSE;
   }

   SubMenu = MenuObject;

   if(!(MenuItem = MENU_InsertItem( SubMenu, uItem, fByPosition ? MF_BYPOSITION : MF_BYCOMMAND, &SubMenu, &uItem ))) return FALSE;

   if(!IntSetMenuItemInfo(SubMenu, MenuItem, ItemInfo, lpstr))
   {
      IntRemoveMenuItem(SubMenu, uItem, fByPosition ? MF_BYPOSITION : MF_BYCOMMAND, FALSE);
      return FALSE;
   }

   /* Force size recalculation! */
   SubMenu->cyMenu = 0;
   MenuItem->hbmpChecked = MenuItem->hbmpUnchecked = 0;

   TRACE("IntInsertMenuItemToList = %u %i\n", uItem, (BOOL)((INT)uItem >= 0));

   return TRUE;
}

PMENU FASTCALL
IntCreateMenu(
    _Out_ PHANDLE Handle,
    _In_ BOOL IsMenuBar,
    _In_ PDESKTOP Desktop,
    _In_ PPROCESSINFO ppi)
{
   PMENU Menu;

   Menu = (PMENU)UserCreateObject( gHandleTable,
                                          Desktop,
                                          ppi->ptiList,
                                          Handle,
                                          TYPE_MENU,
                                          sizeof(MENU));
   if(!Menu)
   {
      *Handle = 0;
      return NULL;
   }

   Menu->cyMax = 0; /* Default */
   Menu->hbrBack = NULL; /* No brush */
   Menu->dwContextHelpId = 0; /* Default */
   Menu->dwMenuData = 0; /* Default */
   Menu->iItem = NO_SELECTED_ITEM; // Focused item
   Menu->fFlags = (IsMenuBar ? 0 : MNF_POPUP);
   Menu->hwndNotify = NULL;
   Menu->cyMenu = 0; // Height
   Menu->cxMenu = 0; // Width
   Menu->cItems = 0; // Item count
   Menu->iTop = 0;
   Menu->iMaxTop = 0;
   Menu->cxTextAlign = 0;
   Menu->rgItems = NULL;

   Menu->hWnd = NULL;
   Menu->TimeToHide = FALSE;

   return Menu;
}

BOOL FASTCALL
IntCloneMenuItems(PMENU Destination, PMENU Source)
{
   PITEM MenuItem, NewMenuItem = NULL;
   UINT i;

   if(!Source->cItems)
      return FALSE;

   NewMenuItem = DesktopHeapAlloc(Destination->head.rpdesk, Source->cItems * sizeof(ITEM));
   if(!NewMenuItem) return FALSE;

   RtlZeroMemory(NewMenuItem, Source->cItems * sizeof(ITEM));

   Destination->rgItems = NewMenuItem;

   MenuItem = Source->rgItems;
   for (i = 0; i < Source->cItems; i++, MenuItem++, NewMenuItem++)
   {
      NewMenuItem->fType = MenuItem->fType;
      NewMenuItem->fState = MenuItem->fState;
      NewMenuItem->wID = MenuItem->wID;
      NewMenuItem->spSubMenu = MenuItem->spSubMenu;
      if (NewMenuItem->spSubMenu)
         UserReferenceObject(NewMenuItem->spSubMenu);
      NewMenuItem->hbmpChecked = MenuItem->hbmpChecked;
      NewMenuItem->hbmpUnchecked = MenuItem->hbmpUnchecked;
      NewMenuItem->dwItemData = MenuItem->dwItemData;
      if (MenuItem->lpstr.Length)
      {
         NewMenuItem->lpstr.Length = 0;
         NewMenuItem->lpstr.MaximumLength = MenuItem->lpstr.MaximumLength;
         NewMenuItem->lpstr.Buffer = DesktopHeapAlloc(Destination->head.rpdesk, MenuItem->lpstr.MaximumLength);
         if (!NewMenuItem->lpstr.Buffer)
         {
             NewMenuItem->lpstr.MaximumLength = 0;
             Destination->cItems = i + 1;
             return FALSE;
         }
         RtlCopyUnicodeString(&NewMenuItem->lpstr, &MenuItem->lpstr);
         NewMenuItem->lpstr.Buffer[MenuItem->lpstr.Length / sizeof(WCHAR)] = 0;
         NewMenuItem->Xlpstr = NewMenuItem->lpstr.Buffer;
      }
      else
      {
         NewMenuItem->lpstr.Buffer = MenuItem->lpstr.Buffer;
         NewMenuItem->Xlpstr = NewMenuItem->lpstr.Buffer;
      }
      NewMenuItem->hbmp = MenuItem->hbmp;
      Destination->cItems = i + 1;
   }
   return TRUE;
}

PMENU FASTCALL
IntCloneMenu(PMENU Source)
{
   HANDLE hMenu;
   PMENU Menu;

   if(!Source)
      return NULL;

   /* A menu is valid process wide. We can pass to the object manager any thread ptr */
   Menu = (PMENU)UserCreateObject( gHandleTable,
                                   Source->head.rpdesk,
                                   ((PPROCESSINFO)Source->head.hTaskWow)->ptiList,
                                   &hMenu,
                                   TYPE_MENU,
                                   sizeof(MENU));
   if(!Menu)
      return NULL;

   Menu->fFlags = Source->fFlags;
   Menu->cyMax = Source->cyMax;
   Menu->hbrBack = Source->hbrBack;
   Menu->dwContextHelpId = Source->dwContextHelpId;
   Menu->dwMenuData = Source->dwMenuData;
   Menu->iItem = NO_SELECTED_ITEM;
   Menu->hwndNotify = NULL;
   Menu->cyMenu = 0;
   Menu->cxMenu = 0;
   Menu->cItems = 0;
   Menu->iTop = 0;
   Menu->iMaxTop = 0;
   Menu->cxTextAlign = 0;
   Menu->rgItems = NULL;

   Menu->hWnd = NULL;
   Menu->TimeToHide = FALSE;

   if (Source->cItems && !IntCloneMenuItems(Menu, Source))
   {
      IntReleaseMenuObject(Menu);
      IntDestroyMenuObject(Menu, FALSE);
      return NULL;
   }

   return Menu;
}

BOOL FASTCALL
IntSetMenuFlagRtoL(PMENU Menu)
{
   ERR("SetMenuFlagRtoL\n");
   Menu->fFlags |= MNF_RTOL;
   return TRUE;
}

BOOL FASTCALL
IntSetMenuContextHelpId(PMENU Menu, DWORD dwContextHelpId)
{
   Menu->dwContextHelpId = dwContextHelpId;
   return TRUE;
}

BOOL FASTCALL
IntGetMenuInfo(PMENU Menu, PROSMENUINFO lpmi)
{
   if(lpmi->fMask & MIM_BACKGROUND)
      lpmi->hbrBack = Menu->hbrBack;
   if(lpmi->fMask & MIM_HELPID)
      lpmi->dwContextHelpID = Menu->dwContextHelpId;
   if(lpmi->fMask & MIM_MAXHEIGHT)
      lpmi->cyMax = Menu->cyMax;
   if(lpmi->fMask & MIM_MENUDATA)
      lpmi->dwMenuData = Menu->dwMenuData;
   if(lpmi->fMask & MIM_STYLE)
      lpmi->dwStyle = Menu->fFlags & MNS_STYLE_MASK;

   return TRUE;
}

BOOL FASTCALL
IntSetMenuInfo(PMENU Menu, PROSMENUINFO lpmi)
{
   if(lpmi->fMask & MIM_BACKGROUND)
      Menu->hbrBack = lpmi->hbrBack;
   if(lpmi->fMask & MIM_HELPID)
      Menu->dwContextHelpId = lpmi->dwContextHelpID;
   if(lpmi->fMask & MIM_MAXHEIGHT)
      Menu->cyMax = lpmi->cyMax;
   if(lpmi->fMask & MIM_MENUDATA)
      Menu->dwMenuData = lpmi->dwMenuData;
   if(lpmi->fMask & MIM_STYLE)
      Menu->fFlags ^= (Menu->fFlags ^ lpmi->dwStyle) & MNS_STYLE_MASK;
   if(lpmi->fMask & MIM_APPLYTOSUBMENUS)
   {
      int i;
      PITEM item = Menu->rgItems;
      for ( i = Menu->cItems; i; i--, item++)
      {
         if ( item->spSubMenu )
         {
            IntSetMenuInfo( item->spSubMenu, lpmi);
         }
      }
   }
   if ( lpmi->fMask & MIM_STYLE)
   {
      if (lpmi->dwStyle & MNS_AUTODISMISS) FIXME("MNS_AUTODISMISS unimplemented wine\n");
      if (lpmi->dwStyle & MNS_DRAGDROP)    FIXME("MNS_DRAGDROP unimplemented wine\n");
      if (lpmi->dwStyle & MNS_MODELESS)    FIXME("MNS_MODELESS unimplemented wine\n");
   }
   return TRUE;
}

BOOL FASTCALL
IntGetMenuItemInfo(PMENU Menu, /* UNUSED PARAM!! */
                   PITEM MenuItem, PROSMENUITEMINFO lpmii)
{
   NTSTATUS Status;

   if(lpmii->fMask & (MIIM_FTYPE | MIIM_TYPE))
   {
      lpmii->fType = MenuItem->fType;
   }
   if(lpmii->fMask & MIIM_BITMAP)
   {
      lpmii->hbmpItem = MenuItem->hbmp;
   }
   if(lpmii->fMask & MIIM_CHECKMARKS)
   {
      lpmii->hbmpChecked = MenuItem->hbmpChecked;
      lpmii->hbmpUnchecked = MenuItem->hbmpUnchecked;
   }
   if(lpmii->fMask & MIIM_DATA)
   {
      lpmii->dwItemData = MenuItem->dwItemData;
   }
   if(lpmii->fMask & MIIM_ID)
   {
      lpmii->wID = MenuItem->wID;
   }
   if(lpmii->fMask & MIIM_STATE)
   {
      lpmii->fState = MenuItem->fState;
   }
   if(lpmii->fMask & MIIM_SUBMENU)
   {
      lpmii->hSubMenu = (MenuItem->spSubMenu ? UserHMGetHandle(MenuItem->spSubMenu) : NULL);
   }

   if ((lpmii->fMask & MIIM_STRING) ||
      ((lpmii->fMask & MIIM_TYPE) && (MENU_ITEM_TYPE(lpmii->fType) == MF_STRING)))
   {
      if (lpmii->dwTypeData == NULL)
      {
         lpmii->cch = MenuItem->lpstr.Length / sizeof(WCHAR);
      }
      else
      {  //// lpmii->lpstr can be read in user mode!!!!
         Status = MmCopyToCaller(lpmii->dwTypeData, MenuItem->lpstr.Buffer,
                                 min(lpmii->cch * sizeof(WCHAR),
                                     MenuItem->lpstr.MaximumLength));
         if (! NT_SUCCESS(Status))
         {
            SetLastNtError(Status);
            return FALSE;
         }
      }
   }

   return TRUE;
}

BOOL FASTCALL
IntSetMenuItemInfo(PMENU MenuObject, PITEM MenuItem, PROSMENUITEMINFO lpmii, PUNICODE_STRING lpstr)
{
   PMENU SubMenuObject;
   BOOL circref = FALSE;

   if(!MenuItem || !MenuObject || !lpmii)
   {
      return FALSE;
   }
   if ( lpmii->fMask & MIIM_FTYPE )
   {
      MenuItem->fType &= ~MENUITEMINFO_TYPE_MASK;
      MenuItem->fType |= lpmii->fType & MENUITEMINFO_TYPE_MASK;
   }
   if (lpmii->fMask & MIIM_TYPE)
   {
      #if 0 //// Done in User32.
      if (lpmii->fMask & ( MIIM_STRING | MIIM_FTYPE | MIIM_BITMAP))
      {
         ERR("IntSetMenuItemInfo: Invalid combination of fMask bits used\n");
         KeRosDumpStackFrames(NULL, 20);
         /* This does not happen on Win9x/ME */
         SetLastNtError( ERROR_INVALID_PARAMETER);
         return FALSE;
      }
      #endif
      /*
       * Delete the menu item type when changing type from
       * MF_STRING.
       */
      if (MenuItem->fType != lpmii->fType &&
            MENU_ITEM_TYPE(MenuItem->fType) == MFT_STRING)
      {
         FreeMenuText(MenuObject,MenuItem);
         RtlInitUnicodeString(&MenuItem->lpstr, NULL);
         MenuItem->Xlpstr = NULL;
      }
      if(lpmii->fType & MFT_BITMAP)
      {
         if(lpmii->hbmpItem)
           MenuItem->hbmp = lpmii->hbmpItem;
         else
         { /* Win 9x/Me stuff */
           MenuItem->hbmp = (HBITMAP)((ULONG_PTR)(LOWORD(lpmii->dwTypeData)));
         }
         lpmii->dwTypeData = 0;
      }
   }
   if(lpmii->fMask & MIIM_BITMAP)
   {
      MenuItem->hbmp = lpmii->hbmpItem;
      if (MenuItem->hbmp <= HBMMENU_POPUP_MINIMIZE && MenuItem->hbmp >= HBMMENU_CALLBACK)
         MenuItem->fState |= MFS_HBMMENUBMP;
      else
         MenuItem->fState &= ~MFS_HBMMENUBMP;
   }
   if(lpmii->fMask & MIIM_CHECKMARKS)
   {
      MenuItem->hbmpChecked = lpmii->hbmpChecked;
      MenuItem->hbmpUnchecked = lpmii->hbmpUnchecked;
   }
   if(lpmii->fMask & MIIM_DATA)
   {
      MenuItem->dwItemData = lpmii->dwItemData;
   }
   if(lpmii->fMask & MIIM_ID)
   {
      MenuItem->wID = lpmii->wID;
   }
   if(lpmii->fMask & MIIM_STATE)
   {
      /* Remove MFS_DEFAULT flag from all other menu items if this item
         has the MFS_DEFAULT state */
      if(lpmii->fState & MFS_DEFAULT)
         UserSetMenuDefaultItem(MenuObject, -1, 0);
      /* Update the menu item state flags */
      UpdateMenuItemState(MenuItem->fState, lpmii->fState);
   }

   if(lpmii->fMask & MIIM_SUBMENU)
   {
      if (lpmii->hSubMenu)
      {
         SubMenuObject = UserGetMenuObject(lpmii->hSubMenu);
         if ( SubMenuObject && !(UserObjectInDestroy(lpmii->hSubMenu)) )
         {
            //// wine Bug 12171 : Adding Popup Menu to itself! Could create endless loops.
            //// CORE-7967.
            if (MenuObject == SubMenuObject)
            {
               HANDLE hMenu;
               ERR("Pop Up Menu Double Trouble!\n");
               SubMenuObject = IntCreateMenu(&hMenu,
                   FALSE,
                   MenuObject->head.rpdesk,
                   (PPROCESSINFO)MenuObject->head.hTaskWow); // It will be marked.
               if (!SubMenuObject) return FALSE;
               IntReleaseMenuObject(SubMenuObject); // This will be referenced again after insertion.
               circref = TRUE;
            }
            if ( MENU_depth( SubMenuObject, 0) > MAXMENUDEPTH )
            {
               ERR( "Loop detected in menu hierarchy or maximum menu depth exceeded!\n");
               if (circref) IntDestroyMenuObject(SubMenuObject, FALSE);
               return FALSE;
            }
            /* Make sure the submenu is marked as a popup menu */
            SubMenuObject->fFlags |= MNF_POPUP;
            // Now fix the test_subpopup_locked_by_menu tests....
            UserReferenceObject(SubMenuObject);
            if (MenuItem->spSubMenu) IntReleaseSubMenu(MenuItem->spSubMenu, FALSE);
            MenuItem->spSubMenu = SubMenuObject;
         }
         else
         {
            EngSetLastError( ERROR_INVALID_PARAMETER);
            return FALSE;
         }
      }
      else
      {  // If submenu just dereference it.
         if (MenuItem->spSubMenu) IntReleaseSubMenu(MenuItem->spSubMenu, FALSE);
         MenuItem->spSubMenu = NULL;
      }
   }

   if ((lpmii->fMask & MIIM_STRING) ||
      ((lpmii->fMask & MIIM_TYPE) && (MENU_ITEM_TYPE(lpmii->fType) == MF_STRING)))
   {
      /* free the string when used */
      FreeMenuText(MenuObject,MenuItem);
      RtlInitUnicodeString(&MenuItem->lpstr, NULL);
      MenuItem->Xlpstr = NULL;

      if(lpmii->dwTypeData && lpmii->cch && lpstr && lpstr->Buffer)
      {
         UNICODE_STRING Source;

         Source.Length = (USHORT)(min(min(lpmii->cch, lpstr->Length / sizeof(WCHAR)),
                                      UNICODE_STRING_MAX_CHARS - 1) * sizeof(WCHAR));
         Source.MaximumLength = Source.Length;
         Source.Buffer = lpstr->Buffer;

         MenuItem->lpstr.Buffer = DesktopHeapAlloc( MenuObject->head.rpdesk, Source.Length + sizeof(WCHAR));
         if(MenuItem->lpstr.Buffer != NULL)
         {
            MenuItem->lpstr.Length = 0;
            MenuItem->lpstr.MaximumLength = Source.Length + sizeof(WCHAR);
            RtlCopyUnicodeString(&MenuItem->lpstr, &Source);
            MenuItem->lpstr.Buffer[MenuItem->lpstr.Length / sizeof(WCHAR)] = 0;

            MenuItem->cch = MenuItem->lpstr.Length / sizeof(WCHAR);
            MenuItem->Xlpstr = (USHORT*)MenuItem->lpstr.Buffer;
         }
      }
   }

   if( !(MenuObject->fFlags & MNF_SYSMENU) &&
       !MenuItem->Xlpstr &&
       !lpmii->dwTypeData &&
       !(MenuItem->fType & MFT_OWNERDRAW) &&
       !MenuItem->hbmp)
      MenuItem->fType |= MFT_SEPARATOR;

   return TRUE;
}


UINT FASTCALL
IntEnableMenuItem(PMENU MenuObject, UINT uIDEnableItem, UINT uEnable)
{
   PITEM MenuItem;
   PWND pwndNotify;
   UINT res;

   if (!(MenuItem = MENU_FindItem( &MenuObject, &uIDEnableItem, uEnable ))) return (UINT)-1;

   res = MenuItem->fState & (MF_GRAYED | MF_DISABLED);

   MenuItem->fState ^= (res ^ uEnable) & (MF_GRAYED | MF_DISABLED);

   /* If the close item in the system menu change update the close button */
   if (res != uEnable)
   {
      switch (MenuItem->wID)
      {
        case SC_CLOSE:
	if (MenuObject->fFlags & MNF_SYSSUBMENU && (pwndNotify = ValidateHwndNoErr(MenuObject->hwndNotify)))
	{
            //RECTL rc = pwndNotify->rcWindow;

            /* Refresh the frame to reflect the change */
            //IntMapWindowPoints(0, pwndNotify, (POINT *)&rc, 2);
            //rc.bottom = 0;
            //co_UserRedrawWindow(pwndNotify, &rc, 0, RDW_FRAME | RDW_INVALIDATE | RDW_NOCHILDREN);

            // Allow UxTheme!
            UserPaintCaption(pwndNotify, DC_BUTTONS);
	}
	default:
           break;
      }
   }
   return res;
}

DWORD FASTCALL
IntCheckMenuItem(PMENU MenuObject, UINT uIDCheckItem, UINT uCheck)
{
   PITEM MenuItem;
   DWORD res;

   if (!(MenuItem = MENU_FindItem( &MenuObject, &uIDCheckItem, uCheck ))) return -1;

   res = (DWORD)(MenuItem->fState & MF_CHECKED);

   MenuItem->fState ^= (res ^ uCheck) & MF_CHECKED;

   return res;
}

BOOL FASTCALL
UserSetMenuDefaultItem(PMENU MenuObject, UINT uItem, UINT fByPos)
{
   UINT i;
   PITEM MenuItem = MenuObject->rgItems;

   if (!MenuItem) return FALSE;

   /* reset all default-item flags */
   for (i = 0; i < MenuObject->cItems; i++, MenuItem++)
   {
       MenuItem->fState &= ~MFS_DEFAULT;
   }

   /* no default item */
   if(uItem == (UINT)-1)
   {
      return TRUE;
   }
   MenuItem = MenuObject->rgItems;
   if ( fByPos )
   {
      if ( uItem >= MenuObject->cItems ) return FALSE;
         MenuItem[uItem].fState |= MFS_DEFAULT;
      return TRUE;
   }
   else
   {
      for (i = 0; i < MenuObject->cItems; i++, MenuItem++)
      {
          if (MenuItem->wID == uItem)
          {
             MenuItem->fState |= MFS_DEFAULT;
             return TRUE;
          }
      }

   }
   return FALSE;
}

UINT FASTCALL
IntGetMenuDefaultItem(PMENU MenuObject, UINT fByPos, UINT gmdiFlags, DWORD *gismc)
{
   UINT i = 0;
   PITEM MenuItem = MenuObject->rgItems;

   /* empty menu */
   if (!MenuItem) return -1;

   while ( !( MenuItem->fState & MFS_DEFAULT ) )
   {
      i++; MenuItem++;
      if  (i >= MenuObject->cItems ) return -1;
   }

   /* default: don't return disabled items */
   if ( (!(GMDI_USEDISABLED & gmdiFlags)) && (MenuItem->fState & MFS_DISABLED )) return -1;

   /* search rekursiv when needed */
   if ( (gmdiFlags & GMDI_GOINTOPOPUPS) && MenuItem->spSubMenu )
   {
      UINT ret;
      (*gismc)++;
      ret = IntGetMenuDefaultItem( MenuItem->spSubMenu, fByPos, gmdiFlags, gismc );
      (*gismc)--;
      if ( -1 != ret ) return ret;

      /* when item not found in submenu, return the popup item */
   }
   return ( fByPos ) ? i : MenuItem->wID;
}

PMENU
FASTCALL
co_IntGetSubMenu(
  PMENU pMenu,
  int nPos)
{
  PITEM pItem;
  if (!(pItem = MENU_FindItem( &pMenu, (UINT*)&nPos, MF_BYPOSITION ))) return NULL;
  return pItem->spSubMenu;
}

/***********************************************************************
 *           MenuInitSysMenuPopup
 *
 * Grey the appropriate items in System menu.
 */
void FASTCALL MENU_InitSysMenuPopup(PMENU menu, DWORD style, DWORD clsStyle, LONG HitTest )
{
    BOOL gray;
    UINT DefItem;

    gray = !(style & WS_THICKFRAME) || (style & (WS_MAXIMIZE | WS_MINIMIZE));
    IntEnableMenuItem( menu, SC_SIZE, (gray ? MF_GRAYED : MF_ENABLED) );
    gray = ((style & (WS_MAXIMIZE | WS_MINIMIZE)) != 0);
    IntEnableMenuItem( menu, SC_MOVE, (gray ? MF_GRAYED : MF_ENABLED) );
    gray = !(style & WS_MINIMIZEBOX) || (style & WS_MINIMIZE);
    IntEnableMenuItem( menu, SC_MINIMIZE, (gray ? MF_GRAYED : MF_ENABLED) );
    gray = !(style & WS_MAXIMIZEBOX) || (style & WS_MAXIMIZE);
    IntEnableMenuItem( menu, SC_MAXIMIZE, (gray ? MF_GRAYED : MF_ENABLED) );
    gray = !(style & (WS_MAXIMIZE | WS_MINIMIZE));
    IntEnableMenuItem( menu, SC_RESTORE, (gray ? MF_GRAYED : MF_ENABLED) );
    gray = (clsStyle & CS_NOCLOSE) != 0;

    /* The menu item must keep its state if it's disabled */
    if(gray)
        IntEnableMenuItem( menu, SC_CLOSE, MF_GRAYED);

    /* Set default menu item */
    if(style & WS_MINIMIZE) DefItem = SC_RESTORE;
    else if(HitTest == HTCAPTION) DefItem = ((style & (WS_MAXIMIZE | WS_MINIMIZE)) ? SC_RESTORE : SC_MAXIMIZE);
    else DefItem = SC_CLOSE;

    UserSetMenuDefaultItem(menu, DefItem, MF_BYCOMMAND);
}


/***********************************************************************
 *           MenuDrawPopupGlyph
 *
 * Draws popup magic glyphs (can be found in system menu).
 */
static void FASTCALL
MENU_DrawPopupGlyph(HDC dc, LPRECT r, INT_PTR popupMagic, BOOL inactive, BOOL hilite, BOOL themed)
{
  LOGFONTW lf;
  HFONT hFont, hOldFont;
  COLORREF clrsave;
  INT bkmode;
  WCHAR symbol;
  switch (popupMagic)
  {
  case (INT_PTR) HBMMENU_POPUP_RESTORE:
    symbol = '2';
    break;
  case (INT_PTR) HBMMENU_POPUP_MINIMIZE:
    symbol = '0';
    break;
  case (INT_PTR) HBMMENU_POPUP_MAXIMIZE:
    symbol = '1';
    break;
  case (INT_PTR) HBMMENU_POPUP_CLOSE:
    symbol = 'r';
    break;
  default:
    ERR("Invalid popup magic bitmap %d\n", (int)popupMagic);
    return;
  }
  RtlZeroMemory(&lf, sizeof(LOGFONTW));
  RECTL_vInflateRect(r, -2, -2);
  lf.lfHeight = r->bottom - r->top;
  lf.lfWidth = 0;
  lf.lfWeight = FW_NORMAL;
  lf.lfCharSet = DEFAULT_CHARSET;
  RtlCopyMemory(lf.lfFaceName, L"Marlett", sizeof(L"Marlett"));
  hFont = GreCreateFontIndirectW(&lf);
  /* save font and text color */
  hOldFont = NtGdiSelectFont(dc, hFont);
  clrsave = GreGetTextColor(dc);
  bkmode = GreGetBkMode(dc);
  /* set color and drawing mode */
  IntGdiSetBkMode(dc, TRANSPARENT);
  if (inactive && !themed)
  {
    /* draw shadow */
    if (!hilite)
    {
      IntGdiSetTextColor(dc, IntGetSysColor(COLOR_HIGHLIGHTTEXT));
      GreTextOutW(dc, r->left + 1, r->top + 1, &symbol, 1);
    }
  }
  IntGdiSetTextColor(dc, IntGetSysColor(inactive ? COLOR_GRAYTEXT : ((hilite && !themed) ? COLOR_HIGHLIGHTTEXT : COLOR_MENUTEXT)));
  /* draw selected symbol */
  GreTextOutW(dc, r->left, r->top, &symbol, 1);
  /* restore previous settings */
  IntGdiSetTextColor(dc, clrsave);
  NtGdiSelectFont(dc, hOldFont);
  IntGdiSetBkMode(dc, bkmode);
  GreDeleteObject(hFont);
}

static UINT
MENU_GetScrollArrowHeight(VOID)
{
    return UserGetSystemMetrics(SM_CYVSCROLL);
}

/***********************************************************************
 *           MENU_AdjustMenuItemRect
 *
 * Adjust menu item rectangle according to scrolling state.
 */
VOID FASTCALL
MENU_AdjustMenuItemRect(PMENU menu, PRECTL rect)
{
    if (menu->dwArrowsOn)
    {
        UINT arrow_bitmap_height;
        arrow_bitmap_height = MENU_GetScrollArrowHeight();
        rect->top += arrow_bitmap_height - menu->iTop;
        rect->bottom += arrow_bitmap_height - menu->iTop;
    }
}

/***********************************************************************
 *           MENU_FindItemByCoords
 *
 * Find the item at the specified coordinates (screen coords). Does
 * not work for child windows and therefore should not be called for
 * an arbitrary system menu.
 */
static ITEM *MENU_FindItemByCoords( MENU *menu, POINT pt, UINT *pos )
{
    ITEM *item;
    UINT i;
    INT cx, cy;
    RECT rect;
    PWND pWnd = ValidateHwndNoErr(menu->hWnd);

    if (!IntGetWindowRect(pWnd, &rect)) return NULL;

    cx = UserGetSystemMetrics(SM_CXDLGFRAME);
    cy = UserGetSystemMetrics(SM_CYDLGFRAME);
    RECTL_vInflateRect(&rect, -cx, -cy);

    if (pWnd->ExStyle & WS_EX_LAYOUTRTL)
       pt.x = rect.right - 1 - pt.x;
    else
       pt.x -= rect.left;
    pt.y -= rect.top;
    item = menu->rgItems;
    for (i = 0; i < menu->cItems; i++, item++)
    {
        //rect = item->rect;
        rect.left   = item->xItem;
        rect.top    = item->yItem; 
        rect.right  = item->cxItem; // Do this for now......
        rect.bottom = item->cyItem;

        MENU_AdjustMenuItemRect(menu, &rect);
	if (RECTL_bPointInRect(&rect, pt.x, pt.y))
	{
	    if (pos) *pos = i;
	    return item;
	}
    }
    return NULL;
}

INT FASTCALL IntMenuItemFromPoint(PWND pWnd, HMENU hMenu, POINT ptScreen)
{
    MENU *menu = UserGetMenuObject(hMenu);
    UINT pos;

    /*FIXME: Do we have to handle hWnd here? */
    if (!menu) return -1;
    if (!MENU_FindItemByCoords(menu, ptScreen, &pos)) return -1;
    return pos;
}

static VOID
MENU_SetCurrentMenu(MTRACKER *pmt, PMENU Menu)
{
    pmt->CurrentMenu = Menu;
    pmt->hCurrentMenu = Menu ? UserHMGetHandle(Menu) : NULL;
}

static BOOL
MENU_IsAlive(PMENU Menu, HMENU hMenu)
{
    return Menu && UserGetObjectNoErr(gHandleTable, hMenu, TYPE_MENU) == Menu && !UserObjectInDestroy(hMenu);
}

static BOOL
MENU_IsTrackerAlive(MTRACKER *pmt)
{
    return MENU_IsAlive(pmt->TopMenu, pmt->hTopMenu) &&
           MENU_IsAlive(pmt->CurrentMenu, pmt->hCurrentMenu) &&
           ValidateHwndNoErr(pmt->hOwnerWnd) == pmt->OwnerWnd &&
           !(pmt->OwnerWnd->state2 & WNDS2_INDESTROY);
}

/***********************************************************************
 *           MenuFindItemByKey
 *
 * Find the menu item selected by a key press.
 * Return item id, -1 if none, -2 if we should close the menu.
 */
static UINT FASTCALL MENU_FindItemByKey(PWND WndOwner, PMENU menu,
                  WCHAR Key, BOOL ForceMenuChar)
{
  LRESULT MenuChar;
  WORD Flags = 0;
  USER_REFERENCE_ENTRY Ref;

  TRACE("\tlooking for '%c' (0x%02x) in [%p]\n", (char)Key, Key, menu );

  if (!menu || !VerifyMenu(menu))
     menu = co_IntGetSubMenu( UserGetMenuObject(WndOwner->SystemMenu), 0 );
  if (menu)
  {
     ITEM *item = menu->rgItems;

     if ( !ForceMenuChar )
     {
        UINT i;
        BOOL cjk = UserGetSystemMetrics( SM_DBCSENABLED );

        for (i = 0; i < menu->cItems; i++, item++)
        {
           LPWSTR text = item->Xlpstr;
           if( text)
           {
              const WCHAR *p = text - 2;
              do
              {
                 const WCHAR *q = p + 2;
                 p = wcschr (q, '&');
                 if (!p && cjk) p = wcschr (q, '\036'); /* Japanese Win16 */
              }
              while (p != NULL && p [1] == '&');
              if (p && (towupper(p[1]) == towupper(Key))) return i;
           }
        }
     }

     Flags |= menu->fFlags & MNF_POPUP ? MF_POPUP : 0;
     Flags |= menu->fFlags & MNF_SYSMENU ? MF_SYSMENU : 0;

     UserRefObjectCo(menu, &Ref);
     MenuChar = co_IntSendMessage( UserHMGetHandle(WndOwner), WM_MENUCHAR,
                              MAKEWPARAM(Key, Flags), (LPARAM) UserHMGetHandle(menu));
     if (HIWORD(MenuChar) == MNC_EXECUTE && !MENU_ItemAt(menu, LOWORD(MenuChar)))
        MenuChar = 0;
     IntDerefMenuObjectCo(menu);
     if (HIWORD(MenuChar) == MNC_EXECUTE) return LOWORD(MenuChar);
     if (HIWORD(MenuChar) == MNC_CLOSE) return (UINT)(-2);
  }
  return (UINT)(-1);
}

/***********************************************************************
 *           MenuGetBitmapItemSize
 *
 * Get the size of a bitmap item.
 */
static void FASTCALL MENU_GetBitmapItemSize(PITEM lpitem, SIZE *size, PWND WndOwner)
{
    BITMAP bm;
    HBITMAP bmp = lpitem->hbmp;

    size->cx = size->cy = 0;

    /* check if there is a magic menu item associated with this item */
    if (IS_MAGIC_BITMAP(bmp))
    {
      switch((INT_PTR) bmp)
        {
            case (INT_PTR)HBMMENU_CALLBACK:
            {
                MEASUREITEMSTRUCT measItem;
                measItem.CtlType = ODT_MENU;
                measItem.CtlID = 0;
                measItem.itemID = lpitem->wID;
                measItem.itemWidth  = lpitem->cxItem - lpitem->xItem; //lpitem->Rect.right  - lpitem->Rect.left;
                measItem.itemHeight = lpitem->cyItem - lpitem->yItem; //lpitem->Rect.bottom - lpitem->Rect.top;
                measItem.itemData = lpitem->dwItemData;
                if (UserDpiIsVirtualWindow(WndOwner))
                {
                    measItem.itemWidth = UserDpiToLogical(measItem.itemWidth);
                    measItem.itemHeight = UserDpiToLogical(measItem.itemHeight);
                }
                co_IntSendMessage( UserHMGetHandle(WndOwner), WM_MEASUREITEM, 0, (LPARAM)&measItem);
                if (UserDpiIsVirtualWindow(WndOwner))
                {
                    measItem.itemWidth = UserDpiToPhysical(measItem.itemWidth);
                    measItem.itemHeight = UserDpiToPhysical(measItem.itemHeight);
                }
                size->cx = measItem.itemWidth;
                size->cy = measItem.itemHeight;
                TRACE("HBMMENU_CALLBACK Height %d Width %d\n",measItem.itemHeight,measItem.itemWidth);
                return;
            }
            break;

          case (INT_PTR) HBMMENU_SYSTEM:
            if (lpitem->dwItemData)
              {
                bmp = (HBITMAP) lpitem->dwItemData;
                break;
              }
            /* fall through */
          case (INT_PTR) HBMMENU_MBAR_RESTORE:
          case (INT_PTR) HBMMENU_MBAR_MINIMIZE:
          case (INT_PTR) HBMMENU_MBAR_CLOSE:
          case (INT_PTR) HBMMENU_MBAR_MINIMIZE_D:
          case (INT_PTR) HBMMENU_MBAR_CLOSE_D:
          case (INT_PTR) HBMMENU_POPUP_CLOSE:
          case (INT_PTR) HBMMENU_POPUP_RESTORE:
          case (INT_PTR) HBMMENU_POPUP_MAXIMIZE:
          case (INT_PTR) HBMMENU_POPUP_MINIMIZE:
          {
            LONG BorderX = IS_CLASSIC_MODE() ? max(1L, UserGetWindowSystemMetrics(WndOwner, SM_CXBORDER)) : 1;
            size->cx = UserGetWindowSystemMetrics(WndOwner, SM_CXSIZE) - 2 * BorderX;
            size->cy = UserGetWindowSystemMetrics(WndOwner, SM_CYSIZE) - 4 * BorderX;
            return;
          }
        }
    }

    if (GreGetObject(bmp, sizeof(BITMAP), &bm))
    {
        size->cx = bm.bmWidth;
        size->cy = bm.bmHeight;
    }
}

static INT FASTCALL MENU_Scale(INT Value)
{
    return EngMulDiv(Value, (gpsi && gpsi->dmLogPixels) ? gpsi->dmLogPixels : 96, 96);
}

static BOOL FASTCALL MENU_Themed(PMENU Menu)
{
    BOOL flat = FALSE;
    UINT i;

    UserSystemParametersInfo(SPI_GETFLATMENU, 0, &flat, 0);
    if (!flat || !Menu)
        return flat;

    for (i = 0; i < Menu->cItems; i++)
    {
        if ((Menu->rgItems[i].fType & (MF_OWNERDRAW | MF_MENUBREAK | MF_MENUBARBREAK)) ||
            Menu->rgItems[i].hbmp == HBMMENU_CALLBACK)
        {
            return FALSE;
        }
    }
    return TRUE;
}

static UINT FASTCALL MENU_PrefixFormat(PMENU Menu)
{
    return (Menu->fFlags & MNF_UNDERLINE) || (gspv.dwUserPrefMask & UPM_KEYBOARDCUES) ? 0 : DT_HIDEPREFIX;
}

static VOID FASTCALL MENU_SetCues(PMENU Menu)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

    if (pti->pDeskInfo && !pti->pDeskInfo->LastInputWasMouse)
        Menu->fFlags |= MNF_UNDERLINE;
    else
        Menu->fFlags &= ~MNF_UNDERLINE;
}

static const LNTMENUMETRICS * FASTCALL MENU_LntMetrics(VOID)
{
    return gspv.lntmenu.iItemHeight > 0 ? &gspv.lntmenu : NULL;
}

static BOOL FASTCALL MENU_GlassKey(PMENU Menu, COLORREF *Key)
{
    PWND Wnd = Menu ? ValidateHwndNoErr(Menu->hWnd) : NULL;
    ULONG_PTR Value = Wnd && AtomDwmBackdropColor != 0 ? (ULONG_PTR)UserGetProp(Wnd, AtomDwmBackdropColor, FALSE) : 0;

    if (!Value)
        return FALSE;
    *Key = (COLORREF)(Value - 1);
    return TRUE;
}

static ULONG FASTCALL MENU_GlassSample(PWND pWnd, LONG X, LONG Y)
{
    const LNTMENUGLASS *Glass = &gspv.lntmenuglass;
    PDESKTOPINFO DeskInfo = pWnd->head.rpdesk ? pWnd->head.rpdesk->pDeskInfo : NULL;
    PWND Desktop = UserGetDesktopWindow(), Child;
    LONG Column, Row;

    for (Child = Desktop ? Desktop->spwndChild : NULL; Child; Child = Child->spwndNext)
    {
        if (Child == pWnd || Child->fnid == FNID_MENU || !(Child->style & WS_VISIBLE) || (Child->style & WS_MINIMIZE) ||
            (Child->ExStyle & WS_EX_TOOLWINDOW) ||
            (DeskInfo && (Child == DeskInfo->spwndShell || Child == DeskInfo->spwndBkGnd)))
            continue;
        if (X >= Child->rcWindow.left && X <= Child->rcWindow.right && Y >= Child->rcWindow.top && Y <= Child->rcWindow.bottom)
            return AtomDwmDarkMode != 0 && UserGetProp(Child, AtomDwmDarkMode, FALSE) ? 170 : Glass->ulWindowLuma;
    }
    Column = (X - Glass->rcGrid.left) * LNT_GLASS_GRID_COLUMNS / (Glass->rcGrid.right - Glass->rcGrid.left);
    Row = (Y - Glass->rcGrid.top) * LNT_GLASS_GRID_ROWS / (Glass->rcGrid.bottom - Glass->rcGrid.top);
    Column = min(max(Column, 0), LNT_GLASS_GRID_COLUMNS - 1);
    Row = min(max(Row, 0), LNT_GLASS_GRID_ROWS - 1);
    return Glass->bLuma[Row][Column] * 4;
}

static VOID FASTCALL MENU_ApplyGlass(PWND pWnd, INT x, INT y, INT width, INT height)
{
    const LNTMENUGLASS *Glass = &gspv.lntmenuglass;
    LONG Columns = min(10, max(2, (width + 24) / 48)), Rows = min(10, max(2, (height + 24) / 48)), Column, Row;
    ULONG Sum = 0, Level;

    ASSERT(Glass->ulGlass != 0);
    ASSERT(Glass->rcGrid.right > Glass->rcGrid.left && Glass->rcGrid.bottom > Glass->rcGrid.top);
    for (Row = 0; Row < Rows; Row++)
    {
        for (Column = 0; Column < Columns; Column++)
            Sum += MENU_GlassSample(pWnd, x + (2 * Column + 1) * width / (2 * Columns),
                                    y + (2 * Row + 1) * height / (2 * Rows));
    }
    Level = (Sum / (ULONG)(Columns * Rows) + LNT_GLASS_LUMA_MAX / (LNT_GLASS_LEVELS - 1) / 2) /
            (LNT_GLASS_LUMA_MAX / (LNT_GLASS_LEVELS - 1));
    ASSERT(Level < LNT_GLASS_LEVELS);
    UserSetProp(pWnd, AtomDwmSystemBackdropType, (HANDLE)(ULONG_PTR)DWM_BACKDROP_TRANSIENT, FALSE);
    UserSetProp(pWnd, AtomDwmBackdropRegion, (HANDLE)(ULONG_PTR)DWM_BACKDROP_REGION_WINDOW, FALSE);
    UserSetProp(pWnd, AtomDwmBackdropColor, (HANDLE)(ULONG_PTR)(Glass->crKey + 1), FALSE);
    UserSetProp(pWnd, AtomDwmBackdropColorization, (HANDLE)(ULONG_PTR)(Glass->crTint[Level] + 1), FALSE);
    UserSetProp(pWnd, AtomDwmBackdropOpacity, (HANDLE)(ULONG_PTR)(Glass->bAlpha[Level] + 1), FALSE);
    UserSetProp(pWnd, AtomDwmBackdropGlass, (HANDLE)(ULONG_PTR)Glass->ulGlass, FALSE);
}

static INT FASTCALL MENU_ThemeCheckMargin(VOID)
{
    return MENU_LntMetrics() ? 0 : MENU_Scale(MENU_THEME_CHECK_MARGIN);
}

static INT FASTCALL MENU_ThemeCheckWidth(PMENU Menu)
{
    return max(MENU_Scale(MENU_THEME_CHECK_SIZE), (INT)Menu->cxTextAlign) + 2 * MENU_ThemeCheckMargin();
}

static INT FASTCALL MENU_ThemeCheckLeft(VOID)
{
    const LNTMENUMETRICS *Metrics = MENU_LntMetrics();

    return Metrics ? MENU_Scale(Metrics->iItemPadding) : 0;
}

static INT FASTCALL MENU_ThemeGutter(PMENU Menu)
{
    const LNTMENUMETRICS *Metrics = MENU_LntMetrics();

    if (((Menu->fFlags & MNS_STYLE_MASK) & MNS_NOCHECK) && !Menu->cxTextAlign)
        return Metrics ? MENU_Scale(Metrics->iItemPadding) : 0;
    if (Metrics)
        return MENU_ThemeCheckLeft() + MENU_ThemeCheckWidth(Menu) + MENU_Scale(Metrics->iIconGap);
    return MENU_ThemeCheckWidth(Menu) + MENU_Scale(MENU_THEME_CHECKBG_RIGHT);
}

static INT FASTCALL MENU_ThemeTextLeft(VOID)
{
    return MENU_LntMetrics() ? 0 : MENU_Scale(MENU_THEME_TEXT_LEFT);
}

static INT FASTCALL MENU_PopupPadX(VOID)
{
    const LNTMENUMETRICS *Metrics = MENU_LntMetrics();

    return Metrics ? max(0, MENU_Scale(Metrics->iPadding) - UserGetSystemMetrics(SM_CXDLGFRAME)) : 0;
}

static INT FASTCALL MENU_PopupPadY(VOID)
{
    const LNTMENUMETRICS *Metrics = MENU_LntMetrics();

    return Metrics ? max(0, MENU_Scale(Metrics->iPadding) - UserGetSystemMetrics(SM_CYDLGFRAME)) : 0;
}

/***********************************************************************
 *           MenuDrawBitmapItem
 *
 * Draw a bitmap item.
 */
static void FASTCALL MENU_DrawBitmapItem(HDC hdc, PITEM lpitem, const RECT *rect,
                    PMENU Menu, PWND WndOwner, UINT odaction, BOOL MenuBar)
{
    BITMAP bm;
    DWORD rop;
    HDC hdcMem;
    HBITMAP bmp;
    int w = rect->right - rect->left;
    int h = rect->bottom - rect->top;
    int bmp_xoffset = 0;
    int left, top;
    BOOL flat_menu;
    BOOL themed;
    HBITMAP hbmToDraw = lpitem->hbmp;
    bmp = hbmToDraw;

    UserSystemParametersInfo(SPI_GETFLATMENU, 0, &flat_menu, 0);
    themed = MENU_Themed(Menu);

    /* Check if there is a magic menu item associated with this item */
    if (IS_MAGIC_BITMAP(hbmToDraw))
    {
        UINT flags = 0;
        RECT r;

      r = *rect;
      switch ((INT_PTR)hbmToDraw)
      {
        case (INT_PTR)HBMMENU_SYSTEM:
            if (lpitem->dwItemData)
            {
                if (ValidateHwndNoErr((HWND)lpitem->dwItemData))
                {
                   ERR("Get Item Data from this Window!!!\n");
                }

                ERR("Draw Bitmap\n");
                bmp = (HBITMAP)lpitem->dwItemData;
                if (!GreGetObject( bmp, sizeof(bm), &bm )) return;
            }
            else
            {
                PCURICON_OBJECT pIcon = NULL;
                //if (!BmpSysMenu) BmpSysMenu = LoadBitmapW(0, MAKEINTRESOURCEW(OBM_CLOSE));
                //bmp = BmpSysMenu;
                //if (! GreGetObject(bmp, sizeof(bm), &bm)) return;
                /* only use right half of the bitmap */
                //bmp_xoffset = bm.bmWidth / 2;
                //bm.bmWidth -= bmp_xoffset;
                if (WndOwner)
                {
                    pIcon = NC_IconForWindow(WndOwner);
                    // FIXME: NC_IconForWindow should reference it for us */
                    if (pIcon) UserReferenceObject(pIcon);
                }
                ERR("Draw ICON\n");
                if (pIcon)
                {
                   LONG cx = UserGetSystemMetrics(SM_CXSMICON);
                   LONG cy = UserGetSystemMetrics(SM_CYSMICON);
                   LONG x = rect->left - cx/2 + 1 + (rect->bottom - rect->top)/2; // this is really what Window does
                   LONG y = (rect->top + rect->bottom)/2 - cy/2; // center
                   UserDrawIconEx(hdc, x, y, pIcon, cx, cy, 0, NULL, DI_NORMAL);
                   UserDereferenceObject(pIcon);
                 }
                 return;
            }
            goto got_bitmap;
        case (INT_PTR)HBMMENU_MBAR_RESTORE:
            flags = DFCS_CAPTIONRESTORE;
            break;
        case (INT_PTR)HBMMENU_MBAR_MINIMIZE:
            r.right += 1;
            flags = DFCS_CAPTIONMIN;
            break;
        case (INT_PTR)HBMMENU_MBAR_MINIMIZE_D:
            r.right += 1;
            flags = DFCS_CAPTIONMIN | DFCS_INACTIVE;
            break;
        case (INT_PTR)HBMMENU_MBAR_CLOSE:
            flags = DFCS_CAPTIONCLOSE;
            break;
        case (INT_PTR)HBMMENU_MBAR_CLOSE_D:
            flags = DFCS_CAPTIONCLOSE | DFCS_INACTIVE;
            break;
        case (INT_PTR)HBMMENU_CALLBACK:
            {
                DRAWITEMSTRUCT drawItem;
                POINT origorg;
                drawItem.CtlType = ODT_MENU;
                drawItem.CtlID = 0;
                drawItem.itemID = lpitem->wID;
                drawItem.itemAction = odaction;
                drawItem.itemState = (lpitem->fState & MF_CHECKED)?ODS_CHECKED:0;
                drawItem.itemState |= (lpitem->fState & MF_DEFAULT)?ODS_DEFAULT:0;
                drawItem.itemState |= (lpitem->fState & MF_DISABLED)?ODS_DISABLED:0;
                drawItem.itemState |= (lpitem->fState & MF_GRAYED)?ODS_GRAYED|ODS_DISABLED:0;
                drawItem.itemState |= (lpitem->fState & MF_HILITE)?ODS_SELECTED:0;
                drawItem.itemState |= (!(Menu->fFlags & MNF_UNDERLINE))?ODS_NOACCEL:0;
                drawItem.itemState |= (Menu->fFlags & MNF_INACTIVE)?ODS_INACTIVE:0;
                drawItem.hwndItem = (HWND)UserHMGetHandle(Menu);
                drawItem.hDC = hdc;
                drawItem.rcItem = *rect;
                drawItem.itemData = lpitem->dwItemData;
                /* some applications make this assumption on the DC's origin */
                RECTL_vOffsetRect(&drawItem.rcItem, -(LONG)lpitem->xItem, -(LONG)lpitem->yItem);
                if (UserDpiIsVirtualWindow(WndOwner))
                {
                    PWND DcWindow = ValidateHwndNoErr(Menu->hWnd);
                    INT Level = UserDpiBeginLogicalDrawing(DcWindow, hdc);
                    BOOL LogicalDevice = UserDpiIsVirtualWindow(DcWindow);

                    UserDpiRectToLogical(&drawItem.rcItem);
                    GreSetViewportOrgEx(hdc, LogicalDevice ? UserDpiToLogical(lpitem->xItem) : (INT)lpitem->xItem,
                                        LogicalDevice ? UserDpiToLogical(lpitem->yItem) : (INT)lpitem->yItem, &origorg);
                    co_IntSendMessage(UserHMGetHandle(WndOwner), WM_DRAWITEM, 0, (LPARAM)&drawItem);
                    GreSetViewportOrgEx(hdc, origorg.x, origorg.y, NULL);
                    UserDpiEndDrawing(hdc, Level);
                    return;
                }
                GreSetViewportOrgEx( hdc, lpitem->xItem, lpitem->yItem, &origorg);
                co_IntSendMessage( UserHMGetHandle(WndOwner), WM_DRAWITEM, 0, (LPARAM)&drawItem);
                GreSetViewportOrgEx( hdc, origorg.x, origorg.y, NULL);
                return;
            }
            break;

          case (INT_PTR) HBMMENU_POPUP_CLOSE:
          case (INT_PTR) HBMMENU_POPUP_RESTORE:
          case (INT_PTR) HBMMENU_POPUP_MAXIMIZE:
          case (INT_PTR) HBMMENU_POPUP_MINIMIZE:
            MENU_DrawPopupGlyph(hdc, &r, (INT_PTR)hbmToDraw, lpitem->fState & MF_GRAYED, lpitem->fState & MF_HILITE,
                                themed);
            return;
      }
      RECTL_vInflateRect(&r, -1, -1);
      if (lpitem->fState & MF_HILITE) flags |= DFCS_PUSHED;
      DrawFrameControl(hdc, &r, DFC_CAPTION, flags);
      return;
    }

    if (!bmp || !GreGetObject( bmp, sizeof(bm), &bm )) return;

 got_bitmap:
    hdcMem = NtGdiCreateCompatibleDC( hdc );
    NtGdiSelectBitmap( hdcMem, bmp );
    /* handle fontsize > bitmap_height */
    top = (h>bm.bmHeight) ? rect->top+(h-bm.bmHeight)/2 : rect->top;
    left=rect->left;
    if (bm.bmBitsPixel == 32 && bm.bmBits)
    {
        BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        INT cx = min(w, bm.bmWidth - bmp_xoffset);
        INT cy = min(h, bm.bmHeight);

        NtGdiAlphaBlend(hdc, left, top, cx, cy, hdcMem, bmp_xoffset, 0, cx, cy, bf, NULL);
        IntGdiDeleteDC( hdcMem, FALSE );
        return;
    }
    rop=((lpitem->fState & MF_HILITE) && !IS_MAGIC_BITMAP(hbmToDraw) && !themed) ? NOTSRCCOPY : SRCCOPY;
    if ((lpitem->fState & MF_HILITE) && lpitem->hbmp && !themed)
        IntGdiSetBkColor(hdc, IntGetSysColor(COLOR_HIGHLIGHT));
    if (MenuBar &&
        !flat_menu &&
        (lpitem->fState & (MF_HILITE | MF_GRAYED)) == MF_HILITE)
    {
        ++left;
        ++top;
    }
    NtGdiBitBlt( hdc, left, top, w, h, hdcMem, bmp_xoffset, 0, rop , CLR_INVALID, 0);
    IntGdiDeleteDC( hdcMem, FALSE );
}

LONG
IntGetDialogBaseUnits(VOID)
{
    static DWORD units;

    if (!units)
    {
        HDC hdc;
        SIZE size;

        if ((hdc = UserGetDCEx(NULL, NULL, DCX_CACHE)))
        {
            size.cx = IntGetCharDimensions( hdc, NULL, (PDWORD)&size.cy );
            if (size.cx) units = MAKELONG( size.cx, size.cy );
            UserReleaseDC( 0, hdc, FALSE);
        }
    }
    return units;
}


/***********************************************************************
 *           MenuCalcItemSize
 *
 * Calculate the size of the menu item and store it in lpitem->rect.
 */
static BOOL FASTCALL MENU_CalcItemSize( HDC hdc, PMENU Menu, UINT Index, PWND pwndOwner,
                 INT orgX, INT orgY, BOOL menuBar, BOOL textandbmp)
{
    WCHAR *p;
    UINT check_bitmap_width = UserGetSystemMetrics( SM_CXMENUCHECK );
    UINT arrow_bitmap_width;
    LONG BorderX = IS_CLASSIC_MODE() ? max(1L, UserGetSystemMetrics(SM_CXBORDER)) : 1;
    RECT Rect;
    INT itemheight = 0;
    PITEM lpitem = MENU_ItemAt(Menu, Index);

    if (!lpitem)
        return FALSE;

    TRACE("dc=%x owner=%x (%d,%d)\n", hdc, pwndOwner, orgX, orgY);

    arrow_bitmap_width = max((UINT)gpsi->oembmi[OBI_MNARROW].cx, check_bitmap_width);

    MenuCharSize.cx = IntGetCharDimensions( hdc, NULL, (PDWORD)&MenuCharSize.cy );

    RECTL_vSetRect( &Rect, orgX, orgY, orgX, orgY );

    if (lpitem->fType & MF_OWNERDRAW)
    {
        MEASUREITEMSTRUCT mis;
        mis.CtlType    = ODT_MENU;
        mis.CtlID      = 0;
        mis.itemID     = lpitem->wID;
        mis.itemData   = lpitem->dwItemData;
        mis.itemHeight = HIWORD( IntGetDialogBaseUnits());
        mis.itemWidth  = 0;
        if (UserDpiIsVirtualWindow(pwndOwner))
            mis.itemHeight = UserDpiToLogical(mis.itemHeight);
        co_IntSendMessage( UserHMGetHandle(pwndOwner), WM_MEASUREITEM, 0, (LPARAM)&mis );
        lpitem = MENU_ItemAt(Menu, Index);
        if (!lpitem)
            return FALSE;
        if (UserDpiIsVirtualWindow(pwndOwner))
        {
            mis.itemWidth = UserDpiToPhysical(mis.itemWidth);
            mis.itemHeight = UserDpiToPhysical(mis.itemHeight);
        }
        /* Tests reveal that Windows ( Win95 thru WinXP) adds twice the average
         * width of a menufont character to the width of an owner-drawn menu. 
         */
        Rect.right += mis.itemWidth + 2 * MenuCharSize.cx;
        if (menuBar) {
            /* under at least win95 you seem to be given a standard
               height for the menu and the height value is ignored */
            Rect.bottom += UserGetSystemMetrics(SM_CYMENUSIZE);
        } else
            Rect.bottom += mis.itemHeight;
        // Or this,
        //lpitem->cxBmp = mis.itemWidth;
        //lpitem->cyBmp = mis.itemHeight;
        TRACE("MF_OWNERDRAW Height %d Width %d\n",mis.itemHeight,mis.itemWidth);
        TRACE("MF_OWNERDRAW id=%04lx size=%dx%d cx %d cy %d\n",
                lpitem->wID, Rect.right-Rect.left,
                 Rect.bottom-Rect.top, MenuCharSize.cx, MenuCharSize.cy);

        lpitem->xItem = Rect.left;
        lpitem->yItem = Rect.top;
        lpitem->cxItem = Rect.right;
        lpitem->cyItem = Rect.bottom;

        return TRUE;
    }

    lpitem->xItem  = orgX;
    lpitem->yItem  = orgY; 
    lpitem->cxItem = orgX;
    lpitem->cyItem = orgY;

    if (!menuBar && MENU_Themed(Menu))
    {
        const LNTMENUMETRICS *Metrics = MENU_LntMetrics();
        INT gutter = MENU_ThemeGutter(Menu);

        if (lpitem->fType & MF_SEPARATOR)
        {
            lpitem->cxItem += gutter;
            lpitem->cyItem += Metrics ? MENU_Scale(Metrics->iSeparatorHeight) :
                                        MENU_Scale(MENU_THEME_SEPARATOR_HEIGHT + 2 * MENU_THEME_ITEM_MARGIN);
            return TRUE;
        }

        itemheight = MENU_Scale(MENU_THEME_CHECK_SIZE);
        if (lpitem->hbmp)
        {
            SIZE size;

            MENU_GetBitmapItemSize(lpitem, &size, pwndOwner);
            lpitem = MENU_ItemAt(Menu, Index);
            if (!lpitem)
                return FALSE;
            lpitem->cxBmp = size.cx;
            lpitem->cyBmp = size.cy;
            itemheight = max(itemheight, size.cy);
        }
        itemheight += 2 * MENU_ThemeCheckMargin();
        if (Metrics)
            itemheight = max(itemheight, MENU_Scale(Metrics->iItemHeight));
        lpitem->cxItem += gutter + MENU_ThemeTextLeft();
        lpitem->dxTab = 0;
        if (!(lpitem->fType & MF_SYSMENU) && lpitem->Xlpstr)
        {
            HFONT hfontOld = NULL;
            RECT rc = { 0, 0, 0, 0 };
            LONG txtheight;

            if (lpitem->fState & MFS_DEFAULT)
                hfontOld = NtGdiSelectFont(hdc, ghMenuFontBold);
            p = wcschr(lpitem->Xlpstr, L'\t');
            txtheight = DrawTextW(hdc, lpitem->Xlpstr, p ? (INT)(p - lpitem->Xlpstr) : -1, &rc,
                                  DT_SINGLELINE | DT_CALCRECT);
            lpitem->cxItem += rc.right - rc.left + MENU_Scale(MENU_THEME_TEXT_RIGHT);
            lpitem->dxTab = lpitem->cxItem;
            if (p)
            {
                RECT tmprc = { 0, 0, 0, 0 };

                txtheight = max(txtheight, DrawTextW(hdc, p + 1, -1, &tmprc, DT_SINGLELINE | DT_CALCRECT));
                lpitem->cxItem += tmprc.right - tmprc.left + MENU_Scale(MENU_THEME_TEXT_RIGHT);
            }
            itemheight = max(itemheight, txtheight + (Metrics ? 0 : 2 * MENU_Scale(MENU_THEME_ITEM_MARGIN)));
            if (hfontOld)
                NtGdiSelectFont(hdc, hfontOld);
        }
        else
        {
            lpitem->cxItem += MENU_Scale(MENU_THEME_TEXT_RIGHT);
        }
        lpitem->cyItem += itemheight;
        return TRUE;
    }

    if (lpitem->fType & MF_SEPARATOR)
    {
        lpitem->cyItem += UserGetSystemMetrics( SM_CYMENUSIZE)/2;//SEPARATOR_HEIGHT;
        if( !menuBar)
            lpitem->cxItem += arrow_bitmap_width + MenuCharSize.cx;
        return TRUE;
    }

    lpitem->dxTab = 0;

    if (lpitem->hbmp)
    {
        SIZE size;

        if (!menuBar) {
            MENU_GetBitmapItemSize(lpitem, &size, pwndOwner );
            lpitem = MENU_ItemAt(Menu, Index);
            if (!lpitem)
                return FALSE;
            /* Keep the size of the bitmap in callback mode to be able
             * to draw it correctly */
            lpitem->cxBmp = size.cx;
            lpitem->cyBmp = size.cy;
            Menu->cxTextAlign = max(Menu->cxTextAlign, size.cx);
            lpitem->cxItem += size.cx + 2 * BorderX;
            itemheight = size.cy + 2 * BorderX;

            if( !((Menu->fFlags & MNS_STYLE_MASK) & MNS_NOCHECK))
                lpitem->cxItem += 2 * check_bitmap_width;
            lpitem->cxItem += 4 * BorderX + MenuCharSize.cx;
            lpitem->dxTab = lpitem->cxItem;
            lpitem->cxItem += arrow_bitmap_width;
        } else /* hbmpItem & MenuBar */ {
            MENU_GetBitmapItemSize(lpitem, &size, pwndOwner );
            lpitem = MENU_ItemAt(Menu, Index);
            if (!lpitem)
                return FALSE;
            lpitem->cxItem  += size.cx;
            if( lpitem->Xlpstr) lpitem->cxItem  += 2 * BorderX;
            itemheight = size.cy;

            /* Special case: Minimize button doesn't have a space behind it. */
            if (lpitem->hbmp == (HBITMAP)HBMMENU_MBAR_MINIMIZE ||
                lpitem->hbmp == (HBITMAP)HBMMENU_MBAR_MINIMIZE_D)
            lpitem->cxItem -= BorderX;
        }
    }
    else if (!menuBar) {
        if( !((Menu->fFlags & MNS_STYLE_MASK) & MNS_NOCHECK))
             lpitem->cxItem += check_bitmap_width;
        lpitem->cxItem += 4 * BorderX + MenuCharSize.cx;
        lpitem->dxTab = lpitem->cxItem;
        lpitem->cxItem += arrow_bitmap_width;
    }

    /* it must be a text item - unless it's the system menu */
    if (!(lpitem->fType & MF_SYSMENU) && lpitem->Xlpstr) {
        HFONT hfontOld = NULL;
        RECT rc;// = lpitem->Rect;
        LONG txtheight, txtwidth;

        rc.left   = lpitem->xItem;
        rc.top    = lpitem->yItem; 
        rc.right  = lpitem->cxItem; // Do this for now......
        rc.bottom = lpitem->cyItem;

        if ( lpitem->fState & MFS_DEFAULT ) {
            hfontOld = NtGdiSelectFont( hdc, ghMenuFontBold );
        }
        if (menuBar) {
            txtheight = DrawTextW( hdc, lpitem->Xlpstr, -1, &rc, DT_SINGLELINE|DT_CALCRECT); 

            lpitem->cxItem  += rc.right - rc.left;
            itemheight = max( max( itemheight, txtheight), UserGetSystemMetrics( SM_CYMENU) - 1);

            lpitem->cxItem += MENU_Themed(Menu) ? 2 * MENU_Scale(MENU_THEME_BARITEM_MARGIN) : 2 * MenuCharSize.cx;
        } else {
            if ((p = wcschr( lpitem->Xlpstr, '\t' )) != NULL) {
                RECT tmprc = rc;
                LONG tmpheight;
                int n = (int)( p - lpitem->Xlpstr);
                /* Item contains a tab (only meaningful in popup menus) */
                /* get text size before the tab */
                txtheight = DrawTextW( hdc, lpitem->Xlpstr, n, &rc,
                        DT_SINGLELINE|DT_CALCRECT);
                txtwidth = rc.right - rc.left;
                p += 1; /* advance past the Tab */
                /* get text size after the tab */
                tmpheight = DrawTextW( hdc, p, -1, &tmprc,
                        DT_SINGLELINE|DT_CALCRECT);
                lpitem->dxTab += txtwidth;
                txtheight = max( txtheight, tmpheight);
                txtwidth += MenuCharSize.cx + /* space for the tab */
                    tmprc.right - tmprc.left; /* space for the short cut */
            } else {
                txtheight = DrawTextW( hdc, lpitem->Xlpstr, -1, &rc,
                        DT_SINGLELINE|DT_CALCRECT);
                txtwidth = rc.right - rc.left;
                lpitem->dxTab += txtwidth;
            }
            lpitem->cxItem  += 2 + txtwidth;
            itemheight = max( itemheight,
				    max( txtheight + 2, MenuCharSize.cy + 4));
        }
        if (hfontOld)
        {
           NtGdiSelectFont (hdc, hfontOld);
        }
    } else if( menuBar) {
        itemheight = max( itemheight, UserGetSystemMetrics(SM_CYMENU)-1);
    }
    lpitem->cyItem += itemheight;
    TRACE("(%ld,%ld)-(%ld,%ld)\n", lpitem->xItem, lpitem->yItem, lpitem->cxItem, lpitem->cyItem);
    return TRUE;
}

/***********************************************************************
 *           MENU_GetMaxPopupHeight
 */
static UINT
MENU_GetMaxPopupHeight(PMENU lppop)
{
    if (lppop->cyMax)
    {
       //ERR("MGMaxPH cyMax %d\n",lppop->cyMax);
       return lppop->cyMax;
    }
    return UserGetSystemMetrics(SM_CYSCREEN) - 2 * UserGetSystemMetrics(SM_CYDLGFRAME);
}

/***********************************************************************
 *           MenuPopupMenuCalcSize
 *
 * Calculate the size of a popup menu.
 */
static void FASTCALL MENU_PopupMenuCalcSize(PMENU Menu, PWND WndOwner)
{
    PITEM lpitem;
    HDC hdc;
    int start, i;
    int orgX, orgY, maxX, maxTab, maxTabWidth, maxHeight;
    BOOL textandbmp = FALSE;
    BOOL themed;
    USER_REFERENCE_ENTRY MenuRef, OwnerRef;

    Menu->cxMenu = Menu->cyMenu = 0;
    if (Menu->cItems == 0) return;

    UserRefObjectCo(Menu, &MenuRef);
    UserRefObjectCo(WndOwner, &OwnerRef);
    hdc = UserGetDCEx(NULL, NULL, DCX_CACHE);

    NtGdiSelectFont( hdc, ghMenuFont );

    start = 0;
    maxX = 0;

    Menu->cxTextAlign = 0;
    themed = MENU_Themed(Menu);
    if (themed)
    {
        for (i = 0; i < Menu->cItems; i++)
        {
            SIZE size;

            if (!Menu->rgItems[i].hbmp)
                continue;
            MENU_GetBitmapItemSize(&Menu->rgItems[i], &size, WndOwner);
            Menu->cxTextAlign = max(Menu->cxTextAlign, size.cx);
        }
    }

    if (themed)
        maxX = MENU_PopupPadX();

    while (start < Menu->cItems)
    {
      lpitem = &Menu->rgItems[start];
      orgX = maxX;
      if( lpitem->fType & (MF_MENUBREAK | MF_MENUBARBREAK))
          orgX += MENU_COL_SPACE;
      orgY = themed ? MENU_PopupPadY() : 0;

      maxTab = maxTabWidth = 0;
      /* Parse items until column break or end of menu */
      for (i = start; i < Menu->cItems; i++)
      {
          lpitem = &Menu->rgItems[i];
          if (i != start &&
               (lpitem->fType & (MF_MENUBREAK | MF_MENUBARBREAK))) break;

          if (!MENU_CalcItemSize(hdc, Menu, i, WndOwner, orgX, orgY, FALSE, textandbmp))
              goto done;
          lpitem = &Menu->rgItems[i];
          maxX = max(maxX, lpitem->cxItem);
          orgY = lpitem->cyItem;
          if (IS_STRING_ITEM(lpitem->fType) && lpitem->dxTab )
          {
              maxTab = max( maxTab, lpitem->dxTab );
              maxTabWidth = max(maxTabWidth, lpitem->cxItem - lpitem->dxTab);
          }
          if( lpitem->Xlpstr && lpitem->hbmp) textandbmp = TRUE;
      }

        /* Finish the column (set all items to the largest width found) */
      maxX = max( maxX, maxTab + maxTabWidth );
      if (themed && MENU_LntMetrics())
          maxX = max(maxX, orgX + MENU_Scale(MENU_LntMetrics()->iMinWidth));
      for (lpitem = &Menu->rgItems[start]; start < i && start < Menu->cItems; start++, lpitem++)
      {
          lpitem->cxItem = maxX;
           if (IS_STRING_ITEM(lpitem->fType) && lpitem->dxTab)
               lpitem->dxTab = maxTab;
      }
      Menu->cyMenu = max(Menu->cyMenu, orgY + (themed ? MENU_PopupPadY() : 0));
    }

    Menu->cxMenu  = maxX + (themed ? MENU_PopupPadX() : 0);
    /* if none of the items have both text and bitmap then
     * the text and bitmaps are all aligned on the left. If there is at
     * least one item with both text and bitmap then bitmaps are
     * on the left and texts left aligned with the right hand side
     * of the bitmaps */
    if( !textandbmp && !themed) Menu->cxTextAlign = 0;

    /* Adjust popup height if it exceeds maximum */
    maxHeight = MENU_GetMaxPopupHeight(Menu);
    Menu->iMaxTop = Menu->cyMenu;
    if (Menu->cyMenu > maxHeight)
    {
       INT cyArrows = 2 * MENU_GetScrollArrowHeight();
       INT cyVisible = 0;

       for (i = 0; !Menu->cyMax && i < Menu->cItems; i++)
       {
           if (Menu->rgItems[i].cyItem <= maxHeight - cyArrows)
               cyVisible = max(cyVisible, (INT)Menu->rgItems[i].cyItem);
       }
       Menu->cyMenu = cyVisible ? cyVisible + cyArrows : maxHeight;
       Menu->dwArrowsOn = 1;
       ASSERT(Menu->cyMenu <= maxHeight);
    }
    else
    {   
       Menu->dwArrowsOn = 0;
    }
done:
    UserReleaseDC( 0, hdc, FALSE );
    UserDerefObjectCo(WndOwner);
    IntDerefMenuObjectCo(Menu);
}

/***********************************************************************
 *           MENU_MenuBarCalcSize
 *
 * FIXME: Word 6 implements its own MDI and its own 'close window' bitmap
 * height is off by 1 pixel which causes lengthy window relocations when
 * active document window is maximized/restored.
 *
 * Calculate the size of the menu bar.
 */
static void MENU_MenuBarCalcSize( HDC hdc, LPRECT lprect, PMENU lppop, PWND pwndOwner )
{
    ITEM *lpitem;
    UINT start, i, helpPos;
    int orgX, orgY, maxY;
    USER_REFERENCE_ENTRY MenuRef, OwnerRef;

    if ((lprect == NULL) || (lppop == NULL)) return;
    if (lppop->cItems == 0) return;
    //TRACE("lprect %p %s\n", lprect, wine_dbgstr_rect( lprect));
    UserRefObjectCo(lppop, &MenuRef);
    UserRefObjectCo(pwndOwner, &OwnerRef);
    lppop->cxMenu  = lprect->right - lprect->left;
    lppop->cyMenu = 0;
    maxY = lprect->top;
    start = 0;
    helpPos = ~0U;
    lppop->cxTextAlign = 0;
    while (start < lppop->cItems)
    {
	orgX = lprect->left;
	orgY = maxY;

	  /* Parse items until line break or end of menu */
	for (i = start; i < lppop->cItems; i++)
	{
	    lpitem = &lppop->rgItems[i];
	    if ((helpPos == ~0U) && (lpitem->fType & MF_RIGHTJUSTIFY)) helpPos = i;
	    if ((i != start) &&
		(lpitem->fType & (MF_MENUBREAK | MF_MENUBARBREAK))) break;

	    TRACE("calling MENU_CalcItemSize org=(%d, %d)\n", orgX, orgY );
	    //debug_print_menuitem ("  item: ", lpitem, "");
	    //MENU_CalcItemSize( hdc, lpitem, pwndOwner, orgX, orgY, TRUE, lppop );
            if (!MENU_CalcItemSize(hdc, lppop, i, pwndOwner, orgX, orgY, TRUE, FALSE))
                goto done;
            lpitem = &lppop->rgItems[i];

	    if (lpitem->cxItem > lprect->right)
	    {
		if (i != start) break;
		else lpitem->cxItem = lprect->right;
	    }
	    maxY = max( maxY, lpitem->cyItem );
	    orgX = lpitem->cxItem;
	}

	  /* Finish the line (set all items to the largest height found) */

/* FIXME: Is this really needed? */ /*NO! it is not needed, why make the
   HBMMENU_MBAR_CLOSE, MINIMIZE & RESTORE, look the same size as the menu bar! */
#if 0
	while (start < i) lppop->rgItems[start++].cyItem = maxY;
#endif
	start = i; /* This works! */
    }

    lprect->bottom = maxY + 1;
    lppop->cyMenu = lprect->bottom - lprect->top;

    /* Flush right all items between the MF_RIGHTJUSTIFY and */
    /* the last item (if several lines, only move the last line) */
    if (helpPos == ~0U) goto done;
    if (lppop->cItems == 0) goto done;
    lpitem = &lppop->rgItems[lppop->cItems-1];
    orgY = lpitem->yItem;
    orgX = lprect->right;
    for (i = lppop->cItems; i > helpPos; i--, lpitem--) {
        if (lpitem->yItem != orgY) break;	/* Other line */
        if (lpitem->cxItem >= orgX) break;	/* Too far right already */
        lpitem->xItem += orgX - lpitem->cxItem;
        lpitem->cxItem = orgX;
        orgX = lpitem->xItem;
    }
done:
    UserDerefObjectCo(pwndOwner);
    IntDerefMenuObjectCo(lppop);
}

/***********************************************************************
 *           MENU_DrawScrollArrows
 *
 * Draw scroll arrows.
 */
static void MENU_DrawScrollArrows(PMENU lppop, HDC hdc)
{
    UINT arrow_bitmap_height;
    RECT rect;
    UINT Flags = 0;

    arrow_bitmap_height = MENU_GetScrollArrowHeight();

    rect.left = 0;
    rect.top = 0;
    rect.right = lppop->cxMenu;
    rect.bottom = arrow_bitmap_height;
    FillRect(hdc, &rect, IntGetSysColorBrush(COLOR_MENU));
    UITOOLS95_DrawFrameMenu(hdc, &rect, (lppop->iTop ? 0 : DFCS_INACTIVE) | DFCS_MENUARROWUP);

    rect.top = lppop->cyMenu - arrow_bitmap_height;
    rect.bottom = lppop->cyMenu;
    FillRect(hdc, &rect, IntGetSysColorBrush(COLOR_MENU));
    if (!(lppop->iTop < lppop->iMaxTop - (lppop->cyMenu - 2 * (INT)arrow_bitmap_height)))
       Flags = DFCS_INACTIVE;
    UITOOLS95_DrawFrameMenu(hdc, &rect, Flags | DFCS_MENUARROWDOWN);
}

#define MENU_BOX_HOT (0)
#define MENU_BOX_DISABLEDHOT (1)
#define MENU_BOX_PUSHED (2)

static const struct
{
    COLORREF Border;
    BYTE BorderAlpha;
    COLORREF Fill;
    BYTE FillAlpha;
} MENU_ThemeBoxArt[] =
{
    { RGB(0x00, 0x36, 0x6D), 0x80, RGB(0x00, 0x11, 0x21), 0x21 },
    { RGB(0x36, 0x36, 0x36), 0x80, RGB(0x10, 0x10, 0x10), 0x21 },
    { RGB(0x00, 0x41, 0x82), 0x99, RGB(0x00, 0x20, 0x40), 0x40 },
};

static COLORREF FASTCALL MENU_MixColor(COLORREF From, COLORREF To, INT Weight)
{
    return RGB(GetRValue(From) + ((INT)GetRValue(To) - (INT)GetRValue(From)) * Weight / 255,
               GetGValue(From) + ((INT)GetGValue(To) - (INT)GetGValue(From)) * Weight / 255,
               GetBValue(From) + ((INT)GetBValue(To) - (INT)GetBValue(From)) * Weight / 255);
}

static COLORREF FASTCALL MENU_BlendColor(COLORREF Back, COLORREF Art, BYTE Alpha)
{
    return RGB(min(255, GetRValue(Art) + (GetRValue(Back) * (255 - Alpha) + 127) / 255),
               min(255, GetGValue(Art) + (GetGValue(Back) * (255 - Alpha) + 127) / 255),
               min(255, GetBValue(Art) + (GetBValue(Back) * (255 - Alpha) + 127) / 255));
}

static VOID FASTCALL MENU_FillColor(HDC hdc, const RECT *prc, COLORREF Color)
{
    IntSetDCBrushColor(hdc, Color);
    FillRect(hdc, prc, NtGdiGetStockObject(DC_BRUSH));
}

static VOID FASTCALL MENU_DrawBox(HDC hdc, const RECT *prc, COLORREF Border, COLORREF Fill)
{
    RECT rc = *prc;

    MENU_FillColor(hdc, &rc, Border);
    RECTL_vInflateRect(&rc, -1, -1);
    MENU_FillColor(hdc, &rc, Fill);
}

static VOID FASTCALL MENU_DrawThemeBox(HDC hdc, const RECT *prc, COLORREF Back, UINT Box)
{
    MENU_DrawBox(hdc, prc,
                 MENU_BlendColor(Back, MENU_ThemeBoxArt[Box].Border, MENU_ThemeBoxArt[Box].BorderAlpha),
                 MENU_BlendColor(Back, MENU_ThemeBoxArt[Box].Fill, MENU_ThemeBoxArt[Box].FillAlpha));
}

static VOID FASTCALL MENU_DrawThemedPopupItem(PMENU Menu, PWND WndOwner, HDC hdc, PITEM lpitem,
                                              const RECT *prcItem, UINT odaction)
{
    COLORREF back = IntGetSysColor(COLOR_MENU), key;
    BOOL glass = MENU_GlassKey(Menu, &key);
    COLORREF text = IntGetSysColor(COLOR_MENUTEXT);
    BOOL grayed = (lpitem->fState & MF_GRAYED) != 0;
    BOOL checked = (lpitem->fState & MF_CHECKED) != 0;
    BOOL noCheck = ((Menu->fFlags & MNS_STYLE_MASK) & MNS_NOCHECK) != 0;
    HBITMAP bm = checked ? lpitem->hbmpChecked : lpitem->hbmpUnchecked;
    BOOL drawBmp;
    const LNTMENUMETRICS *Metrics = MENU_LntMetrics();
    INT gutter = MENU_ThemeGutter(Menu);
    INT cyItem = prcItem->bottom - prcItem->top;
    INT margin = MENU_ThemeCheckMargin();
    INT checkH;
    RECT rc, rcCheck;

    if (glass)
    {
        back = key;
        MENU_FillColor(hdc, prcItem, key);
    }
    else
    {
        FillRect(hdc, prcItem, Menu->hbrBack ? Menu->hbrBack : IntGetSysColorBrush(COLOR_MENU));
    }
    if (gutter && !Metrics)
    {
        RECTL_vSetRect(&rc, prcItem->left + gutter - 1, prcItem->top, prcItem->left + gutter, prcItem->bottom);
        MENU_FillColor(hdc, &rc, MENU_MixColor(back, text, 27));
    }

    if ((lpitem->fType & MF_SEPARATOR) && Metrics)
    {
        INT y = prcItem->top + cyItem / 2;

        RECTL_vSetRect(&rc, prcItem->left - MENU_PopupPadX(), y, prcItem->right + MENU_PopupPadX(), y + 1);
        MENU_FillColor(hdc, &rc, MENU_MixColor(back, text, 0x14));
        return;
    }

    if (lpitem->fType & MF_SEPARATOR)
    {
        INT y = prcItem->top + MENU_Scale(MENU_THEME_ITEM_MARGIN) + MENU_Scale(2) +
                (cyItem - MENU_Scale(MENU_THEME_SEPARATOR_HEIGHT + 2 * MENU_THEME_ITEM_MARGIN)) / 2;

        RECTL_vSetRect(&rc, prcItem->left + gutter, y, prcItem->right, y + 1);
        MENU_FillColor(hdc, &rc, MENU_MixColor(back, text, 27));
        return;
    }

    if ((lpitem->fState & MF_HILITE) && Metrics)
    {
        INT Diameter = 2 * MENU_Scale(Metrics->iItemRadius);
        HGDIOBJ OldPen = NtGdiSelectPen(hdc, NtGdiGetStockObject(NULL_PEN));
        HGDIOBJ OldBrush = NtGdiSelectBrush(hdc, NtGdiGetStockObject(DC_BRUSH));

        IntSetDCBrushColor(hdc, MENU_MixColor(back, text, 0x0B));
        NtGdiRoundRect(hdc, prcItem->left, prcItem->top, prcItem->right + 1, prcItem->bottom + 1, Diameter, Diameter);
        NtGdiSelectBrush(hdc, OldBrush);
        NtGdiSelectPen(hdc, OldPen);
    }
    else if (lpitem->fState & MF_HILITE)
    {
        UINT box = grayed ? MENU_BOX_DISABLEDHOT : MENU_BOX_HOT;

        MENU_DrawThemeBox(hdc, prcItem, back, box);
        if (gutter)
        {
            RECTL_vSetRect(&rc, prcItem->left + gutter - 1, prcItem->top + 1, prcItem->left + gutter, prcItem->bottom - 1);
            MENU_FillColor(hdc, &rc, MENU_BlendColor(MENU_MixColor(back, text, 27), MENU_ThemeBoxArt[box].Fill,
                                                     MENU_ThemeBoxArt[box].FillAlpha));
        }
    }

    IntGdiSetBkMode(hdc, TRANSPARENT);

    checkH = MENU_Scale(MENU_THEME_CHECK_SIZE);
    if (lpitem->hbmp)
        checkH = max(checkH, (INT)lpitem->cyBmp);
    checkH += 2 * margin;
    RECTL_vSetRect(&rcCheck, prcItem->left + MENU_ThemeCheckLeft(), prcItem->top + (cyItem - checkH) / 2,
                   prcItem->left + MENU_ThemeCheckLeft() + MENU_ThemeCheckWidth(Menu),
                   prcItem->top + (cyItem - checkH) / 2 + checkH);
    drawBmp = lpitem->hbmp && !(checked && !noCheck && ((Menu->fFlags & MNS_STYLE_MASK) & MNS_CHECKORBMP));

    if (!noCheck && checked && !bm)
    {
        MENU_DrawBox(hdc, &rcCheck,
                     grayed ? MENU_MixColor(back, text, 24) : RGB(0x26, 0xA0, 0xDA),
                     MENU_BlendColor(back, grayed ? RGB(0x34, 0x34, 0x34) : RGB(0x09, 0x26, 0x34), 0x3D));
    }
    RECTL_vInflateRect(&rcCheck, -margin, -margin);

    if (!noCheck && bm)
    {
        HDC hdcMem = NtGdiCreateCompatibleDC(hdc);
        INT cx = UserGetSystemMetrics(SM_CXMENUCHECK);
        INT cy = UserGetSystemMetrics(SM_CYMENUCHECK);

        NtGdiSelectBitmap(hdcMem, bm);
        NtGdiBitBlt(hdc, rcCheck.left + (rcCheck.right - rcCheck.left - cx) / 2,
                    rcCheck.top + (rcCheck.bottom - rcCheck.top - cy) / 2,
                    cx, cy, hdcMem, 0, 0, SRCCOPY, CLR_INVALID, 0);
        IntGdiDeleteDC(hdcMem, FALSE);
    }
    else if (!noCheck && checked && !drawBmp)
    {
        INT size = MENU_Scale(MENU_THEME_CHECK_SIZE);

        RECTL_vSetRect(&rc, rcCheck.left + (rcCheck.right - rcCheck.left - size) / 2,
                       rcCheck.top + (rcCheck.bottom - rcCheck.top - size) / 2, 0, 0);
        rc.right = rc.left + size;
        rc.bottom = rc.top + size;
        IntGdiSetTextColor(hdc, MENU_MixColor(text, back, grayed ? 119 : 36));
        UITOOLS95_DrawFrameMenu(hdc, &rc, (lpitem->fType & MFT_RADIOCHECK) ? DFCS_MENUBULLET : DFCS_MENUCHECK);
    }

    if (drawBmp)
    {
        rc = rcCheck;
        rc.left += (rcCheck.right - rcCheck.left - (INT)lpitem->cxBmp) / 2;
        rc.right = rc.left + lpitem->cxBmp;
        MENU_DrawBitmapItem(hdc, lpitem, &rc, Menu, WndOwner, odaction, FALSE);
    }

    if (lpitem->spSubMenu && gspv.lntmenuarrow.iSize > 0)
    {
        INT size = gspv.lntmenuarrow.iSize;
        INT x = prcItem->right - MENU_Scale(Metrics ? Metrics->iItemPadding : MENU_THEME_SUBMENU_RIGHT) - size;
        HBITMAP hbmArrow = GreCreateBitmapEx(size, size, size * sizeof(ULONG), BMF_32BPP, BMF_TOPDOWN, size * size * sizeof(ULONG),
                                             grayed ? gspv.lntmenuarrow.ulDisabled : gspv.lntmenuarrow.ulNormal, 0);
        HDC hdcArrow = hbmArrow ? NtGdiCreateCompatibleDC(hdc) : NULL;

        ASSERT(size <= LNT_MENU_ARROW_MAX);
        if (hdcArrow)
        {
            BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };

            NtGdiSelectBitmap(hdcArrow, hbmArrow);
            NtGdiAlphaBlend(hdc, x, prcItem->top + (cyItem - size) / 2, size, size, hdcArrow, 0, 0, size, size, bf, NULL);
            IntGdiDeleteDC(hdcArrow, FALSE);
        }
        if (hbmArrow)
            GreDeleteObject(hbmArrow);
    }
    else if (lpitem->spSubMenu)
    {
        INT half = MENU_Scale(3);
        INT x = prcItem->right - MENU_Scale(MENU_THEME_SUBMENU_RIGHT + MENU_THEME_SUBMENU_SIZE) + half;
        INT y = prcItem->top + (cyItem - MENU_Scale(MENU_THEME_SUBMENU_SIZE)) / 2 + MENU_Scale(MENU_THEME_SUBMENU_SIZE) / 2;
        INT i;

        IntSetDCBrushColor(hdc, MENU_MixColor(text, back, grayed ? 119 : 43));
        for (i = 0; i <= half; i++)
        {
            RECTL_vSetRect(&rc, x + i, y - (half - i), x + i + 1, y + (half - i) + 1);
            FillRect(hdc, &rc, NtGdiGetStockObject(DC_BRUSH));
        }
    }

    if (lpitem->Xlpstr)
    {
        PWCHAR Text = lpitem->Xlpstr;
        HFONT hfontOld = NULL;
        UINT uFormat = DT_LEFT | DT_VCENTER | DT_SINGLELINE | MENU_PrefixFormat(Menu);
        INT i;

        for (i = 0; Text[i]; i++)
        {
            if (Text[i] == L'\t' || Text[i] == L'\b')
                break;
        }

        if (lpitem->fState & MFS_DEFAULT)
            hfontOld = NtGdiSelectFont(hdc, ghMenuFontBold);

        IntGdiSetTextColor(hdc, IntGetSysColor(grayed ? COLOR_GRAYTEXT : COLOR_MENUTEXT));
        rc = *prcItem;
        rc.left += gutter + MENU_ThemeTextLeft();
        if (!Metrics)
        {
            rc.top += MENU_Scale(MENU_THEME_ITEM_MARGIN);
            rc.bottom -= MENU_Scale(MENU_THEME_ITEM_MARGIN);
        }
        DrawTextW(hdc, Text, i, &rc, uFormat);

        if (Text[i])
        {
            if (Text[i] == L'\t')
            {
                rc.left = lpitem->dxTab;
            }
            else
            {
                rc.right = lpitem->dxTab;
                uFormat = DT_RIGHT | DT_VCENTER | DT_SINGLELINE | MENU_PrefixFormat(Menu);
            }
            DrawTextW(hdc, Text + i + 1, -1, &rc, uFormat);
        }

        if (hfontOld)
            NtGdiSelectFont(hdc, hfontOld);
    }
}

/***********************************************************************
 *           MenuDrawMenuItem
 *
 * Draw a single menu item.
 */
static void FASTCALL MENU_DrawItemCopy(PWND Wnd, PMENU Menu, UINT Index, PWND WndOwner, HDC hdc,
                 PITEM lpitem, UINT Height, BOOL menuBar, UINT odaction)
{
    RECT rect;
    PWCHAR Text;
    BOOL flat_menu = FALSE;
    BOOL themed;
    int bkgnd;
    UINT arrow_bitmap_width = 0;
    LONG BorderX = IS_CLASSIC_MODE() ? max(1L, UserGetSystemMetrics(SM_CXBORDER)) : 1;
    LONG BorderY = IS_CLASSIC_MODE() ? max(1L, UserGetSystemMetrics(SM_CYBORDER)) : 1;
    //RECT bmprc;

    if (!menuBar) {
        arrow_bitmap_width  = max((UINT)gpsi->oembmi[OBI_MNARROW].cx, UserGetSystemMetrics(SM_CXMENUCHECK));
    }

    if (lpitem->fType & MF_SYSMENU)
    {
        if (!(Wnd->style & WS_MINIMIZE))
        {
          NC_GetInsideRect(Wnd, &rect);
          UserDrawSysMenuButton(Wnd, hdc, &rect, lpitem->fState & (MF_HILITE | MF_MOUSESELECT));
	}
        return;
    }

    UserSystemParametersInfo (SPI_GETFLATMENU, 0, &flat_menu, 0);
    themed = MENU_Themed(Menu);
    bkgnd = (menuBar && flat_menu) ? COLOR_MENUBAR : COLOR_MENU;
  
    /* Setup colors */

    if (lpitem->fState & MF_HILITE)
    {
        if(menuBar && !flat_menu) {
            IntGdiSetTextColor(hdc, IntGetSysColor(COLOR_MENUTEXT));
            IntGdiSetBkColor(hdc, IntGetSysColor(COLOR_MENU));
        } else if (themed) {
            IntGdiSetTextColor(hdc, IntGetSysColor((lpitem->fState & MF_GRAYED) ? COLOR_GRAYTEXT : COLOR_MENUTEXT));
            IntGdiSetBkColor(hdc, IntGetSysColor(bkgnd));
        } else {
            if (lpitem->fState & MF_GRAYED)
                IntGdiSetTextColor(hdc, IntGetSysColor(COLOR_GRAYTEXT));
            else
                IntGdiSetTextColor(hdc, IntGetSysColor(COLOR_HIGHLIGHTTEXT));
            IntGdiSetBkColor(hdc, IntGetSysColor(COLOR_HIGHLIGHT));
        }
    }
    else
    {
        if (lpitem->fState & MF_GRAYED)
            IntGdiSetTextColor( hdc, IntGetSysColor( COLOR_GRAYTEXT ) );
        else
            IntGdiSetTextColor( hdc, IntGetSysColor( COLOR_MENUTEXT ) );
        IntGdiSetBkColor( hdc, IntGetSysColor( bkgnd ) );
    }

    //TRACE("rect=%s\n", wine_dbgstr_rect( &lpitem->Rect));
    //rect = lpitem->Rect;
    rect.left   = lpitem->xItem;
    rect.top    = lpitem->yItem; 
    rect.right  = lpitem->cxItem; // Do this for now......
    rect.bottom = lpitem->cyItem;

    MENU_AdjustMenuItemRect(Menu, &rect);

    if (lpitem->fType & MF_OWNERDRAW)
    {
        /*
        ** Experimentation under Windows reveals that an owner-drawn
        ** menu is given the rectangle which includes the space it requested
        ** in its response to WM_MEASUREITEM _plus_ width for a checkmark
        ** and a popup-menu arrow.  This is the value of lpitem->rect.
        ** Windows will leave all drawing to the application except for
        ** the popup-menu arrow.  Windows always draws that itself, after
        ** the menu owner has finished drawing.
        */
        DRAWITEMSTRUCT dis;
        COLORREF old_bk, old_text;

        dis.CtlType   = ODT_MENU;
        dis.CtlID     = 0;
        dis.itemID    = lpitem->wID;
        dis.itemData  = lpitem->dwItemData;
        dis.itemState = 0;
        if (lpitem->fState & MF_CHECKED)  dis.itemState |= ODS_CHECKED;
        if (lpitem->fState & MF_DEFAULT)  dis.itemState |= ODS_DEFAULT;
        if (lpitem->fState & MF_DISABLED) dis.itemState |= ODS_DISABLED;
        if (lpitem->fState & MF_GRAYED)   dis.itemState |= ODS_GRAYED | ODS_DISABLED;
        if (lpitem->fState & MF_HILITE)   dis.itemState |= ODS_SELECTED;
        if (!(Menu->fFlags & MNF_UNDERLINE)) dis.itemState |= ODS_NOACCEL;
        if (Menu->fFlags & MNF_INACTIVE) dis.itemState |= ODS_INACTIVE;
        dis.itemAction = odaction; /* ODA_DRAWENTIRE | ODA_SELECT | ODA_FOCUS; */
        dis.hwndItem   = (HWND) UserHMGetHandle(Menu);
        dis.hDC        = hdc;
        dis.rcItem     = rect;
        TRACE("Ownerdraw: owner=%p itemID=%d, itemState=%d, itemAction=%d, "
	        "hwndItem=%p, hdc=%p, rcItem={%ld,%ld,%ld,%ld}\n", Wnd,
	        dis.itemID, dis.itemState, dis.itemAction, dis.hwndItem,
	        dis.hDC, dis.rcItem.left, dis.rcItem.top, dis.rcItem.right,
	        dis.rcItem.bottom);
        TRACE("Ownerdraw: Width %d Height %d\n", dis.rcItem.right-dis.rcItem.left, dis.rcItem.bottom-dis.rcItem.top);
        old_bk = GreGetBkColor(hdc);
        old_text = GreGetTextColor(hdc);
        if (UserDpiIsVirtualWindow(WndOwner))
        {
            INT Level = UserDpiBeginLogicalDrawing(Wnd, hdc);

            UserDpiRectToLogical(&dis.rcItem);
            co_IntSendMessage(UserHMGetHandle(WndOwner), WM_DRAWITEM, 0, (LPARAM) &dis);
            UserDpiEndDrawing(hdc, Level);
        }
        else
        {
            co_IntSendMessage(UserHMGetHandle(WndOwner), WM_DRAWITEM, 0, (LPARAM) &dis);
        }
        IntGdiSetBkColor(hdc, old_bk);
        IntGdiSetTextColor(hdc, old_text);
        /* Draw the popup-menu arrow */
        if (!menuBar && lpitem->spSubMenu)
        {
            RECT rectTemp;
            RtlCopyMemory(&rectTemp, &rect, sizeof(RECT));
            rectTemp.left = rectTemp.right - UserGetSystemMetrics(SM_CXMENUCHECK);
            UITOOLS95_DrawFrameMenu(hdc, &rectTemp, DFCS_MENUARROW);
        }
        return;
    }

    if (menuBar && (lpitem->fType & MF_SEPARATOR)) return;

    if (!menuBar && themed)
    {
        MENU_DrawThemedPopupItem(Menu, WndOwner, hdc, lpitem, &rect, odaction);
        return;
    }

    if (lpitem->fState & MF_HILITE)
    {
        if (menuBar && themed)
        {
            FillRect(hdc, &rect, IntGetSysColorBrush(bkgnd));
            if (!(lpitem->fState & MF_GRAYED))
            {
                MENU_DrawThemeBox(hdc, &rect, IntGetSysColor(bkgnd),
                                  (lpitem->fState & MF_MOUSESELECT) ? MENU_BOX_PUSHED : MENU_BOX_HOT);
            }
        }
        else if (flat_menu)
        {
            HBRUSH hbrBorder = IntGetSysColorBrush(COLOR_HIGHLIGHT);
            HBRUSH hbrOld;
            RECT rcFill = rect;

            RECTL_vInflateRect(&rcFill, -BorderX, -BorderY);
            FillRect(hdc, &rcFill, IntGetSysColorBrush(COLOR_MENUHILIGHT));
            hbrOld = NtGdiSelectBrush(hdc, hbrBorder);
            NtGdiPatBlt(hdc, rect.left, rect.top, rect.right - rect.left, BorderY, PATCOPY);
            NtGdiPatBlt(hdc, rect.left, rect.bottom - BorderY, rect.right - rect.left, BorderY, PATCOPY);
            NtGdiPatBlt(hdc, rect.left, rect.top, BorderX, rect.bottom - rect.top, PATCOPY);
            NtGdiPatBlt(hdc, rect.right - BorderX, rect.top, BorderX, rect.bottom - rect.top, PATCOPY);
            NtGdiSelectBrush(hdc, hbrOld);
        }
        else
        {
            if (menuBar)
            {
                FillRect(hdc, &rect, IntGetSysColorBrush(COLOR_MENU));
                DrawEdge(hdc, &rect, BDR_SUNKENOUTER, BF_RECT);
            }
            else
            {
                FillRect(hdc, &rect, IntGetSysColorBrush(COLOR_HIGHLIGHT));
            }
        }
    }
    else
        FillRect( hdc, &rect, Menu->hbrBack ? Menu->hbrBack : IntGetSysColorBrush(bkgnd) );

    IntGdiSetBkMode( hdc, TRANSPARENT );

    /* vertical separator */
    if (!menuBar && (lpitem->fType & MF_MENUBARBREAK))
    {
        RECT rc = rect;

        rc.left -= 3 * BorderX;
        rc.top = 3 * BorderY;
        rc.bottom = Height - 3 * BorderY;
        if (flat_menu)
        {
            HBRUSH hbrOld = NtGdiSelectBrush(hdc, IntGetSysColorBrush(COLOR_BTNSHADOW));
            NtGdiPatBlt(hdc, rc.left, rc.top, BorderX, rc.bottom - rc.top, PATCOPY);
            NtGdiSelectBrush(hdc, hbrOld);
        }
        else
            DrawEdge (hdc, &rc, EDGE_ETCHED, BF_LEFT);
    }

    /* horizontal separator */
    if (lpitem->fType & MF_SEPARATOR)
    {
        RECT rc = rect;

        rc.left += BorderX;
        rc.right -= BorderX;
        rc.top = (rc.top + rc.bottom) / 2 - BorderY;
        if (flat_menu)
        {
            HBRUSH hbrOld = NtGdiSelectBrush(hdc, IntGetSysColorBrush(COLOR_BTNSHADOW));
            NtGdiPatBlt(hdc, rc.left, rc.top, rc.right - rc.left, BorderY, PATCOPY);
            NtGdiSelectBrush(hdc, hbrOld);
        }
        else
            DrawEdge (hdc, &rc, EDGE_ETCHED, BF_TOP);
        return;
    }
#if 0
    /* helper lines for debugging */
    /* This is a very good test tool when hacking menus! (JT) 07/16/2006 */
    FrameRect(hdc, &rect, NtGdiGetStockObject(BLACK_BRUSH));
    NtGdiSelectPen(hdc, NtGdiGetStockObject(DC_PEN));
    IntSetDCPenColor(hdc, IntGetSysColor(COLOR_WINDOWFRAME));
    GreMoveTo(hdc, rect.left, (rect.top + rect.bottom) / 2, NULL);
    NtGdiLineTo(hdc, rect.right, (rect.top + rect.bottom) / 2);
#endif
#if 0 // breaks mdi menu bar icons.
    if (lpitem->hbmp) {
        /* calculate the bitmap rectangle in coordinates relative
         * to the item rectangle */
        if( menuBar) {
            if( lpitem->hbmp == HBMMENU_CALLBACK)
                bmprc.left = 3;
            else 
                bmprc.left = lpitem->Xlpstr ? MenuCharSize.cx : 0;          
        }
        else if ((Menu->fFlags & MNS_STYLE_MASK) & MNS_NOCHECK)
            bmprc.left = 4;
        else if ((Menu->fFlags & MNS_STYLE_MASK) & MNS_CHECKORBMP)
            bmprc.left = 2;
        else
            bmprc.left = 4 + UserGetSystemMetrics(SM_CXMENUCHECK);

        bmprc.right =  bmprc.left + lpitem->cxBmp;

        if( menuBar && !(lpitem->hbmp == HBMMENU_CALLBACK))
            bmprc.top = 0;
        else
            bmprc.top = (rect.bottom - rect.top - lpitem->cyBmp) / 2; 

        bmprc.bottom =  bmprc.top + lpitem->cyBmp;
    }
#endif
    if (!menuBar)
    {
        HBITMAP bm;
        INT y = rect.top + rect.bottom;
        RECT rc = rect;
        BOOL checked = FALSE;
        UINT check_bitmap_width = UserGetSystemMetrics( SM_CXMENUCHECK );
        UINT check_bitmap_height = UserGetSystemMetrics( SM_CYMENUCHECK );
        /* Draw the check mark
         *
         * FIXME:
         * Custom checkmark bitmaps are monochrome but not always 1bpp.
         */
        if( !((Menu->fFlags & MNS_STYLE_MASK) & MNS_NOCHECK)) {
            bm = (lpitem->fState & MF_CHECKED) ? lpitem->hbmpChecked : 
                lpitem->hbmpUnchecked;
            if (bm)  /* we have a custom bitmap */
            {
                BITMAP bmp;
                HDC hdcMem = NtGdiCreateCompatibleDC( hdc );

                NtGdiSelectBitmap( hdcMem, bm );
                if (GreGetObject(bm, sizeof(BITMAP), &bmp) &&
                    bmp.bmWidth > 0 && bmp.bmHeight > 0 &&
                    ((UINT)bmp.bmWidth != check_bitmap_width || (UINT)bmp.bmHeight != check_bitmap_height))
                {
                    NtGdiStretchBlt(hdc, rc.left, (y - (INT)check_bitmap_height) / 2,
                                    check_bitmap_width, check_bitmap_height,
                                    hdcMem, 0, 0, bmp.bmWidth, bmp.bmHeight, SRCCOPY, CLR_INVALID);
                }
                else
                {
                    NtGdiBitBlt( hdc, rc.left, (y - (INT)check_bitmap_height) / 2,
                            check_bitmap_width, check_bitmap_height,
                            hdcMem, 0, 0, SRCCOPY, CLR_INVALID,0);
                }
                IntGdiDeleteDC( hdcMem, FALSE );
                checked = TRUE;
            }
            else if (lpitem->fState & MF_CHECKED) /* standard bitmaps */
            {
                RECT r;
                r = rect;
                r.right = r.left + check_bitmap_width;
                UITOOLS95_DrawFrameMenu(hdc, &r,
                                        (lpitem->fType & MFT_RADIOCHECK) ?
                                        DFCS_MENUBULLET : DFCS_MENUCHECK);
                checked = TRUE;
            }
        }
        if ( lpitem->hbmp )//&& !( checked && ((Menu->fFlags & MNS_STYLE_MASK) & MNS_CHECKORBMP)))
        {
            RECT bmpRect = rect;
            if (!((Menu->fFlags & MNS_STYLE_MASK) & MNS_CHECKORBMP) && !((Menu->fFlags & MNS_STYLE_MASK) & MNS_NOCHECK))
                bmpRect.left += check_bitmap_width + 2 * BorderX;
            if (!(checked && ((Menu->fFlags & MNS_STYLE_MASK) & MNS_CHECKORBMP)))
            {
                bmpRect.right = bmpRect.left + lpitem->cxBmp;
                MENU_DrawBitmapItem(hdc, lpitem, &bmpRect, Menu, WndOwner, odaction, menuBar);
                if (!MENU_CopyItem(Menu, Index, lpitem))
                    return;
            }
        }
        /* Draw the popup-menu arrow */
        if (lpitem->spSubMenu)
        {
            RECT rectTemp;
            RtlCopyMemory(&rectTemp, &rect, sizeof(RECT));
            rectTemp.left = rectTemp.right - check_bitmap_width;
            UITOOLS95_DrawFrameMenu(hdc, &rectTemp, DFCS_MENUARROW);
        }
        rect.left += 4 * BorderX;
        if( !((Menu->fFlags & MNS_STYLE_MASK) & MNS_NOCHECK))
            rect.left += check_bitmap_width;
        rect.right -= arrow_bitmap_width;
    }
    else if( lpitem->hbmp)
    { /* Draw the bitmap */
        MENU_DrawBitmapItem(hdc, lpitem, &rect/*bmprc*/, Menu, WndOwner, odaction, menuBar);
        if (!MENU_CopyItem(Menu, Index, lpitem))
            return;
    }

    /* process text if present */
    if (lpitem->Xlpstr)
    {
        int i = 0;
        HFONT hfontOld = 0;

        UINT uFormat = menuBar ?
                       DT_CENTER | DT_VCENTER | DT_SINGLELINE :
                       DT_LEFT | DT_VCENTER | DT_SINGLELINE | MENU_PrefixFormat(Menu);

        if (((Menu->fFlags & MNS_STYLE_MASK) & MNS_CHECKORBMP))
             rect.left += max(0, (int)(Menu->cxTextAlign - UserGetSystemMetrics(SM_CXMENUCHECK)));
        else
             rect.left += Menu->cxTextAlign;

        if ( lpitem->fState & MFS_DEFAULT )
        {
            hfontOld = NtGdiSelectFont(hdc, ghMenuFontBold);            
        }

        if (menuBar) {
            if( lpitem->hbmp)
              rect.left += lpitem->cxBmp;
            if( !(lpitem->hbmp == HBMMENU_CALLBACK)) 
              rect.left += MenuCharSize.cx;
            rect.right -= MenuCharSize.cx;
        }

        Text = lpitem->Xlpstr;
        if(Text)
        {
            for (i = 0; Text[i]; i++)
                if (Text[i] == L'\t' || Text[i] == L'\b')
                    break;
        }

        if (menuBar &&
            !flat_menu &&
            (lpitem->fState & (MF_HILITE | MF_GRAYED)) == MF_HILITE)
        {
            RECTL_vOffsetRect(&rect, +1, +1);
        }

        if (!menuBar)
            --rect.bottom;

        if(lpitem->fState & MF_GRAYED)
        {
            if (!flat_menu && !(lpitem->fState & MF_HILITE) )
            {
                ++rect.left; ++rect.top; ++rect.right; ++rect.bottom;
                IntGdiSetTextColor(hdc, IntGetSysColor(COLOR_BTNHIGHLIGHT));
                DrawTextW( hdc, Text, i, &rect, uFormat );
                --rect.left; --rect.top; --rect.right; --rect.bottom;
            }
            IntGdiSetTextColor(hdc, IntGetSysColor(flat_menu ? COLOR_GRAYTEXT : COLOR_BTNSHADOW));
        }
        DrawTextW( hdc, Text, i, &rect, uFormat);

        /* paint the shortcut text */
        if (!menuBar && L'\0' != Text[i])  /* There's a tab or flush-right char */
        {
            if (L'\t' == Text[i])
            {
                rect.left = lpitem->dxTab;
                uFormat = DT_LEFT | DT_VCENTER | DT_SINGLELINE | MENU_PrefixFormat(Menu);
            }
            else
            {
                rect.right = lpitem->dxTab;
                uFormat = DT_RIGHT | DT_VCENTER | DT_SINGLELINE | MENU_PrefixFormat(Menu);
            }

            if (lpitem->fState & MF_GRAYED)
            {
                if (!flat_menu && !(lpitem->fState & MF_HILITE) )
                {
                    ++rect.left; ++rect.top; ++rect.right; ++rect.bottom;
                    IntGdiSetTextColor(hdc, IntGetSysColor(COLOR_BTNHIGHLIGHT));
                    DrawTextW( hdc, Text + i + 1, -1, &rect, uFormat);
                    --rect.left; --rect.top; --rect.right; --rect.bottom;
                }
                IntGdiSetTextColor(hdc, IntGetSysColor(flat_menu ? COLOR_GRAYTEXT : COLOR_BTNSHADOW));
            }
            DrawTextW( hdc, Text + i + 1, -1, &rect, uFormat );
        }

        if (!menuBar)
            ++rect.bottom;

        if (menuBar &&
            !flat_menu &&
            (lpitem->fState & (MF_HILITE | MF_GRAYED)) == MF_HILITE)
        {
            RECTL_vOffsetRect(&rect, -1, -1);
        }

        if (hfontOld)
        {
           NtGdiSelectFont (hdc, hfontOld);
        }
    }
}

static void FASTCALL MENU_DrawMenuItem(PWND Wnd, PMENU Menu, PWND WndOwner, HDC hdc,
                 UINT Index, UINT Height, BOOL menuBar, UINT odaction)
{
    USER_REFERENCE_ENTRY WndRef, MenuRef, OwnerRef;
    ITEM Item;

    if (!WndOwner || !MENU_CopyItem(Menu, Index, &Item))
        return;

    UserRefObjectCo(Wnd, &WndRef);
    UserRefObjectCo(WndOwner, &OwnerRef);
    UserRefObjectCo(Menu, &MenuRef);
    MENU_DrawItemCopy(Wnd, Menu, Index, WndOwner, hdc, &Item, Height, menuBar, odaction);
    IntDerefMenuObjectCo(Menu);
    UserDerefObjectCo(WndOwner);
    UserDerefObjectCo(Wnd);
}

/***********************************************************************
 *           MenuDrawPopupMenu
 *
 * Paint a popup menu.
 */
static void FASTCALL MENU_DrawPopupMenu(PWND wnd, HDC hdc, PMENU menu )
{
    HBRUSH hPrevBrush = 0, brush = IntGetSysColorBrush(COLOR_MENU);
    COLORREF key;
    RECT rect;

    TRACE("DPM wnd=%p dc=%p menu=%p\n", wnd, hdc, menu);

    IntGetClientRect( wnd, &rect );

    if (menu && menu->hbrBack) brush = menu->hbrBack;
    if (MENU_GlassKey(menu, &key))
    {
        IntSetDCBrushColor(hdc, key);
        brush = NtGdiGetStockObject(DC_BRUSH);
    }
    if((hPrevBrush = NtGdiSelectBrush( hdc, brush ))
        && (NtGdiSelectFont( hdc, ghMenuFont)))
    {
        HPEN hPrevPen;

        /* FIXME: Maybe we don't have to fill the background manually */
        FillRect(hdc, &rect, brush);

        hPrevPen = NtGdiSelectPen( hdc, NtGdiGetStockObject( NULL_PEN ) );
        if ( hPrevPen )
        {
            TRACE("hmenu %p Style %08x\n", UserHMGetHandle(menu), (menu->fFlags & MNS_STYLE_MASK));
            /* draw menu items */
            if (menu && menu->cItems)
            {
                USER_REFERENCE_ENTRY WndRef, MenuRef;
                UINT u;

                UserRefObjectCo(wnd, &WndRef);
                UserRefObjectCo(menu, &MenuRef);
                for (u = 0; MENU_ItemAt(menu, u); u++)
                {
                    MENU_DrawMenuItem(wnd, menu, ValidateHwndNoErr(menu->hwndNotify), hdc, u,
                                         menu->cyMenu, FALSE, ODA_DRAWENTIRE);
                }
                /* draw scroll arrows */
                if (menu->dwArrowsOn)
                {
                   MENU_DrawScrollArrows(menu, hdc);
                }
                IntDerefMenuObjectCo(menu);
                UserDerefObjectCo(wnd);
            }

        }
        else
        {
            NtGdiSelectBrush( hdc, hPrevBrush );
        }
    }
}

/**********************************************************************
 *         MENU_IsMenuActive
 */
PWND MENU_IsMenuActive(VOID)
{
   return ValidateHwndNoErr(top_popup);
}

VOID FASTCALL
MENU_ForgetThread(PTHREADINFO pti)
{
    PWND Wnd = ValidateHwndNoErr(top_popup);

    ASSERT(UserIsEnteredExclusive());
    ASSERT((pActiveTracker == NULL) == (ActiveTrackThread == NULL));

    if (Wnd && Wnd->head.pti == pti)
    {
        top_popup = NULL;
        top_popup_hmenu = NULL;
    }
    if (ActiveTrackThread == pti)
    {
        pActiveTracker = NULL;
        ActiveTrackThread = NULL;
        fInsideMenuLoop = FALSE;
    }
}

/**********************************************************************
 *         MENU_EndMenu
 *
 * Calls EndMenu() if the hwnd parameter belongs to the menu owner
 *
 * Does the (menu stuff) of the default window handling of WM_CANCELMODE
 */
void MENU_EndMenu( PWND pwnd )
{
    PMENU menu = NULL;
    menu = UserGetObjectNoErr(gHandleTable, top_popup_hmenu, TYPE_MENU);
    if ( menu && ( UserHMGetHandle(pwnd) == menu->hWnd || UserHMGetHandle(pwnd) == menu->hwndNotify ) )
    {
       if (fInsideMenuLoop && top_popup)
       {
          fInsideMenuLoop = FALSE;

          if (fInEndMenu)
          {
             ERR("Already in End loop\n");
             return;
          }

          fInEndMenu = TRUE;
          if (pActiveTracker && ActiveTrackThread == PsGetCurrentThreadWin32Thread() &&
              ValidateHwndNoErr(pActiveTracker->hOwnerWnd) == pActiveTracker->OwnerWnd)
          {
             MTRACKER *pmt = pActiveTracker;
             UINT wFlags = ActiveTrackFlags;
             PWND Owner = pmt->OwnerWnd;
             USER_REFERENCE_ENTRY Ref;

             UserRefObjectCo(Owner, &Ref);
             MENU_EndTracking(pmt, wFlags);
             MENU_ExitTracking(Owner, MENU_IsAlive(pmt->TopMenu, pmt->hTopMenu) ? pmt->TopMenu : NULL,
                               (wFlags & TPM_POPUPMENU) != 0, wFlags);
             UserDerefObjectCo(Owner);
             fTrackingExited = TRUE;
          }
          else
          {
             UserPostMessage( top_popup, WM_CANCELMODE, 0, 0);
          }
       }
    }
}

DWORD WINAPI
IntDrawMenuBarTemp(PWND pWnd, HDC hDC, LPRECT Rect, PMENU pMenu, HFONT Font)
{
  UINT i;
  HFONT FontOld = NULL;
  BOOL flat_menu = FALSE;

  UserSystemParametersInfo(SPI_GETFLATMENU, 0, &flat_menu, 0);

  if (!pMenu)
  {
      pMenu = UserGetMenuObject(UlongToHandle(pWnd->IDMenu));
  }

  if (!Font)
  {
      Font = ghMenuFont;
  }

  if (Rect == NULL || !pMenu)
  {
      return UserGetSystemMetrics(SM_CYMENU);
  }

  TRACE("(%x, %x, %p, %x, %x)\n", pWnd, hDC, Rect, pMenu, Font);

  FontOld = NtGdiSelectFont(hDC, Font);

  if (pMenu->cyMenu == 0)
  {
      MENU_MenuBarCalcSize(hDC, Rect, pMenu, pWnd);
  }

  Rect->bottom = Rect->top + pMenu->cyMenu;

  if (pMenu->hbrBack)
  {
      FillRect(hDC, Rect, pMenu->hbrBack);
  }
  else
  {
      LONG BorderY = IS_CLASSIC_MODE() ? max(1L, UserGetWindowSystemMetrics(pWnd, SM_CYBORDER)) : 1;
      RECT rcLine = { Rect->left, Rect->bottom - BorderY, Rect->right, Rect->bottom };
      HBRUSH hbrLine;

      FillRect(hDC, Rect, IntGetSysColorBrush(flat_menu ? COLOR_MENUBAR : COLOR_MENU));

      if (MENU_Themed(pMenu))
      {
          hbrLine = IntGdiCreateSolidBrush(MENU_MixColor(IntGetSysColor(COLOR_MENUBAR), IntGetSysColor(COLOR_MENUTEXT), 14));
          if (hbrLine)
          {
              FillRect(hDC, &rcLine, hbrLine);
              NtGdiDeleteObjectApp(hbrLine);
          }
      }
      else
      {
          FillRect(hDC, &rcLine, IntGetSysColorBrush(COLOR_3DFACE));
      }
  }

  if (pMenu->cItems == 0)
  {
      NtGdiSelectFont(hDC, FontOld);
      return UserGetSystemMetrics(SM_CYMENU);
  }

  for (i = 0; MENU_ItemAt(pMenu, i); i++)
  {
      MENU_DrawMenuItem(pWnd, pMenu, pWnd, hDC, i, pMenu->cyMenu, TRUE, ODA_DRAWENTIRE);
  }

  NtGdiSelectFont(hDC, FontOld);

  return pMenu->cyMenu;
}

UINT MENU_DrawMenuBar( HDC hDC, LPRECT lprect, PWND pWnd, BOOL suppress_draw )
{
    HFONT hfontOld = 0;
    PMENU lppop = UserGetMenuObject(UlongToHandle(pWnd->IDMenu));
    USER_REFERENCE_ENTRY WndRef, MenuRef;
    UINT Height;

    if (lppop == NULL)
    {
        // No menu. Do not reserve any space
        return 0;
    }

    if (lprect == NULL)
    {
        return UserGetSystemMetrics(SM_CYMENU);
    }

    UserRefObjectCo(pWnd, &WndRef);
    UserRefObjectCo(lppop, &MenuRef);
    if (suppress_draw)
    {
       hfontOld = NtGdiSelectFont(hDC, ghMenuFont);

       MENU_MenuBarCalcSize(hDC, lprect, lppop, pWnd);

       lprect->bottom = lprect->top + lppop->cyMenu;

       if (hfontOld) NtGdiSelectFont( hDC, hfontOld);

       Height = lppop->cyMenu;
    }
    else
    {
       Height = IntDrawMenuBarTemp(pWnd, hDC, lprect, lppop, NULL);
    }
    IntDerefMenuObjectCo(lppop);
    UserDerefObjectCo(pWnd);
    return Height;
}

/***********************************************************************
 *           MENU_InitPopup
 *   
 * Popup menu initialization before WM_ENTERMENULOOP.
 */
static BOOL MENU_InitPopup( PWND pWndOwner, PMENU menu, UINT flags )
{
    PWND pWndCreated;
    PPOPUPMENU pPopupMenu;
    CREATESTRUCTW Cs;
    LARGE_STRING WindowName;
    UNICODE_STRING ClassName;
    DWORD ex_style = WS_EX_PALETTEWINDOW | WS_EX_DLGMODALFRAME;

    TRACE("owner=%p hmenu=%p\n", pWndOwner, menu);

    menu->hwndNotify = UserHMGetHandle(pWndOwner);

    if (flags & TPM_LAYOUTRTL || pWndOwner->ExStyle & WS_EX_LAYOUTRTL)
       ex_style |= WS_EX_LAYOUTRTL;

    ClassName.Buffer = WC_MENU;
    ClassName.Length = 0;

    RtlZeroMemory(&WindowName, sizeof(WindowName));
    RtlZeroMemory(&Cs, sizeof(Cs));
    Cs.style = WS_POPUP | WS_CLIPSIBLINGS | WS_BORDER;
    Cs.dwExStyle = ex_style;
    Cs.hInstance = hModClient; // hModuleWin; // Server side winproc!
    Cs.lpszName = (LPCWSTR) &WindowName;
    Cs.lpszClass = (LPCWSTR) &ClassName;
    Cs.lpCreateParams = UserHMGetHandle(menu);
    Cs.hwndParent = UserHMGetHandle(pWndOwner);

    /* NOTE: In Windows, top menu popup is not owned. */
    pWndCreated = co_UserCreateWindowEx( &Cs, &ClassName, &WindowName, NULL, WINVER, NULL );

    if( !pWndCreated ) return FALSE;

    if (pWndCreated->fnid != FNID_MENU)
    {
       co_UserDestroyWindow(pWndCreated);
       return FALSE;
    }

    //
    //  Setup pop up menu structure.
    //
    menu->hWnd = UserHMGetHandle(pWndCreated);

    pPopupMenu = ((PMENUWND)pWndCreated)->ppopupmenu;

    pPopupMenu->spwndActivePopup = pWndCreated; // top_popup = MenuInfo.Wnd or menu->hWnd
    pPopupMenu->spwndNotify = pWndOwner;        // Same as MenuInfo.spwndNotify(which could be wrong) or menu->hwndOwner
    //pPopupMenu->spmenu = menu; Should be set up already from WM_CREATE!

    pPopupMenu->fIsTrackPopup = !!(flags & TPM_POPUPMENU);
    pPopupMenu->fIsSysMenu    = !!(flags & TPM_SYSTEM_MENU);
    pPopupMenu->fNoNotify     = !!(flags & TPM_NONOTIFY);
    pPopupMenu->fRightButton  = !!(flags & TPM_RIGHTBUTTON);
    pPopupMenu->fSynchronous  = !!(flags & TPM_RETURNCMD);

    if (pPopupMenu->fRightButton)
       pPopupMenu->fFirstClick = !!(UserGetKeyState(VK_RBUTTON) & 0x8000);
    else
       pPopupMenu->fFirstClick = !!(UserGetKeyState(VK_LBUTTON) & 0x8000);

    if (gpsi->aiSysMet[SM_MENUDROPALIGNMENT] ||
        menu->fFlags & MNF_RTOL)
    {
       pPopupMenu->fDroppedLeft = TRUE;
    }
    return TRUE;
}


#define SHOW_DEBUGRECT      0

#if SHOW_DEBUGRECT
static void DebugRect(const RECT* rectl, COLORREF color)
{
    HBRUSH brush;
    RECT rr;
    HDC hdc;

    if (!rectl)
        return;

    hdc = UserGetDCEx(NULL, 0, DCX_USESTYLE);

    brush = IntGdiCreateSolidBrush(color);

    rr = *rectl;
    RECTL_vInflateRect(&rr, 1, 1);
    FrameRect(hdc, rectl, brush);
    FrameRect(hdc, &rr, brush);

    NtGdiDeleteObjectApp(brush);
    UserReleaseDC(NULL, hdc, TRUE);
}

static void DebugPoint(INT x, INT y, COLORREF color)
{
    RECT r1 = {x-10, y, x+10, y};
    RECT r2 = {x, y-10, x, y+10};
    DebugRect(&r1, color);
    DebugRect(&r2, color);
}
#endif

static BOOL RECTL_Intersect(const RECT* pRect, INT x, INT y, UINT width, UINT height)
{
    RECT other = {x, y, x + width, y + height};
    RECT dum;

    return RECTL_bIntersectRect(&dum, pRect, &other);
}

static BOOL MENU_MoveRect(UINT flags, INT* x, INT* y, INT width, INT height, const RECT* pExclude, PMONITOR monitor)
{
    /* Figure out if we should move vertical or horizontal */
    if (flags & TPM_VERTICAL)
    {
        /* Move in the vertical direction: TPM_BOTTOMALIGN means drop it above, otherways drop it below */
        if (flags & TPM_BOTTOMALIGN)
        {
            if (pExclude->top - height >= monitor->rcMonitor.top)
            {
                *y = pExclude->top - height;
                return TRUE;
            }
        }
        else
        {
            if (pExclude->bottom + height < monitor->rcMonitor.bottom)
            {
                *y = pExclude->bottom;
                return TRUE;
            }
        }
    }
    else
    {
        /* Move in the horizontal direction: TPM_RIGHTALIGN means drop it to the left, otherways go right */
        if (flags & TPM_RIGHTALIGN)
        {
            if (pExclude->left - width >= monitor->rcMonitor.left)
            {
                *x = pExclude->left - width;
                return TRUE;
            }
        }
        else
        {
            if (pExclude->right + width < monitor->rcMonitor.right)
            {
                *x = pExclude->right;
                return TRUE;
            }
        }
    }
    return FALSE;
}

/***********************************************************************
 *           MenuShowPopup
 *
 * Display a popup menu.
 */
static BOOL FASTCALL MENU_ShowPopup(PWND pwndOwner, PMENU menu, UINT id, UINT flags,
                              INT x, INT y, const RECT* pExclude, BOOL bTrack)
{
    INT width, height;
    POINT ptx, ptIn = { x, y };
    PMONITOR monitor;
    PWND pWnd;
    USER_REFERENCE_ENTRY Ref;
    BOOL bIsPopup = (flags & TPM_POPUPMENU) != 0;

    TRACE("owner=%p menu=%p id=0x%04x x=0x%04x y=0x%04x\n",
          pwndOwner, menu, id, x, y);

    if (menu->iItem != NO_SELECTED_ITEM)
    {
        menu->rgItems[menu->iItem].fState &= ~(MF_HILITE|MF_MOUSESELECT);
        menu->iItem = NO_SELECTED_ITEM;
    }

#if SHOW_DEBUGRECT
    if (pExclude)
        DebugRect(pExclude, RGB(255, 0, 0));
#endif

    menu->dwArrowsOn = 0;
    MENU_PopupMenuCalcSize(menu, pwndOwner);

    /* adjust popup menu pos so that it fits within the desktop */

    width = menu->cxMenu + UserGetSystemMetrics(SM_CXDLGFRAME) * 2;
    height = menu->cyMenu + UserGetSystemMetrics(SM_CYDLGFRAME) * 2;

    if (flags & TPM_LAYOUTRTL)
        flags ^= TPM_RIGHTALIGN;

    if (flags & TPM_RIGHTALIGN)
        x -= width;
    if (flags & TPM_CENTERALIGN)
        x -= width / 2;

    if (flags & TPM_BOTTOMALIGN)
        y -= height;
    if (flags & TPM_VCENTERALIGN)
        y -= height / 2;

    /* FIXME: should use item rect */
    ptx.x = x;
    ptx.y = y;
#if SHOW_DEBUGRECT
    DebugPoint(x, y, RGB(0, 0, 255));
#endif
    monitor = UserMonitorFromPoint( ptx, MONITOR_DEFAULTTONEAREST );

    if (bTrack)
    {
        RECTL rcArea = monitor->rcMonitor;

        if (RECTL_bPointInRect(&monitor->rcWork, ptIn.x, ptIn.y))
            rcArea = monitor->rcWork;
        if (x + width > rcArea.right)
            x = rcArea.right - width;
        if (x < rcArea.left)
            x = rcArea.left;
        if (y + height > rcArea.bottom)
            y = (y - height >= rcArea.top) ? y - height : rcArea.bottom - height;
        if (y < rcArea.top)
            y = rcArea.top;
        ASSERT(y >= rcArea.top && x >= rcArea.left);
    }

    /* We are off the right side of the screen */
    if (!bTrack && x + width > monitor->rcMonitor.right)
    {
        /* Position menu at right edge of the screen */
        x = monitor->rcMonitor.right - width;
    }

    /* We are off the left side of the screen */
    if (!bTrack && x < monitor->rcMonitor.left)
    {
        /* Position menu at left edge of the screen */
        x = 0;

        if (x < monitor->rcMonitor.left || x >= monitor->rcMonitor.right || bIsPopup)
            x = monitor->rcMonitor.left;
    }

    /* Same here, but then the top */
    if (!bTrack && y < monitor->rcMonitor.top)
    {
        y += height;

        if (y < monitor->rcMonitor.top || y >= monitor->rcMonitor.bottom || bIsPopup)
            y = monitor->rcMonitor.top;
    }

    /* And the bottom */
    if (!bTrack && y + height > monitor->rcMonitor.bottom)
    {
        if ((y - height) < monitor->rcMonitor.top || y >= monitor->rcMonitor.bottom)
            y = monitor->rcMonitor.bottom - height;
        else
        {
            INT adjHgt = y + UserGetSystemMetrics(SM_CYMENUSIZE) +
                         2 * UserGetSystemMetrics(SM_CYDLGFRAME);
            if (adjHgt >= monitor->rcMonitor.bottom)
                y -= height;
            else
                y = adjHgt - height;
        }
    }

    if (pExclude)
    {
        RECT Cleaned;

        if (RECTL_bIntersectRect(&Cleaned, pExclude, &monitor->rcMonitor) &&
            RECTL_Intersect(&Cleaned, x, y, width, height))
        {
            UINT flag_mods[] = {
                0,                                                  /* First try the 'normal' way */
                TPM_BOTTOMALIGN | TPM_RIGHTALIGN,                   /* Then try the opposite side */
                TPM_VERTICAL,                                       /* Then swap horizontal / vertical */
                TPM_BOTTOMALIGN | TPM_RIGHTALIGN | TPM_VERTICAL,    /* Then the other side again (still swapped hor/ver) */
            };

            UINT n;
            for (n = 0; n < RTL_NUMBER_OF(flag_mods); ++n)
            {
                INT tx = x;
                INT ty = y;

                /* Try to move a bit around */
                if (MENU_MoveRect(flags ^ flag_mods[n], &tx, &ty, width, height, &Cleaned, monitor) &&
                    !RECTL_Intersect(&Cleaned, tx, ty, width, height))
                {
                    x = tx;
                    y = ty;
                    break;
                }
            }
            /* If none worked, we go with the original x/y */
        }
    }

#if SHOW_DEBUGRECT
    {
        RECT rr = {x, y, x + width, y + height};
        DebugRect(&rr, RGB(0, 255, 0));
    }
#endif

    pWnd = ValidateHwndNoErr( menu->hWnd );

    if (!pWnd)
    {
       ERR("menu->hWnd bad hwnd %p\n",menu->hWnd);
       return FALSE;
    }

    if (!top_popup) {
        top_popup = menu->hWnd;
        top_popup_hmenu = UserHMGetHandle(menu);
    }

    /* Display the window */
    UserRefObjectCo(pWnd, &Ref);
    if (MENU_LntMetrics() && MENU_LntMetrics()->iRadius > 0 && MENU_Themed(menu) && AtomDwmCornerRadius != 0)
        UserSetProp(pWnd, AtomDwmCornerRadius, (HANDLE)(ULONG_PTR)MENU_Scale(MENU_LntMetrics()->iRadius), FALSE);
    if (MENU_LntMetrics() && MENU_Themed(menu) && !menu->hbrBack && gspv.lntmenuglass.ulGlass != 0 &&
        AtomDwmSystemBackdropType != 0 && AtomDwmBackdropRegion != 0 && AtomDwmBackdropColor != 0 &&
        AtomDwmBackdropColorization != 0 && AtomDwmBackdropOpacity != 0 && AtomDwmBackdropGlass != 0)
        MENU_ApplyGlass(pWnd, x, y, width, height);
    if (!(flags & TPM_NOANIMATION) && (gspv.dwUserPrefMask & UPM_MENUANIMATION) &&
        AtomDwmTransition != 0 && AtomDwmTransitionFromLT != 0 && AtomDwmTransitionFromRB != 0)
    {
        static UCHAR MenuTransitionSeq;
        PWND pwndDesktop = UserGetDesktopWindow();
        ULONG_PTR Theme = pwndDesktop && AtomDwmMenuTransition != 0 ?
                          (ULONG_PTR)UserGetProp(pwndDesktop, AtomDwmMenuTransition, FALSE) : 0;
        ULONG Scale = (ULONG)Theme & 0x3FFu, Units = ((ULONG)Theme >> 10) & 0xFFu;
        LONG dx = 0, dy = 0, Distance = min(height, 12);

        if (++MenuTransitionSeq == 0)
            MenuTransitionSeq = 1;
        if (Scale != 0 && Scale <= 1000 && Units != 0 && AtomDwmTransitionCurve != 0)
        {
            LONG OriginX = min(max(ptIn.x, x), x + width), OriginY = min(max(ptIn.y, y), y + height);
            LONG OffsetY = (LONG)(CHAR)(((ULONG)Theme >> 18) & 0xFFu);

            UserSetProp(pWnd, AtomDwmTransitionCurve,
                        UserGetProp(pwndDesktop, AtomDwmMenuTransitionCurve, FALSE), FALSE);
            UserSetProp(pWnd, AtomDwmTransitionFromLT,
                        (HANDLE)(ULONG_PTR)DWM_TRANSITION_POINT(OriginX + (x - OriginX) * (LONG)Scale / 1000,
                                                                OriginY + (y - OriginY) * (LONG)Scale / 1000 + OffsetY),
                        FALSE);
            UserSetProp(pWnd, AtomDwmTransitionFromRB,
                        (HANDLE)(ULONG_PTR)DWM_TRANSITION_POINT(
                            OriginX + (x + width - OriginX) * (LONG)Scale / 1000,
                            OriginY + (y + height - OriginY) * (LONG)Scale / 1000 + OffsetY),
                        FALSE);
            UserSetProp(pWnd, AtomDwmTransition,
                        (HANDLE)(ULONG_PTR)DWM_TRANSITION_PACK(MenuTransitionSeq, 0, 255,
                                                               Units * DWM_TRANSITION_UNIT_MS), FALSE);
        }
        else
        {
            if (!(gspv.dwUserPrefMask & UPM_MENUFADE))
            {
                if (flags & TPM_HORPOSANIMATION)
                    dx = -Distance;
                else if (flags & TPM_HORNEGANIMATION)
                    dx = Distance;
                else if (flags & TPM_VERNEGANIMATION)
                    dy = Distance;
                else
                    dy = -Distance;
            }
            UserSetProp(pWnd, AtomDwmTransitionFromLT,
                        (HANDLE)(ULONG_PTR)DWM_TRANSITION_POINT(x + dx, y + dy), FALSE);
            UserSetProp(pWnd, AtomDwmTransitionFromRB,
                        (HANDLE)(ULONG_PTR)DWM_TRANSITION_POINT(x + dx + width, y + dy + height), FALSE);
            UserSetProp(pWnd, AtomDwmTransition,
                        (HANDLE)(ULONG_PTR)DWM_TRANSITION_PACK(MenuTransitionSeq, 0, 255, 150), FALSE);
        }
    }
    co_WinPosSetWindowPos( pWnd, 0, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (!menu->cItems)
    {
        UserDerefObjectCo(pWnd);
        return FALSE;
    }
    co_WinPosSetWindowPos( pWnd, HWND_TOPMOST, x, y, width, height, SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOOWNERZORDER);

    co_IntUpdateWindows(pWnd, RDW_ALLCHILDREN, FALSE);

    IntNotifyWinEvent(EVENT_SYSTEM_MENUPOPUPSTART, pWnd, OBJID_CLIENT, CHILDID_SELF, 0);
    UserDerefObjectCo(pWnd);

    return TRUE;
}

/***********************************************************************
 *           MENU_EnsureMenuItemVisible
 */
void MENU_EnsureMenuItemVisible(PMENU lppop, UINT wIndex, HDC hdc)
{
    USER_REFERENCE_ENTRY Ref;
    if (lppop->dwArrowsOn)
    {
        ITEM *item = &lppop->rgItems[wIndex];
        UINT nMaxHeight;
        UINT nOldPos = lppop->iTop;
        RECT rc;
        UINT arrow_bitmap_height;
        PWND pWnd = ValidateHwndNoErr(lppop->hWnd);

        IntGetClientRect(pWnd, &rc);

        arrow_bitmap_height = MENU_GetScrollArrowHeight();

        rc.top += arrow_bitmap_height;
        rc.bottom -= arrow_bitmap_height;

        nMaxHeight = lppop->cyMenu - 2 * arrow_bitmap_height;
        UserRefObjectCo(pWnd, &Ref);
        if (item->cyItem > lppop->iTop + nMaxHeight)
        {
            lppop->iTop = item->cyItem - nMaxHeight;
            IntScrollWindow(pWnd, 0, nOldPos - lppop->iTop, &rc, &rc);
            MENU_DrawScrollArrows(lppop, hdc);
            //ERR("Scroll Down iTop %d iMaxTop %d nMaxHeight %d\n",lppop->iTop,lppop->iMaxTop,nMaxHeight);
        }
        else if (item->yItem < lppop->iTop)
        {
            lppop->iTop = item->yItem;
            IntScrollWindow(pWnd, 0, nOldPos - lppop->iTop, &rc, &rc);
            MENU_DrawScrollArrows(lppop, hdc);
            //ERR("Scroll Up   iTop %d iMaxTop %d nMaxHeight %d\n",lppop->iTop,lppop->iMaxTop,nMaxHeight);
        }
        UserDerefObjectCo(pWnd);
    }
}

/***********************************************************************
 *           MenuSelectItem
 */
static void FASTCALL MENU_SelectItem(PWND pwndOwner, PMENU menu, UINT wIndex,
                                    BOOL sendMenuSelect, PMENU topmenu)
{
    HDC hdc;
    PWND pWnd;
    INT DpiLevel;
    PITEM Item;
    PMENU TopMenu = topmenu;
    USER_REFERENCE_ENTRY OwnerRef, MenuRef, WndRef, TopRef;

    TRACE("M_SI: owner=%p menu=%p index=0x%04x select=0x%04x\n", pwndOwner, menu, wIndex, sendMenuSelect);

    if (!menu || !menu->cItems) return;

    pWnd = ValidateHwndNoErr(menu->hWnd);

    if (!pWnd) return;

    if (menu->iItem == wIndex) return;

    if (wIndex != NO_SELECTED_ITEM && !MENU_ItemAt(menu, wIndex)) return;

    UserRefObjectCo(pwndOwner, &OwnerRef);
    UserRefObjectCo(menu, &MenuRef);
    UserRefObjectCo(pWnd, &WndRef);
    if (topmenu)
        UserRefObjectCo(topmenu, &TopRef);

    if (menu->fFlags & MNF_POPUP)
       hdc = UserGetDCEx(pWnd, 0, DCX_USESTYLE);
    else
       hdc = UserGetDCEx(pWnd, 0, DCX_CACHE | DCX_WINDOW);
    DpiLevel = UserDpiBeginPhysicalDrawing(pWnd, hdc);

    if (!top_popup) {
        top_popup = menu->hWnd;                  //pPopupMenu->spwndActivePopup or
                                                 //pPopupMenu->fIsTrackPopup set pPopupMenu->spwndPopupMenu;
        top_popup_hmenu = UserHMGetHandle(menu); //pPopupMenu->spmenu
    }

    NtGdiSelectFont( hdc, ghMenuFont );

     /* Clear previous highlighted item */
    if (menu->iItem != NO_SELECTED_ITEM && (Item = MENU_ItemAt(menu, menu->iItem)))
    {
        Item->fState &= ~(MF_HILITE|MF_MOUSESELECT);
        MENU_DrawMenuItem(pWnd, menu, pwndOwner, hdc, menu->iItem,
                       menu->cyMenu, !(menu->fFlags & MNF_POPUP),
                       ODA_SELECT);
        if (wIndex != NO_SELECTED_ITEM && !MENU_ItemAt(menu, wIndex))
            wIndex = NO_SELECTED_ITEM;
    }

    /* Highlight new item (if any) */
    menu->iItem = wIndex;
    if (menu->iItem != NO_SELECTED_ITEM)
    {
        if (!(menu->rgItems[wIndex].fType & MF_SEPARATOR))
        {
             menu->rgItems[wIndex].fState |= MF_HILITE;
             MENU_EnsureMenuItemVisible(menu, wIndex, hdc);
             MENU_DrawMenuItem(pWnd, menu, pwndOwner, hdc,
                               wIndex, menu->cyMenu, !(menu->fFlags & MNF_POPUP), ODA_SELECT);
        }
        if (sendMenuSelect && (Item = MENU_ItemAt(menu, menu->iItem)))
        {
           ITEM *ip = Item;
           WPARAM wParam = MAKEWPARAM( ip->spSubMenu ? wIndex : ip->wID, 
                                       ip->fType | ip->fState |
                                      (ip->spSubMenu ? MF_POPUP : 0) |
                                      (menu->fFlags & MNF_SYSMENU ? MF_SYSMENU : 0 ) );

           co_IntSendMessage(UserHMGetHandle(pwndOwner), WM_MENUSELECT, wParam, (LPARAM) UserHMGetHandle(menu));
           if (menu->fFlags & MNF_POPUP)
           {
              PWND pwndFocus = ValidateHwndNoErr(menu->hWnd);
              if (pwndFocus)
                 IntNotifyWinEvent(EVENT_OBJECT_FOCUS, pwndFocus, OBJID_CLIENT, wIndex + 1, 0);
           }
           else
           {
              IntNotifyWinEvent(EVENT_OBJECT_FOCUS, pWnd, (menu->fFlags & MNF_SYSMENU) ? OBJID_SYSMENU : OBJID_MENU, wIndex + 1, 0);
           }
        }
    }
    else if (sendMenuSelect) 
    {
        if (topmenu) 
        {
            int pos;
            pos = MENU_FindSubMenu(&topmenu, menu);
            if (pos != NO_SELECTED_ITEM)
            {
               ITEM *ip = &topmenu->rgItems[pos];
               WPARAM wParam = MAKEWPARAM( Pos, ip->fType | ip->fState |
                                           (ip->spSubMenu ? MF_POPUP : 0) |
                                           (topmenu->fFlags & MNF_SYSMENU ? MF_SYSMENU : 0 ) );

               co_IntSendMessage(UserHMGetHandle(pwndOwner), WM_MENUSELECT, wParam, (LPARAM) UserHMGetHandle(topmenu));
            }
        }
    }
    UserDpiEndDrawing(hdc, DpiLevel);
    UserReleaseDC(pWnd, hdc, FALSE);
    if (TopMenu)
        IntDerefMenuObjectCo(TopMenu);
    UserDerefObjectCo(pWnd);
    IntDerefMenuObjectCo(menu);
    UserDerefObjectCo(pwndOwner);
}

/***********************************************************************
 *           MenuMoveSelection
 *
 * Moves currently selected item according to the Offset parameter.
 * If there is no selection then it should select the last item if
 * Offset is ITEM_PREV or the first item if Offset is ITEM_NEXT.
 */
static void FASTCALL MENU_MoveSelection(PWND pwndOwner, PMENU menu, INT offset)
{
    INT i;

    TRACE("pwnd=%x menu=%x off=0x%04x\n", pwndOwner, menu, offset);

    if ((!menu) || (!menu->rgItems)) return;

    if ( menu->iItem != NO_SELECTED_ITEM )
    {
	if ( menu->cItems == 1 )
	   return;
	else
	for (i = menu->iItem + offset ; i >= 0 && i < menu->cItems
					    ; i += offset)
	    if (!(menu->rgItems[i].fType & MF_SEPARATOR))
	    {
		MENU_SelectItem( pwndOwner, menu, i, TRUE, 0 );
		return;
	    }
    }

    for ( i = (offset > 0) ? 0 : menu->cItems - 1;
		  i >= 0 && i < menu->cItems ; i += offset)
	if (!(menu->rgItems[i].fType & MF_SEPARATOR))
	{
	    MENU_SelectItem( pwndOwner, menu, i, TRUE, 0 );
	    return;
	}
}

/***********************************************************************
 *           MenuHideSubPopups
 *
 * Hide the sub-popup menus of this menu.
 */
static void FASTCALL MENU_HideSubPopups(PWND pWndOwner, PMENU Menu,
                               BOOL SendMenuSelect, UINT wFlags)
{
  TRACE("owner=%x menu=%x 0x%04x\n", pWndOwner, Menu, SendMenuSelect);

  if ( Menu && top_popup )
  {
      USER_REFERENCE_ENTRY OwnerRef, MenuRef, SubRef;
      PMENU SubMenu;
      PITEM Item;
      PWND pWnd;

      if (Menu->iItem == NO_SELECTED_ITEM || !(Item = MENU_ItemAt(Menu, Menu->iItem))) return;
      if (!(Item->spSubMenu) ||
          !(Item->fState & MF_MOUSESELECT)) return;
      Item->fState &= ~MF_MOUSESELECT;
      SubMenu = Item->spSubMenu;

      UserRefObjectCo(pWndOwner, &OwnerRef);
      UserRefObjectCo(Menu, &MenuRef);
      UserRefObjectCo(SubMenu, &SubRef);
      if (!(Menu->fFlags & MNF_POPUP) && (Item->fState & MF_HILITE) && MENU_Themed(Menu))
      {
          PWND pWndBar = ValidateHwndNoErr(Menu->hWnd);
          HDC hdcBar = pWndBar ? UserGetDCEx(pWndBar, 0, DCX_CACHE | DCX_WINDOW) : NULL;

          if (hdcBar)
          {
              INT DpiLevel = UserDpiBeginPhysicalDrawing(pWndBar, hdcBar);
              USER_REFERENCE_ENTRY BarRef;

              UserRefObjectCo(pWndBar, &BarRef);
              NtGdiSelectFont(hdcBar, ghMenuFont);
              MENU_DrawMenuItem(pWndBar, Menu, pWndOwner, hdcBar, Menu->iItem, Menu->cyMenu, TRUE, ODA_DRAWENTIRE);
              UserDpiEndDrawing(hdcBar, DpiLevel);
              UserReleaseDC(pWndBar, hdcBar, FALSE);
              UserDerefObjectCo(pWndBar);
          }
      }

      MENU_HideSubPopups(pWndOwner, SubMenu, FALSE, wFlags);
      MENU_SelectItem(pWndOwner, SubMenu, NO_SELECTED_ITEM, SendMenuSelect, NULL);
      TRACE("M_HSP top p hm %p  pWndOwner IDMenu %p\n",top_popup_hmenu,pWndOwner->IDMenu);
      pWnd = ValidateHwndNoErr(SubMenu->hWnd);
      if (pWnd != NULL)
          MENU_DestroyPopup(pWnd);

      /* Native returns handle to destroyed window */
      if (!(wFlags & TPM_NONOTIFY))
      {
         co_IntSendMessage( UserHMGetHandle(pWndOwner), WM_UNINITMENUPOPUP, (WPARAM)UserHMGetHandle(SubMenu),
                             MAKELPARAM(0, IS_SYSTEM_MENU(SubMenu) ? MF_SYSMENU : 0));
      }
      ////
      // Call WM_UNINITMENUPOPUP FIRST before destroy!!
      // Fixes todo_wine User32 test menu.c line 2239 GetMenuBarInfo callback....
      //
      SubMenu->hWnd = NULL;
      ////
      IntDerefMenuObjectCo(SubMenu);
      IntDerefMenuObjectCo(Menu);
      UserDerefObjectCo(pWndOwner);
  }
}

/***********************************************************************
 *           MenuShowSubPopup
 *
 * Display the sub-menu of the selected item of this menu.
 * Return the handle of the submenu, or menu if no submenu to display.
 */
static PMENU FASTCALL MENU_ShowItemPopup(PWND WndOwner, PMENU Menu, BOOL SelectFirst, UINT Flags)
{
  RECT Rect, ParentRect;
  ITEM *Item;
  HDC Dc;
  PWND pWnd;
  PMENU SubMenu;
  UINT Index;
  USER_REFERENCE_ENTRY WndRef, SubRef;

  TRACE("owner=%x menu=%p 0x%04x\n", WndOwner, Menu, SelectFirst);

  if (Menu->iItem == NO_SELECTED_ITEM || !(Item = MENU_ItemAt(Menu, Menu->iItem))) return Menu;
  if (!(Item->spSubMenu) || (Item->fState & (MF_GRAYED | MF_DISABLED)))
      return Menu;

  /* message must be sent before using item,
     because nearly everything may be changed by the application ! */

  /* Send WM_INITMENUPOPUP message only if TPM_NONOTIFY flag is not specified */
  if (!(Flags & TPM_NONOTIFY))
  {
      co_IntSendMessage(UserHMGetHandle(WndOwner), WM_INITMENUPOPUP,
                        (WPARAM) UserHMGetHandle(Item->spSubMenu),
                         MAKELPARAM(Menu->iItem, IS_SYSTEM_MENU(Menu)));
      if (VerifyWnd(WndOwner) == NULL)
          return Menu;
  }

  Index = Menu->iItem;
  if (Index == NO_SELECTED_ITEM || !(Item = MENU_ItemAt(Menu, Index)))
      return Menu;
  if (!(Item->spSubMenu) || (Item->fState & (MF_GRAYED | MF_DISABLED)))
      return Menu;

  //Rect = ItemInfo.Rect;
  Rect.left   = Item->xItem;
  Rect.top    = Item->yItem;
  Rect.right  = Item->cxItem; // Do this for now......
  Rect.bottom = Item->cyItem;

  pWnd = ValidateHwndNoErr(Menu->hWnd);
  if (!pWnd)
      return Menu;

  /* Grab the rect of our (entire) parent menu, so we can try to not overlap it */
  if (Menu->fFlags & MNF_POPUP)
  {
    if (!IntGetWindowRect(pWnd, &ParentRect))
    {
        ERR("No pWnd\n");
        ParentRect = Rect;
    }

    /* Ensure we can slightly overlap our parent */
    RECTL_vInflateRect(&ParentRect, -UserGetSystemMetrics(SM_CXEDGE) * 2, 0);
  }
  else
  {
    /* Inside the menu bar, we do not want to grab the entire window... */
    ParentRect = Rect;
    if (pWnd)
        RECTL_vOffsetRect(&ParentRect, pWnd->rcWindow.left, pWnd->rcWindow.top);
  }

  /* correct item if modified as a reaction to WM_INITMENUPOPUP message */
  if (!(Item->fState & MF_HILITE) || (!(Menu->fFlags & MNF_POPUP) && MENU_Themed(Menu)))
  {
      INT DpiLevel;

      if (Menu->fFlags & MNF_POPUP) Dc = UserGetDCEx(pWnd, NULL, DCX_USESTYLE);
      else Dc = UserGetDCEx(pWnd, 0, DCX_CACHE | DCX_WINDOW);
      DpiLevel = UserDpiBeginPhysicalDrawing(pWnd, Dc);

      NtGdiSelectFont(Dc, ghMenuFont);

      Item->fState |= MF_HILITE | MF_MOUSESELECT;
      UserRefObjectCo(pWnd, &WndRef);
      MENU_DrawMenuItem(pWnd, Menu, WndOwner, Dc, Index, Menu->cyMenu,
                       !(Menu->fFlags & MNF_POPUP), ODA_DRAWENTIRE);

      UserDpiEndDrawing(Dc, DpiLevel);
      UserReleaseDC(pWnd, Dc, FALSE);
      UserDerefObjectCo(pWnd);

      pWnd = ValidateHwndNoErr(Menu->hWnd);
      Item = MENU_ItemAt(Menu, Index);
      if (!pWnd || !Item || !Item->spSubMenu || Menu->iItem != Index || !VerifyWnd(WndOwner))
          return Menu;
  }

  if (!Item->yItem && !Item->xItem && !Item->cyItem && !Item->cxItem)
  {
      Item->xItem  = Rect.left; 
      Item->yItem  = Rect.top;  
      Item->cxItem = Rect.right; // Do this for now...... 
      Item->cyItem = Rect.bottom;
  }
  Item->fState |= MF_MOUSESELECT;

  if (IS_SYSTEM_MENU(Menu) && !(Menu->fFlags & MNF_POPUP))
  {
      MENU_InitSysMenuPopup(Item->spSubMenu, pWnd->style, pWnd->pcls->style, HTSYSMENU);

      NC_GetSysPopupPos(pWnd, &Rect);
      /* Ensure we do not overlap this */
      ParentRect = Rect;
      if (Flags & TPM_LAYOUTRTL) Rect.left = Rect.right;
      Rect.top = Rect.bottom;
      Rect.right = UserGetSystemMetrics(SM_CXSIZE);
      Rect.bottom = UserGetSystemMetrics(SM_CYSIZE);
  }
  else
  {
      IntGetWindowRect(pWnd, &Rect);
      if (Menu->fFlags & MNF_POPUP)
      {
          RECT rc;
          rc.left   = Item->xItem;
          rc.top    = Item->yItem;
          rc.right  = Item->cxItem;
          rc.bottom = Item->cyItem;

          MENU_AdjustMenuItemRect(Menu, &rc);

          /* The first item in the popup menu has to be at the
             same y position as the focused menu item */
          if(Flags & TPM_LAYOUTRTL)
             Rect.left += UserGetSystemMetrics(SM_CXDLGFRAME);
          else
             Rect.left += rc.right - UserGetSystemMetrics(SM_CXDLGFRAME);

          Rect.top += rc.top;
      }
      else
      {
          if(Flags & TPM_LAYOUTRTL)
              Rect.left += Rect.right - Item->xItem; //ItemInfo.Rect.left;
          else
              Rect.left += Item->xItem; //ItemInfo.Rect.left;
          Rect.top += Item->cyItem; //ItemInfo.Rect.bottom;
          Rect.right  = Item->cxItem - Item->xItem; //ItemInfo.Rect.right - ItemInfo.Rect.left;
          Rect.bottom = Item->cyItem - Item->yItem; //ItemInfo.Rect.bottom - ItemInfo.Rect.top;
      }
  }

  /* Next menu does not need to be shown vertical anymore */
  if (Menu->fFlags & MNF_POPUP)
      Flags &= (~TPM_VERTICAL);



  /* use default alignment for submenus */
  Flags &= ~(TPM_CENTERALIGN | TPM_RIGHTALIGN | TPM_VCENTERALIGN | TPM_BOTTOMALIGN);

  SubMenu = Item->spSubMenu;
  UserRefObjectCo(SubMenu, &SubRef);
  if (!MENU_InitPopup( WndOwner, SubMenu, Flags ))
  {
      IntDerefMenuObjectCo(SubMenu);
      return Menu;
  }
  SubMenu->fFlags = (SubMenu->fFlags & ~MNF_UNDERLINE) | (Menu->fFlags & MNF_UNDERLINE);

  MENU_ShowPopup( WndOwner, SubMenu, Menu->iItem, Flags,
                Rect.left, Rect.top, &ParentRect, FALSE);
  if (SelectFirst)
  {
      MENU_MoveSelection(WndOwner, SubMenu, ITEM_NEXT);
  }
  Item = MENU_ItemAt(Menu, Index);
  if (!Item || Item->spSubMenu != SubMenu)
  {
      IntDerefMenuObjectCo(SubMenu);
      return Menu;
  }
  IntDerefMenuObjectCo(SubMenu);
  return SubMenu;
}

static PMENU FASTCALL MENU_ShowSubPopup(PWND WndOwner, PMENU Menu, BOOL SelectFirst, UINT Flags)
{
  USER_REFERENCE_ENTRY MenuRef, OwnerRef;
  HMENU hMenu;
  PMENU Shown;

  if (!Menu) return Menu;

  hMenu = UserHMGetHandle(Menu);
  UserRefObjectCo(WndOwner, &OwnerRef);
  UserRefObjectCo(Menu, &MenuRef);
  Shown = MENU_ShowItemPopup(WndOwner, Menu, SelectFirst, Flags);
  IntDerefMenuObjectCo(Menu);
  UserDerefObjectCo(WndOwner);
  return UserObjectInDestroy(hMenu) ? NULL : Shown;
}

/***********************************************************************
 *           MenuExecFocusedItem
 *
 * Execute a menu item (for instance when user pressed Enter).
 * Return the wID of the executed item. Otherwise, -1 indicating
 * that no menu item was executed, -2 if a popup is shown;
 * Have to receive the flags for the TrackPopupMenu options to avoid
 * sending unwanted message.
 *
 */
static INT FASTCALL MENU_ExecFocusedItem(MTRACKER *pmt, PMENU Menu, UINT Flags)
{
  PITEM Item;

  TRACE("%p menu=%p\n", pmt, Menu);

  if (!Menu || Menu->iItem == NO_SELECTED_ITEM || !(Item = MENU_ItemAt(Menu, Menu->iItem)))
  {
      return -1;
  }

  TRACE("%p %08x %p\n", Menu, Item->wID, Item->spSubMenu);

  if (!(Item->spSubMenu))
  {
      if (!(Item->fState & (MF_GRAYED | MF_DISABLED)) && !(Item->fType & MF_SEPARATOR))
      {
          /* If TPM_RETURNCMD is set you return the id, but
            do not send a message to the owner */
          UINT Index = Menu->iItem, Id = Item->wID;

          if (!(Flags & TPM_RETURNCMD))
          {
              if (Menu->fFlags & MNF_SYSMENU)
              {
                  UserPostMessage(UserHMGetHandle(pmt->OwnerWnd), WM_SYSCOMMAND, Id,
                               MAKELPARAM((SHORT) pmt->Pt.x, (SHORT) pmt->Pt.y));
              }
              else
              {
                  DWORD dwStyle = ((Menu->fFlags & MNS_STYLE_MASK) | ( pmt->TopMenu ? (pmt->TopMenu->fFlags & MNS_STYLE_MASK) : 0) );
                  HMENU hMenu = UserHMGetHandle(Menu);
                  HWND hOwner = UserHMGetHandle(pmt->OwnerWnd);
                  PWND pwndMenu = (Menu->fFlags & MNF_POPUP) ? ValidateHwndNoErr(Menu->hWnd) : NULL;

                  if (pwndMenu)
                      IntNotifyWinEvent(EVENT_OBJECT_INVOKED, pwndMenu, OBJID_MENU,
                                        (dwStyle & MNS_NOTIFYBYPOS) ? Index : Id, 0);

                  if (dwStyle & MNS_NOTIFYBYPOS)
                      UserPostMessage(hOwner, WM_MENUCOMMAND, Index, (LPARAM)hMenu);
                  else
                      UserPostMessage(hOwner, WM_COMMAND, Id, 0);
              }
          }
          return Id;
      }
  }
  else
  {
      MENU_SetCurrentMenu(pmt, MENU_ShowSubPopup(pmt->OwnerWnd, Menu, TRUE, Flags));
      return -2;
  }

  return -1;
}

static VOID
MENU_SetTopMenu(MTRACKER *pmt, PMENU Menu)
{
  PMENU OldMenu = pmt->TopMenu;

  ASSERT(UserIsEnteredExclusive());
  ASSERT(pmt->TopRef.obj == OldMenu);

  UserReferenceObject(Menu);
  pmt->TopMenu = Menu;
  pmt->hTopMenu = UserHMGetHandle(Menu);
  pmt->TopRef.obj = Menu;
  IntReleaseSubMenu(OldMenu, FALSE);
}

/***********************************************************************
 *           MenuSwitchTracking
 *
 * Helper function for menu navigation routines.
 */
static void FASTCALL MENU_SwitchTracking(MTRACKER* pmt, PMENU PtMenu, UINT Index, UINT wFlags)
{
  USER_REFERENCE_ENTRY OwnerRef, PtRef, TopRef;
  PWND Owner = pmt->OwnerWnd;
  PMENU TopMenu = pmt->TopMenu;

  TRACE("%x menu=%x 0x%04x\n", pmt, PtMenu, Index);

  UserRefObjectCo(Owner, &OwnerRef);
  UserRefObjectCo(TopMenu, &TopRef);
  UserRefObjectCo(PtMenu, &PtRef);

  if ( pmt->TopMenu != PtMenu &&
      !((PtMenu->fFlags | pmt->TopMenu->fFlags) & MNF_POPUP) )
  {
      /* both are top level menus (system and menu-bar) */
      MENU_HideSubPopups(pmt->OwnerWnd, pmt->TopMenu, FALSE, wFlags);
      MENU_SelectItem(pmt->OwnerWnd, pmt->TopMenu, NO_SELECTED_ITEM, FALSE, NULL);
      MENU_SetTopMenu(pmt, PtMenu);
  }
  else
  {
      MENU_HideSubPopups(pmt->OwnerWnd, PtMenu, FALSE, wFlags);
  }

  MENU_SelectItem(pmt->OwnerWnd, PtMenu, Index, TRUE, NULL);
  IntDerefMenuObjectCo(PtMenu);
  IntDerefMenuObjectCo(TopMenu);
  UserDerefObjectCo(Owner);
}

/***********************************************************************
 *           MenuButtonDown
 *
 * Return TRUE if we can go on with menu tracking.
 */
static BOOL FASTCALL MENU_ButtonDown(MTRACKER* pmt, PMENU PtMenu, UINT Flags)
{
  TRACE("%x PtMenu=%p\n", pmt, PtMenu);

  if (PtMenu)
  {
      UINT id = 0;
      PITEM item;
      
      // Special check for the icon system menu
      if (IS_SYSTEM_MENU(PtMenu) && !(PtMenu->fFlags & MNF_POPUP))
      {
         item = PtMenu->rgItems;
      }
      else
      {
         item = MENU_FindItemByCoords( PtMenu, pmt->Pt, &id );
      }

      if (item)
      {
          if (PtMenu->iItem != id)
          {
              HMENU hPtMenu = UserHMGetHandle(PtMenu);

              MENU_SwitchTracking(pmt, PtMenu, id, Flags);
              if (!MENU_IsAlive(PtMenu, hPtMenu) || ValidateHwndNoErr(pmt->hOwnerWnd) != pmt->OwnerWnd ||
                  !(item = MENU_ItemAt(PtMenu, id)))
                  return FALSE;
          }

          /* If the popup menu is not already "popped" */
          if (!(item->fState & MF_MOUSESELECT))
          {
              PtMenu->TimeToHide = FALSE;
              MENU_SetCurrentMenu(pmt, MENU_ShowSubPopup(pmt->OwnerWnd, PtMenu, FALSE, Flags));
          }

          return TRUE;
      }
      /* Else the click was on the menu bar, finish the tracking */
  }
  return FALSE;
}

/***********************************************************************
 *           MenuButtonUp
 *
 * Return the value of MenuExecFocusedItem if
 * the selected item was not a popup. Else open the popup.
 * A -1 return value indicates that we go on with menu tracking.
 *
 */
static INT FASTCALL MENU_ButtonUp(MTRACKER *pmt, PMENU PtMenu, UINT Flags)
{
  TRACE("%p pmenu=%x\n", pmt, PtMenu);

  if (PtMenu)
  {
      UINT Id = 0;
      ITEM *item;
      
      // Special check for the icon system menu
      if (IS_SYSTEM_MENU(PtMenu) && !(PtMenu->fFlags & MNF_POPUP))
      {
          item = PtMenu->rgItems;
      }
      else
      {
          item = MENU_FindItemByCoords( PtMenu, pmt->Pt, &Id );
      }

      if (item && ( PtMenu->iItem == Id))
      {
          if (!(item->spSubMenu))
          {
              INT ExecutedMenuId = MENU_ExecFocusedItem( pmt, PtMenu, Flags);
              if (ExecutedMenuId == -1 || ExecutedMenuId == -2) return -1;
              return ExecutedMenuId;
          }

          /* If we are dealing with the menu bar                  */
          /* and this is a click on an already "popped" item:     */
          /* Stop the menu tracking and close the opened submenus */
          if (pmt->TopMenu == PtMenu && PtMenu->TimeToHide)
          {
              return 0;
          }
      }
      if ( IntGetMenu(PtMenu->hWnd) == PtMenu )
      {
          PtMenu->TimeToHide = TRUE;
      }
  }
  return -1;
}

/***********************************************************************
 *           MenuPtMenu
 *
 * Walks menu chain trying to find a menu pt maps to.
 */
static PMENU FASTCALL MENU_PtMenu(PMENU menu, POINT pt)
{
  PITEM pItem;
  PMENU ret = NULL;

  if (!menu) return NULL;

  /* try subpopup first (if any) */
  if (menu->iItem != NO_SELECTED_ITEM)
  {
     pItem = MENU_ItemAt(menu, menu->iItem);
     if ( pItem && pItem->spSubMenu && pItem->fState & MF_MOUSESELECT)
     {
        ret = MENU_PtMenu( pItem->spSubMenu, pt);
     }
  }

  /* check the current window (avoiding WM_HITTEST) */
  if (!ret)
  {
     PWND pWnd = ValidateHwndNoErr(menu->hWnd);
     INT ht = GetNCHitEx(pWnd, pt);
     if ( menu->fFlags & MNF_POPUP )
     {
        if (ht != HTNOWHERE && ht != HTERROR) ret = menu;
     }
     else if (ht == HTSYSMENU)
        ret = get_win_sys_menu(menu->hWnd);
     else if (ht == HTMENU)
        ret = IntGetMenu( menu->hWnd );
  }
  return ret;
}

/***********************************************************************
 *           MenuMouseMove
 *
 * Return TRUE if we can go on with menu tracking.
 */
static BOOL FASTCALL MENU_MouseMove(MTRACKER *pmt, PMENU PtMenu, UINT Flags)
{
  UINT Index = NO_SELECTED_ITEM;

  if ( PtMenu )
      MENU_FindItemByCoords( PtMenu, pmt->Pt, &Index );

  if (Index == NO_SELECTED_ITEM)
  {
      MENU_SelectItem(pmt->OwnerWnd, pmt->CurrentMenu, NO_SELECTED_ITEM, TRUE, pmt->TopMenu);
  }
  else if (PtMenu->iItem != Index)
  {
      HMENU hPtMenu = UserHMGetHandle(PtMenu);

      MENU_SwitchTracking(pmt, PtMenu, Index, Flags);
      if (!MENU_IsAlive(PtMenu, hPtMenu) || ValidateHwndNoErr(pmt->hOwnerWnd) != pmt->OwnerWnd)
          return FALSE;
      MENU_SetCurrentMenu(pmt, MENU_ShowSubPopup(pmt->OwnerWnd, PtMenu, FALSE, Flags));
  }
  return TRUE;
}

/***********************************************************************
 *           MenuGetSubPopup
 *
 * Return the handle of the selected sub-popup menu (if any).
 */
static PMENU MENU_GetSubPopup( PMENU menu )
{
    ITEM *item;

    if ((!menu) || (menu->iItem == NO_SELECTED_ITEM)) return 0;

    item = MENU_ItemAt(menu, menu->iItem);
    if (item && (item->spSubMenu) && (item->fState & MF_MOUSESELECT))
    {
       return item->spSubMenu;
    }
    return 0;
}

/***********************************************************************
 *           MenuDoNextMenu
 *
 * NOTE: WM_NEXTMENU documented in Win32 is a bit different.
 */
static LRESULT FASTCALL MENU_DoNextMenu(MTRACKER* pmt, UINT Vk, UINT wFlags)
{
    BOOL atEnd = FALSE;

    /* When skipping left, we need to do something special after the
       first menu.                                                  */
    if (Vk == VK_LEFT && pmt->TopMenu->iItem == 0)
    {
        atEnd = TRUE;
    }
    /* When skipping right, for the non-system menu, we need to
       handle the last non-special menu item (ie skip any window
       icons such as MDI maximize, restore or close)             */
    else if ((Vk == VK_RIGHT) && !IS_SYSTEM_MENU(pmt->TopMenu))
    {
        UINT i = pmt->TopMenu->iItem + 1;
        while (i < pmt->TopMenu->cItems) {
            if ((pmt->TopMenu->rgItems[i].wID >= SC_SIZE &&
                 pmt->TopMenu->rgItems[i].wID <= SC_RESTORE)) {
                i++;
            } else break;
        }
        if (i == pmt->TopMenu->cItems) {
            atEnd = TRUE;
        }
    }
    /* When skipping right, we need to cater for the system menu */
    else if ((Vk == VK_RIGHT) && IS_SYSTEM_MENU(pmt->TopMenu))
    {
        if (pmt->TopMenu->iItem == (pmt->TopMenu->cItems - 1)) {
            atEnd = TRUE;
        }
    }

   if ( atEnd )
   {
      MDINEXTMENU NextMenu;
      PMENU MenuTmp;
      PWND pwndTemp;
      HMENU hNewMenu;
      HWND hNewWnd;
      UINT Id = 0;

      MenuTmp = (IS_SYSTEM_MENU(pmt->TopMenu)) ? co_IntGetSubMenu(pmt->TopMenu, 0) : pmt->TopMenu;
      if (!MenuTmp) return FALSE;
      NextMenu.hmenuIn = UserHMGetHandle(MenuTmp);
      NextMenu.hmenuNext = NULL;
      NextMenu.hwndNext = NULL;
      co_IntSendMessage(UserHMGetHandle(pmt->OwnerWnd), WM_NEXTMENU, Vk, (LPARAM) &NextMenu);
      if (!MENU_IsTrackerAlive(pmt)) return FALSE;

      TRACE("%p [%p] -> %p [%p]\n",
             pmt->CurrentMenu, pmt->OwnerWnd, NextMenu.hmenuNext, NextMenu.hwndNext );

      if (NULL == NextMenu.hmenuNext || NULL == NextMenu.hwndNext)
      {
          hNewWnd = UserHMGetHandle(pmt->OwnerWnd);
          if (IS_SYSTEM_MENU(pmt->TopMenu))
          {
              /* switch to the menu bar */

              if (pmt->OwnerWnd->style & WS_CHILD || !(MenuTmp = IntGetMenu(hNewWnd))) return FALSE;

              if (Vk == VK_LEFT)
              {
                  Id = MenuTmp->cItems ? MenuTmp->cItems - 1 : 0;
   
                  /* Skip backwards over any system predefined icons,
                     eg. MDI close, restore etc icons                 */
                   while ((Id > 0) &&
                          (MenuTmp->rgItems[Id].wID >= SC_SIZE &&
                           MenuTmp->rgItems[Id].wID <= SC_RESTORE)) Id--;
 
              }
              hNewMenu = UserHMGetHandle(MenuTmp);
          }
          else if (pmt->OwnerWnd->style & WS_SYSMENU)
          {
              /* switch to the system menu */
              MenuTmp = get_win_sys_menu(hNewWnd);
              if (MenuTmp) hNewMenu = UserHMGetHandle(MenuTmp);
              else hNewMenu = NULL;
          }
          else
              return FALSE;
      }
      else    /* application returned a new menu to switch to */
      {
          hNewMenu = NextMenu.hmenuNext;
          hNewWnd = NextMenu.hwndNext;

          if ((MenuTmp = UserGetMenuObject(hNewMenu)) && (pwndTemp = ValidateHwndNoErr(hNewWnd)))
          {
              if ( pwndTemp->style & WS_SYSMENU && (get_win_sys_menu(hNewWnd) == MenuTmp) )
              {
                  /* get the real system menu */
                  MenuTmp = get_win_sys_menu(hNewWnd);
                  hNewMenu = UserHMGetHandle(MenuTmp);
              }
              else if (pwndTemp->style & WS_CHILD || IntGetMenu(hNewWnd) != MenuTmp)
              {
                  /* FIXME: Not sure what to do here;
                   * perhaps try to track NewMenu as a popup? */

                  WARN(" -- got confused.\n");
                  return FALSE;
              }
          }
          else return FALSE;
      }

      if (hNewMenu != UserHMGetHandle(pmt->TopMenu))
      {
          MENU_SelectItem(pmt->OwnerWnd, pmt->TopMenu, NO_SELECTED_ITEM, FALSE, 0 );
          if (!MENU_IsTrackerAlive(pmt)) return FALSE;

          if (pmt->CurrentMenu != pmt->TopMenu)
              MENU_HideSubPopups(pmt->OwnerWnd, pmt->TopMenu, FALSE, wFlags);
          if (!MENU_IsTrackerAlive(pmt)) return FALSE;
      }

      if (hNewWnd != UserHMGetHandle(pmt->OwnerWnd))
      {
          PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
          pwndTemp = ValidateHwndNoErr(hNewWnd);
          if (!pwndTemp) return FALSE;
          pmt->OwnerWnd = pwndTemp;
          pmt->hOwnerWnd = hNewWnd;
          ///// Use thread pms!!!!
          MsqSetStateWindow(pti, MSQ_STATE_MENUOWNER, hNewWnd);
          pti->MessageQueue->QF_flags &= ~QF_CAPTURELOCKED;
          co_UserSetCapture(UserHMGetHandle(pmt->OwnerWnd));
          pti->MessageQueue->QF_flags |= QF_CAPTURELOCKED;
      }

      MenuTmp = UserGetMenuObject(hNewMenu);
      if (!MenuTmp || !MENU_IsTrackerAlive(pmt)) return FALSE;
      MENU_SetTopMenu(pmt, MenuTmp);
      MENU_SetCurrentMenu(pmt, MenuTmp); /* all subpopups are hidden */
      MENU_SelectItem(pmt->OwnerWnd, pmt->TopMenu, Id, TRUE, 0);

      return TRUE;
   }
   return FALSE;
}

/***********************************************************************
 *           MenuSuspendPopup
 *
 * The idea is not to show the popup if the next input message is
 * going to hide it anyway.
 */
static BOOL FASTCALL MENU_SuspendPopup(MTRACKER* pmt, UINT uMsg)
{
    MSG msg;

    msg.hwnd = UserHMGetHandle(pmt->OwnerWnd); ////// ? silly wine'isms?

    co_IntGetPeekMessage( &msg, 0, uMsg, uMsg, PM_NOYIELD | PM_REMOVE, FALSE);
    pmt->TrackFlags |= TF_SKIPREMOVE;

    switch( uMsg )
    {
    case WM_KEYDOWN:
        co_IntGetPeekMessage( &msg, 0, 0, 0, PM_NOYIELD | PM_NOREMOVE, FALSE);
        if( msg.message == WM_KEYUP || msg.message == WM_PAINT )
        {
            co_IntGetPeekMessage( &msg, 0, 0, 0, PM_NOYIELD | PM_REMOVE, FALSE);
            co_IntGetPeekMessage( &msg, 0, 0, 0, PM_NOYIELD | PM_NOREMOVE, FALSE);
            if( msg.message == WM_KEYDOWN &&
                (msg.wParam == VK_LEFT || msg.wParam == VK_RIGHT))
            {
                 pmt->TrackFlags |= TF_SUSPENDPOPUP;
                 return TRUE;
            }
        }
        break;
    }
    /* failures go through this */
    pmt->TrackFlags &= ~TF_SUSPENDPOPUP;
    return FALSE;
}

/***********************************************************************
 *           MenuKeyEscape
 *
 * Handle a VK_ESCAPE key event in a menu.
 */
static BOOL FASTCALL MENU_KeyEscape(MTRACKER *pmt, UINT Flags)
{
  BOOL EndMenu = TRUE;

  if (pmt->CurrentMenu != pmt->TopMenu)
  {
      if (pmt->CurrentMenu && (pmt->CurrentMenu->fFlags & MNF_POPUP))
      {
          PMENU MenuPrev, MenuTmp;
          HMENU hMenuPrev;

          MenuPrev = MenuTmp = pmt->TopMenu;

          /* close topmost popup */
          while (MenuTmp && MenuTmp != pmt->CurrentMenu)
          {
              MenuPrev = MenuTmp;
              MenuTmp = MENU_GetSubPopup(MenuPrev);
          }

          hMenuPrev = UserHMGetHandle(MenuPrev);
          MENU_HideSubPopups(pmt->OwnerWnd, MenuPrev, TRUE, Flags);
          if (!MENU_IsAlive(MenuPrev, hMenuPrev)) return TRUE;
          MENU_SetCurrentMenu(pmt, MenuPrev);
          EndMenu = FALSE;
      }
  }

  return EndMenu;
}

/***********************************************************************
 *           MenuKeyLeft
 *
 * Handle a VK_LEFT key event in a menu.
 */
static void FASTCALL MENU_KeyLeft(MTRACKER* pmt, UINT Flags, UINT msg)
{
  PMENU MenuTmp, MenuPrev;
  UINT PrevCol;
  HMENU hMenuPrev;

  MenuPrev = MenuTmp = pmt->TopMenu;

  /* Try to move 1 column left (if possible) */
  if ( (PrevCol = MENU_GetStartOfPrevColumn(pmt->CurrentMenu)) != NO_SELECTED_ITEM)
  {
     MENU_SelectItem(pmt->OwnerWnd, pmt->CurrentMenu, PrevCol, TRUE, 0);
     return;
  }

  /* close topmost popup */
  while (MenuTmp && MenuTmp != pmt->CurrentMenu)
  {
      MenuPrev = MenuTmp;
      MenuTmp = MENU_GetSubPopup(MenuPrev);
  }

  hMenuPrev = UserHMGetHandle(MenuPrev);
  MENU_HideSubPopups(pmt->OwnerWnd, MenuPrev, TRUE, Flags);
  if (!MENU_IsAlive(MenuPrev, hMenuPrev)) return;
  MENU_SetCurrentMenu(pmt, MenuPrev);

  if ((MenuPrev == pmt->TopMenu) && !(pmt->TopMenu->fFlags & MNF_POPUP))
  {
      /* move menu bar selection if no more popups are left */

      if (!MENU_IsTrackerAlive(pmt)) return;
      if (!MENU_DoNextMenu(pmt, VK_LEFT, Flags) && MENU_IsTrackerAlive(pmt))
          MENU_MoveSelection(pmt->OwnerWnd, pmt->TopMenu, ITEM_PREV);
      if (!MENU_IsTrackerAlive(pmt)) return;

      if (MenuPrev != MenuTmp || pmt->TrackFlags & TF_SUSPENDPOPUP)
      {
          /* A sublevel menu was displayed - display the next one
           * unless there is another displacement coming up */

          if (!MENU_SuspendPopup(pmt, msg) && MENU_IsTrackerAlive(pmt))
              MENU_SetCurrentMenu(pmt, MENU_ShowSubPopup(pmt->OwnerWnd, pmt->TopMenu,
                                                 TRUE, Flags));
      }
  }
}

/***********************************************************************
 *           MenuKeyRight
 *
 * Handle a VK_RIGHT key event in a menu.
 */
static void FASTCALL MENU_KeyRight(MTRACKER *pmt, UINT Flags, UINT msg)
{
    PMENU menutmp;
    UINT NextCol;

    TRACE("MenuKeyRight called, cur %p, top %p.\n",
         pmt->CurrentMenu, pmt->TopMenu);

    if ((pmt->TopMenu->fFlags & MNF_POPUP) || (pmt->CurrentMenu != pmt->TopMenu))
    {
      /* If already displaying a popup, try to display sub-popup */

      menutmp = pmt->CurrentMenu;
      MENU_SetCurrentMenu(pmt, MENU_ShowSubPopup(pmt->OwnerWnd, menutmp, TRUE, Flags));

      /* if subpopup was displayed then we are done */
      if (menutmp != pmt->CurrentMenu || !MENU_IsTrackerAlive(pmt)) return;
    }

    /* Check to see if there's another column */
    if ( (NextCol = MENU_GetStartOfNextColumn(pmt->CurrentMenu)) != NO_SELECTED_ITEM)
    {
       TRACE("Going to %d.\n", NextCol);
       MENU_SelectItem(pmt->OwnerWnd, pmt->CurrentMenu, NextCol, TRUE, 0);
       return;
    }

    if (!(pmt->TopMenu->fFlags & MNF_POPUP)) /* menu bar tracking */
    {
       if (pmt->CurrentMenu != pmt->TopMenu)
       {
          MENU_HideSubPopups(pmt->OwnerWnd, pmt->TopMenu, FALSE, Flags);
          if (!MENU_IsAlive(pmt->TopMenu, pmt->hTopMenu)) return;
          MENU_SetCurrentMenu(pmt, pmt->TopMenu);
          menutmp = pmt->TopMenu;
       }
       else
       {
          menutmp = NULL;
       }

       /* try to move to the next item */
       if (!MENU_IsTrackerAlive(pmt)) return;
       if ( !MENU_DoNextMenu(pmt, VK_RIGHT, Flags) && MENU_IsTrackerAlive(pmt))
           MENU_MoveSelection(pmt->OwnerWnd, pmt->TopMenu, ITEM_NEXT);
       if (!MENU_IsTrackerAlive(pmt)) return;

       if ( menutmp || pmt->TrackFlags & TF_SUSPENDPOPUP )
       {
           if ( !MENU_SuspendPopup(pmt, msg) && MENU_IsTrackerAlive(pmt) )
               MENU_SetCurrentMenu(pmt, MENU_ShowSubPopup(pmt->OwnerWnd, pmt->TopMenu, TRUE, Flags));
       }
    }
}

/***********************************************************************
 *           MenuTrackMenu
 *
 * Menu tracking code.
 */
static VOID FASTCALL MENU_EndTracking(MTRACKER *pmt, UINT wFlags)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
    PMENU TopMenu = pmt->TopMenu;
    PWND Owner = pmt->OwnerWnd;
    USER_REFERENCE_ENTRY TopRef, OwnerRef;

    if (pmt->TrackFlags & TF_ENDED) return;
    pmt->TrackFlags |= TF_ENDED;

    MsqSetStateWindow(pti, MSQ_STATE_MENUOWNER, NULL);
    pti->MessageQueue->QF_flags &= ~QF_CAPTURELOCKED;
    if (!MENU_IsAlive(TopMenu, pmt->hTopMenu) || ValidateHwndNoErr(pmt->hOwnerWnd) != Owner)
    {
        co_UserSetCapture(NULL);
        return;
    }
    UserRefObjectCo(Owner, &OwnerRef);
    UserRefObjectCo(TopMenu, &TopRef);
    if (VerifyMenu(pmt->TopMenu) && !(pmt->TopMenu->fFlags & MNF_POPUP) &&
        pmt->TopMenu->iItem != NO_SELECTED_ITEM && VerifyWnd(pmt->OwnerWnd))
    {
        IntNotifyWinEvent(EVENT_OBJECT_FOCUS, pmt->OwnerWnd, IS_SYSTEM_MENU(pmt->TopMenu) ? OBJID_SYSMENU : OBJID_MENU, CHILDID_SELF, 0);
    }
    co_UserSetCapture(NULL); /* release the capture */

    /* If dropdown is still painted and the close box is clicked on
       then the menu will be destroyed as part of the DispatchMessage above.
       This will then invalidate the menu handle in mt.hTopMenu. We should
       check for this first.  */
    if ( VerifyMenu( pmt->TopMenu ) )
    {
       if (VerifyWnd(pmt->OwnerWnd))
       {
           MENU_HideSubPopups(pmt->OwnerWnd, pmt->TopMenu, FALSE, wFlags);

           if (pmt->TopMenu->fFlags & MNF_POPUP)
           {
              PWND pwndTM = ValidateHwndNoErr(pmt->TopMenu->hWnd);
              if (pwndTM)
                 MENU_DestroyPopup(pwndTM);
              pmt->TopMenu->hWnd = NULL;

              if (!(wFlags & TPM_NONOTIFY))
              {
                 co_IntSendMessage( UserHMGetHandle(pmt->OwnerWnd), WM_UNINITMENUPOPUP, (WPARAM)UserHMGetHandle(pmt->TopMenu),
                                 MAKELPARAM(0, IS_SYSTEM_MENU(pmt->TopMenu) ? MF_SYSMENU : 0));
              }
            }
            MENU_SelectItem( pmt->OwnerWnd, pmt->TopMenu, NO_SELECTED_ITEM, FALSE, 0 );
            co_IntSendMessage( UserHMGetHandle(pmt->OwnerWnd), WM_MENUSELECT, MAKEWPARAM(0, 0xffff), 0 );
       }

       /* Reset the variable for hiding menu */
       pmt->TopMenu->TimeToHide = FALSE;
    }
    IntDerefMenuObjectCo(TopMenu);
    UserDerefObjectCo(Owner);
}

static BOOL
MENU_IsTrackingOver(MTRACKER *pmt, HWND CaptureWindow)
{
    ASSERT(UserIsEnteredExclusive());

    return (pmt->TrackFlags & TF_ENDED) ||
           !MENU_IsTrackerAlive(pmt) ||
           !ValidateHwndNoErr(pmt->CurrentMenu->hWnd) ||
           CaptureWindow != IntGetCapture();
}

static INT FASTCALL MENU_TrackMenu(PMENU pmenu, UINT wFlags, INT x, INT y,
                            PWND pwnd)
{
    MSG msg;
    BOOL fRemove;
    INT executedMenuId = -1;
    MTRACKER mt;
    HWND capture_win;
    PMENU pmMouse;
    BOOL enterIdleSent = FALSE;
    BOOL firstClick = TRUE;
    PWND pWnd;
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
    POINT ptMouseLast = gpsi->ptCursor;

    if (pti != pwnd->head.pti)
    {
       ERR("Not the same PTI!!!!\n");
    }

    mt.TrackFlags = 0;
    MENU_SetCurrentMenu(&mt, pmenu);
    mt.TopMenu = pmenu;
    mt.hTopMenu = pmenu ? UserHMGetHandle(pmenu) : NULL;
    if (pmenu)
        UserRefObjectCo(pmenu, &mt.TopRef);
    mt.OwnerWnd = pwnd;
    mt.hOwnerWnd = UserHMGetHandle(pwnd);
    mt.Pt.x = x;
    mt.Pt.y = y;

    TRACE("MTM : hmenu=%p flags=0x%08x (%d,%d) hwnd=%x\n",
         UserHMGetHandle(pmenu), wFlags, x, y, UserHMGetHandle(pwnd));

    pti->MessageQueue->QF_flags &= ~QF_ACTIVATIONCHANGE;

    if (wFlags & TPM_BUTTONDOWN)
    {
        /* Get the result in order to start the tracking or not */
        fRemove = MENU_ButtonDown( &mt, pmenu, wFlags );
        fInsideMenuLoop = fRemove && MENU_IsTrackerAlive(&mt);
    }

    if (wFlags & TF_ENDMENU) fInsideMenuLoop = FALSE;

    if (wFlags & TPM_POPUPMENU && pmenu->cItems == 0) // Tracking empty popup menu...
    {
       MsqSetStateWindow(pti, MSQ_STATE_MENUOWNER, NULL);
       pti->MessageQueue->QF_flags &= ~QF_CAPTURELOCKED;
       co_UserSetCapture(NULL); /* release the capture */
       IntDerefMenuObjectCo(mt.TopMenu);
       return 0;
    }

    capture_win = IntGetCapture();

    pActiveTracker = &mt;
    ActiveTrackThread = pti;
    ActiveTrackFlags = wFlags;

    while (fInsideMenuLoop)
    {
        BOOL ErrorExit = FALSE;
        if (!MENU_IsTrackerAlive(&mt)) /* sometimes happens if I do a window manager close */
           break;

        /* we have to keep the message in the queue until it's
         * clear that menu loop is not over yet. */

        for (;;)
        {
            if (co_IntGetPeekMessage( &msg, 0, 0, 0, PM_NOREMOVE, FALSE ))
            {
                if (!IntCallMsgFilter( &msg, MSGF_MENU )) break;
                if (!MENU_IsTrackerAlive(&mt))
                {
                   ErrorExit = TRUE;
                   break;
                }
                /* remove the message from the queue */
                co_IntGetPeekMessage( &msg, 0, msg.message, msg.message, PM_REMOVE, FALSE );
            }
            else
            {
                if (MENU_IsTrackingOver(&mt, capture_win))
                {
                   ErrorExit = TRUE; // Do not wait on dead windows, now win test_capture_4 works.
                   break;
                }

                if (!enterIdleSent)
                {
                  HWND win = mt.CurrentMenu->fFlags & MNF_POPUP ? mt.CurrentMenu->hWnd : NULL;
                  enterIdleSent = TRUE;
                  co_IntSendMessage( UserHMGetHandle(mt.OwnerWnd), WM_ENTERIDLE, MSGF_MENU, (LPARAM) win);
                  /* A message that waits now is not for a menu that has ended */
                  if (MENU_IsTrackingOver(&mt, capture_win))
                  {
                     ErrorExit = TRUE;
                     break;
                  }
                }
                co_IntWaitMessage(NULL, 0, 0);
            }
        }

        if (ErrorExit || !MENU_IsTrackerAlive(&mt)) break; // Gracefully dropout.

        /* check if EndMenu() tried to cancel us, by posting this message */
        if (msg.message == WM_CANCELMODE)
        {
            /* we are now out of the loop */
            fInsideMenuLoop = FALSE;

            /* remove the message from the queue */
            co_IntGetPeekMessage( &msg, 0, msg.message, msg.message, PM_REMOVE, FALSE );

            /* break out of internal loop, ala ESCAPE */
            break;
        }

        mt.Pt = msg.pt;

        if ( (msg.hwnd == mt.CurrentMenu->hWnd) || ((msg.message!=WM_TIMER) && (msg.message!=WM_SYSTIMER)) )
            enterIdleSent=FALSE;

        fRemove = FALSE;
        if ((msg.message >= WM_MOUSEFIRST) && (msg.message <= WM_MOUSELAST))
        {
            /*
             * Use the mouse coordinates in lParam instead of those in the MSG
             * struct to properly handle synthetic messages. They are already
             * in screen coordinates.
             */
            mt.Pt.x = (short)LOWORD(msg.lParam);
            mt.Pt.y = (short)HIWORD(msg.lParam);

            /* Find a menu for this mouse event */
            pmMouse = MENU_PtMenu( mt.TopMenu, mt.Pt );

            switch(msg.message)
            {
                /* no WM_NC... messages in captured state */

                case WM_RBUTTONDBLCLK:
                case WM_RBUTTONDOWN:
                     if (!(wFlags & TPM_RIGHTBUTTON))
                     {
                        if (!pmMouse) fInsideMenuLoop = FALSE;
                        break;
                     }
                    /* fall through */
                case WM_LBUTTONDBLCLK:
                case WM_LBUTTONDOWN:
                {
                    /* If the message belongs to the menu, removes it from the queue */
                    /* Else, end menu tracking */
                    pWnd = ValidateHwndNoErr(mt.TopMenu->hWnd);
                    /* Don't remove WM_LBUTTONDBLCLK to allow the closing of a window or program */
                    if (msg.message == WM_LBUTTONDBLCLK && GetNCHitEx(pWnd, mt.Pt) == HTSYSMENU)
                        fRemove = FALSE;
                    else
                        fRemove = MENU_ButtonDown(&mt, pmMouse, wFlags);

                    fInsideMenuLoop = fRemove;
                    if (msg.message == WM_RBUTTONDBLCLK)
                        fInsideMenuLoop = FALSE; // Must exit or loop forever
                    break;
                }

                case WM_RBUTTONUP:
                    if (!(wFlags & TPM_RIGHTBUTTON)) break;
                    /* fall through */
                case WM_LBUTTONUP:
                    /* Check if a menu was selected by the mouse */
                    if (pmMouse)
                    {
                        pWnd = ValidateHwndNoErr(mt.TopMenu->hWnd);
                        /* Exit system menu if system icon is clicked a second time */
                        if (!firstClick && GetNCHitEx(pWnd, mt.Pt) == HTSYSMENU)
                        {
                            fRemove = TRUE;
                            fInsideMenuLoop = FALSE;
                        }
                        else
                        {
                            /* End the loop if executedMenuId is an item ID */
                            /* or if the job was done (executedMenuId = 0). */
                            executedMenuId = MENU_ButtonUp( &mt, pmMouse, wFlags);
                            fRemove = (executedMenuId != -1);
                            fInsideMenuLoop = !fRemove;
                            firstClick = FALSE;
                        }
                    }
                    /* No menu was selected by the mouse */
                    /* if the function was called by TrackPopupMenu, continue
                       with the menu tracking. If not, stop it */
                    else
                        fInsideMenuLoop = ((wFlags & TPM_POPUPMENU) ? TRUE : FALSE);

                    break;

                case WM_MOUSEMOVE:
                    /* the selected menu item must be changed every time */
                    /* the mouse moves. */

                    if (mt.Pt.x == ptMouseLast.x && mt.Pt.y == ptMouseLast.y)
                        break;
                    ptMouseLast = mt.Pt;
                    if (pmMouse)
                        fInsideMenuLoop |= MENU_MouseMove( &mt, pmMouse, wFlags );

	    } /* switch(msg.message) - mouse */
        }
        else if ((msg.message >= WM_KEYFIRST) && (msg.message <= WM_KEYLAST))
        {
            fRemove = TRUE;  /* Keyboard messages are always removed */
            switch(msg.message)
            {
                case WM_KEYDOWN:
                case WM_SYSKEYDOWN:
                switch(msg.wParam)
                {
                    case VK_MENU:
                    case VK_F10:
                        fInsideMenuLoop = FALSE;
                        break;

                    case VK_HOME:
                    case VK_END:
                        MENU_SelectItem(mt.OwnerWnd, mt.CurrentMenu, NO_SELECTED_ITEM, FALSE, 0 );
                        if (MENU_IsTrackerAlive(&mt))
                            MENU_MoveSelection(mt.OwnerWnd, mt.CurrentMenu, VK_HOME == msg.wParam ? ITEM_NEXT : ITEM_PREV);
                        break;

                    case VK_UP:
                    case VK_DOWN: /* If on menu bar, pull-down the menu */
                        if (!(mt.CurrentMenu->fFlags & MNF_POPUP))
                            MENU_SetCurrentMenu(&mt, MENU_ShowSubPopup(mt.OwnerWnd, mt.TopMenu, TRUE, wFlags));
                        else      /* otherwise try to move selection */
                            MENU_MoveSelection(mt.OwnerWnd, mt.CurrentMenu, (msg.wParam == VK_UP)? ITEM_PREV : ITEM_NEXT );
                        break;

                    case VK_LEFT:
                        MENU_KeyLeft( &mt, wFlags, msg.message );
                        break;

                    case VK_RIGHT:
                        MENU_KeyRight( &mt, wFlags, msg.message );
                        break;

                    case VK_ESCAPE:
                        fInsideMenuLoop = !MENU_KeyEscape(&mt, wFlags);
                        break;

                    case VK_F1:
                    {
                        HELPINFO hi;
                        hi.cbSize = sizeof(HELPINFO);
                        hi.iContextType = HELPINFO_MENUITEM;
                        if (mt.CurrentMenu->iItem == NO_SELECTED_ITEM || !MENU_ItemAt(mt.CurrentMenu, mt.CurrentMenu->iItem))
                            hi.iCtrlId = 0;
                        else
                            hi.iCtrlId = mt.CurrentMenu->rgItems[mt.CurrentMenu->iItem].wID;
                        hi.hItemHandle = UserHMGetHandle(mt.CurrentMenu);
                        hi.dwContextId = pmenu->dwContextHelpId;
                        hi.MousePos = msg.pt;
                        co_IntSendMessage( UserHMGetHandle(pwnd), WM_HELP, 0, (LPARAM)&hi);
                        break;
                    }

                    default:
                        IntTranslateKbdMessage(&msg, 0);
                        break;
                }
                break;  /* WM_KEYDOWN */

                case WM_CHAR:
                case WM_SYSCHAR:
                {
                    UINT pos;
                    BOOL fEndMenu;

                    if (msg.wParam == L'\r' || msg.wParam == L' ')
                    {
                        executedMenuId = MENU_ExecFocusedItem(&mt, mt.CurrentMenu, wFlags);
                        fEndMenu = (executedMenuId != -2);
                        fInsideMenuLoop = !fEndMenu;
                        break;
                    }

                    /* Hack to avoid control chars. */
                    /* We will find a better way real soon... */
                    if (msg.wParam < 32) break;

                    pos = MENU_FindItemByKey(mt.OwnerWnd, mt.CurrentMenu, LOWORD(msg.wParam), FALSE);

                    if (pos == (UINT)-2 || !MENU_IsTrackerAlive(&mt)) fInsideMenuLoop = FALSE;
                    else if (pos == (UINT)-1) UserPostMessage(hwndSAS, WM_LOGONNOTIFY, LN_MESSAGE_BEEP, 0); //MessageBeep(0);
                    else
                    {
                        MENU_SelectItem(mt.OwnerWnd, mt.CurrentMenu, pos, TRUE, 0);
                        executedMenuId = MENU_IsTrackerAlive(&mt) ? MENU_ExecFocusedItem(&mt, mt.CurrentMenu, wFlags) : 0;
                        fEndMenu = (executedMenuId != -2);
                        fInsideMenuLoop = !fEndMenu;
                    }
                }
                break;
            }  /* switch(msg.message) - kbd */
        }
        else
        {
            co_IntGetPeekMessage( &msg, 0, msg.message, msg.message, PM_REMOVE, FALSE );
            IntDispatchMessage( &msg );
            continue;
        }

        if (fInsideMenuLoop) fRemove = TRUE;

        /* finally remove message from the queue */

        if (fRemove && !(mt.TrackFlags & TF_SKIPREMOVE) )
            co_IntGetPeekMessage( &msg, 0, msg.message, msg.message, PM_REMOVE, FALSE );
        else mt.TrackFlags &= ~TF_SKIPREMOVE;
    }

    MENU_EndTracking(&mt, wFlags);
    pActiveTracker = NULL;
    ActiveTrackThread = NULL;
    if (mt.TopMenu)
        IntDerefMenuObjectCo(mt.TopMenu);

    EngSetLastError( ERROR_SUCCESS );
    /* The return value is only used by TrackPopupMenu */
    if (!(wFlags & TPM_RETURNCMD)) return TRUE;
    if (executedMenuId == -1) executedMenuId = 0;
    return executedMenuId;
}

/***********************************************************************
 *           MenuInitTracking
 */
static BOOL FASTCALL MENU_InitTracking(PWND pWnd, PMENU Menu, BOOL bPopup, UINT wFlags)
{
    HWND capture_win;
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

    TRACE("hwnd=%p hmenu=%p\n", UserHMGetHandle(pWnd), UserHMGetHandle(Menu));

    co_UserHideCaret(0);

    /* This makes the menus of applications built with Delphi work.
     * It also enables menus to be displayed in more than one window,
     * but there are some bugs left that need to be fixed in this case.
     */
    if (!bPopup)
    {
        Menu->hWnd = UserHMGetHandle(pWnd);
    }

    if (!top_popup) {
       top_popup = Menu->hWnd;
       top_popup_hmenu = UserHMGetHandle(Menu);
    }

    fInsideMenuLoop = TRUE;
    fInEndMenu = FALSE;
    fTrackingExited = FALSE;
    MENU_SetCues(Menu);

    /* Send WM_ENTERMENULOOP and WM_INITMENU message only if TPM_NONOTIFY flag is not specified */
    if (!(wFlags & TPM_NONOTIFY))
    {
       co_IntSendMessage( UserHMGetHandle(pWnd), WM_ENTERMENULOOP, bPopup && !(wFlags & TPM_SYSTEM_MENU), 0 );
    }

    //
    // Capture is set before calling WM_INITMENU and after WM_ENTERMENULOOP, see msg_menu.
    //
    capture_win = (wFlags & TPM_POPUPMENU) ? Menu->hWnd : UserHMGetHandle(pWnd);
    MsqSetStateWindow(pti, MSQ_STATE_MENUOWNER, capture_win); // 1
    co_UserSetCapture(capture_win);                           // 2
    pti->MessageQueue->QF_flags |= QF_CAPTURELOCKED; // Set the Q bits so noone can change this!

    co_IntSendMessage( UserHMGetHandle(pWnd), WM_SETCURSOR, (WPARAM)UserHMGetHandle(pWnd), HTCAPTION );

    if (!(wFlags & TPM_NONOTIFY))
    {
       co_IntSendMessage( UserHMGetHandle(pWnd), WM_INITMENU, (WPARAM)UserHMGetHandle(Menu), 0 );
       /* If an app changed/recreated menu bar entries in WM_INITMENU
        * menu sizes will be recalculated once the menu created/shown.
        */
    }

    IntNotifyWinEvent( EVENT_SYSTEM_MENUSTART,
                       pWnd,
                       bPopup ? OBJID_WINDOW : (Menu->fFlags & MNF_SYSMENU ? OBJID_SYSMENU : OBJID_MENU),
                       CHILDID_SELF, 0);
    return TRUE;
}

/***********************************************************************
 *           MenuExitTracking
 */
static BOOL FASTCALL MENU_ExitTracking(PWND pWnd, PMENU Menu, BOOL bPopup, UINT wFlags)
{
    TRACE("Exit Track hwnd=%p bPopup %d\n", UserHMGetHandle(pWnd), bPopup);

    if (fTrackingExited)
    {
        fTrackingExited = FALSE;
        return TRUE;
    }

    IntNotifyWinEvent( EVENT_SYSTEM_MENUEND,
                       pWnd,
                       (bPopup || !Menu) ? OBJID_WINDOW : (Menu->fFlags & MNF_SYSMENU ? OBJID_SYSMENU : OBJID_MENU),
                       CHILDID_SELF, 0);

    if (!(wFlags & TPM_NONOTIFY))
       co_IntSendMessage( UserHMGetHandle(pWnd), WM_EXITMENULOOP, bPopup && !(wFlags & TPM_SYSTEM_MENU), 0 );

    co_UserShowCaret(0);

    top_popup = 0;
    top_popup_hmenu = NULL;

    return TRUE;
}

/***********************************************************************
 *           MenuTrackMouseMenuBar
 *
 * Menu-bar tracking upon a mouse event. Called from NC_HandleSysCommand().
 */
VOID MENU_TrackMouseMenuBar( PWND pWnd, ULONG ht, POINT pt)
{
    PMENU pMenu = (ht == HTSYSMENU) ? IntGetSystemMenu(pWnd, FALSE) : IntGetMenu( UserHMGetHandle(pWnd) ); // See 74276 and CORE-12801
    UINT wFlags = TPM_BUTTONDOWN | TPM_LEFTALIGN | TPM_LEFTBUTTON | TPM_VERTICAL;

    TRACE("wnd=%p ht=0x%04x (%ld,%ld)\n", pWnd, ht, pt.x, pt.y);

    if (pWnd->ExStyle & WS_EX_LAYOUTRTL) wFlags |= TPM_LAYOUTRTL;
    if (VerifyMenu(pMenu))
    {
        USER_REFERENCE_ENTRY WndRef, MenuRef;
        /* map point to parent client coordinates */
        PWND Parent = UserGetAncestor(pWnd, GA_PARENT );
        if (Parent != UserGetDesktopWindow())
        {
            IntScreenToClient(Parent, &pt);
        }

        UserRefObjectCo(pWnd, &WndRef);
        UserRefObjectCo(pMenu, &MenuRef);
        MENU_InitTracking(pWnd, pMenu, FALSE, wFlags);
        IntDerefMenuObjectCo(pMenu);
        /* fetch the window menu again, it may have changed */
        pMenu = (ht == HTSYSMENU) ? get_win_sys_menu( UserHMGetHandle(pWnd) ) : IntGetMenu( UserHMGetHandle(pWnd) );
        if (pMenu)
        {
            UserRefObjectCo(pMenu, &MenuRef);
            MENU_TrackMenu(pMenu, wFlags, pt.x, pt.y, pWnd);
        }
        else
        {
            MENU_ReleaseCapture();
            fInsideMenuLoop = FALSE;
        }
        MENU_ExitTracking(pWnd, pMenu && VerifyMenu(pMenu) ? pMenu : NULL, FALSE, wFlags);
        if (pMenu)
            IntDerefMenuObjectCo(pMenu);
        UserDerefObjectCo(pWnd);
    }
}

/***********************************************************************
 *           MenuTrackKbdMenuBar
 *
 * Menu-bar tracking upon a keyboard event. Called from NC_HandleSysCommand().
 */
VOID MENU_TrackKbdMenuBar(PWND pwnd, UINT wParam, WCHAR wChar)
{
    UINT uItem = NO_SELECTED_ITEM;
    PMENU TrackMenu;
    UINT wFlags = TPM_LEFTALIGN | TPM_LEFTBUTTON;
    USER_REFERENCE_ENTRY WndRef, MenuRef;

    TRACE("hwnd %p wParam 0x%04x wChar 0x%04x\n", UserHMGetHandle(pwnd), wParam, wChar);

    /* find window that has a menu */

    while (!( (pwnd->style & (WS_CHILD | WS_POPUP)) != WS_CHILD ) )
        if (!(pwnd = UserGetAncestor( pwnd, GA_PARENT ))) return;

    /* check if we have to track a system menu */

    TrackMenu = IntGetMenu( UserHMGetHandle(pwnd) );
    if (!TrackMenu || (pwnd->style & WS_MINIMIZE) != 0 || wChar == ' ' )
    {
        if (!(pwnd->style & WS_SYSMENU)) return;
        TrackMenu = get_win_sys_menu( UserHMGetHandle(pwnd) );
        uItem = 0;
        wParam |= HTSYSMENU; /* prevent item lookup */
    }

    if (!VerifyMenu( TrackMenu )) return;

    UserRefObjectCo(pwnd, &WndRef);
    UserRefObjectCo(TrackMenu, &MenuRef);
    MENU_InitTracking( pwnd, TrackMenu, FALSE, wFlags );
    IntDerefMenuObjectCo(TrackMenu);

    /* fetch the window menu again, it may have changed */
    TrackMenu = (wParam & HTSYSMENU) ? get_win_sys_menu( UserHMGetHandle(pwnd) ) : IntGetMenu( UserHMGetHandle(pwnd) );
    if (!TrackMenu)
    {
        MENU_ReleaseCapture();
        fInsideMenuLoop = FALSE;
        MENU_ExitTracking(pwnd, NULL, FALSE, wFlags);
        UserDerefObjectCo(pwnd);
        return;
    }
    UserRefObjectCo(TrackMenu, &MenuRef);

    if( wChar && wChar != ' ' )
    {
        uItem = MENU_FindItemByKey( pwnd, TrackMenu, wChar, (wParam & HTSYSMENU) );
        if ( uItem >= (UINT)(-2) )
        {
            if( uItem == (UINT)(-1) ) UserPostMessage(hwndSAS, WM_LOGONNOTIFY, LN_MESSAGE_BEEP, 0); //MessageBeep(0);
            /* schedule end of menu tracking */
            wFlags |= TF_ENDMENU;
            goto track_menu;
        }
    }

    MENU_SelectItem( pwnd, TrackMenu, uItem, TRUE, 0 );

    if (!(wParam & HTSYSMENU) || wChar == ' ')
    {
        if( uItem == NO_SELECTED_ITEM )
            MENU_MoveSelection( pwnd, TrackMenu, ITEM_NEXT );
        else
            UserPostMessage( UserHMGetHandle(pwnd), WM_KEYDOWN, VK_RETURN, 0 );
    }

track_menu:
    MENU_TrackMenu( TrackMenu, wFlags, 0, 0, pwnd );
    MENU_ExitTracking( pwnd, VerifyMenu(TrackMenu) ? TrackMenu : NULL, FALSE, wFlags);
    IntDerefMenuObjectCo(TrackMenu);
    UserDerefObjectCo(pwnd);
}

BOOL FASTCALL
IntTrackPopupMenuEx(
    _Inout_ PMENU menu,
    _In_ UINT wFlags,
    _In_ INT x,
    _In_ INT y,
    _In_ PWND pWnd,
    _In_opt_ const TPMPARAMS *lpTpm)
{
    BOOL ret = FALSE;
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

    if (lpTpm && lpTpm->cbSize != sizeof(*lpTpm))
    {
        ERR("Invalid TPMPARAMS size: got %u, expected %zu\n", lpTpm->cbSize, sizeof(*lpTpm));
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (pti != pWnd->head.pti)
    {
       ERR("Must be the same pti!\n");
       return ret;
    }

    TRACE("hmenu %p flags %04x (%d,%d) hwnd %p lpTpm %p \n", //rect %s\n",
            UserHMGetHandle(menu), wFlags, x, y, UserHMGetHandle(pWnd), lpTpm); //,
            //lpTpm ? wine_dbgstr_rect( &lpTpm->rcExclude) : "-" );

    if (menu->hWnd && IntIsWindow(menu->hWnd))
    {
        EngSetLastError( ERROR_POPUP_ALREADY_ACTIVE );
        return FALSE;
    }

    if (MENU_InitPopup( pWnd, menu, wFlags ))
    {
       MENU_InitTracking(pWnd, menu, TRUE, wFlags);

       /* Send WM_INITMENUPOPUP message only if TPM_NONOTIFY flag is not specified */
       if (!(wFlags & TPM_NONOTIFY))
       {
          co_IntSendMessage( UserHMGetHandle(pWnd), WM_INITMENUPOPUP, (WPARAM) UserHMGetHandle(menu), MAKELPARAM(0, IS_SYSTEM_MENU(menu)));
       }

       if (menu->fFlags & MNF_SYSMENU)
          MENU_InitSysMenuPopup( menu, pWnd->style, pWnd->pcls->style, HTSYSMENU);

       if (MENU_ShowPopup(pWnd, menu, 0, wFlags | TPM_POPUPMENU, x, y, lpTpm ? &lpTpm->rcExclude : NULL, TRUE))
       {
          ret = MENU_TrackMenu( menu, wFlags | TPM_POPUPMENU, 0, 0, pWnd);
          MENU_ExitTracking(pWnd, menu, TRUE, wFlags);
       }
       else
       {
          IntNotifyWinEvent(EVENT_SYSTEM_MENUEND, pWnd, OBJID_WINDOW, CHILDID_SELF, 0);
          MsqSetStateWindow(pti, MSQ_STATE_MENUOWNER, NULL);
          pti->MessageQueue->QF_flags &= ~QF_CAPTURELOCKED;
          co_UserSetCapture(NULL); /* release the capture */
          if (!(wFlags & TPM_NONOTIFY))
             co_IntSendMessage(UserHMGetHandle(pWnd), WM_EXITMENULOOP, !(wFlags & TPM_SYSTEM_MENU), 0);
          co_UserShowCaret(0);
          top_popup = 0;
          top_popup_hmenu = NULL;
       }

       if (menu->hWnd)
       {
          PWND pwndM = ValidateHwndNoErr( menu->hWnd );
          if (pwndM) // wine hack around this with their destroy function.
          {
             if (!(pWnd->state & WNDS_DESTROYED))
                co_UserDestroyWindow( pwndM ); // Fix wrong error return.
          }
          menu->hWnd = 0;

          if (!(wFlags & TPM_NONOTIFY))
          {
             co_IntSendMessage( UserHMGetHandle(pWnd), WM_UNINITMENUPOPUP, (WPARAM)UserHMGetHandle(menu),
                                            MAKELPARAM(0, IS_SYSTEM_MENU(menu) ? MF_SYSMENU : 0));
          }
       }
    }
    return ret;
}

VOID FASTCALL
MenuFreePopup(PWND Wnd)
{
  PPOPUPMENU pPopupMenu = ((PMENUWND)Wnd)->ppopupmenu;

  ASSERT(UserIsEnteredExclusive());
  ASSERT(Wnd->fnid == FNID_MENU);
  ASSERT(pPopupMenu != NULL);
  ASSERT(pPopupMenu->spwndPopupMenu == Wnd);

  if (pPopupMenu->spmenu)
  {
     IntReleaseSubMenu(pPopupMenu->spmenu, FALSE);
  }
  DesktopHeapFree(Wnd->head.rpdesk, pPopupMenu);
  ((PMENUWND)Wnd)->ppopupmenu = NULL;
  Wnd->fnid = FNID_DESTROY;
}

//
// Menu Class Proc.
//
BOOL WINAPI
PopupMenuWndProc(
   PWND Wnd,
   UINT Message,
   WPARAM wParam,
   LPARAM lParam,
   LRESULT *lResult)
{
  PPOPUPMENU pPopupMenu = NULL;

  *lResult = 0;

  TRACE("PMWP : pwnd=%x msg=%d wp=0x%04lx lp=0x%08lx\n", Wnd, Message, wParam, lParam);

  if (Wnd)
  {
     if (!Wnd->fnid)
     {
        if (Message != WM_NCCREATE)
        {
           *lResult = IntDefWindowProc(Wnd, Message, wParam, lParam, FALSE);
           return TRUE;
        }
        if ((Wnd->state2 & WNDS2_WMCREATEMSGPROCESSED) ||
            Wnd->cbwndExtra < sizeof(MENUWND) - sizeof(WND))
        {
           ERR("Not a new menu window, extra bytes %lu\n", Wnd->cbwndExtra);
           return TRUE;
        }
        pPopupMenu = DesktopHeapAlloc( Wnd->head.rpdesk, sizeof(POPUPMENU) );
        if (pPopupMenu == NULL)
        {
            return TRUE;
        }
        RtlZeroMemory(pPopupMenu, sizeof(*pPopupMenu));
        pPopupMenu->posSelectedItem = NO_SELECTED_ITEM;
        pPopupMenu->spwndPopupMenu = Wnd;
        ((PMENUWND)Wnd)->ppopupmenu = pPopupMenu;
        Wnd->fnid = FNID_MENU;
        TRACE("Pop Up Menu is Setup! Msg %d\n",Message);
        *lResult = 1;
        return TRUE;
     }
     else
     {
        if (Wnd->fnid != FNID_MENU)
        {
           ERR("Wrong window class for Menu! fnid %x\n",Wnd->fnid);
           return TRUE;
        }
        pPopupMenu = ((PMENUWND)Wnd)->ppopupmenu;
        ASSERT(pPopupMenu != NULL);
        ASSERT(pPopupMenu->spwndPopupMenu == Wnd);
     }
  }

  switch(Message)
    {
    case WM_CREATE:
      {
        CREATESTRUCTW *cs = (CREATESTRUCTW *) lParam;
        if (!cs)
           break;
        pPopupMenu->spmenu = UserGetMenuObject(cs->lpCreateParams);
        if (pPopupMenu->spmenu)
        {
           UserReferenceObject(pPopupMenu->spmenu);
        }
        break;
      }

    case WM_MOUSEACTIVATE:  /* We don't want to be activated */
      *lResult = MA_NOACTIVATE;
      break;

    case WM_SHOWWINDOW:
      break;

    case WM_PAINT:
      {
        PAINTSTRUCT ps;
        INT DpiLevel;
        USER_REFERENCE_ENTRY Ref;

        UserRefObjectCo(Wnd, &Ref);
        IntBeginPaint(Wnd, &ps);
        if (Wnd->fnid == FNID_MENU)
        {
           DpiLevel = UserDpiBeginPhysicalDrawing(Wnd, ps.hdc);
           MENU_DrawPopupMenu(Wnd, ps.hdc, ((PMENUWND)Wnd)->ppopupmenu->spmenu);
           UserDpiEndDrawing(ps.hdc, DpiLevel);
        }
        IntEndPaint(Wnd, &ps);
        UserDerefObjectCo(Wnd);
        break;
      }

    case WM_PRINTCLIENT:
      {
         MENU_DrawPopupMenu( Wnd, (HDC)wParam, pPopupMenu->spmenu);
         break;
      }

    case WM_ERASEBKGND:
      *lResult = 1;
      break;

    case WM_DESTROY:
      /* zero out global pointer in case resident popup window was destroyed. */
      if (pPopupMenu)
      {
         if (UserHMGetHandle(Wnd) == top_popup)
         {
             top_popup = NULL;
             top_popup_hmenu = NULL;
         }
      }
      else
      {
         ERR("No Window Pop Up!\n");
      }
      break;

    case WM_NCDESTROY:
      MenuFreePopup(Wnd);
      break;

    case MM_SETMENUHANDLE: // wine'isms
    case MN_SETHMENU:
      {
        PMENU pmenu = UserGetMenuObject((HMENU)wParam);
        if (!pmenu)
        {
           ERR("Bad Menu Handle\n");
           break;
        }
        UserReferenceObject(pmenu);
        if (pPopupMenu->spmenu)
        {
           IntReleaseSubMenu(pPopupMenu->spmenu, FALSE);
        }
        pPopupMenu->spmenu = pmenu;
        break;
      }

    case MM_GETMENUHANDLE: // wine'isms
    case MN_GETHMENU:
         *lResult = (LRESULT)(pPopupMenu ? (pPopupMenu->spmenu ? UserHMGetHandle(pPopupMenu->spmenu) : NULL) : NULL);
         break;

    default:
      if (Message > MN_GETHMENU && Message < MN_GETHMENU+19)
      {
         ERR("Someone is passing unknown menu messages %d\n",Message);
      }
      TRACE("PMWP to IDWP %d\n",Message);
      *lResult = IntDefWindowProc(Wnd, Message, wParam, lParam, FALSE);
      break;
    }

  return TRUE;
}

BOOL FASTCALL
IntHiliteMenuItem(PWND WindowObject,
                  PMENU MenuObject,
                  UINT uItemHilite,
                  UINT uHilite)
{
   PITEM MenuItem;
   UINT uItem = uItemHilite;
   USER_REFERENCE_ENTRY Ref;

   if (!(MenuItem = MENU_FindItem( &MenuObject, &uItem, uHilite ))) return TRUE;

   if (!(uHilite & MF_HILITE))
   {
      MenuItem->fState &= ~MF_HILITE;
      if (MenuObject->iItem != (INT)uItem) return TRUE;
      UserRefObjectCo(MenuObject, &Ref);
      MENU_HideSubPopups( WindowObject, MenuObject, FALSE, 0 );
      MENU_SelectItem( WindowObject, MenuObject, NO_SELECTED_ITEM, FALSE, 0 );
      MenuObject->iItem = NO_SELECTED_ITEM;
      IntDerefMenuObjectCo(MenuObject);
      return TRUE;
   }
   MenuItem->fState |= MF_HILITE;
   if (MenuObject->iItem == (INT)uItem) return TRUE;
   UserRefObjectCo(MenuObject, &Ref);
   MENU_HideSubPopups( WindowObject, MenuObject, FALSE, 0 );
   MENU_SelectItem( WindowObject, MenuObject, uItem, TRUE, 0 );
   IntDerefMenuObjectCo(MenuObject);

   return TRUE; // Always returns true!!!!
}

BOOLEAN APIENTRY
intGetTitleBarInfo(PWND pWindowObject, PTITLEBARINFO bti)
{

    DWORD dwStyle = 0;
    DWORD dwExStyle = 0;
    BOOLEAN retValue = TRUE;

    if (bti->cbSize == sizeof(TITLEBARINFO))
    {
        RtlZeroMemory(&bti->rgstate[0],sizeof(DWORD)*(CCHILDREN_TITLEBAR+1));

        bti->rgstate[0] = STATE_SYSTEM_FOCUSABLE;

        dwStyle = pWindowObject->style;
        dwExStyle = pWindowObject->ExStyle;

        bti->rcTitleBar.top  = 0;
        bti->rcTitleBar.left = 0;
        bti->rcTitleBar.right  = pWindowObject->rcWindow.right - pWindowObject->rcWindow.left;
        bti->rcTitleBar.bottom = pWindowObject->rcWindow.bottom - pWindowObject->rcWindow.top;

        /* Is it iconiced ? */
        if ((dwStyle & WS_ICONIC)!=WS_ICONIC)
        {
            /* Remove frame from rectangle */
            if (HAS_THICKFRAME( dwStyle, dwExStyle ))
            {
                /* FIXME: Note this value should exists in pWindowObject for UserGetSystemMetrics(SM_CXFRAME) and UserGetSystemMetrics(SM_CYFRAME) */
                RECTL_vInflateRect( &bti->rcTitleBar, -UserGetSystemMetrics(SM_CXFRAME), -UserGetSystemMetrics(SM_CYFRAME) );
                RECTL_vInflateRect( &bti->rcTitleBar, -UserGetSystemMetrics(SM_CXPADDEDBORDER), -UserGetSystemMetrics(SM_CXPADDEDBORDER) );
            }
            else if ((dwStyle & WS_CAPTION) == WS_CAPTION && UserGetSystemMetrics(SM_CXPADDEDBORDER))
            {
                RECTL_vInflateRect( &bti->rcTitleBar, -(UserGetSystemMetrics(SM_CXFRAME) + UserGetSystemMetrics(SM_CXPADDEDBORDER)),
                                    -(UserGetSystemMetrics(SM_CYFRAME) + UserGetSystemMetrics(SM_CXPADDEDBORDER)) );
            }
            else if (HAS_DLGFRAME( dwStyle, dwExStyle ))
            {
                /* FIXME: Note this value should exists in pWindowObject for UserGetSystemMetrics(SM_CXDLGFRAME) and UserGetSystemMetrics(SM_CYDLGFRAME) */
                RECTL_vInflateRect( &bti->rcTitleBar, -UserGetSystemMetrics(SM_CXDLGFRAME), -UserGetSystemMetrics(SM_CYDLGFRAME));
            }
            else if (HAS_THINFRAME( dwStyle, dwExStyle))
            {
                /* FIXME: Note this value should exists in pWindowObject for UserGetSystemMetrics(SM_CXBORDER) and UserGetSystemMetrics(SM_CYBORDER) */
                RECTL_vInflateRect( &bti->rcTitleBar, -UserGetSystemMetrics(SM_CXBORDER), -UserGetSystemMetrics(SM_CYBORDER) );
            }

            /* We have additional border information if the window
             * is a child (but not an MDI child) */
            if ( (dwStyle & WS_CHILD)  &&
                 ((dwExStyle & WS_EX_MDICHILD) == 0 ) )
            {
                if (dwExStyle & WS_EX_CLIENTEDGE)
                {
                    /* FIXME: Note this value should exists in pWindowObject for UserGetSystemMetrics(SM_CXEDGE) and UserGetSystemMetrics(SM_CYEDGE) */
                    RECTL_vInflateRect (&bti->rcTitleBar, -UserGetSystemMetrics(SM_CXEDGE), -UserGetSystemMetrics(SM_CYEDGE));
                }

                if (dwExStyle & WS_EX_STATICEDGE)
                {
                    /* FIXME: Note this value should exists in pWindowObject for UserGetSystemMetrics(SM_CXBORDER) and UserGetSystemMetrics(SM_CYBORDER) */
                    RECTL_vInflateRect (&bti->rcTitleBar, -UserGetSystemMetrics(SM_CXBORDER), -UserGetSystemMetrics(SM_CYBORDER));
                }
            }
        }

        bti->rcTitleBar.top += pWindowObject->rcWindow.top;
        bti->rcTitleBar.left += pWindowObject->rcWindow.left;
        bti->rcTitleBar.right += pWindowObject->rcWindow.left;

        bti->rcTitleBar.bottom = bti->rcTitleBar.top;
        if (dwExStyle & WS_EX_TOOLWINDOW)
        {
            /* FIXME: Note this value should exists in pWindowObject for UserGetSystemMetrics(SM_CYSMCAPTION) */
            bti->rcTitleBar.bottom += UserGetSystemMetrics(SM_CYSMCAPTION);
        }
        else
        {
            /* FIXME: Note this value should exists in pWindowObject for UserGetSystemMetrics(SM_CYCAPTION) and UserGetSystemMetrics(SM_CXSIZE) */
            bti->rcTitleBar.bottom += UserGetSystemMetrics(SM_CYCAPTION);
            if (dwStyle & WS_SYSMENU)
                bti->rcTitleBar.left += UserGetSystemMetrics(SM_CYSIZE);
        }

        if (dwStyle & WS_CAPTION)
        {
            bti->rgstate[1] = STATE_SYSTEM_INVISIBLE;
            if (dwStyle & WS_SYSMENU)
            {
                if (!(dwStyle & (WS_MINIMIZEBOX|WS_MAXIMIZEBOX)))
                {
                    bti->rgstate[2] = STATE_SYSTEM_INVISIBLE;
                    bti->rgstate[3] = STATE_SYSTEM_INVISIBLE;
                }
                else
                {
                    if (!(dwStyle & WS_MINIMIZEBOX))
                    {
                        bti->rgstate[2] = STATE_SYSTEM_UNAVAILABLE;
                    }
                    if (!(dwStyle & WS_MAXIMIZEBOX))
                    {
                        bti->rgstate[3] = STATE_SYSTEM_UNAVAILABLE;
                    }
                }

                if (!(dwExStyle & WS_EX_CONTEXTHELP))
                {
                    bti->rgstate[4] = STATE_SYSTEM_INVISIBLE;
                }
                if (pWindowObject->pcls->style & CS_NOCLOSE)
                {
                    bti->rgstate[5] = STATE_SYSTEM_UNAVAILABLE;
                }
            }
            else
            {
                bti->rgstate[2] = STATE_SYSTEM_INVISIBLE;
                bti->rgstate[3] = STATE_SYSTEM_INVISIBLE;
                bti->rgstate[4] = STATE_SYSTEM_INVISIBLE;
                bti->rgstate[5] = STATE_SYSTEM_INVISIBLE;
            }
        }
        else
        {
            bti->rgstate[0] |= STATE_SYSTEM_INVISIBLE;
        }
    }
    else
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        retValue = FALSE;
    }

    return retValue;
}

DWORD FASTCALL
UserInsertMenuItem(
   PMENU Menu,
   UINT uItem,
   BOOL fByPosition,
   LPCMENUITEMINFOW UnsafeItemInfo,
   PUNICODE_STRING lpstr)
{
   NTSTATUS Status;
   ROSMENUITEMINFO ItemInfo;
   UINT Size;

   Status = MmCopyFromCaller(&Size, &UnsafeItemInfo->cbSize, sizeof(Size));
   if (!NT_SUCCESS(Status))
   {
      SetLastNtError(Status);
      return FALSE;
   }
   if (Size != sizeof(MENUITEMINFOW) &&
       Size != FIELD_OFFSET(MENUITEMINFOW, hbmpItem))
   {
      EngSetLastError(ERROR_INVALID_PARAMETER);
      return FALSE;
   }
   RtlZeroMemory(&ItemInfo, sizeof(ItemInfo));
   Status = MmCopyFromCaller(&ItemInfo, UnsafeItemInfo, Size);
   if (!NT_SUCCESS(Status))
   {
      SetLastNtError(Status);
      return FALSE;
   }
   ItemInfo.cbSize = Size;
   return IntInsertMenuItem(Menu, uItem, fByPosition, &ItemInfo, lpstr);
}

UINT FASTCALL IntGetMenuState( HMENU hMenu, UINT uId, UINT uFlags)
{
   PMENU MenuObject;
   PITEM pItem;

   if (!(MenuObject = UserGetMenuObject(hMenu)))
   {
      return (UINT)-1;
   }

   if (!(pItem = MENU_FindItem( &MenuObject, &uId, uFlags ))) return -1;

   if (pItem->spSubMenu)
   {
      return (pItem->spSubMenu->cItems << 8) | ((pItem->fState|pItem->fType|MF_POPUP) & 0xff);
   }
   else
      return (pItem->fType | pItem->fState);
}

HMENU FASTCALL IntGetSubMenu( HMENU hMenu, int nPos)
{
   PMENU MenuObject;
   PITEM pItem;

   if (!(MenuObject = UserGetMenuObject(hMenu)))
   {
      return NULL;
   }

   if (!(pItem = MENU_FindItem( &MenuObject, (UINT*)&nPos, MF_BYPOSITION ))) return NULL;

   if (pItem->spSubMenu)
   {
      HMENU hsubmenu = UserHMGetHandle(pItem->spSubMenu);
      return hsubmenu;
   }
   return NULL;
}

UINT FASTCALL IntFindSubMenu(HMENU *hMenu, HMENU hSubTarget )
{
    PMENU menu, pSubTarget;
    UINT Pos;
    if (((*hMenu)==(HMENU)0xffff) ||(!(menu = UserGetMenuObject(*hMenu))))
        return NO_SELECTED_ITEM;

    pSubTarget = UserGetMenuObject(hSubTarget);

    Pos = MENU_FindSubMenu(&menu, pSubTarget );

    *hMenu = (menu ? UserHMGetHandle(menu) : NULL);

    return Pos;
}


HMENU FASTCALL UserCreateMenu(PDESKTOP Desktop, BOOL PopupMenu)
{
   PWINSTATION_OBJECT WinStaObject;
   HANDLE Handle;
   PMENU Menu;
   NTSTATUS Status;
   PEPROCESS CurrentProcess = PsGetCurrentProcess();

   if (!UserIsCsrProcess(CurrentProcess))
   {
      /*
       * gpepCSRSS does not have a Win32WindowStation
       */

      Status = IntValidateWindowStationHandle(CurrentProcess->Win32WindowStation,
                     UserMode,
                     0,
                     &WinStaObject,
                     0);

       if (!NT_SUCCESS(Status))
       {
          ERR("Validation of window station handle (%p) failed\n",
              CurrentProcess->Win32WindowStation);
          SetLastNtError(Status);
          return (HMENU)0;
       }
       Menu = IntCreateMenu(&Handle, !PopupMenu, Desktop, GetW32ProcessInfo());
       if (Menu && Menu->head.rpdesk->rpwinstaParent != WinStaObject)
       {
          ERR("Desktop Window Station does not match Process one!\n");
       }
       ObDereferenceObject(WinStaObject);
   }
   else
   {
       Menu = IntCreateMenu(&Handle, !PopupMenu, GetW32ThreadInfo()->rpdesk, GetW32ProcessInfo());
   }

   if (Menu) UserDereferenceObject(Menu);
   return (HMENU)Handle;
}

BOOL FASTCALL
IntMenuItemInfo(
   PMENU Menu,
   UINT Item,
   BOOL ByPosition,
   PROSMENUITEMINFO ItemInfo,
   BOOL SetOrGet,
   PUNICODE_STRING lpstr)
{
   PITEM MenuItem;
   BOOL Ret;

   if (!(MenuItem = MENU_FindItem( &Menu, &Item, (ByPosition ? MF_BYPOSITION : MF_BYCOMMAND) )))
   {
      EngSetLastError(ERROR_MENU_ITEM_NOT_FOUND);
      return FALSE;
   }
   if (SetOrGet)
   {
      Ret = IntSetMenuItemInfo(Menu, MenuItem, ItemInfo, lpstr);
   }
   else
   {
      Ret = IntGetMenuItemInfo(Menu, MenuItem, ItemInfo);
   }
   return Ret;
}

BOOL FASTCALL
UserMenuItemInfo(
   PMENU Menu,
   UINT Item,
   BOOL ByPosition,
   PROSMENUITEMINFO UnsafeItemInfo,
   BOOL SetOrGet,
   PUNICODE_STRING lpstr)
{
   PITEM MenuItem;
   ROSMENUITEMINFO ItemInfo;
   NTSTATUS Status;
   UINT Size;
   BOOL Ret;

   Status = MmCopyFromCaller(&Size, &UnsafeItemInfo->cbSize, sizeof(UINT));
   if (! NT_SUCCESS(Status))
   {
      SetLastNtError(Status);
      return FALSE;
   }
   if ( Size != sizeof(MENUITEMINFOW) && 
        Size != FIELD_OFFSET(MENUITEMINFOW, hbmpItem) )
   {
      EngSetLastError(ERROR_INVALID_PARAMETER);
      return FALSE;
   }
   RtlZeroMemory(&ItemInfo, sizeof(ItemInfo));
   Status = MmCopyFromCaller(&ItemInfo, UnsafeItemInfo, Size);
   if (! NT_SUCCESS(Status))
   {
      SetLastNtError(Status);
      return FALSE;
   }
   ItemInfo.cbSize = Size;
   /* If this is a pre-0x0500 _WIN32_WINNT MENUITEMINFOW, you can't
      set/get hbmpItem */
   if (FIELD_OFFSET(MENUITEMINFOW, hbmpItem) == Size
         && 0 != (ItemInfo.fMask & MIIM_BITMAP))
   {
      EngSetLastError(ERROR_INVALID_PARAMETER);
      return FALSE;
   }

   if (!(MenuItem = MENU_FindItem( &Menu, &Item, (ByPosition ? MF_BYPOSITION : MF_BYCOMMAND) )))
   {
      /* workaround for Word 95: pretend that SC_TASKLIST item exists. */
      if ( SetOrGet && Item == SC_TASKLIST && !ByPosition )
         return TRUE;

      EngSetLastError(ERROR_MENU_ITEM_NOT_FOUND);
      return FALSE;
   }

   if (SetOrGet)
   {
      Ret = IntSetMenuItemInfo(Menu, MenuItem, &ItemInfo, lpstr);
   }
   else
   {
      Ret = IntGetMenuItemInfo(Menu, MenuItem, &ItemInfo);
      if (Ret)
      {
         Status = MmCopyToCaller(UnsafeItemInfo, &ItemInfo, Size);
         if (! NT_SUCCESS(Status))
         {
            SetLastNtError(Status);
            return FALSE;
         }
      }
   }

   return Ret;
}

BOOL FASTCALL
UserMenuInfo(
   PMENU Menu,
   PROSMENUINFO UnsafeMenuInfo,
   BOOL SetOrGet)
{
   BOOL Res;
   DWORD Size;
   NTSTATUS Status;
   ROSMENUINFO MenuInfo;

   Status = MmCopyFromCaller(&Size, &UnsafeMenuInfo->cbSize, sizeof(DWORD));
   if (! NT_SUCCESS(Status))
   {
      SetLastNtError(Status);
      return FALSE;
   }
   if (Size != sizeof(MENUINFO))
   {
      EngSetLastError(ERROR_INVALID_PARAMETER);
      return FALSE;
   }
   Status = MmCopyFromCaller(&MenuInfo, UnsafeMenuInfo, Size);
   if (! NT_SUCCESS(Status))
   {
      SetLastNtError(Status);
      return FALSE;
   }
   MenuInfo.cbSize = Size;

   if(SetOrGet)
   {
      /* Set MenuInfo */
      Res = IntSetMenuInfo(Menu, &MenuInfo);
   }
   else
   {
      /* Get MenuInfo */
      Res = IntGetMenuInfo(Menu, &MenuInfo);
      if (Res)
      {
         Status = MmCopyToCaller(UnsafeMenuInfo, &MenuInfo, Size);
         if (! NT_SUCCESS(Status))
         {
            SetLastNtError(Status);
            return FALSE;
         }
      }
   }

   return Res;
}

BOOL FASTCALL
IntGetMenuItemRect(
   PWND pWnd,
   PMENU Menu,
   UINT uItem,
   PRECTL Rect)
{
   LONG XMove, YMove;
   PITEM MenuItem;
   UINT I = uItem;

   if ((MenuItem = MENU_FindItem (&Menu, &I, MF_BYPOSITION)))
   {
      Rect->left   = MenuItem->xItem;
      Rect->top    = MenuItem->yItem;
      Rect->right  = MenuItem->cxItem; // Do this for now......
      Rect->bottom = MenuItem->cyItem;
   }
   else
   {
      ERR("Failed Item Lookup! %u\n", uItem);
      return FALSE;
   }

   if (!pWnd)
   {
      HWND hWnd = Menu->hWnd;
      if (!(pWnd = UserGetWindowObject(hWnd))) return FALSE;
   }

   if (Menu->fFlags & MNF_POPUP)
   {
     MENU_AdjustMenuItemRect(Menu, Rect);
     XMove = pWnd->rcClient.left;
     YMove = pWnd->rcClient.top;
   }
   else
   {
     XMove = pWnd->rcWindow.left;
     YMove = pWnd->rcWindow.top;
   }

   Rect->left   += XMove;
   Rect->top    += YMove;
   Rect->right  += XMove;
   Rect->bottom += YMove;

   return TRUE;
}

PMENU FASTCALL MENU_GetSystemMenu(PWND Window, PMENU Popup)
{
   PMENU Menu, NewMenu = NULL, SysMenu = NULL;
   HMENU hSysMenu, hNewMenu = NULL;
   ROSMENUITEMINFO ItemInfoSet = {0};
   ROSMENUITEMINFO ItemInfo = {0};
   UNICODE_STRING MenuName;
   USER_REFERENCE_ENTRY WndRef, SysRef;

   hSysMenu = UserCreateMenu(Window->head.rpdesk, FALSE);
   if (NULL == hSysMenu)
   {
      return NULL;
   }
   SysMenu = UserGetMenuObject(hSysMenu);
   if (NULL == SysMenu)
   {
       UserDestroyMenu(hSysMenu);
       return NULL;
   }

   SysMenu->fFlags |= MNF_SYSMENU;
   SysMenu->hWnd = UserHMGetHandle(Window);

   if (!Popup)
   {
      UserRefObjectCo(Window, &WndRef);
      UserRefObjectCo(SysMenu, &SysRef);
      //hNewMenu = co_IntLoadSysMenuTemplate();
      if ( Window->ExStyle & WS_EX_MDICHILD )
      {
         RtlInitUnicodeString( &MenuName, L"SYSMENUMDI");
         hNewMenu = co_IntCallLoadMenu( hModClient, &MenuName);
      }
      else
      {
         RtlInitUnicodeString( &MenuName, L"SYSMENU");
         hNewMenu = co_IntCallLoadMenu( hModClient, &MenuName);
         //ERR("%wZ\n",&MenuName);
      }
      UserDerefObjectCo(SysMenu);
      UserDerefObjectCo(Window);
      if (!MENU_IsAlive(SysMenu, hSysMenu))
         return NULL;
      if ((Window->state2 & WNDS2_INDESTROY) || Window->pcls == NULL)
      {
         IntDestroyMenuObject(SysMenu, FALSE);
         return NULL;
      }
      if (!hNewMenu)
      {
         ERR("No Menu!!\n");
         IntDestroyMenuObject(SysMenu, FALSE);
         return NULL;
      }
      Menu = UserGetMenuObject(hNewMenu);
      if (!Menu)
      {
         IntDestroyMenuObject(SysMenu, FALSE);
         return NULL;
      }

      // Do the rest in here.

      Menu->fFlags |= MNS_CHECKORBMP | MNF_SYSMENU  | MNF_POPUP;

      ItemInfoSet.cbSize = sizeof( MENUITEMINFOW);
      ItemInfoSet.fMask = MIIM_BITMAP;
      ItemInfoSet.hbmpItem = HBMMENU_POPUP_CLOSE;
      IntMenuItemInfo(Menu, SC_CLOSE, FALSE, &ItemInfoSet, TRUE, NULL);
      ItemInfoSet.hbmpItem = HBMMENU_POPUP_RESTORE;
      IntMenuItemInfo(Menu, SC_RESTORE, FALSE, &ItemInfoSet, TRUE, NULL);
      ItemInfoSet.hbmpItem = HBMMENU_POPUP_MAXIMIZE;
      IntMenuItemInfo(Menu, SC_MAXIMIZE, FALSE, &ItemInfoSet, TRUE, NULL);
      ItemInfoSet.hbmpItem = HBMMENU_POPUP_MINIMIZE;
      IntMenuItemInfo(Menu, SC_MINIMIZE, FALSE, &ItemInfoSet, TRUE, NULL);

      NewMenu = IntCloneMenu(Menu);
      if (NewMenu == NULL)
      {
         IntDestroyMenuObject(Menu, FALSE);
         IntDestroyMenuObject(SysMenu, FALSE);
         return NULL;
      }

      IntReleaseMenuObject(NewMenu);
      UserSetMenuDefaultItem(NewMenu, SC_CLOSE, FALSE);

      IntDestroyMenuObject(Menu, FALSE);
   }
   else
   {
      NewMenu = Popup;
   }
   if (NewMenu)
   {
      NewMenu->fFlags |= MNF_SYSMENU | MNF_POPUP;

      if (Window->pcls->style & CS_NOCLOSE)
         IntRemoveMenuItem(NewMenu, SC_CLOSE, MF_BYCOMMAND, TRUE);

      ItemInfo.cbSize = sizeof(MENUITEMINFOW);
      ItemInfo.fMask = MIIM_FTYPE | MIIM_STRING | MIIM_STATE | MIIM_SUBMENU;
      ItemInfo.fType = MF_POPUP;
      ItemInfo.fState = MFS_ENABLED;
      ItemInfo.dwTypeData = NULL;
      ItemInfo.cch = 0;
      ItemInfo.hSubMenu = UserHMGetHandle(NewMenu);
      IntInsertMenuItem(SysMenu, (UINT) -1, TRUE, &ItemInfo, NULL);

      return SysMenu;
   }
   ERR("failed to load system menu!\n");
   return NULL;
}

PMENU FASTCALL
IntGetSystemMenu(PWND Window, BOOL bRevert)
{
   PMENU Menu;
   USER_REFERENCE_ENTRY Ref;
   BOOL Destroyed;

   if (bRevert)
   {
      if (Window->SystemMenu)
      {
         Menu = UserGetMenuObject(Window->SystemMenu);
         if (Menu && !(Menu->fFlags & MNF_SYSDESKMN))
         {
            IntDestroyMenuObject(Menu, TRUE);
            Window->SystemMenu = NULL;
         }
      }
   }
   else
   {
      Menu = Window->SystemMenu ? UserGetMenuObject(Window->SystemMenu) : NULL;
      if ((!Menu || Menu->fFlags & MNF_SYSDESKMN) && Window->style & WS_SYSMENU)
      {
         UserRefObjectCo(Window, &Ref);
         Menu = MENU_GetSystemMenu(Window, NULL);
         Destroyed = (Window->state2 & WNDS2_INDESTROY) != 0;
         UserDerefObjectCo(Window);
         if (Destroyed)
         {
            if (Menu)
               IntDestroyMenuObject(Menu, TRUE);
            return NULL;
         }
         Window->SystemMenu = Menu ? UserHMGetHandle(Menu) : NULL;
      }
   }

   if (Window->SystemMenu)
   {
      HMENU hMenu = IntGetSubMenu( Window->SystemMenu, 0);
      /* Store the dummy sysmenu handle to facilitate the refresh */
      /* of the close button if the SC_CLOSE item change */
      Menu = UserGetMenuObject(hMenu);
      if (Menu)
      {
         Menu->hwndNotify = UserHMGetHandle(Window);
         Menu->fFlags |= MNF_SYSSUBMENU;
      }
      return Menu;
   }
   return NULL;
}

BOOL FASTCALL
IntSetSystemMenu(PWND Window, PMENU Menu)
{
   PMENU OldMenu;

   if (!(Window->style & WS_SYSMENU)) return FALSE;

   if (Window->SystemMenu)
   {
      OldMenu = UserGetMenuObject(Window->SystemMenu);
      if (OldMenu)
      {
          OldMenu->fFlags &= ~MNF_SYSMENU;
          IntDestroyMenuObject(OldMenu, TRUE);
      }
   }

   OldMenu = MENU_GetSystemMenu(Window, Menu);
   if (OldMenu)
   {  // Use spmenuSys too!
      Window->SystemMenu = UserHMGetHandle(OldMenu);
   }
   else
      Window->SystemMenu = NULL;

   if (Menu)
   {
      Menu->hwndNotify = UserHMGetHandle(Window);
   }

   return TRUE;
}

BOOL FASTCALL
IntSetMenu(
   PWND Wnd,
   HMENU Menu,
   BOOL *Changed)
{
   PMENU OldMenu, NewMenu = NULL;

   if ((Wnd->style & (WS_CHILD | WS_POPUP)) == WS_CHILD)
   {
      ERR("SetMenu: Window is a Child 0x%p!\n",UserHMGetHandle(Wnd));
      EngSetLastError(ERROR_INVALID_WINDOW_HANDLE);
      return FALSE;
   }

   *Changed = (UlongToHandle(Wnd->IDMenu) != Menu);
   if (! *Changed)
   {
      return TRUE;
   }

   if (Wnd->IDMenu)
   {
      OldMenu = IntGetMenuObject(UlongToHandle(Wnd->IDMenu));
      ASSERT(NULL == OldMenu || OldMenu->hWnd == UserHMGetHandle(Wnd));
   }
   else
   {
      OldMenu = NULL;
   }

   if (NULL != Menu)
   {
      NewMenu = IntGetMenuObject(Menu);
      if (NULL == NewMenu)
      {
         if (NULL != OldMenu)
         {
            IntReleaseMenuObject(OldMenu);
         }
         EngSetLastError(ERROR_INVALID_MENU_HANDLE);
         return FALSE;
      }
      if (NULL != NewMenu->hWnd)
      {
         /* Can't use the same menu for two windows */
         if (NULL != OldMenu)
         {
            IntReleaseMenuObject(OldMenu);
         }
         EngSetLastError(ERROR_INVALID_MENU_HANDLE);
         return FALSE;
      }

   }

   Wnd->IDMenu = (UINT_PTR) Menu;
   if (NULL != NewMenu)
   {
      NewMenu->hWnd = UserHMGetHandle(Wnd);
   }
   if (NULL != OldMenu)
   {
      BOOL Locked = (OldMenu->hWnd == UserHMGetHandle(Wnd));

      OldMenu->hWnd = NULL;
      IntReleaseMenuObject(OldMenu);
      if (Locked)
         IntUnlockWindowMenu(OldMenu);
   }

   return TRUE;
}

BOOL FASTCALL
IntUnlockWindowMenu(PMENU Menu)
{
   BOOL Destroyed = UserObjectMarkedDestroy(UserHMGetHandle(Menu));

   Menu->hWnd = NULL;
   IntReleaseMenuObject(Menu);
   if (Destroyed)
      IntDestroyMenuObject(Menu, TRUE);
   return Destroyed;
}


/* FUNCTIONS *****************************************************************/

/*
 * @implemented
 */
/* http://www.cyber-ta.org/releases/malware-analysis/public/SOURCES/b47155634ccb2c30630da7e3666d3d07/b47155634ccb2c30630da7e3666d3d07.trace.html#NtUserGetIconSize */
DWORD
APIENTRY
NtUserCalcMenuBar(
    HWND   hwnd,
    DWORD  leftBorder,
    DWORD  rightBorder,
    DWORD  top,
    LPRECT prc )
{
    HDC hdc;
    PWND Window;
    RECT Rect;
    DWORD ret;
    BOOL Virtual;

    UserEnterExclusive();

    if(!(Window = UserGetWindowObject(hwnd)))
    {
        UserLeave();
        EngSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return 0;
    }

    hdc = UserGetDCEx(NULL, NULL, DCX_CACHE);
    if (!hdc)
    {
        UserLeave();
        return 0;
    }

    Virtual = UserDpiIsVirtualCaller();
    if (Virtual)
    {
        leftBorder = UserDpiToPhysical(leftBorder);
        rightBorder = UserDpiToPhysical(rightBorder);
        top = UserDpiToPhysical(top);
    }
    Rect.left = leftBorder;
    Rect.right = Window->rcWindow.right - Window->rcWindow.left - rightBorder;
    Rect.top = top;
    Rect.bottom = 0;

    ret = MENU_DrawMenuBar(hdc, &Rect, Window, TRUE);
    if (Virtual)
        ret = UserDpiToLogical(top + ret) - UserDpiToLogical(top);

    UserReleaseDC( 0, hdc, FALSE );

    UserLeave();
    return ret;
}

/*
 * @implemented
 */
DWORD APIENTRY
NtUserCheckMenuItem(
   HMENU hMenu,
   UINT uIDCheckItem,
   UINT uCheck)
{
   PMENU Menu;
   DWORD Ret = (DWORD)-1;

   TRACE("Enter NtUserCheckMenuItem\n");
   UserEnterExclusive();

   Menu = UserGetMenuObject(hMenu);
   if (Menu)
   {
      Ret = IntCheckMenuItem(Menu, uIDCheckItem, uCheck);
   }

   UserLeave();
   TRACE("Leave NtUserCheckMenuItem, ret=%lu\n", Ret);
   return Ret;
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserDeleteMenu(
   HMENU hMenu,
   UINT uPosition,
   UINT uFlags)
{
   PMENU Menu;
   BOOL Ret = FALSE;

   TRACE("Enter NtUserDeleteMenu\n");
   UserEnterExclusive();

   Menu = UserGetMenuObject(hMenu);
   if (Menu)
   {
      Ret = IntRemoveMenuItem(Menu, uPosition, uFlags, TRUE);
   }

   UserLeave();
   TRACE("Leave NtUserDeleteMenu, ret=%i\n", Ret);
   return Ret;
}

/*
 * NtUserGetSystemMenu
 *
 * The NtUserGetSystemMenu function allows the application to access the
 * window menu (also known as the system menu or the control menu) for
 * copying and modifying.
 *
 * Parameters
 *    hWnd
 *       Handle to the window that will own a copy of the window menu.
 *    bRevert
 *       Specifies the action to be taken. If this parameter is FALSE,
 *       NtUserGetSystemMenu returns a handle to the copy of the window menu
 *       currently in use. The copy is initially identical to the window menu
 *       but it can be modified.
 *       If this parameter is TRUE, GetSystemMenu resets the window menu back
 *       to the default state. The previous window menu, if any, is destroyed.
 *
 * Return Value
 *    If the bRevert parameter is FALSE, the return value is a handle to a
 *    copy of the window menu. If the bRevert parameter is TRUE, the return
 *    value is NULL.
 *
 * Status
 *    @implemented
 */

HMENU APIENTRY
NtUserGetSystemMenu(HWND hWnd, BOOL bRevert)
{
   PWND Window;
   PMENU Menu;
   HMENU Ret = NULL;

   TRACE("Enter NtUserGetSystemMenu\n");
   UserEnterExclusive();

   if (!(Window = UserGetWindowObject(hWnd)))
   {
      goto Exit; // Return NULL
   }

   if (!(Menu = IntGetSystemMenu(Window, bRevert)))
   {
      goto Exit; // Return NULL
   }

   Ret = UserHMGetHandle(Menu);

Exit:
   UserLeave();
   TRACE("Leave NtUserGetSystemMenu, ret=%p\n", Ret);
   return Ret;
}

/*
 * NtUserSetSystemMenu
 *
 * Status
 *    @implemented
 */

BOOL APIENTRY
NtUserSetSystemMenu(HWND hWnd, HMENU hMenu)
{
   BOOL Result = FALSE;
   PWND Window;
   PMENU Menu;

   TRACE("Enter NtUserSetSystemMenu\n");
   UserEnterExclusive();

   if (!(Window = UserGetWindowObject(hWnd)))
   {
      goto Exit; // Return FALSE
   }

   if (hMenu)
   {
      /*
       * Assign new menu handle and Up the Lock Count.
       */
      if (!(Menu = IntGetMenuObject(hMenu)))
      {
         goto Exit; // Return FALSE
      }

      Result = IntSetSystemMenu(Window, Menu);
   }
   else
      EngSetLastError(ERROR_INVALID_MENU_HANDLE);

Exit:
   UserLeave();
   TRACE("Leave NtUserSetSystemMenu, ret=%i\n", Result);
   return Result;
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserGetTitleBarInfo(
    HWND hwnd,
    PTITLEBARINFO bti)
{
    PWND WindowObject;
    TITLEBARINFO bartitleinfo;
    BOOL retValue = FALSE;

    TRACE("Enter NtUserGetTitleBarInfo\n");
    UserEnterShared();

    /* Validate the window handle */
    if (!(WindowObject = UserGetWindowObject(hwnd)))
    {
        EngSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        goto Exit;
    }

    /* Copy user mode buffer to local buffer */
    _SEH2_TRY
    {
        ProbeForRead(bti, sizeof(TITLEBARINFO), 1);
        RtlCopyMemory(&bartitleinfo, bti, sizeof(TITLEBARINFO));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        _SEH2_YIELD(goto Exit);
    }
    _SEH2_END

    /* Get the tile bar info */
    retValue = intGetTitleBarInfo(WindowObject, &bartitleinfo);
    if (!retValue)
    {
        // intGetTitleBarInfo() set LastError.
        goto Exit;
    }
    if (UserDpiIsVirtualCaller())
        UserDpiRectToLogical(&bartitleinfo.rcTitleBar);

    /* Copy local buffer back to user mode buffer */
    _SEH2_TRY
    {
        ProbeForWrite(bti, sizeof(TITLEBARINFO), 1);
        RtlCopyMemory(bti, &bartitleinfo, sizeof(TITLEBARINFO));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        retValue = FALSE;
    }
    _SEH2_END;

Exit:
    UserLeave();
    TRACE("Leave NtUserGetTitleBarInfo, ret=%u\n", retValue);
    return retValue;
}

/*
 * @implemented
 */
BOOL FASTCALL UserDestroyMenu(HMENU hMenu)
{
   PMENU Menu;
   PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

   if(!(Menu = UserGetMenuObject(hMenu)))
   {
      return FALSE;
   }

   if (Menu->head.rpdesk != pti->rpdesk)
   {
      EngSetLastError(ERROR_ACCESS_DENIED);
      return FALSE;
   }
   return IntDestroyMenuObject(Menu, FALSE);
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserDestroyMenu(
   HMENU hMenu)
{
   PMENU Menu;
   BOOL Ret = FALSE;

   TRACE("Enter NtUserDestroyMenu\n");
   UserEnterExclusive();

   if(!(Menu = UserGetMenuObject(hMenu)))
   {
      goto Exit; // Return FALSE
   }
   if (Menu->head.rpdesk != gptiCurrent->rpdesk)
   {
      EngSetLastError(ERROR_ACCESS_DENIED);
      goto Exit; // Return FALSE
   }
   Ret = IntDestroyMenuObject(Menu, TRUE);

Exit:
   UserLeave();
   TRACE("Leave NtUserDestroyMenu, ret=%i\n", Ret);
   return Ret;
}

/*
 * @implemented
 */
UINT APIENTRY
NtUserEnableMenuItem(
   HMENU hMenu,
   UINT uIDEnableItem,
   UINT uEnable)
{
   PMENU Menu;
   UINT Ret = (UINT)-1;

   TRACE("Enter NtUserEnableMenuItem\n");
   UserEnterExclusive();

   Menu = UserGetMenuObject(hMenu);
   if (Menu)
   {
      Ret = IntEnableMenuItem(Menu, uIDEnableItem, uEnable);
   }

   UserLeave();
   TRACE("Leave NtUserEnableMenuItem, ret=%u\n", Ret);
   return Ret;
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserEndMenu(VOID)
{
   //PWND pWnd;
   TRACE("Enter NtUserEndMenu\n");
   UserEnterExclusive();
 /*  if ( gptiCurrent->pMenuState &&
        gptiCurrent->pMenuState->pGlobalPopupMenu )
   {
       pWnd = IntGetMSWND(gptiCurrent->pMenuState);
       if (pWnd)
       {
          UserPostMessage( UserHMGetHandle(pWnd), WM_CANCELMODE, 0, 0);
       }
       else
          gptiCurrent->pMenuState->fInsideMenuLoop = FALSE;
   }*/
   if (fInsideMenuLoop && top_popup)
   {
      fInsideMenuLoop = FALSE;
      UserPostMessage( top_popup, WM_CANCELMODE, 0, 0);
   }
   UserLeave();
   TRACE("Leave NtUserEndMenu\n");
   return TRUE;
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserGetMenuBarInfo(
   HWND hwnd,
   LONG idObject,
   LONG idItem,
   PMENUBARINFO pmbi)
{
   PWND pWnd;
   HMENU hMenu;
   MENUBARINFO kmbi;
   BOOL Ret = FALSE;
   PPOPUPMENU pPopupMenu;
   USER_REFERENCE_ENTRY Ref;
   NTSTATUS Status = STATUS_SUCCESS;
   PMENU Menu = NULL;

   TRACE("Enter NtUserGetMenuBarInfo\n");
   RtlZeroMemory(&kmbi, sizeof(kmbi));
   UserEnterExclusive();

   if (!(pWnd = UserGetWindowObject(hwnd)))
   {
        EngSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        goto Cleanup; // Return FALSE
   }

   UserRefObjectCo(pWnd, &Ref);

   RECTL_vSetEmptyRect(&kmbi.rcBar);
   kmbi.hMenu = NULL;
   kmbi.hwndMenu = NULL;
   kmbi.fBarFocused = FALSE;
   kmbi.fFocused = FALSE;

   switch (idObject)
   {
    case OBJID_CLIENT:
        if (!pWnd->pcls->fnid)
            goto Cleanup; // Return FALSE
        if (pWnd->pcls->fnid != FNID_MENU)
        {
            WARN("called on invalid window: %u\n", pWnd->pcls->fnid);
            EngSetLastError(ERROR_INVALID_MENU_HANDLE);
            goto Cleanup; // Return FALSE
        }
        // Windows does this! Wine checks for Atom and uses GetWindowLongPtrW.
        hMenu = (HMENU)co_IntSendMessage(hwnd, MN_GETHMENU, 0, 0);
        pPopupMenu = pWnd->fnid == FNID_MENU ? ((PMENUWND)pWnd)->ppopupmenu : NULL;
        if (pPopupMenu && pPopupMenu->spmenu)
        {
           if (UserHMGetHandle(pPopupMenu->spmenu) != hMenu)
           {
              ERR("Window Pop Up hMenu %p not the same as Get hMenu %p!\n", UserHMGetHandle(pPopupMenu->spmenu), hMenu);
           }
        }
        if (!hMenu)
            EngSetLastError(ERROR_INVALID_MENU_HANDLE);
        break;
    case OBJID_MENU:
        if (pWnd->style & WS_CHILD)
            goto Cleanup; // Return FALSE
        hMenu = UlongToHandle(pWnd->IDMenu);
        TRACE("GMBI: OBJID_MENU hMenu %p\n",hMenu);
        break;
    case OBJID_SYSMENU:
        if (!(pWnd->style & WS_SYSMENU))
            goto Cleanup; // Return FALSE
        IntGetSystemMenu(pWnd, FALSE);
        hMenu = pWnd->SystemMenu;
        break;
    default:
        goto Cleanup; // Return FALSE
   }

   if (!hMenu)
      goto Cleanup; // Return FALSE

   _SEH2_TRY
   {
       ProbeForRead(pmbi, sizeof(MENUBARINFO), 1);
       kmbi.cbSize = pmbi->cbSize;
   }
   _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
   {
       kmbi.cbSize = 0;
   }
   _SEH2_END

   if (kmbi.cbSize != sizeof(MENUBARINFO))
   {
       EngSetLastError(ERROR_INVALID_PARAMETER);
       goto Cleanup; // Return FALSE
   }

   if (!Menu)
   {
       Menu = UserGetMenuObject(hMenu);
       if (!Menu)
          goto Cleanup; // Return FALSE
   }

   if ((idItem < 0) || ((ULONG)idItem > Menu->cItems))
       goto Cleanup; // Return FALSE

   if (idObject == OBJID_SYSMENU)
   {
      NC_GetSysMenuButtonRect(pWnd, &kmbi.rcBar);
   }
   else if (idItem == 0)
   {
      Ret = IntGetMenuItemRect(pWnd, Menu, 0, &kmbi.rcBar);
      kmbi.rcBar.right = kmbi.rcBar.left + Menu->cxMenu;
      kmbi.rcBar.bottom = kmbi.rcBar.top + max((LONG)Menu->cyMenu - 1, 0);
      TRACE("idItem a 0 %d\n",Ret);
   }
   else
   {
      Ret = IntGetMenuItemRect(pWnd, Menu, idItem-1, &kmbi.rcBar);
      TRACE("idItem b %d %d\n", idItem-1, Ret);
   }

   kmbi.hMenu = hMenu;
   kmbi.fBarFocused = top_popup_hmenu == hMenu;
   TRACE("GMBI: top p hm %p hMenu %p\n",top_popup_hmenu, hMenu);
   if (idItem)
   {
       kmbi.fFocused = Menu->iItem == idItem-1;
       if (kmbi.fFocused && (Menu->rgItems[idItem - 1].spSubMenu))
       {
          kmbi.hwndMenu = Menu->rgItems[idItem - 1].spSubMenu->hWnd;
       }
   }
   else
   {
       kmbi.fFocused = kmbi.fBarFocused;
   }
   if (UserDpiIsVirtualCaller())
      UserDpiRectToLogical(&kmbi.rcBar);

   _SEH2_TRY
   {
      ProbeForWrite(pmbi, sizeof(MENUBARINFO), 1);
      RtlCopyMemory(pmbi, &kmbi, sizeof(MENUBARINFO));
   }
   _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
   {
      Status = _SEH2_GetExceptionCode();
   }
   _SEH2_END

   if (!NT_SUCCESS(Status))
   {
      SetLastNtError(Status);
      Ret = FALSE;
      goto Cleanup;
   }

   Ret = TRUE;

Cleanup:
   if (pWnd) UserDerefObjectCo(pWnd);
   UserLeave();
   TRACE("Leave NtUserGetMenuBarInfo, ret=%i\n", Ret);
   return Ret;
}

/*
 * @implemented
 */
UINT APIENTRY
NtUserGetMenuIndex(
   HMENU hMenu,
   HMENU hSubMenu)
{
   PMENU Menu, SubMenu;
   PITEM MenuItem;
   UINT i;
   UINT Ret = 0xFFFFFFFF;

   TRACE("Enter NtUserGetMenuIndex\n");
   UserEnterShared();

   if ( !(Menu = UserGetMenuObject(hMenu)) ||
        !(SubMenu = UserGetMenuObject(hSubMenu)) )
      goto Exit; // Return 0xFFFFFFFF

   MenuItem = Menu->rgItems;
   for (i = 0; i < Menu->cItems; i++, MenuItem++)
   {
       if (MenuItem->spSubMenu == SubMenu)
       {
          Ret = MenuItem->wID;
          break;
       }
   }

Exit:
   UserLeave();
   TRACE("Leave NtUserGetMenuIndex, ret=%u\n", Ret);
   return Ret;
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserGetMenuItemRect(
   HWND hWnd,
   HMENU hMenu,
   UINT uItem,
   PRECTL lprcItem)
{
   PWND ReferenceWnd;
   LONG XMove, YMove;
   RECTL Rect;
   PMENU Menu;
   PITEM MenuItem;
   NTSTATUS Status = STATUS_SUCCESS;
   BOOL Ret = FALSE;

   TRACE("Enter NtUserGetMenuItemRect\n");
   UserEnterShared();

   if (!(Menu = UserGetMenuObject(hMenu)))
   {
      goto Exit; // Return FALSE
   }

   if ((MenuItem = MENU_FindItem (&Menu, &uItem, MF_BYPOSITION)))
   {
      Rect.left   = MenuItem->xItem;
      Rect.top    = MenuItem->yItem;
      Rect.right  = MenuItem->cxItem; // Do this for now......
      Rect.bottom = MenuItem->cyItem;
   }
   else
      goto Exit; // Return FALSE

   if(!hWnd)
   {
       hWnd = Menu->hWnd;
   }

   if (lprcItem == NULL)
       goto Exit; // Return FALSE

   if (!(ReferenceWnd = UserGetWindowObject(hWnd)))
       goto Exit; // Return FALSE

   if (Menu->fFlags & MNF_POPUP)
   {
     MENU_AdjustMenuItemRect(Menu, &Rect);
     XMove = ReferenceWnd->rcClient.left;
     YMove = ReferenceWnd->rcClient.top;
   }
   else
   {
     XMove = ReferenceWnd->rcWindow.left;
     YMove = ReferenceWnd->rcWindow.top;
   }

   Rect.left   += XMove;
   Rect.top    += YMove;
   Rect.right  += XMove;
   Rect.bottom += YMove;
   if (UserDpiIsVirtualCaller())
      UserDpiRectToLogical((PRECT)&Rect);

   _SEH2_TRY
   {
      ProbeForWrite(lprcItem, sizeof(RECTL), 1);
      RtlCopyMemory(lprcItem, &Rect, sizeof(RECTL));
   }
   _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
   {
      Status = _SEH2_GetExceptionCode();
   }
   _SEH2_END

   if (!NT_SUCCESS(Status))
   {
      SetLastNtError(Status);
      goto Exit; // Return FALSE
   }
   Ret = TRUE;

Exit:
   UserLeave();
   TRACE("Leave NtUserGetMenuItemRect, ret=%i\n", Ret);
   return Ret;
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserHiliteMenuItem(
   HWND hWnd,
   HMENU hMenu,
   UINT uItemHilite,
   UINT uHilite)
{
   PMENU Menu;
   PWND Window;
   BOOL Ret = FALSE;
   USER_REFERENCE_ENTRY WndRef, MenuRef;

   TRACE("Enter NtUserHiliteMenuItem\n");
   UserEnterExclusive();

   if(!(Window = UserGetWindowObject(hWnd)))
   {
      EngSetLastError(ERROR_INVALID_WINDOW_HANDLE);
      goto Exit; // Return FALSE
   }

   if(!(Menu = UserGetMenuObject(hMenu)))
   {
      EngSetLastError(ERROR_INVALID_MENU_HANDLE);
      goto Exit; // Return FALSE
   }

   UserRefObjectCo(Window, &WndRef);
   UserRefObjectCo(Menu, &MenuRef);
   Ret = IntHiliteMenuItem(Window, Menu, uItemHilite, uHilite);
   IntDerefMenuObjectCo(Menu);
   UserDerefObjectCo(Window);

Exit:
   UserLeave();
   TRACE("Leave NtUserHiliteMenuItem, ret=%i\n", Ret);
   return Ret;
}

/*
 * @implemented
 */
DWORD
APIENTRY
NtUserDrawMenuBarTemp(
   HWND hWnd,
   HDC hDC,
   PRECT pRect,
   HMENU hMenu,
   HFONT hFont)
{
   PMENU Menu;
   PWND Window;
   RECT Rect;
   NTSTATUS Status = STATUS_SUCCESS;
   DWORD Ret = 0;
   USER_REFERENCE_ENTRY WndRef, MenuRef;

   ERR("Enter NtUserDrawMenuBarTemp\n");
   UserEnterExclusive();

   if(!(Window = UserGetWindowObject(hWnd)))
   {
      EngSetLastError(ERROR_INVALID_WINDOW_HANDLE);
      goto Exit; // Return 0
   }

   if(!(Menu = UserGetMenuObject(hMenu)))
   {
      EngSetLastError(ERROR_INVALID_MENU_HANDLE);
      goto Exit; // Return 0
   }

   _SEH2_TRY
   {
      ProbeForRead(pRect, sizeof(RECT), sizeof(ULONG));
      RtlCopyMemory(&Rect, pRect, sizeof(RECT));
   }
   _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
   {
      Status = _SEH2_GetExceptionCode();
   }
   _SEH2_END;

   if (Status != STATUS_SUCCESS)
   {
      SetLastNtError(Status);
      goto Exit; // Return 0
   }

   UserRefObjectCo(Window, &WndRef);
   UserRefObjectCo(Menu, &MenuRef);
   Ret = IntDrawMenuBarTemp(Window, hDC, &Rect, Menu, hFont);
   IntDerefMenuObjectCo(Menu);
   UserDerefObjectCo(Window);

Exit:
   UserLeave();
   ERR("Leave NtUserDrawMenuBarTemp, ret=%lu\n", Ret);
   return Ret;
}

/*
 * @implemented
 */
int APIENTRY
NtUserMenuItemFromPoint(
   HWND hWnd,
   HMENU hMenu,
   DWORD X,
   DWORD Y)
{
   PMENU Menu;
   PWND Window = NULL;
   PITEM mi;
   ULONG i;
   int Ret = -1;

   TRACE("Enter NtUserMenuItemFromPoint\n");
   UserEnterShared();

   if (!(Menu = UserGetMenuObject(hMenu)))
   {
      goto Exit; // Return -1
   }

   if (!(Window = UserGetWindowObject(Menu->hWnd)))
   {
      goto Exit; // Return -1
   }

   X -= Window->rcWindow.left;
   Y -= Window->rcWindow.top;

   mi = Menu->rgItems;
   for (i = 0; i < Menu->cItems; i++, mi++)
   {
      RECTL Rect;

      Rect.left   = mi->xItem;
      Rect.top    = mi->yItem;
      Rect.right  = mi->cxItem;
      Rect.bottom = mi->cyItem;

      MENU_AdjustMenuItemRect(Menu, &Rect);

      if (RECTL_bPointInRect(&Rect, X, Y))
      {
         break;
      }
   }

   Ret = (i < Menu->cItems ? i : NO_SELECTED_ITEM);

Exit:
   UserLeave();
   TRACE("Leave NtUserMenuItemFromPoint, ret=%i\n", Ret);
   return Ret;
}


DWORD
APIENTRY
NtUserPaintMenuBar(
    HWND hWnd,
    HDC hDC,
    ULONG leftBorder,
    ULONG rightBorder,
    ULONG top,
    BOOL bActive)
{
   PWND Window;
   RECT Rect;
   DWORD ret;
   BOOL Virtual;
   INT DpiLevel;
   USER_REFERENCE_ENTRY Ref;

   UserEnterExclusive();

   if(!(Window = UserGetWindowObject(hWnd)))
   {
      UserLeave();
      EngSetLastError(ERROR_INVALID_WINDOW_HANDLE);
      return 0;
   }

   Virtual = UserDpiIsVirtualCaller();
   if (Virtual)
   {
      leftBorder = UserDpiToPhysical(leftBorder);
      rightBorder = UserDpiToPhysical(rightBorder);
      top = UserDpiToPhysical(top);
   }
   Rect.left = leftBorder;
   Rect.right = Window->rcWindow.right - Window->rcWindow.left - rightBorder;
   Rect.top = top;
   Rect.bottom = 0;

   UserRefObjectCo(Window, &Ref);
   DpiLevel = UserDpiBeginPhysicalDrawing(Window, hDC);
   ret = MENU_DrawMenuBar(hDC, &Rect, Window, FALSE);
   UserDpiEndDrawing(hDC, DpiLevel);
   UserDerefObjectCo(Window);
   if (Virtual)
      ret = UserDpiToLogical(top + ret) - UserDpiToLogical(top);

   UserLeave();
   return ret;
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserRemoveMenu(
   HMENU hMenu,
   UINT uPosition,
   UINT uFlags)
{
   PMENU Menu;
   BOOL Ret = FALSE;

   TRACE("Enter NtUserRemoveMenu\n");
   UserEnterExclusive();

   Menu = UserGetMenuObject(hMenu);
   if (Menu)
   {
      Ret = IntRemoveMenuItem(Menu, uPosition, uFlags, FALSE);
   }

   UserLeave();
   TRACE("Leave NtUserRemoveMenu, ret=%i\n", Ret);
   return Ret;
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserSetMenu(
   HWND hWnd,
   HMENU Menu,
   BOOL Repaint)
{
   PWND Window;
   BOOL Changed;
   BOOL Ret = FALSE;

   TRACE("Enter NtUserSetMenu\n");
   UserEnterExclusive();

   if (!(Window = UserGetWindowObject(hWnd)))
   {
      goto Exit; // Return FALSE
   }

   if (!IntSetMenu(Window, Menu, &Changed))
   {
      goto Exit; // Return FALSE
   }

   // Not minimized and please repaint!!!
   if (!(Window->style & WS_MINIMIZE) && (Repaint || Changed))
   {
      USER_REFERENCE_ENTRY Ref;
      UserRefObjectCo(Window, &Ref);
      co_WinPosSetWindowPos(Window, 0, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER | SWP_FRAMECHANGED);
      UserDerefObjectCo(Window);
   }

   Ret = TRUE;

Exit:
   UserLeave();
   TRACE("Leave NtUserSetMenu, ret=%i\n", Ret);
   return Ret;
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserSetMenuContextHelpId(
   HMENU hMenu,
   DWORD dwContextHelpId)
{
   PMENU Menu;
   BOOL Ret = FALSE;

   TRACE("Enter NtUserSetMenuContextHelpId\n");
   UserEnterExclusive();

   Menu = UserGetMenuObject(hMenu);
   if (Menu)
   {
      Ret = IntSetMenuContextHelpId(Menu, dwContextHelpId);
   }

   UserLeave();
   TRACE("Leave NtUserSetMenuContextHelpId, ret=%i\n", Ret);
   return Ret;
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserSetMenuDefaultItem(
   HMENU hMenu,
   UINT uItem,
   UINT fByPos)
{
   PMENU Menu;
   BOOL Ret = FALSE;

   TRACE("Enter NtUserSetMenuDefaultItem\n");
   UserEnterExclusive();

   Menu = UserGetMenuObject(hMenu);
   if (Menu)
   {
      Ret = UserSetMenuDefaultItem(Menu, uItem, fByPos);
   }

   UserLeave();
   TRACE("Leave NtUserSetMenuDefaultItem, ret=%i\n", Ret);
   return Ret;
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserSetMenuFlagRtoL(
   HMENU hMenu)
{
   PMENU Menu;
   BOOL Ret = FALSE;

   TRACE("Enter NtUserSetMenuFlagRtoL\n");
   UserEnterExclusive();

   Menu = UserGetMenuObject(hMenu);
   if (Menu)
   {
      Ret = IntSetMenuFlagRtoL(Menu);
   }

   UserLeave();
   TRACE("Leave NtUserSetMenuFlagRtoL, ret=%i\n", Ret);
   return Ret;
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserThunkedMenuInfo(
   HMENU hMenu,
   LPCMENUINFO lpcmi)
{
   PMENU Menu;
   BOOL Ret = FALSE;

   TRACE("Enter NtUserThunkedMenuInfo\n");
   UserEnterExclusive();

   Menu = UserGetMenuObject(hMenu);
   if (Menu)
   {
      Ret = UserMenuInfo(Menu, (PROSMENUINFO)lpcmi, TRUE);
   }

   UserLeave();
   TRACE("Leave NtUserThunkedMenuInfo, ret=%i\n", Ret);
   return Ret;
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserThunkedMenuItemInfo(
   HMENU hMenu,
   UINT uItem,
   BOOL fByPosition,
   BOOL bInsert,
   LPMENUITEMINFOW lpmii,
   PUNICODE_STRING lpszCaption)
{
   PMENU Menu;
   NTSTATUS Status;
   UNICODE_STRING lstrCaption = { 0 };
   BOOL Ret = FALSE;

   TRACE("Enter NtUserThunkedMenuItemInfo\n");

   UserEnterExclusive();

   if (!(Menu = UserGetMenuObject(hMenu)))
   {
      goto Cleanup; // Return FALSE
   }

   /* Check if we got a Caption */
   if (lpszCaption)
   {
      PWSTR CaptionBuffer = NULL;

      Status = STATUS_SUCCESS;
      _SEH2_TRY
      {
         ProbeForRead(lpszCaption, sizeof(*lpszCaption), sizeof(ULONG));
         CaptionBuffer = lpszCaption->Buffer;
      }
      _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
      {
         Status = _SEH2_GetExceptionCode();
      }
      _SEH2_END;

      if (NT_SUCCESS(Status) && CaptionBuffer)
      {
         /* Copy the string to kernel mode */
         Status = ProbeAndCaptureUnicodeString( &lstrCaption,
                                                    UserMode,
                                                 lpszCaption);
      }

      if (!NT_SUCCESS(Status))
      {
         ERR("Failed to capture MenuItem Caption (status 0x%08x)\n",Status);
         SetLastNtError(Status);
         goto Cleanup; // Return FALSE
      }
   }

   if (bInsert == THUNKED_MENUITEMINFO_ROS_GETW)
   {
      Ret = UserMenuItemInfo(Menu, uItem, fByPosition, (PROSMENUITEMINFO)lpmii, FALSE, NULL);
   }
   else if (bInsert)
   {
      Ret = UserInsertMenuItem(Menu, uItem, fByPosition, lpmii, &lstrCaption);
   }
   else
   {
      Ret = UserMenuItemInfo(Menu, uItem, fByPosition, (PROSMENUITEMINFO)lpmii, TRUE, &lstrCaption);
   }

Cleanup:
   UserLeave();

   if (lstrCaption.Buffer)
   {
      ReleaseCapturedUnicodeString(&lstrCaption, UserMode);
   }

   TRACE("Leave NtUserThunkedMenuItemInfo, ret=%i\n", Ret);
   return Ret;
}

#define VALID_TPM_FLAGS ( \
    TPM_LAYOUTRTL | TPM_NOANIMATION | TPM_VERNEGANIMATION | TPM_VERPOSANIMATION | \
    TPM_HORNEGANIMATION | TPM_HORPOSANIMATION | TPM_RETURNCMD | \
    TPM_NONOTIFY | TPM_VERTICAL | TPM_BOTTOMALIGN | TPM_VCENTERALIGN | \
    TPM_RIGHTALIGN | TPM_CENTERALIGN | TPM_RIGHTBUTTON | TPM_RECURSE \
)

/* @implemented */
BOOL NTAPI
NtUserTrackPopupMenuEx(
    _In_ HMENU hMenu,
    _In_ UINT fuFlags,
    _In_ INT x,
    _In_ INT y,
    _In_ HWND hWnd,
    _In_opt_ LPTPMPARAMS lptpm)
{
    PMENU menu;
    PWND pWnd;
    TPMPARAMS tpm;
    BOOL Ret = FALSE;
    USER_REFERENCE_ENTRY WndRef, MenuRef;

    TRACE("Enter NtUserTrackPopupMenuEx\n");

    if (fuFlags & TPM_WORKAREA)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        goto Exit0;
    }

    if (fuFlags & ~VALID_TPM_FLAGS)
    {
        ERR("TPME : Invalid flags 0x%X (valid flags are 0x%X)\n", fuFlags, VALID_TPM_FLAGS);
        EngSetLastError(ERROR_INVALID_FLAGS);
        goto Exit0;
    }

    UserEnterExclusive();

    /* Parameter check */
    if (!(menu = UserGetMenuObject( hMenu )))
    {
        ERR("TPME : Invalid Menu handle.\n");
        EngSetLastError( ERROR_INVALID_MENU_HANDLE );
        goto Exit;
    }

    if (!(pWnd = UserGetWindowObject(hWnd)))
    {
        ERR("TPME : Invalid Window handle.\n");
        goto Exit;
    }

    if (lptpm)
    {
        _SEH2_TRY
        {
            ProbeForRead(lptpm, sizeof(TPMPARAMS), sizeof(ULONG));
            tpm = *lptpm;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        { 
            _SEH2_YIELD(goto Exit);
        }
        _SEH2_END
    }

    if (UserDpiIsVirtualCaller())
    {
        x = UserDpiToPhysical(x);
        y = UserDpiToPhysical(y);
        if (lptpm)
            UserDpiRectToPhysical(&tpm.rcExclude);
    }

    UserRefObjectCo(pWnd, &WndRef);
    UserRefObjectCo(menu, &MenuRef);
    Ret = IntTrackPopupMenuEx(menu, fuFlags, x, y, pWnd, (lptpm ? &tpm : NULL));
    IntDerefMenuObjectCo(menu);
    UserDerefObjectCo(pWnd);

Exit:
    UserLeave();

Exit0:
    TRACE("Leave NtUserTrackPopupMenuEx, ret=%i\n", Ret);
    return Ret;
}
