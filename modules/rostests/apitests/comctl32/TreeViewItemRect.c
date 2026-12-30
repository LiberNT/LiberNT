/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the item rectangles a tree view reports and hit tests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

#define ITEM_COUNT 4

static WNDPROC OldParentProc;
static HTREEITEM Items[ITEM_COUNT];
static RECT DrawRects[ITEM_COUNT];
static int Draws[ITEM_COUNT];

static LRESULT CALLBACK ParentProc(HWND Wnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_NOTIFY && ((const NMHDR *)lParam)->code == NM_CUSTOMDRAW)
    {
        const NMTVCUSTOMDRAW *Draw = (const NMTVCUSTOMDRAW *)lParam;
        int i;

        if (Draw->nmcd.dwDrawStage == CDDS_PREPAINT)
            return CDRF_NOTIFYITEMDRAW;

        if (Draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT)
        {
            for (i = 0; i < ITEM_COUNT; i++)
            {
                if ((HTREEITEM)Draw->nmcd.dwItemSpec == Items[i])
                {
                    DrawRects[i] = Draw->nmcd.rc;
                    Draws[i]++;
                }
            }
        }
        return CDRF_DODEFAULT;
    }

    return CallWindowProcA(OldParentProc, Wnd, Msg, wParam, lParam);
}

static void Pump(void)
{
    MSG Msg;

    while (PeekMessageA(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageA(&Msg);
}

static int HitItem(HWND Tree, LONG x, LONG y, UINT *Flags)
{
    TVHITTESTINFO Info = { { x, y } };
    HTREEITEM Item = (HTREEITEM)SendMessageA(Tree, TVM_HITTEST, 0, (LPARAM)&Info);
    int i;

    *Flags = Info.flags;
    for (i = 0; i < ITEM_COUNT; i++)
    {
        if (Item == Items[i])
            return i;
    }
    return -1;
}

static void TestTree(int Height, DWORD Style)
{
    HWND Parent, Tree;
    TVINSERTSTRUCTA Ins = { 0 };
    char Text[] = "item text";
    RECT Row, Label, Next;
    UINT Flags;
    int i, ItemHeight, Hit;

    winetest_push_context("height %d style %lx", Height, Style);
    Parent = CreateWindowExA(WS_EX_TOPMOST, "static", "parent", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 20, 20, 300, 260, NULL, NULL, NULL, NULL);
    OldParentProc = (WNDPROC)SetWindowLongPtrA(Parent, GWLP_WNDPROC, (LONG_PTR)ParentProc);
    Tree = CreateWindowExA(0, WC_TREEVIEWA, "", WS_CHILD | WS_VISIBLE | TVS_HASLINES | TVS_LINESATROOT | TVS_HASBUTTONS | Style,
                           0, 0, 200, 200, Parent, NULL, NULL, NULL);
    ok(Tree != NULL, "CreateWindowExA failed, error %lu\n", GetLastError());
    if (!Tree)
    {
        DestroyWindow(Parent);
        winetest_pop_context();
        return;
    }

    if (Height)
        SendMessageA(Tree, TVM_SETITEMHEIGHT, Height, 0);
    Ins.hParent = TVI_ROOT;
    Ins.hInsertAfter = TVI_LAST;
    Ins.item.mask = TVIF_TEXT;
    Ins.item.pszText = Text;
    for (i = 0; i < ITEM_COUNT; i++)
        Items[i] = (HTREEITEM)SendMessageA(Tree, TVM_INSERTITEMA, 0, (LPARAM)&Ins);
    memset(Draws, 0, sizeof(Draws));
    UpdateWindow(Tree);
    Pump();

    ItemHeight = (int)SendMessageA(Tree, TVM_GETITEMHEIGHT, 0, 0);
    if (Height)
        ok(ItemHeight == Height, "Item height %d\n", ItemHeight);

    for (i = 0; i < ITEM_COUNT - 1; i++)
    {
        *(HTREEITEM *)&Row = Items[i];
        ok(SendMessageA(Tree, TVM_GETITEMRECT, FALSE, (LPARAM)&Row), "%d: no row rectangle\n", i);
        *(HTREEITEM *)&Label = Items[i];
        ok(SendMessageA(Tree, TVM_GETITEMRECT, TRUE, (LPARAM)&Label), "%d: no label rectangle\n", i);
        *(HTREEITEM *)&Next = Items[i + 1];
        SendMessageA(Tree, TVM_GETITEMRECT, FALSE, (LPARAM)&Next);

        ok(Row.top == i * ItemHeight && Row.bottom == Row.top + ItemHeight, "%d: row %ld..%ld, item height %d\n", i, Row.top, Row.bottom, ItemHeight);
        ok(Next.top == Row.bottom, "%d: the next row starts at %ld, this one ends at %ld\n", i, Next.top, Row.bottom);
        ok(Label.top == Row.top && Label.bottom == Row.bottom, "%d: label %ld..%ld, row %ld..%ld\n", i, Label.top, Label.bottom, Row.top, Row.bottom);
        ok(Draws[i] >= 1, "%d: no custom draw\n", i);
        ok(EqualRect(&DrawRects[i], &Row), "%d: custom draw rectangle %s, row %s\n", i, wine_dbgstr_rect(&DrawRects[i]), wine_dbgstr_rect(&Row));

        Hit = HitItem(Tree, Label.left, Label.top, &Flags);
        ok(Hit == i && Flags == TVHT_ONITEMLABEL, "%d: first point of the label hits item %d flags %x\n", i, Hit, Flags);
        Hit = HitItem(Tree, Label.left, Label.bottom - 1, &Flags);
        ok(Hit == i && Flags == TVHT_ONITEMLABEL, "%d: last line of the label hits item %d flags %x\n", i, Hit, Flags);
        Hit = HitItem(Tree, Label.left, Label.bottom, &Flags);
        ok(Hit == i + 1 && Flags == TVHT_ONITEMLABEL, "%d: the line below the label hits item %d flags %x\n", i, Hit, Flags);
        Hit = HitItem(Tree, Label.right, Label.top + 1, &Flags);
        ok(Hit == i && Flags == TVHT_ONITEMLABEL, "%d: the right edge of the label hits item %d flags %x\n", i, Hit, Flags);
        Hit = HitItem(Tree, Label.right + 1, Label.top + 1, &Flags);
        ok(Hit == i && Flags == TVHT_ONITEMRIGHT, "%d: the point after the label hits item %d flags %x\n", i, Hit, Flags);
        Hit = HitItem(Tree, Label.left - 1, Label.top + 1, &Flags);
        ok(Hit == i && Flags != TVHT_ONITEMLABEL, "%d: the point before the label hits item %d flags %x\n", i, Hit, Flags);
    }

    SetWindowLongPtrA(Parent, GWLP_WNDPROC, (LONG_PTR)OldParentProc);
    DestroyWindow(Parent);
    Pump();
    winetest_pop_context();
}

static void TestAll(void)
{
    TestTree(0, 0);
    TestTree(21, TVS_NONEVENHEIGHT);
    TestTree(30, TVS_FULLROWSELECT);
}

START_TEST(TreeViewItemRect)
{
    ACTCTXW Context = { sizeof(Context) };
    WCHAR Path[MAX_PATH], *Separator;
    ULONG_PTR Cookie;
    HANDLE ActCtx;

    InitCommonControls();
    winetest_push_context("version 6");
    TestAll();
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
    TestAll();
    winetest_pop_context();
    DeactivateActCtx(0, Cookie);
    ReleaseActCtx(ActCtx);
}
