#include <errno.h>
#include <fenv.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

struct remquo_format
{
    int fraction_bits;
    int exponent_bits;
    int bias;
};

static uint64_t
unpack_significand(uint64_t bits, const struct remquo_format *format, int *exponent)
{
    uint64_t hidden = UINT64_C(1) << format->fraction_bits;
    uint64_t significand = bits & (hidden - 1);
    int field = (int)(bits >> format->fraction_bits);

    if (field)
    {
        *exponent = field - format->bias - format->fraction_bits;
        return significand | hidden;
    }

    *exponent = 1 - format->bias - format->fraction_bits;
    while (significand < hidden)
    {
        significand <<= 1;
        --*exponent;
    }
    return significand;
}

static uint64_t
pack_remainder(uint64_t significand, int exponent, uint64_t sign,
               const struct remquo_format *format)
{
    uint64_t hidden = UINT64_C(1) << format->fraction_bits;

    if (!significand)
        return sign;

    while (significand < hidden)
    {
        significand <<= 1;
        --exponent;
    }

    exponent += format->bias + format->fraction_bits;
    if (exponent <= 0)
        return sign | (significand >> (1 - exponent));

    return sign | ((uint64_t)exponent << format->fraction_bits) | (significand & (hidden - 1));
}

static uint64_t
remquo_finite(uint64_t numerator, uint64_t denominator, int *quotient,
              const struct remquo_format *format)
{
    uint64_t sign_bit = UINT64_C(1) << (format->fraction_bits + format->exponent_bits);
    uint64_t sign = numerator & sign_bit;
    uint64_t magnitude = numerator & (sign_bit - 1);
    uint64_t divisor, remainder;
    uint32_t quotient_bits = 0;
    int numerator_exp, denominator_exp, shift;

    if (!magnitude)
        return numerator;

    remainder = unpack_significand(magnitude, format, &numerator_exp);
    divisor = unpack_significand(denominator & (sign_bit - 1), format, &denominator_exp);
    shift = numerator_exp - denominator_exp;

    if (shift < -1 || (shift == -1 && remainder <= divisor))
        return numerator;

    if (shift == -1)
    {
        remainder = 2 * divisor - remainder;
        quotient_bits = 1;
        denominator_exp = numerator_exp;
        sign ^= sign_bit;
    }
    else
    {
        for (;;)
        {
            quotient_bits <<= 1;
            if (remainder >= divisor)
            {
                remainder -= divisor;
                quotient_bits |= 1;
            }
            if (shift == 0)
                break;
            remainder <<= 1;
            --shift;
        }

        if (2 * remainder > divisor || (2 * remainder == divisor && (quotient_bits & 1)))
        {
            remainder = divisor - remainder;
            ++quotient_bits;
            sign ^= sign_bit;
        }
    }

    quotient_bits &= INT_MAX;
    *quotient = ((numerator ^ denominator) & sign_bit) ? -(int)quotient_bits : (int)quotient_bits;
    return pack_remainder(remainder, denominator_exp, sign, format);
}

static void
remquo_domain_error(void)
{
    errno = EDOM;
    (void)feraiseexcept(FE_INVALID);
}

double __cdecl
remquo(double numerator, double denominator, int *quotient)
{
    static const struct remquo_format format = { 52, 11, 1023 };
    uint64_t left, right;
    double result;
    int numerator_class = fpclassify(numerator);
    int denominator_class = fpclassify(denominator);

    *quotient = 0;
    if (numerator_class == FP_NAN || denominator_class == FP_NAN)
        return numerator + denominator;

    if (numerator_class == FP_INFINITE || denominator_class == FP_ZERO)
    {
        remquo_domain_error();
        return fabs(NAN);
    }

    if (denominator_class == FP_INFINITE)
        return numerator;

    memcpy(&left, &numerator, sizeof(left));
    memcpy(&right, &denominator, sizeof(right));
    left = remquo_finite(left, right, quotient, &format);
    memcpy(&result, &left, sizeof(result));
    return result;
}

float __cdecl
remquof(float numerator, float denominator, int *quotient)
{
    static const struct remquo_format format = { 23, 8, 127 };
    uint32_t left, right;
    float result;
    int numerator_class = fpclassify(numerator);
    int denominator_class = fpclassify(denominator);

    *quotient = 0;
    if (numerator_class == FP_NAN || denominator_class == FP_NAN)
        return numerator + denominator;

    if (numerator_class == FP_INFINITE || denominator_class == FP_ZERO)
    {
        remquo_domain_error();
        return fabsf(NAN);
    }

    if (denominator_class == FP_INFINITE)
        return numerator;

    memcpy(&left, &numerator, sizeof(left));
    memcpy(&right, &denominator, sizeof(right));
    left = (uint32_t)remquo_finite(left, right, quotient, &format);
    memcpy(&result, &left, sizeof(result));
    return result;
}
