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

static BOOLEAN
HalpPciFindRoot(ULONG Segment, UCHAR Bus, PUSHORT Resolved, ULONGLONG *Base)
{
    assert(!Resolved && Base);
    if (Segment != 5 || Bus != 0x90)
        return FALSE;
    *Base = 0x30000000;
    return TRUE;
}

static ULONG FillSize;
static VOID
RtlFillMemory(PVOID Buffer, ULONG Length, UCHAR Value)
{
    FillSize = Length;
    assert(Length <= PCI_EXTENDED_CONFIG_LENGTH);
    memset(Buffer, Value, Length);
}

#define _Out_
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#include "mcfg_range.h"
#include "mcfg_query.h"
#include "bcm2712_ecam.h"
static BOOLEAN UseBoardBackend;
#define HalpArchAccessPciConfigSpace(...) (UseBoardBackend && Bcm2712PciAccessConfigSpace(__VA_ARGS__))
#include "ecam_code.h"
#include "mcfg.h"

#define _In_reads_bytes_(n)
#define _Out_writes_bytes_all_(n)
#define _Out_writes_bytes_(n)
#define PCI_COMMON_HDR_LENGTH 64
#define DPRINT(...) ((void)0)
typedef ULONG BUS_DATA_TYPE;
#define PCIConfiguration 4
typedef struct { union { struct { UCHAR Pad[60], InterruptLine, InterruptPin; } type0; } u; } *PPCI_COMMON_CONFIG;

static BOOLEAN HalpArm64PciRouteQueryCallback;
static USHORT RouteSegment;

static BOOLEAN
HalpArm64QueryPciRouteCached(USHORT Segment, UCHAR Bus, UCHAR Device, UCHAR Function, UCHAR Pin,
                             PULONG Gsi, PUCHAR Polarity, PUCHAR Trigger)
{
    CHECK(Bus == 0x90 && !Device && !Function && Pin == 1);
    RouteSegment = Segment;
    *Gsi = 42;
    *Polarity = *Trigger = 0;
    return TRUE;
}

#include "config_api.h"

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
TestOverlappingSegments(VOID)
{
    UCHAR Header[PCI_COMMON_HDR_LENGTH];
    PCI_SLOT_NUMBER Slot = {0};
    ULONG Before;

    HalpArm64PciRouteQueryCallback = TRUE;
    ((PUCHAR)Page)[60] = 0xff;
    ((PUCHAR)Page)[61] = 1;
    CHECK(HalGetPciConfigDataByOffset(MAXUSHORT, 0x90, 0, Header, 0, sizeof(Header)) == sizeof(Header));
    CHECK(Address == 0x109000000 && RouteSegment == MAXUSHORT && Header[60] == 42);
    CHECK(HalGetBusDataByOffset(PCIConfiguration, 0x90, 0, Header, 0, sizeof(Header)) == sizeof(Header));
    CHECK(Address == 0x29000000 && RouteSegment == 7 && Header[60] == 42);
    CHECK(((PUCHAR)Page)[60] == 0xff);
    HalpArm64PciRouteQueryCallback = FALSE;

    UseBoardBackend = TRUE;
    Slot.u.bits.FunctionNumber = 1;
    CHECK(HalpPciTransferConfig(FALSE, 7, 0x90, Slot, Header, 0, 1) == 1);
    CHECK(Address == 0x29001000 && Header[0] == 0xa5);
    Before = Maps;
    CHECK(HalpPciTransferConfig(FALSE, MAXUSHORT, 0x90, Slot, Header, 0, 1) == 1);
    CHECK(Header[0] == 0xff && Header[1] == 0xa5 && Maps == Before);
    CHECK(HalpPciTransferConfig(TRUE, MAXUSHORT, 0x90, Slot, Header, 0, 1) == 1);
    CHECK(Maps == Before && ((PUCHAR)Page)[0] == 0xa5);
    UseBoardBackend = FALSE;
}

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

