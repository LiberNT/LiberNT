/*
 * Menu functions
 *
 * Copyright 1993 Robert J. Amstadt
 * Copyright 1995, 2009 Alexandre Julliard
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "gdi/gdip.h"
#include "dpivirt.h"
#include "menup.h"

#define W32K_MAX_ACCELERATORS 0x7FFF
#define W32K_MAX_MENU_DEPTH 30
#define W32K_NO_SELECTED_ITEM 0xFFFF
#define W32K_MAX_MENU_TEXT 0x7FFF

#define W32K_MENU_TYPE_MASK \
    (MFT_STRING | MFT_BITMAP | MFT_OWNERDRAW | MFT_SEPARATOR | MFT_MENUBARBREAK | MFT_MENUBREAK | MFT_RADIOCHECK | \
     MFT_RIGHTORDER | MFT_RIGHTJUSTIFY)
#define W32K_MENU_ALL_TYPES (W32K_MENU_TYPE_MASK | MF_POPUP | MF_SYSMENU)
#define W32K_MENU_STATE_MASK (~W32K_MENU_ALL_TYPES & ~(MF_BYPOSITION | MF_MOUSESELECT))

typedef struct _W32K_ACCELERATOR
{
    W32K_USER_OBJECT Header;
    ULONG Count;
    ACCEL Table[ANYSIZE_ARRAY];
} W32K_ACCELERATOR, *PW32K_ACCELERATOR;

typedef enum _W32K_MENU_HIT
{
    W32kMenuHitNowhere,
    W32kMenuHitBorder,
    W32kMenuHitItem,
    W32kMenuHitScrollUp,
    W32kMenuHitScrollDown
} W32K_MENU_HIT;

#define W32K_MENU_WIN32_ERROR(Error) ((NTSTATUS)(0xC0070000 | (Error)))

static
PW32K_MENU
W32kValidateMenu(
    _In_opt_ HMENU Handle)
{
    ASSERT(W32kIsUserLocked());
    return W32kValidateUserHandle(Handle, W32kUserMenu);
}

/* A handle that names no menu is left to the caller, which has its own error for it */
static
BOOLEAN
W32kMayChangeMenu(
    _In_opt_ HMENU Handle)
{
    PW32K_MENU Menu = W32kValidateMenu(Handle);

    if (Menu == NULL || W32kMayChangeOwned(Menu->Header.Owner))
        return TRUE;
    W32kSetLastError(ERROR_INVALID_MENU_HANDLE);
    return FALSE;
}

/* A menu, or a destroyed one that an item or a window still uses: only its handle is gone for programs */
static
PW32K_MENU
W32kUsedMenu(
    _In_opt_ HMENU Handle)
{
    PW32K_MENU Menu = W32kValidateMenu(Handle);

    ASSERT(W32kIsUserLocked());

    if (Menu != NULL)
        return Menu;
    Menu = W32kFindDestroyedUserObject(Handle, W32kUserMenu);
    return (Menu != NULL && Menu->Uses != 0) ? Menu : NULL;
}

/* A destroyed menu goes on working for as long as an item or a window uses it */
static
BOOLEAN
W32kMenuGone(
    _In_ const W32K_MENU *Menu)
{
    return (Menu->Header.Flags & W32K_USER_OBJECT_DESTROYED) && Menu->Uses == 0;
}

static
VOID
W32kUseMenu(
    _Inout_ PW32K_MENU *Place,
    _In_opt_ PW32K_MENU Menu)
{
    PW32K_MENU Previous = *Place;

    ASSERT(W32kIsUserLockedExclusive());

    if (Menu != NULL)
    {
        W32kReferenceUserObject(Menu);
        Menu->Uses++;
        ASSERT(Menu->Uses != 0);
    }
    *Place = Menu;
    if (Previous != NULL)
    {
        ASSERT(Previous->Uses != 0);
        Previous->Uses--;
        W32kDereferenceUserObject(Previous);
    }
}

static
HMENU
W32kMenuHandle(
    _In_ PW32K_MENU Menu)
{
    return (HMENU)Menu->Header.Handle;
}

static
VOID
W32kUpdateMenuView(
    _In_ PW32K_MENU Menu)
{
    PW32K_MENU_VIEW View = Menu->View;

    ASSERT(W32kIsUserLockedExclusive());

    if (View == NULL)
        return;
    View->ItemCount = Menu->ItemCount;
    View->Flags = Menu->Flags;
    View->Style = Menu->Style;
    View->MaxHeight = Menu->MaxHeight;
    View->HelpId = Menu->HelpId;
    View->Background = (ULONG_PTR)Menu->Background;
    View->MenuData = Menu->MenuData;
}

static
VOID
NTAPI
W32kMenuCleanup(
    _Inout_ PW32K_USER_OBJECT Object)
{
    PW32K_MENU Menu = (PW32K_MENU)Object;
    UINT Index;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Object->Flags & W32K_USER_OBJECT_DESTROYED);

    ASSERT(Menu->Uses == 0);

    for (Index = 0; Index < Menu->ItemCount; Index++)
    {
        W32kUseMenu(&Menu->Items[Index].UsedMenu, NULL);
        if (Menu->Items[Index].Text != NULL)
            ExFreePoolWithTag(Menu->Items[Index].Text, W32K_TAG_MENU);
    }
    if (Menu->Items != NULL)
        ExFreePoolWithTag(Menu->Items, W32K_TAG_MENU);
    Menu->Items = NULL;
    Menu->ItemCount = 0;
    if (Menu->View != NULL)
    {
        ASSERT(Menu->Desktop != NULL);
        W32kSetUserObjectView(Menu, NULL, NULL);
        W32kFreeDesktopHeap(Menu->Desktop, Menu->View);
        Menu->View = NULL;
    }
    if (Menu->Desktop != NULL)
    {
        ObDereferenceObjectDeferDelete(Menu->Desktop);
        Menu->Desktop = NULL;
    }
}

VOID
W32kInitializeMenus(VOID)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    W32kRegisterUserCleanup(W32kUserMenu, W32kMenuCleanup);
}

static
PW32K_THREAD
W32kMenuCallerThread(VOID)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());

    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_INVALID_THREAD_ID);
        return NULL;
    }
    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }
    return W32Thread;
}

static
PW32K_MENU
W32kCreateMenu(
    _In_ BOOLEAN Popup)
{
    PW32K_THREAD W32Thread;
    PW32K_DESKTOP Desktop;
    PW32K_MENU Menu;
    HANDLE Handle;

    ASSERT(W32kIsUserLockedExclusive());

    W32Thread = W32kMenuCallerThread();
    if (W32Thread == NULL)
        return NULL;
    Desktop = W32Thread->Desktop;
    if (Desktop == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }

    Menu = W32kCreateUserObject(W32kUserMenu, sizeof(*Menu), W32Thread->Process, &Handle);
    if (Menu == NULL)
        return NULL;
    Menu->FocusedItem = W32K_NO_SELECTED_ITEM;
    if (Popup)
        Menu->Flags |= MF_POPUP;

    Menu->View = W32kAllocateDesktopHeap(Desktop, sizeof(W32K_MENU_VIEW));
    if (Menu->View == NULL)
    {
        W32kDestroyUserObject(Menu);
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    ObReferenceObject(Desktop);
    Menu->Desktop = Desktop;
    RtlZeroMemory(Menu->View, sizeof(*Menu->View));
    W32kUpdateMenuView(Menu);
    W32kSetUserObjectView(Menu, Desktop, Menu->View);
    return Menu;
}

static VOID W32kDestroyPopupMenuWindow(_Inout_ PW32K_MENU Menu);

static
VOID
W32kDestroyMenuObject(
    _Inout_ PW32K_MENU Menu,
    _In_ ULONG Depth)
{
    W32K_THREAD_LOCK MenuLock;
    PW32K_MENU SubMenu;
    UINT Index;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!(Menu->Header.Flags & W32K_USER_OBJECT_DESTROYED));

    W32kThreadLock(Menu, &MenuLock);
    W32kDestroyUserObject(Menu);
    /* The window of a system menu is its frame, which the menu does not own */
    if ((Menu->Flags & (MF_POPUP | MF_SYSMENU)) == MF_POPUP)
        W32kDestroyPopupMenuWindow(Menu);
    if (Depth < W32K_MAX_MENU_DEPTH)
    {
        for (Index = 0; Index < Menu->ItemCount; Index++)
        {
            if (!(Menu->Items[Index].Type & MF_POPUP))
                continue;
            SubMenu = W32kValidateMenu(Menu->Items[Index].SubMenu);
            if (SubMenu != NULL && SubMenu->Header.Owner == Menu->Header.Owner)
                W32kDestroyMenuObject(SubMenu, Depth + 1);
        }
    }
    W32kThreadUnlock(&MenuLock);
}

static
BOOLEAN
W32kDestroyOwnedMenu(
    _In_opt_ HMENU Handle,
    _In_opt_ PVOID Owner)
{
    PW32K_MENU Menu;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kValidateMenu(Handle);
    if (Menu == NULL || Menu->Header.Owner != Owner)
        return FALSE;
    W32kDestroyMenuObject(Menu, 0);
    return TRUE;
}

static volatile LONG64 W32kMenuWalks;

/* A walk comes to a menu again only with a lower rank: menus that many others share do not multiply the work */
static
BOOLEAN
W32kVisitMenu(
    _Inout_ PW32K_MENU Menu,
    _In_ LONG64 Walk,
    _In_ ULONG Rank)
{
    LONG64 Visit = ReadNoFence64(&Menu->Visit);

    ASSERT(W32kIsUserLocked());
    ASSERT(Walk > 0);
    ASSERT(Rank <= W32K_MAX_MENU_DEPTH + 1);

    if ((Visit >> 8) == Walk && (ULONG)(Visit & 0xFF) <= Rank)
        return FALSE;
    WriteNoFence64(&Menu->Visit, (Walk << 8) | Rank);
    return TRUE;
}

static
PW32K_MENU
W32kFindItemInMenus(
    _In_opt_ HMENU Handle,
    _In_ UINT Id,
    _Out_opt_ PUINT Position,
    _In_ LONG64 Walk,
    _In_ ULONG Depth)
{
    PW32K_MENU Menu;
    PW32K_MENU SubMenu;
    PW32K_MENU_ITEM Item;
    UINT Fallback = ~0u;
    UINT Index;

    ASSERT(W32kIsUserLocked());

    Menu = (Depth == 0) ? W32kValidateMenu(Handle) : W32kUsedMenu(Handle);
    if (Menu == NULL || !W32kVisitMenu(Menu, Walk, Depth))
        return NULL;

    for (Index = 0; Index < Menu->ItemCount; Index++)
    {
        Item = &Menu->Items[Index];
        if (Item->Type & MF_POPUP)
        {
            SubMenu = NULL;
            if (Depth < W32K_MAX_MENU_DEPTH)
                SubMenu = W32kFindItemInMenus(Item->SubMenu, Id, Position, Walk, Depth + 1);
            if (SubMenu != NULL)
                return SubMenu;
            if (Item->Id == Id)
                Fallback = Index;
        }
        else if (Item->Id == Id)
        {
            if (Position != NULL)
                *Position = Index;
            return Menu;
        }
    }

    if (Fallback == ~0u)
        return NULL;
    if (Position != NULL)
        *Position = Fallback;
    return Menu;
}

static
PW32K_MENU
W32kFindMenuItem(
    _In_opt_ HMENU Handle,
    _In_ UINT Id,
    _In_ UINT Flags,
    _Out_opt_ PUINT Position)
{
    PW32K_MENU Menu;

    ASSERT(W32kIsUserLocked());

    if (!(Flags & MF_BYPOSITION))
        return W32kFindItemInMenus(Handle, Id, Position, InterlockedIncrement64(&W32kMenuWalks), 0);

    Menu = W32kValidateMenu(Handle);
    if (Menu == NULL || Id >= Menu->ItemCount)
        return NULL;
    if (Position != NULL)
        *Position = Id;
    return Menu;
}

static
UINT
W32kMenuDepth(
    _In_ PW32K_MENU Menu,
    _In_ LONG64 Walk,
    _In_ UINT Depth)
{
    PW32K_MENU SubMenu;
    UINT SubDepth;
    UINT Branch;
    UINT Index;

    ASSERT(W32kIsUserLocked());

    Depth++;
    if (Depth > W32K_MAX_MENU_DEPTH || !W32kVisitMenu(Menu, Walk, W32K_MAX_MENU_DEPTH - Depth))
        return Depth;
    SubDepth = Depth;
    for (Index = 0; Index < Menu->ItemCount && SubDepth <= W32K_MAX_MENU_DEPTH; Index++)
    {
        SubMenu = Menu->Items[Index].SubMenu != NULL ? W32kUsedMenu(Menu->Items[Index].SubMenu) : NULL;
        if (SubMenu == NULL)
            continue;
        Branch = W32kMenuDepth(SubMenu, Walk, Depth);
        if (Branch > SubDepth)
            SubDepth = Branch;
    }
    return SubDepth;
}

static
UINT
W32kFindSubMenu(
    _Inout_ HMENU *Handle,
    _In_ HMENU Target,
    _In_ LONG64 Walk,
    _In_ ULONG Depth)
{
    PW32K_MENU Menu;
    PW32K_MENU_ITEM Item;
    HMENU SubHandle;
    UINT Position;
    UINT Index;

    ASSERT(W32kIsUserLocked());

    if (*Handle == (HMENU)0xFFFF)
        return W32K_NO_SELECTED_ITEM;
    Menu = W32kUsedMenu(*Handle);
    if (Menu == NULL || !W32kVisitMenu(Menu, Walk, Depth))
        return W32K_NO_SELECTED_ITEM;

    for (Index = 0; Index < Menu->ItemCount; Index++)
    {
        Item = &Menu->Items[Index];
        if (!(Item->Type & MF_POPUP))
            continue;
        if (Item->SubMenu == Target)
            return Index;
        if (Depth >= W32K_MAX_MENU_DEPTH)
            continue;
        SubHandle = Item->SubMenu;
        Position = W32kFindSubMenu(&SubHandle, Target, Walk, Depth + 1);
        if (Position != W32K_NO_SELECTED_ITEM)
        {
            *Handle = SubHandle;
            return Position;
        }
    }
    return W32K_NO_SELECTED_ITEM;
}

static
PW32K_MENU
W32kInsertMenuSlot(
    _In_opt_ HMENU Handle,
    _In_ UINT Id,
    _In_ UINT Flags,
    _Out_ PUINT Inserted)
{
    PW32K_MENU_ITEM Items;
    PW32K_MENU Menu;
    UINT Position = Id;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kFindMenuItem(Handle, Id, Flags, &Position);
    if (Menu == NULL)
    {
        Menu = W32kValidateMenu(Handle);
        if (Menu == NULL)
            return NULL;
        Position = Menu->ItemCount;
    }

    while (Position > 0 && (INT_PTR)Menu->Items[Position - 1].Bitmap >= (INT_PTR)HBMMENU_SYSTEM &&
           (INT_PTR)Menu->Items[Position - 1].Bitmap <= (INT_PTR)HBMMENU_MBAR_CLOSE_D)
        Position--;

    if (Menu->ItemCount >= MAXULONG / sizeof(*Items) - 1)
        return NULL;
    Items = ExAllocatePoolZero(PagedPool, (Menu->ItemCount + 1) * sizeof(*Items), W32K_TAG_MENU);
    if (Items == NULL)
        return NULL;
    if (Menu->ItemCount > 0)
    {
        if (Position > 0)
            RtlCopyMemory(Items, Menu->Items, Position * sizeof(*Items));
        if (Position < Menu->ItemCount)
            RtlCopyMemory(&Items[Position + 1], &Menu->Items[Position], (Menu->ItemCount - Position) * sizeof(*Items));
        ExFreePoolWithTag(Menu->Items, W32K_TAG_MENU);
    }
    Menu->Items = Items;
    Menu->ItemCount++;
    Menu->Height = 0;
    if (Menu->FocusedItem != W32K_NO_SELECTED_ITEM && Position <= Menu->FocusedItem)
        Menu->FocusedItem++;
    ASSERT(Menu->FocusedItem == W32K_NO_SELECTED_ITEM || Menu->FocusedItem < Menu->ItemCount);
    W32kUpdateMenuView(Menu);
    *Inserted = Position;
    return Menu;
}

static
VOID
W32kRemoveMenuSlot(
    _Inout_ PW32K_MENU Menu,
    _In_ UINT Position)
{
    PW32K_MENU_ITEM Items;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Position < Menu->ItemCount);

    W32kUseMenu(&Menu->Items[Position].UsedMenu, NULL);
    if (Menu->Items[Position].Text != NULL)
        ExFreePoolWithTag(Menu->Items[Position].Text, W32K_TAG_MENU);
    Menu->ItemCount--;
    if (Menu->FocusedItem == Position)
        Menu->FocusedItem = W32K_NO_SELECTED_ITEM;
    else if (Menu->FocusedItem != W32K_NO_SELECTED_ITEM && Position < Menu->FocusedItem)
        Menu->FocusedItem--;
    if (Menu->ItemCount == 0)
    {
        ExFreePoolWithTag(Menu->Items, W32K_TAG_MENU);
        Menu->Items = NULL;
    }
    else
    {
        RtlMoveMemory(&Menu->Items[Position], &Menu->Items[Position + 1],
                      (Menu->ItemCount - Position) * sizeof(*Menu->Items));
        Items = ExAllocatePoolZero(PagedPool, Menu->ItemCount * sizeof(*Items), W32K_TAG_MENU);
        if (Items != NULL)
        {
            RtlCopyMemory(Items, Menu->Items, Menu->ItemCount * sizeof(*Items));
            ExFreePoolWithTag(Menu->Items, W32K_TAG_MENU);
            Menu->Items = Items;
        }
    }
    W32kUpdateMenuView(Menu);
}

static
BOOLEAN
W32kRemoveMenu(
    _In_opt_ HMENU Handle,
    _In_ UINT Id,
    _In_ UINT Flags)
{
    PW32K_MENU Menu;
    UINT Position;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kFindMenuItem(Handle, Id, Flags, &Position);
    if (Menu == NULL)
        return FALSE;
    W32kRemoveMenuSlot(Menu, Position);
    return TRUE;
}

static
BOOLEAN
W32kDeleteMenu(
    _In_opt_ HMENU Handle,
    _In_ UINT Id,
    _In_ UINT Flags)
{
    W32K_THREAD_LOCK MenuLock;
    PW32K_MENU Menu;
    PW32K_MENU SubMenu;
    UINT Position;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kFindMenuItem(Handle, Id, Flags, &Position);
    if (Menu == NULL)
        return FALSE;
    W32kThreadLock(Menu, &MenuLock);
    if (Menu->Items[Position].Type & MF_POPUP)
    {
        SubMenu = W32kValidateMenu(Menu->Items[Position].SubMenu);
        if (SubMenu != NULL && SubMenu != Menu && SubMenu->Header.Owner == Menu->Header.Owner)
            W32kDestroyMenuObject(SubMenu, 0);
    }
    if (Position < Menu->ItemCount)
        W32kRemoveMenuSlot(Menu, Position);
    W32kThreadUnlock(&MenuLock);
    return TRUE;
}

static
BOOLEAN
W32kSetMenuItemInfo(
    _Inout_ PW32K_MENU_ITEM Item,
    _In_ const MENUITEMINFOW *Info,
    _In_opt_ __drv_aliasesMem PWSTR Text)
{
    PW32K_MENU SubMenu;

    ASSERT(W32kIsUserLockedExclusive());

    if (Info->fMask & MIIM_FTYPE)
    {
        Item->Type &= ~W32K_MENU_TYPE_MASK;
        Item->Type |= Info->fType & W32K_MENU_TYPE_MASK;
    }
    if (Info->fMask & MIIM_STRING)
    {
        if (Item->Text != NULL)
            ExFreePoolWithTag(Item->Text, W32K_TAG_MENU);
        Item->Text = Text;
    }
    else
    {
        ASSERT(Text == NULL);
    }
    if (Info->fMask & MIIM_STATE)
        Item->State = Info->fState & W32K_MENU_STATE_MASK;
    if (Info->fMask & MIIM_ID)
        Item->Id = Info->wID;
    if (Info->fMask & MIIM_SUBMENU)
    {
        SubMenu = NULL;
        if (Info->hSubMenu != NULL)
        {
            SubMenu = W32kValidateMenu(Info->hSubMenu);
            if (SubMenu == NULL)
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return FALSE;
            }
        }
        Item->SubMenu = Info->hSubMenu;
        W32kUseMenu(&Item->UsedMenu, SubMenu);
        if (SubMenu != NULL)
        {
            if (W32kMenuDepth(SubMenu, InterlockedIncrement64(&W32kMenuWalks), 0) > W32K_MAX_MENU_DEPTH)
            {
                Item->SubMenu = NULL;
                W32kUseMenu(&Item->UsedMenu, NULL);
                return FALSE;
            }
            SubMenu->Flags |= MF_POPUP;
            W32kUpdateMenuView(SubMenu);
            Item->Type |= MF_POPUP;
        }
        else
        {
            Item->Type &= ~MF_POPUP;
        }
    }
    if (Info->fMask & MIIM_CHECKMARKS)
    {
        Item->CheckBitmap = Info->hbmpChecked;
        Item->UncheckBitmap = Info->hbmpUnchecked;
    }
    if (Info->fMask & MIIM_DATA)
        Item->ItemData = Info->dwItemData;
    if (Info->fMask & MIIM_BITMAP)
        Item->Bitmap = Info->hbmpItem;

    if (Item->Text == NULL && !(Item->Type & MFT_OWNERDRAW) && Item->Bitmap == NULL)
        Item->Type |= MFT_SEPARATOR;
    return TRUE;
}

static
BOOLEAN
W32kInsertMenuItem(
    _In_opt_ HMENU Handle,
    _In_ UINT Id,
    _In_ UINT Flags,
    _In_ const MENUITEMINFOW *Info,
    _In_opt_ __drv_aliasesMem PWSTR Text)
{
    PW32K_MENU Menu;
    UINT Position;
    BOOLEAN Done;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kInsertMenuSlot(Handle, Id, Flags, &Position);
    if (Menu == NULL)
    {
        if (Text != NULL)
            ExFreePoolWithTag(Text, W32K_TAG_MENU);
        return Id == SC_TASKLIST && !(Flags & MF_BYPOSITION);
    }
    Done = W32kSetMenuItemInfo(&Menu->Items[Position], Info, Text);
    if (!Done)
        W32kRemoveMenuSlot(Menu, Position);
    return Done;
}

static
BOOLEAN
W32kModifyMenuItem(
    _In_opt_ HMENU Handle,
    _In_ UINT Id,
    _In_ UINT Flags,
    _In_ const MENUITEMINFOW *Info,
    _In_opt_ __drv_aliasesMem PWSTR Text)
{
    PW32K_MENU Menu;
    UINT Position;
    BOOLEAN Done;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kFindMenuItem(Handle, Id, Flags, &Position);
    if (Menu == NULL)
    {
        if (Text != NULL)
            ExFreePoolWithTag(Text, W32K_TAG_MENU);
        return Id == SC_TASKLIST && !(Flags & MF_BYPOSITION);
    }
    Done = W32kSetMenuItemInfo(&Menu->Items[Position], Info, Text);
    if (Done)
        Menu->Height = 0;
    return Done;
}

static
BOOLEAN
W32kSetMenuInfo(
    _In_opt_ HMENU Handle,
    _In_ const MENUINFO *Info,
    _In_ LONG64 Walk,
    _In_ ULONG Depth)
{
    PW32K_MENU Menu;
    UINT Index;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = (Depth == 0) ? W32kValidateMenu(Handle) : W32kUsedMenu(Handle);
    if (Menu == NULL || !W32kVisitMenu(Menu, Walk, Depth))
        return FALSE;

    if (Info->fMask & MIM_BACKGROUND)
        Menu->Background = Info->hbrBack;
    if (Info->fMask & MIM_HELPID)
        Menu->HelpId = Info->dwContextHelpID;
    if (Info->fMask & MIM_MAXHEIGHT)
        Menu->MaxHeight = Info->cyMax;
    if (Info->fMask & MIM_MENUDATA)
        Menu->MenuData = Info->dwMenuData;
    if (Info->fMask & MIM_STYLE)
        Menu->Style = Info->dwStyle;
    W32kUpdateMenuView(Menu);

    if ((Info->fMask & MIM_APPLYTOSUBMENUS) && Depth < W32K_MAX_MENU_DEPTH)
    {
        for (Index = 0; Index < Menu->ItemCount; Index++)
        {
            if (Menu->Items[Index].Type & MF_POPUP)
                W32kSetMenuInfo(Menu->Items[Index].SubMenu, Info, Walk, Depth + 1);
        }
    }
    return TRUE;
}

UINT
W32kGetMenuState(
    _In_opt_ HMENU Handle,
    _In_ UINT Id,
    _In_ UINT Flags)
{
    PW32K_MENU_ITEM Item;
    PW32K_MENU SubMenu;
    PW32K_MENU Menu;
    UINT Position;

    ASSERT(W32kIsUserLocked());

    Menu = W32kFindMenuItem(Handle, Id, Flags, &Position);
    if (Menu == NULL)
        return ~0u;
    Item = &Menu->Items[Position];
    if (!(Item->Type & MF_POPUP))
        return Item->Type | Item->State;
    SubMenu = W32kUsedMenu(Item->SubMenu);
    if (SubMenu == NULL)
        return ~0u;
    return (SubMenu->ItemCount << 8) | ((Item->State | Item->Type) & 0xFF);
}

static
HMENU
W32kGetSubMenu(
    _In_opt_ HMENU Handle,
    _In_ UINT Position)
{
    PW32K_MENU Menu;
    UINT Index;

    ASSERT(W32kIsUserLocked());

    Menu = W32kFindMenuItem(Handle, Position, MF_BYPOSITION, &Index);
    if (Menu == NULL || !(Menu->Items[Index].Type & MF_POPUP))
        return NULL;
    return Menu->Items[Index].SubMenu;
}

static
UINT
W32kGetMenuDefaultItem(
    _In_opt_ HMENU Handle,
    _In_ UINT ByPosition,
    _In_ UINT Flags,
    _In_ ULONG Depth)
{
    PW32K_MENU_ITEM Item = NULL;
    PW32K_MENU Menu;
    UINT Result;
    UINT Index;

    ASSERT(W32kIsUserLocked());

    Menu = (Depth == 0) ? W32kValidateMenu(Handle) : W32kUsedMenu(Handle);
    if (Menu == NULL)
        return ~0u;

    for (Index = 0; Index < Menu->ItemCount; Index++)
    {
        if (Menu->Items[Index].State & MFS_DEFAULT)
        {
            Item = &Menu->Items[Index];
            break;
        }
    }
    if (Item != NULL && !(Flags & GMDI_USEDISABLED) && (Item->State & MFS_DISABLED))
        Item = NULL;
    if (Item != NULL && (Item->Type & MF_POPUP) && (Flags & GMDI_GOINTOPOPUPS) && Depth < W32K_MAX_MENU_DEPTH)
    {
        Result = W32kGetMenuDefaultItem(Item->SubMenu, ByPosition, Flags, Depth + 1);
        if (Result != ~0u)
            return Result;
    }
    if (Item == NULL)
        return ~0u;
    return ByPosition ? Index : (UINT)Item->Id;
}

static
BOOLEAN
W32kSetMenuDefaultItem(
    _In_opt_ HMENU Handle,
    _In_ UINT Id,
    _In_ UINT ByPosition)
{
    PW32K_MENU Menu;
    BOOLEAN Done = FALSE;
    UINT Index;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kValidateMenu(Handle);
    if (Menu == NULL)
        return FALSE;

    for (Index = 0; Index < Menu->ItemCount; Index++)
        Menu->Items[Index].State &= ~MFS_DEFAULT;

    if (Id == ~0u)
        return TRUE;
    if (ByPosition)
    {
        if (Id >= Menu->ItemCount)
            return FALSE;
        Menu->Items[Id].State |= MFS_DEFAULT;
        return TRUE;
    }
    for (Index = 0; Index < Menu->ItemCount; Index++)
    {
        if (Menu->Items[Index].Id == Id)
        {
            Menu->Items[Index].State |= MFS_DEFAULT;
            Done = TRUE;
        }
    }
    return Done;
}

/* The lowest identifier from First on that an item of the menus has */
static
BOOLEAN
W32kNextMenuId(
    _In_opt_ HMENU Handle,
    _In_ UINT First,
    _Inout_ PUINT Next,
    _In_ LONG64 Walk,
    _In_ ULONG Depth)
{
    PW32K_MENU Menu;
    PW32K_MENU_ITEM Item;
    BOOLEAN Found = FALSE;
    UINT Index;

    ASSERT(W32kIsUserLocked());

    Menu = (Depth == 0) ? W32kValidateMenu(Handle) : W32kUsedMenu(Handle);
    if (Menu == NULL || !W32kVisitMenu(Menu, Walk, Depth))
        return FALSE;

    for (Index = 0; Index < Menu->ItemCount; Index++)
    {
        Item = &Menu->Items[Index];
        if (Item->Id >= First && Item->Id <= *Next)
        {
            *Next = (UINT)Item->Id;
            Found = TRUE;
        }
        if ((Item->Type & MF_POPUP) && Depth < W32K_MAX_MENU_DEPTH &&
            W32kNextMenuId(Item->SubMenu, First, Next, Walk, Depth + 1))
            Found = TRUE;
    }
    return Found;
}

static
BOOLEAN
W32kCheckMenuRadioItem(
    _In_opt_ HMENU Handle,
    _In_ UINT First,
    _In_ UINT Last,
    _In_ UINT Check,
    _In_ UINT Flags)
{
    PW32K_MENU FirstMenu = NULL;
    PW32K_MENU CheckMenu;
    PW32K_MENU_ITEM Item;
    BOOLEAN Done = FALSE;
    UINT Position;
    UINT Index;
    UINT Next;

    ASSERT(W32kIsUserLockedExclusive());

    for (Index = First; Index <= Last; Index++)
    {
        /* The range comes from the caller: only the items that are there count */
        if (!(Flags & MF_BYPOSITION))
        {
            Next = Last;
            if (!W32kNextMenuId(Handle, Index, &Next, InterlockedIncrement64(&W32kMenuWalks), 0))
                break;
            Index = Next;
        }
        CheckMenu = W32kFindMenuItem(Handle, Index, Flags, &Position);
        if (CheckMenu == NULL && (Flags & MF_BYPOSITION))
            break;
        if (CheckMenu != NULL)
        {
            if (FirstMenu == NULL)
                FirstMenu = CheckMenu;
            if (FirstMenu == CheckMenu)
            {
                Item = &CheckMenu->Items[Position];
                if (Item->Type != MFT_SEPARATOR)
                {
                    if (Index == Check)
                    {
                        Item->Type |= MFT_RADIOCHECK;
                        Item->State |= MFS_CHECKED;
                        Done = TRUE;
                    }
                    else
                    {
                        Item->State &= ~MFS_CHECKED;
                    }
                }
            }
        }
        if (Index == MAXUINT)
            break;
    }
    return Done;
}

