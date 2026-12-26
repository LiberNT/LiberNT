/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Architecture initialization after ACPI table discovery
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

CODE_SEG("INIT")
VOID
HalpArchInitializeAcpi(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PFADT Fixed);
