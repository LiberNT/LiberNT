/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the room a list view gives to the items of a group
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>

#define LABEL_PADDING 4
#define STATE_PADDING 3
#define MAX_LABEL     200

static HFONT Font;
static HIMAGELIST SmallImages, NormalImages;
static INT Cell;
static INT Images;
static HWND Parent;
static WCHAR OwnerText[MAX_LABEL];
static LPCWSTR TextToDraw, TextToInsert;
static BOOL KeepText;

static LRESULT CALLBACK
ParentProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    NMHDR *Hdr = (NMHDR *)lParam;
    LVITEMW Item = {0};

    if (Msg != WM_NOTIFY)
        return DefWindowProcW(hWnd, Msg, wParam, lParam);

    if (Hdr->code == LVN_GETDISPINFOW)
    {
        NMLVDISPINFOW *Info = (NMLVDISPINFOW *)lParam;

        if (!(Info->item.mask & LVIF_TEXT))
            return 0;
        lstrcpynW(Info->item.pszText, OwnerText, Info->item.cchTextMax);
        if (TextToInsert)
        {
            Item.mask = LVIF_TEXT | LVIF_IMAGE | LVIF_GROUPID;
            Item.iGroupId = 1;
            Item.pszText = (LPWSTR)TextToInsert;
            TextToInsert = NULL;
            SendMessageW(Hdr->hwndFrom, LVM_INSERTITEMW, 0, (LPARAM)&Item);
        }
    }
    else if (Hdr->code == LVN_ENDLABELEDITW)
    {
        return TRUE;
    }
    else if (Hdr->code == NM_CUSTOMDRAW && TextToDraw)
    {
        NMLVCUSTOMDRAW *Draw = (NMLVCUSTOMDRAW *)lParam;

        if (Draw->nmcd.dwDrawStage == CDDS_PREPAINT)
            return CDRF_NOTIFYITEMDRAW;
        Item.pszText = (LPWSTR)TextToDraw;
        if (!KeepText)
            TextToDraw = NULL;
        SendMessageW(Hdr->hwndFrom, LVM_SETITEMTEXTW, 0, (LPARAM)&Item);
    }
    return 0;
}

static INT
TextWidth(LPCWSTR Text)
{
    HDC hdc = CreateCompatibleDC(NULL);
    HGDIOBJ Old = SelectObject(hdc, Font);
    SIZE Size = {0};

    GetTextExtentPoint32W(hdc, Text, lstrlenW(Text), &Size);
    SelectObject(hdc, Old);
    DeleteDC(hdc);
    return Size.cx;
}

static BOOL
MakeLabel(WCHAR *Label, INT Width)
{
    static const WCHAR Chars[] = L"nilmarft1Ws";
    signed char Last[600];
    INT Advance[_countof(Chars) - 1], i, x, Count = 0;
    WCHAR One[2] = {0};

    if (Width < 0 || Width >= (INT)_countof(Last))
        return FALSE;
    for (i = 0; i < (INT)_countof(Advance); i++)
    {
        One[0] = Chars[i];
        Advance[i] = TextWidth(One);
    }
    FillMemory(Last, sizeof(Last), 0xff);
    Last[0] = 0;
    for (x = 1; x <= Width; x++)
    {
        for (i = 0; i < (INT)_countof(Advance); i++)
        {
            if (x >= Advance[i] && Last[x - Advance[i]] != -1)
            {
                Last[x] = (signed char)i;
                break;
            }
        }
    }
    if (Last[Width] == -1)
        return FALSE;
    for (x = Width; x > 0 && Count < MAX_LABEL - 1; x -= Advance[(INT)Last[x]])
        Label[Count++] = Chars[(INT)Last[x]];
    Label[Count] = UNICODE_NULL;
    return TextWidth(Label) == Width;
}

