/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that icons placed before the first paint of a list view stay where they are
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>

#define ITEM_COUNT 4
#define MOVED_ITEM 1

static
VOID
InsertItem(
    _In_ HWND List,
    _In_ INT Index)
{
    LVITEMW Item = { 0 };

    Item.mask = LVIF_TEXT;
    Item.iItem = Index;
    Item.pszText = L"Item";
    ok(ListView_InsertItem(List, &Item) == Index, "Item %d could not be inserted\n", Index);
}

static
VOID
TestFirstPaint(
    _In_ HWND List,
    _In_ PCSTR Name)
{
    POINT Place = { 300, 200 }, Before[ITEM_COUNT], After;
    INT Index;

    for (Index = 0; Index < ITEM_COUNT - 1; Index++)
        InsertItem(List, Index);
    ok(SendMessageW(List, LVM_SETITEMPOSITION32, MOVED_ITEM, (LPARAM)&Place) != 0, "%s: the item could not be moved\n", Name);
    InsertItem(List, ITEM_COUNT - 1);

    for (Index = 0; Index < ITEM_COUNT; Index++)
        ok(ListView_GetItemPosition(List, Index, &Before[Index]), "%s: item %d has no position\n", Name, Index);
    ok(Before[MOVED_ITEM].x == Place.x && Before[MOVED_ITEM].y == Place.y, "%s: the moved item is at (%ld,%ld) before the paint\n",
       Name, Before[MOVED_ITEM].x, Before[MOVED_ITEM].y);

    ok(GetUpdateRect(List, NULL, FALSE), "%s: the list was already painted\n", Name);
    ok(UpdateWindow(List), "%s: the list could not be painted\n", Name);
    ok(!GetUpdateRect(List, NULL, FALSE), "%s: the list was not painted\n", Name);

    for (Index = 0; Index < ITEM_COUNT; Index++)
    {
        ok(ListView_GetItemPosition(List, Index, &After), "%s: item %d has no position\n", Name, Index);
        ok(After.x == Before[Index].x && After.y == Before[Index].y, "%s: the paint moved item %d from (%ld,%ld) to (%ld,%ld)\n",
           Name, Index, Before[Index].x, Before[Index].y, After.x, After.y);
    }
}

START_TEST(ListViewFirstPaint)
{
    INITCOMMONCONTROLSEX Init = { sizeof(Init), ICC_LISTVIEW_CLASSES };
    HWND List;

    ok(InitCommonControlsEx(&Init), "InitCommonControlsEx failed\n");
    List = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_POPUP | WS_VISIBLE | LVS_ICON, 0, 0, 640, 480,
                           NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(List != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!List)
        return;

    TestFirstPaint(List, "New list");
    ok(ListView_DeleteAllItems(List), "The items could not be deleted\n");
    TestFirstPaint(List, "Emptied list");

    DestroyWindow(List);
}
