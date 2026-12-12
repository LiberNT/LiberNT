/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check UrlGetPartA behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(UrlGetPartA)
{
    static const CHAR url[] = "https://demo.invalid:8040/items?enabled=yes";
    static const struct
    {
        DWORD part;
        const CHAR *expected;
    } cases[] =
    {
        { URL_PART_SCHEME, "https" },
        { URL_PART_HOSTNAME, "demo.invalid" },
        { URL_PART_PORT, "8040" },
    };

    for (UINT i = 0; i < ARRAYSIZE(cases); ++i)
    {
        CHAR output[64] = {0};
        DWORD required = lstrlenA(cases[i].expected) + 1;
        DWORD size = required - 1;
        output[required - 1] = '!';
        HRESULT result = UrlGetPartA(url, output, &size, cases[i].part, 0);
        ok_hex(result, E_POINTER);
        ok_long(size, required);
        ok(output[required - 1] == '!', "case %u: short call touched the guard\n", i);

        size = required;
        output[required] = '!';
        result = UrlGetPartA(url, output, &size, cases[i].part, 0);
        ok_hex(result, S_OK);
        ok_long(size, required - 1);
        ok(!memcmp(output, cases[i].expected, required * sizeof(output[0])),
           "case %u: exact-size output differs\n", i);
        ok(output[required] == '!', "case %u: exact call touched the guard\n", i);
    }
}