static HWND
CreateGroupList(DWORD Style, INT Width, INT Height, BOOL Image, BOOL CheckBoxes)
{
    LVGROUP Group = {0};
    TEXTMETRICW Metrics;
    HGDIOBJ Old;
    HWND hWnd;
    HDC hdc;

    hWnd = CreateWindowExW(0, WC_LISTVIEWW, NULL,
                           WS_POPUP | WS_VISIBLE | LVS_SMALLICON | LVS_AUTOARRANGE | LVS_SHAREIMAGELISTS | Style,
                           0, 0, Width, Height, Parent, NULL, NULL, NULL);
    ok(hWnd != NULL, "no window\n");
    if (!hWnd)
        return NULL;
    SendMessageW(hWnd, WM_SETFONT, (WPARAM)Font, FALSE);
    Images = 0;
    if (Image)
    {
        SendMessageW(hWnd, LVM_SETIMAGELIST, LVSIL_SMALL, (LPARAM)SmallImages);
        SendMessageW(hWnd, LVM_SETIMAGELIST, LVSIL_NORMAL, (LPARAM)NormalImages);
        Images += 16;
    }
    if (CheckBoxes)
    {
        HIMAGELIST State;
        INT cx = 0, cy = 0;

        SendMessageW(hWnd, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_CHECKBOXES, LVS_EX_CHECKBOXES);
        State = (HIMAGELIST)SendMessageW(hWnd, LVM_GETIMAGELIST, LVSIL_STATE, 0);
        ImageList_GetIconSize(State, &cx, &cy);
        Images += cx + STATE_PADDING;
    }
    Group.cbSize = sizeof(Group);
    Group.mask = LVGF_HEADER | LVGF_GROUPID;
    Group.pszHeader = (LPWSTR)L"Group";
    Group.iGroupId = 1;
    SendMessageW(hWnd, LVM_INSERTGROUP, (WPARAM)-1, (LPARAM)&Group);
    SendMessageW(hWnd, LVM_ENABLEGROUPVIEW, TRUE, 0);
    /* Windows computes the size of a cell again here */
    SendMessageW(hWnd, LVM_DELETEALLITEMS, 0, 0);

    hdc = CreateCompatibleDC(NULL);
    Old = SelectObject(hdc, Font);
    GetTextMetricsW(hdc, &Metrics);
    SelectObject(hdc, Old);
    DeleteDC(hdc);
    Cell = 16 * Metrics.tmAveCharWidth + Images;
    return hWnd;
}

static void
AddItem(HWND hWnd, LPCWSTR Text)
{
    LVITEMW Item = {0};

    Item.mask = LVIF_TEXT | LVIF_IMAGE | LVIF_GROUPID;
    Item.iItem = 1000;
    Item.iGroupId = 1;
    Item.pszText = (LPWSTR)Text;
    SendMessageW(hWnd, LVM_INSERTITEMW, 0, (LPARAM)&Item);
}

static void
SetText(HWND hWnd, INT Index, LPCWSTR Text)
{
    LVITEMW Item = {0};

    Item.pszText = (LPWSTR)Text;
    SendMessageW(hWnd, LVM_SETITEMTEXTW, Index, (LPARAM)&Item);
}

static void
Paint(HWND hWnd)
{
    InvalidateRect(hWnd, NULL, TRUE);
    UpdateWindow(hWnd);
}

static RECT
GetRect(HWND hWnd, INT Index, INT Part)
{
    RECT Rect = {0};

    Rect.left = Part;
    SendMessageW(hWnd, LVM_GETITEMRECT, Index, (LPARAM)&Rect);
    return Rect;
}

static POINT
GetPos(HWND hWnd, INT Index)
{
    POINT Pos = {-1, -1};

    SendMessageW(hWnd, LVM_GETITEMPOSITION, Index, (LPARAM)&Pos);
    return Pos;
}

#define ExpectCell(hWnd, Index, Column, Row) ExpectCell_(__LINE__, hWnd, Index, Column, Row)
static void
ExpectCell_(INT Line, HWND hWnd, INT Index, INT Column, INT Row)
{
    POINT First = GetPos(hWnd, 0), Pos = GetPos(hWnd, Index);
    RECT Rect = GetRect(hWnd, 0, LVIR_BOUNDS);

    ok_(__FILE__, Line)(Pos.x == Column * Cell && Pos.y == First.y + Row * (Rect.bottom - Rect.top),
                        "item %d is at %ld,%ld, expected %d,%ld\n", Index, Pos.x, Pos.y,
                        Column * Cell, First.y + Row * (Rect.bottom - Rect.top));
}

static void
ExpectNoOverlap(HWND hWnd)
{
    INT i, j, Count = (INT)SendMessageW(hWnd, LVM_GETITEMCOUNT, 0, 0);
    RECT Common;

    for (i = 0; i < Count; i++)
    {
        for (j = i + 1; j < Count; j++)
        {
            RECT a = GetRect(hWnd, i, LVIR_BOUNDS), b = GetRect(hWnd, j, LVIR_BOUNDS);

            ok(!IntersectRect(&Common, &a, &b), "items %d and %d overlap by %ld\n", i, j,
               Common.right - Common.left);
        }
    }
}

static void
TestCellCount(BOOL Image, BOOL CheckBoxes)
{
    HWND hWnd = CreateGroupList(0, 900, 300, Image, CheckBoxes);
    WCHAR Label[MAX_LABEL];
    INT Cells, Extra;

    if (!hWnd)
        return;
    winetest_push_context("image %d, check boxes %d", Image, CheckBoxes);
    for (Cells = 1; Cells <= 3; Cells++)
    {
        for (Extra = 0; Extra <= 1; Extra++)
        {
            INT Width = Cells * Cell + Extra;
            RECT Rect;

            ok(MakeLabel(Label, Width - Images - LABEL_PADDING), "no label for %d\n", Width);
            SendMessageW(hWnd, LVM_DELETEALLITEMS, 0, 0);
            AddItem(hWnd, Label);
            AddItem(hWnd, L"b");
            winetest_push_context("item of %d pixels, cell of %d", Width, Cell);
            ExpectCell(hWnd, 1, Cells + Extra, 0);
            Rect = GetRect(hWnd, 0, LVIR_BOUNDS);
            ok_long(Rect.left, 0);
            ok_long(Rect.right, Width);
            Rect = GetRect(hWnd, 0, LVIR_LABEL);
            ok_long(Rect.left, Images);
            ok_long(Rect.right, Width);
            ExpectNoOverlap(hWnd);
            winetest_pop_context();
        }
    }
    winetest_pop_context();
    DestroyWindow(hWnd);
}

