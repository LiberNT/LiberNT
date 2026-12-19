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
        Markup->dwFlags = EMF_CENTERED;
        lstrcpynW(Markup->szMarkup, L"Nothing to show here", ARRAYSIZE(Markup->szMarkup));
        return TRUE;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

typedef struct _INK
{
    LONG Count;
    LONG Left;
    LONG Right;
} INK;

static
INK
PrintedInk(
    _In_ HWND List)
{
    HWND Header = (HWND)SendMessageW(List, LVM_GETHEADER, 0, 0);
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 300, 200);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    RECT Fill = { 0, 0, 300, 200 }, Top = { 0 };
    INK Ink = { 0, 300, -1 };

    if (Header)
        GetClientRect(Header, &Top);
    FillRect(Memory, &Fill, GetStockObject(WHITE_BRUSH));
    SendMessageW(List, WM_PRINTCLIENT, (WPARAM)Memory, PRF_CLIENT | PRF_ERASEBKGND);
    for (LONG Y = Top.bottom; Y < 200; Y++)
    {
        for (LONG X = 0; X < 300; X++)
        {
            if (GetPixel(Memory, X, Y) != RGB(255, 255, 255))
            {
                Ink.Count++;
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
        Ink = PrintedInk(List);
        ok(Asked > 0, "An empty list view did not ask its parent for markup\n");
        ok(Ink.Count > 0, "An empty list view did not draw the returned markup\n");
        ok(Ink.Right >= Ink.Left && abs((Ink.Left + Ink.Right) / 2 - 150) <= 8,
           "The centered markup spans %ld-%ld instead of the middle of 300 pixels\n", Ink.Left, Ink.Right);

        SendMessageW(List, LVM_INSERTITEMW, 0, (LPARAM)&Item);
        Asked = 0;
        PrintedInk(List);
        ok(Asked == 0, "A list view with items asked for empty markup %u times\n", Asked);
        DestroyWindow(List);
    }
    List = CreateEmptyList(Parent);
    if (List != NULL)
    {
        Answer = FALSE;
        Asked = 0;
        Ink = PrintedInk(List);
        ok(Asked > 0, "An empty list view did not ask its parent for markup\n");
        ok(Ink.Count == 0, "An empty list view without markup drew %ld pixels\n", Ink.Count);
        DestroyWindow(List);
    }
    DestroyWindow(Parent);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
