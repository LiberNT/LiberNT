/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     State of a stream that several files ask for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static inline BOOLEAN
AfdStreamConnected(PAFD_FCB FCB)
{
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(FCB != NULL);
    ASSERT(FCB->Mutex.OwnerThread == KeGetCurrentThread());

    return !(FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS) && FCB->SharedData.State == SOCKET_STATE_CONNECTED;
}

/* The peer or this side has broken the connection */
static inline BOOLEAN
AfdStreamBroken(PAFD_FCB FCB)
{
    return (FCB->PollState & AFD_EVENT_ABORT) != 0;
}

static inline BOOLEAN
AfdHasAborted(PAFD_FCB FCB)
{
    return (FCB->DisconnectFlags & TDI_DISCONNECT_ABORT) != 0;
}