static void
TestRows(void)
{
    HWND hWnd = CreateGroupList(0, 300, 300, TRUE, FALSE);
    WCHAR Long[MAX_LABEL], Wide[MAX_LABEL];
    INT Bar = GetSystemMetrics(SM_CXVSCROLL);

    if (!hWnd)
        return;
    ok(MakeLabel(Long, Cell + 10), "no label\n");
    ok(MakeLabel(Wide, 3 * Cell + 100), "no label\n");

    SetWindowPos(hWnd, NULL, 0, 0, 2 * Cell + Bar, 300, SWP_NOMOVE | SWP_NOZORDER);
    AddItem(hWnd, L"a");
    AddItem(hWnd, Wide);
    AddItem(hWnd, L"b");
    AddItem(hWnd, L"c");
    AddItem(hWnd, Wide);
    ExpectCell(hWnd, 1, 1, 0);
    ExpectCell(hWnd, 2, 0, 1);
    ExpectCell(hWnd, 3, 1, 1);
    ExpectCell(hWnd, 4, 0, 2);
    ok_long(GetRect(hWnd, 1, LVIR_BOUNDS).right, Cell + 16 + 3 * Cell + 100 + LABEL_PADDING);
    ExpectNoOverlap(hWnd);

    SetText(hWnd, 0, L"");
    ok_long(GetRect(hWnd, 0, LVIR_LABEL).right, 16 + GetSystemMetrics(SM_CXICONSPACING) - GetSystemMetrics(SM_CXICON));
    SetText(hWnd, 0, L"a");
    UpdateWindow(hWnd);

    SetWindowPos(hWnd, NULL, 0, 0, 2 * Cell + Bar - 1, 300, SWP_NOMOVE | SWP_NOZORDER);
    ExpectCell(hWnd, 1, 0, 1);

    SetWindowPos(hWnd, NULL, 0, 0, 7 * Cell + Bar, 300, SWP_NOMOVE | SWP_NOZORDER);
    ExpectCell(hWnd, 1, 1, 0);
    ExpectCell(hWnd, 2, 6, 0);
    ExpectCell(hWnd, 3, 0, 1);
    ExpectCell(hWnd, 4, 1, 1);

    SetText(hWnd, 1, L"d");
    UpdateWindow(hWnd);
    ExpectCell(hWnd, 2, 2, 0);
    ExpectCell(hWnd, 3, 3, 0);
    ExpectCell(hWnd, 4, 4, 0);
    SetText(hWnd, 0, Long);
    UpdateWindow(hWnd);
    ExpectCell(hWnd, 1, 2, 0);
    ExpectCell(hWnd, 4, 5, 0);
    ExpectNoOverlap(hWnd);
    DestroyWindow(hWnd);
}

static void
TestCellWidth(void)
{
    HWND hWnd = CreateGroupList(0, 900, 300, TRUE, FALSE);
    INT Default = Cell;
    WCHAR Label[MAX_LABEL];

    if (!hWnd)
        return;
    ok_long((LONG)SendMessageW(hWnd, LVM_SETCOLUMNWIDTH, 0, 200), 0);
    Cell = 200;
    ok(MakeLabel(Label, Cell + 1 - Images - LABEL_PADDING), "no label\n");
    AddItem(hWnd, L"a");
    AddItem(hWnd, Label);
    AddItem(hWnd, L"b");
    ExpectCell(hWnd, 1, 1, 0);
    ExpectCell(hWnd, 2, 3, 0);
    ok_long(LOWORD(SendMessageW(hWnd, LVM_GETITEMSPACING, TRUE, 0)), Cell);
    ExpectNoOverlap(hWnd);

    SendMessageW(hWnd, LVM_DELETEALLITEMS, 0, 0);
    AddItem(hWnd, L"a");
    AddItem(hWnd, L"b");
    ExpectCell(hWnd, 1, 1, 0);

    SendMessageW(hWnd, LVM_SETCOLUMNWIDTH, 0, 0);
    ExpectCell(hWnd, 1, 1, 0);

    SendMessageW(hWnd, LVM_SETIMAGELIST, LVSIL_SMALL, (LPARAM)NormalImages);
    SendMessageW(hWnd, LVM_SETIMAGELIST, LVSIL_SMALL, (LPARAM)SmallImages);
    Cell = Default;
    ExpectCell(hWnd, 1, 1, 0);

    SendMessageW(hWnd, LVM_SETCOLUMNWIDTH, 0, 200);
    SendMessageW(hWnd, LVM_SETVIEW, LV_VIEW_ICON, 0);
    SendMessageW(hWnd, LVM_SETVIEW, LV_VIEW_SMALLICON, 0);
    ExpectCell(hWnd, 1, 1, 0);
    DestroyWindow(hWnd);
}

