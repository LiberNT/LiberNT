/*
 * PROJECT:     LiberNT TCP/IP
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Charge queued UDP datagrams to the receive window of their address object
 * COPYRIGHT:   Copyright 2026 xor2003 <xor2003@users.noreply.github.com>
 */

#pragma once

/* Called with the queue lock held. An empty queue can accept one datagram
 * even if the application requested a smaller receive window. */
static inline BOOLEAN
UDPChargeReceiveQueue(ULONG *Used, ULONG Limit, ULONG Charge)
{
    if (*Used && (*Used >= Limit || Charge > Limit - *Used))
        return FALSE;
    *Used += Charge;
    return TRUE;
}
