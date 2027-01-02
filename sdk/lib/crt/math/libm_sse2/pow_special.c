
/*******************************************************************************
MIT License
-----------

Copyright (c) 2002-2019 Advanced Micro Devices, Inc.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this Software and associated documentaon files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
*******************************************************************************/

#include <fpieee.h>
#include <excpt.h>
#include <float.h>
#include <math.h>
#include <errno.h>
#include <fenv.h>

/* Raise floating-point exception flags by arithmetic: the CRT math library
   does not link the header-inline exception raiser. The volatile operands
   force the computation at runtime. Used only under UCRT_X87_MATH; the
   constant-false branches keep it referenced in the exact SSE2 build. */
static void raise_fp_flags(int flags)
{
    static volatile double zero = 0.0, one = 1.0, three = 3.0;
    static volatile double tiny = 2.2250738585072014e-308;
    static volatile double denormal = 4.9406564584124654e-324;
    static volatile double big = 1.7976931348623157e308;
    volatile double sink;
    if (flags & FE_DIVBYZERO) { sink = one / zero; (void)sink; }
    if (flags & FE_INVALID) { sink = zero / zero; (void)sink; }
    if (flags & FE_DENORMAL) { sink = denormal * one; (void)sink; }
    if (flags & FE_OVERFLOW) { sink = big * big; (void)sink; }
    if (flags & FE_UNDERFLOW) { sink = tiny * tiny; (void)sink; }
    if (flags & FE_INEXACT) { sink = one / three; (void)sink; }
}


#include "libm_new.h"

// these codes and the ones in the related .asm files have to match
#define POW_X_ONE_Y_SNAN            1
#define POW_X_ZERO_Z_INF            2
#define POW_X_NAN                   3
#define POW_Y_NAN                   4
#define POW_X_NAN_Y_NAN             5
#define POW_X_NEG_Y_NOTINT          6
#define POW_Z_ZERO                  7
#define POW_Z_DENORMAL              8
#define POW_Z_INF                   9
#define POW_Z_DEEPZERO              10

#ifdef __LIBERNT__
#ifdef POW_ERRORS_UNREPORTED
#define POW_ERROR(type) 0
#else
#define POW_ERROR(type) (type)
#endif
#endif

float _powf_special(float x, float y, float z, U32 code)
{
    switch(code)
    {
    case POW_X_ONE_Y_SNAN:
        {
            UT64 zm; zm.u64 = 0; zm.f32[0] = z;
            _handle_errorf("powf", _FpCodePow, zm.u64, 0, AMD_F_INVALID, 0, x, y, 2);
        }
        break;

    case POW_X_ZERO_Z_INF:
        {
            UT64 zm; zm.u64 = 0; zm.f32[0] = z;
            _handle_errorf("powf", _FpCodePow, zm.u64, _SING, AMD_F_DIVBYZERO, ERANGE, x, y, 2);
        }
        break;

    case POW_X_NAN:
    case POW_Y_NAN:
    case POW_X_NAN_Y_NAN:
        {
            UT64 zm; zm.u64 = 0; zm.f32[0] = z;
            if (!(zm.u32[0] & QNAN_MASK_32))
                zm.u32[0] |= QNAN_MASK_32;
            return zm.f32[0];
        }

    case POW_X_NEG_Y_NOTINT:
        {
            UT64 zm; zm.u64 = 0; zm.f32[0] = z;
            _handle_errorf("powf", _FpCodePow, zm.u64, _DOMAIN, AMD_F_INVALID, EDOM, x, y, 2);
        }
        break;

    case POW_Z_ZERO:
        {
            UT64 zm; zm.u64 = 0; zm.f32[0] = z;
            _handle_errorf("powf", _FpCodePow, zm.u64, _UNDERFLOW, AMD_F_INEXACT|AMD_F_UNDERFLOW, ERANGE, x, y, 2);
        }
        break;

    case POW_Z_INF:
        {
            UT64 zm; zm.u64 = 0; zm.f32[0] = z;
            _handle_errorf("powf", _FpCodePow, zm.u64, _OVERFLOW, AMD_F_INEXACT|AMD_F_OVERFLOW, ERANGE, x, y, 2);
        }
        break;
    }

    return z;
}