static
NTSTATUS
W32kCopyMenuText(
    _In_ PCWSTR Text,
    _In_ BOOLEAN Ansi,
    _Inout_ MENUITEMINFOW *Info)
{
    ULONG Length = (ULONG)wcslen(Text);
    ULONG Bytes = Length * sizeof(WCHAR);
    ULONG Written = 0;
    ULONG Size;

    if (Ansi)
    {
        RtlUnicodeToMultiByteSize(&Size, Text, Bytes);
        Length = Size;
    }
    if (Info->dwTypeData == NULL || Info->cch == 0)
    {
        Info->cch = Length;
        return STATUS_SUCCESS;
    }

    _SEH2_TRY
    {
        if (Ansi)
        {
            ProbeForWrite(Info->dwTypeData, Info->cch, sizeof(UCHAR));
            RtlUnicodeToMultiByteN((PCHAR)Info->dwTypeData, Info->cch - 1, &Written, Text, Bytes);
            ((PCHAR)Info->dwTypeData)[Written] = '\0';
        }
        else
        {
            Written = min(Length, Info->cch - 1);
            ProbeForWrite(Info->dwTypeData, ((SIZE_T)Written + 1) * sizeof(WCHAR), sizeof(UCHAR));
            RtlCopyMemory(Info->dwTypeData, Text, Written * sizeof(WCHAR));
            Info->dwTypeData[Written] = UNICODE_NULL;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Info->cch <= Length + 1)
        Info->cch--;
    else
        Info->cch = Length;
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kClearMenuText(
    _In_ BOOLEAN Ansi,
    _Inout_ MENUITEMINFOW *Info)
{
    if (Info->dwTypeData != NULL && Info->cch != 0)
    {
        _SEH2_TRY
        {
            ProbeForWrite(Info->dwTypeData, Ansi ? sizeof(CHAR) : sizeof(WCHAR), sizeof(UCHAR));
            if (Ansi)
                *(PCHAR)Info->dwTypeData = '\0';
            else
                *Info->dwTypeData = UNICODE_NULL;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }
    Info->cch = 0;
    return STATUS_SUCCESS;
}

static
BOOLEAN
W32kGetMenuItemInfo(
    _In_opt_ HMENU Handle,
    _In_ UINT Id,
    _In_ UINT Flags,
    _Inout_ MENUITEMINFOW *Info,
    _In_ BOOLEAN Ansi)
{
    PW32K_MENU_ITEM Item;
    PW32K_MENU Menu;
    UINT Position;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(W32kIsUserLocked());

    if (Info->cbSize != sizeof(*Info))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Menu = W32kFindMenuItem(Handle, Id, Flags, &Position);
    if (Menu == NULL)
    {
        W32kSetLastError(ERROR_MENU_ITEM_NOT_FOUND);
        return FALSE;
    }
    Item = &Menu->Items[Position];

    if (Info->fMask & MIIM_TYPE)
    {
        if (Info->fMask & (MIIM_STRING | MIIM_FTYPE | MIIM_BITMAP))
        {
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
        Info->fType = Item->Type & W32K_MENU_TYPE_MASK;
        if (Item->Bitmap != NULL && !W32K_IS_MAGIC_BITMAP(Item->Bitmap))
            Info->fType |= MFT_BITMAP;
        Info->hbmpItem = Item->Bitmap;
        if (Info->fType & MFT_BITMAP)
        {
            Info->dwTypeData = (PWSTR)Item->Bitmap;
            Info->cch = 0;
        }
        else if (Info->fType & (MFT_OWNERDRAW | MFT_SEPARATOR))
        {
            Info->dwTypeData = NULL;
            Info->cch = 0;
        }
    }

    if (Info->fMask & (MIIM_TYPE | MIIM_STRING))
    {
        if (Item->Text == NULL)
            Status = W32kClearMenuText(Ansi, Info);
        else
            Status = W32kCopyMenuText(Item->Text, Ansi, Info);
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return FALSE;
        }
    }

    if (Info->fMask & MIIM_FTYPE)
        Info->fType = Item->Type & W32K_MENU_TYPE_MASK;
    if (Info->fMask & MIIM_BITMAP)
        Info->hbmpItem = Item->Bitmap;
    if (Info->fMask & MIIM_STATE)
        Info->fState = Item->State & W32K_MENU_STATE_MASK;
    if (Info->fMask & MIIM_ID)
        Info->wID = (UINT)Item->Id;
    if (Info->fMask & MIIM_DATA)
        Info->dwItemData = Item->ItemData;
    Info->hSubMenu = (Info->fMask & MIIM_SUBMENU) ? Item->SubMenu : NULL;
    if (Info->fMask & MIIM_CHECKMARKS)
    {
        Info->hbmpChecked = Item->CheckBitmap;
        Info->hbmpUnchecked = Item->UncheckBitmap;
    }
    return TRUE;
}

static
BOOLEAN
W32kIsMenuDisallowed(
    _In_ PW32K_WINDOW Window)
{
    return (Window->Style & (WS_CHILD | WS_POPUP)) == WS_CHILD;
}

HMENU
W32kWindowMenuHandle(
    _In_ PW32K_WINDOW Window)
{
    return W32kIsMenuDisallowed(Window) ? NULL : (HMENU)Window->Id;
}

BOOLEAN
W32kIsValidMenu(
    _In_opt_ HMENU Handle)
{
    ASSERT(W32kIsUserLocked());
    return W32kValidateMenu(Handle) != NULL;
}

BOOLEAN
W32kIsUsedMenu(
    _In_opt_ HMENU Handle)
{
    ASSERT(W32kIsUserLocked());
    return W32kUsedMenu(Handle) != NULL;
}

BOOLEAN
W32kSetWindowMenu(
    _Inout_ PW32K_WINDOW Window,
    _In_opt_ HMENU Handle)
{
    PW32K_INPUT_QUEUE Input;
    PW32K_MENU Menu = NULL;

    ASSERT(W32kIsUserLockedExclusive());

    if (Handle != NULL)
    {
        Menu = W32kValidateMenu(Handle);
        if (Menu == NULL)
        {
            W32kSetLastError(ERROR_INVALID_MENU_HANDLE);
            return FALSE;
        }
    }
    if (W32kIsMenuDisallowed(Window))
        return FALSE;

    Input = W32kWindowInput(Window);
    if (Input != NULL && (PW32K_WINDOW)Input->Capture == Window)
        W32kSetCaptureModeLocked(Input, NULL, GUI_INMENUMODE);

    if (Menu != NULL)
    {
        Menu->Window = W32kWindowHandle(Window);
        Menu->Height = 0;
    }
    Window->Id = (ULONG_PTR)Handle;
    W32kUseMenu(&Window->UsedMenu, Menu);
    W32kUpdateWindowView(Window);
    return TRUE;
}

VOID
W32kAttachCreateMenu(
    _Inout_ PW32K_WINDOW Window,
    _In_ HMENU Handle)
{
    PW32K_MENU Menu = W32kValidateMenu(Handle);

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Menu != NULL);
    ASSERT(!W32kIsMenuDisallowed(Window));

    Menu->Window = W32kWindowHandle(Window);
    Menu->Height = 0;
    Window->Id = (ULONG_PTR)Handle;
    W32kUseMenu(&Window->UsedMenu, Menu);
}

HMENU
W32kWindowSystemSubMenu(
    _In_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLocked());
    return W32kGetSubMenu(Window->SystemMenu, 0);
}

VOID
W32kFreeWindowMenus(
    _Inout_ PW32K_WINDOW Window)
{
    PVOID Owner = Window->Thread != NULL ? (PVOID)Window->Thread->Process : NULL;
    HMENU SystemMenu = Window->SystemMenu;

    ASSERT(W32kIsUserLockedExclusive());

    Window->SystemMenu = NULL;
    if (!W32kIsMenuDisallowed(Window))
        W32kDestroyOwnedMenu((HMENU)Window->Id, Owner);
    W32kDestroyOwnedMenu(SystemMenu, Owner);
    W32kUseMenu(&Window->UsedMenu, NULL);
}

static
VOID
W32kSetSysPopupBitmap(
    _In_ HMENU Handle,
    _In_ UINT Command,
    _In_ HBITMAP Bitmap)
{
    MENUITEMINFOW Info;

    RtlZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    Info.fMask = MIIM_BITMAP;
    Info.hbmpItem = Bitmap;
    W32kModifyMenuItem(Handle, Command, MF_BYCOMMAND, &Info, NULL);
}

static
HMENU
W32kCopySysPopup(
    _In_ BOOLEAN Mdi)
{
    W32K_LOAD_SYS_MENU_PARAMS Params;
    MENUINFO MenuInfo;
    PW32K_MENU Menu;
    ULONG OutputLength;
    PVOID Output;
    HMENU Handle = NULL;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());

    Params.Mdi = Mdi;
    Status = W32kCallClient(W32kCallbackLoadSysMenu, &Params, sizeof(Params), &Output, &OutputLength);
    ASSERT(W32kIsUserLockedExclusive());
    if (!NT_SUCCESS(Status) || Output == NULL || OutputLength < sizeof(HMENU))
        return NULL;
    _SEH2_TRY
    {
        ProbeForRead(Output, sizeof(HMENU), sizeof(UCHAR));
        Handle = *(volatile HMENU *)Output;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Handle = NULL;
    }
    _SEH2_END;

    Menu = W32kUsedMenu(Handle);
    if (Menu == NULL)
        return NULL;
    Menu->Flags |= MF_SYSMENU | MF_POPUP;
    W32kUpdateMenuView(Menu);

    RtlZeroMemory(&MenuInfo, sizeof(MenuInfo));
    MenuInfo.cbSize = sizeof(MenuInfo);
    MenuInfo.fMask = MIM_STYLE;
    MenuInfo.dwStyle = MNS_CHECKORBMP;
    W32kSetMenuInfo(Handle, &MenuInfo, InterlockedIncrement64(&W32kMenuWalks), 0);
    W32kSetSysPopupBitmap(Handle, SC_CLOSE, HBMMENU_POPUP_CLOSE);
    W32kSetSysPopupBitmap(Handle, SC_RESTORE, HBMMENU_POPUP_RESTORE);
    W32kSetSysPopupBitmap(Handle, SC_MAXIMIZE, HBMMENU_POPUP_MAXIMIZE);
    W32kSetSysPopupBitmap(Handle, SC_MINIMIZE, HBMMENU_POPUP_MINIMIZE);
    W32kSetMenuDefaultItem(Handle, SC_CLOSE, FALSE);
    return Handle;
}

static
HMENU
W32kBuildSystemMenu(
    _In_ PW32K_WINDOW Window,
    _In_opt_ HMENU Popup)
{
    MENUITEMINFOW Info;
    PW32K_MENU Menu;
    PW32K_MENU PopupMenu;
    HMENU Handle;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kCreateMenu(FALSE);
    if (Menu == NULL)
        return NULL;
    Menu->Flags = MF_SYSMENU;
    Menu->Window = W32kWindowHandle(Window);
    W32kUpdateMenuView(Menu);
    Handle = W32kMenuHandle(Menu);

    if (Popup == NULL)
        Popup = W32kCopySysPopup((Window->ExStyle & WS_EX_MDICHILD) != 0);
    Menu = W32kUsedMenu(Handle);
    if (Menu == NULL)
        return NULL;
    if (Popup == NULL || !W32kWindowAlive(Window))
    {
        W32kDestroyMenuObject(Menu, 0);
        return NULL;
    }

    if (Window->Class != NULL && (Window->Class->Style & CS_NOCLOSE))
        W32kDeleteMenu(Popup, SC_CLOSE, MF_BYCOMMAND);

    RtlZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    Info.fMask = MIIM_STATE | MIIM_ID | MIIM_FTYPE | MIIM_SUBMENU;
    Info.fType = MF_SYSMENU | MF_POPUP;
    Info.wID = HandleToUlong(Popup);
    Info.hSubMenu = Popup;
    W32kInsertMenuItem(Handle, ~0u, MF_SYSMENU | MF_POPUP | MF_BYPOSITION, &Info, NULL);

    if (Menu->ItemCount > 0)
    {
        Menu->Items[0].Type = MF_SYSMENU | MF_POPUP;
        Menu->Items[0].State = 0;
    }
    PopupMenu = W32kUsedMenu(Popup);
    if (PopupMenu != NULL)
    {
        PopupMenu->Flags |= MF_SYSMENU;
        W32kUpdateMenuView(PopupMenu);
    }
    return Handle;
}

static
BOOLEAN
W32kOwnsWindowMenus(
    _In_ PW32K_WINDOW Window)
{
    if (Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE))
        return FALSE;
    /* FIXME: the system menu of a window of another process */
    return Window->Thread != NULL && Window->Thread->Process == W32kGetCurrentProcess();
}

HMENU
W32kGetSystemMenu(
    _Inout_ PW32K_WINDOW Window,
    _In_ BOOLEAN Revert)
{
    W32K_THREAD_LOCK Lock;
    PW32K_MENU SubMenu;
    HMENU Handle;
    HMENU Result = NULL;

    ASSERT(W32kIsUserLockedExclusive());

    W32kThreadLock(Window, &Lock);
    if (Window->SystemMenu != NULL && Revert)
    {
        Handle = Window->SystemMenu;
        Window->SystemMenu = NULL;
        W32kDestroyOwnedMenu(Handle, Window->Thread->Process);
    }
    if (Window->SystemMenu == NULL && (Window->Style & WS_SYSMENU))
    {
        Handle = W32kBuildSystemMenu(Window, NULL);
        if (Handle != NULL && (!W32kWindowAlive(Window) || Window->SystemMenu != NULL))
            W32kDestroyOwnedMenu(Handle, W32kGetCurrentProcess());
        else
            Window->SystemMenu = Handle;
    }
    if (W32kWindowAlive(Window) && Window->SystemMenu != NULL)
    {
        Result = W32kGetSubMenu(Window->SystemMenu, 0);
        SubMenu = W32kUsedMenu(Result);
        if (SubMenu != NULL)
            SubMenu->SysMenuOwner = Window->SystemMenu;
    }
    if (W32kWindowAlive(Window))
        W32kUpdateWindowView(Window);
    W32kThreadUnlock(&Lock);
    return Revert ? NULL : Result;
}

static
BOOLEAN
W32kGetWindowScreenRect(
    _In_opt_ HWND Handle,
    _Out_ PRECT Rect,
    _Out_ PBOOLEAN RightToLeft)
{
    PW32K_WINDOW Window = W32kValidateWindow(Handle);

    if (Window == NULL)
        return FALSE;
    /* FIXME: the rectangle in the coordinates of the thread's DPI awareness */
    *Rect = Window->WindowRect;
    *RightToLeft = (Window->ExStyle & WS_EX_LAYOUTRTL) != 0;
    return TRUE;
}

static
VOID
W32kAdjustMenuItemRect(
    _In_ const W32K_MENU *Menu,
    _Inout_ PRECT Rect)
{
    LONG Scroll = Menu->Scrolling ? (LONG)Menu->ScrollPosition : 0;

    Rect->left += Menu->ItemsRect.left;
    Rect->right += Menu->ItemsRect.left;
    Rect->top += Menu->ItemsRect.top - Scroll;
    Rect->bottom += Menu->ItemsRect.top - Scroll;
}

static
BOOLEAN
W32kPointInRect(
    _In_ const RECT *Rect,
    _In_ POINT Point)
{
    return Point.x >= Rect->left && Point.x < Rect->right && Point.y >= Rect->top && Point.y < Rect->bottom;
}

static
W32K_MENU_HIT
W32kFindItemByCoords(
    _In_ const W32K_MENU *Menu,
    _In_ POINT Point,
    _Out_ PUINT Position)
{
    W32K_MENU_HIT Hit = W32kMenuHitBorder;
    BOOLEAN RightToLeft;
    RECT Rect;
    UINT Index;

    ASSERT(W32kIsUserLocked());

    *Position = W32K_NO_SELECTED_ITEM;
    if (!W32kGetWindowScreenRect(Menu->Window, &Rect, &RightToLeft) || !W32kPointInRect(&Rect, Point))
        return W32kMenuHitNowhere;

    if (RightToLeft)
        Point.x = Rect.right - 1 - Point.x;
    else
        Point.x -= Rect.left;
    Point.y -= Rect.top;

    if (!W32kPointInRect(&Menu->ItemsRect, Point))
    {
        if (!Menu->Scrolling || Point.x < Menu->ItemsRect.left || Point.x >= Menu->ItemsRect.right)
            return W32kMenuHitBorder;
        if (Point.y < Menu->ItemsRect.top)
        {
            Hit = W32kMenuHitScrollUp;
            Point.y = Menu->ItemsRect.top - 1;
        }
        else
        {
            Hit = W32kMenuHitScrollDown;
            Point.y = Menu->ItemsRect.bottom;
        }
    }

    for (Index = 0; Index < Menu->ItemCount; Index++)
    {
        Rect = Menu->Items[Index].Rect;
        W32kAdjustMenuItemRect(Menu, &Rect);
        if (W32kPointInRect(&Rect, Point))
        {
            *Position = Index;
            if (Hit != W32kMenuHitScrollUp && Hit != W32kMenuHitScrollDown)
                Hit = W32kMenuHitItem;
            break;
        }
    }
    return Hit;
}

#define W32K_MENU_COL_SPACE 4
#define W32K_MENU_BAR_LINE_SHADE 14
#define W32K_MENU_ARROW_WIDTH 7
#define W32K_MENU_ARROW_HEIGHT 11

typedef struct _W32K_MENU_METRIC_SESSION
{
    SIZE W32kMenuCharSize;
    LONG W32kMenuOwnerDrawHeight;
    HFONT W32kMenuFonts[2];
    LOGFONTW W32kMenuFontSource;
    UCHAR W32kMenuTransitionSequence;
} W32K_MENU_METRIC_SESSION;

W32K_DEFINE_SESSION_PART(W32kMenuMetricSession, W32K_MENU_METRIC_SESSION, NULL);

#define W32kMenuMetricSessionOf() W32K_FULL_SESSION(W32kMenuMetricSession, W32K_MENU_METRIC_SESSION)
#define W32kMenuCharSize (W32kMenuMetricSessionOf()->W32kMenuCharSize)
#define W32kMenuOwnerDrawHeight (W32kMenuMetricSessionOf()->W32kMenuOwnerDrawHeight)
#define W32kMenuFonts (W32kMenuMetricSessionOf()->W32kMenuFonts)
#define W32kMenuFontSource (W32kMenuMetricSessionOf()->W32kMenuFontSource)
#define W32kMenuTransitionSequence (W32kMenuMetricSessionOf()->W32kMenuTransitionSequence)

typedef struct _W32K_MENU_ITEM_SNAPSHOT
{
    W32K_MENU_ITEM Item;
    PWSTR Text;
    ULONG TextLength;
    W32K_POOL_LOCK TextLock;
} W32K_MENU_ITEM_SNAPSHOT, *PW32K_MENU_ITEM_SNAPSHOT;

HFONT
W32kGetMenuFont(
    _In_ BOOLEAN Bold)
{
    NONCLIENTMETRICSW Metrics;
    HFONT Font;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());

    W32kGetNonClientMetricsLocked(&Metrics, 0);
    /* A changed lfMenuFont replaces both menu fonts and the character size measured with them */
    if (RtlCompareMemory(&Metrics.lfMenuFont, &W32kMenuFontSource, sizeof(LOGFONTW)) != sizeof(LOGFONTW))
    {
        for (Index = 0; Index < RTL_NUMBER_OF(W32kMenuFonts); Index++)
        {
            if (W32kMenuFonts[Index] != NULL)
            {
                NtGdiDeleteObjectApp(W32kMenuFonts[Index]);
                W32kMenuFonts[Index] = NULL;
            }
        }
        W32kMenuFontSource = Metrics.lfMenuFont;
        W32kMenuCharSize.cx = 0;
        W32kMenuCharSize.cy = 0;
    }
    Font = W32kMenuFonts[Bold ? 1 : 0];
    if (Font != NULL)
        return Font;
    if (Bold)
        Metrics.lfMenuFont.lfWeight = min(Metrics.lfMenuFont.lfWeight + 300, 1000);
    Font = W32kKCreateSessionFont(&Metrics.lfMenuFont);
    W32kMenuFonts[Bold ? 1 : 0] = Font;
    return Font;
}

UINT
W32kMenuPrefixFormat(
    _In_ const W32K_MENU *Menu)
{
    return Menu->KeyboardCues || W32kGetSystemParameterLocked(SPI_GETKEYBOARDCUES) != 0 ? 0 : DT_HIDEPREFIX;
}

LONG
W32kGetCharDimensions(
    _In_ HDC Dc,
    _Out_opt_ PLONG Height)
{
    static const WCHAR Alphabet[] = L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    SIZE Size;

    if (Height != NULL)
        *Height = 0;
    if (!W32kKGetTextExtent(Dc, Alphabet, RTL_NUMBER_OF(Alphabet) - 1, &Size))
        return 0;
    if (Height != NULL)
        *Height = Size.cy;
    return (Size.cx / 26 + 1) / 2;
}

static
VOID
W32kEnsureMenuCharSize(
    _In_ HDC Dc)
{
    HGDIOBJ System;
    HFONT Previous;
    LONG Height;

    ASSERT(W32kIsUserLockedExclusive());

    if (W32kMenuCharSize.cx != 0)
        return;
    W32kMenuCharSize.cx = W32kGetCharDimensions(Dc, &Height);
    W32kMenuCharSize.cy = Height;
    System = W32kKStockObject(SYSTEM_FONT);
    Previous = System != NULL ? W32kKSelectFont(Dc, (HFONT)System) : NULL;
    W32kGetCharDimensions(Dc, &Height);
    W32kMenuOwnerDrawHeight = Height;
    if (Previous != NULL)
        W32kKSelectFont(Dc, Previous);
}

static
BOOLEAN
W32kMenuItemValid(
    _In_ const W32K_MENU *Menu,
    _In_ UINT Index)
{
    return !W32kMenuGone(Menu) && Index < Menu->ItemCount;
}

static
BOOLEAN
W32kSnapshotMenuItem(
    _In_ const W32K_MENU *Menu,
    _In_ UINT Index,
    _Out_ PW32K_MENU_ITEM_SNAPSHOT Snapshot)
{
    SIZE_T Length;

    ASSERT(W32kIsUserLocked());

    RtlZeroMemory(Snapshot, sizeof(*Snapshot));
    if (!W32kMenuItemValid(Menu, Index))
        return FALSE;
    Snapshot->Item = Menu->Items[Index];
    Snapshot->Item.Text = NULL;
    if (Menu->Items[Index].Text == NULL)
        return TRUE;
    Length = wcsnlen(Menu->Items[Index].Text, W32K_MAX_MENU_TEXT);
    Snapshot->Text = ExAllocatePoolWithTag(PagedPool, (Length + 1) * sizeof(WCHAR), W32K_TAG_MENU);
    if (Snapshot->Text == NULL)
        return FALSE;
    RtlCopyMemory(Snapshot->Text, Menu->Items[Index].Text, Length * sizeof(WCHAR));
    Snapshot->Text[Length] = UNICODE_NULL;
    ASSERT(Length <= W32K_MAX_MENU_TEXT);
    Snapshot->TextLength = (ULONG)Length;
    Snapshot->Item.Text = Snapshot->Text;
    W32kPushPoolLock(Snapshot->Text, W32K_TAG_MENU, &Snapshot->TextLock);
    return TRUE;
}

static
VOID
W32kReleaseMenuItemSnapshot(
    _Inout_ PW32K_MENU_ITEM_SNAPSHOT Snapshot)
{
    if (Snapshot->Text != NULL)
    {
        ASSERT(Snapshot->TextLock.Pool == Snapshot->Text);
        W32kPopAndFreePoolLock(&Snapshot->TextLock);
    }
    Snapshot->Text = NULL;
    Snapshot->Item.Text = NULL;
}

/* The item geometry goes back by position: a callback that inserted or removed items moved it */
static
VOID
W32kStoreMenuItemGeometry(
    _Inout_ PW32K_MENU Menu,
    _In_ UINT Index,
    _In_ const W32K_MENU_ITEM *Item)
{
    if (!W32kMenuItemValid(Menu, Index))
        return;
    Menu->Items[Index].Rect = Item->Rect;
    Menu->Items[Index].TabX = Item->TabX;
    Menu->Items[Index].BitmapSize = Item->BitmapSize;
}

static
VOID
W32kSendMenuMessage(
    _In_opt_ PW32K_WINDOW Owner,
    _In_ UINT Message,
    _Inout_ PVOID Data)
{
    MEASUREITEMSTRUCT *Measure;
    DRAWITEMSTRUCT *Draw;
    SIZE Measured;
    SIZE Given;
    ULONG Dpi;
    INT Level;

    if (Owner == NULL || !W32kWindowAlive(Owner))
        return;
    ASSERT(Message == WM_MEASUREITEM || Message == WM_DRAWITEM);
    Dpi = W32kWindowVirtualDpi(Owner);
    if (Dpi == 0)
    {
        W32kSendMessage(Owner, Message, 0, (LPARAM)Data, TRUE);
        return;
    }
    if (Message == WM_MEASUREITEM)
    {
        Measure = Data;
        Measured.cx = (LONG)Measure->itemWidth;
        Measured.cy = (LONG)Measure->itemHeight;
        Given.cx = W32kDpiToLogical(Measured.cx, Dpi);
        Given.cy = W32kDpiToLogical(Measured.cy, Dpi);
        Measure->itemWidth = (UINT)Given.cx;
        Measure->itemHeight = (UINT)Given.cy;
        W32kSendMessage(Owner, Message, 0, (LPARAM)Data, TRUE);
        Measure->itemWidth = Measure->itemWidth == (UINT)Given.cx ?
                             (UINT)Measured.cx : (UINT)W32kDpiToPhysical((LONG)Measure->itemWidth, Dpi);
        Measure->itemHeight = Measure->itemHeight == (UINT)Given.cy ?
                              (UINT)Measured.cy : (UINT)W32kDpiToPhysical((LONG)Measure->itemHeight, Dpi);
        return;
    }
    Draw = Data;
    Level = W32kDpiBeginScale(Draw->hDC, W32K_DEFAULT_DPI, Dpi);
    W32kDpiRectToLogical(&Draw->rcItem, Dpi);
    W32kSendMessage(Owner, Message, 0, (LPARAM)Data, TRUE);
    W32kDpiEndScale(Draw->hDC, Level);
}

VOID
W32kGetBitmapItemSize(
    _Inout_ PW32K_MENU_ITEM Item,
    _Out_ PSIZE Size,
    _In_opt_ PW32K_WINDOW Owner)
{
    MEASUREITEMSTRUCT Measure;
    BITMAP Info;

    ASSERT(W32kIsUserLockedExclusive());

    Size->cx = 0;
    Size->cy = 0;
    switch ((INT_PTR)Item->Bitmap)
    {
        case (INT_PTR)HBMMENU_CALLBACK:
            RtlZeroMemory(&Measure, sizeof(Measure));
            Measure.CtlType = ODT_MENU;
            Measure.itemID = (UINT)Item->Id;
            Measure.itemWidth = Item->Rect.right - Item->Rect.left;
            Measure.itemHeight = Item->Rect.bottom - Item->Rect.top;
            Measure.itemData = Item->ItemData;
            W32kSendMenuMessage(Owner, WM_MEASUREITEM, &Measure);
            Size->cx = (LONG)Measure.itemWidth;
            Size->cy = (LONG)Measure.itemHeight;
            return;

        case (INT_PTR)HBMMENU_SYSTEM:
        case (INT_PTR)HBMMENU_MBAR_RESTORE:
        case (INT_PTR)HBMMENU_MBAR_MINIMIZE:
        case (INT_PTR)HBMMENU_MBAR_MINIMIZE_D:
        case (INT_PTR)HBMMENU_MBAR_CLOSE:
        case (INT_PTR)HBMMENU_MBAR_CLOSE_D:
            Size->cx = W32kWindowMetric(Owner, SM_CYMENU) - 4;
            Size->cy = Size->cx;
            return;

        case (INT_PTR)HBMMENU_POPUP_CLOSE:
        case (INT_PTR)HBMMENU_POPUP_RESTORE:
        case (INT_PTR)HBMMENU_POPUP_MAXIMIZE:
        case (INT_PTR)HBMMENU_POPUP_MINIMIZE:
            Size->cx = W32kGetSystemMetric(SM_CXMENUSIZE);
            Size->cy = W32kGetSystemMetric(SM_CYMENUSIZE);
            return;

        default:
            break;
    }
    if (W32kKGetBitmap(Item->Bitmap, &Info))
    {
        Size->cx = Info.bmWidth;
        Size->cy = Info.bmHeight;
    }
}

static
VOID
W32kCalcMenuItemSize(
    _In_ HDC Dc,
    _Inout_ PW32K_MENU_ITEM_SNAPSHOT Snapshot,
    _In_opt_ PW32K_WINDOW Owner,
    _In_ LONG OriginX,
    _In_ LONG OriginY,
    _In_ BOOLEAN MenuBar,
    _Inout_ PW32K_MENU Menu)
{
    PW32K_MENU_ITEM Item = &Snapshot->Item;
    LONG CheckWidth = W32kGetSystemMetric(SM_CXMENUCHECK);
    LONG ItemHeight, TextHeight, TextWidth, Height;
    MEASUREITEMSTRUCT Measure;
    HFONT PreviousFont = NULL;
    RECT Text, After;
    PWCHAR Tab;
    SIZE Size;
    ULONG Before;

    ASSERT(W32kIsUserLockedExclusive());

    W32kEnsureMenuCharSize(Dc);
    Item->Rect.left = OriginX;
    Item->Rect.top = OriginY;
    Item->Rect.right = OriginX;
    Item->Rect.bottom = OriginY;

    if (Item->Type & MF_OWNERDRAW)
    {
        RtlZeroMemory(&Measure, sizeof(Measure));
        Measure.CtlType = ODT_MENU;
        Measure.itemID = (UINT)Item->Id;
        Measure.itemData = Item->ItemData;
        Measure.itemHeight = (UINT)W32kMenuOwnerDrawHeight;
        W32kSendMenuMessage(Owner, WM_MEASUREITEM, &Measure);
        Item->Rect.right += (LONG)Measure.itemWidth + 2 * W32kMenuCharSize.cx;
        if (MenuBar)
            Item->Rect.bottom += W32kWindowMetric(Owner, SM_CYMENUSIZE);
        else
            Item->Rect.bottom += (LONG)Measure.itemHeight;
        return;
    }

    if (!MenuBar && W32kIsMenuThemed(Menu))
    {
        W32kCalcThemedMenuItemSize(Dc, Item, Snapshot->Text, Snapshot->TextLength, Owner, Menu);
        return;
    }

    if (Item->Type & MF_SEPARATOR)
    {
        Item->Rect.bottom += W32kGetSystemMetric(SM_CYMENUSIZE) / 2;
        if (!MenuBar)
            Item->Rect.right += W32K_MENU_ARROW_WIDTH + W32kMenuCharSize.cx;
        return;
    }

    ItemHeight = 0;
    Item->TabX = 0;
    if (!MenuBar)
    {
        if (Item->Bitmap != NULL)
        {
            W32kGetBitmapItemSize(Item, &Size, Owner);
            Item->BitmapSize = Size;
            Menu->TextOffset = (USHORT)max((LONG)Menu->TextOffset, Size.cx);
            Item->Rect.right += Size.cx + 2;
            ItemHeight = Size.cy + 2;
        }
        if (!(Menu->Style & MNS_NOCHECK))
            Item->Rect.right += CheckWidth;
        Item->Rect.right += 4 + W32kMenuCharSize.cx;
        Item->TabX = (UINT)Item->Rect.right;
        Item->Rect.right += W32K_MENU_ARROW_WIDTH;
    }
    else if (Item->Bitmap != NULL)
    {
        W32kGetBitmapItemSize(Item, &Size, Owner);
        Item->BitmapSize = Size;
        Item->Rect.right += Size.cx;
        if (Snapshot->Text != NULL)
            Item->Rect.right += 2;
        ItemHeight = Size.cy;
    }

    if (!(Item->Type & MF_SYSMENU) && Snapshot->Text != NULL)
    {
        Text = Item->Rect;
        if (Item->State & MFS_DEFAULT)
            PreviousFont = W32kKSelectFont(Dc, W32kGetMenuFont(TRUE));
        if (MenuBar)
        {
            TextHeight = W32kKDrawText(Dc, Snapshot->Text, (INT)Snapshot->TextLength, &Text, DT_SINGLELINE | DT_CALCRECT);
            Item->Rect.right += Text.right - Text.left;
            ItemHeight = max(max(ItemHeight, TextHeight), W32kWindowMetric(Owner, SM_CYMENU) - 1);
            Item->Rect.right += 2 * (W32kIsMenuThemed(Menu) ? W32kThemedMenuBarMargin() : W32kMenuCharSize.cx);
        }
        else
        {
            Tab = wcschr(Snapshot->Text, L'\t');
            if (Tab != NULL)
            {
                After = Text;
                Before = (ULONG)(Tab - Snapshot->Text);
                TextHeight = W32kKDrawText(Dc, Snapshot->Text, (INT)Before, &Text, DT_SINGLELINE | DT_CALCRECT);
                TextWidth = Text.right - Text.left;
                Height = W32kKDrawText(Dc, Tab + 1, (INT)(Snapshot->TextLength - Before - 1), &After,
                                       DT_SINGLELINE | DT_CALCRECT);
                Item->TabX += (UINT)TextWidth;
                TextHeight = max(TextHeight, Height);
                TextWidth += W32kMenuCharSize.cx + After.right - After.left;
            }
            else
            {
                TextHeight = W32kKDrawText(Dc, Snapshot->Text, (INT)Snapshot->TextLength, &Text,
                                           DT_SINGLELINE | DT_CALCRECT);
                TextWidth = Text.right - Text.left;
                Item->TabX += (UINT)TextWidth;
            }
            Item->Rect.right += 2 + TextWidth;
            ItemHeight = max(ItemHeight, max(TextHeight + 2, W32kMenuCharSize.cy + 4));
        }
        if (PreviousFont != NULL)
            W32kKSelectFont(Dc, PreviousFont);
    }
    else if (MenuBar)
    {
        ItemHeight = max(ItemHeight, W32kWindowMetric(Owner, SM_CYMENU) - 1);
    }
    Item->Rect.bottom += ItemHeight;
}

