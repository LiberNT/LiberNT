/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The thread behind WSAAsyncGetXbyY: its answers, its end and its reference on the library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define fd_set HostFdSet
#define select HostSelect
#define timeval HostTimeval
#include <pthread.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#undef fd_set
#undef select
#undef timeval

#include <ws2_32.h>
#include <hostatomic.h>
#include "dll/win32/ws2_32/src/async.c"
#include "dll/win32/ws2_32/src/startup.c"
#include <hostcheck.h>

#define WINDOW        ((HWND)(ULONG_PTR)0x77)
#define MESSAGE       0x405
#define LIBRARY       ((HMODULE)(ULONG_PTR)0x18000000)
#define THREAD_HANDLE ((HANDLE)(ULONG_PTR)0x7EAD)
#define UNKNOWN_TASK  ((HANDLE)(ULONG_PTR)0x77777)
#define NO_LIMIT      (-1)
#define UNTOUCHED     0xCC
#define MAX_MESSAGES  64
#define MAX_THREADS   4
#define MAX_REQUESTS  200000
#define LONG_NAME     70000

typedef struct
{
    pthread_mutex_t Mutex;
    pthread_cond_t Changed;
    BOOL Set;
} HOST_EVENT;

typedef struct
{
    HANDLE Task;
    LPARAM Reply;
} HOST_MESSAGE;

/* What the library holds of the system */
static struct
{
    LONG Blocks, Events, References, ThreadHandles, Processes, Locks;
} Held;

static LONG AllocationsLeft = NO_LIMIT, EventsLeft = NO_LIMIT, LibrariesLeft = NO_LIMIT;
static LONG StartsLeft = NO_LIMIT, ThreadsLeft = NO_LIMIT;
static LONG BadCalls, BadLibraries, CancelledCalls;
static __thread DWORD LastError, ThreadId;
static HOST_MESSAGE Messages[MAX_MESSAGES];
static LONG MessageCount;
static HOSTENT *Host;
static PROTOENT *Protocol;
static SERVENT *Service;
static DWORD LookupError;
static FARPROC Hook;
/* Called in the middle of a lookup, and when a thread of the library has nothing to do */
static void (*DuringLookup)(void);
static void (*WhenIdle)(void);

/* The threads of the library run one at a time when the test says so, or as threads of the host */
static BOOL RealThreads;
static struct { LPTHREAD_START_ROUTINE Start; PVOID Parameter; } Threads[MAX_THREADS];
static LONG ThreadCount;
static jmp_buf ThreadEnd;
static BOOL Ended;
static LONG LiveThreads, Answered[MAX_REQUESTS];

HANDLE WsSockHeap;
HINSTANCE WsDllHandle = LIBRARY;
PWSPROCESS CurrentWsProcess;

/* The stand-ins are called from many threads, so they only count what is wrong */
#define EXPECT(Condition) do { if (!(Condition)) __atomic_add_fetch(&BadCalls, 1, __ATOMIC_SEQ_CST); } while (0)

static BOOL
Take(LONG *Left)
{
    if (*Left == 0)
        return FALSE;
    if (*Left > 0)
        --*Left;

    return TRUE;
}

DWORD WINAPI GetLastError(VOID) { return LastError; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }
DWORD WINAPI GetCurrentThreadId(VOID) { return ThreadId; }
LPSTR WINAPI lstrcpyA(LPSTR To, LPCSTR From) { return strcpy(To, From); }

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    PVOID Memory;

    if (!Take(&AllocationsLeft) || Size > MAXLONG)
        return NULL;

    Memory = malloc(Size);
    memset(Memory, (Flags & HEAP_ZERO_MEMORY) ? 0 : UNTOUCHED, Size);
    __atomic_add_fetch(&Held.Blocks, 1, __ATOMIC_SEQ_CST);
    return Memory;
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory)
{
    __atomic_sub_fetch(&Held.Blocks, 1, __ATOMIC_SEQ_CST);
    free(Memory);
    return TRUE;
}

VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Section)
{
    pthread_mutexattr_t Attributes;
    pthread_mutex_t *Mutex = malloc(sizeof(*Mutex));

    pthread_mutexattr_init(&Attributes);
    pthread_mutexattr_settype(&Attributes, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(Mutex, &Attributes);
    Section->LockSemaphore = Mutex;
    Held.Locks++;
}

VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Section)
{
    pthread_mutex_destroy(Section->LockSemaphore);
    free(Section->LockSemaphore);
    Section->LockSemaphore = NULL;
    Held.Locks--;
}

VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section) { pthread_mutex_lock(Section->LockSemaphore); }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { pthread_mutex_unlock(Section->LockSemaphore); }

HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Attributes, BOOL Manual, BOOL State, LPCWSTR Name)
{
    HOST_EVENT *Event;

    EXPECT(!Manual && !State);
    if (!Take(&EventsLeft))
        return NULL;

    Event = calloc(1, sizeof(*Event));
    pthread_mutex_init(&Event->Mutex, NULL);
    pthread_cond_init(&Event->Changed, NULL);
    __atomic_add_fetch(&Held.Events, 1, __ATOMIC_SEQ_CST);
    return Event;
}

