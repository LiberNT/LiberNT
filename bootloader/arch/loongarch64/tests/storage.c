/*
 * PROJECT:     LiberNT Kernel tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Exercise the vioblk miniport on the LoongArch64 QEMU virt root bus
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/include/miproc.h>
#include <mm/arch/loongarch64/archdef.h>
#include <ndk/halfuncs.h>
#include <drivers/acpi/acpi.h>
#include <ioaccess.h>
#include <vioblk.h>
#include "bootdisk.h"

C_ASSERT(sizeof(DESCRIPTION_HEADER) == 36);
C_ASSERT(sizeof(MCFG_ALLOCATION) == 16);
C_ASSERT(sizeof(VBLK_SRB_EXTENSION) <= PAGE_SIZE);
C_ASSERT(sizeof(PCI_COMMON_CONFIG) == 256);

#define KI_PA_LIMIT (1ULL << MI_ARCH_PA_BITS)

/* Only the boot CPU owns the adapter. One synchronous read at a time. */
static struct
{
    VBLK_DEVICE_EXTENSION Device;
    PPCI_COMMON_CONFIG Config;
    ACCESS_RANGE Ranges[PCI_TYPE0_ADDRESSES];
    ULONG64 Mapped[PCI_TYPE0_ADDRESSES];
    SCSI_REQUEST_BLOCK Srb;
    ULONG64 Dma;
    ULONG64 Physical;
    ULONG Bytes;
    USHORT Command;
    BOOLEAN MappedDevice;
} KiDisk;

static PVOID
KiMapBootResource(ULONG64 Address, ULONG Bytes, MI_CACHE_TYPE Cache)
{
    ULONG64 Va;
    ULONG Protection = Cache == MiCacheNone ? MI_PROT_READWRITE : MI_PROT_READONLY;

    if (!Address || !KiBootDiskRange(KI_PA_LIMIT, Address, Bytes) ||
        !NT_SUCCESS(MiMapIoSpace(MiLaBootProcess()->Space.System, Address, Bytes, Cache, Protection, &Va)))
    {
        return NULL;
    }
    return (PVOID)Va;
}

static VOID
KiUnmapBootResource(PVOID Mapping, ULONG Bytes)
{
    ASSERT(Mapping != NULL);
    MiUnmapIoSpace(MiLaBootProcess()->Space.System, (ULONG64)Mapping, Bytes);
}

static BOOLEAN
KiFirmwareRange(PLOADER_PARAMETER_BLOCK Block, ULONG64 Address, ULONG Bytes)
{
    PLIST_ENTRY Head = &Block->MemoryDescriptorListHead, Link;

    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        PMEMORY_ALLOCATION_DESCRIPTOR Region = CONTAINING_RECORD(Link, MEMORY_ALLOCATION_DESCRIPTOR, ListEntry);
        ULONG64 Start = Region->BasePage << PAGE_SHIFT;

        if (Start > Address)
            break;
        if (Region->MemoryType == LoaderSpecialMemory &&
            KiBootDiskRange(Region->PageCount << PAGE_SHIFT, Address - Start, Bytes))
        {
            return TRUE;
        }
    }
    return FALSE;
}

static PDESCRIPTION_HEADER
KiMapBootTable(PLOADER_PARAMETER_BLOCK Block, ULONG64 Address, ULONG Signature)
{
    PDESCRIPTION_HEADER Header;
    ULONG Bytes, Index;
    UCHAR Sum = 0;

    if (!KiFirmwareRange(Block, Address, sizeof(*Header)))
        return NULL;
    Header = KiMapBootResource(Address, sizeof(*Header), MiCacheFull);
    if (!Header)
        return NULL;
    Bytes = Header->Signature == Signature ? Header->Length : 0;
    KiUnmapBootResource(Header, sizeof(*Header));
    if (Bytes < sizeof(*Header) || !KiFirmwareRange(Block, Address, Bytes))
        return NULL;

    Header = KiMapBootResource(Address, Bytes, MiCacheFull);
    if (!Header)
        return NULL;
    for (Index = 0; Index < Bytes; ++Index)
        Sum += ((PUCHAR)Header)[Index];
    if (Sum || Header->Length != Bytes || Header->Signature != Signature)
    {
        KiUnmapBootResource(Header, Bytes);
        return NULL;
    }
    return Header;
}

