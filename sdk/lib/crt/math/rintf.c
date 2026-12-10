#include "libm.h"
#include <string.h>
#include <fenv.h>

static const float toint = 1/FLT_EPSILON;

float __cdecl rintf(float x)
{
    uint32_t bits;

    /* A subnormal is never loaded as an operand, which would raise the denormal exception */
    memcpy(&bits, &x, sizeof(bits));
    if ((bits & 0x7f800000U) == 0 && (bits << 1) != 0)
    {
        int round = fegetround();

        fp_force_evalf(fp_barrierf(1.0f) + 0x1p-30f);
        if ((bits >> 31) == 0)
            return round == FE_UPWARD ? 1.0f : 0.0f;
        return round == FE_DOWNWARD ? -1.0f : -0.0f;
    }

    union {float f; uint32_t i;} u = {x};
    int e = u.i>>23 & 0xff;
    int s = u.i>>31;
    float y;

    if (e == 0xff && (u.i << 9))
        return x + x;
    if (e >= 0x7f+23)
        return x;
    if (s)
        y = fp_barrierf(x - toint) + toint;
    else
        y = fp_barrierf(x + toint) - toint;
    if (y == 0)
        return s ? -0.0f : 0.0f;
    return y;
}
