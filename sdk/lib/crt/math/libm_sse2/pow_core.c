/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Portable C implementation of the pow core following the
 *              algorithm of the amd64 libm_sse2 pow implementation, so the
 *              32-bit builds produce bit-identical results to the 64-bit ones.
 * COPYRIGHT:   Copyright (c) 2002-2019 Advanced Micro Devices, Inc.
 *              Copyright 2026 LiberNT
 *
 * The algorithm, constants and table structure follow the MIT-licensed AMD
 * libm implementation already used for the amd64 build (see pow.asm in this
 * directory): x^y = exp(y * log(x)) with log(x) decomposed in head/tail
 * extra precision through Ping-Tak Peter Tang's table-driven logarithm,
 * the product y * log(x) accumulated in double-double arithmetic, and the
 * exponential evaluated through the 2^(j/64) head/tail tables with a
 * degree-5 polynomial, all in pure IEEE double arithmetic. Inputs with x
 * very close to 1 use a separate degree-7 kernel; negative bases with
 * integral exponents are detected exactly and the sign is applied to the
 * result.
 *
 * This file is a derivative work of the MIT-licensed AMD libm implementation
 * (Copyright (c) 2002-2019 Advanced Micro Devices, Inc.) already used for
 * the amd64 build; the register-level comments and the variable names follow
 * the register allocation of pow.asm in this directory, the in-tree AMD source
 * of the algorithm. The MIT license of the AMD implementation expressly permits
 * sublicensing, so this derivative file is offered under the project license with the
 * inherited copyright and permission notices preserved in full, as required:
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this Software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 * DEALINGS IN THE SOFTWARE.
 */

#include <math.h>
#include <stdint.h>

#include "libm_new.h"
#include <fenv.h>
#include <xmmintrin.h>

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


extern const unsigned long long __pow_log_F_inv_head[];
extern const unsigned long long __pow_log_F_inv_tail[];
extern const unsigned long long __log_256_lead[];
extern const unsigned long long __log_256_tail[];
extern const unsigned long long __two_to_jby64_head_table[];
extern const unsigned long long __two_to_jby64_tail_table[];

double _pow_special(double x, double y, double z, U32 code);

#define POW_X_ONE_Y_SNAN   1
#define POW_X_ZERO_Z_INF   2
#define POW_X_NAN          3
#define POW_Y_NAN          4
#define POW_X_NAN_Y_NAN    5
#define POW_X_NEG_Y_NOTINT 6
#define POW_Z_ZERO         7
#define POW_Z_DENORMAL     8
#define POW_Z_INF          9

static inline double b2d(uint64_t b) { union { uint64_t i; double f; } u = { b }; return u.f; }
static inline uint64_t d2b(double v) { union { double f; uint64_t i; } u = { v }; return u.i; }

#define MANT       0x000fffffffffffffULL
#define HALF       0x3fe0000000000000ULL
#define ONE        0x3ff0000000000000ULL
#define ALL8       0x000ff00000000000ULL
#define MANT9      0x0000080000000000ULL
#define THRESHOLD  0x3fb0000000000000ULL
#define LOG2_LEAD  0x3fe62e42e0000000ULL
#define LOG2_TAIL  0x3e6efa39ef35793cULL
#define HEADMASK   0xfffffffff8000000ULL
#define C64BYLOG2  0x40571547652b82feULL
#define L64_HEAD   0x3f862e42f0000000ULL
#define L64_TAIL   0xbdfdf473de6af278ULL
#define C1_2       0x3fe0000000000000ULL
#define C1_6       0x3fc5555555555555ULL
#define C1_24      0x3fa5555555555555ULL
#define C1_120     0x3f81111111111111ULL
#define C1_720     0x3f56c16c16c16c17ULL
#define O2         0x3fe0000000000000ULL
#define O3         0x3fd5555555555555ULL
#define O4         0x3fd0000000000000ULL
#define O5         0x3fc999999999999aULL
#define O6         0x3fc5555555555555ULL
#define O7         0x3fc2492492492494ULL

