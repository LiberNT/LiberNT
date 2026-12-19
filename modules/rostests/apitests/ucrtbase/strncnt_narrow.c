/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate narrow bounded string length measurement
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>

static void RunCase(const char *String, size_t Count, size_t Expected, const char *Name)
{
    size_t Result;
    int Error;

    errno = 7;
    Result = __strncnt(String, Count);
    Error = errno;
    ok(Result == Expected, "%s result %Iu expected %Iu\n", Name, Result, Expected);
    ok(Error == 7, "%s errno %d expected 7\n", Name, Error);
}

START_TEST(strncnt_narrow)
{
    RunCase("", 0, 0, "empty-zero");
    RunCase("", 1, 0, "empty-one");
    RunCase("", (size_t)-1, 0, "empty-maximum");
    RunCase("a", 0, 0, "one-zero");
    RunCase("a", 1, 1, "one-exact");
    RunCase("a", 2, 1, "one-over");
    RunCase("abcdef", 3, 3, "six-capped");
    RunCase("abcdef", 6, 6, "six-exact");
    RunCase("abcdef", 7, 6, "six-including-nul");
    RunCase("abcdef", (size_t)-1, 6, "six-maximum");
    RunCase("abc\0def", 2, 2, "embedded-before-nul");
    RunCase("abc\0def", 3, 3, "embedded-at-nul");
    RunCase("abc\0def", 7, 3, "embedded-after-nul");
}
