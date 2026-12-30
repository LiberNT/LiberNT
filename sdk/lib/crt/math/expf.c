
#include <math.h>
#include <stdint.h>
#include <string.h>

#ifdef _MSC_VER
#pragma function(expf)
#endif

_Check_return_
float
__cdecl
expf(
    _In_ float x)
{
    union { float f; uint32_t i; } u;

    memcpy(&u.i, &x, sizeof(u.i));

    if ((u.i & 0x7fffffffU) > 0x7f800000U)
    {
        u.i |= 0x00400000U;
        return u.f;
    }

    return (float)exp((double)x);
}
