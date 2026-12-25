/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MCFG ECAM offsets are absolute from bus 0, including allocations whose first bus is not 0
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char BOOLEAN, UCHAR;
typedef unsigned short USHORT, *PUSHORT;
typedef unsigned int ULONG;
typedef unsigned long long ULONGLONG;
typedef long LONG;
typedef void VOID, *PVOID;
typedef const char *PCSTR;

#define TRUE 1
#define FALSE 0
#define _In_
#define _Out_
#define _Inout_
#define _In_opt_
#define _Inout_updates_bytes_(n)
#define NTAPI
#define UNALIGNED
#define DPRINT1(...) ((void)0)
#define HALP_ACPI_SEGMENT_ANY 0xFFFF
#define HALP_ACPI_ECAM_COVERAGE_USED 0x00000001L
#define HALP_ACPI_ECAM_COVERAGE_NO_TABLE 0x00000002L
#define HALP_ACPI_ECAM_COVERAGE_SEGMENT_ANY 0x00000004L
#define HALP_ACPI_ECAM_COVERAGE_NO_ALLOCATION 0x00000008L
#define HALP_ACPI_ECAM_COVERAGE_BUS_TOO_HIGH 0x00000010L
#define HALP_ACPI_ECAM_COVERAGE_OFFSET_TOO_HIGH 0x00000020L
#define HALP_ACPI_ECAM_COVERAGE_RANGE_OVERRUN 0x00000040L
#define HALP_ACPI_ECAM_COVERAGE_ZERO_LENGTH 0x00000080L

typedef struct _HALP_ACPI_MCFG_ALLOCATION {
    ULONGLONG BaseAddress;
    USHORT PciSegment;
    UCHAR StartBusNumber;
    UCHAR EndBusNumber;
    ULONG Reserved;
} HALP_ACPI_MCFG_ALLOCATION, *PHALP_ACPI_MCFG_ALLOCATION;

typedef struct {
    union {
        ULONG AsULONG;
        struct {
            ULONG FunctionNumber : 3;
            ULONG DeviceNumber : 5;
            ULONG BusNumber : 8;
            ULONG Reserved : 16;
        } bits;
    } u;
} PCI_SLOT_NUMBER;

static int Failures;
#define CHECK(e) do { if (!(e)) { Failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #e); } } while (0)

/* The CIX P1 stock MCFG: one bus-zero-based table with allocations whose first bus is above zero. */
static HALP_ACPI_MCFG_ALLOCATION Allocations[] = {
    { 0x20000000ULL, 0, 0x90, 0xAF, 0 },
    { 0x20000000ULL, 0, 0x00, 0x3F, 0 },
};
PHALP_ACPI_MCFG_ALLOCATION HalpAcpiMcfgAllocations = Allocations;
ULONG HalpAcpiMcfgAllocationCount = sizeof(Allocations) / sizeof(Allocations[0]);

static LONG LastEvent;
static ULONG WriteCalls;

static LONG HalpAcpiRecordEcamEvent(ULONG Flag, PCSTR Message)
{
    (void)Message;
    LastEvent = (LONG)Flag;
    return 0;
}

static VOID HalpAcpiReadEcamBytes(PHALP_ACPI_MCFG_ALLOCATION Allocation, ULONG BusNumber,
                                  PCI_SLOT_NUMBER Slot, ULONG Offset, PVOID Buffer, ULONG Length)
{
    (void)Allocation; (void)BusNumber; (void)Slot; (void)Offset; (void)Buffer; (void)Length;
}

static VOID HalpAcpiWriteEcamBytes(PHALP_ACPI_MCFG_ALLOCATION Allocation, ULONG BusNumber,
                                   PCI_SLOT_NUMBER Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    (void)Allocation; (void)BusNumber; (void)Slot; (void)Buffer; (void)Offset; (void)Length;
    WriteCalls++;
}

#include "acpi_ecam_offset.h"

int main(void)
{
    PCI_SLOT_NUMBER Slot;
    UCHAR Buffer[16];

    memset(&Slot, 0, sizeof(Slot));
    memset(Buffer, 0xFF, sizeof(Buffer));

    /* Above-zero allocation: bus 0x90 is at BaseAddress + 0x9000000, not BaseAddress + 0. */
    CHECK(HalpAcpiEcamOffsetInAllocation(&Allocations[0], 0x90, 0, 0, 0) == 0x9000000ULL);
    CHECK(HalpAcpiEcamOffsetInAllocation(&Allocations[0], 0x91, 0, 0, 0) == 0x9100000ULL);
    CHECK(HalpAcpiEcamOffsetInAllocation(&Allocations[0], 0xAF, 0, 0, 0) == 0xAF00000ULL);
    CHECK(HalpAcpiEcamOffsetInAllocation(&Allocations[0], 0x90, 1, 2, 0x40) ==
          (0x9000000ULL + (1ULL << 15) + (2ULL << 12) + 0x40));

    /* Bus-zero control: the same formula must keep working for an allocation that starts at bus 0. */
    CHECK(HalpAcpiEcamOffsetInAllocation(&Allocations[1], 0x00, 0, 0, 0) == 0);
    CHECK(HalpAcpiEcamOffsetInAllocation(&Allocations[1], 0x10, 0, 0, 0) == 0x1000000ULL);
    CHECK(HalpAcpiEcamOffsetInAllocation(&Allocations[1], 0x3F, 0, 0, 0) == 0x3F00000ULL);

    /* The window check is relative to StartBusNumber; the access offset is absolute from bus 0. */
    CHECK(HalpAcpiAccessConfigEcam(TRUE, 0, 0x90, Slot, Buffer, 0, 4));
    CHECK(WriteCalls == 1);
    CHECK(HalpAcpiAccessConfigEcam(TRUE, 0, 0xAF, Slot, Buffer, 0xFFC, 4));
    CHECK(WriteCalls == 2);
    CHECK(!HalpAcpiAccessConfigEcam(TRUE, 0, 0x90, Slot, Buffer, 0xFFC, 8));
    CHECK(!HalpAcpiAccessConfigEcam(TRUE, 0, 0x90, Slot, Buffer, 0x1000, 4));
    CHECK(HalpAcpiAccessConfigEcam(TRUE, 0, 0x10, Slot, Buffer, 0, 4));
    CHECK(WriteCalls == 3);
    CHECK(HalpAcpiAccessConfigEcam(TRUE, 0, 0x3F, Slot, Buffer, 0xFFC, 4));
    CHECK(WriteCalls == 4);
    CHECK(!HalpAcpiAccessConfigEcam(TRUE, 0, 0x3F, Slot, Buffer, 0xFFC, 8));

    if (Failures)
    {
        printf("acpi_ecam_offset: %d failure(s)\n", Failures);
        return 1;
    }
    printf("acpi_ecam_offset: PASS\n");
    return 0;
}
