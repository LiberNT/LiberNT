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

START_TEST(log2_special_values)
{
    static const struct
    {
        const char *Name;
        double Input;
        double Expected;
    } Cases[] = {
        { "+zero", 0.0, -INFINITY },
        { "-zero", -0.0, -INFINITY },
        { "one", 1.0, 0.0 },
        { "negative finite", -1.0, NAN },
        { "+infinity", INFINITY, INFINITY },
        { "-infinity", -INFINITY, NAN },
        { "NaN", NAN, NAN },
    };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        volatile double Input = Cases[Index].Input;
        volatile float InputF = (float)Cases[Index].Input;
        double Expected = Cases[Index].Expected;
        double Result = log2(Input);
        float ResultF = log2f(InputF);

        if (isnan(Expected))
        {
            ok(isnan(Result), "log2(%s) returned %g, expected NaN\n", Cases[Index].Name, Result);
            ok(isnan(ResultF), "log2f(%s) returned %g, expected NaN\n", Cases[Index].Name, ResultF);
        }
        else
        {
            ok(Result == Expected && SignBit(Result) == SignBit(Expected),
               "log2(%s) returned %g, expected %g\n", Cases[Index].Name, Result, Expected);
            ok(ResultF == Expected && SignBit(ResultF) == SignBit(Expected),
               "log2f(%s) returned %g, expected %g\n", Cases[Index].Name, ResultF, Expected);
        }
    }
}
