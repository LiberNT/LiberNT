/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verifies that the ARMv7 loader hands the HAL ACPI tables it can reach through KSEG0
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <sys/mman.h>
typedef unsigned char BOOLEAN, UCHAR, *PUCHAR;
typedef uint16_t USHORT;
typedef uint32_t ULONG, *PULONG;
typedef int32_t LONG;
typedef uint64_t ULONGLONG, *PULONGLONG;
typedef int64_t LONGLONG;
typedef uintptr_t ULONG_PTR;
typedef size_t SIZE_T;
typedef void *PVOID;
typedef const char *PCSTR;
typedef union { struct { ULONG LowPart; LONG HighPart; }; LONGLONG QuadPart; } LARGE_INTEGER, PHYSICAL_ADDRESS;
#define VOID void
#define TRUE 1
#define FALSE 0
#define _In_
#define _In_opt_
#define _Out_
#define ANYSIZE_ARRAY 1
#define DUMMYUNIONNAME
#define FIELD_OFFSET(t, f) ((ULONG)offsetof(t, f))
#define ALIGN_UP_BY(n, a) (((n) + (a) - 1) & ~((a) - 1))
#define RtlCopyMemory(d, s, n) memcpy((d), (s), (n))
#define OslTrace(...) ((void)0)

static unsigned Asserts;
#define ASSERT(e) do { if (!(e)) { Asserts++; printf("ASSERT %s\n", #e); } } while (0)

#pragma pack(push, 1)
#include "sdk/include/libernt/drivers/acpi/acpi.h"
#pragma pack(pop)

typedef enum { LoaderFree, LoaderSpecialMemory } TYPE_OF_MEMORY;
typedef enum { AdapterClass } CONFIGURATION_CLASS;
typedef enum { MultiFunctionAdapter } CONFIGURATION_TYPE;
typedef ULONG IDENTIFIER_FLAG;
typedef struct { int Dummy; } CONFIGURATION_COMPONENT_DATA, *PCONFIGURATION_COMPONENT_DATA;
#define CmResourceTypeDeviceSpecific 5
#define CmResourceShareUndetermined 0
typedef struct
{
    UCHAR Type;
    UCHAR ShareDisposition;
    USHORT Flags;
    union { struct { ULONG DataSize; ULONG Reserved1; ULONG Reserved2; } DeviceSpecificData; ULONG Raw[3]; } u;
} CM_PARTIAL_RESOURCE_DESCRIPTOR, *PCM_PARTIAL_RESOURCE_DESCRIPTOR;
typedef struct { USHORT Version; USHORT Revision; ULONG Count; CM_PARTIAL_RESOURCE_DESCRIPTOR PartialDescriptors[1]; }
    CM_PARTIAL_RESOURCE_LIST, *PCM_PARTIAL_RESOURCE_LIST;

#include "arm_kseg0.h"
#define ARM_MAX_PHYSICAL 0x100000000ULL

/* Guest physical memory: KSEG0 RAM (loader allocations) and the firmware's ACPI area above KSEG0. */
#define RAM_BASE 0x80100000UL
#define RAM_BYTES 0x100000UL
#define FW_BASE 0xFD8E0000UL
#define FW_BYTES 0xB00000UL
static UCHAR *Ram, *Fw;
static ULONG RamUsed;
static struct { ULONGLONG Kseg0PhysicalBase; } ArmLoader = { 0x80000000ULL };

/* Guest memory sits at its physical addresses, so the loader's own pointer conversions hold */
static PVOID MapGuest(ULONG Base, ULONG Bytes)
{
    PVOID Memory = mmap((PVOID)(ULONG_PTR)Base, Bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (Memory != (PVOID)(ULONG_PTR)Base) { printf("FAIL no guest memory at 0x%08X\n", Base); exit(2); }
    return Memory;
}

static PVOID GuestPointer(ULONGLONG Address)
{
    if (Address >= RAM_BASE && Address - RAM_BASE < RAM_BYTES) return Ram + (Address - RAM_BASE);
    if (Address >= FW_BASE && Address - FW_BASE < FW_BYTES) return Fw + (Address - FW_BASE);
    printf("FAIL address 0x%llx is not memory\n", (unsigned long long)Address);
    exit(1);
}

static PVOID MmAllocateMemoryWithType(SIZE_T Size, TYPE_OF_MEMORY Type)
{
    PVOID Memory;
    (void)Type;
    Size = ALIGN_UP_BY(Size, 0x1000);
    if (RamUsed + Size > RAM_BYTES) return NULL;
    Memory = Ram + RamUsed;
    RamUsed += (ULONG)Size;
    return Memory;
}

static PRSDP FirmwareRsdp;
static PRSDP FwGetAcpiRootPointer(void) { return FirmwareRsdp; }
static BOOLEAN OslAcpiPresent;
static PCM_PARTIAL_RESOURCE_LIST Recorded;
static PCM_PARTIAL_RESOURCE_LIST OslAllocateResourceList(ULONG Descriptors, ULONG ExtraSize, PULONG Size)
{
    *Size = FIELD_OFFSET(CM_PARTIAL_RESOURCE_LIST, PartialDescriptors) + Descriptors * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR) +
            ExtraSize;
    return calloc(1, *Size);
}
static BOOLEAN OslCreateComponent(PCONFIGURATION_COMPONENT_DATA Parent, CONFIGURATION_CLASS Class, CONFIGURATION_TYPE Type,
                                  IDENTIFIER_FLAG Flags, PCSTR Identifier, PVOID Data, ULONG DataSize)
{
    (void)Parent; (void)Class; (void)Type; (void)Flags; (void)Identifier; (void)DataSize;
    Recorded = Data;
    return TRUE;
}

