/*
 * PROJECT:     LiberNT msvcrt.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     _hypot of the 32-bit msvcrt.dll
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <errno.h>
#include <float.h>
#include <math.h>
#include <string.h>

double __cdecl __acrt_report_math_error(int type, const char *name, double arg1, double arg2, double retval, int error);
double __cdecl msvcrt_x87_hypot(double x, double y);

static int
IsFinite(double x)
{
    unsigned __int64 Bits;

    memcpy(&Bits, &x, sizeof(Bits));
    return ((Bits >> 52) & 0x7ff) != 0x7ff;
}

double __cdecl _hypot(double x, double y)
{
    double Result = msvcrt_x87_hypot(x, y);

    if (IsFinite(x) && IsFinite(y) && !IsFinite(Result))
    {
        /* FIXME: msvcrt.dll gives 1.0 as both operands of the matherr record, not the caller's */
        return __acrt_report_math_error(_OVERFLOW, "_hypot", x, y, Result, ERANGE);
    }

    return Result;
}
