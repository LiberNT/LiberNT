/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Locally unique identifier copies and comparison
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

#undef RtlEqualLuid

VOID
NTAPI
RtlCopyLuid(PLUID Destination, PLUID Source)
{
    ASSERT(Destination != NULL);
    ASSERT(Source != NULL);
    *Destination = *Source;
}

VOID
NTAPI
RtlCopyLuidAndAttributesArray(ULONG Count, PLUID_AND_ATTRIBUTES Source, PLUID_AND_ATTRIBUTES Destination)
{
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
        Destination[Index] = Source[Index];
}

BOOLEAN
NTAPI
RtlEqualLuid(PLUID First, PLUID Second)
{
    ASSERT(First != NULL);
    ASSERT(Second != NULL);
    return First->LowPart == Second->LowPart && First->HighPart == Second->HighPart;
}
