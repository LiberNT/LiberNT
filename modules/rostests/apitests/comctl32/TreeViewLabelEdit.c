/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the painting, sideways scrolling and label editing of a tree view
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

#define MAX_LOG 32

static WNDPROC OldTreeProc, OldParentProc;
static int Paints, Erases;
static UINT Log[MAX_LOG];
static int LogCount;
static BOOL Logging;
static int Begins, Ends;
static BOOL EndHasText;
static char EndText[64];

static void Pump(void)
{
    MSG Msg;

    while (PeekMessageA(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageA(&Msg);
}

static LRESULT CALLBACK TreeProc(HWND Wnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_PAINT)
        Paints++;
    else if (Msg == WM_ERASEBKGND)
        Erases++;

    if (Logging && LogCount < MAX_LOG)
    {
        if (Msg == WM_COMMAND)
            Log[LogCount++] = MAKELONG(WM_COMMAND, HIWORD(wParam));
        else if (Msg == WM_PARENTNOTIFY)
            Log[LogCount++] = MAKELONG(WM_PARENTNOTIFY, LOWORD(wParam));
        else if (Msg == WM_KILLFOCUS || Msg == WM_IME_NOTIFY)
            Log[LogCount++] = Msg;
    }

    return CallWindowProcA(OldTreeProc, Wnd, Msg, wParam, lParam);
}

static LRESULT CALLBACK ParentProc(HWND Wnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_NOTIFY)
    {
        const NMTVDISPINFOA *Info = (const NMTVDISPINFOA *)lParam;

        if (Info->hdr.code == TVN_BEGINLABELEDITA || Info->hdr.code == TVN_BEGINLABELEDITW)
        {
            Begins++;
        }
        else if (Info->hdr.code == TVN_ENDLABELEDITA)
        {
            Ends++;
            EndHasText = Info->item.pszText != NULL;
            if (EndHasText)
                lstrcpynA(EndText, Info->item.pszText, sizeof(EndText));
        }
    }

    return CallWindowProcA(OldParentProc, Wnd, Msg, wParam, lParam);
}

static HTREEITEM Insert(HWND Tree, HTREEITEM Parent, const char *Text)
{
    TVINSERTSTRUCTA Ins = { 0 };
    char Buffer[64];

    lstrcpynA(Buffer, Text, sizeof(Buffer));
    Ins.hParent = Parent;
    Ins.hInsertAfter = TVI_LAST;
    Ins.item.mask = TVIF_TEXT;
    Ins.item.pszText = Buffer;
    return (HTREEITEM)SendMessageA(Tree, TVM_INSERTITEMA, 0, (LPARAM)&Ins);
}

static void CheckPaint_(int Line, HWND Tree, const char *Step, int ExpectedPaints, int ExpectedPending)
{
    BOOL Pending = GetUpdateRect(Tree, NULL, FALSE);

    ok_(__FILE__, Line)(Paints == ExpectedPaints, "%s: %d WM_PAINT, expected %d\n", Step, Paints, ExpectedPaints);
    ok_(__FILE__, Line)(Erases == 0, "%s: %d WM_ERASEBKGND\n", Step, Erases);
    if (ExpectedPending >= 0)
        ok_(__FILE__, Line)(Pending == ExpectedPending, "%s: update region %d, expected %d\n", Step, Pending, ExpectedPending);
    Pump();
    Paints = Erases = 0;
}
#define CheckPaint(Tree, Step, Paints, Pending) CheckPaint_(__LINE__, Tree, Step, Paints, Pending)

static HWND CreateTree(HWND *Parent, HWND *Other)
{
    HWND Tree;

    *Parent = CreateWindowExA(WS_EX_TOPMOST, "static", "parent", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 20, 20, 300, 300, NULL, NULL, NULL, NULL);
    *Other = CreateWindowExA(0, "button", "other", WS_CHILD | WS_VISIBLE, 0, 250, 60, 20, *Parent, NULL, NULL, NULL);
    OldParentProc = (WNDPROC)SetWindowLongPtrA(*Parent, GWLP_WNDPROC, (LONG_PTR)ParentProc);
    Tree = CreateWindowExA(0, WC_TREEVIEWA, "", WS_CHILD | WS_VISIBLE | WS_BORDER | TVS_HASLINES | TVS_LINESATROOT | TVS_HASBUTTONS | TVS_EDITLABELS,
                           0, 0, 120, 240, *Parent, NULL, NULL, NULL);
    ok(Tree != NULL, "CreateWindowExA failed, error %lu\n", GetLastError());
    return Tree;
}

