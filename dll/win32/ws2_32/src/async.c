/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS WinSock 2 API
 * FILE:        dll/win32/ws2_32/src/async.c
 * PURPOSE:     Async Block Object and Async Thread Management
 * PROGRAMMER:  Alex Ionescu (alex@relsoft.net)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ws2_32.h>

#define HOSTENT_ALIGNMENT 8

typedef struct _ASYNC_THREAD
{
    LIST_ENTRY Requests;
    HANDLE Wake;
    /* The code of the thread stays loaded until the thread ends */
    HMODULE Library;
    DWORD Id;
    HANDLE Current;
    HANDLE Cancelled;
} ASYNC_THREAD, *PASYNC_THREAD;

/* The part of the caller's buffer that is still free, nothing fits any more after the first piece that did not */
typedef struct _REPLY
{
    PCHAR Buffer;
    ULONG Free;
} REPLY, *PREPLY;

typedef ULONG (*PCOPY_RESULT)(PVOID Buffer, ULONG Length, PVOID Result);

BOOLEAN WsAsyncThreadInitialized;
static CRITICAL_SECTION AsyncLock;
/* The thread that takes new requests; one that was told to end is not here any more */
static PASYNC_THREAD ActiveThread;
static LONG WsAsyncTaskHandle;

VOID
WSAAPI
WsAsyncGlobalInitialize(VOID)
{
    InitializeCriticalSection(&AsyncLock);
}

VOID
WSAAPI
WsAsyncGlobalTerminate(VOID)
{
    DeleteCriticalSection(&AsyncLock);
}

static ULONG
CountItems(PCHAR *List)
{
    ULONG Count = 0;

    while (List && List[Count])
        Count++;

    return Count;
}

static ULONG
SizeOfStrings(PCHAR *List)
{
    ULONG Count = CountItems(List), Index, Size = (Count + 1) * sizeof(PCHAR);

    for (Index = 0; Index < Count; Index++)
        Size += (ULONG)strlen(List[Index]) + 1;

    return Size;
}

static REPLY
BeginReply(PVOID Buffer, ULONG Length, ULONG Size)
{
    REPLY Reply = { Buffer, Length };

    ZeroMemory(Buffer, min(Length, Size));
    return Reply;
}

static PVOID
Reserve(PREPLY Reply, ULONG Size)
{
    PCHAR Place = Reply->Buffer;

    if (Size > Reply->Free)
    {
        Reply->Free = 0;
        return NULL;
    }

    Reply->Buffer += Size;
    Reply->Free -= Size;
    return Place;
}

static PVOID
Append(PREPLY Reply, const VOID *Data, ULONG Size)
{
    PVOID Place = Reserve(Reply, Size);

    if (Place)
        CopyMemory(Place, Data, Size);

    return Place;
}

static PCHAR
AppendString(PREPLY Reply, PCSTR String)
{
    return Append(Reply, String, (ULONG)strlen(String) + 1);
}

/* The list ends behind the last string that fits */
static void
AppendStrings(PREPLY Reply, PCHAR *To, PCHAR *From)
{
    ULONG Count = CountItems(From), Index;

    for (Index = 0; To && Index < Count; Index++)
        To[Index] = AppendString(Reply, From[Index]);
}

/* These functions return the size of the whole result, also when the buffer has only room for a part of it */
static ULONG
CopyHost(PVOID Buffer, ULONG Length, PVOID Result)
{
    PHOSTENT Host = Result, Copy;
    ULONG Addresses = CountItems(Host->h_addr_list), Index, Size;
    REPLY Reply;

    Size = sizeof(*Host) + SizeOfStrings(Host->h_aliases) + (ULONG)strlen(Host->h_name) + 1 +
           sizeof(PCHAR) + Addresses * (sizeof(PCHAR) + Host->h_length);
    Size = ALIGN_UP_BY(Size, HOSTENT_ALIGNMENT);

    Reply = BeginReply(Buffer, Length, Size);
    Copy = Reserve(&Reply, sizeof(*Copy));
    if (!Copy)
        return Size;

    Copy->h_addrtype = Host->h_addrtype;
    Copy->h_length = Host->h_length;
    Copy->h_aliases = (PCHAR *)Reserve(&Reply, (CountItems(Host->h_aliases) + 1) * sizeof(PCHAR));
    Copy->h_addr_list = (PCHAR *)Reserve(&Reply, (Addresses + 1) * sizeof(PCHAR));
    for (Index = 0; Copy->h_addr_list && Index < Addresses; Index++)
        Copy->h_addr_list[Index] = Append(&Reply, Host->h_addr_list[Index], Host->h_length);

    Copy->h_name = AppendString(&Reply, Host->h_name);
    AppendStrings(&Reply, Copy->h_aliases, Host->h_aliases);
    return Size;
}

