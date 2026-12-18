/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ARMv7 UEFI runtime service calls, returning FALSE when the firmware aborts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <arc/arc.h>
#include <halefi.h>

BOOLEAN
NTAPI
KiArmCallFirmware(
    _In_ PVOID Function,
    _In_reads_(HALP_EFI_ARGUMENTS) const ULONG_PTR *Arguments,
    _Out_ PULONG_PTR Result);

BOOLEAN
NTAPI
HalpArchCallEfiRuntime(
    _In_ PVOID Service,
    _In_reads_(HALP_EFI_ARGUMENTS) const ULONG_PTR *Arguments,
    _Out_ PULONG_PTR Status)
{
    return KiArmCallFirmware(Service, Arguments, Status);
}
