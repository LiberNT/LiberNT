/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Copy from memory that may fail to page in
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define IN_PAGE_ERROR_STATUS_PARAMETER 2

static
LONG
RtlpMappedCopyFilter(
    _In_ const EXCEPTION_RECORD *Record,
    _Out_ PNTSTATUS Status)
{
    if (Record->ExceptionCode != STATUS_IN_PAGE_ERROR)
        return EXCEPTION_CONTINUE_SEARCH;

    if (Record->NumberParameters > IN_PAGE_ERROR_STATUS_PARAMETER)
        *Status = (NTSTATUS)Record->ExceptionInformation[IN_PAGE_ERROR_STATUS_PARAMETER];
    else
        *Status = STATUS_IN_PAGE_ERROR;

    return EXCEPTION_EXECUTE_HANDLER;
}

NTSTATUS
NTAPI
RtlCopyMappedMemory(
    _Out_writes_bytes_all_(Size) PVOID Destination,
    _In_reads_bytes_(Size) const VOID *Source,
    _In_ SIZE_T Size)
{
    NTSTATUS Status = STATUS_SUCCESS, PageStatus;

    _SEH2_TRY
    {
        RtlCopyMemory(Destination, Source, Size);
    }
    _SEH2_EXCEPT(RtlpMappedCopyFilter(_SEH2_GetExceptionInformation()->ExceptionRecord, &PageStatus))
    {
        Status = PageStatus;
    }
    _SEH2_END;

    return Status;
}
