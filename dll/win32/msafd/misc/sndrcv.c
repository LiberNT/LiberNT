/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS Ancillary Function Driver DLL
 * FILE:        dll/win32/msafd/misc/sndrcv.c
 * PURPOSE:     Send/receive routines
 * PROGRAMMERS: Casper S. Hornstrup (chorns@users.sourceforge.net)
 *              Alex Ionescu (alex@relsoft.net)
 * REVISIONS:
 *              CSH 01/09-2000 Created
 *              Alex 16/07/2004 - Complete Rewrite
 */

#include <msafd.h>
#include "error.h"

static BOOLEAN
IsMsgWaitAllUnsupported(IN PSOCKET_INFORMATION Socket,
                        IN LPDWORD ReceiveFlags)
{
    return ReceiveFlags &&
           (*ReceiveFlags & MSG_WAITALL) &&
           (Socket->SharedData->NonBlocking ||
            (*ReceiveFlags & (MSG_OOB | MSG_PEEK | MSG_PARTIAL)) ||
            (Socket->SharedData->ServiceFlags1 & (XP1_CONNECTIONLESS | XP1_MESSAGE_ORIENTED)));
}

static BOOLEAN
HasInvalidMsgWaitAllFlags(IN LPDWORD ReceiveFlags)
{
    return ReceiveFlags &&
           (*ReceiveFlags & MSG_WAITALL) &&
           (*ReceiveFlags & (MSG_OOB | MSG_PEEK | MSG_PARTIAL));
}

static BOOLEAN
IsPlainMsgWaitAll(IN LPDWORD ReceiveFlags)
{
    return ReceiveFlags &&
           (*ReceiveFlags & MSG_WAITALL) &&
           !HasInvalidMsgWaitAllFlags(ReceiveFlags);
}

static INT
FailMsgWaitAllUnsupported(IN LPDWORD ReceiveFlags,
                          OUT LPINT Errno)
{
    if (IsPlainMsgWaitAll(ReceiveFlags))
        *ReceiveFlags = 0;
    if (Errno)
        *Errno = WSAEOPNOTSUPP;
    return SOCKET_ERROR;
}

static INT
FailOpenConnectionlessReceive(IN LPDWORD ReceiveFlags,
                              OUT LPINT Errno)
{
    if (IsPlainMsgWaitAll(ReceiveFlags))
        *ReceiveFlags = 0;
    if (Errno)
        *Errno = WSAEINVAL;
    return SOCKET_ERROR;
}

INT
WSPAPI
WSPAsyncSelect(IN  SOCKET Handle,
               IN  HWND hWnd,
               IN  UINT wMsg,
               IN  LONG lEvent,
               OUT LPINT lpErrno)
{
    PSOCKET_INFORMATION Socket = NULL;
    PASYNC_DATA                 AsyncData;
    BOOLEAN                     BlockMode;
    NTSTATUS                    Status;

    /* Get the Socket Structure associated to this Socket */
    Socket = GetSocketStructure(Handle);
    if (!Socket)
    {
       *lpErrno = WSAENOTSOCK;
       return SOCKET_ERROR;
    }

    /* Allocate the Async Data Structure to pass on to the Thread later */
    AsyncData = HeapAlloc(GetProcessHeap(), 0, sizeof(*AsyncData));
    if (!AsyncData)
    {
        MsafdReturnWithErrno( STATUS_INSUFFICIENT_RESOURCES, lpErrno, 0, NULL );
        return SOCKET_ERROR;
    }

    /* Create the Asynch Thread and open a Handle to AFD's Async Helper if Needed */
    if (lEvent != 0 && (!SockCreateOrReferenceAsyncThread() || !SockGetAsyncSelectHelperAfdHandle()))
    {
        HeapFree(GetProcessHeap(), 0, AsyncData);
        return MsafdReturnWithErrno(STATUS_INSUFFICIENT_RESOURCES, lpErrno, 0, NULL);
    }

    /* Change the Socket to Non Blocking */
    BlockMode = TRUE;
    SetSocketInformation(Socket, AFD_INFO_BLOCKING_MODE, &BlockMode, NULL, NULL, NULL, NULL);
    Socket->SharedData->NonBlocking = TRUE;

    /* Deactivate WSPEventSelect */
    if (Socket->SharedData->AsyncEvents)
    {
        if (WSPEventSelect(Handle, NULL, 0, lpErrno) == SOCKET_ERROR)
        {
            HeapFree(GetProcessHeap(), 0, AsyncData);
            return SOCKET_ERROR;
        }
    }

    /* Store Socket Data */
    Socket->SharedData->hWnd = hWnd;
    Socket->SharedData->wMsg = wMsg;
    Socket->SharedData->AsyncEvents = lEvent;
    Socket->SharedData->AsyncDisabledEvents = (Socket->SharedData->State == SocketConnected) ? FD_CONNECT : 0;
    Socket->SharedData->SequenceNumber++;

    /* Return if there are no more Events */
    if ((Socket->SharedData->AsyncEvents & (~Socket->SharedData->AsyncDisabledEvents)) == 0)
    {
        HeapFree(GetProcessHeap(), 0, AsyncData);
        return 0;
    }

    /* Set up the Async Data */
    AsyncData->ParentSocket = Socket;
    InterlockedIncrement(&Socket->RefCount);
    AsyncData->SequenceNumber = Socket->SharedData->SequenceNumber;

    /* Begin Async Select by using I/O Completion */
    Status = NtSetIoCompletion(SockAsyncCompletionPort,
                               (PVOID)&SockProcessQueuedAsyncSelect,
                               AsyncData,
                               0,
                               0);
    if (!NT_SUCCESS(Status))
    {
        Socket->SharedData->AsyncEvents = 0;
        SockFreeAsyncData(AsyncData);
        return MsafdReturnWithErrno(Status, lpErrno, 0, NULL);
    }

    /* Return */
    return ERROR_SUCCESS;
}


