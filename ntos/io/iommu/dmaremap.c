/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2011 NetApp, Inc.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY NETAPP, INC ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL NETAPP, INC OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

/*
 * PROJECT:     LiberNT Kernel
 * PURPOSE:     DMA remapping behind the IOMMU interface of the I/O manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Derived from sys/amd64/vmm/intel/vtd.c of FreeBSD. Translation starts with the first device that is
 * attached to a domain; every other device then passes through with the addresses it always used.
 */

#include <ntoskrnl.h>
#include "dmaremap.h"

#define NDEBUG
#include <debug.h>

struct _IOMMU_DMA_DEVICE
{
    PDEVICE_OBJECT PhysicalDeviceObject;
    PIOMMU_DMA_DOMAIN Domain;
    USHORT RequesterId;
};

static EX_PUSH_LOCK IopDmaLock;
static const IOP_DMA_HARDWARE *IopDmaHardware;
static LIST_ENTRY IopDmaDomains;
static BOOLEAN IopDmaEnabled;

static
VOID
IopDmaInvalidate(
    _In_ PIOMMU_DMA_DOMAIN Domain)
{
    if (IopDmaEnabled)
        IopDmaHardware->Invalidate(Domain);
}

static
NTSTATUS
IopDmaEnable(VOID)
{
    NTSTATUS Status;

    if (IopDmaEnabled)
        return STATUS_SUCCESS;
    Status = IopDmaHardware->Enable();
    if (NT_SUCCESS(Status))
        IopDmaEnabled = TRUE;
    return Status;
}

PULONG64
IopDmaAllocateTable(VOID)
{
    PULONG64 Table = ExAllocatePoolWithTag(NonPagedPoolNx, PAGE_SIZE, TAG_DMA_REMAP);

    if (Table != NULL)
    {
        ASSERT(BYTE_OFFSET(Table) == 0);
        RtlZeroMemory(Table, PAGE_SIZE);
    }
    return Table;
}

static
PULONG64
IopDmaTableAt(
    _In_ ULONG64 Entry)
{
    PHYSICAL_ADDRESS Address;

    Address.QuadPart = Entry & IOP_DMA_ADDRESS_MASK;
    return MmGetVirtualForPhysical(Address);
}

static
VOID
IopDmaFreeTables(
    _In_ PULONG64 Table,
    _In_ ULONG Level)
{
    ULONG Index;

    for (Index = 0; Level != 0 && Index < IOP_DMA_ENTRIES; Index++)
    {
        if (Table[Index] != 0 && !IopDmaHardware->IsPage(Table[Index], Level))
            IopDmaFreeTables(IopDmaTableAt(Table[Index]), Level - 1);
    }
    ExFreePoolWithTag(Table, TAG_DMA_REMAP);
}

/* Returns the entry for the address at the given level, or where the walk ended above it */
static
PULONG64
IopDmaWalk(
    _In_ PIOMMU_DMA_DOMAIN Domain,
    _In_ ULONG64 Logical,
    _In_ ULONG Target,
    _In_ BOOLEAN Create,
    _Out_ PULONG Reached)
{
    PULONG64 Table = Domain->Table, Entry, NewTable;
    ULONG Level;

    for (Level = IopDmaHardware->Levels - 1;; Level--)
    {
        Entry = &Table[(Logical >> (PAGE_SHIFT + 9 * Level)) & (IOP_DMA_ENTRIES - 1)];
        *Reached = Level;
        if (Level == Target || (*Entry != 0 && IopDmaHardware->IsPage(*Entry, Level)))
            return Entry;
        if (*Entry == 0)
        {
            if (!Create)
                return Entry;
            NewTable = IopDmaAllocateTable();
            if (NewTable == NULL)
                return NULL;
            WriteRelease64((volatile LONG64 *)Entry,
                           (LONG64)IopDmaHardware->TableEntry(MmGetPhysicalAddress(NewTable).QuadPart, Level));
        }
        Table = IopDmaTableAt(*Entry);
    }
}

