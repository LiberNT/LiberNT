/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verifies that the ARMv7 loader hands the HAL ACPI tables it can reach through KSEG0
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "guestmemory.h"
#include "bootloader/arch/arm/archosl.c"
#include "bootloader/winload/hw.c"
#include <hostcheck.h>

/* Guest physical memory: KSEG0 RAM (loader allocations) and the firmware's ACPI area above KSEG0. */
#define RAM_BASE 0x80100000UL
#define RAM_BYTES 0x100000UL
#define FW_BASE 0xFD8E0000UL
#define FW_BYTES 0xB00000UL
static ULONG RamUsed;
static PRSDP FirmwareRsdp;
static CONFIGURATION_COMPONENT_DATA System;

PVOID MmAllocateMemoryWithType(SIZE_T Size, TYPE_OF_MEMORY Type)
{
    ULONG Address = RAM_BASE + RamUsed;

    Size = ALIGN_UP_BY(Size, 0x1000);
    if (RamUsed + Size > RAM_BYTES)
        return NULL;
    RamUsed += (ULONG)Size;
    return (PVOID)(ULONG_PTR)Address;
}
PVOID MmHeapAllocate(SIZE_T Size) { return calloc(1, Size); }
VOID OslTrace(PCSTR Format, ...) { }
PVOID FwGetAcpiRootPointer(VOID) { return FirmwareRsdp ? (PVOID)((ULONG_PTR)FirmwareRsdp - GUEST_OFFSET) : NULL; }

/* What OslAddAcpi leaves for the HAL in the configuration tree */
static PACPI_BIOS_MULTI_NODE Place(VOID)
{
    PCM_PARTIAL_RESOURCE_LIST List;

    memset(&System, 0, sizeof(System));
    OslComponentCount = 0;
    OslAcpiPresent = FALSE;
    OslAddAcpi(&System);
    HOST_CHECK(OslAcpiPresent && System.Child != NULL);
    if (!System.Child)
        exit(HOST_CHECK_DONE());
    HOST_CHECK(!strcmp(System.Child->ComponentEntry.Identifier, "ACPI BIOS"));
    List = System.Child->ConfigurationData;
    HOST_CHECK(List->Count == 1 && List->PartialDescriptors[0].Type == CmResourceTypeDeviceSpecific);
    HOST_CHECK(List->PartialDescriptors[0].u.DeviceSpecificData.DataSize == sizeof(ACPI_BIOS_MULTI_NODE));
    return (PACPI_BIOS_MULTI_NODE)(&List->PartialDescriptors[0] + 1);
}

static UCHAR Sum(const void *Data, ULONG Length) { const UCHAR *p = Data; UCHAR s = 0; while (Length--) s += *p++; return s; }
static BOOLEAN InKseg0(ULONGLONG Address, ULONG Length)
{
    return Address >= RAM_BASE && Address + Length <= RAM_BASE + RAM_BYTES && Address + Length <= 0x80000000ULL + ARM_LOADER_KSEG0_SIZE;
}

static PDESCRIPTION_HEADER MakeTable(ULONG Address, ULONG Signature, ULONG Length, UCHAR Revision)
{
    PDESCRIPTION_HEADER Table = GuestPointer(Address);
    ULONG Index;
    memset(Table, 0, Length);
    Table->Signature = Signature;
    Table->Length = Length;
    Table->Revision = Revision;
    memcpy(Table->OEMID, "MSFT  ", 6);
    for (Index = sizeof(*Table); Index < Length; Index++) ((PUCHAR)Table)[Index] = (UCHAR)(Index * 7 + Signature);
    Table->Checksum = (UCHAR)(0 - Sum(Table, Length));
    return Table;
}

static void Seal(PDESCRIPTION_HEADER Table) { Table->Checksum = 0; Table->Checksum = (UCHAR)(0 - Sum(Table, Table->Length)); }

/* Firmware tables as the Surface RT lays them out: RSDP 0xFE2EC014, XSDT/FADT/DSDT/MADT/CSRT/DBG2 in 0xFD8E0000-0xFE2EC000. */
static ULONG Tables[4] = { 0xFD8E1000UL, 0xFD90A000UL, 0xFD90F000UL, 0xFE2EC100UL };
static ULONG Signatures[4] = { FADT_SIGNATURE, APIC_SIGNATURE, 0x54525343, 0x32474244 };

