/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _atodbl and _atoflt_l
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <math.h>

typedef struct { double x; } TEST_CRT_DOUBLE;
typedef struct { float f; } TEST_CRT_FLOAT;
typedef int (__cdecl *PFN_ATODBL)(TEST_CRT_DOUBLE *, const char *);
typedef int (__cdecl *PFN_ATOFLT_L)(TEST_CRT_FLOAT *, const char *, void *);

typedef struct _ATODBL_CASE {
    const char *Input;
    int Status;
    double Expected;
} ATODBL_CASE;

typedef struct _ATOFLT_CASE {
    const char *Input;
    int Status;
    float Expected;
} ATOFLT_CASE;

static const ATODBL_CASE DoubleCases[] =
{
    { "0", 0, 0.0 },
    { "-0", 0, -0.0 },
    { " \t\r\n42.5", 0, 42.5 },
    { " -42.25x", 0, -42.25 },
    { "abc", 0, 0.0 },
    { ".5", 0, 0.5 },
    { "1e3", 0, 1000.0 },
    { "1E-3", 0, 0.001 },
    { "1.7976931348623157e308", 0, 1.7976931348623157e308 },
    { "1e309", 3, (1.0/0.0) },
    { "-1e309", 3, -(1.0/0.0) },
    { "1e-324", 4, 0.0 },
    { "1e-308", 4, 1e-308 },
    { "-1e-308", 4, -1e-308 },
    { "2.2250738585072014e-308", 0, 2.2250738585072014e-308 },
};

static const ATOFLT_CASE FloatCases[] =
{
    { "0", 0, 0.0f },
    { "-0", 0, -0.0f },
    { " \t\r\n42.5", 0, 42.5f },
    { " -42.25x", 0, -42.25f },
    { "abc", 0, 0.0f },
    { ".5", 0, 0.5f },
    { "1e3", 0, 1000.0f },
    { "1E-3", 0, 0.001f },
    { "3.402823466e38", 0, 3.402823466e38f },
    { "1e39", 3, (1.0f/0.0f) },
    { "-1e39", 3, -(1.0f/0.0f) },
    { "1e-46", 4, 0.0f },
    { "1e-39", 4, 1e-39f },
    { "-1e-39", 4, -1e-39f },
    { "1.175494351e-38", 0, 1.175494351e-38f },
};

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

START_TEST(_atodbl)
{
    HMODULE Msvcrt = GetModuleHandleA("msvcrt.dll");
    PFN_ATODBL p_atodbl = (PFN_ATODBL)GetProcAddress(Msvcrt, "_atodbl");
    PFN_ATOFLT_L p_atoflt_l = (PFN_ATOFLT_L)GetProcAddress(Msvcrt, "_atoflt_l");

    ok(p_atodbl != NULL, "_atodbl is not exported\n");
    ok(p_atoflt_l != NULL, "_atoflt_l is not exported\n");
    if (!p_atodbl || !p_atoflt_l)
        return;

    for (unsigned int i = 0; i < ARRAY_SIZE(DoubleCases); i++)
    {
        TEST_CRT_DOUBLE Result;
        int Status;

        memset(&Result, 0xa5, sizeof(Result));
        Status = p_atodbl(&Result, (char *)DoubleCases[i].Input);
        ok(Status == DoubleCases[i].Status,
           "double case %u status %d, expected %d\n", i + 1, Status, DoubleCases[i].Status);
        ok(DoubleBits(Result.x) == DoubleBits(DoubleCases[i].Expected),
           "double case %u bits %I64x, expected %I64x\n",
           i + 1, DoubleBits(Result.x), DoubleBits(DoubleCases[i].Expected));
    }

    for (unsigned int i = 0; i < ARRAY_SIZE(FloatCases); i++)
    {
        TEST_CRT_FLOAT Result;
        int Status;

        memset(&Result, 0xa5, sizeof(Result));
        Status = p_atoflt_l(&Result, (char *)FloatCases[i].Input, NULL);
        ok(Status == FloatCases[i].Status,
           "float case %u status %d, expected %d\n", i + 1, Status, FloatCases[i].Status);
        ok(FloatBits(Result.f) == FloatBits(FloatCases[i].Expected),
           "float case %u bits %x, expected %x\n",
           i + 1, FloatBits(Result.f), FloatBits(FloatCases[i].Expected));
    }
}
