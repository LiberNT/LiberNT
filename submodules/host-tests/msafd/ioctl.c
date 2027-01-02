/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The control codes of a socket: their buffers, their answers and how an overlapped one completes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "submodules/host-tests/msafd/provider.h"
#include <mstcpip.h>

#define USER_EVENT ((HANDLE)0x5550)

static DWORD Returned;
static INT Ioctl(SOCKET Socket, DWORD Code, PVOID Input, DWORD InputLength, PVOID Output, DWORD OutputLength)
{
    INT Error = NO_ERROR, Result;

    Returned = 0xDEAD;
    Result = WSPIoctl(Socket, Code, Input, InputLength, Output, OutputLength, &Returned, NULL, NULL, NULL, &Error);
    HOST_CHECK(Result == (Error ? SOCKET_ERROR : 0));
    return Error;
}

static WSAOVERLAPPED Overlapped;
static ULONG RoutineCalls;
static DWORD RoutineError, RoutineBytes;
static VOID CALLBACK Routine(DWORD Error, DWORD Bytes, LPWSAOVERLAPPED Request, DWORD Flags)
{
    HOST_CHECK(Request == &Overlapped);
    RoutineCalls++;
    RoutineError = Error;
    RoutineBytes = Bytes;
}
static INT Queue(SOCKET Socket, DWORD Code, PVOID Input, DWORD InputLength, PVOID Output, DWORD OutputLength, HANDLE Event, BOOL WithRoutine)
{
    INT Error = NO_ERROR, Result;

    memset(&Overlapped, 0, sizeof(Overlapped));
    Overlapped.hEvent = Event;
    Overlapped.Internal = 0x5A5A;
    Sim.UserEvent = USER_EVENT;
    Sim.EventsSet = Sim.Packets = RoutineCalls = 0;
    Returned = 0xDEAD;
    Result = WSPIoctl(Socket, Code, Input, InputLength, Output, OutputLength, &Returned, &Overlapped, WithRoutine ? Routine : NULL, NULL,
                      &Error);
    HOST_CHECK(Result == (Error ? SOCKET_ERROR : 0));
    return Error;
}

static VOID Basics(VOID)
{
    SOCKET Socket = NewSocket();
    ULONG Data = 1;
    INT Error = 0;

    HOST_CHECK(Ioctl(0x7770, FIONBIO, &Data, 4, NULL, 0) == WSAENOTSOCK);
    HOST_CHECK(WSPIoctl(Socket, FIONBIO, &Data, 4, NULL, 0, NULL, NULL, NULL, NULL, &Error) == SOCKET_ERROR && Error == WSAEFAULT);
    Error = 0;
    HOST_CHECK_MSG(WSPIoctl(Socket, FIONBIO, &Data, 4, NULL, 0, NULL, &Overlapped, NULL, NULL, &Error) == SOCKET_ERROR && Error == WSAEFAULT,
                   "overlapped without a count: error %d", Error);
    HOST_CHECK(!SharedOf(Socket)->NonBlocking);
    Close(Socket);
    NothingLeft();
}

static VOID NonBlocking(VOID)
{
    SOCKET Socket = NewSocket();
    ULONG On = 0x100, Off = 0;
    PAFD_INFO Info;

    HOST_CHECK(Ioctl(Socket, FIONBIO, &On, 3, NULL, 0) == WSAEFAULT && Ioctl(Socket, FIONBIO, NULL, 4, NULL, 0) == WSAEFAULT);
    HOST_CHECK(!SharedOf(Socket)->NonBlocking);
    HOST_CHECK(Ioctl(Socket, FIONBIO, &On, 4, NULL, 0) == NO_ERROR && SharedOf(Socket)->NonBlocking && Returned == 0);
    Info = Find(IOCTL_AFD_SET_INFO) ? (PAFD_INFO)Find(IOCTL_AFD_SET_INFO)->Input : NULL;
    HOST_CHECK(Info && Info->InformationClass == AFD_INFO_BLOCKING_MODE && Info->Information.Boolean == 1);
    HOST_CHECK(Ioctl(Socket, FIONBIO, &Off, 4, NULL, 0) == NO_ERROR && !SharedOf(Socket)->NonBlocking);

    Refuse(IOCTL_AFD_SET_INFO, STATUS_INSUFFICIENT_RESOURCES, 1);
    HOST_CHECK_MSG(Ioctl(Socket, FIONBIO, &On, 4, NULL, 0) == WSAENOBUFS, "the driver refuses");
    HOST_CHECK_MSG(!SharedOf(Socket)->NonBlocking, "nonblocking although the driver refused");
    HOST_CHECK(Ioctl(Socket, FIONBIO, &On, 4, NULL, 0) == NO_ERROR);

    /* A socket with notifications stays nonblocking */
    SharedOf(Socket)->AsyncEvents = FD_READ;
    HOST_CHECK(Ioctl(Socket, FIONBIO, &Off, 4, NULL, 0) == WSAEINVAL && SharedOf(Socket)->NonBlocking);
    SharedOf(Socket)->AsyncDisabledEvents = FD_READ;
    HOST_CHECK_MSG(Ioctl(Socket, FIONBIO, &Off, 4, NULL, 0) == WSAEINVAL, "a window event that was sent already");
    HOST_CHECK(Ioctl(Socket, FIONBIO, &On, 4, NULL, 0) == NO_ERROR);
    SharedOf(Socket)->AsyncEvents = SharedOf(Socket)->AsyncDisabledEvents = 0;
    GetSocketStructure(Socket)->NetworkEvents = FD_READ;
    HOST_CHECK(Ioctl(Socket, FIONBIO, &Off, 4, NULL, 0) == WSAEINVAL);
    GetSocketStructure(Socket)->NetworkEvents = 0;
    HOST_CHECK(Ioctl(Socket, FIONBIO, &Off, 4, NULL, 0) == NO_ERROR);
    Close(Socket);
    NothingLeft();
}

