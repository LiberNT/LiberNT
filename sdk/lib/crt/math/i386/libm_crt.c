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

/* Measured on Windows 11 WoW64 (trigx87probe x276 and the x87range oracle
   probe): the 32-bit ucrtbase evaluates sin, cos and tan through the x87
   hardware instructions. Inputs at or beyond the hardware reduction range
   first reduce with fprem1 against pi scaled by 2^62 and then evaluate the
   same hardware instruction again; the assembler layer reproduces that
   sequence bit-for-bit. The x87 instructions evaluate in the precision
   selected by the ambient control word, matching the CRT-initialized
   extended precision. */
/* The x87 hardware evaluation lives in the i386 assembler layer
   (trigx87_asm.s) so the MSVC WoW64 build assembles it through the
   asm.inc macro layer; the precision-control and rounding behavior is
   identical to the inline form measured in x276. */
double __cdecl x87_hw_sin(double x);
double __cdecl x87_hw_cos(double x);
double __cdecl x87_hw_tan(double x);
int __cdecl x87_rc_nearest(void);

double __cdecl acos(double x)
{
    return __libm_sse2_core_acos(x);
}

/* The x87 assembler layer now also implements the oracle CRT's out-of-range
   reduction, so finite magnitudes at and above 2^63 can use the same hardware
   path as the large in-range inputs. Nonfinite inputs always evaluate through
   the hardware (x393 oracle probe): raw fsin/fcos/fptan of an infinite input
   returns the negative indefinite quiet NaN with the invalid flag raised in
   every rounding mode, and the oracle CRT matches that hardware behavior
   bit-for-bit. The SSE2 composition would return the same bits but raise the
   invalid flag only in MXCSR, never in the x87 status word. */

/* Measured on Windows 11 WoW64 (x397 oracle probe, flag rows): the oracle
   CRT dispatches on the rounding mode. At round-to-nearest the x87 status
   word stays clean and the inexact flag lands in MXCSR — the evaluation is
   the SSE2 composition, the same arithmetic the amd64 CRT evaluates — while
   the directed rounding modes leave the precision exception in the x87
   status word with MXCSR untouched — the evaluation is the x87 hardware at
   forced nearest, exactly what raw fsin/fcos/fptan produce. The composition
   and the forced-nearest hardware round to the same double almost
   everywhere, so the dispatch is invisible in the values except nearest the
   zeros of cos, where only the composition reduces accurately (the x398/x399
   pi/2-window probes). Invalid inputs are the exception inside the
   exception: the oracle raises the invalid flag in the x87 status word in
   every rounding mode, nearest included, so NaNs and infinities evaluate
   through the hardware at all times. */
static __inline int x87_trig_invalid(double x)
{
    union { uint64_t i; double f; } bits;
    bits.f = x;
    return (bits.i & 0x7fffffffffffffffULL) >= 0x7ff0000000000000ULL;
}

/* ...and only below the measured reduction boundary, which the x407 oracle
   probe pins per function: the composition evaluation at round-to-nearest
   shows in the x87 status word as untouched (sw stays zero) for sin and cos
   inputs through 90111, while exactly 90112 — a clean 2^16 x 1.375 — already
   raises the x87 inexact flag of the hardware path. Tan switches far earlier,
   composition through 12768 and hardware at exactly 12800, because the
   quotient degrades faster than the operands. Above the boundary the oracle evaluates through
   the x87 hardware in every rounding mode: the inexact exception lands in
   the x87 status word and MXCSR stays untouched. The hardware reduction
   keeps its 66-bit pi accuracy at magnitudes where the composition reduction
   degrades, so the oracle keeps it on the large-input path. */
static __inline int x87_trig_small_sincos(double x)
{
    union { uint64_t i; double f; } bits;
    bits.f = x;
    return (bits.i & 0x7fffffffffffffffULL) < 0x40f6000000000000ULL /* 90112.0 */;
}

static __inline int x87_trig_small_tan(double x)
{
    union { uint64_t i; double f; } bits;
    bits.f = x;
    return (bits.i & 0x7fffffffffffffffULL) < 0x40c9000000000000ULL /* 12800.0 */;
}

double __cdecl cos(double x)
{
    if (x87_trig_invalid(x) || !x87_rc_nearest() || !x87_trig_small_sincos(x))
        return x87_hw_cos(x);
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
    if (x87_trig_invalid(x) || !x87_rc_nearest() || !x87_trig_small_sincos(x))
        return x87_hw_sin(x);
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
    if (x87_trig_invalid(x) || !x87_rc_nearest() || !x87_trig_small_tan(x))
        return x87_hw_tan(x);
    return __libm_sse2_core_tan(x);
}
