/*
 * PROJECT:     LiberNT Windows Sockets 2 API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Asking any number of sockets for any of their events
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sockcall.h"
#include <ndk/exfuncs.h>
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>
#include <tdi.h>
#include <afd/shared.h>

#define ASKABLE_EVENTS (POLLRDNORM | POLLRDBAND | POLLWRNORM)

static ULONG
DriverEvents(
    _In_ SHORT Asked)
{
    ULONG Events = AFD_EVENT_DISCONNECT | AFD_EVENT_ABORT;

    if (Asked & POLLRDNORM)
        Events |= AFD_EVENT_RECEIVE | AFD_EVENT_ACCEPT;
    if (Asked & POLLRDBAND)
        Events |= AFD_EVENT_OOB_RECEIVE;
    if (Asked & POLLWRNORM)
        Events |= AFD_EVENT_SEND | AFD_EVENT_CONNECT_FAIL;
    return Events;
}

/* The end of the connection is told without being asked for */
static SHORT
CallerEvents(
    _In_ ULONG Events,
    _In_ SHORT Asked)
{
    SHORT Result = 0;

    if (Events & (AFD_EVENT_RECEIVE | AFD_EVENT_ACCEPT))
        Result |= POLLRDNORM;
    if (Events & AFD_EVENT_OOB_RECEIVE)
        Result |= POLLRDBAND;
    if (Events & (AFD_EVENT_SEND | AFD_EVENT_CONNECT_FAIL))
        Result |= POLLWRNORM;
    Result &= Asked;

    if (Events & AFD_EVENT_DISCONNECT)
        Result |= POLLHUP;
    if (Events & (AFD_EVENT_ABORT | AFD_EVENT_CONNECT_FAIL))
        Result |= POLLHUP | POLLERR;
    if (Events & AFD_EVENT_CLOSE)
        Result |= POLLNVAL;
    return Result;
}

/* The search goes on behind the last found socket, as the driver has them in the order of the caller */
static PAFD_HANDLE
FindSocket(
    _In_ PAFD_POLL_INFO Poll,
    _In_ SOCKET Handle,
    _Inout_ PULONG Next)
{
    ULONG Index;

    for (Index = 0; Index < Poll->HandleCount; Index++)
    {
        if (*Next >= Poll->HandleCount)
            *Next = 0;
        if (Poll->Handles[(*Next)++].Handle == Handle)
            return &Poll->Handles[*Next - 1];
    }
    return NULL;
}

static BOOL
IsSocket(
    _In_ SOCKET Handle)
{
    PWSSOCKET Socket = Handle == INVALID_SOCKET ? NULL : WsSockGetSocket(Handle);

    if (Socket)
        WsSockDereference(Socket);
    return Socket != NULL;
}

/* A socket that is named several times is asked once, for all its events */
static INT
AddSockets(
    _Inout_ PAFD_POLL_INFO Poll,
    _Inout_updates_(Count) PWSAPOLLFD Entries,
    _In_ ULONG Count)
{
    ULONG Index, Next = 0;
    PAFD_HANDLE Entry;

    for (Index = 0; Index < Count; Index++)
    {
        Entries[Index].revents = 0;
        if (!IsSocket(Entries[Index].fd))
        {
            Entries[Index].revents = POLLNVAL;
            continue;
        }
        if (Entries[Index].events & ~ASKABLE_EVENTS)
            return WSAEINVAL;

        Entry = FindSocket(Poll, Entries[Index].fd, &Next);
        if (!Entry)
        {
            Entry = &Poll->Handles[Poll->HandleCount++];
            Entry->Handle = Entries[Index].fd;
        }
        Entry->Events |= DriverEvents(Entries[Index].events);
    }
    return Poll->HandleCount ? NO_ERROR : WSAENOTSOCK;
}

static INT
WaitForSockets(
    _Inout_ PAFD_POLL_INFO Poll)
{
    ULONG Size = FIELD_OFFSET(AFD_POLL_INFO, Handles) + Poll->HandleCount * sizeof(AFD_HANDLE);
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    HANDLE Event;

    Status = NtCreateEvent(&Event, EVENT_ALL_ACCESS, NULL, SynchronizationEvent, FALSE);
    if (!NT_SUCCESS(Status))
        return WSAENOBUFS;

    Status = NtDeviceIoControlFile((HANDLE)Poll->Handles[0].Handle, Event, NULL, NULL, &IoStatus, IOCTL_AFD_SELECT, Poll,
                                   Size, Poll, Size);
    if (Status == STATUS_PENDING)
    {
        while (WaitForSingleObjectEx(Event, INFINITE, TRUE) == WAIT_IO_COMPLETION)
            continue;
        Status = IoStatus.Status;
    }
    NtClose(Event);

    if (Status == STATUS_TIMEOUT)
        Poll->HandleCount = 0;
    if (Status == STATUS_SUCCESS || Status == STATUS_TIMEOUT)
        return NO_ERROR;
    if (Status == STATUS_INSUFFICIENT_RESOURCES || Status == STATUS_NO_MEMORY)
        return WSAENOBUFS;
    return Status == STATUS_CANCELLED ? WSA_OPERATION_ABORTED : WSAENOTSOCK;
}

