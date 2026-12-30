#include <float.h>
#include <math.h>
#include <errno.h>
#include <stdint.h>

#include <exp2_arch.h>

_Check_return_
double
__cdecl
exp2(
    _In_ double x)
{
    /* Prevent compilers from folding pow(2.0, x) back into exp2(x). */
    static const volatile double TWO = 2.0;
    static const volatile double LARGE = DBL_MAX;

    if (_finite(x))
    {
        if (x >= 1024.0)
        {
            errno = ERANGE;
            return LARGE * TWO;
        }
        if (x <= -1075.0)
        {
            crt_exp2_hard_underflow();
            return 0.0;
        }
        if (x >= -1074.0 && x == (double)(int)x)
        {
            /* Integral exponents produce exact powers of two: construct the
               result bit-wise instead of rounding through pow. */
            union { double d; uint64_t i; } u;
            int ix = (int)x;

            if (ix >= -1022)
                u.i = (uint64_t)(ix + 1023) << 52;
            else
                u.i = 1ULL << (ix + 1074);
            if (ix < -1022)
                crt_exp2_exact_subnormal_result();
            return u.d;
        }
        if (x < -1022.0)
            return crt_exp2_subnormal_result(x, TWO);
    }

    {
        double Result;

        if (crt_exp2_tiny_input(x, &Result))
            return Result;
    }
    return pow(TWO, x);
}
