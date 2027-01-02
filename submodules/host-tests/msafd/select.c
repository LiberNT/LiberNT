/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     select() passes any number of sockets to the driver and returns the ready ones in their order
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

#include "dll/win32/msafd/misc/select.c"
#include <hostcheck.h>

#define SOCKETS 300
#define FIRST 0x1000

typedef struct _TEST_SET
{
    u_int Count;
    SOCKET Sockets[SOCKETS];
} TEST_SET;

HANDLE GlobalHeap = (HANDLE)1;
static SOCK_SHARED_INFO Shared[SOCKETS];
static SOCKET_INFORMATION Sockets[SOCKETS];
static ULONG State[SOCKETS];
static BOOL Closed[SOCKETS];
static NTSTATUS DriverStatus;
static BOOL NoMemory;
static ULONG Polled, OpenEvents, Allocations;
static LARGE_INTEGER PolledTimeout;
static TEST_SET Read, Write, Except;

int __cdecl ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                        const char *Function, int Line, const char *Format, ...)
{
    return 0;
}

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    if (NoMemory)
        return NULL;
    Allocations++;
    return (Flags & HEAP_ZERO_MEMORY) ? calloc(1, Size) : malloc(Size);
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory)
{
    Allocations--;
    free(Memory);
    return TRUE;
}

NTSTATUS NTAPI NtCreateEvent(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, EVENT_TYPE Type,
                             BOOLEAN Signalled)
{
    OpenEvents++;
    *Handle = (HANDLE)2;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    OpenEvents--;
    return STATUS_SUCCESS;
}

VOID MsafdWaitForAlert(HANDLE Object)
{
}

INT TranslateNtStatusError(NTSTATUS Status)
{
    return Status == STATUS_CONNECTION_REFUSED ? WSAECONNREFUSED : WSAEFAULT;
}

PSOCKET_INFORMATION GetSocketStructure(SOCKET Handle)
{
    ULONG Index = (ULONG)(Handle - FIRST);

    return Index < SOCKETS && !(Closed[Index] && Polled) ? &Sockets[Index] : NULL;
}

/* The driver keeps the requested events that are true, and returns no handles after a timeout */
NTSTATUS NTAPI NtDeviceIoControlFile(HANDLE File, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context,
                                     PIO_STATUS_BLOCK IoStatus, ULONG Code, PVOID Input, ULONG InputLength,
                                     PVOID Output, ULONG OutputLength)
{
    PAFD_POLL_INFO Poll = Input;
    ULONG Index, Signalled = 0;

    HOST_CHECK(Code == IOCTL_AFD_SELECT);
    HOST_CHECK(InputLength >= FIELD_OFFSET(AFD_POLL_INFO, Handles) + Poll->HandleCount * sizeof(AFD_HANDLE));
    Polled = Poll->HandleCount;
    PolledTimeout = Poll->Timeout;
    if (!NT_SUCCESS(DriverStatus))
        return DriverStatus;
    for (Index = 0; Index < Poll->HandleCount; Index++)
    {
        Poll->Handles[Index].Events &= State[Poll->Handles[Index].Handle - FIRST];
        if (Closed[Poll->Handles[Index].Handle - FIRST])
            Poll->Handles[Index].Events |= AFD_EVENT_CLOSE;
        Poll->Handles[Index].Status = STATUS_CONNECTION_REFUSED;
        Signalled += Poll->Handles[Index].Events != 0;
    }
    if (!Signalled)
        Poll->HandleCount = 0;
    IoStatus->Status = Signalled ? STATUS_SUCCESS : STATUS_TIMEOUT;
    return STATUS_PENDING;
}

static void
FillSet(TEST_SET *Set, ULONG First, ULONG Count)
{
    ULONG Index;

    Set->Count = Count;
    for (Index = 0; Index < Count; Index++)
        Set->Sockets[Index] = FIRST + First + Index;
}

static void
Reset(void)
{
    ULONG Index;

    memset(Closed, 0, sizeof(Closed));
    memset(Shared, 0, sizeof(Shared));
    for (Index = 0; Index < SOCKETS; Index++)
    {
        Sockets[Index].Handle = FIRST + Index;
        Sockets[Index].SharedData = &Shared[Index];
        State[Index] = 0;
    }
    DriverStatus = STATUS_SUCCESS;
    Read.Count = Write.Count = Except.Count = 0;
}

