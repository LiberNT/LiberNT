/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Window messages about network events: a thread polls the driver and posts each event once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "provider.h"
#include <winuser.h>

#define POLLING_THREADS 2
#define NO_TIMEOUT 0x7FFFFFFFFFFFFFFFLL

/* In the order in which the messages of one poll are posted */
static const struct
{
    LONG Event;
    ULONG Polled;
} NetworkEvents[] =
{
    { FD_CONNECT, AFD_EVENT_CONNECT | AFD_EVENT_CONNECT_FAIL },
    { FD_READ, AFD_EVENT_RECEIVE },
    { FD_OOB, AFD_EVENT_OOB_RECEIVE },
    { FD_WRITE, AFD_EVENT_SEND },
    { FD_ACCEPT, AFD_EVENT_ACCEPT },
    { FD_CLOSE, AFD_EVENT_DISCONNECT | AFD_EVENT_ABORT | AFD_EVENT_CLOSE },
    { FD_QOS, AFD_EVENT_QOS },
    { FD_GROUP_QOS, AFD_EVENT_GROUP_QOS },
};

static CRITICAL_SECTION SockAsyncLock;
ULONG SockAsyncThreadRefCount;
HANDLE SockAsyncHelperAfdHandle;
HANDLE SockAsyncCompletionPort;
BOOLEAN SockAsyncSelectCalled;

VOID
MsafdInitializeNotifications(VOID)
{
    InitializeCriticalSection(&SockAsyncLock);
}

VOID
MsafdUninitializeNotifications(VOID)
{
    DeleteCriticalSection(&SockAsyncLock);
}

/* The application must not close these by mistake, and a child process has no use for them */
static VOID
ProtectHandle(
    _In_ HANDLE Handle)
{
    OBJECT_HANDLE_ATTRIBUTE_INFORMATION Flags = { FALSE, TRUE };

    NtSetInformationObject(Handle, ObjectHandleFlagInformation, &Flags, sizeof(Flags));
}

/* What runs is named by the key of each packet */
ULONG
NTAPI
SockAsyncThread(PVOID ThreadParam)
{
    PASYNC_COMPLETION_ROUTINE Routine;
    IO_STATUS_BLOCK Iosb;
    PVOID Context;

    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    for (;;)
    {
        if (NT_SUCCESS(NtRemoveIoCompletion(SockAsyncCompletionPort, (PVOID *)&Routine, &Context, &Iosb, NULL)))
            Routine(Context, &Iosb);
        else
            Sleep(1000);
    }
}

static BOOLEAN
StartThread(VOID)
{
    HANDLE Thread;

    if (!SockAsyncCompletionPort)
    {
        if (!NT_SUCCESS(NtCreateIoCompletion(&SockAsyncCompletionPort, IO_COMPLETION_ALL_ACCESS, NULL, POLLING_THREADS)))
        {
            SockAsyncCompletionPort = NULL;
            return FALSE;
        }
        ProtectHandle(SockAsyncCompletionPort);
    }
    Thread = CreateThread(NULL, 0, SockAsyncThread, NULL, 0, NULL);
    if (!Thread)
        return FALSE;
    NtClose(Thread);
    SockAsyncThreadRefCount = 1;
    return TRUE;
}

BOOLEAN
SockCreateOrReferenceAsyncThread(VOID)
{
    BOOLEAN Running;

    EnterCriticalSection(&SockAsyncLock);
    Running = SockAsyncThreadRefCount || StartThread();
    LeaveCriticalSection(&SockAsyncLock);
    return Running;
}

static BOOLEAN
OpenHelper(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Afd\\AsyncSelectHlp");
    FILE_COMPLETION_INFORMATION Completion;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Iosb;
    HANDLE Handle;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(NtCreateFile(&Handle, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &Attributes, &Iosb, NULL, 0,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN_IF, 0, NULL, 0)))
        return FALSE;

    Completion.Port = SockAsyncCompletionPort;
    Completion.Key = SockAsyncSelectCompletionRoutine;
    if (!NT_SUCCESS(NtSetInformationFile(Handle, &Iosb, &Completion, sizeof(Completion), FileCompletionInformation)))
    {
        NtClose(Handle);
        return FALSE;
    }
    ProtectHandle(Handle);
    SockAsyncHelperAfdHandle = Handle;
    SockAsyncSelectCalled = TRUE;
    return TRUE;
}

BOOLEAN
SockGetAsyncSelectHelperAfdHandle(VOID)
{
    BOOLEAN IsOpen;

    EnterCriticalSection(&SockAsyncLock);
    IsOpen = SockAsyncHelperAfdHandle || OpenHelper();
    LeaveCriticalSection(&SockAsyncLock);
    return IsOpen;
}

VOID
SockFreeAsyncData(PASYNC_DATA AsyncData)
{
    PSOCKET_INFORMATION Socket = AsyncData->ParentSocket;

    HeapFree(GetProcessHeap(), 0, AsyncData);
    SockDereferenceSocket(Socket);
}

/* A new selection, or a new poll for the same one, makes the older polls stop */
static BOOLEAN
IsCurrent(
    _In_ PASYNC_DATA AsyncData)
{
    PSOCK_SHARED_INFO Shared = AsyncData->ParentSocket->SharedData;

    return Shared->State != SocketClosed && AsyncData->SequenceNumber == Shared->SequenceNumber;
}

static LONG
WantedEvents(
    _In_ PSOCK_SHARED_INFO Shared)
{
    return Shared->AsyncEvents & ~Shared->AsyncDisabledEvents;
}

