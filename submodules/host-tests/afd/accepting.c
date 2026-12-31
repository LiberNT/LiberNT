/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The socket driver: listening, accept with and without a socket of its own, and refusing a connection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"
#include <libernt/tdiunix.h>

#define FILL 0xcc
#define IP   TDI_ADDRESS_TYPE_IP
#define IP6  TDI_ADDRESS_TYPE_IP6
#define UNIX TDI_ADDRESS_TYPE_UNIX

static const USHORT Types[] = { IP, IP6, UNIX };
static UCHAR Buffer[700];

/* An accept that names its socket. The library adds the lengths without looking for an overflow */
static VOID
StartAcceptInto(PCALL Call, PTEST_SOCKET Listener, PVOID Handle, PUCHAR Target, ULONG Receive, ULONG Local, ULONG Remote)
{
    AFD_SUPER_ACCEPT_INFO Info = { Handle, Receive, Local, Remote };

    SubmitBuffers(Call, Listener, IOCTL_AFD_SUPER_ACCEPT, Target, Receive + Local + Remote, &Info, sizeof(Info));
}

static VOID
StartAccept(PCALL Call, PTEST_SOCKET Listener, PTEST_SOCKET Socket, ULONG Receive, ULONG Local, ULONG Remote)
{
    RtlFillMemory(Buffer, sizeof(Buffer), FILL);
    StartAcceptInto(Call, Listener, &Socket->File, Buffer, Receive, Local, Remote);
}

static NTSTATUS
Refused(PTEST_SOCKET Listener, PVOID Handle, PUCHAR Target, ULONG Receive, ULONG Local, ULONG Remote)
{
    CALL Call;

    StartAcceptInto(&Call, Listener, Handle, Target, Receive, Local, Remote);
    HOST_CHECK_MSG(!IsWaiting(&Call), "%x, %x, %x waits", Receive, Local, Remote);
    if (IsWaiting(&Call))
        Cancel(&Call);
    HOST_CHECK(Call.Io.Information == 0);
    HOST_CHECK(IsListEmpty(&Listener->Fcb->PendingIrpList[FUNCTION_PREACCEPT]));
    return Done(&Call);
}

static VOID
StartWait(PCALL Call, PTEST_SOCKET Listener, ULONG Length)
{
    Submit(Call, Listener, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_WAIT_FOR_LISTEN, Length);
}

static BOOLEAN
Told(PCALL Call, USHORT Type, USHORT Number, PULONG Sequence)
{
    ULONG Space[40];
    ULONG Length = MakeAddress((PTRANSPORT_ADDRESS)Space, Type, Number, FALSE);

    if (Done(Call) != STATUS_SUCCESS || Call->Io.Information != FIELD_OFFSET(AFD_RECEIVED_ACCEPT_DATA, Address) + Length)
        return FALSE;
    *Sequence = Call->Request.Received.SequenceNumber;
    return !memcmp(&Call->Request.Received.Address, Space, Length);
}

static NTSTATUS
AcceptInto(PTEST_SOCKET Listener, ULONG Sequence, PVOID Handle)
{
    CALL Call;

    Call.Request.Accept = (AFD_ACCEPT_DATA){ 0, Sequence, Handle };
    Submit(&Call, Listener, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_ACCEPT, sizeof(Call.Request.Accept));
    HOST_CHECK(!IsWaiting(&Call) && Call.Io.Information == 0);
    return Done(&Call);
}

static NTSTATUS
Defer(PTEST_SOCKET Listener, ULONG Sequence, BOOLEAN Reject)
{
    CALL Call;

    Call.Request.Defer = (AFD_DEFER_ACCEPT_DATA){ Sequence, Reject };
    Submit(&Call, Listener, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_DEFER_ACCEPT, sizeof(Call.Request.Defer));
    return Done(&Call);
}

/* The socket has this connection and nothing else holds on to it */
static BOOLEAN
Has(PTEST_SOCKET Socket, PTEST_SOCKET Connection)
{
    CHAR Data[8];

    if (Socket->Fcb->Connection.Object != &Connection->Transport || Socket->Fcb->SharedData.State != SOCKET_STATE_CONNECTED)
        return FALSE;
    Arrive(Connection, "abc", 3);
    return Get(Socket, Data, sizeof(Data), TDI_RECEIVE_NORMAL) == 3 && !memcmp(Data, "abc", 3);
}

/* What accept() does once a connection is there */
static VOID
TakeFirst(PTEST_SOCKET Listener, PTEST_SOCKET Connection, USHORT Type, USHORT Number)
{
    PTEST_SOCKET Socket = NewSocket(0);
    ULONG Sequence;
    CALL Call;

    StartWait(&Call, Listener, sizeof(Call.Request));
    HOST_CHECK(Told(&Call, Type, Number, &Sequence));
    HOST_CHECK(AcceptInto(Listener, Sequence, &Socket->File) == STATUS_SUCCESS);
    HOST_CHECK(Has(Socket, Connection));
    CloseSocket(Socket);
    HOST_CHECK(Connection->Closed);
}

/* The address from the start of its area, its length in the last two bytes, and nothing between them */
static BOOLEAN
AddressIs(const UCHAR *Area, ULONG Length, USHORT Type, USHORT Number, BOOLEAN Local)
{
    ULONG Space[40], Index;
    PTRANSPORT_ADDRESS Address = (PTRANSPORT_ADDRESS)Space;
    USHORT Size;

    MakeAddress(Address, Type, Number, Local);
    Size = Address->Address[0].AddressLength + sizeof(USHORT);
    if (memcmp(Area, &Address->Address[0].AddressType, Size) || memcmp(Area + Length - sizeof(Size), &Size, sizeof(Size)))
        return FALSE;
    for (Index = Size; Index < Length - sizeof(Size); Index++)
    {
        if (Area[Index] != FILL)
            return FALSE;
    }
    return TRUE;
}

