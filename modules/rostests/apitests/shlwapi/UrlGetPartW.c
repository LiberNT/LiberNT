/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check UrlGetPartW behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(UrlGetPartW)
{
    static const WCHAR url[] = L"https://demo.invalid:8040/items?enabled=yes";
    static const struct
    {
        DWORD part;
        const WCHAR *expected;
    } cases[] =
    {
        { URL_PART_SCHEME, L"https" },
        { URL_PART_HOSTNAME, L"demo.invalid" },
        { URL_PART_PORT, L"8040" },
    };

    for (UINT i = 0; i < ARRAYSIZE(cases); ++i)
    {
        WCHAR output[64] = {0};
        DWORD required = lstrlenW(cases[i].expected) + 1;
        DWORD size = required - 1;
        output[required - 1] = L'!';
        HRESULT result = UrlGetPartW(url, output, &size, cases[i].part, 0);
        ok_hex(result, E_POINTER);
        ok_long(size, required);
        ok(output[required - 1] == L'!', "case %u: short call touched the guard\n", i);

        size = required;
        output[required] = L'!';
        result = UrlGetPartW(url, output, &size, cases[i].part, 0);
        ok_hex(result, S_OK);
        ok_long(size, required - 1);
        ok(!memcmp(output, cases[i].expected, required * sizeof(output[0])),
           "case %u: exact-size output differs\n", i);
        ok(output[required] == L'!', "case %u: exact call touched the guard\n", i);
    }
}
