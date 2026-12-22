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

/* FIXME: at and beyond the boundary the reduction path still diverges from
   Windows. Measured on Windows 11 WoW64 (x311) at exactly 2^63:
   sin = 0.9689307156169618, cos = 0.2473323034583277, tan = 3.9175259441200088
   — an x87-66-bit-pi-flavored reduction distinct from both the amd64 ucrtbase
   reduction and the libm_sse2 composition used here. Replicating it needs the
   Windows reduction algorithm implemented in the assembler layer. */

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

/* Dispatch on the exponent bits rather than a floating-point comparison:
   the invalid flag a quiet NaN picks up on the comparison path (review on
   native i386) cannot raise through an integer test. Magnitudes strictly
   below 2^63 evaluate through the x87 hardware, NaNs included since their
   exponent bits sit above every finite magnitude. Infinities evaluate
   through the hardware too (x393 oracle probe): raw fsin/fcos/fptan of an
   infinite input returns the negative indefinite quiet NaN with the
   invalid flag raised in every rounding mode, and the oracle CRT matches
   that hardware behavior bit-for-bit. The SSE2 composition the fallback
   would take returns the same bits but raises the invalid flag only in
   MXCSR, never in the x87 status word. */
static __inline int x87_trig_inrange(double x)
{
    union { uint64_t i; double f; } bits;
    uint64_t mag;
    bits.f = x;
    mag = bits.i & 0x7fffffffffffffffULL;
    return mag < 0x43e0000000000000ULL || mag >= 0x7ff0000000000000ULL;
}

/* Measured on Windows 11 WoW64 (x398/x399 oracle probes): near the zeros of
   cos the raw x87 reduction error dominates the result — the hardware rounds
   every input in the immediate pi/2 neighborhood onto a few quantized values
   — while the oracle CRT still produces the correctly reduced values. The
   oracle refinement engages only at round-to-nearest: in the directed modes
   the oracle CRT returns the same raw hardware values as everywhere else.
   The refined values are bit-for-bit the rows the amd64 oracle produces for
   the same inputs (x398 harvest) — the oracle refinement is the same
   arithmetic the SSE2 composition evaluates — so the window dispatch falls
   through to the composition below. Inputs away from the zeros need no
   refinement: the hardware and the correctly reduced values coincide there.
   The window edge below sits inside the measured transition: the x401
   oracle probe shows the refinement engaged at 1e-5 rad from pi/2 and
   disengaged at 1e-4 rad. */
static const double x87_pio2_hi = 1.5707963267948966;    /* the double nearest pi/2 */
#define X87_REFINE_WINDOW 9.765625e-4 /* 2^-10 — covers the 5e-4 tan divergence the x404 oracle probe measured; beyond it the composition and the hardware coincide at every measured input */

static __inline int x87_near_pio2(double x, double* axp)
{
    union { uint64_t i; double f; } u;
    double ax, delta;
    u.f = x;
    u.i &= 0x7fffffffffffffffULL;
    ax = u.f;
    if (!(ax < 2.0))
        return 0;
    delta = x87_pio2_hi - ax;
    if (delta >= X87_REFINE_WINDOW || delta <= -X87_REFINE_WINDOW)
        return 0;
    if (!x87_rc_nearest())
        return 0;
    *axp = ax;
    return 1;
}

double __cdecl cos(double x)
{
    if (x87_trig_inrange(x))
    {
        double ax;
        if (x87_near_pio2(x, &ax))
            return __libm_sse2_core_cos(x);
        return x87_hw_cos(x);
    }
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
    if (x87_trig_inrange(x))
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
    if (x87_trig_inrange(x))
    {
        double ax;
        if (x87_near_pio2(x, &ax))
            return __libm_sse2_core_tan(x);
        return x87_hw_tan(x);
    }
    return __libm_sse2_core_tan(x);
}
