/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check UrlEscapeW behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(UrlEscapeW)
{
    static const struct
    {
        const WCHAR *input;
        const WCHAR *expected;
        DWORD flags;
    } cases[] =
    {
        { L"folder/one file.txt", L"folder%2Fone%20file.txt", URL_ESCAPE_SEGMENT_ONLY },
        { L"items/a b?label=x y", L"items/a%20b?label=x y", URL_ESCAPE_SPACES_ONLY | URL_DONT_ESCAPE_EXTRA_INFO },
        { L"https://demo.invalid/a b#c d", L"https://demo.invalid/a%20b#c d",
          URL_ESCAPE_SPACES_ONLY | URL_DONT_ESCAPE_EXTRA_INFO },
        { L"https://demo.invalid/a b#c d", L"https://demo.invalid/a%20b#c%20d", URL_ESCAPE_SPACES_ONLY },
        { L"mailto:a b?c d", L"mailto:a%20b?c d",
          URL_ESCAPE_SPACES_ONLY | URL_DONT_ESCAPE_EXTRA_INFO },
        { L"file://localhost/a b#c d", L"file://localhost/a%20b#c d",
          URL_ESCAPE_SPACES_ONLY | URL_DONT_ESCAPE_EXTRA_INFO },
        { L"http://host/a\\b c", L"http://host/a\\b%20c",
          URL_ESCAPE_SPACES_ONLY },
        { L"\u00e9/\U0001f642", L"%C3%A9/%F0%9F%99%82", URL_ESCAPE_AS_UTF8 },
        { L"https://demo.invalid/a\u00e9 b?text=\u00e9 x", L"https://demo.invalid/a%C3%A9%20b?text=\u00e9 x",
          URL_ESCAPE_AS_UTF8 },
        { L"Az09-._~ !#%&/:?[]", L"Az09-._~%20%21%23%25%26%2F%3A%3F%5B%5D",
          URL_ESCAPE_ASCII_URI_COMPONENT | URL_ESCAPE_SEGMENT_ONLY },
        { L"\u00e9/%", L"%E9/%25", URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"Az09-._~ !$&'()*+,;=:@%[]", L"Az09-._~%20%21%24%26%27%28%29%2A%2B%2C%3B%3D%3A%40%25%5B%5D",
          URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"a/b\\c%20d", L"a/b%5Cc%2520d", URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"https://example.invalid/a!$%/?x=1 !#f !", L"https://example.invalid/a%21%24%25/?x=1 !#f !",
          URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"\u00e9/\U0001f642", L"%C3%A9/%F0%9F%99%82",
          URL_ESCAPE_ASCII_URI_COMPONENT | URL_ESCAPE_AS_UTF8 },
        { L"http://h%25!@host%20.example/a!", L"http://h%25!@host%20.example/a%21",
          URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"http://[::1]:8080/a!%", L"http://[::1]:8080/a%21%25", URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"http:user!@host/path", L"http:user%21%40host%2Fpath", URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"http://h/a#frag/f?query=!#last", L"http://h/a?query=!#last#frag/f", URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"file://localhost/a#frag/f?query=!", L"file:///a%23frag/f?query=!", URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"weird+v1://u!%:p@h:9/a%20b", L"weird+v1://u!%:p@h:9/a%2520b", URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"x:/a:b", L"x%3A/a%3Ab", URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"//host!:port/a!", L"//host!:port/a%21", URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"//host!", L"//host!/", URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"http://a", L"http://a/", URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"http://a#f?q", L"http://a/?q#f", URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"ftp://a?x", L"ftp://a/?x", URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"file://server#frag?q", L"file://server#frag/?q", URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"file://localhost?x", L"file:///?x", URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"file://localhost.invalid/a!", L"file://localhost.invalid/a%21", URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"mailto://test!?x#f", L"mailto:%2F%2Ftest%21%3Fx%23f", URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"about://example/q!", L"about:%2F%2Fexample%2Fq%21", URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"javascript://a!?x#f", L"javascript:%2F%2Fa%21%3Fx%23f", URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"\\a\\b", L"/a%5Cb", URL_ESCAPE_ASCII_URI_COMPONENT },
        { L"ftp:\\a!", L"ftp:/a%21", URL_ESCAPE_ASCII_URI_COMPONENT },
    };

    for (UINT i = 0; i < ARRAYSIZE(cases); ++i)
    {
        WCHAR output[128] = {0};
        DWORD required = lstrlenW(cases[i].expected) + 1;
        DWORD size = required - 1;
        output[required - 1] = L'!';
        HRESULT result = UrlEscapeW(cases[i].input, output, &size, cases[i].flags);
        ok_hex(result, E_POINTER);
        ok_long(size, required);
        ok(output[required - 1] == L'!', "case %u: short call touched the guard\n", i);

        size = required;
        output[required] = L'!';
        result = UrlEscapeW(cases[i].input, output, &size, cases[i].flags);
        ok_hex(result, S_OK);
        ok_long(size, required - 1);
        ok(!memcmp(output, cases[i].expected, required * sizeof(output[0])),
           "case %u: exact-size output differs\n", i);
        ok(output[required] == L'!', "case %u: exact call touched the guard\n", i);
    }
}
