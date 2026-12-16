/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Implementation of _dpoly and _fdpoly.
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <math.h>

double __cdecl _dpoly(double X, const double *Tab, int N)
{
    double Result = Tab[0];
    int Index;

    for (Index = 1; Index <= N; Index++)
        Result = Result * X + Tab[Index];
    return Result;
}

float __cdecl _fdpoly(float X, const float *Tab, int N)
{
    float Result = Tab[0];
    int Index;

    for (Index = 1; Index <= N; Index++)
        Result = Result * X + Tab[Index];
    return Result;
}
