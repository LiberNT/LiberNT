/*
 * PROJECT:     LiberNT Basic Ethernet Driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Ethernet adapters driven through the polled network adapter drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "basicnet.h"
#include <basicnic.h>

typedef struct _BASICNET_SLOT
{
    NDIS_HANDLE MiniportHandle;
    PUCHAR Memory;
    ULONG MemoryLength;
    NDIS_PHYSICAL_ADDRESS MemoryAddress;
} BASICNET_SLOT, *PBASICNET_SLOT;

static KSPIN_LOCK BasicNetSlotLock;
static FAST_MUTEX BasicNetBindMutex;
static BASICNET_SLOT BasicNetSlots[BASICNET_MAX_ADAPTERS];
static KDNET_EXTENSIBILITY_IMPORTS BasicNetImports;
static const PBASICNIC_BIND BasicNetDrivers[] = { BasicNicBindRealtek, BasicNicBindIntel, BasicNicBindDwMac };

const BASICNET_PLATFORM BasicNetPlatform =
{
    "Basic Ethernet Adapter",
    NDIS_MINIPORT_ATTRIBUTES_HARDWARE_DEVICE | NDIS_MINIPORT_ATTRIBUTES_BUS_MASTER |
        NDIS_MINIPORT_ATTRIBUTES_SURPRISE_REMOVE_OK,
    NdisInterfacePci
};

static
UCHAR
NTAPI
BasicNetReadRegisterUChar(
    _In_ PUCHAR Register)
{
    return READ_REGISTER_UCHAR(Register);
}

static
USHORT
NTAPI
BasicNetReadRegisterUShort(
    _In_ PUSHORT Register)
{
    return READ_REGISTER_USHORT(Register);
}

static
ULONG
NTAPI
BasicNetReadRegisterULong(
    _In_ PULONG Register)
{
    return READ_REGISTER_ULONG(Register);
}

static
VOID
NTAPI
BasicNetWriteRegisterUChar(
    _In_ PUCHAR Register,
    _In_ UCHAR Value)
{
    WRITE_REGISTER_UCHAR(Register, Value);
}

static
VOID
NTAPI
BasicNetWriteRegisterUShort(
    _In_ PUSHORT Register,
    _In_ USHORT Value)
{
    WRITE_REGISTER_USHORT(Register, Value);
}

static
VOID
NTAPI
BasicNetWriteRegisterULong(
    _In_ PULONG Register,
    _In_ ULONG Value)
{
    WRITE_REGISTER_ULONG(Register, Value);
}

static
VOID
NTAPI
BasicNetStall(
    ULONG Microseconds)
{
    KeStallExecutionProcessor(Microseconds);
}

static
ULONG64
NTAPI
BasicNetReadCycleCounter(
    _Out_opt_ ULONG64 *Frequency)
{
    LARGE_INTEGER Counter, CounterFrequency;

    Counter = KeQueryPerformanceCounter(&CounterFrequency);
    if (Frequency)
        *Frequency = (ULONG64)CounterFrequency.QuadPart;
    return (ULONG64)Counter.QuadPart;
}

/* The adapter drivers name an adapter by its bus number, which is its slot here. */
static
ULONG
NTAPI
BasicNetGetPciData(
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    UNREFERENCED_PARAMETER(SlotNumber);

    ASSERT(BusNumber < BASICNET_MAX_ADAPTERS);
    ASSERT(BasicNetSlots[BusNumber].MiniportHandle != NULL);
    return NdisMGetBusData(BasicNetSlots[BusNumber].MiniportHandle, PCI_WHICHSPACE_CONFIG, Offset, Buffer, Length);
}

static
ULONG
NTAPI
BasicNetSetPciData(
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    UNREFERENCED_PARAMETER(SlotNumber);

    ASSERT(BusNumber < BASICNET_MAX_ADAPTERS);
    ASSERT(BasicNetSlots[BusNumber].MiniportHandle != NULL);
    return NdisMSetBusData(BasicNetSlots[BusNumber].MiniportHandle, PCI_WHICHSPACE_CONFIG, Offset, Buffer, Length);
}

static
PHYSICAL_ADDRESS
NTAPI
BasicNetGetPhysicalAddress(
    _In_ PVOID Address)
{
    PHYSICAL_ADDRESS Physical;
    ULONG_PTR Offset;
    KIRQL OldIrql;
    ULONG i;

    Physical.QuadPart = 0;
    KeAcquireSpinLock(&BasicNetSlotLock, &OldIrql);
    for (i = 0; i < BASICNET_MAX_ADAPTERS; i++)
    {
        Offset = (ULONG_PTR)Address - (ULONG_PTR)BasicNetSlots[i].Memory;
        if (Offset < BasicNetSlots[i].MemoryLength)
        {
            Physical.QuadPart = BasicNetSlots[i].MemoryAddress.QuadPart + Offset;
            break;
        }
    }
    KeReleaseSpinLock(&BasicNetSlotLock, OldIrql);

    ASSERT(i < BASICNET_MAX_ADAPTERS);
    return Physical;
}