typedef enum { CELLS_KEPT, CELLS_AT_ONCE, CELLS_AT_PAINT, CELLS_DEFAULT } CELLS;

static INT CALLBACK
CompareItems(LPARAM First, LPARAM Second, LPARAM Context)
{
    return 0;
}

static INT CALLBACK
CompareGroups(INT First, INT Second, PVOID Context)
{
    return First - Second;
}

static void
AddGroup(HWND hWnd, INT Id)
{
    LVGROUP Group = {0};

    Group.cbSize = sizeof(Group);
    Group.mask = LVGF_HEADER | LVGF_GROUPID;
    Group.pszHeader = (LPWSTR)L"Group";
    Group.iGroupId = Id;
    SendMessageW(hWnd, LVM_INSERTGROUP, (WPARAM)-1, (LPARAM)&Group);
}

static void
SetGroupState(HWND hWnd, INT Id, UINT Mask, UINT State)
{
    LVGROUP Group = {0};

    Group.cbSize = sizeof(Group);
    Group.mask = LVGF_STATE;
    Group.stateMask = Mask;
    Group.state = State;
    SendMessageW(hWnd, LVM_SETGROUPINFO, Id, (LPARAM)&Group);
}

static CELLS
ChangeList(HWND hWnd, INT Change, LPCSTR *Name)
{
    LVGROUPMETRICS Metrics = {sizeof(Metrics), LVGMF_BORDERSIZE};
    HIMAGELIST Images16;
    HWND Edit;
    LVITEMW Item = {0};
    LVGROUP Group = {0};

    switch (Change)
    {
        case 0:
            *Name = "nothing";
            return CELLS_KEPT;
        case 1:
            *Name = "same size";
            SetWindowPos(hWnd, NULL, 0, 0, 900, 300, SWP_NOMOVE | SWP_NOZORDER);
            return CELLS_KEPT;
        case 2:
            *Name = "group header";
            Group.cbSize = sizeof(Group);
            Group.mask = LVGF_HEADER;
            Group.pszHeader = (LPWSTR)L"Other";
            SendMessageW(hWnd, LVM_SETGROUPINFO, 1, (LPARAM)&Group);
            return CELLS_KEPT;
        case 3:
            *Name = "selection";
            Item.state = Item.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
            SendMessageW(hWnd, LVM_SETITEMSTATE, 1, (LPARAM)&Item);
            return CELLS_KEPT;
        case 4:
            *Name = "image list of the same size";
            Images16 = ImageList_Create(16, 16, ILC_COLOR32, 1, 1);
            ImageList_SetImageCount(Images16, 1);
            SendMessageW(hWnd, LVM_SETIMAGELIST, LVSIL_SMALL, (LPARAM)Images16);
            SendMessageW(hWnd, LVM_SETIMAGELIST, LVSIL_SMALL, (LPARAM)SmallImages);
            ImageList_Destroy(Images16);
            return CELLS_KEPT;
        case 5:
            *Name = "no image list";
            SendMessageW(hWnd, LVM_SETIMAGELIST, LVSIL_SMALL, 0);
            return CELLS_KEPT;
        case 6:
            *Name = "width";
            SetWindowPos(hWnd, NULL, 0, 0, 825, 300, SWP_NOMOVE | SWP_NOZORDER);
            return CELLS_AT_ONCE;
        case 7:
            *Name = "height";
            SetWindowPos(hWnd, NULL, 0, 0, 900, 280, SWP_NOMOVE | SWP_NOZORDER);
            return CELLS_AT_ONCE;
        case 8:
            *Name = "LVM_ARRANGE";
            SendMessageW(hWnd, LVM_ARRANGE, LVA_DEFAULT, 0);
            return CELLS_AT_ONCE;
        case 9:
            *Name = "LVM_UPDATE";
            SendMessageW(hWnd, LVM_UPDATE, 0, 0);
            return CELLS_AT_ONCE;
        case 10:
            *Name = "new item";
            AddItem(hWnd, L"new");
            return CELLS_AT_ONCE;
        case 11:
            *Name = "deleted item";
            SendMessageW(hWnd, LVM_DELETEITEM, 2, 0);
            return CELLS_AT_ONCE;
        case 12:
            *Name = "item moved to another group";
            Item.mask = LVIF_GROUPID;
            Item.iItem = 2;
            Item.iGroupId = 2;
            SendMessageW(hWnd, LVM_SETITEMW, 0, (LPARAM)&Item);
            return CELLS_AT_ONCE;
        case 13:
            *Name = "LVM_SORTITEMS";
            SendMessageW(hWnd, LVM_SORTITEMS, 0, (LPARAM)CompareItems);
            return CELLS_AT_ONCE;
        case 14:
            *Name = "LVM_SORTGROUPS";
            SendMessageW(hWnd, LVM_SORTGROUPS, (WPARAM)CompareGroups, 0);
            return CELLS_AT_ONCE;
        case 15:
            *Name = "same font";
            SendMessageW(hWnd, WM_SETFONT, (WPARAM)Font, TRUE);
            return CELLS_AT_ONCE;
        case 16:
            *Name = "icon spacing";
            SendMessageW(hWnd, LVM_SETICONSPACING, 0, MAKELPARAM(120, 90));
            return CELLS_AT_ONCE;
        case 17:
            *Name = "state image list";
            SendMessageW(hWnd, LVM_SETIMAGELIST, LVSIL_STATE, (LPARAM)SmallImages);
            return CELLS_AT_ONCE;
        case 18:
            *Name = "group view off and on";
            SendMessageW(hWnd, LVM_ENABLEGROUPVIEW, FALSE, 0);
            SendMessageW(hWnd, LVM_ENABLEGROUPVIEW, TRUE, 0);
            return CELLS_AT_ONCE;
        case 19:
            *Name = "group metrics";
            SendMessageW(hWnd, LVM_SETGROUPMETRICS, 0, (LPARAM)&Metrics);
            return CELLS_AT_ONCE;
        case 20:
            *Name = "redraw off and on";
            SendMessageW(hWnd, WM_SETREDRAW, FALSE, 0);
            SendMessageW(hWnd, WM_SETREDRAW, TRUE, 0);
            return CELLS_AT_ONCE;
        case 21:
            *Name = "hidden and shown";
            ShowWindow(hWnd, SW_HIDE);
            ShowWindow(hWnd, SW_SHOWNA);
            return CELLS_AT_ONCE;
        case 22:
            *Name = "label";
            SetText(hWnd, 0, L"cba");
            return CELLS_AT_PAINT;
        case 23:
            *Name = "new group";
            AddGroup(hWnd, 3);
            return CELLS_AT_PAINT;
        case 24:
            *Name = "removed group";
            SendMessageW(hWnd, LVM_REMOVEGROUP, 2, 0);
            return CELLS_AT_PAINT;
        case 25:
            *Name = "collapsed group";
            SetGroupState(hWnd, 2, LVGS_COLLAPSIBLE | LVGS_COLLAPSED, LVGS_COLLAPSIBLE | LVGS_COLLAPSED);
            return CELLS_AT_PAINT;
        case 26:
            *Name = "image list of another size";
            SendMessageW(hWnd, LVM_SETIMAGELIST, LVSIL_SMALL, (LPARAM)NormalImages);
            SendMessageW(hWnd, LVM_SETIMAGELIST, LVSIL_SMALL, (LPARAM)SmallImages);
            return CELLS_DEFAULT;
        case 27:
            *Name = "another view and back";
            SendMessageW(hWnd, LVM_SETVIEW, LV_VIEW_DETAILS, 0);
            SendMessageW(hWnd, LVM_SETVIEW, LV_VIEW_SMALLICON, 0);
            return CELLS_DEFAULT;
        case 28:
            *Name = "another font";
            SendMessageW(hWnd, WM_SETFONT, (WPARAM)GetStockObject(SYSTEM_FONT), TRUE);
            return CELLS_AT_ONCE;
        case 29:
            *Name = "check boxes";
            SendMessageW(hWnd, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_CHECKBOXES, LVS_EX_CHECKBOXES);
            return CELLS_AT_ONCE;
        case 30:
            *Name = "image list removed and set again";
            SendMessageW(hWnd, LVM_SETIMAGELIST, LVSIL_SMALL, 0);
            SendMessageW(hWnd, LVM_SETIMAGELIST, LVSIL_SMALL, (LPARAM)SmallImages);
            return CELLS_KEPT;
        case 31:
            *Name = "cancelled rename";
            SetFocus(hWnd);
            Edit = (HWND)SendMessageW(hWnd, LVM_EDITLABELW, 0, 0);
            ok(Edit != NULL, "no edit box\n");
            SendMessageW(Edit, WM_KEYDOWN, VK_ESCAPE, 0);
            ok(!IsWindow(Edit) || !IsWindowVisible(Edit), "the edit box is still open\n");
            return CELLS_KEPT;
    }
    *Name = NULL;
    return CELLS_KEPT;
}

