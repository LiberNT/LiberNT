/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Transport query lifetime contracts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

BOOLEAN InetLinkKind(ULONG Kind);
BOOLEAN InetTransportKind(ULONG Kind);
TDIEntityInfo *InetFindEntityLocked(TDIEntityID Id);
PIP_INTERFACE InetReferenceLink(TDIEntityID Id);

static inline BOOLEAN
InetTryReferenceFile(PADDRESS_FILE File)
{
    LONG Value = ReadAcquire(&File->RefCount);

    while (Value > 0 && Value < MAXLONG)
    {
        LONG Previous = InterlockedCompareExchange(&File->RefCount, Value + 1, Value);

        if (Previous == Value)
        {
            ASSERT(Previous > 0);
            return TRUE;
        }
        Value = Previous;
    }
    return FALSE;
}
