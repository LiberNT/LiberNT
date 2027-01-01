/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The extension functions that send files and packets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "provider.h"

C_ASSERT(TF_DISCONNECT == AFD_TF_DISCONNECT);
C_ASSERT(TF_REUSE_SOCKET == AFD_TF_REUSE_SOCKET);
C_ASSERT(TP_DISCONNECT == AFD_TF_DISCONNECT);
C_ASSERT(TP_REUSE_SOCKET == AFD_TF_REUSE_SOCKET);
C_ASSERT(TP_ELEMENT_MEMORY == AFD_TP_ELEMENT_MEMORY);
C_ASSERT(TP_ELEMENT_FILE == AFD_TP_ELEMENT_FILE);
C_ASSERT(TP_ELEMENT_EOP == AFD_TP_ELEMENT_EOP);

#define MAX_PACKET_ELEMENTS 256

/* These three come from the file or the request rather than from the connection. An overlapped request is told at its end */
static INT
TransmitError(
    _In_ NTSTATUS Status,
    _In_opt_ LPOVERLAPPED Overlapped)
{
    if (Overlapped && Status == STATUS_SUCCESS)
        return WSA_IO_PENDING;
    if (Status == STATUS_ACCESS_DENIED || Status == STATUS_END_OF_FILE || Status == STATUS_INVALID_PARAMETER)
        return (INT)RtlNtStatusToDosError(Status);
    return TranslateNtStatusError(Status);
}

/* An overlapped request has the place in the file with it, any other goes on where the file is */
static VOID
FindFileOffset(
    _In_opt_ HANDLE File,
    _In_opt_ const OVERLAPPED *Overlapped,
    _Out_ PLARGE_INTEGER Offset)
{
    FILE_POSITION_INFORMATION Position;
    IO_STATUS_BLOCK Iosb;

    Offset->QuadPart = 0;
    if (Overlapped)
    {
        Offset->LowPart = Overlapped->Offset;
        Offset->HighPart = (LONG)Overlapped->OffsetHigh;
    }
    else if (File && NT_SUCCESS(NtQueryInformationFile(File, &Iosb, &Position, sizeof(Position), FilePositionInformation)))
    {
        *Offset = Position.CurrentByteOffset;
    }
}

BOOL
WSPAPI
WSPTransmitFile(
    _In_ SOCKET hSocket,
    _In_opt_ HANDLE hFile,
    _In_ DWORD nNumberOfBytesToWrite,
    _In_ DWORD nNumberOfBytesPerSend,
    _Inout_opt_ LPOVERLAPPED lpOverlapped,
    _In_opt_ LPTRANSMIT_FILE_BUFFERS lpTransmitBuffers,
    _In_ DWORD dwFlags)
{
    PSOCKET_INFORMATION Socket = MsafdReferenceSocket(hSocket);
    AFD_TRANSMIT_FILE_INFO Request = { 0 };
    INT Error = WSAENOTCONN;
    NTSTATUS Status;

    if (!Socket)
        return MsafdRefuse(WSAENOTSOCK);

    if (Socket->SharedData->State == SocketConnected)
    {
        FindFileOffset(hFile, lpOverlapped, &Request.Offset);
        Request.FileHandle = (ULONG_PTR)hFile;
        Request.WriteLength = nNumberOfBytesToWrite;
        Request.SendPacketLength = nNumberOfBytesPerSend;
        Request.Flags = dwFlags & (TF_DISCONNECT | TF_REUSE_SOCKET);
        if (lpTransmitBuffers)
        {
            Request.Head = (ULONG_PTR)lpTransmitBuffers->Head;
            Request.HeadLength = lpTransmitBuffers->HeadLength;
            Request.Tail = (ULONG_PTR)lpTransmitBuffers->Tail;
            Request.TailLength = lpTransmitBuffers->TailLength;
        }

        /* TODO: TF_REUSE_SOCKET does not yet return the socket to a state AcceptEx and ConnectEx accept */
        Status = MsafdStartOrWait(hSocket, lpOverlapped, IOCTL_AFD_TRANSMIT_FILE, &Request, sizeof(Request));
        if (NT_SUCCESS(Status) && (dwFlags & TF_DISCONNECT))
            Socket->SharedData->SendShutdown = TRUE;
        Error = TransmitError(Status, lpOverlapped);
    }
    SockDereferenceSocket(Socket);
    SetLastError(Error);
    return Error == NO_ERROR;
}

