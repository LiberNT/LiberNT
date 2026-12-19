/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A present queued before its allocation is destroyed still binds the allocation
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "drivers/directx/dxgkrnl/vidmm.c"
#include <hostrt.h>

static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_DEVICE Device;
static ULONG Transactions;

static NTSTATUS APIENTRY OpenAllocation(CONST HANDLE hDevice, CONST DXGKARG_OPENALLOCATION *pOpenAllocation)
{
    (void)hDevice; (void)pOpenAllocation;
    HOST_CHECK_MSG(FALSE, "the miniport was asked to open an allocation");
    return STATUS_UNSUCCESSFUL;
}

static NTSTATUS APIENTRY CloseAllocation(CONST HANDLE hDevice, CONST DXGKARG_CLOSEALLOCATION *pCloseAllocation)
{
    (void)hDevice; (void)pCloseAllocation;
    return STATUS_SUCCESS;
}

/* Past the gate the binding needs the miniport: it is not available here, which ends the binding without one */
BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER TransactionAdapter)
{
    HOST_CHECK(TransactionAdapter == &Adapter);
    Transactions++;
    return FALSE;
}

static BOOLEAN Refused(LONG Destroying, LONG References)
{
    static DXGKVMM_ALLOCATION Backing;
    HANDLE Handle = (HANDLE)1;
    PDXGKVMM_ALLOCATION Reference = (PDXGKVMM_ALLOCATION)1;
    ULONG Allocations = HostPoolAllocations - HostPoolFrees;
    NTSTATUS Status;

    RtlZeroMemory(&Backing, sizeof(Backing));
    Backing.Adapter = &Adapter;
    Backing.Destroying = Destroying;
    Backing.ReferenceCount = References;
    Transactions = 0;
    Status = DxgkVidMmCreatePresentBinding(&Device, &Backing, FALSE, FALSE, &Handle, &Reference);
    HOST_CHECK(Status == STATUS_DELETE_PENDING || (Status == STATUS_DEVICE_NOT_READY && Transactions == 1));
    HOST_CHECK(Handle == NULL && Reference == NULL);
    HOST_CHECK_MSG(Backing.ReferenceCount == References, "the binding left the reference count at %d", (int)Backing.ReferenceCount);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Allocations);
    return Status == STATUS_DELETE_PENDING;
}

int main(void)
{
    ExInitializeFastMutex(&DxgkVidMmAllocationListLock);
    Miniport.InitData.s.DxgkDdiOpenAllocation = OpenAllocation;
    Miniport.InitData.s.DxgkDdiCloseAllocation = CloseAllocation;
    Adapter.MiniportContext = &Miniport;
    Device.Adapter = &Adapter;

    /* The queued present holds the reference it took when it was queued; destruction waits for it */
    HOST_CHECK_MSG(!Refused(1, 1), "a present queued before the destruction is refused");
    HOST_CHECK_MSG(!Refused(0, 1), "a live allocation is refused");
    HOST_CHECK_MSG(Refused(1, 0), "a drained allocation being destroyed is accepted");
    HOST_CHECK_MSG(Refused(0, 0), "an unreferenced allocation is accepted");
    return HOST_CHECK_DONE();
}
