/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stream state checks for connect and shutdown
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

static inline BOOLEAN
AfdCompleteDisconnectLocally(PAFD_FCB FCB, PAFD_DISCONNECT_INFO Request, ULONG Length, PNTSTATUS Status)
{
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(FCB != NULL);
    ASSERT(FCB->Mutex.OwnerThread == KeGetCurrentThread());
    ASSERT(Request != NULL);
    ASSERT(Status != NULL);

    if (Length < sizeof(*Request))
    {
        *Status = STATUS_INVALID_PARAMETER;
        return TRUE;
    }
    if (FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS)
        return FALSE;
    if (!AfdStreamConnected(FCB))
    {
        *Status = STATUS_INVALID_CONNECTION;
        return TRUE;
    }

    /* After a drained reset there is no FIN to send. Keep the reset visible to writers. */
    if (FCB->TdiReceiveClosed && FCB->LastReceiveStatus == STATUS_CONNECTION_RESET &&
        FCB->Recv.Content == FCB->Recv.BytesUsed && !(Request->DisconnectType & AFD_DISCONNECT_ABORT))
    {
        ASSERT(!FCB->ReceiveIrp.InFlightRequest);
        if (Request->DisconnectType & AFD_DISCONNECT_RECV)
            FCB->ReceiveShutdown = TRUE;
        *Status = STATUS_SUCCESS;
        return TRUE;
    }
    return FALSE;
}