/* Each length has to fit on its own, a sum that wraps around must not hide that */
static VOID
Lengths(VOID)
{
    static const ULONG Bad[][3] =
    {
        { 0xfffffff0, 0x20, 0x20 }, { 0x20, 0xfffffff0, 0x20 }, { 0x20, 0x20, 0xfffffff0 }, { 0, 0xffffffe0, 0x20 },
        { 0xffffffe0, 0, 0x20 }, { 0xffffffff, 0xffffffff, 0x22 }, { 0x80000000, 0x80000000, 0x20 },
        { 0x80000000, 0x20, 0x80000000 }, { 0, 0x80000020, 0x80000000 },
        { 0xffffffc0, 0x20, 0x20 }, { 0xffffffff, 0, 0x101 }, { 0, 0, 0 }, { 0x20, 0, 0 }, { 0, 0x20, 0 }, { 0, 0x20, 1 }, { 0, 0x20, 7 },
    };
    static const ULONG Good[][3] = { { 0, 0, 8 }, { 0, 0x20, 8 }, { 8, 0, 0x20 }, { 0, 1, 0x20 }, { 0x100, 0x20, 0x20 } };
    PTEST_SOCKET Listener = ListeningSocket(IP), Socket = NewSocket(0);
    AFD_SUPER_ACCEPT_INFO Info;
    ULONG Index, Missing;
    CALL Call;

    for (Index = 0; Index < RTL_NUMBER_OF(Bad); Index++)
    {
        HandleAccess = 0x1234;
        RtlFillMemory(Buffer, sizeof(Buffer), FILL);
        HOST_CHECK_MSG(Refused(Listener, &Socket->File, Buffer, Bad[Index][0], Bad[Index][1], Bad[Index][2]) == STATUS_BUFFER_TOO_SMALL,
                       "%x, %x, %x", Bad[Index][0], Bad[Index][1], Bad[Index][2]);
        HOST_CHECK(HandleAccess == 0x1234 && !Socket->Fcb->SuperAcceptIrp);
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Good); Index++)
    {
        for (Missing = 0; Missing < 2; Missing++)
        {
            Info = (AFD_SUPER_ACCEPT_INFO){ &Socket->File, Good[Index][0], Good[Index][1], Good[Index][2] };
            SubmitBuffers(&Call, Listener, IOCTL_AFD_SUPER_ACCEPT, Buffer,
                          Good[Index][0] + Good[Index][1] + Good[Index][2] - Missing, &Info, sizeof(Info));
            HOST_CHECK(IsWaiting(&Call) == !Missing);
            if (IsWaiting(&Call))
                Cancel(&Call);
            HOST_CHECK(Done(&Call) == (Missing ? STATUS_BUFFER_TOO_SMALL : STATUS_CANCELLED));
        }
    }
    CloseSocket(Socket);
    CloseSocket(Listener);
}

/* Of several mistakes the first one in this order is told: the request, the listener, the lengths, the buffer, the handle, its socket */
static VOID
Mistakes(VOID)
{
    PTEST_SOCKET Listener = ListeningSocket(IP), Socket = NewSocket(0), Bound = BoundSocket(IP), Fresh = NewSocket(0);
    PTEST_SOCKET Datagram = DatagramSocket(), Connected = ConnectedSocket(0), Other = NewSocket(0);
    PTEST_SOCKET NewDatagram = NewSocket(AFD_ENDPOINT_CONNECTIONLESS | AFD_ENDPOINT_MESSAGE_ORIENTED);
    PTEST_SOCKET Busy[] = { Bound, Listener, Datagram, Connected, NewDatagram, Other };
    PTEST_SOCKET Silent[] = { Bound, Fresh, Datagram, Connected };
    static UCHAR NoSocket;
    AFD_SUPER_ACCEPT_INFO Info = { &Socket->File, 0, 0x20, 0x20 };
    FILE_OBJECT Foreign = { 0 };
    ULONG Index;
    CALL Call, Waiting;

    SubmitBuffers(&Call, Fresh, IOCTL_AFD_SUPER_ACCEPT, Buffer, 0x40, &Info, sizeof(Info) - 1);
    HOST_CHECK(Done(&Call) == STATUS_INVALID_PARAMETER);
    SubmitBuffers(&Call, Listener, IOCTL_AFD_SUPER_ACCEPT, Buffer, 0x40, NULL, sizeof(Info));
    HOST_CHECK(Done(&Call) == STATUS_INVALID_PARAMETER);
    SubmitBuffers(&Call, Fresh, IOCTL_AFD_SUPER_ACCEPT, Buffer, 0x40, (PVOID)0x1000, sizeof(Info));
    HOST_CHECK(Done(&Call) == STATUS_ACCESS_VIOLATION);

    BadHandle = &NoSocket;
    BadPage = Buffer;
    for (Index = 0; Index < RTL_NUMBER_OF(Silent); Index++)
    {
        HOST_CHECK(Refused(Silent[Index], &NoSocket, Buffer, 0, 0x20, 0) == STATUS_INVALID_PARAMETER);
        HOST_CHECK(Refused(Silent[Index], &Socket->File, NULL, 0, 0x20, 0x20) == STATUS_INVALID_PARAMETER);
    }
    HOST_CHECK(Refused(Listener, &NoSocket, Buffer, 0, 0x20, 0) == STATUS_BUFFER_TOO_SMALL);
    HandleAccess = 0x1234;
    HOST_CHECK(Refused(Listener, &NoSocket, Buffer, 0, 0x20, 0x20) == STATUS_ACCESS_VIOLATION);
    HOST_CHECK(Refused(Listener, &Socket->File, NULL, 0, 0x20, 0x20) == STATUS_ACCESS_VIOLATION);
    HOST_CHECK(HandleAccess == 0x1234);
    BadPage = NULL;

    HOST_CHECK(Refused(Listener, &NoSocket, Buffer, 0, 0x20, 0x20) == STATUS_INVALID_HANDLE);
    HOST_CHECK(HandleAccess == 0 && HandleMode == UserMode);
    BadHandle = NULL;
    Foreign.DeviceObject = TransportDevice;
    HOST_CHECK(Refused(Listener, &Foreign, Buffer, 0, 0x20, 0x20) == STATUS_INVALID_HANDLE);

    StartAccept(&Waiting, Listener, Other, 0, 0x20, 0x20);
    for (Index = 0; Index < RTL_NUMBER_OF(Busy); Index++)
    {
        StartAcceptInto(&Call, Listener, &Busy[Index]->File, Buffer, 0, 0x20, 0x20);
        HOST_CHECK_MSG(!IsWaiting(&Call), "socket %u", Index);
        if (IsWaiting(&Call))
            Cancel(&Call);
        HOST_CHECK_MSG(Done(&Call) == STATUS_INVALID_PARAMETER, "socket %u", Index);
    }
    HOST_CHECK(IsWaiting(&Waiting) && Other->Fcb->SuperAcceptIrp == Waiting.Irp);
    Cancel(&Waiting);
    HOST_CHECK(Done(&Waiting) == STATUS_CANCELLED);

    CloseSocket(NewDatagram);
    CloseSocket(Other);
    CloseSocket(Connected);
    CloseSocket(Datagram);
    CloseSocket(Fresh);
    CloseSocket(Bound);
    CloseSocket(Socket);
    CloseSocket(Listener);
}

