/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The socket driver: how it reads the requests of a program, and what it says to those that are wrong
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"
#include <sys/mman.h>

#define NORMAL TDI_RECEIVE_NORMAL
#define URGENT TDI_RECEIVE_EXPEDITED

static NTSTATUS
Control(PTEST_SOCKET Socket, ULONG Code, PVOID Input, ULONG Length)
{
    static UCHAR Answer[64];
    CALL Call;

    SubmitBuffers(&Call, Socket, Code, Input, Length, Answer, sizeof(Answer));
    HOST_CHECK(!IsWaiting(&Call) && Call.Io.Information == 0);
    if (IsWaiting(&Call))
        Cancel(&Call);
    return Done(&Call);
}

/* A request that is too short, one where the program has no memory, and one in the memory of the system */
static VOID
Unreadable(PTEST_SOCKET Socket, ULONG Code, ULONG Length)
{
    static UCHAR Zero[256];

    HOST_CHECK_MSG(Control(Socket, Code, Zero, Length - 1) == STATUS_INVALID_PARAMETER, "%x", Code);
    HOST_CHECK_MSG(Control(Socket, Code, NOWHERE, Length) == STATUS_ACCESS_VIOLATION, "%x", Code);
    HOST_CHECK_MSG(Control(Socket, Code, NULL, Length) == STATUS_ACCESS_VIOLATION, "%x", Code);
    OnProbe = ProbeSystem;
    HOST_CHECK_MSG(Control(Socket, Code, KernelBytes, Length) == STATUS_ACCESS_VIOLATION, "%x", Code);
    OnProbe = NULL;
}

static VOID
Requests(VOID)
{
    PTEST_SOCKET Stream = ConnectedSocket(0), Datagram = DatagramSocket();

    C_ASSERT(sizeof(AFD_ENUM_NETWORK_EVENTS_INFO) <= sizeof(KernelBytes));
    Arrive(Stream, "abc", 3);
    Unreadable(Stream, IOCTL_AFD_RECV, sizeof(AFD_RECV_INFO));
    Unreadable(Datagram, IOCTL_AFD_RECV, sizeof(AFD_RECV_INFO));
    Unreadable(Datagram, IOCTL_AFD_RECV_DATAGRAM, sizeof(AFD_RECV_INFO_UDP));
    Unreadable(Stream, IOCTL_AFD_SEND, sizeof(AFD_SEND_INFO));
    Unreadable(Datagram, IOCTL_AFD_SEND_DATAGRAM, sizeof(AFD_SEND_INFO_UDP));
    Unreadable(Stream, IOCTL_AFD_DISCONNECT, sizeof(AFD_DISCONNECT_INFO));
    Unreadable(Datagram, IOCTL_AFD_DISCONNECT, sizeof(AFD_DISCONNECT_INFO));
    Unreadable(Stream, IOCTL_AFD_EVENT_SELECT, sizeof(AFD_EVENT_SELECT_INFO));
    Unreadable(Stream, IOCTL_AFD_ENUM_NETWORK_EVENTS, sizeof(AFD_ENUM_NETWORK_EVENTS_INFO));
    HOST_CHECK(Control(Stream, IOCTL_AFD_GET_TDI_HANDLES, NOWHERE, sizeof(ULONG)) == STATUS_ACCESS_VIOLATION);
    Caller32 = TRUE;
    Unreadable(Stream, IOCTL_AFD_RECV, 16);
    Unreadable(Datagram, IOCTL_AFD_RECV_DATAGRAM, 24);
    Unreadable(Stream, IOCTL_AFD_SEND, 16);
    Unreadable(Datagram, IOCTL_AFD_SEND_DATAGRAM, 56);
    Unreadable(Stream, IOCTL_AFD_EVENT_SELECT, 8);
    Unreadable(Stream, IOCTL_AFD_ENUM_NETWORK_EVENTS, 8 + AFD_MAX_EVENTS * sizeof(NTSTATUS));
    Caller32 = FALSE;
    HOST_CHECK(Unread(Stream) == 3 && !Stream->Disconnects && SendByte(Stream) == STATUS_SUCCESS);
    CloseSocket(Datagram);
    CloseSocket(Stream);
}

static NTSTATUS
Take(PTEST_SOCKET Socket, PAFD_WSABUF Buffers, ULONG Count, ULONG TdiFlags)
{
    AFD_RECV_INFO Request = { Buffers, Count, 0, TdiFlags };

    return Control(Socket, IOCTL_AFD_RECV, &Request, sizeof(Request));
}

