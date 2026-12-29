/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPI 6.6 section 5.2 root tables and immutable boot snapshots
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <acpifault.h>
#include <acpival.h>

typedef size_t SIZE_T, PFN_COUNT;
typedef uintptr_t ULONG_PTR;
typedef int32_t LONG, NTSTATUS;
typedef union { ULONGLONG QuadPart; ULONG LowPart; } PHYSICAL_ADDRESS;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { ULONG Size; PVOID AcpiTable; ULONG AcpiTableSize; } LOADER_PARAMETER_EXTENSION, *PLOADER_PARAMETER_EXTENSION;
typedef struct
{
    struct { PCSTR Identifier; ULONG IdentifierLength, ConfigurationDataLength; } ComponentEntry;
    PVOID ConfigurationData;
} CONFIGURATION_COMPONENT_DATA, *PCONFIGURATION_COMPONENT_DATA;
typedef struct
{
    LIST_ENTRY MemoryDescriptorListHead;
    PCONFIGURATION_COMPONENT_DATA ConfigurationRoot;
    PLOADER_PARAMETER_EXTENSION Extension;
} LOADER_PARAMETER_BLOCK, *PLOADER_PARAMETER_BLOCK;
typedef struct
{
    LIST_ENTRY ListEntry;
    ULONG MemoryType, BasePage, PageCount;
} MEMORY_ALLOCATION_DESCRIPTOR, *PMEMORY_ALLOCATION_DESCRIPTOR;
typedef struct { ULONG Type; struct { struct { ULONG DataSize; } DeviceSpecificData; } u; }
    CM_PARTIAL_RESOURCE_DESCRIPTOR, *PCM_PARTIAL_RESOURCE_DESCRIPTOR;
typedef struct { ULONG Count; CM_PARTIAL_RESOURCE_DESCRIPTOR PartialDescriptors[1]; }
    CM_PARTIAL_RESOURCE_LIST, *PCM_PARTIAL_RESOURCE_LIST;
typedef struct { PHYSICAL_ADDRESS RsdpAddress, RsdtAddress; } ACPI_BIOS_MULTI_NODE, *PACPI_BIOS_MULTI_NODE;

#pragma pack(push, 1)
#include "acpi_desc.h"
typedef struct { DESCRIPTION_HEADER Header; ULONG facs, dsdt; UCHAR Rest[96]; PHYSICAL_ADDRESS x_dsdt; } FADT, *PFADT;
#pragma pack(pop)
typedef struct { LIST_ENTRY Links; DESCRIPTION_HEADER Header; } ACPI_CACHED_TABLE, *PACPI_CACHED_TABLE;

#define ASSERT assert
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "Line %d failed: %s\n", __LINE__, #x); abort(); } } while (0)
#define _In_opt_
#define CODE_SEG(s)
#define PAGE_SHIFT 12
#define PAGE_SIZE (1u << PAGE_SHIFT)
#define MAXULONG_PTR UINTPTR_MAX
#define MAXULONGLONG UINT64_MAX
#define HALP_ACPI_MAX_PHYSICAL_ADDRESS MAXULONGLONG
#define FIELD_OFFSET(t, f) offsetof(t, f)
#define RTL_SIZEOF_THROUGH_FIELD(t, f) (offsetof(t, f) + sizeof(((t *)0)->f))
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define InitializeListHead(p) ((p)->Flink = (p)->Blink = (p))
#define ReadAcquire(p) __atomic_load_n(p, __ATOMIC_ACQUIRE)
#define WriteRelease(p, v) __atomic_store_n(p, v, __ATOMIC_RELEASE)
#define InterlockedCompareExchange(p, v, e) __sync_val_compare_and_swap(p, e, v)
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define RtlEqualMemory(a, b, n) (!memcmp(a, b, n))
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_NOT_FOUND (-1)
#define STATUS_DEVICE_NOT_READY (-2)
#define KeFindConfigurationNextEntry(c, a, b, k, previous) (*(previous) ? NULL : (c))
#define CmResourceTypeDeviceSpecific 5
#define LoaderFree 1
#define LoaderBad 2
#define RSDT_SIGNATURE 0x54445352
#define XSDT_SIGNATURE 0x54445358
#define FADT_SIGNATURE 0x50434146
#define DSDT_SIGNATURE 0x54445344
#define SSDT_SIGNATURE 0x54445353

