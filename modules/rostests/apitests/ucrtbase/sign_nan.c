/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin NaN payload behavior of the sign helpers on Windows 11
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <math.h>
#include <string.h>

static double DoubleBits(unsigned long long Value)
{
    double Result;
    memcpy(&Result, &Value, sizeof(Result));
    return Result;
}

static float FloatBits(unsigned int Value)
{
    float Result;
    memcpy(&Result, &Value, sizeof(Result));
    return Result;
}

static unsigned long long DoubleUnbits(double Value)
{
    unsigned long long Result;
    memcpy(&Result, &Value, sizeof(Result));
    return Result;
}

static unsigned int FloatUnbits(float Value)
{
    unsigned int Result;
    memcpy(&Result, &Value, sizeof(Result));
    return Result;
}

/* Measured on Windows 11 (x262 probe round): on 32-bit builds the sign helpers
   quiet a signaling NaN input through the x87 load, setting the quiet bit of
   the result while preserving the rest of the payload. On amd64 the payload
   is preserved bit-exactly. The LiberNT implementation matches Windows on
   both architectures. */
static unsigned long long QuietDouble(unsigned long long Bits)
{
#if defined(_M_IX86)
    if ((Bits & 0x7ff0000000000000ull) == 0x7ff0000000000000ull &&
        !(Bits & 0x0008000000000000ull) && (Bits & 0x000fffffffffffffull))
        Bits |= 0x0008000000000000ull;
#endif
    return Bits;
}

static unsigned int QuietFloat(unsigned int Bits)
{
#if defined(_M_IX86)
    if ((Bits & 0x7f800000u) == 0x7f800000u &&
        !(Bits & 0x00400000u) && (Bits & 0x003fffffu))
        Bits |= 0x00400000u;
#endif
    return Bits;
}

START_TEST(sign_nan)
{
    static const struct { const char *Name; unsigned long long Bits; } DCases[] =
    {
        { "psnan", 0x7ff0000000000001ull },
        { "nsnan", 0xfff0000000000001ull },
        { "psnan-payload", 0x7ff0000000000123ull },
        { "psnan-highpay", 0x7ff4000000000000ull },
        { "pqnan", 0x7ff8000000000000ull },
    };
    static const struct { const char *Name; unsigned int Bits; } FCases[] =
    {
        { "psnan", 0x7f800001u },
        { "nsnan", 0xff800001u },
        { "psnan-payload", 0x7f800123u },
        { "psnan-highpay", 0x7fa00000u },
        { "pqnan", 0x7fc00000u },
    };
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(DCases); i++)
    {
        double Input = DoubleBits(DCases[i].Bits);
        double Negative = DoubleBits(0x8000000000000000ull);
        double Positive = DoubleBits(0x3ff0000000000000ull);
        unsigned long long ExpectedChgsign = QuietDouble(DCases[i].Bits ^ 0x8000000000000000ull);
        unsigned long long ExpectedCopysign = QuietDouble(DCases[i].Bits | 0x8000000000000000ull);
        unsigned long long ExpectedCopysignPos = QuietDouble(DCases[i].Bits & ~0x8000000000000000ull);
        unsigned long long Result;

        Result = DoubleUnbits(_chgsign(Input));
        ok(Result == ExpectedChgsign, "_chgsign %s returned bits 0x%I64x, expected 0x%I64x\n",
           DCases[i].Name, Result, ExpectedChgsign);

        Result = DoubleUnbits(_copysign(Input, Negative));
        ok(Result == ExpectedCopysign, "_copysign %s returned bits 0x%I64x, expected 0x%I64x\n",
           DCases[i].Name, Result, ExpectedCopysign);

        Result = DoubleUnbits(copysign(Input, Negative));
        ok(Result == ExpectedCopysign, "copysign %s returned bits 0x%I64x, expected 0x%I64x\n",
           DCases[i].Name, Result, ExpectedCopysign);

        Result = DoubleUnbits(_copysign(Input, Positive));
        ok(Result == ExpectedCopysignPos, "_copysign-pos %s returned bits 0x%I64x, expected 0x%I64x\n",
           DCases[i].Name, Result, ExpectedCopysignPos);

        Result = DoubleUnbits(copysign(Input, Positive));
        ok(Result == ExpectedCopysignPos, "copysign-pos %s returned bits 0x%I64x, expected 0x%I64x\n",
           DCases[i].Name, Result, ExpectedCopysignPos);
    }

    for (i = 0; i < ARRAYSIZE(FCases); i++)
    {
        float Input = FloatBits(FCases[i].Bits);
        float Negative = FloatBits(0x80000000u);
        float PositiveF = FloatBits(0x3f800000u);
        unsigned int ExpectedChgsign = QuietFloat(FCases[i].Bits ^ 0x80000000u);
        unsigned int ExpectedCopysign = QuietFloat(FCases[i].Bits | 0x80000000u);
        unsigned int ExpectedCopysignPosF = QuietFloat(FCases[i].Bits & ~0x80000000u);
        unsigned int Result;

        Result = FloatUnbits(_chgsignf(Input));
        ok(Result == ExpectedChgsign, "_chgsignf %s returned bits 0x%x, expected 0x%x\n",
           FCases[i].Name, Result, ExpectedChgsign);

        Result = FloatUnbits(_copysignf(Input, Negative));
        ok(Result == ExpectedCopysign, "_copysignf %s returned bits 0x%x, expected 0x%x\n",
           FCases[i].Name, Result, ExpectedCopysign);

        Result = FloatUnbits(copysignf(Input, Negative));
        ok(Result == ExpectedCopysign, "copysignf %s returned bits 0x%x, expected 0x%x\n",
           FCases[i].Name, Result, ExpectedCopysign);

        Result = FloatUnbits(_copysignf(Input, PositiveF));
        ok(Result == ExpectedCopysignPosF, "_copysignf-pos %s returned bits 0x%x, expected 0x%x\n",
           FCases[i].Name, Result, ExpectedCopysignPosF);

        Result = FloatUnbits(copysignf(Input, PositiveF));
        ok(Result == ExpectedCopysignPosF, "copysignf-pos %s returned bits 0x%x, expected 0x%x\n",
           FCases[i].Name, Result, ExpectedCopysignPosF);
    }
}
