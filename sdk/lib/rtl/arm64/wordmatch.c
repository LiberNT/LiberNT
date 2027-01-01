/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ARM64 word comparison with the Windows 11 alignment contract
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include "../pattern.h"

SIZE_T
NTAPI
RtlCompareMemoryUlong(PVOID Source, SIZE_T Length, ULONG Pattern)
{
    if (((ULONG_PTR)Source | Length) & (sizeof(ULONG) - 1))
        return 0;
    return RtlpMatchingBytes(Source, Length, Pattern);
}
