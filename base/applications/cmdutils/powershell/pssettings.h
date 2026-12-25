/*
 * PROJECT:     LiberNT Windows PowerShell launcher
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Machine execution policy in a PowerShell 7 settings file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define PS_SETTINGS_OVERHEAD 128

BOOLEAN
PsIsExecutionPolicy(
    _In_ PCWSTR Value);

BOOLEAN
PsReadSettingsPolicy(
    _In_reads_(Length) const CHAR *Settings,
    _In_ SIZE_T Length,
    _Out_writes_z_(PolicyLength) PWSTR Policy,
    _In_ SIZE_T PolicyLength);

BOOLEAN
PsWriteSettingsPolicy(
    _In_reads_(Length) const CHAR *Settings,
    _In_ SIZE_T Length,
    _In_ PCWSTR Policy,
    _Out_writes_to_(OutputLength, *Written) PSTR Output,
    _In_ SIZE_T OutputLength,
    _Out_ PSIZE_T Written);
