/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS kernel
 * FILE:             drivers/net/afd/include/afd.h
 * PURPOSE:          Ancillary functions driver -- constants and structures
 * PROGRAMMER:       Art Yerkes (ayerkes@speakeasy.net)
 * UPDATE HISTORY:
 * 20040630 Created
 */

#ifndef _AFD_H
#define _AFD_H

#include <ntifs.h>
#include <ndk/obtypes.h>
#include <tdi.h>
#include <tdikrnl.h>
#include <tcpioctl.h>
#define _WINBASE_
#define _WINDOWS_H
#define _INC_WINDOWS
#include <windef.h>
#include <winsock2.h>
#include <afd/shared.h>
#include <pseh/pseh2.h>

#include <libernt/drivers/qosmark.h>
#include <libernt/drivers/udprecv.h>
#include "tdi_proto.h"
#include "tdiconn.h"
#include "debug.h"

#ifndef MIN
#define MIN(x,y) (((x)<(y))?(x):(y))
#endif

#define TL_INSTANCE 0
#define	IP_MIB_STATS_ID 1
#define	IP_MIB_ADDRTABLE_ENTRY_ID 0x102

#define TAG_AFD_DATA_BUFFER                'BdfA'
#define TAG_AFD_TRANSPORT_ADDRESS          'tdfA'
#define TAG_AFD_SOCKET_CONTEXT             'XdfA'
#define TAG_AFD_CONNECT_DATA               'cdfA'
#define TAG_AFD_DISCONNECT_DATA            'ddfA'

#define TAG_AFD_CONNECT_OPTIONS            'ocfA'
#define TAG_AFD_DISCONNECT_OPTIONS         'odfA'
#define TAG_AFD_SUPER_CONNECT_BUFFER       'sdfA'
#define TAG_AFD_ACCEPT_QUEUE               'qafA'
#define TAG_AFD_POLL_HANDLE                'hpfA'
#define TAG_AFD_FCB                        'cffA'
#define TAG_AFD_ACTIVE_POLL                'pafA'
#define TAG_AFD_EA_INFO                    'aefA'
#define TAG_AFD_STORED_DATAGRAM            'gsfA'
#define TAG_AFD_SNMP_ADDRESS_INFO          'asfA'
#define TAG_AFD_TDI_CONNECTION_INFORMATION 'cTfA'
#define TAG_AFD_WSA_BUFFER                 'bWfA'
#define TAG_AFD_TDI_IRP_CONTEXT            'iTfA'
#define TAG_AFD_TRANSMIT                   'mTfA'

#define AFD_CMSG32_HEADER_LENGTH (3 * sizeof(ULONG))

static __inline BOOLEAN
AfdIs32bitIoctl(PIRP Irp)
{
#ifdef _WIN64
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    return (IrpSp->MajorFunction == IRP_MJ_DEVICE_CONTROL ||
            IrpSp->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL) && IoIs32bitProcess(Irp);
#else
    UNREFERENCED_PARAMETER(Irp);
    return FALSE;
#endif
}

static __inline BOOLEAN
AfdIs32bitCaller(KPROCESSOR_MODE Mode)
{
#ifdef _WIN64
    return Mode != KernelMode && IoIs32bitProcess(NULL);
#else
    UNREFERENCED_PARAMETER(Mode);
    return FALSE;
#endif
}

typedef struct IPADDR_ENTRY {
	ULONG  Addr;
	ULONG  Index;
	ULONG  Mask;
	ULONG  BcastAddr;
	ULONG  ReasmSize;
	USHORT Context;
	USHORT Pad;
} IPADDR_ENTRY, *PIPADDR_ENTRY;

#define DN2H(dw) \
    ((((dw) & 0xFF000000L) >> 24) | \
	 (((dw) & 0x00FF0000L) >> 8) | \
	 (((dw) & 0x0000FF00L) << 8) | \
	 (((dw) & 0x000000FFL) << 24))

#define SOCKET_STATE_INVALID_TRANSITION ((DWORD)-1)
#define SOCKET_STATE_CREATED            0
#define SOCKET_STATE_BOUND              1
#define SOCKET_STATE_CONNECTING         2
#define SOCKET_STATE_CONNECTED          3
#define SOCKET_STATE_LISTENING          4
#define SOCKET_STATE_MASK               0x0000ffff
#define SOCKET_STATE_EOF_READ           0x20000000
#define SOCKET_STATE_LOCKED             0x40000000
#define SOCKET_STATE_NEW                0x80000000
#define SOCKET_STATE_CLOSED             0x00000100