static VOID
PostEvent(
    _In_ PSOCKET_INFORMATION Socket,
    _In_ LONG Event,
    _In_ INT Error)
{
    Upcalls.lpWPUPostMessage(Socket->SharedData->hWnd, Socket->SharedData->wMsg, Socket->Handle, WSAMAKESELECTREPLY(Event, Error));
}

/* The event stays off until the application makes the call that arms it again */
static VOID
PostPolledEvents(
    _In_ PSOCKET_INFORMATION Socket,
    _In_ const AFD_HANDLE *Poll)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;
    ULONG Index, Polled;
    INT Error;

    for (Index = 0; Index < RTL_NUMBER_OF(NetworkEvents); Index++)
    {
        Polled = Poll->Events & NetworkEvents[Index].Polled;
        if (!Polled || !(WantedEvents(Shared) & NetworkEvents[Index].Event))
            continue;
        Error = NO_ERROR;
        if (Polled & AFD_EVENT_CONNECT_FAIL)
            Error = TranslateNtStatusError(Poll->Status);
        else if (Polled & AFD_EVENT_ABORT)
            Error = WSAECONNABORTED;
        InterlockedOr(&Shared->AsyncDisabledEvents, NetworkEvents[Index].Event);
        PostEvent(Socket, NetworkEvents[Index].Event, Error);
    }
}

VOID
SockAsyncSelectCompletionRoutine(PVOID Context, PIO_STATUS_BLOCK IoStatusBlock)
{
    PASYNC_DATA AsyncData = Context;
    PSOCKET_INFORMATION Socket = AsyncData->ParentSocket;
    BOOLEAN Again = FALSE;

    EnterCriticalSection(&Socket->Lock);
    if (IoStatusBlock->Status != STATUS_CANCELLED && IsCurrent(AsyncData))
    {
        if (NT_SUCCESS(IoStatusBlock->Status))
        {
            PostPolledEvents(Socket, AsyncData->AsyncSelectInfo.Handles);
            Again = WantedEvents(Socket->SharedData) != 0;
        }
        else
        {
            PostEvent(Socket, 0, TranslateNtStatusError(IoStatusBlock->Status));
        }
    }
    LeaveCriticalSection(&Socket->Lock);

    if (Again)
        SockProcessAsyncSelect(Socket, AsyncData);
    else
        SockFreeAsyncData(AsyncData);
}

VOID
SockProcessAsyncSelect(PSOCKET_INFORMATION Socket, PASYNC_DATA AsyncData)
{
    PAFD_POLL_INFO Poll = &AsyncData->AsyncSelectInfo;
    LONG Wanted = WantedEvents(Socket->SharedData);
    NTSTATUS Status;
    ULONG Index;

    RtlZeroMemory(Poll, sizeof(*Poll));
    Poll->Timeout.QuadPart = NO_TIMEOUT;
    Poll->HandleCount = 1;
    Poll->Exclusive = TRUE;
    Poll->Handles[0].Handle = Socket->Handle;
    for (Index = 0; Index < RTL_NUMBER_OF(NetworkEvents); Index++)
        if (Wanted & NetworkEvents[Index].Event)
            Poll->Handles[0].Events |= NetworkEvents[Index].Polled;

    Status = NtDeviceIoControlFile(SockAsyncHelperAfdHandle, NULL, NULL, AsyncData, &AsyncData->IoStatusBlock, IOCTL_AFD_SELECT, Poll,
                                   sizeof(*Poll), Poll, sizeof(*Poll));
    if (NT_SUCCESS(Status))
        return;

    /* No packet comes for a request that was refused */
    AsyncData->IoStatusBlock.Status = Status;
    SockAsyncSelectCompletionRoutine(AsyncData, &AsyncData->IoStatusBlock);
}

VOID
SockProcessQueuedAsyncSelect(PVOID Context, PIO_STATUS_BLOCK IoStatusBlock)
{
    PASYNC_DATA AsyncData = Context;
    PSOCKET_INFORMATION Socket = AsyncData->ParentSocket;

    if (IsCurrent(AsyncData) && WantedEvents(Socket->SharedData))
        SockProcessAsyncSelect(Socket, AsyncData);
    else
        SockFreeAsyncData(AsyncData);
}

static BOOLEAN
QueuePoll(
    _In_ PSOCKET_INFORMATION Socket)
{
    PASYNC_DATA AsyncData = HeapAlloc(GetProcessHeap(), 0, sizeof(*AsyncData));

    if (!AsyncData)
        return FALSE;
    if (!SockCreateOrReferenceAsyncThread())
    {
        HeapFree(GetProcessHeap(), 0, AsyncData);
        return FALSE;
    }
    InterlockedIncrement(&Socket->RefCount);
    AsyncData->ParentSocket = Socket;
    AsyncData->SequenceNumber = InterlockedIncrement((PLONG)&Socket->SharedData->SequenceNumber);
    if (NT_SUCCESS(NtSetIoCompletion(SockAsyncCompletionPort, SockProcessQueuedAsyncSelect, AsyncData, STATUS_SUCCESS, 0)))
        return TRUE;
    SockFreeAsyncData(AsyncData);
    return FALSE;
}

/* A process that never selected window events leaves those of the process it has the socket from alone */
VOID
SockReenableAsyncSelectEvent(
    IN PSOCKET_INFORMATION Socket,
    IN ULONG Event)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;
    LONG Disabled;

    if (!SockAsyncSelectCalled || Shared->State == SocketClosed)
        return;
    Disabled = InterlockedAnd(&Shared->AsyncDisabledEvents, ~Event) & Event;
    if (!Disabled || !WantedEvents(Shared))
        return;

    /* Without a poll the event stays off, so that the next call tries again */
    if (!QueuePoll(Socket))
        InterlockedOr(&Shared->AsyncDisabledEvents, Disabled);
}
