/*
 * PROJECT:     LiberNT Special Administration Console Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Registry values
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

NTSTATUS
SacQueryRegistryValue(
    _In_ PCWSTR KeyName,
    _In_ PCWSTR ValueName,
    _Out_ PKEY_VALUE_PARTIAL_INFORMATION *Information);
