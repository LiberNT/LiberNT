/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Count matching bytes and expose the WDK byte operations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#undef RtlFillMemory
#undef RtlMoveMemory
#undef RtlZeroMemory

SIZE_T
NTAPI
RtlCompareMemory(const VOID *First, const VOID *Second, SIZE_T Length)
{
    const UCHAR *Left = First, *Right = Second;
    SIZE_T Matched = 0;

    /* Stop at the first differing byte. A mismatching prefix need not be
     * followed by an accessible machine word. */
    while (Matched < Length && Left[Matched] == Right[Matched])
        ++Matched;
    return Matched;
}

VOID
NTAPI
RtlFillMemory(PVOID Destination, SIZE_T Length, UCHAR Value)
{
    if (Length)
        memset(Destination, Value, Length);
}

VOID
NTAPI
RtlMoveMemory(PVOID Destination, const VOID *Source, SIZE_T Length)
{
    if (Length)
        memmove(Destination, Source, Length);
}

VOID
NTAPI
RtlZeroMemory(PVOID Destination, SIZE_T Length)
{
    if (Length)
        memset(Destination, 0, Length);
}
