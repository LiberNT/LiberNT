/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for where a tree view puts the images and the text of an item, and how far it scrolls sideways
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

#define IMAGE_WIDTH 16
#define IMAGE_GAP 3

static void Pump(void)
{
    MSG Msg;

    while (PeekMessageA(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageA(&Msg);
}

static HTREEITEM Insert(HWND Tree, HTREEITEM Parent, const char *Label, BOOL StateImage)
{
    TVINSERTSTRUCTA Ins = { 0 };
    char Text[64];

    lstrcpynA(Text, Label, sizeof(Text));
    Ins.hParent = Parent;
    Ins.hInsertAfter = TVI_LAST;
    Ins.item.mask = TVIF_TEXT | TVIF_STATE;
    Ins.item.pszText = Text;
    Ins.item.stateMask = TVIS_STATEIMAGEMASK;
    Ins.item.state = StateImage ? INDEXTOSTATEIMAGEMASK(1) : 0;
    return (HTREEITEM)SendMessageA(Tree, TVM_INSERTITEMA, 0, (LPARAM)&Ins);
}

static HIMAGELIST Images(int Count)
{
    HIMAGELIST List = ImageList_Create(IMAGE_WIDTH, IMAGE_WIDTH, ILC_COLOR, Count, 1);

    while (Count--)
        ImageList_AddIcon(List, LoadIconA(NULL, (LPCSTR)IDI_APPLICATION));
    return List;
}

static RECT TextRect(HWND Tree, HTREEITEM Item)
{
    RECT Rect;

    *(HTREEITEM *)&Rect = Item;
    SendMessageA(Tree, TVM_GETITEMRECT, TRUE, (LPARAM)&Rect);
    return Rect;
}

static UINT HitAt(HWND Tree, LONG x, LONG y)
{
    TVHITTESTINFO Hit = { { x, y } };

    SendMessageA(Tree, TVM_HITTEST, 0, (LPARAM)&Hit);
    return Hit.flags;
}

static void TestOffsets(BOOL Version6, DWORD Style, int Levels, BOOL Normal, BOOL State)
{
    HWND Parent, Tree;
    HIMAGELIST NormalList = NULL, StateList = NULL;
    HTREEITEM Root, WithState, Plain;
    RECT Rect, Client;
    int Indent, Start, Expected, Middle, Pos, ImageWidths;

    Parent = CreateWindowExA(0, "static", "", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 20, 20, 500, 360, NULL, NULL, NULL, NULL);
    Tree = CreateWindowExA(0, WC_TREEVIEWA, "", WS_CHILD | WS_VISIBLE | WS_BORDER | Style, 0, 0, 150, 240, Parent, NULL, NULL, NULL);
    ok(Tree != NULL, "CreateWindowExA failed, error %lu\n", GetLastError());
    if (!Tree)
    {
        DestroyWindow(Parent);
        return;
    }
    if (Normal)
    {
        NormalList = Images(1);
        SendMessageA(Tree, TVM_SETIMAGELIST, TVSIL_NORMAL, (LPARAM)NormalList);
    }
    if (State)
    {
        StateList = Images(2);
        SendMessageA(Tree, TVM_SETIMAGELIST, TVSIL_STATE, (LPARAM)StateList);
    }
    Root = Insert(Tree, TVI_ROOT, "root", TRUE);
    WithState = Insert(Tree, Root, "0123456789", TRUE);
    Plain = Insert(Tree, Root, "0123456789abcdefghijklmnopqrstuvwxyz", FALSE);
    SendMessageA(Tree, TVM_EXPAND, TVE_EXPAND, (LPARAM)Root);
    Pump();

    Indent = (int)SendMessageA(Tree, TVM_GETINDENT, 0, 0);
    Start = Indent * Levels + (Version6 ? IMAGE_GAP : 0);

    Rect = TextRect(Tree, WithState);
    Middle = (Rect.top + Rect.bottom) / 2;
    Expected = Start + (State ? IMAGE_WIDTH : 0) + (Normal ? IMAGE_WIDTH + IMAGE_GAP : 0);
    ok(Rect.left == Expected, "The text starts at %ld, expected %d\n", Rect.left, Expected);
    ok(HitAt(Tree, Rect.left, Middle) == TVHT_ONITEMLABEL, "Hit 0x%x at the start of the text\n", HitAt(Tree, Rect.left, Middle));
    if (Normal)
    {
        ok(HitAt(Tree, Rect.left - 1, Middle) == TVHT_ONITEMICON, "Hit 0x%x before the text\n", HitAt(Tree, Rect.left - 1, Middle));
        ok(HitAt(Tree, Rect.left - IMAGE_WIDTH - IMAGE_GAP, Middle) == TVHT_ONITEMICON, "Hit 0x%x at the start of the image\n",
           HitAt(Tree, Rect.left - IMAGE_WIDTH - IMAGE_GAP, Middle));
    }
    if (State)
    {
        ok(HitAt(Tree, Start, Middle) == TVHT_ONITEMSTATEICON, "Hit 0x%x at the start of the state image\n", HitAt(Tree, Start, Middle));
        ok(HitAt(Tree, Start + IMAGE_WIDTH - 1, Middle) == TVHT_ONITEMSTATEICON, "Hit 0x%x at the end of the state image\n",
           HitAt(Tree, Start + IMAGE_WIDTH - 1, Middle));
    }
    ok(HitAt(Tree, Start - 1, Middle) == TVHT_ONITEMINDENT, "Hit 0x%x before the item\n", HitAt(Tree, Start - 1, Middle));

    Rect = TextRect(Tree, Plain);
    Expected = Start + (Normal ? IMAGE_WIDTH + IMAGE_GAP : 0);
    ok(Rect.left == Expected, "The text of an item without a state image starts at %ld, expected %d\n", Rect.left, Expected);

    GetClientRect(Tree, &Client);
    ImageWidths = (State ? IMAGE_WIDTH : 0) + (Normal ? IMAGE_WIDTH + IMAGE_GAP : 0);

    SendMessageA(Tree, WM_HSCROLL, SB_LEFT, 0);
    Pump();
    Rect = TextRect(Tree, WithState);
    Expected = Rect.right + ImageWidths - Client.right;
    Expected = max(0, min(Expected, Rect.left));
    SendMessageA(Tree, TVM_ENSUREVISIBLE, 0, (LPARAM)WithState);
    Pos = GetScrollPos(Tree, SB_HORZ);
    ok(Pos == Expected, "Scrolled to %d for text %ld..%ld in a client %ld wide, expected %d\n", Pos, Rect.left, Rect.right, Client.right, Expected);

    SendMessageA(Tree, WM_HSCROLL, SB_LEFT, 0);
    Pump();
    Rect = TextRect(Tree, Plain);
    SendMessageA(Tree, TVM_ENSUREVISIBLE, 0, (LPARAM)Plain);
    Pos = GetScrollPos(Tree, SB_HORZ);
    ok(Pos == Rect.left, "Scrolled to %d for a text wider than the window that starts at %ld\n", Pos, Rect.left);

    SendMessageA(Tree, WM_HSCROLL, SB_RIGHT, 0);
    Pump();
    SendMessageA(Tree, TVM_ENSUREVISIBLE, 0, (LPARAM)WithState);
    Pos = GetScrollPos(Tree, SB_HORZ);
    SendMessageA(Tree, WM_HSCROLL, SB_LEFT, 0);
    Pump();
    Rect = TextRect(Tree, WithState);
    ok(Pos == Rect.left, "Scrolled back to %d, the text starts at %ld\n", Pos, Rect.left);

    DestroyWindow(Parent);
    if (NormalList)
        ImageList_Destroy(NormalList);
    if (StateList)
        ImageList_Destroy(StateList);
    Pump();
}

static void TestAll(BOOL Version6)
{
    int i;

    for (i = 0; i < 4; i++)
    {
        winetest_push_context("images %d, no lines", i);
        TestOffsets(Version6, 0, 1, i & 1, i & 2);
        winetest_pop_context();
        winetest_push_context("images %d, lines at root", i);
        TestOffsets(Version6, TVS_HASLINES | TVS_HASBUTTONS | TVS_LINESATROOT, 2, i & 1, i & 2);
        winetest_pop_context();
    }
}

START_TEST(TreeViewItemOffset)
{
    ACTCTXW Context = { sizeof(Context) };
    WCHAR Path[MAX_PATH], *Separator;
    ULONG_PTR Cookie;
    HANDLE ActCtx;

    InitCommonControls();
    winetest_push_context("version 6");
    TestAll(TRUE);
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
    TestAll(FALSE);
    winetest_pop_context();
    DeactivateActCtx(0, Cookie);
    ReleaseActCtx(ActCtx);
}
