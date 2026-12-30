/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     roundf, see the remarks in round.c.
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <math.h>
#include <stdint.h>
#include <string.h>

float __cdecl roundf(float x)
{
    union { float f; uint32_t i; } u;
    uint32_t sign, mag;
    unsigned int e;
    unsigned int shift;
    uint32_t mask, half;

    memcpy(&u.i, &x, sizeof(u.i));
    sign = u.i & 0x80000000U;
    mag = u.i & 0x7fffffffU;
    e = mag >> 23;

    if (mag > 0x7f800000U)
        return x + x;
    if (e >= 0x96)           /* |x| >= 2^23: already integral; also Inf/NaN */
        return x;
    if (e <= 0x7d)           /* |x| < 0.5 */
    {
        u.i = sign;
        return u.f;
    }
    if (e == 0x7e)           /* 0.5 <= |x| < 1 */
    {
        u.i = sign | 0x3f800000U;
        return u.f;
    }

    shift = 0x96 - e;        /* number of fractional bits, 1..23 */
    mask = (1U << shift) - 1;
    half = 1U << (shift - 1);
    u.i = sign | ((mag + half) & ~mask);
    return u.f;
}