static void DestroyTree(HWND Parent)
{
    SetWindowLongPtrA(Parent, GWLP_WNDPROC, (LONG_PTR)OldParentProc);
    DestroyWindow(Parent);
    Pump();
}

static void TestPainting(void)
{
    HWND Parent, Other, Tree;
    HTREEITEM Root, Child;

    Tree = CreateTree(&Parent, &Other);
    if (!Tree)
        return;

    Root = Insert(Tree, TVI_ROOT, "root");
    Child = Insert(Tree, Root, "child");
    SendMessageA(Tree, TVM_EXPAND, TVE_EXPAND, (LPARAM)Root);
    SetFocus(Other);
    Pump();
    OldTreeProc = (WNDPROC)SetWindowLongPtrA(Tree, GWLP_WNDPROC, (LONG_PTR)TreeProc);
    Paints = Erases = 0;

    SendMessageA(Tree, TVM_SELECTITEM, TVGN_CARET, (LPARAM)Child);
    CheckPaint(Tree, "select an item", 1, FALSE);
    SendMessageA(Tree, TVM_SELECTITEM, TVGN_CARET, (LPARAM)Child);
    CheckPaint(Tree, "select it again", 0, FALSE);
    SendMessageA(Tree, TVM_SELECTITEM, TVGN_CARET, 0);
    CheckPaint(Tree, "select nothing", 1, FALSE);
    SendMessageA(Tree, TVM_SELECTITEM, TVGN_DROPHILITE, (LPARAM)Child);
    ok(Paints == 1, "drop highlight: %d WM_PAINT\n", Paints);
    Pump();
    Paints = Erases = 0;
    SendMessageA(Tree, TVM_SELECTITEM, TVGN_DROPHILITE, 0);
    ok(Paints == 1, "no drop highlight: %d WM_PAINT\n", Paints);
    Pump();
    Paints = Erases = 0;

    SetFocus(Tree);
    ok((HTREEITEM)SendMessageA(Tree, TVM_GETNEXTITEM, TVGN_CARET, 0) == Root, "The focus did not select the first item\n");
    CheckPaint(Tree, "focus with nothing selected", 1, FALSE);
    SendMessageA(Tree, TVM_SELECTITEM, TVGN_CARET, (LPARAM)Child);
    CheckPaint(Tree, "select an item with the focus", 1, FALSE);
    SetFocus(Other);
    CheckPaint(Tree, "focus lost with an item selected", 1, FALSE);
    SetFocus(Tree);
    CheckPaint(Tree, "focus with an item selected", 0, TRUE);

    SendMessageA(Tree, TVM_SELECTITEM, TVGN_CARET, 0);
    Pump();
    Paints = Erases = 0;
    InvalidateRect(Tree, NULL, FALSE);
    SetFocus(Other);
    CheckPaint(Tree, "focus lost with nothing selected", 0, TRUE);

    SendMessageA(Tree, WM_SETREDRAW, FALSE, 0);
    Paints = Erases = 0;
    SendMessageA(Tree, TVM_SELECTITEM, TVGN_CARET, (LPARAM)Root);
    ok(Paints == 0, "select with redraw off: %d WM_PAINT\n", Paints);
    SendMessageA(Tree, WM_SETREDRAW, TRUE, 0);

    SetWindowLongPtrA(Tree, GWLP_WNDPROC, (LONG_PTR)OldTreeProc);
    DestroyTree(Parent);
}