#define FUNCTION_CONNECT                0
#define FUNCTION_RECV                   1
#define FUNCTION_SEND                   2
#define FUNCTION_PREACCEPT              3
#define FUNCTION_ACCEPT                 4
#define FUNCTION_DISCONNECT             5
#define FUNCTION_CLOSE                  6
#define FUNCTION_CONNECTEX              7
#define FUNCTION_RECV_OOB               8
#define FUNCTION_ADDRESS_LIST_CHANGE    9
#define MAX_FUNCTIONS                   10

#define AFD_OOB_BUFFER_SIZE             64

#define IN_FLIGHT_REQUESTS              5

#define EXTRA_LOCK_BUFFERS              5 /* Number of extra buffers needed
					   * for ancillary data on packet
					   * requests. */

#define AFD_RECV_CONTROL_SIZE           256

#define AFD_HANDLES(Irp) ((PAFD_HANDLE)(Irp)->Tail.Overlay.DriverContext[1])
#define SET_AFD_HANDLES(Irp,y) ((Irp)->Tail.Overlay.DriverContext[1] = (y))

typedef struct _AFD_HANDLE32 {
    ULONG Handle;
    ULONG Events;
    NTSTATUS Status;
} AFD_HANDLE32, *PAFD_HANDLE32;

typedef struct _AFD_POLL_INFO32 {
    LARGE_INTEGER Timeout;
    ULONG HandleCount;
    ULONG Exclusive;
    AFD_HANDLE32 Handles[1];
} AFD_POLL_INFO32, *PAFD_POLL_INFO32;

typedef struct _AFD_ACCEPT_DATA32 {
    ULONG UseSAN;
    ULONG SequenceNumber;
    ULONG ListenHandle;
} AFD_ACCEPT_DATA32, *PAFD_ACCEPT_DATA32;

typedef struct _AFD_SUPER_ACCEPT_INFO32 {
    ULONG AcceptHandle;
    ULONG ReceiveDataLength;
    ULONG LocalAddressLength;
    ULONG RemoteAddressLength;
} AFD_SUPER_ACCEPT_INFO32, *PAFD_SUPER_ACCEPT_INFO32;

typedef struct _AFD_EVENT_SELECT_INFO32 {
    ULONG EventObject;
    ULONG Events;
} AFD_EVENT_SELECT_INFO32, *PAFD_EVENT_SELECT_INFO32;

typedef struct _AFD_ENUM_NETWORK_EVENTS_INFO32 {
    ULONG Event;
    ULONG PollEvents;
    NTSTATUS EventStatus[AFD_MAX_EVENTS];
} AFD_ENUM_NETWORK_EVENTS_INFO32, *PAFD_ENUM_NETWORK_EVENTS_INFO32;

typedef struct _AFD_TDI_HANDLE_DATA32 {
    ULONG TdiAddressHandle;
    ULONG TdiConnectionHandle;
} AFD_TDI_HANDLE_DATA32, *PAFD_TDI_HANDLE_DATA32;

typedef struct _SOCK_SHARED_INFO32 {
    UCHAR Common[RTL_SIZEOF_THROUGH_FIELD(SOCK_SHARED_INFO, SocketLastError)];
    ULONG hWnd;
    LONG Unknown;
    DWORD SequenceNumber;
    UINT wMsg;
    LONG AsyncEvents;
    LONG AsyncDisabledEvents;
    DWORD CatalogEntryId;
    SOCKADDR_STORAGE WSLocalAddress;
    SOCKADDR_STORAGE WSRemoteAddress;
} SOCK_SHARED_INFO32, *PSOCK_SHARED_INFO32;

C_ASSERT(FIELD_OFFSET(AFD_POLL_INFO, Handles) == 16);
C_ASSERT(FIELD_OFFSET(AFD_POLL_INFO32, Handles) == 16);
C_ASSERT(sizeof(AFD_HANDLE32) == 12);
C_ASSERT(sizeof(AFD_ACCEPT_DATA32) == 12);
C_ASSERT(sizeof(AFD_SUPER_ACCEPT_INFO32) == 16);
C_ASSERT(sizeof(AFD_EVENT_SELECT_INFO32) == 8);
C_ASSERT(FIELD_OFFSET(AFD_ENUM_NETWORK_EVENTS_INFO32, EventStatus) == 8);
C_ASSERT(sizeof(AFD_TDI_HANDLE_DATA32) == 8);
C_ASSERT(FIELD_OFFSET(SOCK_SHARED_INFO32, hWnd) == 84);
C_ASSERT(sizeof(SOCK_SHARED_INFO32) == 368);
C_ASSERT(sizeof(void *) == 8 || sizeof(SOCK_SHARED_INFO32) == sizeof(SOCK_SHARED_INFO));

