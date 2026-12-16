/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for long-double internal math helper variants
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#if defined(_M_IX86) || defined(_M_AMD64)
#define DENORMAL_STATUS _SW_DENORMAL
#else
#define DENORMAL_STATUS 0
#endif
#define STATUS_MASK (_SW_INEXACT | _SW_UNDERFLOW | _SW_OVERFLOW | _SW_ZERODIVIDE | _SW_INVALID | DENORMAL_STATUS)

static double D(uint64_t Bits)
{
    double Value;
    memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

static uint64_t DB(double Value)
{
    uint64_t Bits;
    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

static void CheckLdscale(uint64_t Input, long Exponent, uint64_t Expected, short Class)
{
    long double Value = (long double)D(Input);

    errno = 7;
    ok_eq_int(_ldscale(&Value, Exponent), Class);
    ok_eq_hex64(DB((double)Value), Expected);
    ok_eq_int(errno, 7);
}

static void CheckLdunscale(uint64_t Input, short ExpectedExponent, uint64_t Expected, short Class)
{
    short Exponent = -77;
    long double Value = (long double)D(Input);

    errno = 7;
    ok_eq_int(_ldunscale(&Exponent, &Value), Class);
    ok_eq_int(Exponent, ExpectedExponent);
    ok_eq_hex64(DB((double)Value), Expected);
    ok_eq_int(errno, 7);
}

static void CheckLdpoly(uint64_t Input, int Count, uint64_t Expected, int ExpectedErrno)
{
    static const long double Table[] = {1.0L, 2.0L, 3.0L, 4.0L};
    long double Result;

    errno = 7;
    Result = _ldpoly((long double)D(Input), Table, Count);
    ok_eq_hex64(DB((double)Result), Expected);
    ok_eq_int(errno, ExpectedErrno);
}

static void CheckLdlog(uint64_t Input, int Baseflag, uint64_t Expected, int ExpectedErrno)
{
    long double Result;

    errno = 7;
    Result = _ldlog((long double)D(Input), Baseflag);
    ok_eq_hex64(DB((double)Result), Expected);
    ok_eq_int(errno, ExpectedErrno);
}

static void CheckLdsin(uint64_t Input, unsigned int Quadrant, uint64_t Expected, int ExpectedErrno)
{
    long double Result;

    errno = 7;
    Result = _ldsin((long double)D(Input), Quadrant);
    ok_eq_hex64(DB((double)Result), Expected);
    ok_eq_int(errno, ExpectedErrno);
}

static void CheckLdpcomp(const char *Name, uint64_t LeftBits, uint64_t RightBits, int Expected, unsigned int ExpectedStatus)
{
    long double Left = (long double)D(LeftBits);
    long double Right = (long double)D(RightBits);
    unsigned int Status;
    int Result;

    _clearfp();
    Result = _ldpcomp(Left, Right);
    Status = _statusfp() & STATUS_MASK;
    ok(Result == Expected, "_ldpcomp(%s) returned %d, expected %d\n",
       Name, Result, Expected);
    ok(Status == (ExpectedStatus & STATUS_MASK), "_ldpcomp(%s) left status %#x, expected %#x\n",
       Name, Status, ExpectedStatus & STATUS_MASK);
}

START_TEST(math_internal_longdouble)
{
    CheckLdscale(0x3ff0000000000000ULL, -1074, 0x0000000000000001ULL, -1);
    CheckLdscale(0x3ff0000000000000ULL, 1024, 0x7ff0000000000000ULL, 1);
    CheckLdscale(0x0000000000000001ULL, 1074, 0x3ff0000000000000ULL, -1);
    CheckLdscale(0x7ff8000000000001ULL, 1, 0x7ff8000000000001ULL, 2);

    CheckLdunscale(0x0000000000000001ULL, -1073, 0x3fe0000000000000ULL, -1);
    CheckLdunscale(0xbff0000000000000ULL, 1, 0xbfe0000000000000ULL, -1);
    CheckLdunscale(0x7ff8000000000001ULL, 0, 0x7ff8000000000001ULL, 2);

    CheckLdpoly(0x4000000000000000ULL, 2, 0x4026000000000000ULL, 7);
    CheckLdpoly(0x4000000000000000ULL, 0, 0x3ff0000000000000ULL, 7);
    CheckLdpoly(0x7ff8000000000001ULL, 2, 0x7ff8000000000001ULL, 7);

    CheckLdlog(0x0000000000000000ULL, 0, 0xfff0000000000000ULL, ERANGE);
    CheckLdlog(0xbff0000000000000ULL, 0, 0x7ff8000000000000ULL, EDOM);
    CheckLdlog(0x3ff0000000000000ULL, 0, 0x0000000000000000ULL, 7);
    CheckLdlog(0x4000000000000000ULL, -1, 0x3ff0000000000000ULL, 7);

    CheckLdsin(0x0000000000000000ULL, 0, 0x0000000000000000ULL, 7);
    CheckLdsin(0x8000000000000000ULL, 1, 0x3ff0000000000000ULL, 7);
    CheckLdsin(0x3fe0000000000000ULL, 0, 0x3fdeaee8744b05f0ULL, 7);
    CheckLdsin(0x7ff0000000000000ULL, 0, 0x7ff8000000000000ULL, EDOM);

    CheckLdpcomp("greater", 0x4000000000000000ULL, 0x3ff0000000000000ULL, _FP_GT, 0);
    CheckLdpcomp("signed zeros", 0x8000000000000000ULL, 0x0000000000000000ULL, _FP_EQ, 0);
    CheckLdpcomp("subnormal", 0x0000000000000001ULL, 0x0000000000000000ULL, _FP_GT, _SW_DENORMAL);
    CheckLdpcomp("quiet NaN left", 0x7ff8000000000000ULL, 0x3ff0000000000000ULL, 0, 0);

    _clearfp();
}