/* Gives a large page that has the address inside it the smaller pages that let one start there */
static
NTSTATUS
IopDmaSplitAt(
    _In_ PIOMMU_DMA_DOMAIN Domain,
    _In_ ULONG64 Logical)
{
    PULONG64 Entry, Table;
    ULONG64 Physical;
    ULONG Level, Index, Access;

    for (;;)
    {
        Entry = IopDmaWalk(Domain, Logical, 0, FALSE, &Level);
        if (*Entry == 0 || (Logical & ((1ULL << (PAGE_SHIFT + 9 * Level)) - 1)) == 0)
            return STATUS_SUCCESS;
        ASSERT(Level != 0);
        ASSERT(IopDmaHardware->IsPage(*Entry, Level));

        Table = IopDmaAllocateTable();
        if (Table == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        Access = IopDmaHardware->PageAccess(*Entry);
        Physical = *Entry & IOP_DMA_ADDRESS_MASK & ~((1ULL << (PAGE_SHIFT + 9 * Level)) - 1);
        for (Index = 0; Index < IOP_DMA_ENTRIES; Index++)
        {
            Table[Index] = IopDmaHardware->PageEntry(Physical + ((ULONG64)Index << (PAGE_SHIFT + 9 * (Level - 1))),
                                                     Level - 1,
                                                     Access);
        }
        WriteRelease64((volatile LONG64 *)Entry,
                       (LONG64)IopDmaHardware->TableEntry(MmGetPhysicalAddress(Table).QuadPart, Level));
    }
}

static
BOOLEAN
IopDmaIsRange(
    _In_ ULONG64 Logical,
    _In_ ULONG64 Pages)
{
    ULONG64 Limit = 1ULL << (9 * IopDmaHardware->Levels);

    return Pages <= Limit && Logical >> PAGE_SHIFT <= Limit - Pages;
}

static
NTSTATUS
IopDmaUnmap(
    _In_ PIOMMU_DMA_DOMAIN Domain,
    _In_ ULONG64 Logical,
    _In_ ULONG64 Pages)
{
    ULONG64 End = Logical + (Pages << PAGE_SHIFT), Size;
    PULONG64 Entry;
    NTSTATUS Status;
    ULONG Level;

    ASSERT(BYTE_OFFSET(Logical) == 0);
    ASSERT(IopDmaIsRange(Logical, Pages));

    if (Pages == 0)
        return STATUS_SUCCESS;

    /* All that can fail comes before the first page goes */
    Status = IopDmaSplitAt(Domain, Logical);
    if (NT_SUCCESS(Status) && IopDmaIsRange(End, 1))
        Status = IopDmaSplitAt(Domain, End);
    if (!NT_SUCCESS(Status))
        return Status;

    while (Logical < End)
    {
        Entry = IopDmaWalk(Domain, Logical, 0, FALSE, &Level);
        Size = 1ULL << (PAGE_SHIFT + 9 * Level);
        if (*Entry != 0)
        {
            ASSERT((Logical & (Size - 1)) == 0);
            ASSERT(End - Logical >= Size);
            InterlockedExchange64((volatile LONG64 *)Entry, 0);
        }
        Logical = (Logical | (Size - 1)) + 1;
    }
    return STATUS_SUCCESS;
}

/* On failure the logical address says how far it came */
static
NTSTATUS
IopDmaMap(
    _In_ PIOMMU_DMA_DOMAIN Domain,
    _Inout_ PULONG64 Logical,
    _In_ ULONG64 Physical,
    _In_ ULONG64 Size,
    _In_ ULONG Access)
{
    ULONG64 Step;
    PULONG64 Entry;
    ULONG Level, Reached;

    while (Size != 0)
    {
        for (Level = 2; Level != 0; Level--)
        {
            Step = 1ULL << (PAGE_SHIFT + 9 * Level);
            if ((IopDmaHardware->LargePages & (1UL << (Level - 1))) != 0 &&
                ((*Logical | Physical) & (Step - 1)) == 0 && Size >= Step)
            {
                break;
            }
        }
        Entry = IopDmaWalk(Domain, *Logical, Level, TRUE, &Reached);
        if (Entry == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        /* An empty table from an earlier mapping may be in the way of a large page */
        while (Reached == Level && Level != 0 && *Entry != 0 && !IopDmaHardware->IsPage(*Entry, Level))
        {
            Level--;
            Entry = IopDmaWalk(Domain, *Logical, Level, TRUE, &Reached);
            if (Entry == NULL)
                return STATUS_INSUFFICIENT_RESOURCES;
        }
        if (Reached != Level || *Entry != 0)
            return STATUS_RESOURCE_IN_USE;
        WriteRelease64((volatile LONG64 *)Entry, (LONG64)IopDmaHardware->PageEntry(Physical, Level, Access));
        Step = 1ULL << (PAGE_SHIFT + 9 * Level);
        *Logical += Step;
        Physical += Step;
        Size -= Step;
    }
    return STATUS_SUCCESS;
}

static
PIOMMU_DMA_DOMAIN
IopDmaCreateDomain(VOID)
{
    PIOMMU_DMA_DOMAIN Domain, Other;
    PLIST_ENTRY Entry;

    Domain = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Domain), TAG_DMA_REMAP);
    if (Domain == NULL)
        return NULL;
    Domain->Table = IopDmaAllocateTable();
    if (Domain->Table == NULL)
    {
        ExFreePoolWithTag(Domain, TAG_DMA_REMAP);
        return NULL;
    }
    Domain->Devices = 0;

    for (Domain->Id = IopDmaHardware->FirstDomain; Domain->Id < IopDmaHardware->MaximumDomains; Domain->Id++)
    {
        for (Entry = IopDmaDomains.Flink; Entry != &IopDmaDomains; Entry = Entry->Flink)
        {
            Other = CONTAINING_RECORD(Entry, IOMMU_DMA_DOMAIN, Link);
            if (Other->Id == Domain->Id)
                break;
        }
        if (Entry == &IopDmaDomains)
            break;
    }
    if (Domain->Id >= IopDmaHardware->MaximumDomains)
    {
        ExFreePoolWithTag(Domain->Table, TAG_DMA_REMAP);
        ExFreePoolWithTag(Domain, TAG_DMA_REMAP);
        return NULL;
    }
    InsertTailList(&IopDmaDomains, &Domain->Link);
    return Domain;
}

