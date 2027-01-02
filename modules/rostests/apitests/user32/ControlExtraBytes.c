/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the extra bytes of the windows of builtin classes, and of classes made from them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define OWN_EXTRA 16

static const struct
{
    PCWSTR Name;
    LONG Extra;
} Classes[] =
{
    { L"Button", 8 },
    { L"Edit", 8 },
    { L"Static", 8 },
    { L"ListBox", 8 },
    { L"ComboBox", 8 },
    { L"ComboLBox", 8 },
    { L"ScrollBar", 80 },
    { L"MDIClient", 16 },
    { L"#32768", 24 },
};

static WNDPROC BaseProc;

static LRESULT CALLBACK ForwardProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    return CallWindowProcW(BaseProc, hWnd, Msg, wParam, lParam);
}

#define CheckGet(Call, Value, Error) \
    do \
    { \
        SetLastError(0xdeadbeef); \
        ok_eq_hex((ULONG)(Call), (ULONG)(Value)); \
        ok_err(Error); \
    } while (0)

static void CheckRefused(HWND hWnd, LONG Offset)
{
    CheckGet(GetWindowLongPtrW(hWnd, Offset), 0, ERROR_INVALID_INDEX);
    CheckGet(GetWindowLongPtrA(hWnd, Offset), 0, ERROR_INVALID_INDEX);
    CheckGet(GetWindowLongW(hWnd, Offset), 0, ERROR_INVALID_INDEX);
    CheckGet(GetWindowLongA(hWnd, Offset), 0, ERROR_INVALID_INDEX);
    CheckGet(GetWindowWord(hWnd, Offset), 0, ERROR_INVALID_INDEX);
}

static void CheckSetRefused(HWND hWnd, LONG Offset)
{
    CheckGet(SetWindowLongPtrW(hWnd, Offset, 1), 0, ERROR_INVALID_INDEX);
    CheckGet(SetWindowLongPtrA(hWnd, Offset, 1), 0, ERROR_INVALID_INDEX);
    CheckGet(SetWindowLongW(hWnd, Offset, 1), 0, ERROR_INVALID_INDEX);
    CheckGet(SetWindowLongA(hWnd, Offset, 1), 0, ERROR_INVALID_INDEX);
    CheckGet(SetWindowWord(hWnd, Offset, 1), 0, ERROR_INVALID_INDEX);
}

static void CheckUsable(HWND hWnd, LONG Offset)
{
    CheckGet(SetWindowLongPtrW(hWnd, Offset, 0x11223344), 0, 0xdeadbeef);
    CheckGet(GetWindowLongPtrW(hWnd, Offset), 0x11223344, 0xdeadbeef);
    CheckGet(SetWindowLongW(hWnd, Offset, 0x55667788), 0x11223344, 0xdeadbeef);
    CheckGet(SetWindowWord(hWnd, Offset, 0x99aa), 0x7788, 0xdeadbeef);
    CheckGet(GetWindowWord(hWnd, Offset), 0x99aa, 0xdeadbeef);
    CheckGet(GetWindowLongW(hWnd, Offset), 0x556699aa, 0xdeadbeef);
}

static HWND CreateFrom(DWORD Index, PCWSTR Name, WNDPROC Proc)
{
    CLIENTCREATESTRUCT Client = { 0 };
    WNDCLASSW Class;
    HWND hWnd;

    ok(GetClassInfoW(NULL, Classes[Index].Name, &Class), "GetClassInfoW failed\n");
    ok_long(Class.cbWndExtra, Classes[Index].Extra);
    BaseProc = Class.lpfnWndProc;
    Class.style &= ~CS_GLOBALCLASS;
    Class.lpfnWndProc = Proc;
    Class.cbWndExtra += OWN_EXTRA;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = Name;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed with %lu\n", GetLastError());
    hWnd = CreateWindowW(Name, L"", WS_POPUP, 0, 0, 50, 50, NULL, NULL, Class.hInstance,
                         wcscmp(Classes[Index].Name, L"MDIClient") == 0 ? &Client : NULL);
    ok(hWnd != NULL, "CreateWindowW failed with %lu\n", GetLastError());
    return hWnd;
}