BOOL
WSPAPI
WSPGetOverlappedResult(
    IN  SOCKET Handle,
    IN  LPWSAOVERLAPPED lpOverlapped,
    OUT LPDWORD lpdwBytes,
    IN  BOOL fWait,
    OUT LPDWORD lpdwFlags,
    OUT LPINT lpErrno)
{
    PSOCKET_INFORMATION     Socket;
    PIO_STATUS_BLOCK        IoStatusBlock;
    BOOL                    Ret;
    DWORD                   Bytes;
    DWORD                   Flags;

    TRACE("Called (%x)\n", Handle);

    /* Get the Socket Structure associate to this Socket*/
    Socket = GetSocketStructure(Handle);
    if (!Socket)
    {
        if(lpErrno)
            *lpErrno = WSAENOTSOCK;
        return FALSE;
    }
    if (!lpOverlapped)
    {
        if (lpErrno)
            *lpErrno = WSAEFAULT;
        return FALSE;
    }
    if (!lpdwBytes)
        lpdwBytes = &Bytes;
    if (!lpdwFlags)
        lpdwFlags = &Flags;

    IoStatusBlock = (PIO_STATUS_BLOCK)lpOverlapped;
    Ret = GetOverlappedResult((HANDLE)Handle, lpOverlapped, lpdwBytes, fWait);

    if (!fWait && IoStatusBlock->Status == STATUS_PENDING)
    {
        if (lpErrno)
            *lpErrno = WSA_IO_INCOMPLETE;
        return FALSE;
    }

    if (Ret)
    {

        /* Re-enable Async Event */
        SockReenableAsyncSelectEvent(Socket, FD_OOB);
        SockReenableAsyncSelectEvent(Socket, FD_WRITE);
        SockReenableAsyncSelectEvent(Socket, FD_READ);
    }

    switch (IoStatusBlock->Status)
    {
        case STATUS_RECEIVE_EXPEDITED:
            *lpdwFlags = MSG_OOB;
            break;
        case STATUS_RECEIVE_PARTIAL_EXPEDITED:
            *lpdwFlags = MSG_PARTIAL | MSG_OOB;
            break;
        case STATUS_RECEIVE_PARTIAL:
            *lpdwFlags = MSG_PARTIAL;
            break;
        default:
            *lpdwFlags = 0;
            if (lpErrno)
                *lpErrno = MsafdCompletionError(IoStatusBlock->Status);
            break;
    }

    return Ret;
}

static
VOID
NTAPI
MsafdRecvAPC(
    _In_ PVOID ApcContext,
    _In_ PIO_STATUS_BLOCK IoStatusBlock,
    _In_ ULONG Reserved)
{
    PMSAFD_RECV_APC_CONTEXT Context = ApcContext;

    TRACE("MsafdRecvAPC(%p %lx %lx)\n", ApcContext, IoStatusBlock->Status, IoStatusBlock->Information);

    /* Re-enable Async Event */
    if (IoStatusBlock->Status == STATUS_RECEIVE_EXPEDITED ||
        IoStatusBlock->Status == STATUS_RECEIVE_PARTIAL_EXPEDITED)
    {
        SockReenableAsyncSelectEvent(Context->lpSocket, FD_OOB);
    }
    else
    {
        SockReenableAsyncSelectEvent(Context->lpSocket, FD_READ);
    }

    if (Context->lpCompletionRoutine)
        Context->lpCompletionRoutine(TranslateNtStatusError(IoStatusBlock->Status), IoStatusBlock->Information, (LPWSAOVERLAPPED)IoStatusBlock, 0);

    SockDereferenceSocket(Context->lpSocket);
    HeapFree(GlobalHeap, 0, ApcContext);
}

static
VOID
NTAPI
MsafdSendAPC(
    _In_ PVOID ApcContext,
    _In_ PIO_STATUS_BLOCK IoStatusBlock,
    _In_ ULONG Reserved)
{
    PMSAFD_SEND_APC_CONTEXT Context = ApcContext;

    TRACE("MsafdSendAPC(%p %lx %lx)\n", ApcContext, IoStatusBlock->Status, IoStatusBlock->Information);

    /* Re-enable Async Event */
    SockReenableAsyncSelectEvent(Context->lpSocket, FD_WRITE);

    if (Context->lpCompletionRoutine)
        Context->lpCompletionRoutine(TranslateNtStatusError(IoStatusBlock->Status), IoStatusBlock->Information, (LPWSAOVERLAPPED)IoStatusBlock, 0);

    SockDereferenceSocket(Context->lpSocket);

    /* Free IOCTL buffers */
    HeapFree(GlobalHeap, 0, ApcContext);
}

