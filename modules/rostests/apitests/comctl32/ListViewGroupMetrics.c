/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the place and the texts of list view groups
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include "wine/test.h"
#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <vssym32.h>

#define LIST_WIDTH  420
#define LIST_HEIGHT 300
#define IMAGE_SIZE  32
#define ITEM_COUNT  3

static HWND CreateList(DWORD View, BOOL Themed, HFONT Font)
{
    HWND hWnd = CreateWindowExW(0, WC_LISTVIEWW, NULL, WS_POPUP | WS_VISIBLE | LVS_REPORT | LVS_NOCOLUMNHEADER, 0, 0,
                                LIST_WIDTH, LIST_HEIGHT, NULL, NULL, GetModuleHandleW(NULL), NULL);
    HIMAGELIST Images = ImageList_Create(IMAGE_SIZE, IMAGE_SIZE, ILC_COLOR32 | ILC_MASK, 1, 0);
    LVCOLUMNW Column = {LVCF_WIDTH};

    if (!Themed)
        SetWindowTheme(hWnd, L"", L"");
    SendMessageW(hWnd, WM_SETFONT, (WPARAM)Font, FALSE);
    ImageList_SetImageCount(Images, 1);
    SendMessageW(hWnd, LVM_SETIMAGELIST, LVSIL_NORMAL, (LPARAM)Images);
    SendMessageW(hWnd, LVM_SETIMAGELIST, LVSIL_SMALL, (LPARAM)ImageList_Duplicate(Images));
    Column.cx = 100;
    SendMessageW(hWnd, LVM_INSERTCOLUMNW, 0, (LPARAM)&Column);
    SendMessageW(hWnd, LVM_SETVIEW, View, 0);
    return hWnd;
}

static void AddGroup(HWND hWnd, INT Id, UINT Align, UINT State, PCWSTR Subtitle, PCWSTR Footer, INT Items)
{
    LVGROUP Group = {sizeof(Group), LVGF_HEADER | LVGF_GROUPID | LVGF_ALIGN | LVGF_STATE};
    WCHAR Text[] = L"a";

    Group.pszHeader = (PWSTR)L"Group";
    Group.iGroupId = Id;
    Group.uAlign = Align;
    Group.state = Group.stateMask = State;
    if (Subtitle)
    {
        Group.mask |= LVGF_SUBTITLE;
        Group.pszSubtitle = (PWSTR)Subtitle;
    }
    if (Footer)
    {
        Group.mask |= LVGF_FOOTER;
        Group.pszFooter = (PWSTR)Footer;
    }
    ok(SendMessageW(hWnd, LVM_INSERTGROUP, -1, (LPARAM)&Group) >= 0, "Could not add group %d\n", Id);
    while (Items--)
    {
        LVITEMW Item = {LVIF_TEXT | LVIF_GROUPID};

        Item.iItem = MAXSHORT;
        Item.iGroupId = Id;
        Item.pszText = Text;
        SendMessageW(hWnd, LVM_INSERTITEMW, 0, (LPARAM)&Item);
    }
}

static void SetBorders(HWND hWnd, UINT Left, UINT Top, UINT Right, UINT Bottom)
{
    LVGROUPMETRICS Metrics = {sizeof(Metrics), LVGMF_BORDERSIZE, Left, Top, Right, Bottom};

    SendMessageW(hWnd, LVM_SETGROUPMETRICS, 0, (LPARAM)&Metrics);
}

static RECT GroupRect(HWND hWnd, INT Id, INT Type)
{
    RECT Rect = {0, Type};

    ok(SendMessageW(hWnd, LVM_GETGROUPRECT, Id, (LPARAM)&Rect), "No rectangle for group %d\n", Id);
    return Rect;
}

static RECT ItemRect(HWND hWnd, INT Item)
{
    RECT Rect = {LVIR_BOUNDS};

    ok(SendMessageW(hWnd, LVM_GETITEMRECT, Item, (LPARAM)&Rect), "No rectangle for item %d\n", Item);
    return Rect;
}