static VOID BadInput(VOID)
{
    SOCKET Socket = NewSocket();

    HOST_CHECK(Ioctl(Socket, FIONBIO, (PVOID)0x10, 4, NULL, 0) == WSAEFAULT);
    HOST_CHECK(Ioctl(Socket, FIONREAD, NULL, 0, (PVOID)0x10, 4) == WSAEFAULT);
    HOST_CHECK(Ioctl(Socket, SIOCATMARK, NULL, 0, (PVOID)0x10, 4) == WSAEFAULT);
    Close(Socket);
    NothingLeft();
}

/* The call fails with an error code when it cannot get an event */
static VOID WithoutEvent(VOID)
{
    SOCKET Socket = NewSocket();
    ULONG Data = 1;

    RunOutOfEvents();
    HOST_CHECK_MSG(Ioctl(Socket, FIONBIO, &Data, 4, NULL, 0) == WSAENOBUFS, "blocking mode");
    HOST_CHECK(!SharedOf(Socket)->NonBlocking);
    HOST_CHECK_MSG(Ioctl(Socket, FIONREAD, NULL, 0, &Data, 4) == WSAENOBUFS, "pending bytes");
    HOST_CHECK_MSG(Ioctl(Socket, SIO_ADDRESS_LIST_CHANGE, NULL, 0, NULL, 0) == WSAENOBUFS, "address list");
    Sim.FailEvents = FALSE;
    Close(Socket);
    NothingLeft();
}

static VOID PendingBytes(VOID)
{
    SOCKET Socket = ConnectedSocket();
    ULONG Data[2] = { 7, 7 };
    DWORD Length;

    Sim.ReceiveSize = 321;
    HOST_CHECK(Ioctl(Socket, FIONREAD, NULL, 0, Data, 4) == NO_ERROR && Data[0] == 321 && Data[1] == 7 && Returned == 4);
    HOST_CHECK(Ioctl(Socket, FIONREAD, NULL, 0, NULL, 4) == WSAEFAULT);
    for (Length = 0; Length < 4; Length++)
        HOST_CHECK_MSG(Ioctl(Socket, FIONREAD, NULL, 0, Data, Length) == WSAEFAULT, "%u bytes for the answer", Length);
    Refuse(IOCTL_AFD_GET_INFO, STATUS_INSUFFICIENT_RESOURCES, 1);
    HOST_CHECK_MSG(Ioctl(Socket, FIONREAD, NULL, 0, Data, 4) == WSAENOBUFS, "the driver refuses");
    Data[0] = 7;
    HOST_CHECK(Queue(Socket, FIONREAD, NULL, 0, Data, 4, USER_EVENT, FALSE) == NO_ERROR);
    HOST_CHECK_MSG(Data[0] == 321, "overlapped: %u bytes", Data[0]);
    HOST_CHECK_MSG(Sim.EventsSet == 1 && Sim.Packets == 1 && Sim.LastPacket == &Overlapped, "overlapped: %u events, %u packets",
                   Sim.EventsSet, Sim.Packets);
    Close(Socket);
    NothingLeft();
}

