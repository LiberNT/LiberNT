/*
 * PROJECT:     LiberNT ucrtbase
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Legacy _scalbf helper
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <stdint.h>
#include <errno.h>
#include <float.h>
#define _USE_MATH_DEFINES
#include <math.h>
#include <string.h>

double __cdecl __acrt_report_math_error(int type, const char *name, double arg1, double arg2, double retval, int error);

float scale_overflow_resultf(float value)
{
    uint32_t bits;
    float result;

    memcpy(&bits, &value, sizeof(bits));
    bits = (bits & 0x80000000U) | 0x7f800000U;
    memcpy(&result, &bits, sizeof(result));
    return result;
}

static void RaiseFloatOverflow(void)
{
    volatile float maximum = FLT_MAX;
    volatile float two = 2.0f;
    volatile float overflow = maximum * two;

    (void)overflow;
}

static void RaiseFloatInexact(void)
{
    volatile float one = 1.0f;
    volatile float three = 3.0f;
    volatile float inexact = one / three;

    (void)inexact;
}

static float ReportFloatOverflow(float value, long scale)
{
    RaiseFloatOverflow();
    return (float)__acrt_report_math_error(_OVERFLOW, "_scalbf", value, scale, scale_overflow_resultf(value), ERANGE);
}

float __cdecl _scalbf(float value, long scale)
{
    uint32_t bits;
    uint32_t sign;
    uint32_t exponent;
    uint32_t mantissa;
    int64_t scaled_exponent;

    memcpy(&bits, &value, sizeof(bits));
    sign = bits & 0x80000000U;
    exponent = (bits >> 23) & 0xffU;
    mantissa = bits & 0x007fffffU;

    if (exponent == 0xffU)
    {
        if (mantissa != 0)
        {
            uint32_t quieted_bits = bits | 0x00400000U;
            float quieted;

            errno = EDOM;
            if (scale < 0)
                RaiseFloatInexact();
            memcpy(&quieted, &quieted_bits, sizeof(quieted));
            return quieted;
        }
        return value;
    }

    if ((bits & 0x7fffffffU) == 0 || scale == 0)
        return value;

    if (exponent == 0 && scale > 0)
    {
        unsigned int leading_bit = 0;
        uint32_t remaining = mantissa;
        int64_t result_exponent;

        while (remaining >>= 1)
            leading_bit++;
        result_exponent = (int64_t)leading_bit - 149 + scale;
        if (result_exponent > 127)
            return ReportFloatOverflow(value, scale);
        if (result_exponent >= -126)
        {
            unsigned int shift = 23 - leading_bit;
            uint32_t significand = mantissa << shift;
            uint32_t result_bits = sign | ((uint32_t)(result_exponent + 127) << 23) |
                                   (significand & 0x007fffffU);
            float result;

            memcpy(&result, &result_bits, sizeof(result));
            return result;
        }
        else
        {
            uint32_t result_bits = sign | (mantissa << scale);
            float result;

            memcpy(&result, &result_bits, sizeof(result));
            return result;
        }
    }

    scaled_exponent = (int64_t)exponent + scale;
    if (scaled_exponent >= 0xff)
        return ReportFloatOverflow(value, scale);
    if (scaled_exponent == 0)
    {
        uint32_t result_bits = sign | mantissa;
        float result;

        memcpy(&result, &result_bits, sizeof(result));
        return result;
    }
    if (scaled_exponent < 0)
    {
        int64_t shift = 1 - scaled_exponent;
        uint32_t significand = mantissa;
        uint32_t result_bits;
        float result;

        if (exponent != 0)
            significand |= 0x00800000U;
        if (shift < 24)
            significand >>= shift;
        else
            significand = 0;
        result_bits = sign | significand;
        memcpy(&result, &result_bits, sizeof(result));
        return result;
    }
    else
    {
        uint32_t result_bits = sign | ((uint32_t)scaled_exponent << 23) | mantissa;
        float result;

        memcpy(&result, &result_bits, sizeof(result));
        return result;
    }
}
