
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
#ifdef UCRT_X87_MATH
            /* Windows x87 hard underflow to zero reports ERANGE and raises
               underflow and inexact; amd64 returns zero silently. */
            errno = ERANGE;
            raise_fp_flags(FE_UNDERFLOW | FE_INEXACT);
#endif
            return 0.0f;
        }
        if (IsIntegral(x))
        {
            union { float f; uint32_t i; } u;
            int n = (int)x;

            u.i = n >= -126 ? (uint32_t)(n + 127) << 23 : 1U << (n + 149);
#ifdef UCRT_X87_MATH
            if (n < -126)
            {
                /* The exact subnormal result returning through st(0) raises
                   the x87 denormal exception. */
                raise_fp_flags(FE_DENORMAL);
            }
#endif
            return u.f;
        }
#ifdef UCRT_X87_MATH
        if (x < -126.0f)
        {
            /* Non-integral exponents in the subnormal-result range: exact in
               extended precision, so no underflow; inexact from the
               computation, denormal from the subnormal st(0) return. Save the
               x87 environment around the computation to discard its
               status-flag pollution; fnstenv/fldenv are x87 instructions, so
               this path runs on the Pentium Pro target. */
            unsigned short Env[14];
            float Result;
#if defined(__GNUC__)
            __asm__ __volatile__ ("fnstenv %0" : "=m" (Env));
#else
            __asm fnstenv [Env];
#endif
            Result = powf(TWO, x);
#if defined(__GNUC__)
            __asm__ __volatile__ ("fldenv %0" : : "m" (Env));
#else
            __asm fldenv [Env];
#endif
            raise_fp_flags(FE_DENORMAL | FE_INEXACT);
            return Result;
        }
#endif
    }

    return powf(TWO, x);
}
