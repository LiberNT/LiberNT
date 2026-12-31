/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Parts of accepting a connection that its files share. The listener is locked wherever it is passed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* listen.c: the connections that no socket has taken yet, the oldest first */
static inline PAFD_PEER
AfdFirstConnection(PAFD_FCB FCB)
{
    if (IsListEmpty(&FCB->PendingConnections))
        return NULL;
    return CONTAINING_RECORD(FCB->PendingConnections.Flink, AFD_PEER, ListEntry);
}

PAFD_PEER AfdFindConnection(PAFD_FCB FCB, ULONG Number);
VOID AfdFreePeer(PAFD_PEER Connection, BOOLEAN CloseConnection);
VOID AfdDropConnection(PAFD_PEER Connection);
VOID AfdReportConnections(PAFD_FCB FCB);

/* accept.c: locks a socket that nothing was done with yet, or returns FALSE */
BOOLEAN AfdLockNewSocket(PAFD_FCB New);
NTSTATUS AfdTakeConnection(PAFD_FCB New, PAFD_PEER Connection);
VOID AfdServeWaitingAccepts(PAFD_FCB FCB);

/* superaccept.c: the request is in no list and has no cancel routine, there is a connection */
BOOLEAN AfdIsSuperAccept(PIRP Irp);
VOID AfdServeSuperAccept(PAFD_FCB FCB, PIRP Irp);
VOID AfdSuperAcceptRelease(PIRP Irp);
VOID AfdCompleteAcceptData(PIRP Irp, NTSTATUS Status, ULONG_PTR Information);
VOID AfdCancelSuperAcceptFor(PFILE_OBJECT AcceptFile);
ULONG AfdGiveFirstData(PIRP Irp, const VOID *Data, ULONG Length);
