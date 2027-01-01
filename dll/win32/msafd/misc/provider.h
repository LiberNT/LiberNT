/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the files of the provider share: driver requests, sockets and their notifications
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <msafd.h>
#include "error.h"

/* The wait event of one call of the application, taken before the call has any effect */
typedef struct _MSAFD_CALL
{
    HANDLE Event;
    BOOLEAN Shared;
    BOOLEAN Signaled;
    BOOLEAN NoAlerts;
} MSAFD_CALL, *PMSAFD_CALL;

/* One send or receive: the request of the driver, and where the application wants the result */
typedef struct _MSAFD_TRANSFER
{
    PSOCKET_INFORMATION Socket;
    ULONG Code;
    PVOID Request;
    ULONG RequestLength;
    DWORD Timeout;
    LPDWORD Bytes;
    LPDWORD Flags;
    LPWSAOVERLAPPED Overlapped;
    LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine;
    ULONG_PTR Moved;
} MSAFD_TRANSFER, *PMSAFD_TRANSFER;

#define MSAFD_NETWORK_EVENT_COUNT 10

typedef struct _MSAFD_NETWORK_EVENT
{
    LONG Event;
    ULONG Bit;
    ULONG Polled;
} MSAFD_NETWORK_EVENT;

extern const MSAFD_NETWORK_EVENT MsafdNetworkEvents[MSAFD_NETWORK_EVENT_COUNT];
extern PSOCKET_INFORMATION SocketListHead;
extern CRITICAL_SECTION SocketListLock;

/* request.c */
VOID
MsafdInitializeEvents(VOID);

VOID
MsafdUninitializeEvents(VOID);

INT
MsafdBeginCall(
    _Out_ PMSAFD_CALL Call);

VOID
MsafdEndCall(
    _In_ PMSAFD_CALL Call);

NTSTATUS
MsafdCallDriver(
    _Inout_ PMSAFD_CALL Call,
    _In_ SOCKET Handle,
    _In_ ULONG Code,
    _In_reads_bytes_opt_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Out_writes_bytes_opt_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength,
    _Out_opt_ PULONG_PTR Information);

NTSTATUS
MsafdStartOverlapped(
    _In_ SOCKET Handle,
    _Inout_ LPOVERLAPPED Overlapped,
    _In_ ULONG Code,
    _In_reads_bytes_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Out_writes_bytes_opt_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength);

NTSTATUS
MsafdStartOrWait(
    _In_ SOCKET Handle,
    _Inout_opt_ LPOVERLAPPED Overlapped,
    _In_ ULONG Code,
    _In_reads_bytes_(InputLength) PVOID Input,
    _In_ ULONG InputLength);

INT
MsafdGetInformation(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _In_ ULONG Class,
    _Out_ PLARGE_INTEGER Value);

INT
MsafdSetInformation(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _In_ ULONG Class,
    _In_ ULONG Value);

INT
MsafdRefreshTdiHandles(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket);

INT
MsafdStoreContext(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket);

BOOLEAN
MsafdDriverConnected(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket);

BOOLEAN
MsafdProgramConnected(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket);

INT
MsafdNotifyHelper(
    _In_ PSOCKET_INFORMATION Socket,
    _In_ DWORD Event);

INT
MsafdCopy(
    _Out_writes_bytes_(Length) PVOID Target,
    _In_reads_bytes_(Length) const VOID *Source,
    _In_ SIZE_T Length);

INT
MsafdReturn(
    _In_ INT Error,
    _Out_opt_ LPINT ErrorPointer);

FORCEINLINE
INT
MsafdReturnLastError(
    _In_ INT Error)
{
    if (Error == NO_ERROR)
        return NO_ERROR;
    SetLastError(Error);
    return SOCKET_ERROR;
}

/* The answer of an extension function that failed */
FORCEINLINE
BOOL
MsafdRefuse(
    _In_ INT Error)
{
    SetLastError(Error);
    return FALSE;
}

