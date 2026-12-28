/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for internal floating-point normalization helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

typedef struct _DNORM_CASE
{
    uint64_t Input;
    uint64_t Expected;
    short Result;
    int Error;
} DNORM_CASE;

typedef struct _FDNORM_CASE
{
    uint32_t Input;
    uint32_t Expected;
    short Result;
    int Error;
} FDNORM_CASE;

static const DNORM_CASE DCases[] =
{
    { 0x0000000000000000ULL, 0x0000000000000000ULL, 1, 7 },
    { 0x0000000000000001ULL, 0x0000000000000000ULL, -51, 7 },
    { 0x0000000000000002ULL, 0x0000000000000000ULL, -50, 7 },
    { 0x0000000000008000ULL, 0x0000000000000000ULL, -36, 7 },
    { 0x0000000080000000ULL, 0x0000000000000000ULL, -20, 7 },
    { 0x0000800000000000ULL, 0x0000000000000000ULL, -4, 7 },
    { 0x0001000000000000ULL, 0x0000000000000000ULL, -3, 7 },
    { 0x0002000000000000ULL, 0x0000000000000000ULL, -2, 7 },
    { 0x0004000000000000ULL, 0x0000000000000000ULL, -1, 7 },
    { 0x0008000000000000ULL, 0x0000000000000000ULL, 0, 7 },
    { 0x0005555555555555ULL, 0x0005555555555554ULL, -1, 7 },
    { 0x000fffffffffffffULL, 0x000ffffffffffffeULL, 0, 7 },
    { 0x0010000000000000ULL, 0x0000000000000000ULL, 1, 7 },
    { 0x0010000000000001ULL, 0x0000000000000000ULL, -51, 7 },
    { 0x0010000000000002ULL, 0x0000000000000000ULL, -50, 7 },
    { 0x0010000000008000ULL, 0x0000000000000000ULL, -36, 7 },
    { 0x0010000080000000ULL, 0x0000000000000000ULL, -20, 7 },
    { 0x0010800000000000ULL, 0x0000000000000000ULL, -4, 7 },
    { 0x0011000000000000ULL, 0x0000000000000000ULL, -3, 7 },
    { 0x0012000000000000ULL, 0x0000000000000000ULL, -2, 7 },
    { 0x0014000000000000ULL, 0x0000000000000000ULL, -1, 7 },
    { 0x0018000000000000ULL, 0x0000000000000000ULL, 0, 7 },
    { 0x0015555555555555ULL, 0x0005555555555554ULL, -1, 7 },
    { 0x001fffffffffffffULL, 0x000ffffffffffffeULL, 0, 7 },
    { 0x0020000000000000ULL, 0x0000000000000000ULL, 1, 7 },
    { 0x0020000000000001ULL, 0x0000000000000000ULL, -51, 7 },
    { 0x0020000000000002ULL, 0x0000000000000000ULL, -50, 7 },
    { 0x0020000000008000ULL, 0x0000000000000000ULL, -36, 7 },
    { 0x0020000080000000ULL, 0x0000000000000000ULL, -20, 7 },
    { 0x0020800000000000ULL, 0x0000000000000000ULL, -4, 7 },
    { 0x0021000000000000ULL, 0x0000000000000000ULL, -3, 7 },
    { 0x0022000000000000ULL, 0x0000000000000000ULL, -2, 7 },
    { 0x0024000000000000ULL, 0x0000000000000000ULL, -1, 7 },
    { 0x0028000000000000ULL, 0x0000000000000000ULL, 0, 7 },
    { 0x0025555555555555ULL, 0x0005555555555554ULL, -1, 7 },
    { 0x002fffffffffffffULL, 0x000ffffffffffffeULL, 0, 7 },
    { 0x0030000000000000ULL, 0x0000000000000000ULL, 1, 7 },
    { 0x0030000000000001ULL, 0x0000000000000000ULL, -51, 7 },
    { 0x0030000000000002ULL, 0x0000000000000000ULL, -50, 7 },
    { 0x0030000000008000ULL, 0x0000000000000000ULL, -36, 7 },
    { 0x0030000080000000ULL, 0x0000000000000000ULL, -20, 7 },
    { 0x0030800000000000ULL, 0x0000000000000000ULL, -4, 7 },
    { 0x0031000000000000ULL, 0x0000000000000000ULL, -3, 7 },
    { 0x0032000000000000ULL, 0x0000000000000000ULL, -2, 7 },
    { 0x0034000000000000ULL, 0x0000000000000000ULL, -1, 7 },
    { 0x0038000000000000ULL, 0x0000000000000000ULL, 0, 7 },
    { 0x0035555555555555ULL, 0x0005555555555554ULL, -1, 7 },
    { 0x003fffffffffffffULL, 0x000ffffffffffffeULL, 0, 7 },
    { 0x8000000000000001ULL, 0x8000000000000000ULL, -51, 7 },
    { 0x8008000000000000ULL, 0x8000000000000000ULL, 0, 7 },
    { 0x8010000000000000ULL, 0x8000000000000000ULL, 1, 7 },
    { 0x7fefffffffffffffULL, 0x000ffffffffffffeULL, 0, 7 },
    { 0x7ff0000000000000ULL, 0x0000000000000000ULL, 1, 7 },
    { 0xfff0000000000000ULL, 0x8000000000000000ULL, 1, 7 },
    { 0x7ff8000000000001ULL, 0x0000000000000002ULL, 0, 7 },
#if defined(_M_IX86)
    /* Measured on Windows 11 WoW64: the 32-bit ucrtbase _dnorm of a signaling
       NaN payload quiets it through the x87 load and returns the quiet-NaN
       normalization, like the explicit quiet-NaN rows */
    { 0x7ff0000000000001ULL, 0x0000000000000002ULL, 0, 7 },
#else
    { 0x7ff0000000000001ULL, 0x0000000000000000ULL, -51, 7 },
#endif
};

