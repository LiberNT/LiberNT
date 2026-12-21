/*
 * PROJECT:     LiberNT LoongArch64 HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Select the bootstrap host bridge and interrupt topology from UEFI ACPI
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#include <ntifs.h>
#include <arc/arc.h>
#include <ndk/rtlfuncs.h>
#include <drivers/acpi/acpi.h>
#include <acpival.h>
#include "halp.h"

#define LA64_MADT_LIO_PIC 18
#define LA64_MADT_CORE_PIC 17
#define LA64_MADT_EIO_PIC 20
#define LA64_MADT_MSI_PIC 21
#define LA64_MADT_BIO_PIC 22

PHYSICAL_ADDRESS HalpLa64Rsdp;

ULONG HalpLa64ProcessorCount = 1;
ULONG HalpLa64ProcessorIds[MAXIMUM_PROCESSORS];

static
BOOLEAN
HalpLa64EnumerateProcessors(
    _In_ const DESCRIPTION_HEADER *Madt,
    _In_opt_ const DESCRIPTION_HEADER *Pptt)
{
    const UCHAR *Bytes = (const UCHAR *)Madt;
    ULONG Offset = sizeof(*Madt) + 2 * sizeof(ULONG);
    ULONG Ids[MAXIMUM_PROCESSORS], Uids[MAXIMUM_PROCESSORS], Count = 1;
    BOOLEAN FoundBoot = FALSE;

    if (HalpAcpiCheckSubtables(Bytes, Offset, Madt->Length, NULL, NULL) != HalpAcpiAccepted)
        return FALSE;
    Ids[0] = (ULONG)HalpLa64BootCpuId;
    while (Offset < Madt->Length)
    {
        const UCHAR *Pic = Bytes + Offset;
        ULONG Id, Uid, Flags, Index;

        Offset += Pic[1];
        if (Pic[0] != LA64_MADT_CORE_PIC)
            continue;
        if (Pic[1] != 15 || Pic[2] != 1)
            return FALSE;
        RtlCopyMemory(&Flags, Pic + 11, sizeof(Flags));
        if (!(Flags & 1))
            continue;
        RtlCopyMemory(&Uid, Pic + 3, sizeof(Uid));
        RtlCopyMemory(&Id, Pic + 7, sizeof(Id));
        if (Id > HALP_LA64_IPI_TARGET_MASK)
            return FALSE;
        if (Id == Ids[0])
        {
            if (FoundBoot)
                return FALSE;
            Uids[0] = Uid;
            FoundBoot = TRUE;
            continue;
        }
        for (Index = 1; Index < Count; ++Index)
            if (Ids[Index] == Id)
                return FALSE;
        if (Count == RTL_NUMBER_OF(Ids))
            return FALSE;
        Uids[Count] = Uid;
        Ids[Count++] = Id;
    }
    if (!FoundBoot)
        return FALSE;
    for (ULONG Cpu = 1; Cpu < Count; ++Cpu)
        for (ULONG Other = 0; Other < Cpu; ++Other)
            if (Uids[Cpu] == Uids[Other])
                return FALSE;
    RtlCopyMemory(HalpLa64ProcessorIds, Ids, Count * sizeof(ULONG));
    HalpLa64ProcessorCount = Count;
    HalpLa64InitializeCoreSets(Pptt, Uids);
    return TRUE;
}

static
ULONG
HalpLa64FirmwareRange(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ ULONG64 Address)
{
    PLIST_ENTRY Head = &LoaderBlock->MemoryDescriptorListHead, Link;

    if (!Address || Address >= HalpLa64PhysicalLimit)
        return 0;
    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        PMEMORY_ALLOCATION_DESCRIPTOR Entry = CONTAINING_RECORD(Link, MEMORY_ALLOCATION_DESCRIPTOR, ListEntry);
        ULONG64 Start, End;

        if (Entry->MemoryType != LoaderSpecialMemory && Entry->MemoryType != LoaderFirmwarePermanent &&
            Entry->MemoryType != LoaderFirmwareTemporary)
            continue;
        Start = (ULONG64)Entry->BasePage << PAGE_SHIFT;
        End = Start + ((ULONG64)Entry->PageCount << PAGE_SHIFT);
        if (Address >= Start && Address < End && End <= HalpLa64PhysicalLimit)
            return HalpAcpiRangeLength(Start, End, Address);
    }
    return 0;
}

static
const DESCRIPTION_HEADER *
HalpLa64ReadTable(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ ULONG64 Address)
{
    ULONG Available = HalpLa64FirmwareRange(LoaderBlock, Address);
    const UCHAR *Bytes = (const UCHAR *)(ULONG_PTR)(HalpLa64DirectMapBase | Address);
    HALP_ACPI_CHECK Check;

    if (!Available || HalpAcpiCheckTable(Bytes, Available, &Check) != HalpAcpiAccepted)
        return NULL;
    return (const DESCRIPTION_HEADER *)Bytes;
}

static
BOOLEAN
HalpLa64MatchBridge(
    _In_ const DESCRIPTION_HEADER *Mcfg,
    _In_ const DESCRIPTION_HEADER *Madt)
{
    MCFG_ALLOCATION Range;
    const UCHAR *Bytes = (const UCHAR *)Madt;
    ULONG Offset, Seen = 0;
    ULONG64 Base;
    USHORT Size, Gsi;
    ULONG Start, Count;

    if (Mcfg->Length != sizeof(*Mcfg) + sizeof(ULONG64) + sizeof(Range) ||
        !RtlEqualMemory(Mcfg->OEMID, "LOONGS", 6) ||
        !RtlEqualMemory(Mcfg->OEMTableID, "LOONGSON", 8) || Mcfg->OEMRevision != 1)
        return FALSE;
    RtlCopyMemory(&Range, (const UCHAR *)(Mcfg + 1) + sizeof(ULONG64), sizeof(Range));
    if (Range.BaseAddress != 0xEFE00000000ULL || Range.PciSegmentGroup ||
        Range.StartBusNumber || Range.EndBusNumber != 255)
        return FALSE;

    Offset = sizeof(*Madt) + 2 * sizeof(ULONG);
    if (HalpAcpiCheckSubtables(Bytes, Offset, Madt->Length, NULL, NULL) != HalpAcpiAccepted)
        return FALSE;
    while (Offset < Madt->Length)
    {
        const UCHAR *Pic = Bytes + Offset;
        ULONG Length = Pic[1];

        Offset += Length;
        if (Pic[0] != LA64_MADT_LIO_PIC && Pic[0] != LA64_MADT_EIO_PIC &&
            Pic[0] != LA64_MADT_MSI_PIC && Pic[0] != LA64_MADT_BIO_PIC)
            continue;
        if (Length < 3 || Pic[2] != 1 || (Seen & (1UL << Pic[0])))
            return FALSE;
        Seen |= 1UL << Pic[0];
        if (Pic[0] == LA64_MADT_EIO_PIC)
        {
            if (Length != 13 || Pic[3] != HALP_LA64_IRQ_HWI(1) || Pic[4] != 0)
                return FALSE;
            RtlCopyMemory(&Base, Pic + 5, sizeof(Base));
            if (Base != 3)
                return FALSE;
            continue;
        }
        if (Length < 13)
            return FALSE;
        RtlCopyMemory(&Base, Pic + 3, sizeof(Base));
        RtlCopyMemory(&Size, Pic + 11, sizeof(Size));
        if (Pic[0] == LA64_MADT_LIO_PIC)
        {
            if (Length != 23 || Base != 0x1FE01400 || Size != 0x80 || Pic[13] != HALP_LA64_IRQ_HWI(0))
                return FALSE;
            RtlCopyMemory(&Start, Pic + 15, sizeof(Start));
            if (Start != 0xFFFFFF)
                return FALSE;
        }
        else if (Pic[0] == LA64_MADT_MSI_PIC)
        {
            if (Length != 19 || Base != 0x2FF00000)
                return FALSE;
            RtlCopyMemory(&Start, Pic + 11, sizeof(Start));
            RtlCopyMemory(&Count, Pic + 15, sizeof(Count));
            if (Start != 64 || Count != 192)
                return FALSE;
        }
        else
        {
            if (Length != 17 || Base != 0xE0010000000ULL || Size != 0x1000)
                return FALSE;
            RtlCopyMemory(&Gsi, Pic + 15, sizeof(Gsi));
            if (Gsi != HalpLa64Qa612n0.PchGsiBase)
                return FALSE;
        }
    }
    return Seen == ((1UL << LA64_MADT_LIO_PIC) | (1UL << LA64_MADT_EIO_PIC) |
                    (1UL << LA64_MADT_MSI_PIC) | (1UL << LA64_MADT_BIO_PIC));
}

static
BOOLEAN
HalpLa64MatchPciFirmware(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ const FADT *Fixed)
{
    const DESCRIPTION_HEADER *Dsdt;
    ULONG64 Address;
    /* QA612N0 V1.2: AML from LSRA and PCI0._CRS through the last PCI0._PRT entry. */
    const ULONG EndOfRouting = 0x4CF;

    if (Fixed->Header.Length < FIELD_OFFSET(FADT, x_dsdt) + sizeof(Fixed->x_dsdt))
        return FALSE;
    Address = Fixed->x_dsdt.QuadPart ? Fixed->x_dsdt.QuadPart : Fixed->dsdt;
    Dsdt = HalpLa64ReadTable(LoaderBlock, Address);
    return Dsdt && Dsdt->Signature == DSDT_SIGNATURE && Dsdt->Length >= EndOfRouting &&
           RtlEqualMemory(Dsdt->OEMID, "LOONGS", 6) && RtlEqualMemory(Dsdt->OEMTableID, "LOONGSON", 8) &&
           RtlComputeCrc32(0, (const UCHAR *)(Dsdt + 1), EndOfRouting - sizeof(*Dsdt)) == 0x85A76652;
}

