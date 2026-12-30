/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests list view groups
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>
#include <stdio.h>

static HWND
CreateList(DWORD Style)
{
    LVCOLUMNW Column = {0};
    HWND hWnd;

    hWnd = CreateWindowExW(0, WC_LISTVIEWW, NULL, WS_POPUP | Style,
                           0, 0, 300, 400, NULL, NULL, NULL, NULL);
    if (!hWnd)
        return NULL;
    Column.mask = LVCF_WIDTH | LVCF_TEXT;
    Column.cx = 200;
    Column.pszText = (LPWSTR)L"Name";
    SendMessageW(hWnd, LVM_INSERTCOLUMNW, 0, (LPARAM)&Column);
    return hWnd;
}

static LRESULT
InsertGroup(HWND hWnd, INT Index, INT Id, LPCWSTR Header)
{
    LVGROUP Group = {0};

    Group.cbSize = sizeof(Group);
    Group.mask = LVGF_HEADER | LVGF_GROUPID;
    Group.pszHeader = (LPWSTR)Header;
    Group.iGroupId = Id;
    return SendMessageW(hWnd, LVM_INSERTGROUP, (WPARAM)Index, (LPARAM)&Group);
}

static LRESULT
InsertItem(HWND hWnd, INT Index, INT GroupId, LPCWSTR Text)
{
    LVITEMW Item = {0};

    Item.mask = LVIF_TEXT | LVIF_GROUPID;
    Item.iItem = Index;
    Item.iGroupId = GroupId;
    Item.pszText = (LPWSTR)Text;
    return SendMessageW(hWnd, LVM_INSERTITEMW, 0, (LPARAM)&Item);
}

static INT
ItemGroup(HWND hWnd, INT Index)
{
    LVITEMW Item = {0};

    Item.mask = LVIF_GROUPID;
    Item.iItem = Index;
    Item.iGroupId = 12345;
    if (!SendMessageW(hWnd, LVM_GETITEMW, 0, (LPARAM)&Item))
        return -12345;
    return Item.iGroupId;
}

static BOOL
ItemRect(HWND hWnd, INT Index, RECT *Rect)
{
    SetRectEmpty(Rect);
    Rect->left = LVIR_BOUNDS;
    return (BOOL)SendMessageW(hWnd, LVM_GETITEMRECT, Index, (LPARAM)Rect);
}

static BOOL
GroupRect(HWND hWnd, INT Id, LONG Type, RECT *Rect)
{
    SetRectEmpty(Rect);
    Rect->top = Type;
    return (BOOL)SendMessageW(hWnd, LVM_GETGROUPRECT, Id, (LPARAM)Rect);
}

static void
TestEnable(void)
{
    HWND hWnd = CreateList(LVS_REPORT);

    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!hWnd)
        return;
    ok_long((LONG)SendMessageW(hWnd, LVM_ISGROUPVIEWENABLED, 0, 0), FALSE);
    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPCOUNT, 0, 0), 0);
    ok_long((LONG)SendMessageW(hWnd, LVM_ENABLEGROUPVIEW, TRUE, 0), 1);
    ok_long((LONG)SendMessageW(hWnd, LVM_ISGROUPVIEWENABLED, 0, 0), TRUE);
    ok_long((LONG)SendMessageW(hWnd, LVM_ENABLEGROUPVIEW, TRUE, 0), 0);
    ok_long((LONG)SendMessageW(hWnd, LVM_ENABLEGROUPVIEW, FALSE, 0), 1);
    ok_long((LONG)SendMessageW(hWnd, LVM_ISGROUPVIEWENABLED, 0, 0), FALSE);
    ok_long((LONG)SendMessageW(hWnd, LVM_ENABLEGROUPVIEW, FALSE, 0), 0);
    DestroyWindow(hWnd);

    hWnd = CreateList(LVS_LIST);
    if (hWnd)
    {
        ok_long((LONG)SendMessageW(hWnd, LVM_ENABLEGROUPVIEW, TRUE, 0), 1);
        ok_long((LONG)SendMessageW(hWnd, LVM_ISGROUPVIEWENABLED, 0, 0), TRUE);
        DestroyWindow(hWnd);
    }
}

static void
TestInsertQuery(void)
{
    LVGROUP Group;
    WCHAR Buffer[64];
    HWND hWnd = CreateList(LVS_REPORT);

    if (!hWnd)
        return;

    ok_long((LONG)InsertGroup(hWnd, -1, 10, L"Ten"), 0);
    ok_long((LONG)InsertGroup(hWnd, -1, 20, L"Twenty"), 1);
    ok_long((LONG)InsertGroup(hWnd, 0, 30, L"Thirty"), 0);
    ok_long((LONG)InsertGroup(hWnd, 100, 40, L"Forty"), 3);
    ok_long((LONG)InsertGroup(hWnd, -1, 10, L"Duplicate"), 4);
    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPCOUNT, 0, 0), 5);

    ZeroMemory(&Group, sizeof(Group));
    Group.cbSize = sizeof(Group);
    Group.mask = LVGF_HEADER;
    Group.pszHeader = (LPWSTR)L"No id";
    ok_long((LONG)SendMessageW(hWnd, LVM_INSERTGROUP, (WPARAM)-1, (LPARAM)&Group), -1);

    ZeroMemory(&Group, sizeof(Group));
    Group.cbSize = 4;
    Group.mask = LVGF_GROUPID;
    Group.iGroupId = 50;
    ok_long((LONG)SendMessageW(hWnd, LVM_INSERTGROUP, (WPARAM)-1, (LPARAM)&Group), -1);
    ok_long((LONG)SendMessageW(hWnd, LVM_INSERTGROUP, (WPARAM)-1, 0), -1);

    ok_long((LONG)SendMessageW(hWnd, LVM_HASGROUP, 10, 0), TRUE);
    ok_long((LONG)SendMessageW(hWnd, LVM_HASGROUP, 30, 0), TRUE);
    ok_long((LONG)SendMessageW(hWnd, LVM_HASGROUP, 50, 0), FALSE);

    ZeroMemory(&Group, sizeof(Group));
    Group.cbSize = sizeof(Group);
    Group.mask = LVGF_HEADER | LVGF_GROUPID | LVGF_STATE | LVGF_ALIGN;
    Group.stateMask = (UINT)-1;
    Group.pszHeader = Buffer;
    Group.cchHeader = _countof(Buffer);
    Buffer[0] = 0;
    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPINFO, 20, (LPARAM)&Group), 20);
    ok_long(Group.iGroupId, 20);
    ok(!wcscmp(Buffer, L"Twenty"), "header %ls\n", Buffer);
    ok_long(Group.state, LVGS_NORMAL);
    trace("default align %#x\n", Group.uAlign);
    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPINFO, 99, (LPARAM)&Group), -1);

    ZeroMemory(&Group, sizeof(Group));
    Group.cbSize = LVGROUP_V5_SIZE;
    Group.mask = LVGF_HEADER | LVGF_GROUPID;
    Group.pszHeader = Buffer;
    Group.cchHeader = _countof(Buffer);
    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPINFO, 30, (LPARAM)&Group), 30);
    ok(!wcscmp(Buffer, L"Thirty"), "header %ls\n", Buffer);

    ZeroMemory(&Group, sizeof(Group));
    Group.cbSize = sizeof(Group);
    Group.mask = LVGF_HEADER;
    Group.pszHeader = Buffer;
    Group.cchHeader = 4;
    wcscpy(Buffer, L"XXXXXXXX");
    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPINFO, 20, (LPARAM)&Group), 20);
    ok(!wcscmp(Buffer, L"Twe"), "truncated header %ls\n", Buffer);

    ZeroMemory(&Group, sizeof(Group));
    Group.cbSize = sizeof(Group);
    Group.mask = LVGF_GROUPID;
    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPINFOBYINDEX, 0, (LPARAM)&Group), TRUE);
    ok_long(Group.iGroupId, 30);
    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPINFOBYINDEX, 1, (LPARAM)&Group), TRUE);
    ok_long(Group.iGroupId, 10);
    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPINFOBYINDEX, 3, (LPARAM)&Group), TRUE);
    ok_long(Group.iGroupId, 40);
    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPINFOBYINDEX, 4, (LPARAM)&Group), TRUE);
    ok_long(Group.iGroupId, 10);
    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPINFOBYINDEX, 5, (LPARAM)&Group), FALSE);

    ZeroMemory(&Group, sizeof(Group));
    Group.cbSize = sizeof(Group);
    Group.mask = LVGF_HEADER;
    Group.pszHeader = (LPWSTR)L"Renamed";
    ok_long((LONG)SendMessageW(hWnd, LVM_SETGROUPINFO, 20, (LPARAM)&Group), 20);
    ok_long((LONG)SendMessageW(hWnd, LVM_SETGROUPINFO, 99, (LPARAM)&Group), -1);
    Group.mask = LVGF_HEADER;
    Group.pszHeader = Buffer;
    Group.cchHeader = _countof(Buffer);
    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPINFO, 20, (LPARAM)&Group), 20);
    ok(!wcscmp(Buffer, L"Renamed"), "renamed header %ls\n", Buffer);

    ZeroMemory(&Group, sizeof(Group));
    Group.cbSize = sizeof(Group);
    Group.mask = LVGF_GROUPID;
    Group.iGroupId = 25;
    ok_long((LONG)SendMessageW(hWnd, LVM_SETGROUPINFO, 20, (LPARAM)&Group), 20);
    ok_long((LONG)SendMessageW(hWnd, LVM_HASGROUP, 20, 0), FALSE);
    ok_long((LONG)SendMessageW(hWnd, LVM_HASGROUP, 25, 0), TRUE);

    ok_long((LONG)SendMessageW(hWnd, LVM_REMOVEGROUP, 10, 0), 1);
    ok_long((LONG)SendMessageW(hWnd, LVM_REMOVEGROUP, 10, 0), 3);
    ok_long((LONG)SendMessageW(hWnd, LVM_REMOVEGROUP, 10, 0), -1);
    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPCOUNT, 0, 0), 3);
    SendMessageW(hWnd, LVM_REMOVEALLGROUPS, 0, 0);
    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPCOUNT, 0, 0), 0);
    ok_long((LONG)SendMessageW(hWnd, LVM_HASGROUP, 30, 0), FALSE);
    DestroyWindow(hWnd);
}

