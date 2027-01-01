/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The processors of a process, and what the program is told of them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#include "pspriv.h"

static
KAFFINITY
PspQueryPrimaryGroupAffinity(
    _In_ PEPROCESS Process)
{
    return KeQueryGroupAffinityProcess(&Process->Pcb, KeQueryPrimaryGroupProcess(&Process->Pcb));
}

/*
 * Writes the processors of the process where the program looks for them. The
 * write can wait for a page, so no lock of a job may be held; whoever comes
 * last sees a change made meanwhile and writes again.
 */
VOID
NTAPI
PspUpdatePebAffinity(
    _In_ PEPROCESS Process)
{
    struct _PEB32 *Peb32;
    BOOLEAN Written = TRUE;
    KAPC_STATE ApcState;
    KAFFINITY Affinity;

    PAGED_CODE();

    if (Process->Peb == NULL || !ExAcquireRundownProtection(&Process->RundownProtect)) return;

    Peb32 = PsGetProcessPeb32(Process);
    KeStackAttachProcess(&Process->Pcb, &ApcState);
    do
    {
        Affinity = PspQueryPrimaryGroupAffinity(Process);
        _SEH2_TRY
        {
            Process->Peb->ActiveProcessAffinityMask = Affinity;
            if (Peb32 != NULL)
                Peb32->ActiveProcessAffinityMask = (ULONG)Affinity | (ULONG)((ULONG64)Affinity >> 32);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Written = FALSE;
        }
        _SEH2_END;
        KeMemoryBarrier();
    } while (Written && Affinity != PspQueryPrimaryGroupAffinity(Process));
    KeUnstackDetachProcess(&ApcState);

    ExReleaseRundownProtection(&Process->RundownProtect);
}

/* A job that decides on the processors has its way without an error, and it cannot change until they are set */
VOID
NTAPI
PspSetProcessAffinity(
    _In_ PEPROCESS Process,
    _In_ KAFFINITY Affinity)
{
    BOOLEAN Allowed;

    PAGED_CODE();

    PspAcquireJobLimits();
    Allowed = PspIsProcessAffinityAllowed(Process, KeQueryPrimaryGroupProcess(&Process->Pcb), Affinity);
    if (Allowed)
        KeSetAffinityProcess(&Process->Pcb, Affinity);
    PspReleaseJobLimits();

    if (Allowed)
        PspUpdatePebAffinity(Process);
}
