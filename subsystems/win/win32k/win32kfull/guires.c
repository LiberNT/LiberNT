/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Counts of the GDI and USER objects of a process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#ifndef GR_GDIOBJECTS_PEAK
#define GR_GDIOBJECTS_PEAK 2
#endif
#ifndef GR_USEROBJECTS_PEAK
#define GR_USEROBJECTS_PEAK 4
#endif
#define W32K_GR_GLOBAL ((HANDLE)(LONG_PTR)-2)

DWORD
APIENTRY
NtUserGetGuiResources(
    _In_ HANDLE ProcessHandle,
    _In_ DWORD Flags)
{
    PEPROCESS Process = NULL;
    NTSTATUS Status;
    DWORD Count;

    PAGED_CODE();
    if (Flags != GR_GDIOBJECTS && Flags != GR_USEROBJECTS && Flags != GR_GDIOBJECTS_PEAK &&
        Flags != GR_USEROBJECTS_PEAK)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (ProcessHandle != W32K_GR_GLOBAL)
    {
        Status = ObReferenceObjectByHandle(ProcessHandle, PROCESS_QUERY_LIMITED_INFORMATION, *PsProcessType, UserMode,
                                           (PVOID *)&Process, NULL);
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return 0;
        }
        if (PsGetProcessSessionId(Process) != PsGetCurrentProcessSessionId())
        {
            ObDereferenceObject(Process);
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        }
    }

    /* FIXME: the peak counts report the current counts */
    if (Flags == GR_GDIOBJECTS || Flags == GR_GDIOBJECTS_PEAK)
    {
        Count = W32kCountGdiObjects(Process != NULL ? PsGetProcessId(Process) : NULL);
    }
    else
    {
        W32kEnterUserShared();
        Count = W32kCountUserObjects(Process);
        W32kLeaveUser();
    }
    if (Process != NULL)
        ObDereferenceObject(Process);
    return Count;
}
