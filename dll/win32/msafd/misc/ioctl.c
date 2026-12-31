/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The control codes of a socket and how an overlapped one completes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "provider.h"
#include <mstcpip.h>

typedef struct _IOCTL_REQUEST
{
    DWORD Code;
    PVOID Input;
    DWORD InputLength;
    PVOID Output;
    DWORD OutputLength;
    DWORD Returned;
    LPWSAOVERLAPPED Overlapped;
    LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine;
    /* The request ended here, so an overlapped one still has to complete */
    BOOL NeedsCompletion;
} IOCTL_REQUEST, *PIOCTL_REQUEST;

typedef struct _ADDRESS_LIST_ANSWER
{
    SOCKET_ADDRESS_LIST List;
    SOCKADDR_STORAGE Name;
} ADDRESS_LIST_ANSWER;

static const struct
{
    GUID Id;
    PVOID Function;
} ExtensionFunctions[] =
{
    { WSAID_ACCEPTEX, WSPAcceptEx },
    { WSAID_CONNECTEX, WSPConnectEx },
    { WSAID_DISCONNECTEX, WSPDisconnectEx },
    { WSAID_GETACCEPTEXSOCKADDRS, WSPGetAcceptExSockaddrs },
    { WSAID_TRANSMITFILE, WSPTransmitFile },
    { WSAID_TRANSMITPACKETS, WSPTransmitPackets },
    { WSAID_WSARECVMSG, WSPRecvMsg },
    { WSAID_WSASENDMSG, WSPSendMsg },
};

static VOID
NTAPI
CallRoutine(
    _In_ PVOID Context,
    _In_ PIO_STATUS_BLOCK Iosb,
    _In_ ULONG Reserved)
{
    LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine = (LPWSAOVERLAPPED_COMPLETION_ROUTINE)Context;

    UNREFERENCED_PARAMETER(Reserved);
    Routine(MsafdRoutineError(Iosb->Status), (DWORD)Iosb->Information, (LPWSAOVERLAPPED)Iosb, 0);
}

/* The driver sets the event, queues the routine or posts the packet. Bit 0 of the event forbids the packet */
static INT
CallDriverOverlapped(
    _In_ PSOCKET_INFORMATION Socket,
    _In_ ULONG Code,
    _In_reads_bytes_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Inout_ LPWSAOVERLAPPED Overlapped,
    _In_opt_ LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine)
{
    PIO_STATUS_BLOCK Iosb = (PIO_STATUS_BLOCK)Overlapped;
    PIO_APC_ROUTINE Apc = NULL;
    HANDLE Event = NULL;
    PVOID Context = NULL;

    if (Routine)
    {
        Apc = CallRoutine;
        Context = (PVOID)Routine;
    }
    else
    {
        Event = (HANDLE)((ULONG_PTR)Overlapped->hEvent & ~(ULONG_PTR)1);
        if (Event == Overlapped->hEvent)
            Context = Overlapped;
    }
    Iosb->Status = STATUS_PENDING;
    Iosb->Information = 0;
    return TranslateNtStatusError(NtDeviceIoControlFile((HANDLE)Socket->Handle, Event, Apc, Context, Iosb, Code, Input, InputLength,
                                                        NULL, 0));
}

/* The driver has no request that does nothing: setting the present mode once more is one */
static INT
CompleteRequest(
    _In_ PSOCKET_INFORMATION Socket,
    _In_ PIOCTL_REQUEST Request)
{
    AFD_INFO Info = { AFD_INFO_BLOCKING_MODE };

    Info.Information.Boolean = Socket->SharedData->NonBlocking;
    return CallDriverOverlapped(Socket, IOCTL_AFD_SET_INFO, &Info, sizeof(Info), Request->Overlapped, Request->Routine);
}

static INT
ReturnAnswer(
    _Inout_ PIOCTL_REQUEST Request,
    _In_reads_bytes_(Length) const VOID *Data,
    _In_ DWORD Length)
{
    INT Error;

    if (!Request->Output || Request->OutputLength < Length)
        return WSAEFAULT;
    Error = MsafdCopy(Request->Output, Data, Length);
    if (Error == NO_ERROR)
        Request->Returned = Length;
    return Error;
}