HANDLE WINAPI CreateEventA(LPSECURITY_ATTRIBUTES Attributes, BOOL Manual, BOOL State, LPCSTR Name)
{
    return CreateEventW(Attributes, Manual, State, NULL);
}

BOOL WINAPI SetEvent(HANDLE Handle)
{
    HOST_EVENT *Event = Handle;

    if (!Event)
        return FALSE;

    pthread_mutex_lock(&Event->Mutex);
    Event->Set = TRUE;
    pthread_cond_signal(&Event->Changed);
    pthread_mutex_unlock(&Event->Mutex);
    return TRUE;
}

DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Milliseconds)
{
    HOST_EVENT *Event = Handle;

    EXPECT(Milliseconds == INFINITE);
    if (!RealThreads && !Event->Set)
    {
        if (WhenIdle)
            WhenIdle();
        if (!Event->Set)
            longjmp(ThreadEnd, 1);
    }

    pthread_mutex_lock(&Event->Mutex);
    while (!Event->Set)
        pthread_cond_wait(&Event->Changed, &Event->Mutex);

    Event->Set = FALSE;
    pthread_mutex_unlock(&Event->Mutex);
    return WAIT_OBJECT_0;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    HOST_EVENT *Event = Handle;

    if (Handle == THREAD_HANDLE)
    {
        __atomic_sub_fetch(&Held.ThreadHandles, 1, __ATOMIC_SEQ_CST);
        return TRUE;
    }

    pthread_mutex_destroy(&Event->Mutex);
    pthread_cond_destroy(&Event->Changed);
    free(Event);
    __atomic_sub_fetch(&Held.Events, 1, __ATOMIC_SEQ_CST);
    return TRUE;
}

BOOL WINAPI GetModuleHandleExW(DWORD Flags, LPCWSTR Address, HMODULE *Module)
{
    EXPECT(Flags == GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS && Address);
    *Module = NULL;
    if (!Take(&LibrariesLeft))
        return FALSE;

    *Module = LIBRARY;
    __atomic_add_fetch(&Held.References, 1, __ATOMIC_SEQ_CST);
    return TRUE;
}

BOOL WINAPI FreeLibrary(HMODULE Module)
{
    if (Module == LIBRARY)
        __atomic_sub_fetch(&Held.References, 1, __ATOMIC_SEQ_CST);
    else
        __atomic_add_fetch(&BadLibraries, 1, __ATOMIC_SEQ_CST);

    return TRUE;
}

VOID WINAPI FreeLibraryAndExitThread(HMODULE Module, DWORD Code)
{
    FreeLibrary(Module);
    if (!RealThreads)
    {
        Ended = TRUE;
        longjmp(ThreadEnd, 1);
    }

    __atomic_sub_fetch(&LiveThreads, 1, __ATOMIC_SEQ_CST);
    pthread_exit(NULL);
}

static void *
RunRealThread(void *Parameter)
{
    ULONG_PTR Index = (ULONG_PTR)Parameter;

    ThreadId = 1000 + (DWORD)Index;
    Threads[Index].Start(Threads[Index].Parameter);
    return NULL;
}

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES Attributes, SIZE_T Stack, LPTHREAD_START_ROUTINE Start, LPVOID Parameter, DWORD Flags,
                           LPDWORD Id)
{
    LONG Index = ThreadCount;
    pthread_t Thread;

    if (!Take(&ThreadsLeft))
        return NULL;

    /* A slot is used again when the thread before it is gone */
    while (RealThreads && __atomic_load_n(&LiveThreads, __ATOMIC_SEQ_CST) >= MAX_THREADS - 1)
        sched_yield();

    Threads[Index].Start = Start;
    Threads[Index].Parameter = Parameter;
    ThreadCount = (Index + 1) % MAX_THREADS;
    __atomic_add_fetch(&Held.ThreadHandles, 1, __ATOMIC_SEQ_CST);
    if (RealThreads)
    {
        __atomic_add_fetch(&LiveThreads, 1, __ATOMIC_SEQ_CST);
        pthread_create(&Thread, NULL, RunRealThread, (void *)(ULONG_PTR)Index);
        pthread_detach(Thread);
    }

    return THREAD_HANDLE;
}

/* The thread runs until it ends or has nothing to do; it starts anew each time, as if the wait had returned */
static BOOL
RunThread(LONG Index)
{
    DWORD Caller = ThreadId;

    Ended = FALSE;
    ThreadId = 1000 + Index;
    if (!setjmp(ThreadEnd))
        Threads[Index].Start(Threads[Index].Parameter);

    ThreadId = Caller;
    return Ended;
}

INT WSAAPI WsSockStartup(VOID) { return NO_ERROR; }
DWORD WSAAPI WsThreadStartup(VOID) { return ERROR_SUCCESS; }

INT WSAAPI WsProcStartup(VOID)
{
    if (!Take(&StartsLeft))
        return WSASYSCALLFAILURE;

    CurrentWsProcess = calloc(1, sizeof(*CurrentWsProcess));
    Held.Processes++;
    return ERROR_SUCCESS;
}

VOID WSAAPI WsProcDelete(PWSPROCESS Process)
{
    CurrentWsProcess = NULL;
    Held.Processes--;
    free(Process);
}

