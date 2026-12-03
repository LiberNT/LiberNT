#include <errno.h>
#include <fenv.h>
#include <math.h>

double __cdecl __acrt_report_math_error(int type, const char *name, double arg1, double arg2, double retval, int error);

static double
fmod_domain_error(const char *name, double dividend, double divisor, double result)
{
    (void)feraiseexcept(FE_INVALID);
    return __acrt_report_math_error(_DOMAIN, name, dividend, divisor, result, EDOM);
}

double __cdecl
ucrt_fmod(double dividend, double divisor)
{
    int dividend_class = fpclassify(dividend);
    int divisor_class = fpclassify(divisor);

    if (divisor_class == FP_NAN)
        return divisor;

    if (dividend_class == FP_NAN)
        return dividend;

    if (dividend_class == FP_INFINITE || divisor_class == FP_ZERO)
        return fmod_domain_error("fmod", dividend, divisor,
                                 copysign(NAN, dividend_class == FP_INFINITE ? dividend : 1.0));

    if (divisor_class == FP_INFINITE)
        return dividend;

    return fmod(dividend, divisor);
}

float __cdecl
ucrt_fmodf(float dividend, float divisor)
{
    if (isnan(dividend) || isnan(divisor))
        return dividend + divisor;

    if (isinf(divisor) && isfinite(dividend))
        return dividend;

    return fmodf(dividend, divisor);
}