/* The driver gets them in one form from programs of any size. An element that names neither memory nor a file is a file */
static PAFD_TRANSMIT_PACKET_ELEMENT_INFO
CopyElements(
    _In_reads_(Count) const TRANSMIT_PACKETS_ELEMENT *Source,
    _In_ DWORD Count)
{
    PAFD_TRANSMIT_PACKET_ELEMENT_INFO Elements;
    DWORD Index;

    Elements = HeapAlloc(GlobalHeap, HEAP_ZERO_MEMORY, Count * sizeof(*Elements));
    for (Index = 0; Elements && Index < Count; Index++)
    {
        Elements[Index].Flags = Source[Index].dwElFlags;
        Elements[Index].Length = Source[Index].cLength;
        if (Source[Index].dwElFlags & TP_ELEMENT_MEMORY)
        {
            Elements[Index].Address = (ULONG_PTR)Source[Index].pBuffer;
            continue;
        }
        Elements[Index].Flags |= TP_ELEMENT_FILE;
        Elements[Index].FileOffset = Source[Index].nFileOffset;
        Elements[Index].Address = (ULONG_PTR)Source[Index].hFile;
    }
    return Elements;
}

BOOL
WSPAPI
WSPTransmitPackets(
    _In_ SOCKET hSocket,
    _In_reads_opt_(nElementCount) LPTRANSMIT_PACKETS_ELEMENT lpPacketArray,
    _In_ DWORD nElementCount,
    _In_ DWORD nSendSize,
    _Inout_opt_ LPOVERLAPPED lpOverlapped,
    _In_ DWORD dwFlags)
{
    PSOCKET_INFORMATION Socket = MsafdReferenceSocket(hSocket);
    PAFD_TRANSMIT_PACKET_ELEMENT_INFO Elements = NULL;
    AFD_TRANSMIT_PACKETS_INFO Request = { 0 };
    INT Error = NO_ERROR;
    NTSTATUS Status;

    if (!Socket)
        return MsafdRefuse(WSAENOTSOCK);

    if (!MsafdIsConnectionless(Socket) && Socket->SharedData->State != SocketConnected)
        Error = WSAENOTCONN;
    else if (!lpPacketArray || nElementCount - 1 >= MAX_PACKET_ELEMENTS)
        Error = ERROR_INVALID_PARAMETER;
    else
        Elements = CopyElements(lpPacketArray, nElementCount);
    if (Error == NO_ERROR && !Elements)
        Error = WSAENOBUFS;

    if (Error == NO_ERROR)
    {
        Request.Elements = (ULONG_PTR)Elements;
        Request.ElementCount = nElementCount;
        Request.SendPacketLength = nSendSize;
        Request.Flags = dwFlags & (TP_DISCONNECT | TP_REUSE_SOCKET);

        /* TODO: TP_REUSE_SOCKET does not yet return the socket to a state AcceptEx and ConnectEx accept */
        Status = MsafdStartOrWait(hSocket, lpOverlapped, IOCTL_AFD_TRANSMIT_PACKETS, &Request, sizeof(Request));
        HeapFree(GlobalHeap, 0, Elements);

        /* The driver ends the connection after the last packet, a request that is not through may still fail before that */
        if (Status == STATUS_SUCCESS && (dwFlags & TP_DISCONNECT))
            Socket->SharedData->SendShutdown = TRUE;
        Error = TransmitError(Status, lpOverlapped);
    }
    SockDereferenceSocket(Socket);
    SetLastError(Error);
    return Error == NO_ERROR;
}