#define SIGN_MASK     0x8000000000000000ULL
#define EXP_MASK      0x7ff0000000000000ULL
#define EXP_MANT      0x7fffffffffffffffULL
#define MANT_MASK     0x000fffffffffffffULL
#define POS_INF       0x7ff0000000000000ULL
#define NEG_INF       0xfff0000000000000ULL
#define POS_ONE       0x3ff0000000000000ULL
#define NEG_ONE       0xbff0000000000000ULL
#define NEG_ZERO      0x8000000000000000ULL
#define NEG_QNAN      0xfff8000000000000ULL
#define IND_PATTERN   0xfff8000000000000ULL
#define AY_MAX_BOUND  0x43e0000000000000ULL
#define AY_MIN_BOUND  0x3c00000000000000ULL
#define P65536        0x40f0000000000000ULL
#define M68800        0xc0f0cc0000000000ULL
#define DENORMAL_TINY 0xc0874046dfefd9d0ULL
#define SMALLEST_DEN  0x0000000000000001ULL
#define ENABLE_AMOST_INF 0x7fe0000000000000ULL



/* shared tail: log kernels outputs (resH, Amr, rsub, A) and y → exp(y*logx).
 * Returns the unscaled pre-result; out-params report the denormal scaling state:
 *  *out_scale: exponent scaling bits or denormal multiplier bits
 *  *out_path: 0 normal, 1 almost-inf boundary, 2 denormal, 3 overflow-inf, 4 underflow-zero
 * negate: sign bits to or into the final result. */
static double pow_shared_tail(double resH, double Amr, double rsub, double A, double y,
                              uint64_t *out_scale, int *out_path)
{
    double xmm7 = resH;
    double xmm0 = resH + Amr;
    double xmm5 = xmm0;
    double H = b2d(d2b(xmm0) & HEADMASK);
    uint64_t yhbits = d2b(y) & HEADMASK;

    double xmm2 = rsub + Amr;
    xmm7 = xmm7 - xmm5;
    double xmm1 = A - xmm2;
    xmm7 = xmm7 + Amr;
    xmm5 = xmm5 - H;
    xmm7 = xmm7 + xmm1;
    xmm7 = xmm7 + xmm5;                       /* T */

    double Yh = b2d(yhbits);
    double xmm4 = y - Yh;
    double xmm3 = xmm4;
    xmm5 = xmm7;
    double xmm6 = H;
    xmm3 = xmm3 * xmm7;
    xmm4 = xmm4 * H;
    xmm5 = xmm5 * Yh;
    xmm6 = xmm6 * Yh;

    xmm1 = xmm6;
    xmm3 = xmm3 + xmm4;
    xmm3 = xmm3 + xmm5;
    xmm1 = xmm1 + xmm3;                       /* v */
    xmm0 = xmm1;
    xmm6 = xmm6 - xmm1;
    xmm6 = xmm6 + xmm3;                       /* vt */

    {
        double v = xmm0, vt = xmm6;
        uint64_t vbits = d2b(v);
        double xv7 = b2d(C64BYLOG2) * v;

        if (!(xv7 <= b2d(P65536)))            /* ja — unordered or above → inf */
        {
            *out_path = 3;
            *out_scale = 0;
            return 0.0;
        }
        if (xv7 <= b2d(M68800))               /* jbe — below-or-equal → zero (tie rounds to even zero) */
        {
            *out_path = 4;
            *out_scale = 0;
            return 0.0;
        }

        {
            double rounded = (xv7 + b2d(0x4330000000000000ULL)) - b2d(0x4330000000000000ULL);
            int n = (int)rounded; (void)vbits;
            double dn = (double)n;
            int j = n & 0x3f;
            int mi = (n - j) >> 6;
            double r1, r, q, p0, p3, p4, r2, r3, r5;
            uint64_t scalebits;
            double t5, t1, scaled;

            r1 = v - b2d(L64_HEAD) * dn;
            r = r1 + dn * b2d(L64_TAIL);
            r = r + vt;

            p0 = b2d(C1_2);
            p3 = b2d(C1_24);
            p4 = b2d(C1_720);
            r2 = r * r;
            p0 = p0 * r;
            p3 = p3 * r;
            p4 = p4 * r;
            r5 = r2;
            r3 = r2 * r;
            p0 = p0 + b2d(ONE);
            p3 = p3 + b2d(C1_6);
            r5 = r5 * r3;
            p4 = p4 + b2d(C1_120);
            p0 = p0 * r;
            p3 = p3 * r3;
            p4 = p4 * r5;
            p3 = p3 + p4;
            q = p0 + p3;

            scalebits = (uint64_t)(uint32_t)(mi + 1023) << 52;
            t5 = b2d(__two_to_jby64_tail_table[j]);
            t1 = b2d(__two_to_jby64_head_table[j]);
            t5 = t5 * q;
            t1 = t1 * q;
            t5 = t5 + b2d(__two_to_jby64_tail_table[j]);
            t1 = t1 + t5;
            t1 = t1 + b2d(__two_to_jby64_head_table[j]);
            xmm0 = t1;

            if (scalebits == POS_INF)         /* m+1023 == 2047 boundary */
            {
                *out_path = 1;
                *out_scale = scalebits;
                return xmm0;
            }
            if (mi <= -1022)                  /* denormal threshold — cmovle logic */
            {
                *out_path = 2;
                /* denormal scaling decision replicated at call site; pass pieces */
                {
                    int ecx = mi;
                    int r11d = (xmm0 >= b2d(ONE)) ? ecx : 0;  /* cmovae — unordered false */
                    if (r11d != -1022)
                    {
                        /* true denormal */
                        uint64_t r9;
                        int cl;
                        if ((int64_t)vbits > (int64_t)DENORMAL_TINY)
                        {
                            /* tiny — smallest denormal path */
                            *out_scale = SMALLEST_DEN | 0x1000000000000000ULL; /* flag marker */
                            return xmm0;
                        }
                        ecx += 1074;
                        if (ecx < 0) ecx = 0;
                        cl = ecx & 63;
                        r9 = 1ULL << cl;
                        *out_scale = r9;
                        return xmm0;
                    }
                    /* boundary: multiply by the (m+1023)<<52 bits */
                    *out_scale = scalebits;
                    return xmm0;
                }
            }
            *out_path = 0;
            *out_scale = scalebits;
            scaled = xmm0 * b2d(scalebits);
            return scaled;
        }
    }
    /* vbits scoped inside */
}

