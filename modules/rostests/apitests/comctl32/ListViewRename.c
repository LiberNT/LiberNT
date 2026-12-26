/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check the size and wrapping of an icon view label editor
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

START_TEST(ListViewRename)
{
    HWND Parent, List, Edit;
    LVITEMW Item = {0};
    RECT LongRect, ShortRect;
    DWORD Style;
    const int Spacing = 84;

    InitCommonControls();
    Parent = CreateWindowW(L"STATIC", NULL, WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                           0, 0, 500, 300, NULL, NULL, NULL, NULL);
    List = CreateWindowW(WC_LISTVIEWW, NULL, WS_CHILD | WS_VISIBLE | LVS_ICON | LVS_EDITLABELS,
                         0, 0, 460, 260, Parent, NULL, NULL, NULL);
    ok(List != NULL, "No list view\n");
    if (!List)
        goto done;

    SendMessageW(List, LVM_SETICONSPACING, 0, MAKELPARAM(Spacing, 80));
    Item.mask = LVIF_TEXT;
    Item.pszText = L"New OpenDocument Drawing.odg";
    ok(SendMessageW(List, LVM_INSERTITEMW, 0, (LPARAM)&Item) == 0, "Insert failed\n");
    SetFocus(List);
    Edit = (HWND)SendMessageW(List, LVM_EDITLABELW, 0, 0);
    ok(Edit != NULL, "No label editor\n");
    if (!Edit)
        goto done;

    Style = GetWindowLongW(Edit, GWL_STYLE);
    ok(Style & ES_MULTILINE, "Single-line icon editor, style %#lx\n", Style);
    ok(Style & ES_CENTER, "Icon label is not centered, style %#lx\n", Style);
    GetWindowRect(Edit, &LongRect);
    ok(LongRect.right - LongRect.left < 2 * Spacing, "Width %ld\n", LongRect.right - LongRect.left);
    ok(SendMessageW(Edit, EM_GETLINECOUNT, 0, 0) > 1, "The name does not wrap\n");
    SendMessageW(Edit, EM_SETSEL, 0, -1);
    SendMessageW(Edit, EM_REPLACESEL, TRUE, (LPARAM)L"a.odg");
    GetWindowRect(Edit, &ShortRect);
    ok(ShortRect.bottom - ShortRect.top < LongRect.bottom - LongRect.top,
       "Heights after shortening the name, %ld and %ld\n",
       LongRect.bottom - LongRect.top, ShortRect.bottom - ShortRect.top);
    ok(SendMessageW(Edit, EM_GETLINECOUNT, 0, 0) == 1, "Short name occupies multiple lines\n");
    SendMessageW(List, LVM_CANCELEDITLABEL, 0, 0);

done:
    DestroyWindow(Parent);
}