typedef struct _AFD_MAPBUF {
    PVOID BufferAddress;
    PMDL  Mdl;
} AFD_MAPBUF, *PAFD_MAPBUF;

typedef struct _AFD_DEVICE_EXTENSION {
    PDEVICE_OBJECT DeviceObject;
    LIST_ENTRY Polls;
    KSPIN_LOCK Lock;
} AFD_DEVICE_EXTENSION, *PAFD_DEVICE_EXTENSION;

extern ULONG AfdReceiveWindowSize;
extern ULONG AfdReportedReceiveWindowSize;

typedef struct _AFD_ACTIVE_POLL {
    LIST_ENTRY ListEntry;
    PIRP Irp;
    KDPC TimeoutDpc;
    KTIMER Timer;
    PKEVENT EventObject;
    LONG References;
    BOOLEAN Exclusive;
    BOOLEAN Active;
} AFD_ACTIVE_POLL, *PAFD_ACTIVE_POLL;

typedef struct _IRP_LIST {
    LIST_ENTRY ListEntry;
    PIRP Irp;
} IRP_LIST, *PIRP_LIST;

typedef struct _AFD_TDI_OBJECT {
    PFILE_OBJECT Object;
    HANDLE Handle;
} AFD_TDI_OBJECT, *PAFD_TDI_OBJECT;

typedef struct _AFD_TDI_OBJECT_QELT {
    LIST_ENTRY ListEntry;
    UINT Seq;
    PTDI_CONNECTION_INFORMATION ConnInfo;
    AFD_TDI_OBJECT Object;
} AFD_TDI_OBJECT_QELT, *PAFD_TDI_OBJECT_QELT;

typedef struct _AFD_IN_FLIGHT_REQUEST {
    PIRP InFlightRequest;
    PTDI_CONNECTION_INFORMATION ConnectionCallInfo;
    PTDI_CONNECTION_INFORMATION ConnectionReturnInfo;
} AFD_IN_FLIGHT_REQUEST, *PAFD_IN_FLIGHT_REQUEST;

typedef struct _AFD_DATA_WINDOW {
    PCHAR Window;
    UINT BytesUsed, Size, Content;
} AFD_DATA_WINDOW, *PAFD_DATA_WINDOW;

typedef struct _AFD_STORED_DATAGRAM {
    LIST_ENTRY ListEntry;
    NTSTATUS Status;
    UINT Len;
    PTRANSPORT_ADDRESS Address;
    PVOID Control;
    UINT ControlLen;
    CHAR Buffer[1];
} AFD_STORED_DATAGRAM, *PAFD_STORED_DATAGRAM;