/* A connection whose addresses do not fit stays in the queue, and the socket can be used again */
static VOID
Fitting(VOID)
{
    PTEST_SOCKET Listener, Socket, Connection;
    ULONG Kind, Index, Need, Local, Remote;
    BOOLEAN Early, Fits;
    USHORT Type;
    CALL Call;

    for (Kind = 0; Kind < RTL_NUMBER_OF(Types); Kind++)
    {
        Type = Types[Kind];
        Need = TaLengthOfTransportAddressByType(Type);
        Listener = ListeningSocket(Type);
        for (Index = 0; Index < 20; Index++)
        {
            const ULONG Sizes[] = { Need - 1, Need, Need + 1, Need + 10 };

            Early = Index >= 10;
            Local = Index % 10 < 8 ? Sizes[Index % 10 / 2] : 0;
            Remote = Sizes[Index % 2];
            Fits = Remote >= Need && (!Local || Local >= Need);
            Socket = NewSocket(0);
            AddressQuestions = 0;
            if (Early)
                Connection = Connect(Listener, (USHORT)Index);
            StartAccept(&Call, Listener, Socket, 0, Local, Remote);
            HOST_CHECK(Call.Returned == STATUS_PENDING && IsWaiting(&Call) == !Early);
            if (!Early)
                Connection = Connect(Listener, (USHORT)Index);
            HOST_CHECK_MSG(Done(&Call) == (Fits ? STATUS_SUCCESS : STATUS_BUFFER_TOO_SMALL), "type %u: %x, %x", Type, Local, Remote);
            HOST_CHECK(Call.Io.Information == 0 && !Socket->Fcb->SuperAcceptIrp);
            HOST_CHECK(Local || !AddressQuestions);
            if (!Fits)
            {
                HOST_CHECK(Events(Listener) == AFD_EVENT_ACCEPT);
                StartAccept(&Call, Listener, Socket, 0, Local = Need + 3, Remote = Need + 5);
                HOST_CHECK(Done(&Call) == STATUS_SUCCESS);
            }
            HOST_CHECK(!Local || AddressIs(Buffer, Local, Type, 0, TRUE));
            HOST_CHECK(AddressIs(Buffer + Local, Remote, Type, (USHORT)Index, FALSE));
            HOST_CHECK(Buffer[Local + Remote] == FILL);
            HOST_CHECK(Has(Socket, Connection) && Events(Listener) == 0);
            CloseSocket(Socket);
            HOST_CHECK(Connection->Closed);
        }
        Connection = Connect(Listener, 77);
        Socket = NewSocket(0);
        StartAccept(&Call, Listener, Socket, 0, Need, Need - 1);
        HOST_CHECK(Done(&Call) == STATUS_BUFFER_TOO_SMALL);
        CloseSocket(Socket);
        TakeFirst(Listener, Connection, Type, 77);
        CloseSocket(Listener);
    }
}

