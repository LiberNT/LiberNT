/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that arranging an icon list view updates its scroll bars
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

static void TestNextSlot(BOOL AlignLeft, INT Before, INT After, BOOL Wrap)
{
    const INT Spacing = 75;
    const INT Large = 840;
    const DWORD Style = WS_POPUP | LVS_ICON | (AlignLeft ? LVS_ALIGNLEFT : LVS_ALIGNTOP);
    HWND List = CreateWindowW(WC_LISTVIEWW, NULL, Style, 0, 0, AlignLeft ? Large : Before,
                              AlignLeft ? Before : Large, NULL, NULL, NULL, NULL);
    HIMAGELIST Images = ImageList_Create(32, 32, ILC_COLOR32, 1, 1);
    WCHAR Text[] = L"Folder";
    LVITEMW Item = { LVIF_TEXT | LVIF_IMAGE };
    RECT First, Last;
    const INT X = Wrap ? Spacing : 0;
    const INT Y = Wrap ? 0 : 6 * Spacing;

    ok(List && Images, "Cannot prepare icon view\n");
    if (List && Images)
    {
        ListView_SetImageList(List, Images, LVSIL_NORMAL);
        ListView_SetIconSpacing(List, Spacing, Spacing);
        ListView_SetExtendedListViewStyleEx(List, LVS_EX_SNAPTOGRID, LVS_EX_SNAPTOGRID);
        Item.pszText = Text;
        for (INT i = 0; i < 7; ++i)
        {
            if (i == 6)
                ok(MoveWindow(List, 0, 0, AlignLeft ? Large : After, AlignLeft ? After : Large, FALSE),
                   "Cannot resize the list\n");
            Item.iItem = i;
            ok(SendMessageW(List, LVM_INSERTITEMW, 0, (LPARAM)&Item) == i, "Cannot insert item %d\n", i);
        }
        if (ListView_GetItemRect(List, 0, &First, LVIR_ICON) && ListView_GetItemRect(List, 6, &Last, LVIR_ICON))
        {
            ok(Last.left - First.left == (AlignLeft ? X : Y) && Last.top - First.top == (AlignLeft ? Y : X),
               "Align left %d, resize %d to %d: last icon at %ld,%ld from first\n",
               AlignLeft, Before, After, Last.left - First.left, Last.top - First.top);
        }
        else
            ok(FALSE, "Cannot read icon bounds\n");
        ListView_SetImageList(List, NULL, LVSIL_NORMAL);
    }
    if (List)
        DestroyWindow(List);
    if (Images)
        ImageList_Destroy(Images);
}

static void TestNextSlots(void)
{
    for (INT Left = 0; Left <= 1; ++Left)
    {
        TestNextSlot(Left, 840, 475, TRUE);
        TestNextSlot(Left, 475, 840, FALSE);
        TestNextSlot(Left, 525, 524, TRUE);
        TestNextSlot(Left, 524, 525, FALSE);
    }
}

START_TEST(ListViewArrangeScroll)
{
    HWND List = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_POPUP | WS_VISIBLE | LVS_ICON, 0, 0, 400, 200, NULL, NULL,
                                NULL, NULL);
    SCROLLINFO Info = { sizeof(Info), SIF_RANGE | SIF_PAGE };
    RECT Client;
    POINT Last = { 0 };
    static const WCHAR Manifest[] = L"comctl32v5.manifest";
    WCHAR Path[MAX_PATH + ARRAYSIZE(Manifest)], *Separator;
    ACTCTXW Context = { sizeof(Context) };
    HANDLE ActCtx;
    ULONG_PTR Cookie;
    DWORD Length;

    ok(List != NULL, "The list view could not be created\n");
    if (!List)
        return;
    for (INT i = 0; i < 4; i++)
    {
        LVITEMW Item = { LVIF_TEXT, i };

        Item.pszText = (LPWSTR)L"Item";
        SendMessageW(List, LVM_INSERTITEMW, 0, (LPARAM)&Item);
    }
    ok(!(GetWindowLongPtrW(List, GWL_STYLE) & WS_VSCROLL), "Four items in one row show a vertical scroll bar\n");
    SendMessageW(List, LVM_SETICONSPACING, 0, MAKELPARAM(300, 150));
    trace("After LVM_SETICONSPACING the vertical scroll bar is %s\n",
          (GetWindowLongPtrW(List, GWL_STYLE) & WS_VSCROLL) ? "shown" : "hidden");
    ok(SendMessageW(List, LVM_ARRANGE, LVA_DEFAULT, 0), "The list view could not arrange its items\n");
    SendMessageW(List, LVM_GETITEMPOSITION, 3, (LPARAM)&Last);
    ok(Last.y >= 3 * 150, "The last item is at y %ld instead of the fourth row\n", Last.y);
    ok(GetWindowLongPtrW(List, GWL_STYLE) & WS_VSCROLL, "The arranged items do not show a vertical scroll bar\n");
    GetClientRect(List, &Client);
    ok(GetScrollInfo(List, SB_VERT, &Info), "The vertical scroll range could not be read\n");
    ok(Info.nMax > Last.y, "The vertical scroll range ends at %d, before the last item at %ld\n", Info.nMax, Last.y);
    ok(Info.nPage == (UINT)Client.bottom, "The vertical scroll page is %u instead of the client height %ld\n",
       Info.nPage, Client.bottom);
    DestroyWindow(List);

    winetest_push_context("version 6");
    TestNextSlots();
    winetest_pop_context();

    Length = GetModuleFileNameW(NULL, Path, MAX_PATH);
    if (!Length || Length >= MAX_PATH || !(Separator = wcsrchr(Path, L'\\')))
    {
        skip("Cannot locate the test executable\n");
        return;
    }
    wcscpy(Separator + 1, Manifest);
    Context.lpSource = Path;
    ActCtx = CreateActCtxW(&Context);
    if (ActCtx == INVALID_HANDLE_VALUE)
    {
        skip("Cannot load comctl32v5.manifest, error %lu\n", GetLastError());
        return;
    }
    if (ActivateActCtx(ActCtx, &Cookie))
    {
        winetest_push_context("version 5");
        TestNextSlots();
        winetest_pop_context();
        DeactivateActCtx(0, Cookie);
    }
    else
        ok(FALSE, "Cannot activate comctl32v5.manifest, error %lu\n", GetLastError());
    ReleaseActCtx(ActCtx);
}
