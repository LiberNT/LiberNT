/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for internal floating-point exponential helpers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

/* Signaling-NaN payload expectations. The first-argument rows construct the
   input object bitwise. Black-box validation shows that the amd64 reference
   returns the raw payload, while the i386 reference returns the quieted
   payload even for that bitwise input. */
#ifdef _M_AMD64
#define DSNAN_BITS 0x7ff0000000000001ULL
#define FSNAN_BITS 0x7f800001U
#else
#define DSNAN_BITS 0x7ff8000000000001ULL
#define FSNAN_BITS 0x7fc00001U
#endif
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

typedef struct _DEXP_CASE
{
    uint64_t Input;
    uint64_t Y;
    long Eoff;
    uint64_t Expected;
    short Result;
    int Error;
} DEXP_CASE;

typedef struct _FDEXP_CASE
{
    uint32_t Input;
    uint32_t Y;
    long Eoff;
    uint32_t Expected;
    short Result;
    int Error;
} FDEXP_CASE;

static const DEXP_CASE DCases[] =
{
    { 0x0000000000000000ULL, 0x3ff0000000000000ULL, -3000, 0x0000000000000000ULL, 0, 34 },
    { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, -3000, 0x0000000000000000ULL, 0, 34 },
    { 0xbff0000000000000ULL, 0x3fe0000000000000ULL, -3000, 0x0000000000000000ULL, 0, 34 },
    { 0x0000000000000000ULL, 0x3ff0000000000000ULL, -1075, 0x0000000000000000ULL, 0, 34 },
    { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, -1075, 0x0000000000000001ULL, -1, 7 },
    { 0xbff0000000000000ULL, 0x3fe0000000000000ULL, -1075, 0x0000000000000000ULL, 0, 34 },
    { 0x0000000000000000ULL, 0x3ff0000000000000ULL, -1074, 0x0000000000000001ULL, -1, 7 },
    { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, -1074, 0x0000000000000003ULL, -1, 7 },
    { 0xbff0000000000000ULL, 0x3fe0000000000000ULL, -1074, 0x0000000000000000ULL, 0, 34 },
    { 0x0000000000000000ULL, 0x3ff0000000000000ULL, -1022, 0x0010000000000000ULL, -1, 7 },
    { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, -1022, 0x0025bf0a8b145769ULL, -1, 7 },
    { 0xbff0000000000000ULL, 0x3fe0000000000000ULL, -1022, 0x0002f16ac6c59de7ULL, -1, 7 },
    { 0x0000000000000000ULL, 0x3ff0000000000000ULL, -100, 0x39b0000000000000ULL, -1, 7 },
    { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, -100, 0x39c5bf0a8b145769ULL, -1, 7 },
    { 0xbff0000000000000ULL, 0x3fe0000000000000ULL, -100, 0x39878b56362cef38ULL, -1, 7 },
    { 0x0000000000000000ULL, 0x3ff0000000000000ULL, -1, 0x3fe0000000000000ULL, -1, 7 },
    { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, -1, 0x3ff5bf0a8b145769ULL, -1, 7 },
    { 0xbff0000000000000ULL, 0x3fe0000000000000ULL, -1, 0x3fb78b56362cef38ULL, -1, 7 },
    { 0x0000000000000000ULL, 0x3ff0000000000000ULL, 0, 0x3ff0000000000000ULL, -1, 7 },
    { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, 0, 0x4005bf0a8b145769ULL, -1, 7 },
    { 0xbff0000000000000ULL, 0x3fe0000000000000ULL, 0, 0x3fc78b56362cef38ULL, -1, 7 },
    { 0x0000000000000000ULL, 0x3ff0000000000000ULL, 1, 0x4000000000000000ULL, -1, 7 },
    { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, 1, 0x4015bf0a8b145769ULL, -1, 7 },
    { 0xbff0000000000000ULL, 0x3fe0000000000000ULL, 1, 0x3fd78b56362cef38ULL, -1, 7 },
    { 0x0000000000000000ULL, 0x3ff0000000000000ULL, 100, 0x4630000000000000ULL, -1, 7 },
    { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, 100, 0x4645bf0a8b145769ULL, -1, 7 },
    { 0xbff0000000000000ULL, 0x3fe0000000000000ULL, 100, 0x46078b56362cef38ULL, -1, 7 },
    { 0x0000000000000000ULL, 0x3ff0000000000000ULL, 1023, 0x7fe0000000000000ULL, -1, 7 },
    { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, 1023, 0x7ff0000000000000ULL, 1, 34 },
    { 0xbff0000000000000ULL, 0x3fe0000000000000ULL, 1023, 0x7fb78b56362cef38ULL, -1, 7 },
    { 0x0000000000000000ULL, 0x3ff0000000000000ULL, 1024, 0x7ff0000000000000ULL, 1, 34 },
    { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, 1024, 0x7ff0000000000000ULL, 1, 34 },
    { 0xbff0000000000000ULL, 0x3fe0000000000000ULL, 1024, 0x7fc78b56362cef38ULL, -1, 7 },
    { 0x0000000000000000ULL, 0x3ff0000000000000ULL, 3000, 0x7ff0000000000000ULL, 1, 34 },
    { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, 3000, 0x7ff0000000000000ULL, 1, 34 },
    { 0xbff0000000000000ULL, 0x3fe0000000000000ULL, 3000, 0x7ff0000000000000ULL, 1, 34 },
    { 0x0000000000000001ULL, 0x0000000000000001ULL, 0, 0x0000000000000001ULL, -1, 7 },
    { 0x7fefffffffffffffULL, 0x7fefffffffffffffULL, 0, 0x7ff0000000000000ULL, 1, 34 },
    { 0x7ff0000000000000ULL, 0x3ff0000000000000ULL, 0, 0x7ff0000000000000ULL, 1, 7 },
    { 0x3ff0000000000000ULL, 0x7ff0000000000000ULL, 0, 0x7ff0000000000000ULL, 1, 7 },
    { 0x7ff8000000000001ULL, 0x3ff0000000000000ULL, 0, 0x7ff8000000000001ULL, 2, 7 },
    { 0x3ff0000000000000ULL, 0x7ff8000000000001ULL, 0, 0x7ff8000000000001ULL, 2, 7 },
    { 0x7ff0000000000001ULL, 0x3ff0000000000000ULL, 0, DSNAN_BITS, 2, 7 },
    { 0x3ff0000000000000ULL, 0x7ff0000000000001ULL, 0, DSNAN_BITS, 2, 7 },
    /* range rescue: the unscaled exponential overflows or underflows the
       representable range, but scaling or the factor brings the final
       result back into range. Measured bit-exact on Windows 11, amd64
       and WoW64 identical. */
    { 0x4086300000000000ULL, 0x3ff0000000000000ULL, -100, 0x79b3e21a464507f9ULL, -1, 7 },
    { 0x4086080000000000ULL, 0x3ff0000000000000ULL, -5, 0x7f3125fee944f2c3ULL, -1, 7 },
    { 0x4086300000000000ULL, 0x3ff0000000000000ULL, 100, 0x7ff0000000000000ULL, 1, 34 },
    { 0x4086300000000000ULL, 0x3ff0000000000000ULL, 0, 0x7ff0000000000000ULL, 1, 34 },
    { 0xc087400000000000ULL, 0x3ff0000000000000ULL, 60, 0x0098d858a043f397ULL, -1, 7 },
    { 0xc087480000000000ULL, 0x3ff0000000000000ULL, 0, 0x0000000000000001ULL, -1, 7 },
    { 0xc087480000000000ULL, 0x3ff0000000000000ULL, -100, 0x0000000000000000ULL, 0, 34 },
    { 0x4086300000000000ULL, 0x01a56e1fc2f8f359ULL, 0, 0x41aaa19c693b7ac7ULL, -1, 7 },
    { 0x4086300000000000ULL, 0x3fe0000000000000ULL, -100, 0x79a3e21a464507f9ULL, -1, 7 },
    { 0x4086300000000000ULL, 0xbff0000000000000ULL, -100, 0xf9b3e21a464507f9ULL, -1, 7 },
    { 0x4085e00000000000ULL, 0x0000000000000000ULL, -50, 0x0000000000000000ULL, 0, 7 },
    /* Centered-mantissa factor rounding, extreme scale arithmetic and the
       signed saturated-input rows measured on Windows 11. */
    { 0x3fe0000000000000ULL, 0x7fefffffffffffffULL, -1, 0x7fea61298e1e069bULL, -1, 7 },
    { 0x3fe0000000000000ULL, 0x7fefffffffffffffULL, 0, 0x7ff0000000000000ULL, 1, 34 },
    { 0x3fe0000000000000ULL, 0x7fefffffffffffffULL, -2, 0x7fda61298e1e069bULL, -1, 7 },
    { 0xbff0000000000000ULL, 0x0000000000000001ULL, 1022, 0x3ca0000000000000ULL, -1, 7 },
    { 0xbff0000000000000ULL, 0x0000000000000001ULL, 1021, 0x3c90000000000000ULL, -1, 7 },
    { 0xbff0000000000000ULL, 0x0000000000000001ULL, 1023, 0x3cb0000000000000ULL, -1, 7 },
    { 0xbff0000000000000ULL, 0x8000000000000001ULL, 1022, 0xbca0000000000000ULL, -1, 7 },
    { 0xbff0000000000000ULL, 0x3ff0000000000000ULL, -2147483647, 0x0000000000000000ULL, 0, 34 },
    { 0xbff0000000000000ULL, 0xbff0000000000000ULL, -2147483647, 0x8000000000000000ULL, 0, 34 },
    { 0x41a0000000000000ULL, 0x0000000000000000ULL, 0, 0x0000000000000000ULL, 0, 7 },
    { 0x41a0000000000000ULL, 0x8000000000000000ULL, 0, 0x8000000000000000ULL, 0, 7 },
    { 0x41a0000000000000ULL, 0x3ff0000000000000ULL, 0, 0x7ff0000000000000ULL, 1, 34 },
    { 0x41a0000000000000ULL, 0xbff0000000000000ULL, 0, 0xfff0000000000000ULL, 1, 34 },
    { 0xc1a0000000000000ULL, 0x3ff0000000000000ULL, 0, 0x0000000000000000ULL, 0, 7 },
    { 0xc1a0000000000000ULL, 0xbff0000000000000ULL, 0, 0x8000000000000000ULL, 0, 7 },
    { 0x41a0000000000000ULL, 0x3ff0000000000000ULL, -387270501, 0x7ff0000000000000ULL, 1, 34 },
    { 0xc1a0000000000000ULL, 0x3ff0000000000000ULL, 387270501, 0x0000000000000000ULL, 0, 7 },
};

