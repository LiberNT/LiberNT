/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for stdlib absolute-value functions
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdlib.h>

static void CheckAbs(int Input, int Expected)
{
    int Result;

    errno = 7;
    Result = abs(Input);
    ok(Result == Expected, "abs(%d) returned %d, expected %d\n", Input, Result, Expected);
    ok(errno == 7, "abs(%d) errno=%d, expected 7\n", Input, errno);
}

static void CheckLabs(long Input, long Expected)
{
    long Result;

    errno = 7;
    Result = labs(Input);
    ok(Result == Expected, "labs(%ld) returned %ld, expected %ld\n", Input, Result, Expected);
    ok(errno == 7, "labs(%ld) errno=%d, expected 7\n", Input, errno);
}

static void CheckLlabs(long long Input, long long Expected)
{
    long long Result;

    errno = 7;
    Result = llabs(Input);
    ok(Result == Expected, "llabs(%lld) returned %lld, expected %lld\n", Input, Result, Expected);
    ok(errno == 7, "llabs(%lld) errno=%d, expected 7\n", Input, errno);
}

static void CheckImaxabs(intmax_t Input, intmax_t Expected)
{
    intmax_t Result;

    errno = 7;
    Result = imaxabs(Input);
    ok(Result == Expected, "imaxabs(%lld) returned %lld, expected %lld\n",
       (long long)Input, (long long)Result, (long long)Expected);
    ok(errno == 7, "imaxabs(%lld) errno=%d, expected 7\n", (long long)Input, errno);
}

START_TEST(stdlib_abs)
{
    CheckAbs(0, 0);
    CheckAbs(42, 42);
    CheckAbs(-42, 42);
    CheckAbs(INT_MAX, INT_MAX);
    CheckAbs(INT_MIN + 1, INT_MAX);
    CheckAbs(INT_MIN, INT_MIN);

    CheckLabs(-42L, 42L);
    CheckLabs(LONG_MAX, LONG_MAX);
    CheckLabs(LONG_MIN, LONG_MIN);

    CheckLlabs(-42LL, 42LL);
    CheckLlabs(LLONG_MAX, LLONG_MAX);
    CheckLlabs(LLONG_MIN, LLONG_MIN);

    CheckImaxabs(-42, 42);
    CheckImaxabs(INTMAX_MAX, INTMAX_MAX);
    CheckImaxabs(INTMAX_MIN, INTMAX_MIN);
}
