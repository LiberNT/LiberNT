/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     PCI Firmware Specification 3.2 section 4.1.2, ECAM address and transfer boundaries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef void VOID, *PVOID;
typedef uint8_t BOOLEAN, UCHAR, *PUCHAR;
typedef uint16_t USHORT, *PUSHORT;
typedef uint32_t ULONG, *PULONG;
typedef int32_t LONG;
typedef int64_t LONGLONG;
typedef uint64_t ULONGLONG;
typedef struct { int64_t QuadPart; } PHYSICAL_ADDRESS;
typedef struct
{
    union
    {
        ULONG AsULONG;
        struct { ULONG DeviceNumber : 5, FunctionNumber : 3, Reserved : 24; } bits;
    } u;
} PCI_SLOT_NUMBER;

#define TRUE 1
#define FALSE 0
#define NTAPI
#define _In_
#define _Inout_updates_bytes_(n)
#define PAGE_SIZE 4096
#define PCI_EXTENDED_CONFIG_LENGTH 4096
#define MAXULONGLONG UINT64_MAX
#define RtlCopyMemory memcpy
#define InterlockedOr(p, m) __atomic_fetch_or(p, m, __ATOMIC_SEQ_CST)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define READ_REGISTER_ULONG(p) (*(p))
#define WRITE_REGISTER_ULONG(p, v) (WriteWidth = 4, *(p) = (v))
#define WRITE_REGISTER_USHORT(p, v) (WriteWidth = 2, *(p) = (v))
#define WRITE_REGISTER_UCHAR(p, v) (WriteWidth = 1, *(p) = (v))
#define ASSERT assert
#define CHECK(x) do { ++Checks; if (!(x)) { ++Failures; printf("Line %d failed: %s\n", __LINE__, #x); } } while (0)

typedef struct { ULONG Signature, Length; UCHAR Rest[28]; } DESCRIPTION_HEADER;
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define _In_opt_
#define CODE_SEG(s)
#define DPRINT1(...) ((void)0)
#define HalpAcpiRecordFault(s, r, t, offset, v1, v2) ((void)(offset), ++Faults)

#include "ecam_types.h"

static ULONG Checks, Failures, Maps, WriteWidth;
static ULONG Page[PAGE_SIZE / sizeof(ULONG)];
static ULONGLONG Address;
static BOOLEAN FailMap;
static volatile LONG HalpAcpiEcamCoverageFlags;
static HALP_ACPI_MCFG_ALLOCATION Ranges[] =
{
    {0x40000000, 0, 0, 3, 0},
    {0x20000000, 7, 0x90, 0xaf, 0},
    {0x100000000, 1, 0x90, 0x90, 0},
    {0xfffffffffff00000, 2, 1, 2, 0}
};
static PHALP_ACPI_MCFG_ALLOCATION HalpAcpiMcfgAllocations;
static ULONG HalpAcpiMcfgAllocationCount;

static PVOID
HalpMapConfigSpace(PHYSICAL_ADDRESS Base)
{
    Maps++;
    Address = Base.QuadPart;
    return FailMap ? NULL : Page;
}

static HALP_ACPI_MCFG_ALLOCATION HalpAcpiMcfgAllocationStorage[HALP_ACPI_MAX_MCFG_ALLOCATIONS];
static ULONG Faults;

static USHORT
HalpPciResolveSegment(UCHAR Bus, BOOLEAN RequireConfig)
{
    assert(RequireConfig);
    return Bus == 0x90 ? 5 : 0;
}

#include "ecam_code.h"
#include "mcfg.h"

typedef const char *PCSTR;
typedef ULONGLONG ULONG64;
typedef void *PLOADER_PARAMETER_BLOCK;
typedef ULONG FDT, HALP_FDT_PCI_RANGES;
typedef struct { BOOLEAN Io; ULONG64 BusAddress, ParentAddress, Size; } HALP_FDT_PCI_WINDOW;

