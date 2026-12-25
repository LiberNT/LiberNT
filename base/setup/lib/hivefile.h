/*
 * PROJECT:     LiberNT Setup Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Creation of the hive files of a new installation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* The caller holds the backup and restore privileges */
NTSTATUS
CreateHiveFile(
    _In_ PCUNICODE_STRING NtSystemRoot,
    _In_ PCWSTR HiveName,
    _In_ BOOLEAN Broken);
