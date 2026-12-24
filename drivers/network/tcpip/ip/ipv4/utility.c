/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Packet identifiers and diagnostic output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

UINT
Random(VOID)
{
    static volatile LONG State;
    ULONG Previous, Value, Observed;
    ULONG Tick = (ULONG)KeQueryPerformanceCounter(NULL).QuadPart;

    Previous = ReadAcquire(&State);
    do
    {
        Value = Previous ^ Tick;
        if (!Value)
            Value = 0x9E3779B9;
        Value ^= Value << 13;
        Value ^= Value >> 17;
        Value ^= Value << 5;
        Observed = InterlockedCompareExchange(&State, (LONG)Value, (LONG)Previous);
        if (Observed == Previous)
            break;
        Previous = Observed;
    } while (TRUE);
    return Value;
}

#if DBG
VOID
DisplayIPPacket(PIP_PACKET Packet)
{
    ASSERT(Packet);
    DbgPrint("IPv%u packet %u bytes (%u header)\n", Packet->Type, Packet->TotalSize, Packet->HeaderSize);
}
#endif
