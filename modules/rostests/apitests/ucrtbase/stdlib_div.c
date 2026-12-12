/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for stdlib integer division functions
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdlib.h>

static void CheckDiv(const char *Label, int Input, int Divisor, int ExpectedQuotient, int ExpectedRemainder)
{
    div_t Result;

    errno = 7;
    Result = div(Input, Divisor);
    ok(Result.quot == ExpectedQuotient, "%s quotient=%d, expected %d\n",
       Label, Result.quot, ExpectedQuotient);
    ok(Result.rem == ExpectedRemainder, "%s remainder=%d, expected %d\n",
       Label, Result.rem, ExpectedRemainder);
    ok(errno == 7, "%s errno=%d, expected 7\n", Label, errno);
}

static void CheckLdiv(const char *Label, long Input, long Divisor, long ExpectedQuotient, long ExpectedRemainder)
{
    ldiv_t Result;

    errno = 7;
    Result = ldiv(Input, Divisor);
    ok(Result.quot == ExpectedQuotient, "%s quotient=%ld, expected %ld\n",
       Label, Result.quot, ExpectedQuotient);
    ok(Result.rem == ExpectedRemainder, "%s remainder=%ld, expected %ld\n",
       Label, Result.rem, ExpectedRemainder);
    ok(errno == 7, "%s errno=%d, expected 7\n", Label, errno);
}

static void CheckLldiv(const char *Label, long long Input, long long Divisor, long long ExpectedQuotient, long long ExpectedRemainder)
{
    lldiv_t Result;

    errno = 7;
    Result = lldiv(Input, Divisor);
    ok(Result.quot == ExpectedQuotient, "%s quotient=%lld, expected %lld\n",
       Label, Result.quot, ExpectedQuotient);
    ok(Result.rem == ExpectedRemainder, "%s remainder=%lld, expected %lld\n",
       Label, Result.rem, ExpectedRemainder);
    ok(errno == 7, "%s errno=%d, expected 7\n", Label, errno);
}

static void CheckImaxdiv(const char *Label, intmax_t Input, intmax_t Divisor, intmax_t ExpectedQuotient, intmax_t ExpectedRemainder)
{
    imaxdiv_t Result;

    errno = 7;
    Result = imaxdiv(Input, Divisor);
    ok(Result.quot == ExpectedQuotient, "%s quotient=%lld, expected %lld\n",
       Label, (long long)Result.quot, (long long)ExpectedQuotient);
    ok(Result.rem == ExpectedRemainder, "%s remainder=%lld, expected %lld\n",
       Label, (long long)Result.rem, (long long)ExpectedRemainder);
    ok(errno == 7, "%s errno=%d, expected 7\n", Label, errno);
}

START_TEST(stdlib_div)
{
    CheckDiv("div-pos", 43, 5, 8, 3);
    CheckDiv("div-negnum", -43, 5, -8, -3);
    CheckDiv("div-negden", 43, -5, -8, 3);
    CheckDiv("div-negboth", -43, -5, 8, -3);
    CheckDiv("div-zero", 0, 5, 0, 0);

    CheckLdiv("ldiv-pos", 43L, 5L, 8L, 3L);
    CheckLdiv("ldiv-negnum", -43L, 5L, -8L, -3L);
    CheckLdiv("ldiv-minone", LONG_MIN, 1L, LONG_MIN, 0L);

    CheckLldiv("lldiv-pos", 43LL, 5LL, 8LL, 3LL);
    CheckLldiv("lldiv-negnum", -43LL, 5LL, -8LL, -3LL);
    CheckLldiv("lldiv-minone", LLONG_MIN, 1LL, LLONG_MIN, 0LL);

    CheckImaxdiv("imaxdiv-pos", 43, 5, 8, 3);
    CheckImaxdiv("imaxdiv-negnum", -43, 5, -8, -3);
    CheckImaxdiv("imaxdiv-minone", INTMAX_MIN, 1, INTMAX_MIN, 0);
}
