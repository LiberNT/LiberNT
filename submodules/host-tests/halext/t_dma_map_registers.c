/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Map register pool of the x86 HAL: growth, parked requests and their adapters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hal/halx86/generic/dma.c"
#include <hostrt.h>

/* A failed step leaves nothing for the next ones to check */
#define REQUIRE(e) do { BOOLEAN Passed = !!(e); HOST_CHECK_MSG(Passed, "%s", #e); if (!Passed) exit(HOST_CHECK_DONE()); } while (0)

static BOOLEAN NoMemory;
static ULONG NextPhysical = 0x1000000;
static PWORK_QUEUE_ITEM Work[8];
static ULONG WorkCount;
static ADAPTER_OBJECT FreedMaster;
static PADAPTER_OBJECT Thief;
static ULONG Stolen = MAXULONG;

VOID NTAPI ExQueueWorkItem(PWORK_QUEUE_ITEM Item, WORK_QUEUE_TYPE QueueType)
{
    REQUIRE(WorkCount < 8);
    Work[WorkCount++] = Item;
}

KIRQL KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK Lock)
{
    KIRQL OldIrql = KfRaiseIrql(DISPATCH_LEVEL);

    REQUIRE(Lock != &FreedMaster.SpinLock);
    KeAcquireSpinLockAtDpcLevel(Lock);
    return OldIrql;
}

/* Another processor takes the first free pair as soon as the pool lock is free */
VOID KeReleaseSpinLock(PKSPIN_LOCK Lock, KIRQL OldIrql)
{
    if (Thief && Stolen == MAXULONG)
        Stolen = RtlFindClearBitsAndSet(Thief->MapRegisters, 2, 0);
    KeReleaseSpinLockFromDpcLevel(Lock);
    KeLowerIrql(OldIrql);
}

static struct
{
    char *Virtual;
    ULONG Bytes, Physical;
} Blocks[1024];
static ULONG BlockCount;

