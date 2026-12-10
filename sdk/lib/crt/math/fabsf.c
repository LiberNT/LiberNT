/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Portable implementation of fabsf
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <math.h>

_Check_return_
float
__cdecl
fabsf(
    _In_ float x)
{
    union
    {
        float f;
        unsigned int u32;
    } value;

    value.f = x;
    value.u32 &= ~(1u << 31);
    return value.f;
}
