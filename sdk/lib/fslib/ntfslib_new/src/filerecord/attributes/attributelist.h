/*
 * PROJECT:     LiberNT NTFS library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The attribute list of a file with several records
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

NTSTATUS
CompareAttributeListKeys(
    _In_ PVolume DiskVolume,
    _In_ ULONG LeftType,
    _In_reads_(LeftNameLength)
        PWSTR LeftName,
    _In_ ULONG LeftNameLength,
    _In_ ULONGLONG LeftFirstVcn,
    _In_ ULONG RightType,
    _In_reads_(RightNameLength)
        PWSTR RightName,
    _In_ ULONG RightNameLength,
    _In_ ULONGLONG RightFirstVcn,
    _Out_ LONG* Result);