/* LVM_SETCOLUMNWIDTH alone does not move the items that are already shown; no width is set when Width is 0 */
static void
TestShownItems(INT Width)
{
    LPCSTR Name = "";
    INT Change;

    for (Change = 0; Name; Change++)
    {
        HWND hWnd = CreateGroupList(LVS_EDITLABELS, 900, 300, TRUE, FALSE);
        INT Default = Cell, Expected, Now, Later;
        CELLS Result;

        if (!hWnd)
            return;
        AddGroup(hWnd, 2);
        AddItem(hWnd, L"abc");
        AddItem(hWnd, L"xyz");
        AddItem(hWnd, L"d");
        UpdateWindow(hWnd);
        winetest_push_context("width %d, change %d", Width, Change);
        ok_long(GetPos(hWnd, 1).x, Default);
        if (Width)
            SendMessageW(hWnd, LVM_SETCOLUMNWIDTH, 0, Width);
        Expected = Width ? Width : Default;
        ok_long(LOWORD(SendMessageW(hWnd, LVM_GETITEMSPACING, TRUE, 0)), Expected);
        ok_long(GetPos(hWnd, 1).x, Default);
        Paint(hWnd);
        ok_long(GetPos(hWnd, 1).x, Default);

        Result = ChangeList(hWnd, Change, &Name);
        if (Name)
        {
            Now = Result == CELLS_AT_ONCE ? Expected : Default;
            Later = Result == CELLS_AT_ONCE || Result == CELLS_AT_PAINT ? Expected : Default;
            winetest_push_context("%s", Name);
            ok_long(LOWORD(SendMessageW(hWnd, LVM_GETITEMSPACING, TRUE, 0)),
                    Result == CELLS_DEFAULT ? Default : Expected);
            ok_long(GetPos(hWnd, 1).x, Now);
            Paint(hWnd);
            ok_long(GetPos(hWnd, 1).x, Later);
            winetest_pop_context();
        }
        winetest_pop_context();
        DestroyWindow(hWnd);
    }
}