/* The row of a menu bar above its items */
#define W32K_MENU_BAR_TOP_ROW 1

static
VOID
W32kCalcMenuBarSize(
    _In_ HDC Dc,
    _Inout_ PRECT Rect,
    _Inout_ PW32K_MENU Menu,
    _In_opt_ PW32K_WINDOW Owner)
{
    W32K_MENU_ITEM_SNAPSHOT Snapshot;
    UINT Start, Index, HelpPosition;
    LONG OriginX, OriginY;
    PW32K_MENU_ITEM Item;

    ASSERT(W32kIsUserLockedExclusive());

    if (Menu->ItemCount == 0)
        return;
    Menu->ItemsRect.left = 0;
    Menu->ItemsRect.top = 0;
    /* The frame of a very narrow window leaves less than nothing for the bar */
    Menu->ItemsRect.right = max(Rect->right - Rect->left, 0);
    Menu->ItemsRect.bottom = W32K_MENU_BAR_TOP_ROW;
    Start = 0;
    HelpPosition = MAXUINT;
    Menu->TextOffset = 0;
    while (Start < Menu->ItemCount)
    {
        OriginX = Menu->ItemsRect.left;
        OriginY = Menu->ItemsRect.bottom;
        for (Index = Start; Index < Menu->ItemCount; Index++)
        {
            if (HelpPosition == MAXUINT && (Menu->Items[Index].Type & MF_RIGHTJUSTIFY))
                HelpPosition = Index;
            if (Index != Start && (Menu->Items[Index].Type & (MF_MENUBREAK | MF_MENUBARBREAK)))
                break;
            if (!W32kSnapshotMenuItem(Menu, Index, &Snapshot))
                break;
            W32kCalcMenuItemSize(Dc, &Snapshot, Owner, OriginX, OriginY, TRUE, Menu);
            W32kReleaseMenuItemSnapshot(&Snapshot);
            if (W32kMenuGone(Menu))
                return;
            if (Snapshot.Item.Rect.right > Menu->ItemsRect.right)
            {
                if (Index != Start)
                    break;
                Snapshot.Item.Rect.right = Menu->ItemsRect.right;
            }
            W32kStoreMenuItemGeometry(Menu, Index, &Snapshot.Item);
            Menu->ItemsRect.bottom = max(Menu->ItemsRect.bottom, Snapshot.Item.Rect.bottom);
            OriginX = Snapshot.Item.Rect.right;
        }
        Index = min(Index, Menu->ItemCount);
        if (Index == Start)
            break;
        while (Start < Index)
            Menu->Items[Start++].Rect.bottom = Menu->ItemsRect.bottom;
    }

    W32kOffsetRect(&Menu->ItemsRect, Rect->left, Rect->top);
    ASSERT(Menu->ItemsRect.left <= Menu->ItemsRect.right);
    ASSERT(Menu->ItemsRect.top <= Menu->ItemsRect.bottom);
    Menu->Width = (USHORT)(Menu->ItemsRect.right - Menu->ItemsRect.left);
    Menu->Height = (USHORT)(Menu->ItemsRect.bottom - Menu->ItemsRect.top);
    Rect->bottom = Menu->ItemsRect.bottom;

    if (HelpPosition == MAXUINT || HelpPosition >= Menu->ItemCount)
        return;
    Index = Menu->ItemCount - 1;
    Item = &Menu->Items[Index];
    OriginY = Item->Rect.top;
    OriginX = Rect->right - Rect->left;
    for (;;)
    {
        if (Item->Rect.top != OriginY || Item->Rect.right >= OriginX)
            break;
        Item->Rect.left += OriginX - Item->Rect.right;
        Item->Rect.right = OriginX;
        OriginX = Item->Rect.left;
        if (Index == HelpPosition)
            break;
        Index--;
        Item--;
    }
}

/* A menu bar a change left without a layout is laid out again where it was; the menu may be gone after the measure callbacks */
static
VOID
W32kUpdateInvalidMenuBarLayout(
    _Inout_ PW32K_MENU Menu)
{
    W32K_THREAD_LOCK MenuLock;
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    RECT Bar;
    HDC Dc;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!(Menu->Header.Flags & W32K_USER_OBJECT_DESTROYED));

    if ((Menu->Flags & MF_POPUP) || Menu->Height != 0)
        return;
    Window = W32kValidateWindow(Menu->Window);
    if (Window == NULL)
        return;
    Dc = W32kGetDcEx(Window, NULL, DCX_CACHE | DCX_WINDOW);
    if (Dc == NULL)
        return;
    W32kThreadLock(Menu, &MenuLock);
    W32kThreadLock(Window, &Lock);
    W32kKSelectFont(Dc, W32kGetMenuFont(FALSE));
    Bar = Menu->ItemsRect;
    W32kCalcMenuBarSize(Dc, &Bar, Menu, Window);
    W32kReleaseDc(Dc, FALSE);
    W32kThreadUnlock(&Lock);
    W32kThreadUnlock(&MenuLock);
}

UINT
W32kMenuBarHeight(
    _In_ PW32K_WINDOW Window,
    _In_ LONG Width,
    _In_ LONG OriginX,
    _In_ LONG OriginY)
{
    W32K_THREAD_LOCK MenuLock;
    W32K_THREAD_LOCK Lock;
    PW32K_MENU Menu;
    RECT Bar;
    UINT Height;
    HDC Dc;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kUsedMenu(W32kWindowMenuHandle(Window));
    if (Menu == NULL)
        return 0;
    Dc = W32kGetDcEx(Window, NULL, DCX_CACHE | DCX_WINDOW);
    if (Dc == NULL)
        return 0;
    W32kThreadLock(Menu, &MenuLock);
    W32kThreadLock(Window, &Lock);
    W32kKSelectFont(Dc, W32kGetMenuFont(FALSE));
    Bar.left = OriginX;
    Bar.top = OriginY;
    Bar.right = OriginX + Width;
    Bar.bottom = OriginY + W32kWindowMetric(Window, SM_CYMENU);
    W32kCalcMenuBarSize(Dc, &Bar, Menu, Window);
    Height = Menu->Height;
    W32kReleaseDc(Dc, FALSE);
    W32kThreadUnlock(&Lock);
    W32kThreadUnlock(&MenuLock);
    return Height;
}

/* The submenu arrow, drawn as Windows draws it: DFCS_MENUARROW through a monochrome bitmap */
static
VOID
W32kDrawPopupArrow(
    _In_ HDC Dc,
    _In_ const RECT *Rect)
{
    HGDIOBJ Previous;
    HBITMAP Bitmap;
    HDC Memory;
    RECT Arrow = { 0, 0, W32K_MENU_ARROW_WIDTH, W32K_MENU_ARROW_HEIGHT };

    Bitmap = NtGdiCreateBitmap(W32K_MENU_ARROW_WIDTH, W32K_MENU_ARROW_HEIGHT, 1, 1, NULL);
    if (Bitmap == NULL)
        return;
    Memory = NtGdiCreateCompatibleDC(Dc);
    if (Memory != NULL)
    {
        Previous = NtGdiSelectBitmap(Memory, Bitmap);
        W32kDrawFrameMenu(Memory, &Arrow, DFCS_MENUARROW);
        NtGdiBitBlt(Dc, Rect->right - W32K_MENU_ARROW_WIDTH - 1, (Rect->top + Rect->bottom - W32K_MENU_ARROW_HEIGHT) / 2,
                    W32K_MENU_ARROW_WIDTH, W32K_MENU_ARROW_HEIGHT, Memory, 0, 0, SRCCOPY, CLR_INVALID, 0);
        if (Previous != NULL)
            NtGdiSelectBitmap(Memory, Previous);
        NtGdiDeleteObjectApp(Memory);
    }
    NtGdiDeleteObjectApp(Bitmap);
}

static
UINT
W32kMenuOwnerDrawState(
    _In_ const W32K_MENU *Menu,
    _In_ UINT State,
    _In_ BOOLEAN WithDefault)
{
    UINT Result = 0;

    if (State & MF_CHECKED)
        Result |= ODS_CHECKED;
    if (WithDefault && (State & MF_DEFAULT))
        Result |= ODS_DEFAULT;
    if (WithDefault && (State & MF_DISABLED))
        Result |= ODS_DISABLED;
    if (State & MF_GRAYED)
        Result |= ODS_GRAYED | ODS_DISABLED;
    if (State & MF_HILITE)
        Result |= ODS_SELECTED;
    if (!Menu->KeyboardCues)
        Result |= ODS_NOACCEL;
    return Result;
}

VOID
W32kDrawBitmapItem(
    _In_opt_ PW32K_WINDOW Window,
    _In_ HDC Dc,
    _In_ const W32K_MENU_ITEM *Item,
    _In_ const RECT *Rect,
    _In_ PW32K_MENU Menu,
    _In_opt_ PW32K_WINDOW Owner,
    _In_ UINT Action)
{
    static const WCHAR Marlett[] = L"Marlett";
    static const BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    LONG Width = Rect->right - Rect->left;
    LONG Height = Rect->bottom - Rect->top;
    HBITMAP Bitmap = Item->Bitmap;
    PW32K_WINDOW IconWindow;
    DRAWITEMSTRUCT Draw;
    LOGFONTW Logical;
    HFONT Font, PreviousFont;
    HGDIOBJ Previous;
    HICON Icon;
    BITMAP Info;
    BOOLEAN Grayed = FALSE;
    INT Type = W32K_NC_BUTTON_MENU_CLOSE;
    BOOLEAN Inverted;
    WCHAR Glyph = 0;
    LONG Top;
    HDC Memory;
    RECT Button;

    ASSERT(W32kIsUserLockedExclusive());

    if (W32K_IS_MAGIC_BITMAP(Bitmap))
    {
        switch ((INT_PTR)Bitmap)
        {
            case (INT_PTR)HBMMENU_SYSTEM:
                IconWindow = Item->ItemData != 0 ? W32kValidateWindow((HWND)Item->ItemData) : NULL;
                Icon = IconWindow != NULL ? W32kNcIcon(IconWindow, TRUE) : W32kDefaultWindowIcon();
                if (Icon != NULL)
                    W32kDrawIcon(Dc, Rect->left, Rect->top, Icon, Width, Height, 0, NULL, DI_NORMAL);
                return;
            case (INT_PTR)HBMMENU_MBAR_RESTORE:
                Type = W32K_NC_BUTTON_MENU_RESTORE;
                break;
            case (INT_PTR)HBMMENU_MBAR_MINIMIZE:
                Type = W32K_NC_BUTTON_MENU_MIN;
                break;
            case (INT_PTR)HBMMENU_MBAR_MINIMIZE_D:
                Type = W32K_NC_BUTTON_MENU_MIN;
                Grayed = TRUE;
                break;
            case (INT_PTR)HBMMENU_MBAR_CLOSE:
                Type = W32K_NC_BUTTON_MENU_CLOSE;
                break;
            case (INT_PTR)HBMMENU_MBAR_CLOSE_D:
                Type = W32K_NC_BUTTON_MENU_CLOSE;
                Grayed = TRUE;
                break;
            case (INT_PTR)HBMMENU_CALLBACK:
                RtlZeroMemory(&Draw, sizeof(Draw));
                Draw.CtlType = ODT_MENU;
                Draw.itemID = (UINT)Item->Id;
                Draw.itemAction = Action;
                Draw.itemState = W32kMenuOwnerDrawState(Menu, Item->State, TRUE);
                Draw.hwndItem = (HWND)W32kMenuHandle(Menu);
                Draw.hDC = Dc;
                Draw.itemData = Item->ItemData;
                Draw.rcItem = *Rect;
                W32kSendMenuMessage(Owner, WM_DRAWITEM, &Draw);
                return;
            case (INT_PTR)HBMMENU_POPUP_CLOSE:
                Glyph = 0x72;
                break;
            case (INT_PTR)HBMMENU_POPUP_RESTORE:
                Glyph = 0x32;
                break;
            case (INT_PTR)HBMMENU_POPUP_MAXIMIZE:
                Glyph = 0x31;
                break;
            case (INT_PTR)HBMMENU_POPUP_MINIMIZE:
                Glyph = 0x30;
                break;
            default:
                return;
        }

        if (Glyph != 0)
        {
            RtlZeroMemory(&Logical, sizeof(Logical));
            Logical.lfHeight = min(Height, Width) - 5;
            Logical.lfWeight = FW_NORMAL;
            Logical.lfCharSet = SYMBOL_CHARSET;
            RtlCopyMemory(Logical.lfFaceName, Marlett, sizeof(Marlett));
            Font = W32kKCreateFont(&Logical);
            if (Font == NULL)
                return;
            PreviousFont = W32kKSelectFont(Dc, Font);
            W32kKTextOut(Dc, Rect->left, Rect->top + 2, 0, NULL, &Glyph, 1);
            if (PreviousFont != NULL)
                W32kKSelectFont(Dc, PreviousFont);
            NtGdiDeleteObjectApp(Font);
        }
        else if (Window != NULL)
        {
            Button = *Rect;
            Button.left++;
            Button.top++;
            Button.right--;
            Button.bottom--;
            W32kDrawMenuButton(Window, Dc, &Button, Type, (Item->State & MF_HILITE) != 0, Grayed);
        }
        return;
    }

    if (Bitmap == NULL || !W32kKGetBitmap(Bitmap, &Info))
        return;
    Memory = NtGdiCreateCompatibleDC(Dc);
    if (Memory == NULL)
        return;
    Previous = NtGdiSelectBitmap(Memory, Bitmap);
    Top = Height > Info.bmHeight ? Rect->top + (Height - Info.bmHeight) / 2 : Rect->top;
    if (W32kKIsAlphaBitmap(Bitmap))
    {
        Width = min(Width, Info.bmWidth);
        Height = min(Height, Info.bmHeight);
        NtGdiAlphaBlend(Dc, Rect->left, Top, Width, Height, Memory, 0, 0, Width, Height, Blend, NULL);
    }
    else
    {
        Inverted = (Item->State & MF_HILITE) && !W32kIsMenuThemed(Menu);
        if (Inverted)
            W32kKSetBkColor(Dc, W32kGetSysColor(COLOR_HIGHLIGHT));
        NtGdiBitBlt(Dc, Rect->left, Top, Width, Height, Memory, 0, 0, Inverted ? NOTSRCCOPY : SRCCOPY, CLR_INVALID, 0);
    }
    if (Previous != NULL)
        NtGdiSelectBitmap(Memory, Previous);
    NtGdiDeleteObjectApp(Memory);
}

static
VOID
W32kDrawMenuItemText(
    _In_ HDC Dc,
    _In_reads_(Count) PCWSTR Text,
    _In_ INT Count,
    _Inout_ PRECT Rect,
    _In_ UINT Format,
    _In_ UINT State,
    _In_ BOOLEAN FlatMenu)
{
    if (State & MF_GRAYED)
    {
        if (!FlatMenu && !(State & MF_HILITE))
        {
            W32kOffsetRect(Rect, 1, 1);
            W32kKSetTextColor(Dc, W32kGetSysColor(COLOR_BTNHIGHLIGHT));
            W32kKDrawText(Dc, Text, Count, Rect, Format);
            W32kOffsetRect(Rect, -1, -1);
        }
        W32kKSetTextColor(Dc, W32kGetSysColor(FlatMenu ? COLOR_GRAYTEXT : COLOR_BTNSHADOW));
    }
    W32kKDrawText(Dc, Text, Count, Rect, Format);
}

static
VOID
W32kDrawMenuItem(
    _In_opt_ PW32K_WINDOW Window,
    _Inout_ PW32K_MENU Menu,
    _In_opt_ PW32K_WINDOW Owner,
    _In_ HDC Dc,
    _In_ UINT Index,
    _In_ BOOLEAN MenuBar,
    _In_ UINT Action)
{
    W32K_MENU_ITEM_SNAPSHOT Snapshot;
    PW32K_MENU_ITEM Item = &Snapshot.Item;
    LONG CheckWidth = W32kGetSystemMetric(SM_CXMENUCHECK);
    LONG CheckHeight = W32kGetSystemMetric(SM_CYMENUCHECK);
    COLORREF OldBk, OldText;
    DRAWITEMSTRUCT Draw;
    BOOLEAN FlatMenu, Themed, Checked;
    HGDIOBJ PreviousPen, Previous;
    HRGN OldClip, Clip;
    RECT Rect, Bitmap, Part, Check;
    POINT Origin;
    HFONT PreviousFont;
    HBITMAP Mark, Created;
    HDC Memory;
    UINT Format;
    LONG Middle;
    INT Background;
    ULONG Length;

    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kSnapshotMenuItem(Menu, Index, &Snapshot))
        return;

    if (Item->Type & MF_SYSMENU)
    {
        if (Window != NULL && !(Window->Style & WS_MINIMIZE))
            W32kDrawNcSysButton(Window, Dc, (Item->State & (MF_HILITE | MF_MOUSESELECT)) != 0);
        W32kReleaseMenuItemSnapshot(&Snapshot);
        return;
    }

    Rect = Item->Rect;
    W32kAdjustMenuItemRect(Menu, &Rect);
    if (Rect.left >= Rect.right || Rect.top >= Rect.bottom ||
        max(Rect.left, Menu->ItemsRect.left) >= min(Rect.right, Menu->ItemsRect.right) ||
        max(Rect.top, Menu->ItemsRect.top) >= min(Rect.bottom, Menu->ItemsRect.bottom))
    {
        W32kReleaseMenuItemSnapshot(&Snapshot);
        return;
    }

    FlatMenu = W32kGetSystemParameterLocked(SPI_GETFLATMENU) != 0;
    Themed = W32kIsMenuThemed(Menu);
    Background = (MenuBar && FlatMenu) ? COLOR_MENUBAR : COLOR_MENU;
    if ((Item->State & MF_HILITE) && !Themed)
    {
        if (MenuBar && !FlatMenu)
        {
            W32kKSetTextColor(Dc, W32kGetSysColor(COLOR_MENUTEXT));
            W32kKSetBkColor(Dc, W32kGetSysColor(COLOR_MENU));
        }
        else
        {
            W32kKSetTextColor(Dc, W32kGetSysColor((Item->State & MF_GRAYED) ? COLOR_GRAYTEXT : COLOR_HIGHLIGHTTEXT));
            W32kKSetBkColor(Dc, W32kGetSysColor(COLOR_HIGHLIGHT));
        }
    }
    else
    {
        W32kKSetTextColor(Dc, W32kGetSysColor((Item->State & MF_GRAYED) ? COLOR_GRAYTEXT : COLOR_MENUTEXT));
        W32kKSetBkColor(Dc, W32kGetSysColor(Background));
    }

    OldClip = NtGdiCreateRectRgn(0, 0, 0, 0);
    if (OldClip != NULL && NtGdiGetRandomRgn(Dc, OldClip, W32K_RANDOM_RGN_MIRROR_RTL | 1) <= 0)
    {
        NtGdiDeleteObjectApp(OldClip);
        OldClip = NULL;
    }
    Clip = NtGdiCreateRectRgn(Menu->ItemsRect.left, Menu->ItemsRect.top, Menu->ItemsRect.right, Menu->ItemsRect.bottom);
    if (Clip != NULL)
    {
        NtGdiExtSelectClipRgn(Dc, Clip, RGN_AND);
        NtGdiDeleteObjectApp(Clip);
    }

    if (Item->Type & MF_OWNERDRAW)
    {
        RtlZeroMemory(&Draw, sizeof(Draw));
        Draw.CtlType = ODT_MENU;
        Draw.itemID = (UINT)Item->Id;
        Draw.itemData = Item->ItemData;
        Draw.itemState = W32kMenuOwnerDrawState(Menu, Item->State, FALSE);
        Draw.itemAction = Action;
        Draw.hwndItem = (HWND)W32kMenuHandle(Menu);
        Draw.hDC = Dc;
        Draw.rcItem = Rect;
        OldBk = W32kKSetBkColor(Dc, 0);
        W32kKSetBkColor(Dc, OldBk);
        OldText = W32kKSetTextColor(Dc, 0);
        W32kKSetTextColor(Dc, OldText);
        W32kSendMenuMessage(Owner, WM_DRAWITEM, &Draw);
        W32kKSetBkColor(Dc, OldBk);
        W32kKSetTextColor(Dc, OldText);
        if (Item->Type & MF_POPUP)
            W32kDrawPopupArrow(Dc, &Rect);
    }
    else if (!MenuBar && Themed)
    {
        W32kDrawThemedMenuItem(Window, Menu, Owner, Dc, Item, Snapshot.Text, Snapshot.TextLength, &Rect, Action);
    }
    else if (!(MenuBar && (Item->Type & MF_SEPARATOR)))
    {
        if (Item->State & MF_HILITE)
        {
            if (Themed)
            {
                W32kKFillRect(Dc, &Rect, W32kGetSysColorBrush(Background));
                if (!(Item->State & MF_GRAYED))
                    W32kDrawThemedMenuBox(Dc, &Rect, W32kGetSysColor(Background),
                                          (Item->State & MF_MOUSESELECT) ? W32kMenuBoxPushed : W32kMenuBoxHot);
            }
            else if (FlatMenu)
            {
                Part = Rect;
                Part.left++;
                Part.top++;
                Part.right--;
                Part.bottom--;
                W32kKFillRect(Dc, &Part, W32kGetSysColorBrush(COLOR_MENUHILIGHT));
                W32kKFrameRect(Dc, &Rect, W32kGetSysColorBrush(COLOR_HIGHLIGHT));
            }
            else if (MenuBar)
            {
                Part = Rect;
                W32kDrawRectEdge(Dc, &Part, BDR_SUNKENOUTER, BF_RECT, 1);
            }
            else
            {
                W32kKFillRect(Dc, &Rect, W32kGetSysColorBrush(COLOR_HIGHLIGHT));
            }
        }
        else
        {
            W32kKFillRect(Dc, &Rect, Menu->Background != NULL ? Menu->Background : W32kGetSysColorBrush(Background));
        }
        W32kKSetBkMode(Dc, TRANSPARENT);

        if (!MenuBar && (Item->Type & MF_MENUBARBREAK))
        {
            Part = Rect;
            Part.left -= W32K_MENU_COL_SPACE / 2 + 1;
            Part.top = 3;
            Part.bottom = Menu->Height - 3;
            if (FlatMenu)
            {
                PreviousPen = NtGdiSelectPen(Dc, W32kGetSysColorPen(COLOR_BTNSHADOW));
                NtGdiMoveTo(Dc, Part.left, Part.top, NULL);
                NtGdiLineTo(Dc, Part.left, Part.bottom);
                if (PreviousPen != NULL)
                    NtGdiSelectPen(Dc, PreviousPen);
            }
            else
            {
                W32kDrawRectEdge(Dc, &Part, EDGE_ETCHED, BF_LEFT, 1);
            }
        }

        if (Item->Type & MF_SEPARATOR)
        {
            Part = Rect;
            Part.left++;
            Part.right--;
            Part.top = (Part.top + Part.bottom) / 2;
            if (FlatMenu)
            {
                PreviousPen = NtGdiSelectPen(Dc, W32kGetSysColorPen(COLOR_BTNSHADOW));
                NtGdiMoveTo(Dc, Part.left, Part.top, NULL);
                NtGdiLineTo(Dc, Part.right, Part.top);
                if (PreviousPen != NULL)
                    NtGdiSelectPen(Dc, PreviousPen);
            }
            else
            {
                W32kDrawRectEdge(Dc, &Part, EDGE_ETCHED, BF_TOP, 1);
            }
        }
        else
        {
            RtlZeroMemory(&Bitmap, sizeof(Bitmap));
            if (Item->Bitmap != NULL)
            {
                if (MenuBar)
                    Bitmap.left = Item->Bitmap == HBMMENU_CALLBACK ? 3 : (Snapshot.Text != NULL ? W32kMenuCharSize.cx : 0);
                else if (Menu->Style & MNS_NOCHECK)
                    Bitmap.left = 4;
                else if (Menu->Style & MNS_CHECKORBMP)
                    Bitmap.left = 2;
                else
                    Bitmap.left = 4 + CheckWidth;
                Bitmap.right = Bitmap.left + Item->BitmapSize.cx;
                if (MenuBar && Item->Bitmap != HBMMENU_CALLBACK)
                    Bitmap.top = 0;
                else
                    Bitmap.top = (Rect.bottom - Rect.top - Item->BitmapSize.cy) / 2;
                Bitmap.bottom = Bitmap.top + Item->BitmapSize.cy;
            }

            if (!MenuBar)
            {
                Middle = Rect.top + Rect.bottom;
                Checked = FALSE;
                if (!(Menu->Style & MNS_NOCHECK))
                {
                    Mark = (Item->State & MF_CHECKED) ? Item->CheckBitmap : Item->UncheckBitmap;
                    if (Mark != NULL)
                    {
                        Memory = NtGdiCreateCompatibleDC(Dc);
                        if (Memory != NULL)
                        {
                            Previous = NtGdiSelectBitmap(Memory, Mark);
                            NtGdiBitBlt(Dc, Rect.left, (Middle - CheckHeight) / 2, CheckWidth, CheckHeight, Memory, 0, 0,
                                        SRCCOPY, CLR_INVALID, 0);
                            if (Previous != NULL)
                                NtGdiSelectBitmap(Memory, Previous);
                            NtGdiDeleteObjectApp(Memory);
                        }
                        Checked = TRUE;
                    }
                    else if (Item->State & MF_CHECKED)
                    {
                        Created = NtGdiCreateBitmap(CheckWidth, CheckHeight, 1, 1, NULL);
                        Memory = Created != NULL ? NtGdiCreateCompatibleDC(Dc) : NULL;
                        if (Memory != NULL)
                        {
                            Previous = NtGdiSelectBitmap(Memory, Created);
                            Check.left = 0;
                            Check.top = 0;
                            Check.right = CheckWidth;
                            Check.bottom = CheckHeight;
                            W32kDrawFrameMenu(Memory, &Check,
                                              (Item->Type & MFT_RADIOCHECK) ? DFCS_MENUBULLET : DFCS_MENUCHECK);
                            NtGdiBitBlt(Dc, Rect.left, (Middle - Check.bottom) / 2, Check.right, Check.bottom, Memory, 0, 0,
                                        SRCCOPY, CLR_INVALID, 0);
                            if (Previous != NULL)
                                NtGdiSelectBitmap(Memory, Previous);
                            NtGdiDeleteObjectApp(Memory);
                        }
                        if (Created != NULL)
                            NtGdiDeleteObjectApp(Created);
                        Checked = TRUE;
                    }
                }
                if (Item->Bitmap != NULL && !(Checked && (Menu->Style & MNS_CHECKORBMP)))
                {
                    W32kKSetViewportOrg(Dc, Rect.left, Rect.top, &Origin);
                    W32kDrawBitmapItem(Window, Dc, Item, &Bitmap, Menu, Owner, Action);
                    W32kKSetViewportOrg(Dc, Origin.x, Origin.y, NULL);
                }
                if (Item->Type & MF_POPUP)
                    W32kDrawPopupArrow(Dc, &Rect);
                Rect.left += 4;
                if (!(Menu->Style & MNS_NOCHECK))
                    Rect.left += CheckWidth;
                Rect.right -= W32K_MENU_ARROW_WIDTH;
            }
            else if (Item->Bitmap != NULL)
            {
                W32kKSetViewportOrg(Dc, Rect.left, Rect.top, &Origin);
                W32kDrawBitmapItem(Window, Dc, Item, &Bitmap, Menu, Owner, Action);
                W32kKSetViewportOrg(Dc, Origin.x, Origin.y, NULL);
            }

            if (Snapshot.Text != NULL)
            {
                PreviousFont = NULL;
                Format = MenuBar ? DT_CENTER | DT_VCENTER | DT_SINGLELINE :
                                   DT_LEFT | DT_VCENTER | DT_SINGLELINE | W32kMenuPrefixFormat(Menu);
                if (!(Menu->Style & MNS_CHECKORBMP))
                    Rect.left += Menu->TextOffset;
                if (Item->State & MFS_DEFAULT)
                    PreviousFont = W32kKSelectFont(Dc, W32kGetMenuFont(TRUE));
                if (MenuBar)
                {
                    if (Item->Bitmap != NULL)
                        Rect.left += Item->BitmapSize.cx;
                    if (Item->Bitmap != HBMMENU_CALLBACK)
                        Rect.left += W32kMenuCharSize.cx;
                    Rect.right -= W32kMenuCharSize.cx;
                }
                for (Length = 0; Length < Snapshot.TextLength; Length++)
                {
                    if (Snapshot.Text[Length] == L'\t' || Snapshot.Text[Length] == L'\b')
                        break;
                }
                W32kDrawMenuItemText(Dc, Snapshot.Text, (INT)Length, &Rect, Format, Item->State, FlatMenu);
                if (!MenuBar && Length < Snapshot.TextLength)
                {
                    if (Snapshot.Text[Length] == L'\t')
                    {
                        Rect.left = (LONG)Item->TabX;
                        Format = DT_LEFT | DT_VCENTER | DT_SINGLELINE | W32kMenuPrefixFormat(Menu);
                    }
                    else
                    {
                        Rect.right = (LONG)Item->TabX;
                        Format = DT_RIGHT | DT_VCENTER | DT_SINGLELINE | W32kMenuPrefixFormat(Menu);
                    }
                    W32kDrawMenuItemText(Dc, Snapshot.Text + Length + 1, (INT)(Snapshot.TextLength - Length - 1), &Rect,
                                         Format, Item->State, FlatMenu);
                }
                if (PreviousFont != NULL)
                    W32kKSelectFont(Dc, PreviousFont);
            }
        }
    }

    NtGdiExtSelectClipRgn(Dc, OldClip, RGN_COPY);
    if (OldClip != NULL)
        NtGdiDeleteObjectApp(OldClip);
    W32kReleaseMenuItemSnapshot(&Snapshot);
}

