/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A socket driver, a protocol helper and a process around the socket provider, with failures on demand
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "submodules/host-tests/msafd/sources.h"
#include <hostcheck.h>

typedef enum { NoHandle, EventHandle, EndpointHandle, TdiHandle, SectionHandle, ProcessHandle, OtherHandle } HANDLE_KIND;

#define MAX_HANDLES 256
#define MAX_CALLS 64
#define MAX_VIEWS 8
#define HANDLE_OF(Index) ((HANDLE)(ULONG_PTR)(0x1000 + (Index) * 4))
#define THIS_PROCESS ((HANDLE)(LONG_PTR)-1)
#define PEER_PORT 0x3412

typedef struct
{
    HANDLE File, Event;
    ULONG Code, InputLength, OutputLength;
    PIO_APC_ROUTINE Routine;
    PVOID Context;
    PIO_STATUS_BLOCK Iosb;
    UCHAR Input[1024];
} CALL;

static struct
{
    HANDLE_KIND Handles[MAX_HANDLES];
    ULONG Holders[MAX_HANDLES];
    ULONG BadCloses;
    LONG Blocks;
    ULONG AllocationsLeft;
    BOOLEAN FailEvents, FailHelper, FailUpcall;
    ULONG Contexts;
    CALL Calls[MAX_CALLS];
    ULONG CallCount;
    BOOLEAN Pend;
    ULONG PendCode;
    NTSTATUS LateStatus;
    struct { HANDLE Event; PIO_STATUS_BLOCK Iosb; NTSTATUS Status; ULONG_PTR Information; } Waiting[8];
    ULONG FailCode;
    NTSTATUS FailStatus;
    ULONG FailTimes;
    ULONG AddressLength;
    UCHAR Address[128];
    BOOLEAN Connected;
    ULONG SendsInProgress, SendsLeaveAfter, ReceiveSize;
    BOOLEAN Urgent, NothingToAccept;
    NTSTATUS PollStatus;
    ULONG PollEvents;
    BYTE Context[2048];
    ULONG ContextSize;
    ULONG Notes[16], NoteCount;
    HANDLE NotedHandles[16];
    INT NoteResult;
    INT HelperResult;
    ULONG HelperIoctls;
    BOOLEAN HelperCompletes;
    BOOL V6Only;
    ULONG Slept, Sleeps;
    ULONG LastError;
    HANDLE UserEvent;
    ULONG EventsSet, Packets;
    PVOID LastPacket;
    struct { PIO_APC_ROUTINE Routine; PVOID Context; PIO_STATUS_BLOCK Iosb; } Apcs[4];
    ULONG ApcCount;
    ULONG OpenAttributes;
    LPTHREAD_START_ROUTINE Worker;
    PVOID WorkerContext;
    BOOLEAN QueueFails, ShutdownInProgress;
    ULONGLONG Now;
    PVOID Views[MAX_VIEWS];
    PVOID Sections[MAX_HANDLES];
    ULONG DuplicatesLeft;
    ULONG LockDepth;
    PVOID ThreadValue;
    PFLS_CALLBACK_FUNCTION ThreadFree;
    ULONG Upcalls;
    struct { PASYNC_COMPLETION_ROUTINE Routine; PVOID Context; } Queue[8];
    ULONG Queued, Threads;
    BOOLEAN FailQueue;
    PAFD_POLL_INFO Poll;
    PVOID PollContext;
    PIO_STATUS_BLOCK PollIosb;
    ULONG Polls;
    NTSTATUS PollRefusal;
    struct { HWND Window; UINT Message; SOCKET Socket; LPARAM Parameter; } Messages[16];
    ULONG MessageCount;
    BOOLEAN Transfers, TransferPends, TransferWaits, NeverEnds;
    NTSTATUS TransferStatus;
    ULONG_PTR Moved;
    CALL Late;
    HANDLE BadEvent;
    ULONG Cancels, TimedWaits;
    NTSTATUS EventStatus[AFD_MAX_EVENTS];
    const char *PeerData;
} Sim;

#define NO_WINDOW ((HWND)0x99)

static HELPER_DATA Helper;
static WSAPROTOCOL_INFOW TcpInfo;

int __cdecl ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                        const char *Function, int Line, const char *Format, ...)
{
    return 0;
}
ULONG __cdecl DbgPrint(PCSTR Format, ...) { return 0; }

static HANDLE NewHandle(HANDLE_KIND Kind)
{
    ULONG i;

    for (i = 1; i < MAX_HANDLES; i++)
    {
        if (Sim.Handles[i] == NoHandle)
        {
            Sim.Handles[i] = Kind;
            Sim.Holders[i] = 1;
            return HANDLE_OF(i);
        }
    }
    abort();
}

static ULONG IndexOf(HANDLE Handle)
{
    ULONG_PTR Value = (ULONG_PTR)Handle;

    return Value >= 0x1000 && Value < 0x1000 + MAX_HANDLES * 4 && !(Value & 3) ? (ULONG)(Value - 0x1000) / 4 : 0;
}

