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

static PBUS_TABLE_LIST
LbpBuildTableList(VOID)
{
    PDESCRIPTION_HEADER Root, Table, Cached;
    PBUS_TABLE_LIST List;
    ULONG Width = sizeof(ULONGLONG), Count, I;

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
    /* The root table, the DSDT and a loader's SSDT come on top of the entries. */
    List = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(BUS_TABLE_LIST, Tables) + ((SIZE_T)Count + 3) * sizeof(Table), BUS_TAG);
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
        ASSERT(List->Count < Count + 3);
        List->Tables[List->Count++] = Table;
    }
    /* FIXME: the HAL hands out one SSDT, so of several SSDTs a loader adds only the last one is seen. */
    Cached = HalGetCachedAcpiTable(SSDT_SIGNATURE, NULL, NULL);
    if (Cached && !LbpTableListed(List, Cached))
    {
        ASSERT(List->Count < Count + 3);
        List->Tables[List->Count++] = Cached;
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
