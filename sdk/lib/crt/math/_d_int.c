/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Implementation of _d_int and _fd_int.
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <math.h>
#include <stdint.h>
#include <string.h>

static uint64_t Bits64(double X)
{
    uint64_t Bits;
    memcpy(&Bits, &X, sizeof(Bits));
    return Bits;
}

static double Value64(uint64_t Bits)
{
    double X;
    memcpy(&X, &Bits, sizeof(X));
    return X;
}

static uint32_t Bits32(float X)
{
    uint32_t Bits;
    memcpy(&Bits, &X, sizeof(Bits));
    return Bits;
}

static float Value32(uint32_t Bits)
{
    float X;
    memcpy(&X, &Bits, sizeof(X));
    return X;
}

short __cdecl _d_int(double *Px, short Xexp)
{
    const uint64_t Bits = Bits64(*Px);
    const uint64_t Sign = Bits & 0x8000000000000000ULL;
    const int Field = (int)((Bits >> 52) & 0x7ff);
    const uint64_t Fraction = Bits & 0x000fffffffffffffULL;
    int Exponent;
    int Discard;
    uint64_t Significand;
    uint64_t Kept;
    uint64_t Discarded;

    if (Field == 0x7ff)
        return Fraction != 0 ? _NANCODE : _INFCODE;
    if ((Bits & 0x7fffffffffffffffULL) == 0)
        return 0;

    Exponent = Field - 1023;
    Discard = 52 - Exponent - Xexp;
    if (Discard <= 0)
        return 0;

    Significand = Fraction | (Field == 0 ? 0 : 0x0010000000000000ULL);
    if (Discard >= (Field == 0 ? 52 : 53))
    {
        Kept = 0;
        Discarded = Significand;
    }
    else
    {
        const uint64_t DiscardMask = (1ULL << Discard) - 1;
        Kept = Significand & ~DiscardMask;
        Discarded = Significand & DiscardMask;
    }

    if (Kept == 0)
        *Px = Value64(Sign);
    else if (Field == 0)
        *Px = Value64(Sign | Kept);
    else
        *Px = Value64(Sign | ((uint64_t)Field << 52) | (Kept & 0x000fffffffffffffULL));
    return Discarded != 0 ? -1 : 0;
}

short __cdecl _fd_int(float *Px, short Xexp)
{
    const uint32_t Bits = Bits32(*Px);
    const uint32_t Sign = Bits & 0x80000000U;
    const int Field = (int)((Bits >> 23) & 0xff);
    const uint32_t Fraction = Bits & 0x007fffffU;
    int Exponent;
    int Discard;
    uint32_t Significand;
    uint32_t Kept;
    uint32_t Discarded;

    if (Field == 0xff)
        return Fraction != 0 ? _NANCODE : _INFCODE;
    if ((Bits & 0x7fffffffU) == 0)
        return 0;

    Exponent = Field - 127;
    Discard = 23 - Exponent - Xexp;
    if (Discard <= 0)
        return 0;

    Significand = Fraction | (Field == 0 ? 0 : 0x00800000U);
    if (Discard >= (Field == 0 ? 23 : 24))
    {
        Kept = 0;
        Discarded = Significand;
    }
    else
    {
        const uint32_t DiscardMask = (1U << Discard) - 1;
        Kept = Significand & ~DiscardMask;
        Discarded = Significand & DiscardMask;
    }

    if (Kept == 0)
        *Px = Value32(Sign);
    else if (Field == 0)
        *Px = Value32(Sign | Kept);
    else
        *Px = Value32(Sign | ((uint32_t)Field << 23) | (Kept & 0x007fffffU));
    return Discarded != 0 ? -1 : 0;
}
