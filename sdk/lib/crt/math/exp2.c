
#include <float.h>
#include <math.h>
#include <errno.h>
#include <fenv.h>

#ifdef UCRT_X87_MATH
/* Raise floating-point exception flags by arithmetic: the CRT math library
   does not link the header-inline exception raiser. The volatile operands
   force the computation at runtime. */
static void raise_fp_flags(int flags)
{
    static volatile double zero = 0.0, one = 1.0, three = 3.0;
    static volatile double tiny = 2.2250738585072014e-308;
    static volatile double denormal = 4.9406564584124654e-324;
    static volatile double big = 1.7976931348623157e308;
    volatile double sink;
    if (flags & FE_DIVBYZERO) { sink = one / zero; (void)sink; }
    if (flags & FE_INVALID) { sink = zero / zero; (void)sink; }
    if (flags & FE_DENORMAL) { sink = denormal * one; (void)sink; }
    if (flags & FE_OVERFLOW) { sink = big * big; (void)sink; }
    if (flags & FE_UNDERFLOW) { sink = tiny * tiny; (void)sink; }
    if (flags & FE_INEXACT) { sink = one / three; (void)sink; }
}
#endif

#include <stdint.h>

_Check_return_
double
__cdecl
exp2(
    _In_ double x)
{
    /* Prevent compilers from folding pow(2.0, x) back into exp2(x). */
    static const volatile double TWO = 2.0;
    static const volatile double LARGE = DBL_MAX;
#ifndef UCRT_X87_MATH
    static const volatile double TINY = 1e-300;
#endif

    if (_finite(x))
    {
        if (x >= 1024.0)
        {
            errno = ERANGE;
            return LARGE * TWO;
        }
        if (x <= -1075.0)
        {
#ifdef UCRT_X87_MATH
            /* The 32-bit Windows ucrtbase computes exp2 through the x87
               f2xm1/fscale sequence, whose hard underflow to zero reports
               ERANGE and raises underflow and inexact; the amd64 ucrtbase
               returns zero without reporting anything. */
            errno = ERANGE;
            raise_fp_flags(FE_UNDERFLOW | FE_INEXACT);
#endif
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
#ifdef UCRT_X87_MATH
            if (ix < -1022)
            {
                /* Windows x87 raises the denormal exception when the exact
                   subnormal result returns through st(0); underflow and
                   inexact stay clear because the extended-precision result
                   is exact. */
                raise_fp_flags(FE_DENORMAL);
            }
#endif
            return u.d;
        }
        if (x < -1022.0)
        {
#ifdef UCRT_X87_MATH
            /* Non-integral exponents in the subnormal-result range: the x87
               result is exact in extended precision, so underflow never
               raises; inexact comes from the computation and denormal from
               the subnormal return through st(0). Save the x87 environment
               around the computation to discard its status-flag pollution
               and reproduce the x87 flag pattern. fnstenv/fldenv are x87
               instructions, so this path runs on the Pentium Pro target. */
            unsigned short Env[14];
            double Result;
#if defined(__GNUC__)
            __asm__ __volatile__ ("fnstenv %0" : "=m" (Env));
#else
            __asm fnstenv [Env];
#endif
            Result = pow(TWO, x);
#if defined(__GNUC__)
            __asm__ __volatile__ ("fldenv %0" : : "m" (Env));
#else
            __asm fldenv [Env];
#endif
            raise_fp_flags(FE_DENORMAL | FE_INEXACT);
            return Result;
#else
            /* The underflow is rounded to double here: in x87 extended range TINY * TINY does not underflow */
            volatile double Underflow = TINY * TINY;

            return pow(TWO, x) + Underflow;
#endif
        }
    }
#ifdef UCRT_X87_MATH
    /* The 32-bit Windows ucrtbase raises underflow for tiny inputs: the
       x87 evaluation rounds the x*ln2 term through double precision,
       producing a subnormal inexact intermediate whenever |x| is below
       DBL_MIN/ln2 = 3.2101e-308. Measured on Windows 11 (x290): fp=3 for
       both signs through +-3.21e-308, fp=1 from 3.22e-308 upward; the
       amd64 ucrtbase never raises underflow here. Inexact is already
       raised by the pow evaluation below, and loading the subnormal
       intermediate raises denormal as well: measured on Windows 11
       WoW64 (x299/x300) the flags are denormal+underflow+inexact at
       +-3.21e-308; subnormal inputs raise denormal through the pow
       evaluation itself. */
    /* NaN must never reach the comparisons: on the x87 they raise the
       invalid status bit for quiet NaNs, while Windows leaves it clear
       for exp2(qnan). _finite is bit inspection and short-circuits them. */
    if (_finite(x) && x != 0.0 && x < 3.2101030212800104e-308 && x > -3.2101030212800104e-308)
        raise_fp_flags(FE_UNDERFLOW | FE_DENORMAL);
#endif
    return pow(TWO, x);
}