#define MAXUSHORT UINT16_MAX
#define HalpArm64OpenDeviceTree(l, f) ((void)(l), *(f) = 1)
#define HalpArm64FindDeviceTreeNode(f, c, n, node, parent, match) ((void)(f), (void)(c), *(node) = *(parent) = *(match) = 1)
#define FdtReadReg(f, n, p, i, a, s) (*(a) = 0x200000, *(s) = 0x200000, TRUE)
#define HalpFdtOpenPciRanges(f, n, p, b, e, r) (*(b) = 0x90, *(e) = 0xaf, *(r) = 0, TRUE)
#define FdtReadU32(f, n, k, v) (*(v) = 7, TRUE)
#define HalpFdtNextPciWindow(r, w) ((void)(r), (void)(w), FALSE)
#define HalpPciAddBootWindow(...) ((void)0)
#include "dt_ecam.h"

static VOID
TestDeviceTree(VOID)
{
    PCI_SLOT_NUMBER Slot = {0};
    ULONG Id;

    HalpAcpiMcfgAllocations = NULL;
    HalpAcpiMcfgAllocationCount = 0;
    HalpAcpiMcfgFromDeviceTree(NULL);
    CHECK(HalpAcpiMcfgAllocationCount == 1);
    CHECK(HalpAcpiAccessConfigEcam(FALSE, 7, 0x90, Slot, &Id, 0, 4));
    CHECK(Address == 0x200000);
    CHECK(HalpAcpiAccessConfigEcam(FALSE, 7, 0x91, Slot, &Id, 0, 4));
    CHECK(Address == 0x300000);
    CHECK(!HalpAcpiAccessConfigEcam(FALSE, 7, 0x92, Slot, &Id, 0, 4));
}

static VOID
TestMcfg(VOID)
{
    struct
    {
        HALP_ACPI_MCFG Table;
        HALP_ACPI_MCFG_ALLOCATION Entries[HALP_ACPI_MAX_MCFG_ALLOCATIONS + 1];
    } Input = {0};

    HalpAcpiMcfgAllocations = NULL;
    HalpAcpiMcfgAllocationCount = 0;
    HalpInstallMcfg(NULL);
    CHECK(!HalpAcpiMcfgAllocations && !Faults);
    Input.Table.Header.Length = sizeof(Input.Table) - 1;
    HalpInstallMcfg(&Input);
    CHECK(!HalpAcpiMcfgAllocationCount && Faults == 1);
    Input.Table.Header.Length = sizeof(Input.Table) + 1;
    HalpInstallMcfg(&Input);
    CHECK(!HalpAcpiMcfgAllocationCount && Faults == 2);
    memcpy(Input.Entries, Ranges, sizeof(Ranges));
    Input.Entries[0].StartBusNumber = 10;
    Input.Table.Header.Length = sizeof(Input.Table) + sizeof(Ranges);
    HalpInstallMcfg(&Input);
    CHECK(Faults == 4);
    CHECK(HalpAcpiMcfgAllocationCount == 2);
    CHECK(HalpAcpiMcfgAllocations == HalpAcpiMcfgAllocationStorage);
    CHECK(HalpAcpiMcfgAllocations[0].PciSegment == 7);
    CHECK(HalpAcpiMcfgAllocations[1].PciSegment == 1);
    HalpAcpiMcfgAllocationCount = 0;
    for (ULONG i = 0; i < RTL_NUMBER_OF(Input.Entries); ++i)
    {
        Input.Entries[i] = Ranges[0];
        Input.Entries[i].PciSegment = i;
    }
    Input.Table.Header.Length = sizeof(Input);
    HalpInstallMcfg(&Input);
    CHECK(HalpAcpiMcfgAllocationCount == RTL_NUMBER_OF(HalpAcpiMcfgAllocationStorage));
    CHECK(HalpAcpiMcfgAllocations[HalpAcpiMcfgAllocationCount - 1].PciSegment == HalpAcpiMcfgAllocationCount - 1);
}

