/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPI 6.6 section 5.2 root tables and immutable boot snapshots
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hal.h>
#include <hostrt.h>

#undef CONTAINING_RECORD
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#include "ntos/hal/generic/acpi/tables.c"

PCONFIGURATION_COMPONENT_DATA NTAPI
KeFindConfigurationNextEntry(PCONFIGURATION_COMPONENT_DATA Child, CONFIGURATION_CLASS Class, CONFIGURATION_TYPE Type,
                             PULONG Key, PCONFIGURATION_COMPONENT_DATA *Next)
{
    HOST_CHECK(Class == AdapterClass && Type == MultiFunctionAdapter && !Key);
    return *Next ? NULL : Child;
}

static UCHAR Firmware[8 * PAGE_SIZE];
static DECLSPEC_ALIGN(16) UCHAR Cache[16 * PAGE_SIZE];
static ULONG Maps, Unmaps, Used, Faults[32];
static BOOLEAN FailAllocation;

PVOID NTAPI
HalpMapPhysicalMemory64(PHYSICAL_ADDRESS Address, PFN_COUNT Pages)
{
    if (Address.QuadPart < PAGE_SIZE || (ULONG64)Address.QuadPart >= sizeof(Firmware) ||
        Pages > RTL_NUMBER_OF(Firmware) / PAGE_SIZE - Address.QuadPart / PAGE_SIZE)
        HostFail("firmware mapping outside the test image");
    HOST_CHECK(!HalAcpiGetTable(NULL, XSDT_SIGNATURE));
    ++Maps;
    return &Firmware[Address.QuadPart];
}

VOID NTAPI
HalpUnmapVirtualAddress(PVOID Pointer, PFN_COUNT Pages)
{
    HOST_CHECK(Pointer && Pages);
    ++Unmaps;
}

ULONG64 NTAPI
HalpAllocPhysicalMemory(PLOADER_PARAMETER_BLOCK Block, ULONG64 Max, PFN_NUMBER Pages, BOOLEAN Align)
{
    HOST_CHECK(Block && Max == HALP_ACPI_MAX_PHYSICAL_ADDRESS && !Align);
    if (FailAllocation)
        return 0;
    Used += Pages;
    HOST_CHECK(Used < 16);
    return (Used + 1 - Pages) * PAGE_SIZE;
}

PVOID NTAPI
HalpAcpiMapCachedTable(PHYSICAL_ADDRESS Address, PFN_COUNT Pages)
{
    if ((ULONG64)Address.QuadPart >= sizeof(Cache) || Pages > (sizeof(Cache) - Address.QuadPart) / PAGE_SIZE)
        HostFail("ACPI table outside the test cache");
    return Cache + Address.QuadPart;
}

VOID HalpAcpiRecordFault(ULONG Signature, ULONG Reason, ULONG Type, ULONG Offset, ULONG A, ULONG B)
{
    (void)Signature; (void)Type; (void)Offset; (void)A; (void)B;
    if (Reason >= RTL_NUMBER_OF(Faults))
        HostFail("unexpected ACPI fault %u", Reason);
    ++Faults[Reason];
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
    ACPI_BIOS_MULTI_NODE Node = {.RsdpAddress.QuadPart = 0x1234, .RsdtAddress.QuadPart = 0x1ff0};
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
    HOST_CHECK(HalpAcpiTableCacheInit(&Block) == STATUS_NOT_FOUND);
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
    HOST_CHECK(HalpAcpiTableCacheInit(&Block) == STATUS_NOT_FOUND);
    HOST_CHECK(!Maps);
    Component.ComponentEntry.ConfigurationDataLength++;
    Root->Signature = SSDT_SIGNATURE;
    Root->Length = sizeof(*Root) + Width * RTL_NUMBER_OF(Entries) + 1;
    for (ULONG i = 0; i < RTL_NUMBER_OF(Entries); ++i)
        memcpy((PUCHAR)(Root + 1) + (SIZE_T)i * Width, Entries + i, Width);
    Checksum(Root);
    HOST_CHECK(HalpAcpiTableCacheInit(&Block) == STATUS_NOT_FOUND);
    HOST_CHECK(!Used && Maps == Unmaps && !HalAcpiGetTable(NULL, XSDT_SIGNATURE));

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
    HOST_CHECK(!HalAcpiGetTable(&Block, FADT_SIGNATURE));
    HOST_CHECK(!Used && Maps == Unmaps);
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
    if (!Found || Found == &Fixed->Header || Found == &Override)
        HostFail("expected a cached copy of the fixed table");
    HOST_CHECK(HalpAcpiFirmwareDescribesDevices() == (Width == 8));
    HOST_CHECK(HaliGetCachedAcpiTable(FADT_SIGNATURE, "BOCHS ", "BXPC    "));
    HOST_CHECK(HaliGetCachedAcpiTable(FADT_SIGNATURE, "BOCHS X", "BXPC    Y"));
    HOST_CHECK(!HaliGetCachedAcpiTable(FADT_SIGNATURE, "BOCHS", NULL));
    HOST_CHECK(!HaliGetCachedAcpiTable(FADT_SIGNATURE, NULL, "BXPC"));
    HOST_CHECK(!HaliGetCachedAcpiTable(FADT_SIGNATURE, NULL, "BXPC   "));
    HOST_CHECK(!HaliGetCachedAcpiTable(FADT_SIGNATURE, "bochs ", NULL));
    HOST_CHECK(!HaliGetCachedAcpiTable(FADT_SIGNATURE, "BOCH", NULL));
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
            if (Count >= RTL_NUMBER_OF(Ids))
                HostFail("unexpected extra SSDT");
            HOST_CHECK(Table->OEMTableID[7] == Ids[Count]);
            HOST_CHECK(Table->OEMID[5] == (Count == 1));
            HOST_CHECK(!Table->Revision);
            Count++;
        }
        HOST_CHECK(Count == RTL_NUMBER_OF(Ids));
    }
    else
        HOST_CHECK(!HalAcpiGetTable(NULL, SSDT_SIGNATURE));
    HOST_CHECK(!!HalAcpiGetTable(NULL, DSDT_SIGNATURE) == (Width == 8));
    HOST_CHECK(Faults[HalpAcpiFaultBadLength] == 2 && Faults[HalpAcpiFaultEntryLength] == 1);
    HOST_CHECK(Faults[HalpAcpiFaultBadChecksum] == (Width == 8) + (ULONG)Tables);
    HOST_CHECK(HalpAcpiRsdpAddress.QuadPart == 0x1234 && HalpAcpiRootTablePhysicalAddress.QuadPart == 0x1ff0);
    ULONG Before = Maps;
    memset(Firmware, 0, sizeof(Firmware));
    memset(&Override, 0, sizeof(Override));
    HOST_CHECK(HalpAcpiTableCacheInit(&Block) == STATUS_SUCCESS);
    HOST_CHECK(Found == HalAcpiGetTable(NULL, FADT_SIGNATURE) && Found->Signature == FADT_SIGNATURE);
    HOST_CHECK(Maps == Before && Maps == Unmaps);
}

int main(void)
{
    TestRoot(8, FALSE);
    TestRoot(4, FALSE);
    TestRoot(8, TRUE);
    return HOST_CHECK_DONE();
}
