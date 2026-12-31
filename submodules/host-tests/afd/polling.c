/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The socket driver: polls that wait for several sockets, and the events that a program has selected
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"

#define HEADER  FIELD_OFFSET(AFD_POLL_INFO, Handles)
#define FOREVER MAXLONGLONG
#define SECOND  (-10000000LL)

static VOID
PollFor(PCALL Call, ULONG Count, PTEST_SOCKET *Sockets, ULONG Wanted, LONGLONG Timeout, BOOLEAN Exclusive)
{
    PAFD_POLL_INFO Poll = &Call->Request.Poll;
    ULONG Index;

    RtlZeroMemory(&Call->Request, sizeof(Call->Request));
    Poll->Timeout.QuadPart = Timeout;
    Poll->HandleCount = Count;
    Poll->Exclusive = Exclusive;
    for (Index = 0; Index < Count; Index++)
        Poll->Handles[Index] = (AFD_HANDLE){ (SOCKET)&Sockets[Index]->File, Wanted, 0x55 };
    Submit(Call, Sockets[0], IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SELECT, HEADER + Count * sizeof(AFD_HANDLE));
}

static BOOLEAN
IsEmpty(PCALL Call)
{
    return Call->Request.Poll.HandleCount == 0 && Call->Io.Information == HEADER;
}

static BOOLEAN
Tells(PCALL Call, ULONG Index, ULONG Count, PTEST_SOCKET Socket, ULONG Expected)
{
    PAFD_POLL_INFO Poll = &Call->Request.Poll;

    return Poll->HandleCount == Count && Call->Io.Information == HEADER + Count * sizeof(AFD_HANDLE)
           && Poll->Handles[Index].Handle == (SOCKET)&Socket->File && Poll->Handles[Index].Events == Expected
           && Poll->Handles[Index].Status == STATUS_SUCCESS;
}

