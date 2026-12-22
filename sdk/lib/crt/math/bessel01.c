/*
 * PROJECT:     LiberNT C runtime
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bessel functions of order zero and one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <errno.h>
#include <float.h>
#include <math.h>
#include "ieee754/ieee754.h"

#define HUGE_ARGUMENT   4503599627370496.0
#define PI              3.14159265358979323846
#define PI_OVER_4       0.78539816339744830962
#define THREE_PI_OVER_4 2.35619449019234492885

/* msvcrt.dll reports EDOM for a NaN argument and returns a NaN for _y1(0). */
#ifdef MSVCRT_BESSEL_ERRORS
#define NAN_ERRNO       EDOM
#define Y1_POLE(zero)   ((zero) / (zero))
#else
#define NAN_ERRNO       0
#define Y1_POLE(zero)   (-HUGE_VAL)
#endif

static double Indefinite(void)
{
    const union { unsigned long long Bits; double Value; } Nan = { 0xFFF8000000000000ULL };

    return Nan.Value;
}

static double PropagateNan(double x)
{
    if (NAN_ERRNO)
        errno = NAN_ERRNO;
    return x + x;
}

static double DomainError(void)
{
    errno = EDOM;
    return Indefinite();
}

static double PoleError(double Result)
{
    errno = ERANGE;
    return Result;
}

#ifdef BESSEL_MAX_ZERO
double __cdecl BESSEL_MAX_ZERO(double Result, int SecondKind);
#else
#define BESSEL_MAX_ZERO(Result, SecondKind) (Result)
#endif

enum BesselKind { FirstKind, SecondKind };

static double Asymptotic(double x, double Offset, enum BesselKind Kind)
{
    double Scale = sqrt(2.0 / (PI * x));
    double Phase = x - Offset;
    double Result = Scale * (Kind == FirstKind ? cos(Phase) : sin(Phase));

    if (x == DBL_MAX && Result == 0.0)
        return BESSEL_MAX_ZERO(Result, Kind == SecondKind);
    return Result;
}

double __cdecl _j0(double x)
{
    const double Magnitude = fabs(x);

    if (_isnan(x))
        return PropagateNan(x);
    if (!_finite(x))
        return DomainError();
    if (Magnitude >= HUGE_ARGUMENT)
        return Asymptotic(Magnitude, PI_OVER_4, FirstKind);
    return __ieee754_j0(x);
}

double __cdecl _j1(double x)
{
    const double Magnitude = fabs(x);
    double Result;

    if (_isnan(x))
        return PropagateNan(x);
    if (!_finite(x))
        return DomainError();
    if (Magnitude < HUGE_ARGUMENT)
        return __ieee754_j1(x);
    Result = Asymptotic(Magnitude, THREE_PI_OVER_4, FirstKind);
    return x < 0.0 ? -Result : Result;
}

double __cdecl _y0(double x)
{
    if (_isnan(x))
        return PropagateNan(x);
    if (x == 0.0)
        return PoleError(-HUGE_VAL);
    if (x < 0.0 || !_finite(x))
        return DomainError();
    if (x >= HUGE_ARGUMENT)
        return Asymptotic(x, PI_OVER_4, SecondKind);
    return __ieee754_y0(x);
}

double __cdecl _y1(double x)
{
    if (_isnan(x))
        return PropagateNan(x);
    if (x == 0.0)
        return PoleError(Y1_POLE(x));
    if (x < 0.0 || !_finite(x))
        return DomainError();
    if (x >= HUGE_ARGUMENT)
        return Asymptotic(x, THREE_PI_OVER_4, SecondKind);
    return __ieee754_y1(x);
}
