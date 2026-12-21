/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     PCI Express configuration access through MCFG and _CBA
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <ioaccess.h>
#include <libernt/drivers/acpi/acpi.h>
#include "ecam.h"
#include "roots.h"
#include <debug.h>

HALP_ACPI_MCFG_ALLOCATION HalpAcpiMcfgAllocationStorage[HALP_ACPI_MAX_MCFG_ALLOCATIONS];
PHALP_ACPI_MCFG_ALLOCATION HalpAcpiMcfgAllocations;
ULONG HalpAcpiMcfgAllocationCount;
volatile LONG HalpAcpiEcamCoverageFlags;

BOOLEAN
HalpPciAccessEcam(
    _In_ BOOLEAN Write,
    _In_ ULONGLONG Base,
    _In_ ULONG Bus,
    _In_ PCI_SLOT_NUMBER Slot,
    _Inout_updates_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    PHYSICAL_ADDRESS Physical;
    ULONGLONG Function;
    PUCHAR Registers, Bytes = Buffer;
    ULONG Width, Value;

    if (!Buffer || Bus > 255 || Offset >= PCI_EXTENDED_CONFIG_LENGTH || Length > PCI_EXTENDED_CONFIG_LENGTH - Offset || !Length ||
        (Base & 0xfff) != 0)
        return FALSE;

    Function = ((ULONGLONG)Bus << 20) | (Slot.u.bits.DeviceNumber << 15) | (Slot.u.bits.FunctionNumber << 12);
    if (Base > MAXULONGLONG - Function)
        return FALSE;

    Physical.QuadPart = (LONGLONG)(Base + Function);
    Registers = HalpMapConfigSpace(Physical);
    if (!Registers)
        return FALSE;

    while (Length)
    {
        ASSERT(Offset < PCI_EXTENDED_CONFIG_LENGTH);
        ASSERT(Length <= PCI_EXTENDED_CONFIG_LENGTH - Offset);
        if (!Write)
        {
            ULONG Start = Offset & 3;

            Width = min(Length, 4 - Start);
            Value = READ_REGISTER_ULONG((PULONG)(Registers + Offset - Start));
            RtlCopyMemory(Bytes, (PUCHAR)&Value + Start, Width);
        }
        else if (!(Offset & 3) && Length >= sizeof(ULONG))
        {
            Width = sizeof(ULONG);
            RtlCopyMemory(&Value, Bytes, Width);
            WRITE_REGISTER_ULONG((PULONG)(Registers + Offset), Value);
        }
        else if (!(Offset & 1) && Length >= sizeof(USHORT))
        {
            USHORT Word;

            Width = sizeof(USHORT);
            RtlCopyMemory(&Word, Bytes, Width);
            WRITE_REGISTER_USHORT((PUSHORT)(Registers + Offset), Word);
        }
        else
        {
            Width = sizeof(UCHAR);
            WRITE_REGISTER_UCHAR(Registers + Offset, *Bytes);
        }
        Offset += Width;
        Bytes += Width;
        Length -= Width;
    }
    return TRUE;
}

/* Only the bus-data APIs omit the segment. Every USHORT is a valid explicit segment. */
USHORT
HalpPciDefaultSegment(
    _In_ ULONG Bus)
{
    ULONG Index;

    if (Bus > 255)
        return 0;
    if (!HalpAcpiMcfgAllocations || !HalpAcpiMcfgAllocationCount)
        return HalpPciResolveSegment((UCHAR)Bus, TRUE);

    InterlockedOr(&HalpAcpiEcamCoverageFlags, HALP_ACPI_ECAM_COVERAGE_SEGMENT_ANY);
    for (Index = 0; Index < HalpAcpiMcfgAllocationCount; ++Index)
    {
        const HALP_ACPI_MCFG_ALLOCATION *Range = &HalpAcpiMcfgAllocations[Index];

        if (Bus >= Range->StartBusNumber && Bus <= Range->EndBusNumber)
            return Range->PciSegment;
    }
    return 0;
}

BOOLEAN
NTAPI
HalpAcpiAccessConfigEcam(
    _In_ BOOLEAN Write,
    _In_ USHORT Segment,
    _In_ ULONG BusNumber,
    _In_ PCI_SLOT_NUMBER Slot,
    _Inout_updates_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    ULONG Index;
    const HALP_ACPI_MCFG_ALLOCATION *Range;
    LONG Event;

    if (!HalpAcpiMcfgAllocations || !HalpAcpiMcfgAllocationCount)
        Event = HALP_ACPI_ECAM_COVERAGE_NO_TABLE;
    else if (BusNumber > 255)
        Event = HALP_ACPI_ECAM_COVERAGE_BUS_TOO_HIGH;
    else if (Offset >= PCI_EXTENDED_CONFIG_LENGTH)
        Event = HALP_ACPI_ECAM_COVERAGE_OFFSET_TOO_HIGH;
    else if (!Length)
        Event = HALP_ACPI_ECAM_COVERAGE_ZERO_LENGTH;
    else if (Length > PCI_EXTENDED_CONFIG_LENGTH - Offset)
        Event = HALP_ACPI_ECAM_COVERAGE_RANGE_OVERRUN;
    else
    {
        for (Index = 0; Index < HalpAcpiMcfgAllocationCount; ++Index)
        {
            Range = &HalpAcpiMcfgAllocations[Index];
            if (Segment != Range->PciSegment ||
                BusNumber < Range->StartBusNumber || BusNumber > Range->EndBusNumber)
                continue;

            if (!HalpPciAccessEcam(Write, Range->BaseAddress, BusNumber - Range->StartBusNumber, Slot, Buffer, Offset, Length))
                return FALSE;

            if (!Write && Range->PciSegment == 0 && BusNumber == Range->StartBusNumber &&
                Slot.u.AsULONG == 0 && !Offset && Length >= sizeof(USHORT))
            {
                USHORT Vendor;

                RtlCopyMemory(&Vendor, Buffer, sizeof(Vendor));
                if (!Vendor || Vendor == 0xffff)
                    return FALSE;
            }
            InterlockedOr(&HalpAcpiEcamCoverageFlags, HALP_ACPI_ECAM_COVERAGE_USED);
            return TRUE;
        }
        Event = HALP_ACPI_ECAM_COVERAGE_NO_ALLOCATION;
    }

    InterlockedOr(&HalpAcpiEcamCoverageFlags, Event);
    return Event == HALP_ACPI_ECAM_COVERAGE_ZERO_LENGTH;
}
