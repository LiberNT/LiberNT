/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DMA adapter channels and map registers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hal.h>

#define POOL_GROWTH_PAGES 16
#define RESERVED_BUFFER_LIMIT 0x1000000
#define RESERVED_BUFFER_SIZE 0x10000

static PHYSICAL_ADDRESS HalpReservedBuffer;
static LONG HalpReservedBufferSize;

CODE_SEG("INIT")
VOID
HalpReserveMapBuffers(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    HalpReservedBuffer.QuadPart = HalpAllocPhysicalMemory(LoaderBlock,
                                                          RESERVED_BUFFER_LIMIT,
                                                          BYTES_TO_PAGES(RESERVED_BUFFER_SIZE),
                                                          TRUE);
    if (HalpReservedBuffer.QuadPart)
        HalpReservedBufferSize = RESERVED_BUFFER_SIZE;
}

static
PVOID
HalpMapReservedBuffer(
    _In_ ULONG Size)
{
    LONG Reserved = InterlockedExchange(&HalpReservedBufferSize, 0);
    PVOID Buffer = NULL;

    if (Size <= (ULONG)Reserved)
        Buffer = MmMapIoSpace(HalpReservedBuffer, Size, MmCached);
    if (!Buffer)
        InterlockedCompareExchange(&HalpReservedBufferSize, Reserved, 0);

    return Buffer;
}

static
PVOID
HalpAllocateMapBuffer(
    _In_ PMAP_REGISTER_POOL Pool,
    _In_ ULONG Size)
{
    BOOLEAN LowPool = Pool->HighestAddress < MAXULONG;
    PHYSICAL_ADDRESS Lowest, Highest, Boundary;
    PVOID Buffer;

    Lowest.QuadPart = LowPool ? 0 : 0x1000000;
    Highest.QuadPart = Pool->HighestAddress;
    Boundary.QuadPart = LowPool && Size <= 0x10000 ? 0x10000 : 0;

    Buffer = MmAllocateContiguousNodeMemory(Size, Lowest, Highest, Boundary, PAGE_READWRITE, MM_ANY_NODE_OK);
    if (!Buffer && (Lowest.QuadPart || Boundary.QuadPart))
    {
        Lowest.QuadPart = 0;
        Boundary.QuadPart = 0;
        Buffer = MmAllocateContiguousNodeMemory(Size, Lowest, Highest, Boundary, PAGE_READWRITE, MM_ANY_NODE_OK);
    }

    return Buffer;
}

static
BOOLEAN
HalpAddMapRegisters(
    _Inout_ PMAP_REGISTER_POOL Pool,
    _In_ PUCHAR Buffer,
    _In_ ULONG Pages)
{
    BOOLEAN LowPool = Pool->HighestAddress < MAXULONG;
    PROS_MAP_REGISTER_ENTRY Registers = Pool->Registers;
    PHYSICAL_ADDRESS Address = MmGetPhysicalAddress(Buffer);
    ULONG Next, Index;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Pool->Lock, &OldIrql);

    for (Next = Pool->RegisterCount; Pages; Pages--, Next++)
    {
        if (Next && (Registers[Next - 1].PhysicalAddress.QuadPart + PAGE_SIZE != Address.QuadPart ||
                     (LowPool && !(Address.LowPart & 0xFFFF))))
        {
            Next++;
        }

        if (Next >= Pool->RegistersInUse.SizeOfBitMap)
            break;

        Registers[Next].VirtualAddress = Buffer;
        Registers[Next].PhysicalAddress = Address;
        Buffer += PAGE_SIZE;
        Address.QuadPart += PAGE_SIZE;
    }

    if (Pages)
    {
        RtlZeroMemory(&Registers[Pool->RegisterCount],
                      (Pool->RegistersInUse.SizeOfBitMap - Pool->RegisterCount) * sizeof(*Registers));
    }
    else
    {
        for (Index = Pool->RegisterCount; Index < Next; Index++)
        {
            if (Registers[Index].VirtualAddress)
                RtlClearBit(&Pool->RegistersInUse, Index);
        }
        Pool->RegisterCount = Next;
    }

    KeReleaseSpinLock(&Pool->Lock, OldIrql);
    return !Pages;
}

