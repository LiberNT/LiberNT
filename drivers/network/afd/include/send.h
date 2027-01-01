/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Parts of the send path that its files share. The socket is locked wherever it is passed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "window.h"

/* The buffers stay locked and mapped until the send ends, so it does not matter what the program does to its memory meanwhile.
   All lengths together fit into a ULONG */
typedef struct _AFD_OUTGOING
{
    PMDL Data;      /* The buffers that are not empty */
    PVOID Gathered; /* A copy of them in one piece */
    ULONG Length;   /* Of them all */
    ULONG Taken;    /* What the window has got of them */
    ULONG End;      /* Where this part ends in the window, 0 once the transport has sent it */
    ULONG AfdFlags, TdiFlags;
} AFD_OUTGOING, *PAFD_OUTGOING;

/* What a program wants to have sent, copied from its request. The addresses are its own */
typedef struct _AFD_SEND_PARAMETERS
{
    PAFD_WSABUF Buffers;
    ULONG BufferCount;
    ULONG AfdFlags, TdiFlags;
    PTRANSPORT_ADDRESS Receiver;
    PVOID Control;
    LONG ControlLength;
} AFD_SEND_PARAMETERS, *PAFD_SEND_PARAMETERS;

/* sendrequest.c: from a send that was captured until it is finished, its packet leads to it */
NTSTATUS AfdReadSendParameters(PIRP Irp, PIO_STACK_LOCATION IrpSp, PAFD_SEND_PARAMETERS Parameters);
NTSTATUS AfdCaptureSend(PIRP Irp, const AFD_SEND_PARAMETERS *Parameters, PAFD_OUTGOING *Send);
NTSTATUS AfdCaptureBuffer(PIRP Irp, PVOID Data, ULONG Length, PAFD_OUTGOING *Send);
PAFD_OUTGOING AfdSendOf(PIRP Irp);
VOID AfdCopySend(const AFD_OUTGOING *Send, ULONG Skip, PVOID Target, ULONG Length);
BOOLEAN AfdGatherSend(PAFD_OUTGOING Send);
VOID AfdReleaseSend(PIRP Irp);
VOID AfdFinishSend(PIRP Irp, NTSTATUS Status, ULONG_PTR Information);

/* sendstream.c: the packet was taken out of the list of those that wait */
VOID AfdCancelSend(PAFD_FCB FCB, PIRP Irp);
VOID AfdSendWithConnect(PAFD_FCB FCB, PIRP Irp);

/* senddgram.c: unlocks the socket */
NTSTATUS AfdSendToPeer(PAFD_FCB FCB, PIRP Irp, PIO_STACK_LOCATION IrpSp);

/* sendcontrol.c: copies of what a program passes with a datagram, NULL if there is nothing. What was allocated is freed with its tag */
NTSTATUS AfdCaptureReceiver(PTRANSPORT_ADDRESS UserAddress, KPROCESSOR_MODE Mode, PTRANSPORT_ADDRESS *Address);
NTSTATUS AfdCaptureSendControl(PIRP Irp, const AFD_SEND_PARAMETERS *Parameters, PTRANSPORT_ADDRESS Peer, PVOID *Control, PULONG ControlLength,
                               PNTSTATUS FormatStatus);
