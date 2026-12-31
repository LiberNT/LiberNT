/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A socket from its creation to its end. The socket is locked wherever it is passed, unless noted otherwise
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static inline VOID
AfdFreeIfSet(PVOID Block, ULONG Tag)
{
    if (Block)
        ExFreePoolWithTag(Block, Tag);
}

/* endpoint.c: these lock the socket themselves */
NTSTATUS AfdCreateSocket(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp);
NTSTATUS AfdCleanupSocket(PIRP Irp, PIO_STACK_LOCATION IrpSp);
NTSTATUS AfdCloseSocket(PIRP Irp, PIO_STACK_LOCATION IrpSp);
NTSTATUS AfdGetTdiHandles(PIRP Irp, PIO_STACK_LOCATION IrpSp);
NTSTATUS AfdSetLoopbackFastPath(PIRP Irp, PIO_STACK_LOCATION IrpSp);
VOID AfdCloseTransportFile(PAFD_TDI_OBJECT File);
VOID AfdCloseConnection(PAFD_TDI_OBJECT Connection);

/* bind.c: only the request locks the socket itself */
NTSTATUS AfdBindSocket(PIRP Irp, PIO_STACK_LOCATION IrpSp);
NTSTATUS AfdBindToAny(PAFD_FCB FCB, USHORT AddressType);

/* context.c: these lock the socket themselves */
NTSTATUS AfdSetContext(PIRP Irp, PIO_STACK_LOCATION IrpSp);
NTSTATUS AfdGetContext(PIRP Irp, PIO_STACK_LOCATION IrpSp);
NTSTATUS AfdGetContextSize(PIRP Irp, PIO_STACK_LOCATION IrpSp);

/* connect.c: only the request locks the socket itself */
NTSTATUS AfdConnect(PIRP Irp, PIO_STACK_LOCATION IrpSp);
NTSTATUS AfdSetPeer(PAFD_FCB FCB, PTRANSPORT_ADDRESS Address);
VOID AfdForgetPeer(PAFD_FCB FCB);
NTSTATUS AfdOpenConnection(PAFD_FCB FCB);
NTSTATUS AfdStartStream(PAFD_FCB FCB);
BOOLEAN AfdStopConnecting(PAFD_FCB FCB);

/* connectdata.c: only the request locks the socket itself */
NTSTATUS AfdConnectBytes(PIRP Irp, PIO_STACK_LOCATION IrpSp);
VOID AfdOfferBytes(PAFD_FCB FCB, BOOLEAN AtEnd);
VOID AfdTakeBytes(PAFD_FCB FCB, BOOLEAN AtEnd);
VOID AfdFreeBytes(PAFD_FCB FCB);

/* disconnect.c */
NTSTATUS AfdDisconnect(PIRP Irp, PIO_STACK_LOCATION IrpSp);
KDEFERRED_ROUTINE AfdDrainTimeout;
VOID AfdAbortConnection(PAFD_FCB FCB, BOOLEAN TellPeer);
VOID AfdResetPeer(PAFD_FCB FCB);
VOID AfdCloseStream(PAFD_FCB FCB);

/* addresslist.c: these lock the socket themselves */
VOID AfdStartAddressList(VOID);
VOID AfdStopAddressList(VOID);
NTSTATUS AfdWaitForAddressListChange(PIRP Irp, PIO_STACK_LOCATION IrpSp);
VOID AfdForgetAddressList(PAFD_FCB FCB);

/* poll.c */
VOID AfdAnswerPolls(PAFD_FCB FCB);

/* requests.c: requests that wait in the lists of a socket */
VOID AfdCancelWaiting(PAFD_FCB FCB, UINT Function);
VOID AfdEndWaiting(PAFD_FCB FCB, UINT Function, NTSTATUS Status);
VOID AfdEndRequest(PAFD_FCB FCB, PIRP Irp, NTSTATUS Status);

/* owedsends.c */
BOOLEAN AfdKeepWaitingSends(PAFD_FCB FCB);