static
BOOLEAN
HalpGrowPool(
    _Inout_ PMAP_REGISTER_POOL Pool,
    _In_ ULONG Pages)
{
    ULONG Size = Pages << PAGE_SHIFT;
    PVOID Buffer;

    if (Pages > Pool->RegistersInUse.SizeOfBitMap - Pool->RegisterCount)
        return FALSE;

    if (Pool->HighestAddress < MAXULONG)
    {
        Buffer = HalpMapReservedBuffer(Size);
        if (Buffer)
        {
            if (HalpAddMapRegisters(Pool, Buffer, Pages))
                return TRUE;

            MmUnmapIoSpace(Buffer, Size);
            InterlockedExchange(&HalpReservedBufferSize, RESERVED_BUFFER_SIZE);
            return FALSE;
        }
    }

    Buffer = HalpAllocateMapBuffer(Pool, Size);
    if (!Buffer)
        return FALSE;

    if (HalpAddMapRegisters(Pool, Buffer, Pages))
        return TRUE;

    MmFreeContiguousMemory(Buffer);
    return FALSE;
}

static
PVOID
HalpTakeMapRegisters(
    _Inout_ PADAPTER_OBJECT AdapterObject,
    _In_ ULONG NumberOfMapRegisters)
{
    PMAP_REGISTER_POOL Pool = AdapterObject->Pool;
    ULONG Index = RtlFindClearBitsAndSet(&Pool->RegistersInUse, NumberOfMapRegisters, 0);

    if (Index == MAXULONG)
        return NULL;

    Pool->Registers[Index].Counter = 0;
    if (AdapterObject->ScatterGather)
        return &Pool->Registers[Index];

    return (PVOID)((ULONG_PTR)&Pool->Registers[Index] | MAP_BASE_SW_SG);
}

static
PVOID
HalpReserveMapRegisters(
    _Inout_ PADAPTER_OBJECT AdapterObject,
    _In_ ULONG NumberOfMapRegisters,
    _In_ BOOLEAN MayWait)
{
    PMAP_REGISTER_POOL Pool = AdapterObject->Pool;
    PVOID MapRegisterBase = NULL;
    BOOLEAN Grown = TRUE;

    KeAcquireSpinLockAtDpcLevel(&Pool->Lock);
    while (IsListEmpty(&Pool->WaitingAdapters))
    {
        MapRegisterBase = HalpTakeMapRegisters(AdapterObject, NumberOfMapRegisters);
        if (MapRegisterBase || !Grown)
            break;

        KeReleaseSpinLockFromDpcLevel(&Pool->Lock);
        Grown = HalpGrowPool(Pool, max(NumberOfMapRegisters, POOL_GROWTH_PAGES));
        if (!Grown && NumberOfMapRegisters < POOL_GROWTH_PAGES)
            Grown = HalpGrowPool(Pool, NumberOfMapRegisters);
        KeAcquireSpinLockAtDpcLevel(&Pool->Lock);
    }

    if (!MapRegisterBase && MayWait)
    {
        InsertTailList(&Pool->WaitingAdapters, &AdapterObject->PoolEntry);
        AdapterObject->WaitingForRegisters = TRUE;
        if (!Pool->GrowWorkQueued)
        {
            Pool->GrowWorkQueued = TRUE;
            ExQueueWorkItem(&Pool->GrowWorkItem, DelayedWorkQueue);
        }
    }
    KeReleaseSpinLockFromDpcLevel(&Pool->Lock);

    return MapRegisterBase;
}

static
BOOLEAN
HalpRunRequest(
    _Inout_ PADAPTER_OBJECT AdapterObject)
{
    PWAIT_CONTEXT_BLOCK Request = AdapterObject->CurrentWcb;
    IO_ALLOCATION_ACTION Action;

    if (!Request->DeviceRoutine)
        return FALSE;

    Action = ((PDRIVER_CONTROL)Request->DeviceRoutine)(Request->DeviceObject,
                                                       Request->CurrentIrp,
                                                       AdapterObject->MapRegisterBase,
                                                       Request->DeviceContext);
    if (Action == DeallocateObjectKeepRegisters)
        AdapterObject->NumberOfMapRegisters = 0;

    return Action == DeallocateObject || Action == DeallocateObjectKeepRegisters;
}

static
VOID
HalpServeWaitingAdapters(
    _Inout_ PMAP_REGISTER_POOL Pool)
{
    PADAPTER_OBJECT AdapterObject;
    PVOID MapRegisterBase;

    KeAcquireSpinLockAtDpcLevel(&Pool->Lock);
    while (!IsListEmpty(&Pool->WaitingAdapters))
    {
        AdapterObject = CONTAINING_RECORD(Pool->WaitingAdapters.Flink, ADAPTER_OBJECT, PoolEntry);
        MapRegisterBase = HalpTakeMapRegisters(AdapterObject, AdapterObject->NumberOfMapRegisters);
        if (!MapRegisterBase)
            break;

        RemoveEntryList(&AdapterObject->PoolEntry);
        AdapterObject->WaitingForRegisters = FALSE;
        KeReleaseSpinLockFromDpcLevel(&Pool->Lock);

        AdapterObject->MapRegisterBase = MapRegisterBase;
        if (HalpRunRequest(AdapterObject))
            IoFreeAdapterChannel(AdapterObject);

        KeAcquireSpinLockAtDpcLevel(&Pool->Lock);
    }
    KeReleaseSpinLockFromDpcLevel(&Pool->Lock);
}

