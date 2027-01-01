/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that an empty list view draws the markup its parent returns for LVN_GETEMPTYMARKUP
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>
#include <uxtheme.h>

static BOOL Answer;
static DWORD MarkupFlags = EMF_CENTERED;
static UINT Asked;
static LPCWSTR MarkupText = L"Nothing to show here";
static BOOL RedrawInAnswer, ResetInAnswer, PaintInAnswer, DestroyInAnswer;

#define LVM_RESETEMPTYTEXT (LVM_FIRST + 84)

static
LRESULT
CALLBACK
ParentProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    if (Message == WM_NOTIFY && ((NMHDR *)lParam)->code == LVN_GETEMPTYMARKUP)
    {
        NMLVEMPTYMARKUP *Markup = (NMLVEMPTYMARKUP *)lParam;

        Asked++;
        if (RedrawInAnswer)
            InvalidateRect(Markup->hdr.hwndFrom, NULL, TRUE);
        if (ResetInAnswer)
            SendMessageW(Markup->hdr.hwndFrom, LVM_RESETEMPTYTEXT, 0, 0);
        if (PaintInAnswer && Asked < 5)
            UpdateWindow(Markup->hdr.hwndFrom);
        if (DestroyInAnswer)
            DestroyWindow(Markup->hdr.hwndFrom);
        if (!Answer)
            return FALSE;
        Markup->dwFlags = MarkupFlags;
        lstrcpynW(Markup->szMarkup, MarkupText, ARRAYSIZE(Markup->szMarkup));
        return TRUE;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

typedef struct _INK
{
    LONG Count;
    LONG Top;
    LONG Bottom;
    LONG Left;
    LONG Right;
} INK;

static
INK
ListInk(
    _In_ HWND List,
    _In_ BOOL Print)
{
    HWND Header = (HWND)SendMessageW(List, LVM_GETHEADER, 0, 0);
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 300, 200);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    RECT Fill = { 0, 0, 300, 200 }, Top = { 0 };
    INK Ink = { 0, 200, -1, 300, -1 };

    if (Header)
        GetClientRect(Header, &Top);
    FillRect(Memory, &Fill, GetStockObject(WHITE_BRUSH));
    if (Print)
        SendMessageW(List, WM_PRINTCLIENT, (WPARAM)Memory, PRF_CLIENT | PRF_ERASEBKGND);
    else
    {
        HDC Client;

        UpdateWindow(List);
        Client = GetDC(List);
        ok(BitBlt(Memory, 0, 0, 300, 200, Client, 0, 0, SRCCOPY), "BitBlt failed: %lu\n", GetLastError());
        ReleaseDC(List, Client);
    }
    for (LONG Y = Top.bottom; Y < 200; Y++)
    {
        for (LONG X = 0; X < 300; X++)
        {
            if (GetPixel(Memory, X, Y) != RGB(255, 255, 255))
            {
                Ink.Count++;
                Ink.Top = min(Ink.Top, Y);
                Ink.Bottom = max(Ink.Bottom, Y);
                Ink.Left = min(Ink.Left, X);
                Ink.Right = max(Ink.Right, X);
            }
        }
    }
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
    return Ink;
}

static
HWND
CreateEmptyList(
    _In_ HWND Parent)
{
    LVCOLUMNW Column = { LVCF_WIDTH | LVCF_TEXT, 0, 100, (LPWSTR)L"Name" };
    HWND List = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | LVS_REPORT, 0, 0, 300, 200, Parent,
                                NULL, NULL, NULL);

    ok(List != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (List == NULL)
        return NULL;
    if (SendMessageW(List, LVM_INSERTCOLUMNW, 0, (LPARAM)&Column) != 0)
    {
        ok(FALSE, "Inserting the column failed\n");
        DestroyWindow(List);
        return NULL;
    }
    SendMessageW(List, LVM_SETBKCOLOR, 0, RGB(255, 255, 255));
    SendMessageW(List, LVM_SETTEXTCOLOR, 0, RGB(0, 0, 0));
    return List;
}

static
void
CheckMarkupPosition(
    _In_ HWND Parent,
    _In_ DWORD Flags,
    _In_ LONG ExpectedShift)
{
    HWND List;
    INK Tall, Short;

    MarkupFlags = Flags;
    List = CreateEmptyList(Parent);
    if (!List)
        return;

    ok(SetWindowPos(List, NULL, 0, 0, 300, 180, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE),
       "Resizing the list failed: %lu\n", GetLastError());
    Tall = ListInk(List, TRUE);
    DestroyWindow(List);

    List = CreateEmptyList(Parent);
    if (!List)
        return;
    ok(SetWindowPos(List, NULL, 0, 0, 300, 100, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE),
       "Resizing the list failed: %lu\n", GetLastError());
    Short = ListInk(List, TRUE);
    ok(Tall.Count && Short.Count, "Flags %#lx drew %ld and %ld pixels\n", Flags, Tall.Count, Short.Count);
    ok(Tall.Top - Short.Top == ExpectedShift && Tall.Bottom - Short.Bottom == ExpectedShift,
       "Flags %#lx moved markup from %ld-%ld to %ld-%ld, expected a shift of %ld\n",
       Flags, Tall.Top, Tall.Bottom, Short.Top, Short.Bottom, ExpectedShift);
    DestroyWindow(List);
}

