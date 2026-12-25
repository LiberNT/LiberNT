/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A program running its own exit cleanup may still place allocations until its last thread leaves
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/vidmm.c"
#include "drivers/directx/dxgkrnl/residency_core.c"
#include <hostrt.h>

static UCHAR ExitingProcess[64];
static BOOLEAN LastThreadLeaving;
static ULONG ExitingQueries;

NTSTATUS
NTAPI
PsGetProcessExitStatus(PEPROCESS Process)
{
    HOST_CHECK(Process == (PEPROCESS)ExitingProcess);
    return 0x1234;
}

BOOLEAN
DxgkIsProcessExiting(PEPROCESS Process)
{
    HOST_CHECK(Process == (PEPROCESS)ExitingProcess);
    ExitingQueries++;
    return LastThreadLeaving;
}

int
main(void)
{
    PDXGKVMM_PROCESS_BUDGET_GATE Gate;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;

    LastThreadLeaving = FALSE;
    Gate = DxgkpVidMmEnterProcessBudgetGate((PEPROCESS)ExitingProcess, &Status);
    HOST_CHECK_MSG(Gate != NULL && Status == STATUS_SUCCESS, "a program in its own exit cleanup is refused 0x%08X", Status);
    HOST_CHECK_MSG(ExitingQueries != 0, "the gate decides on the exit status alone");
    if (Gate != NULL)
    {
        HOST_CHECK_MSG(!Gate->Admission.Exiting, "the gate is closed while the program still runs");
        DxgkpVidMmLeaveProcessBudgetGate(Gate);
    }

    LastThreadLeaving = TRUE;
    Status = STATUS_SUCCESS;
    Gate = DxgkpVidMmEnterProcessBudgetGate((PEPROCESS)ExitingProcess, &Status);
    HOST_CHECK_MSG(Gate == NULL && Status == STATUS_PROCESS_IS_TERMINATING, "the leaving last thread gets gate %p status 0x%08X", Gate, Status);
    if (Gate != NULL)
        DxgkpVidMmLeaveProcessBudgetGate(Gate);
    return HOST_CHECK_DONE();
}
