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

#include "userp.h"

#define W32K_MAX_MENU_DEPTH 30
#define W32K_NO_SELECTED_ITEM 0xFFFF
#define W32K_MAX_MENU_TEXT 0x7FFF

#define W32K_MENU_TYPE_MASK \
    (MFT_STRING | MFT_BITMAP | MFT_OWNERDRAW | MFT_SEPARATOR | MFT_MENUBARBREAK | MFT_MENUBREAK | MFT_RADIOCHECK | \
     MFT_RIGHTORDER | MFT_RIGHTJUSTIFY)
#define W32K_MENU_ALL_TYPES (W32K_MENU_TYPE_MASK | MF_POPUP | MF_SYSMENU)
#define W32K_MENU_STATE_MASK (~W32K_MENU_ALL_TYPES & ~(MF_BYPOSITION | MF_MOUSESELECT))

#define W32K_IS_MAGIC_BITMAP(Bitmap) ((Bitmap) != NULL && (INT_PTR)(Bitmap) < 12 && (INT_PTR)(Bitmap) >= -1)

typedef struct _W32K_MENU_ITEM
{
    UINT Type;
    UINT State;
    UINT_PTR Id;
    HMENU SubMenu;
    HBITMAP CheckBitmap;
    HBITMAP UncheckBitmap;
    PWSTR Text;
    ULONG_PTR ItemData;
    HBITMAP Bitmap;
    RECT Rect;
    UINT TabX;
    SIZE BitmapSize;
} W32K_MENU_ITEM, *PW32K_MENU_ITEM;

