/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the column width and the label rectangle of a list view in list view
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

static const char LongText[] = "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz";

static int Width(HWND List)
{
    return (int)SendMessageA(List, LVM_GETCOLUMNWIDTH, 0, 0);
}

static int Add(HWND List, const char *Text)
{
    LVITEMA Item = { LVIF_TEXT };
    char Buffer[64];

    lstrcpynA(Buffer, Text, sizeof(Buffer));
    Item.iItem = 100;
    Item.pszText = Buffer;
    return (int)SendMessageA(List, LVM_INSERTITEMA, 0, (LPARAM)&Item);
}

static void CheckLabel_(int Line, HWND List, const char *Step, int ExpectedLeft)
{
    RECT Label = { LVIR_LABEL };
    int Column = Width(List);

    ok_(__FILE__, Line)(SendMessageA(List, LVM_GETITEMRECT, 0, (LPARAM)&Label), "%s: no label rectangle\n", Step);
    ok_(__FILE__, Line)(Label.left == ExpectedLeft && Label.right == Column, "%s: label %ld..%ld, expected %d..%d\n",
                        Step, Label.left, Label.right, ExpectedLeft, Column);
}
#define CheckLabel(List, Step, Left) CheckLabel_(__LINE__, List, Step, Left)

static void TestList(void)
{
    HWND List;
    HIMAGELIST Images;
    int Default, LongWidth, Current;

    List = CreateWindowExA(0, WC_LISTVIEWA, "", WS_POPUP | WS_VISIBLE | WS_BORDER | LVS_LIST, 10, 10, 300, 200, NULL, NULL, NULL, NULL);
    ok(List != NULL, "CreateWindowExA failed, error %lu\n", GetLastError());
    if (!List)
        return;

    Default = Width(List);
    ok(Default > 0, "Default column width %d\n", Default);

    Add(List, "");
    ok(Width(List) == Default, "Width %d with an empty label, default %d\n", Width(List), Default);
    CheckLabel(List, "empty label", 0);
    SendMessageA(List, LVM_DELETEALLITEMS, 0, 0);

    Add(List, "a");
    ok(Width(List) == Default, "Width %d with a short label, default %d\n", Width(List), Default);
    CheckLabel(List, "short label", 0);

    LongWidth = (int)SendMessageA(List, LVM_GETSTRINGWIDTHA, 0, (LPARAM)LongText);
    ok(LongWidth > Default, "The long label is %d wide, the default column %d\n", LongWidth, Default);
    Add(List, LongText);
    Current = Width(List);
    ok(Current == LongWidth + 12, "Width %d with a label %d wide\n", Current, LongWidth);
    CheckLabel(List, "long label in the list", 0);

    SendMessageA(List, LVM_DELETEITEM, 1, 0);
    ok(Width(List) == Current, "Width %d after the long item was deleted, was %d\n", Width(List), Current);

    SendMessageA(List, LVM_DELETEALLITEMS, 0, 0);
    ok(Width(List) == Default, "Width %d after all items were deleted, default %d\n", Width(List), Default);

    Add(List, "a");
    Images = ImageList_Create(16, 16, ILC_COLOR, 1, 1);
    SendMessageA(List, LVM_SETIMAGELIST, LVSIL_SMALL, (LPARAM)Images);
    ok(Width(List) == Default + 16, "Width %d with a small image list, default %d\n", Width(List), Default);
    CheckLabel(List, "with a small image list", 16);

    SendMessageA(List, LVM_SETCOLUMNWIDTH, 0, 77);
    ok(Width(List) == 77, "Width %d after LVM_SETCOLUMNWIDTH\n", Width(List));
    Add(List, LongText);
    ok(Width(List) == 77, "Width %d with a long label after LVM_SETCOLUMNWIDTH\n", Width(List));
    CheckLabel(List, "explicit width", 16);

    DestroyWindow(List);
    ImageList_Destroy(Images);
}

