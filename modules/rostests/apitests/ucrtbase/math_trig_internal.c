/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for internal sine helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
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

static void CheckDsin(uint64_t Input, unsigned int Quadrant, uint64_t Expected, int ExpectedErrno)
{
    double Result;

    errno = 7;
    Result = _dsin(D(Input), Quadrant);
    ok_eq_hex64(DB(Result), Expected);
    ok_eq_int(errno, ExpectedErrno);
}

static void CheckFdsin(uint32_t Input, unsigned int Quadrant, uint32_t Expected, int ExpectedErrno)
{
    float Result;

    errno = 7;
    Result = _fdsin(F(Input), Quadrant);
    ok_eq_hex(FB(Result), Expected);
    ok_eq_int(errno, ExpectedErrno);
}

START_TEST(math_trig_internal)
{
    CheckDsin(0x0000000000000000ULL, 0, 0x0000000000000000ULL, 7);
    CheckDsin(0x0000000000000000ULL, 1, 0x3ff0000000000000ULL, 7);
    CheckDsin(0x0000000000000000ULL, 2, 0x8000000000000000ULL, 7);
    CheckDsin(0x0000000000000000ULL, 3, 0xbff0000000000000ULL, 7);
    CheckDsin(0x8000000000000000ULL, 0, 0x8000000000000000ULL, 7);
    CheckDsin(0x8000000000000000ULL, 1, 0x3ff0000000000000ULL, 7);
    CheckDsin(0x8000000000000000ULL, 2, 0x0000000000000000ULL, 7);
    CheckDsin(0x8000000000000000ULL, 3, 0xbff0000000000000ULL, 7);

    CheckDsin(0x3fe0000000000000ULL, 0, 0x3fdeaee8744b05f0ULL, 7);
    CheckDsin(0x3fe0000000000000ULL, 1, 0x3fec1528065b7d50ULL, 7);
    CheckDsin(0x3fe0000000000000ULL, 2, 0xbfdeaee8744b05f0ULL, 7);
    CheckDsin(0x3fe0000000000000ULL, 3, 0xbfec1528065b7d50ULL, 7);
    CheckDsin(0x3ff0000000000000ULL, 4, 0x3feaed548f090ceeULL, 7);
    CheckDsin(0x4000000000000000ULL, 100, 0x3fed18f6ead1b446ULL, 7);

    CheckDsin(0x7ff0000000000000ULL, 0, 0x7ff8000000000000ULL, EDOM);
    CheckDsin(0xfff0000000000000ULL, 3, 0x7ff8000000000000ULL, EDOM);
    CheckDsin(0x7ff8000000000001ULL, 0, 0x7ff8000000000001ULL, 7);
    CheckDsin(0xfff8000000000001ULL, 2, 0xfff8000000000001ULL, 7);
    CheckDsin(0x7ff0000000000001ULL, 1, DNANQ1, 7);

    CheckFdsin(0x00000000U, 0, 0x00000000U, 7);
    CheckFdsin(0x00000000U, 1, 0x3f800000U, 7);
    CheckFdsin(0x00000000U, 2, 0x80000000U, 7);
    CheckFdsin(0x00000000U, 3, 0xbf800000U, 7);
    CheckFdsin(0x80000000U, 0, 0x80000000U, 7);
    CheckFdsin(0x80000000U, 2, 0x00000000U, 7);
    CheckFdsin(0x3f000000U, 0, 0x3ef57744U, 7);
    CheckFdsin(0x3f800000U, 4, 0x3f576aa4U, 7);
    CheckFdsin(0x40000000U, 100, 0x3f68c7b7U, 7);
    CheckFdsin(0x7f800000U, 0, 0x7fc00000U, EDOM);
    CheckFdsin(0xff800000U, 3, 0x7fc00000U, EDOM);
    CheckFdsin(0x7fc00001U, 0, 0x7fc00001U, 7);
    CheckFdsin(0x7f800001U, 1, FPNANQ1, 7);
}
