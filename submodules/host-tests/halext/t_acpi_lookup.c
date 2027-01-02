/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Standalone HAL lookup after the firmware map is retired
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hal/arch/common/acpi/tables.c"
#include <hostrt.h>

static DECLSPEC_ALIGN(16) UCHAR Firmware[16 * PAGE_SIZE], Cache[16 * PAGE_SIZE];
static ULONG Used, Maps, Unmaps, Faults;

ULONG64 NTAPI
HalpAllocPhysicalMemory(PLOADER_PARAMETER_BLOCK Block, ULONG64 Limit, PFN_NUMBER Pages, BOOLEAN Align)
{
    ULONG Offset = Used;

    if (!Pages || Pages > RTL_NUMBER_OF(Cache) / PAGE_SIZE - Used)
        return 0;
    Used += Pages;
    return (ULONG64)Offset * PAGE_SIZE;
}

PVOID NTAPI
HalpAcpiMapCachedTable(PHYSICAL_ADDRESS Address, PFN_COUNT Pages)
{
    HOST_CHECK(Address.QuadPart + (ULONG64)Pages * PAGE_SIZE <= sizeof(Cache));
    return Cache + Address.QuadPart;
}

PVOID NTAPI
HalpMapPhysicalMemory64(PHYSICAL_ADDRESS Address, PFN_COUNT Pages)
{
    if (!Address.QuadPart || (Address.QuadPart >> PAGE_SHIFT) + Pages > sizeof(Firmware) / PAGE_SIZE)
        return NULL;
    ++Maps;
    return Firmware + Address.QuadPart;
}

VOID NTAPI HalpUnmapVirtualAddress(PVOID Pointer, PFN_COUNT Pages) { ++Unmaps; }

PVOID NTAPI MmMapIoSpace(PHYSICAL_ADDRESS Address, SIZE_T Length, MEMORY_CACHING_TYPE Type)
{
    return HalpMapPhysicalMemory64(Address, HalpAcpiPagesForRange(Address, (ULONG)Length));
}

VOID NTAPI MmUnmapIoSpace(PVOID Pointer, SIZE_T Length) { ++Unmaps; }

VOID HalpAcpiRecordFault(ULONG Signature, ULONG Reason, ULONG Type, ULONG Offset, ULONG A, ULONG B)
{
    HOST_CHECK(Reason == HalpAcpiFaultBadLength);
    ++Faults;
}

static VOID
Describe(PDESCRIPTION_HEADER Header, ULONG Signature, ULONG Length, PCSTR Oem, PCSTR Id)
{
    UCHAR Sum = 0;

    Header->Signature = Signature;
    Header->Length = Length;
    RtlCopyMemory(Header->OEMID, Oem, sizeof(Header->OEMID));
    RtlCopyMemory(Header->OEMTableID, Id, sizeof(Header->OEMTableID));
    for (ULONG I = 0; I < Length; ++I)
        Sum += ((PUCHAR)Header)[I];
    Header->Checksum = (UCHAR)-Sum;
}

