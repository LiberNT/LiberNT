/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A process, a handle table, a provider and a socket driver around the Windows Sockets library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define fd_set HostFdSet
#define select HostSelect
#define timeval HostTimeval
#define u_long HostULong
#define gethostname HostGetHostName
#define socklen_t HostSockLength
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>
#undef FD_CLR
#undef FD_ISSET
#undef FD_SET
#undef FD_SETSIZE
#undef FD_ZERO
#undef fd_set
#undef gethostname
#undef htonl
#undef htons
#undef ntohl
#undef ntohs
#undef select
#undef socklen_t
#undef timeval
#undef u_long

#include <ws2_32.h>
#include <tdi.h>
#include <afd/shared.h>
#include "submodules/host-tests/ws2_32/units.h"
#include <hostcheck.h>

#define BAD ((PVOID)(ULONG_PTR)0x10)
#define FIRST ((SOCKET)0x100)
#define SECOND ((SOCKET)0x104)
#define NEW_SOCKET ((SOCKET)0x200)
#define MAX_SOCKETS 8

typedef enum
{
    NoCall, AcceptCall, AsyncSelectCall, BindCall, CloseCall, ConnectCall, EventSelectCall, GetNameCall, GetPeerCall, GetOptionCall,
    JoinCall, ListenCall, ResultCall, SelectCall, SetOptionCall, ShutdownCall, SocketCall, CALLS
} CALL_KIND;

static struct
{
    PWSSOCKET Table[MAX_SOCKETS];
    BOOL TableFull;
    LONG Blocks;
    BOOL NoMemory;
    DWORD LastError;
    ULONG Calls[CALLS];
    LONG References;
    DWORD OpenType;
    SOCKET Handle;
    const void *Pointers[4];
    LONG Numbers[4];
    WSAPROTOCOL_INFOW *Info;
    INT Result, Error, NextResult, NextError;
    SOCKET NewHandle;
    BOOL Raise, Dials;
    ULONG Dialled;
    INT InProgress;
    INT TripletError, IdError;
    DWORD StartIds[4];
    ULONG Lookups;
    LONG Triplet[3];
    BOOL NoEvent;
    NTSTATUS PollStatus;
    BOOL PollPends;
    ULONG PollEvents[MAX_SOCKETS], Alerts, Events;
    ULONG PollCount;
    LONGLONG PollTimeout;
    AFD_HANDLE Polled[MAX_SOCKETS];
    HANDLE PollHandle;
    PIO_STATUS_BLOCK PollIosb;
} Lib;

static WSPROCESS Process;
static WSTHREAD Thread;
static TCATALOG Catalog;
static TPROVIDER Provider;
static TCATALOG_ENTRY Entries[2];

PWSPROCESS CurrentWsProcess;
HANDLE WsSockHeap = (HANDLE)0x4EA0;
DWORD GlobalTlsIndex;

ULONG __cdecl DbgPrint(PCSTR Format, ...) { return 0; }
VOID WINAPI SetLastError(DWORD Error) { Lib.LastError = Error; }
DWORD WINAPI GetLastError(VOID) { return Lib.LastError; }
PVOID WINAPI TlsGetValue(DWORD Index) { return &Thread; }
BOOL WINAPI GetHandleInformation(HANDLE Handle, LPDWORD Flags) { return FALSE; }
PVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    HOST_CHECK(Heap == WsSockHeap);
    if (Lib.NoMemory || Size > 0x1000000)
        return NULL;
    Lib.Blocks++;
    return calloc(1, Size);
}
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block)
{
    Lib.Blocks -= Block != NULL;
    free(Block);
    return TRUE;
}

static PWSSOCKET *SlotOf(HANDLE Handle)
{
    ULONG i;

    for (i = 0; i < MAX_SOCKETS; i++)
    {
        if (Lib.Table[i] && Lib.Table[i]->Handle == Handle)
            return &Lib.Table[i];
    }
    return NULL;
}
PWAH_HANDLE WINAPI WahReferenceContextByHandle(PWAH_HANDLE_TABLE Table, HANDLE Handle)
{
    PWSSOCKET *Slot = SlotOf(Handle);

    if (!Slot)
        return NULL;
    (*Slot)->RefCount++;
    return (PWAH_HANDLE)*Slot;
}
PWAH_HANDLE WINAPI WahInsertHandleContext(PWAH_HANDLE_TABLE Table, PWAH_HANDLE Socket)
{
    ULONG i;

    for (i = 0; i < MAX_SOCKETS && !Lib.TableFull; i++)
    {
        if (!Lib.Table[i])
        {
            Lib.Table[i] = (PWSSOCKET)Socket;
            return Socket;
        }
    }
    return NULL;
}
DWORD WINAPI WahRemoveHandleContext(PWAH_HANDLE_TABLE Table, PWAH_HANDLE Socket)
{
    PWSSOCKET *Slot = SlotOf(((PWSSOCKET)Socket)->Handle);

    if (!Slot)
        return WSAENOTSOCK;
    *Slot = NULL;
    return NO_ERROR;
}