static VOID AtMark(VOID)
{
    SOCKET Socket = ConnectedSocket(), Other = NewSocketOf(AF_INET, SOCK_DGRAM, IPPROTO_UDP, WSA_FLAG_OVERLAPPED);
    BOOL Mark = 7;
    DWORD Length;

    HOST_CHECK(Ioctl(Socket, SIOCATMARK, NULL, 0, &Mark, 4) == NO_ERROR && Mark == TRUE && Returned == 4);
    Sim.Urgent = TRUE;
    HOST_CHECK(Ioctl(Socket, SIOCATMARK, NULL, 0, &Mark, 4) == NO_ERROR && Mark == FALSE);
    SharedOf(Socket)->OobInline = TRUE;
    HOST_CHECK(Ioctl(Socket, SIOCATMARK, NULL, 0, &Mark, 4) == NO_ERROR && Mark == TRUE);
    for (Length = 0; Length < 4; Length++)
        HOST_CHECK_MSG(Ioctl(Socket, SIOCATMARK, NULL, 0, &Mark, Length) == WSAEFAULT, "%u bytes for the answer", Length);
    HOST_CHECK(Ioctl(Socket, SIOCATMARK, NULL, 0, NULL, 4) == WSAEFAULT && Ioctl(Other, SIOCATMARK, NULL, 0, &Mark, 4) == WSAEINVAL);
    Close(Socket);
    Close(Other);
    NothingLeft();
}

static VOID Extensions(VOID)
{
    static const struct { GUID Id; PVOID Function; } Known[] = {
        { WSAID_ACCEPTEX, WSPAcceptEx }, { WSAID_CONNECTEX, WSPConnectEx }, { WSAID_DISCONNECTEX, WSPDisconnectEx },
        { WSAID_GETACCEPTEXSOCKADDRS, WSPGetAcceptExSockaddrs }, { WSAID_WSARECVMSG, WSPRecvMsg }, { WSAID_WSASENDMSG, WSPSendMsg },
        { WSAID_TRANSMITFILE, WSPTransmitFile }, { WSAID_TRANSMITPACKETS, WSPTransmitPackets } };
    GUID Id = { 0x12345678, 1, 2, { 3 } }, Rio = WSAID_MULTIPLE_RIO;
    SOCKET Socket = NewSocket();
    PVOID Function;
    UCHAR Table[256];
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Known); i++)
    {
        Function = NULL;
        HOST_CHECK(Ioctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, (PVOID)&Known[i].Id, sizeof(GUID), &Function, sizeof(Function)) == NO_ERROR);
        HOST_CHECK(Function == Known[i].Function && Returned == sizeof(Function));
    }
    i = Ioctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, &Id, sizeof(Id), &Function, sizeof(Function));
    HOST_CHECK_MSG(i == WSAEINVAL, "unknown extension: error %u", i);
    Id = Known[0].Id;
    HOST_CHECK(Ioctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, &Id, sizeof(Id), &Function, 0) == WSAEFAULT);
    HOST_CHECK_MSG(Ioctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, &Id, sizeof(Id), &Function, 7) == WSAEFAULT, "short answer");
    HOST_CHECK_MSG(Ioctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, &Id, 15, &Function, sizeof(Function)) == WSAEFAULT, "short name");

    HOST_CHECK(Ioctl(Socket, SIO_GET_MULTIPLE_EXTENSION_FUNCTION_POINTER, &Rio, sizeof(Rio), Table, sizeof(Table)) == WSAEOPNOTSUPP);
    HOST_CHECK(Ioctl(Socket, SIO_GET_MULTIPLE_EXTENSION_FUNCTION_POINTER, &Rio, sizeof(Rio), Table, 8) == WSAEINVAL);
    HOST_CHECK(Ioctl(Socket, SIO_GET_MULTIPLE_EXTENSION_FUNCTION_POINTER, NULL, 0, Table, sizeof(Table)) == WSAEINVAL);
    HOST_CHECK(Ioctl(Socket, SIO_GET_MULTIPLE_EXTENSION_FUNCTION_POINTER, &Id, sizeof(Id), Table, sizeof(Table)) == WSAEINVAL);
    HOST_CHECK(Returned == 0);
    Close(Socket);
    NothingLeft();
}
static VOID ExtensionPointers(VOID)
{
    GUID Id = WSAID_ACCEPTEX;
    SOCKET Socket = NewSocket();
    PVOID Function;

    HOST_CHECK(Ioctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, NULL, sizeof(Id), &Function, sizeof(Function)) == WSAEFAULT);
    HOST_CHECK(Ioctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, &Id, sizeof(Id), NULL, sizeof(Function)) == WSAEFAULT);
    HOST_CHECK(Ioctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, (PVOID)0x10, sizeof(Id), &Function, sizeof(Function)) == WSAEFAULT);
    Close(Socket);
    NothingLeft();
}