static RECT CellRect(HWND hWnd, INT Item, INT Column, INT Part)
{
    RECT Rect = {Part, Column, 5, 5};

    ok(SendMessageW(hWnd, LVM_GETSUBITEMRECT, Item, (LPARAM)&Rect), "No rectangle for item %d, column %d, part %d\n", Item, Column, Part);
    return Rect;
}

/* The theme can have a font of its own for the groups */
static INT GroupTextHeight(HWND hWnd, INT FontHeight)
{
    HTHEME hTheme = OpenThemeData(hWnd, L"ListView");
    TEXTMETRICW Metrics;
    HDC hDC;

    if (!hTheme)
        return FontHeight;
    hDC = GetDC(hWnd);
    if (IsThemePartDefined(hTheme, LVP_GROUPHEADER, 0) &&
        SUCCEEDED(GetThemeTextMetrics(hTheme, hDC, LVP_GROUPHEADER, LVGH_OPEN, &Metrics)))
    {
        FontHeight = Metrics.tmHeight;
    }
    ReleaseDC(hWnd, hDC);
    CloseThemeData(hTheme);
    return FontHeight;
}

static void TestLayout(DWORD View, BOOL Themed, HFONT Font, INT FontHeight)
{
    static const UINT Borders[][4] =
    {
        {0, 12, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 18}, {0, 0, 0, 5}, {0, 90, 0, 0}, {25, 0, 0, 0}, {0, 0, 250, 0}, {7, 40, 11, 40}
    };
    static const struct { UINT State; BOOL Subtitle, Footer; } Groups[] =
    {
        {0, FALSE, FALSE},
        {0, TRUE, FALSE},
        {0, FALSE, TRUE},
        {0, TRUE, TRUE},
        {LVGS_NOHEADER, TRUE, TRUE},
        {LVGS_COLLAPSIBLE | LVGS_COLLAPSED, FALSE, FALSE},
        {LVGS_COLLAPSIBLE | LVGS_COLLAPSED, TRUE, TRUE},
        {0, FALSE, FALSE},
    };
    HWND hWnd = CreateList(View, Themed, Font);
    INT TextHeight = Themed ? GroupTextHeight(hWnd, FontHeight) : FontHeight, ItemsLeft = 0, i, j, k;
    LVCOLUMNW Column = {LVCF_WIDTH};

    Column.cx = 80;
    SendMessageW(hWnd, LVM_INSERTCOLUMNW, 1, (LPARAM)&Column);
    for (i = 0; i < _countof(Groups); i++)
        AddGroup(hWnd, i, LVGA_HEADER_LEFT, Groups[i].State, Groups[i].Subtitle ? L"Subtitle" : NULL,
                 Groups[i].Footer ? L"Footer" : NULL, ITEM_COUNT);
    SendMessageW(hWnd, LVM_ENABLEGROUPVIEW, TRUE, 0);

    for (i = 0; i < _countof(Borders); i++)
    {
        INT Top = 0, Bottom = Borders[i][3], RowsHeight = 0, ItemHeight = 0, Left = View == LV_VIEW_DETAILS ? 0 : Borders[i][0];

        winetest_push_context("view %lu, theme %d, font %d, borders %u %u %u %u", View, Themed, FontHeight,
                              Borders[i][0], Borders[i][1], Borders[i][2], Borders[i][3]);
        SetBorders(hWnd, Borders[i][0], Borders[i][1], Borders[i][2], Borders[i][3]);
        for (j = 0; j < _countof(Groups); j++)
        {
            RECT Rect = GroupRect(hWnd, j, LVGGR_GROUP), Header = GroupRect(hWnd, j, LVGGR_HEADER);
            INT Texts = 2 + TextHeight * (Groups[j].Subtitle ? 2 : 1);
            INT Above = Themed ? max(Texts + 4, (INT)Borders[i][1]) : max(Texts, (INT)Borders[i][1]) + 12, Padding = Themed ? 3 : 12;
            INT Footer = max(Bottom, Groups[j].Footer ? TextHeight : 0), Height, Lines = 1;
            RECT First, Last;

            if (Groups[j].State & LVGS_NOHEADER)
            {
                Padding += Themed ? 0 : 12;
                Above = Footer = 0;
            }
            ok(Rect.top == Top, "Group %d: top %ld instead of %d\n", j, Rect.top, Top);
            if (Groups[j].State & LVGS_COLLAPSED)
            {
                RECT Hidden = {LVIR_BOUNDS, 1, 2, 3};
                POINT Pos = {-7, -9};

                ok(!SendMessageW(hWnd, LVM_GETITEMRECT, (WPARAM)j * ITEM_COUNT, (LPARAM)&Hidden), "Group %d: rectangle for a collapsed item\n", j);
                ok(IsRectEmpty(&Hidden) && !Hidden.left && !Hidden.top, "Group %d: collapsed item at %ld,%ld\n", j, Hidden.left, Hidden.top);
                ok(SendMessageW(hWnd, LVM_GETITEMPOSITION, (WPARAM)j * ITEM_COUNT, (LPARAM)&Pos), "Group %d: no position for a collapsed item\n", j);
                ok(View != LV_VIEW_DETAILS || (Pos.x == -7 && Pos.y == -9), "Group %d: position %ld,%ld for a collapsed item\n", j, Pos.x, Pos.y);
                /* The other columns of a collapsed item keep a place, from the bottom of the header */
                for (k = 0; View == LV_VIEW_DETAILS && k < ITEM_COUNT; k++)
                {
                    RECT Cell = CellRect(hWnd, j * ITEM_COUNT + k, 1, LVIR_BOUNDS);

                    ok(Cell.top == Header.bottom + k * (RowsHeight / ITEM_COUNT) && Cell.bottom - Cell.top == ItemHeight,
                       "Group %d: cell of the collapsed item %d from %ld to %ld, header until %ld\n", j, k, Cell.top, Cell.bottom, Header.bottom);
                }
                ok(Header.bottom - Header.top == Above - (Themed ? 0 : 12), "Group %d: collapsed header of %ld pixels, open %d\n", j,
                   Header.bottom - Header.top, Above);
                ok(Rect.bottom - Rect.top == Above + RowsHeight + Padding + Footer, "Group %d: %ld pixels, open %d\n", j,
                   Rect.bottom - Rect.top, Above + RowsHeight + Padding + Footer);
                Top += Above + Footer;
                continue;
            }
            ok(Header.bottom - Header.top == Above, "Group %d: header of %ld pixels instead of %d\n", j,
               Header.bottom - Header.top, Above);

            First = Last = ItemRect(hWnd, j * ITEM_COUNT);
            for (k = 1; k < ITEM_COUNT; k++)
            {
                RECT Pos = ItemRect(hWnd, j * ITEM_COUNT + k);

                if (Pos.top > Last.top)
                    Lines++;
                if (View == LV_VIEW_DETAILS)
                    ok(Pos.top == Last.bottom + 1, "Group %d: item %d at %ld, the one above ends at %ld\n", j, k, Pos.top, Last.bottom);
                Last = Pos;
            }
            if (!i && !j)
                ItemsLeft = First.left;
            ItemHeight = First.bottom - First.top;
            ok(First.left == ItemsLeft + Left, "Group %d: items at x %ld instead of %d\n", j, First.left, ItemsLeft + Left);
            ok(First.top - Rect.top == Above, "Group %d: items at y %ld instead of %d\n", j, First.top - Rect.top, Above);
            if (View == LV_VIEW_DETAILS)
                ok(Lines == ITEM_COUNT, "Group %d: %d lines\n", j, Lines);
            else
                ok(Borders[i][2] <= 200 || Lines > 1, "Group %d: %d lines\n", j, Lines);

            Height = Rect.bottom - Rect.top - Above - Padding - Footer;
            if (Lines > 1)
                ok(Height == (Last.top - First.top) / (Lines - 1) * Lines, "Group %d: %d pixels for %d lines, %ld between the first and the last\n",
                   j, Height, Lines, Last.top - First.top);
            if (!RowsHeight)
                RowsHeight = Height;
            ok(Height >= IMAGE_SIZE && Height == RowsHeight, "Group %d: %d pixels for the items instead of %d\n", j, Height, RowsHeight);
            Top = Rect.bottom;
        }
        winetest_pop_context();
    }
    DestroyWindow(hWnd);
}