INT WSAAPI WsSlowProlog(VOID) { return WSANOTINITIALISED; }
INT WSAAPI WsApiProlog(PWSPROCESS *ProcessPointer, PWSTHREAD *ThreadPointer)
{
    *ProcessPointer = CurrentWsProcess;
    *ThreadPointer = &Thread;
    return CurrentWsProcess ? NO_ERROR : WSANOTINITIALISED;
}
BOOL WSAAPI WSAttemptAutodialAddr(const SOCKADDR *Name, INT Length)
{
    Lib.Dialled++;
    return Lib.Dials;
}
INT WSAAPI MapUnicodeProtocolInfoToAnsi(LPWSAPROTOCOL_INFOW Wide, LPWSAPROTOCOL_INFOA Narrow)
{
    memcpy(Narrow, Wide, FIELD_OFFSET(WSAPROTOCOL_INFOA, szProtocol));
    Narrow->szProtocol[0] = (CHAR)Wide->szProtocol[0];
    Narrow->szProtocol[1] = 0;
    return NO_ERROR;
}
INT WINAPI MultiByteToWideChar(UINT Page, DWORD Flags, LPCSTR Text, INT Length, LPWSTR Wide, INT Room)
{
    INT i;

    HOST_CHECK(Room == WSAPROTOCOL_LEN + 1);
    for (i = 0; i < Room; i++)
    {
        if (!(Wide[i] = (UCHAR)Text[i]))
            return i + 1;
    }
    return 0;
}
PTCATALOG WSAAPI WsProcGetTCatalog(PWSPROCESS Owner) { return Owner->ProtocolCatalog; }
VOID WSAAPI WsTcEntryDereference(PTCATALOG_ENTRY Entry) { Entry->RefCount--; }
DWORD WSAAPI WsTcFindIfsProviderForSocket(PTCATALOG Owner, SOCKET Socket) { return WSAENOTSOCK; }
DWORD WSAAPI WsTcGetEntryFromTriplet(PTCATALOG Owner, INT Family, INT Type, INT Protocol, DWORD StartId, PTCATALOG_ENTRY *Entry)
{
    Lib.StartIds[Lib.Lookups++ % ARRAYSIZE(Lib.StartIds)] = StartId;
    Lib.Triplet[0] = Family;
    Lib.Triplet[1] = Type;
    Lib.Triplet[2] = Protocol;
    *Entry = NULL;
    if (Lib.TripletError || StartId == Entries[1].ProtocolInfo.dwCatalogEntryId)
        return Lib.TripletError ? Lib.TripletError : WSAEAFNOSUPPORT;
    *Entry = StartId ? &Entries[1] : &Entries[0];
    (*Entry)->RefCount++;
    return NO_ERROR;
}
DWORD WSAAPI WsTcGetEntryFromCatalogEntryId(PTCATALOG Owner, DWORD Id, PTCATALOG_ENTRY *Entry)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Entries); i++)
    {
        if (Entries[i].ProtocolInfo.dwCatalogEntryId == Id)
        {
            *Entry = &Entries[i];
            Entries[i].RefCount++;
            return NO_ERROR;
        }
    }
    return WSAEINVAL;
}

/* The provider: notes the call and answers as the test wants */
static VOID Note(CALL_KIND Kind, SOCKET Handle, const void *A, const void *B, const void *C, const void *D)
{
    PWSSOCKET *Slot = SlotOf((HANDLE)Handle);

    Lib.Calls[Kind]++;
    Lib.Handle = Handle;
    Lib.Pointers[0] = A;
    Lib.Pointers[1] = B;
    Lib.Pointers[2] = C;
    Lib.Pointers[3] = D;
    Lib.References = Slot ? (*Slot)->RefCount : 0;
    Lib.OpenType = Thread.OpenType;
}
static INT Answer(LPINT ErrorPointer)
{
    INT Result = Lib.Result;

    if (Lib.Raise)
        *(volatile char *)BAD = 0;
    if (Result)
        *ErrorPointer = Lib.Error;
    Lib.Result = Lib.NextResult;
    Lib.Error = Lib.NextError;
    return Result;
}
static SOCKET AnswerSocket(LPINT ErrorPointer)
{
    if (Lib.InProgress && Lib.InProgress--)
    {
        *ErrorPointer = WSAEINPROGRESS;
        return INVALID_SOCKET;
    }
    return Answer(ErrorPointer) ? INVALID_SOCKET : Lib.NewHandle;
}

