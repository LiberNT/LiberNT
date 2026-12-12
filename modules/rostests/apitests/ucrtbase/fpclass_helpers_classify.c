/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exact floating-point helper classification
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <math.h>
#include <string.h>
typedef struct
{
    const char *Name;
    unsigned long long Bits;
    int Expected;
} DoubleCase;

static const DoubleCase Doubles[] =
{
    { "pzero", 0x0000000000000000ull, 0 },
    { "nzero", 0x8000000000000000ull, 0 },
    { "pdenorm-min", 0x0000000000000001ull, -2 },
    { "ndenorm-min", 0x8000000000000001ull, -2 },
    { "pdenorm-max", 0x000fffffffffffffull, -2 },
    { "ndenorm-max", 0x800fffffffffffffull, -2 },
    { "pnormal-min", 0x0010000000000000ull, -1 },
    { "nnormal-min", 0x8010000000000000ull, -1 },
    { "pone", 0x3ff0000000000000ull, -1 },
    { "none", 0xbff0000000000000ull, -1 },
    { "pnormal-max", 0x7fefffffffffffffull, -1 },
    { "nnormal-max", 0xffefffffffffffffull, -1 },
    { "pinf", 0x7ff0000000000000ull, 1 },
    { "ninf", 0xfff0000000000000ull, 1 },
    { "psnan", 0x7ff0000000000001ull, 2 },
    { "nsnan", 0xfff0000000000001ull, 2 },
    { "psnan-payload", 0x7ff0000000000123ull, 2 },
    { "pqnan", 0x7ff8000000000000ull, 2 },
    { "nqnan", 0xfff8000000000000ull, 2 },
    { "pqnan-payload", 0x7ff8000000000123ull, 2 },
    { "nqnan-payload", 0xfff8000000000123ull, 2 }
};

typedef struct
{
    const char *Name;
    unsigned int Bits;
    int Expected;
} FloatCase;

static const FloatCase Floats[] =
{
    { "pzero", 0x00000000u, 0 },
    { "nzero", 0x80000000u, 0 },
    { "pdenorm-min", 0x00000001u, -2 },
    { "ndenorm-min", 0x80000001u, -2 },
    { "pdenorm-max", 0x007fffffu, -2 },
    { "ndenorm-max", 0x807fffffu, -2 },
    { "pnormal-min", 0x00800000u, -1 },
    { "nnormal-min", 0x80800000u, -1 },
    { "pone", 0x3f800000u, -1 },
    { "none", 0xbf800000u, -1 },
    { "pnormal-max", 0x7f7fffffu, -1 },
    { "nnormal-max", 0xff7fffffu, -1 },
    { "pinf", 0x7f800000u, 1 },
    { "ninf", 0xff800000u, 1 },
    { "psnan", 0x7f800001u, 2 },
    { "nsnan", 0xff800001u, 2 },
    { "psnan-payload", 0x7f800123u, 2 },
    { "pqnan", 0x7fc00000u, 2 },
    { "nqnan", 0xffc00000u, 2 },
    { "pqnan-payload", 0x7fc00123u, 2 },
    { "nqnan-payload", 0xffc00123u, 2 }
};

static double DoubleBits(unsigned long long Value)
{
    double Result;
    memcpy(&Result, &Value, sizeof(Result));
    return Result;
}

static float FloatBits(unsigned int Value)
{
    float Result;
    memcpy(&Result, &Value, sizeof(Result));
    return Result;
}

START_TEST(fphelpers_classify)
{
    size_t i;

    for (i = 0; i < sizeof(Doubles) / sizeof(Doubles[0]); i++)
    {
        double Input = DoubleBits(Doubles[i].Bits);
        long double LongInput = Input;
        int Result;
        int Error;

        errno = 7;
        Result = _dclass(Input);
        Error = errno;
        ok(Result == Doubles[i].Expected, "_dclass %s returned %d expected %d\n", Doubles[i].Name, Result, Doubles[i].Expected);
        ok(Error == 7, "_dclass %s errno %d\n", Doubles[i].Name, Error);

        errno = 7;
        Result = _dtest(&Input);
        Error = errno;
        ok(Result == Doubles[i].Expected, "_dtest %s returned %d expected %d\n", Doubles[i].Name, Result, Doubles[i].Expected);
        ok(Error == 7, "_dtest %s errno %d\n", Doubles[i].Name, Error);

        errno = 7;
        Result = _ldclass(LongInput);
        Error = errno;
        ok(Result == Doubles[i].Expected, "_ldclass %s returned %d expected %d\n", Doubles[i].Name, Result, Doubles[i].Expected);
        ok(Error == 7, "_ldclass %s errno %d\n", Doubles[i].Name, Error);

        errno = 7;
        Result = _ldtest(&LongInput);
        Error = errno;
        ok(Result == Doubles[i].Expected, "_ldtest %s returned %d expected %d\n", Doubles[i].Name, Result, Doubles[i].Expected);
        ok(Error == 7, "_ldtest %s errno %d\n", Doubles[i].Name, Error);
    }

    for (i = 0; i < sizeof(Floats) / sizeof(Floats[0]); i++)
    {
        float Input = FloatBits(Floats[i].Bits);
        int Result;
        int Error;

        errno = 7;
        Result = _fdclass(Input);
        Error = errno;
        ok(Result == Floats[i].Expected, "_fdclass %s returned %d expected %d\n", Floats[i].Name, Result, Floats[i].Expected);
        ok(Error == 7, "_fdclass %s errno %d\n", Floats[i].Name, Error);

        errno = 7;
        Result = _fdtest(&Input);
        Error = errno;
        ok(Result == Floats[i].Expected, "_fdtest %s returned %d expected %d\n", Floats[i].Name, Result, Floats[i].Expected);
        ok(Error == 7, "_fdtest %s errno %d\n", Floats[i].Name, Error);

#ifndef _M_IX86
        errno = 7;
        Result = _finitef(Input);
        Error = errno;
        ok(Result == (((Floats[i].Bits >> 23) & 0xff) != 0xff), "_finitef %s returned %d\n", Floats[i].Name, Result);
        ok(Error == 7, "_finitef %s errno %d\n", Floats[i].Name, Error);
#endif

#ifdef _M_X64
        errno = 7;
        Result = _isnanf(Input);
        Error = errno;
        ok(Result == ((((Floats[i].Bits >> 23) & 0xff) == 0xff) && (Floats[i].Bits & 0x007fffffu)), "_isnanf %s returned %d\n", Floats[i].Name, Result);
        ok(Error == 7, "_isnanf %s errno %d\n", Floats[i].Name, Error);
#endif
    }
}
