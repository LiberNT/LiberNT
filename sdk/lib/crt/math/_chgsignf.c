
#include <math.h>
#include <stdint.h>

_Check_return_
float
_chgsignf(_In_ float x)
{
    union { float f; uint32_t ui32; } u = { x };
    u.ui32 ^= 0x80000000u;
    return u.f;
}

