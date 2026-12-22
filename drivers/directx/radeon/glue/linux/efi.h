#pragma once
static inline bool efi_enabled(int feature) { (void)feature; return false; }
#define EFI_BOOT 0
