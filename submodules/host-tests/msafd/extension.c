/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The extension functions: what they ask the driver for, how they end, and the addresses of an accept
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "submodules/host-tests/msafd/provider.h"

#define USER_EVENT ((HANDLE)0x5550)

static UCHAR Buffer[256];

/* The library adds the lengths as they are. The driver has each of them and finds the one that does not fit */
static VOID AcceptRequests(VOID)
{
    static const DWORD Lengths[][4] = { { 0, 0x20, 0x20, 0x40 }, { 0x80, 0x10, 0x20, 0xB0 }, { 0, 0, 0, 0 },
                                        { 0xFFFFFFF0, 0x20, 0x20, 0x30 }, { 0x80000000, 0x80000000, 0x20, 0x20 } };
    SOCKET Listener = ListeningSocket(), New = NewSocket();
    PAFD_SUPER_ACCEPT_INFO Request;
    OVERLAPPED Overlapped;
    DWORD Bytes;
    CALL *Call;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Lengths) * 2; i++)
    {
        const DWORD *Length = Lengths[i / 2];

        Forget();
        memset(&Overlapped, 0, sizeof(Overlapped));
        Overlapped.hEvent = (HANDLE)((ULONG_PTR)USER_EVENT + i % 2);
        Sim.Packets = 0;
        Bytes = 77;
        HOST_CHECK(WSPAcceptEx(Listener, New, Buffer, Length[0], Length[1], Length[2], &Bytes, &Overlapped) == TRUE && Bytes == 5);
        Call = Find(IOCTL_AFD_SUPER_ACCEPT);
        HOST_CHECK(Sim.CallCount == 1 && Call != NULL);
        if (!Call)
            continue;
        Request = (PAFD_SUPER_ACCEPT_INFO)Call->Input;
        HOST_CHECK(Call->File == (HANDLE)Listener && Call->InputLength == Length[3] && Call->OutputLength == sizeof(*Request));
        HOST_CHECK(Request->AcceptHandle == (HANDLE)New && Request->ReceiveDataLength == Length[0]);
        HOST_CHECK(Request->LocalAddressLength == Length[1] && Request->RemoteAddressLength == Length[2]);
        HOST_CHECK(Call->Iosb == (PIO_STATUS_BLOCK)&Overlapped && Sim.Packets == !(i % 2));
    }
    HOST_CHECK(WSPAcceptEx(Listener, New, Buffer, 0, 0x20, 0x20, NULL, &Overlapped) == TRUE);
    Close(New);
    Close(Listener);
    NothingLeft();
}

static VOID AcceptErrors(VOID)
{
    static const struct { NTSTATUS Status; ULONG Error; } Answers[] = {
        { STATUS_PENDING, WSA_IO_PENDING }, { STATUS_BUFFER_TOO_SMALL, WSAEFAULT }, { STATUS_ACCESS_VIOLATION, WSAEFAULT },
        { STATUS_INVALID_PARAMETER, WSAEINVAL }, { STATUS_INVALID_HANDLE, WSAENOTSOCK }, { STATUS_OBJECT_TYPE_MISMATCH, WSAENOTSOCK },
        { STATUS_NO_MEMORY, WSAENOBUFS } };
    SOCKET Listener = ListeningSocket(), Event = (SOCKET)NewHandle(EventHandle);
    OVERLAPPED Overlapped;
    DWORD Bytes = 77;
    BOOL Result;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Answers); i++)
    {
        memset(&Overlapped, 0, sizeof(Overlapped));
        Refuse(IOCTL_AFD_SUPER_ACCEPT, Answers[i].Status, 1);
        Result = WSPAcceptEx(Listener, Event, Buffer, 0, 0x20, 0x20, &Bytes, &Overlapped);
        HOST_CHECK_MSG(!Result && Sim.LastError == Answers[i].Error, "status %x: error %u", Answers[i].Status, Sim.LastError);
        HOST_CHECK(Bytes == 77 && Overlapped.Internal == STATUS_PENDING);
    }

    /* Whatever else is wrong, a missing overlapped structure is told first, and all the rest is for the driver */
    Forget();
    HOST_CHECK(!WSPAcceptEx(0x4444, 0x4444, NULL, 0, 0, 0, NULL, NULL) && Sim.LastError == ERROR_INVALID_PARAMETER && !Sim.CallCount);
    HOST_CHECK(!WSPAcceptEx(0x4444, 0x4444, NULL, 0, 0, 0, NULL, &Overlapped) && Sim.LastError == WSAENOTSOCK && Sim.CallCount == 1);
    NtClose((HANDLE)Event);
    Close(Listener);
    NothingLeft();
}