UINT
W32kDrawMenuBarTemp(
    _In_opt_ PW32K_WINDOW Window,
    _In_ HDC Dc,
    _Inout_ PRECT Rect,
    _In_opt_ HMENU Handle,
    _In_opt_ HFONT Font)
{
    W32K_THREAD_LOCK MenuLock;
    HFONT PreviousFont;
    PW32K_MENU Menu;
    BOOLEAN FlatMenu;
    RECT Line;
    UINT Result;
    UINT Index;

    ASSERT(W32kIsUserLockedExclusive());

    FlatMenu = W32kGetSystemParameterLocked(SPI_GETFLATMENU) != 0;
    if (Handle == NULL && Window != NULL)
        Handle = W32kWindowMenuHandle(Window);
    if (Font == NULL)
        Font = W32kGetMenuFont(FALSE);
    Menu = W32kUsedMenu(Handle);
    if (Menu == NULL)
        return (UINT)W32kGetSystemMetric(SM_CYMENU);

    W32kThreadLock(Menu, &MenuLock);
    PreviousFont = Font != NULL ? W32kKSelectFont(Dc, Font) : NULL;
    if (Menu->Height == 0)
        W32kCalcMenuBarSize(Dc, Rect, Menu, Window);
    Rect->bottom = Rect->top + Menu->Height;
    W32kKFillRect(Dc, Rect, Menu->Background != NULL ? Menu->Background : W32kGetSysColorBrush(FlatMenu ? COLOR_MENUBAR : COLOR_MENU));
    Line.left = Rect->left;
    Line.top = Rect->bottom;
    Line.right = Rect->right;
    Line.bottom = Rect->bottom + 1;
    if (Menu->Background != NULL)
        W32kKFillRect(Dc, &Line, Menu->Background);
    else if (W32kIsMenuThemed(Menu))
        W32kFillMenuColor(Dc, &Line, W32kMixMenuColor(W32kGetSysColor(COLOR_MENUBAR), W32kGetSysColor(COLOR_MENUTEXT),
                                                      W32K_MENU_BAR_LINE_SHADE));
    else
        W32kKFillRect(Dc, &Line, W32kGetSysColorBrush(COLOR_3DFACE));

    if (Menu->ItemCount != 0 && !W32kMenuGone(Menu))
    {
        for (Index = 0; Index < Menu->ItemCount; Index++)
        {
            W32kDrawMenuItem(Window, Menu, Window, Dc, Index, TRUE, ODA_DRAWENTIRE);
            if (W32kMenuGone(Menu))
                break;
        }
        Result = Menu->Height;
    }
    else
    {
        Result = (UINT)W32kGetSystemMetric(SM_CYMENU);
    }
    if (PreviousFont != NULL)
        W32kKSelectFont(Dc, PreviousFont);
    W32kThreadUnlock(&MenuLock);
    return Result;
}

static
UINT
W32kEnableMenuItemLocked(
    _In_opt_ HMENU Handle,
    _In_ UINT Id,
    _In_ UINT Flags)
{
    W32K_THREAD_LOCK Lock;
    PW32K_MENU_ITEM Item;
    PW32K_WINDOW Window;
    PW32K_MENU Parent;
    PW32K_MENU Menu;
    W32K_RGN Region;
    UINT Previous;
    UINT Position;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kFindMenuItem(Handle, Id, Flags, &Position);
    if (Menu == NULL)
        return ~0u;
    Item = &Menu->Items[Position];
    Previous = Item->State & (MF_GRAYED | MF_DISABLED);
    Item->State ^= (Previous ^ Flags) & (MF_GRAYED | MF_DISABLED);

    if (Item->Id == SC_CLOSE && Previous != Flags && Menu->SysMenuOwner != NULL)
    {
        Parent = W32kUsedMenu(Menu->SysMenuOwner);
        if (Parent == NULL)
            return ~0u;
        Window = W32kValidateWindow(Parent->Window);
        if (Window != NULL)
        {
            W32kRgnInitialize(&Region);
            W32kRgnSetRect(&Region, Window->WindowRect.left - Window->ClientRect.left,
                           Window->WindowRect.top - Window->ClientRect.top,
                           Window->WindowRect.right - Window->ClientRect.left, 0);
            W32kThreadLock(Window, &Lock);
            W32kRedrawWindow(Window, &Region, RDW_FRAME | RDW_INVALIDATE | RDW_NOCHILDREN);
            W32kThreadUnlock(&Lock);
            W32kRgnFree(&Region);
        }
    }
    return Previous;
}

static
VOID
W32kMenuItemScreenRect(
    _In_ PW32K_WINDOW Window,
    _In_ PW32K_MENU Menu,
    _In_ UINT Position,
    _Out_ PRECT Rect)
{
    LONG Left;

    ASSERT(W32kIsUserLocked());

    RtlZeroMemory(Rect, sizeof(*Rect));
    if (Position >= Menu->ItemCount)
        return;
    *Rect = Menu->Items[Position].Rect;
    Rect->left += Menu->ItemsRect.left;
    Rect->right += Menu->ItemsRect.left;
    Rect->top += Menu->ItemsRect.top;
    Rect->bottom += Menu->ItemsRect.top;
    /* FIXME: the rectangle in the coordinates of the thread's DPI awareness */
    if (Menu->Flags & MF_POPUP)
    {
        W32kClientToScreenRect(Window, Rect);
    }
    else if (Window->ExStyle & WS_EX_LAYOUTRTL)
    {
        Left = Rect->left;
        Rect->left = Window->WindowRect.right - Rect->right;
        Rect->right = Window->WindowRect.right - Left;
        W32kOffsetRect(Rect, 0, Window->WindowRect.top);
    }
    else
    {
        W32kOffsetRect(Rect, Window->WindowRect.left, Window->WindowRect.top);
    }
}

static
BOOLEAN
W32kGetMenuItemRectLocked(
    _In_opt_ HWND Handle,
    _In_opt_ HMENU MenuHandle,
    _In_ UINT ItemPosition,
    _Out_ PRECT Rect)
{
    PW32K_WINDOW Window;
    PW32K_MENU Menu;
    UINT Position;

    ASSERT(W32kIsUserLocked());

    RtlZeroMemory(Rect, sizeof(*Rect));
    Menu = W32kFindMenuItem(MenuHandle, ItemPosition, MF_BYPOSITION, &Position);
    if (Menu == NULL)
        return FALSE;
    if (Handle == NULL)
        Handle = Menu->Window;
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
        return FALSE;
    W32kMenuItemScreenRect(Window, Menu, Position, Rect);
    return TRUE;
}

#define W32K_POPUPMENU_ATOM ((RTL_ATOM)32768)
#define W32K_ITEM_PREV (-1)
#define W32K_ITEM_NEXT 1
/* Private to the kernel: the tracking starts with the click that opened the menu */
#define W32K_TPM_BUTTONDOWN 0x40000000
#define W32K_TF_SUSPENDPOPUP 0x20000
#define W32K_TF_SKIPREMOVE 0x40000
#define W32K_TF_RCVD_BTN_UP 0x80000
#define W32K_TF_IGNOREBTN_UP 0x100000
#define W32K_IS_SYSTEM_MENU(Menu) (!((Menu)->Flags & MF_POPUP) && ((Menu)->Flags & MF_SYSMENU))
#define W32K_IS_STRING_ITEM(Type) (((Type) & (MF_BITMAP | MF_OWNERDRAW | MF_SEPARATOR)) == MF_STRING)

typedef struct _W32K_MENU_TRACKER
{
    UINT TrackFlags;
    UINT Flags;
    LONG ObjectId;
    BOOLEAN Popup;
    /* WM_CANCELMODE took the menu away while the loop was in a callback */
    BOOLEAN Ended;
    HMENU CurrentMenu;
    HMENU TopMenu;
    HWND Owner;
    POINT Point;
    POINT MousePoint;
    HWND DismissWindow;
} W32K_MENU_TRACKER, *PW32K_MENU_TRACKER;

/* MNS_AUTODISMISS: the menu ends once the pointer has stayed outside it for about 10 seconds */
#define W32K_MENU_AUTODISMISS_TIME 10000

static
VOID
W32kUpdateMenuAutoDismiss(
    _Inout_ PW32K_MENU_TRACKER Tracker,
    _In_ BOOLEAN Inside)
{
    PW32K_MENU Top;

    ASSERT(W32kIsUserLockedExclusive());

    if (Inside || Tracker->DismissWindow != NULL)
    {
        if (Inside && Tracker->DismissWindow != NULL)
        {
            W32kKillSystemTimer(Tracker->DismissWindow, W32K_SYSTEM_TIMER_MENU_DISMISS);
            Tracker->DismissWindow = NULL;
        }
        return;
    }
    Top = W32kUsedMenu(Tracker->TopMenu);
    if (Top == NULL || !(Top->Style & MNS_AUTODISMISS) || !(Top->Flags & MF_POPUP) || Top->Window == NULL)
        return;
    if (W32kSetSystemTimer(Top->Window, W32K_SYSTEM_TIMER_MENU_DISMISS, W32K_MENU_AUTODISMISS_TIME) != 0)
        Tracker->DismissWindow = Top->Window;
}

static
VOID
W32kMenuSetRect(
    _Out_ PRECT Rect,
    _In_ LONG Left,
    _In_ LONG Top,
    _In_ LONG Right,
    _In_ LONG Bottom)
{
    Rect->left = Left;
    Rect->top = Top;
    Rect->right = Right;
    Rect->bottom = Bottom;
}

static
PW32K_MENU_STATE
W32kThreadMenuState(
    _In_opt_ PW32K_THREAD W32Thread)
{
    PW32K_QUEUE Queue = (W32Thread != NULL) ? W32kThreadQueue(W32Thread) : NULL;

    ASSERT(W32kIsUserLocked());
    return (Queue != NULL) ? &Queue->MenuState : NULL;
}

static
PW32K_MENU_STATE
W32kCurrentMenuState(VOID)
{
    return W32kThreadMenuState(W32kGetCurrentThread());
}

/* The GUI_POPUPMENUMODE and GUI_SYSTEMMENUMODE bits of the menu loop the thread runs */
ULONG
W32kThreadMenuModes(
    _In_opt_ PW32K_THREAD W32Thread)
{
    PW32K_MENU_STATE State = W32kThreadMenuState(W32Thread);
    ULONG Modes = 0;

    ASSERT(W32kIsUserLocked());

    if (State == NULL || State->TopPopup == NULL)
        return 0;
    if (State->Popup)
        Modes |= GUI_POPUPMENUMODE;
    if (State->SystemMenu)
        Modes |= GUI_SYSTEMMENUMODE;
    return Modes;
}

/* Whether the thread runs a menu loop, from its entry until its exit */
BOOLEAN
W32kThreadInMenuLoop(
    _In_opt_ PW32K_THREAD W32Thread)
{
    PW32K_MENU_STATE State = W32kThreadMenuState(W32Thread);

    return State != NULL && State->TopPopup != NULL;
}

BOOLEAN
W32kIsPopupMenuWindow(
    _In_ const W32K_WINDOW *Window)
{
    return Window->Class != NULL && Window->Class->Atom == W32K_POPUPMENU_ATOM;
}

static
LRESULT
W32kSendMenuNotify(
    _In_opt_ HWND Handle,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window = W32kValidateWindow(Handle);
    LRESULT Result;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window == NULL)
        return 0;
    W32kThreadLock(Window, &Lock);
    Result = W32kSendMessage(Window, Message, WParam, LParam, FALSE);
    W32kThreadUnlock(&Lock);
    return Result;
}

static
VOID
W32kPostMenuNotify(
    _In_opt_ HWND Handle,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    PW32K_WINDOW Window = W32kValidateWindow(Handle);
    PW32K_QUEUE Queue;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window == NULL || Window->Thread == NULL)
        return;
    Queue = W32kThreadQueue(Window->Thread);
    if (Queue != NULL)
        W32kPostMessage(Queue, W32kWindowHandle(Window), Message, WParam, LParam);
}

/* GUI_INMENUMODE capture: the window gets the mouse in screen coordinates and nobody else may take the capture */
static
VOID
W32kSetMenuCapture(
    _In_opt_ HWND Handle)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Queue = (W32Thread != NULL) ? W32kThreadQueue(W32Thread) : NULL;
    PW32K_WINDOW Window = NULL;

    ASSERT(W32kIsUserLockedExclusive());

    if (Queue == NULL || Queue->Input == NULL)
        return;
    if (Handle != NULL)
    {
        Window = W32kValidateWindow(Handle);
        if (Window == NULL || W32kWindowInput(Window) != Queue->Input)
            return;
    }
    if ((PW32K_WINDOW)Queue->Input->MenuOwner == Window && (Window == NULL || (PW32K_WINDOW)Queue->Input->Capture == Window))
        return;
    W32kSetCaptureModeLocked(Queue->Input, Window, GUI_INMENUMODE);
}

static
VOID
W32kNotifyMenuEvent(
    _In_ DWORD Event,
    _In_opt_ HWND Handle,
    _In_ LONG ObjectId,
    _In_ LONG ChildId)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window = W32kValidateWindow(Handle);

    ASSERT(W32kIsUserLockedExclusive());

    if (Window == NULL)
        return;
    W32kThreadLock(Window, &Lock);
    W32kNotifyWinEvent(Event, Window, ObjectId, ChildId);
    W32kThreadUnlock(&Lock);
}

/* The menu of a window: its menu bar or its system menu */
static
LONG
W32kWindowMenuObject(
    _In_ HMENU Handle)
{
    PW32K_MENU Menu = W32kUsedMenu(Handle);

    return (Menu != NULL && W32K_IS_SYSTEM_MENU(Menu)) ? OBJID_SYSMENU : OBJID_MENU;
}

static
HMENU
W32kWindowSystemMenu(
    _In_ PW32K_WINDOW Window)
{
    W32K_THREAD_LOCK Lock;
    HMENU Handle = NULL;

    ASSERT(W32kIsUserLockedExclusive());

    W32kThreadLock(Window, &Lock);
    if (Window->SystemMenu == NULL && (Window->Style & WS_SYSMENU))
        W32kGetSystemMenu(Window, FALSE);
    if (W32kWindowAlive(Window))
        Handle = Window->SystemMenu;
    W32kThreadUnlock(&Lock);
    return Handle;
}

static
HMENU
W32kPopupWindowMenu(
    _In_ const W32K_WINDOW *Window)
{
    ULONG_PTR Value = 0;

    if (Window->WindowExtra < (LONG)sizeof(ULONG_PTR) || Window->View == NULL)
        return NULL;
    RtlCopyMemory(&Value, Window->View + 1, sizeof(Value));
    return (HMENU)Value;
}

static
VOID
W32kSetPopupWindowMenu(
    _Inout_ PW32K_WINDOW Window,
    _In_opt_ HMENU Handle)
{
    ULONG_PTR Value = (ULONG_PTR)Handle;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window->WindowExtra < (LONG)sizeof(ULONG_PTR) || Window->View == NULL)
        return;
    RtlCopyMemory(Window->View + 1, &Value, sizeof(Value));
}

static
VOID
W32kInvalidateMenuWindowRect(
    _In_opt_ HWND Handle,
    _In_ const RECT *Rect,
    _In_ BOOLEAN Erase)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window = W32kValidateWindow(Handle);
    W32K_RGN Region;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window == NULL)
        return;
    W32kRgnInitialize(&Region);
    W32kRgnSetRect(&Region, Rect->left, Rect->top, Rect->right, Rect->bottom);
    W32kThreadLock(Window, &Lock);
    W32kRedrawWindow(Window, &Region, RDW_INVALIDATE | (Erase ? RDW_ERASE : 0));
    W32kThreadUnlock(&Lock);
    W32kRgnFree(&Region);
}

/* A popup window never outlives its menu: the window of a menu bar or of the system menu is the frame and stays */
static
VOID
W32kDestroyPopupMenuWindow(
    _Inout_ PW32K_MENU Menu)
{
    PW32K_WINDOW Popup = W32kValidateWindow(Menu->Window);

    ASSERT(W32kIsUserLockedExclusive());

    if (Popup != NULL && !W32kIsPopupMenuWindow(Popup))
        return;
    /* A popup window that is going away takes its menu along and is destroyed by whoever began it */
    if (Popup != NULL && (Popup->Flags & W32K_WINDOW_DESTROYING))
    {
        Menu->Window = NULL;
        return;
    }
    if (Popup != NULL && (Popup->Style & WS_VISIBLE))
    {
        W32kNotifyMenuEvent(EVENT_SYSTEM_MENUPOPUPEND, Menu->Window, OBJID_CLIENT, CHILDID_SELF);
        Popup = W32kValidateWindow(Menu->Window);
    }
    Menu->Window = NULL;
    if (Popup != NULL && Popup->Thread == W32kGetCurrentThread())
        (VOID)W32kDestroyWindowUnlessHooked(Popup);
    /* TODO: the popup window of a menu destroyed from another thread than the one tracking it */
}

static
UINT
W32kMenuScrollArrowHeight(VOID)
{
    return (UINT)W32kGetSystemMetric(SM_CYVSCROLL);
}

static
VOID
W32kEnsureMenuItemVisible(
    _Inout_ PW32K_MENU Menu,
    _In_ UINT Index)
{
    const RECT *Items = &Menu->ItemsRect;
    UINT Previous = Menu->ScrollPosition;
    UINT ScrollHeight;
    RECT Arrow;
    RECT Item;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Index < Menu->ItemCount);

    if (!Menu->Scrolling)
        return;
    ScrollHeight = (UINT)(Items->bottom - Items->top);
    Item = Menu->Items[Index].Rect;
    if ((UINT)Item.bottom > Menu->ScrollPosition + ScrollHeight)
        Menu->ScrollPosition = (UINT)Item.bottom - ScrollHeight;
    else if ((UINT)Item.top < Menu->ScrollPosition)
        Menu->ScrollPosition = (UINT)Item.top;
    if (Previous == Menu->ScrollPosition)
        return;

    /* FIXME: the items are repainted instead of being scrolled by ScrollWindowEx */
    W32kInvalidateMenuWindowRect(Menu->Window, Items, TRUE);
    Arrow = *Items;
    if (Previous == 0 || Menu->ScrollPosition == 0)
    {
        Arrow.top = 0;
        Arrow.bottom = Items->top;
        W32kInvalidateMenuWindowRect(Menu->Window, &Arrow, FALSE);
    }
    if (Previous + ScrollHeight == Menu->TotalHeight || Menu->ScrollPosition + ScrollHeight == Menu->TotalHeight)
    {
        Arrow.top = Items->bottom;
        Arrow.bottom = Menu->Height;
        W32kInvalidateMenuWindowRect(Menu->Window, &Arrow, FALSE);
    }
}

static
VOID
W32kDrawScrollArrow(
    _In_ HDC Dc,
    _In_ LONG X,
    _In_ LONG Top,
    _In_ LONG Height,
    _In_ BOOLEAN Up,
    _In_ BOOLEAN Enabled)
{
    HBRUSH Brush = W32kGetSysColorBrush(Enabled ? COLOR_BTNTEXT : COLOR_BTNSHADOW);
    HBRUSH Light = W32kGetSysColorBrush(COLOR_3DLIGHT);
    RECT Rect, LightRect;

    if (!Up)
    {
        Top += Height;
        if (!Enabled)
        {
            W32kMenuSetRect(&Rect, X + 1, Top, X + 2, Top + 1);
            W32kKFillRect(Dc, &Rect, Light);
        }
        Top--;
    }

    W32kMenuSetRect(&Rect, X, Top, X + 1, Top + 1);
    while (Height > 0)
    {
        Height--;
        W32kKFillRect(Dc, &Rect, Brush);
        if (!Enabled && !Up && Height != 0)
        {
            W32kMenuSetRect(&LightRect, Rect.right, Rect.top, Rect.right + 2, Rect.bottom);
            W32kKFillRect(Dc, &LightRect, Light);
        }
        Rect.left--;
        Rect.right++;
        W32kOffsetRect(&Rect, 0, Up ? 1 : -1);
    }

    if (!Enabled && Up)
    {
        Rect.left += 2;
        W32kKFillRect(Dc, &Rect, Light);
    }
}

static
VOID
W32kDrawScrollArrows(
    _In_ const W32K_MENU *Menu,
    _In_ HDC Dc)
{
    LONG Arrow = (LONG)(W32kMenuScrollArrowHeight() / 3);
    BOOLEAN AtEnd = Menu->ScrollPosition + (UINT)(Menu->ItemsRect.bottom - Menu->ItemsRect.top) == Menu->TotalHeight;

    W32kDrawScrollArrow(Dc, Menu->Width / 3, Menu->ItemsRect.top - 2 * Arrow, Arrow, TRUE, Menu->ScrollPosition != 0);
    W32kDrawScrollArrow(Dc, Menu->Width / 3, Menu->ItemsRect.bottom + Arrow, Arrow, FALSE, !AtEnd);
}

static
VOID
W32kDrawPopupMenu(
    _In_ PW32K_WINDOW Window,
    _In_ HDC Dc,
    _In_opt_ HMENU Handle)
{
    W32K_THREAD_LOCK MenuLock;
    W32K_THREAD_LOCK OwnerLock;
    HBRUSH Brush = W32kGetSysColorBrush(COLOR_MENU);
    HGDIOBJ PreviousBrush, PreviousPen;
    PW32K_WINDOW Owner;
    PW32K_MENU Menu;
    BOOLEAN FlatMenu;
    RECT Rect;
    UINT Index;

    ASSERT(W32kIsUserLockedExclusive());

    W32kMenuSetRect(&Rect, 0, 0, Window->ClientRect.right - Window->ClientRect.left,
                    Window->ClientRect.bottom - Window->ClientRect.top);
    Menu = W32kUsedMenu(Handle);
    if (Menu != NULL && Menu->Background != NULL)
        Brush = Menu->Background;
    PreviousBrush = NtGdiSelectBrush(Dc, Brush);
    if (PreviousBrush == NULL || W32kKSelectFont(Dc, W32kGetMenuFont(FALSE)) == NULL)
        return;

    FlatMenu = W32kGetSystemParameterLocked(SPI_GETFLATMENU) != 0;
    if (FlatMenu)
        W32kDrawThemedMenuFrame(Window, Dc, &Rect, Menu != NULL ? Menu->Background : NULL);
    else
        NtGdiRectangle(Dc, Rect.left, Rect.top, Rect.right, Rect.bottom);
    PreviousPen = NtGdiSelectPen(Dc, (HPEN)W32kKStockObject(NULL_PEN));
    if (PreviousPen == NULL)
    {
        NtGdiSelectBrush(Dc, PreviousBrush);
        return;
    }
    if (!FlatMenu)
        W32kDrawRectEdge(Dc, &Rect, EDGE_RAISED, BF_RECT, 1);
    if (Menu == NULL)
        return;

    W32kThreadLock(Menu, &MenuLock);
    Owner = W32kValidateWindow(Menu->OwnerWindow);
    if (Owner != NULL)
        W32kThreadLock(Owner, &OwnerLock);
    for (Index = 0; Index < Menu->ItemCount; Index++)
    {
        W32kDrawMenuItem(Window, Menu, Owner, Dc, Index, FALSE, ODA_DRAWENTIRE);
        if (W32kMenuGone(Menu) || !W32kWindowAlive(Window))
            break;
    }
    if (!W32kMenuGone(Menu) && Menu->Scrolling)
        W32kDrawScrollArrows(Menu, Dc);
    if (Owner != NULL)
        W32kThreadUnlock(&OwnerLock);
    W32kThreadUnlock(&MenuLock);
}

LRESULT
W32kPopupMenuProc(
    _Inout_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ BOOLEAN Ansi)
{
    W32K_THREAD_LOCK Lock;
    PW32K_MENU_STATE State;
    PAINTSTRUCT Paint;
    PVOID Parameters = NULL;
    HWND Handle;
    HDC Dc;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    /* Only a menu window has a menu behind its extra bytes */
    if (Window->Fnid != (W32K_FNID_BUILTIN | W32kProcMenu) && Message != WM_NCCREATE)
        return W32kDefWindowProc(Window, Message, WParam, LParam, Ansi, FALSE);

    switch (Message)
    {
        case WM_CREATE:
            if (LParam != 0)
            {
                _SEH2_TRY
                {
                    ProbeForRead((PVOID)LParam, sizeof(CREATESTRUCTW), sizeof(ULONG_PTR));
                    Parameters = ((const CREATESTRUCTW *)LParam)->lpCreateParams;
                }
                _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
                {
                    Parameters = NULL;
                }
                _SEH2_END;
            }
            W32kSetPopupWindowMenu(Window, (HMENU)Parameters);
            return 0;

        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;

        case WM_PAINT:
            W32kThreadLock(Window, &Lock);
            Dc = W32kBeginPaint(Window, &Paint);
            if (Dc != NULL)
            {
                if (W32kWindowAlive(Window))
                    W32kDrawPopupMenu(Window, Dc, W32kPopupWindowMenu(Window));
                W32kEndPaint(Window, Dc);
            }
            W32kThreadUnlock(&Lock);
            return 0;

        case WM_PRINTCLIENT:
            W32kThreadLock(Window, &Lock);
            W32kDrawPopupMenu(Window, (HDC)WParam, W32kPopupWindowMenu(Window));
            W32kThreadUnlock(&Lock);
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_DESTROY:
            State = W32kThreadMenuState(Window->Thread);
            Handle = W32kWindowHandle(Window);
            if (State != NULL && State->TopPopup == Handle)
            {
                State->TopPopup = NULL;
                State->TopPopupMenu = NULL;
            }
            return 0;

        case WM_SHOWWINDOW:
            if (!WParam)
                W32kSetPopupWindowMenu(Window, NULL);
            return 0;

        case MN_GETHMENU:
            return (LRESULT)W32kPopupWindowMenu(Window);

        case WM_NCCREATE:
            if ((Window->Flags & W32K_WINDOW_NCCREATED) || Window->WindowExtra < (LONG)sizeof(ULONG_PTR))
                return 0;
            W32kSetWindowFnidLocked(Window, W32K_FNID_BUILTIN | W32kProcMenu);
            return W32kDefWindowProc(Window, Message, WParam, LParam, Ansi, FALSE);

        default:
            return W32kDefWindowProc(Window, Message, WParam, LParam, Ansi, FALSE);
    }
}

/* The height of the whole items from the first one on that fit into Space */
static
LONG
W32kMenuWholeItemsHeight(
    _In_ const W32K_MENU *Menu,
    _In_ LONG Space)
{
    LONG Height = 0;
    UINT Index;

    for (Index = 0; Index < Menu->ItemCount && Menu->Items[Index].Rect.bottom <= Space; Index++)
        Height = max(Height, Menu->Items[Index].Rect.bottom);
    return Height;
}

static
VOID
W32kCalcPopupMenuSize(
    _Inout_ PW32K_MENU Menu,
    _In_ UINT MaxHeight,
    _In_ PW32K_WINDOW Window,
    _In_opt_ PW32K_WINDOW Owner)
{
    W32K_MENU_ITEM_SNAPSHOT Snapshot;
    BOOLEAN TextAndBitmap = FALSE;
    BOOLEAN MultiColumn = FALSE;
    BOOLEAN Themed;
    LONG Margin;
    LONG Arrow;
    LONG OriginX, OriginY, MaxTab, MaxTabWidth;
    PW32K_MENU_ITEM Item;
    UINT Start, Index;
    HDC Dc;

    ASSERT(W32kIsUserLockedExclusive());

    Menu->Width = 0;
    Menu->Height = 0;
    RtlZeroMemory(&Menu->ItemsRect, sizeof(Menu->ItemsRect));
    if (Menu->ItemCount == 0)
        return;
    Dc = W32kGetDcEx(Window, NULL, DCX_CACHE | DCX_WINDOW);
    if (Dc == NULL)
        return;
    W32kKSelectFont(Dc, W32kGetMenuFont(FALSE));

    Start = 0;
    Menu->TextOffset = 0;
    Themed = W32kIsMenuThemed(Menu);
    Margin = W32kMenuPopupMargin(Menu);
    if (Themed)
        W32kMeasureThemedMenuBitmaps(Menu, Owner);
    while (Start < Menu->ItemCount)
    {
        OriginX = Menu->ItemsRect.right;
        if (Menu->Items[Start].Type & (MF_MENUBREAK | MF_MENUBARBREAK))
            OriginX += W32K_MENU_COL_SPACE;
        OriginY = Menu->ItemsRect.top;
        MaxTab = 0;
        MaxTabWidth = 0;
        for (Index = Start; Index < Menu->ItemCount; Index++)
        {
            if (Menu->Items[Index].Type & (MF_MENUBREAK | MF_MENUBARBREAK))
            {
                MultiColumn = TRUE;
                if (Index != Start)
                    break;
            }
            if (!W32kSnapshotMenuItem(Menu, Index, &Snapshot))
                break;
            W32kCalcMenuItemSize(Dc, &Snapshot, Owner, OriginX, OriginY, FALSE, Menu);
            if (Snapshot.Text != NULL && Snapshot.Item.Bitmap != NULL)
                TextAndBitmap = TRUE;
            W32kReleaseMenuItemSnapshot(&Snapshot);
            if (W32kMenuGone(Menu) || !W32kWindowAlive(Window))
            {
                W32kReleaseDc(Dc, FALSE);
                return;
            }
            W32kStoreMenuItemGeometry(Menu, Index, &Snapshot.Item);
            Menu->ItemsRect.right = max(Menu->ItemsRect.right, Snapshot.Item.Rect.right);
            OriginY = Snapshot.Item.Rect.bottom;
            if (W32K_IS_STRING_ITEM(Snapshot.Item.Type) && Snapshot.Item.TabX != 0)
            {
                MaxTab = max(MaxTab, (LONG)Snapshot.Item.TabX);
                MaxTabWidth = max(MaxTabWidth, Snapshot.Item.Rect.right - (LONG)Snapshot.Item.TabX);
            }
        }
        Index = min(Index, Menu->ItemCount);
        if (Index == Start)
            break;

        Menu->ItemsRect.right = max(Menu->ItemsRect.right, MaxTab + MaxTabWidth);
        if (Themed)
            Menu->ItemsRect.right = max(Menu->ItemsRect.right, OriginX + W32kThemedMenuMinWidth());
        for (; Start < Index; Start++)
        {
            Item = &Menu->Items[Start];
            Item->Rect.right = Menu->ItemsRect.right;
            if (W32K_IS_STRING_ITEM(Item->Type) && Item->TabX != 0)
                Item->TabX = (UINT)MaxTab;
        }
        Menu->ItemsRect.bottom = max(Menu->ItemsRect.bottom, OriginY);
    }

    if (!TextAndBitmap && !Themed)
        Menu->TextOffset = 0;
    Menu->TotalHeight = (UINT)Menu->ItemsRect.bottom;
    W32kOffsetRect(&Menu->ItemsRect, Margin, Margin);
    ASSERT(Menu->ItemsRect.left <= Menu->ItemsRect.right);
    ASSERT(Menu->ItemsRect.top <= Menu->ItemsRect.bottom);
    Menu->Height = (USHORT)(Menu->ItemsRect.bottom + Margin);
    Menu->Width = (USHORT)(Menu->ItemsRect.right + Margin);

    if (Menu->Height > MaxHeight)
    {
        Menu->Height = (USHORT)MaxHeight;
        Menu->Scrolling = !MultiColumn;
        if (Menu->Scrolling)
        {
            Arrow = (LONG)W32kMenuScrollArrowHeight();
            Menu->ItemsRect.top = Margin + Arrow;
            Menu->ItemsRect.bottom = Menu->ItemsRect.top +
                                     W32kMenuWholeItemsHeight(Menu, (LONG)MaxHeight - 2 * (Margin + Arrow));
            Menu->Height = (USHORT)(Menu->ItemsRect.bottom + Arrow + Margin);
            ASSERT(Menu->ItemsRect.top <= Menu->ItemsRect.bottom);
        }
    }
    else
    {
        Menu->Scrolling = FALSE;
    }
    W32kReleaseDc(Dc, FALSE);
}

