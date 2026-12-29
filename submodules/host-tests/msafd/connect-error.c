/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SO_ERROR of a nonblocking connect that is refused and started again, with every order of the calls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define fd_set HostFdSet
#define select HostSelect
#define timeval HostTimeval
#define u_long HostULong
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#undef FD_CLR
#undef FD_ISSET
#undef FD_SET
#undef FD_SETSIZE
#undef FD_ZERO
#undef fd_set
#undef htonl
#undef htons
#undef ntohl
#undef ntohs
#undef select
#undef timeval
#undef u_long

#include "dll/win32/msafd/misc/dllmain.c"
#include "dll/win32/msafd/misc/error.c"

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("line %d: check failed: %s\n", __LINE__, #e); } } while (0)
#define SOCKET_HANDLE 0x400
#define EVENT_HANDLE ((HANDLE)0x500)

typedef enum { Idle, Connecting, Refused, Unreachable, Connected } STATE;

static unsigned Checks, Failures;
static STATE Driver;
static BOOLEAN Held;
static VOID (*DuringQuery)(VOID);
static LPTHREAD_START_ROUTINE Worker;
static PMSAFD_CONNECT_CONTEXT Work;
static ULONG Connects;
static SOCK_SHARED_INFO Shared;
static SOCKET_INFORMATION Sock;

VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Lock) { CHECK(!Held); Held = TRUE; }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Lock) { CHECK(Held); Held = FALSE; }

int __cdecl ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                        const char *Function, int Line, const char *Format, ...)
{
    return 0;
}

HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return calloc(1, Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory) { free(Memory); return TRUE; }
VOID WINAPI GetSystemTimeAsFileTime(LPFILETIME Time) { memset(Time, 0, sizeof(*Time)); }
BOOL WINAPI SystemTimeToFileTime(const SYSTEMTIME *System, LPFILETIME Time) { memset(Time, 0, sizeof(*Time)); return TRUE; }
NTSTATUS NTAPI NtClose(HANDLE Handle) { return STATUS_SUCCESS; }

NTSTATUS NTAPI NtCreateEvent(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, EVENT_TYPE Type, BOOLEAN State)
{
    *Handle = EVENT_HANDLE;
    return STATUS_SUCCESS;
}

BOOL WINAPI QueueUserWorkItem(LPTHREAD_START_ROUTINE Function, PVOID Context, ULONG Flags)
{
    CHECK(!Worker);
    Worker = Function;
    Work = Context;
    return TRUE;
}

DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Milliseconds)
{
    CHECK(Handle == EVENT_HANDLE && Work && Work->IoStatusBlock.Status != STATUS_PENDING);
    return WAIT_OBJECT_0;
}

/* The state of the driver: a connect clears the failure of the one before it. DuringQuery runs between the answer of the
 * driver and its caller. */
NTSTATUS NTAPI NtDeviceIoControlFile(HANDLE File, HANDLE Event, PIO_APC_ROUTINE Routine, PVOID Context, PIO_STATUS_BLOCK Iosb,
                                     ULONG Code, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    PAFD_POLL_INFO Poll = Output;
    VOID (*During)(VOID) = DuringQuery;

    Iosb->Status = STATUS_SUCCESS;
    if (Code != IOCTL_AFD_CONNECT && Code != IOCTL_AFD_SELECT)
        return STATUS_SUCCESS;
    CHECK(!Held);
    if (Code == IOCTL_AFD_CONNECT)
    {
        Connects++;
        if (Driver == Connecting || Driver == Connected)
        {
            Iosb->Status = STATUS_CONNECTION_ACTIVE;
            return STATUS_CONNECTION_ACTIVE;
        }
        Driver = Connecting;
        Iosb->Status = STATUS_PENDING;
        return STATUS_PENDING;
    }
    CHECK(Poll->HandleCount == 1 && (Poll->Handles[0].Events & AFD_EVENT_CONNECT_FAIL));
    if (Driver == Connected && (Poll->Handles[0].Events & AFD_EVENT_CONNECT))
    {
        Poll->Handles[0].Events = AFD_EVENT_CONNECT;
        Poll->Handles[0].Status = STATUS_SUCCESS;
    }
    else if (Driver == Refused || Driver == Unreachable)
    {
        Poll->Handles[0].Events = AFD_EVENT_CONNECT_FAIL;
        Poll->Handles[0].Status = Driver == Refused ? STATUS_CONNECTION_REFUSED : STATUS_NETWORK_UNREACHABLE;
    }
    else
    {
        Poll->Handles[0].Events = 0;
        Poll->HandleCount = 0;
        Iosb->Status = STATUS_TIMEOUT;
    }
    DuringQuery = NULL;
    if (During)
        During();
    return Iosb->Status;
}

static VOID Reset(VOID)
{
    CHECK(!Held && !Worker && !DuringQuery);
    Driver = Idle;
    Connects = 0;
    memset(&Shared, 0, sizeof(Shared));
    memset(&Sock, 0, sizeof(Sock));
    Shared.State = SocketBound;
    Shared.SocketType = SOCK_STREAM;
    Shared.NonBlocking = TRUE;
    Shared.RefCount = 1;
    Sock.Handle = SOCKET_HANDLE;
    Sock.SharedData = &Shared;
    Sock.SharedDataHandle = INVALID_HANDLE_VALUE;
    Sock.RefCount = 1;
    SocketListHead = &Sock;
}