static ULONG
CopyProtocol(PVOID Buffer, ULONG Length, PVOID Result)
{
    PPROTOENT Protocol = Result, Copy;
    ULONG Size = sizeof(*Protocol) + SizeOfStrings(Protocol->p_aliases) + (ULONG)strlen(Protocol->p_name) + 1;
    REPLY Reply = BeginReply(Buffer, Length, Size);

    Copy = Reserve(&Reply, sizeof(*Copy));
    if (!Copy)
        return Size;

    Copy->p_proto = Protocol->p_proto;
    Copy->p_aliases = (PCHAR *)Reserve(&Reply, (CountItems(Protocol->p_aliases) + 1) * sizeof(PCHAR));
    Copy->p_name = AppendString(&Reply, Protocol->p_name);
    AppendStrings(&Reply, Copy->p_aliases, Protocol->p_aliases);
    return Size;
}

static ULONG
CopyService(PVOID Buffer, ULONG Length, PVOID Result)
{
    PSERVENT Service = Result, Copy;
    ULONG Size = sizeof(*Service) + SizeOfStrings(Service->s_aliases) + (ULONG)strlen(Service->s_name) + 1 +
                 (ULONG)strlen(Service->s_proto) + 1;
    REPLY Reply = BeginReply(Buffer, Length, Size);

    Copy = Reserve(&Reply, sizeof(*Copy));
    if (!Copy)
        return Size;

    Copy->s_port = Service->s_port;
    Copy->s_aliases = (PCHAR *)Reserve(&Reply, (CountItems(Service->s_aliases) + 1) * sizeof(PCHAR));
    Copy->s_name = AppendString(&Reply, Service->s_name);
    Copy->s_proto = AppendString(&Reply, Service->s_proto);
    AppendStrings(&Reply, Copy->s_aliases, Service->s_aliases);
    return Size;
}

/* A cancelled request gets no message and its buffer is not touched */
static void
Answer(PASYNC_THREAD Thread, HANDLE Task, HWND Window, UINT Message, PVOID Buffer, ULONG Length, PCOPY_RESULT Copy,
       PVOID Result)
{
    DWORD Error = Result ? NO_ERROR : GetLastError();
    ULONG Size = 0;
    BOOL Cancelled;

    EnterCriticalSection(&AsyncLock);
    Cancelled = Thread->Cancelled == Task;
    if (!Cancelled && Result)
    {
        Size = Copy(Buffer, Length, Result);
        if (Size > Length)
            Error = WSAENOBUFS;
    }

    Thread->Current = NULL;
    LeaveCriticalSection(&AsyncLock);
    if (Cancelled)
        return;

    /* The message has only 16 bits for the size */
    if (Size > MAXWORD)
        Error = WSAEINVAL;

    WPUPostMessage(Window, Message, (WPARAM)Task, WSAMAKEASYNCREPLY(Size, Error));
}