static void
InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Link)
{
    Link->Blink = Head->Blink;
    Link->Flink = Head;
    Head->Blink->Flink = Link;
    Head->Blink = Link;
}

static void
RemoveEntryList(PLIST_ENTRY Link)
{
    Link->Blink->Flink = Link->Flink;
    Link->Flink->Blink = Link->Blink;
}

static PLIST_ENTRY
RemoveHeadList(PLIST_ENTRY Head)
{
    PLIST_ENTRY Link = Head->Flink;
    RemoveEntryList(Link);
    return Link;
}

#define IsListEmpty(Head) ((Head)->Flink == (Head))

static UCHAR Firmware[8 * PAGE_SIZE];
static _Alignas(16) UCHAR Cache[16 * PAGE_SIZE];
static ULONG Maps, Unmaps, Used, Faults[32];
static BOOLEAN FailAllocation;
static PVOID HalpProbeReader(void);
static PVOID
HalpMapPhysicalMemory64(PHYSICAL_ADDRESS Address, PFN_COUNT Pages)
{
    assert(Address.QuadPart >= PAGE_SIZE && Address.QuadPart / PAGE_SIZE + Pages <= 8);
    CHECK(!HalpProbeReader());
    ++Maps;
    return &Firmware[Address.QuadPart];
}

static void
HalpUnmapVirtualAddress(PVOID Pointer, PFN_COUNT Pages)
{
    assert(Pointer && Pages);
    ++Unmaps;
}

static ULONGLONG
HalpAllocPhysicalMemory(PLOADER_PARAMETER_BLOCK Block, ULONGLONG Max, PFN_COUNT Pages, BOOLEAN Align)
{
    assert(Block && Max == MAXULONGLONG && !Align);
    if (FailAllocation)
        return 0;
    Used += Pages;
    assert(Used < 16);
    return (Used + 1 - Pages) * PAGE_SIZE;
}

static PVOID
HalpAcpiMapCachedTable(PHYSICAL_ADDRESS Address, PFN_COUNT Pages)
{
    assert(Address.QuadPart + Pages * PAGE_SIZE <= sizeof(Cache));
    return Cache + Address.QuadPart;
}

VOID HalpAcpiRecordFault(ULONG Signature, ULONG Reason, ULONG Type, ULONG Offset, ULONG A, ULONG B)
{
    (void)Signature; (void)Type; (void)Offset; (void)A; (void)B;
    assert(Reason < RTL_NUMBER_OF(Faults));
    ++Faults[Reason];
}

VOID DbgPrint(PCSTR Format, ...) { (void)Format; }

extern LIST_ENTRY HalpAcpiTableCacheList;
#include <acpilookup.h>
#include "acpi_cache.h"

static PVOID HalpProbeReader(void) { return HalAcpiGetTable(NULL, XSDT_SIGNATURE); }

static void
Checksum(PDESCRIPTION_HEADER Header)
{
    UCHAR Sum = 0;
    Header->Checksum = 0;
    for (ULONG i = 0; i < Header->Length; ++i)
        Sum += ((UCHAR *)Header)[i];
    Header->Checksum = (UCHAR)-Sum;
}