static
BOOLEAN
W32kShowPopup(
    _In_opt_ HWND OwnerHandle,
    _In_ HMENU Handle,
    _In_ UINT Id,
    _In_ UINT Flags,
    _In_ INT X,
    _In_ INT Y,
    _In_ INT AnchorX,
    _In_ INT AnchorY,
    _In_opt_ const RECT *Exclude)
{
    W32K_THREAD_LOCK MenuLock;
    W32K_THREAD_LOCK WindowLock, OwnerLock;
    PW32K_MENU_STATE State = W32kCurrentMenuState();
    PW32K_WINDOW Window, Owner;
    PW32K_MENU Menu;
    W32K_MENU_TRANSITION Transition;
    RECT Point, Monitor, Work, Position;
    const RECT *Area;
    POINT Anchor;
    SIZE Size;
    UINT MaxHeight;

    ASSERT(W32kIsUserLockedExclusive());
    UNREFERENCED_PARAMETER(OwnerHandle);
    UNREFERENCED_PARAMETER(Id);

    Transition.Anchor.x = X;
    Transition.Anchor.y = Y;
    Menu = W32kUsedMenu(Handle);
    if (Menu == NULL)
        return FALSE;
    if (Menu->FocusedItem != W32K_NO_SELECTED_ITEM)
    {
        if (W32kMenuItemValid(Menu, Menu->FocusedItem))
            Menu->Items[Menu->FocusedItem].State &= ~(MF_HILITE | MF_MOUSESELECT);
        Menu->FocusedItem = W32K_NO_SELECTED_ITEM;
    }
    Menu->ScrollPosition = 0;

    /* FIXME: the monitor of the item rectangle, not of the point */
    W32kMenuSetRect(&Point, X, Y, X, Y);
    if (!W32kGetMonitorRectsLocked(&Point, MONITOR_DEFAULTTONEAREST, &Monitor, &Work))
    {
        W32kGetScreenRect(&Monitor);
        Work = Monitor;
    }
    MaxHeight = (UINT)(Monitor.bottom - Monitor.top);
    if (Menu->MaxHeight != 0)
        MaxHeight = min(MaxHeight, Menu->MaxHeight);

    Window = W32kValidateWindow(Menu->Window);
    if (Window == NULL)
        return TRUE;
    W32kThreadLock(Menu, &MenuLock);
    W32kThreadLock(Window, &WindowLock);
    Owner = W32kValidateWindow(Menu->OwnerWindow);
    if (Owner != NULL)
        W32kThreadLock(Owner, &OwnerLock);
    W32kCalcPopupMenuSize(Menu, MaxHeight, Window, Owner);

    if (!W32kMenuGone(Menu) && W32kWindowAlive(Window))
    {
        if (Flags & TPM_LAYOUTRTL)
            Flags ^= TPM_RIGHTALIGN;
        if (Exclude != NULL)
        {
            /* The pop-up of TrackPopupMenuEx keeps out of TPMPARAMS.rcExclude */
            Anchor.x = X;
            Anchor.y = Y;
            Size.cx = (LONG)Menu->Width;
            Size.cy = (LONG)Menu->Height;
            W32kCalculatePopupPosition(&Anchor, &Size, Flags, Exclude, &Position);
            X = Position.left;
            Y = Position.top;
        }
        else
        {
            if (Flags & TPM_RIGHTALIGN)
                X -= Menu->Width;
            if (Flags & TPM_CENTERALIGN)
                X -= Menu->Width / 2;
            if (Flags & TPM_BOTTOMALIGN)
                Y -= Menu->Height;
            if (Flags & TPM_VCENTERALIGN)
                Y -= Menu->Height / 2;

            /* A tracked menu stays in the work area that holds its point, the pop-up of another item in the monitor */
            Area = &Monitor;
            if (AnchorX == 0 && AnchorY == 0 && Transition.Anchor.x >= Work.left && Transition.Anchor.x < Work.right &&
                Transition.Anchor.y >= Work.top && Transition.Anchor.y < Work.bottom)
            {
                Area = &Work;
            }
            if (X + Menu->Width > Area->right)
            {
                if (AnchorX != 0 && X >= Menu->Width - AnchorX)
                    X -= Menu->Width - AnchorX;
                if (X + Menu->Width > Area->right)
                    X = Area->right - Menu->Width;
            }
            if (X < Area->left)
                X = Area->left;
            if (Y + Menu->Height > Area->bottom)
            {
                if (AnchorY != 0 && Y >= Menu->Height + AnchorY)
                    Y -= Menu->Height + AnchorY;
                else if (AnchorX == 0 && AnchorY == 0 && !(Flags & (TPM_BOTTOMALIGN | TPM_VCENTERALIGN)) &&
                         Y - Menu->Height >= Area->top)
                    Y -= Menu->Height;
                if (Y + Menu->Height > Area->bottom)
                    Y = Area->bottom - Menu->Height;
            }
            if (Y < Area->top)
                Y = Area->top;
            /* A menu taller than the work area takes the place of the whole monitor */
            if (Y + Menu->Height > Monitor.bottom)
                Y = max(Monitor.top, Monitor.bottom - Menu->Height);
        }

        if (State != NULL && State->TopPopup == NULL)
        {
            State->TopPopup = Menu->Window;
            State->TopPopupMenu = Handle;
        }
        Transition.Flags = Flags;
        W32kMenuSetRect(&Transition.Position, X, Y, X + Menu->Width, Y + Menu->Height);
        if (++W32kMenuTransitionSequence == 0)
            W32kMenuTransitionSequence = 1;
        Transition.Sequence = W32kMenuTransitionSequence;
        W32kPrepareThemedPopup(Window, Menu, &Transition);
        W32kSetWindowPos(Window, HWND_TOPMOST, X, Y, Menu->Width, Menu->Height, SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        /* A menu without items is placed and never shown */
        if (W32kWindowAlive(Window) && Menu->ItemCount != 0)
        {
            W32kSetWindowPos(Window, NULL, 0, 0, 0, 0,
                             SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER);
            if (W32kWindowAlive(Window))
                W32kNotifyWinEvent(EVENT_OBJECT_LOCATIONCHANGE, Window, OBJID_WINDOW, 0);
            if (W32kWindowAlive(Window))
                W32kNotifyWinEvent(EVENT_SYSTEM_MENUPOPUPSTART, Window, OBJID_CLIENT, CHILDID_SELF);
        }
        if (W32kWindowAlive(Window))
            W32kRedrawWindow(Window, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
    }

    if (Owner != NULL)
        W32kThreadUnlock(&OwnerLock);
    W32kThreadUnlock(&WindowLock);
    W32kThreadUnlock(&MenuLock);
    return TRUE;
}

static
VOID
W32kSendItemSelect(
    _In_ PW32K_WINDOW Owner,
    _In_ PW32K_MENU Menu,
    _In_ HMENU Handle,
    _In_ UINT Index)
{
    PW32K_MENU_STATE State = W32kCurrentMenuState();
    PW32K_MENU_ITEM Item = &Menu->Items[Index];
    UINT Flags = (Item->Type | Item->State | (Menu->Flags & MF_SYSMENU)) & ~MF_MOUSESELECT;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Index < Menu->ItemCount);

    if (State != NULL && State->ByMouse)
        Flags |= MF_MOUSESELECT;
    W32kSendMessage(Owner, WM_MENUSELECT, MAKEWPARAM((Item->Type & MF_POPUP) ? Index : (UINT)Item->Id, Flags), (LPARAM)Handle,
                    FALSE);
}

static
VOID
W32kSelectMenuItem(
    _In_opt_ HWND OwnerHandle,
    _In_ HMENU Handle,
    _In_ UINT Index,
    _In_ BOOLEAN SendSelect,
    _In_opt_ HMENU TopHandle)
{
    W32K_THREAD_LOCK MenuLock;
    W32K_THREAD_LOCK WindowLock, OwnerLock;
    PW32K_MENU_STATE State = W32kCurrentMenuState();
    PW32K_WINDOW Window, Owner;
    PW32K_MENU Menu, Top;
    BOOLEAN MenuBar;
    UINT Position;
    RECT Bar;
    HDC Dc;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kUsedMenu(Handle);
    if (Menu == NULL || Menu->ItemCount == 0 || Menu->Window == NULL)
        return;
    if (Menu->FocusedItem == Index)
        return;
    Window = W32kValidateWindow(Menu->Window);
    if (Window == NULL)
        return;
    MenuBar = !(Menu->Flags & MF_POPUP);
    Dc = W32kGetDcEx(Window, NULL, MenuBar ? (DCX_CACHE | DCX_WINDOW) : W32K_DCX_USESTYLE);
    if (Dc == NULL)
        return;
    if (State != NULL && State->TopPopup == NULL)
    {
        State->TopPopup = Menu->Window;
        State->TopPopupMenu = Handle;
    }

    W32kThreadLock(Menu, &MenuLock);
    W32kThreadLock(Window, &WindowLock);
    Owner = W32kValidateWindow(OwnerHandle);
    if (Owner != NULL)
        W32kThreadLock(Owner, &OwnerLock);
    W32kKSelectFont(Dc, W32kGetMenuFont(FALSE));

    /* A menu bar a change left without a layout, rebuilt in WM_INITMENU for one, is laid out before it is drawn */
    if (MenuBar && Menu->Height == 0)
    {
        Bar = Menu->ItemsRect;
        W32kCalcMenuBarSize(Dc, &Bar, Menu, Window);
    }

    if (!W32kMenuGone(Menu) && Menu->FocusedItem != W32K_NO_SELECTED_ITEM &&
        W32kMenuItemValid(Menu, Menu->FocusedItem))
    {
        Menu->Items[Menu->FocusedItem].State &= ~(MF_HILITE | MF_MOUSESELECT);
        W32kDrawMenuItem(Window, Menu, Owner, Dc, Menu->FocusedItem, MenuBar, ODA_SELECT);
    }

    if (!W32kMenuGone(Menu))
    {
        Menu->FocusedItem = Index;
        if (Index != W32K_NO_SELECTED_ITEM)
        {
            if (W32kMenuItemValid(Menu, Index) && !(Menu->Items[Index].Type & MF_SEPARATOR))
            {
                Menu->Items[Index].State |= MF_HILITE;
                W32kEnsureMenuItemVisible(Menu, Index);
                if (W32kWindowAlive(Window))
                    W32kDrawMenuItem(Window, Menu, Owner, Dc, Index, MenuBar, ODA_SELECT);
            }
            if (SendSelect && Owner != NULL && W32kWindowAlive(Owner) && W32kMenuItemValid(Menu, Index))
            {
                W32kSendItemSelect(Owner, Menu, Handle, Index);
                if (W32kWindowAlive(Window))
                    W32kNotifyWinEvent(EVENT_OBJECT_FOCUS, Window, MenuBar ? W32kWindowMenuObject(Handle) : OBJID_CLIENT,
                                       Index + 1);
            }
        }
        else if (SendSelect && TopHandle != NULL)
        {
            Position = W32kFindSubMenu(&TopHandle, Handle, InterlockedIncrement64(&W32kMenuWalks), 0);
            Top = (Position != W32K_NO_SELECTED_ITEM) ? W32kUsedMenu(TopHandle) : NULL;
            if (Top != NULL && Position < Top->ItemCount && Owner != NULL && W32kWindowAlive(Owner))
            {
                W32kSendItemSelect(Owner, Top, TopHandle, Position);
            }
        }
    }

    W32kReleaseDc(Dc, FALSE);
    if (Owner != NULL)
        W32kThreadUnlock(&OwnerLock);
    W32kThreadUnlock(&WindowLock);
    W32kThreadUnlock(&MenuLock);
}

static
VOID
W32kMoveSelection(
    _In_opt_ HWND OwnerHandle,
    _In_ HMENU Handle,
    _In_ INT Offset)
{
    PW32K_MENU Menu;
    INT Index;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Offset == W32K_ITEM_PREV || Offset == W32K_ITEM_NEXT);

    Menu = W32kUsedMenu(Handle);
    if (Menu == NULL || Menu->Items == NULL)
        return;

    if (Menu->FocusedItem != W32K_NO_SELECTED_ITEM)
    {
        if (Menu->ItemCount == 1)
            return;
        for (Index = (INT)Menu->FocusedItem + Offset; Index >= 0 && (UINT)Index < Menu->ItemCount; Index += Offset)
        {
            if (Menu->Items[Index].Type & MF_SEPARATOR)
                continue;
            W32kSelectMenuItem(OwnerHandle, Handle, (UINT)Index, TRUE, NULL);
            return;
        }
    }

    for (Index = (Offset > 0) ? 0 : (INT)Menu->ItemCount - 1; Index >= 0 && (UINT)Index < Menu->ItemCount;
         Index += Offset)
    {
        if (Menu->Items[Index].Type & MF_SEPARATOR)
            continue;
        W32kSelectMenuItem(OwnerHandle, Handle, (UINT)Index, TRUE, NULL);
        return;
    }
}

/* A visual style draws a menu bar item pushed while its popup is open */
static
VOID
W32kRedrawThemedBarItem(
    _In_ PW32K_MENU Menu,
    _In_opt_ PW32K_WINDOW Owner)
{
    W32K_THREAD_LOCK MenuLock;
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    HDC Dc;

    ASSERT(W32kIsUserLockedExclusive());

    if ((Menu->Flags & MF_POPUP) || !W32kMenuItemValid(Menu, Menu->FocusedItem) ||
        !(Menu->Items[Menu->FocusedItem].State & MF_HILITE) || !W32kIsMenuThemed(Menu))
    {
        return;
    }
    Window = W32kValidateWindow(Menu->Window);
    Dc = Window != NULL ? W32kGetDcEx(Window, NULL, DCX_CACHE | DCX_WINDOW) : NULL;
    if (Dc == NULL)
        return;
    W32kThreadLock(Menu, &MenuLock);
    W32kThreadLock(Window, &Lock);
    W32kKSelectFont(Dc, W32kGetMenuFont(FALSE));
    W32kDrawMenuItem(Window, Menu, Owner, Dc, Menu->FocusedItem, TRUE, ODA_DRAWENTIRE);
    W32kReleaseDc(Dc, FALSE);
    W32kThreadUnlock(&Lock);
    W32kThreadUnlock(&MenuLock);
}

static
VOID
W32kHideSubPopups(
    _In_opt_ HWND OwnerHandle,
    _In_ HMENU Handle,
    _In_ BOOLEAN SendSelect,
    _In_ UINT Flags,
    _In_ ULONG Depth)
{
    W32K_THREAD_LOCK SubMenuLock;
    PW32K_MENU_STATE State = W32kCurrentMenuState();
    PW32K_MENU Menu, SubMenu;
    PW32K_WINDOW Owner;
    PW32K_MENU_ITEM Item;
    HMENU SubHandle;
    HWND Closed;
    BOOLEAN System;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kUsedMenu(Handle);
    if (Menu == NULL || State == NULL || State->TopPopup == NULL || Depth >= W32K_MAX_MENU_DEPTH)
        return;
    if (!W32kMenuItemValid(Menu, Menu->FocusedItem))
        return;
    Item = &Menu->Items[Menu->FocusedItem];
    if (!(Item->Type & MF_POPUP) || !(Item->State & MF_MOUSESELECT))
        return;
    Item->State &= ~MF_MOUSESELECT;
    SubHandle = Item->SubMenu;
    SubMenu = W32kUsedMenu(SubHandle);
    if (SubMenu == NULL)
        return;

    W32kThreadLock(SubMenu, &SubMenuLock);
    W32kRedrawThemedBarItem(Menu, NULL);
    W32kHideSubPopups(OwnerHandle, SubHandle, FALSE, Flags, Depth + 1);
    W32kSelectMenuItem(OwnerHandle, SubHandle, W32K_NO_SELECTED_ITEM, FALSE, NULL);
    System = (SubMenu->Flags & MF_SYSMENU) != 0;
    Closed = SubMenu->Window;
    W32kDestroyPopupMenuWindow(SubMenu);
    SubMenu->ClosedWindow = Closed;
    if (!(Flags & TPM_NONOTIFY))
        W32kSendMenuNotify(OwnerHandle, WM_UNINITMENUPOPUP, (WPARAM)SubHandle, MAKELPARAM(0, System ? MF_SYSMENU : 0));
    SubMenu->ClosedWindow = NULL;
    W32kThreadUnlock(&SubMenuLock);

    /* The item that had the popup is the selected one again */
    Menu = SendSelect ? W32kUsedMenu(Handle) : NULL;
    Owner = W32kValidateWindow(OwnerHandle);
    if (Menu != NULL && W32kMenuItemValid(Menu, Menu->FocusedItem) && W32kWindowAlive(Owner))
        W32kSendItemSelect(Owner, Menu, Handle, Menu->FocusedItem);
}

static
VOID
W32kInitSysMenuPopup(
    _In_ HMENU Handle,
    _In_ ULONG Style,
    _In_ ULONG ClassStyle)
{
    BOOLEAN Gray;

    ASSERT(W32kIsUserLockedExclusive());

    Gray = !(Style & WS_THICKFRAME) || (Style & (WS_MAXIMIZE | WS_MINIMIZE));
    W32kEnableMenuItemLocked(Handle, SC_SIZE, Gray ? MF_GRAYED : MF_ENABLED);
    Gray = (Style & WS_MAXIMIZE) != 0;
    W32kEnableMenuItemLocked(Handle, SC_MOVE, Gray ? MF_GRAYED : MF_ENABLED);
    Gray = !(Style & WS_MINIMIZEBOX) || (Style & WS_MINIMIZE);
    W32kEnableMenuItemLocked(Handle, SC_MINIMIZE, Gray ? MF_GRAYED : MF_ENABLED);
    Gray = !(Style & WS_MAXIMIZEBOX) || (Style & WS_MAXIMIZE);
    W32kEnableMenuItemLocked(Handle, SC_MAXIMIZE, Gray ? MF_GRAYED : MF_ENABLED);
    Gray = !(Style & (WS_MAXIMIZE | WS_MINIMIZE));
    W32kEnableMenuItemLocked(Handle, SC_RESTORE, Gray ? MF_GRAYED : MF_ENABLED);
    /* A disabled close item keeps its state */
    if (ClassStyle & CS_NOCLOSE)
        W32kEnableMenuItemLocked(Handle, SC_CLOSE, MF_GRAYED);
}

static
BOOLEAN
W32kInitPopup(
    _In_opt_ HWND OwnerHandle,
    _In_ HMENU Handle,
    _In_ UINT Flags)
{
    W32K_THREAD_LOCK MenuLock;
    PW32K_WINDOW Owner;
    PW32K_WINDOW Popup;
    PW32K_MENU Menu;
    HWND PopupHandle;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kUsedMenu(Handle);
    if (Menu == NULL)
        return FALSE;
    Owner = W32kValidateWindow(OwnerHandle);
    if (Owner == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    Menu->OwnerWindow = W32kWindowHandle(Owner);

    /* The top popup of a menu has no owner window on Windows: the window passed is only its parent */
    W32kThreadLock(Menu, &MenuLock);
    PopupHandle = W32kCreateSystemClassWindow(W32K_POPUPMENU_ATOM, (Flags & TPM_LAYOUTRTL) ? WS_EX_LAYOUTRTL : 0,
                                              WS_POPUP, Menu->OwnerWindow, (HINSTANCE)Owner->Instance,
                                              (PVOID)Handle);
    if (W32kMenuGone(Menu))
    {
        Popup = W32kValidateWindow(PopupHandle);
        if (Popup != NULL)
            W32kDestroyWindow(Popup);
        PopupHandle = NULL;
    }
    else
    {
        Popup = W32kValidateWindow(PopupHandle);
        if (Popup != NULL && (Popup->Fnid != (W32K_FNID_BUILTIN | W32kProcMenu) || W32kPopupWindowMenu(Popup) != Handle))
        {
            /* A hook replaced the window procedure before it could set the window up */
            W32kDestroyWindow(Popup);
            PopupHandle = NULL;
        }
        Menu->Window = PopupHandle;
    }
    W32kThreadUnlock(&MenuLock);
    return PopupHandle != NULL;
}

static
HMENU
W32kShowSubPopup(
    _In_opt_ HWND OwnerHandle,
    _In_ HMENU Handle,
    _In_ BOOLEAN SelectFirst,
    _In_ UINT Flags)
{
    W32K_THREAD_LOCK MenuLock;
    W32K_THREAD_LOCK WindowLock, OwnerLock;
    PW32K_WINDOW Window, Owner;
    PW32K_MENU_ITEM Item;
    PW32K_MENU Menu, SubMenu;
    RECT Rect, ItemRect;
    HMENU SubHandle;
    UINT Focused;
    HDC Dc;

    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(&Rect, sizeof(Rect));
    Menu = W32kUsedMenu(Handle);
    if (Menu == NULL || !W32kMenuItemValid(Menu, Menu->FocusedItem))
        return Handle;
    Focused = Menu->FocusedItem;
    Item = &Menu->Items[Focused];
    if (!(Item->Type & MF_POPUP) || (Item->State & (MF_GRAYED | MF_DISABLED)))
        return Handle;

    W32kThreadLock(Menu, &MenuLock);
    Owner = W32kValidateWindow(OwnerHandle);
    if (Owner != NULL)
        W32kThreadLock(Owner, &OwnerLock);
    if (!(Flags & TPM_NONOTIFY) && Owner != NULL)
        W32kSendMessage(Owner, WM_INITMENUPOPUP, (WPARAM)Item->SubMenu,
                        MAKELPARAM(Focused, W32K_IS_SYSTEM_MENU(Menu)), FALSE);

    SubHandle = Handle;
    Focused = Menu->FocusedItem;
    if (!W32kMenuGone(Menu) && W32kMenuItemValid(Menu, Focused))
    {
        Rect = Menu->Items[Focused].Rect;
        if (!(Menu->Items[Focused].State & MF_HILITE))
        {
            Window = W32kValidateWindow(Menu->Window);
            Dc = (Window != NULL) ? W32kGetDcEx(Window, NULL, (Menu->Flags & MF_POPUP) ? W32K_DCX_USESTYLE :
                                                                                       (DCX_CACHE | DCX_WINDOW))
                                  : NULL;
            if (Dc != NULL)
            {
                W32kThreadLock(Window, &WindowLock);
                W32kKSelectFont(Dc, W32kGetMenuFont(FALSE));
                Menu->Items[Focused].State |= MF_HILITE;
                W32kDrawMenuItem(Window, Menu, Owner, Dc, Focused, !(Menu->Flags & MF_POPUP), ODA_DRAWENTIRE);
                W32kReleaseDc(Dc, FALSE);
                W32kThreadUnlock(&WindowLock);
            }
        }
    }

    Window = !W32kMenuGone(Menu) ? W32kValidateWindow(Menu->Window) : NULL;
    if (Window != NULL && W32kMenuItemValid(Menu, Focused))
    {
        Item = &Menu->Items[Focused];
        if (Item->Rect.top == 0 && Item->Rect.left == 0 && Item->Rect.bottom == 0 && Item->Rect.right == 0)
            Item->Rect = Rect;
        Item->State |= MF_MOUSESELECT;
        SubHandle = Item->SubMenu;
        SubMenu = W32kUsedMenu(SubHandle);
        if (SubMenu != NULL)
            SubMenu->KeyboardCues = Menu->KeyboardCues;

        W32kThreadLock(Window, &WindowLock);
        if (W32K_IS_SYSTEM_MENU(Menu))
        {
            W32kInitSysMenuPopup(SubHandle, Window->Style, (Window->Class != NULL) ? Window->Class->Style : 0);
            W32kGetSysPopupPos(Window, &Rect);
            if (Flags & TPM_LAYOUTRTL)
                Rect.left = Rect.right;
            Rect.top = Rect.bottom;
            Rect.right = W32kGetSystemMetric(SM_CXSIZE);
            Rect.bottom = W32kGetSystemMetric(SM_CYSIZE);
        }
        else
        {
            ItemRect = Item->Rect;
            W32kAdjustMenuItemRect(Menu, &ItemRect);
            /* FIXME: the window rectangle in the coordinates of the thread's DPI awareness */
            Rect = Window->WindowRect;
            if (Menu->Flags & MF_POPUP)
            {
                /* The first item of the submenu lines up with the focused item */
                if (Flags & TPM_LAYOUTRTL)
                    Rect.left += W32kGetSystemMetric(SM_CXBORDER);
                else
                    Rect.left += ItemRect.right - W32kGetSystemMetric(SM_CXBORDER);
                Rect.top += ItemRect.top - W32kMenuPopupMargin(Menu);
                Rect.right = ItemRect.left - ItemRect.right + W32kGetSystemMetric(SM_CXBORDER);
                Rect.bottom = ItemRect.top - ItemRect.bottom - 2 * W32kMenuPopupMargin(Menu);
            }
            else
            {
                if (Flags & TPM_LAYOUTRTL)
                    Rect.left = Rect.right - ItemRect.left;
                else
                    Rect.left += ItemRect.left;
                Rect.top += ItemRect.bottom;
                Rect.right = ItemRect.right - ItemRect.left;
                Rect.bottom = ItemRect.bottom - ItemRect.top;
            }
        }
        W32kThreadUnlock(&WindowLock);
        W32kRedrawThemedBarItem(Menu, Owner);

        /* Submenus take the default alignment */
        Flags &= ~(TPM_CENTERALIGN | TPM_RIGHTALIGN | TPM_VCENTERALIGN | TPM_BOTTOMALIGN);
        if (!W32kInitPopup(OwnerHandle, SubHandle, Flags))
        {
            if (Owner != NULL)
                W32kThreadUnlock(&OwnerLock);
            W32kThreadUnlock(&MenuLock);
            return Handle;
        }
        W32kShowPopup(OwnerHandle, SubHandle, Focused, Flags, Rect.left, Rect.top, Rect.right, Rect.bottom, NULL);
        if (SelectFirst)
            W32kMoveSelection(OwnerHandle, SubHandle, W32K_ITEM_NEXT);
    }

    if (Owner != NULL)
        W32kThreadUnlock(&OwnerLock);
    W32kThreadUnlock(&MenuLock);
    return SubHandle;
}

static
INT
W32kExecFocusedItem(
    _Inout_ PW32K_MENU_TRACKER Tracker,
    _In_ HMENU Handle,
    _In_ UINT Flags)
{
    W32K_MENU_ITEM Item;
    PW32K_MENU Menu, Top;
    UINT Style;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kUsedMenu(Handle);
    if (Menu == NULL || Menu->ItemCount == 0 || !W32kMenuItemValid(Menu, Menu->FocusedItem))
        return -1;
    Item = Menu->Items[Menu->FocusedItem];

    if (Item.Type & MF_POPUP)
    {
        Tracker->CurrentMenu = W32kShowSubPopup(Tracker->Owner, Handle, TRUE, Flags);
        return -2;
    }
    if ((Item.State & (MF_GRAYED | MF_DISABLED)) || (Item.Type & MF_SEPARATOR))
        return -1;

    /* TPM_RETURNCMD returns the identifier without notifying the owner */
    if (!(Flags & TPM_RETURNCMD))
    {
        if (Menu->Flags & MF_SYSMENU)
        {
            W32kPostMenuNotify(Tracker->Owner, WM_SYSCOMMAND, Item.Id,
                               MAKELPARAM((SHORT)Tracker->Point.x, (SHORT)Tracker->Point.y));
        }
        else
        {
            Top = W32kUsedMenu(Tracker->TopMenu);
            Style = Menu->Style | ((Top != NULL) ? Top->Style : 0);
            if (Menu->Flags & MF_POPUP)
                W32kNotifyMenuEvent(EVENT_OBJECT_INVOKED, Menu->Window, OBJID_MENU,
                                    (Style & MNS_NOTIFYBYPOS) ? (LONG)Menu->FocusedItem : (LONG)Item.Id);
            if (Style & MNS_NOTIFYBYPOS)
                W32kPostMenuNotify(Tracker->Owner, WM_MENUCOMMAND, Menu->FocusedItem, (LPARAM)Handle);
            else
                W32kPostMenuNotify(Tracker->Owner, WM_COMMAND, Item.Id, 0);
        }
    }
    return (INT)Item.Id;
}

/* A double click on the system menu icon closes the window as long as the menu offers it */
static
BOOLEAN
W32kIsCloseAllowed(
    _In_ PW32K_MENU Bar)
{
    PW32K_MENU Menu = (Bar->ItemCount != 0) ? W32kUsedMenu(Bar->Items[0].SubMenu) : NULL;
    UINT Index;

    ASSERT(W32kIsUserLocked());

    for (Index = 0; Menu != NULL && Index < Menu->ItemCount; Index++)
    {
        if (Menu->Items[Index].Id == SC_CLOSE)
            return !(Menu->Items[Index].State & (MF_GRAYED | MF_DISABLED));
    }
    return FALSE;
}

static
VOID
W32kSwitchTracking(
    _Inout_ PW32K_MENU_TRACKER Tracker,
    _In_ HMENU PointHandle,
    _In_ UINT Id,
    _In_ UINT Flags)
{
    PW32K_MENU PointMenu = W32kUsedMenu(PointHandle);
    PW32K_MENU Top = W32kUsedMenu(Tracker->TopMenu);

    ASSERT(W32kIsUserLockedExclusive());

    if (PointMenu == NULL || Top == NULL)
        return;
    if (Tracker->TopMenu != PointHandle && !((PointMenu->Flags | Top->Flags) & MF_POPUP))
    {
        /* Both are top-level menus: the system menu and the menu bar */
        W32kHideSubPopups(Tracker->Owner, Tracker->TopMenu, TRUE, Flags, 0);
        W32kSelectMenuItem(Tracker->Owner, Tracker->TopMenu, W32K_NO_SELECTED_ITEM, FALSE, NULL);
        Tracker->TopMenu = PointHandle;
    }
    else
    {
        W32kHideSubPopups(Tracker->Owner, PointHandle, TRUE, Flags, 0);
    }
    W32kSelectMenuItem(Tracker->Owner, PointHandle, Id, TRUE, NULL);
}

static
BOOLEAN
W32kMenuButtonDown(
    _Inout_ PW32K_MENU_TRACKER Tracker,
    _In_ UINT Message,
    _In_opt_ HMENU PointHandle,
    _In_ UINT Flags)
{
    W32K_MENU_HIT Hit = W32kMenuHitItem;
    PW32K_MENU PointMenu;
    UINT Position;

    ASSERT(W32kIsUserLockedExclusive());

    PointMenu = W32kUsedMenu(PointHandle);
    if (PointMenu == NULL)
        return FALSE;
    if (W32K_IS_SYSTEM_MENU(PointMenu))
    {
        if (Message == WM_LBUTTONDBLCLK)
            return FALSE;
        Position = 0;
    }
    else
    {
        Hit = W32kFindItemByCoords(PointMenu, Tracker->Point, &Position);
    }

    if (Position != W32K_NO_SELECTED_ITEM)
    {
        if (PointMenu->FocusedItem != Position)
            W32kSwitchTracking(Tracker, PointHandle, Position, Flags);
        PointMenu = W32kUsedMenu(PointHandle);
        if (PointMenu != NULL && W32kMenuItemValid(PointMenu, Position) &&
            !(PointMenu->Items[Position].State & MF_MOUSESELECT))
        {
            Tracker->CurrentMenu = W32kShowSubPopup(Tracker->Owner, PointHandle, FALSE, Flags);
            Tracker->TrackFlags &= ~W32K_TF_RCVD_BTN_UP;
        }
        PointMenu = W32kUsedMenu(PointHandle);
        if (PointMenu == NULL)
            return FALSE;
    }

    /* A click on an item, or anywhere on a popup, keeps the menu going */
    return Hit == W32kMenuHitItem || ((PointMenu->Flags & MF_POPUP) && Hit != W32kMenuHitNowhere);
}

static
INT
W32kMenuButtonUp(
    _Inout_ PW32K_MENU_TRACKER Tracker,
    _In_opt_ HMENU PointHandle,
    _In_ UINT Flags)
{
    PW32K_MENU PointMenu;
    PW32K_WINDOW Window;
    INT Executed;
    UINT Position;

    ASSERT(W32kIsUserLockedExclusive());

    PointMenu = W32kUsedMenu(PointHandle);
    if (PointMenu == NULL)
        return -1;
    if (W32K_IS_SYSTEM_MENU(PointMenu))
        Position = 0;
    else if (W32kFindItemByCoords(PointMenu, Tracker->Point, &Position) != W32kMenuHitItem)
        Position = W32K_NO_SELECTED_ITEM;

    if (Position != W32K_NO_SELECTED_ITEM && PointMenu->FocusedItem == Position &&
        W32kMenuItemValid(PointMenu, Position))
    {
        if (!(PointMenu->Items[Position].Type & MF_POPUP))
        {
            Executed = W32kExecFocusedItem(Tracker, PointHandle, Flags);
            if (Executed == -1 || Executed == -2)
                return -1;
            return Executed;
        }
        /* A second click on an open menu bar item closes the menus */
        if ((Tracker->TopMenu == PointHandle || W32K_IS_SYSTEM_MENU(PointMenu)) &&
            (Tracker->TrackFlags & W32K_TF_RCVD_BTN_UP))
        {
            return 0;
        }
    }

    Window = W32kValidateWindow(PointMenu->Window);
    if ((Window != NULL && W32kWindowMenuHandle(Window) == PointHandle) || W32K_IS_SYSTEM_MENU(PointMenu))
    {
        if (Position == W32K_NO_SELECTED_ITEM)
            return 0;
        Tracker->TrackFlags |= W32K_TF_RCVD_BTN_UP;
    }
    return -1;
}

static
BOOLEAN
W32kMenuMouseMove(
    _Inout_ PW32K_MENU_TRACKER Tracker,
    _In_opt_ HMENU PointHandle,
    _In_ UINT Flags)
{
    PW32K_MENU PointMenu = W32kUsedMenu(PointHandle);
    UINT Id = W32K_NO_SELECTED_ITEM;

    ASSERT(W32kIsUserLockedExclusive());

    if (PointMenu != NULL)
    {
        if (W32K_IS_SYSTEM_MENU(PointMenu))
            Id = 0;
        else if (W32kFindItemByCoords(PointMenu, Tracker->Point, &Id) != W32kMenuHitItem)
            Id = W32K_NO_SELECTED_ITEM;
    }

    if (Id == W32K_NO_SELECTED_ITEM)
    {
        W32kSelectMenuItem(Tracker->Owner, Tracker->CurrentMenu, W32K_NO_SELECTED_ITEM, TRUE, Tracker->TopMenu);
    }
    else if (PointMenu->FocusedItem != Id)
    {
        W32kSwitchTracking(Tracker, PointHandle, Id, Flags);
        Tracker->CurrentMenu = W32kShowSubPopup(Tracker->Owner, PointHandle, FALSE, Flags);
    }
    return TRUE;
}

static
BOOLEAN
W32kDoNextMenu(
    _Inout_ PW32K_MENU_TRACKER Tracker,
    _In_ UINT Vk,
    _In_ UINT Flags)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Owner, NewWindow;
    PW32K_MENU Menu, Bar;
    MDINEXTMENU Next;
    HMENU NewMenu = NULL;
    HWND NewHandle;
    BOOLEAN AtEnd = FALSE;
    BOOLEAN System;
    UINT Id = 0;
    UINT Index;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kUsedMenu(Tracker->TopMenu);
    if (Menu == NULL)
        return FALSE;
    System = W32K_IS_SYSTEM_MENU(Menu);
    if (Vk == VK_LEFT && Menu->FocusedItem == 0)
    {
        AtEnd = TRUE;
    }
    else if (Vk == VK_RIGHT && !System)
    {
        /* Skip the MDI system buttons at the end of the menu bar */
        for (Index = Menu->FocusedItem + 1; Index < Menu->ItemCount; Index++)
        {
            if (Menu->Items[Index].Id < SC_SIZE || Menu->Items[Index].Id > SC_RESTORE)
                break;
        }
        if (Index == Menu->ItemCount)
            AtEnd = TRUE;
    }
    else if (Vk == VK_RIGHT && System)
    {
        if (Menu->FocusedItem == Menu->ItemCount - 1)
            AtEnd = TRUE;
    }
    if (!AtEnd)
        return FALSE;

    Next.hmenuIn = System ? W32kGetSubMenu(Tracker->TopMenu, 0) : Tracker->TopMenu;
    Next.hmenuNext = NULL;
    Next.hwndNext = NULL;
    Owner = W32kValidateWindow(Tracker->Owner);
    if (Owner != NULL)
    {
        W32kThreadLock(Owner, &Lock);
        W32kSendMessage(Owner, WM_NEXTMENU, Vk, (LPARAM)&Next, TRUE);
        W32kThreadUnlock(&Lock);
    }

    if (Next.hmenuNext == NULL || Next.hwndNext == NULL)
    {
        Owner = W32kValidateWindow(Tracker->Owner);
        Menu = W32kUsedMenu(Tracker->TopMenu);
        if (Owner == NULL || Menu == NULL)
            return FALSE;
        NewHandle = Tracker->Owner;
        if (W32K_IS_SYSTEM_MENU(Menu))
        {
            /* From the system menu to the menu bar */
            if (Owner->Style & WS_CHILD)
                return FALSE;
            NewMenu = W32kWindowMenuHandle(Owner);
            Bar = W32kUsedMenu(NewMenu);
            if (Bar == NULL)
                return FALSE;
            if (Vk == VK_LEFT && Bar->ItemCount != 0)
            {
                /* Skip back over the MDI system buttons */
                Id = Bar->ItemCount - 1;
                while (Id > 0 && Bar->Items[Id].Id >= SC_SIZE && Bar->Items[Id].Id <= SC_RESTORE)
                    Id--;
            }
        }
        else if (Owner->Style & WS_SYSMENU)
        {
            NewMenu = W32kWindowSystemMenu(Owner);
        }
        else
        {
            return FALSE;
        }
    }
    else
    {
        NewMenu = Next.hmenuNext;
        NewWindow = W32kValidateWindow(Next.hwndNext);
        if (W32kUsedMenu(NewMenu) == NULL || NewWindow == NULL)
            return FALSE;
        NewHandle = W32kWindowHandle(NewWindow);
        if ((NewWindow->Style & WS_SYSMENU) && NewWindow->SystemMenu != NULL &&
            W32kGetSubMenu(NewWindow->SystemMenu, 0) == NewMenu)
        {
            NewMenu = NewWindow->SystemMenu;
        }
        else if ((NewWindow->Style & WS_CHILD) || W32kWindowMenuHandle(NewWindow) != NewMenu)
        {
            /* FIXME: a menu the application returned that is neither the menu bar nor the system menu of its window */
            return FALSE;
        }
    }
    if (W32kUsedMenu(NewMenu) == NULL)
        return FALSE;

    if (NewMenu != Tracker->TopMenu)
    {
        W32kSelectMenuItem(Tracker->Owner, Tracker->TopMenu, W32K_NO_SELECTED_ITEM, FALSE, NULL);
        if (Tracker->CurrentMenu != Tracker->TopMenu)
            W32kHideSubPopups(Tracker->Owner, Tracker->TopMenu, FALSE, Flags, 0);
    }
    if (NewHandle != Tracker->Owner)
    {
        Tracker->Owner = NewHandle;
        W32kSetMenuCapture(Tracker->Owner);
    }
    /* Every submenu is hidden now */
    Tracker->TopMenu = NewMenu;
    Tracker->CurrentMenu = NewMenu;
    W32kSelectMenuItem(Tracker->Owner, Tracker->TopMenu, Id, TRUE, NULL);
    return TRUE;
}

