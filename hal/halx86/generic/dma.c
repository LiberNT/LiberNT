/*
 *
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS kernel
 * FILE:            hal/halx86/generic/dma.c
 * PURPOSE:         DMA functions
 * PROGRAMMERS:     David Welch (welch@mcmail.com)
 *                  Filip Navara (navaraf@reactos.com)
 * UPDATE HISTORY:
 *                  Created 22/05/98
 */

/**
 * @page DMA Implementation Notes
 *
 * Concepts:
 *
 * - Map register
 *
 *   Abstract encapsulation of physically contiguous buffer that resides
 *   in memory accessible by both the DMA device / controller and the system.
 *   The map registers are allocated and distributed on demand and are
 *   scarce resource.
 *
 *   The actual use of map registers is to allow transfers from/to buffer
 *   located in physical memory at address inaccessible by the DMA device /
 *   controller directly. For such transfers the map register buffers
 *   are used as intermediate data storage.
 *
 * - Master adapter
 *
 *   A container for map registers (typically corresponding to one physical
 *   bus connection type). There can be master adapters for 24-bit address
 *   ranges, 32-bit address ranges, etc. Every time a new DMA adapter is
 *   created it's associated with a corresponding master adapter that
 *   is used for any map register allocation requests.
 *
 * - Bus-master / Slave DMA
 *
 *   Slave DMA is term used for DMA transfers done by the system (E)ISA
 *   controller as opposed to transfers mastered by the device itself
 *   (hence the name).
 *
 *   For slave DMA special care is taken to actually access the system
 *   controller and handle the transfers. The relevant code is in
 *   HalpDmaInitializeEisaAdapter, HalReadDmaCounter, IoFlushAdapterBuffers
 *   and IoMapTransfer.
 *
 * Implementation:
 *
 * - Allocation of map registers
 *
 *   Initial set of map registers is allocated on the system start to
 *   ensure that low memory won't get filled up later. Additional map
 *   registers are allocated as needed by HalpGrowMapBuffers. This
 *   routine is called on two places:
 *
 *   - HalGetAdapter, since we're at PASSIVE_LEVEL and it's known that
 *     more map registers will probably be needed.
 *   - HalpReserveMapRegisters, at DISPATCH_LEVEL, when no more map registers
 *     are free. If that fails, HalpGrowMapBufferWorker tries again at
 *     PASSIVE_LEVEL.
 *
 *   Note that even if no more map registers can be allocated it's not
 *   the end of the world. The adapters waiting for free map registers
 *   are queued in the master adapter's queue and once one driver hands
 *   back it's map registers (using IoFreeMapRegisters or indirectly using
 *   the execution routine callback in IoAllocateAdapterChannel) the
 *   queue gets processed and the map registers are reassigned.
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include <hal.h>
#include <dmasg.h>

#define ISA_DMA_LIMIT 0xFFFFFFULL
#define LOW_POOL_REGISTERS 64
#define HIGH_POOL_REGISTERS 0x2000
#define MAXIMUM_MAP_REGISTERS 16

static DMA_OPERATIONS HalpDmaOperations;
static PMAP_REGISTER_POOL HalpLowPool;
static PMAP_REGISTER_POOL HalpHighPool;
static PADAPTER_OBJECT HalpSystemAdapters[SYSTEM_DMA_CHANNELS];
static KEVENT HalpSystemAdapterLock;

static
ULONGLONG
HalpGetHighestRamAddress(VOID)
{
    static ULONGLONG HighestAddress;
    PPHYSICAL_MEMORY_RANGE Ranges, Range;
    ULONGLONG Highest = 0;

    if (HighestAddress)
        return HighestAddress;

    Ranges = MmGetPhysicalMemoryRanges();
    if (!Ranges)
        return MAXULONGLONG;

    for (Range = Ranges; Range->NumberOfBytes.QuadPart; Range++)
        Highest = max(Highest, (ULONGLONG)(Range->BaseAddress.QuadPart + Range->NumberOfBytes.QuadPart - 1));
    ExFreePool(Ranges);

    HighestAddress = Highest;
    return Highest;
}

static
ULONG
HalpGetAddressWidth(
    _In_ PDEVICE_DESCRIPTION DeviceDescription,
    _In_ BOOLEAN SystemDma)
{
    if (SystemDma)
        return 24;
    if (DeviceDescription->Version >= DEVICE_DESCRIPTION_VERSION3 && DeviceDescription->DmaAddressWidth)
        return min(DeviceDescription->DmaAddressWidth, 64);
    if (DeviceDescription->Dma64BitAddresses)
        return 64;

    return DeviceDescription->Dma32BitAddresses || DeviceDescription->ScatterGather ? 32 : 24;
}

static
PADAPTER_OBJECT
HalpCreateAdapter(VOID)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    PADAPTER_OBJECT AdapterObject;
    NTSTATUS Status;
    HANDLE Handle;

    InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE | OBJ_PERMANENT, NULL, NULL);

    /* TODO: the adapter type has no delete procedure, so crash dump registers of a deleted adapter stay reserved */
    Status = ObCreateObject(KernelMode,
                            IoAdapterObjectType,
                            &ObjectAttributes,
                            KernelMode,
                            NULL,
                            sizeof(ADAPTER_OBJECT),
                            0,
                            0,
                            (PVOID *)&AdapterObject);
    if (!NT_SUCCESS(Status))
        return NULL;

    RtlZeroMemory(AdapterObject, sizeof(*AdapterObject));

    Status = ObInsertObject(AdapterObject, NULL, FILE_READ_DATA | FILE_WRITE_DATA, 0, NULL, &Handle);
    if (!NT_SUCCESS(Status))
        return NULL;

    ObReferenceObject(AdapterObject);
    ZwClose(Handle);

    AdapterObject->DmaHeader.Version = 1;
    AdapterObject->DmaHeader.Size = sizeof(ADAPTER_OBJECT);
    AdapterObject->DmaHeader.DmaOperations = &HalpDmaOperations;
    KeInitializeSpinLock(&AdapterObject->ChannelLock);
    InitializeListHead(&AdapterObject->ChannelRequests);

    return AdapterObject;
}