typedef struct _W32K_MENU
{
    W32K_USER_OBJECT Header;
    PW32K_MENU_ITEM Items;
    UINT ItemCount;
    USHORT Flags;
    USHORT Width;
    USHORT Height;
    USHORT TextOffset;
    HWND Window;
    UINT FocusedItem;
    HWND OwnerWindow;
    BOOLEAN Scrolling;
    UINT ScrollPosition;
    UINT TotalHeight;
    RECT ItemsRect;
    UINT Style;
    UINT MaxHeight;
    HBRUSH Background;
    DWORD HelpId;
    ULONG_PTR MenuData;
    HMENU SysMenuOwner;
    PW32K_DESKTOP Desktop;
    PW32K_MENU_VIEW View;
} W32K_MENU, *PW32K_MENU;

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

    for (Index = 0; Index < Menu->ItemCount; Index++)
    {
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
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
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

static
VOID
W32kDestroyMenuObject(
    _Inout_ PW32K_MENU Menu,
    _In_ ULONG Depth)
{
    PW32K_MENU SubMenu;
    UINT Index;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!(Menu->Header.Flags & W32K_USER_OBJECT_DESTROYED));

    W32kReferenceUserObject(Menu);
    W32kDestroyUserObject(Menu);
    /* TODO: destroy the popup menu window of a tracked popup */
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
    W32kDereferenceUserObject(Menu);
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

static
PW32K_MENU
W32kFindMenuItem(
    _In_opt_ HMENU Handle,
    _In_ UINT Id,
    _In_ UINT Flags,
    _Out_opt_ PUINT Position,
    _In_ ULONG Depth)
{
    PW32K_MENU Menu;
    PW32K_MENU SubMenu;
    PW32K_MENU_ITEM Item;
    UINT Fallback = ~0u;
    UINT Index;

    ASSERT(W32kIsUserLocked());

    Menu = W32kValidateMenu(Handle);
    if (Menu == NULL)
        return NULL;

    if (Flags & MF_BYPOSITION)
    {
        if (Id >= Menu->ItemCount)
            return NULL;
        if (Position != NULL)
            *Position = Id;
        return Menu;
    }

    for (Index = 0; Index < Menu->ItemCount; Index++)
    {
        Item = &Menu->Items[Index];
        if (Item->Type & MF_POPUP)
        {
            SubMenu = NULL;
            if (Depth < W32K_MAX_MENU_DEPTH)
                SubMenu = W32kFindMenuItem(Item->SubMenu, Id, Flags, Position, Depth + 1);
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
UINT
W32kMenuDepth(
    _In_ PW32K_MENU Menu,
    _In_ UINT Depth)
{
    PW32K_MENU SubMenu;
    UINT SubDepth;
    UINT Branch;
    UINT Index;

    ASSERT(W32kIsUserLocked());

    Depth++;
    if (Depth > W32K_MAX_MENU_DEPTH)
        return Depth;
    SubDepth = Depth;
    for (Index = 0; Index < Menu->ItemCount && SubDepth <= W32K_MAX_MENU_DEPTH; Index++)
    {
        SubMenu = Menu->Items[Index].SubMenu != NULL ? W32kValidateMenu(Menu->Items[Index].SubMenu) : NULL;
        if (SubMenu == NULL)
            continue;
        Branch = W32kMenuDepth(SubMenu, Depth);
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
    Menu = W32kValidateMenu(*Handle);
    if (Menu == NULL)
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
        Position = W32kFindSubMenu(&SubHandle, Target, Depth + 1);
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

    Menu = W32kFindMenuItem(Handle, Id, Flags, &Position, 0);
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

    if (Menu->Items[Position].Text != NULL)
        ExFreePoolWithTag(Menu->Items[Position].Text, W32K_TAG_MENU);
    Menu->ItemCount--;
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

    Menu = W32kFindMenuItem(Handle, Id, Flags, &Position, 0);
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
    PW32K_MENU Menu;
    PW32K_MENU SubMenu;
    UINT Position;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kFindMenuItem(Handle, Id, Flags, &Position, 0);
    if (Menu == NULL)
        return FALSE;
    W32kReferenceUserObject(Menu);
    if (Menu->Items[Position].Type & MF_POPUP)
    {
        SubMenu = W32kValidateMenu(Menu->Items[Position].SubMenu);
        if (SubMenu != NULL && SubMenu != Menu && SubMenu->Header.Owner == Menu->Header.Owner)
            W32kDestroyMenuObject(SubMenu, 0);
    }
    if (Position < Menu->ItemCount)
        W32kRemoveMenuSlot(Menu, Position);
    W32kDereferenceUserObject(Menu);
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
        Item->SubMenu = Info->hSubMenu;
        if (Item->SubMenu != NULL)
        {
            SubMenu = W32kValidateMenu(Item->SubMenu);
            if (SubMenu == NULL)
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return FALSE;
            }
            if (W32kMenuDepth(SubMenu, 0) > W32K_MAX_MENU_DEPTH)
            {
                Item->SubMenu = NULL;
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

    Menu = W32kFindMenuItem(Handle, Id, Flags, &Position, 0);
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
    _In_ ULONG Depth)
{
    PW32K_MENU Menu;
    UINT Index;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kValidateMenu(Handle);
    if (Menu == NULL)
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
                W32kSetMenuInfo(Menu->Items[Index].SubMenu, Info, Depth + 1);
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

    Menu = W32kFindMenuItem(Handle, Id, Flags, &Position, 0);
    if (Menu == NULL)
        return ~0u;
    Item = &Menu->Items[Position];
    if (!(Item->Type & MF_POPUP))
        return Item->Type | Item->State;
    SubMenu = W32kValidateMenu(Item->SubMenu);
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

    Menu = W32kFindMenuItem(Handle, Position, MF_BYPOSITION, &Index, 0);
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

    Menu = W32kValidateMenu(Handle);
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

    ASSERT(W32kIsUserLockedExclusive());

    for (Index = First; Index <= Last; Index++)
    {
        CheckMenu = W32kFindMenuItem(Handle, Index, Flags, &Position, 0);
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
    Menu = W32kFindMenuItem(Handle, Id, Flags, &Position, 0);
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
        W32kSetCaptureLocked(Input, NULL);

    if (Menu != NULL)
    {
        Menu->Window = W32kWindowHandle(Window);
        Menu->Height = 0;
    }
    Window->Id = (ULONG_PTR)Handle;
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

    Menu = W32kValidateMenu(Handle);
    if (Menu == NULL)
        return NULL;
    Menu->Flags |= MF_SYSMENU | MF_POPUP;
    W32kUpdateMenuView(Menu);

    RtlZeroMemory(&MenuInfo, sizeof(MenuInfo));
    MenuInfo.cbSize = sizeof(MenuInfo);
    MenuInfo.fMask = MIM_STYLE;
    MenuInfo.dwStyle = MNS_CHECKORBMP;
    W32kSetMenuInfo(Handle, &MenuInfo, 0);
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
    Menu = W32kValidateMenu(Handle);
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
    PopupMenu = W32kValidateMenu(Popup);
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
        SubMenu = W32kValidateMenu(Result);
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
#define W32K_MENU_ARROW_WIDTH 7
#define W32K_MENU_ARROW_HEIGHT 11

static SIZE W32kMenuCharSize;
static LONG W32kMenuOwnerDrawHeight;
static HFONT W32kMenuFonts[2];

typedef struct _W32K_MENU_ITEM_SNAPSHOT
{
    W32K_MENU_ITEM Item;
    PWSTR Text;
    ULONG TextLength;
} W32K_MENU_ITEM_SNAPSHOT, *PW32K_MENU_ITEM_SNAPSHOT;

static
HFONT
W32kGetMenuFont(
    _In_ BOOLEAN Bold)
{
    NONCLIENTMETRICSW Metrics;
    HFONT Font;

    ASSERT(W32kIsUserLockedExclusive());

    /* TODO: recreate the menu fonts when SPI_SETNONCLIENTMETRICS changes lfMenuFont */
    Font = W32kMenuFonts[Bold ? 1 : 0];
    if (Font != NULL)
        return Font;
    W32kGetNonClientMetricsLocked(&Metrics, 0);
    if (Bold)
        Metrics.lfMenuFont.lfWeight = min(Metrics.lfMenuFont.lfWeight + 300, 1000);
    Font = W32kKCreateSessionFont(&Metrics.lfMenuFont);
    W32kMenuFonts[Bold ? 1 : 0] = Font;
    return Font;
}

static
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
    return !(Menu->Header.Flags & W32K_USER_OBJECT_DESTROYED) && Index < Menu->ItemCount;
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
    return TRUE;
}

static
VOID
W32kReleaseMenuItemSnapshot(
    _Inout_ PW32K_MENU_ITEM_SNAPSHOT Snapshot)
{
    if (Snapshot->Text != NULL)
        ExFreePoolWithTag(Snapshot->Text, W32K_TAG_MENU);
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
    if (Owner == NULL || !W32kWindowAlive(Owner))
        return;
    ASSERT(Message == WM_MEASUREITEM || Message == WM_DRAWITEM);
    W32kSendMessage(Owner, Message, 0, (LPARAM)Data, TRUE);
}

static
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
            Size->cx = W32kGetSystemMetric(SM_CYMENU) - 4;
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
            Item->Rect.bottom += W32kGetSystemMetric(SM_CYMENUSIZE);
        else
            Item->Rect.bottom += (LONG)Measure.itemHeight;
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
            ItemHeight = max(max(ItemHeight, TextHeight), W32kGetSystemMetric(SM_CYMENU) - 1);
            Item->Rect.right += 2 * W32kMenuCharSize.cx;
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
        ItemHeight = max(ItemHeight, W32kGetSystemMetric(SM_CYMENU) - 1);
    }
    Item->Rect.bottom += ItemHeight;
}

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
    Menu->ItemsRect.right = Rect->right - Rect->left;
    Menu->ItemsRect.bottom = 1;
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
            if (Menu->Header.Flags & W32K_USER_OBJECT_DESTROYED)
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

UINT
W32kMenuBarHeight(
    _In_ PW32K_WINDOW Window,
    _In_ LONG Width,
    _In_ LONG OriginX,
    _In_ LONG OriginY)
{
    W32K_THREAD_LOCK Lock;
    PW32K_MENU Menu;
    RECT Bar;
    UINT Height;
    HDC Dc;

    ASSERT(W32kIsUserLockedExclusive());

    Menu = W32kValidateMenu(W32kWindowMenuHandle(Window));
    if (Menu == NULL)
        return 0;
    Dc = W32kGetDcEx(Window, NULL, DCX_CACHE | DCX_WINDOW);
    if (Dc == NULL)
        return 0;
    W32kReferenceUserObject(Menu);
    W32kThreadLock(Window, &Lock);
    W32kKSelectFont(Dc, W32kGetMenuFont(FALSE));
    Bar.left = OriginX;
    Bar.top = OriginY;
    Bar.right = OriginX + Width;
    Bar.bottom = OriginY + W32kGetSystemMetric(SM_CYMENU);
    W32kCalcMenuBarSize(Dc, &Bar, Menu, Window);
    Height = Menu->Height;
    W32kReleaseDc(Dc, FALSE);
    W32kThreadUnlock(&Lock);
    W32kDereferenceUserObject(Menu);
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
                    W32K_MENU_ARROW_WIDTH, W32K_MENU_ARROW_HEIGHT, Memory, 0, 0, SRCCOPY, 0, 0);
        if (Previous != NULL)
            NtGdiSelectBitmap(Memory, Previous);
        NtGdiDeleteObjectApp(Memory);
    }
    NtGdiDeleteObjectApp(Bitmap);
}

static
UINT
W32kMenuOwnerDrawState(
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
    return Result;
}

static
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
    WCHAR Glyph = 0;
    LONG Top;
    DWORD Rop;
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
                Draw.itemState = W32kMenuOwnerDrawState(Item->State, TRUE);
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
    Rop = (Item->State & MF_HILITE) ? NOTSRCCOPY : SRCCOPY;
    if (Item->State & MF_HILITE)
        W32kKSetBkColor(Dc, W32kGetSysColor(COLOR_HIGHLIGHT));
    NtGdiBitBlt(Dc, Rect->left, Top, Width, Height, Memory, 0, 0, Rop, 0, 0);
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
    _In_ UINT State)
{
    if (State & MF_GRAYED)
    {
        if (!(State & MF_HILITE))
        {
            W32kOffsetRect(Rect, 1, 1);
            W32kKSetTextColor(Dc, RGB(0xFF, 0xFF, 0xFF));
            W32kKDrawText(Dc, Text, Count, Rect, Format);
            W32kOffsetRect(Rect, -1, -1);
        }
        W32kKSetTextColor(Dc, RGB(0x80, 0x80, 0x80));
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
    BOOLEAN FlatMenu, Checked;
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
    Background = (MenuBar && FlatMenu) ? COLOR_MENUBAR : COLOR_MENU;
    if (Item->State & MF_HILITE)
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
    if (OldClip != NULL && NtGdiGetRandomRgn(Dc, OldClip, 1) <= 0)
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
        Draw.itemState = W32kMenuOwnerDrawState(Item->State, FALSE);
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
    else if (!(MenuBar && (Item->Type & MF_SEPARATOR)))
    {
        if (Item->State & MF_HILITE)
        {
            if (FlatMenu)
            {
                Part = Rect;
                Part.left++;
                Part.top++;
                Part.right--;
                Part.bottom--;
                W32kKFillRect(Dc, &Part, W32kGetSysColorBrush(COLOR_MENUHILIGHT));
                W32kKFillRect(Dc, &Rect, W32kGetSysColorBrush(COLOR_HIGHLIGHT));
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
            W32kKFillRect(Dc, &Rect, W32kGetSysColorBrush(Background));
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
                                        SRCCOPY, 0, 0);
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
                                        SRCCOPY, 0, 0);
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
                Format = MenuBar ? DT_CENTER | DT_VCENTER | DT_SINGLELINE : DT_LEFT | DT_VCENTER | DT_SINGLELINE;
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
                W32kDrawMenuItemText(Dc, Snapshot.Text, (INT)Length, &Rect, Format, Item->State);
                if (!MenuBar && Length < Snapshot.TextLength)
                {
                    if (Snapshot.Text[Length] == L'\t')
                    {
                        Rect.left = (LONG)Item->TabX;
                        Format = DT_LEFT | DT_VCENTER | DT_SINGLELINE;
                    }
                    else
                    {
                        Rect.right = (LONG)Item->TabX;
                        Format = DT_RIGHT | DT_VCENTER | DT_SINGLELINE;
                    }
                    W32kDrawMenuItemText(Dc, Snapshot.Text + Length + 1, (INT)(Snapshot.TextLength - Length - 1), &Rect,
                                         Format, Item->State);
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
    HGDIOBJ PreviousPen;
    HFONT PreviousFont;
    PW32K_MENU Menu;
    BOOLEAN FlatMenu;
    UINT Result;
    UINT Index;

    ASSERT(W32kIsUserLockedExclusive());

    FlatMenu = W32kGetSystemParameterLocked(SPI_GETFLATMENU) != 0;
    if (Handle == NULL && Window != NULL)
        Handle = W32kWindowMenuHandle(Window);
    if (Font == NULL)
        Font = W32kGetMenuFont(FALSE);
    Menu = W32kValidateMenu(Handle);
    if (Menu == NULL)
        return (UINT)W32kGetSystemMetric(SM_CYMENU);

    W32kReferenceUserObject(Menu);
    PreviousFont = Font != NULL ? W32kKSelectFont(Dc, Font) : NULL;
    if (Menu->Height == 0)
        W32kCalcMenuBarSize(Dc, Rect, Menu, Window);
    Rect->bottom = Rect->top + Menu->Height;
    W32kKFillRect(Dc, Rect, W32kGetSysColorBrush(FlatMenu ? COLOR_MENUBAR : COLOR_MENU));
    PreviousPen = NtGdiSelectPen(Dc, W32kGetSysColorPen(COLOR_3DFACE));
    NtGdiMoveTo(Dc, Rect->left, Rect->bottom, NULL);
    NtGdiLineTo(Dc, Rect->right, Rect->bottom);
    if (PreviousPen != NULL)
        NtGdiSelectPen(Dc, PreviousPen);

    if (Menu->ItemCount != 0 && !(Menu->Header.Flags & W32K_USER_OBJECT_DESTROYED))
    {
        for (Index = 0; Index < Menu->ItemCount; Index++)
        {
            W32kDrawMenuItem(Window, Menu, Window, Dc, Index, TRUE, ODA_DRAWENTIRE);
            if (Menu->Header.Flags & W32K_USER_OBJECT_DESTROYED)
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
    W32kDereferenceUserObject(Menu);
    return Result;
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
    return (W32kGetKeyState(Input, Vk) & 0x8000) != 0;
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

    Menu = W32kFindMenuItem(SystemMenu, Command, MF_BYCOMMAND, NULL, 0);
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
                Position = W32kFindSubMenu(&SystemMenu, SubMenu, 0);
                W32kSendMessage(Window, WM_INITMENUPOPUP, (WPARAM)SubMenu, MAKELPARAM(Position, TRUE), FALSE);
                if (!W32kWindowAlive(Window))
                    return 0;
            }
            SystemState = W32kGetMenuState(W32kGetSubMenu(SystemMenu, 0), Command, MF_BYCOMMAND);
        }
    }
    else
    {
        Menu = W32kFindMenuItem(MenuHandle, Command, MF_BYCOMMAND, NULL, 0);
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
                    Position = W32kFindSubMenu(&MenuHandle, SubMenu, 0);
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
    Done = W32kDestroyOwnedMenu(Handle, W32kGetCurrentProcess());
    W32kLeaveUser();
    return Done;
}

BOOL
NTAPI
NtUserSetMenu(
    _In_ HWND Handle,
    _In_opt_ HMENU MenuHandle)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    BOOLEAN Done;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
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
    Menu = W32kFindMenuItem(Handle, Id, Flags, &Position, 0);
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
    W32K_THREAD_LOCK Lock;
    PW32K_MENU_ITEM Item;
    PW32K_WINDOW Window;
    PW32K_MENU Parent;
    PW32K_MENU Menu;
    W32K_RGN Region;
    UINT Previous;
    UINT Position;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Menu = W32kFindMenuItem(Handle, Id, Flags, &Position, 0);
    if (Menu == NULL)
    {
        W32kLeaveUser();
        return ~0u;
    }
    Item = &Menu->Items[Position];
    Previous = Item->State & (MF_GRAYED | MF_DISABLED);
    Item->State ^= (Previous ^ Flags) & (MF_GRAYED | MF_DISABLED);

    if (Item->Id == SC_CLOSE && Previous != Flags && Menu->SysMenuOwner != NULL)
    {
        Parent = W32kValidateMenu(Menu->SysMenuOwner);
        if (Parent == NULL)
        {
            W32kLeaveUser();
            return ~0u;
        }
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
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (W32kIsMenuDisallowed(Window))
    {
        W32kLeaveUser();
        return TRUE;
    }
    Menu = W32kValidateMenu(W32kWindowMenuHandle(Window));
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
    PW32K_WINDOW Window;
    PW32K_MENU Menu;
    UINT Position;
    RECT Rect;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (UserRect == NULL)
        return FALSE;

    W32kEnterUserShared();
    Menu = W32kFindMenuItem(MenuHandle, ItemPosition, MF_BYPOSITION, &Position, 0);
    if (Menu == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (Handle == NULL)
        Handle = Menu->Window;
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    Rect = Menu->Items[Position].Rect;
    Rect.left += Menu->ItemsRect.left;
    Rect.right += Menu->ItemsRect.left;
    Rect.top += Menu->ItemsRect.top;
    Rect.bottom += Menu->ItemsRect.top;
    /* FIXME: the rectangle in the coordinates of the thread's DPI awareness and of a WS_EX_LAYOUTRTL window */
    if (Menu->Flags & MF_POPUP)
    {
        Rect.left += Window->ClientRect.left;
        Rect.right += Window->ClientRect.left;
        Rect.top += Window->ClientRect.top;
        Rect.bottom += Window->ClientRect.top;
    }
    else
    {
        Rect.left += Window->WindowRect.left;
        Rect.right += Window->WindowRect.left;
        Rect.top += Window->WindowRect.top;
        Rect.bottom += Window->WindowRect.top;
    }
    W32kLeaveUser();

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
    Done = W32kSetMenuInfo(Handle, &Info, 0);
    W32kLeaveUser();
    if (!Done)
    {
        W32kSetLastError(ERROR_INVALID_MENU_HANDLE);
        return FALSE;
    }
    /* TODO: the MNS_AUTODISMISS, MNS_DRAGDROP and MNS_MODELESS styles */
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
        Menu = W32kFindMenuItem(Handle, Position, Flags, &Index, 0);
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

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Handle);

    Point.x = X;
    Point.y = Y;
    W32kEnterUserShared();
    Menu = W32kValidateMenu(MenuHandle);
    if (Menu == NULL)
    {
        W32kLeaveUser();
        return -1;
    }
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
        ProbeForWrite(UserTable, Count * sizeof(ACCEL), sizeof(UCHAR));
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

    if (Count < 1)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    if ((SIZE_T)Count > (MAXULONG - FIELD_OFFSET(W32K_ACCELERATOR, Table)) / sizeof(ACCEL))
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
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
        ProbeForRead(UserTable, Size, sizeof(UCHAR));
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
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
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