static ULONG64
KiBootXsdt(PLOADER_PARAMETER_BLOCK Block)
{
    PCONFIGURATION_COMPONENT_DATA Node;

    for (Node = Block->ConfigurationRoot->Child; Node; Node = Node->Sibling)
    {
        PCM_PARTIAL_RESOURCE_LIST List = Node->ConfigurationData;
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
        PACPI_BIOS_MULTI_NODE Acpi;

        if (Node->ComponentEntry.Class != AdapterClass || Node->ComponentEntry.Type != MultiFunctionAdapter ||
            Node->ComponentEntry.IdentifierLength != sizeof("ACPI BIOS") || !Node->ComponentEntry.Identifier ||
            memcmp(Node->ComponentEntry.Identifier, "ACPI BIOS", sizeof("ACPI BIOS")) ||
            !List || Node->ComponentEntry.ConfigurationDataLength < sizeof(*List) + sizeof(*Acpi) || List->Count != 1)
        {
            continue;
        }
        Descriptor = List->PartialDescriptors;
        if (Descriptor->Type != CmResourceTypeDeviceSpecific || Descriptor->u.DeviceSpecificData.DataSize < sizeof(*Acpi))
            return 0;
        Acpi = (PVOID)(Descriptor + 1);
        return Acpi->RsdtAddress.QuadPart;
    }
    return 0;
}

static BOOLEAN
KiBootEcam(PLOADER_PARAMETER_BLOCK Block, PMCFG_ALLOCATION Allocation)
{
    PXSDT Root = (PVOID)KiMapBootTable(Block, KiBootXsdt(Block), XSDT_SIGNATURE);
    const ULONG TableStart = sizeof(DESCRIPTION_HEADER) + sizeof(ULONG64);
    ULONG Index, Bytes;
    BOOLEAN Found = FALSE;

    if (!Root)
        return FALSE;
    Bytes = Root->Header.Length - sizeof(Root->Header);
    if (!(Bytes % sizeof(PHYSICAL_ADDRESS)))
    {
        for (Index = 0; Index < Bytes / sizeof(PHYSICAL_ADDRESS); ++Index)
        {
            PDESCRIPTION_HEADER Mcfg = KiMapBootTable(Block, Root->Tables[Index].QuadPart, MCFG_SIGNATURE);
            if (!Mcfg)
                continue;
            /* The virt machine has one root complex with identity-mapped memory BARs. */
            if (Mcfg->Length == TableStart + sizeof(*Allocation))
            {
                RtlCopyMemory(Allocation, (PUCHAR)Mcfg + TableStart, sizeof(*Allocation));
                Found = !Allocation->PciSegmentGroup && Allocation->StartBusNumber <= Allocation->EndBusNumber &&
                        Allocation->BaseAddress && !(Allocation->BaseAddress & ((1ULL << 20) - 1)) &&
                        Allocation->BaseAddress <= KI_PA_LIMIT - (((ULONG64)Allocation->EndBusNumber + 1) << 20);
            }
            KiUnmapBootResource(Mcfg, Mcfg->Length);
            break;
        }
    }
    KiUnmapBootResource(Root, Root->Header.Length);
    return Found;
}

