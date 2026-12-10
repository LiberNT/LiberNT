/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     fma with a product too small to represent and a zero addend
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <math.h>


static int
SignBit(double Value)
{
    union
    {
        double Double;
        unsigned long long Bits;
    } Value64;

    Value64.Double = Value;
    return (int)(Value64.Bits >> 63);
}

static int
SignBitFloat(float Value)
{
    union
    {
        float Float;
        unsigned int Bits;
    } Value32;

    Value32.Float = Value;
    return (int)(Value32.Bits >> 31);
}

static int
SignBitLongDouble(long double Value)
{
    return SignBit((double)Value);
}

START_TEST(fma)
{
    volatile double Tiny = 4.9406564584124654e-324, Zero = 0.0, MinusZero = -0.0;
    volatile double FusedX = 1.0 + 0x1p-52, FusedZ = -(1.0 + 0x1p-51);
    volatile float TinyF = 1.401298464e-45F, ZeroF = 0.0F, MinusZeroF = -0.0F;
    volatile float FusedXF = 1.0F + 0x1p-23F, FusedZF = -(1.0F + 0x1p-22F);
    volatile long double TinyL = 4.9406564584124654e-324L, ZeroL = 0.0L, MinusZeroL = -0.0L;
    volatile long double FusedXL = 1.0L + 0x1p-52L, FusedZL = -(1.0L + 0x1p-51L);
    volatile double Result;
    volatile float ResultF;
    volatile long double ResultL;

    Result = fma(Tiny, -Tiny, Zero);
    ok(Result == 0.0 && SignBit(Result), "fma(tiny, -tiny, +0) = %g, sign %d\n", Result, SignBit(Result) != 0);
    Result = fma(-Tiny, Tiny, Zero);
    ok(Result == 0.0 && SignBit(Result), "fma(-tiny, tiny, +0) = %g, sign %d\n", Result, SignBit(Result) != 0);
    Result = fma(Tiny, Tiny, Zero);
    ok(Result == 0.0 && !SignBit(Result), "fma(tiny, tiny, +0) = %g, sign %d\n", Result, SignBit(Result) != 0);
    Result = fma(Tiny, -Tiny, MinusZero);
    ok(Result == 0.0 && SignBit(Result), "fma(tiny, -tiny, -0) = %g, sign %d\n", Result, SignBit(Result) != 0);
    Result = fma(Zero, -1.0, Zero);
    ok(Result == 0.0 && !SignBit(Result), "fma(0, -1, +0) = %g, sign %d\n", Result, SignBit(Result) != 0);
    Result = fma(2.0, 3.0, 4.0);
    ok(Result == 10.0, "fma(2, 3, 4) = %g\n", Result);
    Result = fma(FusedX, FusedX, FusedZ);
    ok(Result == 0x1p-104, "fma fused tail = %g, expected %g\n", Result, 0x1p-104);

    ResultF = fmaf(TinyF, -TinyF, ZeroF);
    ok(ResultF == 0.0F && SignBitFloat(ResultF), "fmaf(tiny, -tiny, +0) = %g, sign %d\n", ResultF, SignBitFloat(ResultF) != 0);
    ResultF = fmaf(-TinyF, TinyF, ZeroF);
    ok(ResultF == 0.0F && SignBitFloat(ResultF), "fmaf(-tiny, tiny, +0) = %g, sign %d\n", ResultF, SignBitFloat(ResultF) != 0);
    ResultF = fmaf(TinyF, TinyF, ZeroF);
    ok(ResultF == 0.0F && !SignBitFloat(ResultF), "fmaf(tiny, tiny, +0) = %g, sign %d\n", ResultF, SignBitFloat(ResultF) != 0);
    ResultF = fmaf(TinyF, -TinyF, MinusZeroF);
    ok(ResultF == 0.0F && SignBitFloat(ResultF), "fmaf(tiny, -tiny, -0) = %g, sign %d\n", ResultF, SignBitFloat(ResultF) != 0);
    ResultF = fmaf(ZeroF, -1.0F, ZeroF);
    ok(ResultF == 0.0F && !SignBitFloat(ResultF), "fmaf(0, -1, +0) = %g, sign %d\n", ResultF, SignBitFloat(ResultF) != 0);
    ResultF = fmaf(2.0F, 3.0F, 4.0F);
    ok(ResultF == 10.0F, "fmaf(2, 3, 4) = %g\n", ResultF);
    ResultF = fmaf(FusedXF, FusedXF, FusedZF);
    ok(ResultF == 0x1p-46F, "fmaf fused tail = %g, expected %g\n", ResultF, 0x1p-46F);

    ResultL = fmal(TinyL, -TinyL, ZeroL);
    ok(ResultL == 0.0L && SignBitLongDouble(ResultL), "fmal(tiny, -tiny, +0) = %g, sign %d\n", (double)ResultL, SignBitLongDouble(ResultL) != 0);
    ResultL = fmal(-TinyL, TinyL, ZeroL);
    ok(ResultL == 0.0L && SignBitLongDouble(ResultL), "fmal(-tiny, tiny, +0) = %g, sign %d\n", (double)ResultL, SignBitLongDouble(ResultL) != 0);
    ResultL = fmal(TinyL, TinyL, ZeroL);
    ok(ResultL == 0.0L && !SignBitLongDouble(ResultL), "fmal(tiny, tiny, +0) = %g, sign %d\n", (double)ResultL, SignBitLongDouble(ResultL) != 0);
    ResultL = fmal(TinyL, -TinyL, MinusZeroL);
    ok(ResultL == 0.0L && SignBitLongDouble(ResultL), "fmal(tiny, -tiny, -0) = %g, sign %d\n", (double)ResultL, SignBitLongDouble(ResultL) != 0);
    ResultL = fmal(ZeroL, -1.0L, ZeroL);
    ok(ResultL == 0.0L && !SignBitLongDouble(ResultL), "fmal(0, -1, +0) = %g, sign %d\n", (double)ResultL, SignBitLongDouble(ResultL) != 0);
    ResultL = fmal(2.0L, 3.0L, 4.0L);
    ok(ResultL == 10.0L, "fmal(2, 3, 4) = %g\n", (double)ResultL);
    ResultL = fmal(FusedXL, FusedXL, FusedZL);
    ok(ResultL == 0x1p-104L, "fmal fused tail = %g, expected %g\n", (double)ResultL, 0x1p-104);
}