static
VOID
HalpDescribeAdapter(
    _Inout_ PADAPTER_OBJECT AdapterObject,
    _In_ PDEVICE_DESCRIPTION DeviceDescription,
    _In_ BOOLEAN SystemDma)
{
    AdapterObject->AddressWidth = HalpGetAddressWidth(DeviceDescription, SystemDma);
    AdapterObject->HighestAddress = MAXULONGLONG >> (64 - AdapterObject->AddressWidth);
    AdapterObject->MasterDevice = DeviceDescription->Master;
    AdapterObject->ScatterGather = DeviceDescription->ScatterGather;
    AdapterObject->IgnoreCount = DeviceDescription->Version >= DEVICE_DESCRIPTION_VERSION1 &&
                                 DeviceDescription->IgnoreCount;
}

static
PADAPTER_OBJECT
HalpGetSystemAdapter(
    _In_ PDEVICE_DESCRIPTION DeviceDescription,
    _In_ ULONG MapRegisters)
{
    PADAPTER_OBJECT AdapterObject;

    KeEnterCriticalRegion();
    KeWaitForSingleObject(&HalpSystemAdapterLock, Executive, KernelMode, FALSE, NULL);

    AdapterObject = HalpSystemAdapters[DeviceDescription->DmaChannel];
    if (!AdapterObject)
    {
        AdapterObject = HalpCreateAdapter();
        HalpSystemAdapters[DeviceDescription->DmaChannel] = AdapterObject;
    }

    if (AdapterObject)
    {
        ObReferenceObject(AdapterObject);
        HalpDescribeAdapter(AdapterObject, DeviceDescription, TRUE);
        HalpSetupSystemDma(AdapterObject, DeviceDescription);
        AdapterObject->NeedsMapRegisters = TRUE;
        AdapterObject->Pool = HalpLowPool;
        AdapterObject->MapRegistersPerChannel = max(AdapterObject->MapRegistersPerChannel, MapRegisters);
    }

    KeSetEvent(&HalpSystemAdapterLock, IO_NO_INCREMENT, FALSE);
    KeLeaveCriticalRegion();

    return AdapterObject;
}

