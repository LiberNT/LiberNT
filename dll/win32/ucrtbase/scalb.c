/*
 * PROJECT:     LiberNT UCRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     _scalb result adjustment for the non-i386 architectures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <errno.h>
#include <stdint.h>
#include <fenv.h>
#include <float.h>
#include <math.h>
#include <string.h>

double __cdecl __acrt_report_math_error(int type, const char *name, double arg1, double arg2, double retval, int error);

/* On 64-bit Windows 11 a downward scaling into the subnormal range truncates
   the significand at the result precision instead of rounding it, and the
   flags raised inside scalbn are suppressed: the captured environment is
   restored after the adjustment. */
static double scalb_truncated_subnormal(double value, long scale)
{
    uint64_t bits;
    uint64_t significand;
    int64_t shift;
    uint64_t units;

    memcpy(&bits, &value, sizeof(bits));
    if ((bits & 0x7ff0000000000000ULL) == 0)
        units = 0;
    else
    {
        significand = (bits & 0x000fffffffffffffULL) | 0x0010000000000000ULL;
        shift = 1 - (int64_t)((bits >> 52) & 0x7ff) - scale;
        if (shift <= 0)
            return scalbn(value, scale);
        units = shift >= 64 ? 0 : significand >> shift;
    }
    bits = (bits & 0x8000000000000000ULL) | units;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

double __cdecl ucrt_scalb_result(double value, long scale, double result, fenv_t *env)
{
    if (scale < 0 && _finite(value) && value != 0.0 && fabs(result) < DBL_MIN)
        result = scalb_truncated_subnormal(value, scale);
    fesetenv(env);
    return result;
}

double __cdecl ucrt_scalb_overflow(double value, long scale, double result)
{
    return __acrt_report_math_error(_OVERFLOW, "_scalb", value, scale, result, ERANGE);
}
