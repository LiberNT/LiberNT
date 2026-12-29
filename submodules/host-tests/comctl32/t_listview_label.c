/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     List view label geometry when the text metrics are unavailable
 * COPYRIGHT:   Copyright 2026 Erkin Alp Güney <erkinalp9035@gmail.com>
 *
 * Drives the production label calculation (LISTVIEW_GetItemMetrics, extracted from
 * dll/win32/comctl32/listview.c) with the cached text height at zero, the state a failed
 * GetTextMetricsW leaves behind: LISTVIEW_SaveTextMetrics only stores ntmHeight when the
 * query succeeds.  With the fix removed the guarded block divides by that zero, so the
 * test dies with SIGFPE instead of reporting a label rectangle.  The target is compiled at
 * -O0 on purpose: at -O1 the compiler sees the constant zero in the division and folds the
 * undefined behaviour away, which would hide the regression.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include <string.h>

#include <assert.h>

typedef int INT, LONG, BOOL;
#define TRUE 1
#define FALSE 0
typedef unsigned int UINT, DWORD;
typedef void *HWND, *HFONT, *HDC, *HANDLE;
typedef wchar_t WCHAR;
typedef const wchar_t *LPCWSTR;
typedef wchar_t *LPWSTR;

typedef struct { LONG left, top, right, bottom; } RECT;
typedef struct { LONG cx, cy; } SIZE;
typedef RECT *LPRECT;
typedef struct {
    UINT mask;
    int iItem, iSubItem;
    UINT state, stateMask;
    LPWSTR pszText;
    int cchTextMax;
    int iImage;
    void *lParam;
    int iIndent, iGroupId;
    UINT cColumns;
    void *puColumns;
    int *piColFmt;
    int iGroup;
} LVITEMW;

typedef struct { RECT rcHeader; } COLUMN_INFO;

typedef struct {
    UINT uView;
    HWND hwndSelf;
    HFONT hFont, hDefaultFont;
    DWORD dwStyle, dwLvExStyle;
    INT nItemWidth, nItemHeight;
    INT ntmHeight;
    HANDLE himlSmall, himlNormal, himlState;
    SIZE iconSize, iconStateSize;
} LISTVIEW_INFO;

#define LV_VIEW_ICON      0x0000
#define LV_VIEW_DETAILS   0x0001
#define LV_VIEW_SMALLICON 0x0002
#define LV_VIEW_LIST      0x0003
#define LV_VIEW_TILE      0x0004

#define LVIF_TEXT   0x0001
#define LVIF_STATE  0x0008
#define LVIF_INDENT 0x0010
#define LVIS_FOCUSED 0x0001
#define LVS_OWNERDRAWFIXED 0x0400
#define LVS_EX_SUBITEMIMAGES 0x00000002
#define I_IMAGECALLBACK (-1)

#define DT_TOP 0x00000000
#define DT_CENTER 0x00000001
#define DT_VCENTER 0x00000004
#define DT_WORDBREAK 0x00000010
#define DT_SINGLELINE 0x00000020
#define DT_NOCLIP 0x00000100
#define DT_CALCRECT 0x00000400
#define DT_NOPREFIX 0x00000800
#define DT_EDITCONTROL 0x00002000
#define DT_END_ELLIPSIS 0x00008000
#define DT_WORD_ELLIPSIS 0x00040000

