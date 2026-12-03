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
        { L"\u00e9/\U0001f642", L"%C3%A9/%F0%9F%99%82", URL_ESCAPE_AS_UTF8 },
        { L"https://demo.invalid/a\u00e9 b?text=\u00e9 x", L"https://demo.invalid/a%C3%A9%20b?text=\u00e9 x",
          URL_ESCAPE_AS_UTF8 },
    };

    for (UINT i = 0; i < ARRAYSIZE(cases); ++i)
    {
        WCHAR output[64] = {0};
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
