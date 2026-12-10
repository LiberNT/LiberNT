/*
 * PROJECT:     ReactOS Setup Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bootloader support functions
 * COPYRIGHT:   Copyright 2017-2024 Hermès Bélusca-Maïto <hermes.belusca-maito@reactos.org>
 */

#pragma once

#define BOOT_OPTION_AFTER_WINDOWS   0x100
#define BOOT_OPTION_KEEP_ORDER      0x200

NTSTATUS
NTAPI
InstallBootManagerAndBootEntries(
    _In_ ARCHITECTURE_TYPE ArchType,
    _In_ PCUNICODE_STRING SystemRootPath,
    _In_ PCUNICODE_STRING SourceRootPath,
    _In_ PCUNICODE_STRING DestinationArcPath,
    _In_ ULONG_PTR Options);

NTSTATUS
NTAPI
InstallEfiLoaderFiles(
    _In_ PCUNICODE_STRING SystemRootPath,
    _In_ PCUNICODE_STRING SourceRootPath,
    _In_ BOOLEAN KeepForeignFiles,
    _Out_opt_ PBOOLEAN ForeignFilesKept);

NTSTATUS
NTAPI
RemoveHostSetupBoot(
    _In_ PCUNICODE_STRING SystemRootPath);


/* EOF */
