/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ARM64 UEFI runtime service calls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <arc/arc.h>
#include <halefi.h>

BOOLEAN
NTAPI
HalpArchCallEfiRuntime(
    _In_ PVOID Service,
    _In_reads_(HALP_EFI_ARGUMENTS) const ULONG_PTR *Arguments,
    _Out_ PULONG_PTR Status)
{
    *Status = ((PHALP_EFI_RUNTIME_SERVICE)Service)(Arguments[0], Arguments[1], Arguments[2], Arguments[3], Arguments[4]);
    return TRUE;
}