int
WSPAPI
WSPRecv(SOCKET Handle,
        LPWSABUF lpBuffers,
        DWORD dwBufferCount,
        LPDWORD lpNumberOfBytesRead,
        LPDWORD ReceiveFlags,
        LPWSAOVERLAPPED lpOverlapped,
        LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine,
        LPWSATHREADID lpThreadId,
        LPINT lpErrno)
{
    PIO_STATUS_BLOCK        IOSB;
    IO_STATUS_BLOCK         DummyIOSB;
    AFD_RECV_INFO           RecvInfo;
    NTSTATUS                Status;
    PMSAFD_RECV_APC_CONTEXT APCContext;
    PIO_APC_ROUTINE         APCFunction = NULL;
    HANDLE                  Event = NULL;
    HANDLE                  SockEvent;
    BOOLEAN                 SockEventShared, SockEventStale = FALSE;
    PSOCKET_INFORMATION     Socket;
    DWORD                   NumberOfBytesRead;

    TRACE("WSPRecv(%x)\n", Handle);

    /* Get the Socket Structure associate to this Socket*/
    Socket = GetSocketStructure(Handle);
    if (!Socket)
    {
        if (lpErrno)
            *lpErrno = WSAENOTSOCK;
        return SOCKET_ERROR;
    }
    if (!lpNumberOfBytesRead && !lpOverlapped)
    {
        if (lpErrno)
            *lpErrno = WSAEFAULT;
        return SOCKET_ERROR;
    }
    if (Socket->SharedData->OobInline && ReceiveFlags && (*ReceiveFlags & MSG_OOB) != 0)
    {
        if (lpErrno)
            *lpErrno = WSAEINVAL;
        return SOCKET_ERROR;
    }
    if (HasInvalidMsgWaitAllFlags(ReceiveFlags))
        return FailMsgWaitAllUnsupported(ReceiveFlags, lpErrno);
    if ((Socket->SharedData->ServiceFlags1 & XP1_CONNECTIONLESS) &&
        Socket->SharedData->State == SocketOpen)
    {
        return FailOpenConnectionlessReceive(ReceiveFlags, lpErrno);
    }
    if (IsMsgWaitAllUnsupported(Socket, ReceiveFlags))
        return FailMsgWaitAllUnsupported(ReceiveFlags, lpErrno);

    memset(&RecvInfo, 0, sizeof(RecvInfo));

    Status = MsafdAcquireEvent(&SockEvent, &SockEventShared);

    if (!NT_SUCCESS(Status))
    {
        return SOCKET_ERROR;
    }

    /* Set up the Receive Structure */
    RecvInfo.BufferArray = (PAFD_WSABUF)lpBuffers;
    RecvInfo.BufferCount = dwBufferCount;
    RecvInfo.TdiFlags = 0;
    RecvInfo.AfdFlags = Socket->SharedData->NonBlocking ? AFD_IMMEDIATE : 0;

    /* Set the TDI Flags */
    if (!ReceiveFlags || *ReceiveFlags == 0)
    {
        RecvInfo.TdiFlags |= TDI_RECEIVE_NORMAL;
    }
    else
    {
        if (*ReceiveFlags & MSG_OOB)
        {
            RecvInfo.TdiFlags |= TDI_RECEIVE_EXPEDITED;
        }

        if (*ReceiveFlags & MSG_PEEK)
        {
            RecvInfo.TdiFlags |= TDI_RECEIVE_PEEK;
        }

        if (*ReceiveFlags & MSG_PARTIAL)
        {
            RecvInfo.TdiFlags |= TDI_RECEIVE_PARTIAL;
        }

        if (*ReceiveFlags & MSG_WAITALL)
        {
            RecvInfo.AfdFlags |= AFD_WAITALL;
        }
    }

    /* Verify if we should use APC */
    if (!lpOverlapped)
    {
        /* Not using Overlapped structure, so use normal blocking on event */
        APCContext = NULL;
        APCFunction = NULL;
        Event = SockEvent;
        IOSB = &DummyIOSB;
    }
    else
    {
        /* Overlapped request for non overlapped opened socket */
        if ((Socket->SharedData->CreateFlags & SO_SYNCHRONOUS_NONALERT) != 0)
        {
            TRACE("Opened without flag WSA_FLAG_OVERLAPPED. Do nothing.\n");
            MsafdReleaseEvent(SockEvent, SockEventShared, FALSE);
            return MsafdReturnWithErrno(STATUS_SUCCESS, lpErrno, 0, lpNumberOfBytesRead);
        }

        IOSB = (PIO_STATUS_BLOCK)lpOverlapped;
        if (lpCompletionRoutine)
        {
            RecvInfo.AfdFlags |= AFD_SKIP_FIO;
            APCFunction = &MsafdRecvAPC;
            APCContext = HeapAlloc(GlobalHeap, 0, sizeof(*APCContext));
            if (!APCContext)
            {
                ERR("Not enough memory for APC Context\n");
                MsafdReleaseEvent(SockEvent, SockEventShared, FALSE);
                return MsafdReturnWithErrno(STATUS_INSUFFICIENT_RESOURCES, lpErrno, 0, lpNumberOfBytesRead);
            }
            APCContext->lpCompletionRoutine = lpCompletionRoutine;
            APCContext->lpOverlapped = lpOverlapped;
            APCContext->lpSocket = Socket;
            InterlockedIncrement(&Socket->RefCount);
            Event = NULL;
        }
        else
        {
            // .NET expects APCContext to be a pointer to lpOverlapped, because it adds some additional metadata past OVERLAPPED structure
            // Do not use APC when there is no completion context
            Event = lpOverlapped->hEvent;
            
            APCFunction = NULL;
            if (Event)
            {
                APCContext = NULL;
            }
            else
            {
                APCContext = (PMSAFD_RECV_APC_CONTEXT)lpOverlapped;
            }
        }

        RecvInfo.AfdFlags |= AFD_OVERLAPPED;
    }

    IOSB->Information = 0;
    IOSB->Status = STATUS_PENDING;

    /* Send IOCTL */
    Status = NtDeviceIoControlFile((HANDLE)Handle,
                                   Event,
                                   APCFunction,
                                   APCContext,
                                   IOSB,
                                   IOCTL_AFD_RECV,
                                   &RecvInfo,
                                   sizeof(RecvInfo),
                                   NULL,
                                   0);

    if (APCFunction && NT_ERROR(Status))
    {
        SockDereferenceSocket(Socket);
        HeapFree(GlobalHeap, 0, APCContext);
    }

    /* Wait for completion if not overlapped */
    if (!lpOverlapped && Status == STATUS_PENDING)
    {
        Status = MsafdWaitForCompletion(Socket, SockEvent, IOSB, Socket->SharedData->RecvTimeout);
    }
    else if (!lpOverlapped)
    {
        SockEventStale = TRUE;
    }

    MsafdReleaseEvent(SockEvent, SockEventShared, SockEventStale);

    if (Status == STATUS_PENDING)
    {
        TRACE("Leaving (Pending)\n");
        return MsafdReturnWithErrno(Status, lpErrno, 0, NULL);
    }

    NumberOfBytesRead = (DWORD)IOSB->Information;

    /* Return the Flags */
    if (ReceiveFlags)
    {
        switch (Status)
        {
            case STATUS_RECEIVE_EXPEDITED:
                *ReceiveFlags = MSG_OOB;
                break;
            case STATUS_RECEIVE_PARTIAL_EXPEDITED:
                *ReceiveFlags = MSG_PARTIAL | MSG_OOB;
                break;
            case STATUS_RECEIVE_PARTIAL:
                *ReceiveFlags = MSG_PARTIAL;
                break;
            default:
                *ReceiveFlags = 0;
                break;
        }
    }

    /* Re-enable Async Event */
    if (ReceiveFlags && (*ReceiveFlags & MSG_OOB))
    {
        SockReenableAsyncSelectEvent(Socket, FD_OOB);
    }
    else
    {
        SockReenableAsyncSelectEvent(Socket, FD_READ);
    }

    TRACE("Leaving (%lx %ld)\n", Status, NumberOfBytesRead);
    return MsafdReturnWithErrno(Status, lpErrno, NumberOfBytesRead, lpNumberOfBytesRead);
}

