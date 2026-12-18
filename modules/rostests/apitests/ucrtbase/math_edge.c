/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate legacy math edge behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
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
#define CHECK_F(name, expr, bits, error, fp) \
    do { errno = 7; _clearfp(); CheckFloatResult(name, (expr), bits##U, error, fp); } while (0)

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
    CHECK_D("na0up", _nextafter(0.0,1.0), 0x1, 34, 0x3);
    CHECK_D("na0down", _nextafter(0.0,-1.0), 0x8000000000000001, 34, 0x3);
    CHECK_D("nam0up", _nextafter(-0.0,1.0), 0x1, 34, 0x3);
    CHECK_D("namaxinf", _nextafter(DBL_MAX,Inf), 0x7ff0000000000000, 34, 0x5);
    CHECK_D("nainfdown", _nextafter(Inf,0.0), 0x7fefffffffffffff, 7, 0x0);
    CHECK_D("naninfup", _nextafter(NegInf,0.0), 0xffefffffffffffff, 7, 0x0);
    CHECK_D("nasubup", _nextafter(Bits64(1ULL),1.0), 0x2, 34, 0x80003);
    CHECK_D("nasubdown0", _nextafter(Bits64(1ULL),0.0), 0x0, 34, 0x80003);
    CHECK_D("nasubup2", _nextafter(Bits64(2ULL),1.0), 0x3, 34, 0x80003);
    CHECK_D("nanormsub", _nextafter(DBL_MIN,0.0), 0x000fffffffffffff, 34, 0x3);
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
    CHECK_D("logbsub", _logb(Bits64(1ULL)), 0xc090c80000000000, 7, 0x0);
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
    CHECK_D("scalbinf", _scalb(Inf,1), 0x7ff0000000000000, 7, 0x0);
    CHECK_D("scalbnan", _scalb(Nan,1), 0x7ff8000000000001, 7, 0x0);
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
    CHECK_D("ld1m1074", ldexp(1.0,-1074), 0x1, 7, 0x3);
    CHECK_D("ldinexact", ldexp(3.0,-1075), 0x2, 7, 0x3);
    CHECK_D("ld1m1075", ldexp(1.0,-1075), 0x0, 7, 0x3);
    CHECK_D("ldnan", ldexp(Nan,1), 0x7ff8000000000001, 7, 0x0);
    CHECK_D("sbn11024", scalbn(1.0,1024), 0x7ff0000000000000, 34, 0x5);
    CHECK_D("sbn1m1074", scalbn(1.0,-1074), 0x1, 7, 0x0);
    CHECK_D("sbninexact", scalbn(3.0,-1075), 0x2, 7, 0x0);
    CHECK_D("sbn1m1075", scalbn(1.0,-1075), 0x0, 34, 0x3);
    CHECK_D("sbnnan", scalbn(Nan,1), 0x7ff8000000000001, 7, 0x0);
    CHECK_F("sbnf1128", scalbnf(1.0f,128), 0x7f800000, 34, 0x5);
    CHECK_F("sbnf1m149", scalbnf(1.0f,-149), 0x1, 7, 0x0);
    CHECK_F("sbnfinexact", scalbnf(3.0f,-150), 0x2, 7, 0x0);
    CHECK_F("sbnf1m150", scalbnf(1.0f,-150), 0x0, 34, 0x3);
    CHECK_F("sbnfnan", scalbnf(FloatNan,1), 0x7fc00001, 7, 0x0);
    CHECK_D("sbl11024", scalbln(1.0,1024), 0x7ff0000000000000, 34, 0x5);
    CHECK_D("sbl1m1075", scalbln(1.0,-1075), 0x0, 34, 0x3);
    CHECK_D("sblinexact", scalbln(3.0,-1075), 0x2, 7, 0x0);
    CHECK_F("sblnf1m150", scalblnf(1.0f,-150), 0x0, 34, 0x3);
    CHECK_D("sbnl1m1075", scalbnl(1.0L,-1075), 0x0, 34, 0x3);
    CHECK_D("sblnl1m1075", scalblnl(1.0L,-1075), 0x0, 34, 0x3);
    /* lgamma/tgamma rows measured on Windows 11 WoW64 and amd64: poles produce
     * positive quiet NaN with EDOM or +inf with ERANGE, nan/inf inputs leave
     * errno untouched. Bit-exact on both arches; the floating-point flags are
     * not pinned here. */
    {
        static const struct { unsigned long long x, bits; int err; } LgammaRows[] = {
            { 0x0000000000000000ULL, 0x7ff0000000000000ULL, 34 }, /* +0 */
            { 0x8000000000000000ULL, 0x7ff0000000000000ULL, 34 }, /* -0 */
            { 0x3fe0000000000000ULL, 0x3fe250d048e7a1bdULL, 7 },  /* 0.5 */
            { 0x3ff0000000000000ULL, 0x0000000000000000ULL, 7 },  /* 1 */
            { 0x4000000000000000ULL, 0x0000000000000000ULL, 7 },  /* 2 */
            { 0x4059000000000000ULL, 0x40767225b4879463ULL, 7 },  /* 100 */
            { 0xbfe0000000000000ULL, 0x3ff43f89a3f0edd6ULL, 7 },  /* -0.5 */
            { 0xbff0000000000000ULL, 0x7ff0000000000000ULL, 34 }, /* -1 pole */
            { 0xc000000000000000ULL, 0x7ff0000000000000ULL, 34 }, /* -2 pole */
            { 0xc008000000000000ULL, 0x7ff0000000000000ULL, 34 }, /* -3 pole */
            { 0xc059000000000000ULL, 0x7ff0000000000000ULL, 34 }, /* -100 pole */
            { 0x0000000000000001ULL, 0x40874385446d71c3ULL, 7 },  /* min subnormal */
            { 0x7ff0000000000000ULL, 0x7ff0000000000000ULL, 7 },  /* +inf */
            { 0xfff0000000000000ULL, 0x7ff0000000000000ULL, 7 },  /* -inf */
            { 0x7ff8000000000000ULL, 0x7ff8000000000000ULL, 7 },  /* nan */
        };
        static const struct { unsigned long long x, bits; int err; } TgammaRows[] = {
            { 0x0000000000000000ULL, 0x7ff0000000000000ULL, 34 }, /* +0 */
            { 0x8000000000000000ULL, 0xfff0000000000000ULL, 34 }, /* -0 */
            { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, 7 },  /* 1 */
            { 0x4014000000000000ULL, 0x4038000000000000ULL, 7 },  /* 5 */
            { 0x4059000000000000ULL, 0x605166c698cf183bULL, 7 },  /* 100 */
            { 0x4065800000000000ULL, 0x7ff0000000000000ULL, 34 }, /* 172 overflow */
            { 0xbfe0000000000000ULL, 0xc00c5bf891b4ef6bULL, 7 },  /* -0.5 */
            { 0xbff0000000000000ULL, 0x7ff8000000000000ULL, 33 }, /* -1 pole */
            { 0xc000000000000000ULL, 0x7ff8000000000000ULL, 33 }, /* -2 pole */
            { 0xc008000000000000ULL, 0x7ff8000000000000ULL, 33 }, /* -3 pole */
            { 0xc059000000000000ULL, 0x7ff8000000000000ULL, 33 }, /* -100 pole */
            { 0x0000000000000001ULL, 0x7ff0000000000000ULL, 34 }, /* min subnormal */
            { 0x7ff0000000000000ULL, 0x7ff0000000000000ULL, 7 },  /* +inf */
            { 0xfff0000000000000ULL, 0x7ff8000000000000ULL, 33 }, /* -inf */
            { 0x7ff8000000000000ULL, 0x7ff8000000000000ULL, 7 },  /* nan */
        };
        int Index;
        for (Index = 0; Index < ARRAYSIZE(LgammaRows); Index++)
        {
            errno = 7;
            ok(DoubleBits(lgamma(Bits64(LgammaRows[Index].x))) == LgammaRows[Index].bits,
               "lgamma row %d bits\n", Index);
            ok(errno == LgammaRows[Index].err, "lgamma row %d errno %d expected %d\n",
               Index, errno, LgammaRows[Index].err);
        }
        for (Index = 0; Index < ARRAYSIZE(TgammaRows); Index++)
        {
            errno = 7;
            ok(DoubleBits(tgamma(Bits64(TgammaRows[Index].x))) == TgammaRows[Index].bits,
               "tgamma row %d bits\n", Index);
            ok(errno == TgammaRows[Index].err, "tgamma row %d errno %d expected %d\n",
               Index, errno, TgammaRows[Index].err);
        }
    }

}