PADAPTER_OBJECT
NTAPI
HalGetAdapter(
    _In_ PDEVICE_DESCRIPTION DeviceDescription,
    _Out_ PULONG NumberOfMapRegisters)
{
    ULONG Pages = BYTES_TO_PAGES(DeviceDescription->MaximumLength & MAXLONG) + 1;
    PMAP_REGISTER_POOL Pool = NULL;
    PADAPTER_OBJECT AdapterObject;
    ULONGLONG HighestAddress;
    BOOLEAN SystemDma;

    *NumberOfMapRegisters = 0;

    if (DeviceDescription->Version > DEVICE_DESCRIPTION_VERSION3)
        return NULL;

    /* TODO: a version 3 request line is not looked up, a system channel is taken from DmaChannel */
    SystemDma = !DeviceDescription->Master ||
                (DeviceDescription->InterfaceType == Isa && DeviceDescription->DmaChannel < SYSTEM_DMA_CHANNELS);
    HighestAddress = MAXULONGLONG >> (64 - HalpGetAddressWidth(DeviceDescription, SystemDma));

    if (SystemDma || !DeviceDescription->ScatterGather || HighestAddress < HalpGetHighestRamAddress())
    {
        /* TODO: the contract allows 64 or 512 registers, here a request needs all of them in one piece */
        Pages = min(Pages, MAXIMUM_MAP_REGISTERS);

        /* TODO: a device that reaches less than 24 bits needs map buffers of its own */
        if (HighestAddress >= MAXULONG)
            Pool = HalpHighPool;
        else if (HighestAddress >= ISA_DMA_LIMIT)
            Pool = HalpLowPool;

        if (!Pool)
            return NULL;
    }

    if (SystemDma)
    {
        if (!HalpIsSystemDmaPossible(DeviceDescription))
            return NULL;

        AdapterObject = HalpGetSystemAdapter(DeviceDescription, Pages);
        if (!AdapterObject)
            return NULL;
    }
    else
    {
        AdapterObject = HalpCreateAdapter();
        if (!AdapterObject)
            return NULL;

        HalpDescribeAdapter(AdapterObject, DeviceDescription, FALSE);
        AdapterObject->NeedsMapRegisters = Pool != NULL;
        AdapterObject->Pool = Pool;
        AdapterObject->MapRegistersPerChannel = Pages;
    }

    *NumberOfMapRegisters = AdapterObject->MapRegistersPerChannel;
    return AdapterObject;
}

PDMA_ADAPTER
NTAPI
HalpGetDmaAdapter(
    _In_ PVOID Context,
    _In_ PDEVICE_DESCRIPTION DeviceDescription,
    _Out_ PULONG NumberOfMapRegisters)
{
    UNREFERENCED_PARAMETER(Context);

    return (PDMA_ADAPTER)HalGetAdapter(DeviceDescription, NumberOfMapRegisters);
}

VOID
NTAPI
HalPutDmaAdapter(
    _In_ PADAPTER_OBJECT AdapterObject)
{
    ObDereferenceObject(AdapterObject);
}

static
ULONG
NTAPI
HalpGetDmaAlignment(
    _In_ PDMA_ADAPTER DmaAdapter)
{
    UNREFERENCED_PARAMETER(DmaAdapter);

    return 1;
}

