/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate legacy math edge behavior
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <math.h>
#include <string.h>
#include <stdio.h>

static double Bits64(unsigned long long Bits)
{
    double Value;
    memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

static float Bits32(unsigned int Bits)
{
    float Value;
    memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

static unsigned long long DoubleBits(double Value)
{
    unsigned long long Bits;
    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

static unsigned int FloatBits(float Value)
{
    unsigned int Bits;
    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

static void CheckDoubleResult(const char *Name, double Result, unsigned long long ExpectedBits,
                              int ExpectedError, unsigned int ExpectedFp)
{
    /* capture errno and the fp status before any test or stdio routine:
       both can clobber the floating-point status word */
    int Error = errno;
    unsigned int Fp = _statusfp();
    ok(DoubleBits(Result) == ExpectedBits, "%s bits %llx expected %llx\n", Name, DoubleBits(Result), ExpectedBits);
    ok(Error == ExpectedError, "%s errno %d expected %d\n", Name, Error, ExpectedError);
    ok(Fp == ExpectedFp, "%s fp %x expected %x\n", Name, Fp, ExpectedFp);
}

static void CheckFloatResult(const char *Name, float Result, unsigned int ExpectedBits,
                             int ExpectedError, unsigned int ExpectedFp)
{
    int Error = errno;
    unsigned int Fp = _statusfp();
    ok(FloatBits(Result) == ExpectedBits, "%s bits %x expected %x\n", Name, FloatBits(Result), ExpectedBits);
    ok(Error == ExpectedError, "%s errno %d expected %d\n", Name, Error, ExpectedError);
    ok(Fp == ExpectedFp, "%s fp %x expected %x\n", Name, Fp, ExpectedFp);
}

#define CHECK_D(name, expr, bits, error, fp) \
    do { errno = 7; _clearfp(); CheckDoubleResult(name, (expr), bits##ULL, error, fp); } while (0)
#define CHECK_F(name, expr, bits, error, fp) \
    do { errno = 7; _clearfp(); CheckFloatResult(name, (expr), bits##U, error, fp); } while (0)

START_TEST(math_edge2)
{
    double Inf = Bits64(0x7ff0000000000000ULL);
    double NegInf = Bits64(0xfff0000000000000ULL);
    (void)NegInf;
    double Nan = Bits64(0x7ff8000000000001ULL);
    float FloatInf = Bits32(0x7f800000U);
    float FloatNan = Bits32(0x7fc00001U);
    CHECK_D("hyp34", _hypot(3.0,4.0), 0x4014000000000000, 7, 0x0);
    CHECK_D("hypm34", _hypot(-3.0,4.0), 0x4014000000000000, 7, 0x0);
    CHECK_D("hypzero", _hypot(0.0,-0.0), 0x0, 7, 0x0);
    CHECK_D("hypinf", _hypot(Inf,1.0), 0x7ff0000000000000, 7, 0x0);
    CHECK_D("hyp1inf", _hypot(1.0,Inf), 0x7ff0000000000000, 7, 0x0);
    CHECK_D("hypinfnan", _hypot(Inf,Nan), 0x7ff0000000000000, 7, 0x0);
    CHECK_D("hypnan", _hypot(Nan,1.0), 0x7ff8000000000001, 7, 0x0);
    CHECK_D("hypmax", _hypot(DBL_MAX,DBL_MAX), 0x7ff0000000000000, 34, 0x5);
    CHECK_D("hypsub", _hypot(Bits64(1ULL),Bits64(1ULL)), 0x1, 7, 0x80003);
    #if defined(_M_IX86)
    CHECK_D("hyptiny", _hypot(1e-300,1e-300), 0x1ae4e8d12762226, 7, 0x1);
    #else
    CHECK_D("hyptiny", _hypot(1e-300,1e-300), 0x1ae4e8d12762225, 7, 0x1);
    #endif
    CHECK_F("hypf34", _hypotf(3.0f,4.0f), 0x40a00000, 7, 0x0);
    CHECK_F("hypfzero", _hypotf(0.0f,-0.0f), 0x0, 7, 0x0);
    CHECK_F("hypfinf", _hypotf(FloatInf,1.0f), 0x7f800000, 7, 0x0);
    CHECK_F("hypfinfnan", _hypotf(FloatInf,FloatNan), 0x7f800000, 7, 0x0);
    CHECK_F("hypfnan", _hypotf(FloatNan,1.0f), 0x7fc00001, 7, 0x0);
    #if defined(_M_IX86)
    CHECK_F("hypfmax", _hypotf(FLT_MAX,FLT_MAX), 0x7f800000, 7, 0x5);
    #else
    CHECK_F("hypfmax", _hypotf(FLT_MAX,FLT_MAX), 0x7f800000, 34, 0x5);
    #endif
    CHECK_F("hypfsub", _hypotf(Bits32(1U),Bits32(1U)), 0x1, 7, 0x80003);
    CHECK_F("hypftiny", _hypotf(1e-38f,1e-38f), 0x99fe85, 7, 0x80001);
}