static
HMENU
W32kGetSubPopup(
    _In_opt_ HMENU Handle)
{
    PW32K_MENU Menu = W32kUsedMenu(Handle);
    PW32K_MENU_ITEM Item;

    ASSERT(W32kIsUserLocked());

    if (Menu == NULL || !W32kMenuItemValid(Menu, Menu->FocusedItem))
        return NULL;
    Item = &Menu->Items[Menu->FocusedItem];
    if ((Item->Type & MF_POPUP) && (Item->State & MF_MOUSESELECT))
        return Item->SubMenu;
    return NULL;
}

/* The menu that holds the current submenu: the chain of open submenus ends at the current one */
static
HMENU
W32kParentOfCurrentMenu(
    _In_ PW32K_MENU_TRACKER Tracker)
{
    HMENU Previous = Tracker->TopMenu;
    HMENU Top = Tracker->TopMenu;
    ULONG Depth;

    for (Depth = 0; Top != NULL && Top != Tracker->CurrentMenu && Depth < W32K_MAX_MENU_DEPTH; Depth++)
    {
        Previous = Top;
        Top = W32kGetSubPopup(Previous);
    }
    return Previous;
}

static
BOOLEAN
W32kMenuKeyEscape(
    _Inout_ PW32K_MENU_TRACKER Tracker,
    _In_ UINT Flags)
{
    PW32K_MENU Menu;
    HMENU Previous;

    ASSERT(W32kIsUserLockedExclusive());

    if (Tracker->CurrentMenu == Tracker->TopMenu)
        return TRUE;
    Menu = W32kUsedMenu(Tracker->CurrentMenu);
    if (Menu == NULL || !(Menu->Flags & MF_POPUP))
        return TRUE;

    /* Close the last popup */
    Previous = W32kParentOfCurrentMenu(Tracker);
    W32kHideSubPopups(Tracker->Owner, Previous, TRUE, Flags, 0);
    Tracker->CurrentMenu = Previous;
    return FALSE;
}

static
UINT
W32kStartOfNextColumn(
    _In_opt_ HMENU Handle)
{
    PW32K_MENU Menu = W32kUsedMenu(Handle);
    UINT Index;

    if (Menu == NULL || Menu->FocusedItem == W32K_NO_SELECTED_ITEM)
        return W32K_NO_SELECTED_ITEM;
    for (Index = Menu->FocusedItem + 1; Index < Menu->ItemCount; Index++)
    {
        if (Menu->Items[Index].Type & (MF_MENUBREAK | MF_MENUBARBREAK))
            return Index;
    }
    return W32K_NO_SELECTED_ITEM;
}

static
UINT
W32kStartOfPreviousColumn(
    _In_opt_ HMENU Handle)
{
    PW32K_MENU Menu = W32kUsedMenu(Handle);
    UINT Index;

    if (Menu == NULL || Menu->FocusedItem == 0 || !W32kMenuItemValid(Menu, Menu->FocusedItem))
        return W32K_NO_SELECTED_ITEM;

    /* The start of the column, then the start of the column before it */
    Index = Menu->FocusedItem;
    while (Index != 0 && !(Menu->Items[Index].Type & (MF_MENUBREAK | MF_MENUBARBREAK)))
        Index--;
    if (Index == 0)
        return W32K_NO_SELECTED_ITEM;
    for (--Index; Index != 0; --Index)
    {
        if (Menu->Items[Index].Type & (MF_MENUBREAK | MF_MENUBARBREAK))
            break;
    }
    return Index;
}

/* No popup is shown when the next input is going to move the selection again anyway */
static
BOOLEAN
W32kSuspendPopup(
    _Inout_ PW32K_MENU_TRACKER Tracker,
    _In_ UINT Message)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    MSG Peeked;

    ASSERT(W32kIsUserLockedExclusive());

    W32kGetLoopMessage(W32Thread, Message, Message, PM_NOYIELD | PM_REMOVE, FALSE, &Peeked);
    Tracker->TrackFlags |= W32K_TF_SKIPREMOVE;

    if (Message == WM_KEYDOWN &&
        W32kGetLoopMessage(W32Thread, 0, 0, PM_NOYIELD | PM_NOREMOVE, FALSE, &Peeked) > 0 &&
        (Peeked.message == WM_KEYUP || Peeked.message == WM_PAINT))
    {
        W32kGetLoopMessage(W32Thread, 0, 0, PM_NOYIELD | PM_REMOVE, FALSE, &Peeked);
        if (W32kGetLoopMessage(W32Thread, 0, 0, PM_NOYIELD | PM_NOREMOVE, FALSE, &Peeked) > 0 &&
            Peeked.message == WM_KEYDOWN && (Peeked.wParam == VK_LEFT || Peeked.wParam == VK_RIGHT))
        {
            Tracker->TrackFlags |= W32K_TF_SUSPENDPOPUP;
            return TRUE;
        }
    }
    Tracker->TrackFlags &= ~W32K_TF_SUSPENDPOPUP;
    return FALSE;
}

static
VOID
W32kMenuKeyLeft(
    _Inout_ PW32K_MENU_TRACKER Tracker,
    _In_ UINT Flags,
    _In_ UINT Message)
{
    PW32K_MENU Top;
    HMENU Previous, Closed;
    UINT Column;

    ASSERT(W32kIsUserLockedExclusive());

    /* One column to the left, if there is one */
    Column = W32kStartOfPreviousColumn(Tracker->CurrentMenu);
    if (Column != W32K_NO_SELECTED_ITEM)
    {
        W32kSelectMenuItem(Tracker->Owner, Tracker->CurrentMenu, Column, TRUE, NULL);
        return;
    }

    /* Close the last popup */
    Top = W32kUsedMenu(Tracker->TopMenu);
    Closed = Tracker->CurrentMenu;
    Previous = W32kParentOfCurrentMenu(Tracker);
    W32kHideSubPopups(Tracker->Owner, Previous, TRUE, Flags, 0);
    Tracker->CurrentMenu = Previous;

    if (Previous == Tracker->TopMenu && Top != NULL && !(Top->Flags & MF_POPUP))
    {
        /* Move the menu bar selection when no popup is left */
        if (!W32kDoNextMenu(Tracker, VK_LEFT, Flags))
            W32kMoveSelection(Tracker->Owner, Tracker->TopMenu, W32K_ITEM_PREV);
        if (Previous != Closed || (Tracker->TrackFlags & W32K_TF_SUSPENDPOPUP))
        {
            if (!W32kSuspendPopup(Tracker, Message))
                Tracker->CurrentMenu = W32kShowSubPopup(Tracker->Owner, Tracker->TopMenu, TRUE, Flags);
        }
    }
}

static
VOID
W32kMenuKeyRight(
    _Inout_ PW32K_MENU_TRACKER Tracker,
    _In_ UINT Flags,
    _In_ UINT Message)
{
    PW32K_MENU Top;
    HMENU Previous;
    UINT Column;

    ASSERT(W32kIsUserLockedExclusive());

    Top = W32kUsedMenu(Tracker->TopMenu);
    if (Top == NULL)
        return;
    if ((Top->Flags & MF_POPUP) || Tracker->CurrentMenu != Tracker->TopMenu)
    {
        /* An open popup shows its submenu, if it has one */
        Previous = Tracker->CurrentMenu;
        Tracker->CurrentMenu = W32kShowSubPopup(Tracker->Owner, Previous, TRUE, Flags);
        if (Previous != Tracker->CurrentMenu)
            return;
    }

    Column = W32kStartOfNextColumn(Tracker->CurrentMenu);
    if (Column != W32K_NO_SELECTED_ITEM)
    {
        W32kSelectMenuItem(Tracker->Owner, Tracker->CurrentMenu, Column, TRUE, NULL);
        return;
    }

    Top = W32kUsedMenu(Tracker->TopMenu);
    if (Top == NULL || (Top->Flags & MF_POPUP))
        return;

    /* Menu bar tracking */
    if (Tracker->CurrentMenu != Tracker->TopMenu)
    {
        W32kHideSubPopups(Tracker->Owner, Tracker->TopMenu, TRUE, Flags, 0);
        Previous = Tracker->CurrentMenu = Tracker->TopMenu;
    }
    else
    {
        Previous = NULL;
    }
    if (!W32kDoNextMenu(Tracker, VK_RIGHT, Flags))
        W32kMoveSelection(Tracker->Owner, Tracker->TopMenu, W32K_ITEM_NEXT);
    if ((Previous != NULL || (Tracker->TrackFlags & W32K_TF_SUSPENDPOPUP)) && !W32kSuspendPopup(Tracker, Message))
        Tracker->CurrentMenu = W32kShowSubPopup(Tracker->Owner, Tracker->TopMenu, TRUE, Flags);
}

/* The menu under the point: the open submenus first, then the window of each menu without WM_NCHITTEST */
static
HMENU
W32kMenuFromPoint(
    _In_opt_ HMENU Handle,
    _In_ POINT Point,
    _In_ ULONG Depth)
{
    PW32K_WINDOW Window;
    PW32K_MENU Menu;
    PW32K_MENU_ITEM Item;
    HMENU Result = NULL;
    LRESULT Hit;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kUsedMenu(Handle);
    if (Menu == NULL)
        return NULL;
    if (W32kMenuItemValid(Menu, Menu->FocusedItem) && Depth < W32K_MAX_MENU_DEPTH)
    {
        Item = &Menu->Items[Menu->FocusedItem];
        if ((Item->Type & MF_POPUP) && (Item->State & MF_MOUSESELECT))
            Result = W32kMenuFromPoint(Item->SubMenu, Point, Depth + 1);
    }
    if (Result != NULL)
        return Result;

    Menu = W32kUsedMenu(Handle);
    Window = (Menu != NULL) ? W32kValidateWindow(Menu->Window) : NULL;
    if (Window == NULL)
        return NULL;
    Hit = W32kDefNcHitTest(Window, Point);
    if (Menu->Flags & MF_POPUP)
    {
        if (Hit != HTNOWHERE && Hit != HTERROR)
            Result = Handle;
    }
    else if (Hit == HTSYSMENU)
    {
        Result = W32kWindowSystemMenu(Window);
    }
    else if (Hit == HTMENU)
    {
        Result = W32kWindowMenuHandle(Window);
    }
    return Result;
}

static
BOOLEAN
W32kMenuTextHasMnemonic(
    _In_ PCWSTR Text,
    _In_ WCHAR Key,
    _In_ BOOLEAN Cjk)
{
    PCWSTR Mark = Text;
    PCWSTR Found;

    for (;;)
    {
        Found = wcschr(Mark, L'&');
        if (Found == NULL && Cjk)
            Found = wcschr(Mark, L'\036');
        if (Found == NULL)
            return FALSE;
        /* "&&" is a literal ampersand */
        if (Found[1] != L'&')
            return Found[1] != UNICODE_NULL && RtlUpcaseUnicodeChar(Found[1]) == RtlUpcaseUnicodeChar(Key);
        Mark = Found + 2;
    }
}

/* The item of a mnemonic key: its position, (UINT)-1 for none, (UINT)-2 to close the menu */
static
UINT
W32kFindItemByKey(
    _In_opt_ HWND OwnerHandle,
    _In_opt_ HMENU Handle,
    _In_ WCHAR Key,
    _In_ BOOLEAN ForceMenuChar)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Owner;
    PW32K_MENU Menu;
    LRESULT MenuChar;
    BOOLEAN Cjk;
    USHORT MenuFlags;
    UINT Index;

    ASSERT(W32kIsUserLockedExclusive());

    Owner = W32kValidateWindow(OwnerHandle);
    if (W32kUsedMenu(Handle) == NULL)
        Handle = (Owner != NULL) ? W32kGetSubMenu(W32kWindowSystemMenu(Owner), 0) : NULL;
    Menu = W32kUsedMenu(Handle);
    if (Menu == NULL)
        return (UINT)-1;

    if (!ForceMenuChar)
    {
        Cjk = W32kGetSystemMetric(SM_DBCSENABLED) != 0;
        for (Index = 0; Index < Menu->ItemCount; Index++)
        {
            if (Menu->Items[Index].Text != NULL && W32kMenuTextHasMnemonic(Menu->Items[Index].Text, Key, Cjk))
                return Index;
        }
    }

    MenuFlags = Menu->Flags;
    Owner = W32kValidateWindow(OwnerHandle);
    if (Owner == NULL)
        return (UINT)-1;
    W32kThreadLock(Owner, &Lock);
    MenuChar = W32kSendMessage(Owner, WM_MENUCHAR, MAKEWPARAM(Key, MenuFlags), (LPARAM)Handle, FALSE);
    W32kThreadUnlock(&Lock);
    if (HIWORD(MenuChar) == MNC_EXECUTE)
        return LOWORD(MenuChar);
    if (HIWORD(MenuChar) == MNC_CLOSE)
        return (UINT)-2;
    return (UINT)-1;
}

static
VOID
W32kRemoveLoopMessage(
    _In_ PW32K_THREAD W32Thread,
    _In_ UINT Message,
    _Out_opt_ PMSG Removed)
{
    MSG Discard;

    if (W32kGetLoopMessage(W32Thread, Message, Message, PM_REMOVE, FALSE, &Discard) > 0 && Removed != NULL)
        *Removed = Discard;
}

static
VOID
W32kSendMenuHelp(
    _In_opt_ HWND OwnerHandle,
    _In_opt_ HMENU Handle,
    _In_ const MSG *Message,
    _In_ HMENU CurrentMenu)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Owner;
    PW32K_MENU Menu;
    HELPINFO Help;

    RtlZeroMemory(&Help, sizeof(Help));
    Help.cbSize = sizeof(Help);
    Help.iContextType = HELPINFO_MENUITEM;
    Menu = W32kUsedMenu(CurrentMenu);
    if (Menu != NULL)
    {
        Help.iCtrlId = W32kMenuItemValid(Menu, Menu->FocusedItem) ? (INT)Menu->Items[Menu->FocusedItem].Id : 0;
        Help.dwContextId = Menu->HelpId;
    }
    Help.hItemHandle = Handle;
    Help.MousePos = Message->pt;
    Owner = W32kValidateWindow(OwnerHandle);
    if (Owner == NULL)
        return;
    W32kThreadLock(Owner, &Lock);
    W32kSendMessage(Owner, WM_HELP, 0, (LPARAM)&Help, TRUE);
    W32kThreadUnlock(&Lock);
}

/* EndMenu, the end of the owner or of the open menu: what waits in the queue then is for the program */
static
BOOLEAN
W32kIsMenuTrackingOver(
    _In_ PVOID Context)
{
    PW32K_MENU_TRACKER Tracker = Context;
    PW32K_MENU_STATE State = W32kCurrentMenuState();
    PW32K_MENU Menu;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(State != NULL);

    if (State->Exit || Tracker->Ended || W32kValidateWindow(Tracker->Owner) == NULL)
        return TRUE;
    Menu = W32kUsedMenu(Tracker->CurrentMenu);
    if (Menu == NULL)
        return TRUE;
    /* The popup window of a menu goes with it, even when an item still uses the menu */
    return (Menu->Header.Flags & W32K_USER_OBJECT_DESTROYED) && (Menu->Flags & MF_POPUP) &&
           W32kValidateWindow(Menu->Window) == NULL;
}

/* Takes the menus off the screen and tells the owner */
static
VOID
W32kFinishTracking(
    _Inout_ PW32K_MENU_TRACKER Tracker)
{
    W32K_THREAD_LOCK MenuLock;
    PW32K_WINDOW Owner;
    PW32K_MENU Menu;
    BOOLEAN System;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Tracker->DismissWindow != NULL)
        W32kKillSystemTimer(Tracker->DismissWindow, W32K_SYSTEM_TIMER_MENU_DISMISS);
    Tracker->DismissWindow = NULL;
    W32kHideSubPopups(Tracker->Owner, Tracker->TopMenu, FALSE, Tracker->Flags, 0);
    Menu = W32kUsedMenu(Tracker->TopMenu);
    if (!Tracker->Popup && Menu != NULL && Menu->FocusedItem != W32K_NO_SELECTED_ITEM)
        W32kNotifyMenuEvent(EVENT_OBJECT_FOCUS, Tracker->Owner, W32kWindowMenuObject(Tracker->TopMenu), CHILDID_SELF);
    W32kSetMenuCapture(NULL);

    /* A click on the close box of a window with an open menu can destroy the menu in the loop */
    Menu = W32kUsedMenu(Tracker->TopMenu);
    Owner = W32kValidateWindow(Tracker->Owner);
    if (Menu == NULL || Owner == NULL)
        return;
    W32kThreadLock(Menu, &MenuLock);
    if (!W32kMenuGone(Menu) && (Menu->Flags & MF_POPUP))
    {
        System = (Menu->Flags & MF_SYSMENU) != 0;
        W32kDestroyPopupMenuWindow(Menu);
        if (!(Tracker->Flags & TPM_NONOTIFY))
        {
            W32kSendMenuNotify(Tracker->Owner, WM_UNINITMENUPOPUP, (WPARAM)Tracker->TopMenu,
                               MAKELPARAM(0, System ? MF_SYSMENU : 0));
        }
    }
    W32kSelectMenuItem(Tracker->Owner, Tracker->TopMenu, W32K_NO_SELECTED_ITEM, FALSE, NULL);
    W32kSendMenuNotify(Tracker->Owner, WM_MENUSELECT, MAKEWPARAM(0, 0xFFFF), 0);
    W32kThreadUnlock(&MenuLock);
}

/* The menu loop: TPM_RETURNCMD makes it return the identifier of the chosen item, 0 for none */
static
INT
W32kTrackMenu(
    _In_ HMENU Handle,
    _In_ UINT Flags,
    _In_ INT X,
    _In_ INT Y,
    _In_ HWND OwnerHandle,
    _In_ BOOLEAN Popup,
    _In_ BOOLEAN EndMenu,
    _Out_ PBOOLEAN Ended)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_MENU_STATE State = W32kThreadMenuState(W32Thread);
    W32K_MENU_TRACKER Tracker;
    struct _W32K_MENU_TRACKER *Outer;
    BOOLEAN EnterIdleSent = FALSE;
    BOOLEAN Close = FALSE;
    BOOLEAN Remove;
    HMENU PointMenu = Handle;
    PW32K_MENU Menu;
    INT Executed = -1;
    INT Result = 0;
    UINT Position;
    MSG Message;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(State != NULL);

    *Ended = FALSE;
    Tracker.TrackFlags = 0;
    Tracker.Flags = Flags;
    Tracker.ObjectId = Popup ? OBJID_WINDOW : W32kWindowMenuObject(Handle);
    Tracker.Popup = Popup;
    Tracker.Ended = FALSE;
    Tracker.CurrentMenu = Handle;
    Tracker.TopMenu = Handle;
    Tracker.Owner = OwnerHandle;
    Tracker.Point.x = X;
    Tracker.Point.y = Y;
    Tracker.DismissWindow = NULL;
    W32kGetCursorPosition(&Tracker.MousePoint);
    State->ByMouse = (Flags & W32K_TPM_BUTTONDOWN) != 0;

    if (W32kUsedMenu(Handle) == NULL)
    {
        W32kSetLastError(ERROR_INVALID_MENU_HANDLE);
        return FALSE;
    }
    Outer = State->Tracker;
    State->Tracker = &Tracker;
    if (Flags & W32K_TPM_BUTTONDOWN)
    {
        /* Whether the click starts the tracking */
        Remove = W32kMenuButtonDown(&Tracker, WM_LBUTTONDOWN, Handle, Flags);
        State->Exit |= !Remove;
    }
    if (EndMenu)
        State->Exit = TRUE;

    Menu = W32kUsedMenu(Handle);
    if (!Tracker.Ended)
    {
        W32kSetMenuCapture(Tracker.Owner);
        if (Popup && (Menu == NULL || Menu->ItemCount == 0))
        {
            State->Tracker = Outer;
            return FALSE;
        }
    }

    while (!State->Exit && !Tracker.Ended)
    {
        if (W32kIsMenuTrackingOver(&Tracker))
            break;

        /* The message stays in the queue until it is clear that the menu goes on */
        for (;;)
        {
            Result = W32kGetLoopMessage(W32Thread, 0, 0, PM_NOREMOVE, FALSE, &Message);
            if (Result == 0)
            {
                if (!EnterIdleSent)
                {
                    Menu = W32kUsedMenu(Tracker.CurrentMenu);
                    EnterIdleSent = TRUE;
                    W32kSendMenuNotify(Tracker.Owner, WM_ENTERIDLE, MSGF_MENU,
                                       (LPARAM)((Menu != NULL && (Menu->Flags & MF_POPUP)) ? Menu->Window : NULL));
                    if (W32kIsMenuTrackingOver(&Tracker))
                        break;
                    continue;
                }
                Result = W32kPeekLoopMessage(W32Thread, W32kIsMenuTrackingOver, &Tracker, &Message);
            }
            if (Result <= 0)
                break;
            if (!W32kCallMsgFilter(&Message, MSGF_MENU))
                break;
            W32kRemoveLoopMessage(W32Thread, Message.message, NULL);
        }
        if (Result <= 0)
        {
            State->Exit = TRUE;
            break;
        }

        if (Message.message == WM_CANCELMODE)
        {
            State->Exit = TRUE;
            W32kRemoveLoopMessage(W32Thread, Message.message, NULL);
            break;
        }

        Menu = W32kUsedMenu(Tracker.CurrentMenu);
        if (Menu == NULL)
            break;
        Tracker.Point = Message.pt;
        if (Message.hwnd == Menu->Window || Message.message != WM_TIMER)
            EnterIdleSent = FALSE;

        Remove = FALSE;
        if (Message.message >= WM_MOUSEFIRST && Message.message <= WM_MOUSELAST)
        {
            /* The coordinates of lParam, in screen coordinates while the menu has the capture, also serve synthetic messages */
            Tracker.Point.x = (SHORT)LOWORD(Message.lParam);
            Tracker.Point.y = (SHORT)HIWORD(Message.lParam);
            PointMenu = W32kMenuFromPoint(Tracker.TopMenu, Tracker.Point, 0);
            State->ByMouse = TRUE;

            switch (Message.message)
            {
                /* The owner gets the buttons that the menu does not use, in screen coordinates */
                case WM_MBUTTONDOWN:
                case WM_MBUTTONUP:
                case WM_MBUTTONDBLCLK:
                case WM_XBUTTONDOWN:
                case WM_XBUTTONUP:
                case WM_XBUTTONDBLCLK:
                    W32kRemoveLoopMessage(W32Thread, Message.message, &Message);
                    W32kDispatchMessageLocked(&Message);
                    continue;

                case WM_RBUTTONDBLCLK:
                case WM_RBUTTONDOWN:
                case WM_LBUTTONDBLCLK:
                case WM_LBUTTONDOWN:
                    if ((Message.message == WM_RBUTTONDOWN || Message.message == WM_RBUTTONDBLCLK) &&
                        !(Flags & TPM_RIGHTBUTTON) && PointMenu != NULL)
                    {
                        break;
                    }
                    Menu = W32kUsedMenu(PointMenu);
                    if (Message.message == WM_LBUTTONDBLCLK && Menu != NULL && W32K_IS_SYSTEM_MENU(Menu))
                    {
                        Close = W32kIsCloseAllowed(Menu);
                        Remove = TRUE;
                        State->Exit = TRUE;
                        break;
                    }
                    Tracker.TrackFlags &= ~W32K_TF_IGNOREBTN_UP;
                    /* The second press of a double click on an item does nothing, and neither does its release */
                    if (Message.message == WM_LBUTTONDBLCLK && Menu != NULL)
                    {
                        Tracker.TrackFlags |= W32K_TF_IGNOREBTN_UP;
                        Remove = TRUE;
                        break;
                    }
                    /* A click outside the menus ends the tracking */
                    Remove = W32kMenuButtonDown(&Tracker, Message.message, PointMenu, Flags);
                    State->Exit |= !Remove;
                    break;

                case WM_RBUTTONUP:
                case WM_LBUTTONUP:
                    if (Message.message == WM_RBUTTONUP && !(Flags & TPM_RIGHTBUTTON))
                    {
                        W32kRemoveLoopMessage(W32Thread, Message.message, &Message);
                        W32kDispatchMessageLocked(&Message);
                        continue;
                    }
                    if (Tracker.TrackFlags & W32K_TF_IGNOREBTN_UP)
                    {
                        Tracker.TrackFlags &= ~W32K_TF_IGNOREBTN_UP;
                        Remove = TRUE;
                        break;
                    }
                    if (PointMenu != NULL)
                    {
                        /* An item identifier, or 0 when the job is done, ends the loop */
                        Executed = W32kMenuButtonUp(&Tracker, PointMenu, Flags);
                        Remove = Executed != -1;
                        State->Exit |= Remove;
                    }
                    else
                    {
                        /* A release outside the menus keeps a TrackPopupMenu loop going */
                        State->Exit |= !Popup;
                    }
                    break;

                case WM_MOUSEMOVE:
                    /* A window change under a pointer that stands still selects nothing */
                    if (Tracker.Point.x == Tracker.MousePoint.x && Tracker.Point.y == Tracker.MousePoint.y)
                        break;
                    Tracker.MousePoint = Tracker.Point;
                    if (PointMenu != NULL && !W32kMenuMouseMove(&Tracker, PointMenu, Flags))
                        State->Exit = TRUE;
                    W32kUpdateMenuAutoDismiss(&Tracker, PointMenu != NULL);
                    break;
            }
        }
        else if (Message.message >= WM_KEYFIRST && Message.message <= WM_KEYLAST)
        {
            Remove = TRUE;
            State->ByMouse = FALSE;
            switch (Message.message)
            {
                case WM_KEYDOWN:
                case WM_SYSKEYDOWN:
                    switch (Message.wParam)
                    {
                        case VK_MENU:
                        case VK_F10:
                            State->Exit = TRUE;
                            break;

                        case VK_HOME:
                        case VK_END:
                            W32kSelectMenuItem(Tracker.Owner, Tracker.CurrentMenu, W32K_NO_SELECTED_ITEM, FALSE, NULL);
                            W32kMoveSelection(Tracker.Owner, Tracker.CurrentMenu,
                                              (Message.wParam == VK_HOME) ? W32K_ITEM_NEXT : W32K_ITEM_PREV);
                            break;

                        case VK_UP:
                        case VK_DOWN:
                            /* On the menu bar the popup drops down, in a popup the selection moves */
                            Menu = W32kUsedMenu(Tracker.CurrentMenu);
                            if (Menu != NULL && !(Menu->Flags & MF_POPUP))
                                Tracker.CurrentMenu = W32kShowSubPopup(Tracker.Owner, Tracker.TopMenu, TRUE, Flags);
                            else
                                W32kMoveSelection(Tracker.Owner, Tracker.CurrentMenu,
                                                  (Message.wParam == VK_UP) ? W32K_ITEM_PREV : W32K_ITEM_NEXT);
                            break;

                        case VK_LEFT:
                            W32kMenuKeyLeft(&Tracker, Flags, Message.message);
                            break;

                        case VK_RIGHT:
                            W32kMenuKeyRight(&Tracker, Flags, Message.message);
                            break;

                        case VK_ESCAPE:
                            State->Exit |= W32kMenuKeyEscape(&Tracker, Flags);
                            break;

                        case VK_F1:
                            W32kSendMenuHelp(OwnerHandle, PointMenu, &Message, Tracker.CurrentMenu);
                            break;

                        default:
                            W32kTranslateKeyMessage(&Message);
                            break;
                    }
                    break;

                case WM_CHAR:
                case WM_SYSCHAR:
                    if (Message.wParam == L'\r' || Message.wParam == L' ')
                    {
                        Executed = W32kExecFocusedItem(&Tracker, Tracker.CurrentMenu, Flags);
                        State->Exit |= Executed != -2;
                        break;
                    }
                    /* Control characters select nothing */
                    if (Message.wParam < 32)
                        break;
                    Position = W32kFindItemByKey(Tracker.Owner, Tracker.CurrentMenu, LOWORD(Message.wParam), FALSE);
                    if (Position == (UINT)-2)
                    {
                        State->Exit = TRUE;
                    }
                    else if (Position != (UINT)-1)
                    {
                        W32kSelectMenuItem(Tracker.Owner, Tracker.CurrentMenu, Position, TRUE, NULL);
                        Executed = W32kExecFocusedItem(&Tracker, Tracker.CurrentMenu, Flags);
                        State->Exit |= Executed != -2;
                    }
                    break;
            }
        }
        else if (Message.message == WM_SYSTIMER && Message.wParam == W32K_SYSTEM_TIMER_MENU_DISMISS &&
                 Message.hwnd == Tracker.DismissWindow && Tracker.DismissWindow != NULL)
        {
            W32kRemoveLoopMessage(W32Thread, Message.message, NULL);
            State->Exit = TRUE;
            break;
        }
        else
        {
            W32kRemoveLoopMessage(W32Thread, Message.message, &Message);
            W32kDispatchMessageLocked(&Message);
            continue;
        }

        if (!State->Exit)
            Remove = TRUE;
        /* The message leaves the queue at last */
        if (Remove && !(Tracker.TrackFlags & W32K_TF_SKIPREMOVE))
            W32kRemoveLoopMessage(W32Thread, Message.message, NULL);
        else
            Tracker.TrackFlags &= ~W32K_TF_SKIPREMOVE;
    }

    ASSERT(State->Tracker == &Tracker);
    State->Tracker = Outer;
    if (!Tracker.Ended)
    {
        W32kFinishTracking(&Tracker);
    }
    else
    {
        /* What the loop opened after the menu had ended */
        W32kHideSubPopups(Tracker.Owner, Tracker.TopMenu, FALSE, Flags, 0);
        *Ended = TRUE;
    }

    if (Close)
        W32kPostMenuNotify(Tracker.Owner, WM_SYSCOMMAND, SC_CLOSE, 0);

    W32kSetLastError(ERROR_SUCCESS);
    /* Only TrackPopupMenuEx uses the result */
    if (!(Flags & TPM_RETURNCMD))
        return TRUE;
    if (Executed == -1 || Executed == -2)
        Executed = 0;
    return Executed;
}