static VOID BaseHandles(VOID)
{
    static const DWORD Codes[] = { SIO_BASE_HANDLE, SIO_BSP_HANDLE, SIO_BSP_HANDLE_SELECT, SIO_BSP_HANDLE_POLL };
    SOCKET Socket = NewSocket(), Base;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Codes); i++)
    {
        Base = 0;
        HOST_CHECK_MSG(Ioctl(Socket, Codes[i], NULL, 0, &Base, sizeof(Base)) == NO_ERROR && Base == Socket && Returned == sizeof(Base),
                       "code %#x: socket %#llx", Codes[i], (ULONGLONG)Base);
        HOST_CHECK(Ioctl(0x7770, Codes[i], NULL, 0, &Base, sizeof(Base)) == WSAENOTSOCK);
    }
    HOST_CHECK(Ioctl(Socket, SIO_BASE_HANDLE, NULL, 0, &Base, 7) == WSAEFAULT && Ioctl(Socket, SIO_BASE_HANDLE, NULL, 0, NULL, 8) == WSAEFAULT);
    HOST_CHECK(Queue(Socket, SIO_BASE_HANDLE, NULL, 0, &Base, 8, USER_EVENT, FALSE) == WSAEOPNOTSUPP && !Sim.EventsSet && !Sim.Packets);
    Close(Socket);
    NothingLeft();
}

/* The code succeeds with the error of the message as its answer */
static INT MessageAnswer;
static INT MessageCode(SOCKET Socket, PVOID Request, DWORD Length)
{
    MessageAnswer = 0x5A;
    return Ioctl(Socket, SIO_EXT_SENDMSG, Request, Length, &MessageAnswer, sizeof(MessageAnswer));
}
static INT Answered(SOCKET Socket, LPWSASENDMSG Request)
{
    INT Error = MessageCode(Socket, Request, sizeof(*Request));

    HOST_CHECK_MSG(!Error && Returned == sizeof(MessageAnswer), "error %d, %u bytes", Error, Returned);
    return MessageAnswer;
}
static VOID SendMessageCode(VOID)
{
    SOCKET Socket = NewSocketOf(AF_INET, SOCK_DGRAM, IPPROTO_UDP, WSA_FLAG_OVERLAPPED), Stream = ConnectedSocket();
    SOCKADDR_IN Name = Address4(0x0100007F, PEER_PORT);
    CHAR Control[32], Data[3];
    WSABUF Buffer = { sizeof(Data), Data };
    WSAMSG Message = { (SOCKADDR *)&Name, sizeof(Name), &Buffer, 1, { sizeof(Control), Control } };
    WSASENDMSG Request = { 0 };
    PAFD_SEND_INFO_UDP Info;
    DWORD Sent = 0;

    Sim.Transfers = TRUE;
    Request.lpNumberOfBytesSent = &Sent;
    HOST_CHECK(MessageCode(Socket, &Request, sizeof(Request) - 1) == WSAEFAULT && Returned == 0);
    HOST_CHECK(MessageCode(Socket, (PVOID)(ULONG_PTR)0x10, sizeof(Request)) == WSAEFAULT);
    HOST_CHECK(Answered(Socket, &Request) == WSAEFAULT);
    Request.lpMsg = &Message;
    HOST_CHECK(Ioctl(Socket, SIO_EXT_SENDMSG, &Request, sizeof(Request), NULL, 0) == WSAEFAULT);
    HOST_CHECK(Ioctl(Socket, SIO_EXT_SENDMSG, &Request, sizeof(Request), &MessageAnswer, 3) == WSAEFAULT);
    HOST_CHECK(Ioctl(Socket, SIO_EXT_SENDMSG, &Request, sizeof(Request), (PVOID)(ULONG_PTR)0x10, 4) == WSAEFAULT);
    Request.dwFlags = MSG_PEEK;
    HOST_CHECK(Answered(Socket, &Request) == WSAEOPNOTSUPP && !Count(IOCTL_AFD_SEND_DATAGRAM));

    Request.dwFlags = 0;
    HOST_CHECK(Answered(Socket, &Request) == NO_ERROR && Count(IOCTL_AFD_SEND_DATAGRAM) == 1);
    Info = Find(IOCTL_AFD_SEND_DATAGRAM) ? (PAFD_SEND_INFO_UDP)Find(IOCTL_AFD_SEND_DATAGRAM)->Input : NULL;
    HOST_CHECK(Info && Info->TdiConnection.Options == Control && Info->TdiConnection.OptionsLength == sizeof(Control));
    HOST_CHECK(Queue(Socket, SIO_EXT_SENDMSG, &Request, sizeof(Request), &MessageAnswer, sizeof(MessageAnswer), USER_EVENT, FALSE) ==
               NO_ERROR);
    HOST_CHECK(Count(IOCTL_AFD_SEND_DATAGRAM) == 2 && !Sim.EventsSet && !Sim.Packets);
    HOST_CHECK(Answered(Stream, &Request) == WSAEINVAL);
    Message.name = NULL;
    Message.namelen = 0;
    HOST_CHECK(Answered(Stream, &Request) == WSAEINVAL && !Count(IOCTL_AFD_SEND));
    HOST_CHECK(Answered(Socket, &Request) == NO_ERROR && Count(IOCTL_AFD_SEND_DATAGRAM) == 3);
    Info = (PAFD_SEND_INFO_UDP)Find(IOCTL_AFD_SEND_DATAGRAM)->Input;
    HOST_CHECK(!Info->TdiConnection.RemoteAddress);
    Close(Stream);
    Close(Socket);
    NothingLeft();
}

