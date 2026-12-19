
#include <stdint.h>
#include <intrin.h>
#include <errno.h>
#include <fenv.h>
#include <float.h>
#include <limits.h>
#include <malloc.h>
#define _USE_MATH_DEFINES
#include <math.h>
#include <string.h>

// atexit is needed by libsupc++
extern int __cdecl _crt_atexit(void (__cdecl*)(void));
int __cdecl atexit(void (__cdecl* function)(void))
{
    return _crt_atexit(function);
}

void* __cdecl operator_new(size_t size)
{
    return malloc(size);
}

void _cdecl operator_delete(void *mem)
{
    free(mem);
}

#ifdef _M_IX86
void _chkesp_failed(void)
{
    __debugbreak();
}
#endif

int __cdecl __acrt_initialize_sse2(void)
{
    return 0;
}

static int scale_overflowed(double value, int scale, double result, double maximum, int maximum_exponent)
{
    int exponent;

    if (scale <= 0 || fabs(result) < maximum || !_finite(value))
        return 0;

    frexp(value, &exponent);
    return scale > maximum_exponent - exponent;
}

/* The overflow result is built from its bits: INFINITY is computed at run time and rounds to the largest finite value toward zero */
static double scale_overflow_result(double value)
{
    uint64_t bits;
    double result;

    memcpy(&bits, &value, sizeof(bits));
    bits = (bits & 0x8000000000000000ULL) | 0x7ff0000000000000ULL;
    memcpy(&result, &bits, sizeof(result));
    return result;
}

static float scale_overflow_resultf(float value)
{
    uint32_t bits;
    float result;

    memcpy(&bits, &value, sizeof(bits));
    bits = (bits & 0x80000000U) | 0x7f800000U;
    memcpy(&result, &bits, sizeof(result));
    return result;
}

static void raise_underflow_inexact(void)
{
    volatile double tiny = DBL_MIN;
    volatile double underflow = tiny * tiny;
    (void)underflow;
}

double __cdecl ucrt_scalbn(double value, int scale)
{
    fenv_t env;
    double result;
    int total_underflow;

    fegetenv(&env);
    result = scalbn(value, scale);

    if (scale_overflowed(value, scale, result, DBL_MAX, DBL_MAX_EXP))
    {
        errno = ERANGE;
        return scale_overflow_result(value);
    }
    total_underflow = scale < 0 && value != 0.0 && _finite(value) && result == 0.0;
    fesetenv(&env);
    if (total_underflow)
    {
        errno = ERANGE;
        raise_underflow_inexact();
    }
    return result;
}

float __cdecl ucrt_scalbnf(float value, int scale)
{
    fenv_t env;
    float result;
    int total_underflow;

    fegetenv(&env);
    result = scalbnf(value, scale);

    if (scale_overflowed(value, scale, result, FLT_MAX, FLT_MAX_EXP))
    {
        errno = ERANGE;
        return scale_overflow_resultf(value);
    }
    total_underflow = scale < 0 && value != 0.0f && _finite(value) && result == 0.0f;
    fesetenv(&env);
    if (total_underflow)
    {
        errno = ERANGE;
        raise_underflow_inexact();
    }
    return result;
}

#ifndef UCRT_X87_MATH
static double scalb_truncated_subnormal(double value, long scale)
{
    uint64_t bits;
    uint64_t significand;
    int64_t shift;
    uint64_t units;

    memcpy(&bits, &value, sizeof(bits));
    if ((bits & 0x7ff0000000000000ULL) == 0)
        units = 0;
    else
    {
        significand = (bits & 0x000fffffffffffffULL) | 0x0010000000000000ULL;
        shift = 1 - (int64_t)((bits >> 52) & 0x7ff) - scale;
        if (shift <= 0)
            return scalbn(value, scale);
        units = shift >= 64 ? 0 : significand >> shift;
    }
    bits = (bits & 0x8000000000000000ULL) | units;
    memcpy(&value, &bits, sizeof(value));
    return value;
}
#endif