static
BOOLEAN
HalpLa64CheckRoot(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ ULONG64 Address)
{
    const RSDP *Root = (const RSDP *)(ULONG_PTR)(HalpLa64DirectMapBase | Address);
    const FADT *Fixed = NULL;
    const DESCRIPTION_HEADER *Xsdt, *Mcfg = NULL, *Madt = NULL, *Pptt = NULL, *Table;
    ULONG Available = HalpLa64FirmwareRange(LoaderBlock, Address), Offset;
    UCHAR Sum = 0;
    ULONG64 Entry;

    if (Available < sizeof(*Root) || Root->Signature != RSDP_SIGNATURE || Root->Revision < 2 ||
        Root->Length < sizeof(*Root) || Root->Length > Available)
        return FALSE;
    for (Offset = 0; Offset < Root->Length; ++Offset)
    {
        Sum += ((const UCHAR *)Root)[Offset];
        if (Offset == 19 && Sum)
            return FALSE;
    }
    if (Sum)
        return FALSE;
    Xsdt = HalpLa64ReadTable(LoaderBlock, Root->XsdtAddress.QuadPart);
    if (!Xsdt || Xsdt->Signature != XSDT_SIGNATURE || (Xsdt->Length - sizeof(*Xsdt)) % sizeof(Entry))
        return FALSE;
    for (Offset = sizeof(*Xsdt); Offset < Xsdt->Length; Offset += sizeof(Entry))
    {
        RtlCopyMemory(&Entry, (const UCHAR *)Xsdt + Offset, sizeof(Entry));
        Table = HalpLa64ReadTable(LoaderBlock, Entry);
        if (!Table)
            continue;
        if (Table->Signature == FADT_SIGNATURE)
        {
            if (Fixed)
                return FALSE;
            Fixed = (const FADT *)Table;
        }
        if (Table->Signature == MCFG_SIGNATURE)
        {
            if (Mcfg)
                return FALSE;
            Mcfg = Table;
        }
        if (RtlEqualMemory(&Table->Signature, "PPTT", 4))
            Pptt = Table;
        if (Table->Signature == APIC_SIGNATURE)
        {
            if (Madt)
                return FALSE;
            Madt = Table;
        }
    }
    if (!Mcfg)
        return FALSE;
    if (RtlEqualMemory(Mcfg->OEMID, "LOONGS", 6))
    {
        BOOLEAN Coherent = HalpLa64Platform.DmaCoherent;

        if (!Madt || !Fixed || HalpLa64BootCpuId || !HalpLa64MatchBridge(Mcfg, Madt) ||
            !HalpLa64MatchPciFirmware(LoaderBlock, Fixed))
            return FALSE;
        HalpLa64Platform = HalpLa64Qa612n0;
        HalpLa64Platform.DmaCoherent = Coherent;
    }
    else
    {
        MCFG_ALLOCATION Range;
        if (Mcfg->Length != sizeof(*Mcfg) + sizeof(ULONG64) + sizeof(Range))
            return FALSE;
        RtlCopyMemory(&Range, (const UCHAR *)(Mcfg + 1) + sizeof(ULONG64), sizeof(Range));
        if (Range.BaseAddress != HalpLa64Platform.PciEcamBase || Range.PciSegmentGroup ||
            Range.StartBusNumber || Range.EndBusNumber != HalpLa64Platform.PciLastBus)
            return FALSE;
    }
    if (!Madt || !HalpLa64EnumerateProcessors(Madt, Pptt))
        return FALSE;
    HalpLa64Rsdp.QuadPart = Address;
    return TRUE;
}

