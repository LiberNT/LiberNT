/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Map register pool of the x86 HAL: growth, parked requests and their adapters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../hal/dmastubs.h"

/* A failed step leaves nothing for the next ones to check */
#define REQUIRE(e) do { BOOLEAN Passed = !!(e); HOST_CHECK_MSG(Passed, "%s", #e); if (!Passed) exit(HOST_CHECK_DONE()); } while (0)

#define REGISTERS 2

static PDMA_ADAPTER Adapter, Other;
static PMAP_REGISTER_POOL Pool;
static WAIT_CONTEXT_BLOCK Wcb, OtherWcb;
static PVOID Bases[1024], OtherBase;
static ULONG Callbacks;
static IO_ALLOCATION_ACTION Action = DeallocateObjectKeepRegisters;

static IO_ALLOCATION_ACTION NTAPI Callback(PDEVICE_OBJECT Device, PIRP Irp, PVOID MapRegisterBase, PVOID Context)
{
    REQUIRE(KeGetCurrentIrql() == DISPATCH_LEVEL);
    *(PVOID *)Context = MapRegisterBase;
    Callbacks++;
    return Action;
}

static BOOLEAN Request(PVOID *Base)
{
    ULONG Before = Callbacks;

    Wcb.DeviceContext = Base;
    REQUIRE(HalAllocateAdapterChannel((PADAPTER_OBJECT)Adapter, &Wcb, REGISTERS, Callback) == STATUS_SUCCESS);
    REQUIRE(KeGetCurrentIrql() == DISPATCH_LEVEL);
    return Callbacks == Before + 1;
}

static void FreeBase(PVOID Base)
{
    Adapter->DmaOperations->FreeMapRegisters(Adapter, Base, REGISTERS);
}

/* Another processor takes a pair as soon as the lock of the pool is free */
static IO_ALLOCATION_ACTION NTAPI Keep(PDEVICE_OBJECT Device, PIRP Irp, PVOID MapRegisterBase, PVOID Context)
{
    OtherBase = MapRegisterBase;
    return DeallocateObjectKeepRegisters;
}

static void Steal(void)
{
    REQUIRE(HalAllocateAdapterChannel((PADAPTER_OBJECT)Other, &OtherWcb, REGISTERS, Keep) == STATUS_SUCCESS);
}

/* Another processor grows the same pool while this one maps the reserved buffer */
static void GrowToo(void)
{
    REQUIRE(HalpGrowPool(Pool, 4));
}

static void RunWorkers(void)
{
    KeLowerIrql(PASSIVE_LEVEL);
    HostRunWorkItems();
    REQUIRE(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KfRaiseIrql(DISPATCH_LEVEL);
}

static ULONG FillPool(void)
{
    ULONG Count = 0;

    ContiguousFailAfter = 0;
    while (Request(&Bases[Count]))
        Count++;
    REQUIRE(HostQueuedWorkItems() == 1);
    return Count;
}

int main(int argc, char **argv)
{
    ULONG i, Round, Count, Buffers = 0;

    REQUIRE(argc == 2);
    LoaderBuffer = 0x40000;
    HalpReserveMapBuffers(NULL);
    IoMappingFails = TRUE;
    InitializeDma();
    IoMappingFails = FALSE;
    Adapter = GetAdapter(MasterDescription(32, FALSE, PAGE_SIZE), NULL);
    Other = GetAdapter(MasterDescription(32, FALSE, PAGE_SIZE), NULL);
    REQUIRE(Adapter != NULL && Other != NULL);
    Pool = ((PADAPTER_OBJECT)Adapter)->Pool;
    KfRaiseIrql(DISPATCH_LEVEL);

    if (!strcmp(argv[1], "grow"))
    {
        for (Round = 0; Round < 3; Round++)
        {
            Buffers = ContiguousBlocks();
            Count = Round ? 1024 : 32;
            for (i = 0; i < Count; i++)
                REQUIRE(Request(&Bases[i]));
            for (i = 0; i < Count; i++)
                FreeBase(Bases[i]);
            REQUIRE(HostQueuedWorkItems() == 0);
        }
        REQUIRE(Buffers == ContiguousBlocks());
    }
    else if (!strcmp(argv[1], "parked"))
    {
        Count = FillPool();
        REQUIRE(Count == 8);
        REQUIRE(Callbacks == Count);
        ContiguousFailAfter = -1;
        RunWorkers();
        REQUIRE(Callbacks == Count + 1);
        for (i = 0; i <= Count; i++)
            FreeBase(Bases[i]);
        REQUIRE(RtlNumberOfClearBits(&Pool->RegistersInUse) >= 16 + REGISTERS);
    }
    else if (!strcmp(argv[1], "reserved_buffer"))
    {
        Adapter = GetAdapter(MasterDescription(24, FALSE, PAGE_SIZE), NULL);
        REQUIRE(Adapter != NULL && IoMappings == 0);
        Pool = ((PADAPTER_OBJECT)Adapter)->Pool;
        Count = RtlNumberOfClearBits(&Pool->RegistersInUse);
        OnIoMapping = GrowToo;
        REQUIRE(HalpGrowPool(Pool, 4));
        REQUIRE(OnIoMapping == NULL);
        REQUIRE(IoMappings == 1);
        REQUIRE(HalpReservedBufferSize == 0);
        REQUIRE(RtlNumberOfClearBits(&Pool->RegistersInUse) == Count + 8);
    }
    else if (!strcmp(argv[1], "adapter_gone"))
    {
        Count = FillPool();
        for (i = 0; i < Count; i++)
            FreeBase(Bases[i]);
        REQUIRE(Callbacks == Count + 1);
        FreeBase(Bases[Count]);
        Count = LiveObjects();
        Adapter->DmaOperations->PutDmaAdapter(Adapter);
        REQUIRE(LiveObjects() == Count - 1);
        ContiguousFailAfter = -1;
        RunWorkers();
        REQUIRE(IsListEmpty(&Pool->WaitingAdapters));
    }
    else
    {
        REQUIRE(!strcmp(argv[1], "free_once"));
        Count = FillPool();
        Action = DeallocateObject;
        OnLockReleased = Steal;
        FreeBase(Bases[0]);
        REQUIRE(Callbacks == Count + 1);
        REQUIRE(OtherBase != NULL);
        REQUIRE(RtlNumberOfClearBits(&Pool->RegistersInUse) == 0);
    }
    return HOST_CHECK_DONE();
}