static void TestPlaces(DWORD View)
{
    static const RECT Areas[] = {{20, 15, LIST_WIDTH, LIST_HEIGHT}, {0, 0, LIST_WIDTH, LIST_HEIGHT}};
    HWND hWnd = CreateList(View, FALSE, GetStockObject(DEFAULT_GUI_FONT));
    RECT Before, After, First, Header, Group;
    INT x = View == LV_VIEW_DETAILS ? 0 : Areas[0].left, y = View == LV_VIEW_DETAILS ? 0 : Areas[0].top;

    winetest_push_context("view %lu", View);
    AddGroup(hWnd, 0, LVGA_HEADER_LEFT, 0, NULL, NULL, 1);
    AddGroup(hWnd, 1, LVGA_HEADER_LEFT, 0, NULL, NULL, 0);
    AddGroup(hWnd, 2, LVGA_HEADER_LEFT, LVGS_HIDDEN, NULL, NULL, 1);
    SendMessageW(hWnd, LVM_ENABLEGROUPVIEW, TRUE, 0);

    /* A group without items has a place but takes no room */
    First = GroupRect(hWnd, 0, LVGGR_GROUP);
    Header = GroupRect(hWnd, 1, LVGGR_HEADER);
    Group = GroupRect(hWnd, 1, LVGGR_GROUP);
    ok(Group.top == First.bottom && Group.bottom == First.bottom, "Empty group from %ld to %ld, expected %ld\n",
       Group.top, Group.bottom, First.bottom);
    ok(Header.top == First.bottom && Header.bottom > Header.top, "Empty group: header from %ld to %ld\n", Header.top, Header.bottom);

    /* LVGS_HIDDEN does not hide a group */
    Group = GroupRect(hWnd, 2, LVGGR_GROUP);
    ok(Group.top == First.bottom && Group.bottom - Group.top == First.bottom - First.top, "Hidden group from %ld to %ld\n",
       Group.top, Group.bottom);

    Before = ItemRect(hWnd, 1);
    /* A work area moves the items, not the groups */
    SendMessageW(hWnd, LVM_SETWORKAREAS, 1, (LPARAM)&Areas[0]);
    After = ItemRect(hWnd, 1);
    ok(After.left == Before.left + x && After.top == Before.top + y, "Item at %ld,%ld instead of %ld,%ld\n",
       After.left, After.top, Before.left + x, Before.top + y);
    Header = GroupRect(hWnd, 2, LVGGR_GROUP);
    ok(EqualRect(&Header, &Group), "Group from %ld,%ld to %ld,%ld\n", Header.left, Header.top, Header.right, Header.bottom);
    SendMessageW(hWnd, LVM_SETWORKAREAS, 0, 0);
    After = ItemRect(hWnd, 1);
    ok(EqualRect(&After, &Before), "Item at %ld,%ld without a work area\n", After.left, After.top);

    /* The view is as wide as the longest row, without the borders */
    if (View != LV_VIEW_DETAILS)
    {
        RECT Rect;

        SendMessageW(hWnd, LVM_GETVIEWRECT, 0, (LPARAM)&Group);
        SetBorders(hWnd, 30, 0, 0, 0);
        SendMessageW(hWnd, LVM_GETVIEWRECT, 0, (LPARAM)&Rect);
        ok(Group.right - Group.left > 0 && Group.right - Group.left < LIST_WIDTH / 2, "View of %ld pixels\n", Group.right - Group.left);
        ok(Rect.right - Rect.left == Group.right - Group.left, "View of %ld pixels instead of %ld\n",
           Rect.right - Rect.left, Group.right - Group.left);
    }
    winetest_pop_context();
    DestroyWindow(hWnd);
}

