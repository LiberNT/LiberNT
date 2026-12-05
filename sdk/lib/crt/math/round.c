/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     round, nearest integral value with halfway cases away from
 *              zero, matching the Windows contract: computed entirely with
 *              integer bit manipulation, so it raises no floating-point
 *              exception except when it quiets a signaling NaN.  No hardware
 *              rounding mode implements half-away-from-zero, which is why
 *              Windows uses the same class of implementation.
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <math.h>
#include <stdint.h>
#include <string.h>

double __cdecl round(double x)
{
    union { double f; uint64_t i; } u;
    uint64_t sign, mag;
    unsigned int e;
    unsigned int shift;
    uint64_t mask, half;

    memcpy(&u.i, &x, sizeof(u.i));
    sign = u.i & 0x8000000000000000ULL;
    mag = u.i & 0x7fffffffffffffffULL;
    e = (unsigned int)(mag >> 52);

    if (mag > 0x7ff0000000000000ULL)
        return x + x;
    if (e >= 0x433)          /* |x| >= 2^52: already integral; also Inf/NaN */
        return x;
    if (e <= 0x3fd)          /* |x| < 0.5: rounds to zero of the same sign */
    {
        u.i = sign;
        return u.f;
    }
    if (e == 0x3fe)          /* 0.5 <= |x| < 1: all round half-away to +-1 */
    {
        u.i = sign | 0x3ff0000000000000ULL;
        return u.f;
    }

    /* 1 <= |x| < 2^52: adding half an ulp to the positive magnitude encoding
     * and clearing the fractional bits rounds half-up in magnitude, which is
     * half-away-from-zero once the sign is reattached.  A carry out of the
     * mantissa increments the exponent field, which is exactly the correct
     * behavior when the result crosses a binade boundary. */
    shift = 0x433 - e;       /* number of fractional bits, 1..52 */
    mask = (1ULL << shift) - 1;
    half = 1ULL << (shift - 1);
    u.i = sign | ((mag + half) & ~mask);
    return u.f;
}