static VOID
Refused(VOID)
{
    PTEST_SOCKET Sockets[2] = { DatagramSocket(), DatagramSocket() };
    const ULONG One = HEADER + sizeof(AFD_HANDLE);
    const LONG Before = HostObjectReferences;
    PDEVICE_OBJECT Device = Sockets[1]->File.DeviceObject;
    CALL Call;

    Call.Request.Poll = (AFD_POLL_INFO){ .HandleCount = 0 };
    Submit(&Call, Sockets[0], IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SELECT, One);
    HOST_CHECK(Done(&Call) == STATUS_INVALID_PARAMETER);
    Submit(&Call, Sockets[0], IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SELECT, HEADER - 1);
    HOST_CHECK(Done(&Call) == STATUS_INVALID_PARAMETER);
    Call.Request.Poll = (AFD_POLL_INFO){ .HandleCount = 1, .Handles = { { (SOCKET)&Sockets[0]->File, AFD_EVENT_SEND, 0 } } };
    Submit(&Call, Sockets[0], IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SELECT, One - 1);
    HOST_CHECK(Done(&Call) == STATUS_INVALID_PARAMETER);
    MissingOutput = 1;
    Submit(&Call, Sockets[0], IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SELECT, One);
    MissingOutput = 0;
    HOST_CHECK(Done(&Call) == STATUS_INVALID_PARAMETER);
    Call.Request.Poll.HandleCount = MAXULONG;
    Submit(&Call, Sockets[0], IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SELECT, One);
    HOST_CHECK(Done(&Call) == STATUS_INVALID_PARAMETER);
    Call.Request.Poll.HandleCount = 0x6666662;
    Submit(&Call, Sockets[0], IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SELECT, HEADER + 0x6666662 * sizeof(AFD_HANDLE));
    HOST_CHECK(Done(&Call) == STATUS_TOO_MANY_OPENED_FILES);
    PollFor(&Call, 1, Sockets, AFD_EVENT_RECEIVE, SECOND, TRUE);
    HOST_CHECK(Done(&Call) == STATUS_INVALID_PARAMETER);

    /* The sockets before the one that is refused are given back */
    BadHandle = &Sockets[1]->File;
    PollFor(&Call, 2, Sockets, AFD_EVENT_RECEIVE, FOREVER, FALSE);
    HOST_CHECK(Done(&Call) == STATUS_INVALID_HANDLE);
    HOST_CHECK(HandleAccess == 0 && HandleMode == UserMode);
    BadHandle = NULL;
    Sockets[1]->File.DeviceObject = TransportDevice;
    PollFor(&Call, 2, Sockets, AFD_EVENT_RECEIVE, FOREVER, FALSE);
    HOST_CHECK(Done(&Call) == STATUS_INVALID_HANDLE);
    Sockets[1]->File.DeviceObject = Device;
    HostPoolFailAfter = 1;
    PollFor(&Call, 2, Sockets, AFD_EVENT_RECEIVE, FOREVER, FALSE);
    HostPoolFailAfter = -1;
    HOST_CHECK(Done(&Call) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(HostObjectReferences == Before);
    CloseSocket(Sockets[0]);
    CloseSocket(Sockets[1]);
}

/* Only the sockets with something to tell are in the answer, one behind the other */
static VOID
Answered(VOID)
{
    PTEST_SOCKET Sockets[3] = { DatagramSocket(), DatagramSocket(), DatagramSocket() };
    const LONG Before = HostObjectReferences;
    PKTIMER Timer;
    CALL Call;

    PollFor(&Call, 3, Sockets, AFD_EVENT_RECEIVE, 0, FALSE);
    HOST_CHECK(Call.Returned == STATUS_SUCCESS && Done(&Call) == STATUS_SUCCESS && IsEmpty(&Call));

    PollFor(&Call, 3, Sockets, AFD_EVENT_RECEIVE, SECOND, FALSE);
    Timer = LastTimer;
    HOST_CHECK(IsWaiting(&Call) && HostTimerSet(Timer) && Timer->DueTime.QuadPart == (ULONGLONG)SECOND);
    HOST_CHECK(HostObjectReferences == Before + 3);
    HostExpireTimer(Timer);
    HostRunDpc(Timer->Dpc);
    HOST_CHECK(Done(&Call) == STATUS_TIMEOUT && IsEmpty(&Call));

    /* An event that nobody waits for ends nothing */
    PollFor(&Call, 3, Sockets, AFD_EVENT_RECEIVE | AFD_EVENT_DISCONNECT, SECOND, FALSE);
    Timer = LastTimer;
    PollReeval(Sockets[1]->Fcb->DeviceExt, &Sockets[1]->File);
    HOST_CHECK(IsWaiting(&Call) && HostTimerSet(Timer));
    ArriveDatagram(Sockets[2], STATUS_SUCCESS, 7, "c", 1, NULL, 0);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Tells(&Call, 0, 1, Sockets[2], AFD_EVENT_RECEIVE));

    ArriveDatagram(Sockets[1], STATUS_SUCCESS, 7, "b", 1, NULL, 0);
    PollFor(&Call, 3, Sockets, AFD_EVENT_RECEIVE | AFD_EVENT_DISCONNECT, FOREVER, FALSE);
    HOST_CHECK(Call.Returned == STATUS_SUCCESS && Done(&Call) == STATUS_SUCCESS);
    HOST_CHECK(Tells(&Call, 0, 2, Sockets[1], AFD_EVENT_RECEIVE) && Tells(&Call, 1, 2, Sockets[2], AFD_EVENT_RECEIVE));
    HOST_CHECK(HostObjectReferences == Before);

    PollFor(&Call, 3, Sockets, AFD_EVENT_OOB_RECEIVE, FOREVER, FALSE);
    CleanUp(Sockets[1]);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Tells(&Call, 0, 1, Sockets[1], AFD_EVENT_CLOSE));
    PollFor(&Call, 3, Sockets, AFD_EVENT_OOB_RECEIVE, FOREVER, FALSE);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Tells(&Call, 0, 1, Sockets[1], AFD_EVENT_CLOSE));
    CloseSocket(Sockets[0]);
    CloseSocket(Sockets[1]);
    CloseSocket(Sockets[2]);
}

static VOID NTAPI
Reused(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    HostFail("the cancel routine of another request ran");
}