static VOID Start(VOID)
{
    struct sockaddr_in Address = { AF_INET };
    INT Error = NO_ERROR;

    CHECK(WSPConnect(SOCKET_HANDLE, (struct sockaddr *)&Address, sizeof(Address), NULL, NULL, NULL, NULL, &Error) ==
          SOCKET_ERROR);
    CHECK(Error == WSAEWOULDBLOCK);
}

/* the driver has the answer before the worker of the provider runs */
static VOID Answer(STATE State)
{
    CHECK(Driver == Connecting);
    Driver = State;
    Work->IoStatusBlock.Status = State == Connected ? STATUS_SUCCESS
                               : State == Refused ? STATUS_CONNECTION_REFUSED : STATUS_NETWORK_UNREACHABLE;
}

static VOID Finish(VOID)
{
    LPTHREAD_START_ROUTINE Routine = Worker;

    CHECK(Routine != NULL);
    Worker = NULL;
    if (Routine)
        Routine(Work);
}

static INT SocketErrorOption(VOID)
{
    INT Value = -1, Length = sizeof(Value), Error = NO_ERROR;

    CHECK(WSPGetSockOpt(SOCKET_HANDLE, SOL_SOCKET, SO_ERROR, (CHAR *)&Value, &Length, &Error) == NO_ERROR);
    CHECK(Length == sizeof(Value) && Error == NO_ERROR);
    return Value;
}

static VOID RefuseFirst(VOID)
{
    Reset();
    CHECK(SocketErrorOption() == NO_ERROR);
    Start();
    CHECK(SocketErrorOption() == NO_ERROR);
    Answer(Refused);
    CHECK(SocketErrorOption() == WSAECONNREFUSED);
    Finish();
    CHECK(SocketErrorOption() == WSAECONNREFUSED);
    CHECK(SocketErrorOption() == WSAECONNREFUSED);
}

static VOID TestRetry(VOID)
{
    static const struct { STATE State; INT Error; } Answers[] =
        { { Connected, NO_ERROR }, { Refused, WSAECONNREFUSED }, { Unreachable, WSAENETUNREACH } };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Answers); i++)
    {
        RefuseFirst();
        Start();
        CHECK(SocketErrorOption() == WSAECONNREFUSED);
        CHECK(SocketErrorOption() == WSAECONNREFUSED);
        Answer(Answers[i].State);
        CHECK(SocketErrorOption() == Answers[i].Error);
        Finish();
        CHECK(SocketErrorOption() == Answers[i].Error);
        CHECK(Connects == 2);
        CHECK((Shared.State == SocketConnected) == (Answers[i].State == Connected));
    }
}

/* nobody asks for the first error before the second connect */
static VOID TestRetryUnread(VOID)
{
    Reset();
    Start();
    Answer(Refused);
    Finish();
    Start();
    CHECK(SocketErrorOption() == WSAECONNREFUSED);
    Answer(Connected);
    CHECK(SocketErrorOption() == NO_ERROR);
    Finish();
    CHECK(SocketErrorOption() == NO_ERROR);
}

static VOID RetryStarts(VOID) { Start(); }

static VOID RetrySucceeds(VOID)
{
    Start();
    Answer(Connected);
    Finish();
}

/* a second thread connects again between the answer of the driver to SO_ERROR and its return: the call may still report the
 * refusal it was told, but nothing of it may outlast the new connect */
static VOID TestRetryDuringQuery(VOID)
{
    RefuseFirst();
    DuringQuery = RetryStarts;
    CHECK(SocketErrorOption() == WSAECONNREFUSED);
    CHECK(Connects == 2);
    CHECK(SocketErrorOption() == WSAECONNREFUSED);
    Answer(Connected);
    CHECK(SocketErrorOption() == NO_ERROR);
    Finish();
    CHECK(SocketErrorOption() == NO_ERROR);

    RefuseFirst();
    DuringQuery = RetrySucceeds;
    CHECK(SocketErrorOption() == WSAECONNREFUSED);
    CHECK(Shared.State == SocketConnected);
    CHECK(SocketErrorOption() == NO_ERROR);

    /* the first question comes after the refusal */
    Reset();
    Start();
    Answer(Refused);
    Finish();
    DuringQuery = RetrySucceeds;
    CHECK(SocketErrorOption() == WSAECONNREFUSED);
    CHECK(Shared.State == SocketConnected);
    CHECK(SocketErrorOption() == NO_ERROR);
}

/* two threads connect again: the first one has the old refusal in its hands while the second one succeeds */
static VOID TestTwoRetries(VOID)
{
    struct sockaddr_in Address = { AF_INET };
    INT Error = NO_ERROR;

    RefuseFirst();
    DuringQuery = RetrySucceeds;
    CHECK(WSPConnect(SOCKET_HANDLE, (struct sockaddr *)&Address, sizeof(Address), NULL, NULL, NULL, NULL, &Error) ==
          SOCKET_ERROR);
    if (DuringQuery)
        RetrySucceeds();
    DuringQuery = NULL;
    CHECK(Shared.State == SocketConnected);
    CHECK(SocketErrorOption() == NO_ERROR);
}

/* the error of another call goes with a connect that succeeds */
static VOID TestOtherError(VOID)
{
    Reset();
    Shared.SocketLastError = WSAECONNRESET;
    CHECK(SocketErrorOption() == WSAECONNRESET);
    Start();
    Answer(Connected);
    CHECK(SocketErrorOption() == NO_ERROR);
    Finish();
    CHECK(SocketErrorOption() == NO_ERROR);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    TestRetry();
    TestRetryUnread();
    TestRetryDuringQuery();
    TestTwoRetries();
    TestOtherError();
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
