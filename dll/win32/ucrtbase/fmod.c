#include <math.h>

double __cdecl
ucrt_fmod(double dividend, double divisor)
{
    if (isnan(dividend) || isnan(divisor))
        return dividend + divisor;

    if (isinf(divisor) && isfinite(dividend))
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