/* overlapped.c */
ULONG
MsafdTransferFlags(
    _In_ PSOCKET_INFORMATION Socket,
    _In_opt_ LPWSAOVERLAPPED Overlapped,
    _In_opt_ LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine);

INT
MsafdTransfer(
    _Inout_ PMSAFD_TRANSFER Transfer);

/* send.c */
INT
MsafdSendMessage(
    _In_ SOCKET Handle,
    _In_ const WSAMSG *Message,
    _In_ DWORD Flags,
    _Out_opt_ LPDWORD Sent,
    _Inout_opt_ LPWSAOVERLAPPED Overlapped,
    _In_opt_ LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine);

/* event.c */
ULONG
MsafdPolledEvents(
    _In_ LONG NetworkEvents);

INT
MsafdSetNonBlocking(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket);

INT
MsafdSelectEvents(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_opt_ HANDLE Event,
    _In_ LONG NetworkEvents);

/* socket.c */
INT
MsafdCreateSocket(
    _Inout_ PMSAFD_CALL Call,
    _In_ INT Family,
    _In_ INT Type,
    _In_ INT Protocol,
    _In_ const WSAPROTOCOL_INFOW *Info,
    _In_ GROUP Group,
    _In_ DWORD Flags,
    _Out_ PSOCKET_INFORMATION *Socket);

INT
MsafdAnnounceSocket(
    _In_ PSOCKET_INFORMATION Socket);

INT
MsafdCloseSocket(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket);

VOID
MsafdCloseAllSockets(VOID);

PSOCKET_INFORMATION
MsafdReferenceSocket(
    _In_ SOCKET Handle);

FORCEINLINE
BOOLEAN
MsafdIsConnectionless(
    _In_ PSOCKET_INFORMATION Socket)
{
    return (Socket->SharedData->ServiceFlags1 & XP1_CONNECTIONLESS) != 0;
}

/* A nonblocking connect is under way. AsyncData lists those that have not ended */
FORCEINLINE
BOOLEAN
MsafdIsConnecting(
    _In_ PSOCKET_INFORMATION Socket)
{
    return Socket->AsyncData != NULL;
}

/* bind.c */
INT
MsafdBind(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_reads_bytes_(NameLength) const SOCKADDR *Name,
    _In_ INT NameLength);

INT
MsafdBindToWildcard(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket);

INT
MsafdCopyName(
    _In_ PSOCKET_INFORMATION Socket,
    _Out_ PSOCKADDR_STORAGE Copy,
    _In_reads_bytes_opt_(*NameLength) const SOCKADDR *Name,
    _Inout_ PINT NameLength);

/* accept.c */
INT
MsafdFinishAccept(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Listener,
    _Inout_ PSOCKET_INFORMATION Socket);

/* connect.c */
ULONG
MsafdBuildAddress(
    _Out_ PTRANSPORT_ADDRESS Address,
    _In_ const SOCKADDR_STORAGE *Name,
    _In_ INT Length);

DWORD
MsafdSecondsSince1970(VOID);

BOOLEAN
MsafdGetConnectResult(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _Out_ PINT Error);

INT
MsafdFinishConnect(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_ SOCKET_STATE State);

/* name.c */
INT
MsafdQueryName(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _In_ BOOLEAN Peer,
    _Out_ PSOCKADDR_STORAGE Name,
    _Out_ PINT NameLength);

/* notify.c */
VOID
MsafdInitializeNotifications(VOID);

VOID
MsafdUninitializeNotifications(VOID);

VOID
MsafdStoreWindowSelection(
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_opt_ HWND Window,
    _In_ UINT Message,
    _In_ LONG NetworkEvents);

VOID
MsafdResumeWindowEvents(
    _Inout_ PSOCKET_INFORMATION Socket);

INT
MsafdSelectWindowEvents(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_opt_ HWND Window,
    _In_ UINT Message,
    _In_ LONG NetworkEvents);