static void TestScroll(void)
{
    static const char Text[] = "0123456789abcdefghijklmnopqrstuvwxyz0123456789";
    HWND Parent, Other, Tree, Edit;
    HTREEITEM Root, Items[10];
    SCROLLINFO Info = { sizeof(Info), SIF_ALL };
    RECT Client, Rect;
    char Buffer[64];
    int i, Expected, Pos, Partial = 0, Capped = 0;

    Tree = CreateTree(&Parent, &Other);
    if (!Tree)
        return;

    Root = Insert(Tree, TVI_ROOT, "root");
    for (i = 0; i < 10; i++)
    {
        lstrcpynA(Buffer, Text, 2 + i * 3);
        Items[i] = Insert(Tree, Root, Buffer);
    }
    Insert(Tree, Root, Text);
    SendMessageA(Tree, TVM_EXPAND, TVE_EXPAND, (LPARAM)Root);
    SetFocus(Tree);
    Pump();
    GetClientRect(Tree, &Client);

    for (i = 0; i < 10; i++)
    {
        SendMessageA(Tree, WM_HSCROLL, SB_LEFT, 0);
        ok(GetScrollPos(Tree, SB_HORZ) == 0, "%d: position %d after SB_LEFT\n", i, GetScrollPos(Tree, SB_HORZ));
        *(HTREEITEM *)&Rect = Items[i];
        ok(SendMessageA(Tree, TVM_GETITEMRECT, TRUE, (LPARAM)&Rect), "%d: TVM_GETITEMRECT failed\n", i);
        Expected = Rect.right > Client.right ? min(Rect.right - Client.right, Rect.left) : 0;
        if (Expected > 0 && Expected < Rect.left)
            Partial++;
        if (Expected == Rect.left)
            Capped++;

        SendMessageA(Tree, TVM_ENSUREVISIBLE, 0, (LPARAM)Items[i]);
        Pos = GetScrollPos(Tree, SB_HORZ);
        ok(Pos == Expected, "%d: position %d after TVM_ENSUREVISIBLE, expected %d (label %ld..%ld in %ld)\n", i, Pos, Expected, Rect.left, Rect.right, Client.right);

        SendMessageA(Tree, WM_HSCROLL, SB_LEFT, 0);
        Edit = (HWND)SendMessageA(Tree, TVM_EDITLABELA, 0, (LPARAM)Items[i]);
        ok(Edit != NULL, "%d: TVM_EDITLABELA failed\n", i);
        Pos = GetScrollPos(Tree, SB_HORZ);
        ok(Pos == Expected, "%d: position %d after TVM_EDITLABELA, expected %d\n", i, Pos, Expected);
        SendMessageA(Tree, TVM_ENDEDITLABELNOW, TRUE, 0);
        Pump();
    }
    ok(Partial > 0, "No label needed a scroll shorter than its offset\n");
    ok(Capped > 0, "No label was longer than the window\n");

    GetScrollInfo(Tree, SB_HORZ, &Info);
    SendMessageA(Tree, WM_HSCROLL, SB_RIGHT, 0);
    Pos = GetScrollPos(Tree, SB_HORZ);
    ok(Pos == Info.nMax - (int)Info.nPage + 1, "Position %d after SB_RIGHT, range %d..%d page %u\n", Pos, Info.nMin, Info.nMax, Info.nPage);
    SendMessageA(Tree, WM_HSCROLL, SB_LEFT, 0);
    ok(GetScrollPos(Tree, SB_HORZ) == 0, "Position %d after SB_LEFT\n", GetScrollPos(Tree, SB_HORZ));

    DestroyTree(Parent);
}

static HWND StartEdit(HWND Tree, HTREEITEM Item)
{
    HWND Edit;

    Begins = Ends = 0;
    EndHasText = FALSE;
    EndText[0] = 0;
    Edit = (HWND)SendMessageA(Tree, TVM_EDITLABELA, 0, (LPARAM)Item);
    ok(Edit != NULL, "TVM_EDITLABELA failed\n");
    ok(Begins == 1, "%d TVN_BEGINLABELEDIT\n", Begins);
    return Edit;
}

static void CheckEnd_(int Line, const char *Step, HWND Edit, const char *ExpectedText)
{
    ok_(__FILE__, Line)(Ends == 1, "%s: %d TVN_ENDLABELEDIT\n", Step, Ends);
    ok_(__FILE__, Line)(!IsWindow(Edit), "%s: the edit control is still there\n", Step);
    if (ExpectedText)
        ok_(__FILE__, Line)(EndHasText && !lstrcmpA(EndText, ExpectedText), "%s: text %s, expected %s\n", Step, EndHasText ? EndText : "(none)", ExpectedText);
    else
        ok_(__FILE__, Line)(!EndHasText, "%s: text %s, expected none\n", Step, EndText);
}
#define CheckEnd(Step, Edit, Text) CheckEnd_(__LINE__, Step, Edit, Text)

