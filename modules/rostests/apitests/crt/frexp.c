/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     frexp with zero, subnormal, extreme and special values
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <math.h>
#include <errno.h>
#include <string.h>

static double
FromBits(unsigned long long Bits)
{
    double Value;

    memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

static unsigned long long
ToBits(double Value)
{
    unsigned long long Bits;

    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

START_TEST(frexp)
{
    static const struct
    {
        const char *Name;
        unsigned long long Input;
        unsigned long long Mantissa;
        int Exponent;
    } Finite[] = {
        { "+zero", 0x0000000000000000ULL, 0x0000000000000000ULL, 0 },
        { "-zero", 0x8000000000000000ULL, 0x8000000000000000ULL, 0 },
        { "one", 0x3FF0000000000000ULL, 0x3FE0000000000000ULL, 1 },
        { "minus eight", 0xC020000000000000ULL, 0xBFE0000000000000ULL, 4 },
        { "three quarters", 0x3FE8000000000000ULL, 0x3FE8000000000000ULL, 0 },
        { "largest finite", 0x7FEFFFFFFFFFFFFFULL, 0x3FEFFFFFFFFFFFFFULL, 1024 },
        { "smallest normal", 0x0010000000000000ULL, 0x3FE0000000000000ULL, -1021 },
        { "smallest subnormal", 0x0000000000000001ULL, 0x3FE0000000000000ULL, -1073 },
        { "negative subnormal", 0x8000000000000003ULL, 0xBFE8000000000000ULL, -1072 },
    };
    static const struct
    {
        const char *Name;
        unsigned long long Input;
    } Special[] = {
        { "+infinity", 0x7FF0000000000000ULL },
        { "-infinity", 0xFFF0000000000000ULL },
        { "NaN", 0x7FF8000000000000ULL },
    };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Finite); Index++)
    {
        volatile double Input = FromBits(Finite[Index].Input);
        int Exponent = 0x5A5A;
        double Result = frexp(Input, &Exponent);

        ok(ToBits(Result) == Finite[Index].Mantissa,
           "frexp(%s) returned 0x%I64x, expected 0x%I64x\n",
           Finite[Index].Name, ToBits(Result), Finite[Index].Mantissa);
        ok(Exponent == Finite[Index].Exponent, "frexp(%s) exponent %d, expected %d\n",
           Finite[Index].Name, Exponent, Finite[Index].Exponent);
    }

    for (Index = 0; Index < ARRAYSIZE(Special); Index++)
    {
        volatile double Input = FromBits(Special[Index].Input);
        int Exponent = 0x5A5A;
        double Result;

        errno = 0;
        Result = frexp(Input, &Exponent);
        if (isnan(Input))
            ok(isnan(Result), "frexp(%s) returned 0x%I64x, expected NaN\n", Special[Index].Name, ToBits(Result));
        else
            ok(ToBits(Result) == Special[Index].Input, "frexp(%s) returned 0x%I64x, expected 0x%I64x\n",
               Special[Index].Name, ToBits(Result), Special[Index].Input);
        ok(Exponent == -1, "frexp(%s) exponent %d, expected -1\n", Special[Index].Name, Exponent);
        ok(errno == 0, "frexp(%s) errno %d, expected 0\n", Special[Index].Name, errno);
    }
}
