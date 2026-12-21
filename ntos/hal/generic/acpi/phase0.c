/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Initial discovery of ACPI platform data and PCI configuration windows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hal.h>
#include <acpifault.h>
#include <debug.h>
#include "phase0.h"

C_ASSERT(sizeof(HALP_ACPI_MCFG) == 44);
C_ASSERT(sizeof(HALP_ACPI_MCFG_ALLOCATION) == 16);

CODE_SEG("INIT")
static
VOID
HalpInstallMcfg(
    _In_opt_ const VOID *Buffer)
{
    const HALP_ACPI_MCFG *Table = Buffer;
    HALP_ACPI_MCFG_ALLOCATION Range;
    ULONG Index, Bytes, Count;

    ASSERT(HalpAcpiMcfgAllocationCount == 0);
    if (!Table)
        return;

    if (Table->Header.Length < sizeof(*Table))
    {
        HalpAcpiRecordFault(MCFG_SIGNATURE, HalpAcpiFaultBadLength, 0, 0, Table->Header.Length, sizeof(*Table));
        return;
    }
    Bytes = Table->Header.Length - sizeof(*Table);
    Count = Bytes / sizeof(Range);
    if (!Count || Bytes % sizeof(Range))
        HalpAcpiRecordFault(MCFG_SIGNATURE, HalpAcpiFaultEntryLength, 0, sizeof(*Table), Bytes, sizeof(Range));

    for (Index = 0; Index < Count; ++Index)
    {
        ULONG Offset = sizeof(*Table) + Index * sizeof(Range);

        ASSERT(Offset <= Table->Header.Length - sizeof(Range));
        RtlCopyMemory(&Range, (const UCHAR *)Buffer + Offset, sizeof(Range));
        if (Range.StartBusNumber > Range.EndBusNumber || (Range.BaseAddress & 0xfffff) ||
            Range.BaseAddress > MAXULONGLONG - ((ULONGLONG)Range.EndBusNumber << 20))
        {
            HalpAcpiRecordFault(MCFG_SIGNATURE, HalpAcpiFaultUnusableEntry, 0, Offset, Range.StartBusNumber, Range.EndBusNumber);
            continue;
        }
        if (HalpAcpiMcfgAllocationCount == RTL_NUMBER_OF(HalpAcpiMcfgAllocationStorage))
        {
            DPRINT1("HAL: MCFG capacity reached at allocation %lu of %lu\n", Index, Count);
            break;
        }
        Range.BaseAddress += (ULONGLONG)Range.StartBusNumber << 20;
        HalpAcpiMcfgAllocationStorage[HalpAcpiMcfgAllocationCount++] = Range;
    }
    if (HalpAcpiMcfgAllocationCount)
        HalpAcpiMcfgAllocations = HalpAcpiMcfgAllocationStorage;
}

CODE_SEG("INIT")
NTSTATUS
NTAPI
HalpSetupAcpiPhase0(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    NTSTATUS Status;
    PFADT Fixed;
    ULONG Length;

    ASSERT(LoaderBlock != NULL);
    if (HalpProcessedACPIPhase0)
        return STATUS_SUCCESS;

    Status = HalpAcpiTableCacheInit(LoaderBlock);
    if (!NT_SUCCESS(Status))
        return Status;

    Fixed = HalAcpiGetTable(LoaderBlock, FADT_SIGNATURE);
    if (!Fixed)
        return STATUS_NOT_FOUND;

    Length = min(Fixed->Header.Length, sizeof(HalpFixedAcpiDescTable));
    RtlZeroMemory(&HalpFixedAcpiDescTable, sizeof(HalpFixedAcpiDescTable));
    RtlCopyMemory(&HalpFixedAcpiDescTable, Fixed, Length);
    HalpDebugPortTable = HalAcpiGetTable(LoaderBlock, DBGP_SIGNATURE);
    HalpAcpiSrat = HalAcpiGetTable(LoaderBlock, SRAT_SIGNATURE);
    HalpPhysicalMemoryMayAppearAbove4GB = HalpMaxHotPlugMemoryAddress.HighPart != 0;
    HalpInitBootTable(LoaderBlock);
    HalpInstallMcfg(HalAcpiGetTable(LoaderBlock, MCFG_SIGNATURE));
    HalpArchInitializeAcpi(LoaderBlock, &HalpFixedAcpiDescTable);
    HalpAcpiLogTables(Fixed);
    HalpProcessedACPIPhase0 = TRUE;
    return STATUS_SUCCESS;
}