static VOID FastPath(VOID)
{
    SOCKET Socket = NewSocket(), Other = NewSocketOf(AF_INET, SOCK_DGRAM, IPPROTO_UDP, WSA_FLAG_OVERLAPPED);
    ULONG On = 1;

    HOST_CHECK(Ioctl(Socket, SIO_LOOPBACK_FAST_PATH, &On, sizeof(On), NULL, 0) == NO_ERROR && Returned == 0);
    HOST_CHECK(Find(SIO_LOOPBACK_FAST_PATH) && *(PULONG)Find(SIO_LOOPBACK_FAST_PATH)->Input == 1);
    On = 0;
    HOST_CHECK(Ioctl(Socket, SIO_LOOPBACK_FAST_PATH, &On, 1, NULL, 0) == NO_ERROR);
    HOST_CHECK(*(PULONG)Find(SIO_LOOPBACK_FAST_PATH)->Input == 0);
    HOST_CHECK(Ioctl(Socket, SIO_LOOPBACK_FAST_PATH, &On, 0, NULL, 0) == WSAEFAULT);
    HOST_CHECK(Ioctl(Socket, SIO_LOOPBACK_FAST_PATH, NULL, 4, NULL, 0) == WSAEFAULT);
    HOST_CHECK(Ioctl(Other, SIO_LOOPBACK_FAST_PATH, &On, 4, NULL, 0) == WSAEOPNOTSUPP);
    HOST_CHECK(Queue(Socket, SIO_LOOPBACK_FAST_PATH, &On, 4, NULL, 0, USER_EVENT, FALSE) == NO_ERROR);
    HOST_CHECK(Sim.EventsSet == 1 && Sim.Packets == 1 && Sim.LastPacket == &Overlapped);
    HOST_CHECK(Queue(Socket, SIO_LOOPBACK_FAST_PATH, &On, 4, NULL, 0, NULL, TRUE) == NO_ERROR && !RoutineCalls);
    RunApcs();
    HOST_CHECK(RoutineCalls == 1 && !RoutineError && !Sim.Packets);
    Close(Socket);
    Socket = ConnectedSocket();
    HOST_CHECK(Ioctl(Socket, SIO_LOOPBACK_FAST_PATH, &On, 4, NULL, 0) == WSAEOPNOTSUPP);
    Close(Socket);
    Close(Other);
    NothingLeft();
}