/* Whoever is first ends the poll: the cancel, the timer or the socket. Its timer may be on its way when it is gone */
static VOID
EndedOnce(VOID)
{
    PTEST_SOCKET Socket = DatagramSocket();
    const LONG Before = HostObjectReferences;
    PKTIMER Timer;
    CALL Call;

    PollFor(&Call, 1, &Socket, AFD_EVENT_RECEIVE, SECOND, FALSE);
    Timer = LastTimer;
    Cancel(&Call);
    HOST_CHECK(!IsWaiting(&Call) && Done(&Call) == STATUS_CANCELLED);
    LastTimer = NULL;
    PollFor(&Call, 1, &Socket, AFD_EVENT_RECEIVE, FOREVER, FALSE);
    HOST_CHECK(!LastTimer);
    Cancel(&Call);
    HOST_CHECK(!IsWaiting(&Call) && Done(&Call) == STATUS_CANCELLED);

    CancelledBefore = TRUE;
    PollFor(&Call, 1, &Socket, AFD_EVENT_RECEIVE, SECOND, FALSE);
    CancelledBefore = FALSE;
    HOST_CHECK(!IsWaiting(&Call) && Done(&Call) == STATUS_CANCELLED);

    /* The timer has fired, but its routine has not run yet */
    PollFor(&Call, 1, &Socket, AFD_EVENT_RECEIVE, SECOND, FALSE);
    Timer = LastTimer;
    HostExpireTimer(Timer);
    Cancel(&Call);
    HOST_CHECK(!IsWaiting(&Call) && Done(&Call) == STATUS_CANCELLED);

    /* The routine is running and waits for the lock. By then the packet belongs to somebody else */
    PollFor(&Call, 1, &Socket, AFD_EVENT_RECEIVE, SECOND, FALSE);
    Timer = LastTimer;
    HostExpireTimer(Timer);
    Timer->Dpc->DpcData = NULL;
    ArriveDatagram(Socket, STATUS_SUCCESS, 7, "a", 1, NULL, 0);
    HOST_CHECK(!IsWaiting(&Call) && Tells(&Call, 0, 1, Socket, AFD_EVENT_RECEIVE));
    (void)IoSetCancelRoutine(Call.Irp, Reused);
    Timer->Dpc->DeferredRoutine(Timer->Dpc, Timer->Dpc->DeferredContext, NULL, NULL);
    HOST_CHECK(IoSetCancelRoutine(Call.Irp, NULL) == Reused && Done(&Call) == STATUS_SUCCESS);
    HOST_CHECK(HostObjectReferences == Before && IsListEmpty(&Socket->Fcb->DeviceExt->Polls));
    CloseSocket(Socket);
}

static VOID
Alone(VOID)
{
    PTEST_SOCKET Sockets[2] = { DatagramSocket(), DatagramSocket() };
    CALL Shared, First, Other, Second;

    PollFor(&Shared, 1, Sockets, AFD_EVENT_RECEIVE, FOREVER, FALSE);
    PollFor(&First, 2, Sockets, AFD_EVENT_RECEIVE, FOREVER, TRUE);
    HOST_CHECK(IsWaiting(&Shared) && IsWaiting(&First));
    PollFor(&Second, 1, &Sockets[1], AFD_EVENT_RECEIVE, FOREVER, FALSE);
    HOST_CHECK(IsWaiting(&First) && IsWaiting(&Second));
    Cancel(&Second);
    Done(&Second);
    PollFor(&Other, 1, &Sockets[1], AFD_EVENT_SEND, FOREVER, TRUE);
    HOST_CHECK(Done(&First) == STATUS_SUCCESS && IsEmpty(&First));
    HOST_CHECK(Done(&Other) == STATUS_SUCCESS && Tells(&Other, 0, 1, Sockets[1], AFD_EVENT_SEND));
    PollFor(&First, 1, &Sockets[1], AFD_EVENT_RECEIVE, FOREVER, TRUE);
    PollFor(&Second, 1, Sockets, AFD_EVENT_RECEIVE, FOREVER, TRUE);
    HOST_CHECK(IsWaiting(&Shared) && IsWaiting(&First) && IsWaiting(&Second));
    ArriveDatagram(Sockets[0], STATUS_SUCCESS, 7, "a", 1, NULL, 0);
    HOST_CHECK(Done(&Shared) == STATUS_SUCCESS && Tells(&Shared, 0, 1, Sockets[0], AFD_EVENT_RECEIVE));
    HOST_CHECK(Done(&Second) == STATUS_SUCCESS && Tells(&Second, 0, 1, Sockets[0], AFD_EVENT_RECEIVE));
    HOST_CHECK(IsWaiting(&First));
    Cancel(&First);
    Done(&First);
    CloseSocket(Sockets[0]);
    CloseSocket(Sockets[1]);
}

