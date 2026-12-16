/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Implementation of _dscale and _fdscale.
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <math.h>
#include <stdint.h>
#include <string.h>

/*
 * The internal scaling helpers scale by exponent arithmetic, not by an
 * FPU multiplication: the active rounding mode does not participate.
 * Results that leave the normal range round to nearest, ties to even,
 * and overflow always produces an infinity.
 */

static uint64_t RoundNearestEven64(uint64_t Significand, int Shift)
{
    uint64_t Body, Sticky, Round;
    if (Shift >= 64)
        return 0;
    if (Shift <= 0)
        return Significand;
    Body = Significand >> Shift;
    Round = (Significand >> (Shift - 1)) & 1;
    Sticky = Significand & ((1ULL << (Shift - 1)) - 1);
    if (Round && (Sticky || (Body & 1)))
        Body++;
    return Body;
}

short __cdecl _dscale(double *Px, long Lexp)
{
    union { double D; uint64_t U; } Value;
    uint64_t Sign, Mantissa;
    int64_t Exponent;
    int Shift;

    if (isnan(*Px))
        return _NANCODE;
    if (isinf(*Px))
        return _INFCODE;

    memcpy(&Value.U, Px, sizeof(Value.U));
    Sign = Value.U & 0x8000000000000000ULL;
    Mantissa = Value.U & 0x000fffffffffffffULL;
    Exponent = (int64_t)((Value.U >> 52) & 0x7ff);

    if (Exponent == 0 && Mantissa == 0)
        return 0;

    if (Exponent == 0)
    {
        /* Normalize a subnormal input: count the leading zeros below bit 52. */
        uint64_t m = Mantissa;
        int lz = 0;
        while (!(m & 0x0010000000000000ULL))
        {
            m <<= 1;
            lz++;
        }
        Mantissa = m;
        Exponent = 1 - lz;
    }
    else
    {
        Mantissa |= 0x0010000000000000ULL;
    }
    /* Value magnitude is now Mantissa * 2^(Exponent - 1075), with Mantissa 53 bits. */

    Exponent += Lexp;

    if (Exponent > 2046)
    {
        Value.U = Sign | 0x7ff0000000000000ULL;
        memcpy(Px, &Value.U, sizeof(Value.U));
        return _INFCODE;
    }

    if (Exponent >= 1)
    {
        Value.U = Sign | ((uint64_t)Exponent << 52) | (Mantissa & 0x000fffffffffffffULL);
        memcpy(Px, &Value.U, sizeof(Value.U));
        return _FINITE;
    }

    /* Subnormal or flushed result: the mantissa loses 1 - Exponent bits.
       At a shift of 54 or more even the largest significand stays below half
       of the minimum subnormal, so very negative exponents flush to signed
       zero before the shift count is narrowed. */
    {
        int64_t ShiftWide = 1 - Exponent;
        if (ShiftWide >= 54)
        {
            Value.U = Sign;
            memcpy(Px, &Value.U, sizeof(Value.U));
            return 0;
        }
        Shift = (int)ShiftWide;
    }
    Mantissa = RoundNearestEven64(Mantissa, Shift);
    if (Mantissa >= 0x0010000000000000ULL)
    {
        /* Rounding carried into the implicit bit: the smallest normal. */
        Value.U = Sign | 0x0010000000000000ULL;
    }
    else
    {
        Value.U = Sign | Mantissa;
    }
    memcpy(Px, &Value.U, sizeof(Value.U));
    if (Mantissa == 0)
        return 0;
    return _FINITE;
}

static uint32_t RoundNearestEven32(uint32_t Significand, int Shift)
{
    uint32_t Body, Sticky, Round;
    if (Shift >= 32)
        return 0;
    if (Shift <= 0)
        return Significand;
    Body = Significand >> Shift;
    Round = (Significand >> (Shift - 1)) & 1;
    Sticky = Significand & ((1U << (Shift - 1)) - 1);
    if (Round && (Sticky || (Body & 1)))
        Body++;
    return Body;
}

short __cdecl _fdscale(float *Px, long Lexp)
{
    union { float F; uint32_t U; } Value;
    uint32_t Sign, Mantissa;
    int64_t Exponent;
    int Shift;

    if (isnan(*Px))
        return _NANCODE;
    if (isinf(*Px))
        return _INFCODE;

    memcpy(&Value.U, Px, sizeof(Value.U));
    Sign = Value.U & 0x80000000U;
    Mantissa = Value.U & 0x007fffffU;
    Exponent = (int64_t)((Value.U >> 23) & 0xff);

    if (Exponent == 0 && Mantissa == 0)
        return 0;

    if (Exponent == 0)
    {
        uint32_t m = Mantissa;
        int lz = 0;
        while (!(m & 0x00800000U))
        {
            m <<= 1;
            lz++;
        }
        Mantissa = m;
        Exponent = 1 - lz;
    }
    else
    {
        Mantissa |= 0x00800000U;
    }

    Exponent += Lexp;

    if (Exponent > 254)
    {
        Value.U = Sign | 0x7f800000U;
        memcpy(Px, &Value.U, sizeof(Value.U));
        return _INFCODE;
    }

    if (Exponent >= 1)
    {
        Value.U = Sign | ((uint32_t)Exponent << 23) | (Mantissa & 0x007fffffU);
        memcpy(Px, &Value.U, sizeof(Value.U));
        return _FINITE;
    }

    {
        int64_t ShiftWide = 1 - Exponent;
        if (ShiftWide >= 25)
        {
            Value.U = Sign;
            memcpy(Px, &Value.U, sizeof(Value.U));
            return 0;
        }
        Shift = (int)ShiftWide;
    }
    Mantissa = RoundNearestEven32(Mantissa, Shift);
    if (Mantissa >= 0x00800000U)
    {
        Value.U = Sign | 0x00800000U;
    }
    else
    {
        Value.U = Sign | Mantissa;
    }
    memcpy(Px, &Value.U, sizeof(Value.U));
    if (Mantissa == 0)
        return 0;
    return _FINITE;
}