static BOOLEAN
KiFindBootAdapter(PLOADER_PARAMETER_BLOCK Block)
{
    MCFG_ALLOCATION Ecam;
    PCI_SLOT_NUMBER Slot = {0};
    ULONG Index;

    if (!KiBootEcam(Block, &Ecam))
    {
        DbgPrint("LA64 ERROR ACPI MCFG XSDT=0x%016I64X\r\n", KiBootXsdt(Block));
        return FALSE;
    }
    for (Index = 0; Index < PCI_MAX_DEVICES; ++Index)
    {
        ULONG64 Address = Ecam.BaseAddress + ((ULONG64)Ecam.StartBusNumber << 20) + (Index << 15);
        PPCI_COMMON_CONFIG Config = KiMapBootResource(Address, PAGE_SIZE, MiCacheNone);
        USHORT Id;

        if (!Config)
            return FALSE;
        Id = READ_REGISTER_USHORT(&Config->DeviceID);
        if (READ_REGISTER_USHORT(&Config->VendorID) == VIRTIO_PCI_VENDOR_ID &&
            (Id == VIRTIO_PCI_DEVICE_BLOCK || Id == VIRTIO_PCI_DEVICE_BLOCK_TRANSITIONAL) &&
            (READ_REGISTER_UCHAR(&Config->HeaderType) & ~PCI_MULTIFUNCTION) == PCI_DEVICE_TYPE)
        {
            Slot.u.bits.DeviceNumber = Index;
            KiDisk.Config = Config;
            KiDisk.Command = READ_REGISTER_USHORT(&Config->Command);
            KiDisk.Device.SystemIoBusNumber = Ecam.StartBusNumber;
            KiDisk.Device.SlotNumber = Slot.u.AsULONG;
            return TRUE;
        }
        KiUnmapBootResource(Config, PAGE_SIZE);
    }
    return FALSE;
}

