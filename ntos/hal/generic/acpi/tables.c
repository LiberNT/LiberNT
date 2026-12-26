/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Snapshot ACPI system description tables from the loader memory map
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hal.h>
#include <acpifault.h>
#include <acpival.h>
#include <debug.h>

C_ASSERT(sizeof(DESCRIPTION_HEADER) == HALP_ACPI_HEADER_SIZE);

LIST_ENTRY HalpAcpiTableCacheList;
PHYSICAL_ADDRESS HalpAcpiRsdpAddress;
PHYSICAL_ADDRESS HalpAcpiRootTablePhysicalAddress;

enum { HalpCacheEmpty, HalpCacheBuilding, HalpCacheReady };
static volatile LONG HalpCacheState;

PFN_COUNT
NTAPI
HalpAcpiPagesForRange(
    _In_ PHYSICAL_ADDRESS BaseAddress,
    _In_ ULONG Length)
{
    ULONGLONG Offset = BaseAddress.LowPart & (PAGE_SIZE - 1);

    return Length ? (PFN_COUNT)((Offset + Length + PAGE_SIZE - 1) >> PAGE_SHIFT) : 0;
}

PHYSICAL_ADDRESS
NTAPI
HalpAcpiSelectFadtPointer(
    _In_ ULONG LegacyPointer,
    _In_ PHYSICAL_ADDRESS ExtendedPointer)
{
    if (!ExtendedPointer.QuadPart)
        ExtendedPointer.QuadPart = LegacyPointer;
    return ExtendedPointer;
}

static
BOOLEAN
HalpAcpiMatchId(
    _In_reads_bytes_(Size) const UCHAR *Field,
    _In_ SIZE_T Size,
    _In_opt_ PCSTR Id)
{
    ASSERT(Field != NULL);
    ASSERT(Size == sizeof(((PDESCRIPTION_HEADER)0)->OEMID) || Size == sizeof(((PDESCRIPTION_HEADER)0)->OEMTableID));
    return !Id || strncmp((PCSTR)Field, Id, Size) == 0;
}

static
PDESCRIPTION_HEADER
HalpFindTable(
    _In_ ULONG Signature,
    _In_opt_ PCSTR OemId,
    _In_opt_ PCSTR OemTableId)
{
    PLIST_ENTRY Head = &HalpAcpiTableCacheList, Link;

    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        PDESCRIPTION_HEADER Table = &CONTAINING_RECORD(Link, ACPI_CACHED_TABLE, Links)->Header;

        if (Table->Signature == Signature &&
            HalpAcpiMatchId(Table->OEMID, sizeof(Table->OEMID), OemId) &&
            HalpAcpiMatchId(Table->OEMTableID, sizeof(Table->OEMTableID), OemTableId))
            return Table;
    }
    return NULL;
}

PVOID
NTAPI
HaliGetCachedAcpiTable(
    _In_ ULONG Signature,
    _In_opt_ PCSTR OemId,
    _In_opt_ PCSTR OemTableId)
{
    if (ReadAcquire(&HalpCacheState) != HalpCacheReady)
        return NULL;
    return HalpFindTable(Signature, OemId, OemTableId);
}

PDESCRIPTION_HEADER
NTAPI
HalpAcpiGetCachedTable(
    _In_ ULONG Signature)
{
    return HaliGetCachedAcpiTable(Signature, NULL, NULL);
}

BOOLEAN
NTAPI
HalpAcpiFirmwareDescribesDevices(VOID)
{
    PDESCRIPTION_HEADER Fixed = HalpAcpiGetCachedTable(FADT_SIGNATURE);

    return Fixed && !(HalpAcpiMatchId(Fixed->OEMID, sizeof(Fixed->OEMID), "LBRNT ") &&
                      HalpAcpiMatchId(Fixed->OEMTableID, sizeof(Fixed->OEMTableID), "DTPLATFM"));
}

VOID
NTAPI
HalpAcpiCacheTable(
    _In_ PDESCRIPTION_HEADER TableHeader)
{
    PACPI_CACHED_TABLE Entry = CONTAINING_RECORD(TableHeader, ACPI_CACHED_TABLE, Header);

    ASSERT(ReadAcquire(&HalpCacheState) == HalpCacheBuilding);
    ASSERT(TableHeader->Length >= sizeof(*TableHeader));
    InsertTailList(&HalpAcpiTableCacheList, &Entry->Links);
}

