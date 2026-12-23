/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the memory services keep working on a device that is marked as failed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define HEAP_SIZE 0x10000
#define ENTRY(Type, Name) ((Type)D3dkmtResolve(Name))

typedef struct _LOST_FIXTURE
{
    D3DKMT_HANDLE Adapter;
    D3DKMT_HANDLE Device;
    D3DKMT_HANDLE Allocation;
    D3DKMT_HANDLE PagingQueue;
    PVOID Memory;
    BOOL Standard;
} LOST_FIXTURE;

static NTSTATUS CreateMemory(const LOST_FIXTURE *Fixture, PVOID Memory, D3DKMT_HANDLE *Allocation)
{
    D3DKMT_CREATESTANDARDALLOCATION Standard = {0};
    D3DKMT_CREATEALLOCATION Create = {0};
    D3DDDI_ALLOCATIONINFO2 Info = {0};
    NTSTATUS Status;

    Create.hDevice = Fixture->Device;
    Create.NumAllocations = 1;
    Create.pAllocationInfo2 = &Info;
    if (Fixture->Standard)
    {
        Standard.Type = D3DKMT_STANDARDALLOCATIONTYPE_EXISTINGHEAP;
        Standard.ExistingHeapData.Size = HEAP_SIZE;
        Info.pSystemMem = Memory;
        Create.pStandardAllocation = &Standard;
        Create.Flags.ExistingSysMem = 1;
        Create.Flags.StandardAllocation = 1;
    }
    Status = D3DKMTCreateAllocation(&Create);
    *Allocation = NT_SUCCESS(Status) ? Info.hAllocation : 0;
    return Status;
}

static NTSTATUS DestroyMemory(const LOST_FIXTURE *Fixture, D3DKMT_HANDLE Allocation)
{
    D3DKMT_DESTROYALLOCATION Destroy = {0};

    Destroy.hDevice = Fixture->Device;
    Destroy.phAllocationList = &Allocation;
    Destroy.AllocationCount = 1;
    return D3DKMTDestroyAllocation(&Destroy);
}

static NTSTATUS CreateQueue(const LOST_FIXTURE *Fixture, D3DKMT_HANDLE *Queue)
{
    D3DKMT_CREATEPAGINGQUEUE Create = {0};
    NTSTATUS Status;

    Create.hDevice = Fixture->Device;
    Create.Priority = D3DDDI_PAGINGQUEUE_PRIORITY_NORMAL;
    Status = D3DKMTCreatePagingQueue(&Create);
    *Queue = NT_SUCCESS(Status) ? Create.hPagingQueue : 0;
    return Status;
}

static NTSTATUS DestroyQueue(D3DKMT_HANDLE Queue)
{
    D3DDDI_DESTROYPAGINGQUEUE Destroy = {0};

    Destroy.hPagingQueue = Queue;
    return D3DKMTDestroyPagingQueue(&Destroy);
}

static NTSTATUS Unlock(const LOST_FIXTURE *Fixture)
{
    D3DKMT_UNLOCK2 Request = {0};

    Request.hDevice = Fixture->Device;
    Request.hAllocation = Fixture->Allocation;
    return ENTRY(PFND3DKMT_UNLOCK2, "D3DKMTUnlock2")(&Request);
}

static NTSTATUS Lock(const LOST_FIXTURE *Fixture)
{
    D3DKMT_LOCK2 Request = {0};
    NTSTATUS Status;

    Request.hDevice = Fixture->Device;
    Request.hAllocation = Fixture->Allocation;
    Status = ENTRY(PFND3DKMT_LOCK2, "D3DKMTLock2")(&Request);
    if (NT_SUCCESS(Status))
    {
        ok(Request.pData != NULL, "a lock without an address\n");
        if (Request.pData)
            *(volatile ULONG *)Request.pData = 0x12345678;
    }
    return Status;
}

static NTSTATUS LockAndUnlock(const LOST_FIXTURE *Fixture)
{
    const NTSTATUS Status = Lock(Fixture);

    return NT_SUCCESS(Status) ? Unlock(Fixture) : Status;
}

