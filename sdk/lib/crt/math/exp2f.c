#include <math.h>
#include <errno.h>
#include <stdint.h>

#include <exp2_arch.h>

static int IsIntegral(float x)
{
    union { float f; uint32_t i; } u = { x };
    int e = (int)((u.i >> 23) & 0xff) - 127;

    if (!(u.i & 0x7fffffff))
        return 1;
    if (e < 0)
        return 0;
    if (e >= 23)
        return 1;
    return !(u.i & ((1U << (23 - e)) - 1));
}

_Check_return_
float
__cdecl
exp2f(
    _In_ float x)
{
    /* Prevent compilers from folding powf(2.0f, x) back into exp2f(x). */
    static const volatile float TWO = 2.0f;
    static const volatile float FLOAT_MAX = 3.4028234663852886e+38f;

    if (_isnan(x))
        return x + x;

    if (isfinite(x))
    {
        if (x >= 128.0f)
        {
            errno = ERANGE;
            return FLOAT_MAX * TWO;
        }
        if (x <= -150.0f)
        {
            crt_exp2f_hard_underflow();
            return 0.0f;
        }
        if (IsIntegral(x))
        {
            union { float f; uint32_t i; } u;
            int n = (int)x;

            u.i = n >= -126 ? (uint32_t)(n + 127) << 23 : 1U << (n + 149);
            if (n < -126)
                crt_exp2f_exact_subnormal_result();
            return u.f;
        }
        if (x < -126.0f)
            return crt_exp2f_subnormal_result(x, TWO);
    }

    return powf(TWO, x);
}