/* the cells of shown items follow a new font only once the list was emptied */
static void
TestShownFont(void)
{
    HWND hWnd = CreateGroupList(0, 900, 300, TRUE, FALSE);
    HFONT OldFont = Font;
    INT Default = Cell;

    if (!hWnd)
        return;
    AddItem(hWnd, L"abc");
    AddItem(hWnd, L"xyz");
    Font = GetStockObject(SYSTEM_FONT);
    SendMessageW(hWnd, WM_SETFONT, (WPARAM)Font, TRUE);
    AddItem(hWnd, L"d");
    ok_long(GetPos(hWnd, 1).x, Default);
    ok_long(GetPos(hWnd, 2).x, 2 * Default);
    SendMessageW(hWnd, LVM_DELETEITEM, 2, 0);
    SendMessageW(hWnd, LVM_DELETEITEM, 1, 0);
    SendMessageW(hWnd, LVM_DELETEITEM, 0, 0);
    AddItem(hWnd, L"abc");
    AddItem(hWnd, L"xyz");
    ok_long(GetPos(hWnd, 1).x, Default);

    DestroyWindow(CreateGroupList(0, 900, 300, TRUE, FALSE));
    ok(Cell != Default, "both fonts give cells of %d\n", Cell);
    SendMessageW(hWnd, LVM_DELETEALLITEMS, 0, 0);
    AddItem(hWnd, L"abc");
    AddItem(hWnd, L"xyz");
    ok_long(GetPos(hWnd, 1).x, Cell);
    Font = OldFont;
    DestroyWindow(hWnd);
}

static void
TestColumns(INT View)
{
    static const DWORD Styles[] = {0, LVS_NOSCROLL};
    INT i, Bar = GetSystemMetrics(SM_CXVSCROLL), Step, Extra;

    for (i = 0; i < (INT)_countof(Styles); i++)
    {
        HWND hWnd = CreateGroupList(Styles[i], 900, 600, TRUE, FALSE);

        if (!hWnd)
            return;
        winetest_push_context("view %d, style %#lx", View, Styles[i]);
        ok_long((LONG)SendMessageW(hWnd, LVM_SETVIEW, View, 0), 1);
        AddItem(hWnd, L"a");
        AddItem(hWnd, L"b");
        AddItem(hWnd, L"c");
        Step = GetPos(hWnd, 1).x - GetPos(hWnd, 0).x;
        ok(Step > 0, "the second item is not in the first row\n");
        for (Extra = -1; Extra <= 0; Extra++)
        {
            SetWindowPos(hWnd, NULL, 0, 0, 3 * Step + (Styles[i] ? 0 : Bar) + Extra, 600, SWP_NOMOVE | SWP_NOZORDER);
            ok((GetPos(hWnd, 2).y == GetPos(hWnd, 0).y) == (Extra == 0), "%d: third item at %ld,%ld\n", Extra,
               GetPos(hWnd, 2).x, GetPos(hWnd, 2).y);
        }
        winetest_pop_context();
        DestroyWindow(hWnd);
    }
}

