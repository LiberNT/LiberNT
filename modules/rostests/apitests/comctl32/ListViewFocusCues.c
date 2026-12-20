/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a list view hides its focus rectangle while the UI state hides focus cues
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>

static
LONG
FocusDots(
    _In_ HWND List)
{
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 300, 200);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    RECT Fill = { 0, 0, 300, 200 }, Label = { LVIR_LABEL };
    LONG Dots = 0;

    FillRect(Memory, &Fill, GetStockObject(WHITE_BRUSH));
    SendMessageW(List, LVM_GETITEMRECT, 0, (LPARAM)&Label);
    SendMessageW(List, WM_PRINTCLIENT, (WPARAM)Memory, PRF_CLIENT);
    for (LONG X = Label.left + 2; X < Label.right - 2; X++)
    {
        Dots += GetPixel(Memory, X, Label.top) != RGB(255, 255, 255);
        Dots += GetPixel(Memory, X, Label.bottom - 1) != RGB(255, 255, 255);
    }
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
    return Dots;
}

START_TEST(ListViewFocusCues)
{
    INITCOMMONCONTROLSEX Init = { sizeof(Init), ICC_LISTVIEW_CLASSES };
    LVCOLUMNW Column = { LVCF_WIDTH | LVCF_TEXT, 0, 200, (LPWSTR)L"Name" };
    LVITEMW Item = { LVIF_TEXT | LVIF_STATE, 0, 0, LVIS_FOCUSED, LVIS_FOCUSED, (LPWSTR)L"item" };
    HWND Parent, List;
    MSG Message;

    InitCommonControlsEx(&Init);
    Parent = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 400, 300, NULL, NULL, NULL,
                             NULL);
    List = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | LVS_REPORT, 0, 0, 300, 200, Parent, NULL, NULL,
                           NULL);
    ok(List != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (List == NULL)
        return;
    SendMessageW(List, LVM_INSERTCOLUMNW, 0, (LPARAM)&Column);
    SendMessageW(List, LVM_INSERTITEMW, 0, (LPARAM)&Item);
    SendMessageW(List, LVM_SETBKCOLOR, 0, RGB(255, 255, 255));
    SendMessageW(List, LVM_SETTEXTBKCOLOR, 0, RGB(255, 255, 255));
    SetForegroundWindow(Parent);
    SetFocus(List);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    ok(GetFocus() == List, "The list view does not have the focus\n");

    SendMessageW(Parent, WM_CHANGEUISTATE, MAKEWPARAM(UIS_SET, UISF_HIDEFOCUS), 0);
    ok(SendMessageW(List, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS, "The list view does not hide focus cues\n");
    ok(FocusDots(List) == 0, "The list view draws a focus rectangle while focus cues are hidden (%ld dots)\n",
       FocusDots(List));

    SendMessageW(Parent, WM_CHANGEUISTATE, MAKEWPARAM(UIS_CLEAR, UISF_HIDEFOCUS), 0);
    ok(!(SendMessageW(List, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS), "The list view still hides focus cues\n");
    ok(FocusDots(List) > 0, "The list view draws no focus rectangle while focus cues are shown\n");
    DestroyWindow(Parent);
}
