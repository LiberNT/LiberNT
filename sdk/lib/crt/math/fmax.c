/*
 * LICENSE:         GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PROJECT:         LiberNT CRT library
 * PURPOSE:         Portable implementation of fmax
 * PROGRAMMER:      Ahmed ARIF
 */

#include "libm.h"

double fmax(double x, double y)
{
    if (isnan(x))
        return y;
    if (isnan(y))
        return x;
    if (x == y)
        return signbit(x) ? y : x;
    return (x > y) ? x : y;
}

float fmaxf(float x, float y)
{
    if (isnan(x))
        return y;
    if (isnan(y))
        return x;
    if (x == y)
        return signbit(x) ? y : x;
    return (x > y) ? x : y;
}
