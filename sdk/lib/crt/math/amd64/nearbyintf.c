/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     x64 nearbyintf, see the remarks in nearbyint.c.
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <math.h>
#include <fenv.h>
#include <stdint.h>
#if defined(_MSC_VER) && !defined(__clang__)
#include <smmintrin.h>
#endif
#include "sse41check.h"

float __cdecl nearbyintf(float x)
{
    union { float f; uint32_t i; } u = { x };
    uint32_t mag;
    fenv_t env;
    float r;

    if (__crt_have_sse41())
    {
#if defined(_MSC_VER) && !defined(__clang__)
        x = _mm_cvtss_f32(_mm_round_ss(_mm_set_ss(x), _mm_set_ss(x), 0xC));
#else
        __asm__("roundss $0xC, %0, %0" : "+x"(x));
#endif
        return x;
    }

    mag = u.i & 0x7fffffffU;

    if ((mag >> 23) == 0xff)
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

    feholdexcept(&env);
    r = rintf(x);
    fesetenv(&env);
    return r;
}
