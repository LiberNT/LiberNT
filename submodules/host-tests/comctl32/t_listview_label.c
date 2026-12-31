/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     List view label geometry when the text metrics are unavailable
 * COPYRIGHT:   Copyright 2026 Erkin Alp Güney <erkinalp9035@gmail.com>
 *
 * Drives the production label calculation (LISTVIEW_GetItemMetrics of
 * dll/win32/comctl32/listview.c) with the cached text height at zero, the state a failed
 * GetTextMetricsW leaves behind: LISTVIEW_SaveTextMetrics only stores ntmHeight when the
 * query succeeds.  With the fix removed the guarded block divides by that zero, and the
 * target is built to stop at a division by zero on every processor.
 */

#include <hostcrt.h>
#include "dll/win32/comctl32/listview.c"
#include <hostcheck.h>
#include <hostwine.h>
#include <hostkernel32.h>
#include <hostuser32.h>

HDC WINAPI GetDC(HWND Window) { return (HDC)(ULONG_PTR)0x1000; }
HGDIOBJ WINAPI SelectObject(HDC Dc, HGDIOBJ Object) { return Object; }
int WINAPI ReleaseDC(HWND Window, HDC Dc) { return 1; }

/* A label two 14-pixel lines high: 28 pixels, 30 pixels wide. */
#define LABEL_WIDTH  30
#define LABEL_HEIGHT 28

int WINAPI
DrawTextW(HDC Dc, LPCWSTR Text, int Count, LPRECT Rect, UINT Flags)
{
    Rect->right = Rect->left + LABEL_WIDTH;
    Rect->bottom = Rect->top + LABEL_HEIGHT;
    return LABEL_HEIGHT;
}

int main(void)
{
    LISTVIEW_INFO Info;
    LVITEMW Item;
    RECT Label;
    WCHAR Text[] = L"item";

    memset(&Info, 0, sizeof(Info));
    Info.uView = LV_VIEW_ICON;
    Info.nItemWidth = 200;
    Info.nItemHeight = 80;
    Info.ntmHeight = 0;            /* the failed text-metrics query left the cached height at 0 */
    Info.hFont = (HFONT)(ULONG_PTR)1;
    Info.hDefaultFont = (HFONT)(ULONG_PTR)1;
    Info.hwndSelf = (HWND)(ULONG_PTR)1;

    memset(&Item, 0, sizeof(Item));
    Item.mask = LVIF_TEXT | LVIF_STATE;
    Item.stateMask = LVIS_FOCUSED;
    Item.state = 0;                /* not focused, so the oversized box path stays out of the way */
    Item.iSubItem = 0;
    Item.pszText = Text;

    memset(&Label, 0, sizeof(Label));
    LISTVIEW_GetItemMetrics(&Info, &Item, NULL, NULL, NULL, NULL, &Label);

    /* The box is 200x80 at the origin; the label is 42 wide (30 + TRAILING_LABEL_PADDING),
     * centred: left = (200 - 42) / 2 = 79, right = 79 + 42 = 121; top = ICON_TOP_PADDING_HITABLE
     * (2) + ICON_BOTTOM_PADDING (4) = 6; bottom = top + LABEL_HEIGHT (28) + HEIGHT_PADDING (1) = 35. */
    HOST_CHECK(Label.left == 79);
    HOST_CHECK(Label.top == 6);
    HOST_CHECK(Label.right == 121);
    HOST_CHECK(Label.bottom == 35);
    HOST_CHECK(Label.right > Label.left && Label.bottom > Label.top);

    return HOST_CHECK_DONE();
}