/* The bytes of the control are out of reach, the ones the new class adds are not */
static void TestDerivedClass(DWORD Index)
{
    LONG Extra = Classes[Index].Extra;
    HWND hWnd = CreateFrom(Index, L"LntExtraDerived", ForwardProc);

    if (hWnd == NULL)
        return;
    ok_long(GetClassLongW(hWnd, GCL_CBWNDEXTRA), Extra + OWN_EXTRA);
    CheckRefused(hWnd, Extra - 4);
    CheckSetRefused(hWnd, Extra - 4);
    CheckGet(GetWindowWord(hWnd, Extra - 2), 0, ERROR_INVALID_INDEX);
    CheckUsable(hWnd, Extra);
    CheckUsable(hWnd, Extra + 8);
    /* Windows reads past the end for a menu */
    if (wcscmp(Classes[Index].Name, L"#32768") != 0)
        CheckRefused(hWnd, Extra + OWN_EXTRA);
    CheckRefused(hWnd, Extra - 4);
    DestroyWindow(hWnd);
    UnregisterClassW(L"LntExtraDerived", GetModuleHandleW(NULL));
}

/* Without the procedure of the control all the bytes belong to the class */
static void TestOwnProcedure(DWORD Index)
{
    HWND hWnd = CreateFrom(Index, L"LntExtraOwn", DefWindowProcW);

    if (hWnd == NULL)
        return;
    CheckUsable(hWnd, 0);
    CheckUsable(hWnd, Classes[Index].Extra);
    DestroyWindow(hWnd);
    UnregisterClassW(L"LntExtraOwn", GetModuleHandleW(NULL));
}

static void TestWindow(DWORD Index)
{
    CLIENTCREATESTRUCT Client = { 0 };
    BOOL Mdi = wcscmp(Classes[Index].Name, L"MDIClient") == 0;
    BOOL Edit = wcscmp(Classes[Index].Name, L"Edit") == 0;
    BOOL Button = wcscmp(Classes[Index].Name, L"Button") == 0;
    HWND hWnd = CreateWindowW(Classes[Index].Name, L"", WS_POPUP, 0, 0, 50, 50, NULL, NULL, NULL, Mdi ? &Client : NULL);

    ok(hWnd != NULL, "CreateWindowW failed with %lu\n", GetLastError());
    if (hWnd == NULL)
        return;
    ok_long(GetClassLongW(hWnd, GCL_CBWNDEXTRA), Classes[Index].Extra);
    if (Mdi)
    {
        CheckGet(GetWindowLongPtrW(hWnd, 0), 0, 0xdeadbeef);
        CheckGet(GetWindowLongW(hWnd, 0), 0, 0xdeadbeef);
        CheckGet(GetWindowWord(hWnd, 0), 0, 0xdeadbeef);
    }
    else if (Edit)
    {
        SetLastError(0xdeadbeef);
        ok(GetWindowLongPtrW(hWnd, 0) != 0, "An edit control shows no state\n");
        ok_err(0xdeadbeef);
        CheckGet(GetWindowLongW(hWnd, 0), GetWindowLongPtrW(hWnd, 0), 0xdeadbeef);
        CheckGet(GetWindowWord(hWnd, 0), 0, ERROR_INVALID_INDEX);
        CheckSetRefused(hWnd, 0);
        ok_long((LONG)SendMessageW(hWnd, WM_SETTEXT, 0, (LPARAM)L"text"), TRUE);
        ok_long((LONG)SendMessageW(hWnd, WM_GETTEXTLENGTH, 0, 0), 4);
    }
    else if (Button)
    {
        CheckGet(GetWindowLongPtrW(hWnd, 0), 0, ERROR_INVALID_INDEX);
        CheckGet(GetWindowLongW(hWnd, 0), 0, ERROR_INVALID_INDEX);
        CheckGet(GetWindowWord(hWnd, 0), 0, 0xdeadbeef);
        CheckGet(SetWindowLongPtrW(hWnd, 0, 1), 0, ERROR_INVALID_INDEX);
        CheckGet(SetWindowLongW(hWnd, 0, 1), 0, ERROR_INVALID_INDEX);
    }
    else
    {
        CheckRefused(hWnd, 0);
        CheckSetRefused(hWnd, 0);
    }
    CheckRefused(hWnd, 4);
    CheckRefused(hWnd, Classes[Index].Extra);
    DestroyWindow(hWnd);
}

