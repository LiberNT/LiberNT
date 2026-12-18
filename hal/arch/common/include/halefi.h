/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     UEFI runtime services shared by every HAL
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define HALP_EFI_ARGUMENTS 5

#define HALP_EFI_RESET_COLD     0
#define HALP_EFI_RESET_SHUTDOWN 2

typedef ULONG_PTR (*PHALP_EFI_RUNTIME_SERVICE)(ULONG_PTR Argument0,
                                               ULONG_PTR Argument1,
                                               ULONG_PTR Argument2,
                                               ULONG_PTR Argument3,
                                               ULONG_PTR Argument4);

BOOLEAN
NTAPI
HalpArchCallEfiRuntime(
    _In_ PVOID Service,
    _In_reads_(HALP_EFI_ARGUMENTS) const ULONG_PTR *Arguments,
    _Out_ PULONG_PTR Status);

VOID
NTAPI
HalpInitializeEfiRuntime(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock);

BOOLEAN
NTAPI
HalpEfiHasFirmwareResources(VOID);

NTSTATUS
NTAPI
HalpEfiQueryTime(
    _Out_ PTIME_FIELDS TimeFields);

NTSTATUS
NTAPI
HalpEfiSetTime(
    _In_ PTIME_FIELDS TimeFields);

VOID
NTAPI
HalpEfiResetSystem(
    _In_ ULONG ResetType);