/* A new font gives the same places as a list created with it */
static void TestFontChange(DWORD View, HFONT Font, HFONT NewFont)
{
    HWND hWnd = CreateList(View, FALSE, Font), hExpected = CreateList(View, FALSE, NewFont);
    HWND Lists[] = {hWnd, hExpected};
    INT i, j;

    winetest_push_context("view %lu", View);
    for (i = 0; i < _countof(Lists); i++)
    {
        for (j = 0; j < 2; j++)
            AddGroup(Lists[i], j, LVGA_HEADER_LEFT, 0, L"Subtitle", L"Footer", 1);
        SendMessageW(Lists[i], LVM_ENABLEGROUPVIEW, TRUE, 0);
        GroupRect(Lists[i], 0, LVGGR_GROUP);
    }
    SendMessageW(hWnd, WM_SETFONT, (WPARAM)NewFont, TRUE);
    for (i = 0; i < 2; i++)
    {
        RECT Rect = GroupRect(hWnd, i, LVGGR_GROUP), Expected = GroupRect(hExpected, i, LVGGR_GROUP);

        ok(Rect.top == Expected.top && Rect.bottom == Expected.bottom, "Group %d from %ld to %ld instead of %ld to %ld\n", i,
           Rect.top, Rect.bottom, Expected.top, Expected.bottom);
        Rect = GroupRect(hWnd, i, LVGGR_HEADER);
        Expected = GroupRect(hExpected, i, LVGGR_HEADER);
        ok(Rect.bottom - Rect.top == Expected.bottom - Expected.top, "Group %d: header of %ld pixels instead of %ld\n", i,
           Rect.bottom - Rect.top, Expected.bottom - Expected.top);
    }
    winetest_pop_context();
    DestroyWindow(hWnd);
    DestroyWindow(hExpected);
}

