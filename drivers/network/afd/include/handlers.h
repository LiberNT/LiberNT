/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The handlers of requests. Each one takes the lock of its socket itself and completes the request or keeps it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef NTSTATUS AFD_HANDLER(PIRP Irp, PIO_STACK_LOCATION IrpSp);

/* endpoint.c */
AFD_HANDLER AfdCreateSocket;
AFD_HANDLER AfdCleanupSocket;
AFD_HANDLER AfdCloseSocket;
AFD_HANDLER AfdGetTdiHandles;
AFD_HANDLER AfdSetLoopbackFastPath;

/* bind.c, context.c, info.c */
AFD_HANDLER AfdBindSocket;
AFD_HANDLER AfdGetContext;
AFD_HANDLER AfdGetContextSize;
AFD_HANDLER AfdSetContext;
AFD_HANDLER AfdGetInfo;
AFD_HANDLER AfdSetInfo;
AFD_HANDLER AfdGetSocketAddress;
AFD_HANDLER AfdGetPeerAddress;
AFD_HANDLER AfdSetQosDscp;

/* connect.c, connectdata.c, disconnect.c */
AFD_HANDLER AfdConnect;
AFD_HANDLER AfdConnectBytes;
AFD_HANDLER AfdDisconnect;

/* listen.c, accept.c, superaccept.c */
AFD_HANDLER AfdListen;
AFD_HANDLER AfdWaitForPeer;
AFD_HANDLER AfdAccept;
AFD_HANDLER AfdDeferAccept;
AFD_HANDLER AfdSuperAccept;

/* rcvrequest.c, rcvdgram.c, sendstream.c, senddgram.c, transmit.c */
AFD_HANDLER AfdReceive;
AFD_HANDLER AfdReceiveFrom;
AFD_HANDLER AfdSend;
AFD_HANDLER AfdSendToAddress;
AFD_HANDLER AfdTransmitFile;
AFD_HANDLER AfdTransmitPackets;

/* poll.c, events.c, addresslist.c */
AFD_HANDLER AfdSelect;
AFD_HANDLER AfdEventSelect;
AFD_HANDLER AfdEnumEvents;
AFD_HANDLER AfdWaitForAddressListChange;

/* rcvrequest.c, sendstream.c: without a request packet, TRUE if it could be done at once */
BOOLEAN AfdReceiveAtOnce(PFILE_OBJECT FileObject, PVOID InputBuffer, ULONG InputBufferLength, PIO_STATUS_BLOCK IoStatus);
BOOLEAN AfdSendAtOnce(PFILE_OBJECT FileObject, PVOID InputBuffer, ULONG InputBufferLength, PIO_STATUS_BLOCK IoStatus);
