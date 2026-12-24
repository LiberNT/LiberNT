/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Why the last query of a thread failed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include "eventdoc.h"

#define NDEBUG
#include <libernt/debug.h>

static DWORD StatusSlot = TLS_OUT_OF_INDEXES;
static DWORD PositionSlot = TLS_OUT_OF_INDEXES;

BOOL
WINAPI
DllMain(
    _In_ HINSTANCE Instance,
    _In_ DWORD Reason,
    _In_opt_ LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(Instance);
        StatusSlot = TlsAlloc();
        PositionSlot = TlsAlloc();
    }
    if ((Reason == DLL_PROCESS_DETACH && Reserved == NULL) ||
        (Reason == DLL_PROCESS_ATTACH && (StatusSlot == TLS_OUT_OF_INDEXES || PositionSlot == TLS_OUT_OF_INDEXES)))
    {
        if (StatusSlot != TLS_OUT_OF_INDEXES)
            TlsFree(StatusSlot);
        if (PositionSlot != TLS_OUT_OF_INDEXES)
            TlsFree(PositionSlot);
        return Reason == DLL_PROCESS_DETACH;
    }
    return TRUE;
}

VOID
SetQueryStatus(
    _In_ DWORD Status,
    _In_ LONG Position)
{
    ASSERT(StatusSlot != TLS_OUT_OF_INDEXES);
    ASSERT(Status == ERROR_EVT_FILTER_PARSEERR || Position == 0);

    TlsSetValue(StatusSlot, UlongToPtr(Status));
    TlsSetValue(PositionSlot, LongToPtr(Position));
}

DWORD
GetQueryStatus(VOID)
{
    ASSERT(StatusSlot != TLS_OUT_OF_INDEXES);
    return PtrToUlong(TlsGetValue(StatusSlot));
}

DWORD
WINAPI
EvtGetExtendedStatus(
    _In_ DWORD BufferSize,
    _Out_writes_to_(BufferSize, *BufferUsed) LPWSTR Buffer,
    _Out_ PDWORD BufferUsed)
{
    const DWORD LastError = GetLastError();
    const DWORD Flags = FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_ARGUMENT_ARRAY;
    DWORD Status, Length, Error = ERROR_SUCCESS;
    DWORD_PTR Position;
    PWSTR Text = NULL;

    if (Buffer == NULL || BufferUsed == NULL)
        return ERROR_INVALID_PARAMETER;
    Status = GetQueryStatus();
    Position = PtrToUlong(TlsGetValue(PositionSlot));
    if (Status == ERROR_SUCCESS)
    {
        *BufferUsed = 0;
        if (BufferSize != 0)
            *Buffer = UNICODE_NULL;
    }
    else
    {
        Length = FormatMessageW(Flags | (Status != ERROR_EVT_FILTER_PARSEERR ? FORMAT_MESSAGE_IGNORE_INSERTS : 0), NULL,
                                Status, 0, (PWSTR)&Text, 0, (va_list *)&Position);
        if (Length == 0)
            Error = GetLastError();
        else
        {
            *BufferUsed = Length + 1;
            if (Length < BufferSize)
                CopyMemory(Buffer, Text, (Length + 1) * sizeof(WCHAR));
            else
                Error = ERROR_INSUFFICIENT_BUFFER;
            LocalFree(Text);
        }
    }
    SetLastError(LastError);
    return Error;
}