static
int
MsafdRecvFrom(SOCKET Handle,
              LPWSABUF lpBuffers,
              DWORD dwBufferCount,
              LPDWORD lpNumberOfBytesRead,
              LPDWORD ReceiveFlags,
              struct sockaddr *SocketAddress,
              int *SocketAddressLength,
              LPWSABUF Control,
              LPDWORD MsgFlags,
              LPWSAOVERLAPPED lpOverlapped,
              LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine,
              LPWSATHREADID lpThreadId,
              LPINT lpErrno )
{
    PIO_STATUS_BLOCK            IOSB;
    IO_STATUS_BLOCK             DummyIOSB;
    AFD_RECV_INFO_UDP           RecvInfo;
    AFD_RECV_MSG_INFO           MsgInfo;
    NTSTATUS                    Status;
    PMSAFD_RECV_APC_CONTEXT     APCContext;
    PIO_APC_ROUTINE             APCFunction = NULL;
    HANDLE                      Event = NULL;
    HANDLE                  SockEvent;
    BOOLEAN                 SockEventShared, SockEventStale = FALSE;
    PSOCKET_INFORMATION         Socket;
    DWORD                       NumberOfBytesRead;

    TRACE("WSPRecvFrom(%x)\n", Handle);

    /* Get the Socket Structure associate to this Socket*/
    Socket = GetSocketStructure(Handle);
    if (!Socket)
    {
        if (lpErrno)
            *lpErrno = WSAENOTSOCK;
        return SOCKET_ERROR;
    }
    if (!lpNumberOfBytesRead && !lpOverlapped)
    {
        if (lpErrno)
            *lpErrno = WSAEFAULT;
        return SOCKET_ERROR;
    }
    if (Socket->SharedData->OobInline && ReceiveFlags && (*ReceiveFlags & MSG_OOB) != 0)
    {
        if (lpErrno)
            *lpErrno = WSAEINVAL;
        return SOCKET_ERROR;
    }

    if (!(Socket->SharedData->ServiceFlags1 & XP1_CONNECTIONLESS))
    {
        /* Call WSPRecv for a non-datagram socket */
        return WSPRecv(Handle,
                       lpBuffers,
                       dwBufferCount,
                       lpNumberOfBytesRead,
                       ReceiveFlags,
                       lpOverlapped,
                       lpCompletionRoutine,
                       lpThreadId,
                       lpErrno);
    }

    if (Socket->SharedData->State == SocketOpen)
    {
        if (lpErrno)
            *lpErrno = WSAEINVAL;
        return SOCKET_ERROR;
    }
    if (IsMsgWaitAllUnsupported(Socket, ReceiveFlags))
        return FailMsgWaitAllUnsupported(ReceiveFlags, lpErrno);
    memset(&RecvInfo, 0, sizeof(RecvInfo));

    Status = MsafdAcquireEvent(&SockEvent, &SockEventShared);

    if( !NT_SUCCESS(Status) )
    {
        return SOCKET_ERROR;
    }

    /* Set up the Receive Structure */
    RecvInfo.BufferArray = (PAFD_WSABUF)lpBuffers;
    RecvInfo.BufferCount = dwBufferCount;
    RecvInfo.TdiFlags = 0;
    RecvInfo.AfdFlags = Socket->SharedData->NonBlocking ? AFD_IMMEDIATE : 0;
    RecvInfo.AddressLength = SocketAddressLength;
    RecvInfo.Address = SocketAddress;

    /* Set the TDI Flags */
    if (!ReceiveFlags || *ReceiveFlags == 0)
    {
        RecvInfo.TdiFlags |= TDI_RECEIVE_NORMAL;
    }
    else
    {
        if (*ReceiveFlags & MSG_OOB)
        {
            RecvInfo.TdiFlags |= TDI_RECEIVE_EXPEDITED;
        }

        if (*ReceiveFlags & MSG_PEEK)
        {
            RecvInfo.TdiFlags |= TDI_RECEIVE_PEEK;
        }

        if (*ReceiveFlags & MSG_PARTIAL)
        {
            RecvInfo.TdiFlags |= TDI_RECEIVE_PARTIAL;
        }
    }

    /* Verify if we should use APC */
    if (!lpOverlapped)
    {
        /* Not using Overlapped structure, so use normal blocking on event */
        APCContext = NULL;
        APCFunction = NULL;
        Event = SockEvent;
        IOSB = &DummyIOSB;
    }
    else
    {
        /* Overlapped request for non overlapped opened socket */
        if ((Socket->SharedData->CreateFlags & SO_SYNCHRONOUS_NONALERT) != 0)
        {
            TRACE("Opened without flag WSA_FLAG_OVERLAPPED. Do nothing.\n");
            MsafdReleaseEvent(SockEvent, SockEventShared, FALSE);
            return MsafdReturnWithErrno(STATUS_SUCCESS, lpErrno, 0, lpNumberOfBytesRead);
        }

        IOSB = (PIO_STATUS_BLOCK)lpOverlapped;
        if (lpCompletionRoutine)
        {
            RecvInfo.AfdFlags |= AFD_SKIP_FIO;
            APCFunction = &MsafdRecvAPC;
            APCContext = HeapAlloc(GlobalHeap, 0, sizeof(*APCContext));
            if (!APCContext)
            {
                ERR("Not enough memory for APC Context\n");
                MsafdReleaseEvent(SockEvent, SockEventShared, FALSE);
                return MsafdReturnWithErrno(STATUS_INSUFFICIENT_RESOURCES, lpErrno, 0, lpNumberOfBytesRead);
            }
            APCContext->lpCompletionRoutine = lpCompletionRoutine;
            APCContext->lpOverlapped = lpOverlapped;
            APCContext->lpSocket = Socket;
            InterlockedIncrement(&Socket->RefCount);
            Event = NULL;
        }
        else
        {
            // .NET expects APCContext to be a pointer to lpOverlapped, because it adds some additional metadata past OVERLAPPED structure
            // Do not use APC when there is no completion context
            Event = lpOverlapped->hEvent;
            
            APCFunction = NULL;
            if (Event)
            {
                APCContext = NULL;
            }
            else
            {
                APCContext = (PMSAFD_RECV_APC_CONTEXT)lpOverlapped;
            }
        }

        RecvInfo.AfdFlags |= AFD_OVERLAPPED;
    }

    IOSB->Information = 0;
    IOSB->Status = STATUS_PENDING;

    if (Control)
    {
        MsgInfo.Datagram = RecvInfo;
        MsgInfo.ControlBuffer = Control->buf;
        MsgInfo.ControlLength = &Control->len;
        MsgInfo.MsgFlags = MsgFlags;
    }

    /* Send IOCTL */
    Status = NtDeviceIoControlFile((HANDLE)Handle,
                                    Event,
                                    APCFunction,
                                    APCContext,
                                    IOSB,
                                    IOCTL_AFD_RECV_DATAGRAM,
                                    Control ? (PVOID)&MsgInfo : (PVOID)&RecvInfo,
                                    Control ? sizeof(MsgInfo) : sizeof(RecvInfo),
                                    NULL,
                                    0);

    if (APCFunction && NT_ERROR(Status))
    {
        SockDereferenceSocket(Socket);
        HeapFree(GlobalHeap, 0, APCContext);
    }

    /* Wait for completion if not overlapped */
    if (!lpOverlapped && Status == STATUS_PENDING)
    {
        Status = MsafdWaitForCompletion(Socket, SockEvent, IOSB, Socket->SharedData->RecvTimeout);
    }
    else if (!lpOverlapped)
    {
        SockEventStale = TRUE;
    }

    /* Return the Flags */
    if (ReceiveFlags)
    {
        switch (Status)
        {
            case STATUS_RECEIVE_EXPEDITED:
                *ReceiveFlags = MSG_OOB;
                break;
            case STATUS_RECEIVE_PARTIAL_EXPEDITED:
                *ReceiveFlags = MSG_PARTIAL | MSG_OOB;
                break;
            case STATUS_RECEIVE_PARTIAL:
                *ReceiveFlags = MSG_PARTIAL;
                break;
            default:
                *ReceiveFlags = 0;
                break;
        }
    }

    MsafdReleaseEvent(SockEvent, SockEventShared, SockEventStale);

    if (Status == STATUS_PENDING)
    {
        TRACE("Leaving (Pending)\n");
        *lpErrno = WSA_IO_PENDING;
        return MsafdReturnWithErrno(Status, lpErrno, 0, NULL);
    }

    NumberOfBytesRead = (DWORD)IOSB->Information;

    /* Re-enable Async Event */
    if (ReceiveFlags && (*ReceiveFlags & MSG_OOB))
    {
        SockReenableAsyncSelectEvent(Socket, FD_OOB);
    }
    else
    {
        SockReenableAsyncSelectEvent(Socket, FD_READ);
    }

    TRACE("Leaving (%lx %ld)\n", Status, NumberOfBytesRead);
    return MsafdReturnWithErrno(Status, lpErrno, NumberOfBytesRead, lpNumberOfBytesRead);
}