static BOOLEAN
KiSizeBootBars(VOID)
{
    PPCI_COMMON_CONFIG Config = KiDisk.Config;
    PULONG Bar = Config->u.type0.BaseAddresses;
    USHORT Command;
    ULONG Index;

    /* Firmware has exited. Size the assigned BARs with decoding and DMA disabled. */
    Command = (KiDisk.Command | PCI_DISABLE_LEVEL_INTERRUPT) &
              ~(PCI_ENABLE_IO_SPACE | PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER);
    WRITE_REGISTER_USHORT(&Config->Command, Command);
    if (READ_REGISTER_USHORT(&Config->Command) != Command)
        return FALSE;
    for (Index = 0; Index < PCI_TYPE0_ADDRESSES; ++Index)
    {
        PACCESS_RANGE Range = &KiDisk.Ranges[Index];
        ULONG Low = READ_REGISTER_ULONG(&Bar[Index]), High = 0;
        ULONG64 Address = Low & PCI_ADDRESS_MEMORY_ADDRESS_MASK, Mask;
        BOOLEAN Wide = (Low & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT;

        if (!Low || (Low & PCI_ADDRESS_IO_SPACE))
            continue;
        if (Wide)
        {
            if (Index + 1 == PCI_TYPE0_ADDRESSES)
                return FALSE;
            High = READ_REGISTER_ULONG(&Bar[Index + 1]);
            Address |= (ULONG64)High << 32;
        }
        else if (Low & PCI_ADDRESS_MEMORY_TYPE_MASK)
            return FALSE;
        if (!Address)
            continue;
        WRITE_REGISTER_ULONG(&Bar[Index], MAXULONG);
        if (Wide)
            WRITE_REGISTER_ULONG(&Bar[Index + 1], MAXULONG);
        Mask = READ_REGISTER_ULONG(&Bar[Index]) & PCI_ADDRESS_MEMORY_ADDRESS_MASK;
        Mask |= (ULONG64)(Wide ? READ_REGISTER_ULONG(&Bar[Index + 1]) : MAXULONG) << 32;
        WRITE_REGISTER_ULONG(&Bar[Index], Low);
        if (Wide)
        {
            ++Index;
            WRITE_REGISTER_ULONG(&Bar[Index], High);
        }
        if (!KiBootBarLength(Address, Mask, KI_PA_LIMIT, &Range->RangeLength))
            return FALSE;
        Range->RangeStart.QuadPart = Address;
        Range->RangeInMemory = TRUE;
    }
    Command |= PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER;
    WRITE_REGISTER_USHORT(&Config->Command, Command);
    return READ_REGISTER_USHORT(&Config->Command) == Command;
}

/* Only the StorPort operations used by vioblk's modern PCI transport. */
ULONG NTAPI
StorPortGetBusData(PVOID Extension, ULONG Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Length)
{
    if (Extension != &KiDisk.Device || Type != PCIConfiguration || Bus != KiDisk.Device.SystemIoBusNumber ||
        Slot != KiDisk.Device.SlotNumber || !KiDisk.Config || !Buffer || Length > sizeof(*KiDisk.Config))
    {
        return 0;
    }
    READ_REGISTER_BUFFER_UCHAR((PUCHAR)KiDisk.Config, Buffer, Length);
    return Length;
}

PVOID NTAPI
StorPortGetDeviceBase(PVOID Extension, INTERFACE_TYPE Type, ULONG Bus, STOR_PHYSICAL_ADDRESS Address,
                      ULONG Bytes, BOOLEAN Port)
{
    ULONG Index;

    if (Extension != &KiDisk.Device || Type != PCIBus || Bus != KiDisk.Device.SystemIoBusNumber || Port)
        return NULL;
    for (Index = 0; Index < RTL_NUMBER_OF(KiDisk.Ranges); ++Index)
    {
        PACCESS_RANGE Range = &KiDisk.Ranges[Index];
        if (Range->RangeInMemory && Range->RangeStart.QuadPart == Address.QuadPart && Range->RangeLength == Bytes)
        {
            if (!KiDisk.Mapped[Index])
                KiDisk.Mapped[Index] = (ULONG64)KiMapBootResource(Address.QuadPart, Bytes, MiCacheNone);
            return (PVOID)KiDisk.Mapped[Index];
        }
    }
    return NULL;
}

STOR_PHYSICAL_ADDRESS NTAPI
StorPortGetPhysicalAddress(PVOID Extension, PSCSI_REQUEST_BLOCK Srb, PVOID Virtual, PULONG Length)
{
    STOR_PHYSICAL_ADDRESS Address = {0};
    ULONG64 Offset = (ULONG64)Virtual - KiDisk.Dma;

    *Length = 0;
    if (Extension == &KiDisk.Device && !Srb && KiDisk.Dma && Offset < KiDisk.Bytes)
    {
        Address.QuadPart = KiDisk.Physical + Offset;
        *Length = KiDisk.Bytes - (ULONG)Offset;
    }
    return Address;
}

VOID NTAPI
StorPortStallExecution(ULONG Delay)
{
    KeStallExecutionProcessor(Delay);
}

#define KI_BOOT_ACCESS(Name, Type)                                                   \
    Type NTAPI StorPortReadRegister##Name(PVOID Extension, Type *Reg)                 \
    {                                                                                 \
        ASSERT(Extension == &KiDisk.Device);                                          \
        UNREFERENCED_PARAMETER(Extension);                                            \
        return READ_REGISTER_##Type(Reg);                                             \
    }                                                                                 \
    VOID NTAPI StorPortWriteRegister##Name(PVOID Extension, Type *Reg, Type Value)     \
    {                                                                                 \
        ASSERT(Extension == &KiDisk.Device);                                          \
        UNREFERENCED_PARAMETER(Extension);                                            \
        WRITE_REGISTER_##Type(Reg, Value);                                            \
    }                                                                                 \
    Type NTAPI StorPortReadPort##Name(PVOID Extension, Type *Port)                    \
    {                                                                                 \
        UNREFERENCED_PARAMETER(Extension);                                            \
        UNREFERENCED_PARAMETER(Port);                                                 \
        RtlAssert("Unexpected legacy port read", __FILE__, __LINE__, NULL);            \
        return 0;                                                                     \
    }                                                                                 \
    VOID NTAPI StorPortWritePort##Name(PVOID Extension, Type *Port, Type Value)        \
    {                                                                                 \
        UNREFERENCED_PARAMETER(Extension);                                            \
        UNREFERENCED_PARAMETER(Port);                                                 \
        UNREFERENCED_PARAMETER(Value);                                                \
        RtlAssert("Unexpected legacy port write", __FILE__, __LINE__, NULL);           \
    }

KI_BOOT_ACCESS(Uchar, UCHAR)
KI_BOOT_ACCESS(Ushort, USHORT)
KI_BOOT_ACCESS(Ulong, ULONG)
#undef KI_BOOT_ACCESS

static BOOLEAN
KiStartBootDisk(VOID)
{
    PMI_SYSTEM System = MiLaBootProcess()->Space.System;
    PVBLK_DEVICE_EXTENSION Device = &KiDisk.Device;
    PORT_CONFIGURATION_INFORMATION Info = {0};
    ULONG Offset;

    Info.AdapterInterfaceType = PCIBus;
    Info.SystemIoBusNumber = Device->SystemIoBusNumber;
    Info.SlotNumber = Device->SlotNumber;
    Info.NumberOfAccessRanges = RTL_NUMBER_OF(KiDisk.Ranges);
    Info.AccessRanges = &KiDisk.Ranges;
    Device->ConfigVector = Device->QueueVector = VIRTIO_MSI_NO_VECTOR;
    if (!VblkMapDevice(Device, &Info) || Device->Legacy)
        return FALSE;
    KiDisk.MappedDevice = TRUE;
    if (!VblkProbeDevice(Device) || Device->BlockSize != (1U << VIRTIO_BLK_SECTOR_SHIFT) ||
        (Device->SegmentSizeLimit && Device->SegmentSizeLimit < PAGE_SIZE) ||
        Device->MaxTransferLength < PAGE_SIZE || Device->RingBytes > PAGE_SIZE)
    {
        return FALSE;
    }

    KiDisk.Bytes = 3 * PAGE_SIZE;
    if (!NT_SUCCESS(MiAllocateContiguousMemory(System, KiDisk.Bytes, PAGE_SIZE, KI_PA_LIMIT - 1, 0,
                                               MiCacheFull, MI_PROT_READWRITE, &KiDisk.Dma)))
    {
        return FALSE;
    }
    KiDisk.Physical = MiGetPhysicalAddress(&System->SystemSpace, KiDisk.Dma);
    if (!KiDisk.Physical || (KiDisk.Physical & (PAGE_SIZE - 1)))
        return FALSE;
    for (Offset = PAGE_SIZE; Offset < KiDisk.Bytes; Offset += PAGE_SIZE)
    {
        if (MiGetPhysicalAddress(&System->SystemSpace, KiDisk.Dma + Offset) != KiDisk.Physical + Offset)
            return FALSE;
    }
    RtlZeroMemory((PVOID)KiDisk.Dma, KiDisk.Bytes);
    KiDisk.Srb.SrbExtension = (PVOID)(KiDisk.Dma + PAGE_SIZE);
    VblkSetRingMemory(Device, (PUCHAR)KiDisk.Dma, KiDisk.Physical);
    return VblkStartDevice(Device);
}

BOOLEAN
KiReadBootSectors(ULONG64 Sector, ULONG Count, PVOID Buffer)
{
    PVBLK_DEVICE_EXTENSION Device = &KiDisk.Device;
    PVBLK_SRB_EXTENSION Request = KiDisk.Srb.SrbExtension;
    PVIRTQ_DESC Data;
    LARGE_INTEGER Frequency, Start;
    ULONG Length;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Device->DeviceReady || !Buffer || Count > (PAGE_SIZE >> VIRTIO_BLK_SECTOR_SHIFT) ||
        !KiBootDiskRange(Device->CapacitySectors, Sector, Count))
    {
        return FALSE;
    }
    ASSERT(Request != NULL);
    ASSERT(Device->FreeCount == Device->QueueSize);
    ASSERT(Device->LastUsedIndex == Device->AvailIndex);
    Length = Count << VIRTIO_BLK_SECTOR_SHIFT;
    Data = &Request->Dma.Table[1];
    Data->Address = KiDisk.Physical + 2 * PAGE_SIZE;
    Data->Length = Length;
    Data->Flags = VIRTQ_DESC_F_WRITE;
    if (VblkQueueRequest(Device, &KiDisk.Srb, VIRTIO_BLK_T_IN, Sector, 1, 0, FALSE) != SRB_STATUS_PENDING)
        return FALSE;

    Start = KeQueryPerformanceCounter(&Frequency);
    while (Device->LastUsedIndex == Device->Used->Index)
    {
        if ((ULONG64)KeQueryPerformanceCounter(NULL).QuadPart - (ULONG64)Start.QuadPart >=
            (ULONG64)Frequency.QuadPart)
        {
            Device->DeviceReady = FALSE;
            return FALSE;
        }
        YieldProcessor();
    }
    if (VblkTakeCompletedRequest(Device) != &KiDisk.Srb || Device->FreeCount != Device->QueueSize ||
        Device->LastUsedIndex != Device->AvailIndex)
    {
        Device->DeviceReady = FALSE;
        return FALSE;
    }
    VblkReadIsr(Device);
    if (Request->Dma.Status != VIRTIO_BLK_S_OK ||
        Device->Used->Ring[(Device->LastUsedIndex - 1) & (Device->QueueSize - 1)].Length != Length + 1)
    {
        return FALSE;
    }
    RtlCopyMemory(Buffer, (PVOID)(KiDisk.Dma + 2 * PAGE_SIZE), Length);
    return TRUE;
}

