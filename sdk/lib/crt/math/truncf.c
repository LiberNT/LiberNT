/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Portable truncf matching the Windows rounding-family contract:
 *              integral results never raise inexact/denormal, signaling NaNs
 *              are quieted and raise invalid, quiet NaNs pass through silently.
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <math.h>
#include <stdint.h>
#include <string.h>

float __cdecl truncf(float x)
{
    union { float f; uint32_t i; } u;
    uint32_t mag;
    unsigned int e;
    uint32_t m;
    int sh;

    memcpy(&u.i, &x, sizeof(u.i));
    mag = u.i & 0x7fffffffU;
    e = mag >> 23;

    if (e == 0xff)
    {
        if ((mag << 9) != 0)
        {
            if (!(u.i & 0x00400000U))
            {
                volatile float raised = x - x;
                (void)raised;
                u.i |= 0x00400000U;
            }
        }
        return u.f;
    }

    sh = (int)e - 0x7f + 9;
    if (sh >= 23 + 9)           /* |x| >= 2^23: already integral */
        return x;
    if (sh < 9)
        sh = 1;
    m = ~0U >> sh;
    if ((u.i & m) == 0)
        return x;
    u.i &= ~m;
    return u.f;
}
