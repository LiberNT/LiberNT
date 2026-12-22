/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Portable C implementation of the log core following the
 *              algorithm of the amd64 libm_sse2 log implementation, so the
 *              32-bit builds produce bit-identical results to the 64-bit ones.
 * COPYRIGHT:   Copyright (c) 2002-2019 Advanced Micro Devices, Inc.
 *              Copyright 2026 LiberNT
 *
 * The algorithm, constants and table structure follow the MIT-licensed AMD
 * libm implementation already used for the amd64 build (see log.asm in this
 * directory), based on Ping-Tak Peter Tang's table-driven logarithm:
 *
 *   x = (2^m) * 2 * (F - f)  with F table-aligned in [0.5, 1] and f small
 *   log(x) = m*log(2) + log(2*F) + log(1 - r),  r = f * (1/F)
 *
 * with log(2*F) and 1/F precomputed in tables, log(2) and log(2*F) held in
 * head/tail extra precision, and log(1 - r) evaluated as a degree-6
 * polynomial in pure IEEE double arithmetic. Inputs very close to 1 use a
 * separate u = 2r/(2+r) expansion.
 *
 * This file is a derivative work of the MIT-licensed AMD libm implementation
 * (Copyright (c) 2002-2019 Advanced Micro Devices, Inc.) already used for
 * the amd64 build; the register-level comments and the variable names follow
 * the register allocation of log.asm in this directory, the in-tree AMD source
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

extern const unsigned long long __log_256_lead[];
extern const unsigned long long __log_256_tail[];
extern const unsigned long long __log_F_inv_qword[];

double _log_special(double x, double y, U32 code);

#define LOG_X_ZERO 1
#define LOG_X_NEG  2
#define LOG_X_NAN  3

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
#define LOG_POSITIVE_INFINITY   0x7ff0000000000000ULL
#define LOG_NEGATIVE_INFINITY   0xfff0000000000000ULL
#define LOG_NEGATIVE_QNAN       0xfff8000000000000ULL
#define LOG_QNAN_BIT            0x0008000000000000ULL
#define LOG_MANT_BITS           0x000fffffffffffffULL
#define LOG_ONE_BITS            0x3ff0000000000000ULL
#define LOG_HALF_BITS           0x3fe0000000000000ULL
#define LOG_MANT_ALL8           0x000ff00000000000ULL
#define LOG_MANT9               0x0000080000000000ULL

#define LOG_NEAR_ONE_THRESHOLD  0x3fb0000000000000ULL /* .0625  */
#define LOG_LOG2_LEAD           0x3fe62e42e0000000ULL /* head of log(2)  */
#define LOG_LOG2_TAIL           0x3e6efa39ef35793cULL /* tail of log(2)  */
#define LOG_1_OVER_2            0x3fe0000000000000ULL
#define LOG_1_OVER_3            0x3fd5555555555555ULL
#define LOG_1_OVER_4            0x3fd0000000000000ULL
#define LOG_1_OVER_5            0x3fc999999999999aULL
#define LOG_1_OVER_6            0x3fc5555555555555ULL

/* Near-one expansion coefficients. */
#define LOG_CA1                 0x3fb55555555554e6ULL
#define LOG_CA2                 0x3f89999999bac6d4ULL
#define LOG_CA3                 0x3f62492307f1519fULL
#define LOG_CA4                 0x3f3c8034c85dfff0ULL

/* Measured on Windows 11 WoW64: the x87 evaluation sequence rounds even for
   results that come out exact, so every log path returns with inexact
   raised, where the amd64 build leaves the status word clear on exact
   results. Reproduce the x87 inexact by arithmetic; the injected value
   constant-folds the body away in the exact SSE2 build. */
static inline void raise_x87_inexact(void)
{
    if (UCRT_X87_MATH)
    {
        static volatile double one = 1.0, three = 3.0;
        volatile double sink;
        sink = one / three;
        (void)sink;
    }
}

