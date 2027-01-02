/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Checks where a system service stores its results
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

NTSTATUS
NTAPI
ExpProbeOutput(
    _In_ KPROCESSOR_MODE AccessMode,
    _Inout_updates_bytes_(Size) PVOID Output,
    _In_ ULONG Size)
{
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(Size != 0);

    if (AccessMode == KernelMode)
        return STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForWrite(Output, Size, sizeof(UCHAR));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

/* Locks the pages of an MDL the caller just made. When they cannot be locked, the MDL is freed as well. */
NTSTATUS
NTAPI
ExpLockPagesOrFreeMdl(
    _In_ PMDL Mdl,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_ LOCK_OPERATION Operation)
{
    NTSTATUS Failure = STATUS_SUCCESS;

    _SEH2_TRY
    {
        MmProbeAndLockPages(Mdl, AccessMode, Operation);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Failure = _SEH2_GetExceptionCode();
        IoFreeMdl(Mdl);
    }
    _SEH2_END;

    return Failure;
}