static void
CheckSet(const char *Name, const char *SetName, const TEST_SET *Set, ULONG First, ULONG Count)
{
    ULONG Index, Wrong = 0;

    HOST_CHECK_MSG(Set->Count == Count, "%s: %u sockets are in the %s set, expected %u", Name, Set->Count, SetName, Count);
    for (Index = 0; Index < Set->Count && Index < Count; Index++)
        Wrong += Set->Sockets[Index] != FIRST + First + Index;
    HOST_CHECK_MSG(Wrong == 0, "%s: %u sockets of the %s set are wrong", Name, Wrong, SetName);
}

static void
CheckSelect(const char *Name, const struct timeval *Timeout, ULONG Handles, INT Expected, INT ExpectedError)
{
    INT Error = 0xbad, Result;

    Polled = 0;
    Result = WSPSelect(0, Read.Count ? (fd_set *)&Read : NULL, Write.Count ? (fd_set *)&Write : NULL,
                       Except.Count ? (fd_set *)&Except : NULL, Timeout, &Error);
    HOST_CHECK_MSG(Result == Expected, "%s: returned %d, expected %d", Name, Result, Expected);
    HOST_CHECK_MSG(Error == ExpectedError, "%s: the error is %d, expected %d", Name, Error, ExpectedError);
    HOST_CHECK_MSG(Polled == Handles, "%s: the driver got %u handles, expected %u", Name, Polled, Handles);
    HOST_CHECK_MSG(OpenEvents == 0 && Allocations == 0, "%s: %u events and %u blocks are left", Name, OpenEvents,
                   Allocations);
    OpenEvents = Allocations = 0;
}

static void
CheckCounts(void)
{
    static const ULONG Counts[] = { 1, 64, 65, SOCKETS };
    char Name[40];
    ULONG Index, Socket;

    for (Index = 0; Index < ARRAYSIZE(Counts); Index++)
    {
        Reset();
        for (Socket = 0; Socket < SOCKETS; Socket++)
            State[Socket] = AFD_EVENT_SEND;
        snprintf(Name, sizeof(Name), "%u writable sockets", Counts[Index]);
        FillSet(&Write, 0, Counts[Index]);
        CheckSelect(Name, NULL, Counts[Index], Counts[Index], 0);
        CheckSet(Name, "write", &Write, 0, Counts[Index]);
        snprintf(Name, sizeof(Name), "%u silent sockets", Counts[Index]);
        FillSet(&Read, 0, Counts[Index]);
        Write.Count = 0;
        CheckSelect(Name, NULL, Counts[Index], 0, 0);
        CheckSet(Name, "read", &Read, 0, 0);
    }
}

static void
CheckSets(void)
{
    Reset();
    State[40] = State[79] = AFD_EVENT_SEND | AFD_EVENT_RECEIVE;
    FillSet(&Read, 0, 40);
    FillSet(&Write, 40, 40);
    CheckSelect("40 and 40", NULL, 80, 2, 0);
    CheckSet("40 and 40", "read", &Read, 0, 0);
    HOST_CHECK(Write.Count == 2 && Write.Sockets[0] == FIRST + 40 && Write.Sockets[1] == FIRST + 79);

    Reset();
    State[64] = AFD_EVENT_OOB_RECEIVE;
    FillSet(&Read, 0, 64);
    FillSet(&Except, 64, 1);
    CheckSelect("64 and an exception", NULL, 65, 1, 0);
    CheckSet("64 and an exception", "read", &Read, 0, 0);
    CheckSet("64 and an exception", "exception", &Except, 64, 1);

    Reset();
    State[5] = AFD_EVENT_ACCEPT | AFD_EVENT_SEND | AFD_EVENT_OOB_RECEIVE;
    FillSet(&Read, 0, 10);
    FillSet(&Write, 5, 1);
    FillSet(&Except, 0, 6);
    CheckSelect("one socket in each set", NULL, 11, 3, 0);
    CheckSet("one socket in each set", "read", &Read, 5, 1);
    CheckSet("one socket in each set", "write", &Write, 5, 1);
    CheckSet("one socket in each set", "exception", &Except, 5, 1);

    Reset();
    State[0] = AFD_EVENT_SEND;
    FillSet(&Write, 0, 2);
    Write.Sockets[1] = FIRST;
    CheckSelect("the same socket twice", NULL, 2, 1, 0);
}

