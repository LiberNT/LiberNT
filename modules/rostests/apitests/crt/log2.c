/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     log2 of exact powers of two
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

START_TEST(log2)
{
    volatile double Result;
    volatile float ResultF;
    int Exponent, Wrong = 0, WrongF = 0;

    for (Exponent = -1074; Exponent <= 1023; Exponent++)
    {
        Result = log2(ldexp(1.0, Exponent));
        if (Result != (double)Exponent && Wrong++ < 5)
            ok(0, "log2(2^%d) = %.17g\n", Exponent, Result);
    }
    ok(Wrong == 0, "%d powers of two not exact in log2\n", Wrong);

    for (Exponent = -149; Exponent <= 127; Exponent++)
    {
        ResultF = log2f(ldexpf(1.0f, Exponent));
        if (ResultF != (float)Exponent && WrongF++ < 5)
            ok(0, "log2f(2^%d) = %.9g\n", Exponent, ResultF);
    }
    ok(WrongF == 0, "%d powers of two not exact in log2f\n", WrongF);

    Result = log2(1.0);
    ok(Result == 0.0 && !SignBit(Result), "log2(1) = %g\n", Result);
    Result = log2(0.0);
    ok(isinf(Result) && Result < 0, "log2(0) = %g\n", Result);
    Result = log2(-1.0);
    ok(isnan(Result), "log2(-1) = %g\n", Result);
}
