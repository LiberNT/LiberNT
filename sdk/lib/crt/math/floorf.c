
#include <math.h>

#ifdef _MSC_VER
#pragma function(floorf)
#endif

_Check_return_
float
__cdecl
floorf(
    _In_ float x)
{
    unsigned int u32 = *(unsigned int*)&x;
    float y;

    if ((u32 & ~(1U << 31)) > 0x7F800000u)
    {
        u32 |= 0x00400000u;
        return *(float*)&u32;
    }

    /* From 2^23 on, a float has no fraction bits */
    if ((u32 & ~(1U << 31)) >= 0x4B000000u)
        return x;

    y = (float)(int)x;
    if ((u32 & (1U << 31)) == 0)
        return y;
    return (x == y) ? x : y - 1.0f;
}