static
UINT
CountPaints(
    _In_ HWND List)
{
    UINT Paints = 0;

    while (Paints < 10 && GetUpdateRect(List, NULL, FALSE))
    {
        UpdateWindow(List);
        Paints++;
    }
    return Paints;
}

static
BOOL
InsertOneItem(
    _In_ HWND List)
{
    LVITEMW Item = { LVIF_TEXT, 0, 0, 0, 0, (LPWSTR)L"item" };
    LONG Index = (LONG)SendMessageW(List, LVM_INSERTITEMW, 0, (LPARAM)&Item);
    LONG Count = (LONG)SendMessageW(List, LVM_GETITEMCOUNT, 0, 0);

    ok(Index == 0, "Inserting the item returned %ld\n", Index);
    ok(Count == 1, "The list has %ld items instead of 1\n", Count);
    return Index == 0 && Count == 1;
}

static
BOOL
DeleteItems(
    _In_ HWND List)
{
    LONG Deleted = (LONG)SendMessageW(List, LVM_DELETEALLITEMS, 0, 0);
    LONG Count = (LONG)SendMessageW(List, LVM_GETITEMCOUNT, 0, 0);

    ok(Deleted == TRUE, "Deleting the items returned %ld\n", Deleted);
    ok(Count == 0, "The list has %ld items instead of none\n", Count);
    return Deleted == TRUE && Count == 0;
}

static
void
CheckStillKept(
    _In_ HWND List,
    _In_ LPCSTR Change,
    _In_opt_ const INK *Expected)
{
    INK Ink;

    InvalidateRect(List, NULL, TRUE);
    ok(CountPaints(List) > 0, "%s: The list did not paint\n", Change);
    Ink = ListInk(List, TRUE);
    ok(Asked == 0, "%s: The list asked %u times\n", Change, Asked);
    ok(Ink.Count > 0, "%s: The list did not draw the markup\n", Change);
    if (Expected)
        ok(Ink.Left == Expected->Left && Ink.Right == Expected->Right,
           "%s: The markup moved from %ld-%ld to %ld-%ld\n",
           Change, Expected->Left, Expected->Right, Ink.Left, Ink.Right);
    Asked = 0;
}

static
void
CheckKeptAfterChanges(
    _In_ HWND List,
    _In_ const INK *First)
{
    static const struct
    {
        DWORD View;
        LPCSTR Name;
    } Views[] =
    {
        { LV_VIEW_ICON, "Icon view" },
        { LV_VIEW_SMALLICON, "Small icon view" },
        { LV_VIEW_LIST, "List view" },
        { LV_VIEW_TILE, "Tile view" },
        { LV_VIEW_DETAILS, "Details view" },
    };
    HFONT Font, OldFont;
    HRESULT Result;

    for (UINT i = 0; i < ARRAYSIZE(Views); i++)
    {
        LONG Set = (LONG)SendMessageW(List, LVM_SETVIEW, Views[i].View, 0);
        DWORD View = (DWORD)SendMessageW(List, LVM_GETVIEW, 0, 0);

        ok(Set == 1, "%s: LVM_SETVIEW returned %ld\n", Views[i].Name, Set);
        ok(View == Views[i].View, "%s: The view is %lu\n", Views[i].Name, View);
        if (Set == 1 && View == Views[i].View)
            CheckStillKept(List, Views[i].Name, First);
    }

    Font = CreateFontW(-24, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, L"Arial");
    ok(Font != NULL, "CreateFontW failed\n");
    if (Font)
    {
        OldFont = (HFONT)SendMessageW(List, WM_GETFONT, 0, 0);
        SendMessageW(List, WM_SETFONT, (WPARAM)Font, TRUE);
        ok((HFONT)SendMessageW(List, WM_GETFONT, 0, 0) == Font, "The list did not take the new font\n");
        CheckStillKept(List, "New font", NULL);
        SendMessageW(List, WM_SETFONT, (WPARAM)OldFont, TRUE);
        ok((HFONT)SendMessageW(List, WM_GETFONT, 0, 0) == OldFont, "The list did not take the old font back\n");
        DeleteObject(Font);
        CheckStillKept(List, "Old font", First);
    }

    if (!IsAppThemed())
    {
        skip("Themes are off\n");
        return;
    }
    Result = SetWindowTheme(List, L"Explorer", NULL);
    ok(Result == S_OK, "SetWindowTheme failed: %#lx\n", Result);
    if (Result == S_OK)
        CheckStillKept(List, "Explorer theme", NULL);
    Result = SetWindowTheme(List, NULL, NULL);
    ok(Result == S_OK, "Restoring the theme failed: %#lx\n", Result);
    if (Result == S_OK)
        CheckStillKept(List, "Default theme", First);
}

