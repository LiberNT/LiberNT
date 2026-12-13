/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check UrlEscapeA behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(UrlEscapeA)
{
    static const struct
    {
        const CHAR *input;
        const CHAR *expected;
        DWORD flags;
    } cases[] =
    {
        { "https://demo.invalid/a b#c d", "https://demo.invalid/a%20b#c d",
          URL_ESCAPE_SPACES_ONLY | URL_DONT_ESCAPE_EXTRA_INFO },
        { "https://demo.invalid/a b#c d", "https://demo.invalid/a%20b#c%20d", URL_ESCAPE_SPACES_ONLY },
        { "mailto:a b?c d", "mailto:a%20b?c d",
          URL_ESCAPE_SPACES_ONLY | URL_DONT_ESCAPE_EXTRA_INFO },
        { "file://localhost/a b#c d", "file://localhost/a%20b#c d",
          URL_ESCAPE_SPACES_ONLY | URL_DONT_ESCAPE_EXTRA_INFO },
        { "http://host/a\\b c", "http://host/a\\b%20c",
          URL_ESCAPE_SPACES_ONLY },
    };

    for (UINT i = 0; i < ARRAYSIZE(cases); ++i)
    {
        CHAR output[64] = {0};
        DWORD required = lstrlenA(cases[i].expected) + 1;
        DWORD size = required - 1;
        output[required - 1] = '!';
        HRESULT result = UrlEscapeA(cases[i].input, output, &size, cases[i].flags);
        ok_hex(result, E_POINTER);
        ok_long(size, required);
        ok(output[required - 1] == '!', "case %u: short call touched the guard\n", i);

        size = required;
        output[required] = '!';
        result = UrlEscapeA(cases[i].input, output, &size, cases[i].flags);
        ok_hex(result, S_OK);
        ok_long(size, required - 1);
        ok(!memcmp(output, cases[i].expected, required * sizeof(output[0])),
           "case %u: exact-size output differs\n", i);
        ok(output[required] == '!', "case %u: exact call touched the guard\n", i);
    }

    static const DWORD uri_flags[] =
    {
        URL_ESCAPE_ASCII_URI_COMPONENT,
        URL_ESCAPE_ASCII_URI_COMPONENT | URL_ESCAPE_SEGMENT_ONLY,
    };

    for (UINT i = 0; i < ARRAYSIZE(uri_flags); ++i)
    {
        CHAR output[64] = {'!'};
        DWORD size = ARRAYSIZE(output);
        HRESULT result = UrlEscapeA("relative/a!%", output, &size, uri_flags[i]);

        ok_hex(result, E_NOTIMPL);
        ok_long(size, ARRAYSIZE(output));
        ok(output[0] == '!', "flags %#lx: failed call touched the output\n", uri_flags[i]);
    }
}
