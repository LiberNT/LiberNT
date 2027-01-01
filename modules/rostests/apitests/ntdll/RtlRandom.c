/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for RtlUniform, RtlRandom and RtlRandomEx
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define NUMBER_COUNT 4000
#define KEPT_NUMBERS 128

typedef ULONG (NTAPI *PFN_RANDOM)(PULONG Seed);

static ULONG Numbers[2 * NUMBER_COUNT];

static
ULONG
NextSeed(ULONG Seed)
{
    return (ULONG)((Seed * 0x7fffffedULL + 0x7fffffc3) % MAXLONG);
}

static
BOOLEAN
WasGenerated(ULONG Number, ULONG Count)
{
    while (Count-- != 0)
    {
        if (Numbers[Count] == Number)
            return TRUE;
    }

    return FALSE;
}

static
VOID
TestSeeds(PFN_RANDOM Random, PCSTR Name)
{
    static const ULONG Seeds[] = { 0, 1, 2, 0x12345678, 0x7ffffffe, 0x7fffffff, 0x80000000, 0xfffffffe, 0xffffffff };
    ULONG Seed;
    ULONG Number;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Seeds); i++)
    {
        Seed = Seeds[i];
        Number = Random(&Seed);
        ok(Seed == NextSeed(Seeds[i]), "%s 0x%lx: Seed 0x%lx\n", Name, Seeds[i], Seed);
        ok(Number < MAXLONG, "%s 0x%lx: Number 0x%lx\n", Name, Seeds[i], Number);
    }
}

START_TEST(RtlRandom)
{
    ULONG Unknown = 0;
    ULONG Seed;
    ULONG Number;
    ULONG i;

    TestSeeds(RtlUniform, "RtlUniform");
    TestSeeds(RtlRandom, "RtlRandom");
    TestSeeds(RtlRandomEx, "RtlRandomEx");

    Seed = 0x12345678;
    Number = RtlUniform(&Seed);
    ok(Number == Seed, "Number 0x%lx, Seed 0x%lx\n", Number, Seed);

    /* Each call returns the number that an earlier call left in one of the places */
    Seed = 0x1234567;
    for (i = 0; i < NUMBER_COUNT; i++)
    {
        Number = RtlRandom(&Seed);
        if (!WasGenerated(Number, i))
            Unknown++;
        Numbers[i] = Seed;
    }
    ok(Unknown <= KEPT_NUMBERS, "%lu numbers were not generated before\n", Unknown);

    /* Both functions use the same places */
    Seed = 0x7654321;
    Unknown = 0;
    for (; i < 2 * NUMBER_COUNT; i++)
    {
        Number = RtlRandomEx(&Seed);
        if (!WasGenerated(Number, i))
            Unknown++;
        Numbers[i] = Seed;
    }
    ok(Unknown == 0, "%lu numbers were not generated before\n", Unknown);
}