/* Every address begins with its area and has its length in the last two bytes */
static VOID AcceptAddresses(VOID)
{
    static const DWORD Lengths[][2] = { { 22, 22 }, { 32, 34 }, { 0, 25 }, { 1, 32 }, { 33, 0 } };
    struct sockaddr *Local, *Remote, *const Untouched = (struct sockaddr *)0x10;
    INT LocalLength, RemoteLength;
    ULONG i, Receive;

    for (i = 0; i < ARRAYSIZE(Lengths) * 2; i++)
    {
        const DWORD *Length = Lengths[i / 2];
        const USHORT LocalSize = 16, RemoteSize = 14;
        UCHAR *Block, *Area;

        /* Nothing beyond the areas may be read */
        Receive = i % 2 ? 7 : 0;
        Block = malloc(Receive + Length[0] + Length[1]);
        Area = Block + Receive;
        memset(Block, 0xEE, Receive + Length[0] + Length[1]);
        if (Length[0] >= 2)
            memcpy(Area + Length[0] - 2, &LocalSize, 2);
        if (Length[1] >= 2)
            memcpy(Area + Length[0] + Length[1] - 2, &RemoteSize, 2);
        Local = Remote = Untouched;
        LocalLength = RemoteLength = 77;
        WSPGetAcceptExSockaddrs(Block, Receive, Length[0], Length[1], &Local, &LocalLength, &Remote, &RemoteLength);
        if (Length[0] >= 2)
        {
            HOST_CHECK((UCHAR *)Local == Area && LocalLength == 16);
        }
        else
        {
            HOST_CHECK(Local == Untouched && LocalLength == 77);
        }
        if (Length[1] >= 2)
        {
            HOST_CHECK((UCHAR *)Remote == Area + Length[0] && RemoteLength == 14);
        }
        else
        {
            HOST_CHECK(Remote == Untouched && RemoteLength == 77);
        }
        free(Block);
    }
}

