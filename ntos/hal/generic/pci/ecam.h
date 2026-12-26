/*
 * PROJECT:         LiberNT HAL
 * LICENSE:         GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:         PCI Express configuration windows
 */

#pragma once

#pragma pack(push, 1)

typedef struct _HALP_ACPI_MCFG
{
    DESCRIPTION_HEADER Header;
    ULONGLONG Reserved;
} HALP_ACPI_MCFG, *PHALP_ACPI_MCFG;

typedef struct _HALP_ACPI_MCFG_ALLOCATION
{
    ULONGLONG BaseAddress;
    USHORT PciSegment;
    UCHAR StartBusNumber;
    UCHAR EndBusNumber;
    ULONG Reserved;
} HALP_ACPI_MCFG_ALLOCATION, *PHALP_ACPI_MCFG_ALLOCATION;
#pragma pack(pop)

#define HALP_ACPI_MAX_MCFG_ALLOCATIONS 32
extern HALP_ACPI_MCFG_ALLOCATION HalpAcpiMcfgAllocationStorage[HALP_ACPI_MAX_MCFG_ALLOCATIONS];
extern PHALP_ACPI_MCFG_ALLOCATION HalpAcpiMcfgAllocations;
extern ULONG HalpAcpiMcfgAllocationCount;

extern volatile LONG HalpAcpiEcamCoverageFlags;

#define HALP_ACPI_ECAM_COVERAGE_USED              0x00000001L
#define HALP_ACPI_ECAM_COVERAGE_NO_TABLE          0x00000002L
#define HALP_ACPI_ECAM_COVERAGE_SEGMENT_ANY       0x00000004L
#define HALP_ACPI_ECAM_COVERAGE_NO_ALLOCATION     0x00000008L
#define HALP_ACPI_ECAM_COVERAGE_BUS_TOO_HIGH      0x00000010L
#define HALP_ACPI_ECAM_COVERAGE_OFFSET_TOO_HIGH   0x00000020L
#define HALP_ACPI_ECAM_COVERAGE_RANGE_OVERRUN     0x00000040L
#define HALP_ACPI_ECAM_COVERAGE_ZERO_LENGTH       0x00000080L

USHORT
HalpPciDefaultSegment(
    _In_ ULONG Bus);

BOOLEAN
NTAPI
HalpAcpiAccessConfigEcam(
    _In_ BOOLEAN Write,
    _In_ USHORT Segment,
    _In_ ULONG BusNumber,
    _In_ PCI_SLOT_NUMBER Slot,
    _Inout_updates_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length
    );

PVOID
HalpMapConfigSpace(
    _In_ PHYSICAL_ADDRESS PhysicalPage);

BOOLEAN
HalpPciAccessEcam(
    _In_ BOOLEAN Write,
    _In_ ULONGLONG Base,
    _In_ ULONG Bus,
    _In_ PCI_SLOT_NUMBER Slot,
    _Inout_updates_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length);

BOOLEAN
NTAPI
HalpArchAccessPciConfigSpace(
    _In_ BOOLEAN Write,
    _In_ USHORT Segment,
    _In_ ULONG BusNumber,
    _In_ PCI_SLOT_NUMBER Slot,
    _Inout_updates_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length
    );

ULONG
HalpPciTransferConfig(
    _In_ BOOLEAN Write,
    _In_ USHORT Segment,
    _In_ ULONG BusNumber,
    _In_ PCI_SLOT_NUMBER Slot,
    _Inout_updates_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length
    );
