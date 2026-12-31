/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Fill buffers with repeated 32-bit and 64-bit patterns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include "pattern.h"

VOID
NTAPI
RtlFillMemoryUlong(PVOID Destination, SIZE_T Length, ULONG Pattern)
{
    PUCHAR Cursor = Destination;

    while (Length >= sizeof(Pattern))
    {
        RtlpCopyScalar(Cursor, &Pattern, sizeof(Pattern));
        Length -= sizeof(Pattern);
        Cursor += sizeof(Pattern);
    }
}

VOID
NTAPI
RtlFillMemoryUlonglong(PVOID Destination, SIZE_T Length, ULONGLONG Pattern)
{
    PUCHAR Cursor = Destination;

    while (Length >= sizeof(Pattern))
    {
        RtlpCopyScalar(Cursor, &Pattern, sizeof(Pattern));
        Length -= sizeof(Pattern);
        Cursor += sizeof(Pattern);
    }
}
