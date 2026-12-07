/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the scheme CoInternetParseUrl reports for drive paths
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <urlmon.h>

static void CheckSchema(PCWSTR Url, PCWSTR Expected)
{
    WCHAR Out[64];
    DWORD Length = 0xdead;
    HRESULT hr;

    wcscpy(Out, L"(unchanged)");
    hr = CoInternetParseUrl(Url, PARSE_SCHEMA, 0, Out, RTL_NUMBER_OF(Out), &Length, 0);
    ok(hr == S_OK, "%ls: hr %08lx\n", Url, hr);
    ok(Length == wcslen(Expected), "%ls: length %lu\n", Url, Length);
    ok(!wcscmp(Out, Expected), "%ls: scheme %ls, expected %ls\n", Url, Out, Expected);
}

START_TEST(SchemaParse)
{
    CheckSchema(L"c:/uers/tom/file.txt", L"");
    CheckSchema(L"c:\\uers\\tom\\file.txt", L"");
    CheckSchema(L"file://c/uers/tom/file.txt", L"file");
    CheckSchema(L"ab:/x", L"ab");
    CheckSchema(L"http://x/", L"http");
}
