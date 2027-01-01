/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Processor groups of a process
 * COPYRIGHT:   Adapted from Wine dlls/kernelbase/process.c
 *              Copyright 1996, 1998 Alexandre Julliard
 */

#include "k32_api.h"

/***********************************************************************
 *           GetProcessGroupAffinity   (kernelbase.@)
 */
BOOL WINAPI DECLSPEC_HOTPATCH GetProcessGroupAffinity( HANDLE process, USHORT *count, USHORT *array )
{
    ULONG length = 0;
    NTSTATUS status;

    if (!count)
    {
        SetLastError(ERROR_NOACCESS);
        return FALSE;
    }

    status = NtQueryInformationProcess(process, ProcessGroupInformation, array, *count * sizeof(*array), &length);
    if (NT_SUCCESS(status) || status == STATUS_BUFFER_TOO_SMALL) *count = (USHORT)(length / sizeof(*array));
    if (!NT_SUCCESS(status))
    {
        BaseSetLastNTError(status);
        return FALSE;
    }

    return TRUE;
}
