/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x87 floating-point behavior hooks for exp2 and exp2f on i386
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <math.h>
#include <errno.h>
#include <fenv.h>
#include <stdint.h>

/* Raise floating-point exception flags by arithmetic: the CRT math library
   does not link the header-inline exception raiser. The volatile operands
   force the computation at runtime. */
static __inline void crt_exp2_raise_fp_flags(int flags)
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

static __inline void crt_exp2_x87_save(unsigned short Env[14])
{
#if defined(__GNUC__)
    __asm__ __volatile__ ("fnstenv %0" : "=m" (*Env));
#else
    __asm mov eax, Env
    __asm fnstenv [eax]
#endif
}

static __inline void crt_exp2_x87_restore(unsigned short Env[14])
{
#if defined(__GNUC__)
    __asm__ __volatile__ ("fldenv %0" : : "m" (*Env));
#else
    __asm mov eax, Env
    __asm fldenv [eax]
#endif
}

static __inline void crt_exp2_hard_underflow(void)
{
    /* The 32-bit Windows ucrtbase computes exp2 through the x87
       f2xm1/fscale sequence, whose hard underflow to zero reports ERANGE
       and raises underflow and inexact; the amd64 ucrtbase returns zero
       without reporting anything. */
    errno = ERANGE;
    crt_exp2_raise_fp_flags(FE_UNDERFLOW | FE_INEXACT);
}

static __inline void crt_exp2_exact_subnormal_result(void)
{
    /* Windows x87 raises the denormal exception when the exact subnormal
       result returns through st(0); underflow and inexact stay clear
       because the extended-precision result is exact. */
    crt_exp2_raise_fp_flags(FE_DENORMAL);
}

static __inline double crt_exp2_subnormal_result(double x, double two)
{
    /* Non-integral exponents in the subnormal-result range: the x87 result
       is exact in extended precision, so underflow never raises; inexact
       comes from the computation and denormal from the subnormal return
       through st(0). Save the x87 environment around the computation to
       discard its status-flag pollution and reproduce the x87 flag pattern.
       fnstenv/fldenv are x87 instructions, so this path runs on the Pentium
       Pro target. */
    unsigned short Env[14];
    double Result;

    crt_exp2_x87_save(Env);
    Result = pow(two, x);
    crt_exp2_x87_restore(Env);
    crt_exp2_raise_fp_flags(FE_DENORMAL | FE_INEXACT);
    return Result;
}

static __inline int crt_exp2_tiny_input(double x, double *result)
{
    /* Bit-test the tiny-input range: floating-point comparisons would raise
       on quiet NaNs. */
    union { double d; uint64_t i; } ux = { x };
    const uint64_t ax = ux.i & 0x7fffffffffffffffULL;
    const uint64_t tiny_intermediate_edge = 0x00171547652b82feULL;
    const uint64_t one_ep300 = 0x01a56e1fc2f8f359ULL;

    if (ax == 0 || ax > one_ep300)
        return 0;

    if (ax < tiny_intermediate_edge)
        crt_exp2_raise_fp_flags(FE_UNDERFLOW | FE_DENORMAL | FE_INEXACT);
    else
        crt_exp2_raise_fp_flags(FE_INEXACT);
    *result = 1.0;
    return 1;
}

static __inline void crt_exp2f_hard_underflow(void)
{
    /* Windows x87 hard underflow to zero reports ERANGE and raises
       underflow and inexact; amd64 returns zero silently. */
    errno = ERANGE;
    crt_exp2_raise_fp_flags(FE_UNDERFLOW | FE_INEXACT);
}

static __inline void crt_exp2f_exact_subnormal_result(void)
{
    /* The exact subnormal result returning through st(0) raises the x87
       denormal exception. */
    crt_exp2_raise_fp_flags(FE_DENORMAL);
}

static __inline float crt_exp2f_subnormal_result(float x, float two)
{
    /* Non-integral exponents in the subnormal-result range: exact in
       extended precision, so no underflow; inexact from the computation,
       denormal from the subnormal st(0) return. Save the x87 environment
       around the computation to discard its status-flag pollution;
       fnstenv/fldenv are x87 instructions, so this path runs on the Pentium
       Pro target. */
    unsigned short Env[14];
    float Result;

    crt_exp2_x87_save(Env);
    Result = powf(two, x);
    crt_exp2_x87_restore(Env);
    crt_exp2_raise_fp_flags(FE_DENORMAL | FE_INEXACT);
    return Result;
}