/* table-path log kernel */
static void pow_logx_tablepath(double m, int index, double F, double Y,
                               double *out_resH, double *out_Amr, double *out_rsub, double *out_A)
{
    double f = F - Y;
    double rH = f * b2d(__pow_log_F_inv_head[index]);
    double xmm5 = rH;
    double rT = f * b2d(__pow_log_F_inv_tail[index]);
    double xmm7 = rT;
    double xmm1 = rH + rT;
    double xmm2 = xmm1;
    double xmm0 = xmm1;
    double xmm3, xmm4;

    xmm3 = b2d(O6);
    xmm1 = b2d(O3);
    xmm3 = xmm3 * xmm2;
    xmm1 = xmm1 * xmm2;
    xmm0 = xmm0 * xmm2;
    xmm5 = xmm5 - xmm2;
    xmm4 = xmm0;
    xmm3 = xmm3 + b2d(O5);
    xmm1 = xmm1 + b2d(O2);
    xmm4 = xmm4 * xmm0;
    xmm3 = xmm3 * xmm2;
    xmm1 = xmm1 * xmm0;
    xmm3 = xmm3 + b2d(O4);
    xmm7 = xmm7 + xmm5;
    xmm3 = xmm3 * xmm4;
    xmm1 = xmm1 + xmm3;
    xmm1 = xmm1 + xmm7;

    xmm5 = b2d(LOG2_TAIL) * m;
    xmm0 = b2d(__log_256_lead[index]);
    xmm5 = xmm5 - xmm1;
    xmm3 = b2d(__log_256_tail[index]);
    xmm3 = xmm3 + xmm5;
    xmm1 = xmm3;
    xmm3 = xmm3 - xmm2;
    xmm7 = b2d(LOG2_LEAD) * m;
    xmm0 = xmm0 + xmm7;

    *out_resH = xmm0;
    *out_Amr = xmm3;
    *out_rsub = xmm2;
    *out_A = xmm1;
}