static BOOL HasGrid(HWND hWnd)
{
    BITMAPINFO Info = {{sizeof(BITMAPINFOHEADER), LIST_WIDTH, -LIST_HEIGHT, 1, 32, BI_RGB}};
    HDC hDC = CreateCompatibleDC(NULL);
    DWORD *Pixels = NULL;
    HBITMAP Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (void **)&Pixels, NULL, 0);
    HGDIOBJ Old = SelectObject(hDC, Bitmap);
    BOOL Ret = FALSE;

    ok(Bitmap != NULL, "Could not create the bitmap\n");
    if (Bitmap)
    {
        PatBlt(hDC, 0, 0, LIST_WIDTH, LIST_HEIGHT, WHITENESS);
        SendMessageW(hWnd, WM_PRINTCLIENT, (WPARAM)hDC, PRF_CLIENT | PRF_ERASEBKGND);
        GdiFlush();
        /* The line at the right of the only column, at the bottom of the list */
        Ret = (Pixels[(LIST_HEIGHT - 5) * LIST_WIDTH + 100] & 0xFFFFFF) != 0xFFFFFF ||
              (Pixels[(LIST_HEIGHT - 5) * LIST_WIDTH + 99] & 0xFFFFFF) != 0xFFFFFF;
    }
    SelectObject(hDC, Old);
    DeleteDC(hDC);
    if (Bitmap)
        DeleteObject(Bitmap);
    return Ret;
}

