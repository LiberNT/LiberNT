/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The extension functions that send files and packets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "provider.h"

C_ASSERT(TF_DISCONNECT == AFD_TF_DISCONNECT);
C_ASSERT(TF_REUSE_SOCKET == AFD_TF_REUSE_SOCKET);

BOOL
WSPAPI
WSPTransmitFile(
    IN SOCKET hSocket,
    IN HANDLE hFile,
    IN DWORD nNumberOfBytesToWrite,
    IN DWORD nNumberOfBytesPerSend,
    IN LPOVERLAPPED lpOverlapped,
    IN LPTRANSMIT_FILE_BUFFERS lpTransmitBuffers,
    IN DWORD dwFlags)
{
    IO_STATUS_BLOCK DummyIOSB;
    PIO_STATUS_BLOCK IOSB = &DummyIOSB;
    FILE_POSITION_INFORMATION Position;
    AFD_TRANSMIT_FILE_INFO TransmitInfo;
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

    if (Socket->SharedData->State != SocketConnected)
    {
        SetLastError(WSAENOTCONN);
        return FALSE;
    }

    RtlZeroMemory(&TransmitInfo, sizeof(TransmitInfo));
    TransmitInfo.FileHandle = (ULONG_PTR)hFile;
    TransmitInfo.WriteLength = nNumberOfBytesToWrite;
    TransmitInfo.SendPacketLength = nNumberOfBytesPerSend;
    TransmitInfo.Flags = dwFlags & (TF_DISCONNECT | TF_REUSE_SOCKET);
    if (lpTransmitBuffers)
    {
        TransmitInfo.Head = (ULONG_PTR)lpTransmitBuffers->Head;
        TransmitInfo.HeadLength = lpTransmitBuffers->HeadLength;
        TransmitInfo.Tail = (ULONG_PTR)lpTransmitBuffers->Tail;
        TransmitInfo.TailLength = lpTransmitBuffers->TailLength;
    }

    if (lpOverlapped)
    {
        TransmitInfo.Offset.LowPart = lpOverlapped->Offset;
        TransmitInfo.Offset.HighPart = lpOverlapped->OffsetHigh;
        IOSB = (PIO_STATUS_BLOCK)lpOverlapped;
        Event = lpOverlapped->hEvent;
        if (!((ULONG_PTR)Event & 1))
            ApcContext = lpOverlapped;
    }
    else
    {
        if (hFile &&
            NT_SUCCESS(NtQueryInformationFile(hFile, &DummyIOSB, &Position, sizeof(Position), FilePositionInformation)))
        {
            TransmitInfo.Offset = Position.CurrentByteOffset;
        }

        Status = NtCreateEvent(&Event, EVENT_ALL_ACCESS, NULL, SynchronizationEvent, FALSE);
        if (!NT_SUCCESS(Status))
        {
            SetLastError(TranslateNtStatusError(Status));
            return FALSE;
        }
    }

    /* TODO: TF_REUSE_SOCKET does not yet return the socket to a state AcceptEx and ConnectEx accept */
    if (dwFlags & TF_DISCONNECT)
        Socket->SharedData->SendShutdown = TRUE;

    IOSB->Status = STATUS_PENDING;
    IOSB->Information = 0;

    Status = NtDeviceIoControlFile((HANDLE)hSocket,
                                   Event,
                                   NULL,
                                   ApcContext,
                                   IOSB,
                                   IOCTL_AFD_TRANSMIT_FILE,
                                   &TransmitInfo,
                                   sizeof(TransmitInfo),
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

    if (Status == STATUS_ACCESS_DENIED || Status == STATUS_END_OF_FILE || Status == STATUS_INVALID_PARAMETER)
        SetLastError(RtlNtStatusToDosError(Status));
    else
        SetLastError(TranslateNtStatusError(Status));
    return Status == STATUS_SUCCESS;
}

C_ASSERT(TP_ELEMENT_MEMORY == AFD_TP_ELEMENT_MEMORY);
C_ASSERT(TP_ELEMENT_FILE == AFD_TP_ELEMENT_FILE);
C_ASSERT(TP_ELEMENT_EOP == AFD_TP_ELEMENT_EOP);
C_ASSERT(TP_DISCONNECT == AFD_TF_DISCONNECT);
C_ASSERT(TP_REUSE_SOCKET == AFD_TF_REUSE_SOCKET);

BOOL
WSPAPI
WSPTransmitPackets(
    IN SOCKET hSocket,
    IN LPTRANSMIT_PACKETS_ELEMENT lpPacketArray,
    IN DWORD nElementCount,
    IN DWORD nSendSize,
    IN LPOVERLAPPED lpOverlapped,
    IN DWORD dwFlags)
{
    IO_STATUS_BLOCK DummyIOSB;
    PIO_STATUS_BLOCK IOSB = &DummyIOSB;
    AFD_TRANSMIT_PACKETS_INFO TransmitInfo;
    PAFD_TRANSMIT_PACKET_ELEMENT_INFO Elements = NULL;
    PSOCKET_INFORMATION Socket;
    HANDLE Event = NULL;
    PVOID ApcContext = NULL;
    NTSTATUS Status;
    DWORD i;

    /* The synchronous path can wait while another thread closes the socket.
     * GetSocketStructure also adopts inherited sockets on first use. */
    Socket = SockFindAndReferenceSocket(hSocket);
    if (!Socket && GetSocketStructure(hSocket))
        Socket = SockFindAndReferenceSocket(hSocket);
    if (!Socket)
    {
        SetLastError(WSAENOTSOCK);
        return FALSE;
    }

    if (!(Socket->SharedData->ServiceFlags1 & XP1_CONNECTIONLESS) &&
        Socket->SharedData->State != SocketConnected)
    {
        SockDereferenceSocket(Socket);
        SetLastError(WSAENOTCONN);
        return FALSE;
    }

    if (!lpPacketArray || !nElementCount || nElementCount > 256)
    {
        SockDereferenceSocket(Socket);
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Elements = RtlAllocateHeap(RtlGetProcessHeap(), 0, nElementCount * sizeof(*Elements));
    if (!Elements)
    {
        SockDereferenceSocket(Socket);
        SetLastError(WSAENOBUFS);
        return FALSE;
    }

    /* Convert the caller's array into the canonical fixed-width form: msafd has the
     * caller's bitness, so the kernel never parses bitness-dependent layouts. */
    for (i = 0; i < nElementCount; i++)
    {
        /* TP_ELEMENT_FILE is the documented default when neither type bit is set */
        Elements[i].Length = lpPacketArray[i].cLength;
        if (lpPacketArray[i].dwElFlags & TP_ELEMENT_MEMORY)
        {
            Elements[i].Flags = lpPacketArray[i].dwElFlags;
            Elements[i].FileOffset.QuadPart = 0;
            Elements[i].Address = (ULONG_PTR)lpPacketArray[i].pBuffer;
        }
        else
        {
            Elements[i].Flags = lpPacketArray[i].dwElFlags | TP_ELEMENT_FILE;
            Elements[i].FileOffset = lpPacketArray[i].nFileOffset;
            Elements[i].Address = (ULONG_PTR)lpPacketArray[i].hFile;
        }
    }

    RtlZeroMemory(&TransmitInfo, sizeof(TransmitInfo));
    TransmitInfo.Elements = (ULONG_PTR)Elements;
    TransmitInfo.ElementCount = nElementCount;
    TransmitInfo.SendPacketLength = nSendSize;
    TransmitInfo.Flags = dwFlags & (TP_DISCONNECT | TP_REUSE_SOCKET);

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
            RtlFreeHeap(RtlGetProcessHeap(), 0, Elements);
            SockDereferenceSocket(Socket);
            SetLastError(TranslateNtStatusError(Status));
            return FALSE;
        }
    }

    IOSB->Status = STATUS_PENDING;
    IOSB->Information = 0;

    Status = NtDeviceIoControlFile((HANDLE)hSocket,
                                   Event,
                                   NULL,
                                   ApcContext,
                                   IOSB,
                                   IOCTL_AFD_TRANSMIT_PACKETS,
                                   &TransmitInfo,
                                   sizeof(TransmitInfo),
                                   NULL,
                                   0);

    RtlFreeHeap(RtlGetProcessHeap(), 0, Elements);

    if (!lpOverlapped)
    {
        if (Status == STATUS_PENDING)
        {
            MsafdWaitForAlert(Event);
            Status = IOSB->Status;
        }
        NtClose(Event);
    }

    /* AFD performs the disconnect after the final send. A rejected request
     * or an outstanding overlapped operation has not confirmed shutdown. */
    if (Status == STATUS_SUCCESS && (dwFlags & TP_DISCONNECT))
        Socket->SharedData->SendShutdown = TRUE;

    SockDereferenceSocket(Socket);

    /* TODO: TP_REUSE_SOCKET still needs AcceptEx/ConnectEx reuse support. */
    if (lpOverlapped && Status == STATUS_SUCCESS)
    {
        Status = STATUS_PENDING;
    }

    if (Status == STATUS_ACCESS_DENIED || Status == STATUS_END_OF_FILE || Status == STATUS_INVALID_PARAMETER)
        SetLastError(RtlNtStatusToDosError(Status));
    else
        SetLastError(TranslateNtStatusError(Status));
    return Status == STATUS_SUCCESS;
}
