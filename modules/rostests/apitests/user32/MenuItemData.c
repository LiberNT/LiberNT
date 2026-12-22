/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test menu item data and string retrieval
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 *              Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include "precomp.h"

#ifdef _WIN64
#define DATA_ONE ((ULONG_PTR)0x8877665544332211ULL)
#define DATA_TWO ((ULONG_PTR)0x1122334488776655ULL)
#else
#define DATA_ONE ((ULONG_PTR)0x88776655)
#define DATA_TWO ((ULONG_PTR)0x44332211)
#endif

#define ITEM_ID 100

static ULONG_PTR MeasuredData;
static ULONG_PTR DrawnData;

static LRESULT CALLBACK
OwnerProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    switch (Msg)
    {
        case WM_MEASUREITEM:
        {
            MEASUREITEMSTRUCT *pmis = (MEASUREITEMSTRUCT *)lParam;

            if (pmis->CtlType == ODT_MENU && pmis->itemID == ITEM_ID)
            {
                MeasuredData = pmis->itemData;
                pmis->itemWidth = 40;
                pmis->itemHeight = 16;
                return TRUE;
            }
            break;
        }

        case WM_DRAWITEM:
        {
            DRAWITEMSTRUCT *pdis = (DRAWITEMSTRUCT *)lParam;

            if (pdis->CtlType == ODT_MENU && pdis->itemID == ITEM_ID)
            {
                DrawnData = pdis->itemData;
                return TRUE;
            }
            break;
        }
    }

    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static void
TestItemInfo(void)
{
    MENUITEMINFOW mii;
    HMENU hMenu;

    hMenu = CreatePopupMenu();
    ok(hMenu != NULL, "CreatePopupMenu failed: %lu\n", GetLastError());
    if (!hMenu)
        return;

    ZeroMemory(&mii, sizeof(mii));
    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_ID | MIIM_STRING | MIIM_DATA;
    mii.wID = ITEM_ID;
    mii.dwTypeData = L"Item";
    mii.dwItemData = DATA_ONE;
    ok(InsertMenuItemW(hMenu, 0, TRUE, &mii), "InsertMenuItemW failed: %lu\n", GetLastError());

    ZeroMemory(&mii, sizeof(mii));
    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_DATA;
    ok(GetMenuItemInfoW(hMenu, ITEM_ID, FALSE, &mii), "GetMenuItemInfoW failed: %lu\n", GetLastError());
    ok(mii.dwItemData == DATA_ONE, "Inserted data is %p\n", (PVOID)mii.dwItemData);

    ZeroMemory(&mii, sizeof(mii));
    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_DATA;
    mii.dwItemData = DATA_TWO;
    ok(SetMenuItemInfoW(hMenu, ITEM_ID, FALSE, &mii), "SetMenuItemInfoW failed: %lu\n", GetLastError());

    ZeroMemory(&mii, sizeof(mii));
    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_DATA;
    ok(GetMenuItemInfoW(hMenu, 0, TRUE, &mii), "GetMenuItemInfoW failed: %lu\n", GetLastError());
    ok(mii.dwItemData == DATA_TWO, "Updated data is %p\n", (PVOID)mii.dwItemData);

    DestroyMenu(hMenu);
}