static void
TestItems(void)
{
    LVGROUP Group;
    LVITEMW Item;
    HWND hWnd = CreateList(LVS_REPORT);

    if (!hWnd)
        return;

    ok_long((LONG)InsertItem(hWnd, 0, 1, L"before groups"), -1);
    ok_long((LONG)SendMessageW(hWnd, LVM_GETITEMCOUNT, 0, 0), 0);

    InsertGroup(hWnd, -1, 1, L"One");
    InsertGroup(hWnd, -1, 2, L"Two");
    ok_long((LONG)InsertItem(hWnd, 0, 1, L"a"), 0);
    ok_long((LONG)InsertItem(hWnd, 1, 2, L"b"), 1);
    ok_long((LONG)InsertItem(hWnd, 2, 1, L"c"), 2);
    ok_long((LONG)InsertItem(hWnd, 3, 7, L"unknown"), -1);
    ZeroMemory(&Item, sizeof(Item));
    Item.mask = LVIF_TEXT;
    Item.iItem = 3;
    Item.pszText = (LPWSTR)L"plain";
    ok_long((LONG)SendMessageW(hWnd, LVM_INSERTITEMW, 0, (LPARAM)&Item), 3);
    ok_long(ItemGroup(hWnd, 0), 1);
    ok_long(ItemGroup(hWnd, 1), 2);
    ok_long(ItemGroup(hWnd, 2), 1);
    ok_long(ItemGroup(hWnd, 3), I_GROUPIDNONE);

    ZeroMemory(&Item, sizeof(Item));
    Item.mask = LVIF_GROUPID;
    Item.iItem = 2;
    Item.iGroupId = 2;
    ok_long((LONG)SendMessageW(hWnd, LVM_SETITEMW, 0, (LPARAM)&Item), TRUE);
    ok_long(ItemGroup(hWnd, 2), 2);
    Item.iGroupId = 9;
    ok_long((LONG)SendMessageW(hWnd, LVM_SETITEMW, 0, (LPARAM)&Item), TRUE);
    ok_long(ItemGroup(hWnd, 2), I_GROUPIDNONE);
    Item.iGroupId = 2;
    ok_long((LONG)SendMessageW(hWnd, LVM_SETITEMW, 0, (LPARAM)&Item), TRUE);
    ok_long(ItemGroup(hWnd, 2), 2);

    ZeroMemory(&Group, sizeof(Group));
    Group.cbSize = sizeof(Group);
    Group.mask = LVGF_ITEMS;
    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPINFO, 2, (LPARAM)&Group), 2);
    ok_long((LONG)Group.cItems, 2);
    ok_long(Group.iFirstItem, 1);
    Group.mask = LVGF_ITEMS;
    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPINFO, 1, (LPARAM)&Group), 1);
    ok_long((LONG)Group.cItems, 1);
    ok_long(Group.iFirstItem, 0);

    SendMessageW(hWnd, LVM_MOVEITEMTOGROUP, 0, 2);
    ok_long(ItemGroup(hWnd, 0), 1);

    ok_long((LONG)SendMessageW(hWnd, LVM_REMOVEGROUP, 2, 0), 1);
    ok_long((LONG)SendMessageW(hWnd, LVM_GETITEMCOUNT, 0, 0), 4);
    ok_long(ItemGroup(hWnd, 1), I_GROUPIDNONE);
    ok_long(ItemGroup(hWnd, 0), 1);
    DestroyWindow(hWnd);
}

static void
TestLayout(void)
{
    RECT A, B, C, Header, Whole, Label, Collapsed;
    HWND hWnd = CreateList(LVS_REPORT | LVS_NOCOLUMNHEADER);
    LVGROUP Group;

    if (!hWnd)
        return;

    InsertGroup(hWnd, -1, 1, L"First");
    InsertGroup(hWnd, -1, 2, L"Second");
    InsertItem(hWnd, 0, 2, L"in second");
    InsertItem(hWnd, 1, 1, L"in first");
    InsertItem(hWnd, 2, 1, L"in first too");

    ok(ItemRect(hWnd, 0, &A), "rect 0 without groups\n");
    ok(ItemRect(hWnd, 1, &B), "rect 1 without groups\n");
    ok(A.top < B.top, "without groups item 0 (%ld) is above item 1 (%ld)\n", A.top, B.top);
    ok(GroupRect(hWnd, 1, LVGGR_HEADER, &Header), "group rect without group view\n");
    trace("header without group view %ld,%ld,%ld,%ld\n", Header.left, Header.top, Header.right, Header.bottom);

    SendMessageW(hWnd, LVM_ENABLEGROUPVIEW, TRUE, 0);
    ok(ItemRect(hWnd, 0, &A), "rect 0 with groups\n");
    ok(ItemRect(hWnd, 1, &B), "rect 1 with groups\n");
    ok(ItemRect(hWnd, 2, &C), "rect 2 with groups\n");
    ok(B.top < C.top, "first group items keep their order: %ld %ld\n", B.top, C.top);
    ok(C.top < A.top, "the second group follows the first: %ld %ld\n", C.top, A.top);
    ok(B.top > 0, "a header is above the first item: %ld\n", B.top);

    ok(GroupRect(hWnd, 1, LVGGR_HEADER, &Header), "header rect\n");
    ok(GroupRect(hWnd, 1, LVGGR_GROUP, &Whole), "group rect\n");
    ok(GroupRect(hWnd, 1, LVGGR_LABEL, &Label), "label rect\n");
    ok(Header.bottom <= B.top, "header %ld..%ld above item %ld\n", Header.top, Header.bottom, B.top);
    ok(Whole.top == Header.top, "group starts at its header: %ld %ld\n", Whole.top, Header.top);
    ok(Whole.bottom >= C.bottom, "group %ld covers its last item %ld\n", Whole.bottom, C.bottom);
    ok(Label.left >= Header.left && Label.right <= Header.right, "label inside header\n");
    trace("header %ld,%ld,%ld,%ld group %ld,%ld,%ld,%ld label %ld,%ld,%ld,%ld\n",
          Header.left, Header.top, Header.right, Header.bottom,
          Whole.left, Whole.top, Whole.right, Whole.bottom,
          Label.left, Label.top, Label.right, Label.bottom);
    trace("items %ld,%ld,%ld,%ld %ld,%ld,%ld,%ld second group item %ld,%ld,%ld,%ld\n",
          B.left, B.top, B.right, B.bottom, C.left, C.top, C.right, C.bottom, A.left, A.top, A.right, A.bottom);
    ok(!GroupRect(hWnd, 9, LVGGR_HEADER, &Collapsed), "rect of a missing group\n");

    ZeroMemory(&Group, sizeof(Group));
    Group.cbSize = sizeof(Group);
    Group.mask = LVGF_STATE;
    Group.stateMask = LVGS_COLLAPSIBLE | LVGS_COLLAPSED;
    Group.state = LVGS_COLLAPSIBLE | LVGS_COLLAPSED;
    ok_long((LONG)SendMessageW(hWnd, LVM_SETGROUPINFO, 1, (LPARAM)&Group), 1);
    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPSTATE, 1, LVGS_COLLAPSED | LVGS_COLLAPSIBLE),
            LVGS_COLLAPSED | LVGS_COLLAPSIBLE);
    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPSTATE, 1, LVGS_COLLAPSED), LVGS_COLLAPSED);
    ok(GroupRect(hWnd, 1, LVGGR_GROUP, &Collapsed), "collapsed group rect\n");
    ok_long(Collapsed.bottom - Collapsed.top, Whole.bottom - Whole.top);
    ok(GroupRect(hWnd, 1, LVGGR_HEADER, &Collapsed), "collapsed header rect\n");
    trace("collapsed header %ld,%ld,%ld,%ld\n", Collapsed.left, Collapsed.top, Collapsed.right, Collapsed.bottom);
    ok(ItemRect(hWnd, 0, &C), "rect 0 after collapse\n");
    ok(C.top < A.top, "second group moves up after collapse: %ld %ld\n", C.top, A.top);

    Group.stateMask = LVGS_COLLAPSED;
    Group.state = 0;
    SendMessageW(hWnd, LVM_SETGROUPINFO, 1, (LPARAM)&Group);
    ok(ItemRect(hWnd, 0, &C), "rect 0 after expand\n");
    ok_long(C.top, A.top);

    Group.stateMask = LVGS_HIDDEN;
    Group.state = LVGS_HIDDEN;
    SendMessageW(hWnd, LVM_SETGROUPINFO, 2, (LPARAM)&Group);
    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPSTATE, 2, LVGS_HIDDEN), LVGS_HIDDEN);
    Group.state = 0;
    SendMessageW(hWnd, LVM_SETGROUPINFO, 2, (LPARAM)&Group);

    Group.stateMask = LVGS_FOCUSED;
    Group.state = LVGS_FOCUSED;
    ok_long((LONG)SendMessageW(hWnd, LVM_GETFOCUSEDGROUP, 0, 0), -1);
    SendMessageW(hWnd, LVM_SETGROUPINFO, 2, (LPARAM)&Group);
    ok_long((LONG)SendMessageW(hWnd, LVM_GETFOCUSEDGROUP, 0, 0), 1);

    DestroyWindow(hWnd);
}

static void
TestHitTest(void)
{
    LVHITTESTINFO Hit;
    RECT Header, Item;
    HWND hWnd = CreateList(LVS_REPORT | LVS_NOCOLUMNHEADER);
    LRESULT Result;

    if (!hWnd)
        return;

    InsertGroup(hWnd, -1, 5, L"Hit");
    InsertGroup(hWnd, -1, 9, L"Second");
    InsertItem(hWnd, 0, 5, L"target");
    InsertItem(hWnd, 1, 9, L"other");
    SendMessageW(hWnd, LVM_ENABLEGROUPVIEW, TRUE, 0);
    if (!GroupRect(hWnd, 5, LVGGR_HEADER, &Header) || !ItemRect(hWnd, 0, &Item))
    {
        skip("no group rectangles\n");
        DestroyWindow(hWnd);
        return;
    }

    ZeroMemory(&Hit, sizeof(Hit));
    Hit.iGroup = -7;
    Hit.pt.x = (Header.left + Header.right) / 2;
    Hit.pt.y = (Header.top + Header.bottom) / 2;
    Result = SendMessageW(hWnd, LVM_HITTEST, (WPARAM)-1, (LPARAM)&Hit);
    ok_long((LONG)Result, 5);
    ok(Hit.flags & LVHT_EX_GROUP_HEADER, "header hit flags %#x\n", Hit.flags);
    ok_long(Hit.iGroup, 0);
    ok_long(Hit.iItem, 5);

    if (GroupRect(hWnd, 9, LVGGR_HEADER, &Header))
    {
        ZeroMemory(&Hit, sizeof(Hit));
        Hit.iGroup = -7;
        Hit.pt.x = Header.left + 2;
        Hit.pt.y = (Header.top + Header.bottom) / 2;
        Result = SendMessageW(hWnd, LVM_HITTEST, (WPARAM)-1, (LPARAM)&Hit);
        ok_long((LONG)Result, 9);
        ok(Hit.flags & LVHT_EX_GROUP_HEADER, "second header hit flags %#x\n", Hit.flags);
        ok_long(Hit.iGroup, 0);
    }

    ZeroMemory(&Hit, sizeof(Hit));
    Hit.iGroup = -7;
    Hit.pt.x = Item.left + 4;
    Hit.pt.y = (Item.top + Item.bottom) / 2;
    Result = SendMessageW(hWnd, LVM_HITTEST, (WPARAM)-1, (LPARAM)&Hit);
    ok_long((LONG)Result, 0);
    ok(Hit.flags & LVHT_ONITEM, "item hit flags %#x\n", Hit.flags);
    ok_long(Hit.iGroup, 0);
    DestroyWindow(hWnd);
}

static INT CALLBACK
CompareDescending(INT Id1, INT Id2, VOID *Context)
{
    ok(Context == (VOID *)0x1234, "context %p\n", Context);
    return Id2 - Id1;
}