#ifdef _WIN64
static VOID
Polled32(VOID)
{
    PTEST_SOCKET Sockets[2] = { DatagramSocket(), DatagramSocket() };
    const ULONG Size = FIELD_OFFSET(AFD_POLL_INFO32, Handles) + 2 * sizeof(AFD_HANDLE32);
    PAFD_POLL_INFO32 Poll;
    CALL Call;

    Poll = (PAFD_POLL_INFO32)&Call.Request;
    RtlZeroMemory(Poll, Size);
    Poll->HandleCount = 2;
    Poll->Handles[0].Handle = (ULONG)(ULONG_PTR)&Sockets[0]->File;
    Poll->Handles[1].Handle = (ULONG)(ULONG_PTR)&Sockets[1]->File;
    Poll->Handles[0].Events = Poll->Handles[1].Events = AFD_EVENT_RECEIVE;
    HandleBase = (ULONG_PTR)&Sockets[0]->File & ~(ULONG_PTR)MAXULONG;
    HOST_CHECK(((ULONG_PTR)&Sockets[1]->File & ~(ULONG_PTR)MAXULONG) == HandleBase);
    ArriveDatagram(Sockets[1], STATUS_SUCCESS, 7, "b", 1, NULL, 0);
    Caller32 = TRUE;
    Submit(&Call, Sockets[0], IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SELECT, Size - 1);
    HOST_CHECK(Done(&Call) == STATUS_INVALID_PARAMETER);
    Submit(&Call, Sockets[0], IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_SELECT, Size);
    Caller32 = FALSE;
    HandleBase = 0;
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Poll->HandleCount == 1);
    HOST_CHECK(Call.Io.Information == FIELD_OFFSET(AFD_POLL_INFO32, Handles) + sizeof(AFD_HANDLE32));
    HOST_CHECK(Poll->Handles[0].Handle == (ULONG)(ULONG_PTR)&Sockets[1]->File && Poll->Handles[0].Events == AFD_EVENT_RECEIVE);
    HOST_CHECK(Poll->Handles[0].Status == STATUS_SUCCESS);
    CloseSocket(Sockets[0]);
    CloseSocket(Sockets[1]);
}
#endif

/* Only a connect that failed has a reason. The error of a datagram is one for the receive, but the Linux sockets ask here */
static VOID
Reasons(VOID)
{
    PTEST_SOCKET Socket = DatagramSocket();
    CALL Call;

    ArriveDatagram(Socket, STATUS_PORT_UNREACHABLE, 7, "", 0, NULL, 0);
    PollFor(&Call, 1, &Socket, AFD_EVENT_RECEIVE, 0, FALSE);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Tells(&Call, 0, 1, Socket, AFD_EVENT_RECEIVE));
    CallerMode = KernelMode;
    PollFor(&Call, 1, &Socket, AFD_EVENT_RECEIVE, 0, FALSE);
    CallerMode = UserMode;
    HOST_CHECK(HandleMode == KernelMode);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Request.Poll.Handles[0].Status == STATUS_PORT_UNREACHABLE);
    Socket->Fcb->PollState |= AFD_EVENT_CONNECT_FAIL;
    Socket->Fcb->PollStatus[FD_CONNECT_BIT] = STATUS_CONNECTION_REFUSED;
    PollFor(&Call, 1, &Socket, AFD_EVENT_RECEIVE | AFD_EVENT_CONNECT_FAIL, 0, FALSE);
    HOST_CHECK(Done(&Call) == STATUS_SUCCESS && Call.Request.Poll.Handles[0].Status == STATUS_CONNECTION_REFUSED);
    CloseSocket(Socket);
}

static NTSTATUS
Choose(PTEST_SOCKET Socket, PVOID Event, ULONG Wanted, ULONG Length)
{
    CALL Call;

    Call.Request.Select.EventObject = Event;
    Call.Request.Select.Events = Wanted;
    Submit(&Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_EVENT_SELECT, Length);
    return Done(&Call);
}

static NTSTATUS
Report(PCALL Call, PTEST_SOCKET Socket, PVOID Event, ULONG Length)
{
    RtlFillMemory(&Call->Request.Enumerate, sizeof(Call->Request.Enumerate), 0x55);
    Call->Request.Enumerate.Event = Event;
    Submit(Call, Socket, IRP_MJ_DEVICE_CONTROL, IOCTL_AFD_ENUM_NETWORK_EVENTS, Length);
    return Done(Call);
}

