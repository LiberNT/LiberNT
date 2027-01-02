/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the dialog base units and the size of a dialog that uses the system font
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static INT_PTR CALLBACK
DialogProc(HWND Dialog, UINT Message, WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(Dialog);
    UNREFERENCED_PARAMETER(Message);
    UNREFERENCED_PARAMETER(wParam);
    UNREFERENCED_PARAMETER(lParam);
    return FALSE;
}

static VOID
TestSystemFontUnits(DWORD Units)
{
    static const WCHAR Alphabet[] = L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    HDC Dc = GetDC(NULL);
    HGDIOBJ Old;
    SIZE Size;

    ok(Dc != NULL, "GetDC failed\n");
    if (!Dc)
        return;
    Old = SelectObject(Dc, GetStockObject(SYSTEM_FONT));
    ok(GetTextExtentPoint32W(Dc, Alphabet, lstrlenW(Alphabet), &Size), "GetTextExtentPoint32W failed\n");
    ok(LOWORD(Units) == (Size.cx / 26 + 1) / 2, "The horizontal base unit is %u instead of %ld\n", LOWORD(Units),
       (Size.cx / 26 + 1) / 2);
    ok(HIWORD(Units) == Size.cy, "The vertical base unit is %u instead of %ld\n", HIWORD(Units), Size.cy);
    SelectObject(Dc, Old);
    ReleaseDC(NULL, Dc);
}

static VOID
TestDialogSize(DWORD Units)
{
    WORD Template[16];
    DLGTEMPLATE *Header = (DLGTEMPLATE *)Template;
    HWND Dialog;
    RECT Client;

    ZeroMemory(Template, sizeof(Template));
    Header->style = WS_POPUP;
    Header->cx = 120;
    Header->cy = 40;
    Dialog = CreateDialogIndirectParamW(GetModuleHandleW(NULL), Header, NULL, DialogProc, 0);
    ok(Dialog != NULL, "CreateDialogIndirectParamW failed with %lu\n", GetLastError());
    if (!Dialog)
        return;
    GetClientRect(Dialog, &Client);
    ok(Client.right == MulDiv(120, LOWORD(Units), 4), "The dialog is %ld pixels wide instead of %d\n", Client.right,
       MulDiv(120, LOWORD(Units), 4));
    ok(Client.bottom == MulDiv(40, HIWORD(Units), 8), "The dialog is %ld pixels high instead of %d\n", Client.bottom,
       MulDiv(40, HIWORD(Units), 8));
    DestroyWindow(Dialog);
}

START_TEST(DialogBaseUnits)
{
    DWORD Units = GetDialogBaseUnits();

    ok(LOWORD(Units) != 0 && HIWORD(Units) != 0, "GetDialogBaseUnits returned 0x%08lx\n", Units);
    TestSystemFontUnits(Units);
    TestDialogSize(Units);
}
