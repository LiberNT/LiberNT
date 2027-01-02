/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS kernel
 * FILE:             drivers/net/afd/include/afd.h
 * PURPOSE:          Ancillary functions driver -- constants and structures
 * PROGRAMMER:       Art Yerkes (ayerkes@speakeasy.net)
 * UPDATE HISTORY:
 * 20040630 Created
 * COPYRIGHT:        Copyright 2026 LiberNT
 */

#pragma once

#include <ntifs.h>
#include <ndk/obtypes.h>
#include <tcpioctl.h>
#include <tdi.h>
#include <tdikrnl.h>

/* The headers for programs are used for their types only, windows.h stays out of the driver */
#define _INC_WINDOWS
#define _WINDOWS_H 1
#define _WINBASE_ 1
#include <windef.h>
#include <winsock2.h>
#include <afd/shared.h>

#include <libernt/drivers/qosmark.h>
#include <libernt/drivers/udprecv.h>
#include <pseh/pseh2.h>
#include <tdi_proto.h>
#include <tdiconn.h>

/* The three letters that the memory of the driver begins with in a pool listing, and one or two for its purpose */
#define AFD_TAG_FCB                        'cffA'
#define AFD_TAG_SOCKET_CONTEXT             'XdfA'
#define AFD_TAG_TRANSPORT_ADDRESS          'tdfA'
#define AFD_TAG_CONNECT_BYTES              'cdfA'
#define AFD_TAG_ACCEPT_QUEUE               'qafA'
#define AFD_TAG_ACTIVE_POLL                'pafA'
/* tdihelpers knows its two tags by these names */
#define TAG_AFD_DATA_BUFFER AFD_TAG_DATA_BUFFER
#define TAG_AFD_TRANSPORT_ADDRESS AFD_TAG_TRANSPORT_ADDRESS

#define AFD_TAG_DATA_BUFFER                'BdfA'
#define AFD_TAG_STORED_DATAGRAM            'gsfA'
#define AFD_TAG_WSA_BUFFER                 'bWfA'
#define AFD_TAG_TRANSMIT                   'mTfA'
#define TAG_AFD_EA_INFO                    'aefA' /* tdihelpers */
#define TAG_AFD_TDI_CONNECTION_INFORMATION 'cTfA' /* tdihelpers */
#define TAG_AFD_TDI_IRP_CONTEXT            'iTfA' /* tdihelpers */

/* What a socket can do, in the part of it that the library reads too */
#define AFD_STATE_CREATED               0
#define AFD_STATE_BOUND                 1
#define AFD_STATE_CONNECTING            2
#define AFD_STATE_CONNECTED             3
#define AFD_STATE_LISTENING             4
#define AFD_STATE_CLOSED                0x100 /* The last handle is gone, nothing starts any more */

/* The lists of requests that wait in a socket */
typedef enum _AFD_LIST
{
    AfdConnects,
    AfdReceives,
    AfdUrgentReceives,
    AfdSends,
    AfdListens,     /* For a peer to be told of */
    AfdAcceptsData, /* On a socket that was accepted into, for its first data */
    AfdDisconnects,
    AfdAddressChanges,
    AfdListCount
} AFD_LIST;

/* A file of the transport: an address or a connection */
typedef struct _AFD_TRANSPORT_FILE
{
    HANDLE Handle;
    PFILE_OBJECT Object;
} AFD_TRANSPORT_FILE, *PAFD_TRANSPORT_FILE;

/* Of each kind the transport has one request at most */
typedef struct _AFD_TRANSPORT_REQUEST
{
    PIRP Irp; /* NULL when it is through */
    PTDI_CONNECTION_INFORMATION CallInfo;
    PTDI_CONNECTION_INFORMATION ReturnInfo;
} AFD_TRANSPORT_REQUEST, *PAFD_TRANSPORT_REQUEST;

/* Data between the program and the transport. That from BytesUsed to Content is still to be passed on */
typedef struct _AFD_WINDOW
{
    CHAR *Window;
    UINT Size;
    UINT Content;
    UINT BytesUsed;
} AFD_WINDOW, *PAFD_WINDOW;

/* A peer that has connected to a listening socket and that no socket has taken yet */
typedef struct _AFD_PEER
{
    LIST_ENTRY ListEntry;
    ULONG Number;
    AFD_TRANSPORT_FILE Object;
    PTDI_CONNECTION_INFORMATION Information;
} AFD_PEER, *PAFD_PEER;

/* A datagram, or an error in its place, that no receive has taken yet */
typedef struct _AFD_DATAGRAM
{
    LIST_ENTRY ListEntry;
    NTSTATUS Status;
    PTRANSPORT_ADDRESS Address;
    PVOID Control;
    ULONG ControlLength;
    ULONG Length;
    CHAR Buffer[ANYSIZE_ARRAY];
} AFD_DATAGRAM, *PAFD_DATAGRAM;

/* What goes with the begin and the end of a connection */
#define AFD_CONNECT_DATA       0
#define AFD_CONNECT_OPTIONS    1
#define AFD_DISCONNECT_DATA    2
#define AFD_DISCONNECT_OPTIONS 3
#define AFD_BYTES_KINDS        4

