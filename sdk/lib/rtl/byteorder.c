/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Runtime byte-order conversion for 16, 32 and 64-bit values
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#undef RtlUshortByteSwap
#undef RtlUlongByteSwap
#undef RtlUlonglongByteSwap

USHORT
FASTCALL
RtlUshortByteSwap(USHORT Value)
{
    return (USHORT)((Value >> 8) | (Value << 8));
}

ULONG
FASTCALL
RtlUlongByteSwap(ULONG Value)
{
    return (Value >> 24) | ((Value >> 8) & 0x0000ff00UL) |
           ((Value << 8) & 0x00ff0000UL) | (Value << 24);
}

ULONGLONG
FASTCALL
RtlUlonglongByteSwap(ULONGLONG Value)
{
    ULONG Low = RtlUlongByteSwap((ULONG)Value);
    ULONG High = RtlUlongByteSwap((ULONG)(Value >> 32));

    return ((ULONGLONG)Low << 32) | High;
}