typedef struct _AFD_FCB {
    SOCK_SHARED_INFO SharedData;
    BOOLEAN Locked, Critical, NonBlocking, OobInline, TdiReceiveClosed, SendClosed;
    BOOLEAN ReceiveShutdown;
    BOOLEAN ReceiveRepostActive, ReceiveRepostPending;
    BOOLEAN SendStartActive, SendStartPending;
    BOOLEAN CleanedUp;
    UINT OobLength;
    UCHAR OobData[AFD_OOB_BUFFER_SIZE];
    UINT SendUrgentEnd;
    UINT Flags, GroupID, GroupType;
    KIRQL OldIrql;
    PVOID CurrentThread;
    PFILE_OBJECT FileObject;
    PAFD_DEVICE_EXTENSION DeviceExt;
    BOOLEAN DelayedAccept;
    UINT ConnSeq;
    USHORT DisconnectFlags;
    BOOLEAN DisconnectPending;
    BOOLEAN BackgroundDisconnect;
    LARGE_INTEGER DisconnectTimeout;
    KTIMER DisconnectTimer;
    KDPC DisconnectDpc;
    PIO_WORKITEM DisconnectWorkItem;
    LONG DisconnectWorkerActive;
    KEVENT DisconnectWorkerDone;
    PTRANSPORT_ADDRESS LocalAddress, RemoteAddress;
    ULONG ConnectedSourceAddress;
    USHORT ConnectedSource6[8];
    ULONG ConnectedSourceScope;
    PTDI_CONNECTION_INFORMATION AddressFrom, ConnectCallInfo, ConnectReturnInfo;
    PVOID RecvControl;
    PVOID SendDatagramBuffer;
    AFD_TDI_OBJECT AddressFile, Connection;
    AFD_IN_FLIGHT_REQUEST ConnectIrp, ListenIrp, ReceiveIrp, SendIrp, DisconnectIrp;
    PIO_WORKITEM ReceiveWorkItem;
    AFD_DATA_WINDOW Send, Recv;
    PCHAR PendingSendWindow;
    UINT PendingSendWindowSize;
    UINT ReceiveWindowAllocationSize, PendingReceiveWindowSize, ReportedReceiveWindowSize;
    KMUTEX Mutex;
    PKEVENT TdiRundownEvent;
    PKEVENT EventSelect;
    DWORD EventSelectTriggers;
    DWORD EventSelectDisabled;
    UNICODE_STRING TdiDeviceName;
    PVOID Context;
    DWORD PollState;
    NTSTATUS PollStatus[FD_MAX_EVENTS];
    NTSTATUS LastReceiveStatus;
    UINT ContextSize;
    PVOID ConnectData;
    UINT FilledConnectData;
    UINT ConnectDataSize;
    PVOID DisconnectData;
    UINT FilledDisconnectData;
    UINT DisconnectDataSize;
    PVOID ConnectOptions;
    UINT FilledConnectOptions;
    UINT ConnectOptionsSize;
    PVOID DisconnectOptions;
    UINT FilledDisconnectOptions;
    UINT DisconnectOptionsSize;
    PVOID OnConnectSendBuffer;
    UINT OnConnectSendBufferSize;
    LIST_ENTRY PendingIrpList[MAX_FUNCTIONS];
    LIST_ENTRY DatagramList;
    LIST_ENTRY PendingConnections;
    LIST_ENTRY AddressListChangeEntry;
    ULONG QosDscp;
    PIRP SuperAcceptIrp;
    PFILE_OBJECT SuperAcceptListener;
} AFD_FCB, *PAFD_FCB;

/* bind.c */

NTSTATUS WarmSocketForBind( PAFD_FCB FCB, ULONG ShareType );
NTSTATUS NTAPI
AfdBindSocket(PDEVICE_OBJECT DeviceObject, PIRP Irp,
	      PIO_STACK_LOCATION IrpSp);

/* connect.c */

NTSTATUS MakeSocketIntoConnection( PAFD_FCB FCB );
NTSTATUS WarmSocketForConnection( PAFD_FCB FCB );
NTSTATUS NTAPI
AfdStreamSocketConnect(PDEVICE_OBJECT DeviceObject, PIRP Irp,
                       PIO_STACK_LOCATION IrpSp);
NTSTATUS NTAPI
AfdStreamSocketSuperConnect(PDEVICE_OBJECT DeviceObject, PIRP Irp,
		                    PIO_STACK_LOCATION IrpSp);
NTSTATUS NTAPI
AfdGetConnectData(PDEVICE_OBJECT DeviceObject, PIRP Irp,
	          PIO_STACK_LOCATION IrpSp);
NTSTATUS NTAPI
AfdSetConnectData(PDEVICE_OBJECT DeviceObject, PIRP Irp,
                  PIO_STACK_LOCATION IrpSp);
NTSTATUS NTAPI
AfdSetConnectDataSize(PDEVICE_OBJECT DeviceObject, PIRP Irp,
                      PIO_STACK_LOCATION IrpSp);
NTSTATUS NTAPI
AfdGetConnectOptions(PDEVICE_OBJECT DeviceObject, PIRP Irp,
	             PIO_STACK_LOCATION IrpSp);
NTSTATUS NTAPI
AfdSetConnectOptions(PDEVICE_OBJECT DeviceObject, PIRP Irp,
                     PIO_STACK_LOCATION IrpSp);
NTSTATUS NTAPI
AfdSetConnectOptionsSize(PDEVICE_OBJECT DeviceObject, PIRP Irp,
                         PIO_STACK_LOCATION IrpSp);

/* context.c */

NTSTATUS NTAPI
AfdGetContext( PDEVICE_OBJECT DeviceObject, PIRP Irp,
	       PIO_STACK_LOCATION IrpSp );
NTSTATUS NTAPI
AfdGetContextSize( PDEVICE_OBJECT DeviceObject, PIRP Irp,
	           PIO_STACK_LOCATION IrpSp );
