/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover bounded _wcsnicmp comparisons
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

START_TEST(wcsnicmp)
{
    typedef int (__cdecl *CompareFn)(const wchar_t *, const wchar_t *, size_t);
    CompareFn Compare = (CompareFn)GetProcAddress(GetModuleHandleW(L"ucrtbase.dll"), "_wcsnicmp");
    static const wchar_t WithTail[] = { L'a', 0, L'Z', 0 };

    ok(Compare != NULL, "_wcsnicmp export is missing\n");
    if (!Compare)
        return;

    ok_int(Compare(L"aBcD", L"AbCd", 4), 0);
    ok_int(Compare(L"a", L"z", 0), 0);
    ok_int(Compare(L"AbcX", L"aBCy", 3), 0);
    ok(Compare(L"AbcX", L"aBCy", 4) < 0, "The first differing unit did not compare lower\n");
    ok(Compare(L"aBCy", L"AbcX", 4) > 0, "The reversed comparison did not compare higher\n");
    ok_int(Compare(WithTail, L"A", 4), 0);
    ok(Compare(L"ab", L"aBc", 3) < 0, "The terminating null did not sort before the next unit\n");
    ok_int(Compare(L"abcd", L"Azzz", 1), 0);
}
