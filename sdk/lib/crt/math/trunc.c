/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Portable trunc matching the Windows rounding-family contract:
 *              integral results never raise inexact/denormal, signaling NaNs
 *              are quieted and raise invalid, quiet NaNs pass through silently.
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <math.h>
#include <stdint.h>

double __cdecl trunc(double x)
{
    union { double f; uint64_t i; } u = { x };
    uint64_t mag = u.i & 0x7fffffffffffffffULL;
    unsigned int e = (unsigned int)(mag >> 52);
    uint64_t m;
    int sh;

    if (e == 0x7ff)
    {
        /* Infinites return unchanged.  NaNs keep their payload; signaling
         * NaNs gain the quiet bit and raise the invalid exception exactly
         * once, through one arithmetic use of the operand. */
        if ((mag << 12) != 0)
        {
            if (!(u.i & 0x0008000000000000ULL))
            {
                volatile double raised = x - x;
                (void)raised;
                u.i |= 0x0008000000000000ULL;
            }
        }
        return u.f;
    }

    sh = (int)e - 0x3ff + 12;
    if (sh >= 52 + 12)          /* |x| >= 2^52: already integral */
        return x;
    if (sh < 12)
        sh = 1;
    m = ~0ULL >> sh;
    if ((u.i & m) == 0)
        return x;
    u.i &= ~m;
    return u.f;
}
