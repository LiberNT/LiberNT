/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     x64 rintf, see the remarks in rint.c.
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <math.h>
#include <float.h>
#include <stdint.h>
#if defined(_MSC_VER) && !defined(__clang__)
#include <smmintrin.h>
#endif
#include "sse41check.h"

float __cdecl rintf(float x)
{
    static const float toint = 1 / FLT_EPSILON;
    union { float f; uint32_t i; } u = { x };
    uint32_t mag;
    unsigned int e;
    int s;
    float y;

    if (__crt_have_sse41())
    {
#if defined(_MSC_VER) && !defined(__clang__)
        x = _mm_cvtss_f32(_mm_round_ss(_mm_set_ss(x), _mm_set_ss(x), 0x4));
#else
        __asm__("roundss $0x4, %0, %0" : "+x"(x));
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

    if (e >= 0x7f + 23)
        return x;

    s = (int)(u.i >> 31);
    if (s)
        y = x - toint + toint;
    else
        y = x + toint - toint;
    if (y == 0)
        return s ? -0.0f : 0.0f;
    return y;
}
