/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Portable C implementation of the exp core following the
 *              algorithm of the amd64 libm_sse2 exp implementation, so the
 *              32-bit builds produce bit-identical results to the 64-bit ones.
 * COPYRIGHT:   Copyright (c) 2002-2019 Advanced Micro Devices, Inc.
 *              Copyright 2026 LiberNT
 *
 * The algorithm, constants and table structure follow the MIT-licensed AMD
 * libm implementation already used for the amd64 build (see exp.asm in this
 * directory):
 *
 *   n = (int)(x * (64/ln(2)))      truncating conversion
 *   j = n & 63, m = n >> 6
 *   r = x - n*(ln(2)/64)           using a head/tail split of ln(2)/64
 *   e^x = (2^m) * (2^(j/64)) * e^r
 *
 * with 2^(j/64) precomputed as head+tail pairs and e^r = 1 + q evaluated as
 * a degree-6 polynomial in pure IEEE double arithmetic.
 *
 * This file is a derivative work of the MIT-licensed AMD libm implementation
 * (Copyright (c) 2002-2019 Advanced Micro Devices, Inc.) already used for
 * the amd64 build; the register-level comments and the variable names follow
 * the register allocation of exp.asm in this directory, the in-tree AMD source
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

extern const unsigned long long __two_to_jby64_table[];
extern const unsigned long long __two_to_jby64_head_table[];
extern const unsigned long long __two_to_jby64_tail_table[];

double _exp_special(double x, double y, U32 code);

#define EXP_X_NAN  1
#define EXP_Y_ZERO 2
#define EXP_Y_INF  3

static inline double bits_to_double(uint64_t Bits)
{
    union { uint64_t i; double f; } u = { Bits };
    return u.f;
}

static inline uint64_t double_to_bits(double Value)
{
    union { double f; uint64_t i; } u = { Value };
    return u.i;
}

/* Bit patterns from the reference implementation. */
#define EXP_POSITIVE_INFINITY   0x7ff0000000000000ULL
#define EXP_NEGATIVE_INFINITY   0xfff0000000000000ULL
#define EXP_QNAN_BIT            0x0008000000000000ULL
#define EXP_MAX_EXP_ARG         0x40862e42fefa39efULL /*  709.78271289338397  */
#define EXP_DENORMAL_THRESHOLD  0xc0874046dfefd9d0ULL /* -744.03460681327306  */
#define EXP_MIN_EXP_ARG         0xc0874910d52d3051ULL /* -745.13321910194111  */
#define EXP_2_TO_NEG_26         0x3e50000000000000ULL
#define EXP_MIN_NORMAL          0x0010000000000000ULL
#define EXP_SMALLEST_DENORMAL   0x0000000000000001ULL

double __cdecl __libm_sse2_core_exp(double x)
{
    uint64_t ux = double_to_bits(x) & 0x7fffffffffffffffULL;

    if (ux >= EXP_POSITIVE_INFINITY)
    {
        uint64_t sx = double_to_bits(x);
        double y;

        if (sx == EXP_POSITIVE_INFINITY)
            return x;
        if (sx == EXP_NEGATIVE_INFINITY)
            return 0.0;
        y = bits_to_double(sx | EXP_QNAN_BIT);
        return _exp_special(x, y, EXP_X_NAN);
    }

    if (!(x <= bits_to_double(EXP_MAX_EXP_ARG)) ||
        (x < bits_to_double(EXP_DENORMAL_THRESHOLD)))
    {
        if (x > bits_to_double(EXP_MAX_EXP_ARG))
        {
            double y = bits_to_double(EXP_POSITIVE_INFINITY);
            return _exp_special(x, y, EXP_Y_INF);
        }
        if (x < bits_to_double(EXP_MIN_EXP_ARG))
        {
            double y = 0.0;
            return _exp_special(x, y, EXP_Y_ZERO);
        }
        if (UCRT_X87_MATH)
        {
            /* Measured on Windows 11 WoW64: the x87 sequence evaluates these
               subnormal results in hardware and raises underflow, inexact and
               the denormal-operand bit, while the amd64 build bit-constructs
               the same results with a clear status word. The bit-constructed
               return raises nothing by itself, so reproduce the x87 flags by
               arithmetic. */
            static volatile double tiny = 2.2250738585072014e-308;
            static volatile double denormal = 4.9406564584124654e-324;
            static volatile double three = 3.0, one = 1.0;
            volatile double sink;
            sink = tiny * tiny;       /* underflow + inexact */
            sink = denormal * one;    /* denormal operand */
            sink = one / three;       /* inexact */
            (void)sink;
        }
        return bits_to_double(EXP_SMALLEST_DENORMAL);
    }

    if (ux <= EXP_2_TO_NEG_26)
    {
        if (ux != 0 && ux <= EXP_MIN_NORMAL)
        {
            /* 1 + min_normal rounds back to 1 but raises inexact, exactly
             * like the reference implementation. Exact zero is excluded:
             * measured on Windows 11, exp(+-0) returns 1 without raising
             * inexact, where the reference implementation raises it. */
            volatile double min_normal = bits_to_double(EXP_MIN_NORMAL);
            return 1.0 + min_normal;
        }
        return x + 1.0;
    }

    {
        double dn, r, r2, r4, q, y;
        int n, j, m;

        /* n = int(x * (64/ln(2))), truncating conversion exactly as cvttpd2dq. */
        n = (int)(x * bits_to_double(0x40571547652b82feULL));
        dn = (double)n;

        /* r = x - n*ln(2)/64, with the head/tail split of ln(2)/64. */
        r = (x + dn * bits_to_double(0xbf862e42fefa0000ULL)) +
            dn * bits_to_double(0xbd1cf79abc9e3b39ULL);

        /* q = r + r^2*(1/2 + r/6) + r^4*(1/24 + r*(1/120 + r/720)), evaluated
         * in the reference implementation's exact operation order. */
        r2 = r * r;
        r4 = r2 * r2;
        q = (r + r2 * (bits_to_double(0x3fe0000000000000ULL) +
                       r * bits_to_double(0x3fc5555555555555ULL))) +
            r4 * (bits_to_double(0x3fa5555555555555ULL) +
                  r * (bits_to_double(0x3f81111111111111ULL) +
                       r * bits_to_double(0x3f56c16c16c16c17ULL)));

        j = n & 0x3f;
        m = n >> 6;

        y = q * bits_to_double(__two_to_jby64_table[j]);
        y = y + bits_to_double(__two_to_jby64_tail_table[j]);
        y = y + bits_to_double(__two_to_jby64_head_table[j]);

        if (m > -1022 || (m == -1022 && y >= 1.0))
        {
            return bits_to_double(double_to_bits(y) + ((uint64_t)(uint32_t)m << 52));
        }

        /* Scale by 2^(m+1074), constructed as the bit pattern of the power
         * of two exactly like the reference implementation. */
        {
            int shift = m + 1074;
            double scale = bits_to_double((shift >= 0 && shift < 64) ? (1ULL << shift) : 0ULL);
            return y * scale;
        }
    }
}
