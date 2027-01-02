/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Implementation of _dexp and _fdexp.
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

double __cdecl scalbn(double X, int N);
float __cdecl scalbnf(float X, int N);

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

static inline float bits_to_float(uint32_t Bits)
{
    union { uint32_t i; float f; } u = { Bits };
    return u.f;
}

static inline uint32_t float_to_bits(float Value)
{
    union { float f; uint32_t i; } u = { Value };
    return u.i;
}

static float RoundToFloat(float Value)
{
    volatile float Rounded = Value;
    return Rounded;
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

/* Arguments beyond these limits saturate whatever the offset is. A negative one gives zero without a range error. */
#define DEXP_ARGUMENT_LIMIT     1842.0
#define FDEXP_ARGUMENT_LIMIT    229.0f

/* The offset and the exponent of the exponential are added as 32-bit numbers, which wrap. */
static int CombineExponents(int Exponent, long Eoff)
{
    int Sum = (int)((unsigned int)Exponent + (unsigned int)Eoff);

    if (Sum > 30000)
        return 30000;
    if (Sum < -30000)
        return -30000;
    return Sum;
}

/*
 * Compute the unscaled mantissa and binary exponent of exp(X). The range
 * reduction follows the amd64 libm_sse2 exp core step for step, but keeps
 * the power of two separate so callers can combine it with their own scale.
 */
static double
DexpCore(double X, int *Exponent)
{
    uint64_t ux = double_to_bits(X) & 0x7fffffffffffffffULL;
    double dn, r, r2, r4, q, y;
    int n, m, j;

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
        /* n = int(x * (64/ln(2))), truncating conversion. */
        n = (int)(X * bits_to_double(0x40571547652b82feULL));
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

        if (y >= bits_to_double(0x3ff6a09e667f3bcdULL))
        {
            /* Keep the factor multiplication in the centered mantissa binade
             * [sqrt(1/2), sqrt(2)). The lower half is already precise enough,
             * while the upper half is halved so a large factor cannot overflow
             * merely because the core chose a mantissa close to two. The exact
             * power of two is folded into the exponent. */
            y *= 0.5;
            m += 1;
        }
    }

    *Exponent = m;
    return y;
}

/*
 * Compute exp(X) * 2^Eoff * Y.
 *
 * The evaluation follows the amd64 libm_sse2 exp core step for step, so the
 * mantissa bits are exactly those of exp(X) whenever that value is
 * representable. The normalized mantissa multiplies Y in double precision
 * before the power of two is applied. This ordering is observable when Y is
 * subnormal or near the overflow boundary; Windows 11 probes show that the
 * double helper keeps the normalized double product, while the float helper
 * performs the corresponding multiplication in float precision.
 */
static double
DexpValue(double X, double Y, long Eoff)
{
    uint64_t ux = double_to_bits(X) & 0x7fffffffffffffffULL;

    if (ux >= EXP_POSITIVE_INFINITY)
    {
        uint64_t sx = double_to_bits(X);

        /* The NaN of an invalid product is positive on every architecture. */
        if (sx == EXP_POSITIVE_INFINITY)
            return (Y == 0.0) ? bits_to_double(EXP_POSITIVE_INFINITY | EXP_QNAN_BIT) : X * Y;
        if (sx == EXP_NEGATIVE_INFINITY)
            return isinf(Y) ? bits_to_double(EXP_POSITIVE_INFINITY | EXP_QNAN_BIT) : 0.0 * Y;
        return bits_to_double(sx | EXP_QNAN_BIT);
    }

    {
        double y;
        int m;

        if (X > DEXP_ARGUMENT_LIMIT)
            return (Y == 0.0) ? Y : bits_to_double(EXP_POSITIVE_INFINITY) * Y;
        if (X < -DEXP_ARGUMENT_LIMIT)
            return 0.0 * Y;

        /* Multiply the normalized mantissa by the factor before scaling.
           This product is itself a rounded double-precision intermediate:
           subnormal factors round here, and an overflow here is not rescued
           by a later negative scale. */
        y = DexpCore(X, &m) * Y;
        if (y == 0.0 || !isfinite(y))
            return y;
        return scalbn(y, CombineExponents(m, Eoff));
    }
}

static float
FdexpValue(float X, float Y, long Eoff)
{
    uint32_t ux = float_to_bits(X) & 0x7fffffffU;

    if (ux >= 0x7f800000U)
    {
        uint32_t sx = float_to_bits(X);

        if (sx == 0x7f800000U)
            return (Y == 0.0f) ? bits_to_float(0x7fc00000U) : X * Y;
        if (sx == 0xff800000U)
            return isinf(Y) ? bits_to_float(0x7fc00000U) : 0.0f * Y;
        return bits_to_float(sx | 0x00400000U);
    }

    {
        float y;
        int m;

        if (X > FDEXP_ARGUMENT_LIMIT)
            return (Y == 0.0f) ? Y : bits_to_float(0x7f800000U) * Y;
        if (X < -FDEXP_ARGUMENT_LIMIT)
            return 0.0f * Y;

        y = RoundToFloat((float)DexpCore((double)X, &m));
        y = RoundToFloat(y * Y);
        if (y == 0.0f || !isfinite(y))
            return y;
        return scalbnf(y, CombineExponents(m, Eoff));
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

    if (isnan(Result))
        errno = EDOM;
    else if (!isinf(X) && !isinf(Y) &&
             (isinf(Result) || (Result == 0.0 && Y != 0.0 && X >= -DEXP_ARGUMENT_LIMIT)))
        errno = ERANGE;
    return ClassifyResult(Result);
}

short __cdecl _fdexp(float *Px, float Y, long Eoff)
{
    const float X = *Px;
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

    Result = FdexpValue(X, Y, Eoff);
    *Px = Result;

    if (isnan(Result))
        errno = EDOM;
    else if (!isinf(X) && !isinf(Y) &&
             (isinf(Result) || (Result == 0.0f && Y != 0.0f && X >= -FDEXP_ARGUMENT_LIMIT)))
        errno = ERANGE;
    return ClassifyResultF(Result);
}
