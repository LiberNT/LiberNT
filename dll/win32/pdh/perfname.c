/*
 * PROJECT:     LiberNT Performance Data Helper
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Look up the names and indexes of counters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdarg.h>
#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <winperf.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <wine/list.h>
#include "pdh_private.h"

static PDH_STATUS
PerfCheckMachine(PCWSTR Machine)
{
    if (Machine == NULL)
        return ERROR_SUCCESS;
    if (*Machine == UNICODE_NULL)
        return PDH_INVALID_ARGUMENT;
    if (Machine[0] == L'\\' && Machine[1] == L'\\')
        Machine += 2;
    if (!is_local_machine(Machine, lstrlenW(Machine)))
        return PDH_CSTATUS_NO_MACHINE;
    return ERROR_SUCCESS;
}

static PWSTR
PerfWidenText(PCSTR Text)
{
    const int Length = MultiByteToWideChar(CP_ACP, 0, Text, -1, NULL, 0);
    PWSTR Wide = malloc(Length * sizeof(*Wide));

    if (Wide != NULL)
        MultiByteToWideChar(CP_ACP, 0, Text, -1, Wide, Length);
    return Wide;
}

PDH_STATUS
WINAPI
PdhLookupPerfIndexByNameW(
    _In_opt_ LPCWSTR Machine,
    _In_ LPCWSTR Name,
    _Out_ LPDWORD Index)
{
    PDH_STATUS Status;

    if (Name == NULL || *Name == UNICODE_NULL || Index == NULL)
        return PDH_INVALID_ARGUMENT;
    *Index = 0;
    Status = PerfCheckMachine(Machine);
    if (Status != ERROR_SUCCESS)
        return Status;
    *Index = PerfFindText(Name, lstrlenW(Name), 0);
    return *Index != 0 ? ERROR_SUCCESS : PDH_STRING_NOT_FOUND;
}

PDH_STATUS
WINAPI
PdhLookupPerfIndexByNameA(
    _In_opt_ LPCSTR Machine,
    _In_ LPCSTR Name,
    _Out_ LPDWORD Index)
{
    PWSTR WideMachine, WideName;
    PDH_STATUS Status;

    if (Name == NULL)
        return PDH_INVALID_ARGUMENT;
    WideMachine = Machine != NULL ? PerfWidenText(Machine) : NULL;
    WideName = PerfWidenText(Name);
    if (WideName == NULL || (Machine != NULL && WideMachine == NULL))
        Status = PDH_MEMORY_ALLOCATION_FAILURE;
    else
        Status = PdhLookupPerfIndexByNameW(WideMachine, WideName, Index);
    free(WideName);
    free(WideMachine);
    return Status;
}

PDH_STATUS
WINAPI
PdhLookupPerfNameByIndexW(
    _In_opt_ LPCWSTR Machine,
    _In_ DWORD Index,
    _Out_writes_opt_(*Size) LPWSTR Buffer,
    _Inout_ LPDWORD Size)
{
    PDH_STATUS Status;
    DWORD Required;
    PCWSTR Text;

    if (Size == NULL)
        return PDH_INVALID_ARGUMENT;
    Status = PerfCheckMachine(Machine);
    if (Status != ERROR_SUCCESS)
        return Status;
    Text = PerfGetText(Index);
    if (Text == NULL)
        return PDH_INVALID_ARGUMENT;
    Required = lstrlenW(Text) + 1;
    if (Buffer == NULL || *Size < Required)
    {
        if (Buffer != NULL && *Size != 0)
            *Buffer = UNICODE_NULL;
        *Size = Required;
        return PDH_MORE_DATA;
    }
    memcpy(Buffer, Text, Required * sizeof(*Buffer));
    assert(Buffer[Required - 1] == UNICODE_NULL);
    *Size = Required;
    return ERROR_SUCCESS;
}

static PDH_STATUS
PerfCopyNarrowText(PCWSTR Text, LPSTR Buffer, LPDWORD Size)
{
    const DWORD Required = WideCharToMultiByte(CP_ACP, 0, Text, -1, NULL, 0, NULL, NULL);
    const BOOL Fits = Buffer != NULL && *Size >= Required;

    assert(Required != 0);
    if (Fits)
        WideCharToMultiByte(CP_ACP, 0, Text, -1, Buffer, Required, NULL, NULL);
    else if (Buffer != NULL && *Size != 0)
        *Buffer = ANSI_NULL;
    *Size = Required;
    return Fits ? ERROR_SUCCESS : PDH_MORE_DATA;
}

PDH_STATUS
WINAPI
PdhLookupPerfNameByIndexA(
    _In_opt_ LPCSTR Machine,
    _In_ DWORD Index,
    _Out_writes_opt_(*Size) LPSTR Buffer,
    _Inout_ LPDWORD Size)
{
    PWSTR WideMachine = NULL;
    PDH_STATUS Status;
    PCWSTR Text;

    if (Size == NULL)
        return PDH_INVALID_ARGUMENT;
    if (Machine != NULL)
    {
        WideMachine = PerfWidenText(Machine);
        if (WideMachine == NULL)
            return PDH_MEMORY_ALLOCATION_FAILURE;
    }
    Status = PerfCheckMachine(WideMachine);
    free(WideMachine);
    if (Status != ERROR_SUCCESS)
        return Status;
    Text = PerfGetText(Index);
    if (Text == NULL)
        return PDH_INVALID_ARGUMENT;
    return PerfCopyNarrowText(Text, Buffer, Size);
}