static NTSTATUS MakeResident(const LOST_FIXTURE *Fixture)
{
    D3DDDI_MAKERESIDENT Request = {0};
    NTSTATUS Status;

    Request.hPagingQueue = Fixture->PagingQueue;
    Request.NumAllocations = 1;
    Request.AllocationList = &Fixture->Allocation;
    Status = ENTRY(PFND3DKMT_MAKERESIDENT, "D3DKMTMakeResident")(&Request);
    return Status == STATUS_PENDING ? STATUS_SUCCESS : Status;
}

static NTSTATUS Evict(const LOST_FIXTURE *Fixture)
{
    D3DKMT_EVICT Request = {0};

    Request.hDevice = Fixture->Device;
    Request.NumAllocations = 1;
    Request.AllocationList = &Fixture->Allocation;
    return ENTRY(PFND3DKMT_EVICT, "D3DKMTEvict")(&Request);
}

static NTSTATUS QueryResidency(const LOST_FIXTURE *Fixture)
{
    D3DKMT_QUERYALLOCATIONRESIDENCY Request = {0};
    D3DKMT_ALLOCATIONRESIDENCYSTATUS Residency = 0;

    Request.hDevice = Fixture->Device;
    Request.phAllocationList = &Fixture->Allocation;
    Request.AllocationCount = 1;
    Request.pResidencyStatus = &Residency;
    return ENTRY(PFND3DKMT_QUERYALLOCATIONRESIDENCY, "D3DKMTQueryAllocationResidency")(&Request);
}

static NTSTATUS SetPriority(const LOST_FIXTURE *Fixture)
{
    const UINT Priority = D3DDDI_ALLOCATIONPRIORITY_NORMAL;
    D3DKMT_SETALLOCATIONPRIORITY Request = {0};

    Request.hDevice = Fixture->Device;
    Request.phAllocationList = &Fixture->Allocation;
    Request.AllocationCount = 1;
    Request.pPriorities = &Priority;
    return ENTRY(PFND3DKMT_SETALLOCATIONPRIORITY, "D3DKMTSetAllocationPriority")(&Request);
}

static NTSTATUS GetPriority(const LOST_FIXTURE *Fixture)
{
    D3DKMT_GETALLOCATIONPRIORITY Request = {0};
    UINT Priority = 0;

    Request.hDevice = Fixture->Device;
    Request.phAllocationList = &Fixture->Allocation;
    Request.AllocationCount = 1;
    Request.pPriorities = &Priority;
    return ENTRY(PFND3DKMT_GETALLOCATIONPRIORITY, "D3DKMTGetAllocationPriority")(&Request);
}

static NTSTATUS OfferAndReclaim(const LOST_FIXTURE *Fixture)
{
    D3DKMT_OFFERALLOCATIONS Offer = {0};
    D3DKMT_RECLAIMALLOCATIONS2 Reclaim = {0};
    D3DDDI_RECLAIM_RESULT Result = 0;
    NTSTATUS Status;

    Offer.hDevice = Fixture->Device;
    Offer.HandleList = &Fixture->Allocation;
    Offer.NumAllocations = 1;
    Offer.Priority = D3DKMT_OFFER_PRIORITY_NORMAL;
    Status = ENTRY(PFND3DKMT_OFFERALLOCATIONS, "D3DKMTOfferAllocations")(&Offer);
    if (!NT_SUCCESS(Status))
        return Status;
    Reclaim.hPagingQueue = Fixture->PagingQueue;
    Reclaim.HandleList = &Fixture->Allocation;
    Reclaim.NumAllocations = 1;
    Reclaim.pResults = &Result;
    Status = ENTRY(PFND3DKMT_RECLAIMALLOCATIONS2, "D3DKMTReclaimAllocations2")(&Reclaim);
    return Status == STATUS_PENDING ? STATUS_SUCCESS : Status;
}