static void TestReport(HFONT Font)
{
    static const INT Parts[] = {LVIR_BOUNDS, LVIR_LABEL, LVIR_ICON};
    HWND hWnd = CreateList(LV_VIEW_DETAILS, FALSE, Font);
    LVCOLUMNW Column = {LVCF_WIDTH};
    RECT Item, Cell, Above = {0}, Below, Header;
    LVHITTESTINFO Hit = {{0}};
    INT i, j;

    AddGroup(hWnd, 0, LVGA_HEADER_LEFT, 0, NULL, NULL, 1);
    AddGroup(hWnd, 1, LVGA_HEADER_LEFT, LVGS_COLLAPSIBLE | LVGS_COLLAPSED, NULL, NULL, 1);
    AddGroup(hWnd, 2, LVGA_HEADER_LEFT, 0, NULL, NULL, 10);
    SendMessageW(hWnd, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_GRIDLINES, LVS_EX_GRIDLINES);
    ok(HasGrid(hWnd), "No grid without the group view\n");
    SendMessageW(hWnd, LVM_ENABLEGROUPVIEW, TRUE, 0);
    ok(!HasGrid(hWnd), "Grid in the group view\n");

    Column.cx = 80;
    SendMessageW(hWnd, LVM_INSERTCOLUMNW, 1, (LPARAM)&Column);
    Column.cx = 60;
    SendMessageW(hWnd, LVM_INSERTCOLUMNW, 2, (LPARAM)&Column);
    Item = ItemRect(hWnd, 2);
    Cell = CellRect(hWnd, 2, 1, LVIR_BOUNDS);
    ok(Cell.top == Item.top && Cell.bottom == Item.bottom && Cell.left == 100 && Cell.right == 180,
       "Cell %ld,%ld-%ld,%ld, item from %ld to %ld\n", Cell.left, Cell.top, Cell.right, Cell.bottom, Item.top, Item.bottom);
    SetRect(&Cell, LVIR_BOUNDS, 0, 5, 5);
    ok(!SendMessageW(hWnd, LVM_GETSUBITEMRECT, 1, (LPARAM)&Cell), "Rectangle for a collapsed item\n");
    ok(IsRectEmpty(&Cell), "Collapsed item at %ld,%ld\n", Cell.left, Cell.top);

    /* The other columns of the collapsed item are between the visible rows, also after a scroll */
    for (i = 0; i < 2; i++)
    {
        winetest_push_context("scroll %d", i);
        if (i)
        {
            ok(SendMessageW(hWnd, LVM_SCROLL, 0, 40), "Could not scroll\n");
            ok(ItemRect(hWnd, 0).top < Above.top, "Not scrolled\n");
        }
        Above = ItemRect(hWnd, 0);
        Below = ItemRect(hWnd, 2);
        Header = GroupRect(hWnd, 1, LVGGR_HEADER);
        for (j = 0; j < _countof(Parts); j++)
        {
            Cell = CellRect(hWnd, 1, 1, Parts[j]);
            ok(Cell.left == 100 && Cell.top == Header.bottom && Cell.top >= Above.bottom && Cell.top < Below.top,
               "Part %d at %ld,%ld, header until %ld, rows until %ld and from %ld\n", Parts[j], Cell.left, Cell.top,
               Header.bottom, Above.bottom, Below.top);
        }
        Cell = CellRect(hWnd, 1, 2, LVIR_BOUNDS);
        ok(Cell.left == 180 && Cell.right == 240 && Cell.top == Header.bottom && Cell.bottom - Cell.top == Above.bottom - Above.top,
           "Cell %ld,%ld-%ld,%ld, header until %ld\n", Cell.left, Cell.top, Cell.right, Cell.bottom, Header.bottom);
        /* It cannot be clicked there */
        Hit.pt.x = Cell.left + 5;
        Hit.pt.y = Cell.top + 1;
        ok(SendMessageW(hWnd, LVM_SUBITEMHITTEST, 0, (LPARAM)&Hit) == -1 && Hit.iItem == -1, "Hit item %d\n", Hit.iItem);
        winetest_pop_context();
    }
    DestroyWindow(hWnd);
}

