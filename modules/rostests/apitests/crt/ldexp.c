/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     ldexp with exponents far beyond the range of a double
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <math.h>
#include <limits.h>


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

START_TEST(ldexp)
{
    volatile double One = 1.0, MinusOne = -1.0, Zero = 0.0;
    volatile double Result;
    static const int Huge[] = { 1100, 4096, 100000, 1000000, INT_MAX - 1, INT_MAX };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Huge); Index++)
    {
        Result = ldexp(One, Huge[Index]);
        ok(isinf(Result) && Result > 0, "ldexp(1, %d) = %g\n", Huge[Index], Result);
        Result = ldexp(MinusOne, Huge[Index]);
        ok(isinf(Result) && Result < 0, "ldexp(-1, %d) = %g\n", Huge[Index], Result);
        Result = ldexp(One, -Huge[Index]);
        ok(Result == 0.0 && !SignBit(Result), "ldexp(1, %d) = %g\n", -Huge[Index], Result);
        Result = ldexp(MinusOne, -Huge[Index]);
        ok(Result == 0.0 && SignBit(Result), "ldexp(-1, %d) = %g\n", -Huge[Index], Result);
    }
    Result = ldexp(One, INT_MIN);
    ok(Result == 0.0 && !SignBit(Result), "ldexp(1, INT_MIN) = %g\n", Result);
    Result = ldexp(Zero, INT_MAX);
    ok(Result == 0.0 && !SignBit(Result), "ldexp(0, INT_MAX) = %g\n", Result);
    Result = ldexp(One, 1024);
    ok(isinf(Result) && Result > 0, "ldexp(1, 1024) = %g\n", Result);
    Result = ldexp(One, 1023);
    ok(Result == 8.98846567431158e307, "ldexp(1, 1023) = %g\n", Result);
    Result = ldexp(One, -1074);
    ok(Result == 4.9406564584124654e-324, "ldexp(1, -1074) = %g\n", Result);
}