static
BOOLEAN
W32kInitTracking(
    _In_ HWND OwnerHandle,
    _In_ HMENU Handle,
    _In_ BOOLEAN Popup,
    _In_ UINT Flags)
{
    PW32K_MENU_STATE State = W32kCurrentMenuState();
    PW32K_WINDOW Owner;
    PW32K_MENU Menu;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(State != NULL);

    W32kShowCaretLocked(NULL, FALSE);
    Menu = W32kUsedMenu(Handle);
    if (Menu == NULL)
        return FALSE;

    /* The menu bar of the window is drawn in it, whatever window SetMenu named */
    if (!Popup)
        Menu->Window = OwnerHandle;
    if (State->TopPopup == NULL)
    {
        Owner = W32kValidateWindow(OwnerHandle);
        State->TopPopup = Menu->Window;
        State->TopPopupMenu = Handle;
        State->Popup = Popup;
        State->SystemMenu = Menu->SysMenuOwner != NULL || (Owner != NULL && Owner->SystemMenu == Handle);
    }
    State->Exit = FALSE;
    Menu->KeyboardCues = !W32kLastInputWasMouse();

    if (!(Flags & TPM_NONOTIFY))
        W32kSendMenuNotify(OwnerHandle, WM_ENTERMENULOOP, Popup && !(Flags & TPM_SYSTEM_MENU), 0);
    W32kSetMenuCapture(OwnerHandle);
    W32kSendMenuNotify(OwnerHandle, WM_SETCURSOR, (WPARAM)OwnerHandle, HTCAPTION);
    /* A menu bar the application rebuilds in WM_INITMENU is measured again when it is shown */
    if (!(Flags & TPM_NONOTIFY))
        W32kSendMenuNotify(OwnerHandle, WM_INITMENU, (WPARAM)Handle, 0);
    W32kNotifyMenuEvent(EVENT_SYSTEM_MENUSTART, OwnerHandle, Popup ? OBJID_WINDOW : W32kWindowMenuObject(Handle),
                        CHILDID_SELF);
    return TRUE;
}

static
VOID
W32kExitTracking(
    _In_ HWND OwnerHandle,
    _In_ LONG ObjectId,
    _In_ BOOLEAN Popup)
{
    PW32K_MENU_STATE State;

    ASSERT(W32kIsUserLockedExclusive());

    W32kNotifyMenuEvent(EVENT_SYSTEM_MENUEND, OwnerHandle, ObjectId, CHILDID_SELF);
    W32kSetMenuCapture(NULL);
    W32kSendMenuNotify(OwnerHandle, WM_EXITMENULOOP, Popup, 0);
    W32kShowCaretLocked(NULL, TRUE);
    State = W32kCurrentMenuState();
    ASSERT(State != NULL);
    State->TopPopup = NULL;
    State->TopPopupMenu = NULL;
    State->Popup = FALSE;
    State->SystemMenu = FALSE;
}

VOID
W32kTrackMouseMenuBar(
    _In_ PW32K_WINDOW Window,
    _In_ INT HitTest,
    _In_ INT X,
    _In_ INT Y)
{
    UINT Flags = W32K_TPM_BUTTONDOWN | TPM_LEFTALIGN | TPM_LEFTBUTTON;
    HWND Handle = W32kWindowHandle(Window);
    BOOLEAN Ended = FALSE;
    PW32K_MENU Bar;
    HMENU Menu;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (W32kCurrentMenuState() == NULL)
        return;
    Menu = (HitTest == HTSYSMENU) ? W32kWindowSystemMenu(Window) : W32kWindowMenuHandle(Window);
    Window = W32kValidateWindow(Handle);
    if (Window == NULL || W32kUsedMenu(Menu) == NULL)
        return;
    if (Window->ExStyle & WS_EX_LAYOUTRTL)
        Flags |= TPM_LAYOUTRTL;

    W32kInitTracking(Handle, Menu, FALSE, Flags);
    /* The window menu is read again: WM_INITMENU may have changed it */
    Window = W32kValidateWindow(Handle);
    Menu = NULL;
    if (Window != NULL)
        Menu = (HitTest == HTSYSMENU) ? W32kWindowSystemMenu(Window) : W32kWindowMenuHandle(Window);
    Bar = W32kUsedMenu(Menu);
    if (Bar != NULL)
    {
        /* The click has to find an item in a menu bar that WM_INITMENU rebuilt */
        if (!W32kMenuGone(Bar))
            W32kUpdateInvalidMenuBarLayout(Bar);
        W32kTrackMenu(Menu, Flags, X, Y, Handle, FALSE, FALSE, &Ended);
    }
    if (!Ended)
        W32kExitTracking(Handle, (HitTest == HTSYSMENU) ? OBJID_SYSMENU : OBJID_MENU, FALSE);
}

VOID
W32kTrackKeyboardMenuBar(
    _In_ PW32K_WINDOW Window,
    _In_ WPARAM WParam,
    _In_ WCHAR Character)
{
    UINT Flags = TPM_LEFTALIGN | TPM_LEFTBUTTON;
    UINT Item = W32K_NO_SELECTED_ITEM;
    BOOLEAN EndMenu = FALSE;
    BOOLEAN Ended;
    HMENU Menu;
    HWND Handle;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (W32kCurrentMenuState() == NULL)
        return;
    /* The first ancestor that can have a menu */
    while (W32kIsMenuDisallowed(Window))
    {
        Window = Window->Parent;
        if (Window == NULL || (Window->Flags & W32K_WINDOW_DESKTOP))
            return;
    }
    Handle = W32kWindowHandle(Window);

    /* The system menu, when there is no menu bar, the window is minimized or the key is the space bar */
    Menu = W32kWindowMenuHandle(Window);
    if (Menu == NULL || (Window->Style & WS_MINIMIZE) || Character == L' ')
    {
        if (!(Window->Style & WS_SYSMENU))
            return;
        Menu = W32kWindowSystemMenu(Window);
        Item = 0;
        WParam |= HTSYSMENU;
        Window = W32kValidateWindow(Handle);
        if (Window == NULL)
            return;
    }
    if (Window->ExStyle & WS_EX_LAYOUTRTL)
        Flags |= TPM_LAYOUTRTL;
    if (W32kUsedMenu(Menu) == NULL)
        return;

    W32kInitTracking(Handle, Menu, FALSE, Flags);
    /* The window menu is read again: WM_INITMENU may have changed it */
    Window = W32kValidateWindow(Handle);
    Menu = NULL;
    if (Window != NULL)
        Menu = (WParam & HTSYSMENU) ? W32kWindowSystemMenu(Window) : W32kWindowMenuHandle(Window);
    if (W32kUsedMenu(Menu) == NULL)
    {
        W32kExitTracking(Handle, (WParam & HTSYSMENU) ? OBJID_SYSMENU : OBJID_MENU, FALSE);
        return;
    }

    if (Character != UNICODE_NULL && Character != L' ')
    {
        Item = W32kFindItemByKey(Handle, Menu, Character, (WParam & HTSYSMENU) != 0);
        if (Item >= (UINT)-2)
            EndMenu = TRUE;
    }
    if (!EndMenu)
    {
        W32kSelectMenuItem(Handle, Menu, Item, TRUE, NULL);
        if (!(WParam & HTSYSMENU) || Character == L' ')
        {
            if (Item == W32K_NO_SELECTED_ITEM)
                W32kMoveSelection(Handle, Menu, W32K_ITEM_NEXT);
            else
                W32kPostMenuNotify(Handle, WM_KEYDOWN, VK_RETURN, 0);
        }
    }
    W32kTrackMenu(Menu, Flags, 0, 0, Handle, FALSE, EndMenu, &Ended);
    if (!Ended)
        W32kExitTracking(Handle, (WParam & HTSYSMENU) ? OBJID_SYSMENU : OBJID_MENU, FALSE);
}

INT
W32kTrackPopupMenu(
    _In_ HMENU Handle,
    _In_ UINT Flags,
    _In_ INT X,
    _In_ INT Y,
    _In_ HWND OwnerHandle,
    _In_opt_ const RECT *Exclude)
{
    W32K_THREAD_LOCK MenuLock;
    PW32K_WINDOW Owner;
    PW32K_MENU Menu;
    BOOLEAN Ended = FALSE;
    BOOLEAN Tracked;
    BOOLEAN System;
    INT Result = FALSE;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kValidateMenu(Handle);
    if (Menu == NULL)
    {
        W32kSetLastError(ERROR_INVALID_MENU_HANDLE);
        return FALSE;
    }
    if (W32kValidateWindow(Menu->Window) != NULL)
    {
        W32kSetLastError(ERROR_POPUP_ALREADY_ACTIVE);
        return FALSE;
    }
    Owner = W32kValidateWindow(OwnerHandle);
    if (Owner == NULL || Owner->Thread != W32kGetCurrentThread())
    {
        W32kSetLastError(Owner == NULL ? ERROR_INVALID_WINDOW_HANDLE : ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (W32kCurrentMenuState() == NULL || !W32kInitPopup(OwnerHandle, Handle, Flags))
        return FALSE;

    W32kThreadLock(Menu, &MenuLock);
    OwnerHandle = Menu->OwnerWindow;
    /* The loop of the system menu names no popup menu */
    Tracked = !(Flags & TPM_SYSTEM_MENU);
    W32kInitTracking(OwnerHandle, Handle, TRUE, Flags);
    if (!(Flags & TPM_NONOTIFY))
        W32kSendMenuNotify(OwnerHandle, WM_INITMENUPOPUP, (WPARAM)Handle, MAKELPARAM(0, (Menu->Flags & MF_SYSMENU) != 0));
    Owner = W32kValidateWindow(OwnerHandle);
    if (!W32kMenuGone(Menu) && (Menu->Flags & MF_SYSMENU) && Owner != NULL)
        W32kInitSysMenuPopup(Handle, Owner->Style, (Owner->Class != NULL) ? Owner->Class->Style : 0);
    if (!W32kMenuGone(Menu) && W32kShowPopup(OwnerHandle, Handle, 0, Flags, X, Y, 0, 0, Exclude))
        Result = W32kTrackMenu(Handle, Flags, 0, 0, OwnerHandle, TRUE, FALSE, &Ended);
    if (!Ended)
        W32kExitTracking(OwnerHandle, OBJID_WINDOW, Tracked);

    if (Menu->Window != NULL)
    {
        System = (Menu->Flags & MF_SYSMENU) != 0;
        W32kDestroyPopupMenuWindow(Menu);
        if (!(Flags & TPM_NONOTIFY))
            W32kSendMenuNotify(OwnerHandle, WM_UNINITMENUPOPUP, (WPARAM)Handle, MAKELPARAM(0, System ? MF_SYSMENU : 0));
    }
    W32kThreadUnlock(&MenuLock);
    W32kSetLastError(ERROR_SUCCESS);
    return Result;
}

static
BOOLEAN
W32kEndMenuLocked(
    _Inout_ PW32K_MENU_STATE State)
{
    ASSERT(W32kIsUserLockedExclusive());

    /* The loop runs below the caller, in this thread, and looks at this before it waits again */
    if (State->TopPopup != NULL)
        State->Exit = TRUE;
    return State->Exit;
}

VOID
W32kEndMenuForWindow(
    _In_ PW32K_WINDOW Window)
{
    PW32K_MENU_STATE State = W32kCurrentMenuState();
    HWND Handle = W32kWindowHandle(Window);
    PW32K_MENU_TRACKER Tracker;
    PW32K_MENU Menu;

    ASSERT(W32kIsUserLockedExclusive());

    if (State == NULL || State->TopPopupMenu == NULL)
        return;
    Menu = W32kUsedMenu(State->TopPopupMenu);
    if (Menu == NULL || (Handle != Menu->Window && Handle != Menu->OwnerWindow))
        return;
    Tracker = State->Tracker;
    W32kEndMenuLocked(State);
    /* The menu is gone when the message returns; the loop below notices later */
    if (Tracker == NULL || Tracker->Ended)
        return;
    Tracker->Ended = TRUE;
    W32kFinishTracking(Tracker);
    W32kExitTracking(Tracker->Owner, Tracker->ObjectId, Tracker->Popup && !(Tracker->Flags & TPM_SYSTEM_MENU));
}

VOID
W32kEndMenuIfActive(
    _In_ HWND Handle)
{
    PW32K_MENU_STATE State = W32kCurrentMenuState();

    ASSERT(W32kIsUserLockedExclusive());

    if (State != NULL && State->TopPopup != NULL && State->TopPopup == Handle)
        W32kEndMenuLocked(State);
}

HMENU
W32kActiveMenu(VOID)
{
    PW32K_MENU_STATE State = W32kCurrentMenuState();

    ASSERT(W32kIsUserLocked());
    return (State != NULL) ? State->TopPopupMenu : NULL;
}

static
VOID
W32kRedrawMenuItem(
    _Inout_ PW32K_MENU Menu,
    _In_ UINT Index)
{
    W32K_THREAD_LOCK MenuLock;
    W32K_THREAD_LOCK WindowLock, OwnerLock;
    PW32K_WINDOW Window, Owner;
    BOOLEAN MenuBar;
    HDC Dc;

    ASSERT(W32kIsUserLockedExclusive());

    Window = W32kValidateWindow(Menu->Window);
    if (Window == NULL || Menu->Height == 0 || !W32kMenuItemValid(Menu, Index))
        return;
    MenuBar = !(Menu->Flags & MF_POPUP);
    Dc = W32kGetDcEx(Window, NULL, MenuBar ? (DCX_CACHE | DCX_WINDOW) : W32K_DCX_USESTYLE);
    if (Dc == NULL)
        return;
    W32kThreadLock(Menu, &MenuLock);
    W32kThreadLock(Window, &WindowLock);
    Owner = W32kValidateWindow(MenuBar ? Menu->Window : Menu->OwnerWindow);
    if (Owner != NULL)
        W32kThreadLock(Owner, &OwnerLock);
    W32kKSelectFont(Dc, W32kGetMenuFont(FALSE));
    W32kDrawMenuItem(Window, Menu, Owner, Dc, Index, MenuBar, ODA_SELECT);
    W32kReleaseDc(Dc, FALSE);
    if (Owner != NULL)
        W32kThreadUnlock(&OwnerLock);
    W32kThreadUnlock(&WindowLock);
    W32kThreadUnlock(&MenuLock);
}

static
NTSTATUS
W32kCaptureMenuItemInfo(
    _In_ const MENUITEMINFOW *UserInfo,
    _Out_ MENUITEMINFOW *Info)
{
    _SEH2_TRY
    {
        ProbeForRead(UserInfo, sizeof(*UserInfo), sizeof(ULONG));
        RtlCopyMemory(Info, UserInfo, sizeof(*Info));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kCaptureMenuString(
    _In_opt_ PCWSTR Source,
    _In_opt_ PUNICODE_STRING UserString,
    _Outptr_result_maybenull_ PWSTR *Text)
{
    UNICODE_STRING String;
    ULONG Length = 0;
    PWSTR Buffer = NULL;
    NTSTATUS Status = STATUS_SUCCESS;

    *Text = NULL;
    RtlZeroMemory(&String, sizeof(String));

    _SEH2_TRY
    {
        if (UserString != NULL)
        {
            ProbeForRead(UserString, sizeof(*UserString), sizeof(ULONG));
            String = *UserString;
            Source = String.Buffer;
            Length = String.Length / sizeof(WCHAR);
            if (Source != NULL)
                ProbeForRead(Source, String.Length, sizeof(UCHAR));
        }
        else if (Source != NULL)
        {
            while (Length <= W32K_MAX_MENU_TEXT)
            {
                ProbeForRead(Source + Length, sizeof(WCHAR), sizeof(UCHAR));
                if (Source[Length] == UNICODE_NULL)
                    break;
                Length++;
            }
        }
        if (Source != NULL && Length <= W32K_MAX_MENU_TEXT)
        {
            Buffer = ExAllocatePoolWithTag(PagedPool, (Length + 1) * sizeof(WCHAR), W32K_TAG_MENU);
            if (Buffer != NULL)
            {
                RtlCopyMemory(Buffer, Source, Length * sizeof(WCHAR));
                Buffer[Length] = UNICODE_NULL;
            }
            else
            {
                Status = STATUS_NO_MEMORY;
            }
        }
        else if (Source != NULL)
        {
            Status = W32K_MENU_WIN32_ERROR(ERROR_INVALID_PARAMETER);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        if (Buffer != NULL)
            ExFreePoolWithTag(Buffer, W32K_TAG_MENU);
        return Status;
    }
    *Text = Buffer;
    return STATUS_SUCCESS;
}

static
BOOLEAN
W32kKeyDown(
    _In_ PW32K_INPUT_QUEUE Input,
    _In_ UCHAR Vk)
{
    return (W32kReadKeyState(Input, Vk) & 0x8000) != 0;
}

static
BOOLEAN
W32kAcceleratorMatches(
    _In_ PW32K_INPUT_QUEUE Input,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ BYTE Virt,
    _In_ WORD Key)
{
    INT Mask = 0;

    if (WParam != Key)
        return FALSE;
    if (W32kKeyDown(Input, VK_CONTROL))
        Mask |= FCONTROL;
    if (W32kKeyDown(Input, VK_MENU))
        Mask |= FALT;
    if (W32kKeyDown(Input, VK_SHIFT))
        Mask |= FSHIFT;

    if (Message == WM_CHAR || Message == WM_SYSCHAR)
        return !(Virt & FVIRTKEY) && (Mask & FALT) == (Virt & FALT);
    if (Virt & FVIRTKEY)
        return Mask == (Virt & (FSHIFT | FCONTROL | FALT));
    return !(LParam & 0x01000000) && (Virt & FALT) && (LParam & 0x20000000);
}

static
UINT
W32kAcceleratorCommand(
    _Inout_ PW32K_WINDOW Window,
    _In_ PW32K_INPUT_QUEUE Input,
    _In_ WORD Command)
{
    HMENU MenuHandle = (Window->Style & WS_CHILD) ? NULL : (HMENU)Window->Id;
    HMENU SystemMenu = Window->SystemMenu;
    HMENU SubMenu;
    PW32K_MENU Menu;
    UINT SystemState = ~0u;
    UINT State = ~0u;
    UINT Position;
    UINT Message = 0;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kFindMenuItem(SystemMenu, Command, MF_BYCOMMAND, NULL);
    if (Menu != NULL)
    {
        SubMenu = W32kMenuHandle(Menu);
        if (Input->Capture != NULL)
            Message = 2;
        if (Window->Style & WS_DISABLED)
        {
            Message = 3;
        }
        else
        {
            W32kSendMessage(Window, WM_INITMENU, (WPARAM)SystemMenu, 0, FALSE);
            if (!W32kWindowAlive(Window))
                return 0;
            if (SubMenu != SystemMenu)
            {
                Position = W32kFindSubMenu(&SystemMenu, SubMenu, InterlockedIncrement64(&W32kMenuWalks), 0);
                W32kSendMessage(Window, WM_INITMENUPOPUP, (WPARAM)SubMenu, MAKELPARAM(Position, TRUE), FALSE);
                if (!W32kWindowAlive(Window))
                    return 0;
            }
            SystemState = W32kGetMenuState(W32kGetSubMenu(SystemMenu, 0), Command, MF_BYCOMMAND);
        }
    }
    else
    {
        Menu = W32kFindMenuItem(MenuHandle, Command, MF_BYCOMMAND, NULL);
        if (Menu != NULL)
        {
            SubMenu = W32kMenuHandle(Menu);
            if (Input->Capture != NULL)
                Message = 2;
            if (Window->Style & WS_DISABLED)
            {
                Message = 3;
            }
            else
            {
                W32kSendMessage(Window, WM_INITMENU, (WPARAM)MenuHandle, 0, FALSE);
                if (!W32kWindowAlive(Window))
                    return 0;
                if (SubMenu != MenuHandle)
                {
                    Position = W32kFindSubMenu(&MenuHandle, SubMenu, InterlockedIncrement64(&W32kMenuWalks), 0);
                    W32kSendMessage(Window, WM_INITMENUPOPUP, (WPARAM)SubMenu, MAKELPARAM(Position, FALSE), FALSE);
                    if (!W32kWindowAlive(Window))
                        return 0;
                }
                State = W32kGetMenuState(MenuHandle, Command, MF_BYCOMMAND);
            }
        }
    }

    if (Message != 0)
        return Message;
    if (SystemState != ~0u)
        return (SystemState & (MF_DISABLED | MF_GRAYED)) ? 4 : WM_SYSCOMMAND;
    if (State == ~0u)
        return WM_COMMAND;
    if (Window->Style & WS_MINIMIZE)
        return 5;
    return (State & (MF_DISABLED | MF_GRAYED)) ? 6 : WM_COMMAND;
}

static
BOOLEAN
W32kTranslateAccelerator(
    _Inout_ PW32K_WINDOW Window,
    _In_ PW32K_INPUT_QUEUE Input,
    _In_ const MSG *Message,
    _In_ const ACCEL *Accel)
{
    UINT Action;

    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kAcceleratorMatches(Input, Message->message, Message->wParam, Message->lParam, Accel->fVirt, Accel->key))
        return FALSE;
    if (Message->message == WM_KEYUP || Message->message == WM_SYSKEYUP)
        return TRUE;

    Action = W32kAcceleratorCommand(Window, Input, Accel->cmd);
    if (!W32kWindowAlive(Window))
        return TRUE;
    if (Action == WM_COMMAND)
        W32kSendMessage(Window, WM_COMMAND, 0x10000 | Accel->cmd, 0, FALSE);
    else if (Action == WM_SYSCOMMAND)
        W32kSendMessage(Window, WM_SYSCOMMAND, Accel->cmd, 0x00010000, FALSE);
    return TRUE;
}

HMENU
NTAPI
NtUserCreateMenu(VOID)
{
    PW32K_MENU Menu;
    HMENU Handle = NULL;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Menu = W32kCreateMenu(FALSE);
    if (Menu != NULL)
        Handle = W32kMenuHandle(Menu);
    W32kLeaveUser();
    return Handle;
}

HMENU
NTAPI
NtUserCreatePopupMenu(VOID)
{
    PW32K_MENU Menu;
    HMENU Handle = NULL;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Menu = W32kCreateMenu(TRUE);
    if (Menu != NULL)
        Handle = W32kMenuHandle(Menu);
    W32kLeaveUser();
    return Handle;
}

BOOL
NTAPI
NtUserDestroyMenu(
    _In_ HMENU Handle)
{
    BOOLEAN Done;

    PAGED_CODE();

    W32kEnterUserExclusive();
    if (!W32kMayChangeMenu(Handle))
    {
        W32kLeaveUser();
        return FALSE;
    }
    Done = W32kDestroyOwnedMenu(Handle, W32kGetCurrentProcess());
    W32kLeaveUser();
    return Done;
}

BOOL
NTAPI
NtUserSetMenu(
    _In_ HWND Handle,
    _In_opt_ HMENU MenuHandle,
    _In_ ULONG_PTR Argument3)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    BOOLEAN Done;

    PAGED_CODE();
    /* FIXME: the third argument is not measured and is ignored */
    UNREFERENCED_PARAMETER(Argument3);

    W32kEnterUserExclusive();
    Window = W32kValidateWindowToChange(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    W32kThreadLock(Window, &Lock);
    Done = W32kSetWindowMenu(Window, MenuHandle);
    if (Done && W32kWindowAlive(Window))
        W32kSetWindowPos(Window, NULL, 0, 0, 0, 0,
                         SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER | SWP_FRAMECHANGED);
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();
    return Done;
}

DWORD
NTAPI
NtUserCheckMenuItem(
    _In_ HMENU Handle,
    _In_ UINT Id,
    _In_ UINT Flags)
{
    PW32K_MENU_ITEM Item;
    PW32K_MENU Menu;
    UINT Position;
    DWORD Previous;

    PAGED_CODE();

    W32kEnterUserExclusive();
    if (!W32kMayChangeMenu(Handle))
    {
        W32kLeaveUser();
        return ~0u;
    }
    Menu = W32kFindMenuItem(Handle, Id, Flags, &Position);
    if (Menu == NULL)
    {
        W32kLeaveUser();
        return ~0u;
    }
    Item = &Menu->Items[Position];
    Previous = Item->State & MF_CHECKED;
    if (Flags & MF_CHECKED)
        Item->State |= MF_CHECKED;
    else
        Item->State &= ~MF_CHECKED;
    W32kLeaveUser();
    return Previous;
}

BOOL
NTAPI
NtUserEnableMenuItem(
    _In_ HMENU Handle,
    _In_ UINT Id,
    _In_ UINT Flags)
{
    UINT Previous;

    PAGED_CODE();

    W32kEnterUserExclusive();
    if (!W32kMayChangeMenu(Handle))
    {
        W32kLeaveUser();
        return ~0u;
    }
    Previous = W32kEnableMenuItemLocked(Handle, Id, Flags);
    W32kLeaveUser();
    return Previous;
}

BOOL
NTAPI
NtUserDrawMenuBar(
    _In_ HWND Handle)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    PW32K_MENU Menu;
    BOOLEAN Done;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindowToChange(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (W32kIsMenuDisallowed(Window))
    {
        W32kLeaveUser();
        return TRUE;
    }
    Menu = W32kUsedMenu(W32kWindowMenuHandle(Window));
    if (Menu != NULL)
    {
        Menu->Height = 0;
        Menu->OwnerWindow = Handle;
    }
    W32kThreadLock(Window, &Lock);
    Done = W32kSetWindowPos(Window, NULL, 0, 0, 0, 0,
                            SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER | SWP_FRAMECHANGED);
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();
    return Done;
}

BOOL
NTAPI
NtUserGetMenuItemRect(
    _In_opt_ HWND Handle,
    _In_ HMENU MenuHandle,
    _In_ UINT ItemPosition,
    _Out_ LPRECT UserRect)
{
    PW32K_MENU Menu;
    BOOLEAN Found;
    RECT Rect;
    ULONG Dpi;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (UserRect == NULL)
        return FALSE;

    W32kEnterUserExclusive();
    Menu = W32kValidateMenu(MenuHandle);
    if (Menu != NULL)
        W32kUpdateInvalidMenuBarLayout(Menu);
    Found = W32kGetMenuItemRectLocked(Handle, MenuHandle, ItemPosition, &Rect);
    Dpi = W32kCallerVirtualDpi();
    if (Found && Dpi != 0)
        W32kDpiRectToLogical(&Rect, Dpi);
    W32kLeaveUser();
    if (!Found)
        return FALSE;

    _SEH2_TRY
    {
        ProbeForWrite(UserRect, sizeof(*UserRect), sizeof(ULONG));
        *UserRect = Rect;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}

BOOL
NTAPI
NtUserThunkedMenuInfo(
    _In_ HMENU Handle,
    _In_ LPCMENUINFO UserInfo)
{
    MENUINFO Info;
    BOOLEAN Done;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (UserInfo == NULL)
    {
        W32kSetLastError(ERROR_NOACCESS);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForRead(UserInfo, sizeof(*UserInfo), sizeof(ULONG));
        Info = *UserInfo;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }

    W32kEnterUserExclusive();
    if (!W32kMayChangeMenu(Handle))
    {
        W32kLeaveUser();
        return FALSE;
    }
    Done = W32kSetMenuInfo(Handle, &Info, InterlockedIncrement64(&W32kMenuWalks), 0);
    W32kLeaveUser();
    if (!Done)
    {
        W32kSetLastError(ERROR_INVALID_MENU_HANDLE);
        return FALSE;
    }
    /* TODO: the MNS_DRAGDROP and MNS_MODELESS styles */
    return TRUE;
}

static
UINT
W32kGetMenuItemInfoService(
    _In_ HMENU Handle,
    _In_ UINT Position,
    _In_ UINT Flags,
    _Inout_opt_ MENUITEMINFOW *UserInfo,
    _In_ BOOLEAN Ansi)
{
    MENUITEMINFOW Info;
    BOOLEAN Done;
    NTSTATUS Status;

    if (UserInfo == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Status = W32kCaptureMenuItemInfo(UserInfo, &Info);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }

    W32kEnterUserShared();
    Done = W32kGetMenuItemInfo(Handle, Position, Flags, &Info, Ansi);
    W32kLeaveUser();
    if (!Done)
        return FALSE;

    _SEH2_TRY
    {
        ProbeForWrite(UserInfo, sizeof(*UserInfo), sizeof(ULONG));
        RtlCopyMemory(UserInfo, &Info, sizeof(Info));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}

static
UINT
W32kSetMenuItemInfoService(
    _In_ HMENU Handle,
    _In_ UINT Position,
    _In_ UINT Flags,
    _In_ UINT Method,
    _In_opt_ const MENUITEMINFOW *UserInfo,
    _In_opt_ PUNICODE_STRING UserString)
{
    MENUITEMINFOW Info;
    PWSTR Text = NULL;
    BOOLEAN Done;
    NTSTATUS Status;

    if (UserInfo == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Status = W32kCaptureMenuItemInfo(UserInfo, &Info);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    if (Info.cbSize != sizeof(Info))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Info.fMask & MIIM_STRING)
    {
        Status = W32kCaptureMenuString(Info.dwTypeData, UserString, &Text);
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return FALSE;
        }
    }

    W32kEnterUserExclusive();
    if (!W32kMayChangeMenu(Handle))
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (Method == W32K_MENU_INSERT_ITEM)
        Done = W32kInsertMenuItem(Handle, Position, Flags, &Info, Text);
    else
        Done = W32kModifyMenuItem(Handle, Position, Flags, &Info, Text);
    W32kLeaveUser();
    return Done;
}

UINT
NTAPI
NtUserThunkedMenuItemInfo(
    _In_ HMENU Handle,
    _In_ UINT Position,
    _In_ UINT Flags,
    _In_ UINT Method,
    _Inout_opt_ MENUITEMINFOW *UserInfo,
    _In_opt_ PUNICODE_STRING UserString)
{
    MENUITEMINFOW Info;
    PW32K_MENU Menu;
    UINT Result;
    UINT Index;
    NTSTATUS Status;

    PAGED_CODE();

    switch (Method)
    {
    case W32K_MENU_SET_ITEM_INFO:
    case W32K_MENU_INSERT_ITEM:
        return W32kSetMenuItemInfoService(Handle, Position, Flags, Method, UserInfo, UserString);

    case W32K_MENU_GET_ITEM_INFO_A:
        return W32kGetMenuItemInfoService(Handle, Position, Flags, UserInfo, TRUE);

    case W32K_MENU_GET_ITEM_INFO_W:
        return W32kGetMenuItemInfoService(Handle, Position, Flags, UserInfo, FALSE);

    case W32K_MENU_CHECK_RADIO_ITEM:
        if (UserInfo == NULL)
        {
            W32kSetLastError(ERROR_NOACCESS);
            return FALSE;
        }
        Status = W32kCaptureMenuItemInfo(UserInfo, &Info);
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return FALSE;
        }
        W32kEnterUserExclusive();
        if (!W32kMayChangeMenu(Handle))
        {
            W32kLeaveUser();
            return TRUE;
        }
        Result = W32kCheckMenuRadioItem(Handle, Position, Info.cch, Info.fMask, Flags);
        W32kLeaveUser();
        return Result;

    case W32K_MENU_GET_DEFAULT_ITEM:
        W32kEnterUserShared();
        Result = W32kGetMenuDefaultItem(Handle, Position, Flags, 0);
        W32kLeaveUser();
        return Result;

    case W32K_MENU_GET_ITEM_ID:
        W32kEnterUserShared();
        Menu = W32kFindMenuItem(Handle, Position, Flags, &Index);
        if (Menu == NULL)
            Result = ~0u;
        else
            Result = (Menu->Items[Index].Type & MF_POPUP) ? ~0u : (UINT)Menu->Items[Index].Id;
        W32kLeaveUser();
        return Result;

    case W32K_MENU_GET_STATE:
        W32kEnterUserShared();
        Result = W32kGetMenuState(Handle, Position, Flags);
        W32kLeaveUser();
        return Result;

    case W32K_MENU_GET_SUB_MENU:
        W32kEnterUserShared();
        Result = HandleToUlong(W32kGetSubMenu(Handle, Position));
        W32kLeaveUser();
        return Result;

    default:
        /* TODO: the other Windows 11 methods of NtUserThunkedMenuItemInfo */
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
}

BOOL
NTAPI
NtUserRemoveMenu(
    _In_ HMENU Handle,
    _In_ UINT Id,
    _In_ UINT Flags)
{
    BOOLEAN Done;

    PAGED_CODE();

    W32kEnterUserExclusive();
    if (!W32kMayChangeMenu(Handle))
    {
        W32kLeaveUser();
        return FALSE;
    }
    Done = W32kRemoveMenu(Handle, Id, Flags);
    W32kLeaveUser();
    return Done;
}

BOOL
NTAPI
NtUserDeleteMenu(
    _In_ HMENU Handle,
    _In_ UINT Id,
    _In_ UINT Flags)
{
    BOOLEAN Done;

    PAGED_CODE();

    W32kEnterUserExclusive();
    if (!W32kMayChangeMenu(Handle))
    {
        W32kLeaveUser();
        return FALSE;
    }
    Done = W32kDeleteMenu(Handle, Id, Flags);
    W32kLeaveUser();
    return Done;
}

BOOL
NTAPI
NtUserSetMenuContextHelpId(
    _In_ HMENU Handle,
    _In_ DWORD HelpId)
{
    PW32K_MENU Menu;

    PAGED_CODE();

    W32kEnterUserExclusive();
    if (!W32kMayChangeMenu(Handle))
    {
        W32kLeaveUser();
        return FALSE;
    }
    Menu = W32kValidateMenu(Handle);
    if (Menu == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    Menu->HelpId = HelpId;
    W32kUpdateMenuView(Menu);
    W32kLeaveUser();
    return TRUE;
}

INT
NTAPI
NtUserMenuItemFromPoint(
    _In_opt_ HWND Handle,
    _In_ HMENU MenuHandle,
    _In_ INT X,
    _In_ INT Y)
{
    PW32K_MENU Menu;
    POINT Point;
    UINT Position;
    ULONG Dpi;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Handle);

    Point.x = X;
    Point.y = Y;
    W32kEnterUserExclusive();
    Menu = W32kValidateMenu(MenuHandle);
    if (Menu != NULL)
    {
        W32kUpdateInvalidMenuBarLayout(Menu);
        Menu = W32kValidateMenu(MenuHandle);
    }
    if (Menu == NULL)
    {
        W32kLeaveUser();
        return -1;
    }
    Dpi = W32kCallerVirtualDpi();
    if (Dpi != 0)
        W32kDpiPointToPhysical(&Point, Dpi);
    if (W32kFindItemByCoords(Menu, Point, &Position) != W32kMenuHitItem)
        Position = ~0u;
    W32kLeaveUser();
    return (INT)Position;
}

HMENU
NTAPI
NtUserGetSystemMenu(
    _In_ HWND Handle,
    _In_ BOOL Revert)
{
    PW32K_WINDOW Window;
    HMENU Result;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL || !W32kOwnsWindowMenus(Window))
    {
        W32kLeaveUser();
        return NULL;
    }
    Result = W32kGetSystemMenu(Window, Revert != FALSE);
    W32kLeaveUser();
    return Result;
}

BOOL
NTAPI
NtUserSetSystemMenu(
    _In_ HWND Handle,
    _In_ HMENU MenuHandle)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    HMENU Previous;
    HMENU Built;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL || !W32kOwnsWindowMenus(Window))
    {
        W32kLeaveUser();
        return FALSE;
    }
    W32kThreadLock(Window, &Lock);
    Previous = Window->SystemMenu;
    Window->SystemMenu = NULL;
    W32kDestroyOwnedMenu(Previous, Window->Thread->Process);
    Built = W32kBuildSystemMenu(Window, MenuHandle);
    if (!W32kWindowAlive(Window) || Window->SystemMenu != NULL)
    {
        W32kDestroyOwnedMenu(Built, W32kGetCurrentProcess());
    }
    else
    {
        Window->SystemMenu = Built;
        W32kUpdateWindowView(Window);
    }
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserSetMenuDefaultItem(
    _In_ HMENU Handle,
    _In_ UINT Id,
    _In_ UINT ByPosition)
{
    BOOLEAN Done;

    PAGED_CODE();

    W32kEnterUserExclusive();
    if (!W32kMayChangeMenu(Handle))
    {
        W32kLeaveUser();
        return FALSE;
    }
    Done = W32kSetMenuDefaultItem(Handle, Id, ByPosition);
    W32kLeaveUser();
    return Done;
}

INT
NTAPI
NtUserCopyAcceleratorTable(
    _In_ HACCEL Handle,
    _Out_writes_opt_(Count) LPACCEL UserTable,
    _In_ INT Count)
{
    PW32K_ACCELERATOR Accelerator;
    LPACCEL Table = NULL;
    INT Index;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    W32kEnterUserShared();
    Accelerator = W32kValidateUserHandle(Handle, W32kUserAccelerator);
    if (Accelerator == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_ACCEL_HANDLE);
        return 0;
    }
    if (UserTable == NULL)
    {
        Count = (INT)Accelerator->Count;
        W32kLeaveUser();
        return Count;
    }
    if (Count > (INT)Accelerator->Count)
        Count = (INT)Accelerator->Count;
    if (Count > 0)
    {
        Table = ExAllocatePoolWithTag(PagedPool, Count * sizeof(ACCEL), W32K_TAG_MENU);
        if (Table == NULL)
        {
            W32kLeaveUser();
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return 0;
        }
        for (Index = 0; Index < Count; Index++)
        {
            Table[Index].fVirt = Accelerator->Table[Index].fVirt & 0x7F;
            Table[Index].key = Accelerator->Table[Index].key;
            Table[Index].cmd = Accelerator->Table[Index].cmd;
        }
    }
    W32kLeaveUser();

    if (Table == NULL)
        return Count;
    _SEH2_TRY
    {
        ProbeForWrite(UserTable, Count * sizeof(ACCEL), sizeof(WORD));
        RtlCopyMemory(UserTable, Table, Count * sizeof(ACCEL));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ExFreePoolWithTag(Table, W32K_TAG_MENU);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return 0;
    }
    return Count;
}

HACCEL
NTAPI
NtUserCreateAcceleratorTable(
    _In_reads_(Count) LPACCEL UserTable,
    _In_ INT Count)
{
    PW32K_ACCELERATOR Accelerator;
    PW32K_PROCESS W32Process;
    LPACCEL Table;
    SIZE_T Size;
    HANDLE Handle;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (Count < 1 || Count > W32K_MAX_ACCELERATORS)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    Size = Count * sizeof(ACCEL);
    Table = ExAllocatePoolWithTag(PagedPool, Size, W32K_TAG_MENU);
    if (Table == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    _SEH2_TRY
    {
        ProbeForRead(UserTable, Size, sizeof(WORD));
        RtlCopyMemory(Table, UserTable, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Table, W32K_TAG_MENU);
        if (Status == STATUS_DATATYPE_MISALIGNMENT)
            W32kSetLastNtError(Status);
        return NULL;
    }

    W32kEnterUserExclusive();
    W32Process = W32kGetCurrentProcess();
    Accelerator = W32kCreateUserObject(W32kUserAccelerator, FIELD_OFFSET(W32K_ACCELERATOR, Table) + Size,
                                       W32Process, &Handle);
    if (Accelerator == NULL)
    {
        W32kLeaveUser();
        ExFreePoolWithTag(Table, W32K_TAG_MENU);
        return NULL;
    }
    Accelerator->Count = (ULONG)Count;
    RtlCopyMemory(Accelerator->Table, Table, Size);
    W32kLeaveUser();
    ExFreePoolWithTag(Table, W32K_TAG_MENU);
    return (HACCEL)Handle;
}

BOOL
NTAPI
NtUserDestroyAcceleratorTable(
    _In_ HACCEL Handle)
{
    PW32K_ACCELERATOR Accelerator;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Accelerator = W32kValidateUserHandle(Handle, W32kUserAccelerator);
    if (Accelerator == NULL || Accelerator->Header.Owner != W32kGetCurrentProcess())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_ACCEL_HANDLE);
        return FALSE;
    }
    W32kDestroyUserObject(Accelerator);
    W32kLeaveUser();
    return TRUE;
}

INT
NTAPI
NtUserTranslateAccelerator(
    _In_ HWND Handle,
    _In_ HACCEL AcceleratorHandle,
    _In_ LPMSG UserMessage)
{
    PW32K_ACCELERATOR Accelerator;
    W32K_THREAD_LOCK Lock;
    PW32K_INPUT_QUEUE Input;
    PW32K_THREAD W32Thread;
    PW32K_WINDOW Window;
    LPACCEL Table;
    ULONG Count;
    ULONG Index;
    MSG Message;
    BOOLEAN Found = FALSE;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (Handle == NULL)
        return 0;
    _SEH2_TRY
    {
        ProbeForRead(UserMessage, sizeof(*UserMessage), sizeof(ULONG));
        Message = *UserMessage;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return 0;
    }
    if (Message.message != WM_KEYDOWN && Message.message != WM_SYSKEYDOWN && Message.message != WM_CHAR &&
        Message.message != WM_SYSCHAR)
        return 0;

    W32kEnterUserExclusive();
    W32Thread = W32kMenuCallerThread();
    Accelerator = W32kValidateUserHandle(AcceleratorHandle, W32kUserAccelerator);
    Window = W32kValidateWindow(Handle);
    if (W32Thread == NULL || Accelerator == NULL || Accelerator->Count == 0 || Window == NULL)
    {
        W32kLeaveUser();
        return 0;
    }
    Count = Accelerator->Count;
    Table = ExAllocatePoolWithTag(PagedPool, Count * sizeof(ACCEL), W32K_TAG_MENU);
    if (Table == NULL)
    {
        W32kLeaveUser();
        return 0;
    }
    for (Index = 0; Index < Count; Index++)
    {
        Table[Index].fVirt = Accelerator->Table[Index].fVirt & 0x7F;
        Table[Index].key = Accelerator->Table[Index].key;
        Table[Index].cmd = Accelerator->Table[Index].cmd;
    }

    W32kThreadLock(Window, &Lock);
    for (Index = 0; Index < Count && !Found && W32kWindowAlive(Window); Index++)
    {
        Input = W32kThreadQueue(W32Thread)->Input;
        Found = W32kTranslateAccelerator(Window, Input, &Message, &Table[Index]);
    }
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();
    ExFreePoolWithTag(Table, W32K_TAG_MENU);
    return Found;
}

DWORD
NTAPI
NtUserDrawMenuBarTemp(
    _In_opt_ HWND Handle,
    _In_ HDC Dc,
    _Inout_ PRECT UserRect,
    _In_opt_ HMENU MenuHandle,
    _In_opt_ HFONT Font)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window = NULL;
    RECT Rect;
    PRECT Target = NULL;
    DWORD Result;

    PAGED_CODE();

    if (UserRect != NULL)
    {
        _SEH2_TRY
        {
            ProbeForWrite(UserRect, sizeof(*UserRect), sizeof(ULONG));
            Rect = *UserRect;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            W32kSetLastNtError(_SEH2_GetExceptionCode());
            _SEH2_YIELD(return 0);
        }
        _SEH2_END;
        Target = &Rect;
    }

    W32kEnterUserExclusive();
    if (Handle != NULL)
    {
        Window = W32kValidateWindow(Handle);
        if (Window == NULL)
        {
            W32kLeaveUser();
            W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
            return 0;
        }
        W32kThreadLock(Window, &Lock);
    }
    if (Target == NULL || (MenuHandle == NULL && Window == NULL))
        Result = (DWORD)W32kGetSystemMetric(SM_CYMENU);
    else
        Result = W32kDrawMenuBarTemp(Window, Dc, Target, MenuHandle, Font);
    if (Window != NULL)
        W32kThreadUnlock(&Lock);
    W32kLeaveUser();

    if (Target != NULL)
    {
        _SEH2_TRY
        {
            ProbeForWrite(UserRect, sizeof(*UserRect), sizeof(ULONG));
            *UserRect = Rect;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            NOTHING;
        }
        _SEH2_END;
    }
    return Result;
}

