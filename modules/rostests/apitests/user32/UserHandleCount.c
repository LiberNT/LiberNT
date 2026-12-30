/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a process can hold more than 4096 USER objects
 * COPYRIGHT:   Copyright 2026 Rivaldo Freitas de Carvalho <rivaldo.freitas.106@gmail.com>
 */

#include "precomp.h"

#define MENU_COUNT 5000

START_TEST(UserHandleCount)
{
    static HMENU Menus[MENU_COUNT];
    ULONG Count, Valid = 0, Destroyed = 0, Index;
    HWND Window;

    Count = 0;
    while (Count < MENU_COUNT)
    {
        SetLastError(0);
        Menus[Count] = CreateMenu();
        if (Menus[Count] == NULL)
            break;
        Count++;
    }

    ok(Count == MENU_COUNT, "created %lu menus, error %lu\n", Count, GetLastError());

    /* The table still has room for a window */
    SetLastError(0);
    Window = CreateWindowExW(0, L"Static", NULL, WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "window with %lu menus: error %lu\n", Count, GetLastError());
    if (Window != NULL)
        ok(DestroyWindow(Window), "DestroyWindow failed: error %lu\n", GetLastError());

    for (Index = 0; Index < Count; Index++)
    {
        if (IsMenu(Menus[Index]))
            Valid++;
    }
    ok(Valid == Count, "valid menus: %lu, expected %lu\n", Valid, Count);

    for (Index = 0; Index < Count; Index++)
    {
        if (DestroyMenu(Menus[Index]))
            Destroyed++;
    }
    ok(Destroyed == Count, "destroyed menus: %lu, expected %lu\n", Destroyed, Count);

    SetLastError(0);
    Menus[0] = CreateMenu();
    ok(Menus[0] != NULL, "creating a menu after destruction: error %lu\n", GetLastError());
    if (Menus[0] != NULL)
        DestroyMenu(Menus[0]);
}
