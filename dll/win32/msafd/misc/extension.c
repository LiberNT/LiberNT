/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The extension functions that accept a connection into a given socket and end one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "provider.h"

/* The driver compares every length with the buffer. The sum here may have overflowed, and then one of them does not fit */
BOOL
WSPAPI
WSPAcceptEx(
    _In_ SOCKET sListenSocket,
    _In_ SOCKET sAcceptSocket,
    _Out_ PVOID lpOutputBuffer,
    _In_ DWORD dwReceiveDataLength,
    _In_ DWORD dwLocalAddressLength,
    _In_ DWORD dwRemoteAddressLength,
    _Out_ LPDWORD lpdwBytesReceived,
    _Inout_ LPOVERLAPPED lpOverlapped)
{
    AFD_SUPER_ACCEPT_INFO Request = { (HANDLE)sAcceptSocket, dwReceiveDataLength, dwLocalAddressLength, dwRemoteAddressLength };
    PSOCKET_INFORMATION Accepted;
    NTSTATUS Status;

    if (!lpOverlapped)
        return MsafdRefuse(ERROR_INVALID_PARAMETER);

    Accepted = SockFindAndReferenceSocket(sAcceptSocket);
    if (Accepted)
    {
        if (Accepted->SharedData->State == SocketOpen)
            Accepted->SharedData->ContextUpdatePending = TRUE;
        SockDereferenceSocket(Accepted);
    }

    /* The driver takes the buffer of the program as the input of this request */
    Status = MsafdStartOverlapped(sListenSocket, lpOverlapped, IOCTL_AFD_SUPER_ACCEPT, lpOutputBuffer,
                                  dwReceiveDataLength + dwLocalAddressLength + dwRemoteAddressLength, &Request, sizeof(Request));
    if (Status == STATUS_SUCCESS && lpdwBytesReceived)
        *lpdwBytesReceived = (DWORD)lpOverlapped->InternalHigh;
    SetLastError(MsafdCompletionError(Status));
    return Status == STATUS_SUCCESS;
}

/* An address starts with its area, and the last two bytes of the area are its length */
static VOID
FindAddress(
    _In_ PUCHAR Area,
    _In_ DWORD AreaLength,
    _Out_ struct sockaddr **Address,
    _Out_ LPINT AddressLength)
{
    USHORT Length;

    if (AreaLength < sizeof(Length))
        return;
    RtlCopyMemory(&Length, Area + AreaLength - sizeof(Length), sizeof(Length));
    *Address = (struct sockaddr *)Area;
    *AddressLength = Length;
}

VOID
WSPAPI
WSPGetAcceptExSockaddrs(
    _In_ PVOID lpOutputBuffer,
    _In_ DWORD dwReceiveDataLength,
    _In_ DWORD dwLocalAddressLength,
    _In_ DWORD dwRemoteAddressLength,
    _Out_ struct sockaddr **LocalSockaddr,
    _Out_ LPINT LocalSockaddrLength,
    _Out_ struct sockaddr **RemoteSockaddr,
    _Out_ LPINT RemoteSockaddrLength)
{
    PUCHAR Local = (PUCHAR)lpOutputBuffer + dwReceiveDataLength;

    FindAddress(Local, dwLocalAddressLength, LocalSockaddr, LocalSockaddrLength);
    FindAddress(Local + dwLocalAddressLength, dwRemoteAddressLength, RemoteSockaddr, RemoteSockaddrLength);
}

static INT
CheckDisconnect(
    _In_opt_ PSOCKET_INFORMATION Socket,
    _In_ DWORD Flags,
    _In_ DWORD Reserved)
{
    if (!Socket)
        return WSAENOTSOCK;
    if (Reserved || (Flags & ~TF_REUSE_SOCKET))
        return WSAEINVAL;
    return Socket->SharedData->State == SocketConnected ? NO_ERROR : WSAENOTCONN;
}

BOOL
WSPAPI
WSPDisconnectEx(
    _In_ SOCKET hSocket,
    _Inout_opt_ LPOVERLAPPED lpOverlapped,
    _In_ DWORD dwFlags,
    _In_ DWORD dwReserved)
{
    AFD_DISCONNECT_INFO Request = { AFD_DISCONNECT_SEND, { .QuadPart = -1000000 } };
    PSOCKET_INFORMATION Socket = MsafdReferenceSocket(hSocket);
    INT Error = CheckDisconnect(Socket, dwFlags, dwReserved);
    NTSTATUS Status;

    /* TODO: TF_REUSE_SOCKET does not yet return the socket to a state AcceptEx and ConnectEx accept */
    if (Error == NO_ERROR)
    {
        Status = MsafdStartOrWait(hSocket, lpOverlapped, IOCTL_AFD_DISCONNECT, &Request, sizeof(Request));
        if (NT_SUCCESS(Status))
            Socket->SharedData->SendShutdown = TRUE;
        Error = lpOverlapped && Status == STATUS_SUCCESS ? WSA_IO_PENDING : TranslateNtStatusError(Status);
    }
    if (Socket)
        SockDereferenceSocket(Socket);
    SetLastError(Error);
    return Error == NO_ERROR;
}
