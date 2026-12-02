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

START_TEST(ListViewListMode)
{
    ACTCTXW Context = { sizeof(Context) };
    WCHAR Path[MAX_PATH], *Separator;
    ULONG_PTR Cookie;
    HANDLE ActCtx;

    InitCommonControls();
    winetest_push_context("version 6");
    TestList();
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
    winetest_pop_context();
    DeactivateActCtx(0, Cookie);
    ReleaseActCtx(ActCtx);
}
