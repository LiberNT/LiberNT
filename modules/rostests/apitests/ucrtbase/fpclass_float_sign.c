/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Float sign manipulation bit behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <math.h>
#include <string.h>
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

static float FloatBits(unsigned int Value)
{
    float Result;
    memcpy(&Result, &Value, sizeof(Result));
    return Result;
}

static unsigned int FloatUnbits(float Value)
{
    unsigned int Result;
    memcpy(&Result, &Value, sizeof(Result));
    return Result;
}

START_TEST(fphelpers_float_sign)
{
    size_t i;
    size_t j;

    for (i = 0; i < sizeof(Floats) / sizeof(Floats[0]); i++)
    {
        float Input = FloatBits(Floats[i].Bits);
        unsigned int Expected = Floats[i].Bits ^ 0x80000000u;
        unsigned int Result;
        int Error;

#if defined(_M_IX86)
        /* Measured on Windows 11 WoW64: the 32-bit ucrtbase quiets a signaling
           NaN input through the x87 load, setting the quiet bit of the result */
        if ((Floats[i].Bits & 0x7f800000u) == 0x7f800000u &&
            !(Floats[i].Bits & 0x00400000u) && (Floats[i].Bits & 0x003fffffu))
            Expected |= 0x00400000u;
#endif

        errno = 7;
        Result = FloatUnbits(_chgsignf(Input));
        Error = errno;
        ok(Result == Expected, "_chgsignf %s returned %x expected %x\n", Floats[i].Name, Result, Expected);
        ok(Error == 7, "_chgsignf %s errno %d\n", Floats[i].Name, Error);
    }

    for (i = 0; i < sizeof(Floats) / sizeof(Floats[0]); i += 4)
    {
        for (j = 0; j < sizeof(Floats) / sizeof(Floats[0]); j += 5)
        {
            float Input = FloatBits(Floats[i].Bits);
            float Sign = FloatBits(Floats[j].Bits);
            unsigned int Expected = (Floats[i].Bits & 0x7fffffffu) | (Floats[j].Bits & 0x80000000u);
            unsigned int Result;
            int Error;

#if defined(_M_IX86)
            if ((Floats[i].Bits & 0x7f800000u) == 0x7f800000u &&
                !(Floats[i].Bits & 0x00400000u) && (Floats[i].Bits & 0x003fffffu))
                Expected |= 0x00400000u;
#endif

            errno = 7;
            Result = FloatUnbits(_copysignf(Input, Sign));
            Error = errno;
            ok(Result == Expected, "_copysignf %s/%s returned %x expected %x\n", Floats[i].Name, Floats[j].Name, Result, Expected);
            ok(Error == 7, "_copysignf %s/%s errno %d\n", Floats[i].Name, Floats[j].Name, Error);
        }
    }
}
