/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Round to an integral value without raising the inexact exception
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#include <math.h>
#include <fenv.h>
#include <stdint.h>
#include <string.h>

double __cdecl nearbyint(double x)
{
    volatile double Result;
    fenv_t Environment;
    uint64_t Bits;

    /* The operand is read as bits: loading a subnormal outside the held environment would leave the denormal exception */
    memcpy(&Bits, &x, sizeof(Bits));
    if ((Bits & 0x7fffffffffffffffULL) > 0x7ff0000000000000ULL)
        return x + x;
    feholdexcept(&Environment);
    Result = rint(x);
    fesetenv(&Environment);
    return Result;
}
