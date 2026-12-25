/*
 * PROJECT:     LiberNT Performance Data Helper
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Counters and queries shared by the parts of pdh.dll
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "perfdata.h"

#define PDH_MAGIC_COUNTER 0x50444831

struct parsed_counter_path
{
    const WCHAR *machine;
    SIZE_T machine_len;
    const WCHAR *object;
    SIZE_T object_len;
    const WCHAR *instance;
    SIZE_T instance_len;
    const WCHAR *parent;
    SIZE_T parent_len;
    DWORD index;
    const WCHAR *counter;
    SIZE_T counter_len;
    WCHAR local[MAX_COMPUTERNAME_LENGTH + 3];
};

struct counter
{
    DWORD magic;
    struct list entry;
    WCHAR *path;
    struct parsed_counter_path parsed;
    DWORD object_index;
    DWORD counter_index;
    DWORD help_index;
    DWORD type;
    DWORD status;
    LONG scale;
    LONG defaultscale;
    DWORD_PTR user;
    DWORD_PTR queryuser;
    LONGLONG base;
    FILETIME stamp;
    BOOL every_counter;
    BOOL wildcard;
    BOOL collected;
    PERF_SAMPLE_LIST samples;
    PERF_SAMPLE_LIST previous;
};

PDH_STATUS
parse_counter_path(
    _In_ const WCHAR *path,
    _Out_ struct parsed_counter_path *parsed);

BOOL
is_local_machine(
    _In_ const WCHAR *name,
    _In_ DWORD len);

BOOL
counter_needs_previous(
    _In_ DWORD type);

PDH_STATUS
format_counter(
    _In_ struct counter *counter,
    _In_ DWORD format,
    _In_ const PDH_RAW_COUNTER *raw1,
    _In_opt_ const PDH_RAW_COUNTER *raw2,
    _Out_ PDH_FMT_COUNTERVALUE *value);

PDH_STATUS
PerfOpenCounter(
    _Inout_ struct counter *Counter,
    _In_ PCWSTR Path);

VOID
PerfCloseCounter(
    _Inout_ struct counter *Counter);

PDH_STATUS
PerfValidatePath(
    _In_opt_ PCWSTR Path);

PDH_STATUS
PerfSampleCounters(
    _In_ struct list *Counters);

PDH_STATUS
PerfGetRawValue(
    _In_ const struct counter *Counter,
    _Out_ PDH_RAW_COUNTER *Value);

PDH_STATUS
PerfGetFormattedValue(
    _Inout_ struct counter *Counter,
    _In_ DWORD Format,
    _Out_ PDH_FMT_COUNTERVALUE *Value);

PDH_STATUS
PerfGetValueArray(
    _Inout_ struct counter *Counter,
    _In_ BOOL Raw,
    _In_ DWORD Format,
    _In_ BOOL Ansi,
    _Inout_ PDWORD Size,
    _Out_ PDWORD Count,
    _Out_opt_ PVOID Buffer);

PDH_STATUS
PerfGetCounterInfo(
    _In_ const struct counter *Counter,
    _In_ BOOL Text,
    _In_ BOOL Ansi,
    _Inout_ PDWORD Size,
    _Out_opt_ PDH_COUNTER_INFO_W *Info);

PDH_STATUS
PerfListObjects(
    _In_ DWORD Detail,
    _Out_writes_opt_(*Size) PWSTR Buffer,
    _Inout_ PDWORD Size);

PDH_STATUS
PerfListObjectItems(
    _In_ PCWSTR ObjectName,
    _In_ DWORD Detail,
    _Out_writes_opt_(*CountersSize) PWSTR Counters,
    _Inout_ PDWORD CountersSize,
    _Out_writes_opt_(*InstancesSize) PWSTR Instances,
    _Inout_ PDWORD InstancesSize);

PDH_STATUS
PerfExpandPath(
    _In_ PCWSTR Path,
    _In_ DWORD Flags,
    _Out_ PWSTR *Expanded,
    _Out_ PSIZE_T Length);

PDH_STATUS
PerfGetDefaultCounter(
    _In_ PCWSTR ObjectName,
    _Out_ PCWSTR *Name);
