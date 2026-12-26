/*
 * PROJECT:     LiberNT PCI bus driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Forward driver initialization to NTOS
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <wdm.h>

NTSYSAPI DRIVER_INITIALIZE LntPciDriverEntry;
DRIVER_INITIALIZE DriverEntry;

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    return LntPciDriverEntry(DriverObject, RegistryPath);
}
