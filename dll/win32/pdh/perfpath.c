/*
 * PROJECT:     LiberNT Performance Data Helper
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Build the paths of counters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <windef.h>
#include <winbase.h>
#include <winperf.h>
#include <pdh.h>
#include <pdhmsg.h>

typedef struct _PERF_PATH_WRITER
{
    PWSTR Buffer;
    DWORD Capacity;
    DWORD Length;
} PERF_PATH_WRITER;

static VOID
PerfAppend(PERF_PATH_WRITER *Writer, PCWSTR Text)
{
    for (; *Text != UNICODE_NULL; Text++)
    {
        if (Writer->Length < Writer->Capacity)
            Writer->Buffer[Writer->Length] = *Text;
        Writer->Length++;
    }
}

static VOID
PerfAppendInstance(PERF_PATH_WRITER *Writer, const PDH_COUNTER_PATH_ELEMENTS_W *Elements)
{
    const BOOL All = !wcscmp(Elements->szInstanceName, L"*");
    const BOOL HasIndex = Elements->dwInstanceIndex != 0 && Elements->dwInstanceIndex != (DWORD)PERF_NO_UNIQUE_ID;
    WCHAR Index[16];

    PerfAppend(Writer, L"(");
    if (Elements->szParentInstance != NULL && !All)
    {
        PerfAppend(Writer, Elements->szParentInstance);
        PerfAppend(Writer, L"/");
    }
    PerfAppend(Writer, Elements->szInstanceName);
    if (HasIndex && !All)
    {
        swprintf(Index, ARRAYSIZE(Index), L"#%d", (INT)Elements->dwInstanceIndex);
        PerfAppend(Writer, Index);
    }
    PerfAppend(Writer, L")");
}

static BOOL
PerfIsEmpty(PCWSTR Text)
{
    return Text != NULL && *Text == UNICODE_NULL;
}

PDH_STATUS
WINAPI
PdhMakeCounterPathW(
    _In_ PDH_COUNTER_PATH_ELEMENTS_W *Elements,
    _Out_writes_opt_(*Size) LPWSTR Buffer,
    _Inout_ LPDWORD Size,
    _In_ DWORD Flags)
{
    PERF_PATH_WRITER Writer = { Buffer, 0, 0 };

    if (Elements == NULL || Size == NULL)
        return PDH_INVALID_ARGUMENT;
    if (Buffer != NULL && *Size != 0)
    {
        *Buffer = UNICODE_NULL;
        Writer.Capacity = *Size - 1;
    }
    if (Elements->szObjectName == NULL || Elements->szCounterName == NULL || PerfIsEmpty(Elements->szObjectName) ||
        PerfIsEmpty(Elements->szCounterName) || PerfIsEmpty(Elements->szMachineName) ||
        PerfIsEmpty(Elements->szInstanceName) || PerfIsEmpty(Elements->szParentInstance))
    {
        return PDH_INVALID_ARGUMENT;
    }
    /* TODO: paths in the WMI form */
    if (Elements->szMachineName != NULL)
    {
        if (wcsncmp(Elements->szMachineName, L"\\\\", 2))
            PerfAppend(&Writer, L"\\\\");
        PerfAppend(&Writer, Elements->szMachineName);
    }
    PerfAppend(&Writer, L"\\");
    PerfAppend(&Writer, Elements->szObjectName);
    if (Elements->szInstanceName != NULL)
        PerfAppendInstance(&Writer, Elements);
    PerfAppend(&Writer, L"\\");
    PerfAppend(&Writer, Elements->szCounterName);
    if (Buffer == NULL || Writer.Length >= *Size)
    {
        if (Buffer != NULL && *Size != 0)
            *Buffer = UNICODE_NULL;
        *Size = Writer.Length + 1;
        return PDH_MORE_DATA;
    }
    Buffer[Writer.Length] = UNICODE_NULL;
    *Size = Writer.Length + 1;
    assert(*Size == (DWORD)lstrlenW(Buffer) + 1);
    return ERROR_SUCCESS;
}
