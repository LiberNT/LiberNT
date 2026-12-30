/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check UrlUnescapeW behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(UrlUnescapeW)
{
    static const WCHAR escaped[] = L"/emoji/%F0%9F%8D%B7";
    static const WCHAR expected[] = L"/emoji/\xd83c\xdf77";
    WCHAR input[ARRAYSIZE(escaped)];
    WCHAR output[ARRAYSIZE(expected) + 1] = {0};
    const DWORD required = ARRAYSIZE(expected);
    DWORD size = required - 1;

    memcpy(input, escaped, sizeof(input));
    output[required - 1] = L'!';
    HRESULT result = UrlUnescapeW(input, output, &size, URL_UNESCAPE_AS_UTF8);
    ok_hex(result, E_POINTER);
    ok_long(size, required);
    ok(output[required - 1] == L'!', "short call touched the guard\n");

    size = required;
    output[required] = L'!';
    result = UrlUnescapeW(input, output, &size, URL_UNESCAPE_AS_UTF8);
    ok_hex(result, S_OK);
    ok_long(size, required - 1);
    ok(!memcmp(output, expected, sizeof(expected)), "exact-size output differs\n");
    ok(output[required] == L'!', "exact call touched the guard\n");
    ok(!memcmp(input, escaped, sizeof(input)), "out-of-place call changed the input\n");
}