#define W32K_VALID_TPM_FLAGS \
    (TPM_RECURSE | TPM_RIGHTBUTTON | TPM_CENTERALIGN | TPM_RIGHTALIGN | TPM_VCENTERALIGN | TPM_BOTTOMALIGN | \
     TPM_VERTICAL | TPM_NONOTIFY | TPM_RETURNCMD | TPM_HORPOSANIMATION | TPM_HORNEGANIMATION | TPM_VERPOSANIMATION | \
     TPM_VERNEGANIMATION | TPM_NOANIMATION | TPM_LAYOUTRTL)
#ifndef TPM_WORKAREA
#define TPM_WORKAREA 0x10000
#endif

BOOL
NTAPI
NtUserTrackPopupMenuEx(
    _In_ HMENU Handle,
    _In_ UINT Flags,
    _In_ INT X,
    _In_ INT Y,
    _In_ HWND OwnerHandle,
    _In_opt_ LPTPMPARAMS UserParams)
{
    TPMPARAMS Params;
    POINT Point;
    ULONG Dpi;
    INT Result;

    PAGED_CODE();

    if (Flags & ~W32K_VALID_TPM_FLAGS)
    {
        W32kSetLastError((Flags & TPM_WORKAREA) ? ERROR_INVALID_PARAMETER : ERROR_INVALID_FLAGS);
        return FALSE;
    }
    if (UserParams != NULL)
    {
        _SEH2_TRY
        {
            ProbeForRead(UserParams, sizeof(*UserParams), sizeof(ULONG));
            Params = *UserParams;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            W32kSetLastNtError(_SEH2_GetExceptionCode());
            _SEH2_YIELD(return FALSE);
        }
        _SEH2_END;
        if (Params.cbSize != sizeof(Params))
        {
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
    }

    Point.x = X;
    Point.y = Y;
    W32kEnterUserExclusive();
    Dpi = W32kCallerVirtualDpi();
    if (Dpi != 0)
    {
        W32kDpiPointToPhysical(&Point, Dpi);
        if (UserParams != NULL)
            W32kDpiRectToPhysical(&Params.rcExclude, Dpi);
    }
    Result = W32kTrackPopupMenu(Handle, Flags, Point.x, Point.y, OwnerHandle,
                                UserParams != NULL ? &Params.rcExclude : NULL);
    W32kLeaveUser();
    return Result;
}

BOOL
NTAPI
NtUserEndMenu(VOID)
{
    PW32K_MENU_STATE State;
    BOOLEAN Exit = FALSE;

    PAGED_CODE();

    W32kEnterUserExclusive();
    State = W32kCurrentMenuState();
    if (State != NULL)
        Exit = W32kEndMenuLocked(State);
    W32kLeaveUser();
    return Exit;
}

BOOL
NTAPI
NtUserHiliteMenuItem(
    _In_ HWND Handle,
    _In_ HMENU MenuHandle,
    _In_ UINT Item,
    _In_ UINT Hilite)
{
    W32K_THREAD_LOCK WindowLock, MenuLock;
    PW32K_WINDOW Window;
    PW32K_MENU Menu;
    UINT Position;

    PAGED_CODE();

    W32kEnterUserExclusive();
    if (W32kValidateWindowToChange(Handle) == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (W32kValidateMenu(MenuHandle) == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_MENU_HANDLE);
        return FALSE;
    }

    /* The highlight is a state of the item, set or cleared whether the menu is shown or not; a missing item is no error */
    Menu = W32kFindMenuItem(MenuHandle, Item, Hilite, &Position);
    if (Menu != NULL)
    {
        W32kUpdateInvalidMenuBarLayout(Menu);
        Menu = W32kFindMenuItem(MenuHandle, Item, Hilite, &Position);
    }
    if (Menu != NULL && (Menu->Items[Position].State & MF_HILITE) != (Hilite & MF_HILITE))
    {
        Menu->Items[Position].State ^= MF_HILITE;
        W32kRedrawMenuItem(Menu, Position);
        Window = W32kValidateWindow(Handle);
        Menu = W32kFindMenuItem(MenuHandle, Item, Hilite, &Position);
        if ((Hilite & MF_HILITE) && Window != NULL && Menu != NULL)
        {
            W32kThreadLock(Window, &WindowLock);
            W32kThreadLock(Menu, &MenuLock);
            W32kSendItemSelect(Window, Menu, W32kMenuHandle(Menu), Position);
            W32kThreadUnlock(&MenuLock);
            W32kThreadUnlock(&WindowLock);
        }
    }
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserGetMenuBarInfo(
    _In_ HWND Handle,
    _In_ LONG ObjectId,
    _In_ LONG Item,
    _Inout_ PMENUBARINFO UserInfo)
{
    PW32K_WINDOW Window;
    PW32K_MENU Menu, SubMenu;
    MENUBARINFO Info;
    HMENU MenuHandle = NULL;
    RECT WindowRect;
    ULONG Dpi;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Done = FALSE;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForWrite(UserInfo, sizeof(*UserInfo), sizeof(ULONG));
        Info.cbSize = UserInfo->cbSize;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    switch (ObjectId)
    {
        case OBJID_CLIENT:
            if (!W32kIsPopupMenuWindow(Window))
            {
                W32kLeaveUser();
                W32kSetLastError(ERROR_INVALID_MENU_HANDLE);
                return FALSE;
            }
            MenuHandle = W32kPopupWindowMenu(Window);
            break;
        case OBJID_MENU:
            MenuHandle = W32kWindowMenuHandle(Window);
            break;
        case OBJID_SYSMENU:
            W32kGetSystemMenu(Window, FALSE);
            Window = W32kValidateWindow(Handle);
            MenuHandle = Window != NULL ? Window->SystemMenu : NULL;
            break;
        default:
            break;
    }

    Menu = W32kUsedMenu(MenuHandle);
    Window = W32kValidateWindow(Handle);
    if (Menu == NULL || Window == NULL)
    {
        W32kLeaveUser();
        if (ObjectId == OBJID_CLIENT)
            W32kSetLastError(ERROR_INVALID_MENU_HANDLE);
        return FALSE;
    }
    if (Info.cbSize != sizeof(MENUBARINFO))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Item < 0 || (ULONG)Item > Menu->ItemCount)
    {
        W32kLeaveUser();
        return FALSE;
    }

    RtlZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    if (ObjectId == OBJID_SYSMENU)
    {
        W32kSystemMenuButtonRect(Window, &Info.rcBar);
    }
    else if (Menu->Height != 0 && Item == 0)
    {
        /* The bar spans the window less the frame on each side, from the top of its items to their bottom */
        W32kMenuItemScreenRect(Window, Menu, 0, &Info.rcBar);
        WindowRect = Window->WindowRect;
        Info.rcBar.right = WindowRect.right - (Info.rcBar.left - WindowRect.left);
        Info.rcBar.bottom = Info.rcBar.top + Menu->Height - W32K_MENU_BAR_TOP_ROW;
        if (Info.rcBar.right <= Info.rcBar.left)
            RtlZeroMemory(&Info.rcBar, sizeof(Info.rcBar));
    }
    else if (Menu->Height != 0)
    {
        W32kMenuItemScreenRect(Window, Menu, (UINT)Item - 1, &Info.rcBar);
    }
    Info.hMenu = MenuHandle;
    Info.fBarFocused = W32kActiveMenu() == MenuHandle;
    if (Item != 0)
    {
        Info.fFocused = Menu->FocusedItem == (UINT)Item - 1;
        if (Info.fFocused && (Menu->Items[Item - 1].Type & MF_POPUP))
        {
            SubMenu = W32kUsedMenu(Menu->Items[Item - 1].SubMenu);
            if (SubMenu != NULL)
                Info.hwndMenu = SubMenu->Window != NULL ? SubMenu->Window : SubMenu->ClosedWindow;
        }
    }
    else
    {
        Info.fFocused = Info.fBarFocused;
    }
    Dpi = W32kCallerVirtualDpi();
    if (Dpi != 0)
        W32kDpiRectToLogical(&Info.rcBar, Dpi);
    Done = TRUE;
    W32kLeaveUser();

    _SEH2_TRY
    {
        ProbeForWrite(UserInfo, sizeof(*UserInfo), sizeof(ULONG));
        *UserInfo = Info;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return Done;
}

/* FIXME: the argument shapes, results and last errors of the services below stand in until measured */
DWORD
NTAPI
NtUserCalcMenuBar(
    _In_ HWND Handle,
    _In_ DWORD Left,
    _In_ DWORD Right,
    _In_ DWORD Top,
    _Out_opt_ PRECT UserRect)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    RECT Rect;
    RECT Bar;
    ULONG Dpi;
    DWORD Height;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return 0;
    }
    W32kThreadLock(Window, &Lock);
    Bar.left = (LONG)Left;
    Bar.top = (LONG)Top;
    Bar.right = (LONG)Right;
    Bar.bottom = (LONG)Top;
    Dpi = W32kCallerVirtualDpi();
    if (Dpi != 0)
        W32kDpiRectToPhysical(&Bar, Dpi);
    Height = W32kMenuBarHeight(Window, Bar.right - Bar.left, Bar.left, Bar.top);
    if (Dpi != 0)
        Height = W32kDpiToLogical(Bar.top + (LONG)Height, Dpi) - W32kDpiToLogical(Bar.top, Dpi);
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();
    if (UserRect == NULL)
        return Height;
    Rect.left = (LONG)Left;
    Rect.top = (LONG)Top;
    Rect.right = (LONG)Right;
    Rect.bottom = (LONG)Top + (LONG)Height;
    _SEH2_TRY
    {
        ProbeForWrite(UserRect, sizeof(*UserRect), sizeof(ULONG));
        *UserRect = Rect;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return 0);
    }
    _SEH2_END;
    return Height;
}

DWORD
NTAPI
NtUserPaintMenuBar(
    _In_ HWND Handle,
    _In_ HDC Dc,
    _In_ DWORD Left,
    _In_ DWORD Right,
    _In_ DWORD Top,
    _In_ BOOL Active)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    RECT Rect;
    ULONG Dpi;
    INT Level = 0;
    DWORD Height;

    PAGED_CODE();
    /* TODO: draw the menu bar of an inactive window in the inactive colours */
    UNREFERENCED_PARAMETER(Active);

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return 0;
    }
    if (W32kUsedMenu(W32kWindowMenuHandle(Window)) == NULL)
    {
        W32kLeaveUser();
        return 0;
    }
    Rect.left = (LONG)Left;
    Rect.top = (LONG)Top;
    Rect.right = (LONG)Right;
    Rect.bottom = (LONG)Top;
    W32kThreadLock(Window, &Lock);
    Dpi = W32kCallerVirtualDpi();
    if (Dpi != 0)
    {
        W32kDpiRectToPhysical(&Rect, Dpi);
        /* The window DC of the program has the scale already; the bar is drawn in the pixels of the display */
        Level = NtGdiSaveDC(Dc);
        if (Level <= 0 || !W32kResetDcSpace(Dc))
            Level = max(Level, 0);
    }
    Height = W32kDrawMenuBarTemp(Window, Dc, &Rect, NULL, NULL);
    if (Dpi != 0)
    {
        Height = W32kDpiToLogical(Rect.top + (LONG)Height, Dpi) - W32kDpiToLogical(Rect.top, Dpi);
        W32kDpiEndScale(Dc, Level);
    }
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();
    return Height;
}

UINT
NTAPI
NtUserGetMenuIndex(
    _In_ HMENU Handle,
    _In_ HMENU SubMenu)
{
    PW32K_MENU Menu;
    UINT Index;
    UINT Found = (UINT)-1;

    PAGED_CODE();

    W32kEnterUserShared();
    Menu = W32kValidateMenu(Handle);
    if (Menu == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_MENU_HANDLE);
        return Found;
    }
    for (Index = 0; Index < Menu->ItemCount; Index++)
    {
        if ((Menu->Items[Index].Type & MF_POPUP) && Menu->Items[Index].SubMenu == SubMenu)
        {
            Found = Index;
            break;
        }
    }
    W32kLeaveUser();
    return Found;
}

BOOL
NTAPI
NtUserSetMenuFlagRtoL(
    _In_ HMENU Handle)
{
    PW32K_MENU Menu;
    UINT Index;

    PAGED_CODE();

    W32kEnterUserExclusive();
    if (!W32kMayChangeMenu(Handle))
    {
        W32kLeaveUser();
        return FALSE;
    }
    Menu = W32kValidateMenu(Handle);
    if (Menu == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_MENU_HANDLE);
        return FALSE;
    }
    for (Index = 0; Index < Menu->ItemCount; Index++)
        Menu->Items[Index].Type |= MFT_RIGHTORDER;
    Menu->Height = 0;
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserSetSysMenu(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;
    HMENU Popup;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    Popup = W32kGetSystemMenu(Window, FALSE);
    if (Popup != NULL && W32kWindowAlive(Window))
        W32kInitSysMenuPopup(Popup, Window->Style, (Window->Class != NULL) ? Window->Class->Style : 0);
    W32kLeaveUser();
    return Popup != NULL;
}

BOOL
NTAPI
NtUserSetDialogSystemMenu(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;
    HMENU Popup;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    Popup = W32kGetSystemMenu(Window, FALSE);
    if (Popup != NULL)
    {
        /* FIXME: which items a dialog system menu keeps; Move and Close stand in */
        W32kDeleteMenu(Popup, SC_RESTORE, MF_BYCOMMAND);
        W32kDeleteMenu(Popup, SC_SIZE, MF_BYCOMMAND);
        W32kDeleteMenu(Popup, SC_MINIMIZE, MF_BYCOMMAND);
        W32kDeleteMenu(Popup, SC_MAXIMIZE, MF_BYCOMMAND);
    }
    W32kLeaveUser();
    return Popup != NULL;
}

/* The menu of the thread's menu loop under a screen point and its item there, (UINT)-1 for none */
BOOLEAN
W32kMenuDragHitTest(
    _In_ POINT Point,
    _Out_ HMENU *MenuHandle,
    _Out_ PUINT Position,
    _Out_ HWND *Owner,
    _Out_ PUINT Style)
{
    PW32K_MENU_STATE State = W32kCurrentMenuState();
    PW32K_MENU Menu;
    HMENU Handle;

    ASSERT(W32kIsUserLockedExclusive());

    *MenuHandle = NULL;
    *Position = (UINT)-1;
    *Owner = NULL;
    *Style = 0;
    if (State == NULL || State->TopPopupMenu == NULL)
        return FALSE;
    Handle = W32kMenuFromPoint(State->TopPopupMenu, Point, 0);
    Menu = W32kUsedMenu(Handle);
    if (Menu == NULL)
        return FALSE;
    if (W32kFindItemByCoords(Menu, Point, Position) != W32kMenuHitItem)
        *Position = (UINT)-1;
    ASSERT(*Position == (UINT)-1 || *Position < Menu->ItemCount);
    *MenuHandle = Handle;
    *Owner = Menu->OwnerWindow;
    *Style = Menu->Style;
    return TRUE;
}
