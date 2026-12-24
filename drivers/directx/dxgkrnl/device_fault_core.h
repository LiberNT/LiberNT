/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     One-time move of a device into a failed execution state
 * COPYRIGHT:   Copyright 2026 bdmajora <bdmajora@protonmail.com>
 */

#pragma once

#include "device_work_core.h"
#include "sync_wait_core.h"

FORCEINLINE
BOOLEAN
DxgkDeviceFaultCoreEnter(
    _Inout_ PDXGK_DEVICE_WORK_LEDGER Ledger,
    _Inout_ PDXGK_SYNC_WAIT_CORE_REGISTRY WaitRegistry,
    _Inout_ volatile LONG *ExecutionState,
    _In_ LONG ActiveState,
    _In_ LONG FailedState,
    _In_ NTSTATUS WaitStatus)
{
    ASSERT(FailedState != ActiveState);
    ASSERT(!NT_SUCCESS(WaitStatus));
    if (!DxgkDeviceWorkCoreTryTransitionTerminal(Ledger, ExecutionState, ActiveState, FailedState))
        return FALSE;
    DxgkSyncWaitCoreCancelAll(WaitRegistry, WaitStatus, TRUE);
    return TRUE;
}