static void
SetSockets(TEST_SET *Set, const char *Names)
{
    for (Set->Count = 0; *Names; Names++)
        Set->Sockets[Set->Count++] = FIRST + (*Names - 'a');
}

static void
CheckNames(const char *Name, const TEST_SET *Set, const char *Expected)
{
    char Names[SOCKETS + 1];
    ULONG Index;

    for (Index = 0; Index < Set->Count; Index++)
        Names[Index] = (char)('a' + (Set->Sockets[Index] - FIRST));
    Names[Index] = 0;
    HOST_CHECK_MSG(!strcmp(Names, Expected), "%s: the set holds \"%s\", expected \"%s\"", Name, Names, Expected);
}

/* a and b can be read and written, c and d only written, e is silent */
static void
SetStates(void)
{
    Reset();
    State[0] = State[1] = AFD_EVENT_RECEIVE | AFD_EVENT_SEND;
    State[2] = State[3] = AFD_EVENT_SEND;
}

/* One set may stand for several: it gets the sockets that are ready for any of them, each once */
static void
CheckSharedSets(void)
{
    static const struct { const char *Sockets, *Read, *Write; } Cases[] =
    {
        { "c", "", "c" }, { "a", "a", "a" }, { "e", "", "" }, { "ca", "a", "ca" }, { "ac", "a", "ac" }, { "eca", "a", "ca" },
        { "aec", "a", "ac" }, { "cabd", "ab", "cabd" }, { "cc", "", "c" }, { "aa", "a", "a" }, { "eaeca", "a", "ac" },
    };
    fd_set *Set = (fd_set *)&Read;
    ULONG Index;
    INT Error, Ready;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        const char *Name = Cases[Index].Sockets, *Written = Cases[Index].Write;

        SetStates();
        SetSockets(&Read, Name);
        Ready = WSPSelect(0, Set, NULL, Set, NULL, &Error);
        HOST_CHECK_MSG(Ready == (INT)strlen(Cases[Index].Read), "%s, reading and exceptions: returned %d", Name, Ready);
        CheckNames(Name, &Read, Cases[Index].Read);
        SetSockets(&Read, Name);
        Ready = WSPSelect(0, Set, Set, NULL, NULL, &Error);
        HOST_CHECK_MSG(Ready == (INT)strlen(Written), "%s, reading and writing: returned %d", Name, Ready);
        CheckNames(Name, &Read, Written);
        SetSockets(&Read, Name);
        Ready = WSPSelect(0, Set, Set, Set, NULL, &Error);
        HOST_CHECK_MSG(Ready == (INT)strlen(Written), "%s, all three: returned %d", Name, Ready);
        CheckNames(Name, &Read, Written);
    }
}

static void
CheckOrder(void)
{
    static const struct { const char *Read, *Write; INT Ready; const char *Readable, *Writable; } Cases[] =
    {
        { "ac", "ca", 3, "a", "ca" }, { "ca", "ac", 3, "a", "ac" }, { "ab", "ba", 4, "ab", "ba" }, { "ba", "ab", 4, "ba", "ab" },
        { "ba", "dabc", 6, "ba", "adbc" }, { "aa", "aa", 2, "a", "a" }, { "aba", "", 2, "ab", "" }, { "eba", "ceb", 4, "ba", "cb" },
    };
    INT Error, Ready;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        SetStates();
        SetSockets(&Read, Cases[Index].Read);
        SetSockets(&Write, Cases[Index].Write);
        Ready = WSPSelect(0, (fd_set *)&Read, (fd_set *)&Write, NULL, NULL, &Error);
        HOST_CHECK_MSG(Ready == Cases[Index].Ready, "%s and %s: returned %d", Cases[Index].Read, Cases[Index].Write, Ready);
        CheckNames(Cases[Index].Read, &Read, Cases[Index].Readable);
        CheckNames(Cases[Index].Write, &Write, Cases[Index].Writable);
    }
}