static NTSTATUS InvalidateCache(const LOST_FIXTURE *Fixture)
{
    D3DKMT_INVALIDATECACHE Request = {0};

    Request.hDevice = Fixture->Device;
    Request.hAllocation = Fixture->Allocation;
    Request.Length = 0x1000;
    return ENTRY(PFND3DKMT_INVALIDATECACHE, "D3DKMTInvalidateCache")(&Request);
}

static NTSTATUS NewAllocation(const LOST_FIXTURE *Fixture)
{
    PVOID Memory = VirtualAlloc(NULL, HEAP_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    D3DKMT_HANDLE Allocation;
    NTSTATUS Status;

    if (!Memory)
        return STATUS_NO_MEMORY;
    Status = CreateMemory(Fixture, Memory, &Allocation);
    if (NT_SUCCESS(Status))
        Status = DestroyMemory(Fixture, Allocation);
    VirtualFree(Memory, 0, MEM_RELEASE);
    return Status;
}

static NTSTATUS NewPagingQueue(const LOST_FIXTURE *Fixture)
{
    D3DKMT_HANDLE Queue;
    const NTSTATUS Status = CreateQueue(Fixture, &Queue);

    return NT_SUCCESS(Status) ? DestroyQueue(Queue) : Status;
}

static NTSTATUS NewFence(const LOST_FIXTURE *Fixture)
{
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Create = {0};
    D3DKMT_DESTROYSYNCHRONIZATIONOBJECT Destroy;
    NTSTATUS Status;

    Create.hDevice = Fixture->Device;
    Create.Info.Type = D3DDDI_MONITORED_FENCE;
    Create.Info.MonitoredFence.InitialFenceValue = 5;
    Status = D3DKMTCreateSynchronizationObject2(&Create);
    if (!NT_SUCCESS(Status))
        return Status;
    ok(*(volatile const UINT64 *)Create.Info.MonitoredFence.FenceValueCPUVirtualAddress == 5, "a new fence has %#I64x\n",
       *(volatile const UINT64 *)Create.Info.MonitoredFence.FenceValueCPUVirtualAddress);
    Destroy.hSyncObject = Create.hSyncObject;
    return D3DKMTDestroySynchronizationObject(&Destroy);
}

static const struct
{
    const char *Name;
    NTSTATUS (*Call)(const LOST_FIXTURE *Fixture);
    BOOL NeedsAllocation;
} Services[] =
{
    { "Lock2 and Unlock2", LockAndUnlock, TRUE },
    { "MakeResident", MakeResident, TRUE },
    { "QueryAllocationResidency", QueryResidency, TRUE },
    { "SetAllocationPriority", SetPriority, TRUE },
    { "GetAllocationPriority", GetPriority, TRUE },
    { "OfferAllocations and ReclaimAllocations2", OfferAndReclaim, TRUE },
    { "InvalidateCache", InvalidateCache, TRUE },
    { "Evict", Evict, TRUE },
    { "CreateAllocation and DestroyAllocation", NewAllocation, TRUE },
    { "CreatePagingQueue and DestroyPagingQueue", NewPagingQueue, FALSE },
    { "CreateSynchronizationObject2", NewFence, FALSE },
};

static void CheckServices(const LOST_FIXTURE *Fixture, const char *When)
{
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Services); ++Index)
    {
        if (Services[Index].NeedsAllocation && !Fixture->Allocation)
            continue;
        Status = Services[Index].Call(Fixture);
        ok(Status == STATUS_SUCCESS, "%s device: %s: %#lx\n", When, Services[Index].Name, Status);
    }
}

