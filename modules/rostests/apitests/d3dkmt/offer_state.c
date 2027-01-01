/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the answers to repeated offers and to reclaims of allocations that are not offered
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define HEAP_SIZE 0x10000
#define ALLOCATIONS 2
#define UNSET 0x55
#define ENTRY(Type, Name) ((Type)D3dkmtResolve(Name))

typedef struct _OFFER_FIXTURE
{
    D3DKMT_HANDLE Device;
    D3DKMT_HANDLE PagingQueue;
    D3DKMT_HANDLE Allocations[ALLOCATIONS];
    PVOID Memory[ALLOCATIONS];
    ULONG Count;
} OFFER_FIXTURE;

static BOOL CreateMemory(OFFER_FIXTURE *Fixture, ULONG Index)
{
    D3DKMT_CREATESTANDARDALLOCATION Standard = {0};
    D3DKMT_CREATEALLOCATION Create = {0};
    D3DDDI_ALLOCATIONINFO2 Info = {0};
    NTSTATUS Status;

    Fixture->Memory[Index] = VirtualAlloc(NULL, HEAP_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok(Fixture->Memory[Index] != NULL, "VirtualAlloc failed %lu\n", GetLastError());
    if (!Fixture->Memory[Index])
        return FALSE;
    Standard.Type = D3DKMT_STANDARDALLOCATIONTYPE_EXISTINGHEAP;
    Standard.ExistingHeapData.Size = HEAP_SIZE;
    Info.pSystemMem = Fixture->Memory[Index];
    Create.hDevice = Fixture->Device;
    Create.NumAllocations = 1;
    Create.pAllocationInfo2 = &Info;
    Create.pStandardAllocation = &Standard;
    Create.Flags.ExistingSysMem = 1;
    Create.Flags.StandardAllocation = 1;
    Status = D3DKMTCreateAllocation(&Create);
    if (!NT_SUCCESS(Status))
    {
        memset(&Create, 0, sizeof(Create));
        memset(&Info, 0, sizeof(Info));
        Create.hDevice = Fixture->Device;
        Create.NumAllocations = 1;
        Create.pAllocationInfo2 = &Info;
        Status = D3DKMTCreateAllocation(&Create);
    }
    /* A hardware driver can refuse an allocation without its private data */
    if (!NT_SUCCESS(Status))
    {
        trace("the adapter gives no allocation: %#lx\n", Status);
        return FALSE;
    }
    Fixture->Allocations[Index] = Info.hAllocation;
    Fixture->Count++;
    return TRUE;
}

static NTSTATUS Offer(const OFFER_FIXTURE *Fixture, ULONG First, ULONG Count)
{
    D3DKMT_OFFERALLOCATIONS Request = {0};

    Request.hDevice = Fixture->Device;
    Request.HandleList = &Fixture->Allocations[First];
    Request.NumAllocations = Count;
    Request.Priority = D3DKMT_OFFER_PRIORITY_NORMAL;
    return ENTRY(PFND3DKMT_OFFERALLOCATIONS, "D3DKMTOfferAllocations")(&Request);
}

static NTSTATUS Reclaim(const OFFER_FIXTURE *Fixture, ULONG First, ULONG Count, D3DDDI_RECLAIM_RESULT *Results)
{
    D3DKMT_RECLAIMALLOCATIONS2 Request = {0};
    NTSTATUS Status;

    Request.hPagingQueue = Fixture->PagingQueue;
    Request.HandleList = &Fixture->Allocations[First];
    Request.NumAllocations = Count;
    Request.pResults = Results;
    Status = ENTRY(PFND3DKMT_RECLAIMALLOCATIONS2, "D3DKMTReclaimAllocations2")(&Request);
    return Status == STATUS_PENDING ? STATUS_SUCCESS : Status;
}

static void TestOldReclaim(const OFFER_FIXTURE *Fixture)
{
    D3DKMT_RECLAIMALLOCATIONS Request = {0};
    BOOL Discarded = UNSET;
    NTSTATUS Status;

    Request.hDevice = Fixture->Device;
    Request.HandleList = Fixture->Allocations;
    Request.pDiscarded = &Discarded;
    Request.NumAllocations = 1;
    Status = ENTRY(PFND3DKMT_RECLAIMALLOCATIONS, "D3DKMTReclaimAllocations")(&Request);
    trace("D3DKMTReclaimAllocations without an offer: %#lx\n", Status);
    ok(!NT_SUCCESS(Status) && Status != STATUS_INVALID_PARAMETER, "D3DKMTReclaimAllocations: %#lx\n", Status);
    ok(Discarded == UNSET, "D3DKMTReclaimAllocations: a result %#x after the refusal\n", Discarded);
}

/* An offer succeeds only for an allocation that is not offered */
static ULONG TakeState(const OFFER_FIXTURE *Fixture)
{
    D3DDDI_RECLAIM_RESULT Result;
    NTSTATUS Status;
    ULONG State = 0;
    ULONG Index;

    for (Index = 0; Index < ALLOCATIONS; ++Index)
    {
        if (!NT_SUCCESS(Offer(Fixture, Index, 1)))
            State |= 1 << Index;
        Status = Reclaim(Fixture, Index, 1, &Result);
        ok(Status == STATUS_SUCCESS, "reclaiming allocation %lu: %#lx\n", Index, Status);
    }
    return State;
}

static void SetState(const OFFER_FIXTURE *Fixture, ULONG State)
{
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < ALLOCATIONS; ++Index)
    {
        if (!(State & (1 << Index)))
            continue;
        Status = Offer(Fixture, Index, 1);
        ok(Status == STATUS_SUCCESS, "offering allocation %lu: %#lx\n", Index, Status);
    }
}