static void
CheckEvents(void)
{
    Reset();
    State[0] = AFD_EVENT_CONNECT;
    State[1] = AFD_EVENT_CONNECT | AFD_EVENT_SEND;
    Shared[0].NonBlocking = Shared[1].NonBlocking = 1;
    FillSet(&Write, 0, 2);
    CheckSelect("connected", NULL, 2, 1, 0);
    CheckSet("connected", "write", &Write, 1, 1);

    Reset();
    State[0] = State[1] = AFD_EVENT_OOB_RECEIVE;
    Shared[0].OobInline = 1;
    FillSet(&Except, 0, 2);
    CheckSelect("urgent data", NULL, 2, 1, 0);
    CheckSet("urgent data", "exception", &Except, 1, 1);

    Reset();
    State[0] = AFD_EVENT_CONNECT_FAIL;
    State[1] = AFD_EVENT_CONNECT_FAIL;
    Shared[1].NonBlockingConnect = 1;
    FillSet(&Except, 0, 2);
    CheckSelect("refused", NULL, 2, 2, 0);
    HOST_CHECK(Shared[0].SocketLastError == 0);
    HOST_CHECK(Shared[1].SocketLastError == WSAECONNREFUSED);

    Reset();
    State[0] = AFD_EVENT_DISCONNECT;
    State[1] = AFD_EVENT_ABORT;
    State[2] = AFD_EVENT_CLOSE;
    State[3] = AFD_EVENT_RECEIVE;
    State[4] = AFD_EVENT_DISCONNECT | AFD_EVENT_ABORT;
    State[5] = AFD_EVENT_DISCONNECT | AFD_EVENT_ABORT | AFD_EVENT_CLOSE;
    FillSet(&Read, 0, 6);
    CheckSelect("ended connections", NULL, 6, 6, 0);
    HOST_CHECK(Shared[0].SocketLastError == WSAECONNRESET);
    HOST_CHECK(Shared[1].SocketLastError == WSAECONNABORTED);
    HOST_CHECK(Shared[2].SocketLastError == WSAECONNRESET);
    HOST_CHECK(Shared[3].SocketLastError == 0);
    HOST_CHECK(Shared[4].SocketLastError == WSAECONNABORTED);
    HOST_CHECK(Shared[5].SocketLastError == WSAECONNRESET);

    Reset();
    State[1] = AFD_EVENT_CLOSE;
    Closed[1] = TRUE;
    FillSet(&Read, 0, 3);
    CheckSelect("closed during the wait", NULL, 3, 1, 0);
    CheckSet("closed during the wait", "read", &Read, 1, 1);
}

/* A socket that is closed during the wait goes to the read set, whoever named it */
static void
CheckClosed(void)
{
    static const struct { const char *Read, *Write, *Except; INT Ready; } Cases[] =
    {
        { "e", "", "", 1 }, { NULL, "e", "", SOCKET_ERROR }, { NULL, "", "e", SOCKET_ERROR }, { "f", "e", "", 1 }, { "f", "fe", "", 1 },
        { "f", "", "e", 1 }, { "e", "e", "e", 1 }, { "fe", "fe", "", 1 }, { NULL, "e", "e", SOCKET_ERROR }, { "", "e", "", 1 },
    };
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        INT Error = 0xbad, Ready;

        Reset();
        Closed[4] = TRUE;
        Polled = 0;
        SetSockets(&Read, Cases[Index].Read ? Cases[Index].Read : "");
        SetSockets(&Write, Cases[Index].Write);
        SetSockets(&Except, Cases[Index].Except);
        Ready = WSPSelect(0, Cases[Index].Read ? (fd_set *)&Read : NULL, (fd_set *)&Write, (fd_set *)&Except, NULL, &Error);
        HOST_CHECK_MSG(Ready == Cases[Index].Ready, "case %u: returned %d", Index, Ready);
        HOST_CHECK_MSG(Error == (Ready == SOCKET_ERROR ? WSAENOTSOCK : 0), "case %u: error %d", Index, Error);
        CheckNames("closed", &Read, Cases[Index].Read ? "e" : "");
        CheckNames("closed", &Write, "");
        CheckNames("closed", &Except, "");
    }

    /* The read set gets no more sockets than it named */
    Reset();
    Closed[4] = TRUE;
    State[5] = AFD_EVENT_RECEIVE;
    Polled = 0;
    SetSockets(&Read, "f");
    SetSockets(&Write, "e");
    Read.Sockets[1] = 0x77;
    HOST_CHECK(WSPSelect(0, (fd_set *)&Read, (fd_set *)&Write, NULL, NULL, NULL) == 1);
    CheckNames("full", &Read, "f");
    HOST_CHECK(Read.Sockets[1] == 0x77);
}

