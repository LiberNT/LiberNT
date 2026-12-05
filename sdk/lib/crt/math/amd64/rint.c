/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     x64 rint.  Windows computes the rounding-integral family with
 *              the SSE4.1 round instructions: rint rounds with the current
 *              rounding direction, raises inexact exactly when the input was
 *              not integral (and never raises denormal), quietens signaling
 *              NaNs with invalid and passes quiet NaNs through silently.
 *              roundsd without precision suppression reproduces that contract
 *              exactly in one instruction; pre-SSE4.1 machines fall back to
 *              the SSE2 magic-number implementation.
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <math.h>
#include <float.h>
#include <stdint.h>
#if defined(_MSC_VER) && !defined(__clang__)
#include <smmintrin.h>
#endif
#include "sse41check.h"

double __cdecl rint(double x)
{
    static const double toint = 1 / DBL_EPSILON;
    union { double f; uint64_t i; } u = { x };
    uint64_t mag;
    unsigned int e;
    int s;
    double y;

    if (__crt_have_sse41())
    {
        /* round with the MXCSR rounding direction, precision not suppressed */
#if defined(_MSC_VER) && !defined(__clang__)
        x = _mm_cvtsd_f64(_mm_round_sd(_mm_set_sd(x), _mm_set_sd(x), 0x4));
#else
        __asm__("roundsd $0x4, %0, %0" : "+x"(x));
#endif
        return x;
    }

    mag = u.i & 0x7fffffffffffffffULL;
    e = (unsigned int)(mag >> 52);

    if (e == 0x7ff)
    {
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

    if (e >= 0x3ff + 52)
        return x;

    s = (int)(u.i >> 63);
    if (s)
        y = x - toint + toint;
    else
        y = x + toint - toint;
    if (y == 0)
        return s ? -0.0 : 0;
    return y;
}
