/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MCFG ECAM offsets are absolute from bus 0, including allocations whose first bus is not 0
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/hal/armcommon/acpi/halacpi.c"
#include <hostrt.h>

/* The CIX P1 stock MCFG: one bus-zero-based table with allocations whose first bus is above zero. */
static HALP_ACPI_MCFG_ALLOCATION Allocations[] = {
    { 0x20000000ULL, 0, 0x90, 0xAF, 0 },
    { 0x20000000ULL, 0, 0x00, 0x3F, 0 },
};

/* The page of configuration space mapped last */
static ULONG Page[PAGE_SIZE / sizeof(ULONG)];
static ULONG Maps;
static ULONGLONG Mapped;
PVOID HalpArchMapConfigSpace(PHYSICAL_ADDRESS Physical)
{
    Maps++;
    Mapped = Physical.QuadPart;
    RtlZeroMemory(Page, sizeof(Page));
    return Page;
}

int main(void)
{
    PCI_SLOT_NUMBER Slot;
    UCHAR Buffer[16];

    HalpAcpiMcfgAllocations = Allocations;
    HalpAcpiMcfgAllocationCount = RTL_NUMBER_OF(Allocations);
    RtlZeroMemory(&Slot, sizeof(Slot));
    RtlFillMemory(Buffer, sizeof(Buffer), 0xFF);

    /* Above-zero allocation: bus 0x90 is at BaseAddress + 0x9000000, not BaseAddress + 0. */
    HOST_CHECK(HalpAcpiEcamOffsetInAllocation(&Allocations[0], 0x90, 0, 0, 0) == 0x9000000ULL);
    HOST_CHECK(HalpAcpiEcamOffsetInAllocation(&Allocations[0], 0x91, 0, 0, 0) == 0x9100000ULL);
    HOST_CHECK(HalpAcpiEcamOffsetInAllocation(&Allocations[0], 0xAF, 0, 0, 0) == 0xAF00000ULL);
    HOST_CHECK(HalpAcpiEcamOffsetInAllocation(&Allocations[0], 0x90, 1, 2, 0x40) ==
          (0x9000000ULL + (1ULL << 15) + (2ULL << 12) + 0x40));

    /* Bus-zero control: the same formula must keep working for an allocation that starts at bus 0. */
    HOST_CHECK(HalpAcpiEcamOffsetInAllocation(&Allocations[1], 0x00, 0, 0, 0) == 0);
    HOST_CHECK(HalpAcpiEcamOffsetInAllocation(&Allocations[1], 0x10, 0, 0, 0) == 0x1000000ULL);
    HOST_CHECK(HalpAcpiEcamOffsetInAllocation(&Allocations[1], 0x3F, 0, 0, 0) == 0x3F00000ULL);

    /* The window check is relative to StartBusNumber; the access offset is absolute from bus 0. */
    HOST_CHECK(HalpAcpiAccessConfigEcam(TRUE, 0, 0x90, Slot, Buffer, 0, 4));
    HOST_CHECK(Maps == 1 && Mapped == 0x29000000ULL && Page[0] == MAXULONG);
    HOST_CHECK(HalpAcpiAccessConfigEcam(TRUE, 0, 0xAF, Slot, Buffer, 0xFFC, 4));
    HOST_CHECK(Maps == 2 && Mapped == 0x2AF00000ULL && Page[0xFFC / 4] == MAXULONG);
    HOST_CHECK(!HalpAcpiAccessConfigEcam(TRUE, 0, 0x90, Slot, Buffer, 0xFFC, 8));
    HOST_CHECK(!HalpAcpiAccessConfigEcam(TRUE, 0, 0x90, Slot, Buffer, 0x1000, 4));
    HOST_CHECK(HalpAcpiAccessConfigEcam(TRUE, 0, 0x10, Slot, Buffer, 0, 4));
    HOST_CHECK(Maps == 3 && Mapped == 0x21000000ULL);
    HOST_CHECK(HalpAcpiAccessConfigEcam(TRUE, 0, 0x3F, Slot, Buffer, 0xFFC, 4));
    HOST_CHECK(Maps == 4 && Mapped == 0x23F00000ULL);
    HOST_CHECK(!HalpAcpiAccessConfigEcam(TRUE, 0, 0x3F, Slot, Buffer, 0xFFC, 8));

    HOST_CHECK(Maps == 4);
    return HOST_CHECK_DONE();
}