VOID WSAAPI WsProcSetVersion(PWSPROCESS Process, WORD Version) { }

INT WSAAPI WsApiProlog(PWSPROCESS *Process, PWSTHREAD *Thread)
{
    *Process = CurrentWsProcess;
    *Thread = NULL;
    return *Process ? ERROR_SUCCESS : WSANOTINITIALISED;
}

FARPROC WSAAPI WSASetBlockingHook(FARPROC New)
{
    __atomic_store_n(&Hook, New, __ATOMIC_SEQ_CST);
    return NULL;
}

int WSAAPI WSACancelBlockingCall(void)
{
    CancelledCalls++;
    return 0;
}

/* Each lookup fills the buffer of the thread anew */
static PVOID
Lookup(PVOID Result, SIZE_T Size)
{
    static __thread union { HOSTENT Host; PROTOENT Protocol; SERVENT Service; } Buffer;

    if (DuringLookup)
        DuringLookup();

    LastError = Result ? NO_ERROR : LookupError;
    return Result ? memcpy(&Buffer, Result, Size) : NULL;
}

HOSTENT * WSAAPI gethostbyname(const char *Name)
{
    EXPECT(!strcmp(Name, "host"));
    return Lookup(Host, sizeof(*Host));
}

HOSTENT * WSAAPI gethostbyaddr(const char *Address, int Length, int Type)
{
    EXPECT(!memcmp(Address, "addr", 4) && Length == 4 && Type == AF_INET);
    return Lookup(Host, sizeof(*Host));
}

PROTOENT * WSAAPI getprotobyname(const char *Name)
{
    EXPECT(!strcmp(Name, "udp"));
    return Lookup(Protocol, sizeof(*Protocol));
}

PROTOENT * WSAAPI getprotobynumber(int Number)
{
    EXPECT(Number == -17);
    return Lookup(Protocol, sizeof(*Protocol));
}

SERVENT * WSAAPI getservbyname(const char *Name, const char *Transport)
{
    EXPECT(!strcmp(Name, "ftp") && !strcmp(Transport, "tcp"));
    return Lookup(Service, sizeof(*Service));
}

SERVENT * WSAAPI getservbyport(int Port, const char *Transport)
{
    EXPECT(Port == 21 && !strcmp(Transport, "tcp"));
    return Lookup(Service, sizeof(*Service));
}

BOOL WSPAPI WPUPostMessage(HWND Window, UINT Message, WPARAM First, LPARAM Second)
{
    if (RealThreads)
    {
        EXPECT(First < MAX_REQUESTS);
        __atomic_add_fetch(&Answered[First], 1, __ATOMIC_SEQ_CST);
        return TRUE;
    }

    EXPECT(Window == WINDOW && Message == MESSAGE && MessageCount < MAX_MESSAGES);
    Messages[MessageCount].Task = (HANDLE)First;
    Messages[MessageCount++].Reply = Second;
    return TRUE;
}

/* What WSAAsyncGetXbyY do */
static HANDLE
Ask(WSASYNCOPS Operation, PVOID Buffer, INT Length)
{
    static const char *const Names[] = { "addr", "host", "udp", NULL, "ftp", NULL };
    const char *Name = Names[Operation];
    PWSASYNCBLOCK Block;
    HANDLE Task;
    PCHAR What;

    if (!WsAsyncCheckAndInitThread())
        return NULL;

    Block = WsAsyncAllocateBlock(Name ? strlen(Name) + 1 : 0);
    if (!Block)
        return NULL;

    What = (PCHAR)(Block + 1);
    if (Name)
        strcpy(What, Name);

    Block->Operation = Operation;
    switch (Operation)
    {
        case WsAsyncGetHostByAddr:
        case WsAsyncGetHostByName:
            Block->GetHost.hWnd = WINDOW;
            Block->GetHost.wMsg = MESSAGE;
            Block->GetHost.ByWhat = What;
            Block->GetHost.Length = 4;
            Block->GetHost.Type = AF_INET;
            Block->GetHost.Buffer = Buffer;
            Block->GetHost.BufferLength = Length;
            break;

        case WsAsyncGetProtoByName:
        case WsAsyncGetProtoByNumber:
            Block->GetProto.hWnd = WINDOW;
            Block->GetProto.wMsg = MESSAGE;
            Block->GetProto.ByWhat = Name ? What : UlongToPtr(-17);
            Block->GetProto.Buffer = Buffer;
            Block->GetProto.BufferLength = Length;
            break;

        default:
            Block->GetServ.hWnd = WINDOW;
            Block->GetServ.wMsg = MESSAGE;
            Block->GetServ.ByWhat = Name ? What : UlongToPtr(21);
            Block->GetServ.Protocol = "tcp";
            Block->GetServ.Buffer = Buffer;
            Block->GetServ.BufferLength = Length;
            break;
    }

    Task = Block->TaskHandle;
    WsAsyncQueueRequest(Block);
    return Task;
}

static void
Begin(void)
{
    WSADATA Data;

    memset(&Held, 0, sizeof(Held));
    MessageCount = ThreadCount = BadCalls = BadLibraries = CancelledCalls = 0;
    DuringLookup = WhenIdle = NULL;
    ThreadId = 1;
    WsCreateStartupSynchronization();
    WsAsyncGlobalInitialize();
    HOST_CHECK(WSAStartup(MAKEWORD(2, 2), &Data) == 0);
}

