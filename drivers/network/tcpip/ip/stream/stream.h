/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Internal stream request and socket contracts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <lwip/tcpip.h>
#include <lwip/priv/tcp_priv.h>

struct pbuf;

typedef struct _STREAM_REQUEST
{
    LIST_ENTRY Link;
    PIO_WORKITEM Work;
    PCONNECTION_ENDPOINT Owner;
    PCONNECTION_ENDPOINT QueueOwner;
    PVOID SavedContext;
    BOOLEAN Defer;
    PTCP_COMPLETION_ROUTINE Complete;
    PVOID Context;
    PVOID Buffer;
    ULONG Length;
    ULONG Flags;
    NTSTATUS Status;
    ULONG Count;
} STREAM_REQUEST, *PSTREAM_REQUEST;

typedef struct _TCP_WFP_INJECTION
{
    LIST_ENTRY Link;
    ULONG64 EndpointId;
    ULONG Flags;
    const UCHAR *Data;
    ULONG Length;
    ULONG Offset;
    PWFP_SHIM_COMPLETE Complete;
    PVOID Context;
} TCP_WFP_INJECTION, *PTCP_WFP_INJECTION;

void LibTCPWfpCompleteInjection(PTCP_WFP_INJECTION Injection, NTSTATUS Status);
void LibTCPWfpInjectCallback(void *Context);
err_t StreamPoll(PVOID Context, PTCP_PCB Pcb);

extern NPAGED_LOOKASIDE_LIST QueueEntryLookasideList;

PSTREAM_REQUEST StreamRequest(PCONNECTION_ENDPOINT Owner, PTCP_COMPLETION_ROUTINE Complete, PVOID Context);
NTSTATUS StreamQueue(PCONNECTION_ENDPOINT QueueOwner, PLIST_ENTRY Queue, PSTREAM_REQUEST Request);
VOID StreamDiscard(PSTREAM_REQUEST Request);
VOID StreamFinish(PSTREAM_REQUEST Request, NTSTATUS Status, ULONG Count);
VOID StreamCancelListens(PCONNECTION_ENDPOINT Listener, PCONNECTION_ENDPOINT Target);
VOID StreamFlush(PLIST_ENTRY Queue, NTSTATUS Status);
VOID StreamClearInput(PCONNECTION_ENDPOINT Connection);
VOID StreamDrainReadsLocked(PCONNECTION_ENDPOINT Connection);
BOOLEAN StreamReturnLocalCredit(PTCP_PCB Receiver, ULONG Credit);
VOID StreamResumeLocalSend(PTCP_PCB Receiver);
VOID LibTCPConfirmPath(PTCP_PCB Pcb);
err_t StreamSent(PVOID Context, PTCP_PCB Pcb, u16_t Acknowledged);
err_t StreamReceive(PVOID Context, PTCP_PCB Pcb, struct pbuf *Buffer, err_t Error);
NTSTATUS WriteStream(PCONNECTION_ENDPOINT Connection, PVOID Buffer, ULONG Length, ULONG Flags, PULONG Count);
NTSTATUS HalfClose(PCONNECTION_ENDPOINT Connection);
VOID StreamCloseSocket(PCONNECTION_ENDPOINT Connection);
VOID StreamError(PVOID Context, err_t Error);
VOID StreamDetach(PTCP_PCB Pcb);
ULONG StreamMibState(PTCP_PCB Pcb);
VOID StreamAttach(PCONNECTION_ENDPOINT Connection, PTCP_PCB Pcb);
VOID StreamRejectPending(PCONNECTION_ENDPOINT Connection);
VOID StreamAbort(PCONNECTION_ENDPOINT Connection, PTCP_PCB Pcb, NTSTATUS Status);
VOID StreamDrainAccepts(PCONNECTION_ENDPOINT Listener);
VOID StreamPeerFin(PCONNECTION_ENDPOINT Connection, PTCP_PCB Pcb);
err_t StreamConnected(PVOID Context, PTCP_PCB Pcb, err_t Error);
err_t StreamAccepted(PVOID Context, PTCP_PCB Pcb, err_t Error);
VOID StreamSyncMtu(PTCP_PCB Pcb);
NTSTATUS StreamRelease(PCONNECTION_ENDPOINT Connection);
VOID TCPRecvEventHandler(PVOID Context);
err_t TCPSendEventHandler(PVOID Context, u16_t Space);
VOID TCPFinEventHandler(PVOID Context, err_t Error);
