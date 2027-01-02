/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPI 6.6 section 5.2 root tables and immutable boot snapshots
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/hal/generic/acpi/tables.c"
#include <hostrt.h>

#define CHECK HOST_CHECK

static UCHAR Firmware[8 * PAGE_SIZE];
static DECLSPEC_ALIGN(16) UCHAR Cache[16 * PAGE_SIZE];
static ULONG Maps, Unmaps, Used, Faults[32];
static BOOLEAN FailAllocation;

PVOID
NTAPI
HalpMapPhysicalMemory64(PHYSICAL_ADDRESS Address, PFN_COUNT Pages)
{
    CHECK(Address.QuadPart >= PAGE_SIZE && Address.QuadPart / PAGE_SIZE + Pages <= 8);
    CHECK(!HalAcpiGetTable(NULL, XSDT_SIGNATURE));
    ++Maps;
    return &Firmware[Address.QuadPart];
}

VOID
NTAPI
HalpUnmapVirtualAddress(PVOID Pointer, PFN_COUNT Pages)
{
    CHECK(Pointer && Pages);
    ++Unmaps;
}

ULONG64
NTAPI
HalpAllocPhysicalMemory(PLOADER_PARAMETER_BLOCK Block, ULONG64 Max, PFN_NUMBER Pages, BOOLEAN Align)
{
    CHECK(Block && Max == MAXULONGLONG && !Align);
    if (FailAllocation)
        return 0;
    Used += Pages;
    CHECK(Used < 16);
    return (Used + 1 - Pages) * PAGE_SIZE;
}

PVOID
NTAPI
HalpAcpiMapCachedTable(PHYSICAL_ADDRESS Address, PFN_COUNT Pages)
{
    CHECK(Address.QuadPart + Pages * PAGE_SIZE <= sizeof(Cache));
    return Cache + Address.QuadPart;
}

VOID
HalpAcpiRecordFault(ULONG Signature, ULONG Reason, ULONG Type, ULONG Offset, ULONG A, ULONG B)
{
    CHECK(Reason < RTL_NUMBER_OF(Faults));
    ++Faults[Reason];
}

PCONFIGURATION_COMPONENT_DATA
NTAPI
KeFindConfigurationNextEntry(PCONFIGURATION_COMPONENT_DATA Child, CONFIGURATION_CLASS Class, CONFIGURATION_TYPE Type,
                             PULONG Key, PCONFIGURATION_COMPONENT_DATA *Next)
{
    CHECK(Class == AdapterClass && Type == MultiFunctionAdapter && !Key);
    return *Next ? NULL : Child;
}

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
    DECLSPEC_ALIGN(8) UCHAR Payload[sizeof(CM_PARTIAL_RESOURCE_LIST) + sizeof(ACPI_BIOS_MULTI_NODE)] = {0};
    PCM_PARTIAL_RESOURCE_LIST List = (PCM_PARTIAL_RESOURCE_LIST)Payload;
    ACPI_BIOS_MULTI_NODE Node = {{.QuadPart = 0x1234}, {.QuadPart = 0x1ff0}};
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
    CHECK(!Used && Maps == Unmaps && !HalAcpiGetTable(NULL, XSDT_SIGNATURE));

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
    return HOST_CHECK_DONE();
}