static
VOID
BasicNetBuildImports(VOID)
{
    BasicNetImports.FunctionCount = KDNET_EXT_IMPORTS;
    BasicNetImports.GetPciDataByOffset = BasicNetGetPciData;
    BasicNetImports.SetPciDataByOffset = BasicNetSetPciData;
    BasicNetImports.GetPhysicalAddress = BasicNetGetPhysicalAddress;
    BasicNetImports.StallExecutionProcessor = BasicNetStall;
    BasicNetImports.ReadRegisterUChar = BasicNetReadRegisterUChar;
    BasicNetImports.ReadRegisterUShort = BasicNetReadRegisterUShort;
    BasicNetImports.ReadRegisterULong = BasicNetReadRegisterULong;
    BasicNetImports.WriteRegisterUChar = BasicNetWriteRegisterUChar;
    BasicNetImports.WriteRegisterUShort = BasicNetWriteRegisterUShort;
    BasicNetImports.WriteRegisterULong = BasicNetWriteRegisterULong;
    BasicNetImports.ReadCycleCounter = BasicNetReadCycleCounter;
    BasicNetImports.ExecutionEnvironment = KD_ENV_KERNEL;
}

static
BOOLEAN
BasicNetClaimSlot(
    _Inout_ PBASICNET_ADAPTER Adapter)
{
    KIRQL OldIrql;
    ULONG i;

    KeAcquireSpinLock(&BasicNetSlotLock, &OldIrql);
    for (i = 0; i < BASICNET_MAX_ADAPTERS; i++)
    {
        if (!BasicNetSlots[i].MiniportHandle)
        {
            ASSERT(BasicNetSlots[i].MemoryLength == 0);
            BasicNetSlots[i].MiniportHandle = Adapter->MiniportHandle;
            break;
        }
    }
    KeReleaseSpinLock(&BasicNetSlotLock, OldIrql);

    Adapter->Slot = i;
    return i < BASICNET_MAX_ADAPTERS;
}

static
VOID
BasicNetSetSlotMemory(
    _In_ PBASICNET_ADAPTER Adapter)
{
    PBASICNET_SLOT Slot = &BasicNetSlots[Adapter->Slot];
    KIRQL OldIrql;

    KeAcquireSpinLock(&BasicNetSlotLock, &OldIrql);
    ASSERT(Slot->MiniportHandle == Adapter->MiniportHandle);
    Slot->Memory = Adapter->Memory;
    Slot->MemoryLength = Adapter->MemoryLength;
    Slot->MemoryAddress = Adapter->MemoryAddress;
    KeReleaseSpinLock(&BasicNetSlotLock, OldIrql);
}

static
VOID
BasicNetReleaseSlot(
    _In_ PBASICNET_ADAPTER Adapter)
{
    KIRQL OldIrql;

    if (Adapter->Slot >= BASICNET_MAX_ADAPTERS)
        return;

    KeAcquireSpinLock(&BasicNetSlotLock, &OldIrql);
    ASSERT(BasicNetSlots[Adapter->Slot].MiniportHandle == Adapter->MiniportHandle);
    RtlZeroMemory(&BasicNetSlots[Adapter->Slot], sizeof(BASICNET_SLOT));
    KeReleaseSpinLock(&BasicNetSlotLock, OldIrql);
    Adapter->Slot = BASICNET_MAX_ADAPTERS;
}

static
NDIS_STATUS
BasicNetMapRegisters(
    _Inout_ PBASICNET_ADAPTER Adapter,
    _In_opt_ PNDIS_RESOURCE_LIST Resources)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    NDIS_STATUS Status;
    ULONG i;

    for (i = 0; Resources && i < Resources->Count; i++)
    {
        Descriptor = &Resources->PartialDescriptors[i];
        if (Descriptor->Type != CmResourceTypeMemory)
            continue;

        Status = NdisMMapIoSpace(&Adapter->Registers, Adapter->MiniportHandle, Descriptor->u.Memory.Start,
                                 Descriptor->u.Memory.Length);
        if (Status != NDIS_STATUS_SUCCESS)
        {
            Adapter->Registers = NULL;
            return Status;
        }

        Adapter->RegistersLength = Descriptor->u.Memory.Length;
        Adapter->Device.BaseAddress[0].Type = CmResourceTypeMemory;
        Adapter->Device.BaseAddress[0].Valid = TRUE;
        Adapter->Device.BaseAddress[0].TranslatedAddress = Adapter->Registers;
        Adapter->Device.BaseAddress[0].Length = Adapter->RegistersLength;
        return NDIS_STATUS_SUCCESS;
    }

    return NDIS_STATUS_RESOURCE_CONFLICT;
}

