/*
 * PROJECT:     LiberNT NTFS driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Checks of the path names files are opened by
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

BOOLEAN
NtfsFindInvalidComponent(
    _In_ PUNICODE_STRING Name,
    _Out_ PUSHORT ParentLength);

NTSTATUS
NtfsValidateCreateName(
    _In_ PUNICODE_STRING Name,
    _In_ BOOLEAN DeferCharacters);

NTSTATUS
NtfsTranslateNotFoundStatus(
    _In_ PNtfsMasterFileTable Mft,
    _In_ PUNICODE_STRING Name);
