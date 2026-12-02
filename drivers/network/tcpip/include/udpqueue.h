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
