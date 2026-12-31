/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     One-time initialization
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <debug.h>

BOOL
WINAPI
InitOnceBeginInitialize(LPINIT_ONCE Once, DWORD Flags, PBOOL Pending, LPVOID *Context)
{
    NTSTATUS Status = RtlRunOnceBeginInitialize(Once, Flags, Context);

    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    *Pending = Status == STATUS_PENDING;
    return TRUE;
}

BOOL
WINAPI
InitOnceComplete(LPINIT_ONCE Once, DWORD Flags, LPVOID Context)
{
    NTSTATUS Status = RtlRunOnceComplete(Once, Flags, Context);

    if (!NT_SUCCESS(Status))
        BaseSetLastNTError(Status);

    return NT_SUCCESS(Status);
}

/* A failing callback leaves its own error code to the caller. */
BOOL
WINAPI
InitOnceExecuteOnce(PINIT_ONCE Once, PINIT_ONCE_FN Callback, PVOID Parameter, LPVOID *Context)
{
    return NT_SUCCESS(RtlRunOnceExecuteOnce(Once, (PRTL_RUN_ONCE_INIT_FN)Callback, Parameter, Context));
}
