/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test finite and NaN floating-point predicates
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <string.h>

static double Bits(unsigned long long Value)
{
    double Result;
    memcpy(&Result, &Value, sizeof(Result));
    return Result;
}

static void CheckPredicate(const char *Label, unsigned long long Value,
                           int ExpectedFinite, int ExpectedNan)
{
    double Input = Bits(Value);
    int Finite;
    int Nan;
    int Error;

    errno = 7;
    Finite = _finite(Input);
    Nan = _isnan(Input);
    Error = errno;
    ok(Finite == ExpectedFinite, "%s finite %d expected %d\n", Label, Finite, ExpectedFinite);
    ok(Nan == ExpectedNan, "%s isnan %d expected %d\n", Label, Nan, ExpectedNan);
    ok(Error == 7, "%s errno %d\n", Label, Error);
}

START_TEST(fpclass_finite)
{
    CheckPredicate("pzero", 0x0000000000000000ull, 1, 0);
    CheckPredicate("nzero", 0x8000000000000000ull, 1, 0);
    CheckPredicate("pdenorm-min", 0x0000000000000001ull, 1, 0);
    CheckPredicate("ndenorm-min", 0x8000000000000001ull, 1, 0);
    CheckPredicate("pdenorm-max", 0x000fffffffffffffull, 1, 0);
    CheckPredicate("ndenorm-max", 0x800fffffffffffffull, 1, 0);
    CheckPredicate("pnormal-min", 0x0010000000000000ull, 1, 0);
    CheckPredicate("nnormal-min", 0x8010000000000000ull, 1, 0);
    CheckPredicate("pone", 0x3ff0000000000000ull, 1, 0);
    CheckPredicate("none", 0xbff0000000000000ull, 1, 0);
    CheckPredicate("pnormal-max", 0x7fefffffffffffffull, 1, 0);
    CheckPredicate("nnormal-max", 0xffefffffffffffffull, 1, 0);
    CheckPredicate("pinf", 0x7ff0000000000000ull, 0, 0);
    CheckPredicate("ninf", 0xfff0000000000000ull, 0, 0);
    CheckPredicate("snan", 0x7ff0000000000001ull, 0, 1);
    CheckPredicate("snan-payload", 0x7ff7ffffffffffffull, 0, 1);
    CheckPredicate("qnan", 0x7ff8000000000000ull, 0, 1);
    CheckPredicate("nqnan", 0xfff8000000000000ull, 0, 1);
    CheckPredicate("qnan-payload", 0x7fffffffffffffffull, 0, 1);
}
