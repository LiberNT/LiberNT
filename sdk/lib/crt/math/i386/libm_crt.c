/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     User-mode i386 entry points of the portable math library
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <emmintrin.h>
#include <math.h>
#include <errno.h>
#include <stdint.h>

double __cdecl __acrt_report_math_error(int type, char const* name, double arg1, double arg2, double retval, int error);
double __cdecl __libm_sse2_core_acos(double x);
double __cdecl __libm_sse2_core_cos(double x);
double __cdecl __libm_sse2_core_exp(double x);
double __cdecl __libm_sse2_core_log(double x);
double __cdecl __libm_sse2_core_log10(double x);
double __cdecl __libm_sse2_core_pow(double x, double y);
double __cdecl __libm_sse2_core_sin(double x);
double __cdecl __libm_sse2_core_tan(double x);

/* Measured on Windows 11 WoW64 (trigx87probe x276): the 32-bit ucrtbase
   evaluates sin, cos and tan through the x87 hardware instructions for
   every input whose magnitude stays inside the x87 reduction range —
   the results are bit-identical to raw fsin/fcos/fptan output at
   extended precision. Inputs at or beyond the range edge go through a
   software reduction instead; the reduction path is not replicated yet,
   so those keep the libm_sse2 composition. The x87 instructions evaluate
   in the precision selected by the ambient control word, matching the
   CRT-initialized extended precision. */
#define X87_TRIG_BOUNDARY 9223372036854775808.0 /* 2^63 */

static double x87_eval_trig(double x, int op)
{
    double out;
    if (op == 0)
        __asm__ volatile("fldl %1; fsin; fstpl %0" : "=m"(out) : "m"(x));
    else if (op == 1)
        __asm__ volatile("fldl %1; fcos; fstpl %0" : "=m"(out) : "m"(x));
    else
        __asm__ volatile("fldl %1; fptan; fstp %%st(0); fstpl %0" : "=m"(out) : "m"(x));
    return out;
}

double __cdecl acos(double x)
{
    return __libm_sse2_core_acos(x);
}

double __cdecl cos(double x)
{
    if (!(x >= X87_TRIG_BOUNDARY) && !(x <= -X87_TRIG_BOUNDARY))
        return x87_eval_trig(x, 1);
    return __libm_sse2_core_cos(x);
}

double __cdecl exp(double x)
{
    return __libm_sse2_core_exp(x);
}

double __cdecl log(double x)
{
    return __libm_sse2_core_log(x);
}

double __cdecl log10(double x)
{
    return __libm_sse2_core_log10(x);
}

double __cdecl pow(double x, double y)
{
    return __libm_sse2_core_pow(x, y);
}

double __cdecl sin(double x)
{
    if (!(x >= X87_TRIG_BOUNDARY) && !(x <= -X87_TRIG_BOUNDARY))
        return x87_eval_trig(x, 0);
    return __libm_sse2_core_sin(x);
}

double __cdecl sqrt(double x)
{
    union { uint64_t i; double f; } Indefinite = { 0xfff8000000000000ULL };
    __m128d Value = _mm_set_sd(x);

    if (x < 0.0)
        return __acrt_report_math_error(_DOMAIN, "sqrt", x, 0.0, Indefinite.f, EDOM);
    return _mm_cvtsd_f64(_mm_sqrt_sd(Value, Value));
}

double __cdecl tan(double x)
{
    if (!(x >= X87_TRIG_BOUNDARY) && !(x <= -X87_TRIG_BOUNDARY))
        return x87_eval_trig(x, 2);
    return __libm_sse2_core_tan(x);
}