/* near-one log kernel: |x - 1| < 1/16 */
static void pow_logx_nearone(double m, int index, double F, double Y,
                             double *out_resH, double *out_Amr, double *out_rsub, double *out_A)
{
    double xmm0 = F;
    double xmm1 = F - Y;
    double xmm4 = xmm1;
    double xmm3 = b2d(__pow_log_F_inv_head[index]) + b2d(__pow_log_F_inv_tail[index]);
    double xmm2, xmm5, xmm7;

    xmm4 = xmm4 * xmm3;
    xmm4 = b2d(d2b(xmm4) & HEADMASK);
    xmm5 = xmm4;
    xmm4 = xmm4 * xmm0;
    xmm1 = xmm1 - xmm4;
    xmm1 = xmm1 * xmm3;
    xmm7 = xmm1;
    xmm1 = xmm1 + xmm5;

    xmm2 = xmm1;
    xmm0 = xmm1;

    xmm3 = b2d(O7);
    xmm1 = b2d(O4);
    xmm3 = xmm3 * xmm2;
    xmm1 = xmm1 * xmm2;
    xmm0 = xmm0 * xmm2;
    xmm4 = xmm0;
    xmm3 = xmm3 + b2d(O6);
    xmm1 = xmm1 + b2d(O3);
    xmm4 = xmm4 * xmm0;
    xmm3 = xmm3 * xmm2;
    xmm1 = xmm1 * xmm2;
    xmm3 = xmm3 + b2d(O5);
    xmm3 = xmm3 * xmm2;
    xmm1 = xmm1 * xmm0;
    xmm3 = xmm3 * xmm4;

    xmm2 = xmm5;
    xmm0 = xmm7;
    xmm0 = xmm0 * xmm0;
    xmm0 = xmm0 * b2d(C1_2);
    xmm5 = xmm5 * xmm7;
    xmm5 = xmm5 + xmm0;
    xmm5 = xmm5 + xmm7;

    xmm0 = xmm2;
    xmm7 = xmm2;
    xmm0 = xmm0 * xmm0;
    xmm0 = xmm0 * b2d(C1_2);
    xmm4 = xmm0;
    xmm2 = xmm2 + xmm0;
    xmm7 = xmm7 - xmm2;
    xmm7 = xmm7 + xmm4;

    xmm3 = xmm3 + xmm7;
    xmm4 = b2d(LOG2_TAIL);
    xmm1 = xmm1 + xmm3;
    xmm4 = xmm4 * m;
    xmm1 = xmm1 + xmm5;
    xmm4 = xmm4 + b2d(__log_256_tail[index]);
    xmm4 = xmm4 - xmm1;

    xmm3 = xmm4;
    xmm1 = xmm4;
    xmm3 = xmm3 - xmm2;

    xmm0 = b2d(__log_256_lead[index]);
    xmm7 = b2d(LOG2_LEAD) * m;
    xmm0 = xmm0 + xmm7;

    *out_resH = xmm0;
    *out_Amr = xmm3;
    *out_rsub = xmm2;
    *out_A = xmm1;
}

/* normal finite computation on positive finite ax=|x|, with negate applied at the end.
 * Returns the final result; special-call exits handled by the caller via out-params. */
