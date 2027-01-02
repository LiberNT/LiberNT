/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Win32 access to the native performance clock
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

BOOL
WINAPI
QueryPerformanceCounter(_Out_ LARGE_INTEGER *Counter)
{
    return RtlQueryPerformanceCounter(Counter);
}

BOOL
WINAPI
QueryPerformanceFrequency(_Out_ LARGE_INTEGER *Frequency)
{
    return RtlQueryPerformanceFrequency(Frequency) && Frequency->QuadPart != 0;
}