/* The program cleans up and the thread, if there is one, ends */
static void
End(const char *What, LONG Thread)
{
    HOST_CHECK(WSACleanup() == 0);
    if (Thread >= 0)
        HOST_CHECK_MSG(RunThread(Thread), "%s: the thread does not end", What);

    HOST_CHECK_MSG(!CurrentWsProcess && !Held.Processes, "%s: Winsock stays started", What);
    HOST_CHECK_MSG(Held.References == 0 && !BadLibraries, "%s: %d references, %d bad", What, (int)Held.References, (int)BadLibraries);
    HOST_CHECK_MSG(Held.Blocks == 0, "%s: %d blocks stay", What, (int)Held.Blocks);
    HOST_CHECK_MSG(Held.Events == 0, "%s: %d events stay", What, (int)Held.Events);
    HOST_CHECK(Held.ThreadHandles == 0);
    HOST_CHECK_MSG(BadCalls == 0, "%s: %d bad calls", What, (int)BadCalls);
    WsAsyncGlobalTerminate();
    WsDestroyStartupSynchronization();
    HOST_CHECK(Held.Locks == 0);
}

static char *NoStrings[] = { NULL }, *UdpAliases[] = { "UDP", NULL }, *HttpAliases[] = { "www", "www-http", NULL };
static char *HostAliases[] = { "a", "bcd", NULL }, *Addresses[] = { "\x7f\0\0\1", "\x0a\0\0\2", NULL }, *OneAddress[] = { "\x7f\0\0\1", NULL };
static PROTOENT Udp = { "udp", UdpAliases, 17 }, Bare = { "udp", NULL, 17 };
static SERVENT Ftp = { .s_name = "ftp", .s_aliases = NoStrings, .s_port = 0x1500, .s_proto = "tcp" };
static SERVENT Http = { .s_name = "http", .s_aliases = HttpAliases, .s_port = 0x5000, .s_proto = "tcp" };
static HOSTENT Local = { "WIN11PE-VM-HOST-012", NoStrings, AF_INET, 4, OneAddress }, Many = { "host", HostAliases, AF_INET, 4, Addresses };

typedef struct
{
    const char *What;
    WSASYNCOPS Operation;
    PVOID Result;
    ULONG Size, Fixed;
    /* The pieces in the order in which they are written; a list starts with its pointers */
    struct { ULONG End, Pointer, Target; const char *Data; } Pieces[8];
} REPLY_CASE;

/* The sizes and offsets that a 64 bit system gives */
static const REPLY_CASE Replies[] =
{
    { "udp", WsAsyncGetProtoByNumber, &Udp, 48, 24, { { 40, 8, 24, NULL }, { 44, 0, 40, "udp" }, { 48, 24, 44, "UDP" } } },
    { "udp by name", WsAsyncGetProtoByName, &Udp, 48, 24, { { 40, 8, 24, NULL }, { 44, 0, 40, "udp" }, { 48, 24, 44, "UDP" } } },
    { "no aliases", WsAsyncGetProtoByNumber, &Bare, 36, 24, { { 32, 8, 24, NULL }, { 36, 0, 32, "udp" } } },
    { "ftp", WsAsyncGetServByPort, &Ftp, 48, 32, { { 40, 8, 32, NULL }, { 44, 0, 40, "ftp" }, { 48, 16, 44, "tcp" } } },
    { "http", WsAsyncGetServByName, &Http, 78, 32,
      { { 56, 8, 32, NULL }, { 61, 0, 56, "http" }, { 65, 16, 61, "tcp" }, { 69, 32, 65, "www" }, { 78, 40, 69, "www-http" } } },
    { "local host", WsAsyncGetHostByName, &Local, 80, 32,
      { { 40, 8, 32, NULL }, { 56, 24, 40, NULL }, { 60, 40, 56, "\x7f\0\0\1" }, { 80, 0, 60, "WIN11PE-VM-HOST-012" } } },
    { "two addresses", WsAsyncGetHostByAddr, &Many, 104, 32,
      { { 56, 8, 32, NULL }, { 80, 24, 56, NULL }, { 84, 56, 80, "\x7f\0\0\1" }, { 88, 64, 84, "\x0a\0\0\2" }, { 93, 0, 88, "host" },
        { 95, 32, 93, "a" }, { 99, 40, 95, "bcd" } } }
};

static void
SetResults(PVOID Result)
{
    Host = Result;
    Protocol = Result;
    Service = Result;
}

/* Every piece is there when it and all before it fit, and nothing is written past the buffer or past the size */
static BOOL
IsReply(const REPLY_CASE *Case, const UCHAR *Buffer, ULONG Length)
{
    ULONG Index, Written = min(Length, Case->Size);
    PCHAR Pointer;

    for (Index = 0; Case->Pieces[Index].End; Index++)
    {
        if (Case->Pieces[Index].Pointer + sizeof(Pointer) > Written)
            continue;

        memcpy(&Pointer, Buffer + Case->Pieces[Index].Pointer, sizeof(Pointer));
        if (Case->Pieces[Index].End > Length)
        {
            if (Pointer)
                return FALSE;
        }
        else if (Pointer != (PCHAR)Buffer + Case->Pieces[Index].Target)
        {
            return FALSE;
        }
        else if (Case->Pieces[Index].Data &&
                 memcmp(Pointer, Case->Pieces[Index].Data, Case->Pieces[Index].End - Case->Pieces[Index].Target))
        {
            return FALSE;
        }
    }

    for (Index = Written; Index < Length; Index++)
    {
        if (Buffer[Index] != UNTOUCHED)
            return FALSE;
    }

    return TRUE;
}