static double pow_finite(double ax, double y, uint64_t negate,
                         int *out_exit, uint64_t *out_exitval)
{
    uint64_t ux = d2b(ax);
    uint64_t mant = ux & MANT;
    int m_int = (int)(ux >> 52) - 1023;
    double m = (double)m_int;

    if (m_int == -1023)
    {
        double normalized = b2d(mant | ONE) - 1.0;
        uint64_t nbits = d2b(normalized);
        mant = nbits & MANT;
        m = (double)((int)(nbits >> 52) - 2045);
    }

    {
        uint64_t indexbits = (mant & ALL8) + ((mant & MANT9) << 1);
        int index = (int)(indexbits >> 44);
        double F = b2d(indexbits | HALF);
        double Y = b2d(mant | HALF);
        double xminus1abs = b2d(d2b(ax - 1.0) & 0x7fffffffffffffffULL);
        double resH, Amr, rsub, A;
        uint64_t scale;
        int path;
        double r;

        if (xminus1abs < b2d(THRESHOLD))
            pow_logx_nearone(m, index, F, Y, &resH, &Amr, &rsub, &A);
        else
            pow_logx_tablepath(m, index, F, Y, &resH, &Amr, &rsub, &A);

        r = pow_shared_tail(resH, Amr, rsub, A, y, &scale, &path);

        switch (path)
        {
        case 0: /* normal */
            return b2d(d2b(r) | negate);
        case 3: /* overflow to inf — z_is_zero_or_inf special path */
            *out_exit = POW_Z_INF;
            *out_exitval = POS_INF | negate;
            return 0.0;
        case 4: /* underflow to zero — z_is_zero_or_inf special path */
            *out_exit = POW_Z_ZERO;
            *out_exitval = 0 | negate;
            return 0.0;
        case 1: /* almost-inf boundary */
            if (r >= b2d(ONE))
            {
                *out_exit = POW_Z_INF;
                *out_exitval = POS_INF | negate;
                return 0.0;
            }
            return b2d((d2b(r) | ENABLE_AMOST_INF) | negate);
        case 2: /* denormal */
        default:
            if (scale & 0x1000000000000000ULL)
            {
                /* tiny — smallest denormal, z_denormal special */
                *out_exit = POW_Z_DENORMAL;
                *out_exitval = (scale & SMALLEST_DEN) | negate;
                return 0.0;
            }
            if (scale < 0x0010000000000000ULL)
            {
                /* true denormal — multiply by 2^cl bit pattern — result may be inexact,
                   z_denormal special exit */
                double scaled = r * b2d(scale);
                *out_exit = POW_Z_DENORMAL;
                *out_exitval = d2b(scaled) | negate;
                return 0.0;
            }
            /* boundary denormal — plain multiply then continue */
            return b2d(d2b(r * b2d(scale)) | negate);
        }
    }
}