/* The first word of a button is its state */
static void TestButtonWord(void)
{
    static const WORD Values[] = { 0, BST_CHECKED, BST_PUSHED, BST_FOCUS, BST_INDETERMINATE | BST_PUSHED };
    HWND hWnd = CreateWindowW(L"Button", L"", WS_POPUP | BS_AUTO3STATE, 0, 0, 50, 50, NULL, NULL, NULL, NULL);
    HFONT Font = GetStockObject(ANSI_VAR_FONT);
    DWORD Index;
    WORD Old;

    ok(hWnd != NULL, "CreateWindowW failed with %lu\n", GetLastError());
    SendMessageW(hWnd, WM_SETFONT, (WPARAM)Font, FALSE);
    for (Index = BST_UNCHECKED; Index <= BST_INDETERMINATE; Index++)
    {
        SendMessageW(hWnd, BM_SETCHECK, Index, 0);
        ok_int(GetWindowWord(hWnd, 0), Index);
    }
    SendMessageW(hWnd, BM_SETSTATE, TRUE, 0);
    ok_int(GetWindowWord(hWnd, 0), BST_INDETERMINATE | BST_PUSHED);
    Old = BST_INDETERMINATE | BST_PUSHED;
    for (Index = 0; Index < _countof(Values); Index++)
    {
        winetest_push_context("word %lu", Index);
        ok_int(SetWindowWord(hWnd, 0, Values[Index]), Old);
        ok_int(GetWindowWord(hWnd, 0), Values[Index]);
        ok_long((LONG)SendMessageW(hWnd, BM_GETSTATE, 0, 0), Values[Index]);
        ok_long((LONG)SendMessageW(hWnd, BM_GETCHECK, 0, 0), Values[Index] & (BST_CHECKED | BST_INDETERMINATE));
        Old = Values[Index];
        winetest_pop_context();
    }
    ok((HFONT)SendMessageW(hWnd, WM_GETFONT, 0, 0) == Font, "The font went with the state\n");
    DestroyWindow(hWnd);
}

static void TestNegativeOffsets(void)
{
    static const LONG Offsets[] = { -1, -5, -7, -9, -13, -17, -22, -28, -0x1000, -0x43440000, -0x4343FFFF, MINLONG + 1 };
    HWND hWnd = CreateWindowW(L"Static", L"", WS_POPUP, 0, 0, 50, 50, NULL, NULL, NULL, NULL);
    DWORD Index;

    ok(hWnd != NULL, "CreateWindowW failed with %lu\n", GetLastError());
    for (Index = 0; Index < _countof(Offsets); Index++)
    {
        winetest_push_context("offset %ld", Offsets[Index]);
        if (Offsets[Index] != -1)
        {
            CheckGet(GetWindowLongPtrW(hWnd, Offsets[Index]), 0, ERROR_INVALID_INDEX);
        }
        CheckSetRefused(hWnd, Offsets[Index]);
        winetest_pop_context();
    }
    DestroyWindow(hWnd);
}

static LRESULT CALLBACK MenuCreateHook(int Code, WPARAM wParam, LPARAM lParam)
{
    HWND hWnd = (HWND)wParam;
    WCHAR Name[16] = L"";
    LONG Offset;

    if (Code == HCBT_CREATEWND && GetClassNameW(hWnd, Name, _countof(Name)) && wcscmp(Name, L"#32768") == 0)
    {
        for (Offset = 0; Offset <= 20; Offset += 4)
        {
            winetest_push_context("menu not created yet, offset %ld", Offset);
            CheckRefused(hWnd, Offset);
            CheckGet(SetWindowLongPtrW(hWnd, Offset, 1), 0, Offset == 20 ? ERROR_INVALID_INDEX : ERROR_ACCESS_DENIED);
            CheckGet(SetWindowLongW(hWnd, Offset, 1), 0, ERROR_ACCESS_DENIED);
            winetest_pop_context();
        }
        CheckSetRefused(hWnd, 24);
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static void TestMenuBeforeCreation(void)
{
    HHOOK Hook = SetWindowsHookExW(WH_CBT, MenuCreateHook, NULL, GetCurrentThreadId());
    HWND hWnd;

    ok(Hook != NULL, "SetWindowsHookExW failed with %lu\n", GetLastError());
    hWnd = CreateWindowW(L"#32768", L"", WS_POPUP, 0, 0, 50, 50, NULL, NULL, NULL, NULL);
    ok(hWnd != NULL, "CreateWindowW failed with %lu\n", GetLastError());
    UnhookWindowsHookEx(Hook);
    CheckSetRefused(hWnd, 0);
    CheckSetRefused(hWnd, 16);
    DestroyWindow(hWnd);
}

START_TEST(ControlExtraBytes)
{
    DWORD Index;

    for (Index = 0; Index < _countof(Classes); Index++)
    {
        winetest_push_context("%ls", Classes[Index].Name);
        TestWindow(Index);
        TestDerivedClass(Index);
        TestOwnProcedure(Index);
        winetest_pop_context();
    }
    TestMenuBeforeCreation();
    TestButtonWord();
    TestNegativeOffsets();
}