static VOID Disconnects(VOID)
{
    SOCKET Socket = ConnectedSocket(), Other = NewSocket();
    PAFD_DISCONNECT_INFO Request;
    OVERLAPPED Overlapped = { 0 };

    HOST_CHECK(!WSPDisconnectEx(0x4444, NULL, 0, 0) && Sim.LastError == WSAENOTSOCK);
    Forget();
    HOST_CHECK(!WSPDisconnectEx(Socket, NULL, 0, 1) && Sim.LastError == WSAEINVAL);
    HOST_CHECK(!WSPDisconnectEx(Socket, NULL, 4, 0) && Sim.LastError == WSAEINVAL);
    HOST_CHECK(!WSPDisconnectEx(Other, NULL, 0, 0) && Sim.LastError == WSAENOTCONN);
    HOST_CHECK(!Sim.CallCount && !SharedOf(Socket)->SendShutdown);
    Refuse(IOCTL_AFD_DISCONNECT, STATUS_INVALID_CONNECTION, 1);
    HOST_CHECK(!WSPDisconnectEx(Socket, NULL, 0, 0) && Sim.LastError == WSAENOTCONN && !SharedOf(Socket)->SendShutdown);

    Sim.Pend = TRUE;
    HOST_CHECK(WSPDisconnectEx(Socket, NULL, TF_REUSE_SOCKET, 0) && Sim.LastError == NO_ERROR && SharedOf(Socket)->SendShutdown);
    Request = (PAFD_DISCONNECT_INFO)Find(IOCTL_AFD_DISCONNECT)->Input;
    HOST_CHECK(Request->DisconnectType == AFD_DISCONNECT_SEND && Request->Timeout.QuadPart == -1000000);
    Sim.Pend = FALSE;
    Overlapped.hEvent = USER_EVENT;
    HOST_CHECK(!WSPDisconnectEx(Socket, &Overlapped, 0, 0) && Sim.LastError == WSA_IO_PENDING);
    HOST_CHECK(Sim.LastPacket == &Overlapped && Find(IOCTL_AFD_DISCONNECT)->Event == USER_EVENT);
    Refuse(IOCTL_AFD_DISCONNECT, STATUS_INVALID_CONNECTION, 1);
    HOST_CHECK(!WSPDisconnectEx(Socket, NULL, 0, 0) && Sim.LastError == WSAENOTCONN);
    RunOutOfEvents();
    HOST_CHECK(!WSPDisconnectEx(Socket, NULL, 0, 0) && Sim.LastError == WSAENOBUFS);
    Sim.FailEvents = FALSE;
    Close(Other);
    Close(Socket);
    NothingLeft();
}

static VOID FileTransfers(VOID)
{
    SOCKET Socket = ConnectedSocket(), Other = NewSocket();
    HANDLE File = NewHandle(OtherHandle);
    TRANSMIT_FILE_BUFFERS Parts = { Buffer, 3, Buffer + 3, 4 };
    OVERLAPPED Overlapped = { 0 };
    PAFD_TRANSMIT_FILE_INFO Request;

    HOST_CHECK(!WSPTransmitFile(0x4444, File, 0, 0, NULL, NULL, 0) && Sim.LastError == WSAENOTSOCK);
    Forget();
    HOST_CHECK(!WSPTransmitFile(Other, File, 0, 0, NULL, NULL, 0) && Sim.LastError == WSAENOTCONN && !Sim.CallCount);

    Sim.Pend = TRUE;
    HOST_CHECK(WSPTransmitFile(Socket, File, 100, 10, NULL, &Parts, TF_WRITE_BEHIND) && Sim.LastError == NO_ERROR);
    Request = (PAFD_TRANSMIT_FILE_INFO)Find(IOCTL_AFD_TRANSMIT_FILE)->Input;
    HOST_CHECK(Request->FileHandle == (ULONG_PTR)File && Request->WriteLength == 100 && Request->SendPacketLength == 10 && !Request->Flags);
    HOST_CHECK(Request->Head == (ULONG_PTR)Buffer && Request->HeadLength == 3);
    HOST_CHECK(Request->Tail == (ULONG_PTR)Buffer + 3 && Request->TailLength == 4);
    HOST_CHECK(Request->Offset.QuadPart == 0x123456789LL && !SharedOf(Socket)->SendShutdown);
    Sim.Pend = FALSE;
    Refuse(IOCTL_AFD_TRANSMIT_FILE, STATUS_INVALID_PARAMETER, 1);
    HOST_CHECK(!WSPTransmitFile(Socket, File, 0, 0, NULL, NULL, TF_DISCONNECT) && Sim.LastError == ERROR_INVALID_PARAMETER);
    HOST_CHECK(!SharedOf(Socket)->SendShutdown);

    Overlapped.Offset = 5;
    Overlapped.OffsetHigh = 6;
    Overlapped.hEvent = (HANDLE)((ULONG_PTR)USER_EVENT + 1);
    HOST_CHECK(!WSPTransmitFile(Socket, File, 0, 0, &Overlapped, NULL, TF_DISCONNECT) && Sim.LastError == WSA_IO_PENDING);
    Request = (PAFD_TRANSMIT_FILE_INFO)Find(IOCTL_AFD_TRANSMIT_FILE)->Input;
    HOST_CHECK(Request->Offset.QuadPart == 0x600000005LL && Request->Flags == TF_DISCONNECT && !Request->Head && !Request->Tail);
    HOST_CHECK(SharedOf(Socket)->SendShutdown && !Sim.LastPacket);

    Refuse(IOCTL_AFD_TRANSMIT_FILE, STATUS_END_OF_FILE, 1);
    HOST_CHECK(!WSPTransmitFile(Socket, File, 0, 0, NULL, NULL, 0) && Sim.LastError == ERROR_HANDLE_EOF);
    Refuse(IOCTL_AFD_TRANSMIT_FILE, STATUS_CONNECTION_RESET, 1);
    HOST_CHECK(!WSPTransmitFile(Socket, File, 0, 0, NULL, NULL, 0) && Sim.LastError == WSAECONNRESET);
    NtClose(File);
    Close(Other);
    Close(Socket);
    NothingLeft();
}

