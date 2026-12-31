/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS Ancillary Function Driver DLL
 * FILE:        dll/win32/msafd/misc/event.c
 * PURPOSE:     Event handling
 * PROGRAMMERS: Casper S. Hornstrup (chorns@users.sourceforge.net)
 *              Alex Ionescu (alex@relsoft.net)
 * REVISIONS:
 *   CSH  15/06/2001 - Created
 *   Alex 16/07/2004 - Complete Rewrite
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "provider.h"

/* In the order in which the window messages of one poll are posted */
const MSAFD_NETWORK_EVENT MsafdNetworkEvents[MSAFD_NETWORK_EVENT_COUNT] =
{
    { FD_CONNECT, FD_CONNECT_BIT, AFD_EVENT_CONNECT | AFD_EVENT_CONNECT_FAIL },
    { FD_READ, FD_READ_BIT, AFD_EVENT_RECEIVE },
    { FD_OOB, FD_OOB_BIT, AFD_EVENT_OOB_RECEIVE },
    { FD_WRITE, FD_WRITE_BIT, AFD_EVENT_SEND },
    { FD_ACCEPT, FD_ACCEPT_BIT, AFD_EVENT_ACCEPT },
    { FD_CLOSE, FD_CLOSE_BIT, AFD_EVENT_DISCONNECT | AFD_EVENT_ABORT | AFD_EVENT_CLOSE },
    { FD_QOS, FD_QOS_BIT, AFD_EVENT_QOS },
    { FD_GROUP_QOS, FD_GROUP_QOS_BIT, AFD_EVENT_GROUP_QOS },
    { FD_ROUTING_INTERFACE_CHANGE, FD_ROUTING_INTERFACE_CHANGE_BIT, AFD_EVENT_ROUTING_INTERFACE_CHANGE },
    { FD_ADDRESS_LIST_CHANGE, FD_ADDRESS_LIST_CHANGE_BIT, AFD_EVENT_ADDRESS_LIST_CHANGE },
};

ULONG
MsafdPolledEvents(
    _In_ LONG NetworkEvents)
{
    ULONG Index, Polled = 0;

    for (Index = 0; Index < MSAFD_NETWORK_EVENT_COUNT; Index++)
        if (NetworkEvents & MsafdNetworkEvents[Index].Event)
            Polled |= MsafdNetworkEvents[Index].Polled;
    return Polled;
}

INT
MsafdSetNonBlocking(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket)
{
    INT Error;

    if (Socket->SharedData->NonBlocking)
        return NO_ERROR;
    Error = MsafdSetInformation(Call, Socket, AFD_INFO_BLOCKING_MODE, TRUE);
    if (Error == NO_ERROR)
        Socket->SharedData->NonBlocking = TRUE;
    return Error;
}

INT
MsafdSelectEvents(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_opt_ HANDLE Event,
    _In_ LONG NetworkEvents)
{
    AFD_EVENT_SELECT_INFO Info = { Event, MsafdPolledEvents(NetworkEvents) };
    INT Error;

    Error = TranslateNtStatusError(MsafdCallDriver(Call, Socket->Handle, IOCTL_AFD_EVENT_SELECT, &Info, sizeof(Info), NULL, 0, NULL));
    if (Error == NO_ERROR)
    {
        Socket->EventObject = Event;
        Socket->NetworkEvents = NetworkEvents;
    }
    return Error;
}

static INT
SelectSocketEvents(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_opt_ HANDLE Event,
    _In_ LONG NetworkEvents)
{
    INT Error = MsafdSetNonBlocking(Call, Socket);

    if (Error != NO_ERROR)
        return Error;
    if (Socket->SharedData->AsyncEvents)
        MsafdStoreWindowSelection(Socket, NULL, 0, 0);
    if ((NetworkEvents & ~FD_ALL_EVENTS) || (NetworkEvents && !Event))
        return WSAEINVAL;
    return MsafdSelectEvents(Call, Socket, Event, NetworkEvents);
}

INT
WSPAPI
WSPEventSelect(
    SOCKET Handle,
    WSAEVENT Event,
    LONG NetworkEvents,
    LPINT lpErrno)
{
    PSOCKET_INFORMATION Socket = GetSocketStructure(Handle);
    MSAFD_CALL Call;
    INT Error;

    if (!Socket)
        return MsafdReturn(WSAENOTSOCK, lpErrno);
    Error = MsafdBeginCall(&Call);
    if (Error != NO_ERROR)
        return MsafdReturn(Error, lpErrno);
    EnterCriticalSection(&Socket->Lock);
    Error = SelectSocketEvents(&Call, Socket, Event, NetworkEvents);
    LeaveCriticalSection(&Socket->Lock);
    MsafdEndCall(&Call);
    return MsafdReturn(Error, lpErrno);
}

static VOID
DescribeEvents(
    _In_ const AFD_ENUM_NETWORK_EVENTS_INFO *Info,
    _Inout_ LPWSANETWORKEVENTS NetworkEvents)
{
    const MSAFD_NETWORK_EVENT *Entry;
    ULONG Index;
    INT Error;

    NetworkEvents->lNetworkEvents = 0;
    for (Index = 0; Index < MSAFD_NETWORK_EVENT_COUNT; Index++)
    {
        Entry = &MsafdNetworkEvents[Index];
        if (!(Info->PollEvents & Entry->Polled))
            continue;
        Error = TranslateNtStatusError(Info->EventStatus[Entry->Bit]);
        if (Error == NO_ERROR && Entry->Event == FD_CLOSE && (Info->PollEvents & AFD_EVENT_ABORT))
            Error = WSAECONNABORTED;
        NetworkEvents->lNetworkEvents |= Entry->Event;
        NetworkEvents->iErrorCode[Entry->Bit] = Error;
    }
}

/* The driver forgets the events that it has told */
INT
WSPAPI
WSPEnumNetworkEvents(
    SOCKET Handle,
    WSAEVENT Event,
    LPWSANETWORKEVENTS NetworkEvents,
    LPINT lpErrno)
{
    PSOCKET_INFORMATION Socket = GetSocketStructure(Handle);
    AFD_ENUM_NETWORK_EVENTS_INFO Info = { Event };
    WSANETWORKEVENTS Copy;
    MSAFD_CALL Call;
    INT Error;

    if (!Socket)
        return MsafdReturn(WSAENOTSOCK, lpErrno);
    if (!NetworkEvents)
        return MsafdReturn(WSAEINVAL, lpErrno);
    Error = MsafdBeginCall(&Call);
    if (Error != NO_ERROR)
        return MsafdReturn(Error, lpErrno);
    Error = TranslateNtStatusError(MsafdCallDriver(&Call, Socket->Handle, IOCTL_AFD_ENUM_NETWORK_EVENTS, &Info, sizeof(Info), NULL, 0,
                                                   NULL));
    MsafdEndCall(&Call);
    if (Error == NO_ERROR)
        Error = MsafdCopy(&Copy, NetworkEvents, sizeof(Copy));
    if (Error == NO_ERROR)
    {
        DescribeEvents(&Info, &Copy);
        Error = MsafdCopy(NetworkEvents, &Copy, sizeof(Copy));
    }
    return MsafdReturn(Error, lpErrno);
}