static void TestLabelEdit(void)
{
    HWND Parent, Other, Tree, Edit;
    HTREEITEM Root, Child;
    int i, KillFocus = -1;

    Tree = CreateTree(&Parent, &Other);
    if (!Tree)
        return;

    Root = Insert(Tree, TVI_ROOT, "root");
    Child = Insert(Tree, Root, "child");
    SendMessageA(Tree, TVM_EXPAND, TVE_EXPAND, (LPARAM)Root);
    SetFocus(Tree);
    SendMessageA(Tree, TVM_SELECTITEM, TVGN_CARET, (LPARAM)Child);
    Pump();

    OldTreeProc = (WNDPROC)SetWindowLongPtrA(Tree, GWLP_WNDPROC, (LONG_PTR)TreeProc);
    LogCount = 0;
    Logging = TRUE;
    Edit = StartEdit(Tree, Child);
    Logging = FALSE;
    SetWindowLongPtrA(Tree, GWLP_WNDPROC, (LONG_PTR)OldTreeProc);
    ok(LogCount >= 4, "%d messages logged\n", LogCount);
    if (LogCount >= 4)
    {
        ok(Log[0] == MAKELONG(WM_COMMAND, EN_UPDATE), "First message %08x\n", Log[0]);
        ok(Log[1] == MAKELONG(WM_COMMAND, EN_CHANGE), "Second message %08x\n", Log[1]);
        ok(Log[2] == MAKELONG(WM_PARENTNOTIFY, WM_CREATE), "Third message %08x\n", Log[2]);
        ok(Log[3] == WM_KILLFOCUS, "Fourth message %08x\n", Log[3]);
    }
    for (i = 0; i < LogCount; i++)
    {
        if (Log[i] == WM_KILLFOCUS)
            KillFocus = i;
        else if (Log[i] == WM_IME_NOTIFY)
            ok(KillFocus >= 0, "WM_IME_NOTIFY at %d, before the tree view lost the focus\n", i);
    }
    ok(GetFocus() == Edit, "The edit control does not have the focus\n");
    SetFocus(Other);
    CheckEnd("untouched, focus lost", Edit, NULL);
    SetFocus(Tree);
    Pump();

    Edit = StartEdit(Tree, Child);
    SetWindowTextA(Edit, "new");
    SetFocus(Other);
    CheckEnd("new text, focus lost", Edit, "new");
    SetFocus(Tree);
    Pump();

    Edit = StartEdit(Tree, Child);
    SetWindowTextA(Edit, "child");
    SetFocus(Other);
    CheckEnd("same text set, focus lost", Edit, "child");
    SetFocus(Tree);
    Pump();

    Edit = StartEdit(Tree, Child);
    SendMessageA(Tree, TVM_ENDEDITLABELNOW, FALSE, 0);
    CheckEnd("untouched, ended to save", Edit, NULL);
    Pump();

    Edit = StartEdit(Tree, Child);
    SendMessageA(Tree, TVM_ENDEDITLABELNOW, TRUE, 0);
    CheckEnd("untouched, cancelled", Edit, NULL);
    Pump();

    Edit = StartEdit(Tree, Child);
    SetWindowTextA(Edit, "new");
    SendMessageA(Tree, TVM_ENDEDITLABELNOW, FALSE, 0);
    CheckEnd("new text, ended to save", Edit, "new");
    Pump();

    Edit = StartEdit(Tree, Child);
    SendMessageA(Edit, WM_KEYDOWN, VK_RETURN, 0);
    CheckEnd("untouched, Enter", Edit, NULL);
    Pump();

    SetFocus(Other);
    Pump();
    Edit = StartEdit(Tree, Child);
    ok(GetFocus() == Edit, "An edit started without the focus does not take it\n");
    SendMessageA(Tree, TVM_ENDEDITLABELNOW, TRUE, 0);

    DestroyTree(Parent);
}

static void TestAll(void)
{
    TestPainting();
    TestScroll();
    TestLabelEdit();
}

START_TEST(TreeViewLabelEdit)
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