/* Checks where the text of a line is, and its color unless it is CLR_NONE */
static void CheckText(const DWORD *Pixels, INT Top, INT Height, INT Align, COLORREF Color, PCSTR Name)
{
    DWORD Wanted = RGB(GetBValue(Color), GetGValue(Color), GetRValue(Color));
    INT x, y, First = LIST_WIDTH, Last = -1, Wrong = 0;

    for (y = Top; y < Top + Height; y++)
    {
        for (x = 0; x < LIST_WIDTH; x++)
        {
            DWORD Pixel = Pixels[y * LIST_WIDTH + x] & 0xFFFFFF;

            if (Pixel == 0xFFFFFF)
                continue;
            First = min(First, x);
            Last = max(Last, x);
            if (Color != CLR_NONE && Pixel != Wanted)
                Wrong++;
        }
    }
    ok(Last >= 0, "%s: no text\n", Name);
    if (Last < 0)
        return;
    ok(!Wrong, "%s: %d pixels of another color\n", Name, Wrong);
    if (Align == DT_LEFT)
        ok(First < 20 && Last < LIST_WIDTH / 2, "%s: text from %d to %d\n", Name, First, Last);
    else if (Align == DT_RIGHT)
        ok(First > LIST_WIDTH / 2 && Last >= LIST_WIDTH - 20, "%s: text from %d to %d\n", Name, First, Last);
    else
        ok(abs(First + Last - LIST_WIDTH) < 20, "%s: text from %d to %d\n", Name, First, Last);
}

static void TestTexts(BOOL Themed, HFONT Font, INT FontHeight)
{
    static const UINT Aligns[] =
    {
        LVGA_HEADER_LEFT | LVGA_FOOTER_LEFT, LVGA_HEADER_CENTER | LVGA_FOOTER_CENTER, LVGA_HEADER_RIGHT | LVGA_FOOTER_RIGHT,
        LVGA_HEADER_LEFT | LVGA_FOOTER_RIGHT, LVGA_HEADER_RIGHT
    };
    static const INT Expected[][2] =
    {
        {DT_LEFT, DT_LEFT}, {DT_CENTER, DT_CENTER}, {DT_RIGHT, DT_RIGHT}, {DT_LEFT, DT_RIGHT}, {DT_RIGHT, DT_LEFT}
    };
    BITMAPINFO Info = {{sizeof(BITMAPINFOHEADER), LIST_WIDTH, -2 * LIST_HEIGHT, 1, 32, BI_RGB}};
    LVGROUPMETRICS Metrics = {sizeof(Metrics), LVGMF_TEXTCOLOR | LVGMF_BORDERSIZE};
    HWND hWnd = CreateList(LV_VIEW_SMALLICON, Themed, Font);
    HDC hDC = CreateCompatibleDC(NULL);
    INT TextHeight = Themed ? GroupTextHeight(hWnd, FontHeight) : FontHeight, i;
    DWORD *Pixels = NULL;
    HBITMAP Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (void **)&Pixels, NULL, 0);
    HGDIOBJ Old = SelectObject(hDC, Bitmap);

    ok(Bitmap != NULL, "Could not create the bitmap\n");
    if (!Bitmap)
        goto Cleanup;
    SetWindowPos(hWnd, NULL, 0, 0, LIST_WIDTH, 2 * LIST_HEIGHT, SWP_NOMOVE | SWP_NOZORDER);
    Metrics.crHeader = RGB(255, 0, 0);
    Metrics.crFooter = RGB(0, 128, 0);
    SendMessageW(hWnd, LVM_SETGROUPMETRICS, 0, (LPARAM)&Metrics);
    for (i = 0; i < _countof(Aligns); i++)
        AddGroup(hWnd, i, Aligns[i], 0, L"Subtitle", L"Footer", 1);
    AddGroup(hWnd, i, LVGA_HEADER_LEFT, 0, NULL, NULL, 1);
    SendMessageW(hWnd, LVM_ENABLEGROUPVIEW, TRUE, 0);

    PatBlt(hDC, 0, 0, LIST_WIDTH, 2 * LIST_HEIGHT, WHITENESS);
    SendMessageW(hWnd, WM_PRINTCLIENT, (WPARAM)hDC, PRF_CLIENT | PRF_ERASEBKGND);
    GdiFlush();
    for (i = 0; i < _countof(Aligns); i++)
    {
        RECT Rect = GroupRect(hWnd, i, LVGGR_GROUP);

        winetest_push_context("theme %d, group %d", Themed, i);
        ok(TextHeight > 0 && Rect.top >= 0 && Rect.bottom <= 2 * LIST_HEIGHT, "Group from %ld to %ld\n", Rect.top, Rect.bottom);
        if (TextHeight > 0 && Rect.top >= 0 && Rect.bottom <= 2 * LIST_HEIGHT)
        {
            /* With a theme, a line is drawn next to the header and the theme has its own colors */
            if (Themed)
            {
                INT Pixel, Wrong = 0;

                for (Pixel = Rect.top * LIST_WIDTH; Pixel < Rect.bottom * LIST_WIDTH; Pixel++)
                    Wrong += (Pixels[Pixel] & 0xFFFFFF) == 0xFF0000 || (Pixels[Pixel] & 0xFFFFFF) == 0x008000;
                ok(!Wrong, "%d pixels in the colors of the application\n", Wrong);
            }
            else
                CheckText(Pixels, Rect.top + 2, TextHeight, Expected[i][0], Metrics.crHeader, "header");
            CheckText(Pixels, Rect.top + 2 + TextHeight, TextHeight, Expected[i][0], Themed ? CLR_NONE : Metrics.crHeader, "subtitle");
            CheckText(Pixels, Rect.bottom - TextHeight, TextHeight, Expected[i][1], Themed ? CLR_NONE : Metrics.crFooter, "footer");
        }
        winetest_pop_context();
    }