static
VOID
NTAPI
HalpGrowPoolWorker(
    _In_ PVOID Context)
{
    PMAP_REGISTER_POOL Pool = Context;
    BOOLEAN Grown;
    ULONG Needed;
    KIRQL OldIrql;

    do
    {
        KeAcquireSpinLock(&Pool->Lock, &OldIrql);
        Pool->GrowWorkQueued = FALSE;
        Needed = 0;
        if (!IsListEmpty(&Pool->WaitingAdapters))
            Needed = CONTAINING_RECORD(Pool->WaitingAdapters.Flink, ADAPTER_OBJECT, PoolEntry)->NumberOfMapRegisters;
        KeReleaseSpinLock(&Pool->Lock, OldIrql);

        Grown = Needed && (HalpGrowPool(Pool, Needed + POOL_GROWTH_PAGES) || HalpGrowPool(Pool, Needed));

        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        HalpServeWaitingAdapters(Pool);
        KeLowerIrql(OldIrql);
    } while (Grown);
}

CODE_SEG("INIT")
PMAP_REGISTER_POOL
HalpCreateMapRegisterPool(
    _In_ ULONGLONG HighestAddress,
    _In_ ULONG MaximumRegisters)
{
    ULONG RegistersOffset = sizeof(MAP_REGISTER_POOL) + ALIGN_UP_BY(MaximumRegisters, 64) / 8;
    PMAP_REGISTER_POOL Pool;

    Pool = ExAllocatePool2(POOL_FLAG_NON_PAGED,
                           RegistersOffset + MaximumRegisters * sizeof(ROS_MAP_REGISTER_ENTRY),
                           TAG_DMA);
    if (!Pool)
        return NULL;

    KeInitializeSpinLock(&Pool->Lock);
    InitializeListHead(&Pool->WaitingAdapters);
    ExInitializeWorkItem(&Pool->GrowWorkItem, HalpGrowPoolWorker, Pool);
    RtlInitializeBitMap(&Pool->RegistersInUse, (PULONG)(Pool + 1), MaximumRegisters);
    RtlSetAllBits(&Pool->RegistersInUse);
    Pool->Registers = (PROS_MAP_REGISTER_ENTRY)((PUCHAR)Pool + RegistersOffset);
    Pool->HighestAddress = HighestAddress;

    if (!HalpGrowPool(Pool, POOL_GROWTH_PAGES))
    {
        ExFreePoolWithTag(Pool, TAG_DMA);
        return NULL;
    }

    return Pool;
}

static
BOOLEAN
HalpPrepareRequest(
    _Inout_ PADAPTER_OBJECT AdapterObject,
    _In_ PWAIT_CONTEXT_BLOCK Request,
    _In_ BOOLEAN MayWait)
{
    PVOID MapRegisterBase = NULL;

    AdapterObject->CurrentWcb = Request;
    AdapterObject->NumberOfMapRegisters = AdapterObject->NeedsMapRegisters ? Request->NumberOfMapRegisters : 0;
    if (AdapterObject->NumberOfMapRegisters)
    {
        MapRegisterBase = HalpReserveMapRegisters(AdapterObject, AdapterObject->NumberOfMapRegisters, MayWait);
        if (!MapRegisterBase)
            return FALSE;
    }

    AdapterObject->MapRegisterBase = MapRegisterBase;
    return TRUE;
}

static
PWAIT_CONTEXT_BLOCK
HalpNextChannelRequest(
    _Inout_ PADAPTER_OBJECT AdapterObject)
{
    PWAIT_CONTEXT_BLOCK Request = NULL;

    KeAcquireSpinLockAtDpcLevel(&AdapterObject->ChannelLock);
    if (IsListEmpty(&AdapterObject->ChannelRequests))
    {
        AdapterObject->ChannelBusy = FALSE;
    }
    else
    {
        Request = CONTAINING_RECORD(RemoveHeadList(&AdapterObject->ChannelRequests),
                                    WAIT_CONTEXT_BLOCK,
                                    WaitQueueEntry.DeviceListEntry);
    }
    KeReleaseSpinLockFromDpcLevel(&AdapterObject->ChannelLock);

    return Request;
}

