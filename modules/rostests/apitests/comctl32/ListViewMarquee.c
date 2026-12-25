/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Dragging a selection rectangle redraws only what changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

static WNDPROC OldListProc;
static BOOL Dragging;
static INT Paints, InnerPaints, ItemPaints, SelectedSeen;

/* Inside of every rectangle that reaches it, and in the item */
static const POINT Inner = { 150, 90 };
static POINT ItemPoint;

static LRESULT CALLBACK ListProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_PAINT && Dragging)
    {
        HRGN Region = CreateRectRgn(0, 0, 0, 0);

        GetUpdateRgn(Window, Region, FALSE);
        Paints++;
        InnerPaints += PtInRegion(Region, Inner.x, Inner.y) != 0;
        ItemPaints += PtInRegion(Region, ItemPoint.x, ItemPoint.y) != 0;
        SelectedSeen += SendMessageW(Window, LVM_GETITEMSTATE, 0, LVIS_SELECTED) == LVIS_SELECTED;
        DeleteObject(Region);
    }
    return CallWindowProcW(OldListProc, Window, Message, wParam, lParam);
}

START_TEST(ListViewMarquee)
{
    static const POINT Steps[] = { { 200, 120 }, { 100, 60 }, { 60, 40 }, { 5, 5 }, { 60, 41 }, { 101, 60 } };
    WCHAR Text[] = L"item";
    LVITEMW Item = { LVIF_TEXT };
    HWND List;
    RECT Rect = { LVIR_ICON };
    MSG Message;
    UINT i;

    InitCommonControls();
    List = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_POPUP | WS_VISIBLE | LVS_ICON, 0, 0, 400, 300, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
    ok(List != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!List)
        return;
    Item.pszText = Text;
    ok_int((INT)SendMessageW(List, LVM_INSERTITEMW, 0, (LPARAM)&Item), 0);
    SendMessageW(List, LVM_SETITEMPOSITION, 0, MAKELPARAM(10, 10));
    ok(SendMessageW(List, LVM_GETITEMRECT, 0, (LPARAM)&Rect) != 0, "Could not get the place of the item\n");
    ItemPoint.x = (Rect.left + Rect.right) / 2;
    ItemPoint.y = (Rect.top + Rect.bottom) / 2;
    ok(Rect.right < 100 && Rect.bottom < 90, "The item is at %s\n", wine_dbgstr_rect(&Rect));
    SetForegroundWindow(List);
    SetFocus(List);
    UpdateWindow(List);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);

    OldListProc = (WNDPROC)SetWindowLongPtrW(List, GWLP_WNDPROC, (LONG_PTR)ListProc);
    SetCursorPos(250, 150);
    for (i = 0; i < ARRAYSIZE(Steps); i++)
        PostMessageW(List, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(Steps[i].x, Steps[i].y));
    PostMessageW(List, WM_LBUTTONUP, 0, MAKELPARAM(Steps[i - 1].x, Steps[i - 1].y));
    Dragging = TRUE;
    SendMessageW(List, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(250, 150));
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    UpdateWindow(List);
    Dragging = FALSE;

    ok(ItemPaints > 0, "The item was not redrawn\n");
    ok(SelectedSeen > 0, "The item was not selected on the way\n");
    ok((SendMessageW(List, LVM_GETITEMSTATE, 0, LVIS_SELECTED) & LVIS_SELECTED) == 0, "The item is still selected\n");
    ok(!InnerPaints, "%d of %d paints redrew what the rectangle only surrounds\n", InnerPaints, Paints);
    DestroyWindow(List);
}
