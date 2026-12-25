/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A GPU virtual address update never waits on a fence or device that is being destroyed
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/sync_wait_core.c"
#include "drivers/directx/dxgkrnl/sync.c"
#include <hostrt.h>

static ULONG Completions;
static NTSTATUS CompletionStatus;

static VOID
NTAPI
TestCompletion(PDXGK_SYNC_WAIT_CORE_REQUEST Request, NTSTATUS Status, PVOID Context)
{
    UNREFERENCED_PARAMETER(Request);
    UNREFERENCED_PARAMETER(Context);
    Completions++;
    CompletionStatus = Status;
}

static DXGKRNL_DEVICE Device;
static DXGKRNL_SYNC_OBJECT Fence;

static NTSTATUS
Arm(UINT64 Value, PDXGKRNL_FENCE_WAIT Wait, PBOOLEAN Reached)
{
    return DxgkSyncObjectArmFenceWait(&Device, &Fence, Value, Wait, TestCompletion, NULL, Reached);
}

int
main(void)
{
    DXGKRNL_FENCE_WAIT Wait;
    BOOLEAN Reached;
    NTSTATUS Status;

    DxgkSyncWaitCoreInitializeRegistry(&Device.SyncWaitRegistry);
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    Fence.PublicType = D3DDDI_MONITORED_FENCE;
    Fence.FenceValue = 4;

    Status = Arm(4, &Wait, &Reached);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Reached, "a reached fence returned 0x%08X, reached %d", Status, Reached);
    HOST_CHECK(DxgkSyncWaitCoreIsEmpty(&Device.SyncWaitRegistry));

    Status = Arm(5, &Wait, &Reached);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && !Reached, "an unreached fence returned 0x%08X, reached %d", Status, Reached);
    HOST_CHECK(!DxgkSyncWaitCoreIsEmpty(&Device.SyncWaitRegistry));
    DxgkSyncWaitCoreCancelObject(&Device.SyncWaitRegistry, &Fence, STATUS_DELETE_PENDING);
    HOST_CHECK_MSG(Completions == 1 && CompletionStatus == STATUS_DELETE_PENDING, "destroying the fence completed %u waits with 0x%08X", Completions, CompletionStatus);
    HOST_CHECK(DxgkSyncWaitCoreIsEmpty(&Device.SyncWaitRegistry));

    Fence.Destroying = 1;
    Status = Arm(5, &Wait, &Reached);
    HOST_CHECK_MSG(!NT_SUCCESS(Status), "a wait on a fence whose destroy already cancelled its waits was armed: 0x%08X", Status);
    HOST_CHECK_MSG(DxgkSyncWaitCoreIsEmpty(&Device.SyncWaitRegistry), "a wait nothing will ever cancel is left registered");
    if (!DxgkSyncWaitCoreIsEmpty(&Device.SyncWaitRegistry))
        DxgkSyncWaitCoreCancelAll(&Device.SyncWaitRegistry, STATUS_CANCELLED, FALSE);
    Fence.Destroying = 0;

    Device.Destroying = 1;
    Status = Arm(5, &Wait, &Reached);
    HOST_CHECK_MSG(!NT_SUCCESS(Status), "a wait on a device being destroyed was armed: 0x%08X", Status);
    HOST_CHECK(DxgkSyncWaitCoreIsEmpty(&Device.SyncWaitRegistry));
    return HOST_CHECK_DONE();
}
