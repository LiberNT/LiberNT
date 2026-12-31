/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Random numbers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define RTL_RANDOM_MODULUS MAXLONG
#define RTL_RANDOM_SLOTS 128
#define RTL_RANDOM_FILLED 0x80000000

/* Numbers that wait to be returned; RtlRandom and RtlRandomEx share them */
static LONG RtlpRandomNumbers[RTL_RANDOM_SLOTS];
static LONG RtlpRandomPosition;
static ULONG RtlpRandomKey;

C_ASSERT(RTL_RANDOM_SLOTS == 1 << (32 - 25));
C_ASSERT(RTL_RANDOM_MODULUS < RTL_RANDOM_FILLED);

static
ULONG
RtlpMixBits(
    _In_ ULONG Value)
{
    Value = (Value ^ (Value >> 16)) * 0x85ebca6b;
    Value = (Value ^ (Value >> 13)) * 0xc2b2ae35;
    return Value ^ (Value >> 16);
}

/* Exchanges a new number with one that a different call left behind */
static
ULONG
RtlpExchangeRandom(
    _In_ ULONG Number)
{
    ULONG Mixed;
    ULONG Kept;

    ASSERT(Number < RTL_RANDOM_MODULUS);

    /* Two first calls at once can store different keys, and both are good */
    if (RtlpRandomKey == 0)
        RtlpRandomKey = RtlpGetRandomSeed();

    /* An odd step visits every position before one comes back */
    Mixed = InterlockedExchangeAdd(&RtlpRandomPosition, 0x9e3779b9);
    Mixed = RtlpMixBits(Mixed ^ RtlpRandomKey);

    Kept = InterlockedExchange(&RtlpRandomNumbers[Mixed >> 25], Number | RTL_RANDOM_FILLED);
    if (Kept == 0)
        return RtlpMixBits(Mixed + 1) % RTL_RANDOM_MODULUS;

    ASSERT(Kept & RTL_RANDOM_FILLED);
    return Kept & ~RTL_RANDOM_FILLED;
}

/*
 * @implemented
 */
ULONG
NTAPI
RtlUniform(
    _Inout_ PULONG Seed)
{
    *Seed = (ULONG)((*Seed * 0x7fffffedULL + 0x7fffffc3) % RTL_RANDOM_MODULUS);
    return *Seed;
}

/*
 * @implemented
 */
ULONG
NTAPI
RtlRandom(
    _Inout_ PULONG Seed)
{
    PAGED_CODE_RTL();

    return RtlpExchangeRandom(RtlUniform(Seed));
}

/*
 * @implemented
 */
ULONG
NTAPI
RtlRandomEx(
    _Inout_ PULONG Seed)
{
    PAGED_CODE_RTL();

    return RtlpExchangeRandom(RtlUniform(Seed));
}
