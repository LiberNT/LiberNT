/*
 * PROJECT:     ReactOS CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Implementation of _dexp and _fdexp.
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

double __cdecl scalbn(double X, int N);

extern const unsigned long long __two_to_jby64_table[];
extern const unsigned long long __two_to_jby64_head_table[];
extern const unsigned long long __two_to_jby64_tail_table[];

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

#define EXP_POSITIVE_INFINITY   0x7ff0000000000000ULL
#define EXP_NEGATIVE_INFINITY   0xfff0000000000000ULL
#define EXP_QNAN_BIT            0x0008000000000000ULL
#define EXP_2_TO_NEG_26         0x3e50000000000000ULL
#define EXP_MIN_NORMAL          0x0010000000000000ULL

static short ClassifyResult(double X)
{
    if (isnan(X))
        return _NANCODE;
    if (isinf(X))
        return _INFCODE;
    if (X == 0.0)
        return 0;
    return _FINITE;
}

static short ClassifyResultF(float X)
{
    if (isnan(X))
        return _NANCODE;
    if (isinf(X))
        return _INFCODE;
    if (X == 0.0f)
        return 0;
    return _FINITE;
}

/*
 * Compute exp(X) * 2^Eoff * Y.
 *
 * The evaluation follows the amd64 libm_sse2 exp core step for step, so the
 * mantissa bits are exactly those of exp(X) whenever that value is
 * representable. The scaling exponent Eoff is folded into the decomposition
 * exponent before any rounding takes place, and Y multiplies the mantissa
 * before the power of two is applied. Multiplication by a power of two is
 * exact outside the subnormal range and commutes with rounding, so in-range
 * inputs keep the bit patterns of the exp(X)-then-scale ordering, while
 * inputs whose intermediate exponential or scaling step would overflow or
 * underflow the representable range still produce the correctly scaled
 * finite result whenever the final value is representable.
 */
static double
DexpValue(double X, double Y, long Eoff)
{
    uint64_t ux = double_to_bits(X) & 0x7fffffffffffffffULL;

    if (ux >= EXP_POSITIVE_INFINITY)
    {
        uint64_t sx = double_to_bits(X);

        if (sx == EXP_POSITIVE_INFINITY)
            return X * Y;
        if (sx == EXP_NEGATIVE_INFINITY)
            return 0.0 * Y;
        return bits_to_double(sx | EXP_QNAN_BIT);
    }

    {
        double dn, r, r2, r4, q, y;
        long long n, m;
        long ktot;
        int j;

        if (ux <= EXP_2_TO_NEG_26)
        {
            /* exp(x) is 1+x exactly in this range; scale that value. */
            if (ux <= EXP_MIN_NORMAL)
            {
                volatile double min_normal = bits_to_double(EXP_MIN_NORMAL);
                y = 1.0 + min_normal;
            }
            else
                y = X + 1.0;
            m = 0;
        }
        else
        {
            /* n = int(x * (64/ln(2))), truncating conversion. Inputs beyond
             * the representable exponential range saturate the truncation;
             * their results lie outside any rescuable range anyway. */
            double xn = X * bits_to_double(0x40571547652b82feULL);

            if (xn > 2000000000.0)
                return bits_to_double(EXP_POSITIVE_INFINITY);
            if (xn < -2000000000.0)
                return 0.0;

            n = (int)xn;
            dn = (double)n;

            r = (X + dn * bits_to_double(0xbf862e42fefa0000ULL)) +
                dn * bits_to_double(0xbd1cf79abc9e3b39ULL);

            r2 = r * r;
            r4 = r2 * r2;
            q = (r + r2 * (bits_to_double(0x3fe0000000000000ULL) +
                           r * bits_to_double(0x3fc5555555555555ULL))) +
                r4 * (bits_to_double(0x3fa5555555555555ULL) +
                      r * (bits_to_double(0x3f81111111111111ULL) +
                           r * bits_to_double(0x3f56c16c16c16c17ULL)));

            j = (int)(n & 0x3f);
            m = n >> 6;

            y = q * bits_to_double(__two_to_jby64_table[j]);
            y = y + bits_to_double(__two_to_jby64_tail_table[j]);
            y = y + bits_to_double(__two_to_jby64_head_table[j]);
        }

        /* Multiply the mantissa by the factor before scaling, so a factor
           outside the overflowed or underflowed intermediate range can
           still rescue the final result. */
        y = y * Y;
        if (y == 0.0 || !isfinite(y))
            return y;

        /* Apply the combined exponent m + Eoff in one scaling step. The
           power of two scaling is exact outside the subnormal range, and
           the final multiplication rounds into the subnormal range exactly
           once, matching the reference implementation's mechanism. */
        /* scalbn applies the power of two in exact steps and rounds into
           the subnormal range exactly once, bit-identical to the reference
           implementation's exponent arithmetic for every representable
           result. The mantissa may lie anywhere in the representable range
           after the factor multiplication, and the combined exponent can be
           arbitrarily large in either direction, so the full scaling range
           is required: the clamp only keeps the long-to-int conversion exact,
           and scalbn itself produces the correct infinity or zero beyond the
           representable range. */
        ktot = (long)m + Eoff;
        if (ktot > 30000)
            ktot = 30000;
        if (ktot < -30000)
            ktot = -30000;
        return scalbn(y, (int)ktot);
    }
}

short __cdecl _dexp(double *Px, double Y, long Eoff)
{
    const double X = *Px;
    double Result;
    uint64_t xbits;

    /* A NaN in the first argument is returned unchanged. The check and the
       passthrough are purely bitwise: the input already occupies *Px, and
       copying it through a floating-point operation would quiet a signaling
       payload, which the reference implementation preserves. */
    memcpy(&xbits, Px, sizeof(xbits));
    if ((xbits & 0x7fffffffffffffffULL) > EXP_POSITIVE_INFINITY)
        return _NANCODE;
    if (isnan(Y))
    {
        *Px = Y;
        return _NANCODE;
    }

    Result = DexpValue(X, Y, Eoff);
    *Px = Result;

    if (isinf(Result) && !isinf(X) && !isinf(Y))
        errno = ERANGE;
    else if (Result == 0.0 && !isinf(X) && !isinf(Y) && Y != 0.0)
        errno = ERANGE;
    return ClassifyResult(Result);
}

short __cdecl _fdexp(float *Px, float Y, long Eoff)
{
    const float X = *Px;
    double Wide;
    float Result;
    uint32_t xbits;

    /* Bitwise signaling-payload passthrough, as in _dexp. */
    memcpy(&xbits, Px, sizeof(xbits));
    if ((xbits & 0x7fffffffU) > 0x7f800000U)
        return _NANCODE;
    if (isnan(Y))
    {
        *Px = Y;
        return _NANCODE;
    }

    /* Evaluate in double precision and round once, so that a scaling step
       inside the subnormal float range cannot lose a rescuable result. */
    Wide = DexpValue((double)X, (double)Y, Eoff);
    Result = (float)Wide;
    *Px = Result;

    if (isinf(Result) && !isinf(X) && !isinf(Y))
        errno = ERANGE;
    else if (Result == 0.0f && !isinf(X) && !isinf(Y) && Y != 0.0f)
        errno = ERANGE;
    return ClassifyResultF(Result);
}