typedef struct _AFD_BYTES
{
    PVOID Data;
    ULONG Length;
} AFD_BYTES, *PAFD_BYTES;

typedef struct _AFD_DEVICE_EXTENSION
{
    KSPIN_LOCK Lock; /* For the list of polls and for each of them */
    LIST_ENTRY Polls;
} AFD_DEVICE_EXTENSION, *PAFD_DEVICE_EXTENSION;

#define AFD_URGENT_ROOM       64
#define AFD_RECV_CONTROL_SIZE 256 /* Room for what a transport tells about a datagram */

/* A socket. Its lock covers everything that can change */
typedef struct _AFD_FCB AFD_FCB, *PAFD_FCB;
struct _AFD_FCB
{
    KMUTEX Mutex;
    SOCK_SHARED_INFO SharedData; /* Of it the driver has only the state */
    PFILE_OBJECT FileObject;
    PAFD_DEVICE_EXTENSION DeviceExt;
    UNICODE_STRING TdiDeviceName;
    UINT Flags; /* AFD_ENDPOINT_* */
    UINT GroupID;
    UINT GroupType; /* TODO: socket groups, no socket has a type */
    ULONG QosDscp;
    PVOID Context; /* The library's, for a process that gets the socket later */
    UINT ContextSize;
    BOOLEAN NonBlocking;
    BOOLEAN OobInline;
    BOOLEAN CleanedUp;
    BOOLEAN ReceiveShutdown;
    BOOLEAN SendClosed;

    LIST_ENTRY PendingIrpList[AfdListCount];

    /* Both ends */
    AFD_TRANSPORT_FILE AddressFile;
    AFD_TRANSPORT_FILE Connection;
    PTRANSPORT_ADDRESS LocalAddress;
    PTRANSPORT_ADDRESS RemoteAddress;
    PTDI_CONNECTION_INFORMATION ConnectCallInfo;
    PTDI_CONNECTION_INFORMATION ConnectReturnInfo;
    AFD_BYTES SentBytes[AFD_BYTES_KINDS];
    AFD_BYTES ReceivedBytes[AFD_BYTES_KINDS];

    /* The address that the datagrams to the peer leave from. A socket that is bound to any address does not have it in LocalAddress */
    ULONG ConnectedSourceAddress;
    USHORT ConnectedSource6[8];
    ULONG ConnectedSourceScope;

    /* What the transport is doing */
    AFD_TRANSPORT_REQUEST ConnectRequest;
    AFD_TRANSPORT_REQUEST ListenRequest;
    AFD_TRANSPORT_REQUEST ReceiveRequest;
    AFD_TRANSPORT_REQUEST SendRequest;
    AFD_TRANSPORT_REQUEST DisconnectRequest;
    PKEVENT TdiRundownEvent; /* Set by a socket that waits for the last of them */

    /* Receiving */
    AFD_WINDOW Recv;
    UINT ReceiveWindowAllocationSize;
    UINT PendingReceiveWindowSize; /* For the time when the transport does not write to the window */
    UINT OobLength;
    UCHAR OobData[AFD_URGENT_ROOM];
    LIST_ENTRY DatagramList;
    PTDI_CONNECTION_INFORMATION AddressFrom;
    PVOID RecvControl;
    PIO_WORKITEM ReceiveWorkItem;
    BOOLEAN ReceiveRepostActive;
    BOOLEAN ReceiveRepostPending;
    NTSTATUS LastReceiveStatus;

    /* Sending */
    AFD_WINDOW Send;
    PCHAR PendingSendWindow; /* A window of another size, for the time when the transport does not read from this one */
    UINT PendingSendWindowSize;
    ULONG ToldSendWindowSize;
    BOOLEAN SendWindowSet;
    UINT SendUrgentEnd;
    PCHAR SendRest; /* Data that was taken and has no room in the window yet */
    ULONG SendRestLength;
    ULONG SendRestTaken; /* What the window has got of it */
    BOOLEAN SendStartActive;
    BOOLEAN SendStartPending;

    /* The end of a connection. Data that is not sent when the timer runs out is given up */
    BOOLEAN DisconnectPending;
    USHORT DisconnectFlags; /* TDI_DISCONNECT_* */
    BOOLEAN BackgroundDisconnect;
    LARGE_INTEGER DisconnectTimeout;
    KTIMER DisconnectTimer;
    KDPC DisconnectDpc;
    PIO_WORKITEM DisconnectWorkItem;
    LONG DisconnectWorkerActive;

    /* A listening socket has peers. One that a peer is to be accepted into knows the request and the listener */
    LIST_ENTRY PendingConnections;
    ULONG NextPeerNumber;
    PIRP SuperAcceptIrp;
    PFILE_OBJECT SuperAcceptListener;

    /* Events */
    DWORD PollState;
    NTSTATUS PollStatus[FD_MAX_EVENTS];
    PRKEVENT EventSelect;
    DWORD EventSelectTriggers;
    DWORD EventSelectDisabled;
    LIST_ENTRY AddressListChangeEntry;
};

/* endpoint.c: the window that a new socket gets, and the size that a program is told for it */
extern ULONG AfdReceiveWindowSize;
extern ULONG AfdReportedReceiveWindowSize;

#include "handlers.h"
#include "requests.h"
#include "wow64.h"