static
VOID
IopDmaDestroyDomain(
    _In_ PIOMMU_DMA_DOMAIN Domain)
{
    RemoveEntryList(&Domain->Link);
    IopDmaFreeTables(Domain->Table, IopDmaHardware->Levels - 1);
    ExFreePoolWithTag(Domain, TAG_DMA_REMAP);
}

PIOMMU_DMA_DOMAIN
IopDmaCreateIdentityDomain(VOID)
{
    ULONG64 Limit = ((ULONG64)MmHighestPhysicalPage + 1) << PAGE_SHIFT, Logical = 0;
    PIOMMU_DMA_DOMAIN Domain = IopDmaCreateDomain();

    if (Domain == NULL)
        return NULL;
    /* Devices also reach each other below 4 GB */
    Limit = ROUND_UP(max(Limit, 0x100000000ULL), 0x40000000ULL);
    if (!NT_SUCCESS(IopDmaMap(Domain, &Logical, 0, Limit, IOMMU_ACCESS_READ | IOMMU_ACCESS_WRITE)))
    {
        IopDmaDestroyDomain(Domain);
        return NULL;
    }
    return Domain;
}

/* Reads which buses are behind a bridge */
BOOLEAN
IopDmaBridgeBuses(
    _In_ UCHAR Bus,
    _In_ UCHAR Device,
    _In_ UCHAR Function,
    _Out_ PUCHAR FirstBus,
    _Out_ PUCHAR LastBus)
{
    UCHAR Header[FIELD_OFFSET(PCI_COMMON_HEADER, u.type1.SubordinateBus) + 1];
    PPCI_COMMON_HEADER Config = (PPCI_COMMON_HEADER)Header;
    PCI_SLOT_NUMBER Slot = { 0 };

    Slot.u.bits.DeviceNumber = Device;
    Slot.u.bits.FunctionNumber = Function;
    if (HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, Header, 0, sizeof(Header)) != sizeof(Header) ||
        (Config->HeaderType & ~PCI_MULTIFUNCTION) != PCI_BRIDGE_TYPE || Config->u.type1.SecondaryBus <= Bus)
    {
        return FALSE;
    }
    *FirstBus = Config->u.type1.SecondaryBus;
    *LastBus = Config->u.type1.SubordinateBus;
    return TRUE;
}