static ULONG Open(HANDLE_KIND Kind)
{
    ULONG i, Count = 0;

    for (i = 1; i < MAX_HANDLES; i++)
        Count += Sim.Handles[i] == Kind;
    return Count;
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    ULONG Index = IndexOf(Handle);

    if (!Index || Sim.Handles[Index] == NoHandle)
    {
        Sim.BadCloses++;
        return STATUS_INVALID_HANDLE;
    }
    Sim.Handles[Index] = NoHandle;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtCreateEvent(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, EVENT_TYPE Type, BOOLEAN State)
{
    if (Sim.FailEvents)
        return STATUS_INSUFFICIENT_RESOURCES;
    *Handle = NewHandle(EventHandle);
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtResetEvent(HANDLE Event, PLONG Previous) { return STATUS_SUCCESS; }

HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    PVOID Block;

    if (Sim.AllocationsLeft && !--Sim.AllocationsLeft)
        return NULL;
    Block = malloc(Size);
    memset(Block, Flags & HEAP_ZERO_MEMORY ? 0 : 0xCC, Size);
    Sim.Blocks++;
    return Block;
}
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory)
{
    Sim.Blocks -= Memory != NULL;
    if (Memory)
        memset(Memory, 0xDD, malloc_usable_size(Memory));
    free(Memory);
    return TRUE;
}

DWORD WINAPI FlsAlloc(PFLS_CALLBACK_FUNCTION Callback) { Sim.ThreadFree = Callback; return 7; }
BOOL WINAPI FlsFree(DWORD Index) { return TRUE; }
PVOID WINAPI FlsGetValue(DWORD Index) { return Sim.ThreadValue; }
BOOL WINAPI FlsSetValue(DWORD Index, PVOID Value) { Sim.ThreadValue = Value; return TRUE; }

VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Lock) { }
VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Lock) { }
VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Lock) { Sim.LockDepth++; }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Lock) { HOST_CHECK(Sim.LockDepth); Sim.LockDepth--; }
BOOL WINAPI DisableThreadLibraryCalls(HMODULE Module) { return TRUE; }

DWORD WINAPI WaitForSingleObjectEx(HANDLE Handle, DWORD Milliseconds, BOOL Alertable)
{
    ULONG i;

    HOST_CHECK(IndexOf(Handle) && Sim.Handles[IndexOf(Handle)] == EventHandle);
    for (i = 0; i < ARRAYSIZE(Sim.Waiting) && Sim.Waiting[i].Event != Handle; i++);
    HOST_CHECK(i < ARRAYSIZE(Sim.Waiting));
    if (i == ARRAYSIZE(Sim.Waiting))
        return WAIT_FAILED;
    Sim.TimedWaits += Milliseconds != INFINITE;
    if (Sim.NeverEnds && Milliseconds != INFINITE)
    {
        Sim.Now += Milliseconds;
        return WAIT_TIMEOUT;
    }
    Sim.Waiting[i].Iosb->Status = Sim.Waiting[i].Status;
    Sim.Waiting[i].Iosb->Information = Sim.Waiting[i].Information;
    Sim.Waiting[i].Event = NULL;
    return WAIT_OBJECT_0;
}
DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Milliseconds) { return WaitForSingleObjectEx(Handle, Milliseconds, FALSE); }

VOID WINAPI Sleep(DWORD Milliseconds)
{
    Sim.Slept += Milliseconds;
    Sim.Sleeps++;
    if (Sim.SendsInProgress && Sim.SendsLeaveAfter && Sim.Slept >= Sim.SendsLeaveAfter)
        Sim.SendsInProgress = 0;
}
ULONGLONG WINAPI GetTickCount64(VOID) { return Sim.Now; }
VOID WINAPI GetSystemTimeAsFileTime(LPFILETIME Time)
{
    ULONGLONG Value = 116444736000000000ULL + Sim.Now * 10000;

    memcpy(Time, &Value, sizeof(*Time));
}
NTSTATUS NTAPI NtQuerySystemTime(PLARGE_INTEGER Time) { GetSystemTimeAsFileTime((LPFILETIME)Time); return STATUS_SUCCESS; }
BOOL WINAPI SystemTimeToFileTime(const SYSTEMTIME *System, LPFILETIME Time)
{
    ULONGLONG Value = 116444736000000000ULL;

    memcpy(Time, &Value, sizeof(*Time));
    return TRUE;
}
BOOLEAN NTAPI RtlTimeToSecondsSince1970(PLARGE_INTEGER Time, PULONG Seconds)
{
    *Seconds = (ULONG)((Time->QuadPart - 116444736000000000LL) / 10000000);
    return TRUE;
}

DWORD WINAPI GetLastError(VOID) { return Sim.LastError; }
VOID WINAPI SetLastError(DWORD Error) { Sim.LastError = Error; }
VOID WSAAPI WSASetLastError(INT Error) { Sim.LastError = Error; }
HANDLE WINAPI GetCurrentProcess(VOID) { return THIS_PROCESS; }
BOOLEAN NTAPI RtlDllShutdownInProgress(VOID) { return Sim.ShutdownInProgress; }
VOID NTAPI RtlInitUnicodeString(PUNICODE_STRING String, PCWSTR Source)
{
    ULONG Length = 0;

    while (Source && Source[Length])
        Length++;
    String->Buffer = (PWSTR)Source;
    String->Length = Length * sizeof(WCHAR);
    String->MaximumLength = Source ? String->Length + sizeof(WCHAR) : 0;
}

