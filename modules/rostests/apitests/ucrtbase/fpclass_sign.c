/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test exact floating-point sign manipulation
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

static unsigned long long Unbits(double Value)
{
    unsigned long long Result;
    memcpy(&Result, &Value, sizeof(Result));
    return Result;
}

static void CheckChangeSign(const char *Label, unsigned long long Value)
{
    double Input = Bits(Value);
    unsigned long long Result;
    int Error;

    errno = 7;
    Result = Unbits(_chgsign(Input));
    Error = errno;
    ok(Result == (Value ^ 0x8000000000000000ull), "%s bits %llx expected %llx\n",
       Label, Result, Value ^ 0x8000000000000000ull);
    ok(Error == 7, "%s errno %d\n", Label, Error);
}

static void CheckCopySign(const char *Label, unsigned long long Magnitude,
                          unsigned long long Sign)
{
    double Input = Bits(Magnitude);
    double SignInput = Bits(Sign);
    unsigned long long Expected = (Magnitude & 0x7fffffffffffffffull) | (Sign & 0x8000000000000000ull);
    unsigned long long Result;
    int Error;

    errno = 7;
    Result = Unbits(_copysign(Input, SignInput));
    Error = errno;
    ok(Result == Expected, "%s bits %llx expected %llx\n", Label, Result, Expected);
    ok(Error == 7, "%s errno %d\n", Label, Error);
}

START_TEST(fpclass_sign)
{
    CheckChangeSign("chg-pzero", 0x0000000000000000ull);
    CheckChangeSign("chg-nzero", 0x8000000000000000ull);
    CheckChangeSign("chg-pdenorm", 0x0000000000000001ull);
    CheckChangeSign("chg-ndenorm", 0x8000000000000001ull);
    CheckChangeSign("chg-pone", 0x3ff0000000000000ull);
    CheckChangeSign("chg-none", 0xbff0000000000000ull);
    CheckChangeSign("chg-pinf", 0x7ff0000000000000ull);
    CheckChangeSign("chg-ninf", 0xfff0000000000000ull);
    CheckChangeSign("chg-snan", 0x7ff0000000000001ull);
    CheckChangeSign("chg-qnan", 0x7ff8000000000000ull);
    CheckChangeSign("chg-nqnan", 0xfff8000000000000ull);

    CheckCopySign("cpy-pos-pos", 0x3ff0000000000000ull, 0x0000000000000000ull);
    CheckCopySign("cpy-pos-neg", 0x3ff0000000000000ull, 0x8000000000000000ull);
    CheckCopySign("cpy-neg-pos", 0xbff0000000000000ull, 0x3ff0000000000000ull);
    CheckCopySign("cpy-neg-neg", 0xbff0000000000000ull, 0xfff0000000000000ull);
    CheckCopySign("cpy-inf-nzero", 0x7ff0000000000000ull, 0x8000000000000000ull);
    CheckCopySign("cpy-qnan-neg", 0x7ff8000000000000ull, 0xbff0000000000000ull);
    CheckCopySign("cpy-nqnan-pos", 0xfff8000000000000ull, 0x3ff0000000000000ull);
    CheckCopySign("cpy-denorm-ninf", 0x0000000000000001ull, 0xfff0000000000000ull);
}
