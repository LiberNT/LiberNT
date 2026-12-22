/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A window Blt opens the window surface on the presenting device with the sizes OpenResource requires
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/dxgkrnl_private.h"
#include <hostrt.h>

#include "drivers/directx/dxgkrnl/vidpn.c"
#include "drivers/directx/dxgkrnl/display.c"
#include "drivers/directx/dxgkrnl/display_core.c"
#include "drivers/directx/dxgkrnl/adapter.c"
#include "drivers/directx/dxgkrnl/present.c"
#include "drivers/directx/dxgkrnl/present_queue_core.c"
#include "drivers/directx/dxgkrnl/dma.c"

#define DEVICE_HANDLE 0x40000040u
#define SHARE 0x4d4d47c0u
#define OPENED_RESOURCE 0x40000080u
#define OPENED_ALLOCATION 0x400000c0u

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_DEVICE Device;
static DXGKVMM_RESOURCE Resource;
static DXGKVMM_RESOURCE Opened;
static DXGKVMM_ALLOCATION Allocation;
static PDXGKVMM_ALLOCATION Snapshot[1];
static UCHAR RuntimeData[24];
static UCHAR ResourceData[16];
static UCHAR AllocationData[32];
static ULONG Opens;
static ULONG Destroys;

DPT_BANK g_DxgPresentTrace;

PDXGKRNL_DEVICE DxgkLookupDeviceByHandle(D3DKMT_HANDLE Handle, PDXGKRNL_ADAPTER *OutAdapter)
{
    if (OutAdapter != NULL)
        *OutAdapter = Handle == DEVICE_HANDLE ? &Adapter : NULL;
    return Handle == DEVICE_HANDLE ? &Device : NULL;
}

VOID DxgkDereferenceDevice(PDXGKRNL_DEVICE d) { }

NTSTATUS DxgkVidMmReferenceResource(D3DKMT_HANDLE Handle, BOOLEAN GlobalShareHandle, PDXGKRNL_DEVICE ExpectedDevice,
                                    PDXGKVMM_RESOURCE *OutResource)
{
    *OutResource = NULL;
    if (!GlobalShareHandle || Handle != SHARE)
        return STATUS_INVALID_HANDLE;
    *OutResource = &Resource;
    return STATUS_SUCCESS;
}

VOID DxgkVidMmDereferenceResource(PDXGKVMM_RESOURCE r) { }

NTSTATUS DxgkVidMmSnapshotResourceAllocations(PDXGKVMM_RESOURCE r, PDXGKRNL_ADAPTER ExpectedAdapter, PDXGKVMM_ALLOCATION **OutAllocations,
                                              PUINT OutAllocationCount, PUINT OutTotalPrivateDriverDataSize)
{
    HOST_CHECK(r == &Resource);
    Snapshot[0] = &Allocation;
    *OutAllocations = Snapshot;
    *OutAllocationCount = 1;
    *OutTotalPrivateDriverDataSize = Allocation.PrivateDriverDataSize;
    return STATUS_SUCCESS;
}

VOID DxgkVidMmReleaseAllocationSnapshot(PDXGKVMM_ALLOCATION *Allocations, UINT AllocationCount) { }

NTSTATUS DxgkVidMmCreateOpenResource(PDXGKRNL_DEVICE d, PDXGKVMM_RESOURCE BackingResource, PDXGKVMM_ALLOCATION const *BackingAllocations,
                                     UINT AllocationCount, PVOID ResourcePrivateDriverData, UINT ResourcePrivateDriverDataSize,
                                     PVOID TotalPrivateDriverData, UINT TotalPrivateDriverDataSize, PDXGKVMM_RESOURCE *OutResource,
                                     PHANDLE OutAllocationHandles)
{
    HOST_CHECK(d == &Device);
    HOST_CHECK(BackingResource == &Resource);
    HOST_CHECK(AllocationCount == 1 && BackingAllocations[0] == &Allocation);
    HOST_CHECK(ResourcePrivateDriverDataSize == sizeof(ResourceData));
    HOST_CHECK(memcmp(ResourcePrivateDriverData, ResourceData, sizeof(ResourceData)) == 0);
    HOST_CHECK(TotalPrivateDriverDataSize == sizeof(AllocationData));
    HOST_CHECK(memcmp(TotalPrivateDriverData, AllocationData, sizeof(AllocationData)) == 0);
    ++Opens;
    Opened.Handle = OPENED_RESOURCE;
    *OutResource = &Opened;
    OutAllocationHandles[0] = (HANDLE)(ULONG_PTR)OPENED_ALLOCATION;
    return STATUS_SUCCESS;
}