static
HWND
CreateStyledList(
    _In_ HWND Parent,
    _In_ DWORD ExStyle)
{
    HWND List = CreateEmptyList(Parent);
    DWORD Style;

    if (!List)
        return NULL;
    SendMessageW(List, LVM_SETEXTENDEDLISTVIEWSTYLE, ExStyle, ExStyle);
    Style = (DWORD)SendMessageW(List, LVM_GETEXTENDEDLISTVIEWSTYLE, 0, 0);
    ok((Style & ExStyle) == ExStyle, "The list has extended style %#lx\n", Style);
    if ((Style & ExStyle) == ExStyle)
        return List;
    DestroyWindow(List);
    return NULL;
}

static
void
CheckKeptMarkup(
    _In_ HWND Parent,
    _In_ DWORD ExStyle)
{
    INK First, Ink;
    UINT Paints;
    BOOL Resized;
    HWND List;

    winetest_push_context("Extended style %#lx", ExStyle);
    MarkupFlags = EMF_CENTERED;
    MarkupText = L"Hi";
    Answer = TRUE;
    List = CreateStyledList(Parent, ExStyle);
    if (!List)
        goto Cleanup;

    Asked = 0;
    RedrawInAnswer = TRUE;
    Paints = CountPaints(List);
    RedrawInAnswer = FALSE;
    ok(Asked == 1, "The list asked %u times while its parent redrew it\n", Asked);
    ok(Paints == 2, "The list painted %u times\n", Paints);
    First = ListInk(List, TRUE);
    ok(First.Count > 0, "The list did not draw the markup\n");
    if (First.Count == 0)
        goto Cleanup;

    Asked = 0;
    MarkupText = L"A much longer message";
    CheckStillKept(List, "Redraw", &First);

    Resized = SetWindowPos(List, NULL, 0, 0, 280, 180, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    ok(Resized, "Shrinking the list failed: %lu\n", GetLastError());
    UpdateWindow(List);
    Resized = SetWindowPos(List, NULL, 0, 0, 300, 200, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) && Resized;
    ok(Resized, "Resizing the list failed: %lu\n", GetLastError());
    if (!Resized)
        goto Cleanup;
    CheckStillKept(List, "Resize", &First);

    CheckKeptAfterChanges(List, &First);

    if (!InsertOneItem(List))
        goto Cleanup;
    UpdateWindow(List);
    if (!DeleteItems(List))
        goto Cleanup;
    CheckStillKept(List, "Insertion and deletion", &First);

    ok(SendMessageW(List, LVM_RESETEMPTYTEXT, 0, 0) == TRUE, "LVM_RESETEMPTYTEXT failed\n");
    ok(GetUpdateRect(List, NULL, FALSE), "The reset did not invalidate an empty list\n");
    UpdateWindow(List);
    Ink = ListInk(List, TRUE);
    ok(Asked == 1, "The list asked %u times after the reset\n", Asked);
    ok(Ink.Right - Ink.Left > First.Right - First.Left, "The new markup spans %ld-%ld, the old one %ld-%ld\n",
       Ink.Left, Ink.Right, First.Left, First.Right);

    Asked = 0;
    Answer = FALSE;
    ok(SendMessageW(List, LVM_RESETEMPTYTEXT, 0, 0) == TRUE, "The second LVM_RESETEMPTYTEXT failed\n");
    Ink = ListInk(List, TRUE);
    ok(Asked == 1, "The list asked %u times after the second reset\n", Asked);
    ok(Ink.Count == 0, "Refused markup left %ld pixels\n", Ink.Count);
    Answer = TRUE;
    InvalidateRect(List, NULL, TRUE);
    ok(CountPaints(List) > 0, "The list did not paint after a refusal\n");
    Ink = ListInk(List, TRUE);
    ok(Asked == 1, "The list asked %u times after a refusal\n", Asked);
    ok(Ink.Count == 0, "Refused markup drew %ld pixels\n", Ink.Count);

    if (!InsertOneItem(List))
        goto Cleanup;
    UpdateWindow(List);
    ok(SendMessageW(List, LVM_RESETEMPTYTEXT, 0, 0) == TRUE, "LVM_RESETEMPTYTEXT failed with an item\n");
    ok(!GetUpdateRect(List, NULL, FALSE), "The reset invalidated a list with an item\n");
    Asked = 0;
    if (!DeleteItems(List))
        goto Cleanup;
    UpdateWindow(List);
    Ink = ListInk(List, TRUE);
    ok(Asked == 1, "The emptied list asked %u times\n", Asked);
    ok(Ink.Count > 0, "The emptied list did not draw the markup\n");

    Asked = 0;
    ok(SendMessageW(List, LVM_RESETEMPTYTEXT, 0, 0) == TRUE, "LVM_RESETEMPTYTEXT failed before a reset in the answer\n");
    ResetInAnswer = TRUE;
    Paints = CountPaints(List);
    ResetInAnswer = FALSE;
    ok(Asked == 1, "The list asked %u times with a reset in the answer\n", Asked);
    ok(Paints == 2, "The list painted %u times with a reset in the answer\n", Paints);

    Asked = 0;
    ok(SendMessageW(List, LVM_RESETEMPTYTEXT, 0, 0) == TRUE, "LVM_RESETEMPTYTEXT failed before a paint in the answer\n");
    ResetInAnswer = PaintInAnswer = TRUE;
    UpdateWindow(List);
    ResetInAnswer = PaintInAnswer = FALSE;
    ok(Asked == 1, "The list asked %u times with a reset and a paint in the answer\n", Asked);
    DestroyWindow(List);

    List = CreateStyledList(Parent, ExStyle);
    if (List)
    {
        Asked = 0;
        DestroyInAnswer = TRUE;
        UpdateWindow(List);
        DestroyInAnswer = FALSE;
        ok(Asked == 1, "The destroyed list asked %u times\n", Asked);
        ok(!IsWindow(List), "The list is still there\n");
    }

Cleanup:
    if (List && IsWindow(List))
        DestroyWindow(List);
    winetest_pop_context();
}

START_TEST(ListViewEmptyMarkup)
{
    INITCOMMONCONTROLSEX Init = { sizeof(Init), ICC_LISTVIEW_CLASSES };
    LVITEMW Item = { LVIF_TEXT, 0, 0, 0, 0, (LPWSTR)L"item" };
    WNDCLASSW Class = { 0 };
    HWND Parent, List;
    INK Ink;

    InitCommonControlsEx(&Init);
    Class.lpfnWndProc = ParentProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"ListViewEmptyMarkupParent";
    RegisterClassW(&Class);
    Parent = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, NULL, NULL,
                             Class.hInstance, NULL);
    ok(Parent != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (Parent == NULL)
        return;
    List = CreateEmptyList(Parent);
    if (List != NULL)
    {
        Answer = TRUE;
        Asked = 0;
        Ink = ListInk(List, TRUE);
        ok(Asked > 0, "An empty list view did not ask its parent for markup\n");
        ok(Ink.Count > 0, "An empty list view did not draw the returned markup\n");
        ok(Ink.Right >= Ink.Left && abs((Ink.Left + Ink.Right) / 2 - 150) <= 8,
           "The centered markup spans %ld-%ld instead of the middle of 300 pixels\n", Ink.Left, Ink.Right);

        ok(SendMessageW(List, LVM_INSERTITEMW, 0, (LPARAM)&Item) == 0, "Inserting the first item failed\n");
        Asked = 0;
        ListInk(List, TRUE);
        ok(Asked == 0, "A list view with items asked for empty markup %u times\n", Asked);

        ShowWindow(Parent, SW_SHOWNOACTIVATE);
        UpdateWindow(Parent);
        Ink = ListInk(List, FALSE);
        ok(Ink.Count > 0 && Ink.Right < 100, "Item text occupies %ld-%ld\n", Ink.Left, Ink.Right);
        ok(SendMessageW(List, LVM_DELETEITEM, 0, 0), "Deleting the last item failed\n");
        Ink = ListInk(List, FALSE);
        ok(Ink.Right >= 100, "Last deletion left no markup beyond the first column, last pixel %ld\n", Ink.Right);
        DestroyWindow(List);
    }
    List = CreateEmptyList(Parent);
    if (List != NULL)
    {
        Answer = FALSE;
        Asked = 0;
        Ink = ListInk(List, TRUE);
        ok(Asked > 0, "An empty list view did not ask its parent for markup\n");
        ok(Ink.Count == 0, "An empty list view without markup drew %ld pixels\n", Ink.Count);
        DestroyWindow(List);
    }
    Answer = TRUE;
    CheckMarkupPosition(Parent, EMF_CENTERED, 40);
    CheckMarkupPosition(Parent, 0, 0);
    CheckKeptMarkup(Parent, 0);
    CheckKeptMarkup(Parent, LVS_EX_DOUBLEBUFFER);
    DestroyWindow(Parent);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
