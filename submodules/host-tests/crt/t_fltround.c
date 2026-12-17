/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     floorf and ceilf against the host libm for every float
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#define floorf crt_floorf
#define ceilf crt_ceilf
#define _Check_return_
#define _In_
#define __cdecl
#include "floorf.c"
#include "ceilf.c"
#undef floorf
#undef ceilf

static unsigned
Bits(float Value)
{
    unsigned Result;

    memcpy(&Result, &Value, sizeof(Result));
    return Result;
}

static unsigned long long Mismatches;

static void
Check(unsigned Input)
{
    float X;
    unsigned Floor, Ceil, ExpectedFloor, ExpectedCeil;

    memcpy(&X, &Input, sizeof(X));
    Floor = Bits(crt_floorf(X));
    Ceil = Bits(crt_ceilf(X));
    ExpectedFloor = isnan(X) ? (Input | 0x00400000u) : Bits(floorf(X));
    ExpectedCeil = isnan(X) ? (Input | 0x00400000u) : Bits(ceilf(X));
    if (Floor != ExpectedFloor || Ceil != ExpectedCeil)
    {
        if (Mismatches++ < 8)
            printf("x %08x floorf %08x expected %08x ceilf %08x expected %08x\n",
                   Input, Floor, ExpectedFloor, Ceil, ExpectedCeil);
    }
}

int
main(void)
{
    static const unsigned Edges[] =
    {
        0x00000000, 0x00000001, 0x3effffff, 0x3f000000, 0x3f000001, 0x3f7fffff, 0x3f800000, 0x3f800001,
        0x4afffffe, 0x4affffff, 0x4b000000, 0x4b000001, 0x4effffff, 0x4f000000, 0x7f7fffff, 0x7f800000,
        0x7f800001, 0x7fbfffff, 0x7fc00000, 0x7fffffff,
    };
    unsigned long long Input;
    unsigned Index, Sign;

    for (Sign = 0; Sign < 2; Sign++)
    {
        for (Index = 0; Index < sizeof(Edges) / sizeof(Edges[0]); Index++)
            Check(Edges[Index] | (Sign << 31));
    }
    for (Input = 0; Input <= 0xffffffffull; Input += 65521)
        Check((unsigned)Input);

    printf("floorf/ceilf mismatches: %llu\n", Mismatches);
    return Mismatches != 0;
}