static SOCKET WSPAPI FakeAccept(SOCKET s, struct sockaddr *Name, LPINT Length, LPCONDITIONPROC Condition, DWORD_PTR Data, LPINT ErrorPointer)
{
    Note(AcceptCall, s, Name, Length, (PVOID)Condition, (PVOID)Data);
    return AnswerSocket(ErrorPointer);
}
static SOCKET WSPAPI FakeJoin(SOCKET s, const struct sockaddr *Name, INT Length, LPWSABUF Caller, LPWSABUF Callee, LPQOS Send,
                              LPQOS Group, DWORD Flags, LPINT ErrorPointer)
{
    Note(JoinCall, s, Name, Caller, Callee, Send);
    Lib.Numbers[0] = Length;
    Lib.Numbers[1] = Flags;
    return AnswerSocket(ErrorPointer);
}
static SOCKET WSPAPI FakeSocket(INT Family, INT Type, INT Protocol, LPWSAPROTOCOL_INFOW Info, GROUP Group, DWORD Flags,
                                LPINT ErrorPointer)
{
    Note(SocketCall, INVALID_SOCKET, NULL, NULL, NULL, NULL);
    Lib.Numbers[0] = Family;
    Lib.Numbers[1] = Type;
    Lib.Numbers[2] = Protocol;
    Lib.Numbers[3] = Flags;
    Lib.Info = Info;
    return AnswerSocket(ErrorPointer);
}
static INT WSPAPI FakeAsyncSelect(SOCKET s, HWND Window, UINT Message, LONG Events, LPINT ErrorPointer)
{
    Note(AsyncSelectCall, s, Window, NULL, NULL, NULL);
    Lib.Numbers[0] = Message;
    Lib.Numbers[1] = Events;
    return Answer(ErrorPointer);
}
static INT WSPAPI FakeEventSelect(SOCKET s, WSAEVENT Event, LONG Events, LPINT ErrorPointer)
{
    Note(EventSelectCall, s, Event, NULL, NULL, NULL);
    Lib.Numbers[0] = Events;
    return Answer(ErrorPointer);
}
static INT WSPAPI FakeBind(SOCKET s, const struct sockaddr *Name, INT Length, LPINT ErrorPointer)
{
    Note(BindCall, s, Name, NULL, NULL, NULL);
    Lib.Numbers[0] = Length;
    return Answer(ErrorPointer);
}
static INT WSPAPI FakeClose(SOCKET s, LPINT ErrorPointer)
{
    Note(CloseCall, s, NULL, NULL, NULL, NULL);
    return Answer(ErrorPointer);
}
static INT WSPAPI FakeConnect(SOCKET s, const struct sockaddr *Name, INT Length, LPWSABUF Caller, LPWSABUF Callee, LPQOS Send,
                              LPQOS Group, LPINT ErrorPointer)
{
    Note(ConnectCall, s, Name, Caller, Callee, Send);
    Lib.Numbers[0] = Length;
    return Answer(ErrorPointer);
}
static INT WSPAPI FakeGetName(SOCKET s, struct sockaddr *Name, LPINT Length, LPINT ErrorPointer)
{
    Note(GetNameCall, s, Name, Length, NULL, NULL);
    return Answer(ErrorPointer);
}
static INT WSPAPI FakeGetPeer(SOCKET s, struct sockaddr *Name, LPINT Length, LPINT ErrorPointer)
{
    Note(GetPeerCall, s, Name, Length, NULL, NULL);
    return Answer(ErrorPointer);
}
static INT WSPAPI FakeGetOption(SOCKET s, INT Level, INT Name, CHAR *Value, LPINT Length, LPINT ErrorPointer)
{
    INT Result;

    Note(GetOptionCall, s, Value, Length, NULL, NULL);
    Lib.Numbers[0] = Level;
    Lib.Numbers[1] = Name;
    Result = Answer(ErrorPointer);
    if (!Result && Name == SO_PROTOCOL_INFOW)
    {
        Lib.Numbers[2] = *Length;
        memcpy(Value, &Entries[1].ProtocolInfo, sizeof(WSAPROTOCOL_INFOW));
    }
    return Result;
}
static INT WSPAPI FakeSetOption(SOCKET s, INT Level, INT Name, const CHAR *Value, INT Length, LPINT ErrorPointer)
{
    Note(SetOptionCall, s, Value, NULL, NULL, NULL);
    Lib.Numbers[0] = Level;
    Lib.Numbers[1] = Name;
    Lib.Numbers[2] = Length;
    return Answer(ErrorPointer);
}
static INT WSPAPI FakeListen(SOCKET s, INT Backlog, LPINT ErrorPointer)
{
    Note(ListenCall, s, NULL, NULL, NULL, NULL);
    Lib.Numbers[0] = Backlog;
    return Answer(ErrorPointer);
}
static INT WSPAPI FakeShutdown(SOCKET s, INT How, LPINT ErrorPointer)
{
    Note(ShutdownCall, s, NULL, NULL, NULL, NULL);
    Lib.Numbers[0] = How;
    return Answer(ErrorPointer);
}
static BOOL WSPAPI FakeResult(SOCKET s, LPWSAOVERLAPPED Overlapped, LPDWORD Bytes, BOOL Wait, LPDWORD Flags, LPINT ErrorPointer)
{
    Note(ResultCall, s, Overlapped, Bytes, Flags, NULL);
    Lib.Numbers[0] = Wait;
    return !Answer(ErrorPointer);
}
static INT WSPAPI FakeSelect(INT Count, fd_set *Read, fd_set *Write, fd_set *Except, const struct timeval *Timeout, LPINT ErrorPointer)
{
    Note(SelectCall, FIRST, Read, Write, Except, Timeout);
    return Answer(ErrorPointer);
}