/* The oldest request gets the connection. One that it does not fit leaves it to the next */
static VOID
Several(VOID)
{
    PTEST_SOCKET Listener = ListeningSocket(IP), Sockets[4], Connections[2];
    static UCHAR Targets[4][0x40];
    ULONG Index;
    CALL Calls[4];

    for (Index = 0; Index < 4; Index++)
    {
        Sockets[Index] = NewSocket(0);
        StartAcceptInto(&Calls[Index], Listener, &Sockets[Index]->File, Targets[Index], 0, 0x20, Index == 1 ? 0x10 : 0x20);
        HOST_CHECK(IsWaiting(&Calls[Index]));
    }
    Connections[0] = Connect(Listener, 1);
    HOST_CHECK(!IsWaiting(&Calls[0]) && IsWaiting(&Calls[1]) && IsWaiting(&Calls[2]) && Has(Sockets[0], Connections[0]));
    Connections[1] = Connect(Listener, 2);
    HOST_CHECK(!IsWaiting(&Calls[1]) && !IsWaiting(&Calls[2]) && IsWaiting(&Calls[3]) && Has(Sockets[2], Connections[1]));
    HOST_CHECK(Events(Listener) == 0);
    HOST_CHECK(Done(&Calls[0]) == STATUS_SUCCESS && Done(&Calls[1]) == STATUS_BUFFER_TOO_SMALL && Done(&Calls[2]) == STATUS_SUCCESS);
    CloseSocket(Listener);
    HOST_CHECK(Done(&Calls[3]) == STATUS_CANCELLED);
    HOST_CHECK(Has(Sockets[0], Connections[0]));
    for (Index = 0; Index < 4; Index++)
        CloseSocket(Sockets[Index]);

    /* A socket that is closed takes its own request with it */
    Listener = ListeningSocket(IP);
    for (Index = 0; Index < 3; Index++)
    {
        Sockets[Index] = NewSocket(0);
        StartAcceptInto(&Calls[Index], Listener, &Sockets[Index]->File, Targets[Index], 0, 0x20, 0x20);
    }
    CloseSocket(Sockets[1]);
    HOST_CHECK(IsWaiting(&Calls[0]) && !IsWaiting(&Calls[1]) && IsWaiting(&Calls[2]));
    HOST_CHECK(Done(&Calls[1]) == STATUS_CANCELLED);
    Cancel(&Calls[0]);
    HOST_CHECK(Done(&Calls[0]) == STATUS_CANCELLED && IsWaiting(&Calls[2]));
    Connections[0] = Connect(Listener, 3);
    HOST_CHECK(Done(&Calls[2]) == STATUS_SUCCESS && Has(Sockets[2], Connections[0]));
    CloseSocket(Sockets[0]);
    CloseSocket(Sockets[2]);

    /* One that is told of a connection ends the round, whoever waits behind it */
    Sockets[0] = NewSocket(0);
    StartWait(&Calls[0], Listener, 8);
    StartWait(&Calls[1], Listener, sizeof(Calls[1].Request));
    StartWait(&Calls[2], Listener, sizeof(Calls[2].Request));
    StartAcceptInto(&Calls[3], Listener, &Sockets[0]->File, Targets[3], 0, 0x20, 0x20);
    Connections[0] = Connect(Listener, 4);
    HOST_CHECK(!IsWaiting(&Calls[0]) && !IsWaiting(&Calls[1]) && IsWaiting(&Calls[2]) && IsWaiting(&Calls[3]));
    HOST_CHECK(Done(&Calls[0]) == STATUS_BUFFER_TOO_SMALL && Told(&Calls[1], IP, 4, &Index));
    CloseSocket(Listener);
    HOST_CHECK(Done(&Calls[2]) == STATUS_CANCELLED && Done(&Calls[3]) == STATUS_CANCELLED && Connections[0]->Closed);
    CloseSocket(Sockets[0]);
}

/* The event is set for each connection, and again after an accept if there is another one */
static VOID
Selected(VOID)
{
    PTEST_SOCKET Listener = ListeningSocket(IP), Socket = NewSocket(0), First, Second;
    ULONG Number;
    KEVENT Event;
    CALL Call;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    SelectEvents(Listener, &Event, AFD_EVENT_ACCEPT);
    HOST_CHECK(!Event.Header.SignalState);
    First = Connect(Listener, 1);
    HOST_CHECK(Event.Header.SignalState && Enumerate(Listener, &Event, NULL) == AFD_EVENT_ACCEPT);
    Second = Connect(Listener, 2);
    HOST_CHECK(!Event.Header.SignalState && Enumerate(Listener, &Event, NULL) == 0);
    StartWait(&Call, Listener, sizeof(Call.Request));
    HOST_CHECK(Told(&Call, IP, 1, &Number) && !Event.Header.SignalState);
    HOST_CHECK(AcceptInto(Listener, Number, &Socket->File) == STATUS_SUCCESS && Has(Socket, First));
    HOST_CHECK(Event.Header.SignalState && Enumerate(Listener, &Event, NULL) == AFD_EVENT_ACCEPT);
    TakeFirst(Listener, Second, IP, 2);
    HOST_CHECK(!Event.Header.SignalState && Enumerate(Listener, &Event, NULL) == 0);
    SelectEvents(Listener, NULL, 0);
    CloseSocket(Socket);
    CloseSocket(Listener);
}

/* An accept that wants data ends with the first bytes, or with the connection */
static VOID
FirstData(VOID)
{
    enum { DATA, MORE, BEFORE, END, RESET, CANCEL, SOCKET_CLOSED, LISTENER_CLOSED, WAYS };
    PTEST_SOCKET Listener, Socket, Connection;
    NTSTATUS Expected;
    CHAR Rest[8];
    ULONG Way;
    CALL Call;

    for (Way = 0; Way < WAYS; Way++)
    {
        Listener = ListeningSocket(IP);
        Socket = NewSocket(0);
        Expected = STATUS_SUCCESS;
        if (Way == BEFORE)
        {
            Connection = Connect(Listener, 5);
            Arrive(Connection, "1234567890", 10);
        }
        StartAccept(&Call, Listener, Socket, 8, 0x20, 0x20);
        if (Way != BEFORE)
        {
            Connection = Connect(Listener, 5);
            HOST_CHECK(IsWaiting(&Call) && Socket->Fcb->SuperAcceptIrp == Call.Irp && Events(Listener) == 0);
        }
        if (Way == DATA || Way == LISTENER_CLOSED)
        {
            if (Way == LISTENER_CLOSED)
                CleanUp(Listener);
            HOST_CHECK(IsWaiting(&Call));
            Arrive(Connection, "123", 3);
        }
        else if (Way == MORE)
            Arrive(Connection, "1234567890", 10);
        else if (Way == END)
            End(Connection, STATUS_SUCCESS);
        else if (Way == RESET)
            End(Connection, Expected = STATUS_CONNECTION_RESET);
        else if (Way == CANCEL)
        {
            Cancel(&Call);
            Expected = STATUS_CANCELLED;
        }
        else if (Way == SOCKET_CLOSED)
        {
            CleanUp(Socket);
            Expected = STATUS_CONNECTION_ABORTED;
        }
        HOST_CHECK_MSG(Done(&Call) == Expected, "way %u: %x", Way, Call.Io.Status);
        HOST_CHECK(Call.Io.Information == (Way == DATA || Way == LISTENER_CLOSED ? 3 : Way == MORE || Way == BEFORE ? 8 : 0));
        HOST_CHECK(!memcmp(Buffer, "12345678", Call.Io.Information));
        HOST_CHECK(Call.Io.Information == 8 || Buffer[Call.Io.Information] == FILL);
        HOST_CHECK(AddressIs(Buffer + 8, 0x20, IP, 0, TRUE) && AddressIs(Buffer + 0x28, 0x20, IP, 5, FALSE));
        HOST_CHECK(Socket->CleanedUp || !Socket->Fcb->SuperAcceptIrp);
        if (Way == MORE || Way == BEFORE)
            HOST_CHECK(Get(Socket, Rest, sizeof(Rest), TDI_RECEIVE_NORMAL) == 2 && !memcmp(Rest, "90", 2));
        if (Way == CANCEL)
        {
            HOST_CHECK(Has(Socket, Connection) && Refused(Listener, &Socket->File, Buffer, 0, 0x20, 0x20) == STATUS_INVALID_PARAMETER);
        }
        CloseSocket(Socket);
        CloseSocket(Listener);
        HOST_CHECK(Connection->Closed);
    }
}

