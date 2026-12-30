/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Binding a local socket of the Linux subsystem from two threads at once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/linux/lxcore/socket.c"
#include <hostrt.h>
#include <pthread.h>

typedef struct _BIND
{
    LX_CALL Call;
    LONG64 Result;
    BOOLEAN Done;
    pthread_t Thread;
} BIND;

static pthread_mutex_t State = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Changed = PTHREAD_COND_INITIALIZER;
static pthread_mutex_t Mutexes;
static ULONG Blocked, NodesCreated;
static LONG NodeResult;
static BIND *Second;
static LX_INSTANCE Instance;
static LX_NS NetNs;
static LX_MOUNT Mount;
static LX_PROCESS Process;
static PLX_UNIX_SOCKET Sockets[2];

VOID
KeInitializeEvent(PRKEVENT Event, EVENT_TYPE Type, BOOLEAN Signaled)
{
    HOST_CHECK(Type == SynchronizationEvent);
    Event->Header.SignalState = Signaled;
}

NTSTATUS
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PKEVENT Event = Object;

    pthread_mutex_lock(&State);
    Blocked++;
    pthread_cond_broadcast(&Changed);
    while (Event->Header.SignalState == 0)
        pthread_cond_wait(&Changed, &State);
    Blocked--;
    Event->Header.SignalState = 0;
    pthread_mutex_unlock(&State);
    return STATUS_SUCCESS;
}

LONG
KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    pthread_mutex_lock(&State);
    Event->Header.SignalState = 1;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&State);
    return 0;
}

VOID
ExAcquireFastMutex(PFAST_MUTEX Mutex)
{
    pthread_mutex_lock(&Mutexes);
}

VOID
ExReleaseFastMutex(PFAST_MUTEX Mutex)
{
    pthread_mutex_unlock(&Mutexes);
}

NTSTATUS WINAPI
BCryptGenRandom(BCRYPT_ALG_HANDLE Algorithm, PUCHAR Buffer, ULONG Length, ULONG Flags)
{
    memset(Buffer, 0x5A, Length);
    return STATUS_SUCCESS;
}

BOOLEAN
LxInetIsFile(PLX_FILE File)
{
    return FALSE;
}

BOOLEAN
LxNetlinkIsFile(PLX_FILE File)
{
    return FALSE;
}

VOID
LxInstanceReference(PLX_INSTANCE Target)
{
    InterlockedIncrement(&Target->RefCount);
}

VOID
LxInstanceDereference(PLX_INSTANCE Target)
{
    InterlockedDecrement(&Target->RefCount);
}

PSTR
LxStrPrintf(PCSTR Format, ...)
{
    return LxStrDup("socket");
}

LONG
LxLookup(PLX_PROCESS Target, LONG DirFd, PCSTR Path, ULONG Flags, PLX_NODE Node)
{
    memset(Node, 0, sizeof(*Node));
    Node->Mount = &Mount;
    return 0;
}

VOID
LxNodeFree(PLX_NODE Node)
{
    memset(Node, 0, sizeof(*Node));
}

BOOLEAN
LxMountIsSynthetic(PLX_MOUNT Target)
{
    return FALSE;
}

PLX_CLIENT
LxCurrentClient(VOID)
{
    return NULL;
}

/* The file of the last node made is asked for by its number */
NTSTATUS
LxNtCreate(PLX_CLIENT Client, HANDLE Root, PCUNICODE_STRING Name, ACCESS_MASK Access, ULONG Disposition, ULONG Options,
           ULONG Attributes, ULONG Share, PHANDLE Handle)
{
    HOST_CHECK(Disposition == FILE_OPEN);
    *Handle = ULongToHandle(NodesCreated * 4);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwQueryInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Length, FILE_INFORMATION_CLASS Class)
{
    HOST_CHECK(Class == FileInternalInformation && Length == sizeof(FILE_INTERNAL_INFORMATION));
    ((PFILE_INTERNAL_INFORMATION)Buffer)->IndexNumber.QuadPart = HandleToUlong(Handle) / 4;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwClose(HANDLE Handle)
{
    HOST_CHECK(Handle != NULL);
    return STATUS_SUCCESS;
}

static void *BindThread(void *Context);

LONG
LxVfsMknod(PLX_PROCESS Target, PLX_NODE Node, ULONG Mode, ULONG64 Device)
{
    BIND *Bind = Second;
    LONG Result = NodeResult;

    NodeResult = 0;
    Second = NULL;
    if (Bind != NULL)
    {
        HOST_CHECK(pthread_create(&Bind->Thread, NULL, BindThread, Bind) == 0);
        pthread_mutex_lock(&State);
        while (!Bind->Done && Blocked == 0)
            pthread_cond_wait(&Changed, &State);
        pthread_mutex_unlock(&State);
    }
    if (Result == 0)
        NodesCreated++;
    return Result;
}

static void
Prepare(BIND *Bind, ULONG Fd, PCSTR Name, ULONG NameLength)
{
    static UCHAR Raw[8][110];
    static ULONG Next;
    PUCHAR Address = Raw[Next++ % 8];

    memset(Bind, 0, sizeof(*Bind));
    memset(Address, 0, 110);
    *(PUSHORT)Address = LX_AF_UNIX;
    memcpy(Address + sizeof(USHORT), Name, NameLength);
    Bind->Call.Process = &Process;
    Bind->Call.Args[0] = Fd;
    Bind->Call.Args[1] = (ULONG_PTR)Address;
    Bind->Call.Args[2] = sizeof(USHORT) + NameLength;
}

static void *
BindThread(void *Context)
{
    BIND *Bind = Context;
    LONG64 Result = LxSysBind(&Bind->Call);

    pthread_mutex_lock(&State);
    Bind->Result = Result;
    Bind->Done = TRUE;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&State);
    return NULL;
}

