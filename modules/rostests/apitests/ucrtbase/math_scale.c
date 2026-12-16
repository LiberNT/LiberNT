/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for internal floating-point scaling helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#ifdef _WIN64
/* NaN payloads propagate unchanged through the 64-bit CRT helpers. */
#define DNANQ1 0x7ff0000000000001ULL
#define FPNANQ1 0x7f800001U
#else
/* The 32-bit CRT arithmetic quiets NaN payloads on propagation. */
#define DNANQ1 0x7ff8000000000001ULL
#define FPNANQ1 0x7fc00001U
#endif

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

static void CheckDscale(uint64_t Input, long Exponent, uint64_t Expected, short Class)
{
    double Value = D(Input);

    errno = 7;
    ok_eq_int(_dscale(&Value, Exponent), Class);
    ok_eq_hex64(DB(Value), Expected);
    ok_eq_int(errno, 7);
}

static void CheckFdscale(uint32_t Input, long Exponent, uint32_t Expected, short Class)
{
    float Value = F(Input);

    errno = 7;
    ok_eq_int(_fdscale(&Value, Exponent), Class);
    ok_eq_hex(FB(Value), Expected);
    ok_eq_int(errno, 7);
}

START_TEST(math_scale)
{
    short Exponent = -77;
    double DValue;
    float FValue;

    CheckDscale(0x0000000000000000ULL, -1074, 0x0000000000000000ULL, 0);
    CheckDscale(0x8000000000000000ULL, 1024, 0x8000000000000000ULL, 0);
    CheckDscale(0x3ff0000000000000ULL, -1074, 0x0000000000000001ULL, -1);
    CheckDscale(0x3ff0000000000000ULL, -1075, 0x0000000000000000ULL, 0);
    CheckDscale(0x3ff0000000000000ULL, 1024, 0x7ff0000000000000ULL, 1);
    CheckDscale(0x0000000000000001ULL, 1074, 0x3ff0000000000000ULL, -1);
    CheckDscale(0x3fe0000000000000ULL, 1, 0x3ff0000000000000ULL, -1);
    CheckDscale(0x7fefffffffffffffULL, 1, 0x7ff0000000000000ULL, 1);
    CheckDscale(0x7ff0000000000000ULL, -1, 0x7ff0000000000000ULL, 1);
    CheckDscale(0xfff0000000000000ULL, 1, 0xfff0000000000000ULL, 1);
    CheckDscale(0x7ff8000000000001ULL, 1, 0x7ff8000000000001ULL, 2);
    CheckDscale(0x7ff0000000000001ULL, 1, DNANQ1, 2);

    /* Exponents near the long integer extremes flush without overflow. */
    CheckDscale(0x0010000000000000ULL, LONG_MIN, 0x0000000000000000ULL, 0);
    CheckDscale(0x8010000000000000ULL, LONG_MIN, 0x8000000000000000ULL, 0);
    CheckDscale(0x0000000000000001ULL, LONG_MIN, 0x0000000000000000ULL, 0);
    CheckDscale(0x8000000000000001ULL, LONG_MIN, 0x8000000000000000ULL, 0);
    CheckDscale(0x3ff0000000000000ULL, LONG_MIN, 0x0000000000000000ULL, 0);
    CheckDscale(0x0000000000000001ULL, LONG_MAX, 0x7ff0000000000000ULL, 1);
    CheckDscale(0x8000000000000001ULL, LONG_MAX, 0xfff0000000000000ULL, 1);
    CheckDscale(0x3ff0000000000000ULL, LONG_MAX, 0x7ff0000000000000ULL, 1);

    CheckFdscale(0x00000000U, -149, 0x00000000U, 0);
    CheckFdscale(0x80000000U, 128, 0x80000000U, 0);
    CheckFdscale(0x3f800000U, -149, 0x00000001U, -1);
    CheckFdscale(0x3f800000U, -150, 0x00000000U, 0);
    CheckFdscale(0x3f800000U, 128, 0x7f800000U, 1);
    CheckFdscale(0x00000001U, 149, 0x3f800000U, -1);
    CheckFdscale(0x7f7fffffU, 1, 0x7f800000U, 1);
    CheckFdscale(0x7f800000U, -1, 0x7f800000U, 1);
    CheckFdscale(0x7fc00001U, 1, 0x7fc00001U, 2);
    CheckFdscale(0x7f800001U, 1, FPNANQ1, 2);

    CheckFdscale(0x00800000U, LONG_MIN, 0x00000000U, 0);
    CheckFdscale(0x80800000U, LONG_MIN, 0x80000000U, 0);
    CheckFdscale(0x00000001U, LONG_MIN, 0x00000000U, 0);
    CheckFdscale(0x80000001U, LONG_MIN, 0x80000000U, 0);
    CheckFdscale(0x3f800000U, LONG_MIN, 0x00000000U, 0);
    CheckFdscale(0x00000001U, LONG_MAX, 0x7f800000U, 1);
    CheckFdscale(0x80000001U, LONG_MAX, 0xff800000U, 1);
    CheckFdscale(0x3f800000U, LONG_MAX, 0x7f800000U, 1);

    /*
     * The scaling helpers round to nearest, ties to even, regardless of
     * the rounding mode in the floating-point control word.
     */
    {
        static const struct { unsigned int Mode; const char *Name; } Modes[] =
        {
            { _RC_NEAR, "near" },
            { _RC_DOWN, "down" },
            { _RC_UP, "up" },
            { _RC_CHOP, "chop" },
        };
        unsigned int Original = _controlfp(0, 0);
        int i;

        for (i = 0; i < 4; i++)
        {
            _controlfp(Modes[i].Mode, _MCW_RC);
            CheckDscale(0x3ff0000000000000ULL, -1075, 0x0000000000000000ULL, 0);
            CheckDscale(0xbff0000000000000ULL, -1075, 0x8000000000000000ULL, 0);
            CheckDscale(0x3ff0000000000000ULL, -1076, 0x0000000000000000ULL, 0);
            CheckDscale(0x3ff0000000000001ULL, -1075, 0x0000000000000001ULL, -1);
            CheckDscale(0xbff0000000000001ULL, -1075, 0x8000000000000001ULL, -1);
            CheckDscale(0x3ff0000000000000ULL, 1024, 0x7ff0000000000000ULL, 1);
            CheckFdscale(0x3f800000U, -150, 0x00000000U, 0);
            CheckFdscale(0xbf800000U, -150, 0x80000000U, 0);
            CheckFdscale(0x3f800001U, -150, 0x00000001U, -1);
            CheckFdscale(0xbf800001U, -150, 0x80000001U, -1);
        }
        _controlfp(Original, _MCW_RC);
    }

    errno = 7;
    DValue = D(0x0000000000000000ULL);
    ok_eq_int(_dunscale(&Exponent, &DValue), 0);
    ok_eq_int(Exponent, 0);
    ok_eq_hex64(DB(DValue), 0x0000000000000000ULL);
    ok_eq_int(errno, 7);

    errno = 7;
    Exponent = -77;
    DValue = D(0x8000000000000000ULL);
    ok_eq_int(_dunscale(&Exponent, &DValue), 0);
    ok_eq_int(Exponent, 0);
    ok_eq_hex64(DB(DValue), 0x8000000000000000ULL);
    ok_eq_int(errno, 7);

    errno = 7;
    Exponent = -77;
    DValue = D(0x0000000000000001ULL);
    ok_eq_int(_dunscale(&Exponent, &DValue), -1);
    ok_eq_int(Exponent, -1073);
    ok_eq_hex64(DB(DValue), 0x3fe0000000000000ULL);
    ok_eq_int(errno, 7);

    errno = 7;
    Exponent = -77;
    DValue = D(0x0010000000000000ULL);
    ok_eq_int(_dunscale(&Exponent, &DValue), -1);
    ok_eq_int(Exponent, -1021);
    ok_eq_hex64(DB(DValue), 0x3fe0000000000000ULL);

    errno = 7;
    Exponent = -77;
    DValue = D(0xbff0000000000000ULL);
    ok_eq_int(_dunscale(&Exponent, &DValue), -1);
    ok_eq_int(Exponent, 1);
    ok_eq_hex64(DB(DValue), 0xbfe0000000000000ULL);

    errno = 7;
    Exponent = -77;
    DValue = D(0x7fefffffffffffffULL);
    ok_eq_int(_dunscale(&Exponent, &DValue), -1);
    ok_eq_int(Exponent, 1024);
    ok_eq_hex64(DB(DValue), 0x3fefffffffffffffULL);

    errno = 7;
    Exponent = -77;
    DValue = D(0xfff0000000000000ULL);
    ok_eq_int(_dunscale(&Exponent, &DValue), 1);
    ok_eq_int(Exponent, 0);
    ok_eq_hex64(DB(DValue), 0xfff0000000000000ULL);
    ok_eq_int(errno, 7);

    errno = 7;
    Exponent = -77;
    DValue = D(0xfff8000000000001ULL);
    ok_eq_int(_dunscale(&Exponent, &DValue), 2);
    ok_eq_int(Exponent, 0);
    ok_eq_hex64(DB(DValue), 0xfff8000000000001ULL);
    ok_eq_int(errno, 7);

    errno = 7;
    Exponent = -77;
    FValue = F(0x00000001U);
    ok_eq_int(_fdunscale(&Exponent, &FValue), -1);
    ok_eq_int(Exponent, -148);
    ok_eq_hex(FB(FValue), 0x3f000000U);

    errno = 7;
    Exponent = -77;
    FValue = F(0x00800000U);
    ok_eq_int(_fdunscale(&Exponent, &FValue), -1);
    ok_eq_int(Exponent, -125);
    ok_eq_hex(FB(FValue), 0x3f000000U);

    errno = 7;
    Exponent = -77;
    FValue = F(0xff800000U);
    ok_eq_int(_fdunscale(&Exponent, &FValue), 1);
    ok_eq_int(Exponent, 0);
    ok_eq_hex(FB(FValue), 0xff800000U);
    ok_eq_int(errno, 7);

    errno = 7;
    Exponent = -77;
    FValue = F(0x7f800001U);
    ok_eq_int(_fdunscale(&Exponent, &FValue), 2);
    ok_eq_int(Exponent, 0);
    ok_eq_hex(FB(FValue), FPNANQ1);
    ok_eq_int(errno, 7);
}