double __cdecl _scalb(double value, long scale)
{
    double result;
#ifndef UCRT_X87_MATH
    fenv_t env;

    fegetenv(&env);
#endif
    result = scalbn(value, scale);
    if (scale_overflowed(value, scale, result, DBL_MAX, DBL_MAX_EXP))
    {
        errno = ERANGE;
        return scale_overflow_result(value);
    }
#ifdef UCRT_X87_MATH
    /* 32-bit Windows 11 behavior measured in math_edge: whenever the result of
       scaling a finite nonzero input lands in the subnormal range or on zero,
       _scalb reports underflow and inexact even when the scaled result is
       exact and even when scaling up (scalb(denormal, 0) and
       scalb(denormal, 1) included). The denormal status bit is raised by the
       hardware because the computation itself consumes or produces the
       subnormal. */
    if (value != 0.0 && _finite(value) && fabs(result) < DBL_MIN)
        (void)feraiseexcept(FE_UNDERFLOW | FE_INEXACT);
    return result;
#else
    if (scale < 0 && value != 0.0 && _finite(value) && fabs(result) < DBL_MIN)
        result = scalb_truncated_subnormal(value, scale);
    fesetenv(&env);
    return result;
#endif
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
        {
            RaiseFloatOverflow();
            errno = ERANGE;
            return scale_overflow_resultf(value);
        }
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
    {
        RaiseFloatOverflow();
        errno = ERANGE;
        return scale_overflow_resultf(value);
    }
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

static void RaiseIntegerRoundingDomain(void)
{
    (void)feraiseexcept(FE_INVALID);
    *_errno() = EDOM;
}

// The following stubs cannot be implemented as stubs by spec2def, because they are intrinsics

#ifdef _MSC_VER
#pragma warning(disable:4163) // not available as an intrinsic function
#pragma warning(disable:4164) // intrinsic function not declared
#pragma function(log2)
#pragma function(log2f)
#pragma function(lrint)
#pragma function(lrintf)
#pragma function(llround)
#pragma function(llroundf)
#pragma function(lround)
#pragma function(lroundf)
#endif

long int lrint(double x)
{
    double d = rint(x);

    if (isnan(d) || isinf(d) || d < (double)LONG_MIN || d > (double)LONG_MAX)
    {
        RaiseIntegerRoundingDomain();
        return 0;
    }

    return (long int)d;
}

long int lrintf(float x)
{
    float f = rintf(x);

    if (isnan(f) || isinf(f) || f < (float)LONG_MIN || f > (float)LONG_MAX)
    {
        RaiseIntegerRoundingDomain();
        return 0;
    }
    if (f == (float)LONG_MAX)
    {
        (void)feraiseexcept(FE_INVALID);
        return LONG_MIN;
    }

    return (long int)f;
}

long long int llrint(double x)
{
    double d = rint(x);

    if (isnan(d) || isinf(d) || d < (double)LLONG_MIN || d > (double)LLONG_MAX)
    {
        RaiseIntegerRoundingDomain();
        return 0;
    }
    if (d == (double)LLONG_MAX)
    {
        (void)feraiseexcept(FE_INVALID);
        return LLONG_MIN;
    }

    return (long long int)d;
}

long long int llrintf(float x)
{
    float f = rintf(x);

    if (isnan(f) || isinf(f) || f < (float)LLONG_MIN || f > (float)LLONG_MAX)
    {
        RaiseIntegerRoundingDomain();
        return 0;
    }
    if (f == (float)LLONG_MAX)
    {
        (void)feraiseexcept(FE_INVALID);
        return LLONG_MIN;
    }

    return (long long int)f;
}

int __cdecl ilogb(double value)
{
    switch (fpclassify(value))
    {
        case FP_ZERO:
            return FP_ILOGB0;
        case FP_INFINITE:
        case FP_NAN:
            return FP_ILOGBNAN;
        default:
            return (int)_logb(value);
    }
}

int __cdecl ilogbf(float value)
{
    switch (fpclassify(value))
    {
        case FP_ZERO:
            return FP_ILOGB0;
        case FP_INFINITE:
        case FP_NAN:
            return FP_ILOGBNAN;
        default:
            return (int)logbf(value);
    }
}

long long int llround(double x)
{
    double rounded = round(x);

    if (isnan(rounded) || isinf(rounded) || rounded < (double)LLONG_MIN || rounded > (double)LLONG_MAX)
    {
        RaiseIntegerRoundingDomain();
        return 0;
    }
    if (rounded == (double)LLONG_MAX)
    {
        (void)feraiseexcept(FE_INVALID);
        return LLONG_MIN;
    }

    return (long long int)rounded;
}

long long int llroundf(float x)
{
    float rounded = roundf(x);

    if (isnan(rounded) || isinf(rounded) || rounded < (float)LLONG_MIN || rounded > (float)LLONG_MAX)
    {
        RaiseIntegerRoundingDomain();
        return 0;
    }
    if (rounded == (float)LLONG_MAX)
    {
        (void)feraiseexcept(FE_INVALID);
        return LLONG_MIN;
    }

    return (long long int)rounded;
}

long int lround(double x)
{
    double rounded = round(x);

    if (isnan(rounded) || isinf(rounded) || rounded < (double)LONG_MIN || rounded > (double)LONG_MAX)
    {
        RaiseIntegerRoundingDomain();
        return 0;
    }

    return (long int)rounded;
}

long int lroundf(float x)
{
    float rounded = roundf(x);

    if (isnan(rounded) || isinf(rounded) || rounded < (float)LONG_MIN || rounded > (float)LONG_MAX)
    {
        RaiseIntegerRoundingDomain();
        return 0;
    }
    if (rounded == (float)LONG_MAX)
    {
        (void)feraiseexcept(FE_INVALID);
        return LONG_MIN;
    }

    return (long int)rounded;
}

double __cdecl ucrt_logb(double value)
{
    return isinf(value) ? INFINITY : _logb(value);
}

float __cdecl ucrt_logbf(float value)
{
    return isinf(value) ? INFINITY : logbf(value);
}