double _pow_special(double x, double y, double z, U32 code)
{
    switch(code)
    {
    case POW_X_ZERO_Z_INF:
        {
            UT64 zm; zm.f64 = z;
#ifdef __LIBERNT__
            _handle_error("pow", _FpCodePow, zm.u64, POW_ERROR(_SING), AMD_F_DIVBYZERO, ERANGE, x, y, 2);
#else
            _handle_error("pow", _FpCodePow, zm.u64, _SING, AMD_F_DIVBYZERO, ERANGE, x, y, 2);
#endif
        }
        break;

    case POW_X_NAN:
    case POW_Y_NAN:
    case POW_X_NAN_Y_NAN:
        {
            UT64 zm; zm.f64 = z;
            /* The 32-bit Windows ucrtbase computes pow through the x87
               fyl2x/frndint sequence when the base is a quiet NaN and leaves
               the inexact exception raised; an exponent-only NaN and the
               float path propagate quietly, as does amd64. A signaling base
               raises only the invalid exception, exactly as on amd64: the
               input quiets before the sequence evaluates it. Measured on
               Windows 11 WoW64 probe x332 with operands fed as raw bits —
               the earlier x87 probe rows had the harness quiet the signaling
               inputs in transit, mistaking them for quiet NaNs. */
            if (UCRT_X87_MATH && code != POW_Y_NAN)
            {
                /* Measured on Windows 11 WoW64 probe x252: the inexact
                   raise depends on the base-NaN payload bits, not on the
                   NaN alone. The final mask boundary is pinned by probe
                   x253; widened float NaNs never fire. */
                UT64 xm; xm.f64 = x;
                if ((xm.u64 & QNAN_MASK_64) && (xm.u64 & 0x3fffULL))
                    raise_fp_flags(FE_INEXACT);
            }
            if (zm.u64 & QNAN_MASK_64)
                return z;
            zm.u64 |= QNAN_MASK_64;
            if (UCRT_X87_MATH)
            {
                if (code != POW_Y_NAN)
                {
                    UT64 xm; xm.f64 = x;
                    if (!(xm.u64 & QNAN_MASK_64))
                    {
                        /* signaling base: invalid only, errno unchanged */
                        raise_fp_flags(FE_INVALID);
                    }
                }
                return zm.f64;
            }
            return _handle_error("pow", _FpCodePow, zm.u64, 0, AMD_F_INVALID, 0, x, y, 2);
        }

    case POW_X_NEG_Y_NOTINT:
        {
            UT64 zm; zm.f64 = z;
#ifdef __LIBERNT__
            _handle_error("pow", _FpCodePow, zm.u64, POW_ERROR(_DOMAIN), AMD_F_INVALID, EDOM, x, y, 2);
#else
            _handle_error("pow", _FpCodePow, zm.u64, _DOMAIN, AMD_F_INVALID, EDOM, x, y, 2);
#endif
        }
        break;

    case POW_Z_ZERO:
        {
            UT64 zm; zm.f64 = z;
#ifdef __LIBERNT__
            _handle_error("pow", _FpCodePow, zm.u64, POW_ERROR(_UNDERFLOW), AMD_F_INEXACT|AMD_F_UNDERFLOW, ERANGE, x, y, 2);
#else
            _handle_error("pow", _FpCodePow, zm.u64, _UNDERFLOW, AMD_F_INEXACT|AMD_F_UNDERFLOW, ERANGE, x, y, 2);
#endif
            /* Windows 11 sets ERANGE when the pow computation underflows all the
               way to zero, but not when it produces a nonzero subnormal. The
               shared math error reporter suppresses errno for _UNDERFLOW, so
               the zero case sets it here. The behavior is amd64-specific:
               Windows WoW64 pow never sets errno in the underflow direction,
               and the i386 composition routes its zero exits through this same
               special handler. The write compiles out of the static CRT:
               libcntpr has no errno, exactly why the shared reporter guards
               its own write with _LIBCNT_. */
#if !defined(_M_IX86) && !defined(__i386__) && !defined(_LIBCNT_)
            errno = ERANGE;
#endif
        }
        break;

    case POW_Z_DEEPZERO:
        {
            UT64 zm; zm.f64 = z;
            /* Windows 11 raises only inexact, without errno, when the pow
               computation underflows far below the subnormal range. */
            _handle_error("pow", _FpCodePow, zm.u64, 0, AMD_F_INEXACT, 0, x, y, 2);
        }
        break;

    case POW_Z_DENORMAL:
        {
            UT64 zm; zm.f64 = z;
#ifdef __LIBERNT__
            _handle_error("pow", _FpCodePow, zm.u64, POW_ERROR(_UNDERFLOW), AMD_F_INEXACT|AMD_F_UNDERFLOW, 0, x, y, 2);
#else
            _handle_error("pow", _FpCodePow, zm.u64, _UNDERFLOW, AMD_F_INEXACT|AMD_F_UNDERFLOW, ERANGE, x, y, 2);
#endif
        }
        break;

    case POW_Z_INF:
        {
            UT64 zm; zm.f64 = z;
#ifdef __LIBERNT__
            _handle_error("pow", _FpCodePow, zm.u64, POW_ERROR(_OVERFLOW), AMD_F_INEXACT|AMD_F_OVERFLOW, ERANGE, x, y, 2);
#else
            _handle_error("pow", _FpCodePow, zm.u64, _OVERFLOW, AMD_F_INEXACT|AMD_F_OVERFLOW, ERANGE, x, y, 2);
#endif
        }
        break;
    }

    return z;
}