static void
Process(PASYNC_THREAD Thread, PWSASYNCBLOCK Block)
{
    PVOID Result;

    switch (Block->Operation)
    {
        case WsAsyncGetHostByAddr:
        case WsAsyncGetHostByName:
            if (Block->Operation == WsAsyncGetHostByAddr)
                Result = gethostbyaddr(Block->GetHost.ByWhat, Block->GetHost.Length, Block->GetHost.Type);
            else
                Result = gethostbyname(Block->GetHost.ByWhat);

            Answer(Thread, Block->TaskHandle, Block->GetHost.hWnd, Block->GetHost.wMsg, Block->GetHost.Buffer,
                   Block->GetHost.BufferLength, CopyHost, Result);
            break;

        case WsAsyncGetProtoByName:
        case WsAsyncGetProtoByNumber:
            if (Block->Operation == WsAsyncGetProtoByName)
                Result = getprotobyname(Block->GetProto.ByWhat);
            else
                Result = getprotobynumber(PtrToLong(Block->GetProto.ByWhat));

            Answer(Thread, Block->TaskHandle, Block->GetProto.hWnd, Block->GetProto.wMsg, Block->GetProto.Buffer,
                   Block->GetProto.BufferLength, CopyProtocol, Result);
            break;

        case WsAsyncGetServByName:
        case WsAsyncGetServByPort:
            if (Block->Operation == WsAsyncGetServByName)
                Result = getservbyname(Block->GetServ.ByWhat, Block->GetServ.Protocol);
            else
                Result = getservbyport(PtrToLong(Block->GetServ.ByWhat), Block->GetServ.Protocol);

            Answer(Thread, Block->TaskHandle, Block->GetServ.hWnd, Block->GetServ.wMsg, Block->GetServ.Buffer,
                   Block->GetServ.BufferLength, CopyService, Result);
            break;

        default:
            break;
    }
}

/* The library calls this over and over in a lookup that blocks */
static BOOL WINAPI
BlockingHook(VOID)
{
    BOOL Cancelled;

    EnterCriticalSection(&AsyncLock);
    Cancelled = ActiveThread && ActiveThread->Id == GetCurrentThreadId() &&
                ActiveThread->Cancelled == ActiveThread->Current;
    LeaveCriticalSection(&AsyncLock);

    if (Cancelled)
        WSACancelBlockingCall();

    return FALSE;
}

/* Waits for a request, or returns NULL when the thread has to end */
static PWSASYNCBLOCK
NextRequest(PASYNC_THREAD Thread)
{
    PWSASYNCBLOCK Block = NULL;
    BOOL Active = TRUE;

    while (Active && !Block)
    {
        EnterCriticalSection(&AsyncLock);
        Active = ActiveThread == Thread;
        if (Active && !IsListEmpty(&Thread->Requests))
        {
            Block = CONTAINING_RECORD(RemoveHeadList(&Thread->Requests), WSASYNCBLOCK, AsyncQueue);
            Thread->Current = Block->TaskHandle;
        }

        LeaveCriticalSection(&AsyncLock);
        if (Active && !Block)
            WaitForSingleObject(Thread->Wake, INFINITE);
    }

    return Block;
}

static DWORD WINAPI
AsyncThread(PVOID Parameter)
{
    PASYNC_THREAD Thread = Parameter;
    HMODULE Library = Thread->Library;
    PWSASYNCBLOCK Block;

    Thread->Id = GetCurrentThreadId();
    WSASetBlockingHook((FARPROC)BlockingHook);
    while ((Block = NextRequest(Thread)) != NULL)
    {
        Process(Thread, Block);
        HeapFree(WsSockHeap, 0, Block);
    }

    /* Nobody else knows this thread any more, and the requests that still wait get no answer */
    while (!IsListEmpty(&Thread->Requests))
        HeapFree(WsSockHeap, 0, CONTAINING_RECORD(RemoveHeadList(&Thread->Requests), WSASYNCBLOCK, AsyncQueue));

    WSACleanup();
    CloseHandle(Thread->Wake);
    HeapFree(WsSockHeap, 0, Thread);
    FreeLibraryAndExitThread(Library, 0);
}

/* The caller has started Winsock for the thread */
static PASYNC_THREAD
StartThread(void)
{
    PASYNC_THREAD Thread;
    HANDLE Handle;

    Thread = HeapAlloc(WsSockHeap, HEAP_ZERO_MEMORY, sizeof(*Thread));
    if (!Thread)
        return NULL;

    InitializeListHead(&Thread->Requests);
    Thread->Wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (Thread->Wake)
    {
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)AsyncThread, &Thread->Library))
        {
            Handle = CreateThread(NULL, 0, AsyncThread, Thread, 0, NULL);
            if (Handle)
            {
                CloseHandle(Handle);
                return Thread;
            }

            FreeLibrary(Thread->Library);
        }

        CloseHandle(Thread->Wake);
    }

    HeapFree(WsSockHeap, 0, Thread);
    return NULL;
}