NTSTATUS NTAPI
AfdSetContext( PDEVICE_OBJECT DeviceObject, PIRP Irp,
	       PIO_STACK_LOCATION IrpSp );

/* info.c */

NTSTATUS NTAPI
AfdGetInfo( PDEVICE_OBJECT DeviceObject, PIRP Irp,
	    PIO_STACK_LOCATION IrpSp );

NTSTATUS NTAPI
AfdSetInfo( PDEVICE_OBJECT DeviceObject, PIRP Irp,
	    PIO_STACK_LOCATION IrpSp );

BOOLEAN
AfdTryApplyPendingReceiveWindow(PAFD_FCB FCB);

NTSTATUS
AfdApplyDatagramReceiveWindow(PAFD_FCB FCB);

NTSTATUS
AfdApplyQosMarking(PAFD_FCB FCB);

NTSTATUS NTAPI
AfdSetQosDscp(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp);

NTSTATUS
AfdRearmDatagram(PAFD_FCB FCB);

NTSTATUS NTAPI
AfdGetSockName( PDEVICE_OBJECT DeviceObject, PIRP Irp,
                PIO_STACK_LOCATION IrpSp );

NTSTATUS NTAPI
AfdGetPeerName( PDEVICE_OBJECT DeviceObject, PIRP Irp,
                PIO_STACK_LOCATION IrpSp );

/* listen.c */
VOID AfdFreeQueuedConnection( PAFD_TDI_OBJECT_QELT Qelt, BOOLEAN CloseConnection );
NTSTATUS AfdSuperAccept( PDEVICE_OBJECT DeviceObject, PIRP Irp,
                         PIO_STACK_LOCATION IrpSp );
VOID AfdSuperAcceptRelease( PIRP Irp );
VOID AfdCancelSuperAcceptFor( PFILE_OBJECT AcceptFileObject );
VOID AfdCompleteAcceptData( PIRP Irp, NTSTATUS Status, ULONG_PTR Information );
NTSTATUS AfdWaitForListen( PDEVICE_OBJECT DeviceObject, PIRP Irp,
			   PIO_STACK_LOCATION IrpSp );

NTSTATUS AfdListenSocket(PDEVICE_OBJECT DeviceObject, PIRP Irp,
			 PIO_STACK_LOCATION IrpSp);

NTSTATUS AfdAccept( PDEVICE_OBJECT DeviceObject, PIRP Irp,
		    PIO_STACK_LOCATION IrpSp );

NTSTATUS AfdDeferAccept( PDEVICE_OBJECT DeviceObject, PIRP Irp,
                         PIO_STACK_LOCATION IrpSp );

/* lock.c */

PAFD_WSABUF LockBuffers( PAFD_WSABUF Buf, UINT Count,
                        PVOID AddressBuf, PINT AddressLen,
                        BOOLEAN Write, BOOLEAN LockAddress,
                        KPROCESSOR_MODE LockMode, BOOLEAN Is32Bit );
VOID UnlockBuffers( PAFD_WSABUF Buf, UINT Count, BOOL Address );
BOOLEAN AfdIsRecvMsgRequest(PIRP Irp, PIO_STACK_LOCATION IrpSp);
BOOLEAN AfdLockMessageBuffers(PAFD_WSABUF Buf, UINT Count, PAFD_RECV_MSG_INFO Message, KPROCESSOR_MODE LockMode);
BOOLEAN SocketAcquireStateLock( PAFD_FCB FCB );
NTSTATUS NTAPI UnlockAndMaybeComplete
( PAFD_FCB FCB, NTSTATUS Status, PIRP Irp,
  UINT Information );
VOID SocketStateUnlock( PAFD_FCB FCB );
VOID AfdSignalTdiRundown(PAFD_FCB FCB);
NTSTATUS LostSocket( PIRP Irp );
PAFD_HANDLE LockHandles( PAFD_HANDLE HandleArray, UINT HandleCount, PDEVICE_OBJECT DeviceObject );
VOID UnlockHandles( PAFD_HANDLE HandleArray, UINT HandleCount );
PVOID LockRequest( PIRP Irp, PIO_STACK_LOCATION IrpSp, BOOLEAN Output, KPROCESSOR_MODE *LockMode );
VOID UnlockRequest( PIRP Irp, PIO_STACK_LOCATION IrpSp );
PVOID GetLockedData( PIRP Irp, PIO_STACK_LOCATION IrpSp );
NTSTATUS AfdCopyToUserBuffer(PIRP Irp, PVOID Source, ULONG Length);
BOOLEAN AfdCaptureStreamRequest(PVOID InputBuffer, ULONG InputBufferLength, KPROCESSOR_MODE Mode, BOOLEAN Is32Bit, PAFD_RECV_INFO Request);
VOID AfdReadUserWsaBuf(PAFD_WSABUF Array, UINT Index, KPROCESSOR_MODE Mode, BOOLEAN Is32Bit, PAFD_WSABUF Buffer);
NTSTATUS LeaveIrpUntilLater( PAFD_FCB FCB, PIRP Irp, UINT Function );
NTSTATUS QueueUserModeIrp(PAFD_FCB FCB, PIRP Irp, UINT Function);