int
WSPAPI
WSPRecvFrom(SOCKET Handle,
            LPWSABUF lpBuffers,
            DWORD dwBufferCount,
            LPDWORD lpNumberOfBytesRead,
            LPDWORD ReceiveFlags,
            struct sockaddr *SocketAddress,
            int *SocketAddressLength,
            LPWSAOVERLAPPED lpOverlapped,
            LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine,
            LPWSATHREADID lpThreadId,
            LPINT lpErrno )
{
    return MsafdRecvFrom(Handle,
                         lpBuffers,
                         dwBufferCount,
                         lpNumberOfBytesRead,
                         ReceiveFlags,
                         SocketAddress,
                         SocketAddressLength,
                         NULL,
                         NULL,
                         lpOverlapped,
                         lpCompletionRoutine,
                         lpThreadId,
                         lpErrno);
}

INT
PASCAL
WSPRecvMsg(SOCKET Handle,
           LPWSAMSG lpMsg,
           LPDWORD lpdwNumberOfBytesRecvd,
           LPWSAOVERLAPPED lpOverlapped,
           LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine)
{
    PSOCKET_INFORMATION Socket = GetSocketStructure(Handle);
    DWORD ReceiveFlags;
    INT Errno = NO_ERROR;
    INT Result;

    if (!Socket)
    {
        WSASetLastError(WSAENOTSOCK);
        return SOCKET_ERROR;
    }
    if (!lpMsg)
    {
        WSASetLastError(WSAEFAULT);
        return SOCKET_ERROR;
    }
    if (!(Socket->SharedData->ServiceFlags1 & XP1_CONNECTIONLESS) ||
        Socket->SharedData->State == SocketOpen)
    {
        WSASetLastError(WSAEINVAL);
        return SOCKET_ERROR;
    }

    ReceiveFlags = lpMsg->dwFlags & MSG_PEEK;
    Result = MsafdRecvFrom(Handle,
                           lpMsg->lpBuffers,
                           lpMsg->dwBufferCount,
                           lpdwNumberOfBytesRecvd,
                           &ReceiveFlags,
                           lpMsg->name,
                           &lpMsg->namelen,
                           &lpMsg->Control,
                           &lpMsg->dwFlags,
                           lpOverlapped,
                           lpCompletionRoutine,
                           NULL,
                           &Errno);
    if (Result == SOCKET_ERROR)
        WSASetLastError(Errno);
    return Result;
}


static int
MsafdSendTo(SOCKET Handle,
            LPWSABUF lpBuffers,
            DWORD dwBufferCount,
            LPDWORD lpNumberOfBytesSent,
            DWORD iFlags,
            const struct sockaddr *SocketAddress,
            int SocketAddressLength,
            LPWSABUF Control,
            LPWSAOVERLAPPED lpOverlapped,
            LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine,
            LPWSATHREADID lpThreadId,
            LPINT lpErrno);