BOOL
WSAAPI
WsAsyncCheckAndInitThread(VOID)
{
    PASYNC_THREAD NewThread = NULL;
    WSADATA Data;
    BOOL Started;

    EnterCriticalSection(&AsyncLock);
    Started = ActiveThread != NULL;
    LeaveCriticalSection(&AsyncLock);
    if (Started)
        return TRUE;

    /*
     * The thread counts as one more user of Winsock, so the lookups work until it ends.
     * WSACleanup takes the lock of the start before the one of this file, so start without the latter.
     */
    if (WSAStartup(MAKEWORD(2, 2), &Data) != ERROR_SUCCESS)
        return FALSE;

    EnterCriticalSection(&AsyncLock);
    if (!ActiveThread)
        ActiveThread = NewThread = StartThread();

    Started = ActiveThread != NULL;
    WsAsyncThreadInitialized = (BOOLEAN)Started;
    LeaveCriticalSection(&AsyncLock);
    if (!NewThread)
        WSACleanup();

    return Started;
}

/* The last program part that used Winsock is done, only the thread itself still counts as a user */
VOID
WSAAPI
WsAsyncTerminateThread(VOID)
{
    EnterCriticalSection(&AsyncLock);
    if (ActiveThread)
    {
        SetEvent(ActiveThread->Wake);
        ActiveThread = NULL;
        WsAsyncThreadInitialized = FALSE;
    }

    LeaveCriticalSection(&AsyncLock);
}

PWSASYNCBLOCK
WSAAPI
WsAsyncAllocateBlock(IN SIZE_T ExtraLength)
{
    PWSASYNCBLOCK Block;

    /* The length may come from the caller as a negative number */
    if (ExtraLength > MAXLONG)
        return NULL;

    Block = HeapAlloc(WsSockHeap, 0, sizeof(*Block) + ExtraLength);
    if (!Block)
        return NULL;

    do
    {
        Block->TaskHandle = LongToHandle(InterlockedIncrement(&WsAsyncTaskHandle));
    } while (!Block->TaskHandle);

    return Block;
}

/* A request that comes when Winsock was cleaned up meanwhile gets no answer, like the ones that waited then */
VOID
WSAAPI
WsAsyncQueueRequest(IN PWSASYNCBLOCK AsyncBlock)
{
    BOOL Queued;

    EnterCriticalSection(&AsyncLock);
    Queued = ActiveThread != NULL;
    if (Queued)
    {
        InsertTailList(&ActiveThread->Requests, &AsyncBlock->AsyncQueue);
        SetEvent(ActiveThread->Wake);
    }

    LeaveCriticalSection(&AsyncLock);
    if (!Queued)
        HeapFree(WsSockHeap, 0, AsyncBlock);
}

static PWSASYNCBLOCK
FindRequest(PASYNC_THREAD Thread, HANDLE Task)
{
    PLIST_ENTRY Entry;
    PWSASYNCBLOCK Block;

    for (Entry = Thread->Requests.Flink; Entry != &Thread->Requests; Entry = Entry->Flink)
    {
        Block = CONTAINING_RECORD(Entry, WSASYNCBLOCK, AsyncQueue);
        if (Block->TaskHandle == Task)
            return Block;
    }

    return NULL;
}

/* A thread without work takes the handle NULL for its current request, so cancelling that succeeds */
INT
WSAAPI
WsAsyncCancelRequest(IN HANDLE TaskHandle)
{
    PWSASYNCBLOCK Block = NULL;
    INT Error = WSAEINVAL;

    EnterCriticalSection(&AsyncLock);
    if (ActiveThread && ActiveThread->Current == TaskHandle)
    {
        ActiveThread->Cancelled = TaskHandle;
        Error = NO_ERROR;
    }
    else if (ActiveThread)
    {
        Block = FindRequest(ActiveThread, TaskHandle);
        if (Block)
        {
            RemoveEntryList(&Block->AsyncQueue);
            Error = NO_ERROR;
        }
    }

    LeaveCriticalSection(&AsyncLock);
    if (Block)
        HeapFree(WsSockHeap, 0, Block);

    return Error;
}
