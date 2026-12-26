/*
 * PROJECT:     LiberNT PCI host tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host declarations for the PCI restart test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef HOSTSHIM_LNT_DRV_ACPIPCI_H
#define HOSTSHIM_LNT_DRV_ACPIPCI_H
typedef enum {
    LastDStateTransitionD3hot = 0,
    LastDStateTransitionD3cold = 1
} D3COLD_LAST_TRANSITION_STATUS;
typedef struct _ACPI_PCI_WAKE_INPUT_BUFFER { ULONG Reserved; } ACPI_PCI_WAKE_INPUT_BUFFER, *PACPI_PCI_WAKE_INPUT_BUFFER;
typedef struct _ACPI_PCI_D3COLD_INFORMATION { ULONG Reserved; } ACPI_PCI_D3COLD_INFORMATION, *PACPI_PCI_D3COLD_INFORMATION;
typedef struct _ACPI_PCI_WAKE_INFORMATION { ULONG Reserved; } ACPI_PCI_WAKE_INFORMATION, *PACPI_PCI_WAKE_INFORMATION;
#endif
