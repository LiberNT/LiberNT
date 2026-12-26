/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Firmware table access through the standalone HAL dispatch table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"
#include <libernt/drivers/acpi/acpi.h>

typedef struct _BUS_TABLE_LIST
{
    ULONG Count;
    PDESCRIPTION_HEADER Tables[ANYSIZE_ARRAY];
} BUS_TABLE_LIST, *PBUS_TABLE_LIST;

static PBUS_TABLE_LIST LbpTableList;

static PDESCRIPTION_HEADER
LbpCopyTable(PHYSICAL_ADDRESS Address)
{
    PDESCRIPTION_HEADER Mapping, Copy;
    ULONG Length;

    if (!Address.QuadPart)
        return NULL;
    Mapping = MmMapIoSpace(Address, sizeof(*Mapping), MmCached);
    if (!Mapping)
        return NULL;
    Length = Mapping->Length;
    MmUnmapIoSpace(Mapping, sizeof(*Mapping));
    if (Length < sizeof(*Mapping))
        return NULL;
    Mapping = MmMapIoSpace(Address, Length, MmCached);
    if (!Mapping)
        return NULL;
    Copy = ExAllocatePoolWithTag(PagedPool, Length, BUS_TAG);
    if (Copy)
    {
        RtlCopyMemory(Copy, Mapping, Length);
        Copy->Length = Length;
    }
    MmUnmapIoSpace(Mapping, Length);
    return Copy;
}

static BOOLEAN
LbpTableListed(PBUS_TABLE_LIST List, PDESCRIPTION_HEADER Table)
{
    for (ULONG I = 0; I < List->Count; I++)
    {
        if (List->Tables[I] == Table ||
            (List->Tables[I]->Length == Table->Length && RtlEqualMemory(List->Tables[I], Table, Table->Length)))
            return TRUE;
    }
    return FALSE;
}

static PDESCRIPTION_HEADER
LbpDifferentiatedTable(VOID)
{
    PDESCRIPTION_HEADER Table = HalGetCachedAcpiTable(DSDT_SIGNATURE, NULL, NULL);
    PFADT Fixed;
    PHYSICAL_ADDRESS Address = {0};

    if (Table)
        return Table;
    Fixed = HalGetCachedAcpiTable(FADT_SIGNATURE, NULL, NULL);
    if (!Fixed || Fixed->Header.Length < RTL_SIZEOF_THROUGH_FIELD(FADT, dsdt))
        return NULL;
    if (Fixed->Header.Length >= RTL_SIZEOF_THROUGH_FIELD(FADT, x_dsdt))
        Address = Fixed->x_dsdt;
    if (!Address.QuadPart)
        Address.QuadPart = Fixed->dsdt;
    Table = LbpCopyTable(Address);
    if (Table && Table->Signature != DSDT_SIGNATURE)
    {
        ExFreePoolWithTag(Table, BUS_TAG);
        Table = NULL;
    }
    return Table;
}

static BOOLEAN
LbpValidChecksum(PDESCRIPTION_HEADER Table)
{
    UCHAR Sum = 0;

    ASSERT(Table->Length >= sizeof(*Table));
    for (ULONG I = 0; I < Table->Length; ++I)
        Sum += ((PUCHAR)Table)[I];
    return Sum == 0;
}

static VOID
LbpLoadSecondaryTables(PBUS_TABLE_LIST List, SIZE_T Capacity, PUCHAR Cursor, ULONG Remaining)
{
    ULONG FirmwareCount = List->Count, End = FirmwareCount;

    ASSERT(Cursor != NULL);
    ASSERT(FirmwareCount <= Capacity);
    while (Remaining >= sizeof(DESCRIPTION_HEADER))
    {
        PDESCRIPTION_HEADER Table = (PDESCRIPTION_HEADER)Cursor;
        ULONG Length = Table->Length, Padding;

        if (Length < sizeof(*Table) || Length > Remaining)
            break;
        if (Table->Signature == SSDT_SIGNATURE && LbpValidChecksum(Table))
        {
            PDESCRIPTION_HEADER Copy = ExAllocatePoolWithTag(PagedPool, Length, BUS_TAG);

            if (!Copy)
            {
                DPRINT1("ACPI: failed to copy a loader SSDT of %lu bytes\n", Length);
                break;
            }
            RtlCopyMemory(Copy, Table, Length);
            ASSERT(End < Capacity);
            List->Tables[End++] = Copy;
        }
        Remaining -= Length;
        Padding = (0u - Length) & 7;
        if (Remaining <= Padding)
            break;
        Cursor += Length + Padding;
        Remaining -= Padding;
    }
    for (ULONG I = 0; I < FirmwareCount; ++I)
    {
        PDESCRIPTION_HEADER Entry = List->Tables[I];

        if (Entry->Signature != SSDT_SIGNATURE)
            continue;
        for (ULONG J = FirmwareCount; J < End; ++J)
        {
            PDESCRIPTION_HEADER Copy = List->Tables[J];

            if (Copy && RtlEqualMemory(Entry->OEMID, Copy->OEMID, sizeof(Entry->OEMID)) &&
                RtlEqualMemory(Entry->OEMTableID, Copy->OEMTableID, sizeof(Entry->OEMTableID)))
            {
                ASSERT(Copy->Signature == SSDT_SIGNATURE);
                List->Tables[I] = Copy;
                List->Tables[J] = NULL;
                ExFreePoolWithTag(Entry, BUS_TAG);
                break;
            }
        }
    }
    for (ULONG J = FirmwareCount; J < End; ++J)
    {
        ASSERT(List->Count <= J);
        if (List->Tables[J])
            List->Tables[List->Count++] = List->Tables[J];
    }
}

