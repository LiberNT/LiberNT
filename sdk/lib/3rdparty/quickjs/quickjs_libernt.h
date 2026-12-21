/*
 * PROJECT:     LiberNT QuickJS build
 * LICENSE:     MIT (https://spdx.org/licenses/MIT.html)
 * PURPOSE:     Headers QuickJS expects before its own on Windows
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <windows.h>
#include <malloc.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>

/* msvcrt's vsnprintf and snprintf are the legacy _vsnprintf and _snprintf: -1 instead of the C99 length, and no terminator when truncated. */
static int libernt_vsnprintf(char *Buffer, size_t Size, const char *Format, va_list Arguments)
{
    int Need = _vscprintf(Format, Arguments);
    int Done;

    if (Need < 0 || !Buffer || Size == 0)
        return Need;
    Done = _vsnprintf(Buffer, Size - 1, Format, Arguments);
    if (Done < 0 || Done >= (int)Size)
        Done = (int)Size - 1;
    Buffer[Done] = '\0';
    return Need;
}

static int libernt_snprintf(char *Buffer, size_t Size, const char *Format, ...)
{
    va_list Arguments;
    int Length;

    va_start(Arguments, Format);
    Length = libernt_vsnprintf(Buffer, Size, Format, Arguments);
    va_end(Arguments);
    return Length;
}

#define vsnprintf libernt_vsnprintf
#define snprintf libernt_snprintf

#ifndef alloca
#define alloca __builtin_alloca
#endif
#ifndef signbit
#define signbit(x) __builtin_signbit(x)
#endif

double __cdecl cbrt(double);
double __cdecl log1p(double);
double __cdecl expm1(double);
double __cdecl asinh(double);
double __cdecl acosh(double);
double __cdecl atanh(double);
double __cdecl copysign(double, double);
double __cdecl scalbn(double, int);
