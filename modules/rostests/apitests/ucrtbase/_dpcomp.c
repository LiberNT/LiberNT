/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Ordering masks returned by _dpcomp and _fdpcomp
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <float.h>
#include <math.h>
#include <string.h>

#if defined(_M_IX86) || defined(_M_AMD64)
#define DENORMAL_STATUS _SW_DENORMAL
#else
/* ARM and RISC-V raise no denormal-operand exception */
#define DENORMAL_STATUS 0
#endif
#define STATUS_MASK (_SW_INEXACT | _SW_UNDERFLOW | _SW_OVERFLOW | _SW_ZERODIVIDE | _SW_INVALID | DENORMAL_STATUS)

static double DoubleFromBits(unsigned long long Bits)
{
    double Value;

    memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

static float FloatFromBits(unsigned int Bits)
{
    float Value;

    memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

START_TEST(_dpcomp)
{
    static const struct
    {
        const char *Name;
        unsigned long long Left;
        unsigned long long Right;
        int Expected;
        unsigned int Status;
    } Cases[] =
    {
        { "greater", 0x4000000000000000ULL, 0x3ff0000000000000ULL, _FP_GT, 0 },
        { "less", 0x3ff0000000000000ULL, 0x4000000000000000ULL, _FP_LT, 0 },
        { "equal", 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, _FP_EQ, 0 },
        { "signed zeros", 0x8000000000000000ULL, 0x0000000000000000ULL, _FP_EQ, 0 },
        { "equal infinities", 0x7ff0000000000000ULL, 0x7ff0000000000000ULL, _FP_EQ, 0 },
        { "negative infinity", 0xfff0000000000000ULL, 0xffefffffffffffffULL, _FP_LT, 0 },
        { "subnormal", 0x0000000000000001ULL, 0x0000000000000000ULL, _FP_GT, _SW_DENORMAL },
        { "quiet NaN left", 0x7ff8000000000000ULL, 0x3ff0000000000000ULL, 0, 0 },
        { "quiet NaN right", 0x3ff0000000000000ULL, 0x7ff8000000000000ULL, 0, 0 },
        { "two quiet NaNs", 0x7ff8000000000000ULL, 0x7ff8000000000000ULL, 0, 0 },
        { "signaling NaN", 0x7ff0000000000001ULL, 0x3ff0000000000000ULL, 0, 0 },
    };
    static const struct
    {
        const char *Name;
        unsigned int Left;
        unsigned int Right;
        int Expected;
        unsigned int Status;
    } CasesF[] =
    {
        { "greater", 0x40000000, 0x3f800000, _FP_GT, 0 },
        { "less", 0x3f800000, 0x40000000, _FP_LT, 0 },
        { "equal", 0x3f800000, 0x3f800000, _FP_EQ, 0 },
        { "signed zeros", 0x80000000, 0x00000000, _FP_EQ, 0 },
        { "negative infinity", 0xff800000, 0xff7fffff, _FP_LT, 0 },
        { "subnormal", 0x00000001, 0x00000000, _FP_GT, _SW_DENORMAL },
        { "quiet NaN left", 0x7fc00000, 0x3f800000, 0, 0 },
        { "quiet NaN right", 0x3f800000, 0x7fc00000, 0, 0 },
        { "signaling NaN", 0x7f800001, 0x3f800000, 0, 0 },
    };
    int (__cdecl *volatile Compare)(double, double) = _dpcomp;
    int (__cdecl *volatile CompareF)(float, float) = _fdpcomp;
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        double Left = DoubleFromBits(Cases[Index].Left);
        double Right = DoubleFromBits(Cases[Index].Right);
        unsigned int Status;
        int Result;

        _clearfp();
        Result = Compare(Left, Right);
        Status = _statusfp() & STATUS_MASK;
        ok(Result == Cases[Index].Expected, "_dpcomp(%s) returned %d, expected %d\n",
           Cases[Index].Name, Result, Cases[Index].Expected);
        ok(Status == (Cases[Index].Status & STATUS_MASK), "_dpcomp(%s) left status %#x, expected %#x\n",
           Cases[Index].Name, Status, Cases[Index].Status & STATUS_MASK);
    }

    for (Index = 0; Index < ARRAYSIZE(CasesF); Index++)
    {
        float Left = FloatFromBits(CasesF[Index].Left);
        float Right = FloatFromBits(CasesF[Index].Right);
        unsigned int Status;
        int Result;

        _clearfp();
        Result = CompareF(Left, Right);
        Status = _statusfp() & STATUS_MASK;
        ok(Result == CasesF[Index].Expected, "_fdpcomp(%s) returned %d, expected %d\n",
           CasesF[Index].Name, Result, CasesF[Index].Expected);
        ok(Status == (CasesF[Index].Status & STATUS_MASK), "_fdpcomp(%s) left status %#x, expected %#x\n",
           CasesF[Index].Name, Status, CasesF[Index].Status & STATUS_MASK);
    }
    _clearfp();
}
