/*
 * PROJECT:     LiberNT Performance Provider Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Writes performance objects in the layout the registry returns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _PERF_COUNTER_LAYOUT
{
    DWORD Name;
    DWORD Help;
    LONG Scale;
    DWORD Detail;
    DWORD Type;
    DWORD Size;
    DWORD Offset;
} PERF_COUNTER_LAYOUT, *PPERF_COUNTER_LAYOUT;

typedef struct _PERF_OBJECT_LAYOUT
{
    DWORD Name;
    DWORD Help;
    DWORD Detail;
    LONG DefaultCounter;
    DWORD BlockSize;
    DWORD CounterCount;
    const PERF_COUNTER_LAYOUT *Counters;
} PERF_OBJECT_LAYOUT, *PPERF_OBJECT_LAYOUT;

typedef struct _PERF_WRITER
{
    PBYTE Start;
    PBYTE Next;
    PBYTE End;
    DWORD ObjectCount;
    BOOL Full;
    PERF_OBJECT_TYPE *Object;
    const PERF_OBJECT_LAYOUT *Layout;
} PERF_WRITER, *PPERF_WRITER;

BOOL
PerfIsObjectWanted(
    _In_opt_ PCWSTR Query,
    _In_ DWORD Name);

VOID
PerfInitializeWriter(
    _Out_ PPERF_WRITER Writer,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ DWORD Length);

VOID
PerfBeginObject(
    _Inout_ PPERF_WRITER Writer,
    _In_ const PERF_OBJECT_LAYOUT *Layout,
    _In_ LONGLONG Time,
    _In_ LONGLONG Frequency);

VOID
PerfWriteInstance(
    _Inout_ PPERF_WRITER Writer,
    _In_reads_(NameLength) PCWSTR Name,
    _In_ SIZE_T NameLength,
    _In_ DWORD ParentObject,
    _In_ DWORD ParentInstance,
    _In_ const ULONGLONG *Values);

VOID
PerfEndObject(
    _Inout_ PPERF_WRITER Writer);

DWORD
PerfFinishWriter(
    _In_ const PERF_WRITER *Writer,
    _Out_ PVOID *Data,
    _Out_ PDWORD TotalBytes,
    _Out_ PDWORD ObjectCount);