static VOID
CheckRoot(ULONG Width, BOOLEAN Fail)
{
    LOADER_PARAMETER_BLOCK Block = {0};
    MEMORY_ALLOCATION_DESCRIPTOR Range = {0};
    ACPI_BIOS_MULTI_NODE Node = {0};
    PDESCRIPTION_HEADER Root = (PVOID)(Firmware + 0x1000), Table, Second;
    PFADT Fixed = (PVOID)(Firmware + 0x2000);
    ULONG Addresses[] = {0x2000, 0x3000, 0, 0xd000, 0x8000, 0xc000, 0x7000, 0x7100};
    ULONG Extra = 80;
    ULONG Dsdt = 0x4ff8, Before;

    RtlZeroMemory(Firmware, sizeof(Firmware));
    RtlZeroMemory(&HalpAcpiTableCacheList, sizeof(HalpAcpiTableCacheList));
    Used = 1;
    Maps = Unmaps = Faults = 0;
    Node.RsdtAddress.QuadPart = 0x1000;
    HalpAcpiMultiNode = &Node;
    InitializeListHead(&Block.MemoryDescriptorListHead);
    Range.MemoryType = LoaderFirmwarePermanent;
    Range.PageCount = 14;
    InsertTailList(&Block.MemoryDescriptorListHead, &Range.ListEntry);
    for (ULONG I = 0; I < RTL_NUMBER_OF(Addresses); ++I)
        RtlCopyMemory((PUCHAR)(Root + 1) + (SIZE_T)I * Width, &Addresses[I], sizeof(ULONG));
    for (ULONG I = 0; I < Extra; ++I)
    {
        ULONG Address = 0xb000 + I * sizeof(*Table);
        CHAR Id[] = "SECOND00";

        Id[6] += I / 10;
        Id[7] += I % 10;
        RtlCopyMemory((PUCHAR)(Root + 1) + (RTL_NUMBER_OF(Addresses) + I) * Width, &Address, sizeof(Address));
        Describe((PVOID)(Firmware + Address), SSDT_SIGNATURE, sizeof(*Table), "ARRAY ", Id);
    }
    Describe(Root, Width == 8 ? XSDT_SIGNATURE : RSDT_SIGNATURE, sizeof(*Root) + Width * (RTL_NUMBER_OF(Addresses) + Extra), "LBRNT ", "TESTROOT");
    Fixed->dsdt = Width == 8 ? 0 : Dsdt;
    Fixed->x_dsdt.QuadPart = Width == 8 ? Dsdt : 0;
    Describe(&Fixed->Header, FADT_SIGNATURE, sizeof(*Fixed), "LBRNT ", "DTPLATFM");
    Describe((PVOID)(Firmware + Dsdt), DSDT_SIGNATURE, 2 * PAGE_SIZE + 1, "LBRNT ", "TESTDSDT");
    Describe((PVOID)(Firmware + 0x3000), SSDT_SIGNATURE, sizeof(*Table), "FIRST ", "SSDTONE ");
    Describe((PVOID)(Firmware + 0xd000), SSDT_SIGNATURE, PAGE_SIZE + 1, "BOUND ", "TOOLARGE");
    Describe((PVOID)(Firmware + 0x8000), SSDT_SIGNATURE, 3 * PAGE_SIZE, "NEXT  ", "SSDTNEXT");
    Describe((PVOID)(Firmware + 0xc000), SSDT_SIGNATURE, sizeof(*Table), "LAST  ", "HI\0THERE");
    Describe((PVOID)(Firmware + 0x7000), '1MEO', sizeof(*Table), "ARRAY ", "HANDLED");
    Describe((PVOID)(Firmware + 0x7100), '1MEO', sizeof(*Table), "ARRAY ", "FAULT20");
    HOST_CHECK(NT_SUCCESS(HalpAcpiTableCacheInit(&Block)));
    HOST_CHECK(HalAcpiGetTable(&Block, FADT_SIGNATURE) != NULL);
    HostPoolFailAfter = Fail ? 2 : -1;
    HalpAcpiCompleteTableCache(&Block);
    HOST_CHECK(!HalpAcpiFirmwareDescribesDevices());
    HOST_CHECK(HaliGetCachedAcpiTable(FADT_SIGNATURE, "LBRNT X", "DTPLATFMZ") != NULL);
    HOST_CHECK(!HaliGetCachedAcpiTable(FADT_SIGNATURE, "LBRNT", NULL));
    Before = Maps;
    Table = HaliGetCachedAcpiTable(DSDT_SIGNATURE, NULL, NULL);
    HOST_CHECK(Table && Table->Length == 2 * PAGE_SIZE + 1);
    Table = HaliGetCachedAcpiTable(SSDT_SIGNATURE, NULL, NULL);
    HOST_CHECK(Table && !memcmp(Table->OEMID, "FIRST ", 6));
    Second = HaliGetCachedAcpiTable(SSDT_SIGNATURE, NULL, "SSDTNEXT");
    HOST_CHECK(Fail ? !Second : (Second && Second != Table && Second->Length == 3 * PAGE_SIZE));
    HOST_CHECK(HaliGetCachedAcpiTable(SSDT_SIGNATURE, "LAST  ", "HI\0OTHER") != NULL);
    HOST_CHECK(!HaliGetCachedAcpiTable(SSDT_SIGNATURE, NULL, "HI "));
    HOST_CHECK(Faults == 1);
    HOST_CHECK(HaliGetCachedAcpiTable(SSDT_SIGNATURE, "ARRAY ", "SECOND79") != NULL);
    HOST_CHECK(HaliGetCachedAcpiTable('1MEO', "ARRAY ", "FAULT20") != NULL);
    HOST_CHECK(HaliGetCachedAcpiTable('1MEO', NULL, NULL) == HaliGetCachedAcpiTable('1MEO', NULL, "HANDLED"));
    HOST_CHECK(Used < sizeof(Cache) / PAGE_SIZE);
    RtlZeroMemory(Firmware, sizeof(Firmware));
    HOST_CHECK(HaliGetCachedAcpiTable(SSDT_SIGNATURE, "NEXT  ", NULL) == Second);
    HOST_CHECK(HaliGetCachedAcpiTable(SSDT_SIGNATURE, "FIRST ", "SSDTONE ") == Table);
    HOST_CHECK(!HaliGetCachedAcpiTable(SSDT_SIGNATURE, NULL, "TOOLARGE"));
    HOST_CHECK(!HaliGetCachedAcpiTable(SSDT_SIGNATURE, "NEXT  ", "SSDTONE "));
    HOST_CHECK(Maps == Before && Maps == Unmaps);
    HOST_CHECK(HalpAcpiTableCacheLock.Owner == NULL);
    while (!IsListEmpty(&HalpAcpiTableCacheList))
    {
        PLIST_ENTRY Link = RemoveHeadList(&HalpAcpiTableCacheList);
        PACPI_CACHED_TABLE Entry = CONTAINING_RECORD(Link, ACPI_CACHED_TABLE, Links);

        if ((ULONG_PTR)Entry - (ULONG_PTR)Cache >= sizeof(Cache))
            ExFreePoolWithTag(Entry, TAG_HAL);
    }
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    HalpAcpiMultiNode = NULL;
}

int main(void)
{
    CheckRoot(4, FALSE);
    CheckRoot(8, FALSE);
    CheckRoot(8, TRUE);
    return HOST_CHECK_DONE();
}
