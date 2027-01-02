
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

#include "libm_new.h"

#include <fenv.h>

/* Measured on Windows 11 WoW64: the x87 evaluation sequence rounds even on
   the special-value paths, so log returns with inexact raised where the
   amd64 build leaves the status word clear. Reproduce it by arithmetic; the
   injected value constant-folds the body away in the exact SSE2 build. */
static inline void raise_x87_inexact_special(void)
{
    if (UCRT_X87_MATH)
    {
        static volatile double one = 1.0, three = 3.0;
        volatile double sink;
        sink = one / three;
        (void)sink;
    }
}

/* Measured on Windows 11 WoW64 probe x332 with the operands fed as raw
   bits: the x87 log path raises the invalid exception on a signaling NaN
   input where the amd64 build leaves the status word clear. The quieted
   payload still returns. */
static inline void raise_x87_invalid_special(void)
{
    if (UCRT_X87_MATH)
    {
        static volatile double zero = 0.0;
        volatile double sink;
        sink = zero / zero;
        (void)sink;
    }
}

// y = log10f(x)
// y = log10(x)
// y = logf(x)
// y = log(x)

// these codes and the ones in the related .asm files have to match
#define LOG_X_ZERO      1
#define LOG_X_NEG       2
#define LOG_X_NAN       3

static float _logf_special_common(float x, float y, U32 code, unsigned int op, char *name)
{
    switch(code)
    {
    case LOG_X_ZERO:
        {
            UT64 ym; ym.u64 = 0; ym.f32[0] = y;
            _handle_errorf(name, op, ym.u64, _SING, AMD_F_DIVBYZERO, ERANGE, x, 0.0, 1);
        }
        break;

    case LOG_X_NEG:
        {
            UT64 ym; ym.u64 = 0; ym.f32[0] = y;
            _handle_errorf(name, op, ym.u64, _DOMAIN, AMD_F_INVALID, EDOM, x, 0.0, 1);
        }
        break;

    case LOG_X_NAN:
        /* Windows 11 ucrtbase returns the quieted NaN payload for NaN inputs
           with errno unchanged and no exception raised, qNaN and sNaN alike
           (measured on both architectures). */
        {
            UT32 xm; xm.f32 = x;
            if (!(xm.u32 & QNAN_MASK_32))
                raise_x87_invalid_special();
        }
        break;
    }

    raise_x87_inexact_special();
    return y;
}

float _logf_special(float x, float y, U32 code)
{
    return _logf_special_common(x, y, code, _FpCodeLog, "logf");
}

float _log10f_special(float x, float y, U32 code)
{
    return _logf_special_common(x, y, code, _FpCodeLog10, "log10f");
}

static double _log_special_common(double x, double y, U32 code, unsigned int op, char *name)
{
    switch(code)
    {
    case LOG_X_ZERO:
        {
            UT64 ym; ym.f64 = y;
            _handle_error(name, op, ym.u64, _SING, AMD_F_DIVBYZERO, ERANGE, x, 0.0, 1);
        }
        break;

    case LOG_X_NEG:
        {
            UT64 ym; ym.f64 = y;
            _handle_error(name, op, ym.u64, _DOMAIN, AMD_F_INVALID, EDOM, x, 0.0, 1);
        }
        break;

    case LOG_X_NAN:
        /* Windows 11 ucrtbase returns the quieted NaN payload for NaN inputs
           with errno unchanged and no exception raised (measured on both
           architectures). */
        {
            UT64 xm; xm.f64 = x;
            if (!(xm.u64 & QNAN_MASK_64))
                raise_x87_invalid_special();
        }
        break;
    }

    raise_x87_inexact_special();
    return y;
}

double _log_special(double x, double y, U32 code)
{
    return _log_special_common(x, y, code, _FpCodeLog, "log");
}

double _log10_special(double x, double y, U32 code)
{
    return _log_special_common(x, y, code, _FpCodeLog10, "log10");
}