double __cdecl __libm_sse2_core_log(double x)
{
    uint64_t ux = double_to_bits(x);
    uint64_t abits = ux & 0x7fffffffffffffffULL;

    if (abits >= LOG_POSITIVE_INFINITY)
    {
        if (ux == LOG_POSITIVE_INFINITY)
        {
            raise_x87_inexact();
            return x;
        }
        if (ux == LOG_NEGATIVE_INFINITY)
        {
            double y = bits_to_double(LOG_NEGATIVE_QNAN);
            return _log_special(x, y, LOG_X_NEG);
        }
        {
            double y = bits_to_double(ux | LOG_QNAN_BIT);
            return _log_special(x, y, LOG_X_NAN);
        }
    }

    {
        int expbits = (int)(ux >> 52);
        int m_int = expbits - 1023;
        double m = (double)m_int;
        uint64_t mant = ux & LOG_MANT_BITS;
        double xminus1 = x - 1.0;

        if (m_int == -1023)
        {
            /* Denormal input: normalize the significand through the exact
             * subtraction of the reference implementation and derive both
             * the mantissa and the exponent from the normalized value. */
            double normalized = bits_to_double(mant | LOG_ONE_BITS) - 1.0;
            uint64_t nbits = double_to_bits(normalized);
            mant = nbits & LOG_MANT_BITS;
            m = (double)((int)(nbits >> 52) - 2045);
        }

        /* Table index: first 8 mantissa bits plus the 9th mantissa bit
         * shifted in, exactly as the reference implementation composes it. */
        {
            uint64_t indexbits = (mant & LOG_MANT_ALL8) + ((mant & LOG_MANT9) << 1);
            int index = (int)(indexbits >> 44);
            double F = bits_to_double(indexbits | LOG_HALF_BITS);
            double Y = bits_to_double(mant | LOG_HALF_BITS);
            double absxminus1 = bits_to_double(double_to_bits(xminus1) & 0x7fffffffffffffffULL);

            if (!(absxminus1 < bits_to_double(LOG_NEAR_ONE_THRESHOLD)))
            {
                double f, r, r2, r4, poly;
                double p63, p32, tail, lead;

                if (!(x > 0.0))
                {
                    if (x == 0.0)
                    {
                        double y = bits_to_double(LOG_NEGATIVE_INFINITY);
                        return _log_special(x, y, LOG_X_ZERO);
                    }
                    {
                        double y = bits_to_double(LOG_NEGATIVE_QNAN);
                        return _log_special(x, y, LOG_X_NEG);
                    }
                }

                /* r = (F - Y) * (1/F) */
                f = F - Y;
                r = f * bits_to_double(__log_F_inv_qword[index]);

                /* poly = ((r/6 + 1/5)*r + 1/4)*r^4 + (r/3 + 1/2)*r^2 + r,
                 * evaluated in the reference implementation's exact order. */
                p63 = bits_to_double(LOG_1_OVER_6);
                p32 = bits_to_double(LOG_1_OVER_3);
                p63 = p63 * r;
                p32 = p32 * r;
                r2 = r * r;
                r4 = r2;
                p63 = p63 + bits_to_double(LOG_1_OVER_5);
                p32 = p32 + bits_to_double(LOG_1_OVER_2);
                r4 = r4 * r2;
                p63 = p63 * r;
                p32 = p32 * r2;
                p63 = p63 + bits_to_double(LOG_1_OVER_4);
                p32 = p32 + r;
                p63 = p63 * r4;
                poly = p32 + p63;

                tail = bits_to_double(LOG_LOG2_TAIL);
                tail = tail * m;
                tail = tail - poly;
                tail = bits_to_double(__log_256_tail[index]) + tail;

                lead = bits_to_double(__log_256_lead[index]);
                lead = lead + bits_to_double(LOG_LOG2_LEAD) * m;

                {
                    double result = lead + tail;
                    raise_x87_inexact();
                    return result;
                }
            }
        }

        /* Near one: r = x - 1 small. log(x) = r - correction + expansion in
         * u = 2r/(2+r), in the reference implementation's exact order. */
        {
            double r = x - 1.0;
            double twoPlusR = 2.0 + r;
            double halfu = r / twoPlusR;
            double correction = r * halfu;
            double u = halfu + halfu;
            double u2 = u * u;
            double p1 = bits_to_double(LOG_CA2);
            double p2 = bits_to_double(LOG_CA4);
            double u7;

            p1 = p1 * u2;
            p2 = p2 * u2;
            p1 = p1 + bits_to_double(LOG_CA1);
            p2 = p2 + bits_to_double(LOG_CA3);
            u2 = u2 * u;
            p1 = p1 * u2;
            u2 = u2 * u2;
            u7 = u2 * u;
            p2 = p2 * u7;
            p1 = p1 + p2;
            p1 = p1 - correction;

            {
                double result = r + p1;
                raise_x87_inexact();
                return result;
            }
        }
    }
}
