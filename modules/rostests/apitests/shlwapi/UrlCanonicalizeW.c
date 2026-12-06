/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check UrlCanonicalizeW behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(UrlCanonicalizeW)
{
    static const WCHAR url[] = L"https://demo.invalid/a b?label=x y";
    static const struct
    {
        DWORD flags;
        const WCHAR *expected;
    } cases[] =
    {
        { URL_ESCAPE_SPACES_ONLY, L"https://demo.invalid/a%20b?label=x%20y" },
        { URL_ESCAPE_SPACES_ONLY | URL_DONT_ESCAPE_EXTRA_INFO, L"https://demo.invalid/a%20b?label=x y" },
    };

    for (UINT i = 0; i < ARRAYSIZE(cases); ++i)
    {
        WCHAR output[80] = {0};
        const DWORD required = lstrlenW(cases[i].expected) + 1;
        DWORD size = required;
        output[required] = L'!';
        HRESULT result = UrlCanonicalizeW(url, output, &size, cases[i].flags);
        ok_hex(result, S_OK);
        ok_long(size, required - 1);
        ok(!memcmp(output, cases[i].expected, required * sizeof(output[0])),
           "case %u: canonicalized text differs\n", i);
        ok(output[required] == L'!', "case %u: exact-size output touched the guard\n", i);
    }
}