PVOID NTAPI MmAllocateContiguousMemorySpecifyCache(SIZE_T Bytes, PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High,
                                                   PHYSICAL_ADDRESS Boundary, MEMORY_CACHING_TYPE CacheType)
{
    REQUIRE(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    REQUIRE(Low.QuadPart <= High.QuadPart);
    REQUIRE(BlockCount < 1024);
    if (NoMemory)
        return NULL;
    Blocks[BlockCount].Virtual = aligned_alloc(PAGE_SIZE, Bytes);
    Blocks[BlockCount].Bytes = Bytes;
    Blocks[BlockCount].Physical = NextPhysical;
    NextPhysical += Bytes + 0x5000;
    return Blocks[BlockCount++].Virtual;
}

PHYSICAL_ADDRESS NTAPI MmGetPhysicalAddress(PVOID Virtual)
{
    PHYSICAL_ADDRESS Physical;
    ULONG i;

    Physical.QuadPart = 0;
    for (i = 0; i < BlockCount; i++)
    {
        if ((char *)Virtual >= Blocks[i].Virtual && (char *)Virtual < Blocks[i].Virtual + Blocks[i].Bytes)
            Physical.QuadPart = Blocks[i].Physical + ((char *)Virtual - Blocks[i].Virtual);
    }
    REQUIRE(Physical.QuadPart != 0);
    return Physical;
}

/* Another processor grows the same pool while this one maps the reserved buffer */
static ULONG ReservedMaps;
static PADAPTER_OBJECT OtherGrower;
PVOID NTAPI MmMapIoSpace(PHYSICAL_ADDRESS Physical, SIZE_T Bytes, MEMORY_CACHING_TYPE CacheType)
{
    PADAPTER_OBJECT Other = OtherGrower;

    ReservedMaps++;
    OtherGrower = NULL;
    if (Other)
        REQUIRE(HalpGrowMapBuffers(Other, (ULONG)Bytes));
    REQUIRE(BlockCount < 1024);
    Blocks[BlockCount].Virtual = aligned_alloc(PAGE_SIZE, Bytes);
    Blocks[BlockCount].Bytes = Bytes;
    Blocks[BlockCount].Physical = Physical.LowPart;
    return Blocks[BlockCount++].Virtual;
}

#define REGISTERS 2
static ADAPTER_OBJECT Adapter;
static WAIT_CONTEXT_BLOCK Wcb;
static PVOID Bases[1024];
static ULONG Callbacks;
static IO_ALLOCATION_ACTION Action = DeallocateObjectKeepRegisters;

static IO_ALLOCATION_ACTION NTAPI Callback(PDEVICE_OBJECT Device, PIRP Irp, PVOID MapRegisterBase, PVOID Context)
{
    REQUIRE(KeGetCurrentIrql() == DISPATCH_LEVEL);
    *(PVOID *)Context = MapRegisterBase;
    Callbacks++;
    return Action;
}

static void InitializeAdapter(PADAPTER_OBJECT Child, PADAPTER_OBJECT Master)
{
    memset(Child, 0, sizeof(*Child));
    Child->MasterAdapter = Master;
    Child->NeedsMapRegisters = Child->MasterDevice = TRUE;
    Child->Dma32BitAddresses = Child->Dma64BitAddresses = TRUE;
    Child->MapRegistersPerChannel = REGISTERS;
    KeInitializeDeviceQueue(&Child->ChannelWaitQueue);
}

static BOOLEAN Request(PADAPTER_OBJECT Child, PWAIT_CONTEXT_BLOCK Block, PVOID *Base)
{
    ULONG Before = Callbacks;

    Block->DeviceContext = Base;
    REQUIRE(HalAllocateAdapterChannel(Child, Block, REGISTERS, Callback) == STATUS_SUCCESS);
    REQUIRE(KeGetCurrentIrql() == DISPATCH_LEVEL);
    return Callbacks == Before + 1;
}

static ULONG FreeRegisters(PADAPTER_OBJECT Master)
{
    ULONG Bit, Count = 0;

    for (Bit = 0; Bit < Master->MapRegisters->SizeOfBitMap; Bit++)
        Count += !RtlTestBit(Master->MapRegisters, Bit);
    return Count;
}

static void RunWorkers(void)
{
    while (WorkCount)
    {
        PWORK_QUEUE_ITEM Item = Work[--WorkCount];

        KfLowerIrql(PASSIVE_LEVEL);
        Item->WorkerRoutine(Item->Parameter);
        REQUIRE(KeGetCurrentIrql() == PASSIVE_LEVEL);
        KfRaiseIrql(DISPATCH_LEVEL);
    }
}

static ULONG FillPool(void)
{
    ULONG Count = 0;

    NoMemory = TRUE;
    while (Request(&Adapter, &Wcb, &Bases[Count]))
        Count++;
    REQUIRE(WorkCount == 1);
    return Count;
}

int main(int argc, char **argv)
{
    PADAPTER_OBJECT Master;
    ULONG i, Round, Count, Pages = 0;

    REQUIRE(argc == 2);
    KeInitializeEvent(&HalpDmaLock, SynchronizationEvent, TRUE);
    Master = HalpDmaAllocateMasterAdapter(TRUE);
    REQUIRE(Master != NULL);
    InitializeAdapter(&Adapter, Master);
    KfRaiseIrql(DISPATCH_LEVEL);

    if (!strcmp(argv[1], "grow"))
    {
        for (Round = 0; Round < 3; Round++)
        {
            Pages = BlockCount;
            Count = Round ? 1024 : 32;
            for (i = 0; i < Count; i++)
                REQUIRE(Request(&Adapter, &Wcb, &Bases[i]));
            for (i = 0; i < Count; i++)
                IoFreeMapRegisters(&Adapter, Bases[i], REGISTERS);
            REQUIRE(WorkCount == 0);
        }
        REQUIRE(Pages == BlockCount);
    }
    else if (!strcmp(argv[1], "parked"))
    {
        Count = FillPool();
        REQUIRE(Count == 8);
        REQUIRE(Callbacks == Count);
        NoMemory = FALSE;
        RunWorkers();
        REQUIRE(Callbacks == Count + 1);
        for (i = 0; i <= Count; i++)
            IoFreeMapRegisters(&Adapter, Bases[i], REGISTERS);
        REQUIRE(FreeRegisters(Master) >= 16 + REGISTERS);
    }
    else if (!strcmp(argv[1], "reserved_buffer"))
    {
        Master = HalpDmaAllocateMasterAdapter(FALSE);
        REQUIRE(Master != NULL && ReservedMaps == 0);
        HalpMapBufferPhysicalAddress.QuadPart = 0x10000;
        HalpMapBufferSize = 0x4000;
        OtherGrower = Master;
        REQUIRE(HalpGrowMapBuffers(Master, 0x4000));
        REQUIRE(ReservedMaps == 1);
        REQUIRE(HalpMapBufferSize == 0);
    }
    else if (!strcmp(argv[1], "adapter_gone"))
    {
        Count = FillPool();
        for (i = 0; i < Count; i++)
            IoFreeMapRegisters(&Adapter, Bases[i], REGISTERS);
        REQUIRE(Callbacks == Count + 1);
        IoFreeMapRegisters(&Adapter, Bases[Count], REGISTERS);
        InitializeAdapter(&FreedMaster, NULL);
        FreedMaster.MapRegisters = Master->MapRegisters;
        FreedMaster.NumberOfMapRegisters = Master->NumberOfMapRegisters;
        FreedMaster.MapRegisterBase = Master->MapRegisterBase;
        InitializeListHead(&FreedMaster.AdapterQueue);
        Adapter.MasterAdapter = &FreedMaster;
        NoMemory = FALSE;
        RunWorkers();
    }
    else
    {
        REQUIRE(!strcmp(argv[1], "free_once"));
        Count = FillPool();
        Action = DeallocateObject;
        Thief = Master;
        IoFreeMapRegisters(&Adapter, Bases[0], REGISTERS);
        REQUIRE(Callbacks == Count + 1);
        REQUIRE(Stolen != MAXULONG);
        REQUIRE(RtlAreBitsSet(Master->MapRegisters, Stolen, REGISTERS));
        REQUIRE(FreeRegisters(Master) == 0);
    }
    return HOST_CHECK_DONE();
}