static void
TestHitTest(void)
{
    HWND hWnd = CreateGroupList(0, 900, 300, TRUE, FALSE);
    LVHITTESTINFO Hit = {{0}};
    WCHAR Long[MAX_LABEL];
    INT Right = 2 * Cell + 10;

    if (!hWnd)
        return;
    ok(MakeLabel(Long, Right - Images - LABEL_PADDING), "no label\n");
    AddItem(hWnd, Long);
    AddItem(hWnd, L"b");
    Hit.pt.y = GetPos(hWnd, 0).y + 5;
    Hit.pt.x = Right - 1;
    ok_long((LONG)SendMessageW(hWnd, LVM_HITTEST, 0, (LPARAM)&Hit), 0);
    ok_long(Hit.flags, LVHT_ONITEMLABEL);
    Hit.pt.x = Right;
    ok_long((LONG)SendMessageW(hWnd, LVM_HITTEST, 0, (LPARAM)&Hit), -1);
    Hit.pt.x = 3 * Cell;
    ok_long((LONG)SendMessageW(hWnd, LVM_HITTEST, 0, (LPARAM)&Hit), 1);
    ok_long(Hit.flags, LVHT_ONITEMICON);
    DestroyWindow(hWnd);
}

static void
TestNeighbours(void)
{
    /* cells of each label, and the items to the left and to the right of it on Windows 11 */
    static const struct { INT Cells, Left, Right; } Items[] =
    {
        {3, -1, 5}, {1, 5, -1}, {3, -1, 5}, {1, 5, -1}, {1, -1, 5}, {2, 4, 6}, {1, 5, -1}, {3, -1, 5},
    };
    HWND hWnd = CreateGroupList(LVS_SINGLESEL, 900, 300, TRUE, FALSE);
    LVITEMW Item = {0};
    WCHAR Label[MAX_LABEL];
    INT i, Pass;

    if (!hWnd)
        return;
    SetWindowPos(hWnd, NULL, 0, 0, 4 * Cell + GetSystemMetrics(SM_CXVSCROLL), 300, SWP_NOMOVE | SWP_NOZORDER);
    for (i = 0; i < (INT)_countof(Items); i++)
    {
        ok(MakeLabel(Label, Items[i].Cells * Cell - Images - LABEL_PADDING), "no label\n");
        AddItem(hWnd, Label);
    }
    ExpectCell(hWnd, 5, 1, 2);
    ExpectCell(hWnd, 7, 0, 3);
    for (i = 0; i < (INT)_countof(Items); i++)
    {
        for (Pass = 0; Pass < 2; Pass++)
        {
            INT Next = Pass ? Items[i].Right : Items[i].Left;

            winetest_push_context("item %d, %s", i, Pass ? "right" : "left");
            ok_long((LONG)SendMessageW(hWnd, LVM_GETNEXTITEM, i, Pass ? LVNI_TORIGHT : LVNI_TOLEFT), Next);
            Item.state = Item.stateMask = LVIS_FOCUSED | LVIS_SELECTED;
            SendMessageW(hWnd, LVM_SETITEMSTATE, i, (LPARAM)&Item);
            SendMessageW(hWnd, WM_KEYDOWN, Pass ? VK_RIGHT : VK_LEFT, 0);
            ok_long((LONG)SendMessageW(hWnd, LVM_GETNEXTITEM, -1, LVNI_FOCUSED), Next == -1 ? i : Next);
            winetest_pop_context();
        }
    }
    DestroyWindow(hWnd);

    hWnd = CreateGroupList(0, 900, 300, TRUE, FALSE);
    if (!hWnd)
        return;
    SetWindowPos(hWnd, NULL, 0, 0, 4 * Cell + GetSystemMetrics(SM_CXVSCROLL), 300, SWP_NOMOVE | SWP_NOZORDER);
    ok(MakeLabel(Label, 3 * Cell - Images - LABEL_PADDING), "no label\n");
    AddItem(hWnd, Label);
    AddItem(hWnd, L"b");
    ok_long((LONG)SendMessageW(hWnd, LVM_GETNEXTITEM, 0, LVNI_TORIGHT), 1);
    ok_long((LONG)SendMessageW(hWnd, LVM_GETNEXTITEM, 1, LVNI_TOLEFT), 0);
    DestroyWindow(hWnd);
}