BOOL WINAPI SetEvent(HANDLE Event) { Sim.EventsSet += Event == Sim.UserEvent; return TRUE; }
BOOL WINAPI PostQueuedCompletionStatus(HANDLE Port, DWORD Bytes, ULONG_PTR Key, LPOVERLAPPED Overlapped)
{
    return IndexOf(Port) && Sim.Handles[IndexOf(Port)] == OtherHandle;
}
BOOL WINAPI ReadProcessMemory(HANDLE Process, LPCVOID Address, LPVOID Buffer, SIZE_T Size, PSIZE_T Read)
{
    if ((ULONG_PTR)Address < 0x10000)
        return FALSE;
    memcpy(Buffer, Address, Size);
    return TRUE;
}
BOOLEAN WINAPI SystemFunction036(PVOID Buffer, ULONG Length)
{
    static UCHAR Next;
    ULONG i;

    for (i = 0; i < Length; i++)
        ((PUCHAR)Buffer)[i] = Next += 37;
    return TRUE;
}
BOOL WINAPI QueueUserWorkItem(LPTHREAD_START_ROUTINE Function, PVOID Context, ULONG Flags)
{
    if (Sim.QueueFails)
        return FALSE;
    HOST_CHECK(!Sim.Worker);
    Sim.Worker = Function;
    Sim.WorkerContext = Context;
    return TRUE;
}

