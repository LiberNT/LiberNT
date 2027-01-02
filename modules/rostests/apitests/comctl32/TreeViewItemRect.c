/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the item rectangles a tree view reports and hit tests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>

#define ITEM_COUNT 4

static WNDPROC OldParentProc;
static HTREEITEM Items[ITEM_COUNT];
static RECT DrawRects[ITEM_COUNT];
static int Draws[ITEM_COUNT];
static HBRUSH FillBrush;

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
            if (FillBrush)
            {
                FillRect(Draw->nmcd.hdc, &Draw->nmcd.rc, FillBrush);
                return CDRF_SKIPDEFAULT;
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

static HWND CreateTree(HWND *Parent, int Height, DWORD Style)
{
    TVINSERTSTRUCTA Ins = { 0 };
    char Text[] = "item text";
    HWND Tree;
    int i;

    *Parent = CreateWindowExA(WS_EX_TOPMOST, "static", "parent", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 20, 20, 300, 260, NULL, NULL, NULL, NULL);
    OldParentProc = (WNDPROC)SetWindowLongPtrA(*Parent, GWLP_WNDPROC, (LONG_PTR)ParentProc);
    Tree = CreateWindowExA(0, WC_TREEVIEWA, "", WS_CHILD | WS_VISIBLE | TVS_SHOWSELALWAYS | Style, 0, 0, 200, 200, *Parent, NULL, NULL, NULL);
    ok(Tree != NULL, "CreateWindowExA failed, error %lu\n", GetLastError());
    SetWindowTheme(Tree, L"", L"");
    SendMessageA(Tree, TVM_SETITEMHEIGHT, Height, 0);
    Ins.hParent = TVI_ROOT;
    Ins.hInsertAfter = TVI_LAST;
    Ins.item.mask = TVIF_TEXT;
    Ins.item.pszText = Text;
    for (i = 0; i < ITEM_COUNT; i++)
        Items[i] = (HTREEITEM)SendMessageA(Tree, TVM_INSERTITEMA, 0, (LPARAM)&Ins);
    UpdateWindow(Tree);
    Pump();
    return Tree;
}

static void DestroyTree(HWND Parent)
{
    SetWindowLongPtrA(Parent, GWLP_WNDPROC, (LONG_PTR)OldParentProc);
    DestroyWindow(Parent);
    Pump();
}

static void CheckLines(HWND Tree, int Item, const char *What, COLORREF Color)
{
    COLORREF First, Last;
    RECT Label;
    HDC Dc;

    *(HTREEITEM *)&Label = Items[Item];
    SendMessageA(Tree, TVM_GETITEMRECT, TRUE, (LPARAM)&Label);
    Dc = GetDC(Tree);
    First = GetPixel(Dc, Label.left + 1, Label.top);
    Last = GetPixel(Dc, Label.left + 1, Label.bottom - 1);
    ReleaseDC(Tree, Dc);
    ok(First == Color, "%s: the first line of item %d is %06lx, expected %06lx\n", What, Item, First, Color);
    ok(Last == Color, "%s: the last line of item %d is %06lx, expected %06lx\n", What, Item, Last, Color);
}

static void TestRepaint(int Height)
{
    const COLORREF Old = RGB(255, 0, 0), New = RGB(0, 0, 255);
    HBRUSH OldBrush = CreateSolidBrush(Old), NewBrush = CreateSolidBrush(New);
    static const char *Changes[] = { "hover", "hover end", "selection", "selection end", "text" };
    HWND Parent, Tree;
    char Text[] = "item text";
    TVITEMA Data = { TVIF_TEXT };
    UINT i;

    winetest_push_context("repaint, height %d", Height);
    Tree = CreateTree(&Parent, Height, TVS_TRACKSELECT | TVS_NONEVENHEIGHT);
    for (i = 0; i < ARRAY_SIZE(Changes); i++)
    {
        FillBrush = OldBrush;
        RedrawWindow(Tree, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
        CheckLines(Tree, 1, "before", Old);
        FillBrush = NewBrush;
        switch (i)
        {
            case 0:
                SendMessageA(Tree, WM_MOUSEMOVE, 0, MAKELPARAM(DrawRects[1].left + 30, Height + Height / 2));
                break;
            case 1:
                SendMessageA(Tree, WM_MOUSELEAVE, 0, 0);
                break;
            case 2:
                SendMessageA(Tree, TVM_SELECTITEM, TVGN_CARET, (LPARAM)Items[1]);
                break;
            case 3:
                SendMessageA(Tree, TVM_SELECTITEM, TVGN_CARET, (LPARAM)Items[3]);
                break;
            case 4:
                Data.hItem = Items[1];
                Data.pszText = Text;
                SendMessageA(Tree, TVM_SETITEMA, 0, (LPARAM)&Data);
                break;
        }
        UpdateWindow(Tree);
        CheckLines(Tree, 1, Changes[i], New);
    }
    FillBrush = NULL;
    DestroyTree(Parent);
    DeleteObject(OldBrush);
    DeleteObject(NewBrush);
    winetest_pop_context();
}

static void TestHighlight(int Height, DWORD Style)
{
    HWND Parent, Tree;
    int Dots[3] = { 0 };
    COLORREF Back;
    RECT Label;
    LONG Line, x;
    HDC Dc;

    winetest_push_context("highlight, height %d style %lx", Height, Style);
    Tree = CreateTree(&Parent, Height, Style | TVS_NONEVENHEIGHT);
    SetForegroundWindow(Parent);
    SetFocus(Tree);
    SendMessageA(Tree, WM_CHANGEUISTATE, MAKEWPARAM(UIS_SET, UISF_HIDEFOCUS), 0);
    SendMessageA(Tree, TVM_SELECTITEM, TVGN_CARET, (LPARAM)Items[1]);
    RedrawWindow(Tree, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    CheckLines(Tree, 1, "selected", GetSysColor(GetFocus() == Tree ? COLOR_HIGHLIGHT : COLOR_BTNFACE));
    CheckLines(Tree, 2, "not selected", GetSysColor(COLOR_WINDOW));

    SendMessageA(Tree, WM_CHANGEUISTATE, MAKEWPARAM(UIS_CLEAR, UISF_HIDEFOCUS), 0);
    RedrawWindow(Tree, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    ok(GetFocus() == Tree, "The tree view does not have the focus\n");
    *(HTREEITEM *)&Label = Items[1];
    SendMessageA(Tree, TVM_GETITEMRECT, TRUE, (LPARAM)&Label);
    Dc = GetDC(Tree);
    if (Style & TVS_FULLROWSELECT)
    {
        *(HTREEITEM *)&Label = Items[1];
        SendMessageA(Tree, TVM_GETITEMRECT, FALSE, (LPARAM)&Label);
    }
    Back = GetSysColor(COLOR_HIGHLIGHT);
    for (Line = 0; Line < (LONG)ARRAY_SIZE(Dots); Line++)
    {
        for (x = Label.left; x < Label.right; x++)
            Dots[Line] += GetPixel(Dc, x, Line ? Label.bottom - 3 + Line : Label.top) != Back;
    }
    ReleaseDC(Tree, Dc);
    ok(Dots[1] <= 2, "%d points differ on the line before the last\n", Dots[1]);
    if (Style & TVS_FULLROWSELECT)
    {
        ok(Dots[0] == 0, "%d points differ on the first line of a full row\n", Dots[0]);
        ok(Dots[2] == 0, "%d points differ on the last line of a full row\n", Dots[2]);
    }
    else
    {
        ok(Dots[0] >= (Label.right - Label.left) / 2, "%d points differ on the first line of a label %ld wide\n", Dots[0], Label.right - Label.left);
        ok(Dots[2] >= (Label.right - Label.left) / 2, "%d points differ on the last line of a label %ld wide\n", Dots[2], Label.right - Label.left);
    }
    DestroyTree(Parent);
    winetest_pop_context();
}

static void TestAll(void)
{
    TestTree(0, 0);
    TestTree(21, TVS_NONEVENHEIGHT);
    TestTree(30, TVS_FULLROWSELECT);
    TestRepaint(21);
    TestRepaint(30);
    TestHighlight(21, 0);
    TestHighlight(30, TVS_FULLROWSELECT);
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
