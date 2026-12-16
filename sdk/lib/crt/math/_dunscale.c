/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Implementation of _dunscale and _fdunscale.
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <math.h>

short __cdecl _dunscale(short *Pex, double *Px)
{
    int Exponent;

    *Pex = 0;
    if (isnan(*Px))
        return _NANCODE;
    if (isinf(*Px))
        return _INFCODE;
    if (*Px == 0.0)
        return 0;

    *Px = frexp(*Px, &Exponent);
    *Pex = (short)Exponent;
    return _FINITE;
}

short __cdecl _fdunscale(short *Pex, float *Px)
{
    int Exponent;

    *Pex = 0;
    if (isnan(*Px))
        return _NANCODE;
    if (isinf(*Px))
        return _INFCODE;
    if (*Px == 0.0f)
        return 0;

    *Px = frexpf(*Px, &Exponent);
    *Pex = (short)Exponent;
    return _FINITE;
}
