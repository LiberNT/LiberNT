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

/* FD_CONNECT is the first message about a connection: until the connect has ended the others wait */
static LONG
WantedEvents(
    _In_ PSOCKET_INFORMATION Socket)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;

    if ((Shared->AsyncEvents & FD_CONNECT) && MsafdIsConnecting(Socket))
        return 0;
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

    for (Index = 0; Index < MSAFD_NETWORK_EVENT_COUNT; Index++)
    {
        Polled = Poll->Events & MsafdNetworkEvents[Index].Polled;
        if (!Polled || !(WantedEvents(Socket) & MsafdNetworkEvents[Index].Event))
            continue;
        Error = NO_ERROR;
        if (Polled & AFD_EVENT_CONNECT_FAIL)
            Error = TranslateNtStatusError(Poll->Status);
        else if (Polled & AFD_EVENT_ABORT)
            Error = WSAECONNABORTED;
        InterlockedOr(&Shared->AsyncDisabledEvents, MsafdNetworkEvents[Index].Event);
        PostEvent(Socket, MsafdNetworkEvents[Index].Event, Error);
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
        /* A poll that ends without a socket has given way to a newer one */
        if (!NT_SUCCESS(IoStatusBlock->Status))
        {
            PostEvent(Socket, 0, TranslateNtStatusError(IoStatusBlock->Status));
        }
        else if (AsyncData->AsyncSelectInfo.HandleCount)
        {
            PostPolledEvents(Socket, AsyncData->AsyncSelectInfo.Handles);
            Again = WantedEvents(Socket) != 0;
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
    NTSTATUS Status;

    RtlZeroMemory(Poll, sizeof(*Poll));
    Poll->Timeout.QuadPart = NO_TIMEOUT;
    Poll->HandleCount = 1;
    Poll->Exclusive = TRUE;
    Poll->Handles[0].Handle = Socket->Handle;
    Poll->Handles[0].Events = MsafdPolledEvents(WantedEvents(Socket));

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

    if (IsCurrent(AsyncData) && WantedEvents(Socket))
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
    if (!Disabled || !WantedEvents(Socket))
        return;

    /* Without a poll the event stays off, so that the next call tries again */
    if (!QueuePoll(Socket))
        InterlockedOr(&Shared->AsyncDisabledEvents, Disabled);
}

/* A connect has ended and the socket is locked. The driver still knows all that has happened meanwhile, so one poll tells it in order */
VOID
MsafdResumeWindowEvents(
    _Inout_ PSOCKET_INFORMATION Socket)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;
    LONG Wanted = WantedEvents(Socket);

    if (!SockAsyncSelectCalled || Shared->State == SocketClosed || !(Shared->AsyncEvents & FD_CONNECT) || !Wanted)
        return;
    if (!QueuePoll(Socket))
        InterlockedOr(&Shared->AsyncDisabledEvents, Wanted);
}

VOID
MsafdStoreWindowSelection(
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_opt_ HWND Window,
    _In_ UINT Message,
    _In_ LONG NetworkEvents)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;

    Shared->hWnd = Window;
    Shared->wMsg = Message;
    Shared->AsyncEvents = NetworkEvents;

    /* A connection is no news for a connected socket, and a stream without one cannot send: connect arms both again */
    if (Shared->State == SocketConnected)
        Shared->AsyncDisabledEvents = FD_CONNECT;
    else
        Shared->AsyncDisabledEvents = MsafdIsConnectionless(Socket) ? 0 : FD_WRITE;
    InterlockedIncrement((PLONG)&Shared->SequenceNumber);
}

INT
MsafdSelectWindowEvents(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_opt_ HWND Window,
    _In_ UINT Message,
    _In_ LONG NetworkEvents)
{
    INT Error;

    if (NetworkEvents && (!SockCreateOrReferenceAsyncThread() || !SockGetAsyncSelectHelperAfdHandle()))
        return WSAENOBUFS;
    Error = MsafdSetNonBlocking(Call, Socket);
    if (Error == NO_ERROR && Socket->NetworkEvents)
        Error = MsafdSelectEvents(Call, Socket, NULL, 0);
    if (Error != NO_ERROR)
        return Error;

    MsafdStoreWindowSelection(Socket, Window, Message, NetworkEvents);
    if (!WantedEvents(Socket) || QueuePoll(Socket))
        return NO_ERROR;
    MsafdStoreWindowSelection(Socket, NULL, 0, 0);
    return WSAENOBUFS;
}

INT
WSPAPI
WSPAsyncSelect(
    SOCKET Handle,
    HWND Window,
    UINT Message,
    LONG NetworkEvents,
    LPINT lpErrno)
{
    PSOCKET_INFORMATION Socket;
    MSAFD_CALL Call;
    INT Error;

    if (!IsWindow(Window) || (NetworkEvents & ~FD_ALL_EVENTS))
        return MsafdReturn(WSAEINVAL, lpErrno);
    Socket = GetSocketStructure(Handle);
    if (!Socket)
        return MsafdReturn(WSAENOTSOCK, lpErrno);
    Error = MsafdBeginCall(&Call);
    if (Error != NO_ERROR)
        return MsafdReturn(Error, lpErrno);
    EnterCriticalSection(&Socket->Lock);
    Error = MsafdSelectWindowEvents(&Call, Socket, Window, Message, NetworkEvents);
    LeaveCriticalSection(&Socket->Lock);
    MsafdEndCall(&Call);
    return MsafdReturn(Error, lpErrno);
}
