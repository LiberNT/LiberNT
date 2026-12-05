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

float __cdecl nearbyintf(float x)
{
    volatile float Result;
    fenv_t Environment;
    uint32_t Bits;

    /* The operand is read as bits: loading a subnormal outside the held environment would leave the denormal exception */
    memcpy(&Bits, &x, sizeof(Bits));
    if ((Bits & 0x7fffffffU) > 0x7f800000U)
        return x + x;
    feholdexcept(&Environment);
    Result = rintf(x);
    fesetenv(&Environment);
    return Result;
}
