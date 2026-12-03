
#include <math.h>
#include <stdint.h>

#ifdef _MSC_VER
#pragma function(expf)
#endif

_Check_return_
float
__cdecl
expf(
    _In_ float x)
{
    union { float f; uint32_t i; } u = { x };

    if ((u.i & 0x7fffffffU) > 0x7f800000U)
        return x + x;

    return (float)exp((double)x);
}
