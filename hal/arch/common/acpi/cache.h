/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Standalone HAL firmware mapping and cache interfaces
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <acpival.h>

extern FAST_MUTEX HalpAcpiTableCacheLock;

ULONG
HalpAcpiFirmwareRangeLength(
    _In_opt_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PHYSICAL_ADDRESS PhysicalAddress);

HALP_ACPI_VERDICT
HalpAcpiValidateTable(
    _In_ PDESCRIPTION_HEADER Header,
    _In_ ULONG Available);
