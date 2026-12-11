/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     System branding formatter tests
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <stdio.h>
#include <wchar.h>

typedef WCHAR *(WINAPI *branding_format)(const WCHAR *);

static void check_format(branding_format format, const WCHAR *input, const WCHAR *expected)
{
    WCHAR *result = format(input);

    ok(result && !wcscmp(result, expected), "Format %s returned %s, expected %s.\n",
       wine_dbgstr_w(input), wine_dbgstr_w(result), wine_dbgstr_w(expected));
    if (result)
        ok(!GlobalFree(result), "Could not release the branding result.\n");
}

static WCHAR *get_expansion(branding_format format, const WCHAR *token)
{
    WCHAR *result = format(token);

    ok(result && wcscmp(result, token), "Token %s returned %s.\n",
       wine_dbgstr_w(token), wine_dbgstr_w(result));
    return result;
}

static void test_tokens(branding_format format)
{
    static const WCHAR *const literals[] =
    {
        L"", L"plain text \x03bb", L"%windows_long%", L"%Windows_Long%",
        L"<%Unknown%>|%%|100%", L"%WINDOWS_LONG"
    };
    WCHAR *long_name, *short_name, *product, *generic;
    WCHAR expected[1024];
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(literals); ++i)
        check_format(format, literals[i], literals[i]);

    long_name = get_expansion(format, L"%WINDOWS_LONG%");
    short_name = get_expansion(format, L"%WINDOWS_SHORT%");
    product = get_expansion(format, L"%WINDOWS_PRODUCT%");
    generic = get_expansion(format, L"%WINDOWS_GENERIC%");
    if (long_name && short_name && wcslen(long_name) + wcslen(short_name) < ARRAYSIZE(expected) - 16)
    {
        _snwprintf(expected, ARRAYSIZE(expected), L"%ls / %ls", long_name, short_name);
        check_format(format, L"%WINDOWS_LONG% / %WINDOWS_SHORT%", expected);
        _snwprintf(expected, ARRAYSIZE(expected), L"%%%ls%%", long_name);
        check_format(format, L"%%WINDOWS_LONG%%", expected);
        _snwprintf(expected, ARRAYSIZE(expected), L"%%Unknown%ls", long_name);
        check_format(format, L"%Unknown%WINDOWS_LONG%", expected);
        _snwprintf(expected, ARRAYSIZE(expected), L"to%lsend", short_name);
        check_format(format, L"to%WINDOWS_SHORT%end", expected);
    }
    if (long_name)
        ok(!GlobalFree(long_name), "Could not release the long product name.\n");
    if (short_name)
        ok(!GlobalFree(short_name), "Could not release the short product name.\n");
    if (product)
        ok(!GlobalFree(product), "Could not release the edition product name.\n");
    if (generic)
        ok(!GlobalFree(generic), "Could not release the generic product name.\n");
}

START_TEST(format)
{
    HMODULE module;
    branding_format format;

    module = LoadLibraryExW(L"winbrand.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    ok(module != NULL, "Loading winbrand.dll failed, error %lu.\n", GetLastError());
    if (!module)
        return;

    format = (void *)GetProcAddress(module, "BrandingFormatString");
    ok(format != NULL, "BrandingFormatString is unavailable, error %lu.\n", GetLastError());
    if (format)
        test_tokens(format);
    FreeLibrary(module);
}