/* A copy of an ACPI table, or NULL */
PVOID
IopDmaReadFirmwareTable(
    _In_ ULONG Signature,
    _In_ ULONG MinimumLength)
{
    PDESCRIPTION_HEADER Table;
    ULONG Length = 0;

    if (ExGetSystemFirmwareTable('ACPI', Signature, NULL, 0, &Length) != STATUS_BUFFER_TOO_SMALL || Length < MinimumLength)
        return NULL;
    Table = ExAllocatePoolWithTag(NonPagedPoolNx, Length, TAG_DMA_REMAP);
    if (Table == NULL)
        return NULL;
    if (!NT_SUCCESS(ExGetSystemFirmwareTable('ACPI', Signature, Table, Length, &Length)) || Table->Length > Length)
    {
        ExFreePoolWithTag(Table, TAG_DMA_REMAP);
        return NULL;
    }
    return Table;
}

static
VOID
IopDmaAcquire(VOID)
{
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&IopDmaLock);
}

static
VOID
IopDmaRelease(VOID)
{
    ExReleasePushLockExclusive(&IopDmaLock);
    KeLeaveCriticalRegion();
}

static IOMMU_DOMAIN_CREATE_EX IopDmaCreateDomainEx;
static IOMMU_DOMAIN_CREATE IopDmaCreateDomainLegacy;
static IOMMU_DOMAIN_DELETE IopDmaDeleteDomain;
static IOMMU_DEVICE_CREATE IopDmaCreateDevice;
static IOMMU_DEVICE_DELETE IopDmaDeleteDevice;
static IOMMU_DOMAIN_ATTACH_DEVICE_EX IopDmaAttachDevice;
static IOMMU_DOMAIN_DETACH_DEVICE_EX IopDmaDetachDevice;
static IOMMU_FLUSH_DOMAIN IopDmaFlushDomain;
static IOMMU_FLUSH_DOMAIN_VA_LIST IopDmaFlushDomainByVaList;
static IOMMU_MAP_LOGICAL_RANGE_EX IopDmaMapLogicalRange;
static IOMMU_MAP_LOGICAL_RANGE IopDmaMapLogicalRangeLegacy;
static IOMMU_UNMAP_LOGICAL_RANGE IopDmaUnmapLogicalRange;
static IOMMU_DEVICE_QUERY_DOMAIN_TYPES IopDmaQueryDomainTypes;

