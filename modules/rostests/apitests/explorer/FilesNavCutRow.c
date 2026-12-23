/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A row of the navigation list that the window cuts off looks like the same row in full
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>

#define ROWS 4
#define STEPS 4

static HWND Window;

static VOID CALLBACK OnShow(HWINEVENTHOOK Hook, DWORD Event, HWND Shown, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[32];
    HWND Root;

    if (Window || Object != OBJID_WINDOW || !GetClassNameW(Shown, Class, _countof(Class)) || lstrcmpiW(Class, L"SysHeader32"))
        return;
    Root = GetAncestor(Shown, GA_ROOT);
    if (!Root || !GetClassNameW(Root, Class, _countof(Class)) || lstrcmpW(Class, L"CabinetWClass"))
        return;
    Window = Root;
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static HWND FindTree(HWND Root)
{
    HWND Child = NULL, Host = FindWindowExW(Root, NULL, L"ReactOS Namespace Tree Control", NULL);

    while (!Host && (Child = FindWindowExW(Root, Child, NULL, NULL)) != NULL)
        Host = FindWindowExW(Child, NULL, L"ReactOS Namespace Tree Control", NULL);
    return Host ? FindWindowExW(Host, NULL, WC_TREEVIEWW, NULL) : NULL;
}

static VOID TakePicture(HWND Tree, LONG Left, LONG Width, LONG Height, COLORREF *Pixels)
{
    HDC Dc;
    LONG X, Y;

    RedrawWindow(Tree, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    SendMessageW(Tree, WM_NULL, 0, 0);
    Dc = GetDC(Tree);
    for (Y = 0; Y < Height; Y++)
    {
        for (X = 0; X < Width; X++)
            Pixels[Y * Width + X] = GetPixel(Dc, Left + X, Y);
    }
    ReleaseDC(Tree, Dc);
}

static VOID TestRows(HWND Tree)
{
    LONG Dpi = GetDpiForWindow(Tree), Left = MulDiv(53, Dpi, 96), Width = MulDiv(32, Dpi, 96);
    LONG Row = (LONG)SendMessageW(Tree, TVM_GETITEMHEIGHT, 0, 0), Height = Row * ROWS, Cut, Index, Wrong, Ink = 0;
    COLORREF *Full, *Part;
    RECT Frame, Client;

    GetWindowRect(Tree, &Frame);
    GetClientRect(Tree, &Client);
    ok(Row > 0 && Client.bottom >= Height, "The list is %ld high and a row %ld\n", Client.bottom, Row);
    if (Row <= 0 || Client.bottom < Height)
        return;
    Full = HeapAlloc(GetProcessHeap(), 0, Width * Height * sizeof(*Full));
    Part = HeapAlloc(GetProcessHeap(), 0, Width * Height * sizeof(*Part));
    TakePicture(Tree, Left, Width, Height, Full);
    for (Index = 0; Index < Width * Height; Index++)
        Ink += Full[Index] != Full[0];
    ok(Ink > 0, "The list shows no names\n");

    for (Cut = Row + Row / STEPS; Cut < Height; Cut += Row / STEPS)
    {
        SetWindowPos(Tree, NULL, 0, 0, Frame.right - Frame.left, Cut + (Frame.bottom - Frame.top - Client.bottom),
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        TakePicture(Tree, Left, Width, Cut, Part);
        for (Index = Wrong = 0; Index < Width * Cut; Index++)
            Wrong += Part[Index] != Full[Index];
        ok(Wrong == 0, "Cut off at %ld with rows of %ld the names differ in %ld pixels\n", Cut, Row, Wrong);
    }
    SetWindowPos(Tree, NULL, 0, 0, Frame.right - Frame.left, Frame.bottom - Frame.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    HeapFree(GetProcessHeap(), 0, Part);
    HeapFree(GetProcessHeap(), 0, Full);
}

START_TEST(FilesNavCutRow)
{
    WCHAR Root[MAX_PATH];
    HWINEVENTHOOK Hook;
    MSG Message;
    HWND Tree;

    SetCursorPos(0, 0);
    GetWindowsDirectoryW(Root, _countof(Root));
    Root[3] = UNICODE_NULL;
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, OnShow, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "The folder window could not be watched\n");
    if (!Hook)
        return;
    ShellExecuteW(NULL, L"open", L"explorer.exe", Root, NULL, SW_SHOWNORMAL);
    while (!Window && GetMessageW(&Message, NULL, 0, 0))
        DispatchMessageW(&Message);
    UnhookWinEvent(Hook);
    SetWindowPos(Window, HWND_TOPMOST, 40, 40, 900, 560, SWP_NOACTIVATE);
    Tree = FindTree(Window);
    ok(Tree != NULL, "The navigation list is missing\n");
    if (Tree)
        TestRows(Tree);
    SendMessageW(Window, WM_CLOSE, 0, 0);
}
