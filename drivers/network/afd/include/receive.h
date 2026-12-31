/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Parts of the receive path that its files share. The socket is locked wherever it is passed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "window.h"

/* rcvqueue.c: receives that wait, and their buffers */
BOOLEAN AfdMayWait(PAFD_FCB FCB, PAFD_RECV_INFO Request);
VOID AfdQueueReceive(PAFD_FCB FCB, PIRP Irp, UINT Function);
PIRP AfdTakeWaiting(PAFD_FCB FCB, UINT Function);
VOID AfdReturnWaiting(PAFD_FCB FCB, PIRP Irp, UINT Function);
VOID AfdFinishReceive(PAFD_FCB FCB, PIRP Irp, NTSTATUS Status, ULONG_PTR Information);
VOID AfdFailReceive(PAFD_FCB FCB, PIRP Irp, NTSTATUS Status);
VOID AfdFailWaiting(PAFD_FCB FCB, UINT Function, NTSTATUS Status);
BOOLEAN AfdMapBuffers(PAFD_MAPBUF Map, UINT Count);
UINT AfdCopyToBuffers(PAFD_WSABUF Buffers, PAFD_MAPBUF Map, UINT Count, ULONG_PTR Skip, const VOID *Data, UINT Length);

/* rcvstream.c: the stream between the transport and the window */
BOOLEAN AfdStreamEnded(PAFD_FCB FCB);
VOID AfdAdvanceStream(PAFD_FCB FCB);
VOID AfdRetryStream(PAFD_FCB FCB);
VOID AfdLookForReset(PAFD_FCB FCB);

/* rcvrequest.c: TRUE if the request is to be completed with the status and its count of bytes */
BOOLEAN AfdGiveStreamData(PAFD_FCB FCB, PIRP Irp, PNTSTATUS Status);

/* rcvurgent.c */
VOID AfdAddUrgentData(PAFD_FCB FCB, const VOID *Data, ULONG_PTR Length);
BOOLEAN AfdGiveUrgentData(PAFD_FCB FCB, PIRP Irp, PNTSTATUS Status);

/* rcvdgram.c */
NTSTATUS AfdReceiveConnectedDatagram(PAFD_FCB FCB, PIRP Irp, PIO_STACK_LOCATION IrpSp);
