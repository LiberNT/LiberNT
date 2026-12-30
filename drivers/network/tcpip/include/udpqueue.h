/*
 * PROJECT:     LiberNT TCP/IP
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Charge queued UDP datagrams to the receive window of their address object
 * COPYRIGHT:   Copyright 2026 xor2003 <xor2003@users.noreply.github.com>
 */

#pragma once

/* Called with the queue lock held. Keeps a datagram while the queue holds less
 * than the window, the socket's own rule, and always one in an empty queue. */
static inline BOOLEAN
UDPChargeReceiveQueue(ULONG *Used, ULONG Limit, ULONG Charge)
{
    if (*Used && (*Used >= Limit || Charge > (ULONG)-1 - *Used))
        return FALSE;
    *Used += Charge;
    return TRUE;
}

/* The payload, as the socket counts it; an empty datagram costs a byte */
static inline ULONG
UDPReceiveCharge(ULONG DataSize)
{
    return DataSize ? DataSize : 1;
}
