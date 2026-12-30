/*
 * PROJECT:     LiberNT PCI host tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host declarations for the PCI restart test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef HOSTSHIM_ACPIIOCT_H
#define HOSTSHIM_ACPIIOCT_H
typedef struct _ACPI_INTERFACE_STANDARD2 {
    USHORT Size;
    USHORT Version;
    PVOID Context;
    PVOID InterfaceReference;
    PVOID InterfaceDereference;
} ACPI_INTERFACE_STANDARD2, *PACPI_INTERFACE_STANDARD2;
#endif