/* An accept without a socket is told the number of the connection, which stays in the queue until a socket takes it */
static VOID
Numbers(VOID)
{
    PTEST_SOCKET Listener, Socket, Connections[3], Fresh = NewSocket(0), Bound = BoundSocket(IP);
    ULONG Kind, Index, Length, Numbers[3];
    FILE_OBJECT Foreign = { 0 };
    USHORT Type;
    CALL Call;

    StartWait(&Call, Bound, sizeof(Call.Request));
    HOST_CHECK(!IsWaiting(&Call) && Done(&Call) == STATUS_INVALID_PARAMETER);
    StartWait(&Call, Fresh, sizeof(Call.Request));
    HOST_CHECK(!IsWaiting(&Call) && Done(&Call) == STATUS_INVALID_PARAMETER);
    for (Kind = 0; Kind < RTL_NUMBER_OF(Types); Kind++)
    {
        Type = Types[Kind];
        Length = FIELD_OFFSET(AFD_RECEIVED_ACCEPT_DATA, Address) + TaLengthOfTransportAddressByType(Type);
        Listener = ListeningSocket(Type);
        StartWait(&Call, Listener, Length);
        HOST_CHECK(IsWaiting(&Call) && Events(Listener) == 0);
        Cancel(&Call);
        HOST_CHECK(Done(&Call) == STATUS_CANCELLED);
        CancelledBefore = TRUE;
        StartWait(&Call, Listener, Length);
        CancelledBefore = FALSE;
        HOST_CHECK(Call.Returned == STATUS_CANCELLED && Done(&Call) == STATUS_CANCELLED);

        StartWait(&Call, Listener, Length);
        for (Index = 0; Index < 3; Index++)
            Connections[Index] = Connect(Listener, (USHORT)(Index + 10));
        HOST_CHECK(Told(&Call, Type, 10, &Numbers[0]) && Events(Listener) == AFD_EVENT_ACCEPT);
        StartWait(&Call, Listener, Length - 1);
        HOST_CHECK(Call.Io.Information == 0 && Done(&Call) == STATUS_BUFFER_TOO_SMALL);
        StartWait(&Call, Listener, 0);
        HOST_CHECK(Done(&Call) == STATUS_BUFFER_TOO_SMALL);

        HOST_CHECK(AcceptInto(Listener, Numbers[0] + 1000, &Fresh->File) == STATUS_UNSUCCESSFUL);
        HOST_CHECK(AcceptInto(Listener, Numbers[0], &Bound->File) == STATUS_INVALID_PARAMETER);
        HOST_CHECK(AcceptInto(Listener, Numbers[0], &Listener->File) == STATUS_INVALID_PARAMETER);
        BadHandle = &Numbers;
        HOST_CHECK(AcceptInto(Listener, Numbers[0], &Numbers) == STATUS_INVALID_HANDLE);
        BadHandle = NULL;
        Foreign.DeviceObject = TransportDevice;
        HOST_CHECK(AcceptInto(Listener, Numbers[0], &Foreign) == STATUS_INVALID_HANDLE);
        Submit(&Call, Listener, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_ACCEPT, sizeof(Call.Request.Accept) - 1);
        HOST_CHECK(Done(&Call) == STATUS_INVALID_PARAMETER);

        Socket = NewSocket(0);
        HOST_CHECK(AcceptInto(Listener, Numbers[0], &Socket->File) == STATUS_SUCCESS && Has(Socket, Connections[0]));
        HOST_CHECK(HandleAccess == 0 && Events(Listener) == AFD_EVENT_ACCEPT);
        HOST_CHECK(AcceptInto(Listener, Numbers[0], &Fresh->File) == STATUS_UNSUCCESSFUL);
        StartWait(&Call, Listener, Length);
        HOST_CHECK(Told(&Call, Type, 11, &Numbers[1]) && Numbers[1] != Numbers[0]);
        HOST_CHECK(AcceptInto(Listener, Numbers[1], &Socket->File) == STATUS_INVALID_PARAMETER);
        CloseSocket(Socket);

        TakeFirst(Listener, Connections[1], Type, 11);
        TakeFirst(Listener, Connections[2], Type, 12);
        HOST_CHECK(Events(Listener) == 0);

        SetSocket(Listener, AFD_INFO_BLOCKING_MODE, TRUE);
        StartWait(&Call, Listener, Length);
        HOST_CHECK(Call.Returned == STATUS_CANT_WAIT && Done(&Call) == STATUS_CANT_WAIT);
        SetSocket(Listener, AFD_INFO_BLOCKING_MODE, FALSE);

        /* A listener that is closed takes its connections and waiting accepts with it */
        Connections[0] = Connect(Listener, 20);
        Connections[1] = Connect(Listener, 21);
        CloseSocket(Listener);
        HOST_CHECK(Connections[0]->Closed && Connections[1]->Closed);
        Listener = ListeningSocket(Type);
        StartWait(&Call, Listener, Length);
        CloseSocket(Listener);
        HOST_CHECK(Done(&Call) == STATUS_CANCELLED);
    }
    CloseSocket(Bound);
    CloseSocket(Fresh);
}

