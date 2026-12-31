/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which style bits NtUserSetWindowState, NtUserAlterWindowStyle and BM_SETCHECK change
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef BOOL (WINAPI *PFN_WINDOW_STATE)(HWND, UINT);
typedef DWORD (WINAPI *PFN_ALTER_STYLE)(HWND, UINT, UINT);

static UINT StyleMessages;

static LRESULT CALLBACK
StyleProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_STYLECHANGING || message == WM_STYLECHANGED)
        StyleMessages++;
    return CallWindowProcW((WNDPROC)GetWindowLongPtrW(hwnd, GWLP_USERDATA), hwnd, message, wParam, lParam);
}

static void
Watch(HWND hwnd)
{
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, GetWindowLongPtrW(hwnd, GWLP_WNDPROC));
    SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)StyleProc);
    StyleMessages = 0;
}

static void
Test_WindowState(HWND Parent, PFN_WINDOW_STATE SetState, PFN_WINDOW_STATE ClearState)
{
    static const struct { UINT State; DWORD Style; DWORD ExStyle; } States[] =
    {
        { 0x0901, 0, WS_EX_WINDOWEDGE }, { 0x0902, 0, WS_EX_CLIENTEDGE }, { 0x0A02, 0, WS_EX_STATICEDGE },
        { 0x0C20, 0x00000020, 0 }, { 0x0D02, 0x00000200, 0 }, { 0x0D08, 0x00000800, 0 }, { 0x0E01, WS_TABSTOP, 0 },
        { 0x0E08, WS_SYSMENU, 0 }, { 0x0E10, WS_HSCROLL, 0 }, { 0x0E20, WS_VSCROLL, 0 }, { 0x0E80, WS_BORDER, 0 },
        { 0x0F02, WS_CLIPCHILDREN, 0 },
        { 0x0C01, 0, 0 }, { 0x0C40, 0, 0 }, { 0x0D01, 0, 0 }, { 0x0E02, 0, 0 }, { 0x0F08, 0, 0 }, { 0x0F80, 0, 0 },
    };
    DWORD Style, ExStyle;
    HWND hwnd;
    UINT i;

    for (i = 0; i < _countof(States); i++)
    {
        hwnd = CreateWindowW(L"static", NULL, WS_CHILD, 10, 10, 50, 50, Parent, NULL, NULL, NULL);
        ok(hwnd != NULL, "No window: %lu\n", GetLastError());
        Watch(hwnd);
        Style = GetWindowLongW(hwnd, GWL_STYLE);
        ExStyle = GetWindowLongW(hwnd, GWL_EXSTYLE);
        SetState(hwnd, States[i].State);
        ok_hex(GetWindowLongW(hwnd, GWL_STYLE) ^ Style, States[i].Style);
        ok_hex(GetWindowLongW(hwnd, GWL_EXSTYLE) ^ ExStyle, States[i].ExStyle);
        ClearState(hwnd, States[i].State);
        ok_hex(GetWindowLongW(hwnd, GWL_STYLE), Style);
        ok_hex(GetWindowLongW(hwnd, GWL_EXSTYLE), ExStyle);
        ok(StyleMessages == 0, "%#x: %u messages\n", States[i].State, StyleMessages);
        DestroyWindow(hwnd);
    }
}

static void
Test_AlterStyle(HWND Parent, PFN_ALTER_STYLE Alter)
{
    DWORD Style, Changed = 0;
    HWND hwnd;
    UINT i;

    for (i = 0; i < 32; i++)
    {
        hwnd = CreateWindowW(L"static", NULL, WS_CHILD, 10, 10, 50, 50, Parent, NULL, NULL, NULL);
        ok(hwnd != NULL, "No window: %lu\n", GetLastError());
        Style = GetWindowLongW(hwnd, GWL_STYLE);
        Alter(hwnd, 1u << i, 1u << i);
        Changed |= GetWindowLongW(hwnd, GWL_STYLE) ^ Style;
        DestroyWindow(hwnd);
    }
    ok_hex(Changed, WS_HSCROLL | WS_VSCROLL | 0x23F);
}

static void
Test_RadioButton(HWND Parent)
{
    static const struct { DWORD Type; BOOL Radio; } Types[] =
    {
        { BS_PUSHBUTTON, FALSE }, { BS_CHECKBOX, FALSE }, { BS_AUTOCHECKBOX, FALSE }, { BS_RADIOBUTTON, TRUE },
        { BS_3STATE, FALSE }, { BS_GROUPBOX, FALSE }, { BS_AUTORADIOBUTTON, TRUE },
    };
    DWORD Style;
    HWND hwnd;
    UINT i;

    for (i = 0; i < _countof(Types); i++)
    {
        hwnd = CreateWindowW(L"button", NULL, WS_CHILD | WS_VISIBLE | Types[i].Type, 10, 10, 50, 50, Parent, NULL, NULL, NULL);
        ok(hwnd != NULL, "No button: %lu\n", GetLastError());
        Watch(hwnd);
        Style = GetWindowLongW(hwnd, GWL_STYLE);
        SendMessageW(hwnd, BM_SETCHECK, BST_CHECKED, 0);
        ok_hex(GetWindowLongW(hwnd, GWL_STYLE) ^ Style, Types[i].Radio ? WS_TABSTOP : 0);
        SendMessageW(hwnd, BM_SETCHECK, BST_UNCHECKED, 0);
        ok_hex(GetWindowLongW(hwnd, GWL_STYLE), Style);
        ok(StyleMessages == 0, "%lu: %u messages\n", Types[i].Type, StyleMessages);
        DestroyWindow(hwnd);
    }
}

START_TEST(WindowStateStyle)
{
    HMODULE Win32u = LoadLibraryW(L"win32u.dll");
    PFN_WINDOW_STATE SetState = (PFN_WINDOW_STATE)GetProcAddress(Win32u, "NtUserSetWindowState");
    PFN_WINDOW_STATE ClearState = (PFN_WINDOW_STATE)GetProcAddress(Win32u, "NtUserClearWindowState");
    PFN_ALTER_STYLE Alter = (PFN_ALTER_STYLE)GetProcAddress(Win32u, "NtUserAlterWindowStyle");
    HWND Parent = CreateWindowW(L"static", NULL, WS_POPUP | WS_VISIBLE, 50, 50, 300, 300, NULL, NULL, NULL, NULL);

    ok(Parent != NULL, "No parent: %lu\n", GetLastError());
    ok(SetState != NULL && ClearState != NULL && Alter != NULL, "A service is missing\n");
    if (SetState != NULL && ClearState != NULL)
        Test_WindowState(Parent, SetState, ClearState);
    if (Alter != NULL)
        Test_AlterStyle(Parent, Alter);
    Test_RadioButton(Parent);
    DestroyWindow(Parent);
}
