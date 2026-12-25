/*
 * PROJECT:     LiberNT Windows PowerShell launcher
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Translate Windows PowerShell 5.1 command lines for PowerShell 7
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef enum _PS_TRANSLATE_STATUS
{
    PsTranslateSuccess,
    PsTranslateBufferTooSmall,
    PsTranslateUnsupported,
    PsTranslateBadValue,
    PsTranslateMissingValue,
    PsTranslateNotScript,
    PsTranslateBadPolicy
} PS_TRANSLATE_STATUS;

SIZE_T
PsTranslatedLength(
    _In_ PCWSTR Arguments);

PCWSTR
PsSkipProgramName(
    _In_ PCWSTR CommandLine);

PS_TRANSLATE_STATUS
PsTranslateArguments(
    _In_ PCWSTR Arguments,
    _Out_writes_z_(OutputLength) PWSTR Output,
    _In_ SIZE_T OutputLength,
    _Out_writes_z_(FileLength) PWSTR File,
    _In_ SIZE_T FileLength,
    _Out_ PBOOLEAN HasExecutionPolicy);
