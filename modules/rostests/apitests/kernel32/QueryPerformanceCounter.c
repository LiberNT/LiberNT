/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Win32 and RTL performance counter consistency
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

START_TEST(QueryPerformanceCounter)
{
    LARGE_INTEGER Frequency = {0}, Native = {0};
    LARGE_INTEGER Before = {0}, Sample = {0}, After = {0};
    ULONG Index;
    BOOL Result;

    ok(RtlQueryPerformanceFrequency(&Native), "Native frequency query failed\n");
    SetLastError(0x1234);
    Result = QueryPerformanceFrequency(&Frequency);
    ok_eq_ulong(GetLastError(), 0x1234);
    ok(Result && Frequency.QuadPart > 0, "Invalid counter frequency\n");
    ok_eq_longlong(Frequency.QuadPart, Native.QuadPart);

    for (Index = 0; Index < 32; ++Index)
    {
        ok(RtlQueryPerformanceCounter(&Before), "Native counter query failed\n");
        SetLastError(0x1234);
        Result = QueryPerformanceCounter(&Sample);
        ok_eq_ulong(GetLastError(), 0x1234);
        ok(Result, "Counter query failed\n");
        ok(RtlQueryPerformanceCounter(&After), "Native counter query failed\n");
        ok(Before.QuadPart <= Sample.QuadPart && Sample.QuadPart <= After.QuadPart,
           "Sample %lu outside the native counter interval\n", Index);
    }
}