BOOLEAN
HalpLa64DiscoverPlatform(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PCONFIGURATION_COMPONENT_DATA Root = LoaderBlock->ConfigurationRoot, Node;
    PCM_PARTIAL_RESOURCE_LIST List;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    ACPI_BIOS_MULTI_NODE Bios;

    for (Node = Root ? Root->Child : NULL; Node; Node = Node->Sibling)
    {
        PCONFIGURATION_COMPONENT Entry = &Node->ComponentEntry;

        if (Entry->Class != AdapterClass || Entry->Type != MultiFunctionAdapter ||
            !Entry->Identifier || Entry->IdentifierLength != sizeof("ACPI BIOS") ||
            !RtlEqualMemory(Entry->Identifier, "ACPI BIOS", sizeof("ACPI BIOS")))
            continue;
        List = Node->ConfigurationData;
        if (!List || Entry->ConfigurationDataLength < FIELD_OFFSET(CM_PARTIAL_RESOURCE_LIST, PartialDescriptors[1]) + sizeof(Bios) ||
            List->Count != 1)
            return FALSE;
        Descriptor = List->PartialDescriptors;
        if (Descriptor->Type != CmResourceTypeDeviceSpecific || Descriptor->u.DeviceSpecificData.DataSize < sizeof(Bios))
            return FALSE;
        RtlCopyMemory(&Bios, Descriptor + 1, sizeof(Bios));
        return HalpLa64CheckRoot(LoaderBlock, Bios.RsdpAddress.QuadPart);
    }
    return TRUE;
}
