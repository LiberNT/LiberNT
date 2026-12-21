/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     i386 implementation of exp2f, measured against Windows 11 WoW64
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Derived from the in-tree common implementation sdk/lib/crt/math/exp2f.c.
 * That file is original project CRT code and carries no license notice of
 * its own, so the project license applies and no third-party source is
 * incorporated. This copy adds the x87-divergent behavior measured black-box
 * on Windows 11 WoW64 and lives in the i386 architecture layer so the common
 * file stays byte-identical to the shared implementation.
 */

#include <math.h>
#include <errno.h>
#include <stdint.h>
#include <float.h>

static int IsIntegral(float x)
{
    union { float f; uint32_t i; } u = { x };
    int e = (int)((u.i >> 23) & 0xff) - 127;

    if (!(u.i & 0x7fffffff))
        return 1;
    if (e < 0)
        return 0;
    if (e >= 23)
        return 1;
    return !(u.i & ((1U << (23 - e)) - 1));
}

_Check_return_
float
__cdecl
exp2f(
    _In_ float x)
{
    /* Prevent compilers from folding powf(2.0f, x) back into exp2f(x). */
    static const volatile float TWO = 2.0f;
    static const volatile float FLOAT_MAX = 3.4028234663852886e+38f;

    if (_isnan(x))
        return x + x;

    if (isfinite(x))
    {
        if (x >= 128.0f)
        {
            errno = ERANGE;
            return FLOAT_MAX * TWO;
        }
        if (x <= -150.0f)
        {
            /* Measured on Windows 11 WoW64 probe x332: the 32-bit ucrtbase
               reports the underflow with ERANGE where the amd64 build
               returns zero without errno or flags. */
            errno = ERANGE;
            {
                static volatile double tiny = 2.2250738585072014e-308;
                volatile double sink;
                /* tiny*tiny underflows to zero, raising underflow and inexact together */
                sink = tiny * tiny;
                (void)sink;
            }
            return 0.0f;
        }
        if (IsIntegral(x))
        {
            union { float f; uint32_t i; } u;
            int n = (int)x;

            u.i = n >= -126 ? (uint32_t)(n + 127) << 23 : 1U << (n + 149);
            return u.f;
        }
    }

    {
        /* Measured on Windows 11 WoW64 probe x332: the 32-bit ucrtbase
           raises denormal and inexact for a rounded subnormal result but
           never underflow inside the subnormal range. The powf narrowing
           rounds the result through the floating-point chain and raises
           underflow with the rest, so clear the flags the computation
           raised, re-raise inexact by arithmetic and let the denormal
           exception come from the result delivery itself. */
        /* Exception flags accumulate across calls, so capture the state the
           caller already had before clearing the computation's own raises. */
        unsigned int pending = _statusfp();
        volatile float result = powf(TWO, x);
        union { float f; uint32_t i; } ru;

        ru.f = result;
        if ((ru.i & 0x7f800000) == 0 && (ru.i & 0x007fffff) != 0)
        {
            static volatile double zero = 0.0, one = 1.0, three = 3.0;
            static volatile double tiny = 2.2250738585072014e-308;
            static volatile double big = 1.7976931348623157e308;
            volatile double sink;

            _clearfp();
            if (pending & _SW_INVALID) { sink = zero / zero; (void)sink; }
            if (pending & _SW_ZERODIVIDE) { sink = one / zero; (void)sink; }
            if (pending & _SW_OVERFLOW) { sink = big * big; (void)sink; }
            if (pending & _SW_UNDERFLOW) { sink = tiny * tiny; (void)sink; }
            /* the oracle combination: inexact by arithmetic, denormal from
               the result delivery itself */
            sink = one / three;
            (void)sink;
        }
        return result;
    }
}