NTSTATUS DxgkDestroyAllocation(CONST D3DKMT_DESTROYALLOCATION *Destroy)
{
    HOST_CHECK(Destroy->hDevice == DEVICE_HANDLE);
    HOST_CHECK(Destroy->hResource == OPENED_RESOURCE);
    ++Destroys;
    return STATUS_SUCCESS;
}

static VOID
Setup(VOID)
{
    ULONG Index;

    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Device, sizeof(Device));
    RtlZeroMemory(&Resource, sizeof(Resource));
    RtlZeroMemory(&Opened, sizeof(Opened));
    RtlZeroMemory(&Allocation, sizeof(Allocation));
    for (Index = 0; Index < sizeof(RuntimeData); ++Index)
        RuntimeData[Index] = (UCHAR)(0x10 + Index);
    for (Index = 0; Index < sizeof(ResourceData); ++Index)
        ResourceData[Index] = (UCHAR)(0x40 + Index);
    for (Index = 0; Index < sizeof(AllocationData); ++Index)
        AllocationData[Index] = (UCHAR)(0x80 + Index);
    Device.Handle = DEVICE_HANDLE;
    Device.Adapter = &Adapter;
    KeInitializeMutex(&Device.WindowBltMutex, 0);
    Resource.Adapter = &Adapter;
    Resource.GlobalShareHandle = SHARE;
    Resource.PrivateRuntimeData = RuntimeData;
    Resource.PrivateRuntimeDataSize = sizeof(RuntimeData);
    Resource.ResourcePrivateDriverData = ResourceData;
    Resource.ResourcePrivateDriverDataSize = sizeof(ResourceData);
    Allocation.Adapter = &Adapter;
    Allocation.PrivateDriverData = AllocationData;
    Allocation.PrivateDriverDataSize = sizeof(AllocationData);
    Opens = 0;
    Destroys = 0;
}

static VOID
TestOpensWindowSurface(VOID)
{
    NTSTATUS Status;

    Setup();
    Status = DxgkpOpenWindowBltShare(&Device, SHARE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "open of the window surface returned 0x%08x", (unsigned)Status);
    HOST_CHECK_MSG(Opens == 1, "the window surface was opened %u times", (unsigned)Opens);
    HOST_CHECK(Device.WindowBltShare == SHARE);
    HOST_CHECK(Device.WindowBltResource == OPENED_RESOURCE);
    HOST_CHECK(Device.WindowBltAllocation == OPENED_ALLOCATION);

    DxgkpCloseWindowBltShare(&Device);
    HOST_CHECK(Destroys == 1);
    HOST_CHECK(Device.WindowBltShare == 0);
    HOST_CHECK(Device.WindowBltResource == 0);
    HOST_CHECK(Device.WindowBltAllocation == 0);
}

static VOID
TestUnknownShareLeavesCacheEmpty(VOID)
{
    NTSTATUS Status;

    Setup();
    Status = DxgkpOpenWindowBltShare(&Device, SHARE + 0x40);
    HOST_CHECK_MSG(Status == STATUS_INVALID_HANDLE, "open of an unknown share returned 0x%08x", (unsigned)Status);
    HOST_CHECK(Opens == 0);
    HOST_CHECK(Device.WindowBltShare == 0);
    HOST_CHECK(Device.WindowBltResource == 0);
    HOST_CHECK(Device.WindowBltAllocation == 0);
}

int main(void)
{
    TestOpensWindowSurface();
    TestUnknownShareLeavesCacheEmpty();
    return HOST_CHECK_DONE();
}
