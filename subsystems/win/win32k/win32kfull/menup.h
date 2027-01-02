/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The menu object and what menu.c shares with the themed menu drawing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define W32K_IS_MAGIC_BITMAP(Bitmap) ((Bitmap) != NULL && (INT_PTR)(Bitmap) < 12 && (INT_PTR)(Bitmap) >= -1)
#define W32K_MENU_MARGIN 3

typedef struct _W32K_MENU_ITEM
{
    UINT Type;
    UINT State;
    UINT_PTR Id;
    HMENU SubMenu;
    struct _W32K_MENU *UsedMenu;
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
    /* The items and windows this menu is in */
    ULONG Uses;
    /* The last walk over menus that came here, with the depth it had: a menu can be in many others */
    volatile LONG64 Visit;
    USHORT Flags;
    USHORT Width;
    USHORT Height;
    USHORT TextOffset;
    HWND Window;
    /* The popup window that just went away, until the owner heard of it */
    HWND ClosedWindow;
    UINT FocusedItem;
    HWND OwnerWindow;
    BOOLEAN Scrolling;
    BOOLEAN KeyboardCues;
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

/* menu.c */
HFONT W32kGetMenuFont(_In_ BOOLEAN Bold);
UINT W32kMenuPrefixFormat(_In_ const W32K_MENU *Menu);
VOID W32kGetBitmapItemSize(_Inout_ PW32K_MENU_ITEM Item, _Out_ PSIZE Size, _In_opt_ PW32K_WINDOW Owner);
VOID W32kDrawBitmapItem(_In_opt_ PW32K_WINDOW Window, _In_ HDC Dc, _In_ const W32K_MENU_ITEM *Item, _In_ const RECT *Rect,
                        _In_ PW32K_MENU Menu, _In_opt_ PW32K_WINDOW Owner, _In_ UINT Action);

/* menutheme.c */
typedef enum _W32K_MENU_BOX
{
    W32kMenuBoxHot,
    W32kMenuBoxDisabledHot,
    W32kMenuBoxPushed
} W32K_MENU_BOX;

typedef struct _W32K_MENU_TRANSITION
{
    POINT Anchor;
    RECT Position;
    UINT Flags;
    UCHAR Sequence;
} W32K_MENU_TRANSITION, *PW32K_MENU_TRANSITION;

LONG W32kMenuScale(_In_ LONG Value);
COLORREF W32kMixMenuColor(_In_ COLORREF From, _In_ COLORREF To, _In_ INT Weight);
BOOLEAN W32kIsMenuThemed(_In_ const W32K_MENU *Menu);
LONG W32kMenuPopupMargin(_In_ const W32K_MENU *Menu);
LONG W32kThemedMenuMinWidth(VOID);
LONG W32kThemedMenuBarMargin(VOID);
VOID W32kMeasureThemedMenuBitmaps(_Inout_ PW32K_MENU Menu, _In_opt_ PW32K_WINDOW Owner);
VOID W32kCalcThemedMenuItemSize(_In_ HDC Dc, _Inout_ PW32K_MENU_ITEM Item, _In_reads_opt_(TextLength) PCWSTR Text,
                                _In_ ULONG TextLength, _In_opt_ PW32K_WINDOW Owner, _In_ const W32K_MENU *Menu);
VOID W32kDrawThemedMenuBox(_In_ HDC Dc, _In_ const RECT *Rect, _In_ COLORREF Back, _In_ W32K_MENU_BOX Box);
VOID W32kDrawThemedMenuItem(_In_opt_ PW32K_WINDOW Window, _In_ PW32K_MENU Menu, _In_opt_ PW32K_WINDOW Owner, _In_ HDC Dc,
                            _In_ const W32K_MENU_ITEM *Item, _In_reads_opt_(TextLength) PCWSTR Text, _In_ ULONG TextLength,
                            _In_ const RECT *Rect, _In_ UINT Action);
VOID W32kDrawThemedMenuFrame(_In_ PW32K_WINDOW Window, _In_ HDC Dc, _In_ const RECT *Rect, _In_opt_ HBRUSH Background);
VOID W32kFillMenuColor(_In_ HDC Dc, _In_ const RECT *Rect, _In_ COLORREF Color);
VOID W32kPrepareThemedPopup(_Inout_ PW32K_WINDOW Window, _In_ const W32K_MENU *Menu, _In_ const W32K_MENU_TRANSITION *Transition);