static const FDNORM_CASE FCases[] =
{
    { 0x00000000U, 0x00000000U, 1, 7 },
    { 0x00000001U, 0x00000000U, -22, 7 },
    { 0x00000002U, 0x00000000U, -21, 7 },
    { 0x00000080U, 0x00000000U, -15, 7 },
    { 0x00008000U, 0x00000000U, -7, 7 },
    { 0x00010000U, 0x00000000U, -6, 7 },
    { 0x00020000U, 0x00000000U, -5, 7 },
    { 0x00200000U, 0x00000000U, -1, 7 },
    { 0x00400000U, 0x00000000U, 0, 7 },
    { 0x00555555U, 0x002aaaaaU, 0, 7 },
    { 0x007fffffU, 0x007ffffeU, 0, 7 },
    { 0x00800000U, 0x00000000U, 1, 7 },
    { 0x00800001U, 0x00000000U, -22, 7 },
    { 0x00800002U, 0x00000000U, -21, 7 },
    { 0x00800080U, 0x00000000U, -15, 7 },
    { 0x00808000U, 0x00000000U, -7, 7 },
    { 0x00810000U, 0x00000000U, -6, 7 },
    { 0x00820000U, 0x00000000U, -5, 7 },
    { 0x00a00000U, 0x00000000U, -1, 7 },
    { 0x00c00000U, 0x00000000U, 0, 7 },
    { 0x00d55555U, 0x002aaaaaU, 0, 7 },
    { 0x00ffffffU, 0x007ffffeU, 0, 7 },
    { 0x01000000U, 0x00000000U, 1, 7 },
    { 0x01000001U, 0x00000000U, -22, 7 },
    { 0x01000002U, 0x00000000U, -21, 7 },
    { 0x01000080U, 0x00000000U, -15, 7 },
    { 0x01008000U, 0x00000000U, -7, 7 },
    { 0x01010000U, 0x00000000U, -6, 7 },
    { 0x01020000U, 0x00000000U, -5, 7 },
    { 0x01200000U, 0x00000000U, -1, 7 },
    { 0x01400000U, 0x00000000U, 0, 7 },
    { 0x01555555U, 0x002aaaaaU, 0, 7 },
    { 0x017fffffU, 0x007ffffeU, 0, 7 },
    { 0x01800000U, 0x00000000U, 1, 7 },
    { 0x01800001U, 0x00000000U, -22, 7 },
    { 0x01800002U, 0x00000000U, -21, 7 },
    { 0x01800080U, 0x00000000U, -15, 7 },
    { 0x01808000U, 0x00000000U, -7, 7 },
    { 0x01810000U, 0x00000000U, -6, 7 },
    { 0x01820000U, 0x00000000U, -5, 7 },
    { 0x01a00000U, 0x00000000U, -1, 7 },
    { 0x01c00000U, 0x00000000U, 0, 7 },
    { 0x01d55555U, 0x002aaaaaU, 0, 7 },
    { 0x01ffffffU, 0x007ffffeU, 0, 7 },
    { 0x80000001U, 0x80000000U, -22, 7 },
    { 0x80400000U, 0x80000000U, 0, 7 },
    { 0x80800000U, 0x80000000U, 1, 7 },
    { 0x7f7fffffU, 0x007ffffeU, 0, 7 },
    { 0x7f800000U, 0x00000000U, 1, 7 },
    { 0xff800000U, 0x80000000U, 1, 7 },
    { 0x7fc00001U, 0x00000002U, 0, 7 },
#if defined(_M_IX86)
    { 0x7f800001U, 0x00000002U, 0, 7 },
#else
    { 0x7f800001U, 0x00000000U, -22, 7 },
#endif
};

static double D(uint64_t Bits)
{
    double Value;
    memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

static float F(uint32_t Bits)
{
    float Value;
    memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

static uint64_t DB(double Value)
{
    uint64_t Bits;
    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

static uint32_t FB(float Value)
{
    uint32_t Bits;
    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

START_TEST(math_norm)
{
    unsigned int i;

    for (i = 0; i < sizeof(DCases) / sizeof(DCases[0]); ++i)
    {
        double Value = D(DCases[i].Input);

        errno = 7;
        ok_eq_int(_dnorm((unsigned short *)&Value), DCases[i].Result);
        ok_eq_hex64(DB(Value), DCases[i].Expected);
        ok_eq_int(errno, DCases[i].Error);
    }

    for (i = 0; i < sizeof(FCases) / sizeof(FCases[0]); ++i)
    {
        float Value = F(FCases[i].Input);

        errno = 7;
        ok_eq_int(_fdnorm((unsigned short *)&Value), FCases[i].Result);
        ok_eq_hex(FB(Value), FCases[i].Expected);
        ok_eq_int(errno, FCases[i].Error);
    }
}