static INT
SetBlockingMode(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _In_ PIOCTL_REQUEST Request)
{
    ULONG NonBlocking;
    INT Error;

    if (!Request->Input || Request->InputLength < sizeof(NonBlocking))
        return WSAEFAULT;
    Error = MsafdCopy(&NonBlocking, Request->Input, sizeof(NonBlocking));
    if (Error != NO_ERROR)
        return Error;
    if (!NonBlocking && (Socket->SharedData->AsyncEvents || Socket->NetworkEvents))
        return WSAEINVAL;

    Error = MsafdSetInformation(Call, Socket, AFD_INFO_BLOCKING_MODE, NonBlocking != 0);
    if (Error == NO_ERROR)
        Socket->SharedData->NonBlocking = NonBlocking != 0;
    return Error;
}

static INT
GetReadableBytes(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _Inout_ PIOCTL_REQUEST Request)
{
    LARGE_INTEGER Value;
    INT Error;

    if (!Request->Output || Request->OutputLength < sizeof(Value.LowPart))
        return WSAEFAULT;
    Error = MsafdGetInformation(Call, Socket, AFD_INFO_RECEIVE_CONTENT_SIZE, &Value);
    return Error == NO_ERROR ? ReturnAnswer(Request, &Value.LowPart, sizeof(Value.LowPart)) : Error;
}

/* Urgent data that waits outside of the stream means that the mark is still ahead */
static INT
IsAtMark(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _Inout_ PIOCTL_REQUEST Request)
{
    AFD_RECV_INFO Peek = { 0 };
    WSABUF Buffer;
    CHAR Byte;
    BOOL AtMark = TRUE;

    if (!Request->Output || Request->OutputLength < sizeof(AtMark))
        return WSAEFAULT;
    if (MsafdIsConnectionless(Socket) || Socket->SharedData->SocketType != SOCK_STREAM)
        return WSAEINVAL;
    if (!Socket->SharedData->OobInline)
    {
        Buffer.buf = &Byte;
        Buffer.len = sizeof(Byte);
        Peek.BufferArray = (PAFD_WSABUF)&Buffer;
        Peek.BufferCount = 1;
        Peek.AfdFlags = AFD_IMMEDIATE;
        Peek.TdiFlags = TDI_RECEIVE_EXPEDITED | TDI_RECEIVE_PEEK;
        AtMark = MsafdCallDriver(Call, Socket->Handle, IOCTL_AFD_RECV, &Peek, sizeof(Peek), NULL, 0, NULL) != STATUS_RECEIVE_EXPEDITED;
    }
    return ReturnAnswer(Request, &AtMark, sizeof(AtMark));
}

static INT
GetExtension(
    _Inout_ PIOCTL_REQUEST Request)
{
    ULONG Index;
    GUID Id;

    if (!Request->Input || Request->InputLength < sizeof(Id) || !Request->Output || Request->OutputLength < sizeof(PVOID) ||
        MsafdCopy(&Id, Request->Input, sizeof(Id)) != NO_ERROR)
        return WSAEFAULT;
    for (Index = 0; Index < RTL_NUMBER_OF(ExtensionFunctions); Index++)
        if (IsEqualGUID(&Id, &ExtensionFunctions[Index].Id))
            return ReturnAnswer(Request, &ExtensionFunctions[Index].Function, sizeof(PVOID));
    return WSAEINVAL;
}

/* TODO: registered I/O. Only a complete query for its functions says that they are missing */
static INT
GetExtensionTable(
    _In_ PIOCTL_REQUEST Request)
{
    static const GUID RegisteredIo = WSAID_MULTIPLE_RIO;
    GUID Id;

    if (!Request->Input || Request->InputLength < sizeof(Id) || !Request->Output ||
        Request->OutputLength < sizeof(RIO_EXTENSION_FUNCTION_TABLE))
        return WSAEINVAL;
    if (MsafdCopy(&Id, Request->Input, sizeof(Id)) != NO_ERROR)
        return WSAEFAULT;
    return IsEqualGUID(&Id, &RegisteredIo) ? WSAEOPNOTSUPP : WSAEINVAL;
}

/* The code succeeds with the error of the message as its answer, so there has to be room for it before anything is sent */
static INT
SendMessageRequest(
    _In_ PSOCKET_INFORMATION Socket,
    _Inout_ PIOCTL_REQUEST Request)
{
    INT Error, Answer = NO_ERROR;
    WSASENDMSG Send;

    /* The request inside carries its own overlapped structure */
    Request->NeedsCompletion = FALSE;
    if (!Request->Input || Request->InputLength < sizeof(Send))
        return WSAEFAULT;
    Error = MsafdCopy(&Send, Request->Input, sizeof(Send));
    if (Error == NO_ERROR)
        Error = ReturnAnswer(Request, &Answer, sizeof(Answer));
    if (Error != NO_ERROR)
        return Error;
    Answer = MsafdSendMessage(Socket->Handle, Send.lpMsg, Send.dwFlags, Send.lpNumberOfBytesSent, Send.lpOverlapped,
                              Send.lpCompletionRoutine);
    return ReturnAnswer(Request, &Answer, sizeof(Answer));
}