static void
TestOwnerDraw(void)
{
    WNDCLASSW Class = { 0 };
    MENUITEMINFOW mii;
    HMENU hMenu;
    HWND hWnd;

    Class.lpfnWndProc = OwnerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    Class.lpszClassName = L"MenuItemDataOwner";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    hMenu = CreateMenu();
    ZeroMemory(&mii, sizeof(mii));
    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_ID | MIIM_FTYPE | MIIM_DATA;
    mii.fType = MFT_OWNERDRAW;
    mii.wID = ITEM_ID;
    mii.dwItemData = DATA_ONE;
    ok(InsertMenuItemW(hMenu, 0, TRUE, &mii), "InsertMenuItemW failed: %lu\n", GetLastError());

    hWnd = CreateWindowExW(0, L"MenuItemDataOwner", L"MenuItemData", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                           100, 100, 300, 200, NULL, hMenu, GetModuleHandleW(NULL), NULL);
    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (hWnd)
    {
        MeasuredData = 0;
        DrawnData = 0;
        DrawMenuBar(hWnd);
        RedrawWindow(hWnd, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
        ok(MeasuredData == DATA_ONE, "WM_MEASUREITEM data is %p\n", (PVOID)MeasuredData);
        ok(DrawnData == DATA_ONE, "WM_DRAWITEM data is %p\n", (PVOID)DrawnData);
        DestroyWindow(hWnd);
    }
    else
    {
        DestroyMenu(hMenu);
    }

    UnregisterClassW(L"MenuItemDataOwner", GetModuleHandleW(NULL));
}

static void
TestMenuStringErrors(void)
{
    WCHAR Text[32];
    CHAR AnsiText[32];
    HMENU Menu, Destroyed;
    DWORD Error;
    int Result;

    Menu = CreateMenu();
    ok(Menu != NULL, "CreateMenu failed with %lu\n", GetLastError());
    if (!Menu)
        return;
    ok(AppendMenuW(Menu, MF_STRING, 7, L"item"), "AppendMenuW failed with %lu\n", GetLastError());

    Destroyed = CreateMenu();
    ok(DestroyMenu(Destroyed), "DestroyMenu failed with %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Text[0] = L'x';
    Result = GetMenuStringW(Destroyed, 0, Text, ARRAYSIZE(Text), MF_BYPOSITION);
    Error = GetLastError();
    ok(Result == 0, "destroyed menu: GetMenuStringW returned %d\n", Result);
    ok(Error == ERROR_INVALID_PARAMETER, "destroyed menu: error %lu\n", Error);
    ok(Text[0] == 0, "destroyed menu: buffer was not cleared\n");

    SetLastError(0xdeadbeef);
    Result = GetMenuStringW(Menu, 5, Text, ARRAYSIZE(Text), MF_BYPOSITION);
    Error = GetLastError();
    ok(Result == 0, "missing position: GetMenuStringW returned %d\n", Result);
    ok(Error == ERROR_MENU_ITEM_NOT_FOUND, "missing position: error %lu\n", Error);

    SetLastError(0xdeadbeef);
    Result = GetMenuStringW(Menu, 99, Text, ARRAYSIZE(Text), MF_BYCOMMAND);
    Error = GetLastError();
    ok(Result == 0, "missing command: GetMenuStringW returned %d\n", Result);
    ok(Error == ERROR_MENU_ITEM_NOT_FOUND, "missing command: error %lu\n", Error);

    SetLastError(0xdeadbeef);
    Result = GetMenuStringW(Menu, 0, Text, ARRAYSIZE(Text), MF_BYPOSITION);
    Error = GetLastError();
    ok(Result == 4 && !lstrcmpW(Text, L"item"), "valid item: GetMenuStringW returned %d \"%ls\"\n", Result, Text);
    ok(Error == 0xdeadbeef, "valid item: error %lu\n", Error);

    SetLastError(0xdeadbeef);
    AnsiText[0] = 'x';
    Result = GetMenuStringA(Destroyed, 0, AnsiText, ARRAYSIZE(AnsiText), MF_BYPOSITION);
    Error = GetLastError();
    ok(Result == 0, "destroyed menu: GetMenuStringA returned %d\n", Result);
    ok(Error == ERROR_INVALID_PARAMETER, "destroyed ANSI menu: error %lu\n", Error);
    ok(AnsiText[0] == 0, "destroyed ANSI menu: buffer was not cleared\n");

    SetLastError(0xdeadbeef);
    Result = GetMenuStringA(Menu, 5, AnsiText, ARRAYSIZE(AnsiText), MF_BYPOSITION);
    Error = GetLastError();
    ok(Result == 0, "missing ANSI position: GetMenuStringA returned %d\n", Result);
    ok(Error == ERROR_MENU_ITEM_NOT_FOUND, "missing ANSI position: error %lu\n", Error);

    SetLastError(0xdeadbeef);
    Result = GetMenuStringA(Menu, 99, AnsiText, ARRAYSIZE(AnsiText), MF_BYCOMMAND);
    Error = GetLastError();
    ok(Result == 0, "missing ANSI command: GetMenuStringA returned %d\n", Result);
    ok(Error == ERROR_MENU_ITEM_NOT_FOUND, "missing ANSI command: error %lu\n", Error);

    SetLastError(0xdeadbeef);
    Result = GetMenuStringA(Menu, 0, AnsiText, ARRAYSIZE(AnsiText), MF_BYPOSITION);
    Error = GetLastError();
    ok(Result == 4 && !lstrcmpA(AnsiText, "item"), "valid item: GetMenuStringA returned %d \"%s\"\n", Result, AnsiText);
    ok(Error == 0xdeadbeef, "valid ANSI item: error %lu\n", Error);

    DestroyMenu(Menu);
}

START_TEST(MenuItemData)
{
    TestItemInfo();
    TestOwnerDraw();
    TestMenuStringErrors();
}
