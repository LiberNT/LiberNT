/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RaiseException for architectures without an assembly version
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loader.h"

VOID
WINAPI
RaiseException(
    _In_ DWORD dwExceptionCode,
    _In_ DWORD dwExceptionFlags,
    _In_ DWORD nNumberOfArguments,
    _In_reads_opt_(nNumberOfArguments) const ULONG_PTR *lpArguments)
{
    EXCEPTION_RECORD Record = { dwExceptionCode, dwExceptionFlags & EXCEPTION_NONCONTINUABLE, NULL, (PVOID)RaiseException };

    if (lpArguments)
    {
        Record.NumberParameters = min(nNumberOfArguments, EXCEPTION_MAXIMUM_PARAMETERS);
        RtlCopyMemory(Record.ExceptionInformation, lpArguments, Record.NumberParameters * sizeof(*lpArguments));
    }
    RtlRaiseException(&Record);
}
