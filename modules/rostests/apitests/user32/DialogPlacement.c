/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests where the position of a dialog template puts the dialog
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static INT_PTR CALLBACK
DialogProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    return Message == WM_INITDIALOG;
}

static VOID
TestPlacement(HWND hOwner, DWORD Style, INT X, INT Y)
{
    struct { DLGTEMPLATE Dialog; WORD Menu, Class, Title, Padding; } Template = { { Style, 0, 0, X, Y, 100, 50 } };
    LONG Units = GetDialogBaseUnits();
    POINT Expected = { MulDiv(X, LOWORD(Units), 4), MulDiv(Y, HIWORD(Units), 8) };
    RECT Client, Window, Whole = { 0, 0, MulDiv(100, LOWORD(Units), 4), MulDiv(50, HIWORD(Units), 8) };
    HWND hWnd;

    if (hOwner && ((Style & WS_CHILD) || !(Style & DS_ABSALIGN)))
        ClientToScreen(hOwner, &Expected);
    hWnd = CreateDialogIndirectParamW(GetModuleHandleW(NULL), &Template.Dialog, hOwner, DialogProc, 0);
    ok(hWnd != NULL, "Style %#lx: no dialog, error %lu\n", Style, GetLastError());
    if (!hWnd)
        return;
    GetWindowRect(hWnd, &Window);
    GetClientRect(hWnd, &Client);
    ok(Window.left == Expected.x && Window.top == Expected.y, "Owner %d, style %#lx, %d,%d: the window is at %ld,%ld, not %ld,%ld\n",
       hOwner != NULL, Style, X, Y, Window.left, Window.top, Expected.x, Expected.y);
    ok(EqualRect(&Client, &Whole), "Owner %d, style %#lx: the client area is %s, not %s\n", hOwner != NULL, Style,
       wine_dbgstr_rect(&Client), wine_dbgstr_rect(&Whole));
    DestroyWindow(hWnd);
}

START_TEST(DialogPlacement)
{
    static const DWORD Styles[] =
    {
        WS_POPUP, WS_POPUP | WS_BORDER, WS_POPUP | WS_CAPTION | WS_SYSMENU, WS_POPUP | WS_CAPTION | DS_MODALFRAME,
        WS_POPUP | WS_CAPTION | WS_THICKFRAME, WS_OVERLAPPED | WS_CAPTION,
        WS_POPUP | WS_CAPTION | DS_ABSALIGN, WS_POPUP | WS_CAPTION | DS_MODALFRAME | DS_ABSALIGN, WS_POPUP | WS_CAPTION | DS_SYSMODAL,
    };
    static const DWORD ChildStyles[] = { WS_CHILD, WS_CHILD | WS_BORDER, WS_CHILD | WS_CAPTION, WS_CHILD | WS_BORDER | DS_ABSALIGN };
    static const POINT Places[] = { { 40, 30 }, { 1, 1 }, { 0, 0 } };
    HWND hOwner;
    UINT i, k;

    hOwner = CreateWindowExW(0, L"Static", NULL, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, 4, 0, 320, 240, NULL, NULL,
                             GetModuleHandleW(NULL), NULL);
    ok(hOwner != NULL, "No owner, error %lu\n", GetLastError());
    for (k = 0; k < RTL_NUMBER_OF(Places); k++)
    {
        for (i = 0; i < RTL_NUMBER_OF(Styles); i++)
        {
            TestPlacement(NULL, Styles[i], Places[k].x, Places[k].y);
            TestPlacement(hOwner, Styles[i], Places[k].x, Places[k].y);
        }
        for (i = 0; i < RTL_NUMBER_OF(ChildStyles); i++)
            TestPlacement(hOwner, ChildStyles[i], Places[k].x, Places[k].y);
    }
    DestroyWindow(hOwner);
}
