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

START_TEST(fma)
{
    volatile double Tiny = 4.9406564584124654e-324, Zero = 0.0, MinusZero = -0.0;
    volatile double Result;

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
}