static int CharWidth(HFONT Font, BOOL Version6)
{
    HDC Dc = GetDC(NULL);
    HFONT Old = SelectObject(Dc, Font);
    TEXTMETRICA Metric;
    SIZE Size;
    int Width;

    GetTextMetricsA(Dc, &Metric);
    GetTextExtentPoint32A(Dc, "0", 1, &Size);
    Width = Version6 ? Metric.tmAveCharWidth : Size.cx;
    SelectObject(Dc, Old);
    ReleaseDC(NULL, Dc);
    return Width;
}

static void TestDefaultWidth(BOOL Version6)
{
    static char Wide[] = "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW"
                         "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW"
                         "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW";
    LOGFONTA LogFont;
    HFONT IconFont, System = GetStockObject(SYSTEM_FONT);
    LVITEMA Item = { LVIF_TEXT };
    HWND List;
    int Expected, Current;

    SystemParametersInfoA(SPI_GETICONTITLELOGFONT, sizeof(LogFont), &LogFont, 0);
    IconFont = CreateFontIndirectA(&LogFont);
    Expected = 16 * CharWidth(IconFont, Version6);
    DeleteObject(IconFont);

    List = CreateWindowExA(0, WC_LISTVIEWA, "", WS_POPUP | WS_VISIBLE | WS_BORDER | LVS_LIST, 10, 10, 300, 200, NULL, NULL, NULL, NULL);
    ok(Width(List) == Expected, "Default width %d, expected 16 characters, %d\n", Width(List), Expected);

    SendMessageA(List, WM_SETFONT, (WPARAM)System, TRUE);
    ok(Width(List) == Expected, "Width %d after WM_SETFONT, was %d\n", Width(List), Expected);
    Add(List, "a");
    SendMessageA(List, LVM_DELETEALLITEMS, 0, 0);
    Expected = 16 * CharWidth(System, Version6);
    ok(Width(List) == Expected, "Width %d of the emptied list with the system font, expected %d\n", Width(List), Expected);

    Item.iItem = 0;
    Item.pszText = Wide;
    SendMessageA(List, LVM_INSERTITEMA, 0, (LPARAM)&Item);
    Current = (int)SendMessageA(List, LVM_GETSTRINGWIDTHA, 0, (LPARAM)Wide);
    if (Current + 12 > GetSystemMetrics(SM_CXSCREEN))
        ok(Width(List) == GetSystemMetrics(SM_CXSCREEN), "Width %d for a label %d wide on a screen %d wide\n", Width(List), Current, GetSystemMetrics(SM_CXSCREEN));
    else
        skip("The screen is wider than the longest label\n");
    DestroyWindow(List);
}

static HWND Create(DWORD View)
{
    return CreateWindowExA(0, WC_LISTVIEWA, "", WS_POPUP | WS_VISIBLE | WS_BORDER | View, 10, 10, 300, 200, NULL, NULL, NULL, NULL);
}

static void ToView(HWND List, DWORD View)
{
    SetWindowLongA(List, GWL_STYLE, (GetWindowLongA(List, GWL_STYLE) & ~LVS_TYPEMASK) | View);
}