static void
CheckErrors(void)
{
    static const struct timeval Negative = { -1, 0 }, Short = { 2, 500000 };
    static const struct
    {
        NTSTATUS Status;
        INT Error;
    } Failures[] = {
        { STATUS_INVALID_HANDLE, WSAENOTSOCK }, { STATUS_OBJECT_TYPE_MISMATCH, WSAENOTSOCK }, { STATUS_CANCELLED, WSAEINTR },
        { STATUS_INSUFFICIENT_RESOURCES, WSAEFAULT }, { STATUS_INVALID_PARAMETER, WSAEINVAL },
    };
    char Name[40];
    ULONG Index;

    Reset();
    CheckSelect("no sockets", NULL, 0, SOCKET_ERROR, WSAEINVAL);
    FillSet(&Read, 0, 1);
    CheckSelect("a negative time", &Negative, 0, SOCKET_ERROR, WSAEINVAL);
    CheckSelect("a short time", &Short, 1, 0, 0);
    HOST_CHECK(PolledTimeout.QuadPart == -25000000);

    FillSet(&Read, 0, 100);
    Read.Sockets[70] = 1;
    CheckSelect("a bad socket", NULL, 0, SOCKET_ERROR, WSAENOTSOCK);
    HOST_CHECK(Read.Count == 100);

    FillSet(&Read, 0, 1);
    Read.Count = 0x10000000;
    CheckSelect("a huge count", NULL, 0, SOCKET_ERROR, WSAENOBUFS);
    HOST_CHECK(Read.Count == 0x10000000);

    FillSet(&Read, 0, 3);
    NoMemory = TRUE;
    CheckSelect("no memory", NULL, 0, SOCKET_ERROR, WSAENOBUFS);
    CheckSet("no memory", "read", &Read, 0, 3);
    NoMemory = FALSE;
    for (Index = 0; Index < ARRAYSIZE(Failures); Index++)
    {
        snprintf(Name, sizeof(Name), "a wait that failed with 0x%x", Failures[Index].Status);
        DriverStatus = Failures[Index].Status;
        CheckSelect(Name, NULL, 3, SOCKET_ERROR, Failures[Index].Error);
        CheckSet(Name, "read", &Read, 0, 3);
    }
}

/* A bad pointer is an error of the call, and nothing stays allocated */
static VOID CheckPointers(VOID)
{
    const struct timeval *BadTime = (const struct timeval *)8;
    fd_set *BadSet = (fd_set *)8;
    INT Error;

    Read.Count = 1;
    Read.Sockets[0] = 0;
    Error = 0;
    HOST_CHECK(WSPSelect(0, BadSet, NULL, NULL, NULL, &Error) == SOCKET_ERROR && Error == WSAEFAULT);
    Error = 0;
    HOST_CHECK(WSPSelect(0, (fd_set *)&Read, BadSet, NULL, NULL, &Error) == SOCKET_ERROR && Error == WSAEFAULT);
    Error = 0;
    HOST_CHECK(WSPSelect(0, (fd_set *)&Read, NULL, NULL, BadTime, &Error) == SOCKET_ERROR && Error == WSAEFAULT);
    HOST_CHECK(Allocations == 0 && OpenEvents == 0);
}

int main(void)
{
    CheckCounts();
    CheckSets();
    CheckSharedSets();
    CheckOrder();
    CheckEvents();
    CheckClosed();
    CheckErrors();
    CheckPointers();
    return HOST_CHECK_DONE();
}