static BOOLEAN
KiStopBootDisk(VOID)
{
    PMI_SYSTEM System = MiLaBootProcess()->Space.System;
    ULONG Index;
    BOOLEAN Released = TRUE;

    ASSERT(KiDisk.Config != NULL);
    KiDisk.Device.DeviceReady = FALSE;
    if (KiDisk.MappedDevice && !VblkResetDevice(&KiDisk.Device))
    {
        /* Leave the allocation pinned if the device could still DMA. */
        WRITE_REGISTER_USHORT(&KiDisk.Config->Command, KiDisk.Command & ~PCI_ENABLE_BUS_MASTER);
        return FALSE;
    }
    if (KiDisk.Dma)
    {
        MiFreeContiguousMemory(System, KiDisk.Dma);
        for (Index = 0; Index < KiDisk.Bytes; Index += PAGE_SIZE)
        {
            if (MiGetPhysicalAddress(&System->SystemSpace, KiDisk.Dma + Index))
                Released = FALSE;
        }
    }
    for (Index = 0; Index < RTL_NUMBER_OF(KiDisk.Ranges); ++Index)
    {
        if (KiDisk.Mapped[Index])
            KiUnmapBootResource((PVOID)KiDisk.Mapped[Index], KiDisk.Ranges[Index].RangeLength);
    }
    WRITE_REGISTER_USHORT(&KiDisk.Config->Command, KiDisk.Command);
    if (READ_REGISTER_USHORT(&KiDisk.Config->Command) != KiDisk.Command)
        Released = FALSE;
    KiUnmapBootResource(KiDisk.Config, PAGE_SIZE);
    RtlZeroMemory(&KiDisk, sizeof(KiDisk));
    return Released;
}