static void
TestReplies(void)
{
    const REPLY_CASE *Case;
    ULONG Length, Given, Wrong, WrongReply;
    UCHAR *Buffer;
    HANDLE Task;

    for (Case = Replies; Case < Replies + ARRAYSIZE(Replies); Case++)
    {
        Begin();
        SetResults(Case->Result);
        Wrong = WrongReply = 0;
        for (Length = 0; Length <= Case->Size + 9; Length++)
        {
            /* The last length is the highest one there is, for a buffer that is just large enough */
            Given = Length == Case->Size + 9 ? (ULONG)-1 : Length;
            Buffer = malloc(Given == (ULONG)-1 ? Case->Size : Length);
            memset(Buffer, UNTOUCHED, Given == (ULONG)-1 ? Case->Size : Length);
            MessageCount = 0;
            Task = Ask(Case->Operation, Buffer, Given);
            RunThread(0);
            if (MessageCount != 1 || Messages[0].Task != Task ||
                Messages[0].Reply != (LPARAM)(Case->Size | (Given < Case->Size ? WSAENOBUFS << 16 : 0)))
                WrongReply++;

            Wrong += !IsReply(Case, Buffer, Given == (ULONG)-1 ? Case->Size : Length);
            free(Buffer);
        }

        HOST_CHECK_MSG(!WrongReply, "%s: %u wrong messages, the last %llx", Case->What, (unsigned)WrongReply,
                       MessageCount ? (unsigned long long)Messages[0].Reply : 0);
        HOST_CHECK_MSG(!Wrong, "%s: %u wrong buffers", Case->What, (unsigned)Wrong);
        End(Case->What, 0);
    }
}

static void
TestFixedParts(void)
{
    DECLSPEC_ALIGN(16) UCHAR Buffer[256];

    Begin();
    SetResults(&Ftp);
    Ask(WsAsyncGetServByPort, Buffer, sizeof(Buffer));
    RunThread(0);
    HOST_CHECK(((SERVENT *)Buffer)->s_port == 0x1500);
    SetResults(&Udp);
    Ask(WsAsyncGetProtoByNumber, Buffer, sizeof(Buffer));
    RunThread(0);
    HOST_CHECK(((PROTOENT *)Buffer)->p_proto == 17);
    SetResults(&Many);
    Ask(WsAsyncGetHostByName, Buffer, sizeof(Buffer));
    RunThread(0);
    HOST_CHECK(((HOSTENT *)Buffer)->h_addrtype == AF_INET && ((HOSTENT *)Buffer)->h_length == 4);
    HOST_CHECK(MessageCount == 3);
    End("fixed parts", 0);
}

static void
TestLongReply(void)
{
    static char Name[LONG_NAME + 1], Buffer[LONG_NAME + 100];
    PROTOENT Long = { Name, NoStrings, 1 };
    ULONG Size = 24 + 8 + LONG_NAME + 1;

    memset(Name, 'x', LONG_NAME);
    Begin();
    SetResults(&Long);
    Ask(WsAsyncGetProtoByNumber, Buffer, sizeof(Buffer));
    Ask(WsAsyncGetProtoByNumber, Buffer, 10);
    RunThread(0);
    HOST_CHECK(MessageCount == 2);
    HOST_CHECK_MSG(Messages[0].Reply == (LPARAM)((Size & 0xFFFF) | WSAEINVAL << 16), "%llx", (unsigned long long)Messages[0].Reply);
    HOST_CHECK_MSG(Messages[1].Reply == (LPARAM)((Size & 0xFFFF) | WSAEINVAL << 16), "%llx", (unsigned long long)Messages[1].Reply);
    End("a long reply", 0);
}

static void
TestFailedLookups(void)
{
    WSASYNCOPS Operation;
    UCHAR Buffer[64];
    ULONG Index, Written = 0;

    Begin();
    SetResults(NULL);
    LookupError = WSANO_DATA;
    memset(Buffer, UNTOUCHED, sizeof(Buffer));
    for (Operation = WsAsyncGetHostByAddr; Operation < WsAsyncTerminate; Operation++)
        Ask(Operation, Buffer, sizeof(Buffer));

    RunThread(0);
    HOST_CHECK(MessageCount == WsAsyncTerminate);
    for (Index = 0; Index < (ULONG)MessageCount; Index++)
        HOST_CHECK(Messages[Index].Reply == (LPARAM)(WSANO_DATA << 16));
    for (Index = 0; Index < sizeof(Buffer); Index++)
        Written += Buffer[Index] != UNTOUCHED;

    HOST_CHECK(!Written);
    End("failed lookups", 0);
}

static UCHAR SharedBuffer[256];