static
PDESCRIPTION_HEADER
HalpSnapshotTable(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PDESCRIPTION_HEADER TableHeader,
    _In_ ULONG Length)
{
    ULONGLONG Bytes = FIELD_OFFSET(ACPI_CACHED_TABLE, Header) + (ULONGLONG)Length;
    PFN_COUNT Pages;
    PHYSICAL_ADDRESS Physical;
    PACPI_CACHED_TABLE Copy;

    ASSERT(ReadAcquire(&HalpCacheState) == HalpCacheBuilding);
    if (!LoaderBlock || Length < sizeof(*TableHeader) || Bytes > MAXULONG_PTR - (PAGE_SIZE - 1))
        return NULL;
    Pages = (PFN_COUNT)((Bytes + PAGE_SIZE - 1) >> PAGE_SHIFT);
    Physical.QuadPart = HalpAllocPhysicalMemory(LoaderBlock, HALP_ACPI_MAX_PHYSICAL_ADDRESS, Pages, FALSE);
    if (!Physical.QuadPart)
        return NULL;
    Copy = HalpAcpiMapCachedTable(Physical, Pages);
    if (!Copy)
        return NULL;
    RtlZeroMemory(Copy, (SIZE_T)Pages << PAGE_SHIFT);
    RtlCopyMemory(&Copy->Header, TableHeader, Length);
    Copy->Header.Length = Length;
    return &Copy->Header;
}

PVOID
NTAPI
HalpAcpiCopyBiosTable(
    _In_opt_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PDESCRIPTION_HEADER TableHeader)
{
    return HalpSnapshotTable(LoaderBlock, TableHeader, TableHeader->Length);
}

static
BOOLEAN
HalpCheckDescription(
    _In_ PDESCRIPTION_HEADER Table,
    _In_ ULONG Available,
    _In_ BOOLEAN Override)
{
    HALP_ACPI_CHECK Check;
    HALP_ACPI_VERDICT Verdict = HalpAcpiCheckTable((const UCHAR *)Table, Available, &Check);

    if (Verdict == HalpAcpiAccepted)
        return TRUE;
    if (Verdict == HalpAcpiBadChecksum)
    {
        HalpAcpiRecordFault(Check.Signature, HalpAcpiFaultBadChecksum, 0, 0, Check.Sum, Check.Length);
        return !Override;
    }
    HalpAcpiRecordFault(Check.Signature, Verdict == HalpAcpiBadLength ? HalpAcpiFaultBadLength : HalpAcpiFaultBadSignature,
                        0, 0, Check.Length, Available);
    return FALSE;
}

static
ULONG
HalpFirmwareBytes(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ ULONGLONG Address)
{
    PLIST_ENTRY Head = &LoaderBlock->MemoryDescriptorListHead, Link;

    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        PMEMORY_ALLOCATION_DESCRIPTOR Range = CONTAINING_RECORD(Link, MEMORY_ALLOCATION_DESCRIPTOR, ListEntry);
        ULONGLONG Base = Range->BasePage, Pages = Range->PageCount;

        ULONG Size;

        if (Range->MemoryType == LoaderFree || Range->MemoryType == LoaderBad ||
            Base > (MAXULONGLONG >> PAGE_SHIFT) || Pages > (MAXULONGLONG >> PAGE_SHIFT) - Base)
            continue;
        Size = HalpAcpiRangeLength(Base << PAGE_SHIFT, (Base + Pages) << PAGE_SHIFT, Address);
        if (Size)
            return Size;
    }
    return 0;
}

static
PDESCRIPTION_HEADER
HalpReadFirmwareTable(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PHYSICAL_ADDRESS Address,
    _In_ ULONG Expected,
    _In_opt_ PLIST_ENTRY Overrides)
{
    ULONG Available = HalpFirmwareBytes(LoaderBlock, Address.QuadPart);
    ULONG Length, Signature;
    PFN_COUNT Pages;
    PDESCRIPTION_HEADER Table, Copy = NULL;

    if (!Address.QuadPart || Available < sizeof(*Table))
    {
        HalpAcpiRecordFault(Expected, HalpAcpiFaultBadLength, 0, 0, sizeof(*Table), Available);
        return NULL;
    }
    Pages = HalpAcpiPagesForRange(Address, sizeof(*Table));
    Table = HalpMapPhysicalMemory64(Address, Pages);
    if (!Table)
        return NULL;
    Signature = Table->Signature;
    Length = Table->Length;
    HalpUnmapVirtualAddress(Table, Pages);

    if (Expected && Signature != Expected && !(Expected == XSDT_SIGNATURE && Signature == RSDT_SIGNATURE))
    {
        HalpAcpiRecordFault(Signature, HalpAcpiFaultBadSignature, 0, 0, Signature, Expected);
        return NULL;
    }
    if (Length < sizeof(*Table) || Length > Available)
    {
        HalpAcpiRecordFault(Signature, HalpAcpiFaultBadLength, 0, 0, Length, Available);
        return NULL;
    }

    Pages = HalpAcpiPagesForRange(Address, Length);
    Table = HalpMapPhysicalMemory64(Address, Pages);
    if (!Table)
        return NULL;
    if (Table->Length == Length && Table->Signature == Signature && HalpCheckDescription(Table, Length, FALSE))
    {
        if (Signature == SSDT_SIGNATURE && Overrides)
        {
            PLIST_ENTRY Link;
            for (Link = Overrides->Flink; Link != Overrides; Link = Link->Flink)
            {
                PDESCRIPTION_HEADER Entry = &CONTAINING_RECORD(Link, ACPI_CACHED_TABLE, Links)->Header;

                ASSERT(Entry->Signature == SSDT_SIGNATURE);
                if (RtlEqualMemory(Entry->OEMID, Table->OEMID, sizeof(Entry->OEMID)) &&
                    RtlEqualMemory(Entry->OEMTableID, Table->OEMTableID, sizeof(Entry->OEMTableID)))
                {
                    RemoveEntryList(Link);
                    Copy = Entry;
                    break;
                }
            }
        }
        if (!Copy)
            Copy = HalpSnapshotTable(LoaderBlock, Table, Length);
        if (Copy)
            Copy->Signature = Signature;
    }
    HalpUnmapVirtualAddress(Table, Pages);
    if (Copy)
        HalpAcpiCacheTable(Copy);
    return Copy;
}

