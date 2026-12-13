/*
 * PROJECT:     ReactOS CRT library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Portable implementation of fabs
 * COPYRIGHT:   Copyright 2021 Timo Kreuzer <timo.kreuzer@reactos.org>
 */

#include <math.h>

#ifdef _MSC_VER
#pragma function(fabs)
#endif

_Check_return_
double
__cdecl
fabs(
    _In_ double x)
{
    /* Load the value as uint64 */
    unsigned long long u64 = *(unsigned long long*)&x;

    /* Clear the sign bit */
    u64 &= ~(1ULL << 63);

    /* Convert back to double */
    return *(double*)&u64;
}