static PBUS_TABLE_LIST
LbpBuildTableList(VOID)
{
    PDESCRIPTION_HEADER Root, Table, Cached;
    PBUS_TABLE_LIST List;
    PLOADER_PARAMETER_EXTENSION Extension = KeLoaderBlock ? KeLoaderBlock->Extension : NULL;
    ULONG Width = sizeof(ULONGLONG), Count, I, Size = 0;
    SIZE_T Capacity;

    PAGED_CODE();
    Root = HalGetCachedAcpiTable(XSDT_SIGNATURE, NULL, NULL);
    if (!Root)
    {
        Root = HalGetCachedAcpiTable(RSDT_SIGNATURE, NULL, NULL);
        Width = sizeof(ULONG);
    }
    if (!Root || Root->Length < sizeof(*Root))
        return NULL;
    Count = (Root->Length - sizeof(*Root)) / Width;
    if (Extension && Extension->Size >= RTL_SIZEOF_THROUGH_FIELD(LOADER_PARAMETER_EXTENSION, AcpiTableSize) &&
        (ULONG_PTR)Extension->AcpiTable > 1)
        Size = Extension->AcpiTableSize;
    C_ASSERT(MAXULONG / sizeof(ULONG) + 3 + MAXULONG / sizeof(*Table) < MAXULONG);
    Capacity = Count + 3 + Size / sizeof(*Table);
    if (Capacity > (MAXULONG_PTR - FIELD_OFFSET(BUS_TABLE_LIST, Tables)) / sizeof(Table))
        return NULL;
    List = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(BUS_TABLE_LIST, Tables) + Capacity * sizeof(Table), BUS_TAG);
    if (!List)
        return NULL;
    List->Count = 0;
    List->Tables[List->Count++] = Root;
    Table = LbpDifferentiatedTable();
    if (Table)
        List->Tables[List->Count++] = Table;
    else
        DPRINT1("ACPI: the firmware's DSDT cannot be read\n");
    for (I = 0; I < Count; I++)
    {
        PHYSICAL_ADDRESS Address = {0};

        RtlCopyMemory(&Address, (PUCHAR)(Root + 1) + (SIZE_T)I * Width, Width);
        Table = LbpCopyTable(Address);
        if (!Table)
            continue;
        if (Table->Signature == DSDT_SIGNATURE)
        {
            ExFreePoolWithTag(Table, BUS_TAG);
            continue;
        }
        if (Table->Signature != SSDT_SIGNATURE)
        {
            /* The HAL answers with a loader's replacement when there is one. */
            Cached = HalGetCachedAcpiTable(Table->Signature, NULL, NULL);
            if (Cached && !LbpTableListed(List, Cached))
            {
                ExFreePoolWithTag(Table, BUS_TAG);
                Table = Cached;
            }
        }
        ASSERT(List->Count < Capacity);
        List->Tables[List->Count++] = Table;
    }
    if (Size)
        LbpLoadSecondaryTables(List, Capacity, Extension->AcpiTable, Size);
    else
    {
        Cached = HalGetCachedAcpiTable(SSDT_SIGNATURE, NULL, NULL);
        if (Cached && !LbpTableListed(List, Cached))
        {
            ASSERT(List->Count < Capacity);
            List->Tables[List->Count++] = Cached;
        }
    }
    return List;
}

PVOID
LbpFirmwareTable(ULONG Index)
{
    PBUS_TABLE_LIST List;

    if (!HalGetCachedAcpiTable)
        return NULL;
    LbpAcquireAml();
    if (!LbpTableList)
        LbpTableList = LbpBuildTableList();
    List = LbpTableList;
    LbpReleaseAml();
    return List && Index < List->Count ? List->Tables[Index] : NULL;
}