/* The driver answers a poll with the events of the test that were asked for */
NTSTATUS NTAPI NtCreateEvent(PHANDLE Event, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, EVENT_TYPE Type, BOOLEAN State)
{
    if (Lib.NoEvent)
        return STATUS_INSUFFICIENT_RESOURCES;
    *Event = (HANDLE)0xE0;
    Lib.Events++;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    Lib.Events -= Handle == (HANDLE)0xE0;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtDeviceIoControlFile(HANDLE File, HANDLE Event, PIO_APC_ROUTINE Routine, PVOID Context, PIO_STATUS_BLOCK Iosb,
                                     ULONG Code, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    PAFD_POLL_INFO Poll = Input;
    ULONG i;

    HOST_CHECK(Code == IOCTL_AFD_SELECT && Input == Output && InputLength == OutputLength && !Routine && !Context);
    HOST_CHECK(InputLength == FIELD_OFFSET(AFD_POLL_INFO, Handles) + Poll->HandleCount * sizeof(AFD_HANDLE));
    Lib.PollHandle = File;
    Lib.PollCount = Poll->HandleCount;
    Lib.PollTimeout = Poll->Timeout.QuadPart;
    for (i = 0; i < Poll->HandleCount && i < MAX_SOCKETS; i++)
    {
        Lib.Polled[i] = Poll->Handles[i];
        Poll->Handles[i].Events &= Lib.PollEvents[i];
        if (Lib.PollStatus)
            Poll->Handles[i].Events = 0;
        else if (Lib.PollEvents[i] & AFD_EVENT_CLOSE)
            Poll->Handles[i].Events |= AFD_EVENT_CLOSE;
    }
    Lib.PollIosb = Iosb;
    if (Lib.PollPends)
        return STATUS_PENDING;
    return Iosb->Status = Lib.PollStatus;
}
DWORD WINAPI WaitForSingleObjectEx(HANDLE Handle, DWORD Timeout, BOOL Alertable)
{
    HOST_CHECK(Handle == (HANDLE)0xE0 && Timeout == INFINITE && Alertable);
    if (Lib.Alerts)
    {
        Lib.Alerts--;
        return WAIT_IO_COMPLETION;
    }
    Lib.PollIosb->Status = Lib.PollStatus;
    return WAIT_OBJECT_0;
}

static PWSSOCKET Add(SOCKET Handle, BOOLEAN IsProvider)
{
    PWSSOCKET Socket = WsSockAllocate();

    WsSockInitialize(Socket, &Entries[0]);
    WsSockAssociateHandle(Socket, Handle, IsProvider);
    WsSockDereference(Socket);
    return Socket;
}
static PWSSOCKET SocketOf(SOCKET Handle)
{
    PWSSOCKET *Slot = SlotOf((HANDLE)Handle);

    return Slot ? *Slot : NULL;
}
static VOID Fail(INT Error)
{
    Lib.Result = SOCKET_ERROR;
    Lib.Error = Error;
}

static VOID Prepare(VOID)
{
    static const WSPPROC_TABLE Table =
    {
        .lpWSPAccept = FakeAccept, .lpWSPAsyncSelect = FakeAsyncSelect, .lpWSPBind = FakeBind, .lpWSPCloseSocket = FakeClose,
        .lpWSPConnect = FakeConnect, .lpWSPEventSelect = FakeEventSelect, .lpWSPGetOverlappedResult = FakeResult,
        .lpWSPGetPeerName = FakeGetPeer, .lpWSPGetSockName = FakeGetName, .lpWSPGetSockOpt = FakeGetOption,
        .lpWSPJoinLeaf = FakeJoin, .lpWSPListen = FakeListen, .lpWSPSelect = FakeSelect, .lpWSPSetSockOpt = FakeSetOption,
        .lpWSPShutdown = FakeShutdown, .lpWSPSocket = FakeSocket,
    };

    Provider.Service = Table;
    Process.ProtocolCatalog = &Catalog;
    Process.Version = MAKEWORD(2, 2);
    CurrentWsProcess = &Process;
    WsSockHandleTable = (PWAH_HANDLE_TABLE)0x7AB1E;
    Entries[0].Provider = Entries[1].Provider = &Provider;
    Entries[0].RefCount = Entries[1].RefCount = 1;
    Entries[0].ProtocolInfo.dwCatalogEntryId = 1001;
    Entries[1].ProtocolInfo.dwCatalogEntryId = 1002;
    Entries[1].ProtocolInfo.iAddressFamily = AF_INET;
    Entries[1].ProtocolInfo.iSocketType = SOCK_DGRAM;
    Entries[1].ProtocolInfo.iProtocol = IPPROTO_UDP;
    Entries[1].ProtocolInfo.szProtocol[0] = 'u';
    Lib.NewHandle = NEW_SOCKET;
    Add(FIRST, TRUE);
    Add(SECOND, TRUE);
}

/* A socket keeps the reference of the table and a catalog entry the one of the catalog and of each socket */
static VOID NothingLeft(VOID)
{
    LONG Sockets = 0;
    ULONG i;

    for (i = 0; i < MAX_SOCKETS; i++)
    {
        Sockets += Lib.Table[i] != NULL;
        if (Lib.Table[i])
            HOST_CHECK_MSG(Lib.Table[i]->RefCount == 1, "socket %#llx has %d references", (ULONGLONG)(ULONG_PTR)Lib.Table[i]->Handle,
                           Lib.Table[i]->RefCount);
    }
    HOST_CHECK_MSG(Lib.Blocks == Sockets && !Lib.Events, "%d blocks, %d sockets, %u events", Lib.Blocks, Sockets, Lib.Events);
    HOST_CHECK_MSG(Entries[0].RefCount + Entries[1].RefCount == 2 + Sockets, "%d entry references for %d sockets",
                   Entries[0].RefCount + Entries[1].RefCount, Sockets);
    HOST_CHECK(!Thread.OpenType);
}

static VOID RunCase(const char *Name, VOID (*Case)(VOID))
{
    static unsigned int *Shared;
    int Status;
    pid_t Child;

    if (!Shared)
        Shared = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    Shared[0] = Shared[1] = 0;
    fflush(NULL);
    Child = fork();
    if (!Child)
    {
        HostChecks = HostCheckFailures = 0;
        Prepare();
        Case();
        NothingLeft();
        Shared[0] = HostChecks;
        Shared[1] = HostCheckFailures;
        fflush(NULL);
        _exit(0);
    }
    waitpid(Child, &Status, 0);
    HostChecks += Shared[0];
    HostCheckFailures += Shared[1];
    if (!WIFEXITED(Status) || WEXITSTATUS(Status))
    {
        HostChecks++;
        HostCheckFailures++;
        fprintf(stderr, "check failed: %s ended early with status %#x\n", Name, Status);
    }
}
#define RUN(Case) RunCase(#Case, Case)

/* The error of a call, or 0; the last error is 77 before the call */
#define ERROR_OF(Failed) (Lib.LastError = 77, (Failed) ? (INT)Lib.LastError : 0)
#define EXPECT(Expected, Failed) \
    do \
    { \
        INT Seen = ERROR_OF(Failed); \
        HOST_CHECK_MSG(Seen == (INT)(Expected), "%s: error %d, expected %d", #Failed, Seen, (INT)(Expected)); \
    } while (0)