/* The send side of the library is closed only once the driver has sent everything and closed its own */
static VOID PacketEnds(VOID)
{
    static const struct { DWORD Flags; BOOLEAN Overlapped, Pend; NTSTATUS Status; ULONG Error; BOOLEAN Closed; } Ends[] = {
        { TP_DISCONNECT, FALSE, FALSE, STATUS_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, FALSE },
        { TP_DISCONNECT, TRUE, FALSE, STATUS_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, FALSE },
        { TP_DISCONNECT, FALSE, FALSE, STATUS_END_OF_FILE, ERROR_HANDLE_EOF, FALSE },
        { TP_DISCONNECT, FALSE, TRUE, STATUS_SUCCESS, NO_ERROR, TRUE },
        { TP_DISCONNECT, FALSE, FALSE, STATUS_SUCCESS, NO_ERROR, TRUE },
        { TP_DISCONNECT, TRUE, FALSE, STATUS_SUCCESS, WSA_IO_PENDING, TRUE },
        { TP_DISCONNECT, TRUE, FALSE, STATUS_PENDING, WSA_IO_PENDING, FALSE },
        { TP_DISCONNECT, FALSE, FALSE, STATUS_ACCESS_DENIED, ERROR_ACCESS_DENIED, FALSE },
        { 0, FALSE, FALSE, STATUS_SUCCESS, NO_ERROR, FALSE } };
    TRANSMIT_PACKETS_ELEMENT Element = { 0 };
    OVERLAPPED Overlapped = { 0 };
    SOCKET Socket;
    ULONG i;

    Element.dwElFlags = TP_ELEMENT_MEMORY;
    Element.cLength = 5;
    Element.pBuffer = Buffer;
    Overlapped.hEvent = USER_EVENT;
    for (i = 0; i < ARRAYSIZE(Ends); i++)
    {
        Socket = ConnectedSocket();
        if (Ends[i].Status != STATUS_SUCCESS)
            Refuse(IOCTL_AFD_TRANSMIT_PACKETS, Ends[i].Status, 1);
        Sim.Pend = Ends[i].Pend;
        HOST_CHECK(WSPTransmitPackets(Socket, &Element, 1, 0, Ends[i].Overlapped ? &Overlapped : NULL, Ends[i].Flags)
                   == (Ends[i].Error == NO_ERROR));
        Sim.Pend = FALSE;
        HOST_CHECK(Sim.LastError == Ends[i].Error);
        HOST_CHECK(SharedOf(Socket)->SendShutdown == Ends[i].Closed);
        Close(Socket);
        NothingLeft();
    }
}