/* There is no other provider below this one */
static INT
GetBaseHandle(
    _In_ PSOCKET_INFORMATION Socket,
    _Inout_ PIOCTL_REQUEST Request)
{
    if (Request->Overlapped)
        return WSAEOPNOTSUPP;
    return ReturnAnswer(Request, &Socket->Handle, sizeof(Socket->Handle));
}

/* The completion of the driver is the completion of the request */
static INT
PassToDriver(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _Inout_ PIOCTL_REQUEST Request,
    _In_ ULONG Code,
    _In_ ULONG Flags)
{
    Request->NeedsCompletion = FALSE;
    if (Request->Overlapped)
        return CallDriverOverlapped(Socket, Code, &Flags, sizeof(Flags), Request->Overlapped, Request->Routine);
    return TranslateNtStatusError(MsafdCallDriver(Call, Socket->Handle, Code, &Flags, sizeof(Flags), NULL, 0, NULL));
}

static INT
SetFastPath(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _Inout_ PIOCTL_REQUEST Request)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;
    BOOLEAN Enable;

    if ((Shared->AddressFamily != AF_INET && Shared->AddressFamily != AF_INET6) || Shared->SocketType != SOCK_STREAM ||
        Shared->Protocol != IPPROTO_TCP || Shared->State == SocketConnected)
        return WSAEOPNOTSUPP;
    if (!Request->InputLength || MsafdCopy(&Enable, Request->Input, sizeof(Enable)) != NO_ERROR)
        return WSAEFAULT;
    return PassToDriver(Call, Socket, Request, SIO_LOOPBACK_FAST_PATH, Enable != 0);
}

static INT
WaitForAddressChange(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _Inout_ PIOCTL_REQUEST Request)
{
    BOOLEAN Immediate = !Request->Overlapped && Socket->SharedData->NonBlocking;

    if (Request->InputLength || Request->OutputLength)
        return WSAEINVAL;
    return PassToDriver(Call, Socket, Request, IOCTL_AFD_ADDRESS_LIST_CHANGE, Immediate ? AFD_IMMEDIATE : 0);
}

/* FIXME: the addresses of all interfaces belong here, only the one of the socket is known */
static INT
GetAddressList(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _Inout_ PIOCTL_REQUEST Request)
{
    INT Error, Length = Socket->SharedData->SizeOfLocalAddress;
    ADDRESS_LIST_ANSWER List;

    RtlZeroMemory(&List, sizeof(List));
    List.Name.ss_family = (ADDRESS_FAMILY)Socket->SharedData->AddressFamily;
    if (Request->Output && Request->OutputLength && Request->OutputLength < sizeof(List.List.iAddressCount))
        return WSAEINVAL;
    if (Socket->SharedData->State != SocketOpen)
    {
        Error = MsafdQueryName(Call, Socket, FALSE, &List.Name, &Length);
        if (Error != NO_ERROR)
            return Error;
    }
    if (List.Name.ss_family == AF_INET || List.Name.ss_family == AF_INET6)
        ((PSOCKADDR_IN)&List.Name)->sin_port = 0;

    List.List.iAddressCount = 1;
    List.List.Address[0].iSockaddrLength = Length;
    List.List.Address[0].lpSockaddr = (LPSOCKADDR)((PUCHAR)Request->Output + FIELD_OFFSET(ADDRESS_LIST_ANSWER, Name));
    Length += FIELD_OFFSET(ADDRESS_LIST_ANSWER, Name);
    Error = ReturnAnswer(Request, &List, Length);
    Request->Returned = Length;
    return Error;
}

/* No traffic control stands behind a socket, so its flows are not specified */
static INT
GetQuality(
    _Inout_ PIOCTL_REQUEST Request)
{
    static const FLOWSPEC Flow = { QOS_NOT_SPECIFIED, QOS_NOT_SPECIFIED, QOS_NOT_SPECIFIED, QOS_NOT_SPECIFIED, QOS_NOT_SPECIFIED,
                                   SERVICETYPE_BESTEFFORT, QOS_NOT_SPECIFIED, QOS_NOT_SPECIFIED };
    QOS Quality = { Flow, Flow };
    INT Error = ReturnAnswer(Request, &Quality, sizeof(Quality));

    Request->Returned = sizeof(Quality);
    return Error;
}

