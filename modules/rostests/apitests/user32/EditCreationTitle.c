/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the title an edit control's window keeps from its creation
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

int WINAPI InternalGetWindowText(HWND, LPWSTR, int);

static void CheckTitles_(int Line, HWND Wnd, PCWSTR ExpectedWindow, PCWSTR ExpectedControl)
{
    WCHAR Text[64];
    int Length;

    Text[0] = L'?';
    Length = InternalGetWindowText(Wnd, Text, ARRAYSIZE(Text));
    ok_(__FILE__, Line)(Length == lstrlenW(ExpectedWindow) && !lstrcmpW(Text, ExpectedWindow),
                        "InternalGetWindowText gave %d '%ls', expected '%ls'\n", Length, Text, ExpectedWindow);
    Text[0] = L'?';
    Length = (int)DefWindowProcW(Wnd, WM_GETTEXT, ARRAYSIZE(Text), (LPARAM)Text);
    ok_(__FILE__, Line)(Length == lstrlenW(ExpectedWindow) && !lstrcmpW(Text, ExpectedWindow),
                        "DefWindowProcW gave %d '%ls', expected '%ls'\n", Length, Text, ExpectedWindow);
    Length = (int)DefWindowProcW(Wnd, WM_GETTEXTLENGTH, 0, 0);
    ok_(__FILE__, Line)(Length == lstrlenW(ExpectedWindow), "DefWindowProcW gave length %d, expected %d\n",
                        Length, lstrlenW(ExpectedWindow));
    Text[0] = L'?';
    Length = (int)SendMessageW(Wnd, WM_GETTEXT, ARRAYSIZE(Text), (LPARAM)Text);
    ok_(__FILE__, Line)(Length == lstrlenW(ExpectedControl) && !lstrcmpW(Text, ExpectedControl),
                        "WM_GETTEXT gave %d '%ls', expected '%ls'\n", Length, Text, ExpectedControl);
}
#define CheckTitles(Wnd, Window, Control) CheckTitles_(__LINE__, Wnd, Window, Control)

static void TestEdit(DWORD Style, BOOL Unicode)
{
    HWND Wnd;

    winetest_push_context("style %#lx, %s", Style, Unicode ? "Unicode" : "ANSI");

    if (Unicode)
        Wnd = CreateWindowExW(0, L"EDIT", L"Test", Style, 10, 10, 120, 60, NULL, NULL, NULL, NULL);
    else
        Wnd = CreateWindowExA(0, "EDIT", "Test", Style, 10, 10, 120, 60, NULL, NULL, NULL, NULL);
    ok(Wnd != NULL, "CreateWindowEx failed, error %lu\n", GetLastError());
    if (Wnd)
    {
        CheckTitles(Wnd, L"Test", L"Test");
        SendMessageW(Wnd, WM_SETTEXT, 0, (LPARAM)L"other text");
        CheckTitles(Wnd, L"Test", L"other text");
        SetWindowTextW(Wnd, L"third");
        CheckTitles(Wnd, L"Test", L"third");
        SendMessageW(Wnd, WM_SETTEXT, 0, (LPARAM)L"");
        CheckTitles(Wnd, L"Test", L"");
        DestroyWindow(Wnd);
    }

    if (Unicode)
        Wnd = CreateWindowExW(0, L"EDIT", NULL, Style, 10, 10, 120, 60, NULL, NULL, NULL, NULL);
    else
        Wnd = CreateWindowExA(0, "EDIT", NULL, Style, 10, 10, 120, 60, NULL, NULL, NULL, NULL);
    ok(Wnd != NULL, "CreateWindowEx failed, error %lu\n", GetLastError());
    if (Wnd)
    {
        CheckTitles(Wnd, L"", L"");
        SendMessageW(Wnd, WM_SETTEXT, 0, (LPARAM)L"other text");
        CheckTitles(Wnd, L"", L"other text");
        DestroyWindow(Wnd);
    }

    winetest_pop_context();
}

START_TEST(EditCreationTitle)
{
    TestEdit(0, FALSE);
    TestEdit(0, TRUE);
    TestEdit(ES_MULTILINE | WS_VSCROLL | WS_HSCROLL, FALSE);
    TestEdit(ES_MULTILINE | WS_VSCROLL | WS_HSCROLL, TRUE);
    TestEdit(ES_PASSWORD, TRUE);
    TestEdit(ES_READONLY, TRUE);
}