static void
AskWhenIdle(void)
{
    WhenIdle = NULL;
    Ask(WsAsyncGetProtoByName, SharedBuffer, sizeof(SharedBuffer));
}

static void
TestWake(void)
{
    Begin();
    SetResults(&Udp);
    HOST_CHECK(WsAsyncCheckAndInitThread() && WsAsyncThreadInitialized);
    WhenIdle = AskWhenIdle;
    RunThread(0);
    HOST_CHECK_MSG(MessageCount == 1, "a request does not wake the thread");
    WhenIdle = WsAsyncTerminateThread;
    HOST_CHECK_MSG(RunThread(0), "the thread is not woken to end");
    HOST_CHECK(!WsAsyncThreadInitialized && CurrentWsProcess->RefCount == 1);
    End("wake", -1);
}

static HANDLE Wanted;
static INT CancelResult[2];
static LONG CallsBefore;

static void
CancelCurrent(void)
{
    DuringLookup = NULL;
    ((BOOL (WINAPI *)(void))Hook)();
    CallsBefore = CancelledCalls;
    CancelResult[0] = WsAsyncCancelRequest(Wanted);
    CancelResult[1] = WsAsyncCancelRequest(Wanted);
    HOST_CHECK(((BOOL (WINAPI *)(void))Hook)() == FALSE);
}

static void
TestCancel(void)
{
    HANDLE Tasks[3];
    LONG Blocks;

    Begin();
    HOST_CHECK(WsAsyncCancelRequest(NULL) == WSAEINVAL);
    HOST_CHECK(WsAsyncCancelRequest(UNKNOWN_TASK) == WSAEINVAL);

    SetResults(&Udp);
    Tasks[0] = Ask(WsAsyncGetProtoByName, SharedBuffer, sizeof(SharedBuffer));
    Blocks = Held.Blocks;
    Tasks[1] = Ask(WsAsyncGetProtoByName, SharedBuffer, sizeof(SharedBuffer));
    Tasks[2] = Ask(WsAsyncGetProtoByName, SharedBuffer, sizeof(SharedBuffer));
    HOST_CHECK(Tasks[0] && Tasks[1] && Tasks[2] && Tasks[0] != Tasks[1] && Tasks[1] != Tasks[2]);
    HOST_CHECK(WsAsyncCancelRequest(UNKNOWN_TASK) == WSAEINVAL);
    HOST_CHECK(WsAsyncCancelRequest(Tasks[1]) == NO_ERROR);
    HOST_CHECK(WsAsyncCancelRequest(Tasks[1]) == WSAEINVAL);
    HOST_CHECK(Held.Blocks == Blocks + 1);
    RunThread(0);
    HOST_CHECK(MessageCount == 2 && Messages[0].Task == Tasks[0] && Messages[1].Task == Tasks[2]);
    HOST_CHECK(WsAsyncCancelRequest(Tasks[2]) == WSAEINVAL);
    HOST_CHECK(WsAsyncCancelRequest(NULL) == NO_ERROR);

    /* In the middle of the lookup */
    MessageCount = 0;
    memset(SharedBuffer, UNTOUCHED, sizeof(SharedBuffer));
    Wanted = Ask(WsAsyncGetProtoByName, SharedBuffer, sizeof(SharedBuffer));
    DuringLookup = CancelCurrent;
    RunThread(0);
    HOST_CHECK(CancelResult[0] == NO_ERROR && CancelResult[1] == NO_ERROR);
    HOST_CHECK_MSG(CallsBefore == 0 && CancelledCalls == 1, "%d and %d blocking calls cancelled", (int)CallsBefore, (int)CancelledCalls);
    HOST_CHECK(MessageCount == 0 && SharedBuffer[0] == UNTOUCHED);
    HOST_CHECK(WsAsyncCancelRequest(Wanted) == WSAEINVAL);

    Tasks[0] = Ask(WsAsyncGetProtoByName, SharedBuffer, sizeof(SharedBuffer));
    RunThread(0);
    HOST_CHECK(MessageCount == 1 && Messages[0].Task == Tasks[0]);
    End("cancel", 0);
}

static void
CleanUpNow(void)
{
    DuringLookup = NULL;
    HOST_CHECK(WSACleanup() == 0);
    HOST_CHECK_MSG(WsAsyncCancelRequest(Wanted) == WSAEINVAL, "the thread that ends still takes orders");
}

static void
TestCleanupWithRequests(void)
{
    WSADATA Data;
    int Index;

    /* The thread did not start to work yet */
    Begin();
    SetResults(&Udp);
    for (Index = 0; Index < 5; Index++)
        Ask(WsAsyncGetProtoByName, SharedBuffer, sizeof(SharedBuffer));

    HOST_CHECK(Held.References == 1);
    End("five requests wait", 0);
    HOST_CHECK_MSG(MessageCount == 0, "%d answers after the cleanup", (int)MessageCount);

    /* It is in a lookup, which is answered; the ones behind it are not */
    Begin();
    HOST_CHECK(WSAStartup(MAKEWORD(2, 2), &Data) == 0);
    Wanted = Ask(WsAsyncGetProtoByName, SharedBuffer, sizeof(SharedBuffer));
    for (Index = 0; Index < 4; Index++)
        Ask(WsAsyncGetProtoByName, SharedBuffer, sizeof(SharedBuffer));

    HOST_CHECK(WSACleanup() == 0);
    DuringLookup = CleanUpNow;
    HOST_CHECK_MSG(RunThread(0), "the thread does not end");
    HOST_CHECK_MSG(MessageCount == 1 && Messages[0].Task == Wanted, "%d answers", (int)MessageCount);
    HOST_CHECK(WSAStartup(MAKEWORD(2, 2), &Data) == 0);
    End("cleanup in a lookup", -1);
}