static void Build(BOOLEAN Extended)
{
    PRSDP Rsdp;
    PDESCRIPTION_HEADER Root;
    PFADT Fadt;
    ULONG Index;

    memset(GuestPointer(FW_BASE), 0, FW_BYTES);
    Root = MakeTable(0xFD8E0000UL, Extended ? XSDT_SIGNATURE : RSDT_SIGNATURE,
                     sizeof(DESCRIPTION_HEADER) + 4 * (Extended ? 8 : 4), 1);
    for (Index = 0; Index < 4; Index++)
    {
        ULONGLONG Address = Tables[Index];
        MakeTable(Tables[Index], Signatures[Index], Index == 0 ? (Extended ? sizeof(FADT) - 8 : 116) : 0x2C + Index * 0x31, Extended ? 5 : 1);
        memcpy((PUCHAR)(Root + 1) + Index * (Extended ? 8 : 4), &Address, Extended ? 8 : 4);
    }
    Seal(Root);
    MakeTable(0xFD8E2000UL, DSDT_SIGNATURE, 0x2F31, 2);
    Fadt = GuestPointer(Tables[0]);
    Fadt->dsdt = 0xFD8E2000UL;
    if (Extended) Fadt->x_dsdt.QuadPart = 0xFD8E2000ULL;
    Seal(&Fadt->Header);

    Rsdp = GuestPointer(0xFE2EC014UL);
    memset(Rsdp, 0, 36);
    Rsdp->Signature = RSDP_SIGNATURE;
    memcpy(Rsdp->OEMID, "MSFT  ", 6);
    Rsdp->Revision = Extended ? 2 : 0;
    if (Extended) { Rsdp->Length = 36; Rsdp->XsdtAddress.QuadPart = 0xFD8E0000ULL; }
    else Rsdp->RsdtAddress = 0xFD8E0000UL;
    Rsdp->Checksum = (UCHAR)(0 - Sum(Rsdp, 20));
    if (Extended) Rsdp->XChecksum = (UCHAR)(0 - Sum(Rsdp, 36));
    FirmwareRsdp = Rsdp;
}