static
NTSTATUS
NTAPI
IopDmaCreateDomainEx(
    _In_ IOMMU_DMA_DOMAIN_TYPE DomainType,
    _In_ IOMMU_DMA_DOMAIN_CREATION_FLAGS Flags,
    _In_opt_ PIOMMU_DMA_LOGICAL_ALLOCATOR_CONFIG LogicalAllocatorConfig,
    _In_opt_ PIOMMU_DMA_RESERVED_REGION ReservedRegions,
    _Out_ PIOMMU_DMA_DOMAIN *DomainOut)
{
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(ReservedRegions);
    PAGED_CODE();

    /* TODO: only domains whose owner chooses the logical addresses */
    if (DomainType != DomainTypeTranslate || LogicalAllocatorConfig != NULL)
        return STATUS_NOT_SUPPORTED;
    IopDmaAcquire();
    *DomainOut = IopDmaCreateDomain();
    IopDmaRelease();
    return *DomainOut != NULL ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

static
NTSTATUS
NTAPI
IopDmaCreateDomainLegacy(
    _In_ BOOLEAN OsManagedPageTable,
    _Out_ PIOMMU_DMA_DOMAIN *DomainOut)
{
    IOMMU_DMA_DOMAIN_CREATION_FLAGS Flags = { 0 };

    if (!OsManagedPageTable)
        return STATUS_NOT_SUPPORTED;
    return IopDmaCreateDomainEx(DomainTypeTranslate, Flags, NULL, NULL, DomainOut);
}

static
NTSTATUS
NTAPI
IopDmaDeleteDomain(
    _In_ PIOMMU_DMA_DOMAIN Domain)
{
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    IopDmaAcquire();
    if (Domain->Devices != 0)
    {
        Status = STATUS_DEVICE_BUSY;
    }
    else
    {
        IopDmaInvalidate(Domain);
        IopDmaDestroyDomain(Domain);
    }
    IopDmaRelease();
    return Status;
}

static
NTSTATUS
NTAPI
IopDmaCreateDevice(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PIOMMU_DEVICE_CREATION_CONFIGURATION DeviceConfig,
    _Out_ PIOMMU_DMA_DEVICE *DmaDeviceOut)
{
    ULONG Bus, Address, Length;
    PIOMMU_DMA_DEVICE Device;
    USHORT RequesterId;
    NTSTATUS Status;

    PAGED_CODE();

    /* Input mappings are for devices whose identifiers only the firmware knows */
    if (DeviceConfig != NULL)
        return STATUS_INVALID_PARAMETER_2;

    Status = IoGetDeviceProperty(DeviceObject, DevicePropertyBusNumber, sizeof(Bus), &Bus, &Length);
    if (NT_SUCCESS(Status))
        Status = IoGetDeviceProperty(DeviceObject, DevicePropertyAddress, sizeof(Address), &Address, &Length);
    if (!NT_SUCCESS(Status))
        return Status;
    /* TODO: a device behind a bridge to conventional PCI sends its requests in the name of the bridge */
    RequesterId = (USHORT)((Bus << 8) | (((Address >> 16) & 0x1F) << 3) | (Address & 7));
    if (Bus > 0xFF)
        return STATUS_NOT_SUPPORTED;
    Status = IopDmaHardware->CheckDevice(RequesterId);
    if (!NT_SUCCESS(Status))
        return Status;

    Device = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Device), TAG_DMA_REMAP);
    if (Device == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    ObReferenceObject(DeviceObject);
    Device->PhysicalDeviceObject = DeviceObject;
    Device->Domain = NULL;
    Device->RequesterId = RequesterId;
    *DmaDeviceOut = Device;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
IopDmaDetachDevice(
    _In_ PIOMMU_DMA_DEVICE DmaDevice)
{
    NTSTATUS Status = STATUS_INVALID_PARAMETER_1;

    PAGED_CODE();
    IopDmaAcquire();
    if (DmaDevice->Domain != NULL)
    {
        ASSERT(DmaDevice->Domain->Devices > 0);
        IopDmaHardware->SetDevice(DmaDevice->RequesterId, NULL);
        IopDmaInvalidate(DmaDevice->Domain);
        DmaDevice->Domain->Devices--;
        DmaDevice->Domain = NULL;
        Status = STATUS_SUCCESS;
    }
    IopDmaRelease();
    return Status;
}

static
NTSTATUS
NTAPI
IopDmaDeleteDevice(
    _In_ PIOMMU_DMA_DEVICE DmaDevice)
{
    PAGED_CODE();
    if (DmaDevice->Domain != NULL)
        return STATUS_RESOURCE_IN_USE;
    ObDereferenceObject(DmaDevice->PhysicalDeviceObject);
    ExFreePoolWithTag(DmaDevice, TAG_DMA_REMAP);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
IopDmaAttachDevice(
    _In_ PIOMMU_DMA_DOMAIN Domain,
    _In_ PIOMMU_DMA_DEVICE DmaDevice)
{
    NTSTATUS Status;

    PAGED_CODE();
    IopDmaAcquire();
    Status = DmaDevice->Domain != NULL ? STATUS_INVALID_PARAMETER : IopDmaEnable();
    if (NT_SUCCESS(Status))
    {
        DmaDevice->Domain = Domain;
        Domain->Devices++;
        IopDmaHardware->SetDevice(DmaDevice->RequesterId, Domain);
    }
    IopDmaRelease();
    return Status;
}

static
NTSTATUS
NTAPI
IopDmaFlushDomain(
    _In_ PIOMMU_DMA_DOMAIN Domain)
{
    IopDmaAcquire();
    IopDmaInvalidate(Domain);
    IopDmaRelease();
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
IopDmaFlushDomainByVaList(
    _In_ PIOMMU_DMA_DOMAIN Domain,
    _In_ BOOLEAN LastLevel,
    _In_ ULONG Number,
    _In_ PVOID VaList)
{
    UNREFERENCED_PARAMETER(LastLevel);
    UNREFERENCED_PARAMETER(Number);
    UNREFERENCED_PARAMETER(VaList);
    return IopDmaFlushDomain(Domain);
}

/* Without a list of pages the memory is contiguous from the first one */
static
NTSTATUS
IopDmaMapPages(
    _In_ PIOMMU_DMA_DOMAIN Domain,
    _In_ ULONG Permissions,
    _In_reads_opt_(Count) const PFN_NUMBER *Pages,
    _In_ PFN_NUMBER FirstPage,
    _In_ ULONG64 Count,
    _In_ ULONG64 Logical)
{
    ULONG Access = Permissions & (IOMMU_ACCESS_READ | IOMMU_ACCESS_WRITE);
    ULONG64 Index = 0, Run, Start = Logical;
    NTSTATUS Status = STATUS_SUCCESS, Undone;

    if (BYTE_OFFSET(Logical) != 0)
        return STATUS_INVALID_PARAMETER_4;
    if (Access == 0 || Count == 0 || !IopDmaIsRange(Logical, Count))
        return STATUS_INVALID_PARAMETER;

    IopDmaAcquire();
    while (NT_SUCCESS(Status) && Index < Count)
    {
        Run = Count;
        if (Pages != NULL)
        {
            FirstPage = Pages[Index];
            for (Run = 1; Index + Run < Count && Pages[Index + Run] == FirstPage + Run; Run++)
                ;
        }
        Status = IopDmaMap(Domain, &Logical, (ULONG64)FirstPage << PAGE_SHIFT, Run << PAGE_SHIFT, Access);
        Index += Run;
    }
    if (!NT_SUCCESS(Status))
    {
        Undone = IopDmaUnmap(Domain, Start, (Logical - Start) >> PAGE_SHIFT);
        ASSERT(NT_SUCCESS(Undone));
        DBG_UNREFERENCED_LOCAL_VARIABLE(Undone);
    }
    /* With caching mode the hardware also remembers what was not there */
    IopDmaInvalidate(Domain);
    IopDmaRelease();
    return Status;
}

static
NTSTATUS
IopDmaMapMdl(
    _In_ PIOMMU_DMA_DOMAIN Domain,
    _In_ ULONG Permissions,
    _In_ PMDL Mdl,
    _In_ ULONG64 Logical)
{
    if (MmGetMdlByteOffset(Mdl) != 0 || BYTE_OFFSET(MmGetMdlByteCount(Mdl)) != 0)
        return STATUS_INVALID_PARAMETER_3;
    return IopDmaMapPages(Domain,
                          Permissions,
                          MmGetMdlPfnArray(Mdl),
                          0,
                          MmGetMdlByteCount(Mdl) >> PAGE_SHIFT,
                          Logical);
}

static
NTSTATUS
NTAPI
IopDmaMapLogicalRange(
    _In_ PIOMMU_DMA_DOMAIN Domain,
    _In_ ULONG Permissions,
    _In_ PIOMMU_MAP_PHYSICAL_ADDRESS PhysicalAddressToMap,
    _In_opt_ PIOMMU_DMA_LOGICAL_ADDRESS ExplicitLogicalAddress,
    _In_opt_ PIOMMU_DMA_LOGICAL_ADDRESS MinLogicalAddress,
    _In_opt_ PIOMMU_DMA_LOGICAL_ADDRESS MaxLogicalAddress,
    _Out_ PIOMMU_DMA_LOGICAL_ADDRESS LogicalAddressOut)
{
    PHYSICAL_ADDRESS Base;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(MinLogicalAddress);
    UNREFERENCED_PARAMETER(MaxLogicalAddress);
    PAGED_CODE();

    if (ExplicitLogicalAddress == NULL)
        return STATUS_NOT_SUPPORTED;

    switch (PhysicalAddressToMap->MapType)
    {
        case MapPhysicalAddressTypeMdl:
            Status = IopDmaMapMdl(Domain, Permissions, PhysicalAddressToMap->Mdl.Mdl, *ExplicitLogicalAddress);
            break;

        case MapPhysicalAddressTypeContiguousRange:
            Base = PhysicalAddressToMap->ContiguousRange.Base;
            if (BYTE_OFFSET(Base.QuadPart) != 0 || BYTE_OFFSET(PhysicalAddressToMap->ContiguousRange.Size) != 0)
                return STATUS_INVALID_PARAMETER_3;
            Status = IopDmaMapPages(Domain,
                                    Permissions,
                                    NULL,
                                    (PFN_NUMBER)(Base.QuadPart >> PAGE_SHIFT),
                                    PhysicalAddressToMap->ContiguousRange.Size >> PAGE_SHIFT,
                                    *ExplicitLogicalAddress);
            break;

        case MapPhysicalAddressTypePfn:
            Status = IopDmaMapPages(Domain,
                                    Permissions,
                                    PhysicalAddressToMap->PfnArray.PageFrame,
                                    0,
                                    PhysicalAddressToMap->PfnArray.NumberOfPages,
                                    *ExplicitLogicalAddress);
            break;

        default:
            return STATUS_NOT_SUPPORTED;
    }
    if (NT_SUCCESS(Status))
        *LogicalAddressOut = *ExplicitLogicalAddress;
    return Status;
}

static
NTSTATUS
NTAPI
IopDmaMapLogicalRangeLegacy(
    _In_ PIOMMU_DMA_DOMAIN Domain,
    _In_ ULONG Permissions,
    _In_ PMDL Mdl,
    _In_ ULONGLONG LogicalAddress)
{
    PAGED_CODE();
    return IopDmaMapMdl(Domain, Permissions, Mdl, LogicalAddress);
}

static
NTSTATUS
NTAPI
IopDmaUnmapLogicalRange(
    _In_ PIOMMU_DMA_DOMAIN Domain,
    _In_ ULONGLONG LogicalAddress,
    _In_ ULONGLONG NumberOfPages)
{
    NTSTATUS Status;

    PAGED_CODE();
    if (BYTE_OFFSET(LogicalAddress) != 0 || !IopDmaIsRange(LogicalAddress, NumberOfPages))
        return STATUS_INVALID_PARAMETER;
    IopDmaAcquire();
    Status = IopDmaUnmap(Domain, LogicalAddress, NumberOfPages);
    IopDmaInvalidate(Domain);
    IopDmaRelease();
    return Status;
}

static
VOID
NTAPI
IopDmaQueryDomainTypes(
    _In_ PIOMMU_DMA_DEVICE DmaDevice,
    _Out_ PULONG AvailableDomains)
{
    UNREFERENCED_PARAMETER(DmaDevice);
    *AvailableDomains = 1UL << DomainTypeTranslate;
}

/* TODO: fault reporting, identity ranges, reserved logical ranges, PASID and device information */
static
NTSTATUS
NTAPI
IopDmaNotSupported(VOID)
{
    return STATUS_NOT_SUPPORTED;
}

/* A change that has begun waits for its unit, which would not answer any more: it ends first, and the next one waits */
static
VOID
NTAPI
IopDmaSleep(VOID)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    IopDmaAcquire();
}

/* An attached device uses addresses that lead to other memory while its unit is off, so no device may run before this */
static
VOID
NTAPI
IopDmaWake(VOID)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(IopDmaLock.Locked);

    if (IopDmaEnabled)
        IopDmaHardware->Wake();
    IopDmaRelease();
}

static IOP_IOMMU_PROVIDER IopDmaProvider;

static
VOID
IopDmaFillProvider(VOID)
{
    PVOID *Routines = (PVOID *)&IopDmaProvider;
    ULONG Index;

    for (Index = 0; Index < sizeof(IopDmaProvider) / sizeof(PVOID); Index++)
        Routines[Index] = IopDmaNotSupported;

    IopDmaProvider.Legacy.CreateDomain = IopDmaCreateDomainLegacy;
    IopDmaProvider.Legacy.DeleteDomain = IopDmaDeleteDomain;
    IopDmaProvider.Legacy.FlushDomain = IopDmaFlushDomain;
    IopDmaProvider.Legacy.FlushDomainByVaList = IopDmaFlushDomainByVaList;
    IopDmaProvider.Legacy.MapLogicalRange = IopDmaMapLogicalRangeLegacy;
    IopDmaProvider.Legacy.UnmapLogicalRange = IopDmaUnmapLogicalRange;
    IopDmaProvider.Extended.CreateDomainEx = IopDmaCreateDomainEx;
    IopDmaProvider.Extended.DeleteDomain = IopDmaDeleteDomain;
    IopDmaProvider.Extended.AttachDeviceEx = IopDmaAttachDevice;
    IopDmaProvider.Extended.DetachDeviceEx = IopDmaDetachDevice;
    IopDmaProvider.Extended.FlushDomain = IopDmaFlushDomain;
    IopDmaProvider.Extended.FlushDomainByVaList = IopDmaFlushDomainByVaList;
    IopDmaProvider.Extended.MapLogicalRangeEx = IopDmaMapLogicalRange;
    IopDmaProvider.Extended.UnmapLogicalRange = IopDmaUnmapLogicalRange;
    IopDmaProvider.Extended.QueryAvailableDomainTypes = IopDmaQueryDomainTypes;
    IopDmaProvider.Extended.CreateDevice = IopDmaCreateDevice;
    IopDmaProvider.Extended.DeleteDevice = IopDmaDeleteDevice;
    IopDmaProvider.Sleep = IopDmaSleep;
    IopDmaProvider.Wake = IopDmaWake;
}

/* Finds the remapping hardware. Nothing about it changes before the first device is attached to a domain. */
NTSTATUS
NTAPI
IopInitializeDmaRemapping(VOID)
{
    PAGED_CODE();

    IopDmaHardware = IopFindIntelRemapping();
    if (IopDmaHardware == NULL)
        IopDmaHardware = IopFindAmdRemapping();
    if (IopDmaHardware == NULL)
        return STATUS_NOT_SUPPORTED;

    ExInitializePushLock(&IopDmaLock);
    InitializeListHead(&IopDmaDomains);
    IopDmaFillProvider();
    return IopRegisterIommuProvider(&IopDmaProvider);
}

/* TODO: remap interrupts */
BOOLEAN
NTAPI
IopIommuRemapsInterrupts(VOID)
{
    return FALSE;
}