static ULONG
TimesListed(PLX_UNIX_SOCKET Socket)
{
    PLIST_ENTRY Entry;
    ULONG Count = 0, Steps = 0;

    for (Entry = LxUnixBound.Flink; Entry != &LxUnixBound; Entry = Entry->Flink)
    {
        if (++Steps > 8)
            return Steps;
        Count += CONTAINING_RECORD(Entry, LX_UNIX_SOCKET, BindLink) == Socket;
    }
    return LxUnixBound.Blink->Flink == &LxUnixBound ? Count : 0;
}

static void
Reset(void)
{
    LX_CALL Call = { .Process = &Process, .Args = { LX_AF_UNIX, LX_SOCK_STREAM } };
    ULONG Index;

    InitializeListHead(&LxUnixBound);
    InitializeListHead(&LxUnixAll);
    memset(Process.Fds, 0, sizeof(Process.Fds));
    NodesCreated = 0;
    for (Index = 0; Index < RTL_NUMBER_OF(Sockets); Index++)
    {
        HOST_CHECK(LxSysSocket(&Call) == Index);
        Sockets[Index] = Process.Fds[Index]->Object;
        HOST_CHECK(Process.Fds[Index]->RefCount == 1 && Sockets[Index]->RefCount == 1 && !Sockets[Index]->Bound);
    }
}

static void
BothAtOnce(LONG FirstResult, LONG64 ExpectedFirst, LONG64 ExpectedSecond, PCSTR ExpectedName)
{
    BIND First, Other;

    Reset();
    Prepare(&First, 0, "/run/a", 6);
    Prepare(&Other, 0, "/run/b", 6);
    NodeResult = FirstResult;
    Second = &Other;
    BindThread(&First);
    pthread_join(Other.Thread, NULL);
    HOST_CHECK_MSG(First.Result == ExpectedFirst, "first bind %lld, expected %lld", (long long)First.Result,
                   (long long)ExpectedFirst);
    HOST_CHECK_MSG(Other.Result == ExpectedSecond, "second bind %lld, expected %lld", (long long)Other.Result,
                   (long long)ExpectedSecond);
    HOST_CHECK_MSG(NodesCreated == 1, "%u files made for one socket", (unsigned)NodesCreated);
    HOST_CHECK_MSG(TimesListed(Sockets[0]) == 1, "the socket is listed %u times", (unsigned)TimesListed(Sockets[0]));
    HOST_CHECK_MSG(Sockets[0]->RefCount == 2, "%d references", (int)Sockets[0]->RefCount);
    HOST_CHECK(Sockets[0]->Bound && Process.Fds[0]->RefCount == 1);
    HOST_CHECK_MSG(!memcmp(Sockets[0]->Address + sizeof(USHORT), ExpectedName, 7), "bound to '%.10s'",
                   (char *)Sockets[0]->Address + sizeof(USHORT));
}

static LONG64
Bind(ULONG Fd, PCSTR Name, ULONG NameLength)
{
    BIND One;

    Prepare(&One, Fd, Name, NameLength);
    BindThread(&One);
    return One.Result;
}

int
main(void)
{
    pthread_mutexattr_t Recursive;

    pthread_mutexattr_init(&Recursive);
    pthread_mutexattr_settype(&Recursive, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&Mutexes, &Recursive);
    Process.Instance = &Instance;
    Process.Ns[LxNsNet] = &NetNs;
    Process.Limits[LX_RLIMIT_NOFILE].Cur = 16;
    Mount.Kind = LxFsNt;

    BothAtOnce(0, 0, -LX_EINVAL, "/run/a");
    BothAtOnce(-LX_EACCES, -LX_EACCES, 0, "/run/b");

    Reset();
    HOST_CHECK(Bind(0, "\0name", 5) == 0);
    HOST_CHECK(Bind(0, "\0name", 5) == -LX_EINVAL);
    HOST_CHECK(Bind(0, "/run/a", 6) == -LX_EINVAL);
    HOST_CHECK(NodesCreated == 0);
    HOST_CHECK(Bind(1, "\0name", 5) == -LX_EADDRINUSE);
    HOST_CHECK(!Sockets[1]->Bound && Sockets[1]->RefCount == 1);
    HOST_CHECK(Bind(1, "\0other", 6) == 0);
    HOST_CHECK(TimesListed(Sockets[0]) == 1);
    HOST_CHECK(TimesListed(Sockets[1]) == 1);
    return HOST_CHECK_DONE();
}