static INT
PassToHelper(
    _In_ PSOCKET_INFORMATION Socket,
    _Inout_ PIOCTL_REQUEST Request)
{
    return Socket->HelperData->WSHIoctl(Socket->HelperContext, Socket->Handle, Socket->TdiAddressHandle, Socket->TdiConnectionHandle,
                                        Request->Code, Request->Input, Request->InputLength, Request->Output, Request->OutputLength,
                                        &Request->Returned, Request->Overlapped, Request->Routine, &Request->NeedsCompletion);
}

static INT
Control(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _Inout_ PIOCTL_REQUEST Request)
{
    switch (Request->Code)
    {
        case FIONBIO:
            return SetBlockingMode(Call, Socket, Request);
        case FIONREAD:
            return GetReadableBytes(Call, Socket, Request);
        case SIOCATMARK:
            return IsAtMark(Call, Socket, Request);
        case SIO_GET_EXTENSION_FUNCTION_POINTER:
            return GetExtension(Request);
        case SIO_GET_MULTIPLE_EXTENSION_FUNCTION_POINTER:
            return GetExtensionTable(Request);
        case SIO_EXT_SENDMSG:
            return SendMessageRequest(Socket, Request);
        case SIO_BASE_HANDLE:
        case SIO_BSP_HANDLE:
        case SIO_BSP_HANDLE_SELECT:
        case SIO_BSP_HANDLE_POLL:
            return GetBaseHandle(Socket, Request);
        case SIO_LOOPBACK_FAST_PATH:
            return SetFastPath(Call, Socket, Request);
        case SIO_ADDRESS_LIST_CHANGE:
            return WaitForAddressChange(Call, Socket, Request);
        case SIO_ADDRESS_LIST_QUERY:
            return GetAddressList(Call, Socket, Request);
        case SIO_GET_QOS:
            return GetQuality(Request);
        case SIO_TCP_INITIAL_RTO:
            if (Socket->SharedData->SocketType == SOCK_STREAM && Socket->SharedData->State != SocketOpen &&
                MsafdDriverConnected(Call, Socket))
                return WSAEINVAL;
            break;
    }
    return PassToHelper(Socket, Request);
}

INT
WSPAPI
WSPIoctl(
    _In_ SOCKET Handle,
    _In_ DWORD dwIoControlCode,
    _In_reads_bytes_opt_(cbInBuffer) LPVOID lpvInBuffer,
    _In_ DWORD cbInBuffer,
    _Out_writes_bytes_to_opt_(cbOutBuffer, *lpcbBytesReturned) LPVOID lpvOutBuffer,
    _In_ DWORD cbOutBuffer,
    _Out_ LPDWORD lpcbBytesReturned,
    _Inout_opt_ LPWSAOVERLAPPED lpOverlapped,
    _In_opt_ LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine,
    _In_opt_ LPWSATHREADID lpThreadId,
    _Out_ LPINT lpErrno)
{
    IOCTL_REQUEST Request = { dwIoControlCode, lpvInBuffer, cbInBuffer, lpvOutBuffer, cbOutBuffer, 0, lpOverlapped,
                              lpCompletionRoutine, TRUE };
    PSOCKET_INFORMATION Socket = GetSocketStructure(Handle);
    MSAFD_CALL Call;
    INT Error;

    UNREFERENCED_PARAMETER(lpThreadId);
    if (!Socket)
        return MsafdReturn(WSAENOTSOCK, lpErrno);
    if (!lpcbBytesReturned)
        return MsafdReturn(WSAEFAULT, lpErrno);
    Error = MsafdBeginCall(&Call);
    if (Error != NO_ERROR)
        return MsafdReturn(Error, lpErrno);

    Error = Control(&Call, Socket, &Request);
    MsafdEndCall(&Call);
    if (MsafdCopy(lpcbBytesReturned, &Request.Returned, sizeof(Request.Returned)) != NO_ERROR && Error == NO_ERROR)
        Error = WSAEFAULT;
    if (Error == NO_ERROR && lpOverlapped && Request.NeedsCompletion && (Socket->SharedData->CreateFlags & WSA_FLAG_OVERLAPPED))
        Error = CompleteRequest(Socket, &Request);
    return MsafdReturn(Error, lpErrno);
}
