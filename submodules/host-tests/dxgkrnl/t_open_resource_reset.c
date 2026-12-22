/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Opening a shared resource waits out another program's engine reset instead of failing
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/vidmm.c"
#include <hostrt.h>

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_DEVICE Device;
static DXGKVMM_RESOURCE Backing;
static DXGKVMM_ALLOCATION Allocation;
static PDXGKVMM_ALLOCATION Allocations[1] = { &Allocation };
static BOOLEAN ResetActive;
static ULONG Begins, AcrossResetBegins, Ends;

BOOLEAN
DxgkBeginKmdTransaction(
    _In_ PDXGKRNL_ADAPTER CallAdapter)
{
    HOST_CHECK_MSG(CallAdapter == &Adapter, "the transaction is for the device's adapter");
    if (ResetActive)
        return FALSE;
    Begins++;
    return TRUE;
}

BOOLEAN
DxgkBeginKmdTransactionAcrossReset(
    _In_ PDXGKRNL_ADAPTER CallAdapter,
    _In_opt_ PDXGKRNL_DEVICE CallDevice)
{
    HOST_CHECK_MSG(CallAdapter == &Adapter, "the reset wait is for the device's adapter");
    HOST_CHECK_MSG(CallDevice == &Device, "the reset wait knows the opening device");
    AcrossResetBegins++;
    ResetActive = FALSE;
    return TRUE;
}

VOID
DxgkEndKmdTransaction(
    _In_ PDXGKRNL_ADAPTER CallAdapter)
{
    HOST_CHECK_MSG(CallAdapter == &Adapter, "the transaction ends on the device's adapter");
    Ends++;
}

static NTSTATUS APIENTRY OpenAllocation(_In_ CONST HANDLE hDevice, _In_ CONST DXGKARG_OPENALLOCATION *pOpenAllocation)
{
    (void)hDevice; (void)pOpenAllocation;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY CloseAllocation(_In_ CONST HANDLE hDevice, _In_ CONST DXGKARG_CLOSEALLOCATION *pCloseAllocation)
{
    (void)hDevice; (void)pCloseAllocation;
    return STATUS_SUCCESS;
}

int
main(void)
{
    PDXGKVMM_RESOURCE Opened = NULL;
    HANDLE Handles[1] = { NULL };
    NTSTATUS Status;

    Adapter.MiniportContext = &Miniport;
    Miniport.InitData.s.DxgkDdiOpenAllocation = OpenAllocation;
    Miniport.InitData.s.DxgkDdiCloseAllocation = CloseAllocation;
    Device.Adapter = &Adapter;
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_RESET;
    Backing.Adapter = &Adapter;
    Allocation.Adapter = &Adapter;
    ResetActive = TRUE;

    Status = DxgkVidMmCreateOpenResource(&Device, &Backing, Allocations, 1, NULL, 0, NULL, 0, &Opened, Handles);
    HOST_CHECK_MSG(AcrossResetBegins == 1, "opening a shared resource waits out a reset in progress");
    HOST_CHECK_MSG(Status != STATUS_DEVICE_NOT_READY, "a reset in progress does not fail the open: 0x%08X", Status);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_REMOVED, "after the reset the open sees the device's own state: 0x%08X", Status);
    HOST_CHECK_MSG(Begins + AcrossResetBegins == Ends, "every transaction the open began is ended");
    HOST_CHECK_MSG(Opened == NULL, "a failed open returns no resource");
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