#include "arm_acpi_place.h"
#include "arm_acpi_hw.h"

static unsigned Checks, Failures;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; if (Failures < 30) printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #e); } } while (0)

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

    memset(Fw, 0, FW_BYTES);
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
    Asserts = 0;
    Recorded = NULL;
    OslAddAcpi(NULL);
    CHECK(Recorded != NULL);
    if (!Recorded) return;
    Node = (PACPI_BIOS_MULTI_NODE)(&Recorded->PartialDescriptors[0] + 1);

    /* The HAL reads the RSDP and the root table at these addresses through KSEG0 before Mm runs. */
    CHECK(InKseg0(Node->RsdpAddress.QuadPart, Extended ? 36 : 20));
    CHECK(InKseg0(Node->RsdtAddress.QuadPart, sizeof(DESCRIPTION_HEADER)));
    if (!InKseg0(Node->RsdpAddress.QuadPart, 20) || !InKseg0(Node->RsdtAddress.QuadPart, sizeof(DESCRIPTION_HEADER))) return;
    Rsdp = GuestPointer(Node->RsdpAddress.QuadPart);
    CHECK(memcmp(Rsdp, FirmwareRsdp, 8) == 0 && memcmp((PUCHAR)Rsdp + 9, (PUCHAR)FirmwareRsdp + 9, 7) == 0);
    CHECK(Sum(Rsdp, 20) == 0);
    CHECK(Rsdp->Revision == FirmwareRsdp->Revision);
    if (Extended)
    {
        CHECK(Sum(Rsdp, 36) == 0);
        CHECK(Rsdp->Length == 36);
        CHECK((ULONGLONG)Rsdp->XsdtAddress.QuadPart == (ULONGLONG)Node->RsdtAddress.QuadPart);
    }
    else
    {
        CHECK(Rsdp->RsdtAddress == Node->RsdtAddress.QuadPart);
    }

    Root = GuestPointer(Node->RsdtAddress.QuadPart);
    Original = GuestPointer(0xFD8E0000UL);
    CHECK(InKseg0(Node->RsdtAddress.QuadPart, Root->Length));
    CHECK(Root->Length == Original->Length && memcmp(Root, Original, 8) == 0);
    CHECK(Sum(Root, Root->Length) == 0);
    for (Index = 0; Index < 4; Index++)
    {
        Address = 0;
        memcpy(&Address, (PUCHAR)(Root + 1) + Index * (Extended ? 8 : 4), Extended ? 8 : 4);
        Original = GuestPointer(Tables[Index]);
        CHECK(InKseg0(Address, Original->Length));
        if (!InKseg0(Address, Original->Length)) continue;
        Table = GuestPointer(Address);
        CHECK(Sum(Table, Table->Length) == 0);
        CHECK(Table->Length == Original->Length);
        if (Index != 0)
        {
            CHECK(memcmp(Table, Original, Original->Length) == 0);
            continue;
        }

        /* The FADT's DSDT pointer follows the copy; everything else is the firmware's. */
        Fadt = (PFADT)Table;
        Dsdt = Extended ? (ULONGLONG)Fadt->x_dsdt.QuadPart : Fadt->dsdt;
        CHECK(Fadt->dsdt == (ULONG)Dsdt);
        CHECK(memcmp((PUCHAR)Table + 36, (PUCHAR)Original + 36, FIELD_OFFSET(FADT, dsdt) - 36) == 0);
        CHECK(InKseg0(Dsdt, 0x2F31));
        if (InKseg0(Dsdt, 0x2F31))
        {
            CHECK(memcmp(GuestPointer(Dsdt), GuestPointer(0xFD8E2000UL), 0x2F31) == 0);
        }
    }
    CHECK(Asserts == 0);

    /* Firmware memory is left as it was. */
    CHECK(FirmwareRsdp->Revision == (Extended ? 2 : 0));
    CHECK(Sum(FirmwareRsdp, 20) == 0);
}

/* Tables the firmware already left in KSEG0 stay where they are. */
static void RunInside(void)
{
    PRSDP Rsdp;
    PDESCRIPTION_HEADER Root;
    PACPI_BIOS_MULTI_NODE Node;
    ULONGLONG Address = RAM_BASE + 0x8000;

    memset(Ram, 0, RAM_BYTES);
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
    Recorded = NULL;
    OslAddAcpi(NULL);
    CHECK(Recorded != NULL);
    if (!Recorded) return;
    Node = (PACPI_BIOS_MULTI_NODE)(&Recorded->PartialDescriptors[0] + 1);
    CHECK(Node->RsdpAddress.QuadPart == RAM_BASE);
    CHECK(Node->RsdtAddress.QuadPart == RAM_BASE + 0x1000);
    CHECK(RamUsed == 0x10000);
}

int main(void)
{
    Ram = MapGuest(RAM_BASE, RAM_BYTES);
    Fw = MapGuest(FW_BASE, FW_BYTES);
    Run(TRUE);
    Run(FALSE);
    RunInside();
    printf("%s: %u checks, %u failures\n", Failures ? "FAIL" : "PASS", Checks, Failures);
    return Failures != 0;
}
