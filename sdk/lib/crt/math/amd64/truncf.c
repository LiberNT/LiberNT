/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     x64 truncf, see the remarks in trunc.c.
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <math.h>
#include <stdint.h>
#if defined(_MSC_VER) && !defined(__clang__)
#include <smmintrin.h>
#endif
#include "sse41check.h"

float __cdecl truncf(float x)
{
    union { float f; uint32_t i; } u = { x };
    uint32_t mag, m;
    unsigned int e;
    int sh;

    if (__crt_have_sse41())
    {
#if defined(_MSC_VER) && !defined(__clang__)
        x = _mm_cvtss_f32(_mm_round_ss(_mm_set_ss(x), _mm_set_ss(x), 0xB));
#else
        __asm__("roundss $0xB, %0, %0" : "+x"(x));
#endif
        return x;
    }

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
    if (sh >= 23 + 9)
        return x;
    if (sh < 9)
        sh = 1;
    m = ~0U >> sh;
    if ((u.i & m) == 0)
        return x;
    u.i &= ~m;
    return u.f;
}
