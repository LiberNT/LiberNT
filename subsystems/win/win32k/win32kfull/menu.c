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

static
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

static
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

static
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