static INT
CountReadySockets(
    _In_ PAFD_POLL_INFO Poll)
{
    ULONG Index;
    INT Count = 0;

    for (Index = 0; Index < Poll->HandleCount; Index++)
        Count += Poll->Handles[Index].Events != 0;
    return Count;
}

static VOID
TakeResults(
    _In_ PAFD_POLL_INFO Poll,
    _Inout_updates_(Count) PWSAPOLLFD Entries,
    _In_ ULONG Count)
{
    ULONG Index, Next = 0;
    PAFD_HANDLE Entry;

    for (Index = 0; Index < Count; Index++)
    {
        Entry = Entries[Index].revents & POLLNVAL ? NULL : FindSocket(Poll, Entries[Index].fd, &Next);
        if (Entry)
            Entries[Index].revents = CallerEvents(Entry->Events, Entries[Index].events);
    }
}

static INT
CopyEntries(
    _Out_writes_(Count) PWSAPOLLFD Copy,
    _In_reads_(Count) const WSAPOLLFD *Entries,
    _In_ ULONG Count)
{
    INT Error = NO_ERROR;

    _SEH2_TRY
    {
        RtlCopyMemory(Copy, Entries, Count * sizeof(*Copy));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = WSAEFAULT;
    }
    _SEH2_END;
    return Error;
}

static INT
ReturnEvents(
    _Inout_updates_(Count) PWSAPOLLFD Entries,
    _In_reads_(Count) const WSAPOLLFD *Copy,
    _In_ ULONG Count)
{
    INT Error = NO_ERROR;
    ULONG Index;

    _SEH2_TRY
    {
        for (Index = 0; Index < Count; Index++)
            Entries[Index].revents = Copy[Index].revents;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = WSAEFAULT;
    }
    _SEH2_END;
    return Error;
}

static INT
PollSockets(
    _Inout_updates_(Count) PWSAPOLLFD Entries,
    _In_ ULONG Count,
    _In_ INT Timeout,
    _Out_ PINT Ready)
{
    ULONGLONG PollSize = FIELD_OFFSET(AFD_POLL_INFO, Handles) + (ULONGLONG)Count * sizeof(AFD_HANDLE);
    ULONGLONG Size = PollSize + (ULONGLONG)Count * sizeof(WSAPOLLFD);
    PAFD_POLL_INFO Poll;
    PWSAPOLLFD Copy;
    INT Error, StoreError;

    if (!Count)
        return WSAEINVAL;
    if (PollSize > MAXULONG)
        return ERROR_ARITHMETIC_OVERFLOW;
    Poll = (SIZE_T)Size == Size ? HeapAlloc(WsSockHeap, HEAP_ZERO_MEMORY, (SIZE_T)Size) : NULL;
    if (!Poll)
        return WSAENOBUFS;

    Copy = (PWSAPOLLFD)((PUCHAR)Poll + (SIZE_T)PollSize);
    Poll->Timeout.QuadPart = Timeout < 0 ? MAXLONGLONG : (LONGLONG)Timeout * -10000;
    Error = CopyEntries(Copy, Entries, Count);
    if (Error == NO_ERROR)
        Error = AddSockets(Poll, Copy, Count);
    if (Error == NO_ERROR)
    {
        Error = WaitForSockets(Poll);
        if (Error == NO_ERROR)
        {
            *Ready = CountReadySockets(Poll);
            TakeResults(Poll, Copy, Count);
        }
    }
    if (Error == NO_ERROR || Error == WSAENOTSOCK)
    {
        StoreError = ReturnEvents(Entries, Copy, Count);
        if (StoreError != NO_ERROR)
            Error = StoreError;
    }
    HeapFree(WsSockHeap, 0, Poll);
    return Error;
}

INT
WSAAPI
WSAPoll(
    _Inout_updates_(fds) LPWSAPOLLFD fdArray,
    _In_ ULONG fds,
    _In_ INT timeout)
{
    INT Error = WsQuickProlog(), Ready = 0;

    if (Error == NO_ERROR)
        Error = PollSockets(fdArray, fds, timeout, &Ready);
    return WsSockEndCall(NULL, Error != NO_ERROR, Error) == NO_ERROR ? Ready : SOCKET_ERROR;
}