static HANDLE Second;

/* The program cleans up, starts anew and asks again while the first thread is still in its lookup */
static void
StartSecondThread(void)
{
    WSADATA Data;

    DuringLookup = NULL;
    HOST_CHECK(WSACleanup() == 0);
    HOST_CHECK(WSAStartup(MAKEWORD(2, 2), &Data) == 0);
    Second = Ask(WsAsyncGetProtoByName, SharedBuffer, sizeof(SharedBuffer));
    HOST_CHECK(ThreadCount == 2 && Held.References == 2);
}

static void
EndFirstThread(void)
{
    jmp_buf Saved;

    /* This runs in the lookup of the second thread */
    DuringLookup = NULL;
    memcpy(Saved, ThreadEnd, sizeof(Saved));
    HOST_CHECK(RunThread(0));
    memcpy(ThreadEnd, Saved, sizeof(Saved));
    CancelResult[0] = WsAsyncCancelRequest(Second);

    /* Only the thread of the cancelled request leaves its blocking call */
    ThreadId = 1000;
    ((BOOL (WINAPI *)(void))Hook)();
    CallsBefore = CancelledCalls;
    ThreadId = 1001;
    ((BOOL (WINAPI *)(void))Hook)();
}

static void
TestTwoThreads(void)
{
    Begin();
    SetResults(&Udp);
    Wanted = Ask(WsAsyncGetProtoByName, SharedBuffer, sizeof(SharedBuffer));
    DuringLookup = StartSecondThread;
    HOST_CHECK_MSG(RunThread(0), "the first thread does not end");
    HOST_CHECK(MessageCount == 1 && Messages[0].Task == Wanted);
    HOST_CHECK(CurrentWsProcess != NULL);
    HOST_CHECK(Held.References == 1);
    RunThread(1);
    HOST_CHECK(MessageCount == 2 && Messages[1].Task == Second);
    End("two threads, one after the other", 1);

    Begin();
    Ask(WsAsyncGetProtoByName, SharedBuffer, sizeof(SharedBuffer));
    WSACleanup();
    {
        WSADATA Data;

        HOST_CHECK(WSAStartup(MAKEWORD(2, 2), &Data) == 0);
    }

    Second = Ask(WsAsyncGetProtoByName, SharedBuffer, sizeof(SharedBuffer));
    DuringLookup = EndFirstThread;
    CancelResult[0] = -1;
    RunThread(1);
    HOST_CHECK_MSG(CancelResult[0] == NO_ERROR, "the end of the first thread hides the request of the second one");
    HOST_CHECK(MessageCount == 0);
    HOST_CHECK_MSG(CallsBefore == 0 && CancelledCalls == 1, "%d and %d blocking calls cancelled", (int)CallsBefore, (int)CancelledCalls);
    End("two threads at once", 1);
}

static void
TestBlocks(void)
{
    PWSASYNCBLOCK Block;

    Begin();
    AllocationsLeft = 0;
    HOST_CHECK(WsAsyncAllocateBlock(0) == NULL);
    AllocationsLeft = NO_LIMIT;
    HOST_CHECK(WsAsyncAllocateBlock((SIZE_T)(INT)-1) == NULL);
    HOST_CHECK(WsAsyncAllocateBlock((SIZE_T)(INT)-(INT)sizeof(WSASYNCBLOCK) + 1) == NULL);
    HOST_CHECK(WsAsyncAllocateBlock((SIZE_T)(INT)MINLONG) == NULL);

    WsAsyncTaskHandle = -1;
    Block = WsAsyncAllocateBlock(3);
    HOST_CHECK_MSG(Block && Block->TaskHandle, "a request without a handle");
    memset(Block + 1, 0, 3);
    HeapFree(WsSockHeap, 0, Block);
    WsAsyncTaskHandle = 0;

    /* Winsock was cleaned up after the caller had looked for the thread */
    HOST_CHECK(WsAsyncCheckAndInitThread());
    Block = WsAsyncAllocateBlock(0);
    WsAsyncTerminateThread();
    WsAsyncTerminateThread();
    Block->Operation = WsAsyncGetProtoByNumber;
    WsAsyncQueueRequest(Block);
    RunThread(0);
    HOST_CHECK(MessageCount == 0);
    End("a request that comes too late", -1);
}

