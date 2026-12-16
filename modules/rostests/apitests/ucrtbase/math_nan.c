/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test nan and nanf
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint64_t DoubleBits(double Value)
{
    uint64_t Bits;
    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

static uint32_t FloatBits(float Value)
{
    uint32_t Bits;
    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

START_TEST(math_nan)
{
    static const char *const Inputs[] =
    {
        "",
        "0",
        "1",
        "2",
        "7",
        "8",
        "9",
        "10",
        "123",
        "4096",
        "4503599627370495",
        "4503599627370496",
        "9007199254740991",
        "9007199254740992",
        "18446744073709551615",
        "18446744073709551616",
        "999999999999999999999999999999",
        "0x0",
        "0x1",
        "0x123",
        "0xffffffff",
        "0x100000000",
        "0x7fffff",
        "0x800000",
        "0xffffffffffffffff",
        "0x10000000000000000",
        "0XABCdef",
        "0123",
        "0777",
        "08",
        "abc",
        "ABCdef",
        "foo",
        "nan",
        "-0",
        "-1",
        "+1",
        " 1",
        "1 ",
        "1x",
        "123abc",
        "0x",
        "0xg",
        "_",
        "(1)",
    };
    unsigned int i;

    for (i = 0; i < sizeof(Inputs) / sizeof(Inputs[0]); ++i)
    {
        double DoubleValue;
        float FloatValue;
        long double LongValue;

        errno = 7;
        DoubleValue = nan(Inputs[i]);
        ok(DoubleBits(DoubleValue) == UINT64_C(0x7ff8000000000000), "nan(%s) returned 0x%I64x\n", Inputs[i], (unsigned long long)DoubleBits(DoubleValue));
        ok_hex(errno, 7);

        errno = 7;
        FloatValue = nanf(Inputs[i]);
        ok(FloatBits(FloatValue) == UINT32_C(0x7fc00000), "nanf(%s) returned 0x%x\n", Inputs[i], (unsigned int)FloatBits(FloatValue));
        ok_hex(errno, 7);

        errno = 7;
        LongValue = nanl(Inputs[i]);
        ok(DoubleBits((double)LongValue) == UINT64_C(0x7ff8000000000000), "nanl(%s) returned 0x%I64x\n", Inputs[i], (unsigned long long)DoubleBits((double)LongValue));
        ok_hex(errno, 7);
    }
}
