/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Boot diagnostics for a PCI function
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _HALP_PCI_NAMES
{
    CHAR Class[64];
    CHAR Vendor[64];
    CHAR Product[128];
    CHAR Subsystem[128];
} HALP_PCI_NAMES;

CODE_SEG("INIT")
VOID
HalpPciLookupNames(
    _In_ const PCI_COMMON_CONFIG *Config,
    _Out_ HALP_PCI_NAMES *Names);
