/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Parts of the receive path that its files share. The socket is locked wherever it is passed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "window.h"

/* A receive with all places that it fills. They stay locked and mapped until it ends, so it does not matter what the program does to its
   memory meanwhile. Each place that is not wanted is NULL */
typedef struct _AFD_INCOMING
{
    PMDL Data;     /* The buffers that are not empty */
    ULONG Room;    /* Of them all */
    ULONG AfdFlags, TdiFlags;
    PMDL Address, AddressLength;
    PMDL Control, ControlLength, MessageFlags;
} AFD_INCOMING, *PAFD_INCOMING;

/* rcvbuffers.c: from a receive that was captured until it is finished, its packet leads to it */
NTSTATUS AfdCaptureReceive(PIRP Irp, PIO_STACK_LOCATION IrpSp, PAFD_INCOMING *Receive);
PAFD_INCOMING AfdReceiveOf(PIRP Irp);
ULONG AfdFillReceive(const AFD_INCOMING *Receive, ULONG Skip, const VOID *Data, ULONG Length);
VOID AfdReleaseReceive(PIRP Irp);
VOID AfdFinishReceive(PIRP Irp, NTSTATUS Status, ULONG_PTR Information);

/* rcvqueue.c: receives that wait */
BOOLEAN AfdMayWait(PAFD_FCB FCB, const AFD_INCOMING *Receive);
VOID AfdQueueReceive(PAFD_FCB FCB, PIRP Irp, AFD_LIST Kind);
PIRP AfdTakeWaiting(PAFD_FCB FCB, AFD_LIST Kind);
VOID AfdReturnWaiting(PAFD_FCB FCB, PIRP Irp, AFD_LIST Kind);
VOID AfdFailWaiting(PAFD_FCB FCB, AFD_LIST Kind, NTSTATUS Status);

/* rcvstream.c: the stream between the transport and the window */
BOOLEAN AfdStreamEnded(PAFD_FCB FCB);
VOID AfdAdvanceStream(PAFD_FCB FCB);
VOID AfdRetryStream(PAFD_FCB FCB);
VOID AfdLookForReset(PAFD_FCB FCB);

/* rcvrequest.c: gives TRUE if the request is to be completed with the status and its count of bytes */
BOOLEAN AfdGiveStreamData(PAFD_FCB FCB, PIRP Irp, PNTSTATUS Status);
NTSTATUS AfdCheckUrgent(PAFD_FCB FCB, const AFD_INCOMING *Receive);

/* rcvurgent.c */
VOID AfdAddUrgentData(PAFD_FCB FCB, const VOID *Data, ULONG_PTR Length);
BOOLEAN AfdGiveUrgentData(PAFD_FCB FCB, PIRP Irp, PNTSTATUS Status);

/* info.c: the size of the window */
BOOLEAN AfdTryApplyPendingReceiveWindow(PAFD_FCB FCB);
NTSTATUS AfdApplyDatagramReceiveWindow(PAFD_FCB FCB);

/* rcvdgram.c */
NTSTATUS AfdRearmDatagram(PAFD_FCB FCB);
NTSTATUS AfdReceiveConnectedDatagram(PAFD_FCB FCB, PIRP Irp, PIO_STACK_LOCATION IrpSp);
