/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Validation of package identity strings
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

BOOL IsValidPackageFamilyName(_In_reads_(Length) PCWSTR Family, _In_ SIZE_T Length);
BOOL IsValidPackageFullName(_In_ PCWSTR FullName);
BOOL IsValidPackageRelativeApplicationId(_In_ PCWSTR ApplicationId);