BOOLEAN
KiTestBootDisk(PLOADER_PARAMETER_BLOCK Block)
{
    PMI_SYSTEM System = MiLaBootProcess()->Space.System;
    ULONG64 Available = MiPfnAvailablePages(&System->Pfn);
    PARC_DISK_SIGNATURE Signature;
    PLIST_ENTRY Head;
    BOOLEAN Success;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!KiDisk.Config);
    if (!Block->ArcDiskInformation)
        return FALSE;
    Head = &Block->ArcDiskInformation->DiskSignatureListHead;
    if (IsListEmpty(Head) || Head->Flink != Head->Blink)
        return FALSE;
    Signature = CONTAINING_RECORD(Head->Flink, ARC_DISK_SIGNATURE, ListEntry);
    if (!Signature->ValidPartitionTable || !Signature->IsGpt || !KiFindBootAdapter(Block))
    {
        DbgPrint("LA64 ERROR boot disk discovery\r\n");
        return FALSE;
    }
    Success = KiSizeBootBars() && KiStartBootDisk();
    if (Success)
    {
        DbgPrint("LA64 virtio capacity=0x%016I64X queue=0x%016I64X dmaPages=0x%016I64X\r\n",
                 KiDisk.Device.CapacitySectors,
                 (ULONG64)KiDisk.Device.QueueSize,
                 (ULONG64)(KiDisk.Bytes >> PAGE_SHIFT));
        Success = KiCheckBootVolume(Block, KiDisk.Device.CapacitySectors, Signature->GptSignature);
    }
    else
        DbgPrint("LA64 ERROR virtio startup mapped=%u queue=%u\r\n", KiDisk.MappedDevice, KiDisk.Device.QueueSize);
    if (!KiStopBootDisk() || MiPfnAvailablePages(&System->Pfn) != Available)
    {
        DbgPrint("LA64 ERROR virtio teardown\r\n");
        return FALSE;
    }
    if (Success)
        DbgPrint("LA64 boot disk released\r\n");
    return Success;
}