/* The constants and macros the extracted function expects, as listview.c defines them. */
#define HEIGHT_PADDING 1
#define REPORT_MARGINX 2
#define ICON_TOP_PADDING_NOTHITABLE 2
#define ICON_TOP_PADDING_HITABLE    2
#define ICON_TOP_PADDING (ICON_TOP_PADDING_NOTHITABLE + ICON_TOP_PADDING_HITABLE)
#define ICON_BOTTOM_PADDING 4
#define MAX_EMPTYTEXT_SELECT_WIDTH 80
#define TILE_INSET_X 2
#define TILE_INSET_Y 1
#define TILE_IMAGE_PADDING 6
#define TRAILING_LABEL_PADDING 12
#define LV_ML_DT_FLAGS (DT_TOP | DT_NOPREFIX | DT_EDITCONTROL | DT_CENTER | DT_WORDBREAK | DT_WORD_ELLIPSIS | DT_END_ELLIPSIS)
#define LV_FL_DT_FLAGS (DT_TOP | DT_NOPREFIX | DT_EDITCONTROL | DT_CENTER | DT_WORDBREAK | DT_NOCLIP)
#define LV_SL_DT_FLAGS (DT_VCENTER | DT_NOPREFIX | DT_EDITCONTROL | DT_SINGLELINE | DT_WORD_ELLIPSIS | DT_END_ELLIPSIS)

#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define is_text(p) ((p) != NULL && (p) != (LPCWSTR)(intptr_t)-1 && (p)[0] != 0)
#define TRACE(...) ((void)0)
#define debuglvitem_t(item, unicode) ""
#define wine_dbgstr_rect(rc) ""

static int Failures;

static void SetRect(RECT *rc, LONG left, LONG top, LONG right, LONG bottom)
{
    rc->left = left;
    rc->top = top;
    rc->right = right;
    rc->bottom = bottom;
}

static void SetRectEmpty(RECT *rc)
{
    SetRect(rc, 0, 0, 0, 0);
}

static void OffsetRect(RECT *rc, LONG dx, LONG dy)
{
    rc->left += dx;
    rc->right += dx;
    rc->top += dy;
    rc->bottom += dy;
}

static void UnionRect(RECT *dst, const RECT *a, const RECT *b)
{
    dst->left = min(a->left, b->left);
    dst->top = min(a->top, b->top);
    dst->right = max(a->right, b->right);
    dst->bottom = max(a->bottom, b->bottom);
}

static COLUMN_INFO *LISTVIEW_GetColumnInfo(const LISTVIEW_INFO *infoPtr, int nSubItem)
{
    (void)infoPtr;
    (void)nSubItem;
    return NULL;
}

static HDC GetDC(HWND hwnd)
{
    (void)hwnd;
    return (HDC)(intptr_t)0x1000;
}

static HFONT SelectObject(HDC hdc, HFONT font)
{
    (void)hdc;
    return font;
}

static int ReleaseDC(HWND hwnd, HDC hdc)
{
    (void)hwnd;
    (void)hdc;
    return 1;
}

/* A label two 14-pixel lines high: 28 pixels, 30 pixels wide. */
#define LABEL_WIDTH  30
#define LABEL_HEIGHT 28

static int DrawTextW(HDC hdc, LPCWSTR text, int count, RECT *rc, UINT flags)
{
    (void)hdc;
    (void)text;
    (void)count;
    (void)flags;
    rc->right = rc->left + LABEL_WIDTH;
    rc->bottom = rc->top + LABEL_HEIGHT;
    return LABEL_HEIGHT;
}

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "line %d: %s\n", __LINE__, #expr); ++Failures; } } while (0)

#include "listview_item_metrics.h"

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
    Info.hFont = (HFONT)(intptr_t)1;
    Info.hDefaultFont = (HFONT)(intptr_t)1;
    Info.hwndSelf = (HWND)(intptr_t)1;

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
    fprintf(stderr, "label: %d..%d x %d..%d (ntmHeight %d)\n",
            Label.left, Label.right, Label.top, Label.bottom, Info.ntmHeight);

    CHECK(Label.left == 79);
    CHECK(Label.top == 6);
    CHECK(Label.right == 121);
    CHECK(Label.bottom == 35);
    CHECK(Label.right > Label.left && Label.bottom > Label.top);

    printf("label (%d,%d)-(%d,%d)\n", Label.left, Label.top, Label.right, Label.bottom);
    return Failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