static void TestViewSwitch(BOOL Version6)
{
    static const DWORD Views[] = { LVS_ICON, LVS_SMALLICON, LVS_REPORT };
    HWND List;
    HIMAGELIST Images;
    int Default, Short, LongWidth, Empty, i;
    BOOL Fitted;

    List = Create(LVS_LIST);
    ok(List != NULL, "CreateWindowExA failed, error %lu\n", GetLastError());
    if (!List)
        return;
    Default = Width(List);
    Short = (int)SendMessageA(List, LVM_GETSTRINGWIDTHA, 0, (LPARAM)"a") + 12;
    LongWidth = (int)SendMessageA(List, LVM_GETSTRINGWIDTHA, 0, (LPARAM)LongText) + 12;
    ok(Short < Default && Default < LongWidth, "Widths %d, %d, %d\n", Short, Default, LongWidth);

    SendMessageA(List, LVM_SETCOLUMNWIDTH, 0, 50);
    ToView(List, LVS_ICON);
    ToView(List, LVS_LIST);
    ok(Width(List) == 50, "Width %d after a view change, was set to 50\n", Width(List));
    Add(List, "a");
    ok(Width(List) == 50, "Width %d with an item, was set to 50\n", Width(List));
    DestroyWindow(List);

    for (i = 0; i < ARRAYSIZE(Views); i++)
    {
        winetest_push_context("from view %lu", Views[i]);
        Fitted = Version6 || Views[i] == LVS_ICON;
        Empty = Fitted ? 8 : Default;

        List = Create(Views[i]);
        ToView(List, LVS_LIST);
        ok(Width(List) == Empty, "Width %d of the empty list, expected %d\n", Width(List), Empty);
        Add(List, "a");
        ok(Width(List) == (Fitted ? Short : Default), "Width %d with a short label, expected %d\n", Width(List), Fitted ? Short : Default);
        Add(List, LongText);
        ok(Width(List) == LongWidth, "Width %d with a long label, expected %d\n", Width(List), LongWidth);
        SendMessageA(List, LVM_DELETEALLITEMS, 0, 0);
        ok(Width(List) == Default, "Width %d after all items were deleted, default %d\n", Width(List), Default);
        Add(List, "a");
        ok(Width(List) == Default, "Width %d with a short label after all items were deleted, default %d\n", Width(List), Default);
        ToView(List, Views[i]);
        ToView(List, LVS_LIST);
        ok(Width(List) == (Fitted ? Short : Default), "Width %d after the second view change, expected %d\n", Width(List), Fitted ? Short : Default);
        SendMessageA(List, LVM_DELETEITEM, 0, 0);
        ok(Width(List) == (Fitted ? Short : Default), "Width %d after the only item was deleted, expected %d\n", Width(List), Fitted ? Short : Default);
        DestroyWindow(List);

        List = Create(Views[i]);
        Add(List, LongText);
        ToView(List, LVS_LIST);
        ok(Width(List) == LongWidth, "Width %d for a long label added before the view change, expected %d\n", Width(List), LongWidth);
        DestroyWindow(List);

        List = Create(Views[i]);
        Images = ImageList_Create(16, 16, ILC_COLOR, 1, 1);
        SendMessageA(List, LVM_SETIMAGELIST, LVSIL_SMALL, (LPARAM)Images);
        ToView(List, LVS_LIST);
        ok(Width(List) == Empty + 16, "Width %d of the empty list with images, expected %d\n", Width(List), Empty + 16);
        Add(List, "a");
        ok(Width(List) == (Fitted ? Short : Default) + 16, "Width %d with images and a short label, expected %d\n", Width(List), (Fitted ? Short : Default) + 16);
        DestroyWindow(List);
        ImageList_Destroy(Images);
        winetest_pop_context();
    }

    if (Version6)
    {
        List = Create(LVS_REPORT);
        ok(SendMessageA(List, LVM_SETVIEW, LV_VIEW_LIST, 0) == 1, "LVM_SETVIEW failed\n");
        ok(Width(List) == 8, "Width %d of the empty list after LVM_SETVIEW\n", Width(List));
        Add(List, "a");
        ok(Width(List) == Short, "Width %d with a short label after LVM_SETVIEW, expected %d\n", Width(List), Short);
        DestroyWindow(List);
    }
}

START_TEST(ListViewListMode)
{
    ACTCTXW Context = { sizeof(Context) };
    WCHAR Path[MAX_PATH], *Separator;
    ULONG_PTR Cookie;
    HANDLE ActCtx;

    InitCommonControls();
    winetest_push_context("version 6");
    TestList();
    TestViewSwitch(TRUE);
    TestDefaultWidth(TRUE);
    winetest_pop_context();

    GetModuleFileNameW(NULL, Path, MAX_PATH);
    Separator = wcsrchr(Path, L'\\');
    if (Separator)
        wcscpy(Separator + 1, L"comctl32v5.manifest");
    Context.lpSource = Path;
    ActCtx = CreateActCtxW(&Context);
    if (ActCtx == INVALID_HANDLE_VALUE || !ActivateActCtx(ActCtx, &Cookie))
    {
        skip("comctl32v5.manifest is not next to the test\n");
        return;
    }

    winetest_push_context("version 5");
    TestList();
    TestViewSwitch(FALSE);
    TestDefaultWidth(FALSE);
    winetest_pop_context();
    DeactivateActCtx(0, Cookie);
    ReleaseActCtx(ActCtx);
}