static VOID
Deferring(VOID)
{
    PTEST_SOCKET Listener = ListeningSocket(IP), Bound = BoundSocket(IP), First, Second;
    ULONG Number;
    CALL Call;

    First = Connect(Listener, 1);
    Second = Connect(Listener, 2);
    StartWait(&Call, Listener, sizeof(Call.Request));
    HOST_CHECK(Told(&Call, IP, 1, &Number));
    HOST_CHECK(Defer(Bound, Number, TRUE) == STATUS_INVALID_PARAMETER && Defer(Listener, Number + 1000, TRUE) == STATUS_INVALID_PARAMETER);
    Submit(&Call, Listener, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_DEFER_ACCEPT, sizeof(Call.Request.Defer) - 1);
    HOST_CHECK(Done(&Call) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Defer(Listener, Number, FALSE) == STATUS_SUCCESS && !First->Closed);
    StartWait(&Call, Listener, sizeof(Call.Request));
    HOST_CHECK(Told(&Call, IP, 1, &Number));
    HOST_CHECK(Defer(Listener, Number, TRUE) == STATUS_SUCCESS && First->Closed && Events(Listener) == AFD_EVENT_ACCEPT);
    StartWait(&Call, Listener, sizeof(Call.Request));
    HOST_CHECK(Told(&Call, IP, 2, &Number));
    HOST_CHECK(Defer(Listener, Number, TRUE) == STATUS_SUCCESS && Second->Closed && Events(Listener) == 0);
    HOST_CHECK(Defer(Listener, Number, TRUE) == STATUS_INVALID_PARAMETER);
    CloseSocket(Bound);
    CloseSocket(Listener);
}

/* A socket that cannot listen stays bound and may try again */
static VOID
Starting(VOID)
{
    PTEST_SOCKET Listener = BoundSocket(IP), Fresh = NewSocket(0), Connection;
    AFD_LISTEN_DATA *Data = malloc(sizeof(*Data) - 1);
    CALL Call;

    HOST_CHECK(Listen(Fresh) == STATUS_INVALID_PARAMETER);
    RtlZeroMemory(Data, sizeof(*Data) - 1);
    SubmitBuffers(&Call, Listener, IOCTL_AFD_START_LISTEN, Data, sizeof(*Data) - 1, NULL, 0);
    HOST_CHECK(Done(&Call) == STATUS_INVALID_PARAMETER);
    free(Data);
    SubmitBuffers(&Call, Listener, IOCTL_AFD_START_LISTEN, NULL, sizeof(*Data), NULL, 0);
    HOST_CHECK(Done(&Call) == STATUS_ACCESS_VIOLATION);
    SubmitBuffers(&Call, Listener, IOCTL_AFD_START_LISTEN, (PVOID)0x1000, sizeof(*Data), NULL, 0);
    HOST_CHECK(Done(&Call) == STATUS_ACCESS_VIOLATION);

    OpenStatus = STATUS_TOO_MANY_OPENED_FILES;
    HOST_CHECK(Listen(Listener) == STATUS_TOO_MANY_OPENED_FILES);
    OpenStatus = STATUS_SUCCESS;
    ForgetConnections();
    Connection = Connect(Listener = (CloseSocket(Listener), ListeningSocket(IP)), 1);
    TakeFirst(Listener, Connection, IP, 1);
    HOST_CHECK(Listen(Listener) == STATUS_INVALID_PARAMETER);
    CloseSocket(Listener);

    Listener = BoundSocket(IP);
    HOST_CHECK(Listen(Listener) == STATUS_SUCCESS);
    CloseSocket(Listener);
    ForgetConnections();

    Listener = BoundSocket(IP);
    ListenStatus = STATUS_INVALID_CONNECTION;
    HOST_CHECK(Listen(Listener) == STATUS_INVALID_CONNECTION);
    ListenStatus = STATUS_SUCCESS;
    HOST_CHECK(Listener->Fcb->SharedData.State == SOCKET_STATE_BOUND && OpenConnections == 0);
    HOST_CHECK(Listen(Listener) == STATUS_SUCCESS);
    TakeFirst(Listener, Connect(Listener, 2), IP, 2);
    CloseSocket(Listener);

    /* A listen that the transport ends by itself, and a second connection that it does not open */
    Listener = ListeningSocket(IP);
    FailListen(Listener, STATUS_INSUFFICIENT_RESOURCES);
    CloseSocket(Listener);
    Listener = ListeningSocket(IP);
    OpenStatus = STATUS_TOO_MANY_OPENED_FILES;
    Connection = Connect(Listener, 3);
    OpenStatus = STATUS_SUCCESS;
    TakeFirst(Listener, Connection, IP, 3);
    CloseSocket(Listener);
    CloseSocket(Fresh);
}