static void Run(BOOLEAN Extended)
{
    PACPI_BIOS_MULTI_NODE Node;
    PRSDP Rsdp;
    PDESCRIPTION_HEADER Root, Table, Original;
    PFADT Fadt;
    ULONGLONG Address, Dsdt;
    ULONG Index;

    Build(Extended);
    RamUsed = 0;
    Node = Place();

    /* The HAL reads the RSDP and the root table at these addresses through KSEG0 before Mm runs. */
    HOST_CHECK(InKseg0(Node->RsdpAddress.QuadPart, Extended ? 36 : 20));
    HOST_CHECK(InKseg0(Node->RsdtAddress.QuadPart, sizeof(DESCRIPTION_HEADER)));
    if (!InKseg0(Node->RsdpAddress.QuadPart, 20) || !InKseg0(Node->RsdtAddress.QuadPart, sizeof(DESCRIPTION_HEADER))) return;
    Rsdp = GuestPointer(Node->RsdpAddress.QuadPart);
    HOST_CHECK(memcmp(Rsdp, FirmwareRsdp, 8) == 0 && memcmp((PUCHAR)Rsdp + 9, (PUCHAR)FirmwareRsdp + 9, 7) == 0);
    HOST_CHECK(Sum(Rsdp, 20) == 0);
    HOST_CHECK(Rsdp->Revision == FirmwareRsdp->Revision);
    if (Extended)
    {
        HOST_CHECK(Sum(Rsdp, 36) == 0);
        HOST_CHECK(Rsdp->Length == 36);
        HOST_CHECK((ULONGLONG)Rsdp->XsdtAddress.QuadPart == (ULONGLONG)Node->RsdtAddress.QuadPart);
    }
    else
    {
        HOST_CHECK(Rsdp->RsdtAddress == Node->RsdtAddress.QuadPart);
    }

    Root = GuestPointer(Node->RsdtAddress.QuadPart);
    Original = GuestPointer(0xFD8E0000UL);
    HOST_CHECK(InKseg0(Node->RsdtAddress.QuadPart, Root->Length));
    HOST_CHECK(Root->Length == Original->Length && memcmp(Root, Original, 8) == 0);
    HOST_CHECK(Sum(Root, Root->Length) == 0);
    for (Index = 0; Index < 4; Index++)
    {
        Address = 0;
        memcpy(&Address, (PUCHAR)(Root + 1) + Index * (Extended ? 8 : 4), Extended ? 8 : 4);
        Original = GuestPointer(Tables[Index]);
        HOST_CHECK(InKseg0(Address, Original->Length));
        if (!InKseg0(Address, Original->Length)) continue;
        Table = GuestPointer(Address);
        HOST_CHECK(Sum(Table, Table->Length) == 0);
        HOST_CHECK(Table->Length == Original->Length);
        if (Index != 0)
        {
            HOST_CHECK(memcmp(Table, Original, Original->Length) == 0);
            continue;
        }

        /* The FADT's DSDT pointer follows the copy; everything else is the firmware's. */
        Fadt = (PFADT)Table;
        Dsdt = Extended ? (ULONGLONG)Fadt->x_dsdt.QuadPart : Fadt->dsdt;
        HOST_CHECK(Fadt->dsdt == (ULONG)Dsdt);
        HOST_CHECK(memcmp((PUCHAR)Table + 36, (PUCHAR)Original + 36, FIELD_OFFSET(FADT, dsdt) - 36) == 0);
        HOST_CHECK(InKseg0(Dsdt, 0x2F31));
        if (InKseg0(Dsdt, 0x2F31))
        {
            HOST_CHECK(memcmp(GuestPointer(Dsdt), GuestPointer(0xFD8E2000UL), 0x2F31) == 0);
        }
    }

    /* Firmware memory is left as it was. */
    HOST_CHECK(FirmwareRsdp->Revision == (Extended ? 2 : 0));
    HOST_CHECK(Sum(FirmwareRsdp, 20) == 0);
}

/* Tables the firmware already left in KSEG0 stay where they are. */
static void RunInside(void)
{
    PRSDP Rsdp;
    PDESCRIPTION_HEADER Root;
    PACPI_BIOS_MULTI_NODE Node;
    ULONGLONG Address = RAM_BASE + 0x8000;

    memset(GuestPointer(RAM_BASE), 0, RAM_BYTES);
    RamUsed = 0x10000;
    Root = GuestPointer(RAM_BASE + 0x1000);
    memset(Root, 0, sizeof(*Root) + 8);
    Root->Signature = XSDT_SIGNATURE;
    Root->Length = sizeof(*Root) + 8;
    memcpy(Root + 1, &Address, 8);
    MakeTable(RAM_BASE + 0x8000, APIC_SIGNATURE, 0x40, 3);
    Seal(Root);
    Rsdp = GuestPointer(RAM_BASE);
    memset(Rsdp, 0, 36);
    Rsdp->Signature = RSDP_SIGNATURE;
    Rsdp->Revision = 2;
    Rsdp->Length = 36;
    Rsdp->XsdtAddress.QuadPart = RAM_BASE + 0x1000;
    FirmwareRsdp = Rsdp;
    Node = Place();
    HOST_CHECK(Node->RsdpAddress.QuadPart == RAM_BASE);
    HOST_CHECK(Node->RsdtAddress.QuadPart == RAM_BASE + 0x1000);
    HOST_CHECK(RamUsed == 0x10000);
}

int main(void)
{
    GuestInitialize();
    GuestMap(RAM_BASE, RAM_BYTES);
    GuestMap(FW_BASE, FW_BYTES);
    ArmLoader.Kseg0PhysicalBase = 0x80000000UL;
    FirmwareRsdp = NULL;
    OslAddAcpi(&System);
    HOST_CHECK(!System.Child && !OslAcpiPresent);
    Run(TRUE);
    Run(FALSE);
    RunInside();
    return HOST_CHECK_DONE();
}
