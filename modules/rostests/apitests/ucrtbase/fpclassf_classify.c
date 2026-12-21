/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test exact single-precision floating-point classification
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <math.h>
#include <string.h>

#ifndef _M_IX86
static float Bits(unsigned int Value)
{
    float Result;
    memcpy(&Result, &Value, sizeof(Result));
    return Result;
}
#endif

#ifndef _M_IX86
static void CheckClass(const char *Label, unsigned int Value, int Expected)
{
    float Input = Bits(Value);
    int Result;
    int Error;

    errno = 7;
    Result = _fpclassf(Input);
    Error = errno;
    ok(Result == Expected, "%s class %x expected %x\n", Label, Result, Expected);
    ok(Error == 7, "%s errno %d\n", Label, Error);
}
#endif

START_TEST(fpclassf_classify)
{
#ifdef _M_IX86
    skip("_fpclassf is not exported on i386\n");
#else
    CheckClass("pzero", 0x00000000u, _FPCLASS_PZ);
    CheckClass("nzero", 0x80000000u, _FPCLASS_NZ);
    CheckClass("pdenorm-min", 0x00000001u, _FPCLASS_PD);
    CheckClass("ndenorm-min", 0x80000001u, _FPCLASS_ND);
    CheckClass("pdenorm-max", 0x007fffffu, _FPCLASS_PD);
    CheckClass("ndenorm-max", 0x807fffffu, _FPCLASS_ND);
    CheckClass("pnormal-min", 0x00800000u, _FPCLASS_PN);
    CheckClass("nnormal-min", 0x80800000u, _FPCLASS_NN);
    CheckClass("pone", 0x3f800000u, _FPCLASS_PN);
    CheckClass("none", 0xbf800000u, _FPCLASS_NN);
    CheckClass("pnormal-max", 0x7f7fffffu, _FPCLASS_PN);
    CheckClass("nnormal-max", 0xff7fffffu, _FPCLASS_NN);
    CheckClass("pinf", 0x7f800000u, _FPCLASS_PINF);
    CheckClass("ninf", 0xff800000u, _FPCLASS_NINF);
    CheckClass("snan", 0x7f800001u, _FPCLASS_SNAN);
    CheckClass("snan-payload", 0x7fbfffffu, _FPCLASS_SNAN);
    CheckClass("qnan", 0x7fc00000u, _FPCLASS_QNAN);
    CheckClass("nqnan", 0xffc00000u, _FPCLASS_QNAN);
    CheckClass("qnan-payload", 0x7fffffffu, _FPCLASS_QNAN);
#endif
}