/* The transport does not associate the connection it has opened */
static VOID
NotAssociated(VOID)
{
    PTEST_SOCKET Listener = ListeningSocket(IP), Second = BoundSocket(IP);

    AssociateStatus = STATUS_INVALID_HANDLE;
    HOST_CHECK(Listen(Second) == STATUS_INVALID_HANDLE);
    AssociateStatus = STATUS_SUCCESS;
    HOST_CHECK(OpenConnections == 1 && Listen(Second) == STATUS_SUCCESS);
    TakeFirst(Second, Connect(Second, 2), IP, 2);
    CloseSocket(Second);
    CloseSocket(Listener);
}

/* Whatever allocation fails, the connection stays or is closed, and the next accept works */
static VOID
Memory(VOID)
{
    PTEST_SOCKET Listener, Socket, Connection;
    NTSTATUS Status;
    ULONG Number;
    LONG Fail;
    CALL Call;

    for (Fail = 0; Fail < 40; Fail++)
    {
        Listener = ListeningSocket(IP);
        Connection = Connect(Listener, 1);
        Socket = NewSocket(0);
        RtlFillMemory(Buffer, sizeof(Buffer), FILL);
        Call.Irp = NULL;
        Socket->References = HostObjectReferences;
        HostPoolFailAfter = Fail + 1;
        StartAccept(&Call, Listener, Socket, 0, 0x20, 0x20);
        HostPoolFailAfter = -1;
        HOST_CHECK(!IsWaiting(&Call));
        Status = Done(&Call);
        if (NT_SUCCESS(Status))
        {
            HOST_CHECK(Has(Socket, Connection));
        }
        else if (Socket->Fcb->Connection.Object)
        {
            HOST_CHECK(Refused(Listener, &Socket->File, Buffer, 0, 0x20, 0x20) == STATUS_INVALID_PARAMETER);
        }
        else
        {
            HOST_CHECK(!IsListEmpty(&Listener->Fcb->PendingConnections) && !Connection->Closed);
            HOST_CHECK(Held(Socket) == 0 && !Socket->Fcb->Connection.Object && !Socket->Fcb->SuperAcceptIrp);
            StartAccept(&Call, Listener, Socket, 0, 0x20, 0x20);
            HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Has(Socket, Connection));
        }
        CloseSocket(Socket);
        HOST_CHECK(Connection->Closed);
        TakeFirst(Listener, Connect(Listener, 2), IP, 2);
        CloseSocket(Listener);

        Listener = ListeningSocket(IP);
        Connection = Connect(Listener, 1);
        Socket = NewSocket(0);
        StartWait(&Call, Listener, sizeof(Call.Request));
        HOST_CHECK(Told(&Call, IP, 1, &Number));
        HostPoolFailAfter = Fail + 1;
        Status = AcceptInto(Listener, Number, &Socket->File);
        HostPoolFailAfter = -1;
        if (!NT_SUCCESS(Status) && !IsListEmpty(&Listener->Fcb->PendingConnections))
        {
            HOST_CHECK(!Socket->Fcb->Connection.Object);
            Status = AcceptInto(Listener, Number, &Socket->File);
            HOST_CHECK(Status == STATUS_SUCCESS);
        }
        HOST_CHECK(!NT_SUCCESS(Status) || Has(Socket, Connection));
        CloseSocket(Socket);
        HOST_CHECK(Connection->Closed);
        CloseSocket(Listener);

        /* While the connection comes in, and while the socket begins to listen */
        Listener = ListeningSocket(IP);
        HostPoolFailAfter = Fail;
        Connection = Connect(Listener, 3);
        HostPoolFailAfter = -1;
        HOST_CHECK(Connection->Closed == IsListEmpty(&Listener->Fcb->PendingConnections));
        CloseSocket(Listener);
        Listener = BoundSocket(IP);
        HostPoolFailAfter = Fail + 1;
        Status = Listen(Listener);
        HostPoolFailAfter = -1;
        HOST_CHECK(NT_SUCCESS(Status) || Listen(Listener) == STATUS_SUCCESS);
        TakeFirst(Listener, Connect(Listener, 4), IP, 4);
        CloseSocket(Listener);
    }
}

/* The transport cannot tell the address of a connection that has broken meanwhile. Nobody can use it, so it does not stay */
static VOID
Broken(VOID)
{
    PTEST_SOCKET Listener = ListeningSocket(IP), Socket = NewSocket(0), Connection, Next;
    CALL Call;

    Connection = Connect(Listener, 1);
    Next = Connect(Listener, 2);
    AddressStatus = STATUS_INVALID_CONNECTION;
    StartAccept(&Call, Listener, Socket, 0, 0x20, 0x20);
    AddressStatus = STATUS_SUCCESS;
    HOST_CHECK(Done(&Call) == STATUS_INVALID_CONNECTION);
    HOST_CHECK(Connection->Closed && !Socket->Fcb->SuperAcceptIrp);
    Connection = Next;
    Next = Connect(Listener, 5);
    WrongAddressLength = 0x4000;
    StartAccept(&Call, Listener, Socket, 0, 0x20, 0x20);
    WrongAddressLength = 0;
    HOST_CHECK(!NT_SUCCESS(Done(&Call)) && Connection->Closed && !Next->Closed);
    StartAccept(&Call, Listener, Socket, 0, 0x20, 0x20);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Has(Socket, Next));
    CloseSocket(Socket);

    /* It breaks a little later: the socket has it, and the first receive is told */
    Connection = Connect(Listener, 3);
    Next = Connect(Listener, 4);
    Connection->Refuse = STATUS_CONNECTION_RESET;
    Socket = NewSocket(0);
    StartAccept(&Call, Listener, Socket, 0, 0x20, 0x20);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Io.Information == 0);
    HOST_CHECK(Get(Socket, Buffer, 8, TDI_RECEIVE_NORMAL) == STATUS_CONNECTION_RESET);
    HOST_CHECK(Refused(Listener, &Socket->File, Buffer, 0, 0x20, 0x20) == STATUS_INVALID_PARAMETER);
    CloseSocket(Socket);
    HOST_CHECK(Connection->Closed);
    TakeFirst(Listener, Next, IP, 4);
    CloseSocket(Listener);
}

