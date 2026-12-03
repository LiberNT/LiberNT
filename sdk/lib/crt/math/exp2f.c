
#include <math.h>
#include <errno.h>

_Check_return_
float
__cdecl
exp2f(
    _In_ float x)
{
    /* Prevent compilers from folding powf(2.0f, x) back into exp2f(x). */
    static const volatile float TWO = 2.0f;
    static const volatile float FLOAT_MAX = 3.4028234663852886e+38f;
    static const volatile float TINY = 1e-30f;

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
            errno = ERANGE;
            return TINY * TINY;
        }
        if (x < -126.0f)
            return powf(TWO, x) + TINY * TINY;
    }

    return powf(TWO, x);
}
