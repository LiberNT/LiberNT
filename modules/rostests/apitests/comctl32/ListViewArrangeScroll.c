/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that arranging an icon list view updates its scroll bars
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>

START_TEST(ListViewArrangeScroll)
{
    HWND List = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_POPUP | WS_VISIBLE | LVS_ICON, 0, 0, 400, 200, NULL, NULL,
                                NULL, NULL);
    SCROLLINFO Info = { sizeof(Info), SIF_RANGE | SIF_PAGE };
    RECT Client;
    POINT Last = { 0 };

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
}