NTSTATUS
HalpRequestChannel(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PWAIT_CONTEXT_BLOCK Request,
    _In_ BOOLEAN MayWait,
    _Out_opt_ PVOID *MapRegisterBase)
{
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Acquired;
    KIRQL OldIrql;

    if (AdapterObject->NeedsMapRegisters && Request->NumberOfMapRegisters > AdapterObject->MapRegistersPerChannel)
        return STATUS_INSUFFICIENT_RESOURCES;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);

    KeAcquireSpinLockAtDpcLevel(&AdapterObject->ChannelLock);
    Acquired = !AdapterObject->ChannelBusy;
    if (Acquired)
        AdapterObject->ChannelBusy = TRUE;
    else if (MayWait)
        InsertTailList(&AdapterObject->ChannelRequests, &Request->WaitQueueEntry.DeviceListEntry);
    else
        Status = STATUS_INSUFFICIENT_RESOURCES;
    KeReleaseSpinLockFromDpcLevel(&AdapterObject->ChannelLock);

    if (Acquired)
    {
        if (HalpPrepareRequest(AdapterObject, Request, MayWait))
        {
            if (MapRegisterBase)
                *MapRegisterBase = AdapterObject->MapRegisterBase;
            if (HalpRunRequest(AdapterObject))
                IoFreeAdapterChannel(AdapterObject);
        }
        else if (!MayWait)
        {
            AdapterObject->NumberOfMapRegisters = 0;
            IoFreeAdapterChannel(AdapterObject);
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
    }

    KeLowerIrql(OldIrql);
    return Status;
}

BOOLEAN
HalpWithdrawChannelRequest(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PWAIT_CONTEXT_BLOCK Request)
{
    PMAP_REGISTER_POOL Pool = AdapterObject->Pool;
    BOOLEAN Withdrawn = FALSE, Parked = FALSE;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);

    KeAcquireSpinLockAtDpcLevel(&AdapterObject->ChannelLock);
    for (Entry = AdapterObject->ChannelRequests.Flink;
         Entry != &AdapterObject->ChannelRequests && !Withdrawn;
         Entry = Entry->Flink)
    {
        Withdrawn = Entry == &Request->WaitQueueEntry.DeviceListEntry;
    }
    if (Withdrawn)
        RemoveEntryList(&Request->WaitQueueEntry.DeviceListEntry);
    KeReleaseSpinLockFromDpcLevel(&AdapterObject->ChannelLock);

    if (!Withdrawn && Pool)
    {
        KeAcquireSpinLockAtDpcLevel(&Pool->Lock);
        Parked = AdapterObject->WaitingForRegisters && AdapterObject->CurrentWcb == Request;
        if (Parked)
        {
            RemoveEntryList(&AdapterObject->PoolEntry);
            AdapterObject->WaitingForRegisters = FALSE;
        }
        KeReleaseSpinLockFromDpcLevel(&Pool->Lock);
    }

    if (Parked)
    {
        AdapterObject->NumberOfMapRegisters = 0;
        IoFreeAdapterChannel(AdapterObject);
    }

    KeLowerIrql(OldIrql);
    return Withdrawn || Parked;
}

NTSTATUS
NTAPI
HalAllocateAdapterChannel(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PWAIT_CONTEXT_BLOCK Wcb,
    _In_ ULONG NumberOfMapRegisters,
    _In_ PDRIVER_CONTROL ExecutionRoutine)
{
    Wcb->DeviceRoutine = ExecutionRoutine;
    Wcb->NumberOfMapRegisters = NumberOfMapRegisters;

    return HalpRequestChannel(AdapterObject, Wcb, TRUE, NULL);
}

VOID
NTAPI
IoFreeAdapterChannel(
    _In_ PADAPTER_OBJECT AdapterObject)
{
    PWAIT_CONTEXT_BLOCK Request;
    KIRQL OldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);

    do
    {
        if (AdapterObject->NumberOfMapRegisters)
        {
            IoFreeMapRegisters(AdapterObject, AdapterObject->MapRegisterBase, AdapterObject->NumberOfMapRegisters);
            AdapterObject->NumberOfMapRegisters = 0;
        }

        Request = HalpNextChannelRequest(AdapterObject);
    } while (Request && HalpPrepareRequest(AdapterObject, Request, TRUE) && HalpRunRequest(AdapterObject));

    KeLowerIrql(OldIrql);
}