INT
MsafdSendMsg(SOCKET Handle,
             LPWSAMSG lpMsg,
             DWORD dwFlags,
             LPDWORD lpNumberOfBytesSent,
             LPWSAOVERLAPPED lpOverlapped,
             LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine,
             LPWSATHREADID lpThreadId,
             LPINT lpErrno)
{
    PSOCKET_INFORMATION Socket = GetSocketStructure(Handle);

    if (!Socket)
    {
        *lpErrno = WSAENOTSOCK;
        return SOCKET_ERROR;
    }
    if (!lpMsg)
    {
        *lpErrno = WSAEFAULT;
        return SOCKET_ERROR;
    }
    if (!(Socket->SharedData->ServiceFlags1 & XP1_CONNECTIONLESS))
    {
        *lpErrno = WSAEINVAL;
        return SOCKET_ERROR;
    }
    if (!lpMsg->Control.buf != !lpMsg->Control.len)
    {
        *lpErrno = WSAEFAULT;
        return SOCKET_ERROR;
    }
    if (!lpMsg->name && Socket->SharedData->State != SocketConnected)
    {
        *lpErrno = WSAEINVAL;
        return SOCKET_ERROR;
    }

    return MsafdSendTo(Handle,
                       lpMsg->lpBuffers,
                       lpMsg->dwBufferCount,
                       lpNumberOfBytesSent,
                       dwFlags,
                       lpMsg->name,
                       lpMsg->namelen,
                       lpMsg->Control.len ? &lpMsg->Control : NULL,
                       lpOverlapped,
                       lpCompletionRoutine,
                       lpThreadId,
                       lpErrno);
}

INT
PASCAL
WSPSendMsg(SOCKET Handle,
           LPWSAMSG lpMsg,
           DWORD dwFlags,
           LPDWORD lpNumberOfBytesSent,
           LPWSAOVERLAPPED lpOverlapped,
           LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine)
{
    INT Errno = NO_ERROR;
    INT Result;

    Result = MsafdSendMsg(Handle,
                          lpMsg,
                          dwFlags,
                          lpNumberOfBytesSent,
                          lpOverlapped,
                          lpCompletionRoutine,
                          NULL,
                          &Errno);
    if (Result == SOCKET_ERROR)
        WSASetLastError(Errno);
    return Result;
}


int
WSPAPI
WSPSend(SOCKET Handle,
        LPWSABUF lpBuffers,
        DWORD dwBufferCount,
        LPDWORD lpNumberOfBytesSent,
        DWORD iFlags,
        LPWSAOVERLAPPED lpOverlapped,
        LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine,
        LPWSATHREADID lpThreadId,
        LPINT lpErrno)
{
    PIO_STATUS_BLOCK        IOSB;
    IO_STATUS_BLOCK         DummyIOSB;
    AFD_SEND_INFO          SendInfo;
    NTSTATUS                Status;
    PMSAFD_SEND_APC_CONTEXT APCContext;
    PIO_APC_ROUTINE         APCFunction = NULL;
    HANDLE                  Event = NULL;
    HANDLE                  SockEvent;
    BOOLEAN                 SockEventShared, SockEventStale = FALSE;
    PSOCKET_INFORMATION     Socket;
    DWORD                   NumberOfBytesSent;
    DWORD                   SendLength = 0, i;
    
    TRACE("WSPSend(%x)\n", Handle);

    /* Get the Socket Structure associate to this Socket*/
    Socket = GetSocketStructure(Handle);
    if (!Socket)
    {
        if (lpErrno)
            *lpErrno = WSAENOTSOCK;
        return SOCKET_ERROR;
    }
    if (!lpNumberOfBytesSent && !lpOverlapped)
    {
        if (lpErrno)
            *lpErrno = WSAEFAULT;
        return SOCKET_ERROR;
    }

    memset(&SendInfo, 0, sizeof(SendInfo));

    Status = MsafdAcquireEvent(&SockEvent, &SockEventShared);

    if( !NT_SUCCESS(Status) )
    {
        return SOCKET_ERROR;
    }

    /* Set up the Send Structure */
    SendInfo.BufferArray = (PAFD_WSABUF)lpBuffers;
    SendInfo.BufferCount = dwBufferCount;
    SendInfo.TdiFlags = 0;
    SendInfo.AfdFlags = Socket->SharedData->NonBlocking ? AFD_IMMEDIATE : 0;

    /* Set the TDI Flags */
    if (iFlags)
    {
        if (iFlags & MSG_OOB)
        {
            SendInfo.TdiFlags |= TDI_SEND_EXPEDITED;
        }
        if (iFlags & MSG_PARTIAL)
        {
            SendInfo.TdiFlags |= TDI_SEND_PARTIAL;
        }
    }

    /* Verify if we should use APC */
    if (!lpOverlapped)
    {
        /* Not using Overlapped structure, so use normal blocking on event */
        APCContext = NULL;
        APCFunction = NULL;
        Event = SockEvent;
        IOSB = &DummyIOSB;
    }
    else
    {
        /* Overlapped request for non overlapped opened socket */
        if ((Socket->SharedData->CreateFlags & SO_SYNCHRONOUS_NONALERT) != 0)
        {
            TRACE("Opened without flag WSA_FLAG_OVERLAPPED. Do nothing.\n");
            MsafdReleaseEvent(SockEvent, SockEventShared, FALSE);
            return MsafdReturnWithErrno(STATUS_SUCCESS, lpErrno, 0, lpNumberOfBytesSent);
        }

        IOSB = (PIO_STATUS_BLOCK)lpOverlapped;
        if (lpCompletionRoutine)
        {
            SendInfo.AfdFlags |= AFD_SKIP_FIO;
            APCFunction = &MsafdSendAPC;
            APCContext = HeapAlloc(GlobalHeap, 0, sizeof(*APCContext));
            if (!APCContext)
            {
                ERR("Not enough memory for APC Context\n");
                MsafdReleaseEvent(SockEvent, SockEventShared, FALSE);
                return MsafdReturnWithErrno(STATUS_INSUFFICIENT_RESOURCES, lpErrno, 0, lpNumberOfBytesSent);
            }
            APCContext->lpCompletionRoutine = lpCompletionRoutine;
            APCContext->lpOverlapped = lpOverlapped;
            APCContext->lpSocket = Socket;
            InterlockedIncrement(&Socket->RefCount);
            APCContext->lpRemoteAddress = NULL;
            Event = NULL;
        }
        else
        {
            // .NET expects APCContext to be a pointer to lpOverlapped, because it adds some additional metadata past OVERLAPPED structure
            // Do not use APC when there is no completion context
            Event = lpOverlapped->hEvent;
            
            APCFunction = NULL;
            if (Event)
            {
                APCContext = NULL;
            }
            else
            {
                APCContext = (PMSAFD_SEND_APC_CONTEXT)lpOverlapped;
            }
        }
        
        Event = lpOverlapped->hEvent;
        // APCContext is unsupported when using event
        if (Event)
        {
            if (lpCompletionRoutine)
                HeapFree(GetProcessHeap(), 0, APCContext);
            APCContext = NULL;
        }

        SendInfo.AfdFlags |= AFD_OVERLAPPED;
    }

    IOSB->Information = 0;
    IOSB->Status = STATUS_PENDING;

    /* Send IOCTL */
    Status = NtDeviceIoControlFile((HANDLE)Handle,
                                    Event,
                                    APCFunction,
                                    APCContext,
                                    IOSB,
                                    IOCTL_AFD_SEND,
                                    &SendInfo,
                                    sizeof(SendInfo),
                                    NULL,
                                    0);

    if (APCFunction && NT_ERROR(Status))
    {
        SockDereferenceSocket(Socket);
        HeapFree(GlobalHeap, 0, APCContext);
    }

    /* Wait for completion if not overlapped */
    if (!lpOverlapped && Status == STATUS_PENDING)
    {
        Status = MsafdWaitForCompletion(Socket, SockEvent, IOSB, Socket->SharedData->SendTimeout);
    }
    else if (!lpOverlapped)
    {
        SockEventStale = TRUE;
    }

    MsafdReleaseEvent(SockEvent, SockEventShared, SockEventStale);

    if (Status == STATUS_PENDING)
    {
        TRACE("Leaving (Pending)\n");
        return MsafdReturnWithErrno(Status, lpErrno, 0, NULL);
    }

    NumberOfBytesSent = (DWORD)IOSB->Information;

    if (NT_SUCCESS(Status))
    {
        for (i = 0; i < dwBufferCount; i++)
            SendLength += lpBuffers[i].len;
    }

    /* Re-enable Async Event */
    if (Status == STATUS_CANT_WAIT || (NT_SUCCESS(Status) && NumberOfBytesSent < SendLength))
        SockReenableAsyncSelectEvent(Socket, FD_WRITE);

    TRACE("Leaving (%lx %ld)\n", Status, NumberOfBytesSent);
    return MsafdReturnWithErrno(Status, lpErrno, NumberOfBytesSent, lpNumberOfBytesSent);
}