static void
TestRoot(ULONG Width, BOOLEAN Tables)
{
    MEMORY_ALLOCATION_DESCRIPTOR Memory = {.BasePage = 1, .PageCount = 7};
    LOADER_PARAMETER_BLOCK Block = {0};
    LOADER_PARAMETER_EXTENSION Ext = {.Size = sizeof(Ext)};
    CONFIGURATION_COMPONENT_DATA Component = {0};
    _Alignas(8) UCHAR Payload[sizeof(CM_PARTIAL_RESOURCE_LIST) + sizeof(ACPI_BIOS_MULTI_NODE)] = {0};
    PCM_PARTIAL_RESOURCE_LIST List = (PCM_PARTIAL_RESOURCE_LIST)Payload;
    ACPI_BIOS_MULTI_NODE Node = {{0x1234}, {0x1ff0}};
    PDESCRIPTION_HEADER Root = (PDESCRIPTION_HEADER)(Firmware + Node.RsdtAddress.QuadPart);
    PFADT Fixed = (PFADT)(Firmware + 0x3000);
    PDESCRIPTION_HEADER Dsdt = (PDESCRIPTION_HEADER)(Firmware + 0x4000);
    PDESCRIPTION_HEADER Truncated = (PDESCRIPTION_HEADER)(Firmware + 0x7f00);
    DESCRIPTION_HEADER Override = {.Signature = FADT_SIGNATURE, .Length = sizeof(Override)};
    ULONGLONG Entries[] = {0x3000, 0, 0x7f00, 0x9000, 0, 0};
    DESCRIPTION_HEADER Overrides[4] = {0};
    PDESCRIPTION_HEADER Found;

    HalpCacheState = HalpCacheEmpty;
    Maps = Unmaps = Used = 0;
    memset(Faults, 0, sizeof(Faults));
    memset(Firmware, 0, sizeof(Firmware));
    InitializeListHead(&Block.MemoryDescriptorListHead);
    InsertTailList(&Block.MemoryDescriptorListHead, &Memory.ListEntry);
    CHECK(HalpAcpiTableCacheInit(&Block) == STATUS_NOT_FOUND);
    Block.ConfigurationRoot = &Component;
    Block.Extension = &Ext;
    Component.ComponentEntry.Identifier = "ACPI BIOS";
    Component.ComponentEntry.IdentifierLength = sizeof("ACPI BIOS");
    Component.ConfigurationData = List;
    List->Count = 1;
    List->PartialDescriptors[0].Type = CmResourceTypeDeviceSpecific;
    List->PartialDescriptors[0].u.DeviceSpecificData.DataSize = sizeof(Node);
    memcpy(List + 1, &Node, sizeof(Node));
    Component.ComponentEntry.ConfigurationDataLength = sizeof(Payload) - 1;
    CHECK(HalpAcpiTableCacheInit(&Block) == STATUS_NOT_FOUND);
    CHECK(!Maps);
    Component.ComponentEntry.ConfigurationDataLength++;
    Root->Signature = SSDT_SIGNATURE;
    Root->Length = sizeof(*Root) + Width * RTL_NUMBER_OF(Entries) + 1;
    for (ULONG i = 0; i < RTL_NUMBER_OF(Entries); ++i)
        memcpy((PUCHAR)(Root + 1) + (SIZE_T)i * Width, Entries + i, Width);
    Checksum(Root);
    CHECK(HalpAcpiTableCacheInit(&Block) == STATUS_NOT_FOUND);
    CHECK(!Used && Maps == Unmaps && !HalpProbeReader());

    if (Tables)
    {
        PDESCRIPTION_HEADER Ssdt = (PDESCRIPTION_HEADER)(Firmware + 0x5000);

        for (ULONG I = 0; I < RTL_NUMBER_OF(Overrides); ++I)
        {
            Overrides[I].Signature = SSDT_SIGNATURE;
            Overrides[I].Length = sizeof(*Ssdt);
            Overrides[I].OEMTableID[7] = (UCHAR)(I + 1);
            Checksum(Overrides + I);
        }
        Overrides[1].Checksum++;
        *Ssdt = Overrides[2];
        Ssdt->Revision = 1;
        Checksum(Ssdt);
        Ssdt[1] = Overrides[0];
        Ssdt[1].OEMID[5] = 1;
        Checksum(Ssdt + 1);
        Entries[4] = 0x5000;
        Entries[5] = 0x5000 + sizeof(*Ssdt);
        Ext.AcpiTable = Overrides;
        Ext.AcpiTableSize = sizeof(Overrides);
        for (ULONG I = 0; I < RTL_NUMBER_OF(Entries); ++I)
            memcpy((PUCHAR)(Root + 1) + (SIZE_T)I * Width, Entries + I, Width);
    }
    Root->Signature = Width == 8 ? XSDT_SIGNATURE : RSDT_SIGNATURE;
    Checksum(Root);
    Fixed->Header.Signature = FADT_SIGNATURE;
    Fixed->Header.Length = sizeof(*Fixed);
    memcpy(Fixed->Header.OEMID, "BOCHS ", 6);
    memcpy(Fixed->Header.OEMTableID, "BXPC    ", 8);
    Fixed->dsdt = Width == 8 ? 0x6000 : 0x4000;
    Fixed->x_dsdt.QuadPart = Width == 8 ? 0x4000 : 0;
    Checksum(&Fixed->Header);
    Dsdt->Signature = DSDT_SIGNATURE;
    Dsdt->Length = sizeof(*Dsdt);
    Truncated->Signature = SSDT_SIGNATURE;
    Truncated->Length = 0x1000;
    FailAllocation = TRUE;
    CHECK(!HalAcpiGetTable(&Block, FADT_SIGNATURE));
    CHECK(!Used && Maps == Unmaps);
    FailAllocation = FALSE;
    if (Width == 4)
    {
        memcpy(Override.OEMID, "LBRNT ", 6);
        memcpy(Override.OEMTableID, "DTPLATFM", 8);
        Checksum(&Override);
        Ext.AcpiTable = &Override;
        Ext.AcpiTableSize = sizeof(Override);
    }
    Found = HalAcpiGetTable(&Block, FADT_SIGNATURE);
    CHECK(Found && Found != &Fixed->Header && Found != &Override);
    CHECK(HalpAcpiFirmwareDescribesDevices() == (Width == 8));
    CHECK(HaliGetCachedAcpiTable(FADT_SIGNATURE, "BOCHS ", "BXPC    "));
    CHECK(HaliGetCachedAcpiTable(FADT_SIGNATURE, "BOCHS X", "BXPC    Y"));
    CHECK(!HaliGetCachedAcpiTable(FADT_SIGNATURE, "BOCHS", NULL));
    CHECK(!HaliGetCachedAcpiTable(FADT_SIGNATURE, NULL, "BXPC"));
    CHECK(!HaliGetCachedAcpiTable(FADT_SIGNATURE, NULL, "BXPC   "));
    CHECK(!HaliGetCachedAcpiTable(FADT_SIGNATURE, "bochs ", NULL));
    CHECK(!HaliGetCachedAcpiTable(FADT_SIGNATURE, "BOCH", NULL));
    if (Tables)
    {
        const UCHAR Ids[] = {3, 1, 1, 4};
        ULONG Count = 0;
        PDESCRIPTION_HEADER Table;

        memset(Overrides, 0, sizeof(Overrides));
        for (ULONG I = 0; (Table = LbpFirmwareTable(I)) != NULL; ++I)
        {
            if (Table->Signature != SSDT_SIGNATURE)
                continue;
            CHECK(Count < RTL_NUMBER_OF(Ids));
            CHECK(Table->OEMTableID[7] == Ids[Count]);
            CHECK(Table->OEMID[5] == (Count == 1));
            CHECK(!Table->Revision);
            Count++;
        }
        CHECK(Count == RTL_NUMBER_OF(Ids));
    }
    else
        CHECK(!HalAcpiGetTable(NULL, SSDT_SIGNATURE));
    CHECK(!!HalAcpiGetTable(NULL, DSDT_SIGNATURE) == (Width == 8));
    CHECK(Faults[HalpAcpiFaultBadLength] == 2 && Faults[HalpAcpiFaultEntryLength] == 1);
    CHECK(Faults[HalpAcpiFaultBadChecksum] == (Width == 8) + (ULONG)Tables);
    CHECK(HalpAcpiRsdpAddress.QuadPart == 0x1234 && HalpAcpiRootTablePhysicalAddress.QuadPart == 0x1ff0);
    ULONG Before = Maps;
    memset(Firmware, 0, sizeof(Firmware));
    memset(&Override, 0, sizeof(Override));
    CHECK(HalpAcpiTableCacheInit(&Block) == STATUS_SUCCESS);
    CHECK(Found == HalAcpiGetTable(NULL, FADT_SIGNATURE) && Found->Signature == FADT_SIGNATURE);
    CHECK(Maps == Before && Maps == Unmaps);
}

int main(void)
{
    TestRoot(8, FALSE);
    TestRoot(4, FALSE);
    TestRoot(8, TRUE);
    return 0;
}
