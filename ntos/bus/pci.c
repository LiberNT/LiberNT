/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     PCI function discovery and resource assignment
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"

static BOOLEAN
LbpConfig(PBUS_DEVICE Device, ULONG Offset, PVOID Data, ULONG Size, BOOLEAN Write)
{
    ULONG Done;
    if (Write)
        Done = PciHalWriteConfig(Device->Segment, Device->BusNumber, Device->SlotNumber.u.AsULONG, Data, Offset, Size);
    else
        Done = PciHalReadConfig(Device->Segment, Device->BusNumber, Device->SlotNumber.u.AsULONG, Data, Offset, Size);
    return Done == Size;
}

static BOOLEAN
LbpProbeBar(PBUS_DEVICE Device, ULONG Offset, ULONG Original, PULONG Mask)
{
    ULONG Probe = MAXULONG;
    BOOLEAN Read, Restored;

    if (!LbpConfig(Device, Offset, &Probe, sizeof(Probe), TRUE))
        return FALSE;
    Read = LbpConfig(Device, Offset, Mask, sizeof(*Mask), FALSE);
    Restored = LbpConfig(Device, Offset, &Original, sizeof(Original), TRUE);
    return Read && Restored;
}

static NTSTATUS
LbpPciResources(PBUS_DEVICE Device)
{
    PPCI_COMMON_CONFIG Config = &Device->PciConfig;
    ULONG Count, Index, Offset, Low, High, Value;
    USHORT Command = Config->Command, Disabled;
    BOOLEAN Port, Wide;
    ULONG Line;
    UCHAR Pin, Trigger = HAL_ACPI_TRIGGER_LEVEL;
    ULONGLONG Address, Size, Mask;
    PCM_PARTIAL_RESOURCE_LIST List;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Count = PCI_CONFIGURATION_TYPE(Config) == PCI_DEVICE_TYPE ? PCI_TYPE0_ADDRESSES :
            PCI_CONFIGURATION_TYPE(Config) == PCI_BRIDGE_TYPE ? PCI_TYPE1_ADDRESSES : 0;
    Device->Resources = LbpResources(Count + 1, PCIBus, Device->BusNumber);
    if (!Device->Resources)
        return STATUS_INSUFFICIENT_RESOURCES;
    List = &Device->Resources->List->PartialResourceList;
    Disabled = Command & ~(PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_IO_SPACE);
    if (Count && Command != Disabled &&
        !LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), &Disabled, sizeof(Disabled), TRUE))
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    for (Index = 0; Index < Count; ++Index)
    {
        Offset = FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses) + Index * sizeof(ULONG);
        Value = Config->u.type0.BaseAddresses[Index];
        Port = !!(Value & PCI_ADDRESS_IO_SPACE);
        Wide = !Port && (Value & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT;
        if (Wide && Index + 1 == Count)
        {
            Status = STATUS_DEVICE_CONFIGURATION_ERROR;
            break;
        }
        Address = Value & (Port ? PCI_ADDRESS_IO_ADDRESS_MASK : PCI_ADDRESS_MEMORY_ADDRESS_MASK);
        if (!LbpProbeBar(Device, Offset, Value, &Low))
        {
            Status = STATUS_DEVICE_CONFIGURATION_ERROR;
            break;
        }
        Mask = Low & (Port ? PCI_ADDRESS_IO_ADDRESS_MASK : PCI_ADDRESS_MEMORY_ADDRESS_MASK);
        if (Wide)
        {
            ULONG Original = Config->u.type0.BaseAddresses[++Index];
            Address |= (ULONGLONG)Original << 32;
            if (!LbpProbeBar(Device, Offset + sizeof(ULONG), Original, &High))
            {
                Status = STATUS_DEVICE_CONFIGURATION_ERROR;
                break;
            }
            Mask |= (ULONGLONG)High << 32;
        }
        if (!Mask || !Address)
            continue;
        Size = Mask & (0ULL - Mask);
        if (Size > MAXULONG || Address > MAXULONGLONG - (Size - 1))
        {
            Status = STATUS_DEVICE_CONFIGURATION_ERROR;
            break;
        }
        ASSERT(List->Count < Count);
        Resource = &List->PartialDescriptors[List->Count++];
        Resource->Type = Port ? CmResourceTypePort : CmResourceTypeMemory;
        Resource->ShareDisposition = CmResourceShareDeviceExclusive;
        Resource->Flags = Port ? CM_RESOURCE_PORT_IO : CM_RESOURCE_MEMORY_READ_WRITE;
        if (!Port && (Value & PCI_ADDRESS_MEMORY_PREFETCHABLE))
            Resource->Flags |= CM_RESOURCE_MEMORY_PREFETCHABLE;
        Resource->u.Memory.Start.QuadPart = (LONGLONG)Address;
        Resource->u.Memory.Length = (ULONG)Size;
    }
    if (Count && Command != Disabled &&
        !LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), &Command, sizeof(Command), TRUE))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    if (!NT_SUCCESS(Status))
        return Status;

    Line = Config->u.type0.InterruptLine;
    Pin = Config->u.type0.InterruptPin;
    if (Pin && Pin <= 4)
    {
        /* A _PRT GSI need not fit in the eight-bit Interrupt Line register. */
        if (!LbpRoute(Device->Segment, (UCHAR)Device->BusNumber, (UCHAR)Device->SlotNumber.u.bits.DeviceNumber,
                      (UCHAR)Device->SlotNumber.u.bits.FunctionNumber, Pin, &Line, NULL, &Trigger) &&
            (!Line || Line == MAXUCHAR))
            return STATUS_SUCCESS;
        Resource = &List->PartialDescriptors[List->Count++];
        Resource->Type = CmResourceTypeInterrupt;
        Resource->ShareDisposition = CmResourceShareShared;
        Resource->Flags = Trigger == HAL_ACPI_TRIGGER_EDGE ? CM_RESOURCE_INTERRUPT_LATCHED : CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE;
        Resource->u.Interrupt.Level = Line;
        Resource->u.Interrupt.Vector = Line;
        Resource->u.Interrupt.Affinity = (KAFFINITY)-1;
    }
    ASSERT(List->Count <= Count + 1);
    return STATUS_SUCCESS;
}

