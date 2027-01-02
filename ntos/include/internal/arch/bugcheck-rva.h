/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Validate existing RVA-based crash function records
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once

FORCEINLINE BOOLEAN KiBugCheckGetFunctionRange(PVOID Image, ULONG Size,
    PRUNTIME_FUNCTION Function, PULONG_PTR Begin, PULONG_PTR End)
{
    ULONG_PTR Base = (ULONG_PTR)Image;
    if (Base > MAXULONG_PTR - Size || Function->BeginAddress >= Function->EndAddress ||
        Function->EndAddress > Size || !Function->UnwindData || (Function->UnwindData & 3) ||
        Function->UnwindData >= Size || !MmIsAddressValid((PUCHAR)Image + Function->UnwindData))
        return FALSE;
    *Begin = Base + Function->BeginAddress;
    *End = Base + Function->EndAddress;
    return TRUE;
}
