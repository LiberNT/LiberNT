/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     x64 nearbyint.  Like rint, but the precision exception is
 *              suppressed, matching the Windows contract of never raising
 *              inexact.  roundsd with MXCSR rounding direction and suppressed
 *              precision reproduces it in one instruction; pre-SSE4.1 machines
 *              fall back to rounding under a held exception environment.
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <math.h>
#include <fenv.h>
#include <stdint.h>
#if defined(_MSC_VER) && !defined(__clang__)
#include <smmintrin.h>
#endif
#include "sse41check.h"

double __cdecl nearbyint(double x)
{
    union { double f; uint64_t i; } u = { x };
    uint64_t mag;
    fenv_t env;
    double r;

    if (__crt_have_sse41())
    {
        /* round with the MXCSR rounding direction, precision suppressed */
#if defined(_MSC_VER) && !defined(__clang__)
        x = _mm_cvtsd_f64(_mm_round_sd(_mm_set_sd(x), _mm_set_sd(x), 0xC));
#else
        __asm__("roundsd $0xC, %0, %0" : "+x"(x));
#endif
        return x;
    }

    mag = u.i & 0x7fffffffffffffffULL;

    /* NaNs and infinities never need the held environment: quiet NaNs and
     * infinities pass through silently, signaling NaNs are quieted and raise
     * invalid exactly once. */
    if ((mag >> 52) == 0x7ff)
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

    feholdexcept(&env);
    r = rint(x);
    fesetenv(&env);
    return r;
}