static PTEST_SOCKET LateListener, LateConnection;

static VOID
ConnectLate(VOID)
{
    LateConnection = Connect(LateListener, 6);
}

static PTEST_SOCKET LateSocket;
static CALL LateAccept, LateWait;

static VOID
AcceptLate(VOID)
{
    StartAccept(&LateAccept, LateListener, LateSocket, 0, 0x20, 0x20);
    StartWait(&LateWait, LateListener, sizeof(LateWait.Request));
}

static VOID
AcceptAtNextLock(VOID)
{
    OnLock = AcceptLate;
}

static VOID
ConnectAtNextLock(VOID)
{
    OnLock = ConnectLate;
}

/* The connection comes when one of the two sockets has begun to close */
static VOID
Closing(VOID)
{
    PTEST_SOCKET Listener = ListeningSocket(IP), Socket = NewSocket(0);
    CALL Call;

    LateListener = Listener;
    LateConnection = NULL;
    StartAccept(&Call, Listener, Socket, 0, 0x20, 0x20);
    OnLock = ConnectAtNextLock;
    CleanUp(Socket);
    HOST_CHECK(!OnLock && LateConnection && !LateConnection->Closed);
    HOST_CHECK(Done(&Call) == STATUS_CANCELLED);
    HOST_CHECK(Refused(Listener, &Socket->File, Buffer, 0, 0x20, 0x20) == STATUS_INVALID_PARAMETER);
    CloseSocket(Socket);
    TakeFirst(Listener, LateConnection, IP, 6);

    LateSocket = Socket = NewSocket(0);
    OnLock = AcceptAtNextLock;
    CleanUp(Socket);
    HOST_CHECK(!OnLock && !IsWaiting(&LateAccept) && Done(&LateAccept) == STATUS_INVALID_PARAMETER && IsWaiting(&LateWait));
    Cancel(&LateWait);
    HOST_CHECK(Done(&LateWait) == STATUS_CANCELLED);
    CloseSocket(Socket);

    LateSocket = Socket = NewSocket(0);
    OnLock = AcceptAtNextLock;
    CleanUp(Listener);
    HOST_CHECK(!OnLock && !IsWaiting(&LateAccept) && Done(&LateAccept) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(!IsWaiting(&LateWait) && Done(&LateWait) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Refused(Listener, &Socket->File, Buffer, 0, 0x20, 0x20) == STATUS_INVALID_PARAMETER);
    StartWait(&Call, Listener, sizeof(Call.Request));
    HOST_CHECK(!IsWaiting(&Call) && Done(&Call) == STATUS_INVALID_PARAMETER);
    CloseSocket(Listener);
    CloseSocket(Socket);
}

static VOID
Requests32(VOID)
{
    PTEST_SOCKET Listener = ListeningSocket(IP), Socket = NewSocket(0), Connection;
    AFD_SUPER_ACCEPT_INFO32 Info;
    CALL Call;

    Info.AcceptHandle = (ULONG)(ULONG_PTR)&Socket->File;
    Info.ReceiveDataLength = 0;
    Info.LocalAddressLength = 0x20;
    Info.RemoteAddressLength = 0x20;
    HandleBase = (ULONG_PTR)&Socket->File & ~(ULONG_PTR)0xffffffff;
    RtlFillMemory(Buffer, sizeof(Buffer), FILL);
    Caller32 = TRUE;
    SubmitBuffers(&Call, Listener, IOCTL_AFD_SUPER_ACCEPT, Buffer, 0x40, &Info, sizeof(Info) - 1);
    HOST_CHECK(Done(&Call) == STATUS_INVALID_PARAMETER);
    SubmitBuffers(&Call, Listener, IOCTL_AFD_SUPER_ACCEPT, Buffer, 0x40, &Info, sizeof(Info));
    HandleBase = 0;
    Connection = Connect(Listener, 9);
    Caller32 = FALSE;
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Has(Socket, Connection));
    HOST_CHECK(AddressIs(Buffer, 0x20, IP, 0, TRUE) && AddressIs(Buffer + 0x20, 0x20, IP, 9, FALSE));
    CloseSocket(Socket);
    CloseSocket(Listener);
}

static VOID
Run(const CHAR *Name, VOID (*Test)(VOID))
{
    const ULONG Blocks = HostPoolAllocations - HostPoolFrees;
    const LONG References = HostObjectReferences;

    Test();
    ForgetConnections();
    HOST_CHECK_MSG(HostObjectReferences == References, "%s: %d references are left", Name, HostObjectReferences - References);
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Blocks, "%s: %d blocks are left", Name,
                   (INT)(HostPoolAllocations - HostPoolFrees - Blocks));
}

VOID
TestAccepting(VOID)
{
    static const struct { const CHAR *Name; VOID (*Test)(VOID); } Tests[] =
    {
        { "lengths", Lengths }, { "mistakes", Mistakes }, { "fitting", Fitting }, { "several", Several }, { "selected", Selected },
        { "first data", FirstData }, { "numbers", Numbers }, { "deferring", Deferring }, { "starting", Starting },
        { "not associated", NotAssociated }, { "memory", Memory }, { "broken", Broken }, { "closing", Closing }, { "32 bits", Requests32 },
    };
    const CHAR *Only = getenv("AFD_ACCEPTING");
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Tests); Index++)
    {
        if (!Only || !strcmp(Only, Tests[Index].Name))
            Run(Tests[Index].Name, Tests[Index].Test);
    }
}
