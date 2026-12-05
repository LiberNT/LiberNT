/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check UrlUnescapeA behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(UrlUnescapeA)
{
    static const CHAR escaped[] = "/docs/one%20file%2520.txt";
    static const CHAR expected[] = "/docs/one file%20.txt";
    CHAR input[ARRAYSIZE(escaped)];
    CHAR output[ARRAYSIZE(expected) + 1] = {0};
    const DWORD required = ARRAYSIZE(expected);
    DWORD size = required - 1;

    memcpy(input, escaped, sizeof(input));
    output[required - 1] = '!';
    HRESULT result = UrlUnescapeA(input, output, &size, 0);
    ok_hex(result, E_POINTER);
    ok_long(size, required);
    ok(output[required - 1] == '!', "short call touched the guard\n");

    size = required;
    output[required] = '!';
    result = UrlUnescapeA(input, output, &size, 0);
    ok_hex(result, S_OK);
    ok_long(size, required - 1);
    ok(!memcmp(output, expected, sizeof(expected)), "exact-size output differs\n");
    ok(output[required] == '!', "exact call touched the guard\n");
    ok(!memcmp(input, escaped, sizeof(input)), "out-of-place call changed the input\n");
}
