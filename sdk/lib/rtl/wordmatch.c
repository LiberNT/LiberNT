/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compare complete words at arbitrary byte offsets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include "pattern.h"

SIZE_T
NTAPI
RtlCompareMemoryUlong(PVOID Source, SIZE_T Length, ULONG Pattern)
{
    return RtlpMatchingBytes(Source, Length, Pattern);
}