static
BOOLEAN
HalpFindAcpiRoot(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _Out_ PACPI_BIOS_MULTI_NODE Node)
{
    PCONFIGURATION_COMPONENT_DATA Component, Previous = NULL;
    PCM_PARTIAL_RESOURCE_LIST List;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    ULONG Offset = FIELD_OFFSET(CM_PARTIAL_RESOURCE_LIST, PartialDescriptors) + sizeof(*Descriptor);

    if (!LoaderBlock->ConfigurationRoot)
        return FALSE;
    for (;;)
    {
        Component = KeFindConfigurationNextEntry(LoaderBlock->ConfigurationRoot, AdapterClass, MultiFunctionAdapter, NULL, &Previous);
        if (!Component)
            return FALSE;
        Previous = Component;
        if (Component->ComponentEntry.Identifier &&
            Component->ComponentEntry.IdentifierLength == sizeof("ACPI BIOS") &&
            RtlEqualMemory(Component->ComponentEntry.Identifier, "ACPI BIOS", sizeof("ACPI BIOS")))
            break;
    }

    List = Component->ConfigurationData;
    if (!List || Component->ComponentEntry.ConfigurationDataLength < Offset + sizeof(*Node) || List->Count != 1)
        return FALSE;
    Descriptor = List->PartialDescriptors;
    if (Descriptor->Type != CmResourceTypeDeviceSpecific || Descriptor->u.DeviceSpecificData.DataSize < sizeof(*Node) ||
        Descriptor->u.DeviceSpecificData.DataSize > Component->ComponentEntry.ConfigurationDataLength - Offset)
        return FALSE;
    RtlCopyMemory(Node, Descriptor + 1, sizeof(*Node));
    return Node->RsdtAddress.QuadPart != 0;
}

static
VOID
HalpAcpiOverrides(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PLIST_ENTRY Overrides)
{
    PLOADER_PARAMETER_EXTENSION Extension = LoaderBlock->Extension;
    PUCHAR Cursor;
    ULONG Remaining;

    if (!Extension || Extension->Size < RTL_SIZEOF_THROUGH_FIELD(LOADER_PARAMETER_EXTENSION, AcpiTableSize) ||
        (ULONG_PTR)Extension->AcpiTable <= 1)
        return;
    Cursor = Extension->AcpiTable;
    Remaining = Extension->AcpiTableSize;
    while (Remaining)
    {
        PDESCRIPTION_HEADER Table = (PDESCRIPTION_HEADER)Cursor, Copy;

        if (HalpCheckDescription(Table, Remaining, TRUE))
        {
            Copy = HalpAcpiCopyBiosTable(LoaderBlock, Table);
            if (Copy && Copy->Signature == SSDT_SIGNATURE)
                InsertTailList(Overrides, &CONTAINING_RECORD(Copy, ACPI_CACHED_TABLE, Header)->Links);
            else if (Copy)
                HalpAcpiCacheTable(Copy);
        }
        else if (Remaining < sizeof(*Table) || Table->Length < sizeof(*Table) || Table->Length > Remaining)
            break;
        Remaining -= Table->Length;
        Cursor += Table->Length;
    }
}

