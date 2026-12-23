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
BOOL
InsertItem(
    _In_ HWND List,
    _In_ INT Index)
{
    LVITEMW Item = { 0 };
    BOOL Inserted;

    Item.mask = LVIF_TEXT;
    Item.iItem = Index;
    Item.pszText = L"Item";
    Inserted = ListView_InsertItem(List, &Item) == Index;
    ok(Inserted, "Item %d could not be inserted\n", Index);
    return Inserted;
}

static
VOID
TestFirstPaint(
    _In_ HWND List,
    _In_ PCSTR Name)
{
    POINT Place = { 300, 200 }, Before[ITEM_COUNT], After;
    BOOL Done;
    INT Index;

    for (Index = 0; Index < ITEM_COUNT - 1; Index++)
    {
        if (!InsertItem(List, Index))
            return;
    }
    Done = SendMessageW(List, LVM_SETITEMPOSITION32, MOVED_ITEM, (LPARAM)&Place) != 0;
    ok(Done, "%s: the item could not be moved\n", Name);
    if (!Done || !InsertItem(List, ITEM_COUNT - 1))
        return;

    for (Index = 0; Index < ITEM_COUNT; Index++)
    {
        Done = ListView_GetItemPosition(List, Index, &Before[Index]);
        ok(Done, "%s: item %d has no position\n", Name, Index);
        if (!Done)
            return;
    }
    ok(Before[MOVED_ITEM].x == Place.x && Before[MOVED_ITEM].y == Place.y, "%s: the moved item is at (%ld,%ld) before the paint\n",
       Name, Before[MOVED_ITEM].x, Before[MOVED_ITEM].y);

    ok(GetUpdateRect(List, NULL, FALSE), "%s: the list was already painted\n", Name);
    ok(UpdateWindow(List), "%s: the list could not be painted\n", Name);
    ok(!GetUpdateRect(List, NULL, FALSE), "%s: the list was not painted\n", Name);

    for (Index = 0; Index < ITEM_COUNT; Index++)
    {
        Done = ListView_GetItemPosition(List, Index, &After);
        ok(Done, "%s: item %d has no position\n", Name, Index);
        if (!Done)
            return;
        ok(After.x == Before[Index].x && After.y == Before[Index].y, "%s: the paint moved item %d from (%ld,%ld) to (%ld,%ld)\n",
           Name, Index, Before[Index].x, Before[Index].y, After.x, After.y);
    }
}

START_TEST(ListViewFirstPaint)
{
    INITCOMMONCONTROLSEX Init = { sizeof(Init), ICC_LISTVIEW_CLASSES };
    HWND List;
    BOOL Emptied;

    ok(InitCommonControlsEx(&Init), "InitCommonControlsEx failed\n");
    List = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_POPUP | WS_VISIBLE | LVS_ICON, 0, 0, 640, 480,
                           NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(List != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!List)
        return;

    TestFirstPaint(List, "New list");
    Emptied = ListView_DeleteAllItems(List);
    ok(Emptied, "The items could not be deleted\n");
    if (Emptied)
        TestFirstPaint(List, "Emptied list");

    DestroyWindow(List);
}
