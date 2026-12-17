/*
 * PROJECT:     LiberNT Setup Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     UEFI boot files of the system partition
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define EFI_BOOT_MANAGER_FILE   L"\\EFI\\LiberNT\\Boot\\bootmgfw.efi"
#define EFI_BOOT_SOURCE_MANAGER L"Windows\\Boot\\EFI\\bootmgfw.efi"
#define EFI_BOOT_SOURCE_DRIVERS L"Windows\\Boot\\EFI\\drivers"

VOID
GetEfiBootManagerSource(
    _In_ PCUNICODE_STRING SourceRootPath,
    _Out_writes_(Chars) PWSTR Path,
    _In_ SIZE_T Chars);
