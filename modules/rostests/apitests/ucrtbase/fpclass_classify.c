/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test exact floating-point classification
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

static void CheckClass(const char *Label, unsigned long long Value, int Expected)
{
    double Input = Bits(Value);
    int Result;
    int Error;

    errno = 7;
    Result = _fpclass(Input);
    Error = errno;
    ok(Result == Expected, "%s class %x expected %x\n", Label, Result, Expected);
    ok(Error == 7, "%s errno %d\n", Label, Error);
}

START_TEST(fpclass_classify)
{
    CheckClass("pzero", 0x0000000000000000ull, _FPCLASS_PZ);
    CheckClass("nzero", 0x8000000000000000ull, _FPCLASS_NZ);
    CheckClass("pdenorm-min", 0x0000000000000001ull, _FPCLASS_PD);
    CheckClass("ndenorm-min", 0x8000000000000001ull, _FPCLASS_ND);
    CheckClass("pdenorm-max", 0x000fffffffffffffull, _FPCLASS_PD);
    CheckClass("ndenorm-max", 0x800fffffffffffffull, _FPCLASS_ND);
    CheckClass("pnormal-min", 0x0010000000000000ull, _FPCLASS_PN);
    CheckClass("nnormal-min", 0x8010000000000000ull, _FPCLASS_NN);
    CheckClass("pone", 0x3ff0000000000000ull, _FPCLASS_PN);
    CheckClass("none", 0xbff0000000000000ull, _FPCLASS_NN);
    CheckClass("pnormal-max", 0x7fefffffffffffffull, _FPCLASS_PN);
    CheckClass("nnormal-max", 0xffefffffffffffffull, _FPCLASS_NN);
    CheckClass("pinf", 0x7ff0000000000000ull, _FPCLASS_PINF);
    CheckClass("ninf", 0xfff0000000000000ull, _FPCLASS_NINF);
    CheckClass("snan", 0x7ff0000000000001ull, _FPCLASS_SNAN);
    CheckClass("snan-payload", 0x7ff7ffffffffffffull, _FPCLASS_SNAN);
    CheckClass("qnan", 0x7ff8000000000000ull, _FPCLASS_QNAN);
    CheckClass("nqnan", 0xfff8000000000000ull, _FPCLASS_QNAN);
    CheckClass("qnan-payload", 0x7fffffffffffffffull, _FPCLASS_QNAN);
}