static void
TestSort(void)
{
    LVINSERTGROUPSORTED Sorted;
    LVGROUP Group;
    HWND hWnd = CreateList(LVS_REPORT);
    LRESULT Result;

    if (!hWnd)
        return;

    InsertGroup(hWnd, -1, 1, L"1");
    InsertGroup(hWnd, -1, 3, L"3");
    InsertGroup(hWnd, -1, 2, L"2");
    Result = SendMessageW(hWnd, LVM_SORTGROUPS, (WPARAM)CompareDescending, (LPARAM)0x1234);
    ok_long((LONG)Result, 1);
    ZeroMemory(&Group, sizeof(Group));
    Group.cbSize = sizeof(Group);
    Group.mask = LVGF_GROUPID;
    SendMessageW(hWnd, LVM_GETGROUPINFOBYINDEX, 0, (LPARAM)&Group);
    ok_long(Group.iGroupId, 3);
    SendMessageW(hWnd, LVM_GETGROUPINFOBYINDEX, 2, (LPARAM)&Group);
    ok_long(Group.iGroupId, 1);

    ZeroMemory(&Sorted, sizeof(Sorted));
    Sorted.pfnGroupCompare = CompareDescending;
    Sorted.pvData = (VOID *)0x1234;
    Sorted.lvGroup.cbSize = sizeof(Sorted.lvGroup);
    Sorted.lvGroup.mask = LVGF_GROUPID | LVGF_HEADER;
    Sorted.lvGroup.iGroupId = 4;
    Sorted.lvGroup.pszHeader = (LPWSTR)L"4";
    Result = SendMessageW(hWnd, LVM_INSERTGROUPSORTED, (WPARAM)&Sorted, 0);
    ok_long((LONG)Result, 0);
    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPCOUNT, 0, 0), 4);
    SendMessageW(hWnd, LVM_GETGROUPINFOBYINDEX, 0, (LPARAM)&Group);
    ok_long(Group.iGroupId, 4);

    Sorted.lvGroup.iGroupId = 0;
    Sorted.lvGroup.pszHeader = (LPWSTR)L"0";
    Result = SendMessageW(hWnd, LVM_INSERTGROUPSORTED, (WPARAM)&Sorted, 0);
    ok_long((LONG)Result, 4);
    SendMessageW(hWnd, LVM_GETGROUPINFOBYINDEX, 4, (LPARAM)&Group);
    ok_long(Group.iGroupId, 0);

    Result = SendMessageW(hWnd, LVM_MOVEGROUP, 4, 3);
    ok_long((LONG)Result, 0);
    SendMessageW(hWnd, LVM_GETGROUPINFOBYINDEX, 0, (LPARAM)&Group);
    ok_long(Group.iGroupId, 4);
    DestroyWindow(hWnd);
}

static void
TestMetrics(void)
{
    LVGROUPMETRICS Metrics;
    HWND hWnd = CreateList(LVS_REPORT);

    if (!hWnd)
        return;

    ZeroMemory(&Metrics, sizeof(Metrics));
    Metrics.cbSize = sizeof(Metrics);
    Metrics.mask = LVGMF_BORDERSIZE;
    SendMessageW(hWnd, LVM_GETGROUPMETRICS, 0, (LPARAM)&Metrics);
    ok_long((LONG)Metrics.Left, 0);
    ok_long((LONG)Metrics.Top, 12);
    ok_long((LONG)Metrics.Right, 0);
    ok_long((LONG)Metrics.Bottom, 0);

    Metrics.mask = LVGMF_BORDERSIZE;
    Metrics.Left = 3;
    Metrics.Top = 4;
    Metrics.Right = 5;
    Metrics.Bottom = 6;
    SendMessageW(hWnd, LVM_SETGROUPMETRICS, 0, (LPARAM)&Metrics);
    ZeroMemory(&Metrics, sizeof(Metrics));
    Metrics.cbSize = sizeof(Metrics);
    Metrics.mask = LVGMF_BORDERSIZE;
    SendMessageW(hWnd, LVM_GETGROUPMETRICS, 0, (LPARAM)&Metrics);
    ok_long((LONG)Metrics.Left, 3);
    ok_long((LONG)Metrics.Top, 4);
    ok_long((LONG)Metrics.Right, 5);
    ok_long((LONG)Metrics.Bottom, 6);
    DestroyWindow(hWnd);
}

static ULONG
CountInk(HWND hWnd, const RECT *Rect)
{
    BITMAPINFO Info = {{sizeof(BITMAPINFOHEADER), 300, -400, 1, 32, BI_RGB}};
    DWORD *Bits = NULL, Background;
    HBITMAP Bitmap;
    HDC Dc;
    ULONG Count = 0;
    LONG x, y;

    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (VOID **)&Bits, NULL, 0);
    if (!Bitmap)
    {
        DeleteDC(Dc);
        return 0;
    }
    SelectObject(Dc, Bitmap);
    SendMessageW(hWnd, WM_PRINTCLIENT, (WPARAM)Dc, PRF_CLIENT | PRF_ERASEBKGND);
    GdiFlush();
    Background = Bits[399 * 300 + 299] & 0xffffff;
    for (y = max(Rect->top, 0); y < min(Rect->bottom, 400); y++)
        for (x = max(Rect->left, 0); x < min(Rect->right, 300); x++)
            if ((Bits[y * 300 + x] & 0xffffff) != Background)
                Count++;
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    return Count;
}

static void
TestPaint(void)
{
    RECT Header;
    HWND hWnd = CreateList(LVS_REPORT | LVS_NOCOLUMNHEADER);

    if (!hWnd)
        return;

    InsertGroup(hWnd, -1, 1, L"Painted header");
    InsertItem(hWnd, 0, 1, L"item");
    SendMessageW(hWnd, LVM_ENABLEGROUPVIEW, TRUE, 0);
    if (GroupRect(hWnd, 1, LVGGR_HEADER, &Header))
        ok(CountInk(hWnd, &Header) > 20, "the group header is painted\n");
    else
        ok(FALSE, "no header rect\n");
    DestroyWindow(hWnd);
}

START_TEST(ListViewGroups)
{
    InitCommonControls();

    TestEnable();
    TestInsertQuery();
    TestItems();
    TestLayout();
    TestHitTest();
    TestSort();
    TestMetrics();
    TestPaint();
}

static UINT TileChanging;
static UINT TileChanged;
static UINT TileRequests;
static UINT *TileColumnsOutput;
static INT *TileFormatsOutput;

