/*
 * PROJECT:     LiberNT Performance Data Helper
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Access to the performance data the system publishes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _PERF_SAMPLE
{
    PWSTR Name;
    DWORD Index;
    DWORD Status;
    DWORD MultiCount;
    LONGLONG First;
    LONGLONG Second;
} PERF_SAMPLE, *PPERF_SAMPLE;

typedef struct _PERF_SAMPLE_LIST
{
    DWORD Count;
    PPERF_SAMPLE Items;
} PERF_SAMPLE_LIST, *PPERF_SAMPLE_LIST;

typedef struct _PERF_INSTANCE_FILTER
{
    PCWSTR Name;
    SIZE_T NameLength;
    PCWSTR Parent;
    SIZE_T ParentLength;
    DWORD Index;
} PERF_INSTANCE_FILTER, *PPERF_INSTANCE_FILTER;

PCWSTR
PerfGetText(
    _In_ DWORD Index);

DWORD
PerfFindText(
    _In_reads_(Length) PCWSTR Text,
    _In_ SIZE_T Length,
    _In_ DWORD Previous);

PDH_STATUS
PerfQueryData(
    _In_ PCWSTR Objects,
    _Out_ PERF_DATA_BLOCK **Data);

VOID
PerfFreeData(
    _In_opt_ PERF_DATA_BLOCK *Data);

const PERF_OBJECT_TYPE *
PerfNextObject(
    _In_ const PERF_DATA_BLOCK *Data,
    _In_opt_ const PERF_OBJECT_TYPE *Previous);

const PERF_OBJECT_TYPE *
PerfFindObject(
    _In_ const PERF_DATA_BLOCK *Data,
    _In_ DWORD NameIndex);

PDH_STATUS
PerfOpenObject(
    _In_reads_(Length) PCWSTR Name,
    _In_ SIZE_T Length,
    _Out_ PERF_DATA_BLOCK **Data,
    _Out_ const PERF_OBJECT_TYPE **Object);

const PERF_COUNTER_DEFINITION *
PerfNextCounter(
    _In_ const PERF_OBJECT_TYPE *Object,
    _In_opt_ const PERF_COUNTER_DEFINITION *Previous);

const PERF_COUNTER_DEFINITION *
PerfFindCounter(
    _In_ const PERF_OBJECT_TYPE *Object,
    _In_reads_(Length) PCWSTR Name,
    _In_ SIZE_T Length);

const PERF_COUNTER_DEFINITION *
PerfFindCounterByIndex(
    _In_ const PERF_OBJECT_TYPE *Object,
    _In_ DWORD NameIndex);

BOOL
PerfIsBaseCounter(
    _In_ DWORD Type);

BOOL
PerfHasInstances(
    _In_ const PERF_OBJECT_TYPE *Object);

LONGLONG
PerfGetFrequency(
    _In_ const PERF_DATA_BLOCK *Data,
    _In_ const PERF_OBJECT_TYPE *Object,
    _In_ DWORD Type);

BOOL
PerfMatchWildcard(
    _In_reads_(PatternLength) PCWSTR Pattern,
    _In_ SIZE_T PatternLength,
    _In_ PCWSTR Text);

BOOL
PerfHasWildcard(
    _In_reads_opt_(Length) PCWSTR Text,
    _In_ SIZE_T Length);

PDH_STATUS
PerfReadSamples(
    _In_ const PERF_DATA_BLOCK *Data,
    _In_ const PERF_OBJECT_TYPE *Object,
    _In_opt_ const PERF_COUNTER_DEFINITION *Counter,
    _In_opt_ const PERF_INSTANCE_FILTER *Filter,
    _Out_ PPERF_SAMPLE_LIST Samples);

VOID
PerfFreeSamples(
    _Inout_ PPERF_SAMPLE_LIST Samples);

const PERF_SAMPLE *
PerfFindSample(
    _In_ const PERF_SAMPLE_LIST *Samples,
    _In_ const PERF_SAMPLE *Wanted,
    _In_ DWORD Hint);
