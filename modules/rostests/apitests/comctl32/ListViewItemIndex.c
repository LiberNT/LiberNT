/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests the list view messages that take an LVITEMINDEX
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>

#define ITEM_COUNT 4
#define TEST_STATE (LVIS_SELECTED | LVIS_CUT)

static const INT Items[] = { -1, 0, 2, ITEM_COUNT - 1, ITEM_COUNT };
static const INT Groups[] = { -1, 0, 1, 7 };

static HWND
CreateList(HWND hParent, DWORD View, BOOL Grouped, BOOL OwnerData)
{
    LVCOLUMNW Column = {0};
    LVGROUP Group = {0};
    LVITEMW Item = {0};
    HWND hWnd;
    INT i;

    hWnd = CreateWindowExW(0, WC_LISTVIEWW, NULL,
                           WS_POPUP | LVS_REPORT | (OwnerData ? LVS_OWNERDATA : 0),
                           0, 0, 400, 300, hParent, NULL, NULL, NULL);
    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!hWnd)
        return NULL;

    Column.mask = LVCF_WIDTH | LVCF_TEXT;
    Column.pszText = (LPWSTR)L"Column";
    for (i = 0; i < 3; i++)
    {
        Column.cx = 80 + 10 * i;
        SendMessageW(hWnd, LVM_INSERTCOLUMNW, i, (LPARAM)&Column);
    }

    if (Grouped)
    {
        SendMessageW(hWnd, LVM_ENABLEGROUPVIEW, TRUE, 0);
        Group.cbSize = sizeof(Group);
        Group.mask = LVGF_HEADER | LVGF_GROUPID;
        Group.pszHeader = (LPWSTR)L"Group";
        for (i = 0; i < 2; i++)
        {
            Group.iGroupId = 10 + i;
            SendMessageW(hWnd, LVM_INSERTGROUP, -1, (LPARAM)&Group);
        }
    }

    if (OwnerData)
    {
        SendMessageW(hWnd, LVM_SETITEMCOUNT, ITEM_COUNT, 0);
    }
    else
    {
        Item.mask = LVIF_TEXT | (Grouped ? LVIF_GROUPID : 0);
        Item.pszText = (LPWSTR)L"Item";
        for (i = 0; i < ITEM_COUNT; i++)
        {
            Item.iItem = i;
            Item.iGroupId = 10 + (i & 1);
            SendMessageW(hWnd, LVM_INSERTITEMW, 0, (LPARAM)&Item);
        }
    }

    SendMessageW(hWnd, LVM_SETVIEW, View, 0);
    return hWnd;
}

static void
TestRect(HWND hWnd)
{
    LVITEMINDEX Index;
    RECT Rect, Expected;
    BOOL Result, ExpectedResult;
    UINT i, j;
    INT SubItem, Code;

    for (i = 1; i < _countof(Items); i++)
    {
        for (SubItem = 0; SubItem < 3; SubItem++)
        {
            for (Code = LVIR_BOUNDS; Code <= LVIR_LABEL; Code++)
            {
                SetRect(&Expected, Code, SubItem, 77, 88);
                ExpectedResult = (BOOL)SendMessageW(hWnd, LVM_GETSUBITEMRECT, Items[i], (LPARAM)&Expected);
                for (j = 0; j < _countof(Groups); j++)
                {
                    Index.iItem = Items[i];
                    Index.iGroup = Groups[j];
                    SetRect(&Rect, Code, SubItem, 77, 88);
                    Result = (BOOL)SendMessageW(hWnd, LVM_GETITEMINDEXRECT, (WPARAM)&Index, (LPARAM)&Rect);
                    ok(Result == ExpectedResult, "%d %d %d %d: got %d, expected %d\n",
                       Items[i], SubItem, Code, Groups[j], Result, ExpectedResult);
                    ok(EqualRect(&Rect, &Expected), "%d %d %d %d: got %ld,%ld,%ld,%ld, expected %ld,%ld,%ld,%ld\n",
                       Items[i], SubItem, Code, Groups[j], Rect.left, Rect.top, Rect.right, Rect.bottom,
                       Expected.left, Expected.top, Expected.right, Expected.bottom);
                }
            }
        }
    }

    Index.iItem = 0;
    Index.iGroup = 0;
    SetRect(&Rect, LVIR_BOUNDS, 0, 77, 88);
    ok_int((BOOL)SendMessageW(hWnd, LVM_GETITEMINDEXRECT, (WPARAM)&Index, (LPARAM)&Rect), TRUE);
    ok_int((BOOL)SendMessageW(hWnd, LVM_GETITEMINDEXRECT, (WPARAM)&Index, 0), FALSE);
    SetRect(&Rect, LVIR_BOUNDS, 0, 77, 88);
    ok_int((BOOL)SendMessageW(hWnd, LVM_GETITEMINDEXRECT, 0, (LPARAM)&Rect), FALSE);
}

static void
TestState(HWND hWnd)
{
    LVITEMINDEX Index;
    LVITEMW Item = {0};
    UINT i, j, State, Expected;
    BOOL Result;
    INT k;

    Item.stateMask = TEST_STATE;
    for (i = 0; i < _countof(Items); i++)
    {
        for (j = 0; j < _countof(Groups); j++)
        {
            Index.iItem = Items[i];
            Index.iGroup = Groups[j];
            Item.state = TEST_STATE;
            Result = (BOOL)SendMessageW(hWnd, LVM_SETITEMINDEXSTATE, (WPARAM)&Index, (LPARAM)&Item);
            ok(Result == (Items[i] < ITEM_COUNT), "%d %d: got %d\n", Items[i], Groups[j], Result);
            for (k = 0; k < ITEM_COUNT; k++)
            {
                State = (UINT)SendMessageW(hWnd, LVM_GETITEMSTATE, k, TEST_STATE);
                Expected = (Items[i] == -1 || Items[i] == k) ? TEST_STATE : 0;
                ok(State == Expected, "%d %d: item %d has state %x\n", Items[i], Groups[j], k, State);
            }
            Item.state = 0;
            SendMessageW(hWnd, LVM_SETITEMSTATE, -1, (LPARAM)&Item);
        }
    }

    Index.iItem = 0;
    Index.iGroup = 0;
    ok_int((BOOL)SendMessageW(hWnd, LVM_SETITEMINDEXSTATE, (WPARAM)&Index, 0), FALSE);
    ok_int((BOOL)SendMessageW(hWnd, LVM_SETITEMINDEXSTATE, 0, (LPARAM)&Item), FALSE);
}

START_TEST(ListViewItemIndex)
{
    DWORD View;
    INT Kind;
    HWND hParent, hWnd;

    hParent = CreateWindowExW(0, WC_STATICW, NULL, WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    ok(hParent != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!hParent)
        return;

    for (View = LV_VIEW_ICON; View <= LV_VIEW_TILE; View++)
    {
        for (Kind = 0; Kind < 3; Kind++)
        {
            winetest_push_context("view %lu kind %d", View, Kind);
            hWnd = CreateList(hParent, View, Kind == 1, Kind == 2);
            if (hWnd)
            {
                TestRect(hWnd);
                if (Kind != 2)
                    TestState(hWnd);
                DestroyWindow(hWnd);
            }
            winetest_pop_context();
        }
    }

    DestroyWindow(hParent);
}