NTSTATUS
LbpConfigurePci(PBUS_DEVICE Device, PCM_RESOURCE_LIST Resources)
{
    USHORT Command, Enabled;
    ULONG Index;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;

    PAGED_CODE();
    if (!LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), &Command, sizeof(Command), FALSE))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    Enabled = Command;
    if (!Resources)
        Resources = Device->Resources;
    if (Resources && Resources->Count)
    {
        for (Index = 0; Index < Resources->List->PartialResourceList.Count; ++Index)
        {
            Descriptor = &Resources->List->PartialResourceList.PartialDescriptors[Index];
            if (Descriptor->Type == CmResourceTypeMemory)
                Enabled |= PCI_ENABLE_MEMORY_SPACE;
            else if (Descriptor->Type == CmResourceTypePort)
                Enabled |= PCI_ENABLE_IO_SPACE;
            else if (Descriptor->Type == CmResourceTypeInterrupt)
                Enabled &= ~PCI_DISABLE_LEVEL_INTERRUPT;
        }
    }
    if (Enabled != Command && !LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), &Enabled, sizeof(Enabled), TRUE))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    return STATUS_SUCCESS;
}

NTSTATUS
LbpDiscoverPci(PBUS_DEVICE Bus)
{
    ULONG Device, Function;
    PCI_COMMON_HEADER Header;
    PCI_SLOT_NUMBER Slot = {0};
    PBUS_DEVICE Child;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Bus->Pci && Bus->Fdo);
    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    if (Bus->BusNumber > Bus->LastBus || Bus->LastBus > MAXUCHAR ||
        (Bus->Bridge && Bus->BusNumber <= Bus->Bridge->BusNumber))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    for (Device = 0; Device < PCI_MAX_DEVICES; ++Device)
    {
        Slot.u.bits.DeviceNumber = Device;
        for (Function = 0; Function < PCI_MAX_FUNCTION; ++Function)
        {
            Slot.u.bits.FunctionNumber = Function;
            if (PciHalReadConfig(Bus->Segment, Bus->BusNumber, Slot.u.AsULONG, &Header, 0, sizeof(Header)) != sizeof(Header) ||
                !Header.VendorID || Header.VendorID == PCI_INVALID_VENDORID)
            {
                if (!Function)
                    break;
                continue;
            }
            Status = LbpCreateChild(Bus, &Child);
            if (!NT_SUCCESS(Status))
                return Status;
            Child->SlotNumber = Slot;
            Child->Address = (Device << 16) | Function;
            Child->Node = LbpFindFunction(Bus->Node, Child->Address);
            C_ASSERT(sizeof(Header) == PCI_COMMON_HDR_LENGTH);
            RtlCopyMemory(&Child->PciConfig, &Header, sizeof(Header));
            Status = LbpPciResources(Child);
            if (!NT_SUCCESS(Status))
                return Status;
            if (!Function && !PCI_MULTIFUNCTION_DEVICE(&Header))
                break;
        }
    }
    return STATUS_SUCCESS;
}
