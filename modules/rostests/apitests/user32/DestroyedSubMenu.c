/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for menus that are destroyed while an item or a window still uses them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define ITEM_ID 0x1234567

static UINT IdleCount;
static UINT InitMenuCount;
static UINT InitPopupCount;
static UINT LoopCount;
static UINT SelectedId;
static HMENU InitPopupMenu;

static
LRESULT
CALLBACK
MenuProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    HWND Capture;

    switch (Message)
    {
        case WM_INITMENU:
            InitMenuCount++;
            break;

        case WM_INITMENUPOPUP:
            InitPopupCount++;
            InitPopupMenu = (HMENU)WParam;
            break;

        case WM_ENTERMENULOOP:
            LoopCount++;
            if (!WParam)
                PostMessageW(Window, WM_CANCELMODE, 0, 0);
            break;

        case WM_MENUSELECT:
            if (!(HIWORD(WParam) & MF_POPUP) && HIWORD(WParam) != 0xFFFF)
                SelectedId = LOWORD(WParam);
            break;

        case WM_ENTERIDLE:
            Capture = GetCapture();
            if (++IdleCount > 1 || Capture == NULL)
            {
                PostMessageW(Window, WM_CANCELMODE, 0, 0);
                break;
            }
            PostMessageW(Capture, WM_KEYDOWN, VK_DOWN, 0);
            PostMessageW(Capture, WM_KEYDOWN, VK_RIGHT, 0);
            PostMessageW(Capture, WM_KEYDOWN, VK_RETURN, 0);
            break;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static
VOID
Track(
    _In_ HWND Window,
    _In_ HMENU Menu,
    _In_ HMENU SubMenu,
    _In_ INT Expected)
{
    INT Result;

    IdleCount = InitPopupCount = SelectedId = 0;
    InitPopupMenu = NULL;
    Result = TrackPopupMenu(Menu, TPM_RETURNCMD, 100, 100, 0, Window, NULL);
    ok(Result == Expected, "TrackPopupMenu returned %#x, expected %#x\n", Result, Expected);
    ok(IdleCount == 1, "%u WM_ENTERIDLE\n", IdleCount);
    ok(InitPopupCount == 2, "%u WM_INITMENUPOPUP\n", InitPopupCount);
    ok(InitPopupMenu == SubMenu, "WM_INITMENUPOPUP for %p, expected %p\n", InitPopupMenu, SubMenu);
    ok(SelectedId == LOWORD(Expected), "selected %#x\n", SelectedId);
}

static
VOID
TestSubMenu(
    _In_ HWND Window)
{
    HMENU Menu = CreatePopupMenu();
    HMENU SubMenu = CreatePopupMenu();
    MENUITEMINFOW Info = { sizeof(Info) };

    ok(AppendMenuW(Menu, MF_POPUP | MF_STRING, (UINT_PTR)SubMenu, L"Popup"), "AppendMenuW failed\n");
    ok(AppendMenuW(SubMenu, MF_STRING, ITEM_ID, L"Item"), "AppendMenuW failed\n");
    Track(Window, Menu, SubMenu, ITEM_ID);

    ok(DestroyMenu(SubMenu), "DestroyMenu failed, error %lu\n", GetLastError());
    ok(!IsMenu(SubMenu), "the submenu is still a menu\n");
    ok(GetMenuItemCount(SubMenu) == -1, "%d items\n", GetMenuItemCount(SubMenu));
    ok(!AppendMenuW(SubMenu, MF_STRING, 5, L"More"), "AppendMenuW succeeded\n");
    ok(!DestroyMenu(SubMenu), "DestroyMenu succeeded twice\n");
    Info.fMask = MIIM_SUBMENU | MIIM_FTYPE;
    ok(GetMenuItemInfoW(Menu, 0, TRUE, &Info), "GetMenuItemInfoW failed\n");
    ok(Info.hSubMenu == SubMenu, "submenu %p, expected %p\n", Info.hSubMenu, SubMenu);
    ok(GetSubMenu(Menu, 0) == SubMenu, "GetSubMenu %p, expected %p\n", GetSubMenu(Menu, 0), SubMenu);
    ok((GetMenuState(Menu, 0, MF_BYPOSITION) & MF_POPUP) != 0, "state %#x\n", GetMenuState(Menu, 0, MF_BYPOSITION));
    ok(GetMenuState(Menu, 0, MF_BYPOSITION) >> 8 == 1, "state %#x\n", GetMenuState(Menu, 0, MF_BYPOSITION));
    ok(GetMenuState(Menu, ITEM_ID, MF_BYCOMMAND) == 0, "item state %#x\n", GetMenuState(Menu, ITEM_ID, MF_BYCOMMAND));
    Track(Window, Menu, SubMenu, ITEM_ID);
    Track(Window, Menu, SubMenu, ITEM_ID);

    ok(DeleteMenu(Menu, 0, MF_BYPOSITION), "DeleteMenu failed, error %lu\n", GetLastError());
    ok(GetMenuItemCount(Menu) == 0, "%d items\n", GetMenuItemCount(Menu));
    ok(DestroyMenu(Menu), "DestroyMenu failed, error %lu\n", GetLastError());
}

static
VOID
TestWindowMenu(
    _In_ HWND Window)
{
    HMENU Menu = CreateMenu();
    MENUBARINFO Bar = { sizeof(Bar) };
    MENUITEMINFOW Info = { sizeof(Info) };

    ok(AppendMenuW(Menu, MF_STRING, ITEM_ID, L"&Test"), "AppendMenuW failed\n");
    ok(SetMenu(Window, Menu), "SetMenu failed, error %lu\n", GetLastError());
    ok(DestroyMenu(Menu), "DestroyMenu failed, error %lu\n", GetLastError());
    ok(!IsMenu(Menu), "the menu is still a menu\n");
    ok(GetMenu(Window) == Menu, "GetMenu %p, expected %p\n", GetMenu(Window), Menu);
    ok(DrawMenuBar(Window), "DrawMenuBar failed, error %lu\n", GetLastError());
    ok(GetMenuBarInfo(Window, OBJID_MENU, 1, &Bar), "GetMenuBarInfo failed, error %lu\n", GetLastError());
    ok(Bar.hMenu == Menu, "bar menu %p, expected %p\n", Bar.hMenu, Menu);
    ok(!IsRectEmpty(&Bar.rcBar), "the bar has no size\n");

    InitMenuCount = LoopCount = 0;
    SendMessageW(Window, WM_SYSCOMMAND, SC_KEYMENU, 0);
    ok(LoopCount == 1, "%u WM_ENTERMENULOOP\n", LoopCount);
    ok(InitMenuCount == 1, "%u WM_INITMENU\n", InitMenuCount);

    ok(SetMenu(Window, NULL), "SetMenu failed, error %lu\n", GetLastError());
    ok(GetMenu(Window) == NULL, "GetMenu %p\n", GetMenu(Window));
    ok(!GetMenuItemInfoW(Menu, 0, TRUE, &Info), "GetMenuItemInfoW succeeded\n");
    ok(!SetMenu(Window, Menu), "SetMenu took a menu that is gone\n");
}

START_TEST(DestroyedSubMenu)
{
    WNDCLASSW Class = { 0 };
    HWND Window;

    Class.lpfnWndProc = MenuProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DestroyedSubMenu";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    Window = CreateWindowExW(0, L"DestroyedSubMenu", L"menus", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 20, 20, 300, 200, NULL,
                             NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    TestSubMenu(Window);
    TestWindowMenu(Window);
    DestroyWindow(Window);
    UnregisterClassW(L"DestroyedSubMenu", NULL);
}