static BOOL SetUp(LOST_FIXTURE *Fixture)
{
    D3DKMT_CREATEDEVICE Create = {0};
    NTSTATUS Status;

    Create.hAdapter = Fixture->Adapter;
    Status = D3DKMTCreateDevice(&Create);
    ok(Status == STATUS_SUCCESS, "D3DKMTCreateDevice: %#lx\n", Status);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Fixture->Device = Create.hDevice;
    Fixture->Memory = VirtualAlloc(NULL, HEAP_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok(Fixture->Memory != NULL, "VirtualAlloc failed %lu\n", GetLastError());
    if (!Fixture->Memory)
        return FALSE;
    Fixture->Standard = TRUE;
    Status = CreateMemory(Fixture, Fixture->Memory, &Fixture->Allocation);
    if (!NT_SUCCESS(Status))
    {
        Fixture->Standard = FALSE;
        Status = CreateMemory(Fixture, NULL, &Fixture->Allocation);
    }
    /* A hardware driver can refuse an allocation without its private data */
    if (!NT_SUCCESS(Status))
        trace("the adapter gives no allocation: %#lx\n", Status);
    Status = CreateQueue(Fixture, &Fixture->PagingQueue);
    ok(Status == STATUS_SUCCESS, "D3DKMTCreatePagingQueue: %#lx\n", Status);
    return NT_SUCCESS(Status);
}

static void TearDown(const LOST_FIXTURE *Fixture)
{
    D3DKMT_DESTROYDEVICE Device = { Fixture->Device };

    if (Fixture->PagingQueue)
        ok(DestroyQueue(Fixture->PagingQueue) == STATUS_SUCCESS, "destroying the paging queue failed\n");
    if (Fixture->Allocation)
        ok(DestroyMemory(Fixture, Fixture->Allocation) == STATUS_SUCCESS, "destroying the allocation failed\n");
    if (Fixture->Device)
        ok(D3DKMTDestroyDevice(&Device) == STATUS_SUCCESS, "destroying the device failed\n");
    if (Fixture->Memory)
        VirtualFree(Fixture->Memory, 0, MEM_RELEASE);
}

static BOOL TestReason(D3DKMT_HANDLE Adapter, ULONG Reason)
{
    D3DKMT_MARKDEVICEASERROR Error = {0};
    LOST_FIXTURE Fixture = {0};
    NTSTATUS Status;

    Fixture.Adapter = Adapter;
    if (SetUp(&Fixture))
    {
        CheckServices(&Fixture, "healthy");
        if (Fixture.Allocation)
        {
            Status = Lock(&Fixture);
            ok(Status == STATUS_SUCCESS, "D3DKMTLock2: %#lx\n", Status);
        }
        Error.hDevice = Fixture.Device;
        Error.Reason = (D3DKMT_DEVICE_ERROR_REASON)Reason;
        Status = ENTRY(PFND3DKMT_MARKDEVICEASERROR, "D3DKMTMarkDeviceAsError")(&Error);
        ok(Status == STATUS_SUCCESS, "D3DKMTMarkDeviceAsError: %#lx\n", Status);
        if (Fixture.Allocation)
        {
            Status = Unlock(&Fixture);
            ok(Status == STATUS_SUCCESS, "releasing a lock taken before the failure: %#lx\n", Status);
        }
        CheckServices(&Fixture, "failed");
    }
    TearDown(&Fixture);
    return Fixture.Allocation != 0;
}

START_TEST(lost_device_memory)
{
    D3DKMT_ADAPTERINFO Adapters[16];
    D3DKMT_ENUMADAPTERS2 List = {0};
    ULONG WithMemory = 0;
    NTSTATUS Status;
    ULONG Index;

    List.NumAdapters = ARRAYSIZE(Adapters);
    List.pAdapters = Adapters;
    Status = ENTRY(PFND3DKMT_ENUMADAPTERS2, "D3DKMTEnumAdapters2")(&List);
    ok(Status == STATUS_SUCCESS, "D3DKMTEnumAdapters2: %#lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    for (Index = 0; Index < List.NumAdapters; ++Index)
    {
        D3DKMT_CLOSEADAPTER Close = { Adapters[Index].hAdapter };

        trace("adapter %lu\n", Index);
        WithMemory += TestReason(Adapters[Index].hAdapter, D3DKMT_DEVICE_ERROR_REASON_GENERIC);
        WithMemory += TestReason(Adapters[Index].hAdapter, (ULONG)D3DKMT_DEVICE_ERROR_REASON_DRIVER_ERROR);
        ok(D3DKMTCloseAdapter(&Close) == STATUS_SUCCESS, "closing the adapter failed\n");
    }
    ok(WithMemory != 0, "no adapter gave an allocation\n");
}
