/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover ordinal wcscmp comparisons
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

START_TEST(wcscmp)
{
    static const wchar_t WithTail[] = { L'a', 0, 0x8000, 0 };
    typedef int (__cdecl *CompareFn)(const wchar_t *, const wchar_t *);
    CompareFn Compare = (CompareFn)GetProcAddress(GetModuleHandleW(L"ucrtbase.dll"), "wcscmp");

    ok(Compare != NULL, "wcscmp export is missing\n");
    if (!Compare)
        return;

    ok_int(Compare(WithTail, L"a"), 0);
    ok(Compare(L"ab", L"abc") < 0, "The shorter prefix did not compare lower\n");
    ok(Compare(L"abc", L"ab") > 0, "The longer string did not compare higher\n");
    ok(Compare(L"\x8000", L"\x7fff") > 0, "The higher wide code unit did not compare higher\n");
    ok(Compare(L"\x7fff", L"\x8000") < 0, "The lower wide code unit did not compare lower\n");
    ok(Compare(L"Z", L"a") < 0, "The comparison did not preserve case-sensitive order\n");
    ok(Compare(L"", L"a") < 0, "The empty string did not compare lower\n");
}