/* Bit n of a state: allocation n is offered */
static const struct
{
    ULONG State;
    NTSTATUS Offer;
    ULONG Offered;
    NTSTATUS Reclaim;
    ULONG Reclaimed;
} Batches[] =
{
    { 0, STATUS_SUCCESS, 3, STATUS_INVALID_PARAMETER, 0 },
    { 1, STATUS_INVALID_PARAMETER, 1, STATUS_INVALID_PARAMETER, 0 },
    { 2, STATUS_INVALID_PARAMETER, 3, STATUS_INVALID_PARAMETER, 2 },
    { 3, STATUS_INVALID_PARAMETER, 3, STATUS_SUCCESS, 0 },
};

static void TestStates(const OFFER_FIXTURE *Fixture)
{
    NTSTATUS Status;
    ULONG Index;
    ULONG State;

    for (Index = 0; Index < ARRAYSIZE(Batches); ++Index)
    {
        D3DDDI_RECLAIM_RESULT Results[ALLOCATIONS] = { (D3DDDI_RECLAIM_RESULT)UNSET, (D3DDDI_RECLAIM_RESULT)UNSET };

        SetState(Fixture, Batches[Index].State);
        Status = Offer(Fixture, 0, ALLOCATIONS);
        ok(Status == Batches[Index].Offer, "state %lu: D3DKMTOfferAllocations: %#lx\n", Batches[Index].State, Status);
        State = TakeState(Fixture);
        ok(State == Batches[Index].Offered, "state %lu became %lu after an offer\n", Batches[Index].State, State);

        SetState(Fixture, Batches[Index].State);
        Status = Reclaim(Fixture, 0, ALLOCATIONS, Results);
        ok(Status == Batches[Index].Reclaim, "state %lu: D3DKMTReclaimAllocations2: %#lx\n", Batches[Index].State, Status);
        if (NT_SUCCESS(Status))
            ok(Results[0] == D3DDDI_RECLAIM_RESULT_OK && Results[1] == D3DDDI_RECLAIM_RESULT_OK, "state %lu: results %#x, %#x\n",
               Batches[Index].State, Results[0], Results[1]);
        else
            ok((UINT)Results[1] == UNSET, "state %lu: a result %#x after the refusal\n", Batches[Index].State, Results[1]);
        State = TakeState(Fixture);
        ok(State == Batches[Index].Reclaimed, "state %lu became %lu after a reclaim\n", Batches[Index].State, State);
    }
}

static BOOL TestAdapter(D3DKMT_HANDLE Adapter)
{
    D3DKMT_CREATEPAGINGQUEUE Queue = {0};
    D3DKMT_CREATEDEVICE Create = {0};
    OFFER_FIXTURE Fixture = {0};
    BOOL Tested = FALSE;
    NTSTATUS Status;
    ULONG Index;

    Create.hAdapter = Adapter;
    Status = D3DKMTCreateDevice(&Create);
    ok(Status == STATUS_SUCCESS, "D3DKMTCreateDevice: %#lx\n", Status);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Fixture.Device = Queue.hDevice = Create.hDevice;
    Queue.Priority = D3DDDI_PAGINGQUEUE_PRIORITY_NORMAL;
    Status = D3DKMTCreatePagingQueue(&Queue);
    ok(Status == STATUS_SUCCESS, "D3DKMTCreatePagingQueue: %#lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        D3DDDI_DESTROYPAGINGQUEUE DestroyQueue = { Queue.hPagingQueue };

        Fixture.PagingQueue = Queue.hPagingQueue;
        if (CreateMemory(&Fixture, 0) && CreateMemory(&Fixture, 1))
        {
            TestStates(&Fixture);
            TestOldReclaim(&Fixture);
            ok(TakeState(&Fixture) == 0, "D3DKMTReclaimAllocations changed a state\n");
            Tested = TRUE;
        }
        if (Fixture.Count)
        {
            D3DKMT_DESTROYALLOCATION Destroy = {0};

            Destroy.hDevice = Fixture.Device;
            Destroy.phAllocationList = Fixture.Allocations;
            Destroy.AllocationCount = Fixture.Count;
            Status = D3DKMTDestroyAllocation(&Destroy);
            ok(Status == STATUS_SUCCESS, "D3DKMTDestroyAllocation: %#lx\n", Status);
        }
        Status = D3DKMTDestroyPagingQueue(&DestroyQueue);
        ok(Status == STATUS_SUCCESS, "D3DKMTDestroyPagingQueue: %#lx\n", Status);
    }
    {
        D3DKMT_DESTROYDEVICE Destroy = { Fixture.Device };

        Status = D3DKMTDestroyDevice(&Destroy);
        ok(Status == STATUS_SUCCESS, "D3DKMTDestroyDevice: %#lx\n", Status);
    }
    for (Index = 0; Index < ALLOCATIONS; ++Index)
    {
        if (Fixture.Memory[Index])
            VirtualFree(Fixture.Memory[Index], 0, MEM_RELEASE);
    }
    return Tested;
}

START_TEST(offer_state)
{
    D3DKMT_ADAPTERINFO Adapters[16];
    D3DKMT_ENUMADAPTERS2 List = {0};
    ULONG Tested = 0;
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
        Tested += TestAdapter(Adapters[Index].hAdapter);
        Status = D3DKMTCloseAdapter(&Close);
        ok(Status == STATUS_SUCCESS, "D3DKMTCloseAdapter: %#lx\n", Status);
    }
    ok(Tested != 0, "no adapter gave allocations\n");
}
