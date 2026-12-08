/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate wide bounded string length measurement
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#define _UNICODE
#include <tchar.h>

static void RunCase(const wchar_t *String, size_t Count, size_t Expected, const char *Name)
{
    size_t Result;
    int Error;

    errno = 7;
    Result = __wcsncnt(String, Count);
    Error = errno;
    ok(Result == Expected, "%s result %Iu expected %Iu\n", Name, Result, Expected);
    ok(Error == 7, "%s errno %d expected 7\n", Name, Error);
}

START_TEST(strncnt_wide)
{
    RunCase(L"", 0, 0, "wide-empty-zero");
    RunCase(L"", 1, 0, "wide-empty-one");
    RunCase(L"", (size_t)-1, 0, "wide-empty-maximum");
    RunCase(L"a", 0, 0, "wide-one-zero");
    RunCase(L"a", 1, 1, "wide-one-exact");
    RunCase(L"a", 2, 1, "wide-one-over");
    RunCase(L"abcdef", 3, 3, "wide-six-capped");
    RunCase(L"abcdef", 6, 6, "wide-six-exact");
    RunCase(L"abcdef", 7, 6, "wide-six-including-nul");
    RunCase(L"abcdef", (size_t)-1, 6, "wide-six-maximum");
    RunCase(L"abc\0def", 2, 2, "wide-embedded-before-nul");
    RunCase(L"abc\0def", 3, 3, "wide-embedded-at-nul");
    RunCase(L"abc\0def", 7, 3, "wide-embedded-after-nul");
    RunCase(L"\x00e4\x03b1\x4e2d", 2, 2, "wide-unicode-capped");
    RunCase(L"\x00e4\x03b1\x4e2d", 4, 3, "wide-unicode-over");
}