static int
MsafdSendTo(SOCKET Handle,
            LPWSABUF lpBuffers,
            DWORD dwBufferCount,
            LPDWORD lpNumberOfBytesSent,
            DWORD iFlags,
            const struct sockaddr *SocketAddress,
            int SocketAddressLength,
            LPWSABUF Control,
            LPWSAOVERLAPPED lpOverlapped,
            LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine,
            LPWSATHREADID lpThreadId,
            LPINT lpErrno)
{
    PIO_STATUS_BLOCK        IOSB;
    IO_STATUS_BLOCK         DummyIOSB;
    AFD_SEND_INFO_UDP       SendInfo;
    NTSTATUS                Status;
    PMSAFD_SEND_APC_CONTEXT APCContext;
    PIO_APC_ROUTINE         APCFunction = NULL;
    HANDLE                  Event = NULL;
    PTRANSPORT_ADDRESS      RemoteAddress;
    HANDLE                  SockEvent;
    BOOLEAN                 SockEventShared, SockEventStale = FALSE;
    PSOCKET_INFORMATION     Socket;
    DWORD                   NumberOfBytesSent;
    UCHAR                   Buffer[128];

    TRACE("WSPSendTo(%x)\n", Handle);

    /* Get the Socket Structure associate to this Socket */
    Socket = GetSocketStructure(Handle);
    if (!Socket)
    {
        if (lpErrno)
            *lpErrno = WSAENOTSOCK;
        return SOCKET_ERROR;
    }

    if (!(Socket->SharedData->ServiceFlags1 & XP1_CONNECTIONLESS) || (!SocketAddress && !Control))
    {
        /* Use WSPSend for connection-oriented sockets */
        return WSPSend(Handle,
                       lpBuffers,
                       dwBufferCount,
                       lpNumberOfBytesSent,
                       iFlags,
                       lpOverlapped,
                       lpCompletionRoutine,
                       lpThreadId,
                       lpErrno);
    }

    /* Bind us First */
    if (Socket->SharedData->State == SocketOpen)
    {
        INT BindAddressLength;
        PSOCKADDR BindAddress;
        INT BindError;

        /* Get the Wildcard Address */
        BindAddressLength = Socket->HelperData->MaxWSAddressLength;
        BindAddress = HeapAlloc(GlobalHeap, 0, BindAddressLength);
        if (!BindAddress)
        {
            MsafdReturnWithErrno(STATUS_INSUFFICIENT_RESOURCES, lpErrno, 0, NULL);
            return SOCKET_ERROR;
        }

        Socket->HelperData->WSHGetWildcardSockaddr(Socket->HelperContext,
                                                   BindAddress,
                                                   &BindAddressLength);
        /* Bind it */
        BindError = WSPBind(Handle, BindAddress, BindAddressLength, lpErrno);
        HeapFree(GlobalHeap, 0, BindAddress);
        if (BindError == SOCKET_ERROR)
        {
            if (*lpErrno == WSAEACCES)
                *lpErrno = WSAEINVAL;
            return SOCKET_ERROR;
        }
    }

    if (!lpNumberOfBytesSent && !lpOverlapped)
    {
        if (lpErrno)
            *lpErrno = WSAEFAULT;
        return SOCKET_ERROR;
    }

    if (SocketAddress && SocketAddressLength > 128 - sizeof(TRANSPORT_ADDRESS)) {
        *lpErrno = WSAEFAULT;
        return SOCKET_ERROR;
    }

    Status = MsafdAcquireEvent(&SockEvent, &SockEventShared);

    if (!NT_SUCCESS(Status))
    {
        return SOCKET_ERROR;
    }

    RemoteAddress = NULL;
    if (SocketAddress)
    {
        /* Fill TDI address */
        RemoteAddress = (PTRANSPORT_ADDRESS)Buffer;
        RemoteAddress->TAAddressCount = 1;
        RemoteAddress->Address[0].AddressLength = SocketAddressLength - sizeof(SocketAddress->sa_family);
        RtlCopyMemory(&RemoteAddress->Address[0].AddressType, SocketAddress, SocketAddressLength);
    }

    /* Set up Structure */
    RtlZeroMemory(&SendInfo, sizeof(SendInfo));
    SendInfo.BufferArray = (PAFD_WSABUF)lpBuffers;
    SendInfo.AfdFlags = Socket->SharedData->NonBlocking ? AFD_IMMEDIATE : 0;
    SendInfo.BufferCount = dwBufferCount;
    SendInfo.TdiConnection.RemoteAddress = RemoteAddress;
    SendInfo.TdiConnection.RemoteAddressLength = RemoteAddress ? Socket->HelperData->MaxTDIAddressLength : 0;
    SendInfo.TdiConnection.Options = Control ? Control->buf : NULL;
    SendInfo.TdiConnection.OptionsLength = Control ? (LONG)Control->len : 0;

    /* Verify if we should use APC */
    if (!lpOverlapped)
    {
        /* Not using Overlapped structure, so use normal blocking on event */
        APCContext = NULL;
        APCFunction = NULL;
        Event = SockEvent;
        IOSB = &DummyIOSB;
    }
    else
    {
        /* Overlapped request for non overlapped opened socket */
        if ((Socket->SharedData->CreateFlags & SO_SYNCHRONOUS_NONALERT) != 0)
        {
            TRACE("Opened without flag WSA_FLAG_OVERLAPPED. Do nothing.\n");
            MsafdReleaseEvent(SockEvent, SockEventShared, FALSE);
            return MsafdReturnWithErrno(STATUS_SUCCESS, lpErrno, 0, lpNumberOfBytesSent);
        }

        IOSB = (PIO_STATUS_BLOCK)lpOverlapped;
        if (lpCompletionRoutine)
        {
            SendInfo.AfdFlags |= AFD_SKIP_FIO;
            APCFunction = &MsafdSendAPC;
            APCContext = HeapAlloc(GlobalHeap, 0, sizeof(*APCContext));
            if (!APCContext)
            {
                ERR("Not enough memory for APC Context\n");
                MsafdReleaseEvent(SockEvent, SockEventShared, FALSE);
                return MsafdReturnWithErrno(STATUS_INSUFFICIENT_RESOURCES, lpErrno, 0, lpNumberOfBytesSent);
            }
            APCContext->lpCompletionRoutine = lpCompletionRoutine;
            APCContext->lpOverlapped = lpOverlapped;
            APCContext->lpSocket = Socket;
            InterlockedIncrement(&Socket->RefCount);
            APCContext->lpRemoteAddress = RemoteAddress;
            Event = NULL;
        }
        else
        {
            // .NET expects APCContext to be a pointer to lpOverlapped, because it adds some additional metadata past OVERLAPPED structure
            // Do not use APC when there is no completion context
            Event = lpOverlapped->hEvent;
            
            APCFunction = NULL;
            if (Event)
            {
                APCContext = NULL;
            }
            else
            {
                APCContext = (PMSAFD_SEND_APC_CONTEXT)lpOverlapped;
            }
        }

        SendInfo.AfdFlags |= AFD_OVERLAPPED;
    }

    IOSB->Information = 0;
    IOSB->Status = STATUS_PENDING;

    /* Send IOCTL */
    Status = NtDeviceIoControlFile((HANDLE)Handle,
                                   Event,
                                   APCFunction,
                                   APCContext,
                                   IOSB,
                                   IOCTL_AFD_SEND_DATAGRAM,
                                   &SendInfo,
                                   sizeof(SendInfo),
                                   NULL,
                                   0);

    if (APCFunction && NT_ERROR(Status))
    {
        SockDereferenceSocket(Socket);
        HeapFree(GlobalHeap, 0, APCContext);
    }

    /* Wait for completion if not overlapped */
    if (!lpOverlapped && Status == STATUS_PENDING)
    {
        Status = MsafdWaitForCompletion(Socket, SockEvent, IOSB, Socket->SharedData->SendTimeout);
    }
    else if (!lpOverlapped)
    {
        SockEventStale = TRUE;
    }

    MsafdReleaseEvent(SockEvent, SockEventShared, SockEventStale);

    if (Status == STATUS_PENDING)
    {
        TRACE("Leaving (Pending)\n");
        return MsafdReturnWithErrno(Status, lpErrno, 0, NULL);
    }

    NumberOfBytesSent = (DWORD)IOSB->Information;

    /* Re-enable Async Event */
    SockReenableAsyncSelectEvent(Socket, FD_WRITE);

    TRACE("Leaving (%lx %ld)\n", Status, NumberOfBytesSent);
    return MsafdReturnWithErrno(Status, lpErrno, NumberOfBytesSent, lpNumberOfBytesSent);
}