double __cdecl __libm_sse2_core_pow(double x, double y)
{
    uint64_t ux = d2b(x), uy = d2b(y);
    double origx = x;
    uint64_t negate = 0;
    int neg = 0;

    if ((uy & EXP_MANT) == 0)
    {
        /* Measured on Windows 11 WoW64: pow(qnan, 0) returns exactly 1 but
           the x87 sequence leaves inexact raised when the base-NaN payload
           carries low bits; amd64 raises nothing. */
        if (UCRT_X87_MATH &&
            (ux & EXP_MASK) == EXP_MASK && (ux & MANT_MASK) &&
            (ux & QNAN_MASK_64) && (ux & 0x3fffULL))
            raise_fp_flags(FE_INEXACT);
        return 1.0;                               /* y == ±0 → 1 */
    }

    if (uy == POS_ONE)
    {
        /* y == 1: return x, unless x is a NaN */
        uint64_t rax = 0;
        if ((ux & EXP_MASK) == EXP_MASK) rax = ux;
        if (rax & MANT_MASK)
            return _pow_special(x, y, x, POW_X_NAN);  /* x_is_nan path — r11=0 hmm — see note */
        return x;
    }

    if (ux & SIGN_MASK)
        neg = 1;

    if (!neg)
    {
        /* positive-x dispatch */
        if (ux == POS_ONE) return x;              /* pow(1,y) = 1 — x still in xmm0 */
        if (ux == 0) goto x_is_zero;
        if ((ux & EXP_MASK) == EXP_MASK) goto x_inf_or_nan;
        if ((uy & EXP_MASK) > AY_MAX_BOUND) goto ay_very_large;
        if ((uy & EXP_MASK) < AY_MIN_BOUND)
            return b2d(POS_ONE) + y;              /* 1.0 + y */
        goto normal_finite;
    }
    else
    {
        /* negative-x dispatch */
        int64_t yexp;

        if ((uy & EXP_MASK) > AY_MAX_BOUND) goto ay_very_large;

        /* integer check on y: a non-integral exponent makes the result
           invalid only for finite negative x; negative zero and the
           non-finite inputs still take their special-value paths, as in
           the reference implementation whose not-int path re-dispatches
           x before raising. Measured on Windows 11: pow(-0, 0.5) and
           pow(-inf, -0.5) both return positive zero. */
        yexp = (int64_t)((uy & EXP_MANT) >> 52) - 1023;
        if (yexp < 0)
        {
            if ((ux & EXP_MASK) == EXP_MASK) goto x_inf_or_nan;
            if (ux == NEG_ZERO) goto x_is_zero;
            return _pow_special(x, y, b2d(NEG_QNAN), POW_X_NEG_Y_NOTINT);
        }

        if (yexp <= 53)
        {
            uint64_t lowbits = (0x000fffffffffffffULL >> yexp) & (uy & EXP_MANT);
            uint64_t unitbit;
            if (lowbits)
            {
                if ((ux & EXP_MASK) == EXP_MASK) goto x_inf_or_nan;
                if (ux == NEG_ZERO) goto x_is_zero;
                return _pow_special(x, y, b2d(NEG_QNAN), POW_X_NEG_Y_NOTINT);
            }
            unitbit = (0x0010000000000000ULL >> yexp) & (uy & EXP_MANT);
            if (unitbit)
                negate = SIGN_MASK;
        }

        if (ux == NEG_ZERO) goto x_is_zero;
        if (ux == NEG_ONE)
        {
            /* pow(-1, y) = ±1 — nan check on y */
            uint64_t rax = 0, r11;
            if ((uy & EXP_MASK) == EXP_MASK) rax = uy;
            if (rax & MANT_MASK)
            {
                r11 = uy;  /* y_is_nan path with r11 = y */
                return _pow_special(x, y, b2d(r11), POW_Y_NAN);
            }
            return b2d(POS_ONE | negate);
        }
        if ((ux & EXP_MASK) == EXP_MASK) goto x_inf_or_nan;

        /* normal finite path on |x| */
        goto normal_finite;
    }

normal_finite:
    {
        int exitcode = 0;
        uint64_t exitval = 0;
        double ax = neg ? b2d(ux & EXP_MANT) : x;
        double r;
        /* Measured on Windows 11 WoW64: exact powers of two computed through
           the x87 sequence raise no flags at all, because log2(x) is an exact
           small integer and the whole chain rounds nowhere — pow(±2, ±n)
           returns with a clear status word while the SSE2 evaluation carries
           the inexact bits of its intermediate polynomial arithmetic into the
           result. When x is a power of two, y is integral and the result is
           exact, the flags the evaluation raised do not belong to the
           operation: evaluate under a saved environment and restore it. */
        uint64_t mbits = ux & EXP_MANT;
        int64_t yexp = (int64_t)((uy & EXP_MANT) >> 52) - 1023;
        int x_is_pow2 = ((mbits & MANT_MASK) == 0) && (mbits & EXP_MASK) != 0
                        && (mbits & EXP_MASK) != EXP_MASK;
        int y_integral = (yexp >= 52) ||
                         (yexp >= 0 && ((uy & EXP_MANT) & (0x000fffffffffffffULL >> yexp)) == 0);
        if (UCRT_X87_MATH && x_is_pow2 && y_integral)
        {
            /* The composition evaluates in the SSE unit, so the exception
               state is the MXCSR alone — save and restore it directly, the
               same mechanism amd64/_set_statfp.c uses. This keeps the
               freestanding composition free of any fenv dependency. */
            unsigned int csr = _mm_getcsr();
            r = pow_finite(ax, y, negate, &exitcode, &exitval);
            if (!exitcode)
            {
                _mm_setcsr(csr);
                return r;
            }
            /* A nonzero denormal of an exact-power input is exact itself —
               pow(0.5, 1073) is precisely 2^-1073 — and the x87 chain raises
               nothing for it, where the z_denormal special exit would raise
               underflow+inexact unconditionally. Restore the environment and
               return the value directly. Exact zero results (the tie and
               below) stay on the special exits, which raise the correct
               underflow+inexact for them. */
            if (exitcode == POW_Z_DENORMAL && (exitval & EXP_MANT))
            {
                _mm_setcsr(csr);
                return b2d(exitval);
            }
        }
        else
        {
            r = pow_finite(ax, y, negate, &exitcode, &exitval);
        }
        if (exitcode)
        {
            if (exitcode == POW_Z_DENORMAL)
                return _pow_special(origx, y, b2d(exitval), POW_Z_DENORMAL);
            return _pow_special(origx, y, b2d(exitval),
                                (exitval & EXP_MANT) ? POW_Z_INF : POW_Z_ZERO);
        }
        return r;
    }

x_is_zero:
    {
        uint64_t rax = 0;
        if ((uy & EXP_MASK) == EXP_MASK)
        {
            /* y inf or nan */
            if (uy == NEG_INF)
            {
                rax = POS_INF;
                return _pow_special(x, y, b2d(rax), POW_X_ZERO_Z_INF);
            }
            if (uy & MANT_MASK)
                return _pow_special(x, y, b2d(uy), POW_Y_NAN);  /* y nan — r11=y hmm */
            /* y = +inf: return +0 (rax stays 0) — hmm — wait — check asm: cmove rax,pos_inf only for neg_inf; then falls through movd xmm0, rax — hmm — need care */
            return b2d(rax);
        }
        if (uy & SIGN_MASK)
        {
            rax = POS_INF;
            return _pow_special(x, y, b2d(rax | negate), POW_X_ZERO_Z_INF);
        }
        return b2d(0 | negate);
    }

x_inf_or_nan:
    {
        uint64_t r11 = 0;
        if (!(uy & SIGN_MASK)) r11 = POS_INF;
        if (ux & MANT_MASK) r11 = ux;             /* x nan — propagate x-ish */
        if (ux & MANT_MASK)
        {
            /* x is nan */
            uint64_t rax2 = 0;
            if ((uy & EXP_MASK) == EXP_MASK) rax2 = uy;
            if (rax2 & MANT_MASK)
            {
                /* both nan — x_nan_y_nan selection */
                uint64_t r9 = uy, r11n = ux;
                if (r11n == IND_PATTERN) r11n = r9;
                else if (r9 == IND_PATTERN) r9 = r11n;
                else {
                    if (r9 & SIGN_MASK) r9 = r11n;
                    if (r11n & SIGN_MASK) r11n = r9;
                }
                return _pow_special(x, y, b2d(r11n), POW_X_NAN_Y_NAN);
            }
            return _pow_special(x, y, b2d(r11), POW_X_NAN);
        }
        /* x inf */
        {
            uint64_t rax2 = 0;
            uint64_t r9 = uy;
            if ((uy & EXP_MASK) == EXP_MASK) rax2 = uy;
            if (rax2 & MANT_MASK)
            {
                r11 = r9;
                return _pow_special(x, y, b2d(r11), POW_Y_NAN);
            }
            return b2d(r11 | negate);
        }
    }

ay_very_large:
    {
        uint64_t ax = ux & EXP_MANT;
        uint64_t r11;
        if ((ux & EXP_MASK) == EXP_MASK) goto x_inf_or_nan;
        if (ax == 0) goto x_is_zero;
        if (ux == NEG_ONE)
        {
            uint64_t rax = 0;
            if ((uy & EXP_MASK) == EXP_MASK) rax = uy;
            if (rax & MANT_MASK)
                return _pow_special(x, y, b2d(uy), POW_Y_NAN);
            return b2d(POS_ONE | negate);
        }
        if (ax < POS_ONE)
            r11 = (uy & SIGN_MASK) ? POS_INF : 0;
        else
            r11 = (uy & SIGN_MASK) ? 0 : POS_INF;
        /* adjust_for_nan */
        {
            uint64_t rax = 0;
            if ((uy & EXP_MASK) == EXP_MASK) rax = uy;
            if (rax & MANT_MASK)
                return _pow_special(x, y, b2d(uy), POW_Y_NAN);
            if (rax)
                return b2d(r11);                  /* y_is_inf — no special call */
            /* finite very large — z_is_zero_or_inf special */
            return _pow_special(x, y, b2d(r11), (r11 & EXP_MANT) ? POW_Z_INF : POW_Z_ZERO);
        }
    }
}