static VOID AddressListChange(VOID)
{
    SOCKET Socket = NewSocket();
    ULONG Data = 1;

    HOST_CHECK(Ioctl(Socket, SIO_ADDRESS_LIST_CHANGE, NULL, 0, NULL, 0) == NO_ERROR && Returned == 0);
    HOST_CHECK(Find(IOCTL_AFD_ADDRESS_LIST_CHANGE) && *(PULONG)Find(IOCTL_AFD_ADDRESS_LIST_CHANGE)->Input == 0);
    HOST_CHECK_MSG(Ioctl(Socket, SIO_ADDRESS_LIST_CHANGE, &Data, 4, NULL, 0) == WSAEINVAL, "input");
    HOST_CHECK_MSG(Ioctl(Socket, SIO_ADDRESS_LIST_CHANGE, NULL, 0, &Data, 4) == WSAEINVAL, "output");
    HOST_CHECK(Ioctl(Socket, FIONBIO, &Data, 4, NULL, 0) == NO_ERROR);
    Refuse(IOCTL_AFD_ADDRESS_LIST_CHANGE, STATUS_CANT_WAIT, 1);
    HOST_CHECK(Ioctl(Socket, SIO_ADDRESS_LIST_CHANGE, NULL, 0, NULL, 0) == WSAEWOULDBLOCK);
    HOST_CHECK(*(PULONG)Find(IOCTL_AFD_ADDRESS_LIST_CHANGE)->Input == AFD_IMMEDIATE);

    HOST_CHECK(Queue(Socket, SIO_ADDRESS_LIST_CHANGE, NULL, 0, NULL, 0, USER_EVENT, FALSE) == NO_ERROR);
    HOST_CHECK(Sim.EventsSet == 1 && Sim.Packets == 1 && Sim.LastPacket == &Overlapped);
    HOST_CHECK(*(PULONG)Find(IOCTL_AFD_ADDRESS_LIST_CHANGE)->Input == 0);
    HOST_CHECK(Queue(Socket, SIO_ADDRESS_LIST_CHANGE, NULL, 0, NULL, 0, (HANDLE)((ULONG_PTR)USER_EVENT | 1), FALSE) == NO_ERROR);
    HOST_CHECK(!Sim.Packets);
    Refuse(IOCTL_AFD_ADDRESS_LIST_CHANGE, STATUS_PENDING, 1);
    HOST_CHECK(Queue(Socket, SIO_ADDRESS_LIST_CHANGE, NULL, 0, NULL, 0, USER_EVENT, FALSE) == WSA_IO_PENDING);
    HOST_CHECK(Queue(Socket, SIO_ADDRESS_LIST_CHANGE, NULL, 0, NULL, 0, NULL, TRUE) == NO_ERROR && !RoutineCalls);
    RunApcs();
    HOST_CHECK(RoutineCalls == 1 && !RoutineError && !Sim.Packets);
    Refuse(IOCTL_AFD_ADDRESS_LIST_CHANGE, STATUS_INSUFFICIENT_RESOURCES, 1);
    HOST_CHECK(Queue(Socket, SIO_ADDRESS_LIST_CHANGE, NULL, 0, NULL, 0, NULL, TRUE) == WSAENOBUFS);
    Close(Socket);
    NothingLeft();
}

static VOID AddressListQuery(VOID)
{
    struct { SOCKET_ADDRESS_LIST List; UCHAR More[64]; } Answer;
    SOCKET Socket = BoundSocket();
    SOCKADDR_IN *Name;
    DWORD Size;

    HOST_CHECK(Ioctl(Socket, SIO_ADDRESS_LIST_QUERY, NULL, 0, NULL, 0) == WSAEFAULT);
    Size = Returned;
    HOST_CHECK(Size == FIELD_OFFSET(SOCKET_ADDRESS_LIST, Address[1]) + sizeof(SOCKADDR_IN));
    memset(&Answer, 0xCC, sizeof(Answer));
    HOST_CHECK(Ioctl(Socket, SIO_ADDRESS_LIST_QUERY, NULL, 0, &Answer, sizeof(Answer)) == NO_ERROR && Returned == Size);
    HOST_CHECK(Answer.List.iAddressCount == 1 && Answer.List.Address[0].iSockaddrLength == sizeof(SOCKADDR_IN));
    Name = (SOCKADDR_IN *)Answer.List.Address[0].lpSockaddr;
    HOST_CHECK_MSG((PUCHAR)Name >= (PUCHAR)&Answer && (PUCHAR)Name < (PUCHAR)&Answer + Size, "the address is not in the answer");
    HOST_CHECK_MSG(Name->sin_family == AF_INET && Name->sin_addr.s_addr == 0x0100007F && Name->sin_port == 0, "family %u, address %#x, port %u",
                   Name->sin_family, (UINT)Name->sin_addr.s_addr, Name->sin_port);
    HOST_CHECK(Ioctl(Socket, SIO_ADDRESS_LIST_QUERY, NULL, 0, &Answer, 1) == WSAEINVAL && Returned == 0);
    HOST_CHECK(Ioctl(Socket, SIO_ADDRESS_LIST_QUERY, NULL, 0, &Answer, Size - 1) == WSAEFAULT && Returned == Size);
    Close(Socket);
    Socket = NewSocket();
    HOST_CHECK(Ioctl(Socket, SIO_ADDRESS_LIST_QUERY, NULL, 0, &Answer, sizeof(Answer)) == NO_ERROR && Returned == Size);
    HOST_CHECK(Answer.List.iAddressCount == 1);
    HOST_CHECK_MSG(Answer.List.Address[0].lpSockaddr->sa_family == AF_INET, "family %u", Answer.List.Address[0].lpSockaddr->sa_family);
    Close(Socket);
    NothingLeft();
}

