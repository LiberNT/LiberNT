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
    ULONG_PTR Event;
    NTSTATUS Status;

    if (!lpOverlapped)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    /* The lowest bit of the event keeps the end of the request away from a completion port */
    Event = (ULONG_PTR)lpOverlapped->hEvent;
    lpOverlapped->Internal = STATUS_PENDING;
    Status = NtDeviceIoControlFile((HANDLE)sListenSocket, (HANDLE)(Event & ~(ULONG_PTR)1), NULL, Event & 1 ? NULL : lpOverlapped,
                                   (PIO_STATUS_BLOCK)lpOverlapped, IOCTL_AFD_SUPER_ACCEPT, lpOutputBuffer,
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

BOOL
WSPAPI
WSPDisconnectEx(
    IN SOCKET hSocket,
    IN LPOVERLAPPED lpOverlapped,
    IN DWORD dwFlags,
    IN DWORD reserved)
{
    IO_STATUS_BLOCK DummyIOSB;
    PIO_STATUS_BLOCK IOSB = &DummyIOSB;
    AFD_DISCONNECT_INFO DisconnectInfo;
    PSOCKET_INFORMATION Socket;
    HANDLE Event = NULL;
    PVOID ApcContext = NULL;
    NTSTATUS Status;

    Socket = GetSocketStructure(hSocket);
    if (!Socket)
    {
        SetLastError(WSAENOTSOCK);
        return FALSE;
    }

    if (reserved || (dwFlags & ~TF_REUSE_SOCKET))
    {
        SetLastError(WSAEINVAL);
        return FALSE;
    }

    if (Socket->SharedData->State != SocketConnected)
    {
        SetLastError(WSAENOTCONN);
        return FALSE;
    }

    /* TODO: TF_REUSE_SOCKET does not yet return the socket to a state AcceptEx and ConnectEx accept */
    DisconnectInfo.DisconnectType = AFD_DISCONNECT_SEND;
    DisconnectInfo.Timeout.QuadPart = -1000000LL;

    if (lpOverlapped)
    {
        IOSB = (PIO_STATUS_BLOCK)lpOverlapped;
        Event = lpOverlapped->hEvent;
        if (!((ULONG_PTR)Event & 1))
            ApcContext = lpOverlapped;
    }
    else
    {
        Status = NtCreateEvent(&Event, EVENT_ALL_ACCESS, NULL, SynchronizationEvent, FALSE);
        if (!NT_SUCCESS(Status))
        {
            SetLastError(TranslateNtStatusError(Status));
            return FALSE;
        }
    }

    IOSB->Status = STATUS_PENDING;
    IOSB->Information = 0;
    Socket->SharedData->SendShutdown = TRUE;

    Status = NtDeviceIoControlFile((HANDLE)hSocket,
                                   Event,
                                   NULL,
                                   ApcContext,
                                   IOSB,
                                   IOCTL_AFD_DISCONNECT,
                                   &DisconnectInfo,
                                   sizeof(DisconnectInfo),
                                   NULL,
                                   0);

    if (!lpOverlapped)
    {
        if (Status == STATUS_PENDING)
        {
            MsafdWaitForAlert(Event);
            Status = IOSB->Status;
        }
        NtClose(Event);
    }
    else if (Status == STATUS_SUCCESS)
    {
        Status = STATUS_PENDING;
    }

    SetLastError(TranslateNtStatusError(Status));
    return Status == STATUS_SUCCESS;
}
