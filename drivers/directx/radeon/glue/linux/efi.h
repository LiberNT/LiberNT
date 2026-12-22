/*
 * PROJECT:     LiberNT Radeon WDDM miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Expose the EFI feature query to the Radeon core
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
static inline bool efi_enabled(int feature) { (void)feature; return false; }
#define EFI_BOOT 0