static VOID Quality(VOID)
{
    static const DWORD Default[8] = { ~0u, ~0u, ~0u, ~0u, ~0u, SERVICETYPE_BESTEFFORT, ~0u, ~0u };
    SOCKET Socket = NewSocket();
    INT Error;
    QOS Answer;

    memset(&Answer, 0x5A, sizeof(Answer));
    Error = Ioctl(Socket, SIO_GET_QOS, NULL, 0, &Answer, sizeof(Answer) - 1);
    HOST_CHECK_MSG(Error == WSAEFAULT && Returned == sizeof(Answer), "short: error %d, %u bytes", Error, Returned);
    HOST_CHECK(Answer.SendingFlowspec.TokenRate == 0x5A5A5A5A);
    Error = Ioctl(Socket, SIO_GET_QOS, NULL, 0, NULL, sizeof(Answer));
    HOST_CHECK_MSG(Error == WSAEFAULT && Returned == sizeof(Answer), "no buffer: error %d, %u bytes", Error, Returned);
    Error = Ioctl(Socket, SIO_GET_QOS, NULL, 0, &Answer, sizeof(Answer));
    HOST_CHECK_MSG(Error == NO_ERROR && Returned == sizeof(Answer), "error %d, %u bytes", Error, Returned);
    HOST_CHECK(!memcmp(&Answer.SendingFlowspec, Default, sizeof(Default)) && !memcmp(&Answer.ReceivingFlowspec, Default, sizeof(Default)));
    HOST_CHECK(!Answer.ProviderSpecific.len && !Answer.ProviderSpecific.buf && !Sim.HelperIoctls);
    Close(Socket);
    NothingLeft();
}

static VOID InitialRto(VOID)
{
    SOCKET Socket = BoundSocket();
    TCP_INITIAL_RTO_PARAMETERS Values = { 0 };

    HOST_CHECK(Ioctl(Socket, SIO_TCP_INITIAL_RTO, &Values, sizeof(Values), NULL, 0) == NO_ERROR && Sim.HelperIoctls == 1);
    Sim.Connected = TRUE;
    HOST_CHECK(Ioctl(Socket, SIO_TCP_INITIAL_RTO, &Values, sizeof(Values), NULL, 0) == WSAEINVAL && Sim.HelperIoctls == 1);
    Close(Socket);
    Socket = ConnectedSocket();
    HOST_CHECK(Ioctl(Socket, SIO_TCP_INITIAL_RTO, &Values, sizeof(Values), NULL, 0) == WSAEINVAL && Sim.HelperIoctls == 1);
    HOST_CHECK(Returned == 0);
    Close(Socket);
    NothingLeft();
}