static VOID
Buffers(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0), Datagram = DatagramSocket();
    CHAR Data[8] = "";
    AFD_WSABUF One = { 8, Data }, Two[2] = { { 8, Data }, { 0xfffffff8, Data } };
    AFD_WSABUF Empty[3] = { { 0, NOWHERE }, { 8, Data }, { 0, NULL } };
    AFD_RECV_INFO Request = { Empty, 3, 0, NORMAL };
    CALL Call;

    Arrive(Socket, "abc", 3);
    HOST_CHECK(Take(Socket, &One, 1, 0) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Take(Socket, &One, 1, NORMAL | URGENT) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Take(Socket, &One, 0, NORMAL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Take(Socket, &One, 0x10000000, NORMAL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Take(Socket, NULL, 1, NORMAL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Take(Socket, NOWHERE, 1, NORMAL) == STATUS_ACCESS_VIOLATION);
    HOST_CHECK(Take(Socket, Two, 2, NORMAL) == STATUS_INVALID_PARAMETER);
    One.buf = NULL;
    HOST_CHECK(Take(Socket, &One, 1, NORMAL) == STATUS_ACCESS_VIOLATION);
    One.buf = Data;
    OnProbe = ProbeSystem;
    HOST_CHECK(Take(Socket, (PAFD_WSABUF)KernelBytes, 1, NORMAL) == STATUS_ACCESS_VIOLATION);
    OnProbe = NULL;
    HOST_CHECK(Take(Datagram, &One, 1, URGENT) == STATUS_NOT_SUPPORTED);
    SetSocket(Socket, AFD_INFO_INLINING_MODE, TRUE);
    HOST_CHECK(Take(Socket, &One, 1, URGENT) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Unread(Socket) == 3);

    SubmitBuffers(&Call, Socket, IOCTL_AFD_RECV, &Request, sizeof(Request), NULL, 0);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == 3 && !strcmp(Data, "abc"));
    CloseSocket(Datagram);
    CloseSocket(Socket);
}

/* Whatever the driver cannot get, the data stays for the next receive */
static VOID
NoMemory(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0);
    ULONG Failures = 0;
    NTSTATUS Status;
    CHAR Data[8];
    CALL Call;
    LONG Fail;

    Arrive(Socket, "abc", 3);
    for (Fail = 1; ; Fail++)
    {
        Call.Buffers[0] = (AFD_WSABUF){ 2, Data };
        Call.Buffers[1] = (AFD_WSABUF){ 6, Data + 2 };
        HostPoolFailAfter = Fail;
        ReceiveBuffers(&Call, Socket, 2, 0, NORMAL);
        HostPoolFailAfter = -1;
        Status = Done(&Call);
        if (NT_SUCCESS(Status))
            break;
        Failures++;
        HOST_CHECK(Status == STATUS_INSUFFICIENT_RESOURCES && Unread(Socket) == 3);
    }
    HOST_CHECK(Failures == 3 && Call.Io.Information == 3 && !memcmp(Data, "abc", 3));

    Arrive(Socket, "def", 3);
    for (Fail = 0; Fail < 3; Fail++)
    {
        MapFailAfter = Fail;
        ReceiveBuffers(&Call, Socket, 2, 0, NORMAL);
        MapFailAfter = -1;
        Status = Done(&Call);
        HOST_CHECK(Status == (Fail < 2 ? STATUS_INSUFFICIENT_RESOURCES : STATUS_SUCCESS) && Unread(Socket) == (Fail < 2 ? 3 : 0));
    }
    CloseSocket(Socket);
}

/* A read of the file of a socket */
static VOID
StartRead(PCALL Call, PTEST_SOCKET Socket, PVOID Data, ULONG Length)
{
    Call->Buffers[0].buf = Data;
    Submit(Call, Socket, IRP_MJ_READ, 0, Length);
}

static VOID
Reads(VOID)
{
    PTEST_SOCKET Socket = ConnectedSocket(0), Datagram = DatagramSocket();
    CHAR Data[8] = "";
    CALL Call;

    SetSocket(Socket, AFD_INFO_BLOCKING_MODE, TRUE);
    HOST_CHECK(Get(Socket, Data, 8, NORMAL) == STATUS_CANT_WAIT);
    StartRead(&Call, Socket, Data, 8);
    HOST_CHECK(IsWaiting(&Call));
    if (IsWaiting(&Call))
        Arrive(Socket, "abc", 3);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == 3 && !strcmp(Data, "abc"));

    Arrive(Socket, "def", 3);
    StartRead(&Call, Socket, NULL, 0);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == 0 && Unread(Socket) == 3);
    BadPage = Data;
    StartRead(&Call, Socket, Data, 8);
    BadPage = NULL;
    HOST_CHECK(Done(&Call) == STATUS_ACCESS_VIOLATION && Unread(Socket) == 3);
    CloseSocket(Socket);

    ArriveDatagram(Datagram, STATUS_SUCCESS, 1, "xy", 2, NULL, 0);
    StartRead(&Call, Datagram, Data, 8);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == 2 && !memcmp(Data, "xy", 2));
    CloseSocket(Datagram);
}

