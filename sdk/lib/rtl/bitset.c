/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RTL bitmap and scalar bit operations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef MKHIVE_HOST
#include <rtl.h>
#include <debug.h>
#endif

CCHAR
NTAPI
RtlFindLeastSignificantBit(ULONGLONG Value)
{
    ULONG Index;
    if (BitScanForward(&Index, (ULONG)Value))
        return (CCHAR)Index;
    if (BitScanForward(&Index, (ULONG)(Value >> 32)))
        return (CCHAR)(Index + 32);
    return -1;
}

CCHAR
NTAPI
RtlFindMostSignificantBit(ULONGLONG Value)
{
    ULONG Index;
    if (BitScanReverse(&Index, (ULONG)(Value >> 32)))
        return (CCHAR)(Index + 32);
    if (BitScanReverse(&Index, (ULONG)Value))
        return (CCHAR)Index;
    return -1;
}

typedef ULONG BIT_WORD;
typedef RTL_BITMAP BIT_MAP;
typedef RTL_BITMAP_RUN BIT_RUN;
#define BIT_API(Name) Name
#include "bitset_impl.h"

ULONG
NTAPI
RtlNumberOfSetBitsUlongPtr(ULONG_PTR Value)
{
    ULONGLONG Bits = Value;
    return RtlpCountWord((ULONG)Bits) + RtlpCountWord((ULONG)(Bits >> 32));
}
