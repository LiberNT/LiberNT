/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test GetMenuBarInfo on the system menu, before and after its popup is destroyed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static BOOL QuerySystemMenuBar(HWND Window, LONG Item, MENUBARINFO *Info)
{
    ZeroMemory(Info, sizeof(*Info));
    Info->cbSize = sizeof(*Info);
    return GetMenuBarInfo(Window, OBJID_SYSMENU, Item, Info);
}

START_TEST(SystemMenuBarInfo)
{
    MENUBARINFO Info;
    HMENU Popup, Outer;
    BOOL Ret;
    HWND Window;

    Window = CreateWindowExW(0, L"Static", L"SystemMenuBarInfo", WS_OVERLAPPEDWINDOW,
                             10, 10, 200, 150, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!Window)
        return;

    Popup = GetSystemMenu(Window, FALSE);
    ok(Popup != NULL, "GetSystemMenu failed: %lu\n", GetLastError());

    Ret = QuerySystemMenuBar(Window, 0, &Info);
    ok(Ret, "GetMenuBarInfo for the system menu failed: %lu\n", GetLastError());
    Outer = Info.hMenu;
    ok(Outer != NULL && Outer != Popup, "GetMenuBarInfo returned %p, the popup is %p\n", Outer, Popup);
    ok(GetMenuItemCount(Outer) == 1, "the system menu has %d items\n", GetMenuItemCount(Outer));
    ok(GetSubMenu(Outer, 0) == Popup, "the system menu's item opens %p, the popup is %p\n", GetSubMenu(Outer, 0), Popup);

    Ret = QuerySystemMenuBar(Window, 1, &Info);
    ok(Ret && Info.hMenu == Outer, "GetMenuBarInfo for item 1 returned %d and %p\n", Ret, Info.hMenu);

    SetLastError(0xdeadbeef);
    Ret = QuerySystemMenuBar(Window, 2, &Info);
    ok(!Ret, "GetMenuBarInfo for item 2 of the system menu succeeded\n");
    ok(GetLastError() == 0xdeadbeef, "GetMenuBarInfo for item 2 set the last error to %lu\n", GetLastError());

    if (!Popup || !DestroyMenu(Popup))
    {
        skip("The system menu popup could not be destroyed\n");
    }
    else
    {
        Ret = QuerySystemMenuBar(Window, 0, &Info);
        ok(Ret && Info.hMenu == Outer, "after the popup was destroyed GetMenuBarInfo returned %d and %p\n", Ret, Info.hMenu);
        ok(IsMenu(Outer), "the system menu %p is gone with its popup\n", Outer);
    }

    DestroyWindow(Window);
}