static LRESULT CALLBACK TileColumnParentProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_NOTIFYFORMAT)
        return NFR_UNICODE;
    if (message == WM_NOTIFY)
    {
        NMHDR *header = (NMHDR *)lParam;
        if (header->code == LVN_ITEMCHANGING)
            TileChanging = ((NMLISTVIEW *)header)->uChanged;
        else if (header->code == LVN_ITEMCHANGED)
            TileChanged = ((NMLISTVIEW *)header)->uChanged;
        else if (header->code == LVN_GETDISPINFOW)
        {
            LVITEMW *item = &((NMLVDISPINFOW *)header)->item;
            ++TileRequests;
            if ((item->mask & LVIF_COLUMNS) && item->cColumns >= 2 && item->puColumns)
            {
                ok(item->puColumns != TileColumnsOutput, "The callback received the caller's column buffer\n");
                item->puColumns[0] = 3;
                item->puColumns[1] = 1;
                if ((item->mask & LVIF_COLFMT) && item->piColFmt)
                {
                    ok(item->piColFmt != TileFormatsOutput, "The callback received the caller's format buffer\n");
                    item->piColFmt[0] = LVCFMT_FILL;
                    item->piColFmt[1] = LVCFMT_LINE_BREAK;
                }
            }
            item->cColumns = 2;
        }
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

static void TestTileColumnNotifications(void)
{
    const WCHAR name[] = L"ListViewTileColumnParent";
    WNDCLASSW cls = {0};
    cls.lpfnWndProc = TileColumnParentProc;
    cls.hInstance = GetModuleHandleW(NULL);
    cls.lpszClassName = name;
    ATOM registered = RegisterClassW(&cls);
    ok(registered != 0, "Could not register the tile test parent\n");
    if (!registered)
        return;

    HWND parent = CreateWindowW(name, L"Tile columns", WS_OVERLAPPED, 0, 0, 300, 300,
                                NULL, NULL, cls.hInstance, NULL);
    ok(parent != NULL, "Could not create the tile test parent\n");
    if (parent)
    {
        HWND window = CreateWindowW(WC_LISTVIEWW, L"", WS_CHILD | LVS_REPORT, 0, 0, 300, 300,
                                    parent, NULL, cls.hInstance, NULL);
        ok(window != NULL, "Could not create the list view\n");
        if (window)
        {
            static const struct
            {
                UINT mask;
                UINT capacity;
                BOOL success;
                UINT count;
                UINT notifications;
                BOOL written;
            } queries[] =
            {
                {LVIF_COLUMNS | LVIF_COLFMT, 4, TRUE, 2, 1, TRUE},
                {LVIF_COLUMNS | LVIF_COLFMT, 1, FALSE, 1, 1, FALSE},
                {LVIF_COLUMNS, 0, FALSE, 0, 1, FALSE},
                {LVIF_COLFMT, 4, TRUE, 4, 1, FALSE},
                {LVIF_COLUMNS | LVIF_NORECOMPUTE, 4, TRUE, I_COLUMNSCALLBACK, 0, FALSE},
            };
            UINT columns[] = {2, 1};
            INT formats[] = {LVCFMT_FILL, LVCFMT_LINE_BREAK};
            UINT actual[] = {101, 102, 103, 104};
            INT actualFormats[] = {201, 202, 203, 204};
            LVITEMW item = {0};
            LVTILEINFO tile = {sizeof(tile), 0, ARRAYSIZE(columns), columns, formats};

            item.mask = LVIF_TEXT;
            item.pszText = L"Tile";
            ok_int((int)SendMessageW(window, LVM_INSERTITEMW, 0, (LPARAM)&item), 0);

            TileChanging = TileChanged = 0;
            ok_int((int)SendMessageW(window, LVM_SETTILEINFO, 0, (LPARAM)&tile), TRUE);
            ok_hex(TileChanging, LVIF_COLUMNS | LVIF_COLFMT);
            ok_hex(TileChanged, LVIF_COLUMNS);

            tile.cbSize = LVTILEINFO_V5_SIZE;
            columns[0] = 3;
            ok_int((int)SendMessageW(window, LVM_SETTILEINFO, 0, (LPARAM)&tile), TRUE);
            tile.cColumns = ARRAYSIZE(actual);
            tile.puColumns = actual;
            tile.piColFmt = actualFormats;
            ok_int((int)SendMessageW(window, LVM_GETTILEINFO, 0, (LPARAM)&tile), TRUE);
            ok_int(tile.cColumns, 2);
            ok_int(actual[0], 3);
            ok_int(actual[1], 1);
            ok_int(actualFormats[0], 201);

            item.mask = LVIF_COLUMNS;
            item.cColumns = I_COLUMNSCALLBACK;
            TileChanging = TileChanged = 0;
            ok_int((int)SendMessageW(window, LVM_SETITEMW, 0, (LPARAM)&item), TRUE);
            ok_hex(TileChanging, LVIF_COLUMNS);
            ok_hex(TileChanged, LVIF_COLUMNS);

            TileColumnsOutput = actual;
            TileFormatsOutput = actualFormats;
            for (UINT i = 0; i < ARRAYSIZE(queries); ++i)
            {
                actual[0] = 101;
                actualFormats[0] = 201;
                TileRequests = 0;
                item.mask = queries[i].mask;
                item.cColumns = queries[i].capacity;
                item.puColumns = actual;
                item.piColFmt = actualFormats;
                ok_int((int)SendMessageW(window, LVM_GETITEMW, 0, (LPARAM)&item), queries[i].success);
                ok_hex(item.cColumns, queries[i].count);
                ok_int(TileRequests, queries[i].notifications);
                ok_int(actual[0], queries[i].written ? 3 : 101);
                ok_int(actualFormats[0], queries[i].written ? LVCFMT_FILL : 201);
                ok_ptr(item.puColumns, actual);
                ok_ptr(item.piColFmt, actualFormats);
            }
            TileColumnsOutput = NULL;
            TileFormatsOutput = NULL;
        }
        DestroyWindow(parent);
    }
    UnregisterClassW(name, cls.hInstance);
}

START_TEST(ListViewTileColumns)
{
    InitCommonControls();
    TestTileColumnNotifications();
    HWND window = CreateList(LVS_REPORT);
    ok(window != NULL, "Could not create the list view\n");
    if (!window)
        return;

    UINT columns[] = {2, 1, 3};
    int formats[] = {LVCFMT_WRAP, LVCFMT_FILL, LVCFMT_LINE_BREAK};
    LVITEMW item = {0};
    item.mask = LVIF_TEXT | LVIF_COLUMNS | LVIF_COLFMT;
    item.pszText = L"Tile";
    item.cColumns = ARRAYSIZE(columns);
    item.puColumns = columns;
    item.piColFmt = formats;
    ok_int((int)SendMessageW(window, LVM_INSERTITEMW, 0, (LPARAM)&item), 0);

    UINT actual[] = {101, 102, 103, 104};
    int actualFormats[] = {201, 202, 203, 204};
    LVTILEINFO result = {sizeof(result), 0, 1, actual, actualFormats};
    SendMessageW(window, LVM_GETTILEINFO, 0, (LPARAM)&result);
    ok_int(result.cColumns, 1);
    ok_int(actual[0], 101);
    ok_int(actualFormats[0], 201);

    result.cColumns = ARRAYSIZE(actual);
    SendMessageW(window, LVM_GETTILEINFO, 0, (LPARAM)&result);
    ok_int(result.cColumns, 3);
    ok_int(actual[0], 2);
    ok_int(actual[1], 1);
    ok_int(actual[2], 3);
    ok_int(actual[3], 104);
    ok_int(actualFormats[0], 0);
    ok_int(actualFormats[1], LVCFMT_FILL);
    ok_int(actualFormats[2], LVCFMT_LINE_BREAK);
    ok_int(actualFormats[3], 204);

    LVTILEINFO update = {sizeof(update), 0, 2, columns, formats};
    columns[0] = 3;
    columns[1] = 2;
    ok(SendMessageW(window, LVM_SETTILEINFO, 0, (LPARAM)&update), "Could not set tile columns\n");
    columns[0] = 1;

    item.mask = LVIF_COLUMNS | LVIF_COLFMT;
    item.cColumns = ARRAYSIZE(actual);
    item.puColumns = actual;
    item.piColFmt = actualFormats;
    ok(SendMessageW(window, LVM_GETITEMW, 0, (LPARAM)&item), "Could not get tile columns through LVITEM\n");
    ok_int(item.cColumns, 2);
    ok_int(actual[0], 3);
    ok_int(actual[1], 2);
    ok_int(actualFormats[0], 0);
    ok_int(actualFormats[1], LVCFMT_FILL);

    update.cColumns = 0;
    ok(SendMessageW(window, LVM_SETTILEINFO, 0, (LPARAM)&update), "Could not clear tile columns\n");
    result.cColumns = ARRAYSIZE(actual);
    SendMessageW(window, LVM_GETTILEINFO, 0, (LPARAM)&result);
    ok_int(result.cColumns, 0);
    ok_int(actual[0], 3);
    ok_int(actualFormats[1], LVCFMT_FILL);
    DestroyWindow(window);
}

static LVTILEVIEWINFO
GetTileViewSettings(HWND hWnd, DWORD Mask)
{
    LVTILEVIEWINFO Info = {
        sizeof(Info), Mask, 0x1234, {101, 102}, 103, {104, 105, 106, 107}
    };

    ok_long(SendMessageW(hWnd, LVM_GETTILEVIEWINFO, 0, (LPARAM)&Info), TRUE);
    return Info;
}

START_TEST(ListViewTileViewSettings)
{
    static const RECT Margins = {3, 4, 5, 6};
    LVTILEVIEWINFO Info, Request = {sizeof(Request)};
    HWND hWnd, Other;
    SIZE Automatic;

    InitCommonControls();
    hWnd = CreateList(LVS_REPORT);
    ok(hWnd != NULL, "could not create a list view\n");
    if (!hWnd)
        return;

    Info = GetTileViewSettings(hWnd, LVTVIM_TILESIZE | LVTVIM_COLUMNS | LVTVIM_LABELMARGIN);
    ok_long(Info.dwFlags, LVTVIF_AUTOSIZE);
    ok_long(Info.sizeTile.cx, 0);
    ok_long(Info.sizeTile.cy, 0);
    ok_long(Info.cLines, 1);
    ok(IsRectEmpty(&Info.rcLabelMargin), "default margins are not empty\n");

    Request.dwMask = LVTVIM_TILESIZE | LVTVIM_COLUMNS | LVTVIM_LABELMARGIN;
    Request.dwFlags = LVTVIF_FIXEDSIZE;
    Request.sizeTile.cx = 120;
    Request.sizeTile.cy = 48;
    Request.cLines = 2;
    Request.rcLabelMargin = Margins;
    ok_long(SendMessageW(hWnd, LVM_SETTILEVIEWINFO, 0, (LPARAM)&Request), TRUE);

    Info = GetTileViewSettings(hWnd, LVTVIM_TILESIZE);
    ok_long(Info.dwFlags, LVTVIF_FIXEDSIZE);
    ok_long(Info.sizeTile.cx, 120);
    ok_long(Info.sizeTile.cy, 48);
    ok_long(Info.cLines, 103);
    ok_long(Info.rcLabelMargin.left, 104);

    Info = GetTileViewSettings(hWnd, LVTVIM_COLUMNS | LVTVIM_LABELMARGIN);
    ok_long(Info.cLines, 2);
    ok(EqualRect(&Info.rcLabelMargin, &Margins), "label margins changed\n");
    ok_long(Info.dwFlags, 0x1234);
    ok_long(Info.sizeTile.cx, 101);
    ok_long(Info.sizeTile.cy, 102);

    Request.dwMask = 0;
    Request.dwFlags = LVTVIF_AUTOSIZE;
    Request.sizeTile.cx = 0;
    Request.sizeTile.cy = 0;
    Request.cLines = 0;
    SetRectEmpty(&Request.rcLabelMargin);
    ok_long(SendMessageW(hWnd, LVM_SETTILEVIEWINFO, 0, (LPARAM)&Request), TRUE);

    Info = GetTileViewSettings(hWnd, LVTVIM_TILESIZE | LVTVIM_COLUMNS | LVTVIM_LABELMARGIN);
    ok_long(Info.dwFlags, LVTVIF_FIXEDSIZE);
    ok_long(Info.sizeTile.cx, 120);
    ok_long(Info.sizeTile.cy, 48);
    ok_long(Info.cLines, 2);
    ok(EqualRect(&Info.rcLabelMargin, &Margins), "unmasked margins changed\n");

    Request.dwMask = LVTVIM_TILESIZE;
    Request.dwFlags = LVTVIF_FIXEDWIDTH;
    Request.sizeTile.cx = 100;
    ok_long(SendMessageW(hWnd, LVM_SETTILEVIEWINFO, 0, (LPARAM)&Request), TRUE);
    Info = GetTileViewSettings(hWnd, Request.dwMask);
    ok_long(Info.dwFlags, LVTVIF_FIXEDWIDTH);
    ok_long(Info.sizeTile.cx, 100);
    Automatic.cy = Info.sizeTile.cy;
    ok(Automatic.cy > Margins.top + Margins.bottom, "invalid automatic height %ld\n", Automatic.cy);

    Request.dwFlags = LVTVIF_FIXEDHEIGHT;
    Request.sizeTile.cy = 52;
    ok_long(SendMessageW(hWnd, LVM_SETTILEVIEWINFO, 0, (LPARAM)&Request), TRUE);
    Info = GetTileViewSettings(hWnd, Request.dwMask);
    ok_long(Info.dwFlags, LVTVIF_FIXEDHEIGHT);
    ok_long(Info.sizeTile.cy, 52);
    Automatic.cx = Info.sizeTile.cx;
    ok(Automatic.cx > Margins.left + Margins.right, "invalid automatic width %ld\n", Automatic.cx);

    Request.dwFlags = LVTVIF_AUTOSIZE;
    ok_long(SendMessageW(hWnd, LVM_SETTILEVIEWINFO, 0, (LPARAM)&Request), TRUE);
    Info = GetTileViewSettings(hWnd, Request.dwMask);
    ok_long(Info.dwFlags, LVTVIF_AUTOSIZE);
    ok_long(Info.sizeTile.cx, Automatic.cx);
    ok_long(Info.sizeTile.cy, Automatic.cy);

    Request.dwMask = LVTVIM_LABELMARGIN;
    ok_long(SendMessageW(hWnd, LVM_SETTILEVIEWINFO, 0, (LPARAM)&Request), TRUE);
    Info = GetTileViewSettings(hWnd, LVTVIM_TILESIZE | LVTVIM_COLUMNS | LVTVIM_LABELMARGIN);
    ok_long(Info.sizeTile.cx, Automatic.cx - Margins.left - Margins.right);
    ok_long(Info.sizeTile.cy, Automatic.cy - Margins.top - Margins.bottom);
    ok_long(Info.cLines, 2);
    ok(IsRectEmpty(&Info.rcLabelMargin), "margins were not cleared\n");

    Request.cbSize = FIELD_OFFSET(LVTILEVIEWINFO, rcLabelMargin);
    Request.dwMask = LVTVIM_TILESIZE | LVTVIM_COLUMNS;
    Request.dwFlags = LVTVIF_FIXEDSIZE;
    Request.sizeTile.cx = 99;
    Request.sizeTile.cy = 111;
    Request.cLines = 17;
    ok_long(SendMessageW(hWnd, LVM_SETTILEVIEWINFO, 0, (LPARAM)&Request), FALSE);
    ok_long(SendMessageW(hWnd, LVM_GETTILEVIEWINFO, 0, (LPARAM)&Request), TRUE);
    ok_long(Request.dwFlags, LVTVIF_FIXEDSIZE);
    ok_long(Request.sizeTile.cx, 99);
    ok_long(Request.sizeTile.cy, 111);
    ok_long(Request.cLines, 17);
    Info = GetTileViewSettings(hWnd, LVTVIM_TILESIZE | LVTVIM_COLUMNS);
    ok_long(Info.dwFlags, LVTVIF_AUTOSIZE);
    ok_long(Info.cLines, 2);

    Other = CreateList(LVS_REPORT);
    ok(Other != NULL, "could not create a second list view\n");
    if (Other)
    {
        Info = GetTileViewSettings(Other, LVTVIM_TILESIZE | LVTVIM_COLUMNS);
        ok_long(Info.sizeTile.cx, 0);
        ok_long(Info.sizeTile.cy, 0);
        ok_long(Info.cLines, 1);
        DestroyWindow(Other);
    }
    DestroyWindow(hWnd);
}


static RECT
GetTileBounds(HWND hWnd, INT Index, LONG Kind)
{
    RECT Rect = {Kind};

    ok_long(SendMessageW(hWnd, LVM_GETITEMRECT, Index, (LPARAM)&Rect), TRUE);
    return Rect;
}

static void
CheckTileHit(HWND hWnd, LONG X, LONG Y, INT Index, UINT Flags)
{
    LVHITTESTINFO Hit = {{X, Y}, 0, -1, -1};

    ok_long(SendMessageW(hWnd, LVM_HITTEST, 0, (LPARAM)&Hit), Index);
    ok_long(Hit.iItem, Index);
    ok_hex(Hit.flags, Flags);
}

START_TEST(ListViewFixedTileLayout)
{
    static const COLORREF Color = RGB(231, 38, 141);
    LVTILEVIEWINFO Tile = {sizeof(Tile), LVTVIM_TILESIZE | LVTVIM_COLUMNS | LVTVIM_LABELMARGIN,
                           LVTVIF_FIXEDSIZE, {120, 48}, 2, {3, 4, 5, 6}};
    RECT ImageBox = {0, 0, 32, 32}, First, Second, Third, Icon, Label, Select, Distant, Client;
    SCROLLINFO Scroll = {sizeof(Scroll), SIF_POS};
    HWND hWnd;
    HDC Compatible, Surface;
    HBITMAP Pixels, Image;
    HGDIOBJ Previous;
    HBRUSH Brush;
    HIMAGELIST Images;
    LVITEMW Item = {0};
    LRESULT View;
    INT Index;

    InitCommonControls();
    hWnd = CreateList(LVS_REPORT);
    ok(hWnd != NULL, "could not create the list view\n");
    if (!hWnd)
        return;

    Compatible = GetDC(hWnd);
    Surface = CreateCompatibleDC(Compatible);
    Pixels = CreateCompatibleBitmap(Compatible, 420, 200);
    Image = CreateCompatibleBitmap(Compatible, 32, 32);
    Brush = CreateSolidBrush(Color);
    Images = ImageList_Create(32, 32, ILC_COLOR24, 1, 1);
    ok(Surface && Pixels && Image && Brush && Images, "could not allocate paint surfaces\n");
    if (!Surface || !Pixels || !Image || !Brush || !Images)
        goto Cleanup;

    Previous = SelectObject(Surface, Image);
    FillRect(Surface, &ImageBox, Brush);
    SelectObject(Surface, Pixels);
    ok_long(ImageList_Add(Images, Image, NULL), 0);
    SendMessageW(hWnd, LVM_SETIMAGELIST, LVSIL_NORMAL, (LPARAM)Images);
    Item.mask = LVIF_TEXT | LVIF_IMAGE;
    Item.pszText = L"Tile title";
    for (Index = 0; Index < 12; ++Index)
    {
        Item.iItem = Index;
        ok_long(SendMessageW(hWnd, LVM_INSERTITEMW, 0, (LPARAM)&Item), Index);
    }

    ok(SetWindowPos(hWnd, NULL, 0, 0, 300, 134, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE),
       "could not size the list view\n");
    ok_long(SendMessageW(hWnd, LVM_SETTILEVIEWINFO, 0, (LPARAM)&Tile), TRUE);
    View = SendMessageW(hWnd, LVM_SETVIEW, LV_VIEW_TILE, 0);
    ok_long(View, 1);
    if (View == 1)
    {
        ok_long(SendMessageW(hWnd, LVM_GETVIEW, 0, 0), LV_VIEW_TILE);
        First = GetTileBounds(hWnd, 0, LVIR_BOUNDS);
        Second = GetTileBounds(hWnd, 1, LVIR_BOUNDS);
        Third = GetTileBounds(hWnd, 2, LVIR_BOUNDS);
        ok_long(First.right - First.left, 116);
        ok_long(First.bottom - First.top, 46);
        ok_long(Second.left - First.left, 120);
        ok_long(Second.top, First.top);
        ok_long(Third.left, First.left);
        ok_long(Third.top - First.top, 48);
        ok_int(ListView_GetNextItem(hWnd, -1, LVNI_TORIGHT), -1);
        ok_int(ListView_GetNextItem(hWnd, 0, LVNI_TORIGHT), 1);
        ok_int(ListView_GetNextItem(hWnd, 1, LVNI_TORIGHT), -1);
        ok_int(ListView_GetNextItem(hWnd, 1, LVNI_TOLEFT), 0);
        ok_int(ListView_GetNextItem(hWnd, 2, LVNI_TOLEFT), -1);
        ok_int(ListView_GetNextItem(hWnd, 1, LVNI_BELOW), 3);
        ok_int(ListView_GetNextItem(hWnd, 3, LVNI_ABOVE), 1);
        ok_int(ListView_GetNextItem(hWnd, 11, LVNI_BELOW), -1);
        ListView_SetItemState(hWnd, 7, LVIS_SELECTED, LVIS_SELECTED);
        ok_int(ListView_GetNextItem(hWnd, 1, LVNI_BELOW | LVNI_SELECTED), 7);
        ok_int(ListView_GetNextItem(hWnd, 0, LVNI_BELOW | LVNI_SELECTED), -1);
        ListView_SetItemState(hWnd, 7, 0, LVIS_SELECTED);

        Icon = GetTileBounds(hWnd, 0, LVIR_ICON);
        Label = GetTileBounds(hWnd, 0, LVIR_LABEL);
        Select = GetTileBounds(hWnd, 0, LVIR_SELECTBOUNDS);
        ok_long(Icon.left, First.left);
        ok_long(Icon.right - Icon.left, 38);
        ok_long(Label.left, Icon.right);
        ok_long(Label.right, First.right);
        ok(EqualRect(&Select, &First), "selection bounds differ from the tile\n");

        CheckTileHit(hWnd, Icon.left + 2, Icon.top + 3, 0, LVHT_ONITEMICON);
        CheckTileHit(hWnd, (Label.left + Label.right) / 2, (Label.top + Label.bottom) / 2, 0, LVHT_ONITEMLABEL);
        CheckTileHit(hWnd, First.right + 1, (First.top + First.bottom) / 2, -1, LVHT_NOWHERE);
        SendMessageW(hWnd, WM_PRINTCLIENT, (WPARAM)Surface, PRF_CLIENT);
        ok_hex(GetPixel(Surface, (Icon.left + Icon.right) / 2, (Icon.top + Icon.bottom) / 2), Color);

        GetClientRect(hWnd, &Client);
        Distant = GetTileBounds(hWnd, 8, LVIR_BOUNDS);
        ok(Distant.top >= Client.bottom, "distant tile initially visible\n");
        ok_long(SendMessageW(hWnd, LVM_ENSUREVISIBLE, 8, FALSE), TRUE);
        Distant = GetTileBounds(hWnd, 8, LVIR_BOUNDS);
        GetClientRect(hWnd, &Client);
        ok(Distant.top >= Client.top && Distant.bottom <= Client.bottom, "distant tile was not brought into view\n");
        ok(GetScrollInfo(hWnd, SB_VERT, &Scroll) && Scroll.nPos > 0, "vertical scrolling did not move\n");
        ok(ListView_DeleteItem(hWnd, 11), "could not remove the last tile\n");
        ok_int(ListView_GetNextItem(hWnd, 10, LVNI_TORIGHT), 9);
        ok_int(ListView_GetNextItem(hWnd, 9, LVNI_BELOW), -1);
        ok_long(SendMessageW(hWnd, LVM_SETVIEW, LV_VIEW_DETAILS, 0), 1);
        ok_long(SendMessageW(hWnd, LVM_GETVIEW, 0, 0), LV_VIEW_DETAILS);
        ok_long(SendMessageW(hWnd, LVM_GETITEMCOUNT, 0, 0), 11);
    }

    SendMessageW(hWnd, LVM_SETIMAGELIST, LVSIL_NORMAL, 0);
    SelectObject(Surface, Previous);
Cleanup:
    if (Images) ImageList_Destroy(Images);
    if (Brush) DeleteObject(Brush);
    if (Image) DeleteObject(Image);
    if (Pixels) DeleteObject(Pixels);
    if (Surface) DeleteDC(Surface);
    ReleaseDC(hWnd, Compatible);
    DestroyWindow(hWnd);
}

static UINT TilePaintRequests;
static BOOL TileChangeView;

static LRESULT CALLBACK TilePaintParentProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_NOTIFYFORMAT)
        return NFR_UNICODE;
    if (message == WM_NOTIFY && ((NMHDR *)lParam)->code == LVN_GETDISPINFOW)
    {
        LVITEMW *item = &((NMLVDISPINFOW *)lParam)->item;

        if ((item->mask & LVIF_TEXT) && item->iSubItem >= 1 && item->iSubItem <= 3)
        {
            TilePaintRequests |= 1U << item->iSubItem;
            if (TileChangeView)
            {
                TileChangeView = FALSE;
                SendMessageW(((NMHDR *)lParam)->hwndFrom, LVM_SETVIEW, LV_VIEW_ICON, 0);
            }
            if (item->pszText && item->cchTextMax > 0)
                lstrcpynW(item->pszText, L"Secondary text", item->cchTextMax);
        }
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

START_TEST(ListViewTilePaint)
{
    static const WCHAR name[] = L"ListViewTilePaintParent";
    WNDCLASSW cls = {0};
    HWND parent, list;
    HDC screen, surface;
    HBITMAP bitmap;
    HGDIOBJ original;
    LVCOLUMNW column = {LVCF_WIDTH | LVCF_TEXT, 0, 185, L"Column"};
    LVITEMW item = {LVIF_TEXT};
    UINT columns[] = {2, 1};
    LVTILEINFO tile = {sizeof(tile), 0, ARRAYSIZE(columns), columns};
    LVTILEVIEWINFO layout = {sizeof(layout), LVTVIM_TILESIZE | LVTVIM_COLUMNS,
                             LVTVIF_FIXEDWIDTH, {240, 0}, 2};

    InitCommonControls();
    cls.lpfnWndProc = TilePaintParentProc;
    cls.hInstance = GetModuleHandleW(NULL);
    cls.lpszClassName = name;
    ok(RegisterClassW(&cls) != 0, "Could not register the tile parent\n");
    parent = CreateWindowW(name, L"", WS_OVERLAPPED, 0, 0, 300, 200,
                           NULL, NULL, cls.hInstance, NULL);
    ok(parent != NULL, "Could not create the tile parent\n");
    if (!parent)
        goto cleanup_class;
    list = CreateWindowW(WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | LVS_REPORT,
                         0, 0, 300, 180, parent, NULL, cls.hInstance, NULL);
    ok(list != NULL, "Could not create the list view\n");
    if (!list)
        goto cleanup_parent;

    for (INT i = 0; i <= 3; ++i)
        ok_long(SendMessageW(list, LVM_INSERTCOLUMNW, i, (LPARAM)&column), i);
    item.pszText = L"Tile title";
    ok_long(SendMessageW(list, LVM_INSERTITEMW, 0, (LPARAM)&item), 0);
    for (INT i = 1; i <= 3; ++i)
    {
        item.iSubItem = i;
        item.pszText = LPSTR_TEXTCALLBACKW;
        ok_long(SendMessageW(list, LVM_SETITEMW, 0, (LPARAM)&item), TRUE);
    }
    ok_long(SendMessageW(list, LVM_SETTILEVIEWINFO, 0, (LPARAM)&layout), TRUE);
    ok_long(SendMessageW(list, LVM_SETTILEINFO, 0, (LPARAM)&tile), TRUE);
    ok_long(SendMessageW(list, LVM_SETVIEW, LV_VIEW_TILE, 0), 1);

    screen = GetDC(list);
    surface = CreateCompatibleDC(screen);
    bitmap = CreateCompatibleBitmap(screen, 300, 180);
    ok(surface && bitmap, "Could not allocate a tile paint surface\n");
    if (surface && bitmap)
    {
        original = SelectObject(surface, bitmap);
        TilePaintRequests = 0;
        TileChangeView = TRUE;
        SendMessageW(list, WM_PRINTCLIENT, (WPARAM)surface, PRF_CLIENT);
        ok_hex(TilePaintRequests, (1U << 1) | (1U << 2));
        ok_long(SendMessageW(list, LVM_GETVIEW, 0, 0), LV_VIEW_ICON);
        ok_long(SendMessageW(list, LVM_SETVIEW, LV_VIEW_TILE, 0), 1);

        columns[0] = 3;
        tile.cColumns = 1;
        ok_long(SendMessageW(list, LVM_SETTILEINFO, 0, (LPARAM)&tile), TRUE);
        TilePaintRequests = 0;
        SendMessageW(list, WM_PRINTCLIENT, (WPARAM)surface, PRF_CLIENT);
        ok_hex(TilePaintRequests, 1U << 3);
        SelectObject(surface, original);
    }
    if (bitmap) DeleteObject(bitmap);
    if (surface) DeleteDC(surface);
    ReleaseDC(list, screen);
cleanup_parent:
    DestroyWindow(parent);
cleanup_class:
    UnregisterClassW(name, cls.hInstance);
}

/* Lists the items of a group from the first to the last one shown, by their one letter names */
static LPCSTR
ShownItems(HWND hWnd, INT GroupId)
{
    static CHAR Names[32];
    INT Count = (INT)SendMessageW(hWnd, LVM_GETITEMCOUNT, 0, 0), Found = 0, Index, Slot;
    RECT Rects[_countof(Names)], Rect;

    /* Windows 11 lays the groups out again on a new size */
    SetWindowPos(hWnd, NULL, 0, 0, 301, 400, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(hWnd, NULL, 0, 0, 300, 400, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    for (Index = 0; Index < Count && Found < _countof(Names) - 1; Index++)
    {
        LVITEMW Item = {0};

        Item.mask = LVIF_PARAM | LVIF_GROUPID;
        Item.iItem = Index;
        SendMessageW(hWnd, LVM_GETITEMW, 0, (LPARAM)&Item);
        if (Item.iGroupId != GroupId || !ItemRect(hWnd, Index, &Rect))
            continue;
        for (Slot = Found++; Slot > 0; Slot--)
        {
            if (Rects[Slot - 1].top < Rect.top ||
                (Rects[Slot - 1].top == Rect.top && Rects[Slot - 1].left <= Rect.left))
                break;
            Rects[Slot] = Rects[Slot - 1];
            Names[Slot] = Names[Slot - 1];
        }
        Rects[Slot] = Rect;
        Names[Slot] = (CHAR)Item.lParam;
    }
    Names[Found] = 0;
    return Names;
}

#define ok_shown(hWnd, GroupId, Expected) \
    do { \
        LPCSTR Shown = ShownItems(hWnd, GroupId); \
        ok(!strcmp(Shown, Expected), "view %lu, group %d shows '%s', expected '%s'\n", \
           (ULONG)SendMessageW(hWnd, LVM_GETVIEW, 0, 0), GroupId, Shown, Expected); \
    } while (0)

static void
AddNamed(HWND hWnd, INT Index, CHAR Name, INT GroupId)
{
    WCHAR Text[] = {Name, 0};
    LVITEMW Item = {0};

    Item.mask = LVIF_TEXT | LVIF_PARAM | LVIF_GROUPID;
    Item.iItem = Index;
    Item.iGroupId = GroupId;
    Item.pszText = Text;
    Item.lParam = Name;
    ok(SendMessageW(hWnd, LVM_INSERTITEMW, 0, (LPARAM)&Item) != -1, "item %c was not inserted\n", Name);
}

static INT
FindNamed(HWND hWnd, CHAR Name)
{
    LVFINDINFOW Find = {0};

    Find.flags = LVFI_PARAM;
    Find.lParam = Name;
    return (INT)SendMessageW(hWnd, LVM_FINDITEMW, (WPARAM)-1, (LPARAM)&Find);
}

static void
MoveNamed(HWND hWnd, CHAR Name, INT GroupId)
{
    LVITEMW Item = {0};

    Item.mask = LVIF_GROUPID;
    Item.iItem = FindNamed(hWnd, Name);
    Item.iGroupId = GroupId;
    ok_long((LONG)SendMessageW(hWnd, LVM_SETITEMW, 0, (LPARAM)&Item), TRUE);
}

static INT
FirstItem(HWND hWnd, INT GroupId)
{
    LVGROUP Group = {0};

    Group.cbSize = sizeof(Group);
    Group.mask = LVGF_ITEMS;
    SendMessageW(hWnd, LVM_GETGROUPINFO, GroupId, (LPARAM)&Group);
    return Group.iFirstItem;
}

static HWND
CreateGroupedList(DWORD Style, DWORD View)
{
    HWND hWnd = CreateList(LVS_REPORT | LVS_NOCOLUMNHEADER | LVS_SHOWSELALWAYS | Style);

    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!hWnd)
        return NULL;
    SendMessageW(hWnd, LVM_SETVIEW, View, 0);
    InsertGroup(hWnd, -1, 1, L"One");
    InsertGroup(hWnd, -1, 2, L"Two");
    SendMessageW(hWnd, LVM_ENABLEGROUPVIEW, TRUE, 0);
    return hWnd;
}

static INT CALLBACK
CompareNames(LPARAM First, LPARAM Second, LPARAM Direction)
{
    return (INT)(Direction * (First - Second));
}

static INT CALLBACK
CompareIndices(LPARAM First, LPARAM Second, LPARAM Context)
{
    HWND hWnd = (HWND)Context;
    LVITEMW Item = {0};
    LPARAM Name;

    Item.mask = LVIF_PARAM;
    Item.iItem = (INT)First;
    SendMessageW(hWnd, LVM_GETITEMW, 0, (LPARAM)&Item);
    Name = Item.lParam;
    Item.iItem = (INT)Second;
    SendMessageW(hWnd, LVM_GETITEMW, 0, (LPARAM)&Item);
    return (INT)(Name - Item.lParam);
}

static void
TestShownOrder(DWORD View)
{
    HWND hWnd = CreateGroupedList(0, View);

    if (!hWnd)
        return;

    /* every item goes to the end of its group, whatever its index */
    AddNamed(hWnd, 0, 'a', 1);
    AddNamed(hWnd, 0, 'b', 1);
    AddNamed(hWnd, 0, 'c', 2);
    AddNamed(hWnd, 0, 'd', 1);
    AddNamed(hWnd, 1, 'e', 2);
    ok_shown(hWnd, 1, "abd");
    ok_shown(hWnd, 2, "ce");
    ok_int(FirstItem(hWnd, 1), FindNamed(hWnd, 'a'));
    ok_int(FirstItem(hWnd, 2), FindNamed(hWnd, 'c'));

    /* a new group puts an item last, the same group leaves it alone */
    MoveNamed(hWnd, 'a', 2);
    ok_shown(hWnd, 1, "bd");
    ok_shown(hWnd, 2, "cea");
    ok_int(FirstItem(hWnd, 1), FindNamed(hWnd, 'b'));
    MoveNamed(hWnd, 'c', 2);
    ok_shown(hWnd, 2, "cea");
    MoveNamed(hWnd, 'c', I_GROUPIDNONE);
    ok_shown(hWnd, 2, "ea");
    MoveNamed(hWnd, 'c', 2);
    ok_shown(hWnd, 2, "eac");

    ok(SendMessageW(hWnd, LVM_DELETEITEM, FindNamed(hWnd, 'a'), 0), "item a was not deleted\n");
    ok_shown(hWnd, 2, "ec");
    AddNamed(hWnd, 0, 'a', 2);
    ok_shown(hWnd, 2, "eca");

    SendMessageW(hWnd, LVM_ENABLEGROUPVIEW, FALSE, 0);
    SendMessageW(hWnd, LVM_ENABLEGROUPVIEW, TRUE, 0);
    ok_shown(hWnd, 1, "bd");
    ok_shown(hWnd, 2, "eca");

    ok_long((LONG)SendMessageW(hWnd, LVM_SORTGROUPS, (WPARAM)CompareDescending, (LPARAM)0x1234), 1);
    ok_shown(hWnd, 2, "eca");
    DestroyWindow(hWnd);
}

static void
TestShownOrderSort(DWORD View)
{
    HWND hWnd = CreateGroupedList(0, View);

    if (!hWnd)
        return;

    AddNamed(hWnd, 0, 'c', 1);
    AddNamed(hWnd, 0, 'd', 2);
    AddNamed(hWnd, 0, 'a', 1);
    AddNamed(hWnd, 0, 'b', 2);
    AddNamed(hWnd, 0, 'e', 1);
    ok_shown(hWnd, 1, "cae");
    ok_shown(hWnd, 2, "db");

    /* sorting the items also sorts them inside their groups */
    ok_long((LONG)SendMessageW(hWnd, LVM_SORTITEMS, 1, (LPARAM)CompareNames), TRUE);
    ok_shown(hWnd, 1, "ace");
    ok_shown(hWnd, 2, "bd");
    ok_long((LONG)SendMessageW(hWnd, LVM_SORTITEMS, (WPARAM)-1, (LPARAM)CompareNames), TRUE);
    ok_shown(hWnd, 1, "eca");
    ok_shown(hWnd, 2, "db");
    ok_int(FirstItem(hWnd, 1), 0);
    ok_long((LONG)SendMessageW(hWnd, LVM_SORTITEMSEX, (WPARAM)hWnd, (LPARAM)CompareIndices), TRUE);
    ok_shown(hWnd, 1, "ace");
    ok_shown(hWnd, 2, "bd");

    /* a later item is not sorted in, until the next sort: this one keeps the indices */
    AddNamed(hWnd, 0, 'f', 1);
    ok_shown(hWnd, 1, "acef");
    ok_long((LONG)SendMessageW(hWnd, LVM_SORTITEMS, 0, (LPARAM)CompareNames), TRUE);
    ok_int(FindNamed(hWnd, 'f'), 0);
    ok_shown(hWnd, 1, "face");
    DestroyWindow(hWnd);

    /* the sorting styles order the indices only */
    hWnd = CreateGroupedList(LVS_SORTASCENDING, View);
    if (!hWnd)
        return;
    AddNamed(hWnd, 0, 'c', 1);
    AddNamed(hWnd, 0, 'a', 1);
    AddNamed(hWnd, 0, 'b', 1);
    ok_int(FindNamed(hWnd, 'a'), 0);
    ok_int(FindNamed(hWnd, 'c'), 2);
    ok_shown(hWnd, 1, "cab");
    DestroyWindow(hWnd);
}

static void
PressKey(HWND hWnd, WPARAM Key, BOOL Shift)
{
    BYTE Keys[256];

    GetKeyboardState(Keys);
    Keys[VK_SHIFT] = Shift ? 0x80 : 0;
    SetKeyboardState(Keys);
    SendMessageW(hWnd, WM_KEYDOWN, Key, 1);
    SendMessageW(hWnd, WM_KEYUP, Key, 0xC0000001);
    Keys[VK_SHIFT] = 0;
    SetKeyboardState(Keys);
}

static void
FocusNamed(HWND hWnd, CHAR Name)
{
    INT Index = FindNamed(hWnd, Name);

    ListView_SetItemState(hWnd, -1, 0, LVIS_SELECTED);
    ListView_SetItemState(hWnd, Index, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    SendMessageW(hWnd, LVM_SETSELECTIONMARK, 0, Index);
}

static void
ClickNamed(HWND hWnd, CHAR Name, UINT Modifiers)
{
    BYTE Keys[256];
    RECT Rect = {LVIR_LABEL};
    LPARAM Point;
    MSG Msg;

    SendMessageW(hWnd, LVM_GETITEMRECT, FindNamed(hWnd, Name), (LPARAM)&Rect);
    Point = MAKELPARAM(Rect.left + 3, (Rect.top + Rect.bottom) / 2);
    GetKeyboardState(Keys);
    Keys[VK_SHIFT] = (Modifiers & MK_SHIFT) ? 0x80 : 0;
    Keys[VK_CONTROL] = (Modifiers & MK_CONTROL) ? 0x80 : 0;
    SetKeyboardState(Keys);
    PostMessageW(hWnd, WM_LBUTTONUP, Modifiers, Point);
    SendMessageW(hWnd, WM_LBUTTONDOWN, MK_LBUTTON | Modifiers, Point);
    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
    Keys[VK_SHIFT] = Keys[VK_CONTROL] = 0;
    SetKeyboardState(Keys);
}

static CHAR
FocusedName(HWND hWnd)
{
    LVITEMW Item = {0};

    Item.mask = LVIF_PARAM;
    Item.iItem = (INT)SendMessageW(hWnd, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_FOCUSED);
    if (Item.iItem == -1 || !SendMessageW(hWnd, LVM_GETITEMW, 0, (LPARAM)&Item))
        return '-';
    return (CHAR)Item.lParam;
}

static void
CheckSelected(HWND hWnd, LPCSTR All, LPCSTR Selected, INT Line)
{
    for (; *All; All++)
    {
        UINT State = (UINT)SendMessageW(hWnd, LVM_GETITEMSTATE, FindNamed(hWnd, *All), LVIS_SELECTED);
        ok_(__FILE__, Line)(!State == !strchr(Selected, *All), "item %c has state %#x, selected should be '%s'\n",
                            *All, State, Selected);
    }
}

static void
TestShownOrderClicks(DWORD View)
{
    HWND hWnd = CreateGroupedList(0, View);
    LVGROUP Group = {0};

    if (!hWnd)
        return;

    /* shown as a b c d, then e f; their indices are 2 4 5 3 and 1 0 */
    AddNamed(hWnd, 0, 'a', 1);
    AddNamed(hWnd, 1, 'b', 1);
    AddNamed(hWnd, 2, 'c', 1);
    AddNamed(hWnd, 1, 'd', 1);
    AddNamed(hWnd, 0, 'e', 2);
    AddNamed(hWnd, 0, 'f', 2);
    ShowWindow(hWnd, SW_SHOWNOACTIVATE);
    ok_shown(hWnd, 1, "abcd");
    ok_shown(hWnd, 2, "ef");

    ClickNamed(hWnd, 'b', 0);
    CheckSelected(hWnd, "abcdef", "b", __LINE__);
    ClickNamed(hWnd, 'd', MK_SHIFT);
    CheckSelected(hWnd, "abcdef", "bcd", __LINE__);
    ClickNamed(hWnd, 'a', MK_SHIFT);
    CheckSelected(hWnd, "abcdef", "ab", __LINE__);
    ClickNamed(hWnd, 'e', MK_SHIFT);
    CheckSelected(hWnd, "abcdef", "bcde", __LINE__);
    ClickNamed(hWnd, 'f', 0);
    ClickNamed(hWnd, 'a', MK_CONTROL);
    CheckSelected(hWnd, "abcdef", "af", __LINE__);
    ClickNamed(hWnd, 'c', MK_CONTROL | MK_SHIFT);
    CheckSelected(hWnd, "abcdef", "abcf", __LINE__);

    /* a range also takes the items of a collapsed group */
    InsertGroup(hWnd, 1, 3, L"Three");
    AddNamed(hWnd, 0, 'x', 3);
    Group.cbSize = sizeof(Group);
    Group.mask = LVGF_STATE;
    Group.state = Group.stateMask = LVGS_COLLAPSIBLE | LVGS_COLLAPSED;
    SendMessageW(hWnd, LVM_SETGROUPINFO, 3, (LPARAM)&Group);
    UpdateWindow(hWnd);
    ClickNamed(hWnd, 'd', 0);
    ClickNamed(hWnd, 'e', MK_SHIFT);
    CheckSelected(hWnd, "abcdefx", "dxe", __LINE__);
    DestroyWindow(hWnd);
}

static void
TestShownOrderKeys(void)
{
    HWND hWnd = CreateGroupedList(0, LV_VIEW_DETAILS);
    CHAR Name;
    INT Presses;
    RECT Rect;

    if (!hWnd)
        return;

    /* shown as a b c d e, at the indices 1 3 4 2 0 */
    AddNamed(hWnd, 0, 'a', 1);
    AddNamed(hWnd, 1, 'b', 1);
    AddNamed(hWnd, 2, 'c', 1);
    AddNamed(hWnd, 1, 'd', 1);
    AddNamed(hWnd, 0, 'e', 1);
    ShowWindow(hWnd, SW_SHOWNOACTIVATE);
    ok_shown(hWnd, 1, "abcde");

    FocusNamed(hWnd, 'c');
    PressKey(hWnd, VK_HOME, FALSE);
    ok_char(FocusedName(hWnd), 'a');
    CheckSelected(hWnd, "abcde", "a", __LINE__);
    PressKey(hWnd, VK_DOWN, FALSE);
    ok_char(FocusedName(hWnd), 'b');
    PressKey(hWnd, VK_END, FALSE);
    ok_char(FocusedName(hWnd), 'e');
    CheckSelected(hWnd, "abcde", "e", __LINE__);
    PressKey(hWnd, VK_UP, FALSE);
    ok_char(FocusedName(hWnd), 'd');

    /* Shift selects what is shown between the two items */
    FocusNamed(hWnd, 'b');
    PressKey(hWnd, VK_DOWN, TRUE);
    CheckSelected(hWnd, "abcde", "bc", __LINE__);
    PressKey(hWnd, VK_DOWN, TRUE);
    CheckSelected(hWnd, "abcde", "bcd", __LINE__);
    PressKey(hWnd, VK_END, TRUE);
    CheckSelected(hWnd, "abcde", "bcde", __LINE__);
    PressKey(hWnd, VK_HOME, TRUE);
    CheckSelected(hWnd, "abcde", "ab", __LINE__);

    /* an item in no group is not shown, and comes before the first one */
    AddNamed(hWnd, 3, 'z', I_GROUPIDNONE);
    ok_shown(hWnd, 1, "abcde");
    FocusNamed(hWnd, 'z');
    PressKey(hWnd, VK_NEXT, FALSE);
    ok_char(FocusedName(hWnd), 'e');
    CheckSelected(hWnd, "abcdez", "e", __LINE__);
    FocusNamed(hWnd, 'z');
    PressKey(hWnd, VK_END, TRUE);
    ok_char(FocusedName(hWnd), 'e');
    CheckSelected(hWnd, "abcdez", "abcde", __LINE__);
    FocusNamed(hWnd, 'c');
    SendMessageW(hWnd, LVM_SETSELECTIONMARK, 0, FindNamed(hWnd, 'z'));
    PressKey(hWnd, VK_HOME, TRUE);
    CheckSelected(hWnd, "abcdez", "a", __LINE__);
    DestroyWindow(hWnd);

    /* the page keys go through every item in the order shown */
    hWnd = CreateGroupedList(0, LV_VIEW_DETAILS);
    if (!hWnd)
        return;
    for (Name = 'a'; Name <= 'z'; Name++)
        AddNamed(hWnd, 0, Name, 1);
    SetWindowPos(hWnd, NULL, 0, 0, 300, 150, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(hWnd, SW_SHOWNOACTIVATE);
    FocusNamed(hWnd, 'a');
    for (Presses = 0; Presses < 26 && FocusedName(hWnd) != 'z'; Presses++)
    {
        Name = FocusedName(hWnd);
        PressKey(hWnd, VK_NEXT, FALSE);
        ok(FocusedName(hWnd) > Name, "page down went from %c to %c\n", Name, FocusedName(hWnd));
    }
    ok_char(FocusedName(hWnd), 'z');
    ok(Presses > 1 && Presses < 26, "%d presses\n", Presses);
    Name = FocusedName(hWnd);
    PressKey(hWnd, VK_PRIOR, FALSE);
    ok(FocusedName(hWnd) < Name && FocusedName(hWnd) >= 'a', "page up went from %c to %c\n", Name, FocusedName(hWnd));
    ItemRect(hWnd, FindNamed(hWnd, FocusedName(hWnd)), &Rect);
    ok(Rect.top >= 0 && Rect.top < 150, "the focused item is out of view at %ld\n", Rect.top);
    DestroyWindow(hWnd);
}

static void
TestShownOrderPage(DWORD View)
{
    HWND hWnd = CreateGroupedList(0, View);

    if (!hWnd)
        return;

    /* everything fits in one page: Page Down goes to the last item */
    AddNamed(hWnd, 0, 'a', 1);
    AddNamed(hWnd, 0, 'b', 1);
    AddNamed(hWnd, 0, 'c', 1);
    AddNamed(hWnd, 0, 'd', 1);
    AddNamed(hWnd, 0, 'e', 1);
    ShowWindow(hWnd, SW_SHOWNOACTIVATE);
    ok_shown(hWnd, 1, "abcde");
    FocusNamed(hWnd, 'a');
    PressKey(hWnd, VK_NEXT, FALSE);
    ok_char(FocusedName(hWnd), 'e');
    PressKey(hWnd, VK_NEXT, FALSE);
    ok_char(FocusedName(hWnd), 'e');
    DestroyWindow(hWnd);
}

static INT
ScrollPos(HWND hWnd, INT *Max)
{
    SCROLLINFO Info = {sizeof(Info), SIF_POS | SIF_RANGE | SIF_PAGE};

    GetScrollInfo(hWnd, SB_VERT, &Info);
    if (Max)
        *Max = Info.nMax;
    return Info.nPos;
}

static void
TestShownOrderCollapsed(DWORD View)
{
    static const CHAR All[] = "abcdefghijklmnopqrstuvwxyzYZ";
    HWND hWnd = CreateGroupedList(0, View);
    LVGROUP Group = {0};
    INT Bottom, Max, NewMax;
    CHAR Name;

    if (!hWnd)
        return;

    for (Name = 'a'; Name <= 'z'; Name++)
        AddNamed(hWnd, 0, Name, 1);
    AddNamed(hWnd, 0, 'Y', 2);
    AddNamed(hWnd, 0, 'Z', 2);
    Group.cbSize = sizeof(Group);
    Group.mask = LVGF_STATE;
    Group.state = Group.stateMask = LVGS_COLLAPSIBLE | LVGS_COLLAPSED;
    SendMessageW(hWnd, LVM_SETGROUPINFO, 2, (LPARAM)&Group);
    SetWindowPos(hWnd, NULL, 0, 0, 200, 120, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(hWnd, SW_SHOWNOACTIVATE);
    UpdateWindow(hWnd);

    /* the last item is in a collapsed group: its header is brought into view */
    SendMessageW(hWnd, LVM_SCROLL, 0, 30000);
    Bottom = ScrollPos(hWnd, NULL);
    ok(Bottom > 0, "the list does not scroll\n");
    SendMessageW(hWnd, LVM_SCROLL, 0, -30000);
    ok_int(ScrollPos(hWnd, NULL), 0);
    FocusNamed(hWnd, 'c');
    PressKey(hWnd, VK_END, FALSE);
    ok(SendMessageW(hWnd, LVM_GETITEMSTATE, FindNamed(hWnd, 'Z'), LVIS_SELECTED), "End did not select the last item\n");
    ok(!SendMessageW(hWnd, LVM_GETITEMSTATE, FindNamed(hWnd, 'z'), LVIS_SELECTED), "End selected item z\n");
    ok_int(ScrollPos(hWnd, NULL), Bottom);

    FocusNamed(hWnd, 'c');
    PressKey(hWnd, VK_END, TRUE);
    CheckSelected(hWnd, All, All + 2, __LINE__);

    SendMessageW(hWnd, LVM_SCROLL, 0, -30000);
    ok_long((LONG)SendMessageW(hWnd, LVM_ENSUREVISIBLE, FindNamed(hWnd, 'Y'), FALSE), TRUE);
    ok_int(ScrollPos(hWnd, NULL), Bottom);

    /* an item in no group cannot be brought into view */
    AddNamed(hWnd, 0, 'N', I_GROUPIDNONE);
    ok_long((LONG)SendMessageW(hWnd, LVM_ENSUREVISIBLE, FindNamed(hWnd, 'N'), FALSE), FALSE);
    ok_int(ScrollPos(hWnd, NULL), Bottom);
    SendMessageW(hWnd, LVM_DELETEITEM, FindNamed(hWnd, 'N'), 0);

    /* no row is left below z */
    FocusNamed(hWnd, 'z');
    PressKey(hWnd, VK_NEXT, FALSE);
    ok(SendMessageW(hWnd, LVM_GETITEMSTATE, FindNamed(hWnd, 'Z'), LVIS_SELECTED), "Page Down did not select the last item\n");

    /* the scroll range follows a deletion at once */
    ScrollPos(hWnd, &Max);
    for (Name = 'a'; Name <= 'm'; Name++)
        SendMessageW(hWnd, LVM_DELETEITEM, FindNamed(hWnd, Name), 0);
    ScrollPos(hWnd, &NewMax);
    ok(NewMax < Max, "the scroll range is still %d\n", NewMax);
    DestroyWindow(hWnd);
}

static void
TestShownOrderRepaint(DWORD View)
{
    HWND hWnd = CreateGroupedList(0, View);
    RECT Update, Moved;

    if (!hWnd)
        return;

    AddNamed(hWnd, 0, 'a', 1);
    AddNamed(hWnd, 0, 'b', 1);
    AddNamed(hWnd, 0, 'c', 1);
    AddNamed(hWnd, 0, 'd', 1);
    ShowWindow(hWnd, SW_SHOWNOACTIVATE);
    ok_shown(hWnd, 1, "abcd");
    UpdateWindow(hWnd);
    ok(!GetUpdateRect(hWnd, NULL, FALSE), "the list still has something to paint\n");

    /* a has the last index and the first place: every other item moves */
    ok(SendMessageW(hWnd, LVM_DELETEITEM, FindNamed(hWnd, 'a'), 0), "item a was not deleted\n");
    SetRectEmpty(&Update);
    ok(GetUpdateRect(hWnd, &Update, FALSE), "nothing to paint\n");
    ItemRect(hWnd, FindNamed(hWnd, 'b'), &Moved);
    ok(Update.top <= Moved.top && Update.bottom >= Moved.bottom, "paints %ld to %ld, item b is at %ld to %ld\n",
       Update.top, Update.bottom, Moved.top, Moved.bottom);
    DestroyWindow(hWnd);
}

/* an unusual number of items, so that few other allocations have the size of a layout array */
#define FAILED_ITEMS 29

static SIZE_T FailedSize;
static UINT FailedCount;

static HLOCAL WINAPI
HookLocalAlloc(UINT Flags, SIZE_T Size)
{
    if (!FailedSize || Size != FailedSize)
        return LocalAlloc(Flags, Size);
    FailedCount++;
    SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    return NULL;
}

static PULONG_PTR
FindImport(HMODULE Module, PCSTR Name)
{
    PBYTE Base = (PBYTE)Module;
    PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)(Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);
    PIMAGE_IMPORT_DESCRIPTOR Import;
    PIMAGE_THUNK_DATA Names, Functions;

    Import = (PIMAGE_IMPORT_DESCRIPTOR)(Base +
             Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    for (; Import->Name; Import++)
    {
        Names = (PIMAGE_THUNK_DATA)(Base + Import->OriginalFirstThunk);
        Functions = (PIMAGE_THUNK_DATA)(Base + Import->FirstThunk);
        for (; Names->u1.AddressOfData; Names++, Functions++)
        {
            if (!IMAGE_SNAP_BY_ORDINAL(Names->u1.Ordinal) &&
                !strcmp((PCSTR)((PIMAGE_IMPORT_BY_NAME)(Base + Names->u1.AddressOfData))->Name, Name))
                return (PULONG_PTR)&Functions->u1.Function;
        }
    }
    return NULL;
}

static ULONG_PTR
ReplaceImport(PULONG_PTR Import, ULONG_PTR Function)
{
    ULONG_PTR Old;
    DWORD Protect;

    if (!Import || !VirtualProtect(Import, sizeof(*Import), PAGE_READWRITE, &Protect))
        return 0;
    Old = *Import;
    *Import = Function;
    VirtualProtect(Import, sizeof(*Import), Protect, &Protect);
    return Old;
}

/* calls the function that the list view imports */
static HLOCAL
LocalAllocOfList(PULONG_PTR Import, SIZE_T Size)
{
    return ((HLOCAL (WINAPI *)(UINT, SIZE_T))*Import)(LPTR, Size);
}

static void
CheckOrderKeys(HWND hWnd, LPCSTR All)
{
    FocusNamed(hWnd, All[5]);
    PressKey(hWnd, VK_HOME, FALSE);
    ok_char(FocusedName(hWnd), All[0]);
    FocusNamed(hWnd, All[5]);
    PressKey(hWnd, VK_END, FALSE);
    ok_char(FocusedName(hWnd), All[FAILED_ITEMS - 1]);
    FocusNamed(hWnd, All[5]);
    PressKey(hWnd, VK_END, TRUE);
    ok_char(FocusedName(hWnd), All[FAILED_ITEMS - 1]);
    CheckSelected(hWnd, All, All + 5, __LINE__);
    FocusNamed(hWnd, All[5]);
    PressKey(hWnd, VK_HOME, TRUE);
    ok_char(FocusedName(hWnd), All[0]);
    ok_long((LONG)SendMessageW(hWnd, LVM_GETSELECTEDCOUNT, 0, 0), 6);
}

/* the headers must be above the first item, and the arrows and the page keys follow the shown order */
static void
CheckPositions(HWND hWnd, LPCSTR All, DWORD View)
{
    RECT Header = {0, LVGGR_HEADER}, Item = {LVIR_BOUNDS};

    ok_long((LONG)SendMessageW(hWnd, LVM_GETGROUPRECT, 1, (LPARAM)&Header), TRUE);
    ok(Header.bottom > Header.top, "the header is from %ld to %ld\n", Header.top, Header.bottom);
    ok_long(ListView_GetItemRect(hWnd, FindNamed(hWnd, All[0]), &Item, LVIR_BOUNDS), TRUE);
    ok(Item.top >= Header.bottom, "the first item is at %ld, the header ends at %ld\n", Item.top, Header.bottom);
    FocusNamed(hWnd, All[0]);
    PressKey(hWnd, VK_DOWN, FALSE);
    if (View == LV_VIEW_DETAILS)
        ok_char(FocusedName(hWnd), All[1]);
    else
        ok(FocusedName(hWnd) > All[0], "Down went from %c to %c\n", All[0], FocusedName(hWnd));
    PressKey(hWnd, VK_UP, FALSE);
    ok_char(FocusedName(hWnd), All[0]);
    PressKey(hWnd, VK_NEXT, FALSE);
    ok(FocusedName(hWnd) > All[0], "Page Down stayed on %c\n", All[0]);
}

/* the layout must follow a sort and a change of view when no array of one element for each item can be allocated */
static void
TestShownOrderLowMemory(void)
{
    /* for each item: an index, a position, and a number with an index */
    static const SIZE_T Sizes[] = {sizeof(INT), sizeof(POINT), sizeof(ULONGLONG) + 2 * sizeof(INT)};
    CHAR All[FAILED_ITEMS + 1] = "";
    PULONG_PTR Import;
    ULONG_PTR Old;
    HWND hWnd;
    UINT i, j;

    for (i = 0; i < _countof(Sizes); i++)
    {
        hWnd = CreateGroupedList(0, LV_VIEW_DETAILS);
        if (!hWnd)
            return;
        for (j = 0; j < FAILED_ITEMS; j++)
        {
            All[j] = (CHAR)('A' + j);
            AddNamed(hWnd, 0, All[j], 1);
        }
        ShowWindow(hWnd, SW_SHOWNOACTIVATE);
        UpdateWindow(hWnd);
        ok_shown(hWnd, 1, All);

        Import = FindImport((HMODULE)GetClassLongPtrW(hWnd, GCLP_HMODULE), "LocalAlloc");
        Old = ReplaceImport(Import, (ULONG_PTR)HookLocalAlloc);
        ok(Old != 0, "LocalAlloc of the list view was not replaced\n");
        if (!Old)
        {
            DestroyWindow(hWnd);
            return;
        }
        FailedCount = 0;
        FailedSize = FAILED_ITEMS * Sizes[i];
        ok(LocalAllocOfList(Import, FailedSize) == NULL, "the allocation did not fail\n");
        ok_long((LONG)SendMessageW(hWnd, LVM_SORTITEMS, 1, (LPARAM)CompareNames), TRUE);
        CheckOrderKeys(hWnd, All);
        CheckPositions(hWnd, All, LV_VIEW_DETAILS);
        SendMessageW(hWnd, LVM_SETVIEW, LV_VIEW_SMALLICON, 0);
        CheckOrderKeys(hWnd, All);
        CheckPositions(hWnd, All, LV_VIEW_SMALLICON);
        ok_shown(hWnd, 1, All);
        trace("%u allocations failed\n", FailedCount - 1);
        FailedSize = 0;

        /* and again with memory */
        SendMessageW(hWnd, LVM_SETVIEW, LV_VIEW_DETAILS, 0);
        CheckOrderKeys(hWnd, All);
        CheckPositions(hWnd, All, LV_VIEW_DETAILS);
        ok_shown(hWnd, 1, All);
        ReplaceImport(Import, Old);
        DestroyWindow(hWnd);
    }
}

START_TEST(ListViewGroupOrder)
{
    static const DWORD Views[] = {LV_VIEW_DETAILS, LV_VIEW_ICON, LV_VIEW_SMALLICON, LV_VIEW_TILE};
    UINT i;

    InitCommonControls();
    for (i = 0; i < _countof(Views); i++)
    {
        TestShownOrder(Views[i]);
        TestShownOrderSort(Views[i]);
        TestShownOrderClicks(Views[i]);
        TestShownOrderRepaint(Views[i]);
        TestShownOrderPage(Views[i]);
        TestShownOrderCollapsed(Views[i]);
    }
    TestShownOrderKeys();
    TestShownOrderLowMemory();
}
