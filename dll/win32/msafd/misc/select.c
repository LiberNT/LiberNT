/*
 * PROJECT:     LiberNT Ancillary Function Driver DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Wait until one of any number of sockets is ready
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <msafd.h>
#include <pseh/pseh2.h>

#define READ_EVENTS (AFD_EVENT_RECEIVE | AFD_EVENT_DISCONNECT | AFD_EVENT_ABORT | AFD_EVENT_CLOSE | AFD_EVENT_ACCEPT)
#define WRITE_EVENTS (AFD_EVENT_SEND | AFD_EVENT_CONNECT)
#define EXCEPT_EVENTS (AFD_EVENT_OOB_RECEIVE | AFD_EVENT_CONNECT_FAIL)

/* The search goes on behind the last found entry, as the sets mostly name their sockets in the same order */
static PAFD_HANDLE
FindPollEntry(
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

static INT
AddSockets(
    _Inout_ PAFD_POLL_INFO Poll,
    _In_opt_ const fd_set *Set,
    _In_ ULONG Events)
{
    PSOCKET_INFORMATION Socket;
    PAFD_HANDLE Entry;
    ULONG Index, Next = 0, Wanted;

    for (Index = 0; Set && Index < Set->fd_count; Index++)
    {
        Socket = GetSocketStructure(Set->fd_array[Index]);
        if (!Socket)
            return WSAENOTSOCK;

        Wanted = Events;
        if (!Socket->SharedData->NonBlocking)
            Wanted &= ~AFD_EVENT_CONNECT;
        if (Socket->SharedData->OobInline)
            Wanted &= ~AFD_EVENT_OOB_RECEIVE;

        Entry = FindPollEntry(Poll, Set->fd_array[Index], &Next);
        if (!Entry)
        {
            Entry = &Poll->Handles[Poll->HandleCount++];
            Entry->Handle = Set->fd_array[Index];
        }
        Entry->Events |= Wanted;
    }
    return NO_ERROR;
}

static INT
RecordSocketErrors(
    _In_ PAFD_POLL_INFO Poll)
{
    PSOCKET_INFORMATION Socket;
    PAFD_HANDLE Entry;
    ULONG Index;

    for (Index = 0; Index < Poll->HandleCount; Index++)
    {
        Entry = &Poll->Handles[Index];
        if (!Entry->Events)
            continue;

        Socket = GetSocketStructure(Entry->Handle);
        if (!Socket)
        {
            /* A socket that was closed during the wait is ready to read */
            if (!(Entry->Events & AFD_EVENT_CLOSE))
                return WSAENOTSOCK;
            continue;
        }
        if (Entry->Events & AFD_EVENT_CLOSE)
            Socket->SharedData->SocketLastError = WSAECONNRESET;
        else if (Entry->Events & AFD_EVENT_ABORT)
            Socket->SharedData->SocketLastError = WSAECONNABORTED;
        else if (Entry->Events & AFD_EVENT_DISCONNECT)
            Socket->SharedData->SocketLastError = WSAECONNRESET;
        if ((Entry->Events & AFD_EVENT_CONNECT_FAIL) && Socket->SharedData->NonBlockingConnect)
            Socket->SharedData->SocketLastError = TranslateNtStatusError(Entry->Status);
    }
    return NO_ERROR;
}

static ULONG
KeepReadySockets(
    _Inout_ PAFD_POLL_INFO Poll,
    _Inout_opt_ fd_set *Set,
    _In_ ULONG Events)
{
    PAFD_HANDLE Entry;
    ULONG Index, Next = 0, Count = 0;

    if (!Set)
        return 0;
    for (Index = 0; Index < Set->fd_count; Index++)
    {
        Entry = FindPollEntry(Poll, Set->fd_array[Index], &Next);
        if (!Entry || !(Entry->Events & Events))
            continue;
        /* A socket that is named twice is returned once */
        Entry->Events &= ~Events;
        Set->fd_array[Count++] = Set->fd_array[Index];
    }
    Set->fd_count = Count;
    return Count;
}

static BOOL
ConvertTimeout(
    _In_opt_ const struct timeval *Timeout,
    _Out_ PLARGE_INTEGER Interval)
{
    Interval->QuadPart = MAXLONGLONG;
    if (Timeout)
        Interval->QuadPart = -((LONGLONG)Timeout->tv_sec * 10000000 + (LONGLONG)Timeout->tv_usec * 10);
    return !Timeout || Interval->QuadPart <= 0;
}

static NTSTATUS
WaitForSockets(
    _Inout_ PAFD_POLL_INFO Poll,
    _In_ ULONG Size)
{
    IO_STATUS_BLOCK IoStatus;
    HANDLE Event;
    NTSTATUS Status;

    Status = NtCreateEvent(&Event, EVENT_ALL_ACCESS, NULL, SynchronizationEvent, FALSE);
    if (!NT_SUCCESS(Status))
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = NtDeviceIoControlFile((HANDLE)Poll->Handles[0].Handle, Event, NULL, NULL, &IoStatus, IOCTL_AFD_SELECT, Poll,
                                   Size, Poll, Size);
    if (Status == STATUS_PENDING)
    {
        MsafdWaitForAlert(Event);
        Status = IoStatus.Status;
    }
    NtClose(Event);
    return Status;
}

static INT
PreparePoll(
    _Outptr_result_maybenull_ PAFD_POLL_INFO *PollPointer,
    _In_opt_ const fd_set *ReadSet,
    _In_opt_ const fd_set *WriteSet,
    _In_opt_ const fd_set *ExceptSet,
    _In_opt_ const struct timeval *Timeout)
{
    LARGE_INTEGER Interval;
    PAFD_POLL_INFO Poll;
    ULONGLONG Count, Size;
    INT Error;

    Count = (ULONGLONG)(ReadSet ? ReadSet->fd_count : 0) + (WriteSet ? WriteSet->fd_count : 0) +
            (ExceptSet ? ExceptSet->fd_count : 0);
    Size = FIELD_OFFSET(AFD_POLL_INFO, Handles) + Count * sizeof(AFD_HANDLE);
    if (!Count || !ConvertTimeout(Timeout, &Interval))
        return WSAEINVAL;
    Poll = Size <= MAXLONG ? HeapAlloc(GlobalHeap, HEAP_ZERO_MEMORY, (SIZE_T)Size) : NULL;
    if (!Poll)
        return WSAEFAULT;

    *PollPointer = Poll;
    Poll->Timeout = Interval;
    Error = AddSockets(Poll, ReadSet, READ_EVENTS);
    if (Error == NO_ERROR)
        Error = AddSockets(Poll, WriteSet, WRITE_EVENTS);
    if (Error == NO_ERROR)
        Error = AddSockets(Poll, ExceptSet, EXCEPT_EVENTS);
    return Error;
}

INT
WSPAPI
WSPSelect(
    _In_ INT Ignored,
    _Inout_opt_ fd_set *ReadSet,
    _Inout_opt_ fd_set *WriteSet,
    _Inout_opt_ fd_set *ExceptSet,
    _In_opt_ const struct timeval *Timeout,
    _Out_opt_ LPINT ErrorPointer)
{
    PAFD_POLL_INFO Poll = NULL;
    NTSTATUS Status;
    INT Error, Ready = SOCKET_ERROR;

    _SEH2_TRY
    {
        Error = PreparePoll(&Poll, ReadSet, WriteSet, ExceptSet, Timeout);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = WSAEFAULT;
    }
    _SEH2_END;

    if (Error == NO_ERROR)
    {
        Status = WaitForSockets(Poll, FIELD_OFFSET(AFD_POLL_INFO, Handles) + Poll->HandleCount * sizeof(AFD_HANDLE));
        if (Status == STATUS_TIMEOUT)
            Poll->HandleCount = 0;
        else if (Status == STATUS_INSUFFICIENT_RESOURCES)
            Error = WSAEFAULT;
        else if (!NT_SUCCESS(Status))
            Error = WSAEINVAL;
        else
            Error = RecordSocketErrors(Poll);
    }
    if (Error == NO_ERROR)
    {
        _SEH2_TRY
        {
            Ready = KeepReadySockets(Poll, ReadSet, READ_EVENTS);
            Ready += KeepReadySockets(Poll, WriteSet, WRITE_EVENTS);
            Ready += KeepReadySockets(Poll, ExceptSet, EXCEPT_EVENTS);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Error = WSAEFAULT;
            Ready = SOCKET_ERROR;
        }
        _SEH2_END;
    }

    if (Poll)
        HeapFree(GlobalHeap, 0, Poll);
    if (ErrorPointer)
        *ErrorPointer = Error;
    return Ready;
}