static const FDEXP_CASE FCases[] =
{
    { 0x00000000U, 0x3f800000U, -3000, 0x00000000U, 0, 34 },
    { 0x3f800000U, 0x3f800000U, -3000, 0x00000000U, 0, 34 },
    { 0xbf800000U, 0x3f000000U, -3000, 0x00000000U, 0, 34 },
    { 0x00000000U, 0x3f800000U, -1075, 0x00000000U, 0, 34 },
    { 0x3f800000U, 0x3f800000U, -1075, 0x00000000U, 0, 34 },
    { 0xbf800000U, 0x3f000000U, -1075, 0x00000000U, 0, 34 },
    { 0x00000000U, 0x3f800000U, -1074, 0x00000000U, 0, 34 },
    { 0x3f800000U, 0x3f800000U, -1074, 0x00000000U, 0, 34 },
    { 0xbf800000U, 0x3f000000U, -1074, 0x00000000U, 0, 34 },
    { 0x00000000U, 0x3f800000U, -1022, 0x00000000U, 0, 34 },
    { 0x3f800000U, 0x3f800000U, -1022, 0x00000000U, 0, 34 },
    { 0xbf800000U, 0x3f000000U, -1022, 0x00000000U, 0, 34 },
    { 0x00000000U, 0x3f800000U, -100, 0x0d800000U, -1, 7 },
    { 0x3f800000U, 0x3f800000U, -100, 0x0e2df854U, -1, 7 },
    { 0xbf800000U, 0x3f000000U, -100, 0x0c3c5ab2U, -1, 7 },
    { 0x00000000U, 0x3f800000U, -1, 0x3f000000U, -1, 7 },
    { 0x3f800000U, 0x3f800000U, -1, 0x3fadf854U, -1, 7 },
    { 0xbf800000U, 0x3f000000U, -1, 0x3dbc5ab2U, -1, 7 },
    { 0x00000000U, 0x3f800000U, 0, 0x3f800000U, -1, 7 },
    { 0x3f800000U, 0x3f800000U, 0, 0x402df854U, -1, 7 },
    { 0xbf800000U, 0x3f000000U, 0, 0x3e3c5ab2U, -1, 7 },
    { 0x00000000U, 0x3f800000U, 1, 0x40000000U, -1, 7 },
    { 0x3f800000U, 0x3f800000U, 1, 0x40adf854U, -1, 7 },
    { 0xbf800000U, 0x3f000000U, 1, 0x3ebc5ab2U, -1, 7 },
    { 0x00000000U, 0x3f800000U, 100, 0x71800000U, -1, 7 },
    { 0x3f800000U, 0x3f800000U, 100, 0x722df854U, -1, 7 },
    { 0xbf800000U, 0x3f000000U, 100, 0x703c5ab2U, -1, 7 },
    { 0x00000000U, 0x3f800000U, 1023, 0x7f800000U, 1, 34 },
    { 0x3f800000U, 0x3f800000U, 1023, 0x7f800000U, 1, 34 },
    { 0xbf800000U, 0x3f000000U, 1023, 0x7f800000U, 1, 34 },
    { 0x00000000U, 0x3f800000U, 1024, 0x7f800000U, 1, 34 },
    { 0x3f800000U, 0x3f800000U, 1024, 0x7f800000U, 1, 34 },
    { 0xbf800000U, 0x3f000000U, 1024, 0x7f800000U, 1, 34 },
    { 0x00000000U, 0x3f800000U, 3000, 0x7f800000U, 1, 34 },
    { 0x3f800000U, 0x3f800000U, 3000, 0x7f800000U, 1, 34 },
    { 0xbf800000U, 0x3f000000U, 3000, 0x7f800000U, 1, 34 },
    { 0x00000001U, 0x00000001U, 0, 0x00000001U, -1, 7 },
    { 0x7f7fffffU, 0x7f7fffffU, 0, 0x7f800000U, 1, 34 },
    { 0x7f800000U, 0x3f800000U, 0, 0x7f800000U, 1, 7 },
    { 0x3f800000U, 0x7f800000U, 0, 0x7f800000U, 1, 7 },
    { 0x7fc00001U, 0x3f800000U, 0, 0x7fc00001U, 2, 7 },
    { 0x3f800000U, 0x7fc00001U, 0, 0x7fc00001U, 2, 7 },
    { 0x7f800001U, 0x3f800000U, 0, FSNAN_BITS, 2, 7 },
    { 0x3f800000U, 0x7f800001U, 0, FSNAN_BITS, 2, 7 },
    /* range rescue in double precision: the float scaling step underflows
       or the exponential overflows the float range, but the final result
       is representable. Measured bit-exact on Windows 11, both arches. */
    { 0x00000000U, 0x40000000U, -150, 0x00000001U, -1, 7 },
    { 0x00000000U, 0x3f800000U, -149, 0x00000001U, -1, 7 },
    { 0x00000000U, 0x3f800000U, -150, 0x00000000U, 0, 34 },
    { 0x00000000U, 0x40000000U, -151, 0x00000000U, 0, 34 },
    { 0x42b20000U, 0x3f800000U, -10, 0x7aa8e166U, -1, 7 },
    { 0x42b00000U, 0x3f800000U, 0, 0x7ef882b7U, -1, 7 },
    { 0xc2b20000U, 0x3f800000U, 100, 0x314207deU, -1, 7 },
    /* Float-precision factor rounding, the float core exponent limit and
       signed saturated-input rows measured on Windows 11. */
    { 0x3f800000U, 0x7f7fffffU, -2, 0x7f800000U, 1, 34 },
    { 0x3f800000U, 0x7f7fffffU, -1, 0x7f800000U, 1, 34 },
    { 0x3f800000U, 0x7f7fffffU, -3, 0x7f800000U, 1, 34 },
    { 0x3f800000U, 0xff7fffffU, -2, 0xff800000U, 1, 34 },
    { 0x3f800000U, 0x00000001U, 128, 0x35800000U, -1, 7 },
    { 0x3f800000U, 0x00000001U, 127, 0x35000000U, -1, 7 },
    { 0x3f800000U, 0x00000001U, 129, 0x36000000U, -1, 7 },
    { 0x3f800000U, 0x80000001U, 128, 0xb5800000U, -1, 7 },
    { 0x43480000U, 0x3f800000U, -288, 0x3fb9fb07U, -1, 7 },
    { 0xc3480000U, 0x3f800000U, 288, 0x3f3030c1U, -1, 7 },
    { 0x44318000U, 0x3f800000U, -1024, 0x7f800000U, 1, 34 },
    { 0xc4318000U, 0x3f800000U, 1025, 0x00000000U, 0, 7 },
    { 0x4d000000U, 0x00000000U, 0, 0x00000000U, 0, 7 },
    { 0x4d000000U, 0x80000000U, 0, 0x80000000U, 0, 7 },
    { 0x4d000000U, 0x3f800000U, 0, 0x7f800000U, 1, 34 },
    { 0x4d000000U, 0xbf800000U, 0, 0xff800000U, 1, 34 },
    { 0xcd000000U, 0x3f800000U, 0, 0x00000000U, 0, 7 },
    { 0xcd000000U, 0xbf800000U, 0, 0x80000000U, 0, 7 },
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

START_TEST(math_dexp)
{
    unsigned int i;

    for (i = 0; i < sizeof(DCases) / sizeof(DCases[0]); ++i)
    {
        double Value;

        memcpy(&Value, &DCases[i].Input, sizeof(Value));
        errno = 7;
        ok_eq_int(_dexp(&Value, D(DCases[i].Y), DCases[i].Eoff), DCases[i].Result);
        ok_eq_hex64(DB(Value), DCases[i].Expected);
        ok_eq_int(errno, DCases[i].Error);
    }

    for (i = 0; i < sizeof(FCases) / sizeof(FCases[0]); ++i)
    {
        float Value;

        memcpy(&Value, &FCases[i].Input, sizeof(Value));
        errno = 7;
        ok_eq_int(_fdexp(&Value, F(FCases[i].Y), FCases[i].Eoff), FCases[i].Result);
        ok_eq_hex(FB(Value), FCases[i].Expected);
        ok_eq_int(errno, FCases[i].Error);
    }
}