static SIZE_T MostProbed;

static VOID
Measure(const VOID *Address, SIZE_T Length)
{
    MostProbed = max(MostProbed, Length);
}

static NTSTATUS
TakeFrom(PTEST_SOCKET Socket, ULONG TdiFlags, PVOID Address, PINT AddressLength)
{
    static CHAR Data[8];
    AFD_WSABUF Buffer = { 8, Data };
    AFD_RECV_INFO_UDP Request = { &Buffer, 1, AFD_IMMEDIATE, TdiFlags, Address, AddressLength };
    CALL Call;

    SubmitBuffers(&Call, Socket, IOCTL_AFD_RECV_DATAGRAM, &Request, sizeof(Request), NULL, 0);
    return Done(&Call);
}

/* Where the address of the sender goes: both parts or none, and a length that may promise more than any address needs */
static VOID
Senders(VOID)
{
    static UCHAR Address[0x100];
    PTEST_SOCKET Socket = DatagramSocket();
    AFD_RECV_INFO_UDP Request = { NULL, 0, 0, NORMAL };
    INT Length = 16;
    CALL Call;

    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "abc", 3, NULL, 0);
    HOST_CHECK(TakeFrom(Socket, NORMAL, Address, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(TakeFrom(Socket, NORMAL, NULL, &Length) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(TakeFrom(Socket, 0, Address, &Length) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(TakeFrom(Socket, URGENT, Address, &Length) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(TakeFrom(Socket, NORMAL | URGENT, Address, &Length) == STATUS_NOT_SUPPORTED);
    BadPage = Address;
    HOST_CHECK(TakeFrom(Socket, NORMAL, Address, &Length) == STATUS_ACCESS_VIOLATION);
    BadPage = &Length;
    HOST_CHECK(TakeFrom(Socket, NORMAL, Address, &Length) == STATUS_ACCESS_VIOLATION);
    BadPage = NULL;
    Length = 0;
    HOST_CHECK(TakeFrom(Socket, NORMAL, Address, &Length) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Unread(Socket) == 3);
    Length = MAXLONG;
    OnProbe = Measure;
    HOST_CHECK(TakeFrom(Socket, NORMAL, Address, &Length) == STATUS_SUCCESS && Length == 16);
    OnProbe = NULL;
    HOST_CHECK(MostProbed <= sizeof(Address));
    HOST_CHECK(!Unread(Socket) && TakeFrom(Socket, NORMAL, NULL, NULL) == STATUS_CANT_WAIT);

    /* No buffers are no mistake: the datagram is taken, and all of it is missing */
    ArriveDatagram(Socket, STATUS_SUCCESS, 1, "abc", 3, NULL, 0);
    SubmitBuffers(&Call, Socket, IOCTL_AFD_RECV_DATAGRAM, &Request, sizeof(Request), NULL, 0);
    HOST_CHECK(Done(&Call) == STATUS_BUFFER_OVERFLOW && Call.Io.Information == 0 && !Unread(Socket));
    CloseSocket(Socket);
}

/* Events that the program could not be told count as not told */
static VOID
LostAnswer(VOID)
{
    PAFD_ENUM_NETWORK_EVENTS_INFO Page = mmap(NULL, 0x1000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    PTEST_SOCKET Socket = ConnectedSocket(0);
    KEVENT Event;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    SelectEvents(Socket, &Event, AFD_EVENT_RECEIVE);
    Arrive(Socket, "abc", 3);
    HOST_CHECK(Event.Header.SignalState);
    Page->Event = &Event;
    mprotect(Page, 0x1000, PROT_READ);
    HOST_CHECK(Control(Socket, IOCTL_AFD_ENUM_NETWORK_EVENTS, Page, sizeof(*Page)) == STATUS_ACCESS_VIOLATION);
    HOST_CHECK(Event.Header.SignalState);
    mprotect(Page, 0x1000, PROT_READ | PROT_WRITE);
    HOST_CHECK(Control(Socket, IOCTL_AFD_ENUM_NETWORK_EVENTS, Page, sizeof(*Page)) == STATUS_SUCCESS);
    HOST_CHECK(Page->PollEvents == AFD_EVENT_RECEIVE && Page->Event == &Event && !Event.Header.SignalState);
    munmap(Page, 0x1000);
    CloseSocket(Socket);
}

VOID
TestCapture(VOID)
{
    Requests();
    Buffers();
    NoMemory();
    Reads();
    Senders();
    LostAnswer();
}