/* The thread for the messages and its queue */
NTSTATUS NTAPI NtCreateIoCompletion(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, ULONG Concurrent)
{
    *Handle = NewHandle(OtherHandle);
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtSetIoCompletion(HANDLE Handle, PVOID Key, PVOID Context, NTSTATUS Status, ULONG_PTR Information)
{
    if (Sim.FailQueue)
        return STATUS_INSUFFICIENT_RESOURCES;
    HOST_CHECK(Sim.Queued < ARRAYSIZE(Sim.Queue));
    Sim.Queue[Sim.Queued].Routine = (PASYNC_COMPLETION_ROUTINE)Key;
    Sim.Queue[Sim.Queued++].Context = Context;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtSetInformationFile(HANDLE File, PIO_STATUS_BLOCK Iosb, PVOID Information, ULONG Length, FILE_INFORMATION_CLASS Class)
{
    return STATUS_SUCCESS;
}
HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES Security, SIZE_T Stack, LPTHREAD_START_ROUTINE Start, LPVOID Parameter, DWORD Flags,
                           LPDWORD Id)
{
    Sim.Threads++;
    return NewHandle(OtherHandle);
}
static VOID RunQueue(VOID)
{
    IO_STATUS_BLOCK Iosb = { { STATUS_SUCCESS } };
    ULONG i;

    for (i = 0; i < Sim.Queued; i++)
        Sim.Queue[i].Routine(Sim.Queue[i].Context, &Iosb);
    Sim.Queued = 0;
}
static VOID EndPoll(NTSTATUS Status, ULONG Events, NTSTATUS EventStatus)
{
    PAFD_POLL_INFO Poll = Sim.Poll;

    HOST_CHECK(Poll != NULL);
    if (!Poll)
        return;
    Sim.Poll = NULL;
    Poll->Handles[0].Events = Events;
    Poll->Handles[0].Status = EventStatus;
    Sim.PollIosb->Status = Status;
    SockAsyncSelectCompletionRoutine(Sim.PollContext, Sim.PollIosb);
}
static BOOL WSPAPI PostNotice(HWND Window, UINT Message, WPARAM Socket, LPARAM Parameter)
{
    HOST_CHECK(Sim.MessageCount < ARRAYSIZE(Sim.Messages));
    Sim.Messages[Sim.MessageCount].Window = Window;
    Sim.Messages[Sim.MessageCount].Message = Message;
    Sim.Messages[Sim.MessageCount].Socket = (SOCKET)Socket;
    Sim.Messages[Sim.MessageCount++].Parameter = Parameter;
    return TRUE;
}

/* Sections and other processes */
HANDLE WINAPI OpenProcess(DWORD Access, BOOL Inherit, DWORD Id) { return Id ? NewHandle(ProcessHandle) : NULL; }
HANDLE WINAPI CreateFileMappingW(HANDLE File, LPSECURITY_ATTRIBUTES Security, DWORD Protect, DWORD High, DWORD Low, LPCWSTR Name)
{
    HANDLE Handle = NewHandle(SectionHandle);

    Sim.Sections[IndexOf(Handle)] = calloc(1, max(Low, 4096));
    return Handle;
}
LPVOID WINAPI MapViewOfFile(HANDLE Section, DWORD Access, DWORD High, DWORD Low, SIZE_T Size)
{
    ULONG i, Index = IndexOf(Section);

    if (!Index || Sim.Handles[Index] != SectionHandle)
        return NULL;
    for (i = 0; i < MAX_VIEWS; i++)
    {
        if (!Sim.Views[i])
        {
            Sim.Views[i] = Sim.Sections[Index];
            return Sim.Views[i];
        }
    }
    return NULL;
}
BOOL WINAPI UnmapViewOfFile(LPCVOID Base)
{
    ULONG i;

    for (i = 0; i < MAX_VIEWS && Sim.Views[i] != Base; i++);
    HOST_CHECK(i < MAX_VIEWS);
    if (i < MAX_VIEWS)
        Sim.Views[i] = NULL;
    return TRUE;
}
NTSTATUS NTAPI NtQueryInformationFile(HANDLE File, PIO_STATUS_BLOCK Iosb, PVOID Information, ULONG Length, FILE_INFORMATION_CLASS Class)
{
    HOST_CHECK(Class == FilePositionInformation && Length == sizeof(FILE_POSITION_INFORMATION));
    if (!IndexOf(File) || Sim.Handles[IndexOf(File)] != OtherHandle)
        return STATUS_INVALID_HANDLE;
    ((PFILE_POSITION_INFORMATION)Information)->CurrentByteOffset.QuadPart = 0x123456789LL;
    return STATUS_SUCCESS;
}
ULONG NTAPI RtlNtStatusToDosError(NTSTATUS Status)
{
    return Status == STATUS_ACCESS_DENIED ? ERROR_ACCESS_DENIED : Status == STATUS_END_OF_FILE ? ERROR_HANDLE_EOF : ERROR_INVALID_PARAMETER;
}
static ULONG OpenViews(VOID)
{
    ULONG i, Count = 0;

    for (i = 0; i < MAX_VIEWS; i++)
        Count += Sim.Views[i] != NULL;
    return Count;
}
BOOL WINAPI DuplicateHandle(HANDLE SourceProcess, HANDLE Source, HANDLE TargetProcess, LPHANDLE Target, DWORD Access, BOOL Inherit,
                            DWORD Options)
{
    ULONG Index = IndexOf(Source), Copy;

    HOST_CHECK(Index && Sim.Handles[Index] != NoHandle);
    if (Options & DUPLICATE_CLOSE_SOURCE)
        return NtClose(Source) == STATUS_SUCCESS;
    if (Sim.DuplicatesLeft && !--Sim.DuplicatesLeft)
        return FALSE;
    *Target = NewHandle(Sim.Handles[Index]);
    Copy = IndexOf(*Target);
    Sim.Sections[Copy] = Sim.Sections[Index];
    Sim.Holders[Index] = Sim.Holders[Copy] = 2;
    return TRUE;
}
NTSTATUS NTAPI NtQueryObject(HANDLE Handle, OBJECT_INFORMATION_CLASS Class, PVOID Information, ULONG Length, PULONG Returned)
{
    POBJECT_BASIC_INFORMATION Basic = Information;

    if (!IndexOf(Handle) || Class != ObjectBasicInformation)
        return STATUS_INVALID_HANDLE;
    memset(Basic, 0, sizeof(*Basic));
    Basic->HandleCount = Sim.Holders[IndexOf(Handle)];
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtSetInformationObject(HANDLE Handle, OBJECT_INFORMATION_CLASS Class, PVOID Information, ULONG Length)
{
    return STATUS_SUCCESS;
}

/* The driver */
NTSTATUS NTAPI NtCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Iosb,
                            PLARGE_INTEGER Size, ULONG FileAttributes, ULONG Share, ULONG Disposition, ULONG Options,
                            PVOID Ea, ULONG EaLength)
{
    if (Sim.FailCode == 1)
        return Sim.FailStatus;
    if (Attributes->ObjectName->Length > 22 * sizeof(WCHAR))
    {
        *Handle = NewHandle(OtherHandle);
        return STATUS_SUCCESS;
    }
    Sim.OpenAttributes = Attributes->Attributes;
    *Handle = NewHandle(EndpointHandle);
    return STATUS_SUCCESS;
}

static VOID SetAddress(USHORT Family, const VOID *Data, ULONG Length)
{
    memcpy(Sim.Address, &Family, sizeof(Family));
    memcpy(Sim.Address + sizeof(Family), Data, Length);
    Sim.AddressLength = Length;
}

static VOID FillAddress(PTRANSPORT_ADDRESS Address)
{
    Address->TAAddressCount = 1;
    Address->Address[0].AddressLength = (USHORT)Sim.AddressLength;
    memcpy(&Address->Address[0].AddressType, Sim.Address, sizeof(USHORT) + Sim.AddressLength);
}

static CALL *Find(ULONG Code)
{
    ULONG i;

    for (i = Sim.CallCount; i-- > 0;)
        if (Sim.Calls[i].Code == Code)
            return &Sim.Calls[i];
    return NULL;
}

static ULONG Count(ULONG Code)
{
    ULONG i, Found = 0;

    for (i = 0; i < Sim.CallCount; i++)
        Found += Sim.Calls[i].Code == Code;
    return Found;
}

static VOID Forget(VOID) { Sim.CallCount = Sim.NoteCount = 0; }

static BOOL IsTransfer(ULONG Code)
{
    return Sim.Transfers && (Code == IOCTL_AFD_SEND || Code == IOCTL_AFD_RECV || Code == IOCTL_AFD_SEND_DATAGRAM
                             || Code == IOCTL_AFD_RECV_DATAGRAM);
}

static VOID CompleteCall(const CALL *Call)
{
    Sim.EventsSet += Call->Event && Call->Event == Sim.UserEvent;
    if (Call->Routine)
    {
        HOST_CHECK(Sim.ApcCount < ARRAYSIZE(Sim.Apcs));
        Sim.Apcs[Sim.ApcCount].Routine = Call->Routine;
        Sim.Apcs[Sim.ApcCount].Context = Call->Context;
        Sim.Apcs[Sim.ApcCount++].Iosb = Call->Iosb;
    }
    else if (Call->Context)
    {
        Sim.Packets++;
        Sim.LastPacket = Call->Context;
    }
}

/* What a call finds out about the reference that is held for it */
static LONG ReferencesDuringCall;
static VOID NoteReferences(SOCKET Handle)
{
    PSOCKET_INFORMATION Socket;

    ReferencesDuringCall = 0;
    for (Socket = SocketListHead; Socket; Socket = Socket->NextSocket)
        if (Socket->Handle == Handle)
            ReferencesDuringCall = Socket->RefCount;
}

NTSTATUS NTAPI NtQueryEvent(HANDLE Event, EVENT_INFORMATION_CLASS Class, PVOID Information, ULONG Length, PULONG Returned)
{
    return Event == Sim.BadEvent ? STATUS_INVALID_HANDLE : STATUS_SUCCESS;
}
NTSTATUS NTAPI NtCancelIoFileEx(HANDLE File, PIO_STATUS_BLOCK Iosb, PIO_STATUS_BLOCK Cancel)
{
    ULONG i;

    Sim.Cancels++;
    Sim.NeverEnds = FALSE;
    for (i = 0; i < ARRAYSIZE(Sim.Waiting); i++)
        if (Sim.Waiting[i].Event && Sim.Waiting[i].Iosb == Iosb)
            Sim.Waiting[i].Status = STATUS_CANCELLED;
    return STATUS_SUCCESS;
}
BOOL WINAPI GetOverlappedResult(HANDLE File, LPOVERLAPPED Overlapped, LPDWORD Bytes, BOOL Wait)
{
    NTSTATUS Status = (NTSTATUS)Overlapped->Internal;

    NoteReferences((SOCKET)File);
    if (Status == STATUS_PENDING)
    {
        Sim.LastError = ERROR_IO_INCOMPLETE;
        return FALSE;
    }
    *Bytes = (DWORD)Overlapped->InternalHigh;
    Sim.LastError = NT_SUCCESS(Status) ? NO_ERROR : ERROR_GEN_FAILURE;
    return NT_SUCCESS(Status);
}
BOOL WINAPI IsWindow(HWND Window) { return Window && Window != NO_WINDOW; }

NTSTATUS NTAPI NtDeviceIoControlFile(HANDLE File, HANDLE Event, PIO_APC_ROUTINE Routine, PVOID Context, PIO_STATUS_BLOCK Iosb,
                                     ULONG Code, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    CALL *Call = &Sim.Calls[Sim.CallCount < MAX_CALLS ? Sim.CallCount++ : MAX_CALLS - 1];
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG_PTR Information = 0;
    ULONG Class, i;

    memset(Call, 0, sizeof(*Call));
    Call->File = File;
    Call->Event = Event;
    Call->Code = Code;
    Call->Routine = Routine;
    Call->Context = Context;
    Call->Iosb = Iosb;
    Call->InputLength = InputLength;
    Call->OutputLength = OutputLength;
    if (Input)
        memcpy(Call->Input, Input, min(InputLength, sizeof(Call->Input)));

    if (IndexOf(File) && Sim.Handles[IndexOf(File)] == OtherHandle && Code == IOCTL_AFD_SELECT)
    {
        if (Sim.PollRefusal)
        {
            Status = Sim.PollRefusal;
            Sim.PollRefusal = 0;
            return Status;
        }
        Sim.Polls++;
        Sim.Poll = Output;
        Sim.PollContext = Context;
        Sim.PollIosb = Iosb;
        return STATUS_PENDING;
    }
    if (!IndexOf(File) || Sim.Handles[IndexOf(File)] != EndpointHandle)
        return STATUS_INVALID_HANDLE;
    if (Event && Event == Sim.BadEvent)
        return STATUS_INVALID_HANDLE;
    NoteReferences((SOCKET)File);
    if (IsTransfer(Code))
    {
        Status = Sim.TransferStatus;
        Information = Sim.Moved;
        if (Sim.TransferPends && !Sim.TransferWaits && (((PAFD_SEND_INFO)Input)->AfdFlags & AFD_OVERLAPPED))
        {
            Sim.Late = *Call;
            return STATUS_PENDING;
        }
    }
    else if (Sim.FailCode == Code && Sim.FailTimes)
    {
        Sim.FailTimes--;
        Status = Sim.FailStatus;
    }
    else switch (Code)
    {
        case IOCTL_AFD_BIND:
            Information = (ULONG_PTR)NewHandle(TdiHandle);
            break;
        case IOCTL_AFD_GET_TDI_HANDLES:
            ((PAFD_TDI_HANDLE_DATA)Output)->TdiAddressHandle = NewHandle(TdiHandle);
            ((PAFD_TDI_HANDLE_DATA)Output)->TdiConnectionHandle = NewHandle(TdiHandle);
            break;
        case IOCTL_AFD_WAIT_FOR_LISTEN:
            ((PAFD_RECEIVED_ACCEPT_DATA)Output)->SequenceNumber = 77;
            FillAddress(&((PAFD_RECEIVED_ACCEPT_DATA)Output)->Address);
            break;
        case IOCTL_AFD_SUPER_ACCEPT:
            /* Its request is where other codes have their answer */
            memcpy(Call->Input, Output, min(OutputLength, sizeof(Call->Input)));
            Information = 5;
            break;
        case IOCTL_AFD_END_REQUEST:
            HOST_CHECK(InputLength == sizeof(ULONG));
            Information = *(const ULONG *)Input;
            break;
        case IOCTL_AFD_GET_PENDING_CONNECT_DATA:
            Information = 24;
            if (OutputLength == 24)
                memset(Output, 'd', 24);
            break;
        case IOCTL_AFD_GET_SOCK_NAME:
            FillAddress(&((PTDI_ADDRESS_INFO)Output)->Address);
            break;
        case IOCTL_AFD_GET_PEER_NAME:
            FillAddress(Output);
            break;
        case IOCTL_AFD_GET_INFO:
            Class = ((PAFD_INFO)Input)->InformationClass;
            ((PAFD_INFO)Output)->Information.LargeInteger.QuadPart = 0;
            if (Class == AFD_INFO_SENDS_IN_PROGRESS)
                ((PAFD_INFO)Output)->Information.Ulong = Sim.SendsInProgress;
            else if (Class == AFD_INFO_RECEIVE_CONTENT_SIZE)
                ((PAFD_INFO)Output)->Information.Ulong = Sim.ReceiveSize;
            else if (Class == AFD_INFO_GROUP_ID_TYPE)
                ((PAFD_INFO)Output)->Information.LargeInteger.QuadPart = 0x500000004LL;
            else
                ((PAFD_INFO)Output)->Information.Ulong = 0x10000;
            Information = sizeof(AFD_INFO);
            break;
        case IOCTL_AFD_SET_CONTEXT:
            Sim.ContextSize = min(InputLength, sizeof(Sim.Context));
            memcpy(Sim.Context, Input, Sim.ContextSize);
            break;
        case IOCTL_AFD_GET_CONTEXT_SIZE:
            *(PULONG)Output = Sim.ContextSize;
            break;
        case IOCTL_AFD_GET_CONTEXT:
            if (OutputLength == sizeof(SOCK_SHARED_INFO))
            {
                memset(Output, 0, OutputLength);
                ((PSOCK_SHARED_INFO)Output)->State = Sim.Connected ? SocketConnected : SocketBound;
            }
            else
                memcpy(Output, Sim.Context, min(OutputLength, Sim.ContextSize));
            break;
        case IOCTL_AFD_SELECT:
            if (Sim.PollEvents)
            {
                ((PAFD_POLL_INFO)Output)->Handles[0].Events = Sim.PollEvents;
                ((PAFD_POLL_INFO)Output)->Handles[0].Status = Sim.PollStatus;
            }
            else
            {
                ((PAFD_POLL_INFO)Output)->Handles[0].Events = 0;
                ((PAFD_POLL_INFO)Output)->HandleCount = 0;
                Status = STATUS_TIMEOUT;
            }
            break;
        case IOCTL_AFD_ENUM_NETWORK_EVENTS:
            ((PAFD_ENUM_NETWORK_EVENTS_INFO)Input)->PollEvents = Sim.PollEvents;
            memcpy(((PAFD_ENUM_NETWORK_EVENTS_INFO)Input)->EventStatus, Sim.EventStatus, sizeof(Sim.EventStatus));
            break;
        case IOCTL_AFD_GET_DISCONNECT_DATA:
            Status = Sim.PeerData ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
            if (Sim.PeerData)
                memcpy(Output, Sim.PeerData, min(OutputLength, strlen(Sim.PeerData)));
            break;
        case IOCTL_AFD_RECV:
            Status = Sim.Urgent ? STATUS_RECEIVE_EXPEDITED : STATUS_CANT_WAIT;
            break;
    }

    if (Sim.PendCode == Code)
        Status = Sim.LateStatus;
    if ((Sim.Pend || Sim.PendCode == Code || (IsTransfer(Code) && Sim.TransferPends)) && Event && !Routine)
    {
        for (i = 0; i < ARRAYSIZE(Sim.Waiting) && Sim.Waiting[i].Event; i++);
        HOST_CHECK(i < ARRAYSIZE(Sim.Waiting));
        Iosb->Status = STATUS_PENDING;
        Iosb->Information = 0xBAD;
        Sim.Waiting[i].Event = Event;
        Sim.Waiting[i].Iosb = Iosb;
        Sim.Waiting[i].Status = Status;
        Sim.Waiting[i].Information = Information;
        return STATUS_PENDING;
    }
    if (!NT_ERROR(Status))
    {
        Iosb->Status = Status;
        Iosb->Information = Information;
        CompleteCall(Call);
    }
    return Status;
}

/* The thread waits alertable */
static VOID RunApcs(VOID)
{
    ULONG i;

    for (i = 0; i < Sim.ApcCount; i++)
        Sim.Apcs[i].Routine(Sim.Apcs[i].Context, Sim.Apcs[i].Iosb, 0);
    Sim.ApcCount = 0;
}

static VOID Refuse(ULONG Code, NTSTATUS Status, ULONG Times)
{
    Sim.FailCode = Code;
    Sim.FailStatus = Status;
    Sim.FailTimes = Times;
}

/* The work item of a nonblocking connect */
static VOID RunWorker(VOID)
{
    LPTHREAD_START_ROUTINE Worker = Sim.Worker;

    Sim.Worker = NULL;
    HOST_CHECK(Worker != NULL);
    if (Worker)
        Worker(Sim.WorkerContext);
}

/* The protocol helper */
static INT WINAPI HelperNotify(PVOID Context, SOCKET Socket, HANDLE Address, HANDLE Connection, DWORD Event)
{
    HOST_CHECK(Context != NULL);
    if (Sim.NoteCount < ARRAYSIZE(Sim.Notes))
    {
        Sim.NotedHandles[Sim.NoteCount] = (HANDLE)Socket;
        Sim.Notes[Sim.NoteCount++] = Event;
    }
    if (Event == WSH_NOTIFY_CLOSE)
    {
        free(Context);
        Sim.Contexts--;
    }
    return Event == WSH_NOTIFY_CLOSE || Sim.NoteResult ? Sim.NoteResult : NO_ERROR;
}
static ULONG Notes(ULONG Event)
{
    ULONG i, Found = 0;

    for (i = 0; i < Sim.NoteCount; i++)
        Found += Sim.Notes[i] == Event;
    return Found;
}
static INT WINAPI HelperGet(PVOID Context, SOCKET Socket, HANDLE Address, HANDLE Connection, INT Level, INT Name, PCHAR Value, PINT Length)
{
    if (Level == IPPROTO_IPV6 && Name == IPV6_V6ONLY)
    {
        *(PDWORD)Value = Sim.V6Only;
        return NO_ERROR;
    }
    if (Sim.HelperResult)
        return Sim.HelperResult;
    *(PINT)Value = Level * 0x10000 + Name;
    *Length = sizeof(INT);
    return NO_ERROR;
}
static INT LastLevel, LastName, LastLength;
static INT WINAPI HelperSet(PVOID Context, SOCKET Socket, HANDLE Address, HANDLE Connection, INT Level, INT Name, PCHAR Value, INT Length)
{
    LastLevel = Level;
    LastName = Name;
    LastLength = Length;
    return Sim.HelperResult;
}
static INT WINAPI HelperType(PSOCKADDR Address, DWORD Length, PSOCKADDR_INFO Info)
{
    const SOCKADDR_IN *Address4 = (const SOCKADDR_IN *)Address;
    const SOCKADDR_IN6 *Address6 = (const SOCKADDR_IN6 *)Address;
    static const IN6_ADDR Any;
    BOOL Wildcard = Address->sa_family == AF_INET6 ? !memcmp(&Address6->sin6_addr, &Any, sizeof(Any)) : !Address4->sin_addr.s_addr;

    if (Sim.HelperResult)
        return Sim.HelperResult;
    Info->AddressInfo = Address->sa_family == AF_INET && Address4->sin_addr.s_addr == INADDR_BROADCAST ? SockaddrAddressInfoBroadcast
                      : Wildcard ? SockaddrAddressInfoWildcard : SockaddrAddressInfoNormal;
    Info->EndpointInfo = Address4->sin_port ? SockaddrEndpointInfoNormal : SockaddrEndpointInfoWildcard;
    return NO_ERROR;
}
static INT WINAPI HelperWildcard(PVOID Context, PSOCKADDR Address, PINT Length)
{
    memset(Address, 0, *Length);
    Address->sa_family = *Length == sizeof(SOCKADDR_IN6) ? AF_INET6 : AF_INET;
    return NO_ERROR;
}
static INT WINAPI HelperIoctl(PVOID Context, SOCKET Socket, HANDLE Address, HANDLE Connection, DWORD Code, LPVOID Input, DWORD InputLength,
                              LPVOID Output, DWORD OutputLength, LPDWORD Returned, LPWSAOVERLAPPED Overlapped,
                              LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine, LPBOOL NeedsCompletion)
{
    Sim.HelperIoctls++;
    if (Sim.HelperCompletes)
        *NeedsCompletion = FALSE;
    if (Sim.HelperResult)
        return Sim.HelperResult;
    *Returned = 12;
    return NO_ERROR;
}
static INT WINAPI HelperToString(LPSOCKADDR Address, INT Length, LPWSAPROTOCOL_INFOW Info, LPWSTR String, LPDWORD StringLength)
{
    String[0] = 'u';
    String[1] = 0;
    *StringLength = 2;
    return Sim.HelperResult;
}
static INT WINAPI HelperToAddress(LPWSTR String, DWORD Family, LPWSAPROTOCOL_INFOW Info, LPSOCKADDR Address, LPDWORD Length)
{
    memset(Address, 0, 4);
    Address->sa_family = (USHORT)Family;
    *Length = 4;
    return Sim.HelperResult;
}

int SockGetTdiName(PINT Family, PINT Type, PINT Protocol, GROUP Group, DWORD Flags, PUNICODE_STRING Name, PVOID *Context,
                   PHELPER_DATA *Data, PDWORD Events)
{
    static const WCHAR Device[] = { '\\', 'D', '\\', 'T', 0 };

    if (Sim.FailHelper)
        return WSAEAFNOSUPPORT;
    Name->Buffer = HeapAlloc(GetProcessHeap(), 0, sizeof(Device));
    if (!Name->Buffer)
        return WSAENOBUFS;
    memcpy(Name->Buffer, Device, sizeof(Device));
    Name->Length = sizeof(Device) - sizeof(WCHAR);
    Name->MaximumLength = sizeof(Device);
    Helper.MinWSAddressLength = Helper.MaxWSAddressLength = *Family == AF_INET6 ? sizeof(SOCKADDR_IN6) : sizeof(SOCKADDR_IN);
    if (*Family == AF_UNIX)
    {
        Helper.MinWSAddressLength = 2;
        Helper.MaxWSAddressLength = 110;
    }
    *Context = malloc(1);
    Sim.Contexts++;
    *Data = &Helper;
    *Events = WSH_NOTIFY_CLOSE | WSH_NOTIFY_BIND | WSH_NOTIFY_LISTEN | WSH_NOTIFY_ACCEPT | WSH_NOTIFY_CONNECT | WSH_NOTIFY_CONNECT_ERROR;
    return NO_ERROR;
}
INT SockGetHelperForFamily(INT Family, PHELPER_DATA *Data)
{
    *Data = &Helper;
    return Family == AF_UNIX ? NO_ERROR : WSAEAFNOSUPPORT;
}

/* The other files of the provider */
INT WSPAPI WSPSelect(INT Count, fd_set *Read, fd_set *Write, fd_set *Except, const struct timeval *Timeout, LPINT Error)
{
    if (Sim.NothingToAccept)
    {
        Read->fd_count = 0;
        Read->fd_array[0] = 0;
        return 0;
    }
    return 1;
}

static SOCKET WSPAPI ModifyHandle(DWORD Catalog, SOCKET Handle, LPINT Error)
{
    Sim.Upcalls++;
    if (!Sim.FailUpcall)
        return Handle;
    if (Error)
        *Error = WSAENOBUFS;
    return INVALID_SOCKET;
}

static SOCKET NewSocketOf(INT Family, INT Type, INT Protocol, DWORD Flags)
{
    INT Error = NO_ERROR;
    SOCKET Socket = WSPSocket(Family, Type, Protocol, &TcpInfo, 0, Flags, &Error);

    HOST_CHECK(Socket != INVALID_SOCKET);
    Forget();
    return Socket;
}
static SOCKET NewSocket(VOID) { return NewSocketOf(AF_INET, SOCK_STREAM, IPPROTO_TCP, WSA_FLAG_OVERLAPPED); }

static SOCKADDR_IN Address4(ULONG Address, USHORT Port)
{
    SOCKADDR_IN Result = { AF_INET };

    Result.sin_addr.s_addr = Address;
    Result.sin_port = Port;
    return Result;
}

static PSOCK_SHARED_INFO SharedOf(SOCKET Handle) { return GetSocketStructure(Handle)->SharedData; }
static VOID StartNotifications(VOID) { HOST_CHECK(SockCreateOrReferenceAsyncThread() && SockGetAsyncSelectHelperAfdHandle()); }

static SOCKET BoundSocket(VOID)
{
    SOCKET Socket = NewSocket();
    SOCKADDR_IN Name = Address4(0x0100007F, 0x5000);
    INT Error = NO_ERROR;

    HOST_CHECK(WSPBind(Socket, (SOCKADDR *)&Name, sizeof(Name), &Error) == 0);
    Forget();
    return Socket;
}
static SOCKET ListeningSocket(VOID)
{
    SOCKET Socket = BoundSocket();
    INT Error = NO_ERROR;

    HOST_CHECK(WSPListen(Socket, 5, &Error) == 0);
    Forget();
    return Socket;
}
static INT Connect(SOCKET Socket, PINT Error)
{
    SOCKADDR_IN Name = Address4(0x0100007F, PEER_PORT);

    return WSPConnect(Socket, (SOCKADDR *)&Name, sizeof(Name), NULL, NULL, NULL, NULL, Error);
}
static SOCKET ConnectedSocket(VOID)
{
    SOCKET Socket = NewSocket();
    INT Error = NO_ERROR;

    HOST_CHECK(Connect(Socket, &Error) == 0);
    Forget();
    return Socket;
}
static VOID Close(SOCKET Socket)
{
    INT Error = NO_ERROR;

    HOST_CHECK(WSPCloseSocket(Socket, &Error) == 0);
}

/* From here on no event can be created and the thread has none */
static VOID RunOutOfEvents(VOID)
{
    if (Sim.ThreadValue)
        Sim.ThreadFree(Sim.ThreadValue);
    Sim.ThreadValue = NULL;
    Sim.FailEvents = TRUE;
}

/* An overlapped transfer that the driver has kept ends */
static VOID EndTransfer(NTSTATUS Status, ULONG_PTR Moved)
{
    HOST_CHECK(Sim.Late.Iosb != NULL);
    if (!Sim.Late.Iosb)
        return;
    Sim.Late.Iosb->Status = Status;
    Sim.Late.Iosb->Information = Moved;
    CompleteCall(&Sim.Late);
    Sim.Late.Iosb = NULL;
}

/* Nothing of a case may be left but the event that the thread keeps */
static VOID NothingLeft(VOID)
{
    PVOID Thread = Sim.ThreadValue;

    HOST_CHECK_MSG(Open(EndpointHandle) == 0, "%u sockets are open", Open(EndpointHandle));
    HOST_CHECK_MSG(Open(EventHandle) == (Thread ? 1u : 0u), "%u events are open", Open(EventHandle));
    HOST_CHECK_MSG(Open(TdiHandle) == 0, "%u driver handles are open", Open(TdiHandle));
    HOST_CHECK_MSG(Open(ProcessHandle) == 0 && Open(SectionHandle) == 0, "handles are open");
    HOST_CHECK_MSG(Sim.Blocks == (Thread ? 1 : 0), "%d blocks are left", Sim.Blocks);
    HOST_CHECK_MSG(Sim.Contexts == 0, "%u helper contexts are left", Sim.Contexts);
    HOST_CHECK_MSG(!OpenViews(), "%u views are left", OpenViews());
    HOST_CHECK(!Sim.LockDepth);
}

static VOID Prepare(VOID)
{
    static const WSPUPCALLTABLE Empty;
    WSPUPCALLTABLE Table = Empty;
    static WSPPROC_TABLE Procedures;
    static WSPDATA Data;

    memset(&Sim, 0, sizeof(Sim));
    memset(&Helper, 0, sizeof(Helper));
    Helper.WSHNotify = HelperNotify;
    Helper.WSHGetSocketInformation = HelperGet;
    Helper.WSHSetSocketInformation = HelperSet;
    Helper.WSHGetSockaddrType = HelperType;
    Helper.WSHGetWildcardSockaddr = HelperWildcard;
    Helper.WSHIoctl = HelperIoctl;
    Helper.WSHAddressToString = HelperToString;
    Helper.WSHStringToAddress = HelperToAddress;
    memset(&TcpInfo, 0, sizeof(TcpInfo));
    TcpInfo.dwCatalogEntryId = 1001;
    TcpInfo.iAddressFamily = AF_INET;
    TcpInfo.iSocketType = SOCK_STREAM;
    TcpInfo.iProtocol = IPPROTO_TCP;
    Sim.Now = 5000000;
    SetAddress(AF_INET, "\x12\x34\x7f\0\0\1\0\0\0\0\0\0\0", 14);
    DllMain(NULL, DLL_PROCESS_ATTACH, NULL);
    Table.lpWPUModifyIFSHandle = ModifyHandle;
    Table.lpWPUPostMessage = PostNotice;
    HOST_CHECK(WSPStartup(MAKEWORD(2, 2), &Data, &TcpInfo, Table, &Procedures) == 0);
}

/* A case runs in a process of its own: one that crashes counts as a failure and the others still run */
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