static VOID PacketRequests(VOID)
{
    static TRANSMIT_PACKETS_ELEMENT Many[257];
    SOCKET Socket = ConnectedSocket(), Other = NewSocket();
    HANDLE File = NewHandle(OtherHandle);
    PAFD_TRANSMIT_PACKETS_INFO Request;

    HOST_CHECK(!WSPTransmitPackets(0x4444, Many, 1, 0, NULL, 0) && Sim.LastError == WSAENOTSOCK);
    Forget();
    HOST_CHECK(!WSPTransmitPackets(Other, Many, 1, 0, NULL, 0) && Sim.LastError == WSAENOTCONN);
    HOST_CHECK(!WSPTransmitPackets(Socket, NULL, 1, 0, NULL, 0) && Sim.LastError == ERROR_INVALID_PARAMETER);
    HOST_CHECK(!WSPTransmitPackets(Socket, Many, 0, 0, NULL, 0) && Sim.LastError == ERROR_INVALID_PARAMETER);
    HOST_CHECK(!WSPTransmitPackets(Socket, Many, 257, 0, NULL, 0) && Sim.LastError == ERROR_INVALID_PARAMETER);
    HOST_CHECK(!Sim.CallCount);

    Many[0].hFile = File;
    Many[0].nFileOffset.QuadPart = 0x700000009LL;
    HOST_CHECK(WSPTransmitPackets(Socket, Many, 256, 11, NULL, TP_USE_KERNEL_APC) && Sim.LastError == NO_ERROR);
    HOST_CHECK(Find(IOCTL_AFD_TRANSMIT_PACKETS) != NULL);
    if (Find(IOCTL_AFD_TRANSMIT_PACKETS))
    {
        Request = (PAFD_TRANSMIT_PACKETS_INFO)Find(IOCTL_AFD_TRANSMIT_PACKETS)->Input;
        HOST_CHECK(Request->ElementCount == 256 && Request->SendPacketLength == 11 && !Request->Flags);
    }
    RunOutOfEvents();
    HOST_CHECK(!WSPTransmitPackets(Socket, Many, 1, 0, NULL, 0) && Sim.LastError == WSAENOBUFS);
    Sim.FailEvents = FALSE;
    NtClose(File);
    Close(Other);
    Close(Socket);
    NothingLeft();
}

static VOID Optional(VOID)
{
    SOCKET Socket = NewSocket();
    SOCKADDR_IN Name = Address4(0x0100007F, PEER_PORT);
    WSABUF Template = { 0 };
    INT Error = NO_ERROR;
    QOS Quality;

    Sim.HelperResult = WSAEOPNOTSUPP;
    HOST_CHECK(WSPGetQOSByName(Socket, &Template, &Quality, &Error) && !Sim.HelperIoctls);
    HOST_CHECK(Quality.SendingFlowspec.ServiceType == SERVICETYPE_BESTEFFORT);
    Sim.HelperResult = NO_ERROR;
    HOST_CHECK(!WSPGetQOSByName(Socket, &Template, NULL, &Error) && Error == WSAEFAULT);
    HOST_CHECK(!WSPGetQOSByName(0x4444, &Template, &Quality, &Error) && Error == WSAENOTSOCK);

    HOST_CHECK(WSPJoinLeaf(Socket, (SOCKADDR *)&Name, sizeof(Name), NULL, NULL, NULL, NULL, JL_BOTH, &Error) == INVALID_SOCKET);
    HOST_CHECK(Error == WSAEINVAL);
    HOST_CHECK(WSPJoinLeaf(0x4444, (SOCKADDR *)&Name, sizeof(Name), NULL, NULL, NULL, NULL, JL_BOTH, &Error) == INVALID_SOCKET);
    HOST_CHECK(Error == WSAENOTSOCK);
    HOST_CHECK(WSPCancelBlockingCall(&Error) == 0);
    Close(Socket);
    NothingLeft();
}

int main(void)
{
    RUN(AcceptRequests);
    RUN(AcceptErrors);
    RUN(AcceptAddresses);
    RUN(Disconnects);
    RUN(FileTransfers);
    RUN(PacketEnds);
    RUN(PacketRequests);
    RUN(Optional);
    return HOST_CHECK_DONE();
}