static VOID
SelectedEvents(VOID)
{
    const ULONG Select = sizeof(AFD_EVENT_SELECT_INFO), Enumerate = sizeof(AFD_ENUM_NETWORK_EVENTS_INFO);
    PTEST_SOCKET Socket = ConnectedSocket(0);
    const LONG Before = HostObjectReferences;
    KEVENT Event, Bad, Next;
    CHAR Data[4];
    ULONG Index;
    CALL Call;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    KeInitializeEvent(&Bad, NotificationEvent, FALSE);
    KeInitializeEvent(&Next, NotificationEvent, FALSE);

    /* What happened before the selection counts, but there is nothing to tell without one */
    Arrive(Socket, "a", 1);
    HOST_CHECK(Report(&Call, Socket, NULL, Enumerate) == STATUS_SUCCESS && !Call.Request.Enumerate.PollEvents);
    HOST_CHECK(Choose(Socket, &Event, AFD_EVENT_RECEIVE, Select) == STATUS_SUCCESS && Event.Header.SignalState);
    HOST_CHECK(HandleAccess == EVENT_MODIFY_STATE && HandleMode == UserMode && HostObjectReferences == Before + 1);

    /* A call that fails changes nothing */
    BadHandle = &Bad;
    HOST_CHECK(Choose(Socket, &Bad, AFD_EVENT_SEND, Select) == STATUS_INVALID_HANDLE);
    HOST_CHECK(Choose(Socket, NULL, AFD_EVENT_SEND, Select) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Choose(Socket, &Next, AFD_EVENT_SEND, Select - 1) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Report(&Call, Socket, &Bad, Enumerate) == STATUS_INVALID_HANDLE);
    HOST_CHECK(Report(&Call, Socket, &Event, Enumerate - 1) == STATUS_INVALID_PARAMETER);
    BadHandle = NULL;
    HOST_CHECK(Event.Header.SignalState && !Next.Header.SignalState && HostObjectReferences == Before + 1);
    HOST_CHECK(Socket->Fcb->EventSelect == &Event && Socket->Fcb->EventSelectTriggers == AFD_EVENT_RECEIVE);

    HOST_CHECK(Report(&Call, Socket, &Event, Enumerate) == STATUS_SUCCESS && HandleAccess == EVENT_MODIFY_STATE);
    HOST_CHECK(Call.Request.Enumerate.PollEvents == AFD_EVENT_RECEIVE && !Event.Header.SignalState);
    for (Index = 0; Index < ARRAYSIZE(Call.Request.Enumerate.EventStatus); Index++)
        HOST_CHECK(Call.Request.Enumerate.EventStatus[Index] == STATUS_SUCCESS);
    HOST_CHECK(Report(&Call, Socket, &Event, Enumerate) == STATUS_SUCCESS && !Call.Request.Enumerate.PollEvents);
    HOST_CHECK(HostObjectReferences == Before + 1);

    /* An event that was told does not set the next event object before a receive has armed it again */
    HOST_CHECK(Choose(Socket, &Next, AFD_EVENT_RECEIVE, Select) == STATUS_SUCCESS && !Next.Header.SignalState);
    HOST_CHECK(Get(Socket, Data, 4, TDI_RECEIVE_NORMAL) == 1 && !Next.Header.SignalState);
    Arrive(Socket, "b", 1);
    HOST_CHECK(Next.Header.SignalState && !Event.Header.SignalState && HostObjectReferences == Before + 1);

    Socket->Fcb->PollState |= AFD_EVENT_CONNECT_FAIL;
    Socket->Fcb->PollStatus[FD_CONNECT_BIT] = STATUS_CONNECTION_REFUSED;
    HOST_CHECK(Choose(Socket, &Next, AFD_EVENT_CONNECT_FAIL, Select) == STATUS_SUCCESS);
    HOST_CHECK(Report(&Call, Socket, NULL, Enumerate) == STATUS_SUCCESS);
    HOST_CHECK(Call.Request.Enumerate.PollEvents == AFD_EVENT_CONNECT_FAIL);
    HOST_CHECK(Call.Request.Enumerate.EventStatus[FD_CONNECT_BIT] == STATUS_CONNECTION_REFUSED);
    HOST_CHECK(Choose(Socket, NULL, 0, Select) == STATUS_SUCCESS && HostObjectReferences == Before);
    CloseSocket(Socket);
}

VOID
TestPolling(VOID)
{
    Refused();
    Answered();
    EndedOnce();
    Alone();
#ifdef _WIN64
    Polled32();
#endif
    Reasons();
    SelectedEvents();
}
