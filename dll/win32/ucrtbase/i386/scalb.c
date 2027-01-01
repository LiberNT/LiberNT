/*
 * PROJECT:     LiberNT UCRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     _scalb result adjustment reproducing 32-bit Windows 11
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <errno.h>
#include <fenv.h>
#include <float.h>
#include <math.h>

double __cdecl __acrt_report_math_error(int type, const char *name, double arg1, double arg2, double retval, int error);

double __cdecl ucrt_scalb_result(double value, long scale, double result, fenv_t *env)
{
    /* 32-bit Windows 11 behavior measured in math_edge: whenever the result of
       scaling a finite nonzero input lands in the subnormal range or on zero,
       _scalb reports underflow and inexact even when the scaled result is
       exact and even when scaling up (scalb(denormal, 0) and
       scalb(denormal, 1) included). The flags raised inside scalbn persist
       because the captured environment is never restored, and the denormal
       status bit is raised by the hardware because the computation itself
       consumes or produces the subnormal. _finite is bit inspection and must
       classify before the comparisons: on the x87 a comparison with a quiet
       NaN raises the invalid status bit even when the exception is masked,
       while Windows leaves it clear for _scalb(qnan, n). */
    if (_finite(value) && value != 0.0 && fabs(result) < DBL_MIN)
    {
        (void)feraiseexcept(FE_UNDERFLOW | FE_INEXACT);
        return __acrt_report_math_error(_UNDERFLOW, "ldexp", value, scale, result, 0);
    }
    return result;
}

double __cdecl ucrt_scalb_overflow(double value, long scale, double result)
{
    return __acrt_report_math_error(_OVERFLOW, "ldexp", value, scale, result, ERANGE);
}
