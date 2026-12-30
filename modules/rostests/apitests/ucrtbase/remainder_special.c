/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for remainder domain error behavior
 * COPYRIGHT:   Copyright 2026 Devin <158243242+devin-ai-integration[bot]@users.noreply.github.com>
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <math.h>
#include <string.h>

static double double_from_bits(unsigned long long bits)
{
    double value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static float float_from_bits(unsigned int bits)
{
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static unsigned long long bits_from_double(double value)
{
    unsigned long long bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static unsigned int bits_from_float(float value)
{
    unsigned int bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

START_TEST(remainder_special)
{
    static const struct
    {
        const char *Name;
        unsigned long long X, Y, Expected;
    } Cases[] =
    {
        { "remainder-zero-zero", 0x0000000000000000ULL, 0x0000000000000000ULL, 0xfff8000000000000ULL },
        { "remainder-max-zero", 0x7fefffffffffffffULL, 0x0000000000000000ULL, 0xfff8000000000000ULL },
    };
    static const struct
    {
        const char *Name;
        unsigned int X, Y, Expected;
    } CasesF[] =
    {
        { "remainderf-zero-zero", 0x00000000U, 0x00000000U, 0xffc00000U },
        { "remainderf-inf-zero", 0x7f800000U, 0x00000000U, 0xffc00000U },
    };
    unsigned int Index;
    SYSTEM_INFO system;

    GetSystemInfo(&system);

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        double X = double_from_bits(Cases[Index].X);
        double Y = double_from_bits(Cases[Index].Y);
        double Result;
        unsigned int Status;
        unsigned long long Expected = system.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL
                                      || system.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64
                                      ? 0x7ff8000000000000ULL : Cases[Index].Expected;

        errno = 0;
        _clearfp();
        Result = remainder(X, Y);
        Status = _statusfp();
        ok(bits_from_double(Result) == Expected,
           "%s bits=%I64x expected=%I64x\n", Cases[Index].Name,
           bits_from_double(Result), Expected);
        ok(errno == EDOM, "%s errno=%d\n", Cases[Index].Name, errno);
        ok(Status == 0x10, "%s status=%x\n", Cases[Index].Name, Status);
    }

    for (Index = 0; Index < ARRAYSIZE(CasesF); Index++)
    {
        float X = float_from_bits(CasesF[Index].X);
        float Y = float_from_bits(CasesF[Index].Y);
        float Result;
        unsigned int Status;
        unsigned int Expected = system.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL
                                ? 0x7fc00000U : CasesF[Index].Expected;

        errno = 0;
        _clearfp();
        Result = remainderf(X, Y);
        Status = _statusfp();
        ok(bits_from_float(Result) == Expected,
           "%s bits=%x expected=%x\n", CasesF[Index].Name,
           bits_from_float(Result), Expected);
        ok(errno == EDOM, "%s errno=%d\n", CasesF[Index].Name, errno);
        ok(Status == 0x10, "%s status=%x\n", CasesF[Index].Name, Status);
    }
}
