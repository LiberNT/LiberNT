/*
 * PROJECT:     LiberNT boot loader
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Validate ACPI tables against the loader memory map
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <blefi.h>
#include <drivers/acpi/acpi.h>
#include "firmware.h"

C_ASSERT(sizeof(RSDP) == 36);
C_ASSERT(FIELD_OFFSET(XSDT, Tables) == 36);

static BOOLEAN
OslTableRange(const VOID *Table, SIZE_T Length)
{
    ULONG_PTR Start = (ULONG_PTR)Table;
    PPAGE_LOOKUP_TABLE_ITEM Map = PageLookupTableAddress;
    PFN_NUMBER Page = Start >> PAGE_SHIFT;
    PFN_NUMBER Last;

    ASSERT(Map != NULL);
    if (!Start || !Length || Length - 1 > MAXULONG_PTR - Start)
        return FALSE;

    Last = (Start + Length - 1) >> PAGE_SHIFT;
    if (Page < MmLowestPhysicalPage || Last >= MmHighestPhysicalPage)
        return FALSE;

    for (; Page <= Last; ++Page)
    {
        TYPE_OF_MEMORY Type = Map[Page - MmLowestPhysicalPage].PageAllocated;

        if (Type != LoaderSpecialMemory && Type != LoaderFirmwarePermanent &&
            Type != LoaderFirmwareTemporary)
        {
            return FALSE;
        }
    }
    return TRUE;
}

static BOOLEAN
OslTableChecksum(const VOID *Table, ULONG Length)
{
    const UCHAR *Bytes = Table;
    UCHAR Sum = 0;
    ULONG Index;

    if (!OslTableRange(Table, Length))
        return FALSE;
    for (Index = 0; Index < Length; ++Index)
        Sum += Bytes[Index];
    return Sum == 0;
}

VOID *
OslFindAcpiTable(UINT32 Signature)
{
    const RSDP *Root = FwGetAcpiRootPointer();
    const XSDT *Xsdt;
    ULONG Index, Count;

    if (!OslTableRange(Root, sizeof(*Root)) || Root->Signature != RSDP_SIGNATURE ||
        Root->Revision < 2 || Root->Length < sizeof(*Root) ||
        !OslTableChecksum(Root, FIELD_OFFSET(RSDP, Length)) || !OslTableChecksum(Root, Root->Length))
    {
        return NULL;
    }

    Xsdt = (const XSDT *)(ULONG_PTR)Root->XsdtAddress.QuadPart;
    if (!OslTableRange(Xsdt, sizeof(Xsdt->Header)) || Xsdt->Header.Signature != XSDT_SIGNATURE ||
        Xsdt->Header.Length < sizeof(Xsdt->Header) ||
        (Xsdt->Header.Length - sizeof(Xsdt->Header)) % sizeof(PHYSICAL_ADDRESS) ||
        !OslTableChecksum(Xsdt, Xsdt->Header.Length))
    {
        return NULL;
    }

    Count = (Xsdt->Header.Length - sizeof(Xsdt->Header)) / sizeof(PHYSICAL_ADDRESS);
    for (Index = 0; Index < Count; ++Index)
    {
        PDESCRIPTION_HEADER Entry = (PVOID)(ULONG_PTR)Xsdt->Tables[Index].QuadPart;

        if (OslTableRange(Entry, sizeof(*Entry)) && Entry->Signature == Signature &&
            Entry->Length >= sizeof(*Entry) && OslTableChecksum(Entry, Entry->Length))
        {
            return Entry;
        }
    }
    return NULL;
}
