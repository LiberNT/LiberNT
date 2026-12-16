/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Implementation of _dsin and _fdsin.
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

static double PositiveQNaN(void)
{
    const uint64_t Bits = 0x7ff8000000000000ULL;
    double Value;
    memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

static float PositiveQNaNF(void)
{
    const uint32_t Bits = 0x7fc00000U;
    float Value;
    memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

double __cdecl _dsin(double X, unsigned int Qoff)
{
    if (isnan(X))
        return X;
    if (isinf(X))
    {
        errno = EDOM;
        return PositiveQNaN();
    }

    switch (Qoff & 3)
    {
        case 0:
            return sin(X);
        case 1:
            return cos(X);
        case 2:
            return -sin(X);
        default:
            return -cos(X);
    }
}

float __cdecl _fdsin(float X, unsigned int Qoff)
{
    if (isnan(X))
        return X;
    if (isinf(X))
    {
        errno = EDOM;
        return PositiveQNaNF();
    }

    switch (Qoff & 3)
    {
        case 0:
            return (float)sin((double)X);
        case 1:
            return (float)cos((double)X);
        case 2:
            return (float)-sin((double)X);
        default:
            return (float)-cos((double)X);
    }
}
