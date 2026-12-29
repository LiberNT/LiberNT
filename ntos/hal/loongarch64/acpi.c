/*
 * PROJECT:     LiberNT LoongArch64 HAL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Read the PCI segment and interrupt controller tables of the platform firmware
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <arc/arc.h>
#include <ndk/halfuncs.h>
#include <ndk/kefuncs.h>
#include <acpitabl.h>
#include "halp.h"

#define LA_ACPI_RSDP_SIGNATURE 0x2052545020445352ULL
#define LA_ACPI_XSDT_SIGNATURE 0x54445358UL
#define LA_ACPI_RSDT_SIGNATURE 0x54445352UL
#define LA_ACPI_MADT_SIGNATURE 0x43495041UL
#define LA_ACPI_MADT_CORE_PIC 0x11
#define LA_ACPI_MADT_EIO_PIC 0x14
#define LA_ACPI_MADT_BIO_PIC 0x16
#define LA_ACPI_MAX_TABLE (1024 * 1024)

C_ASSERT(sizeof(DESCRIPTION_HEADER) == 36);
C_ASSERT(sizeof(MCFG_TABLE_ENTRY) == 16);

LA_HAL_PLATFORM HalpLaPlatform;

static
PVOID
HalpLaMapTable(
    _In_ ULONG64 Address,
    _In_ ULONG Signature)
{
    PHYSICAL_ADDRESS Physical;
    DESCRIPTION_HEADER *Header;
    ULONG Length, Index;
    UCHAR Sum = 0;

    if (!Address)
        return NULL;
    Physical.QuadPart = (LONGLONG)Address;
    Header = MmMapIoSpace(Physical, sizeof(*Header), MmCached);
    if (!Header)
        return NULL;
    Length = Header->Length;
    if (Header->Signature != Signature || Length < sizeof(*Header) || Length > LA_ACPI_MAX_TABLE)
    {
        MmUnmapIoSpace(Header, sizeof(*Header));
        return NULL;
    }
    MmUnmapIoSpace(Header, sizeof(*Header));
    Header = MmMapIoSpace(Physical, Length, MmCached);
    if (!Header)
        return NULL;
    for (Index = 0; Index < Length; ++Index)
        Sum = (UCHAR)(Sum + ((PUCHAR)Header)[Index]);
    if (Sum || Header->Length != Length)
    {
        MmUnmapIoSpace(Header, Length);
        return NULL;
    }
    return Header;
}

static
VOID
HalpLaUnmapTable(_In_opt_ PVOID Table)
{
    if (Table)
        MmUnmapIoSpace(Table, ((DESCRIPTION_HEADER *)Table)->Length);
}

static
ULONG64
HalpLaFindRsdp(_In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PCONFIGURATION_COMPONENT_DATA Next = NULL, Entry;
    PCM_PARTIAL_RESOURCE_LIST List;
    ULONG64 Address;

    if (!LoaderBlock->ConfigurationRoot)
        return 0;
    for (;;)
    {
        Entry = KeFindConfigurationNextEntry(LoaderBlock->ConfigurationRoot,
                                             AdapterClass,
                                             MultiFunctionAdapter,
                                             NULL,
                                             &Next);
        if (!Entry)
            return 0;
        Next = Entry;
        if (!Entry->ComponentEntry.Identifier ||
            strcmp(Entry->ComponentEntry.Identifier, "ACPI BIOS"))
            continue;
        List = Entry->ConfigurationData;
        if (!List || List->Count < 1 ||
            Entry->ComponentEntry.ConfigurationDataLength < sizeof(*List) + sizeof(Address) ||
            List->PartialDescriptors[0].Type != CmResourceTypeDeviceSpecific ||
            List->PartialDescriptors[0].u.DeviceSpecificData.DataSize < sizeof(Address))
            return 0;
        RtlCopyMemory(&Address, List + 1, sizeof(Address));
        return Address;
    }
}

static
ULONG64
HalpLaFindRootTable(_In_ ULONG64 RsdpAddress, _Out_ PULONG Signature)
{
    PHYSICAL_ADDRESS Physical;
    PUCHAR Rsdp;
    ULONG64 Value = 0, Magic;
    ULONG Rsdt = 0;

    *Signature = 0;
    if (!RsdpAddress)
        return 0;
    Physical.QuadPart = (LONGLONG)RsdpAddress;
    Rsdp = MmMapIoSpace(Physical, 36, MmCached);
    if (!Rsdp)
        return 0;
    RtlCopyMemory(&Magic, Rsdp, sizeof(Magic));
    if (Magic == LA_ACPI_RSDP_SIGNATURE)
    {
        if (Rsdp[15] >= 2)
        {
            RtlCopyMemory(&Value, Rsdp + 24, sizeof(Value));
            *Signature = LA_ACPI_XSDT_SIGNATURE;
        }
        if (!Value)
        {
            RtlCopyMemory(&Rsdt, Rsdp + 16, sizeof(Rsdt));
            Value = Rsdt;
            *Signature = LA_ACPI_RSDT_SIGNATURE;
        }
    }
    MmUnmapIoSpace(Rsdp, 36);
    return Value;
}

static
VOID
HalpLaReadMcfg(_In_ PMCFG_TABLE Mcfg)
{
    ULONG Count = (Mcfg->Header.Length - FIELD_OFFSET(MCFG_TABLE, TableEntry)) / sizeof(MCFG_TABLE_ENTRY);
    MCFG_TABLE_ENTRY Entry;
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        RtlCopyMemory(&Entry, &Mcfg->TableEntry[Index], sizeof(Entry));
        if (Entry.SegmentNumber || Entry.StartBusNumber > Entry.EndBusNumber ||
            !Entry.BaseAddress || (Entry.BaseAddress & ((1ULL << 20) - 1)))
            continue;
        HalpLaPlatform.EcamBase = Entry.BaseAddress;
        HalpLaPlatform.StartBus = Entry.StartBusNumber;
        HalpLaPlatform.EndBus = Entry.EndBusNumber;
        HalpLaPlatform.EcamPresent = TRUE;
        return;
    }
}

static
VOID
HalpLaReadMadt(_In_ MAPIC *Madt)
{
    PUCHAR Cursor = (PUCHAR)Madt->APICTables;
    PUCHAR End = (PUCHAR)Madt + Madt->Header.Length;
    ULONG64 Address;
    USHORT Size, Id, GsiBase;

    while (Cursor + 2 <= End && Cursor[1] >= 2 && Cursor + Cursor[1] <= End)
    {
        if (Cursor[0] == LA_ACPI_MADT_CORE_PIC && Cursor[1] >= 15 &&
            HalpLaPlatform.CoreCount < LA_HAL_MAXIMUM_CORES)
        {
            ULONG CoreId, Flags;

            RtlCopyMemory(&CoreId, Cursor + 7, sizeof(CoreId));
            RtlCopyMemory(&Flags, Cursor + 11, sizeof(Flags));
            if (Flags & 1)
                HalpLaPlatform.CoreId[HalpLaPlatform.CoreCount++] = CoreId;
        }
        else if (Cursor[0] == LA_ACPI_MADT_EIO_PIC && Cursor[1] >= 4 && !HalpLaPlatform.EioPresent)
        {
            HalpLaPlatform.EioCascade = Cursor[3];
            HalpLaPlatform.EioPresent = TRUE;
        }
        else if (Cursor[0] == LA_ACPI_MADT_BIO_PIC && Cursor[1] >= 17 && !HalpLaPlatform.PchPicPresent)
        {
            RtlCopyMemory(&Address, Cursor + 3, sizeof(Address));
            RtlCopyMemory(&Size, Cursor + 11, sizeof(Size));
            RtlCopyMemory(&Id, Cursor + 13, sizeof(Id));
            RtlCopyMemory(&GsiBase, Cursor + 15, sizeof(GsiBase));
            if (Address && Size >= LA_PCH_PIC_REGISTER_SPAN)
            {
                HalpLaPlatform.PchPicBase = Address;
                HalpLaPlatform.PchPicSize = Size;
                HalpLaPlatform.GsiBase = GsiBase;
                HalpLaPlatform.PchPicPresent = TRUE;
            }
            UNREFERENCED_PARAMETER(Id);
        }
        Cursor += Cursor[1];
    }
}

VOID
HalpLaInitializeAcpi(_In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    DESCRIPTION_HEADER *Root, *Table;
    ULONG Signature, Width, Count, Index;
    ULONG64 Address;

    Address = HalpLaFindRootTable(HalpLaFindRsdp(LoaderBlock), &Signature);
    Root = HalpLaMapTable(Address, Signature);
    if (!Root)
        return;
    Width = (Signature == LA_ACPI_XSDT_SIGNATURE) ? sizeof(ULONG64) : sizeof(ULONG);
    Count = (Root->Length - sizeof(*Root)) / Width;
    for (Index = 0; Index < Count; ++Index)
    {
        Address = 0;
        RtlCopyMemory(&Address, (PUCHAR)(Root + 1) + Index * Width, Width);
        if (!Address)
            continue;
        if ((Table = HalpLaMapTable(Address, MCFG_TABLE_SIGNATURE)) != NULL)
        {
            if (!HalpLaPlatform.EcamPresent)
                HalpLaReadMcfg((PMCFG_TABLE)Table);
            HalpLaUnmapTable(Table);
        }
        else if ((Table = HalpLaMapTable(Address, LA_ACPI_MADT_SIGNATURE)) != NULL)
        {
            HalpLaReadMadt((MAPIC *)Table);
            HalpLaUnmapTable(Table);
        }
    }
    HalpLaUnmapTable(Root);
}
