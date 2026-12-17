/*
 * PROJECT:     ReactOS CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Implementation of _dexp and _fdexp.
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <errno.h>
#include <math.h>
double __cdecl scalbn(double X, int N);
float __cdecl scalbnf(float X, int N);

static short ClassifyResult(double X)
{
    if (isnan(X))
        return _NANCODE;
    if (isinf(X))
        return _INFCODE;
    if (X == 0.0)
        return 0;
    return _FINITE;
}

static short ClassifyResultF(float X)
{
    if (isnan(X))
        return _NANCODE;
    if (isinf(X))
        return _INFCODE;
    if (X == 0.0f)
        return 0;
    return _FINITE;
}

short __cdecl _dexp(double *Px, double Y, long Eoff)
{
    const double X = *Px;
    double Result;

    if (isnan(X))
    {
        *Px = X;
        return _NANCODE;
    }
    if (isnan(Y))
    {
        *Px = Y;
        return _NANCODE;
    }

    Result = scalbn(exp(X), (int)Eoff) * Y;
    *Px = Result;

    if (isinf(Result) && !isinf(X) && !isinf(Y))
        errno = ERANGE;
    else if (Result == 0.0 && !isinf(X) && !isinf(Y) && Y != 0.0)
        errno = ERANGE;
    return ClassifyResult(Result);
}

short __cdecl _fdexp(float *Px, float Y, long Eoff)
{
    const float X = *Px;
    float Result;

    if (isnan(X))
    {
        *Px = X;
        return _NANCODE;
    }
    if (isnan(Y))
    {
        *Px = Y;
        return _NANCODE;
    }

    Result = scalbnf((float)exp((double)X), (int)Eoff) * Y;
    *Px = Result;

    if (isinf(Result) && !isinf(X) && !isinf(Y))
        errno = ERANGE;
    else if (Result == 0.0f && !isinf(X) && !isinf(Y) && Y != 0.0f)
        errno = ERANGE;
    return ClassifyResultF(Result);
}