static
VOID
HalpCacheDsdt(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PFADT Fixed = (PFADT)HalpFindTable(FADT_SIGNATURE, NULL, NULL);
    PHYSICAL_ADDRESS Extended = {0}, Address;

    if (!Fixed || Fixed->Header.Length < RTL_SIZEOF_THROUGH_FIELD(FADT, dsdt) || HalpFindTable(DSDT_SIGNATURE, NULL, NULL))
        return;
    if (Fixed->Header.Length >= RTL_SIZEOF_THROUGH_FIELD(FADT, x_dsdt))
        Extended = Fixed->x_dsdt;
    Address = HalpAcpiSelectFadtPointer(Fixed->dsdt, Extended);
    if (Address.QuadPart)
        HalpReadFirmwareTable(LoaderBlock, Address, DSDT_SIGNATURE, NULL);
}

NTSTATUS
NTAPI
HalpAcpiTableCacheInit(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    ACPI_BIOS_MULTI_NODE Node;
    LIST_ENTRY Overrides;
    PDESCRIPTION_HEADER Root;
    ULONG Width, Offset;
    LONG State;

    ASSERT(LoaderBlock != NULL);
    State = InterlockedCompareExchange(&HalpCacheState, HalpCacheBuilding, HalpCacheEmpty);
    if (State != HalpCacheEmpty)
        return State == HalpCacheReady ? STATUS_SUCCESS : STATUS_DEVICE_NOT_READY;

    InitializeListHead(&HalpAcpiTableCacheList);
    if (!HalpFindAcpiRoot(LoaderBlock, &Node))
        goto Failed;
    Root = HalpReadFirmwareTable(LoaderBlock, Node.RsdtAddress, XSDT_SIGNATURE, NULL);
    if (!Root)
        goto Failed;
    HalpAcpiRsdpAddress = Node.RsdpAddress;
    HalpAcpiRootTablePhysicalAddress = Node.RsdtAddress;
    InitializeListHead(&Overrides);
    HalpAcpiOverrides(LoaderBlock, &Overrides);
    Width = Root->Signature == XSDT_SIGNATURE ? sizeof(ULONGLONG) : sizeof(ULONG);
    Offset = sizeof(*Root);
    while (Root->Length - Offset >= Width)
    {
        PHYSICAL_ADDRESS Address = {0};

        RtlCopyMemory(&Address, (PUCHAR)Root + Offset, Width);
        if (Address.QuadPart && Address.QuadPart != Node.RsdtAddress.QuadPart)
            HalpReadFirmwareTable(LoaderBlock, Address, 0, &Overrides);
        Offset += Width;
    }
    if (Offset != Root->Length)
        HalpAcpiRecordFault(Root->Signature, HalpAcpiFaultEntryLength, 0, Offset, Root->Length - Offset, Width);
    while (!IsListEmpty(&Overrides))
    {
        PLIST_ENTRY Link = RemoveHeadList(&Overrides);
        HalpAcpiCacheTable(&CONTAINING_RECORD(Link, ACPI_CACHED_TABLE, Links)->Header);
    }
    HalpCacheDsdt(LoaderBlock);
    WriteRelease(&HalpCacheState, HalpCacheReady);
    return STATUS_SUCCESS;

Failed:
    WriteRelease(&HalpCacheState, HalpCacheEmpty);
    return STATUS_NOT_FOUND;
}

PVOID
NTAPI
HalpAcpiGetTable(
    _In_opt_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ ULONG Signature)
{
    if (LoaderBlock && ReadAcquire(&HalpCacheState) != HalpCacheReady && !NT_SUCCESS(HalpAcpiTableCacheInit(LoaderBlock)))
        return NULL;
    return HalpAcpiGetCachedTable(Signature);
}

PVOID
NTAPI
HalAcpiGetTable(
    _In_opt_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ ULONG Signature)
{
    return HalpAcpiGetTable(LoaderBlock, Signature);
}

CODE_SEG("INIT")
VOID
NTAPI
HalpAcpiLogTables(
    _In_ PFADT Fadt)
{
    PLIST_ENTRY Head = &HalpAcpiTableCacheList, Link;

    ASSERT(Fadt != NULL);
    ASSERT(ReadAcquire(&HalpCacheState) == HalpCacheReady);
    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        PDESCRIPTION_HEADER Header = &CONTAINING_RECORD(Link, ACPI_CACHED_TABLE, Links)->Header;

        DbgPrint("ACPI: %.4s rev %u, %lu bytes (%.6s %.8s)\n", (PCSTR)&Header->Signature,
                 Header->Revision, Header->Length, Header->OEMID, Header->OEMTableID);
    }
}

PVOID
LbpFirmwareTable(ULONG Index)
{
    PLIST_ENTRY Head = &HalpAcpiTableCacheList, Link;

    if (ReadAcquire(&HalpCacheState) != HalpCacheReady)
        return NULL;
    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        if (!Index--)
            return &CONTAINING_RECORD(Link, ACPI_CACHED_TABLE, Links)->Header;
    }
    return NULL;
}