static
NDIS_STATUS
BasicNetBindDriver(
    _Inout_ PBASICNET_ADAPTER Adapter)
{
    static CHAR Options[] = "LOCAL_BROADCAST=1";
    NTSTATUS Status = STATUS_NOT_SUPPORTED;
    PCI_COMMON_HEADER Config;
    ULONG i;

    if (!BasicNetClaimSlot(Adapter))
        return NDIS_STATUS_RESOURCES;

    if (BasicNetGetPciData(Adapter->Slot, 0, &Config, 0, PCI_COMMON_HDR_LENGTH) != PCI_COMMON_HDR_LENGTH)
        return NDIS_STATUS_ADAPTER_NOT_FOUND;

    Adapter->Device.Bus = Adapter->Slot;
    Adapter->Device.VendorID = Config.VendorID;
    Adapter->Device.DeviceID = Config.DeviceID;
    Adapter->Device.BaseClass = Config.BaseClass;
    Adapter->Device.SubClass = Config.SubClass;
    Adapter->Device.ProgIf = Config.ProgIf;
    Adapter->Device.NameSpace = KdNameSpacePCI;
    Adapter->Device.Memory.Cached = TRUE;

    ExAcquireFastMutex(&BasicNetBindMutex);
    Adapter->Nic.FunctionCount = KDNET_EXT_EXPORTS;
    BasicNetImports.Exports = &Adapter->Nic;
    for (i = 0; i < RTL_NUMBER_OF(BasicNetDrivers) && !NT_SUCCESS(Status); i++)
        Status = BasicNicInitializeLibrary(&BasicNetImports, Options, &Adapter->Device, BasicNetDrivers[i]);
    BasicNetImports.Exports = NULL;
    ExReleaseFastMutex(&BasicNetBindMutex);

    return NT_SUCCESS(Status) ? NDIS_STATUS_SUCCESS : NDIS_STATUS_NOT_SUPPORTED;
}

static
VOID
NTAPI
BasicNetProcessSGList(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PVOID Reserved,
    _In_ PSCATTER_GATHER_LIST ScatterGatherList,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Reserved);
    UNREFERENCED_PARAMETER(ScatterGatherList);
    UNREFERENCED_PARAMETER(Context);
}

static
NDIS_STATUS
BasicNetAllocateSharedMemory(
    _Inout_ PBASICNET_ADAPTER Adapter)
{
    NDIS_SG_DMA_DESCRIPTION Dma;
    NDIS_STATUS Status;

    RtlZeroMemory(&Dma, sizeof(Dma));
    Dma.Header.Type = NDIS_OBJECT_TYPE_SG_DMA_DESCRIPTION;
    Dma.Header.Revision = NDIS_SG_DMA_DESCRIPTION_REVISION_1;
    Dma.Header.Size = NDIS_SIZEOF_SG_DMA_DESCRIPTION_REVISION_1;
    Dma.MaximumPhysicalMapping = BASICNET_FRAME_SIZE;
    Dma.ProcessSGListHandler = BasicNetProcessSGList;
    Status = NdisMRegisterScatterGatherDma(Adapter->MiniportHandle, &Dma, &Adapter->DmaHandle);
    if (Status != NDIS_STATUS_SUCCESS)
    {
        Adapter->DmaHandle = NULL;
        return Status;
    }

    Adapter->MemoryLength = Adapter->Device.Memory.Length;
    NdisMAllocateSharedMemory(Adapter->MiniportHandle, Adapter->MemoryLength, TRUE, &Adapter->Memory,
                              &Adapter->MemoryAddress);
    if (!Adapter->Memory)
        return NDIS_STATUS_RESOURCES;

    Adapter->Device.Memory.VirtualAddress = Adapter->Memory;
    Adapter->Device.Memory.Start = Adapter->MemoryAddress;
    BasicNetSetSlotMemory(Adapter);
    return NDIS_STATUS_SUCCESS;
}

VOID
BasicNetPlatformInitialize(VOID)
{
    KeInitializeSpinLock(&BasicNetSlotLock);
    ExInitializeFastMutex(&BasicNetBindMutex);
    BasicNetBuildImports();
    BasicNicMulticast = TRUE;
}

NDIS_STATUS
BasicNetPlatformAttach(
    _Inout_ PBASICNET_ADAPTER Adapter,
    _In_opt_ PNDIS_RESOURCE_LIST Resources)
{
    NDIS_STATUS Status;

    Status = BasicNetMapRegisters(Adapter, Resources);
    if (Status == NDIS_STATUS_SUCCESS)
        Status = BasicNetBindDriver(Adapter);
    if (Status == NDIS_STATUS_SUCCESS)
        Status = BasicNetAllocateSharedMemory(Adapter);
    return Status;
}

VOID
BasicNetPlatformDetach(
    _Inout_ PBASICNET_ADAPTER Adapter)
{
    BasicNetReleaseSlot(Adapter);
    if (Adapter->Memory)
    {
        NdisMFreeSharedMemory(Adapter->MiniportHandle, Adapter->MemoryLength, TRUE, Adapter->Memory,
                              Adapter->MemoryAddress);
    }
    if (Adapter->DmaHandle)
        NdisMDeregisterScatterGatherDma(Adapter->DmaHandle);
    if (Adapter->Registers)
        NdisMUnmapIoSpace(Adapter->MiniportHandle, Adapter->Registers, Adapter->RegistersLength);
}

VOID
BasicNetPlatformReset(
    _Inout_ PBASICNET_ADAPTER Adapter)
{
    RtlZeroMemory(Adapter->Memory, Adapter->MemoryLength);
}

VOID
BasicNetPlatformService(VOID)
{
}