/* main.c */

VOID OskitDumpBuffer( PCHAR Buffer, UINT Len );
VOID DestroySocket( PAFD_FCB FCB );
DRIVER_CANCEL AfdCancelHandler;
VOID RetryDisconnectCompletion(PAFD_FCB FCB);
BOOLEAN CheckUnlockExtraBuffers(PAFD_FCB FCB, PIO_STACK_LOCATION IrpSp);
VOID CleanupPendingIrp(PAFD_FCB FCB, PIRP Irp, PIO_STACK_LOCATION IrpSp, PAFD_ACTIVE_POLL Poll);

/* read.c */

IO_COMPLETION_ROUTINE ReceiveComplete;
VOID AfdSatisfyAcceptData( PAFD_FCB FCB );

IO_COMPLETION_ROUTINE PacketSocketRecvComplete;

NTSTATUS NTAPI
AfdConnectedSocketReadData(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp, BOOLEAN Short);
BOOLEAN
AfdFastConnectedSocketReadData(PFILE_OBJECT FileObject, PVOID InputBuffer, ULONG InputBufferLength, PIO_STATUS_BLOCK IoStatus);
BOOLEAN
AfdFastConnectedSocketWriteData(PFILE_OBJECT FileObject, PVOID InputBuffer, ULONG InputBufferLength, PIO_STATUS_BLOCK IoStatus);
NTSTATUS NTAPI
AfdPacketSocketReadData(PDEVICE_OBJECT DeviceObject, PIRP Irp,
			PIO_STACK_LOCATION IrpSp );

/* select.c */

NTSTATUS NTAPI
AfdSelect( PDEVICE_OBJECT DeviceObject, PIRP Irp,
	   PIO_STACK_LOCATION IrpSp );
NTSTATUS NTAPI
AfdEventSelect( PDEVICE_OBJECT DeviceObject, PIRP Irp,
		PIO_STACK_LOCATION IrpSp );
NTSTATUS NTAPI
AfdEnumEvents( PDEVICE_OBJECT DeviceObject, PIRP Irp,
	       PIO_STACK_LOCATION IrpSp );
VOID PollReeval( PAFD_DEVICE_EXTENSION DeviceObject, PFILE_OBJECT FileObject );
VOID KillSelectsForFCB( PAFD_DEVICE_EXTENSION DeviceExt,
                        PFILE_OBJECT FileObject, BOOLEAN ExclusiveOnly );
VOID ZeroEvents( PAFD_HANDLE HandleArray,
		 UINT HandleCount );
BOOLEAN SignalSocket(PAFD_ACTIVE_POLL Poll OPTIONAL, PIRP _Irp OPTIONAL, PAFD_POLL_INFO PollReq OPTIONAL, NTSTATUS Status, BOOLEAN CancelOwner);

PCHAR AfdAllocateWindow(ULONG Size);
BOOLEAN AfdWindowResident(PCHAR Window);
VOID AfdFreeWindow(PCHAR Window);
NTSTATUS AfdSetSendWindowSize(PAFD_FCB FCB, ULONG Size);

/* transmit.c */

NTSTATUS NTAPI
AfdTransmitFile(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp);

NTSTATUS
NTAPI
AfdTransmitPackets(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp);
VOID AfdApplySendWindow(PAFD_FCB FCB);

/* write.c */

VOID AfdFailSendQueue(PAFD_FCB FCB, NTSTATUS Status);
NTSTATUS NTAPI
AfdConnectedSocketWriteData(PDEVICE_OBJECT DeviceObject, PIRP Irp,
			    PIO_STACK_LOCATION IrpSp, BOOLEAN Short);
NTSTATUS NTAPI
AfdPacketSocketWriteData(PDEVICE_OBJECT DeviceObject, PIRP Irp,
			 PIO_STACK_LOCATION IrpSp);

#endif /* _AFD_H */