int
WSPAPI
WSPSendTo(SOCKET Handle,
          LPWSABUF lpBuffers,
          DWORD dwBufferCount,
          LPDWORD lpNumberOfBytesSent,
          DWORD iFlags,
          const struct sockaddr *SocketAddress,
          int SocketAddressLength,
          LPWSAOVERLAPPED lpOverlapped,
          LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine,
          LPWSATHREADID lpThreadId,
          LPINT lpErrno)
{
    return MsafdSendTo(Handle,
                       lpBuffers,
                       dwBufferCount,
                       lpNumberOfBytesSent,
                       iFlags,
                       SocketAddress,
                       SocketAddressLength,
                       NULL,
                       lpOverlapped,
                       lpCompletionRoutine,
                       lpThreadId,
                       lpErrno);
}

INT
WSPAPI
WSPRecvDisconnect(IN  SOCKET s,
                  OUT LPWSABUF lpInboundDisconnectData,
                  OUT LPINT lpErrno)
{
    UNIMPLEMENTED;
    return 0;
}



INT
WSPAPI
WSPSendDisconnect(IN  SOCKET s,
                  IN  LPWSABUF lpOutboundDisconnectData,
                  OUT LPINT lpErrno)
{
    UNIMPLEMENTED;
    return 0;
}

/* EOF */