VOID
NTAPI
IoFreeMapRegisters(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PVOID MapRegisterBase,
    _In_ ULONG NumberOfMapRegisters)
{
    PMAP_REGISTER_POOL Pool = AdapterObject->Pool;
    PROS_MAP_REGISTER_ENTRY Registers;
    ULONG Index;
    KIRQL OldIrql;

    if (!MapRegisterBase || !NumberOfMapRegisters)
        return;

    Registers = (PROS_MAP_REGISTER_ENTRY)((ULONG_PTR)MapRegisterBase & ~(ULONG_PTR)MAP_BASE_SW_SG);
    Index = (ULONG)(Registers - Pool->Registers);

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);

    KeAcquireSpinLockAtDpcLevel(&Pool->Lock);
    ASSERT(Index < Pool->RegisterCount && NumberOfMapRegisters <= Pool->RegisterCount - Index);
    ASSERT(RtlAreBitsSet(&Pool->RegistersInUse, Index, NumberOfMapRegisters));
    RtlClearBits(&Pool->RegistersInUse, Index, NumberOfMapRegisters);
    KeReleaseSpinLockFromDpcLevel(&Pool->Lock);

    HalpServeWaitingAdapters(Pool);

    KeLowerIrql(OldIrql);
}

static
PVOID
HalpAllocateDumpRegisters(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ ULONG NumberOfMapRegisters)
{
    PVOID MapRegisterBase;
    KIRQL OldIrql;

    if (KeGetCurrentIrql() > DISPATCH_LEVEL)
        return HalpTakeMapRegisters(AdapterObject, NumberOfMapRegisters);

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    MapRegisterBase = HalpReserveMapRegisters(AdapterObject, NumberOfMapRegisters, FALSE);
    KeLowerIrql(OldIrql);

    return MapRegisterBase;
}

PVOID
NTAPI
HalAllocateCrashDumpRegisters(
    _In_ PADAPTER_OBJECT AdapterObject,
    _Inout_ PULONG NumberOfMapRegisters)
{
    PVOID MapRegisterBase = NULL;

    if (!AdapterObject->NeedsMapRegisters)
        return NULL;

    if (*NumberOfMapRegisters && *NumberOfMapRegisters <= AdapterObject->MapRegistersPerChannel)
        MapRegisterBase = HalpAllocateDumpRegisters(AdapterObject, *NumberOfMapRegisters);
    if (!MapRegisterBase)
        *NumberOfMapRegisters = 0;

    return MapRegisterBase;
}

NTSTATUS
NTAPI
HalDmaAllocateCrashDumpRegistersEx(
    _In_ PADAPTER_OBJECT Adapter,
    _In_ ULONG NumberOfMapRegisters,
    _In_ HAL_DMA_CRASH_DUMP_REGISTER_TYPE Type,
    _Out_ PVOID *MapRegisterBase,
    _Out_ PULONG MapRegistersAvailable)
{
    PDUMP_REGISTER_SET Set;
    PVOID Registers;

    if (!Adapter || !NumberOfMapRegisters || !MapRegisterBase || !MapRegistersAvailable ||
        (ULONG)Type >= HalDmaCrashDumpRegisterSetMax)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Set = &Adapter->DumpRegisters[Type];
    if (Adapter->NeedsMapRegisters && NumberOfMapRegisters > Set->NumberOfMapRegisters)
    {
        if (NumberOfMapRegisters > Adapter->MapRegistersPerChannel)
            return STATUS_INVALID_PARAMETER;

        Registers = HalpAllocateDumpRegisters(Adapter, NumberOfMapRegisters);
        if (!Registers)
            return STATUS_INSUFFICIENT_RESOURCES;

        /* TODO: the registers of a smaller set stay reserved, its earlier users may still hold them */
        Set->MapRegisterBase = Registers;
        Set->NumberOfMapRegisters = NumberOfMapRegisters;
    }

    Set->UseCount++;
    *MapRegisterBase = Set->MapRegisterBase;
    *MapRegistersAvailable = NumberOfMapRegisters;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
HalDmaFreeCrashDumpRegistersEx(
    _In_ PADAPTER_OBJECT Adapter,
    _In_ HAL_DMA_CRASH_DUMP_REGISTER_TYPE Type)
{
    PDUMP_REGISTER_SET Set;

    if (!Adapter || (ULONG)Type >= HalDmaCrashDumpRegisterSetMax)
        return STATUS_INVALID_PARAMETER;

    Set = &Adapter->DumpRegisters[Type];
    if (!Set->UseCount)
        return STATUS_UNSUCCESSFUL;

    Set->UseCount--;
    if (!Set->UseCount)
    {
        IoFreeMapRegisters(Adapter, Set->MapRegisterBase, Set->NumberOfMapRegisters);
        RtlZeroMemory(Set, sizeof(*Set));
    }

    return STATUS_SUCCESS;
}