static
NTSTATUS
NTAPI
HalpGetAdapterInfo(
    _In_ PDMA_ADAPTER DmaAdapter,
    _Inout_ PDMA_ADAPTER_INFO AdapterInfo)
{
    PADAPTER_OBJECT AdapterObject = (PADAPTER_OBJECT)DmaAdapter;

    if (AdapterInfo->Version != DMA_ADAPTER_INFO_VERSION1)
        return STATUS_NOT_SUPPORTED;

    AdapterInfo->V1.ReadDmaCounterAvailable = !AdapterObject->MasterDevice;
    AdapterInfo->V1.ScatterGatherLimit = AdapterObject->MasterDevice ? MAXULONG : 1;
    AdapterInfo->V1.DmaAddressWidth = AdapterObject->AddressWidth;
    /* FIXME: the flags for synchronous callbacks and a bypass are missing, lists cannot be built without a routine */
    AdapterInfo->V1.Flags = 0;
    AdapterInfo->V1.MinimumTransferUnit = 1;

    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
HalpBuildMdlFromScatterGatherList(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PSCATTER_GATHER_LIST ScatterGather,
    _In_ PMDL OriginalMdl,
    _Out_ PMDL *TargetMdl)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
    UNREFERENCED_PARAMETER(ScatterGather);
    UNREFERENCED_PARAMETER(OriginalMdl);
    UNREFERENCED_PARAMETER(TargetMdl);

    /* TODO: build an MDL for the pages of the list */
    return STATUS_NOT_IMPLEMENTED;
}

CODE_SEG("INIT")
VOID
HalpInitDma(VOID)
{
    PDMA_OPERATIONS Operations = &HalpDmaOperations;

    /* TODO: CreateCommonBufferFromMdl is missing, the table ends before it */
    Operations->Size = FIELD_OFFSET(DMA_OPERATIONS, CreateCommonBufferFromMdl);
    Operations->PutDmaAdapter = (PPUT_DMA_ADAPTER)HalPutDmaAdapter;
    Operations->AllocateAdapterChannel = (PALLOCATE_ADAPTER_CHANNEL)IoAllocateAdapterChannel;
    Operations->FreeAdapterChannel = (PFREE_ADAPTER_CHANNEL)IoFreeAdapterChannel;
    Operations->FreeMapRegisters = (PFREE_MAP_REGISTERS)IoFreeMapRegisters;
    Operations->GetDmaAlignment = HalpGetDmaAlignment;
    Operations->ReadDmaCounter = (PREAD_DMA_COUNTER)HalReadDmaCounter;
    Operations->GetScatterGatherList = (PGET_SCATTER_GATHER_LIST)HalGetScatterGatherList;
    Operations->PutScatterGatherList = (PPUT_SCATTER_GATHER_LIST)HalPutScatterGatherList;
    Operations->CalculateScatterGatherList = (PCALCULATE_SCATTER_GATHER_LIST_SIZE)HalCalculateScatterGatherListSize;
    Operations->BuildScatterGatherList = (PBUILD_SCATTER_GATHER_LIST)HalBuildScatterGatherList;
    Operations->BuildMdlFromScatterGatherList = HalpBuildMdlFromScatterGatherList;
    Operations->GetDmaAdapterInfo = HalpGetAdapterInfo;
    Operations->GetDmaTransferInfo = (PGET_DMA_TRANSFER_INFO)HalpGetDmaTransferInfo;
    HalpAddTransferOperations(Operations);
    HalpAddCommonBufferOperations(Operations);
    HalpAddRequestOperations(Operations);

    KeInitializeEvent(&HalpSystemAdapterLock, SynchronizationEvent, TRUE);
    HalpLowPool = HalpCreateMapRegisterPool(ISA_DMA_LIMIT, LOW_POOL_REGISTERS);
    HalpHighPool = HalpCreateMapRegisterPool(MAXULONG, HIGH_POOL_REGISTERS);

    HalGetDmaAdapter = HalpGetDmaAdapter;
}