static void
TestOwnerText(void)
{
    HWND hWnd = CreateGroupList(LVS_EDITLABELS, 900, 300, TRUE, FALSE), Edit;
    WCHAR Long[MAX_LABEL];

    if (!hWnd)
        return;
    ok(MakeLabel(Long, 2 * Cell - Images - LABEL_PADDING), "no label\n");
    lstrcpyW(OwnerText, L"a");
    AddItem(hWnd, LPSTR_TEXTCALLBACKW);
    AddItem(hWnd, L"b");
    Paint(hWnd);
    ExpectCell(hWnd, 1, 1, 0);

    /* a repaint alone does not measure the text again */
    lstrcpyW(OwnerText, Long);
    SendMessageW(hWnd, LVM_REDRAWITEMS, 0, 0);
    Paint(hWnd);
    ExpectCell(hWnd, 1, 1, 0);

    SetText(hWnd, 0, LPSTR_TEXTCALLBACKW);
    Paint(hWnd);
    ExpectCell(hWnd, 1, 2, 0);
    ok_long(GetRect(hWnd, 0, LVIR_BOUNDS).right, 2 * Cell);

    lstrcpyW(OwnerText, L"a");
    SetWindowPos(hWnd, NULL, 0, 0, 800, 300, SWP_NOMOVE | SWP_NOZORDER);
    Paint(hWnd);
    ExpectCell(hWnd, 1, 1, 0);

    SetFocus(hWnd);
    Edit = (HWND)SendMessageW(hWnd, LVM_EDITLABELW, 0, 0);
    ok(Edit != NULL, "no edit box\n");
    SetWindowTextW(Edit, Long);
    lstrcpyW(OwnerText, Long);
    SendMessageW(Edit, WM_KEYDOWN, VK_RETURN, 0);
    Paint(hWnd);
    ExpectCell(hWnd, 1, 2, 0);

    /* the owner inserts an item before the one it is asked about */
    SendMessageW(hWnd, LVM_DELETEALLITEMS, 0, 0);
    SendMessageW(hWnd, WM_SETREDRAW, FALSE, 0);
    TextToInsert = L"b";
    AddItem(hWnd, LPSTR_TEXTCALLBACKW);
    SendMessageW(hWnd, WM_SETREDRAW, TRUE, 0);
    Paint(hWnd);
    ok(TextToInsert == NULL, "no text was asked for\n");
    Paint(hWnd);
    ExpectCell(hWnd, 1, 0, 0);
    ExpectCell(hWnd, 0, 2, 0);
    ok_long(GetRect(hWnd, 1, LVIR_BOUNDS).right, 2 * Cell);
    DestroyWindow(hWnd);
}

static void
TestLabelChanges(void)
{
    HWND hWnd = CreateGroupList(0, 900, 300, TRUE, FALSE);
    WCHAR Long[MAX_LABEL];

    if (!hWnd)
        return;
    ok(MakeLabel(Long, 2 * Cell - Images - LABEL_PADDING), "no label\n");
    AddItem(hWnd, L"a");
    AddItem(hWnd, L"b");
    Paint(hWnd);
    TextToDraw = Long;
    Paint(hWnd);
    ok(TextToDraw == NULL, "nothing was drawn\n");
    /* the change asks for another paint */
    UpdateWindow(hWnd);
    ExpectCell(hWnd, 1, 2, 0);
    ok_long(GetRect(hWnd, 0, LVIR_BOUNDS).right, 2 * Cell);

    /* an owner that sets the callback text each time it draws an item; Windows 11 paints without end */
    if (is_reactos())
    {
        INT i;

        SetText(hWnd, 0, LPSTR_TEXTCALLBACKW);
        Paint(hWnd);
        KeepText = TRUE;
        TextToDraw = LPSTR_TEXTCALLBACKW;
        for (i = 0; i < 3; i++)
            UpdateWindow(hWnd);
        Paint(hWnd);
        UpdateWindow(hWnd);
        ok(!GetUpdateRect(hWnd, NULL, FALSE), "the list is still not painted\n");
        KeepText = FALSE;
        TextToDraw = NULL;
    }

    SetText(hWnd, 0, L"");
    Paint(hWnd);
    ExpectCell(hWnd, 1, 1, 0);
    SendMessageW(hWnd, LVM_SETICONSPACING, 0, MAKELPARAM(Cell, 90));
    ok_long(GetRect(hWnd, 0, LVIR_BOUNDS).right, Images + Cell);
    ExpectCell(hWnd, 1, 2, 0);
    DestroyWindow(hWnd);
}

START_TEST(ListViewGroupCells)
{
    INITCOMMONCONTROLSEX Init = {sizeof(Init), ICC_LISTVIEW_CLASSES};
    WNDCLASSW Class = {0};

    InitCommonControlsEx(&Init);
    Class.lpfnWndProc = ParentProc;
    Class.lpszClassName = L"ListViewGroupCellsParent";
    RegisterClassW(&Class);
    Parent = CreateWindowW(Class.lpszClassName, NULL, WS_POPUP | WS_VISIBLE, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    ok(Parent != NULL, "no parent\n");
    Font = GetStockObject(DEFAULT_GUI_FONT);
    SmallImages = ImageList_Create(16, 16, ILC_COLOR32, 1, 1);
    NormalImages = ImageList_Create(32, 32, ILC_COLOR32, 1, 1);
    ImageList_SetImageCount(SmallImages, 1);
    ImageList_SetImageCount(NormalImages, 1);

    TestCellCount(FALSE, FALSE);
    TestCellCount(TRUE, FALSE);
    TestCellCount(TRUE, TRUE);
    TestRows();
    TestCellWidth();
    TestShownItems(200);
    TestShownItems(66);
    TestShownItems(0);
    TestShownFont();
    TestColumns(LV_VIEW_SMALLICON);
    TestColumns(LV_VIEW_ICON);
    TestColumns(LV_VIEW_TILE);
    TestHitTest();
    TestNeighbours();
    TestOwnerText();
    TestLabelChanges();

    DestroyWindow(Parent);
    ImageList_Destroy(SmallImages);
    ImageList_Destroy(NormalImages);
}