static void
TestFailedStarts(void)
{
    static const struct { const char *What; LONG *Left; LONG Count; } Cases[] =
    {
        { "no memory", &AllocationsLeft, 0 }, { "no event", &EventsLeft, 0 }, { "no reference", &LibrariesLeft, 0 }, { "no thread", &ThreadsLeft, 0 }
    };
    int Index;

    for (Index = 0; Index < (int)ARRAYSIZE(Cases); Index++)
    {
        Begin();
        SetResults(&Udp);
        *Cases[Index].Left = Cases[Index].Count;
        HOST_CHECK_MSG(!Ask(WsAsyncGetProtoByName, SharedBuffer, sizeof(SharedBuffer)), "%s: accepted", Cases[Index].What);
        *Cases[Index].Left = NO_LIMIT;
        HOST_CHECK_MSG(Held.Blocks == 0 && Held.Events == 0 && Held.References == 0, "%s: %d blocks, %d events, %d references", Cases[Index].What,
                       (int)Held.Blocks, (int)Held.Events, (int)Held.References);
        HOST_CHECK(CurrentWsProcess && CurrentWsProcess->RefCount == 1);
        HOST_CHECK(Ask(WsAsyncGetProtoByName, SharedBuffer, sizeof(SharedBuffer)) != NULL);
        RunThread(ThreadCount - 1);
        HOST_CHECK(MessageCount == 1);
        End(Cases[Index].What, ThreadCount - 1);
    }

    /* Winsock itself cannot be started for the thread, because the program cleaned up meanwhile */
    Begin();
    HOST_CHECK(WSACleanup() == 0);
    StartsLeft = 0;
    HOST_CHECK(!WsAsyncCheckAndInitThread());
    StartsLeft = NO_LIMIT;
    HOST_CHECK(Held.Blocks == 0 && Held.Events == 0 && Held.References == 0 && Held.Processes == 0);
    {
        WSADATA Data;

        HOST_CHECK(WSAStartup(MAKEWORD(2, 2), &Data) == 0);
    }

    End("no start", -1);
}

#define ASKERS 3
#define ASKED  150
#define TURNS  40

static LONG Cancelled, Accepted;

static void *
AskMany(void *Parameter)
{
    static __thread UCHAR Buffer[64];
    HANDLE Task;
    int Index;

    ThreadId = 2 + (DWORD)(ULONG_PTR)Parameter;
    for (Index = 0; Index < ASKED; Index++)
    {
        Task = Ask(WsAsyncGetProtoByName, Buffer, 0);
        if (!Task)
            continue;

        __atomic_add_fetch(&Accepted, 1, __ATOMIC_SEQ_CST);
        if (Index % 3 == 0 && WsAsyncCancelRequest(Task) == NO_ERROR)
        {
            __atomic_add_fetch(&Cancelled, 1, __ATOMIC_SEQ_CST);
            __atomic_add_fetch(&Answered[(ULONG_PTR)Task], 100, __ATOMIC_SEQ_CST);
        }
    }

    return NULL;
}

static void
TestRealThreads(void)
{
    pthread_t Askers[ASKERS];
    LONG Index, Answers = 0, Doubled = 0, Turn;
    WSADATA Data;

    Begin();
    SetResults(&Udp);
    RealThreads = TRUE;
    WsAsyncTaskHandle = 0;
    memset(Answered, 0, sizeof(Answered));
    for (Turn = 0; Turn < TURNS; Turn++)
    {
        for (Index = 0; Index < ASKERS; Index++)
            pthread_create(&Askers[Index], NULL, AskMany, (void *)(ULONG_PTR)Index);

        /* The program stays a user itself while the others ask, so the thread ends only here */
        for (Index = 0; Index < ASKERS; Index++)
            pthread_join(Askers[Index], NULL);

        HOST_CHECK(WSACleanup() == 0);
        HOST_CHECK(WSAStartup(MAKEWORD(2, 2), &Data) == 0);
    }

    HOST_CHECK(WSACleanup() == 0);
    for (Index = 0; Index < 20000 && __atomic_load_n(&LiveThreads, __ATOMIC_SEQ_CST); Index++)
        nanosleep(&(struct timespec){ 0, 1000000 }, NULL);

    RealThreads = FALSE;
    HOST_CHECK_MSG(!LiveThreads, "%d threads stay", (int)LiveThreads);
    for (Index = 0; Index < MAX_REQUESTS; Index++)
    {
        Answers += Answered[Index] % 100;
        Doubled += Answered[Index] != 0 && Answered[Index] != 1 && Answered[Index] != 100;
    }

    HOST_CHECK_MSG(!Doubled, "%d requests are answered twice, or cancelled and answered", (int)Doubled);
    HOST_CHECK(Accepted == TURNS * ASKERS * ASKED && Answers + Cancelled <= Accepted);
    HOST_CHECK(Answers > 0 && !BadCalls);
    HOST_CHECK_MSG(!CurrentWsProcess && !Held.Blocks && !Held.Events && !Held.References && !Held.ThreadHandles && !BadLibraries,
                   "%d blocks, %d events, %d references stay, %d bad references", (int)Held.Blocks, (int)Held.Events, (int)Held.References,
                   (int)BadLibraries);
    WsAsyncGlobalTerminate();
    WsDestroyStartupSynchronization();
}

int
main(void)
{
    TestReplies();
    TestFixedParts();
    TestLongReply();
    TestFailedLookups();
    TestWake();
    TestCancel();
    TestCleanupWithRequests();
    TestTwoThreads();
    TestBlocks();
    TestFailedStarts();
    TestRealThreads();
    return HOST_CHECK_DONE();
}