/* Other codes go to the helper. One that ends at once still completes as the caller asked for */
static VOID Completion(VOID)
{
    SOCKET Socket = NewSocket();
    ULONG Data;

    HOST_CHECK(Ioctl(Socket, 0x98000004, NULL, 0, NULL, 0) == NO_ERROR && Returned == 12 && Sim.HelperIoctls == 1);
    HOST_CHECK(Queue(Socket, 0x98000004, NULL, 0, &Data, 4, USER_EVENT, FALSE) == NO_ERROR);
    HOST_CHECK_MSG(Returned == 12, "overlapped: %u bytes", Returned);
    HOST_CHECK_MSG(Sim.EventsSet == 1 && Sim.Packets == 1 && Sim.LastPacket == &Overlapped && Overlapped.Internal == 0,
                   "overlapped: %u events, %u packets, status %#llx", Sim.EventsSet, Sim.Packets, (ULONGLONG)Overlapped.Internal);
    HOST_CHECK(Queue(Socket, 0x98000004, NULL, 0, &Data, 4, (HANDLE)((ULONG_PTR)USER_EVENT | 1), FALSE) == NO_ERROR);
    HOST_CHECK_MSG(!Sim.Packets, "a packet although the event forbids it");
    HOST_CHECK(Queue(Socket, 0x98000004, NULL, 0, &Data, 4, USER_EVENT, TRUE) == NO_ERROR);
    HOST_CHECK_MSG(!RoutineCalls, "the routine runs before the thread waits");
    RunApcs();
    HOST_CHECK(RoutineCalls == 1 && !RoutineError);
    HOST_CHECK_MSG(!Sim.Packets && !Sim.EventsSet, "with a routine: %u events, %u packets", Sim.EventsSet, Sim.Packets);
    HOST_CHECK_MSG(!RoutineBytes && !Overlapped.InternalHigh, "completes with %u bytes", RoutineBytes);
    HOST_CHECK(!Find(IOCTL_AFD_SET_INFO));

    HOST_CHECK(Queue(Socket, SIO_GET_INTERFACE_LIST, NULL, 0, &Data, 4, USER_EVENT, FALSE) == NO_ERROR && Sim.Packets == 1);
    HOST_CHECK_MSG(Overlapped.InternalHigh == 12, "interfaces: %u bytes", (UINT)Overlapped.InternalHigh);
    HOST_CHECK(Queue(Socket, SIO_GET_INTERFACE_LIST, NULL, 0, &Data, 4, NULL, TRUE) == NO_ERROR);
    RunApcs();
    HOST_CHECK(RoutineCalls == 1 && !RoutineError && RoutineBytes == 12);
    Refuse(IOCTL_AFD_END_REQUEST, STATUS_INSUFFICIENT_RESOURCES, 1);
    HOST_CHECK(Queue(Socket, SIO_GET_INTERFACE_LIST, NULL, 0, &Data, 4, USER_EVENT, FALSE) == WSAENOBUFS);

    /* An error is reported at once and completes nothing */
    Sim.HelperResult = WSAEOPNOTSUPP;
    HOST_CHECK_MSG(Queue(Socket, 0x98000004, NULL, 0, &Data, 4, USER_EVENT, FALSE) == WSAEOPNOTSUPP, "an error of an overlapped call");
    HOST_CHECK(!Sim.Packets);
    HOST_CHECK_MSG(!Sim.EventsSet, "an error sets the event");
    Sim.HelperResult = WSA_IO_PENDING;
    Sim.HelperCompletes = TRUE;
    HOST_CHECK(Queue(Socket, 0x98000004, NULL, 0, &Data, 4, USER_EVENT, FALSE) == WSA_IO_PENDING && !Sim.EventsSet && !Sim.Packets);
    Sim.HelperResult = 0;
    HOST_CHECK(Queue(Socket, 0x98000004, NULL, 0, &Data, 4, USER_EVENT, FALSE) == NO_ERROR && !Sim.EventsSet && !Sim.Packets);
    Close(Socket);

    /* A socket that is not overlapped answers and completes nothing */
    Sim.HelperCompletes = FALSE;
    Socket = NewSocketOf(AF_INET, SOCK_STREAM, IPPROTO_TCP, 0);
    HOST_CHECK(Queue(Socket, 0x98000004, NULL, 0, &Data, 4, USER_EVENT, FALSE) == NO_ERROR && !Sim.Packets);
    HOST_CHECK_MSG(!Sim.EventsSet && Returned == 12, "not overlapped: %u events, %u bytes", Sim.EventsSet, Returned);
    Close(Socket);
    NothingLeft();
}

static VOID OverlappedMode(VOID)
{
    SOCKET Socket = NewSocket();
    ULONG On = 1;

    HOST_CHECK(Queue(Socket, FIONBIO, &On, 4, NULL, 0, USER_EVENT, FALSE) == NO_ERROR && SharedOf(Socket)->NonBlocking);
    HOST_CHECK_MSG(Sim.EventsSet == 1 && Sim.Packets == 1 && Sim.LastPacket == &Overlapped, "%u events, %u packets", Sim.EventsSet, Sim.Packets);
    HOST_CHECK(Overlapped.Internal == 0 && Overlapped.InternalHigh == 0);
    HOST_CHECK(Queue(Socket, FIONBIO, &On, 4, NULL, 0, NULL, TRUE) == NO_ERROR);
    RunApcs();
    HOST_CHECK(RoutineCalls == 1 && !RoutineError);
    Close(Socket);
    NothingLeft();
}

int main(void)
{
    RUN(Basics);
    RUN(NonBlocking);
    RUN(BadInput);
    RUN(WithoutEvent);
    RUN(PendingBytes);
    RUN(AtMark);
    RUN(Extensions);
    RUN(ExtensionPointers);
    RUN(BaseHandles);
    RUN(SendMessageCode);
    RUN(FastPath);
    RUN(AddressListChange);
    RUN(AddressListQuery);
    RUN(Quality);
    RUN(InitialRto);
    RUN(Completion);
    RUN(OverlappedMode);
    return HOST_CHECK_DONE();
}