Cleanup:
    SelectObject(hDC, Old);
    DeleteDC(hDC);
    if (Bitmap)
        DeleteObject(Bitmap);
    DestroyWindow(hWnd);
}

START_TEST(ListViewGroupMetrics)
{
    static const DWORD Views[] = {LV_VIEW_SMALLICON, LV_VIEW_ICON, LV_VIEW_DETAILS};
    static const INT Sizes[] = {-11, -20};
    INT i, j, Themed;

    InitCommonControls();
    for (j = 0; j < _countof(Views); j++)
        TestPlaces(Views[j]);
    for (i = 0; i < _countof(Sizes); i++)
    {
        HFONT Font = CreateFontW(Sizes[i], 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0,
                                 NONANTIALIASED_QUALITY, 0, L"Tahoma");
        HDC hDC = GetDC(NULL);
        HGDIOBJ Old = SelectObject(hDC, Font);
        TEXTMETRICW Metrics;

        GetTextMetricsW(hDC, &Metrics);
        SelectObject(hDC, Old);
        ReleaseDC(NULL, hDC);
        for (Themed = 0; Themed < 2; Themed++)
        {
            if (Themed && !IsAppThemed())
            {
                skip("No theme\n");
                continue;
            }
            for (j = 0; j < _countof(Views); j++)
                TestLayout(Views[j], Themed, Font, Metrics.tmHeight);
            if (!i)
                TestTexts(Themed, Font, Metrics.tmHeight);
        }
        if (!i)
        {
            HFONT NewFont = CreateFontW(Sizes[1], 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0,
                                        NONANTIALIASED_QUALITY, 0, L"Tahoma");

            for (j = 0; j < _countof(Views); j++)
                TestFontChange(Views[j], Font, NewFont);
            TestReport(Font);
            DeleteObject(NewFont);
        }
        DeleteObject(Font);
    }
}
