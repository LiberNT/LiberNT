/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that submenus are freed after their item was removed or deleted
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define ROUNDS 500

static HMENU AddSubMenu(HMENU hMenu)
{
    HMENU hSub = CreatePopupMenu();

    ok(hSub != NULL, "CreatePopupMenu failed: %lu\n", GetLastError());
    ok(AppendMenuW(hSub, MF_STRING, 1, L"Item"), "AppendMenuW failed: %lu\n", GetLastError());
    ok(AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hSub, L"Sub"), "AppendMenuW failed: %lu\n", GetLastError());
    return hSub;
}

static DWORD ObjectCount(VOID)
{
    return GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
}

START_TEST(RemoveSubMenu)
{
    MENUITEMINFOW Info = { sizeof(Info) };
    HMENU hMenu, hSub;
    DWORD Before, After;
    ULONG i;

    hMenu = CreatePopupMenu();
    ok(hMenu != NULL, "CreatePopupMenu failed: %lu\n", GetLastError());

    Before = ObjectCount();
    hSub = AddSubMenu(hMenu);
    After = ObjectCount();
    ok(After == Before + 1, "%lu objects, then %lu with a submenu\n", Before, After);
    ok(RemoveMenu(hMenu, 0, MF_BYPOSITION), "RemoveMenu failed: %lu\n", GetLastError());
    ok(IsMenu(hSub), "RemoveMenu destroyed the submenu\n");
    ok(GetMenuItemCount(hSub) == 1, "The submenu has %d items\n", GetMenuItemCount(hSub));
    ok(DestroyMenu(hSub), "DestroyMenu failed: %lu\n", GetLastError());
    ok(!IsMenu(hSub), "The submenu is still a menu\n");

    for (i = 0; i < ROUNDS; i++)
    {
        hSub = AddSubMenu(hMenu);
        RemoveMenu(hMenu, 0, MF_BYPOSITION);
        DestroyMenu(hSub);
    }
    After = ObjectCount();
    ok(After == Before, "RemoveMenu: %lu objects before, %lu after\n", Before, After);

    Before = ObjectCount();
    hSub = AddSubMenu(hMenu);
    ok(DeleteMenu(hMenu, 0, MF_BYPOSITION), "DeleteMenu failed: %lu\n", GetLastError());
    ok(!IsMenu(hSub), "DeleteMenu did not destroy the submenu\n");
    for (i = 0; i < ROUNDS; i++)
    {
        AddSubMenu(hMenu);
        DeleteMenu(hMenu, 0, MF_BYPOSITION);
    }
    After = ObjectCount();
    ok(After == Before, "DeleteMenu: %lu objects before, %lu after\n", Before, After);

    Before = ObjectCount();
    for (i = 0; i < ROUNDS; i++)
    {
        hSub = CreatePopupMenu();
        AddSubMenu(hSub);
        DestroyMenu(hSub);
    }
    After = ObjectCount();
    ok(After == Before, "DestroyMenu: %lu objects before, %lu after\n", Before, After);

    Before = ObjectCount();
    for (i = 0; i < ROUNDS; i++)
    {
        hSub = AddSubMenu(hMenu);
        DestroyMenu(hSub);
        RemoveMenu(hMenu, 0, MF_BYPOSITION);
    }
    After = ObjectCount();
    ok(After == Before, "DestroyMenu, then RemoveMenu: %lu objects before, %lu after\n", Before, After);
    ok(GetMenuItemCount(hMenu) == 0, "The menu has %d items left\n", GetMenuItemCount(hMenu));

    Before = ObjectCount();
    Info.fMask = MIIM_SUBMENU;
    for (i = 0; i < ROUNDS; i++)
    {
        hSub = AddSubMenu(hMenu);
        DestroyMenu(hSub);
        Info.hSubMenu = (i & 1) ? CreatePopupMenu() : NULL;
        ok(SetMenuItemInfoW(hMenu, 0, TRUE, &Info), "SetMenuItemInfoW failed: %lu\n", GetLastError());
        DeleteMenu(hMenu, 0, MF_BYPOSITION);
    }
    After = ObjectCount();
    ok(After == Before, "DestroyMenu, then SetMenuItemInfo: %lu objects before, %lu after\n", Before, After);

    ok(DestroyMenu(hMenu), "DestroyMenu failed: %lu\n", GetLastError());
}
