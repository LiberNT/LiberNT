/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCI identity and address ranges of an ATA controller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "channels.h"

/* The part of the configuration header that every bus driver can deliver */
#define PCI_HEADER_LENGTH   RTL_SIZEOF_THROUGH_FIELD(PCI_COMMON_HEADER, u.type0.SubSystemID)

static
CODE_SEG("PAGE")
PCM_PARTIAL_RESOURCE_DESCRIPTOR
PciIdeXFindResource(
    _In_ PCM_RESOURCE_LIST Resources,
    _In_ UCHAR Type,
    _In_ ULONGLONG Address)
{
    PCM_PARTIAL_RESOURCE_LIST List = &Resources->List[0].PartialResourceList;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    ULONG i;

    PAGED_CODE();

    for (i = 0; i < List->Count; ++i)
    {
        Descriptor = &List->PartialDescriptors[i];
        if (Descriptor->Type != Type)
            continue;

        if (Type == CmResourceTypeInterrupt || (ULONGLONG)Descriptor->u.Generic.Start.QuadPart == Address)
            return Descriptor;
    }

    return NULL;
}

/* A resource belongs to the base address register that holds its address. 64-bit memory takes two registers */
static
CODE_SEG("PAGE")
VOID
PciIdeXAssignAddressRanges(
    _Inout_ PATA_CONTROLLER Controller,
    _In_ PCM_RESOURCE_LIST Resources,
    _In_reads_(PCI_TYPE0_ADDRESSES) const ULONG *BaseAddresses)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    ULONGLONG Address;
    BOOLEAN IsMemory;
    ULONG i, Bar;

    PAGED_CODE();

    for (i = 0; i < PCI_TYPE0_ADDRESSES; ++i)
    {
        Bar = i;
        IsMemory = !(BaseAddresses[Bar] & PCI_ADDRESS_IO_SPACE);
        Address = BaseAddresses[Bar] & (IsMemory ? PCI_ADDRESS_MEMORY_ADDRESS_MASK : PCI_ADDRESS_IO_ADDRESS_MASK);

        if (IsMemory &&
            (BaseAddresses[Bar] & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT &&
            Bar < PCI_TYPE0_ADDRESSES - 1)
        {
            Address |= (ULONGLONG)BaseAddresses[++i] << 32;
        }

        if (!Address)
            continue;

        Descriptor = PciIdeXFindResource(Resources, IsMemory ? CmResourceTypeMemory : CmResourceTypePort, Address);
        if (!Descriptor)
            continue;

        Controller->AccessRange[Bar].Flags = IsMemory ? RANGE_IS_VALID | RANGE_IS_MEMORY : RANGE_IS_VALID;
        Controller->AccessRange[Bar].IoBase = (PVOID)(ULONG_PTR)Address;
        Controller->AccessRange[Bar].Length = Descriptor->u.Generic.Length;
    }
}

CODE_SEG("PAGE")
NTSTATUS
PciIdeXReadConfiguration(
    _Inout_ PATA_CONTROLLER Controller,
    _In_opt_ PCM_RESOURCE_LIST ResourcesTranslated)
{
    PCI_COMMON_HEADER Header;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Interrupt;

    PAGED_CODE();

    if (Controller->GetBusData(Controller->BusInterfaceContext,
                               PCI_WHICHSPACE_CONFIG,
                               &Header,
                               0,
                               PCI_HEADER_LENGTH) != PCI_HEADER_LENGTH)
    {
        return STATUS_IO_DEVICE_ERROR;
    }

    Controller->Pci.VendorID = Header.VendorID;
    Controller->Pci.DeviceID = Header.DeviceID;
    Controller->Pci.Command = Header.Command;
    Controller->Pci.RevisionID = Header.RevisionID;
    Controller->Pci.ProgIf = Header.ProgIf;
    Controller->Pci.SubClass = Header.SubClass;
    Controller->Pci.BaseClass = Header.BaseClass;
    Controller->Pci.CacheLineSize = Header.CacheLineSize;
    Controller->Pci.SubVendorID = Header.u.type0.SubVendorID;
    Controller->Pci.SubSystemID = Header.u.type0.SubSystemID;

    if (!ResourcesTranslated)
        return STATUS_SUCCESS;

    Interrupt = PciIdeXFindResource(ResourcesTranslated, CmResourceTypeInterrupt, 0);
    if (Interrupt)
        Controller->InterruptDesc = *Interrupt;

    PciIdeXAssignAddressRanges(Controller, ResourcesTranslated, Header.u.type0.BaseAddresses);

    return STATUS_SUCCESS;
}

/* The address of a range in memory is the physical one until its first user has it mapped */
CODE_SEG("PAGE")
PVOID
AtaCtrlPciMapBar(
    _In_ PATA_CONTROLLER Controller,
    _In_range_(0, PCI_TYPE0_ADDRESSES) ULONG Index,
    _In_ ULONG MinimumIoLength)
{
    PHYSICAL_ADDRESS Address;
    PVOID Mapping;

    PAGED_CODE();

    if (!(Controller->AccessRange[Index].Flags & RANGE_IS_VALID) ||
        Controller->AccessRange[Index].Length < MinimumIoLength)
    {
        return NULL;
    }

    if ((Controller->AccessRange[Index].Flags & (RANGE_IS_MEMORY | RANGE_IS_MAPPED)) == RANGE_IS_MEMORY)
    {
        Address.QuadPart = (ULONG_PTR)Controller->AccessRange[Index].IoBase;
        Mapping = MmMapIoSpace(Address, Controller->AccessRange[Index].Length, MmNonCached);
        if (!Mapping)
            return NULL;

        Controller->AccessRange[Index].IoBase = Mapping;
        Controller->AccessRange[Index].Flags |= RANGE_IS_MAPPED;
    }

    return Controller->AccessRange[Index].IoBase;
}

CODE_SEG("PAGE")
VOID
PciIdeXReleaseAddressRanges(
    _Inout_ PATA_CONTROLLER Controller)
{
    ULONG i;

    PAGED_CODE();

    for (i = 0; i < RTL_NUMBER_OF(Controller->AccessRange); ++i)
    {
        if (Controller->AccessRange[i].Flags & RANGE_IS_MAPPED)
            MmUnmapIoSpace(Controller->AccessRange[i].IoBase, Controller->AccessRange[i].Length);

        Controller->AccessRange[i].Flags = 0;
    }

    Controller->InterruptDesc.Type = CmResourceTypeNull;
}
