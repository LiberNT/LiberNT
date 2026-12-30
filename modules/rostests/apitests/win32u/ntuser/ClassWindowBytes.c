/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Change the number of extra window bytes of a class
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../win32nt.h"

#define EXTRA 16

static void
TestSize(PCWSTR Class, LONG Size)
{
    HWND First, Second;
    ULONG Filled = 0;
    int i;

    First = CreateWindowExW(0, Class, L"", WS_POPUP, 0, 0, 50, 50, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(First != NULL, "%ld: no window, error %lu\n", Size, GetLastError());
    SetLastError(0xdeadbeef);
    ok(SetClassLongW(First, GCL_CBWNDEXTRA, Size) == EXTRA, "%ld: wrong old size\n", Size);
    ok(GetLastError() == 0xdeadbeef, "%ld: error %lu\n", Size, GetLastError());
    ok(GetClassLongW(First, GCL_CBWNDEXTRA) == Size, "%ld: the size is %ld\n", Size, GetClassLongW(First, GCL_CBWNDEXTRA));

    Second = CreateWindowExW(0, Class, L"", WS_POPUP, 0, 0, 50, 50, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Second != NULL || (Size < 0 && sizeof(PVOID) == 4 && GetLastError() == ERROR_NOT_ENOUGH_MEMORY),
       "%ld: no second window, error %lu\n", Size, GetLastError());
    for (i = max(Size, 0); Second && i < 0x10000; i += sizeof(LONG))
        Filled += GetWindowLongW(Second, i) != 0;
    ok(Filled == 0, "%ld: %lu values were read after the window\n", Size, Filled);
    ok(GetWindowLongW(First, EXTRA - sizeof(LONG)) == 0, "%ld: the first window lost its extra bytes\n", Size);

    if (Second)
        DestroyWindow(Second);
    ok(SetClassLongW(First, GCL_CBWNDEXTRA, EXTRA) == Size, "%ld: the size was not restored\n", Size);
    DestroyWindow(First);
}

START_TEST(ClassWindowBytes)
{
    static const LONG Sizes[] = { 0, 40, LONG_MIN, -8 };
    WNDCLASSW Class = { 0 };
    HWND Window;
    LONG Size;
    UINT i;

    Window = CreateWindowExW(0, MAKEINTRESOURCEW(32768), L"", WS_POPUP, 0, 0, 50, 50, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "no menu window, error %lu\n", GetLastError());
    Size = GetClassLongW(Window, GCL_CBWNDEXTRA);
    SetLastError(0xdeadbeef);
    ok(SetClassLongW(Window, GCL_CBWNDEXTRA, 0) == 0, "the size of the menu class was returned\n");
    ok(GetLastError() == ERROR_ACCESS_DENIED, "error %lu\n", GetLastError());
    ok(GetClassLongW(Window, GCL_CBWNDEXTRA) == Size, "the size of the menu class is %ld\n", GetClassLongW(Window, GCL_CBWNDEXTRA));
    SetClassLongW(Window, GCL_CBWNDEXTRA, Size);
    DestroyWindow(Window);

    Class.lpfnWndProc = DefWindowProcW;
    Class.cbWndExtra = EXTRA;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"ClassWindowBytes";
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed with error %lu\n", GetLastError());
    for (i = 0; i < _countof(Sizes); i++)
        TestSize(Class.lpszClassName, Sizes[i]);
}