int main(void)
{
    PCI_SLOT_NUMBER Slot = {0};
    UCHAR Bytes[8] = {0};
    ULONG Before;

    struct
    {
        HALP_ACPI_MCFG Table;
        HALP_ACPI_MCFG_ALLOCATION Entries[3];
    } Input = {0};

    CHECK(HalpPciDefaultSegment(0x90) == 5);
    CHECK(HalpPciDefaultSegment(0x190) == 0);
    Input.Table.Header.Length = sizeof(Input);
    memcpy(Input.Entries, Ranges, sizeof(Input.Entries));
    HalpInstallMcfg(&Input);
    CHECK(HalpAcpiMcfgAllocationCount == 3 && !Faults);
    memset(Page, 0xa5, sizeof(Page));
    CHECK(HalpAcpiAccessConfigEcam(FALSE, 0, 0, Slot, Bytes, 0, 4));
    CHECK(Address == 0x40000000);
    CHECK(HalpAcpiAccessConfigEcam(FALSE, 7, 0x90, Slot, Bytes, 0, 4));
    CHECK(Address == 0x29000000);
    CHECK(HalpAcpiAccessConfigEcam(FALSE, 1, 0x90, Slot, Bytes, 0, 4));
    CHECK(Address == 0x109000000);
    CHECK(!HalpAcpiAccessConfigEcam(FALSE, MAXUSHORT, 0x90, Slot, Bytes, 0, 4));
    HalpAcpiMcfgAllocationCount = 0;
    Input.Entries[2].PciSegment = MAXUSHORT;
    HalpInstallMcfg(&Input);
    CHECK(HalpAcpiAccessConfigEcam(FALSE, MAXUSHORT, 0x90, Slot, Bytes, 0, 4));
    CHECK(Address == 0x109000000);
    CHECK(HalpPciDefaultSegment(0x90) == 7);
    Slot.u.bits.DeviceNumber = 31;
    Slot.u.bits.FunctionNumber = 7;
    Bytes[0] = 0x5a;
    CHECK(HalpAcpiAccessConfigEcam(TRUE, 7, 0xaf, Slot, Bytes, 4095, 1));
    CHECK(Address == 0x2afff000);
    CHECK(WriteWidth == 1);
    CHECK(Page[1023] == 0x5aa5a5a5);
    CHECK(HalpAcpiAccessConfigEcam(FALSE, HalpPciDefaultSegment(0xaf), 0xaf, Slot, Bytes, 4095, 1));
    CHECK(Bytes[0] == 0x5a);
    CHECK(HalpAcpiAccessConfigEcam(TRUE, 7, 0x91, Slot, "abcde", 3, 5));
    CHECK(HalpAcpiAccessConfigEcam(FALSE, 7, 0x91, Slot, Bytes, 2, 7));
    CHECK(!memcmp(Bytes, "\xa5" "abcde" "\xa5", 7));

    CHECK(HalpAcpiAccessConfigEcam(TRUE, 7, 0x90, Slot, Bytes, 4, 2));
    CHECK(WriteWidth == 2);
    Before = Maps;
    CHECK(!HalpAcpiAccessConfigEcam(FALSE, 7, 0x8f, Slot, Bytes, 0, 1));
    CHECK(!HalpAcpiAccessConfigEcam(FALSE, 7, 0xb0, Slot, Bytes, 0, 1));
    CHECK(!HalpAcpiAccessConfigEcam(FALSE, 7, 0x190, Slot, Bytes, 0, 1));
    CHECK(!HalpAcpiAccessConfigEcam(FALSE, 3, 0x90, Slot, Bytes, 0, 1));
    CHECK(!HalpAcpiAccessConfigEcam(TRUE, 7, 0x90, Slot, Bytes, 4095, 2));
    CHECK(!HalpAcpiAccessConfigEcam(TRUE, 7, 0x90, Slot, Bytes, 1, UINT32_MAX));
    CHECK(HalpAcpiAccessConfigEcam(FALSE, 7, 0x90, Slot, Bytes, 0, 0));
    CHECK(!HalpAcpiAccessConfigEcam(FALSE, 2, 2, Slot, Bytes, 0, 4));
    CHECK(!HalpPciAccessEcam(FALSE, 0xfffffffffff00000, 1, Slot, Bytes, 0, 4));
    CHECK(Maps == Before);
    FailMap = TRUE;
    HalpAcpiEcamCoverageFlags = 0;
    CHECK(!HalpAcpiAccessConfigEcam(TRUE, 0, 1, Slot, Bytes, 0, 1));
    CHECK(!HalpAcpiAccessConfigEcam(FALSE, 0, 1, Slot, Bytes, 0, 1));
    CHECK(!(HalpAcpiEcamCoverageFlags & HALP_ACPI_ECAM_COVERAGE_USED));
    FailMap = FALSE;
    TestMcfg();
    TestDeviceTree();
    printf("ECAM: %u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
