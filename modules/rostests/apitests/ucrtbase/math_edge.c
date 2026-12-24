/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate legacy math edge behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fenv.h>
#include <float.h>
#include <math.h>
#include <string.h>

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
    ok(DoubleBits(Result) == ExpectedBits, "%s bits %llx expected %llx\n", Name, DoubleBits(Result), ExpectedBits);
    ok(errno == ExpectedError, "%s errno %d expected %d\n", Name, errno, ExpectedError);
    ok(_statusfp() == ExpectedFp, "%s fp %x expected %x\n", Name, _statusfp(), ExpectedFp);
}

static void CheckFloatResult(const char *Name, float Result, unsigned int ExpectedBits,
                             int ExpectedError, unsigned int ExpectedFp)
{
    ok(FloatBits(Result) == ExpectedBits, "%s bits %x expected %x\n", Name, FloatBits(Result), ExpectedBits);
    ok(errno == ExpectedError, "%s errno %d expected %d\n", Name, errno, ExpectedError);
    ok(_statusfp() == ExpectedFp, "%s fp %x expected %x\n", Name, _statusfp(), ExpectedFp);
}

#define CHECK_D(name, expr, bits, error, fp) \
    do { errno = 7; _clearfp(); CheckDoubleResult(name, (expr), bits##ULL, error, fp); } while (0)
#define CHECK_D_WITH_OVERFLOW(name, expr, bits, error, fp) \
    do { errno = 7; _clearfp(); (void)feraiseexcept(FE_OVERFLOW); \
         CheckDoubleResult(name, (expr), bits##ULL, error, fp); } while (0)
#define CHECK_F(name, expr, bits, error, fp) \
    do { errno = 7; _clearfp(); CheckFloatResult(name, (expr), bits##U, error, fp); } while (0)

/* The denormal status bit is raised by the x87-flavored Windows i386 CRT for
   operations consuming or producing subnormals. Windows amd64 does not raise
   it in these paths (measured x245: na/ldexp/scalbn rows report 0x3 or 0). */
#if defined(_M_IX86)
#define SW_DENORMAL_ARCH 0x80000
#else
#define SW_DENORMAL_ARCH 0x0
#endif


START_TEST(math_edge)
{
    double Inf = Bits64(0x7ff0000000000000ULL);
    double NegInf = Bits64(0xfff0000000000000ULL);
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
    CHECK_D("hyptiny", _hypot(1e-300,1e-300), 0x1ae4e8d12762225, 7, 0x1);
    CHECK_F("hypf34", _hypotf(3.0f,4.0f), 0x40a00000, 7, 0x0);
    CHECK_F("hypfzero", _hypotf(0.0f,-0.0f), 0x0, 7, 0x0);
    CHECK_F("hypfinf", _hypotf(FloatInf,1.0f), 0x7f800000, 7, 0x0);
    CHECK_F("hypfinfnan", _hypotf(FloatInf,FloatNan), 0x7f800000, 7, 0x0);
    CHECK_F("hypfnan", _hypotf(FloatNan,1.0f), 0x7fc00001, 7, 0x0);
    CHECK_F("hypfmax", _hypotf(FLT_MAX,FLT_MAX), 0x7f800000, 34, 0x5);
    CHECK_F("hypfsub", _hypotf(Bits32(1U),Bits32(1U)), 0x1, 7, 0x80003);
    CHECK_F("hypftiny", _hypotf(1e-38f,1e-38f), 0x99fe85, 7, 0x80001);
    CHECK_D("na1up", _nextafter(1.0,2.0), 0x3ff0000000000001, 7, 0x0);
    CHECK_D("na1down", _nextafter(1.0,0.0), 0x3fefffffffffffff, 7, 0x0);
    CHECK_D("na0up", _nextafter(0.0,1.0), 0x1, 34, 0x3 | SW_DENORMAL_ARCH);
    CHECK_D("na0down", _nextafter(0.0,-1.0), 0x8000000000000001, 34, 0x3 | SW_DENORMAL_ARCH);
    CHECK_D("nam0up", _nextafter(-0.0,1.0), 0x1, 34, 0x3 | SW_DENORMAL_ARCH);
    CHECK_D("namaxinf", _nextafter(DBL_MAX,Inf), 0x7ff0000000000000, 34, 0x5);
    CHECK_D("nainfdown", _nextafter(Inf,0.0), 0x7fefffffffffffff, 7, 0x0);
    CHECK_D("naninfup", _nextafter(NegInf,0.0), 0xffefffffffffffff, 7, 0x0);
    CHECK_D("nasubup", _nextafter(Bits64(1ULL),1.0), 0x2, 34, 0x80003);
    CHECK_D("nasubdown0", _nextafter(Bits64(1ULL),0.0), 0x0, 34, 0x80003);
    CHECK_D("nasubup2", _nextafter(Bits64(2ULL),1.0), 0x3, 34, 0x80003);
    CHECK_D("nanormsub", _nextafter(DBL_MIN,0.0), 0x000fffffffffffff, 34, 0x3 | SW_DENORMAL_ARCH);
    CHECK_D("nasubnorm", _nextafter(Bits64(0x000fffffffffffffULL),1.0), 0x0010000000000000, 7, 0x80000);
    CHECK_D("nanan", _nextafter(Nan,1.0), 0x7ff8000000000001, 7, 0x0);
    CHECK_D("na1nan", _nextafter(1.0,Nan), 0x7ff8000000000001, 7, 0x0);
#ifdef _M_X64
    CHECK_F("naf1up", _nextafterf(1.0f,2.0f), 0x3f800001, 7, 0x0);
    CHECK_F("naf1down", _nextafterf(1.0f,0.0f), 0x3f7fffff, 7, 0x0);
    CHECK_F("naf0up", _nextafterf(0.0f,1.0f), 0x1, 34, 0x3);
    CHECK_F("nafm0up", _nextafterf(-0.0f,1.0f), 0x1, 34, 0x3);
    CHECK_F("nafmaxinf", _nextafterf(FLT_MAX,FloatInf), 0x7f800000, 34, 0x5);
    CHECK_F("nafinfdown", _nextafterf(FloatInf,0.0f), 0x7f7fffff, 7, 0x0);
    CHECK_F("nafsubup", _nextafterf(Bits32(1U),1.0f), 0x2, 34, 0x80003);
    CHECK_F("nafsubdown0", _nextafterf(Bits32(1U),0.0f), 0x0, 34, 0x80003);
    CHECK_F("nafnormsub", _nextafterf(FLT_MIN,0.0f), 0x007fffff, 34, 0x3);
    CHECK_F("nafsubnorm", _nextafterf(Bits32(0x007fffffU),1.0f), 0x00800000, 7, 0x80000);
    CHECK_F("nafnan", _nextafterf(FloatNan,1.0f), 0x7fc00001, 7, 0x0);
    CHECK_F("naf1nan", _nextafterf(1.0f,FloatNan), 0x7fc00001, 7, 0x0);
#endif
    CHECK_D("logb1", _logb(1.0), 0x0, 7, 0x0);
    CHECK_D("logb2", _logb(2.0), 0x3ff0000000000000, 7, 0x0);
    CHECK_D("logb0", _logb(0.0), 0xfff0000000000000, 34, 0x8);
    CHECK_D("logbm0", _logb(-0.0), 0xfff0000000000000, 34, 0x8);
    CHECK_D("logbm8", _logb(-8.0), 0x4008000000000000, 7, 0x0);
    CHECK_D("logbinf", _logb(Inf), 0x7ff0000000000000, 7, 0x0);
    CHECK_D("logbninf", _logb(NegInf), 0xfff0000000000000, 7, 0x0);
    CHECK_D("logbnan", _logb(Nan), 0x7ff8000000000001, 7, 0x0);
    CHECK_D("logbsub", _logb(Bits64(1ULL)), 0xc090c80000000000, 7, SW_DENORMAL_ARCH);
#if !defined(_M_IX86)
    CHECK_F("logbf1", _logbf(1.0f), 0x0, 7, 0x0);
    CHECK_F("logbf0", _logbf(0.0f), 0xff800000, 34, 0x8);
    CHECK_F("logbfm0", _logbf(-0.0f), 0xff800000, 34, 0x8);
    CHECK_F("logbfm8", _logbf(-8.0f), 0x40400000, 7, 0x0);
    CHECK_F("logbfinf", _logbf(FloatInf), 0x7f800000, 7, 0x0);
    CHECK_F("logbfsub", _logbf(Bits32(1U)), 0xc3150000, 7, 0x0);
    CHECK_F("logbfnan", _logbf(FloatNan), 0x7fc00001, 33, 0x0);
#endif
    CHECK_D("scalb10", _scalb(1.0,0), 0x3ff0000000000000, 7, 0x0);
    CHECK_D("scalb11", _scalb(1.0,1), 0x4000000000000000, 7, 0x0);
    CHECK_D("scalb1m1", _scalb(1.0,-1), 0x3fe0000000000000, 7, 0x0);
    CHECK_D("scalb110", _scalb(1.0,10), 0x4090000000000000, 7, 0x0);
    CHECK_D("scalb11023", _scalb(1.0,1023), 0x7fe0000000000000, 7, 0x0);
    CHECK_D("scalb11024", _scalb(1.0,1024), 0x7ff0000000000000, 34, 0x5);
#if defined(_M_IX86)
    /* 32-bit Windows 11: _scalb correctly rounds the subnormal results and
       reports underflow|inexact whenever a finite nonzero input scales into
       the subnormal range, even when exact and even scaling up. */
    CHECK_D("scalb1m1074", _scalb(1.0,-1074), 0x1, 7, 0x80003);
    CHECK_D("scalbinexact", _scalb(3.0,-1075), 0x2, 7, 0x80003);
    CHECK_D("scalbdownhalf", _scalb(Bits64(0x3fefffffffffffffULL),-1074), 0x1, 7, 0x80003);
    CHECK_D("scalb3upm1075", _scalb(Bits64(0x4008000000000001ULL),-1075), 0x2, 7, 0x80003);
    CHECK_D("scalbm3m1075", _scalb(-3.0,-1075), 0x8000000000000002, 7, 0x80003);
    CHECK_D("scalb5upm1075", _scalb(Bits64(0x4014000000000001ULL),-1075), 0x3, 7, 0x80003);
    CHECK_D("scalbsubhalf", _scalb(Bits64(3ULL),-1), 0x2, 7, 0x80003);
    CHECK_D("scalbsub0", _scalb(Bits64(3ULL),0), 0x3, 7, 0x80003);
    CHECK_D("scalbsubpos", _scalb(Bits64(3ULL),1), 0x6, 7, 0x80003);
    CHECK_D("scalbsub2neg", _scalb(Bits64(2ULL),-1), 0x1, 7, 0x80003);
    CHECK_D("scalbmsubneg", _scalb(Bits64(0x8000000000000003ULL),-1), 0x8000000000000002, 7, 0x80003);
    CHECK_D("scalbsub4neg", _scalb(Bits64(4ULL),-2), 0x1, 7, 0x80003);
    CHECK_D("scalbsubmaxpos", _scalb(Bits64(0x000fffffffffffffULL),1), 0x1ffffffffffffe, 7, 0x80000);
    CHECK_D("scalb1m1075", _scalb(1.0,-1075), 0x0, 7, 0x3);
#else
    /* Windows amd64: _scalb truncates subnormal results and reports nothing. */
    CHECK_D("scalb1m1074", _scalb(1.0,-1074), 0x1, 7, 0x0);
    CHECK_D("scalbinexact", _scalb(3.0,-1075), 0x1, 7, 0x0);
    CHECK_D("scalbdownhalf", _scalb(Bits64(0x3fefffffffffffffULL),-1074), 0x0, 7, 0x0);
    CHECK_D("scalb3upm1075", _scalb(Bits64(0x4008000000000001ULL),-1075), 0x1, 7, 0x0);
    CHECK_D("scalbm3m1075", _scalb(-3.0,-1075), 0x8000000000000001, 7, 0x0);
    CHECK_D("scalb5upm1075", _scalb(Bits64(0x4014000000000001ULL),-1075), 0x2, 7, 0x0);
    CHECK_D("scalbsubhalf", _scalb(Bits64(3ULL),-1), 0x0, 7, 0x0);
    CHECK_D("scalbsub0", _scalb(Bits64(3ULL),0), 0x3, 7, 0x0);
    CHECK_D("scalbsubpos", _scalb(Bits64(3ULL),1), 0x6, 7, 0x0);
    CHECK_D("scalbsub2neg", _scalb(Bits64(2ULL),-1), 0x0, 7, 0x0);
    CHECK_D("scalbmsubneg", _scalb(Bits64(0x8000000000000003ULL),-1), 0x8000000000000000, 7, 0x0);
    CHECK_D("scalbsub4neg", _scalb(Bits64(4ULL),-2), 0x0, 7, 0x0);
    CHECK_D("scalbsubmaxpos", _scalb(Bits64(0x000fffffffffffffULL),1), 0x1ffffffffffffe, 7, 0x0);
    CHECK_D("scalb1m1075", _scalb(1.0,-1075), 0x0, 7, 0x0);
#endif
#if defined(_M_IX86) || defined(_M_X64)
    CHECK_D_WITH_OVERFLOW("scalbflagnorm", _scalb(1.0,1), 0x4000000000000000, 7, 0x5);
#if defined(_M_IX86)
    CHECK_D_WITH_OVERFLOW("scalbflagsub", _scalb(1.0,-1074), 0x1, 7, 0x80007);
#else
    CHECK_D_WITH_OVERFLOW("scalbflagsub", _scalb(1.0,-1074), 0x1, 7, 0x5);
#endif
#endif
    CHECK_D("scalbinf", _scalb(Inf,1), 0x7ff0000000000000, 7, 0x0);
    CHECK_D("scalbnan", _scalb(Nan,1), 0x7ff8000000000001, 7, 0x0);
    CHECK_D("scalbnanneg", _scalb(Nan,-1), 0x7ff8000000000001, 7, 0x0);
#ifdef _M_X64
    CHECK_F("scalbf10", _scalbf(1.0f,0), 0x3f800000, 7, 0x0);
    CHECK_F("scalbf11", _scalbf(1.0f,1), 0x40000000, 7, 0x0);
    CHECK_F("scalbf1m1", _scalbf(1.0f,-1), 0x3f000000, 7, 0x0);
    CHECK_F("scalbf1127", _scalbf(1.0f,127), 0x7f000000, 7, 0x0);
    CHECK_F("scalbf1128", _scalbf(1.0f,128), 0x7f800000, 34, 0x5);
    CHECK_F("scalbf1m149", _scalbf(1.0f,-149), 0x1, 7, 0x0);
    CHECK_F("scalbfinexact", _scalbf(3.0f,-150), 0x1, 7, 0x0);
    CHECK_F("scalbfdownhalf", _scalbf(Bits32(0x3f7fffffU),-149), 0x0, 7, 0x0);
    CHECK_F("scalbf3upm150", _scalbf(Bits32(0x40400001U),-150), 0x1, 7, 0x0);
    CHECK_F("scalbfm3m150", _scalbf(-3.0f,-150), 0x80000001, 7, 0x0);
    CHECK_F("scalbfsubhalf", _scalbf(Bits32(3U),-1), 0x0, 7, 0x0);
    CHECK_F("scalbfsub0", _scalbf(Bits32(3U),0), 0x3, 7, 0x0);
    CHECK_F("scalbfsubpos", _scalbf(Bits32(3U),1), 0x6, 7, 0x0);
    CHECK_F("scalbfsub2neg", _scalbf(Bits32(2U),-1), 0x0, 7, 0x0);
    CHECK_F("scalbf1m150", _scalbf(1.0f,-150), 0x0, 7, 0x0);
    CHECK_F("scalbfinf", _scalbf(FloatInf,1), 0x7f800000, 7, 0x0);
    CHECK_F("scalbfnan", _scalbf(FloatNan,1), 0x7fc00001, 33, 0x0);
#endif
    CHECK_D("ld11024", ldexp(1.0,1024), 0x7ff0000000000000, 34, 0x5);
    CHECK_D("ld1m1074", ldexp(1.0,-1074), 0x1, 7, 0x3 | SW_DENORMAL_ARCH);
    CHECK_D("ldinexact", ldexp(3.0,-1075), 0x2, 7, 0x3 | SW_DENORMAL_ARCH);
    CHECK_D("ld1m1075", ldexp(1.0,-1075), 0x0, 7, 0x3);
    CHECK_D("ldnan", ldexp(Nan,1), 0x7ff8000000000001, 7, 0x0);
    CHECK_D("sbn11024", scalbn(1.0,1024), 0x7ff0000000000000, 34, 0x5);
    CHECK_D("sbn1m1074", scalbn(1.0,-1074), 0x1, 7, SW_DENORMAL_ARCH);
    CHECK_D("sbninexact", scalbn(3.0,-1075), 0x2, 7, SW_DENORMAL_ARCH);
    CHECK_D("sbn1m1075", scalbn(1.0,-1075), 0x0, 34, 0x3);
    CHECK_D("sbnnan", scalbn(Nan,1), 0x7ff8000000000001, 7, 0x0);
    CHECK_D("sbnnanneg", scalbn(Nan,-1), 0x7ff8000000000001, 7, 0x0);
    CHECK_F("sbnf1128", scalbnf(1.0f,128), 0x7f800000, 34, 0x5);
    CHECK_F("sbnf1m149", scalbnf(1.0f,-149), 0x1, 7, SW_DENORMAL_ARCH);
    CHECK_F("sbnfinexact", scalbnf(3.0f,-150), 0x2, 7, SW_DENORMAL_ARCH);
    CHECK_F("sbnf1m150", scalbnf(1.0f,-150), 0x0, 34, 0x3);
    CHECK_F("sbnfnan", scalbnf(FloatNan,1), 0x7fc00001, 7, 0x0);
    CHECK_D("sbl11024", scalbln(1.0,1024), 0x7ff0000000000000, 34, 0x5);
    CHECK_D("sbl1m1075", scalbln(1.0,-1075), 0x0, 34, 0x3);
    CHECK_D("sblinexact", scalbln(3.0,-1075), 0x2, 7, SW_DENORMAL_ARCH);
    CHECK_F("sblnf1m150", scalblnf(1.0f,-150), 0x0, 34, 0x3);
    CHECK_D("sbnl1m1075", scalbnl(1.0L,-1075), 0x0, 34, 0x3);
    CHECK_D("sblnl1m1075", scalblnl(1.0L,-1075), 0x0, 34, 0x3);

    /* fma invalid-product rows measured on Windows 11 WoW64 and amd64: z's NaN
     * propagates over the invalid product's indefinite NaN, and errno is never
     * set. The floating-point flags are not pinned here. */
    {
        static const struct { unsigned long long x, y, z, bits; } FmaRows[] = {
            { 0x7ff0000000000000ULL, 0x0ULL, 0x3ff0000000000000ULL, 0xfff8000000000000ULL },
            { 0xfff0000000000000ULL, 0x0ULL, 0x3ff0000000000000ULL, 0xfff8000000000000ULL },
            { 0x7ff0000000000000ULL, 0x0ULL, 0x7ff8000000000000ULL, 0x7ff8000000000000ULL },
            { 0x7ff0000000000000ULL, 0x0ULL, 0xfff8000000000000ULL, 0xfff8000000000000ULL },
            { 0x7ff0000000000000ULL, 0x0ULL, 0x7ff4000000000000ULL, 0x7ffc000000000000ULL },
            { 0x7ff0000000000000ULL, 0x4000000000000000ULL, 0x7ff8000000000000ULL, 0x7ff8000000000000ULL },
            { 0x7ff8000000000000ULL, 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, 0x7ff8000000000000ULL },
            { 0xfff8000000000000ULL, 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, 0xfff8000000000000ULL },
            { 0x7ff4000000000000ULL, 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, 0x7ffc000000000000ULL },
            { 0x0ULL, 0x0ULL, 0x8000000000000000ULL, 0x0ULL },
        };
        static const struct { unsigned int x, y, z, bits; } FmafRows[] = {
            { 0x7f800000U, 0x0U, 0x3f800000U, 0xffc00000U },
            { 0x7f800000U, 0x0U, 0x7fc00000U, 0x7fc00000U },
            { 0x7f800000U, 0x0U, 0xffc00000U, 0xffc00000U },
            { 0x7f800000U, 0x0U, 0x7fa00000U, 0x7fe00000U },
            { 0x7fc00000U, 0x3f800000U, 0x3f800000U, 0x7fc00000U },
            { 0x7fa00000U, 0x3f800000U, 0x3f800000U, 0x7fe00000U },
            { 0x0U, 0x0U, 0x80000000U, 0x0U },
        };
        int Index;
        for (Index = 0; Index < ARRAYSIZE(FmaRows); Index++)
        {
            errno = 7;
            ok(DoubleBits(fma(Bits64(FmaRows[Index].x), Bits64(FmaRows[Index].y), Bits64(FmaRows[Index].z))) == FmaRows[Index].bits,
               "fma row %d bits\n", Index);
            ok(errno == 7, "fma row %d errno %d expected unchanged\n", Index, errno);
        }
        for (Index = 0; Index < ARRAYSIZE(FmafRows); Index++)
        {
            errno = 7;
            ok(FloatBits(fmaf(Bits32(FmafRows[Index].x), Bits32(FmafRows[Index].y), Bits32(FmafRows[Index].z))) == FmafRows[Index].bits,
               "fmaf row %d bits\n", Index);
            ok(errno == 7, "fmaf row %d errno %d expected unchanged\n", Index, errno);
        }

        CHECK_D("fmainvstatus", fma(Inf, Bits64(0x8000000000000000ULL), 1.0),
                0xfff8000000000000, 7, _SW_INVALID);
        CHECK_D("fmainvqnanstatus", fma(Inf, Bits64(0x8000000000000000ULL), Bits64(0xfff8000000000022ULL)),
                0xfff8000000000022, 7, 0x0);
        CHECK_D("fmaxnanpayload", fma(Bits64(0x7ff8000000000011ULL), 1.0, Bits64(0xfff8000000000022ULL)),
                0x7ff8000000000011, 7, 0x0);
        CHECK_D("fmaynanpayload", fma(1.0, Bits64(0x7ff8000000000011ULL), Bits64(0xfff8000000000022ULL)),
                0x7ff8000000000011, 7, 0x0);
        CHECK_F("fmafinvstatus", fmaf(FloatInf, Bits32(0x80000000U), 1.0f),
                0xffc00000, 7, _SW_INVALID);
        CHECK_F("fmafinvqnanstatus", fmaf(FloatInf, Bits32(0x80000000U), Bits32(0xffc00022U)),
                0xffc00022, 7, 0x0);
        CHECK_F("fmafxnanpayload", fmaf(Bits32(0x7fc00011U), 1.0f, Bits32(0xffc00022U)),
                0x7fc00011, 7, 0x0);
        CHECK_F("fmafynanpayload", fmaf(1.0f, Bits32(0x7fc00011U), Bits32(0xffc00022U)),
                0x7fc00011, 7, 0x0);

#if defined(_M_IX86) || defined(_M_AMD64)
#if defined(_M_AMD64)
        {
            int InitialFma3 = _get_FMA3_enable();
            unsigned long long ExpectedXy = InitialFma3 ? 0x7ff8000000000022ULL : 0x7ff8000000000011ULL;

            errno = 7;
            _clearfp();
            CheckDoubleResult("fmaqxyzpayload", fma(Bits64(0x7ff8000000000011ULL), Bits64(0x7ff8000000000022ULL), Bits64(0x7ff8000000000033ULL)),
                              ExpectedXy, 7, 0x0);
            errno = 7;
            _clearfp();
            CheckDoubleResult("fmaqxyypayload", fma(Bits64(0x7ff8000000000011ULL), Bits64(0x7ff8000000000022ULL), 1.0),
                              ExpectedXy, 7, 0x0);
        }
#else
        CHECK_D("fmaqxyzpayload", fma(Bits64(0x7ff8000000000011ULL), Bits64(0x7ff8000000000022ULL), Bits64(0x7ff8000000000033ULL)),
                0x7ff8000000000011, 7, 0x0);
        CHECK_D("fmaqxyypayload", fma(Bits64(0x7ff8000000000011ULL), Bits64(0x7ff8000000000022ULL), 1.0),
                0x7ff8000000000011, 7, 0x0);
#endif
#endif
        CHECK_D("fmaqxzpayload", fma(Bits64(0x7ff8000000000011ULL), 1.0, Bits64(0x7ff8000000000033ULL)),
                0x7ff8000000000011, 7, 0x0);
        CHECK_D("fmaqyzpayload", fma(1.0, Bits64(0x7ff8000000000022ULL), Bits64(0x7ff8000000000033ULL)),
                0x7ff8000000000022, 7, 0x0);
        CHECK_D("fmaqzpayload", fma(1.0, 1.0, Bits64(0x7ff8000000000033ULL)),
                0x7ff8000000000033, 7, 0x0);
        CHECK_D("fmasxqzpayload", fma(Bits64(0x7ff0000000000011ULL), 1.0, Bits64(0x7ff8000000000033ULL)),
                0x7ff8000000000011, 7, _SW_INVALID);
        CHECK_D("fmasyqzpayload", fma(1.0, Bits64(0x7ff0000000000022ULL), Bits64(0x7ff8000000000033ULL)),
                0x7ff8000000000022, 7, _SW_INVALID);
        CHECK_D("fmasxfinpayload", fma(Bits64(0x7ff0000000000011ULL), 1.0, 1.0),
                0x7ff8000000000011, 7, _SW_INVALID);
        CHECK_D("fmasyfinpayload", fma(1.0, Bits64(0x7ff0000000000022ULL), 1.0),
                0x7ff8000000000022, 7, _SW_INVALID);
#if defined(_M_IX86) || defined(_M_AMD64)
#if defined(_M_AMD64)
        {
            unsigned int ExpectedXy = _get_FMA3_enable() ? 0x7fc00022U : 0x7fc00011U;

            errno = 7;
            _clearfp();
            CheckFloatResult("fmafqxyzpayload", fmaf(Bits32(0x7fc00011U), Bits32(0x7fc00022U), Bits32(0x7fc00033U)),
                             ExpectedXy, 7, 0x0);
            errno = 7;
            _clearfp();
            CheckFloatResult("fmafqxyypayload", fmaf(Bits32(0x7fc00011U), Bits32(0x7fc00022U), 1.0f),
                             ExpectedXy, 7, 0x0);
        }
#else
        CHECK_F("fmafqxyzpayload", fmaf(Bits32(0x7fc00011U), Bits32(0x7fc00022U), Bits32(0x7fc00033U)),
                0x7fc00011, 7, 0x0);
        CHECK_F("fmafqxyypayload", fmaf(Bits32(0x7fc00011U), Bits32(0x7fc00022U), 1.0f),
                0x7fc00011, 7, 0x0);
#endif
#endif
        CHECK_F("fmafqxzpayload", fmaf(Bits32(0x7fc00011U), 1.0f, Bits32(0x7fc00033U)),
                0x7fc00011, 7, 0x0);
        CHECK_F("fmafqyzpayload", fmaf(1.0f, Bits32(0x7fc00022U), Bits32(0x7fc00033U)),
                0x7fc00022, 7, 0x0);
        CHECK_F("fmafqzpayload", fmaf(1.0f, 1.0f, Bits32(0x7fc00033U)),
                0x7fc00033, 7, 0x0);
        CHECK_F("fmafsxqzpayload", fmaf(Bits32(0x7f800011U), 1.0f, Bits32(0x7fc00033U)),
                0x7fc00011, 7, _SW_INVALID);
        CHECK_F("fmafsyqzpayload", fmaf(1.0f, Bits32(0x7f800022U), Bits32(0x7fc00033U)),
                0x7fc00022, 7, _SW_INVALID);
        CHECK_F("fmafsxfinpayload", fmaf(Bits32(0x7f800011U), 1.0f, 1.0f),
                0x7fc00011, 7, _SW_INVALID);
        CHECK_F("fmafsyfinpayload", fmaf(1.0f, Bits32(0x7f800022U), 1.0f),
                0x7fc00022, 7, _SW_INVALID);

        /* A NaN multiplicand keeps precedence over a signaling-NaN addend;
         * evaluating the addend still raises invalid. */
        CHECK_D("fmaqxsazpayload", fma(Bits64(0x7ff8000000000011ULL), 1.0, Bits64(0x7ff0000000000033ULL)),
                0x7ff8000000000011, 7, _SW_INVALID);
        CHECK_D("fmaqysazpayload", fma(1.0, Bits64(0x7ff8000000000022ULL), Bits64(0x7ff0000000000033ULL)),
                0x7ff8000000000022, 7, _SW_INVALID);
        CHECK_F("fmafqxsazpayload", fmaf(Bits32(0x7fc00011U), 1.0f, Bits32(0x7f800033U)),
                0x7fc00011, 7, _SW_INVALID);
        CHECK_F("fmafqysazpayload", fmaf(1.0f, Bits32(0x7fc00022U), Bits32(0x7f800033U)),
                0x7fc00022, 7, _SW_INVALID);

#if defined(_M_X64)
        {
            int InitialFma3 = _get_FMA3_enable();
            int Fma3Available = _set_FMA3_enable(1);

            if (Fma3Available)
            {
                /* With FMA3 enabled Windows selects the second quiet-NaN
                 * multiplicand; disabling the FMA3 library selects the first.
                 * The reversed controls make the operand precedence explicit. */
                CHECK_D("fmaqonpayload", fma(Bits64(0x7ff8000000000011ULL), Bits64(0x7ff8000000000022ULL), 1.0),
                        0x7ff8000000000022, 7, 0x0);
                CHECK_D("fmaqonrevpayload", fma(Bits64(0x7ff8000000000022ULL), Bits64(0x7ff8000000000011ULL), 1.0),
                        0x7ff8000000000011, 7, 0x0);
                CHECK_F("fmafqonpayload", fmaf(Bits32(0x7fc00011U), Bits32(0x7fc00022U), 1.0f),
                        0x7fc00022, 7, 0x0);
                CHECK_F("fmafqonrevpayload", fmaf(Bits32(0x7fc00022U), Bits32(0x7fc00011U), 1.0f),
                        0x7fc00011, 7, 0x0);

                _set_FMA3_enable(0);
                CHECK_D("fmaqoffpayload", fma(Bits64(0x7ff8000000000011ULL), Bits64(0x7ff8000000000022ULL), 1.0),
                        0x7ff8000000000011, 7, 0x0);
                CHECK_D("fmaqoffrevpayload", fma(Bits64(0x7ff8000000000022ULL), Bits64(0x7ff8000000000011ULL), 1.0),
                        0x7ff8000000000022, 7, 0x0);
                CHECK_F("fmafqoffpayload", fmaf(Bits32(0x7fc00011U), Bits32(0x7fc00022U), 1.0f),
                        0x7fc00011, 7, 0x0);
                CHECK_F("fmafqoffrevpayload", fmaf(Bits32(0x7fc00022U), Bits32(0x7fc00011U), 1.0f),
                        0x7fc00022, 7, 0x0);

                _set_FMA3_enable(1);
                CHECK_D("fmaqreonpayload", fma(Bits64(0x7ff8000000000011ULL), Bits64(0x7ff8000000000022ULL), 1.0),
                        0x7ff8000000000022, 7, 0x0);
                CHECK_F("fmafqreonpayload", fmaf(Bits32(0x7fc00011U), Bits32(0x7fc00022U), 1.0f),
                        0x7fc00022, 7, 0x0);
            }
            else
            {
                skip("FMA3 is not available on this host\n");
            }
            _set_FMA3_enable(InitialFma3);
        }
#endif
    }
}
