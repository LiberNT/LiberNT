/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     x64 trunc.  Windows computes the rounding-integral family with
 *              the SSE4.1 round instructions: integral results never raise
 *              inexact or denormal, signaling NaNs are quieted and raise
 *              invalid, quiet NaNs pass through silently.  roundsd with the
 *              precision exception suppressed reproduces that contract exactly
 *              in a single instruction; pre-SSE4.1 machines fall back to the
 *              portable integer implementation.
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <math.h>
#include <stdint.h>
#if defined(_MSC_VER) && !defined(__clang__)
#include <smmintrin.h>
#endif
#include "sse41check.h"

double __cdecl trunc(double x)
{
    union { double f; uint64_t i; } u = { x };
    uint64_t mag, m;
    unsigned int e;
    int sh;

    if (__crt_have_sse41())
    {
        /* round toward zero, precision exception suppressed */
#if defined(_MSC_VER) && !defined(__clang__)
        x = _mm_cvtsd_f64(_mm_round_sd(_mm_set_sd(x), _mm_set_sd(x), 0xB));
#else
        __asm__("roundsd $0xB, %0, %0" : "+x"(x));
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

    sh = (int)e - 0x3ff + 12;
    if (sh >= 52 + 12)
        return x;
    if (sh < 12)
        sh = 1;
    m = ~0ULL >> sh;
    if ((u.i & m) == 0)
        return x;
    u.i &= ~m;
    return u.f;
}
