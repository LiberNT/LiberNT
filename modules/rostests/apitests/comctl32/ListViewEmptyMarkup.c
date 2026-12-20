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

static BOOL Answer;
static DWORD MarkupFlags = EMF_CENTERED;
static UINT Asked;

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
        if (!Answer)
            return FALSE;
        Markup->dwFlags = MarkupFlags;
        lstrcpynW(Markup->szMarkup, L"Nothing to show here", ARRAYSIZE(Markup->szMarkup));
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
    SendMessageW(List, LVM_INSERTCOLUMNW, 0, (LPARAM)&Column);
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
    Parent = CreateWindowExW(0, Class.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, NULL, NULL,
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
    DestroyWindow(Parent);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