/* Two ranges of one segment with the same base, the higher buses first */
static VOID
TestSharedBase(VOID)
{
    static const struct { ULONG Bus, Device, Function; ULONGLONG Address; } Mapped[] =
    {
        {0x90, 0, 0, 0x29000000}, {0x91, 0, 0, 0x29100000}, {0xaf, 0, 0, 0x2af00000}, {0x90, 1, 2, 0x2900a000},
        {0x00, 0, 0, 0x20000000}, {0x10, 0, 0, 0x21000000}, {0x3f, 31, 7, 0x23fff000},
    };
    struct
    {
        HALP_ACPI_MCFG Table;
        HALP_ACPI_MCFG_ALLOCATION Entries[2];
    } Input = {0};
    PCI_SLOT_NUMBER Slot = {0};
    UCHAR Bytes[4];
    ULONG Before;

    HalpAcpiMcfgAllocationCount = 0;
    Faults = 0;
    Input.Table.Header.Length = sizeof(Input);
    Input.Entries[0] = (HALP_ACPI_MCFG_ALLOCATION){0x20000000, 0, 0x90, 0xaf, 0};
    Input.Entries[1] = (HALP_ACPI_MCFG_ALLOCATION){0x20000000, 0, 0x00, 0x3f, 0};
    HalpInstallMcfg(&Input);
    CHECK(HalpAcpiMcfgAllocationCount == 2 && !Faults);
    for (ULONG i = 0; i < RTL_NUMBER_OF(Mapped); ++i)
    {
        Slot.u.bits.DeviceNumber = Mapped[i].Device;
        Slot.u.bits.FunctionNumber = Mapped[i].Function;
        CHECK(HalpAcpiAccessConfigEcam(FALSE, 0, Mapped[i].Bus, Slot, Bytes, 0, sizeof(Bytes)));
        CHECK(Address == Mapped[i].Address);
    }
    Slot.u.AsULONG = 0;
    Before = Maps;
    CHECK(!HalpAcpiAccessConfigEcam(FALSE, 0, 0x40, Slot, Bytes, 0, sizeof(Bytes)));
    CHECK(!HalpAcpiAccessConfigEcam(FALSE, 0, 0x8f, Slot, Bytes, 0, sizeof(Bytes)));
    CHECK(!HalpAcpiAccessConfigEcam(FALSE, 0, 0xb0, Slot, Bytes, 0, sizeof(Bytes)));
    CHECK(Maps == Before);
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
    CHECK(HalGetBusDataByOffset(PCIConfiguration, 0x90, 0, Bytes, 0, 4) == 4);
    CHECK(Address == 0x39000000);
    Before = Maps;
    CHECK(!HalSetPciConfigDataByOffset(0, 0x90, 0, Bytes, 0, 4));
    CHECK(Maps == Before);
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
    CHECK(HalGetBusDataByOffset(PCIConfiguration, 0x90, 0, Bytes, 0, 4) == 4);
    CHECK(Address == 0x29000000);
    CHECK(HalSetPciConfigDataByOffset(MAXUSHORT, 0x90, 0, Bytes, 0, 4) == 4);
    CHECK(Address == 0x109000000);
    CHECK(HalSetBusDataByOffset(PCIConfiguration, 0x90, 0, Bytes, 0, 4) == 4);
    CHECK(Address == 0x29000000);
    TestOverlappingSegments();
    Before = Maps;
    CHECK(HalpPhase0GetPciDataByOffsetArm64(0x90, Slot, Bytes, 0, 2) == 2);
    CHECK(Bytes[0] == 0xff && Bytes[1] == 0xff && FillSize == 2);
    CHECK(!HalpPhase0SetPciDataByOffsetArm64(0x90, Slot, Bytes, 0, 2));
    CHECK(Maps == Before);
    CHECK(HalpPhase0GetPciDataByOffsetArm64(0, Slot, Bytes, 4095, UINT32_MAX) == 1);
    CHECK(Address == 0x40000000 && Bytes[0] == 0xa5);
    CHECK(HalpPhase0SetPciDataByOffsetArm64(0, Slot, Bytes, 4095, UINT32_MAX) == 1);
    CHECK(WriteWidth == 1);
    FillSize = 0;
    CHECK(HalGetPciConfigDataByOffset(7, 0x90, 0, Bytes, 4095, UINT32_MAX) == 1);
    CHECK(Bytes[0] == 0xa5 && !FillSize);
    CHECK(HalSetPciConfigDataByOffset(7, 0x90, 0, Bytes, 4095, UINT32_MAX) == 1);
    CHECK(WriteWidth == 1);
    Slot.u.bits.DeviceNumber = 31;
    Slot.u.bits.FunctionNumber = 7;
    Bytes[0] = 0x5a;
    CHECK(HalpAcpiAccessConfigEcam(TRUE, 7, 0xaf, Slot, Bytes, 4095, 1));
    CHECK(Address == 0x2afff000);
    CHECK(WriteWidth == 1);
    CHECK(Page[1023] == 0x5aa5a5a5);
    CHECK(HalGetBusDataByOffset(PCIConfiguration, 0xaf, Slot.u.AsULONG, Bytes, 4095, 1) == 1);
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
    TestSharedBase();
    TestDeviceTree();
    printf("ECAM: %u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
