/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The SMB engine's operations against a scripted server that answers, stays silent or goes away while they wait
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <string.h>
#define _strdup strdup
#define _strnicmp strncasecmp
#define _vsnprintf(...) 0
#include <stdlib.h>
#include <windef.h>
#include <winbase.h>

static PWSTR HostDuplicate(PCWSTR Text)
{
    size_t Bytes = (wcslen(Text) + 1) * sizeof(WCHAR);
    PWSTR Copy = malloc(Bytes);

    return Copy != NULL ? memcpy(Copy, Text, Bytes) : NULL;
}
#define _wcsdup HostDuplicate

static ULONG Compares;
int CountedCompare(const char *First, const char *Second) { Compares++; return strcasecmp(First, Second); }
#define _stricmp CountedCompare

#include "base/services/smbc/engine.c"
#include "base/services/smbc/engine_write.c"
#include "base/services/smbc/engine_setinfo.c"
#include "base/services/smbc/engine_control.c"
#include "base/services/smbc/dfs.c"
#include "base/services/smbc/table.c"
#include "base/services/smbc/held.c"
#include "base/services/smbc/data.c"
#include "base/services/smbc/durable.c"
#include "base/services/smbc/locks.c"
#include "base/services/smbc/snapshot.c"
#include "base/services/smbc/names.c"
#include "base/services/smbc/connection.c"
#include "base/services/smbc/link.c"
#include "base/services/smbc/pipeline.c"
#include "base/services/smbc/readahead.c"
#include "base/services/smbc/status.c"
#include <hostcheck.h>

#define FILE_SIZE (1024 * 1024 + 100)
#define CHUNK     (64 * 1024)
/* a server that answers a read with fewer bytes than were asked for and than the file has */
static ULONG ReadMost = 0xFFFFFFFF, ReadFails, ReadTakes;
static ULONGLONG FileNow = FILE_SIZE;

typedef enum { TreeConnect, Create, Close, Read, Write, Directory, Query, Cancel, Notify, Other, LeaseAnswer, Control, Echo, Commands } COMMAND;

struct smb2_pdu
{
    struct smb2_pdu *Next;
    COMMAND Command;
    BOOL Sent;
    uint64_t Id, Target, Offset;
    uint32_t Tree, Length;
    uint8_t *Buffer;
    uint8_t Flags;
    smb2_file_id File;
    char Name[64];
    uint32_t Access, Share, LeaseState;
    BOOL Snapshot;
    ULONGLONG SnapshotTime;
    uint8_t Oplock, Class, LeaseKey[16];
    char Durable[5];
    UCHAR CreateGuid[16];
    uint64_t Claimed;
    uint32_t Disposition;
    ULONG LockCount;
    struct smb2_lock_element Locks[66];
    smb2_command_cb Callback;
    void *Context;
};

struct smb2_context
{
    struct smb2_pdu *Queue;
    uint32_t Tree, LastTree;
    void *Opaque;
    smb2_oplock_or_lease_break_cb Break;
    BOOL Lost;
    BOOL Dead;                          /* the server knows nothing of this connection any more */
};

typedef struct { BOOL Set; } EVENT;
typedef struct { LPTHREAD_START_ROUTINE Start; PVOID Context; } READER;

static EVENT Events[64];
static READER Readers[64];
static ULONG ReaderCount, EventCount, Contexts, Pdus, Sent[Commands], LocksHeld, Workers;
static uint64_t NextId = 1, NextFile = 1;
static uint32_t NextTree;
static int Answers[Commands];
static BOOL Silent[Commands];
#define SHARE_ALL (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)
static ULONGLONG Writer(const char *Path);
static void Keeping(void);
static void StopKeeping(void);
static ULONG RunOthers(void);
static NTSTATUS WriteTo(ULONGLONG Handle, PULONG Written);
static BOOL ClosesLast;                 /* the server works on what comes after a CLOSE first, and the file is still open then */
static ULONG InTheWay;
static VOID (*Meanwhile)(VOID);
static VOID (*Answered)(VOID);         /* runs between an answer and the thread that waits for it */
static VOID (*DirectoryAnswer)(struct smb2_pdu *Pdu, struct smb2_query_directory_reply *Reply);
static UCHAR QueryAnswer[40], QueryType, QueryClass;
static ULONGLONG Clock = 1;
static ULONG Quiet, Expired;

/* what the scripted server does with leases and names; all of it is off unless a test turns it on */
static uint16_t Dialect = SMB2_VERSION_0202;
static uint32_t LeaseOffer, CreateAction = FILE_OPENED, CreateAttributes;
static BOOL LeaseRefused;
static const char *const *Files;        /* the files that exist, or NULL for every one */
static char Journal[4096];              /* the commands in the order the server saw them */
static struct smb2_pdu Asked;           /* the last CREATE */
static uint8_t LeaseContext[56 + 32];

/* a server that keeps the open files of a connection that was lost for the client that comes back (MS-SMB2 3.3.5.9.6,
 * 3.3.5.9.7, 3.3.5.9.10 and 3.3.5.9.12) */
static BOOL Keeps;
static struct { uint64_t Id, Volatile; UCHAR Guid[16], LeaseKey[16]; struct smb2_context *On; BOOL Used, Durable; LONG Locks; } Kept[32];
static ULONG Claims, Refused, OldFiles, Stopped;
static ULONG LockRequests, ClosesBeforeLock;
static struct smb2_pdu Locking;         /* the last LOCK */

/* the reply to a CREATE that a link stops, and to a control request */
static struct smb2_error_reply LinkReply;
static struct smb2_ioctl_request ControlRequest;
static BOOL RemoteAllowed, LocalAllowed;

/* what the server of a namespace answers */
static UCHAR Referral[512];
static ULONG ReferralLength;
static BOOL IsDfs;
static ULONG DfsNames;

/* ---- the system ---- */

LSTATUS WINAPI RegOpenKeyExW(HKEY Root, LPCWSTR SubKey, DWORD Options, REGSAM Access, PHKEY Key)
{
    HOST_CHECK(Root == HKEY_LOCAL_MACHINE);
    *Key = (HKEY)&LinkReply;
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    BOOL Remote = wcscmp(Name, L"SymlinkRemoteToRemoteEvaluation") == 0;

    HOST_CHECK((Remote || wcscmp(Name, L"SymlinkRemoteToLocalEvaluation") == 0) && *Size == sizeof(DWORD));
    *Type = REG_DWORD;
    *(DWORD *)Data = Remote ? RemoteAllowed : LocalAllowed;
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegCloseKey(HKEY Key)
{
    HOST_CHECK(Key == (HKEY)&LinkReply);
    return ERROR_SUCCESS;
}

VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Lock) { RtlZeroMemory(Lock, sizeof(*Lock)); }
VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Lock) { HOST_CHECK(Lock->RecursionCount == 0); }
DWORD WINAPI GetCurrentThreadId(VOID) { return 7; }

static VOID PathWatch(LPCRITICAL_SECTION Lock, BOOL Entered);

VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Lock)
{
    PathWatch(Lock, TRUE);
    Lock->OwningThread = (HANDLE)7;
    if (Lock->RecursionCount++ == 0)
        LocksHeld++;
}

VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Lock)
{
    HOST_CHECK(Lock->RecursionCount > 0);
    PathWatch(Lock, FALSE);
    if (--Lock->RecursionCount == 0)
    {
        Lock->OwningThread = NULL;
        LocksHeld--;
    }
}

HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Security, BOOL Manual, BOOL Set, LPCWSTR Name)
{
    ULONG i = 0;

    while (i < ARRAYSIZE(Events) - 1 && Events[i].Set != 0)
        i++;
    HOST_CHECK(i < ARRAYSIZE(Events) - 1);
    Events[i].Set = 2 + Set;
    EventCount++;
    return &Events[i];
}

BOOL WINAPI SetEvent(HANDLE Event)
{
    HOST_CHECK(((EVENT *)Event)->Set != 0);
    ((EVENT *)Event)->Set = 3;
    return TRUE;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    if (Handle == (HANDLE)Readers)
        return TRUE;
    HOST_CHECK(((EVENT *)Handle)->Set != 0);
    ((EVENT *)Handle)->Set = 0;
    EventCount--;
    return TRUE;
}

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES Security, SIZE_T Stack, LPTHREAD_START_ROUTINE Start, PVOID Context,
                           DWORD Flags, PDWORD Id)
{
    HOST_CHECK(ReaderCount < ARRAYSIZE(Readers));
    Readers[ReaderCount].Start = Start;
    Readers[ReaderCount++].Context = Context;
    return (HANDLE)Readers;
}

VOID SmbcWorkerEnter(VOID) { Workers++; }
VOID SmbcWorkerLeave(VOID) { Workers--; }

RPC_STATUS RPC_ENTRY UuidCreate(UUID *Uuid)
{
    static ULONG Count;

    RtlFillMemory(Uuid, sizeof(*Uuid), 0x5A);
    Uuid->Data1 = ++Count;
    return RPC_S_OK;
}
VOID WINAPI InitializeConditionVariable(PCONDITION_VARIABLE Variable) { }
VOID WINAPI WakeAllConditionVariable(PCONDITION_VARIABLE Variable) { }
ULONGLONG WINAPI GetTickCount64(VOID) { return Clock; }
DWORD WINAPI GetTickCount(VOID) { return (DWORD)Clock; }
PSTR WINAPI lstrcpynA(PSTR Target, PCSTR Source, int Length) { snprintf(Target, Length, "%s", Source); return Target; }
VOID SmbcLogOpen(VOID) { }
VOID SmbcLogClose(VOID) { }
VOID SmbcLog(const char *Format, ...) { }

INT WINAPI MultiByteToWideChar(UINT Page, DWORD Flags, LPCSTR Text, INT Length, LPWSTR Buffer, INT Size)
{
    INT i;

    HOST_CHECK(Page == CP_UTF8 && Length == -1);
    for (i = 0; i < Size; i++)
        if ((Buffer[i] = (UCHAR)Text[i]) == 0)
            return i + 1;
    return 0;
}

INT WINAPI WideCharToMultiByte(UINT Page, DWORD Flags, LPCWSTR Text, INT Length, LPSTR Buffer, INT Size, LPCSTR Default,
                               LPBOOL Used)
{
    INT i;

    for (i = 0; i < Length && i < Size; i++)
        Buffer[i] = (char)Text[i];
    return Length;
}

VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock) { HOST_CHECK(Lock->Ptr == NULL); Lock->Ptr = Lock; }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { HOST_CHECK(Lock->Ptr == Lock); Lock->Ptr = NULL; }

static PSMBC_CALL Current;
PSMBC_CALL SmbcCallCurrent(VOID) { return Current; }

SOCKET WSAAPI socket(int Family, int Type, int Protocol) { return 9; }
int WSAAPI bind(SOCKET Socket, const struct sockaddr *Address, int Length) { return 0; }
int WSAAPI connect(SOCKET Socket, const struct sockaddr *Address, int Length) { return 0; }
int WSAAPI getsockname(SOCKET Socket, struct sockaddr *Address, int *Length) { return 0; }
int WSAAPI ioctlsocket(SOCKET Socket, LONG Command, u_long *Argument) { return 0; }
static BOOL OldOpen, OldAtLogon;       /* the socket of a lost connection */
int WSAAPI closesocket(SOCKET Socket) { if (Socket == 5) OldOpen = FALSE; return 0; }
int WSAAPI send(SOCKET Socket, const char *Buffer, int Length, int Flags) { return Length; }
int WSAAPI recv(SOCKET Socket, char *Buffer, int Length, int Flags) { return -1; }
int WSAAPI WSAGetLastError(VOID) { return 0; }

/* a new connection to the server, which takes it, or is out of reach */
static BOOL OutOfReach;
static ULONG Knocks;
static VOID (*Knocked)(VOID);
int WSAAPI getpeername(SOCKET Socket, struct sockaddr *Address, int *Length)
{
    HOST_CHECK(Socket == 5);
    Address->sa_family = AF_INET;
    *Length = sizeof(struct sockaddr_in);
    return 0;
}

int WSAAPI getsockopt(SOCKET Socket, int Level, int Name, char *Value, int *Length)
{
    HOST_CHECK(Level == SOL_SOCKET && Name == SO_ERROR && *Length == sizeof(int));
    *(int *)Value = 0;
    return 0;
}

int WSAAPI WSAPoll(LPWSAPOLLFD Fds, ULONG Count, INT Timeout)
{
    HOST_CHECK(LocksHeld == 0);
    if (Count == 1)
    {
        VOID (*Now)(VOID) = Knocked;

        Knocks++;
        Knocked = NULL;
        if (Now != NULL)
            Now();
        if (OutOfReach)
            Clock += Timeout;
        Fds[0].revents = OutOfReach ? 0 : POLLOUT;
        return !OutOfReach;
    }
    if (Quiet)
        return Quiet-- == 2 ? 0 : SOCKET_ERROR;
    Fds[0].revents = POLLIN;
    return 1;
}

/* ---- the server ---- */

/* The leases of the server. A file that this client has open under one key loses the lease when it is opened under another
 * (MS-SMB2 3.3.5.9.8), and a key is over when the last CLOSE of its files is on the way. */
static struct { struct smb2_pdu *Create; uint64_t File; char Name[64]; UCHAR Key[16]; BOOL Open, Closing; } Leased[256];
static ULONG LeasedCount, OwnBreaks, OldKeys;

static void LeaseAsked(struct smb2_pdu *Pdu)
{
    BOOL Known = FALSE, Lives = FALSE;
    ULONG i;

    if (Pdu->LeaseState == 0 || Pdu->Durable[3] == 'C' || LeasedCount == ARRAYSIZE(Leased))
        return;
    for (i = 0; i < LeasedCount; i++)
    {
        BOOL Same = memcmp(Leased[i].Key, Pdu->LeaseKey, 16) == 0;

        OwnBreaks += !Same && Leased[i].Open && strcasecmp(Leased[i].Name, Pdu->Name) == 0;
        Known |= Same;
        Lives |= Same && Leased[i].Open && !Leased[i].Closing;
    }
    OldKeys += Known && !Lives;
    Leased[LeasedCount].Create = Pdu;
    Leased[LeasedCount].Open = TRUE;
    Leased[LeasedCount].Closing = FALSE;
    memcpy(Leased[LeasedCount].Key, Pdu->LeaseKey, 16);
    strcpy(Leased[LeasedCount++].Name, Pdu->Name);
}

static void LeaseAnswered(struct smb2_pdu *Pdu, int Status, const uint8_t *File)
{
    ULONG i;

    for (i = 0; i < LeasedCount; i++)
        if (Leased[i].Create == Pdu)
        {
            Leased[i].Create = NULL;
            Leased[i].Open = Status == 0;
            if (Status == 0)
                memcpy(&Leased[i].File, File, 8);
        }
}

static void LeaseClosing(const uint8_t *File, BOOL Closed)
{
    ULONG i;

    for (i = 0; i < LeasedCount; i++)
        if (Leased[i].Create == NULL && Leased[i].Open && memcmp(&Leased[i].File, File, 8) == 0)
        {
            Leased[i].Closing = TRUE;
            Leased[i].Open = !Closed;
        }
}

static struct smb2_context *Server;

static uint8_t Content(uint64_t Offset) { return (uint8_t)(Offset * 31 + (Offset >> 12)); }

static void Finish(struct smb2_context *Ctx, struct smb2_pdu *Pdu, int Status, void *Reply)
{
    struct smb2_pdu **Link = &Ctx->Queue;

    while (*Link != Pdu)
        Link = &(*Link)->Next;
    *Link = Pdu->Next;
    if (Pdu->Callback != NULL)
        Pdu->Callback(Ctx, Status, Reply, Pdu->Context);
    free(Pdu);
    Pdus--;
}

static LONG KeptFind(struct smb2_context *Ctx, const smb2_file_id File)
{
    LONG i;

    for (i = 0; i < ARRAYSIZE(Kept); i++)
        if (Kept[i].Used && Kept[i].On == Ctx && memcmp(File, &Kept[i].Id, 8) == 0 && memcmp(File + 8, &Kept[i].Volatile, 8) == 0)
            return i;
    return -1;
}

static int KeptCreate(struct smb2_context *Ctx, struct smb2_pdu *Pdu, struct smb2_create_reply *Reply)
{
    BOOL Claim = Pdu->Durable[3] == 'C';
    LONG i;

    for (i = 0; i < ARRAYSIZE(Kept); i++)
        if (!Claim ? !Kept[i].Used : Kept[i].Used && Kept[i].Durable && Kept[i].On == NULL && Kept[i].Id == Pdu->Claimed &&
            memcmp(Kept[i].Guid, Pdu->CreateGuid, 16) == 0 && memcmp(Kept[i].LeaseKey, Pdu->LeaseKey, 16) == 0)
            break;
    Claims += Claim;
    if (i == ARRAYSIZE(Kept))
    {
        HOST_CHECK(Claim);
        Refused++;
        return (int)SMBC_STATUS_OBJECT_NAME_NOT_FOUND;
    }
    /* what Samba does when it is asked for a file with byte-range locks */
    if (Claim && Kept[i].Locks != 0)
    {
        Stopped++;
        return (int)SMBC_STATUS_OBJECT_NAME_NOT_FOUND;
    }
    if (!Claim)
        Kept[i].Locks = 0;
    Kept[i].Used = TRUE;
    Kept[i].On = Ctx;
    Kept[i].Volatile = NextFile++;
    if (!Claim)
    {
        Kept[i].Id = Kept[i].Volatile;
        Kept[i].Durable = Pdu->Durable[0] != 0 && (Pdu->LeaseState & LeaseOffer & SMB2_LEASE_HANDLE_CACHING) != 0;
        memcpy(Kept[i].Guid, Pdu->CreateGuid, 16);
        memcpy(Kept[i].LeaseKey, Pdu->LeaseKey, 16);
        if (Kept[i].Durable)
        {
            LeaseContext[0] = 56;
            LeaseContext[56 + 4] = 16;
            LeaseContext[56 + 6] = 4;
            LeaseContext[56 + 10] = 24;
            LeaseContext[56 + 12] = 8;
            memcpy(LeaseContext + 56 + 16, Pdu->Durable, 4);
            Reply->create_context_length = sizeof(LeaseContext);
        }
    }
    memcpy(Reply->file_id, &Kept[i].Id, 8);
    memcpy(Reply->file_id + 8, &Kept[i].Volatile, 8);
    return 0;
}

/* the server answers the oldest command it is not silent about */
static BOOL Answer(struct smb2_context *Ctx)
{
    union
    {
        struct smb2_create_reply Create;
        struct smb2_read_reply Read;
        struct smb2_write_reply Write;
        struct smb2_query_directory_reply Directory;
        struct smb2_query_info_reply Query;
        struct smb2_ioctl_reply Control;
        struct smb2_tree_connect_reply Tree;
    } Reply;
    struct smb2_pdu *Pdu, *Target;
    int Status;
    uint32_t i;

    if (Ctx->Dead)
        return FALSE;
    for (Pdu = Ctx->Queue; Pdu != NULL && (!Pdu->Sent || Silent[Pdu->Command]); Pdu = Pdu->Next)
        ;
    if (Pdu == NULL)
        return FALSE;
    if (ClosesLast && Pdu->Command == Close)
    {
        for (Target = Pdu->Next; Target != NULL && (!Target->Sent || (Target->Command != Other &&
                                                            (Target->Command != Create || Target->Share == SHARE_ALL)));
             Target = Target->Next)
            ;
        if (Target != NULL)
        {
            Pdu = Target;
            Answers[Pdu->Command] = (int)0xC0000043;
            InTheWay++;
        }
    }
    RtlZeroMemory(&Reply, sizeof(Reply));
    Status = Answers[Pdu->Command];
    Answers[Pdu->Command] = 0;
    if (Pdu->Command == Close)
        LeaseClosing(Pdu->File, TRUE);
    if (Keeps && Status == 0 && (Pdu->Command == Read || Pdu->Command == Write || Pdu->Command == Query ||
                                 Pdu->Command == Close || Pdu->Command == Other))
    {
        LONG File = KeptFind(Ctx, Pdu->File);

        if (File < 0)
        {
            Status = (int)SMBC_STATUS_FILE_CLOSED;
            OldFiles++;
        }
        else if (Pdu->Command == Close)
            Kept[File].Used = FALSE;
        for (i = 0; File >= 0 && i < Pdu->LockCount; i++)
            Kept[File].Locks += Pdu->Locks[i].flags & SMB2_LOCK_FLAG_UNLOCK ? -1 : 1;
    }
    EnterCriticalSection(&CONTAINING_RECORD(g_Sessions.Flink, SMBC_SESSION, Link)->Lock);
    if (Ctx->Opaque != NULL)
        CONTAINING_RECORD(g_Sessions.Flink, SMBC_SESSION, Link)->ReceivedAt = Clock;
    switch (Pdu->Command)
    {
    case Cancel:
        for (Target = Ctx->Queue; Target != NULL && Target->Id != Pdu->Target; Target = Target->Next)
            ;
        Finish(Ctx, Pdu, 0, NULL);
        if (Target != NULL)
            Finish(Ctx, Target, (int)0xC0000120, NULL);
        break;
    case TreeConnect:
        if (Status == 0)
            Ctx->LastTree = ++NextTree;
        Reply.Tree.capabilities = IsDfs ? SMB2_SHARE_CAP_DFS : 0;
        Finish(Ctx, Pdu, Status, Status == 0 ? &Reply : NULL);
        break;
    case Create:
        Reply.Create.end_of_file = Reply.Create.allocation_size = FILE_SIZE;
        Reply.Create.create_action = CreateAction;
        Reply.Create.file_attributes = CreateAttributes;
        if (Pdu->Oplock == SMB2_OPLOCK_LEVEL_LEASE && LeaseRefused && Status == 0)
            Status = (int)SMBC_STATUS_INVALID_PARAMETER;
        if (Pdu->Oplock == SMB2_OPLOCK_LEVEL_LEASE && LeaseOffer != 0)
        {
            Reply.Create.oplock_level = SMB2_OPLOCK_LEVEL_LEASE;
            RtlZeroMemory(LeaseContext, sizeof(LeaseContext));
            LeaseContext[4] = 16;
            LeaseContext[6] = 4;
            LeaseContext[10] = 24;
            LeaseContext[12] = 32;
            memcpy(LeaseContext + 16, "RqLs", 4);
            memcpy(LeaseContext + 24, Pdu->LeaseKey, 16);
            LeaseContext[40] = (uint8_t)(LeaseOffer & Pdu->LeaseState);
            Reply.Create.create_context = LeaseContext;
            Reply.Create.create_context_length = 56;
        }
        if (Files != NULL && Status == 0 && Pdu->Name[0] != 0)
        {
            for (i = 0; Files[i] != NULL && strcasecmp(Files[i], Pdu->Name) != 0; i++)
                ;
            if (Files[i] == NULL)
                Status = (int)SMBC_STATUS_OBJECT_NAME_NOT_FOUND;
        }
        memcpy(Reply.Create.file_id, &NextFile, sizeof(NextFile));
        NextFile++;
        if (Keeps && Status == 0)
            Status = KeptCreate(Ctx, Pdu, &Reply.Create);
        LeaseAnswered(Pdu, Status, Reply.Create.file_id);
        Finish(Ctx, Pdu, Status, Status == 0 ? (void *)&Reply : Status == (int)SMBC_STATUS_STOPPED_ON_SYMLINK ? &LinkReply : NULL);
        break;
    case Read:
        Clock += ReadTakes;
        if (Status == 0 && Pdu->Offset >= FileNow)
            Status = (int)SMBC_STATUS_END_OF_FILE;
        if (ReadFails != 0 && --ReadFails == 0)
            Status = (int)SMBC_STATUS_FILE_LOCK_CONFLICT;
        if (Status == 0 || Status == (int)SMBC_STATUS_BUFFER_OVERFLOW)
        {
            Reply.Read.data_length = (uint32_t)min(min(Pdu->Length, ReadMost), FileNow - Pdu->Offset);
            for (i = 0; i < Reply.Read.data_length; i++)
                Pdu->Buffer[i] = Content(Pdu->Offset + i);
        }
        Finish(Ctx, Pdu, Status, Status == 0 || Status == (int)SMBC_STATUS_BUFFER_OVERFLOW ? &Reply : NULL);
        break;
    case Write:
        Reply.Write.count = Pdu->Length;
        Finish(Ctx, Pdu, Status, Status == 0 ? &Reply : NULL);
        break;
    case Directory:
        if (Status == 0)
            DirectoryAnswer(Pdu, &Reply.Directory);
        Finish(Ctx, Pdu, Status, Status == 0 ? &Reply : NULL);
        break;
    case Query:
        Reply.Query.output_buffer = QueryAnswer;
        Reply.Query.output_buffer_length = min(Pdu->Length, sizeof(QueryAnswer));
        Finish(Ctx, Pdu, Status, Status == 0 ? &Reply : NULL);
        break;
    case Control:
        Reply.Control.output = ReferralLength != 0 ? Referral : QueryAnswer;
        Reply.Control.output_count = min(Pdu->Length, ReferralLength != 0 ? ReferralLength : sizeof(QueryAnswer));
        Finish(Ctx, Pdu, Status, Status == 0 || Status == (int)SMBC_STATUS_BUFFER_OVERFLOW ? &Reply : NULL);
        break;
    case Notify:
        Reply.Directory.output_buffer = QueryAnswer;
        Reply.Directory.output_buffer_length = 24;
        Finish(Ctx, Pdu, Status, Status == 0 ? &Reply : NULL);
        break;
    default:
        Finish(Ctx, Pdu, Status, NULL);
        break;
    }
    LeaveCriticalSection(&CONTAINING_RECORD(g_Sessions.Flink, SMBC_SESSION, Link)->Lock);
    return TRUE;
}

static VOID RunMeanwhile(VOID)
{
    VOID (*Now)(VOID) = Meanwhile;

    PSMBC_CALL Waiting = Current;

    /* what happens meanwhile happens in other threads */
    Meanwhile = NULL;
    Current = NULL;
    if (Now != NULL)
        Now();
    Current = Waiting;
}

static DWORD Waited;

DWORD WINAPI WaitForSingleObject(HANDLE Event, DWORD Timeout)
{
    HOST_CHECK(LocksHeld == 0);
    HOST_CHECK(Timeout != 0);
    Waited = Timeout;
    RunMeanwhile();
    while (((EVENT *)Event)->Set != 3 && Server != NULL && Answer(Server))
        ;
    if (((EVENT *)Event)->Set == 3)
    {
        VOID (*Now)(VOID) = Answered;
        PSMBC_CALL Waiting = Current;

        Answered = NULL;
        Current = NULL;
        if (Now != NULL)
            Now();
        Current = Waiting;
        return WAIT_OBJECT_0;
    }
    if (Timeout == INFINITE)
    {
        HOST_CHECK_MSG(FALSE, "a wait without an end");
        exit(1);
    }
    Clock += Timeout;
    return WAIT_TIMEOUT;
}

/* how long the connection takes for an answer, and what is left of it */
static ULONG AnswerMs, AnswerLeft;
static ULONG Pauses;                    /* waits of a second */

BOOL WINAPI SleepConditionVariableCS(PCONDITION_VARIABLE Variable, PCRITICAL_SECTION Lock, DWORD Timeout)
{
    BOOL Moved;

    Pauses += Timeout == 1000;
    if (AnswerLeft == 0)
        AnswerLeft = AnswerMs;
    Clock += min(AnswerLeft, Timeout);
    AnswerLeft -= min(AnswerLeft, Timeout);
    if (AnswerLeft != 0)
        return FALSE;
    LeaveCriticalSection(Lock);
    HOST_CHECK(LocksHeld == 0);
    if (Server == NULL && Meanwhile == NULL)
        Clock += Timeout;
    RunMeanwhile();
    Moved = Server != NULL && Answer(Server);
    EnterCriticalSection(Lock);
    return Moved;
}

/* ---- the library ---- */

static struct smb2_pdu *Pdu(struct smb2_context *Ctx, COMMAND Command, const void *File, smb2_command_cb Callback, void *Context)
{
    struct smb2_pdu *New = calloc(1, sizeof(*New));

    New->Command = Command;
    New->Tree = Ctx->Tree;
    New->Callback = Callback;
    New->Context = Context;
    if (File != NULL)
        memcpy(New->File, File, sizeof(New->File));
    Pdus++;
    return New;
}

struct smb2_context *smb2_init_context(void)
{
    Contexts++;
    return Server = calloc(1, sizeof(*Server));
}

void smb2_destroy_context(struct smb2_context *Ctx)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Kept); i++)
        if (Kept[i].Used && Kept[i].On == Ctx)
        {
            Kept[i].On = NULL;
            Kept[i].Used = Kept[i].Durable;
        }
    while (Ctx->Queue != NULL)
        Finish(Ctx, Ctx->Queue, SMB2_STATUS_SHUTDOWN, NULL);
    if (Server == Ctx)
        Server = NULL;
    free(Ctx);
    Contexts--;
}

const char *smb2_get_error(struct smb2_context *Ctx) { return ""; }
t_socket smb2_get_fd(struct smb2_context *Ctx) { return 5; }
t_socket smb2_take_fd(struct smb2_context *Ctx) { HOST_CHECK(!OldOpen); OldOpen = TRUE; return 5; }
int smb2_which_events(struct smb2_context *Ctx) { return POLLIN; }
uint32_t smb2_get_max_read_size(struct smb2_context *Ctx) { return 1024 * 1024; }
int smb2_is_guest(struct smb2_context *Ctx) { return 0; }
void smb2_set_timeout(struct smb2_context *Ctx, int Seconds) { }
void smb2_set_sign(struct smb2_context *Ctx, int Sign) { }
void smb2_set_workstation(struct smb2_context *Ctx, const char *Name) { }
void smb2_set_user(struct smb2_context *Ctx, const char *Name) { }
void smb2_set_password(struct smb2_context *Ctx, const char *Password) { }
void smb2_set_domain(struct smb2_context *Ctx, const char *Domain) { }
int smb2_select_tree_id(struct smb2_context *Ctx, uint32_t Tree) { Ctx->Tree = Tree; return 0; }
void smb2_free_pdu(struct smb2_context *Ctx, struct smb2_pdu *Unsent) { free(Unsent); Pdus--; }
uint64_t smb2_get_pdu_message_id(struct smb2_context *Ctx, struct smb2_pdu *Queued) { return Queued->Id; }

static BOOL LogsOn;
static BOOL Dials, Arrives;             /* the connect goes out, and a computer takes it */
static DWORD ReachAsked;
int smb2_connect_share_async(struct smb2_context *Ctx, const char *Name, const char *Share, const char *User,
                             smb2_command_cb Callback, void *Context)
{
    OldAtLogon = OldOpen;
    return LogsOn || Dials ? 0 : -1;
}

int SmbcContextWait(struct smb2_context *Ctx, PSMBC_CB Cb, DWORD TimeoutMs)
{
    Cb->Reached = Arrives;
    ReachAsked = Cb->ReachMs;
    return LogsOn ? 0 : -1;
}
NTSTATUS SmbcContextStatus(struct smb2_context *Ctx, const SMBC_CB *Cb, int Status)
{
    return LogsOn ? SMBC_STATUS_SUCCESS : SMBC_STATUS_IO_TIMEOUT;
}

int smb2_get_tree_id_for_pdu(struct smb2_context *Ctx, struct smb2_pdu *Queued, uint32_t *Tree)
{
    *Tree = Ctx->LastTree;
    return 0;
}

void smb2_queue_pdu(struct smb2_context *Ctx, struct smb2_pdu *New)
{
    struct smb2_pdu **Link = &Ctx->Queue;

    while (*Link != NULL)
        Link = &(*Link)->Next;
    *Link = New;
    New->Id = NextId++;
}

int smb2_service_fd(struct smb2_context *Ctx, t_socket Fd, int Ready)
{
    struct smb2_pdu *Queued;

    if (Ctx->Lost)
        return -1;
    for (Queued = Ctx->Queue; Queued != NULL; Queued = Queued->Next)
        if (!Queued->Sent)
        {
            Queued->Sent = TRUE;
            Sent[Queued->Command]++;
            if (strlen(Journal) < sizeof(Journal) - 100)
                sprintf(Journal + strlen(Journal), "%s ", Queued->Command == Create ? Queued->Name :
                        Queued->Command == Close ? "-close" : Queued->Command == LeaseAnswer ? "-answer" :
                        Queued->Command == Directory ? "-list" : Queued->LockCount != 0 ? "-lock" :
                        Queued->Command == Write ? "-write" : "-other");
        }
    return 0;
}

struct smb2_pdu *smb2_cmd_tree_connect_async(struct smb2_context *Ctx, struct smb2_tree_connect_request *Request,
                                             smb2_command_cb Callback, void *Context)
{
    return Pdu(Ctx, TreeConnect, NULL, Callback, Context);
}

static UCHAR Descriptor[64];
static ULONG DescriptorLength;

/* the chain of create contexts (MS-SMB2 2.2.13.2): each starts at a multiple of 8, and the last names no next one */
static void ContextsPut(struct smb2_pdu *New, const uint8_t *Context, ULONG Left)
{
    ULONG Next, Length;

    DescriptorLength = 0;
    New->Durable[0] = 0;
    New->LeaseState = 0;
    New->Snapshot = FALSE;
    while (Left != 0)
    {
        Next = *(const ULONG *)Context;
        Length = *(const ULONG *)(Context + 12);
        HOST_CHECK(Left >= 24 && Next % 8 == 0 && Next < Left && (Next == 0 || Next >= 24 + Length) && 24 + Length <= Left);
        HOST_CHECK(Context[4] == 16 && Context[6] == 4 && Context[10] == 24);
        if (memcmp(Context + 16, "SecD", 4) == 0)
        {
            HOST_CHECK(DescriptorLength == 0 && Length <= sizeof(Descriptor));
            memcpy(Descriptor, Context + 24, DescriptorLength = Length);
        }
        else if (memcmp(Context + 16, "TWrp", 4) == 0)
        {
            HOST_CHECK(!New->Snapshot && Length == sizeof(New->SnapshotTime));
            New->Snapshot = TRUE;
            memcpy(&New->SnapshotTime, Context + 24, sizeof(New->SnapshotTime));
        }
        else if (memcmp(Context + 16, "DH", 2) == 0)
        {
            const uint8_t *Data = Context + 24;
            uint64_t Volatile;
            BOOL Second = Context[18] == '2', Claim = Context[19] == 'C';

            HOST_CHECK(New->Durable[0] == 0 && Second == (Dialect >= SMB2_VERSION_0300) && Dialect >= SMB2_VERSION_0210);
            HOST_CHECK(Length == (Second ? Claim ? 36 : 32 : 16));
            memcpy(New->Durable, Context + 16, 4);
            if (Claim)
            {
                memcpy(&New->Claimed, Data, 8);
                memcpy(&Volatile, Data + 8, 8);
                HOST_CHECK(Volatile == 0);
            }
            if (Second)
                memcpy(New->CreateGuid, Data + 16, 16);
        }
        else
        {
            HOST_CHECK(memcmp(Context + 16, "RqLs", 4) == 0 && Length == 32 && New->LeaseState == 0);
            memcpy(New->LeaseKey, Context + 24, 16);
            New->LeaseState = Context[40];
        }
        if (Next == 0)
            break;
        Context += Next;
        Left -= Next;
    }
}

struct smb2_pdu *smb2_cmd_create_async(struct smb2_context *Ctx, struct smb2_create_request *Request,
                                       smb2_command_cb Callback, void *Context)
{
    struct smb2_pdu *New = Pdu(Ctx, Create, NULL, Callback, Context);

    snprintf(New->Name, sizeof(New->Name), "%s", Request->name);
    New->Access = Request->desired_access;
    New->Share = Request->share_access;
    New->Oplock = Request->requested_oplock_level;
    New->Disposition = Request->create_disposition;
    ContextsPut(New, Request->create_context, Request->create_context_length);
    HOST_CHECK((New->Oplock == SMB2_OPLOCK_LEVEL_LEASE) == (New->LeaseState != 0));
    Asked = *New;
    LeaseAsked(New);
    return New;
}

struct smb2_pdu *smb2_cmd_close_async(struct smb2_context *Ctx, struct smb2_close_request *Request,
                                      smb2_command_cb Callback, void *Context)
{
    LeaseClosing(Request->file_id, FALSE);
    return Pdu(Ctx, Close, Request->file_id, Callback, Context);
}

struct smb2_pdu *smb2_cmd_read_async(struct smb2_context *Ctx, struct smb2_read_request *Request,
                                     smb2_command_cb Callback, void *Context)
{
    struct smb2_pdu *New = Pdu(Ctx, Read, Request->file_id, Callback, Context);

    New->Offset = Request->offset;
    New->Length = Request->length;
    New->Buffer = Request->buf;
    return New;
}

struct smb2_pdu *smb2_cmd_write_async(struct smb2_context *Ctx, struct smb2_write_request *Request, int Owned,
                                      smb2_command_cb Callback, void *Context)
{
    struct smb2_pdu *New = Pdu(Ctx, Write, Request->file_id, Callback, Context);

    New->Length = Request->length;
    return New;
}

struct smb2_pdu *smb2_cmd_query_directory_async(struct smb2_context *Ctx, struct smb2_query_directory_request *Request,
                                                smb2_command_cb Callback, void *Context)
{
    struct smb2_pdu *New = Pdu(Ctx, Directory, Request->file_id, Callback, Context);

    New->Flags = Request->flags;
    New->Class = Request->file_information_class;
    return New;
}

static ULONG QueryParts;

struct smb2_pdu *smb2_cmd_query_info_raw_async(struct smb2_context *Ctx, struct smb2_query_info_request *Request,
                                               smb2_command_cb Callback, void *Context)
{
    struct smb2_pdu *New = Pdu(Ctx, Query, Request->file_id, Callback, Context);

    New->Length = Request->output_buffer_length;
    QueryParts = Request->additional_information;
    QueryType = Request->info_type;
    QueryClass = Request->file_info_class;
    return New;
}

void smb2_pdu_set_dfs(struct smb2_pdu *Pdu)
{
    HOST_CHECK(Pdu->Command == Create && !Pdu->Sent);
    DfsNames++;
}

static WCHAR AskedPath[64];

struct smb2_pdu *smb2_cmd_ioctl_raw_async(struct smb2_context *Ctx, struct smb2_ioctl_request *Request,
                                          smb2_command_cb Callback, void *Context)
{
    struct smb2_pdu *New = Pdu(Ctx, Control, Request->file_id, Callback, Context);

    New->Length = Request->max_output_response;
    ControlRequest = *Request;
    if (Request->ctl_code == SMB2_FSCTL_DFS_GET_REFERRALS)
        memcpy(AskedPath, (PUCHAR)Request->input + 2, min(Request->input_count - 2, sizeof(AskedPath)));
    return New;
}

struct smb2_pdu *smb2_cmd_echo_async(struct smb2_context *Ctx, smb2_command_cb Callback, void *Context)
{
    return Pdu(Ctx, Echo, NULL, Callback, Context);
}

struct smb2_pdu *smb2_cmd_cancel_async(struct smb2_context *Ctx, uint64_t Id, smb2_command_cb Callback, void *Context)
{
    struct smb2_pdu *New = Pdu(Ctx, Cancel, NULL, Callback, Context);

    New->Target = Id;
    return New;
}

struct smb2_pdu *smb2_cmd_change_notify_async(struct smb2_context *Ctx, struct smb2_change_notify_request *Request,
                                              smb2_command_cb Callback, void *Context)
{
    HOST_CHECK(Request->completion_filter == 3 && Request->output_buffer_length == 100);
    return Pdu(Ctx, Notify, Request->file_id, Callback, Context);
}

static struct smb2_set_info_request SetRequest;

static WCHAR SetName[64];
static ULONG SetNameChars;

struct smb2_pdu *smb2_cmd_set_info_async(struct smb2_context *Ctx, struct smb2_set_info_request *Request,
                                         smb2_command_cb Callback, void *Context)
{
    SetRequest = *Request;
    SetNameChars = 0;
    if (Request->file_info_class == 10 || Request->file_info_class == 11)
    {
        SetNameChars = *(ULONG *)(Request->input_data + 16) / sizeof(WCHAR);
        HOST_CHECK(Request->buffer_length == 20 + SetNameChars * sizeof(WCHAR) && SetNameChars < ARRAYSIZE(SetName));
        memcpy(SetName, Request->input_data + 20, SetNameChars * sizeof(WCHAR));
    }
    return Pdu(Ctx, Other, Request->file_id, Callback, Context);
}

struct smb2_pdu *smb2_cmd_lock_async(struct smb2_context *Ctx, struct smb2_lock_request *Request, smb2_command_cb Callback,
                                     void *Context)
{
    struct smb2_pdu *New = Pdu(Ctx, Other, Request->file_id, Callback, Context);

    HOST_CHECK(Request->lock_count != 0 && Request->lock_count <= ARRAYSIZE(New->Locks));
    New->LockCount = Request->lock_count;
    memcpy(New->Locks, Request->locks, Request->lock_count * sizeof(New->Locks[0]));
    LockRequests++;
    ClosesBeforeLock = Sent[Close];
    Locking = *New;
    return New;
}

struct smb2_pdu *smb2_cmd_flush_async(struct smb2_context *Ctx, struct smb2_flush_request *Request,
                                      smb2_command_cb Callback, void *Context)
{
    return Pdu(Ctx, Other, Request->file_id, Callback, Context);
}

static UCHAR UsedGuid[16];
static uint64_t UsedPrevious;
const char *smb2_get_client_guid(struct smb2_context *Ctx) { return "a random client"; }
void smb2_set_client_guid(struct smb2_context *Ctx, const uint8_t Guid[16]) { memcpy(UsedGuid, Guid, 16); }
void smb2_set_previous_session_id(struct smb2_context *Ctx, uint64_t Id) { UsedPrevious = Id; }
int smb2_get_session_id(struct smb2_context *Ctx, uint64_t *Id) { *Id = 0x5E55; return 0; }

uint16_t smb2_get_dialect(struct smb2_context *Ctx) { return Dialect; }
static int Signed, Sealed;
int smb2_is_signed(struct smb2_context *Ctx) { return Signed; }
int smb2_is_sealed(struct smb2_context *Ctx) { return Sealed; }
uint32_t smb2_get_server_capabilities(struct smb2_context *Ctx) { return 0x4F; }
void smb2_set_opaque(struct smb2_context *Ctx, void *Opaque) { Ctx->Opaque = Opaque; }
void *smb2_get_opaque(struct smb2_context *Ctx) { return Ctx->Opaque; }
void smb2_set_oplock_or_lease_break_callback(struct smb2_context *Ctx, smb2_oplock_or_lease_break_cb Break) { Ctx->Break = Break; }

static struct smb2_lease_break_acknowledgement Acknowledged;

struct smb2_pdu *smb2_cmd_lease_break_async(struct smb2_context *Ctx, struct smb2_lease_break_acknowledgement *Request,
                                            smb2_command_cb Callback, void *Context)
{
    Acknowledged = *Request;
    return Pdu(Ctx, LeaseAnswer, NULL, Callback, Context);
}

static smb2_traffic_cb Traffic;
void smb2_set_traffic_callback(struct smb2_context *Ctx, smb2_traffic_cb Callback) { Traffic = Callback; }

void smb2_set_passthrough(struct smb2_context *Ctx, int Passthrough) { }

/* ---- the logon ---- */

static NTSTATUS ConnectStatus;
static ULONGLONG BackAt;              /* the server is in reach again from here on */
static ULONG Connects;
static PCWSTR DeadServer;

NTSTATUS SmbcLogonConnect(PSMBC_SESSION Session, const SMBC_CRED_RECORD *Offered, DWORD WaitMs)
{
    HOST_CHECK(!Session->Connected && LocksHeld == 1);
    Connects++;
    if (BackAt != 0 && Clock >= BackAt)
        ConnectStatus = SMBC_STATUS_SUCCESS;
    if (ConnectStatus != SMBC_STATUS_SUCCESS)
        return ConnectStatus;
    if (DeadServer != NULL && wcscmp(Session->Server, DeadServer) == 0)
        return (NTSTATUS)SMBC_STATUS_BAD_NETWORK_PATH;
    Session->Ctx = smb2_init_context();
    Session->MaxReadSize = smb2_get_max_read_size(Session->Ctx);
    return SmbcConnectionStart(Session);
}

/* the servers that were lent an account, and its user */
static char Lent[128];
static const LUID Luid = { 5, 0 };
VOID SmbcLogonLend(PCWSTR Server, const LUID *LogonId, const SMBC_CRED_RECORD *Account)
{
    size_t Used = strlen(Lent);

    HOST_CHECK(LocksHeld == 0 && LogonId->LowPart == Luid.LowPart);
    snprintf(Lent + Used, sizeof(Lent) - Used, "%c%u:%s ", (char)Server[0], (unsigned)wcslen(Server), Account->User);
}

static ULONG Arrived;
VOID SmbcLogonArrived(PSMBC_SESSION Session) { HOST_CHECK(LocksHeld == 1); Arrived++; }

BOOL SmbcLogonExpire(PSMBC_SESSION Session)
{
    HOST_CHECK(LocksHeld == 1);
    HOST_CHECK(Session->Commands == 0 && Session->OpenCount == 0 && Session->UsedAt == Clock);
    Expired++;
    SmbcConnectionDrop(Session, "nobody uses it");
    return TRUE;
}

/* ---- the driver ---- */

static struct { SMB2_UPCALL_HEADER Header; WCHAR Text[400]; } Record;
static PSMB2_UPCALL_HEADER const Upcall = &Record.Header;

static void Region(SMB2_REGION *Place, PULONG Used, const char *Text)
{
    Place->Offset = FIELD_OFFSET(__typeof__(Record), Text) + *Used * sizeof(WCHAR);
    Place->Length = (ULONG)strlen(Text) * sizeof(WCHAR);
    while (*Text != 0)
        Record.Text[(*Used)++] = *Text++;
}

static ULONG Drive;

static NTSTATUS Open(const char *Name, const char *Share, const char *Path, ULONGLONG *Handle)
{
    SMB2_CREATE_PARAMS Params = { FILE_READ_DATA };
    SMB2_CREATE_RESULT Result;
    NTSTATUS Status;
    ULONG Used = 0, Length, Before = Arrived;

    Params.Drive = Drive;
    RtlZeroMemory(&Record, sizeof(Record));
    Record.Header.LogonId = Luid;
    Region(&Record.Header.Server, &Used, Name);
    Region(&Record.Header.Share, &Used, Share);
    Region(&Record.Header.Path, &Used, Path);
    Status = SmbcEngineCreate(Upcall, &Params, (PUCHAR)&Result, sizeof(Result), &Length);
    HOST_CHECK(Arrived > Before);
    HOST_CHECK((Status == SMBC_STATUS_SUCCESS) == (Result.Handle != 0) && Length == (Status == SMBC_STATUS_SUCCESS ? sizeof(Result) : 0));
    *Handle = Result.Handle;
    return Status;
}

static NTSTATUS CloseHandleOf(ULONGLONG Handle)
{
    SMB2_UPCALL_HEADER Header = { 0 };

    Header.Handle = Handle;
    return SmbcEngineClose(&Header);
}

static ULONGLONG First, Second;
static UCHAR Buffers[2][CHUNK];

static NTSTATUS ReadAt(ULONGLONG Handle, ULONGLONG Offset, ULONG Length, PULONG Returned)
{
    SMB2_UPCALL_HEADER Header = { 0 };
    SMB2_READ_PARAMS Params = { { { 0 } } };
    PUCHAR Data = Buffers[Handle == Second];
    NTSTATUS Status;
    ULONG i;

    Header.Handle = Handle;
    Params.ByteOffset.QuadPart = Offset;
    Params.Length = Length;
    RtlFillMemory(Data, CHUNK, 0xEE);
    Status = SmbcEngineRead(&Header, &Params, Data, CHUNK, Returned);
    if (Status == SMBC_STATUS_SUCCESS)
    {
        for (i = 0; i < *Returned && Data[i] == Content(Offset + i); i++)
            ;
        HOST_CHECK_MSG(i == *Returned, "byte %u at %llu", i, (unsigned long long)Offset);
    }
    return Status;
}

static ULONG Outstanding(VOID)
{
    struct smb2_pdu *Queued;
    ULONG Count = 0;

    for (Queued = Server != NULL ? Server->Queue : NULL; Queued != NULL; Queued = Queued->Next)
        Count++;
    return Count;
}

static void DropAll(const char *Why)
{
    PSMBC_SESSION *Sessions;
    ULONG Count = SmbcSessionsSnapshot(&Sessions), i;

    for (i = 0; i < Count; i++)
    {
        EnterCriticalSection(&Sessions[i]->Lock);
        SmbcConnectionDrop(Sessions[i], Why);
        LeaveCriticalSection(&Sessions[i]->Lock);
        SmbcSessionRelease(Sessions[i]);
    }
    free(Sessions);
}

static void RunReaders(void)
{
    ULONG i;

    for (i = 0; i < ReaderCount; i++)
        Readers[i].Start(Readers[i].Context);
    ReaderCount = 0;
}

static VOID InReachAgain(VOID)
{
    ConnectStatus = SMBC_STATUS_SUCCESS;
    Clock += SMBC_RETRY_MAX_MS;
}

static void Start(void)
{
    RtlZeroMemory(Answers, sizeof(Answers));
    RtlZeroMemory(Silent, sizeof(Silent));
    ClosesLast = FALSE;
    InTheWay = 0;
    RtlZeroMemory(Sent, sizeof(Sent));
    ConnectStatus = SMBC_STATUS_SUCCESS;
    Meanwhile = Answered = NULL;
    Dialect = SMB2_VERSION_0202;
    LeaseOffer = 0;
    LeaseRefused = FALSE;
    CreateAction = FILE_OPENED;
    CreateAttributes = 0;
    Files = NULL;
    Keeps = FALSE;
    RtlZeroMemory(Kept, sizeof(Kept));
    Claims = Refused = OldFiles = Stopped = LockRequests = 0;
    LeasedCount = OwnBreaks = OldKeys = 0;
    IsDfs = FALSE;
    ReferralLength = DfsNames = 0;
    Journal[0] = 0;
    g_Stopping = FALSE;
    SmbcTablesStart();
}

/* nothing that a test made is left behind */
static ULONG Windows(void)
{
    PLIST_ENTRY Session, Pipe;
    ULONG Count = 0;

    for (Session = g_Sessions.Flink; Session != NULL && Session != &g_Sessions; Session = Session->Flink)
    {
        PLIST_ENTRY Head = &CONTAINING_RECORD(Session, SMBC_SESSION, Link)->ReadAheads;

        for (Pipe = Head->Flink; Pipe != Head; Pipe = Pipe->Flink)
            Count++;
    }
    return Count;
}

static void Stop(void)
{
    g_Stopping = TRUE;
    DropAll("the test ends");
    RunReaders();
    SmbcTablesStop();
    HOST_CHECK_MSG(Contexts == 0 && Pdus == 0 && EventCount == 0 && Workers == 0 && LocksHeld == 0 && Windows() == 0,
                   "contexts %u commands %u events %u workers %u locks %u windows %d", Contexts, Pdus, EventCount, Workers,
                   LocksHeld, (int)Windows());
}

/* ---- the tests ---- */

static PSMBC_SESSION Only(void) { return CONTAINING_RECORD(g_Sessions.Flink, SMBC_SESSION, Link); }

static NTSTATUS OtherStatus;
static ULONG OtherReturned;

static void TestLimits(void)
{
    static ULONGLONG Handles[300];
    char Name[16];
    ULONGLONG Handle;
    NTSTATUS Status;
    ULONG i, Good = 0;

    Start();
    for (i = 0; i < 20; i++)
    {
        snprintf(Name, sizeof(Name), "server%u", i);
        Good += Open(Name, "data", "a", &Handle) == SMBC_STATUS_SUCCESS;
        DropAll("next");
    }
    HOST_CHECK_MSG(Good == 20, "%u of 20 servers", Good);
    Stop();

    Start();
    for (i = Good = 0; i < 40; i++)
    {
        snprintf(Name, sizeof(Name), "share%u", i);
        Good += Open("server", Name, "a", &Handle) == SMBC_STATUS_SUCCESS;
    }
    HOST_CHECK_MSG(Good == 40, "%u of 40 shares", Good);
    HOST_CHECK(Sent[TreeConnect] == 40);
    Stop();

    Start();
    for (i = Good = 0; i < ARRAYSIZE(Handles); i++)
        Good += Open("server", "data", "a", &Handles[i]) == SMBC_STATUS_SUCCESS;
    HOST_CHECK_MSG(Good == ARRAYSIZE(Handles), "%u of 300 opens", Good);
    HOST_CHECK(Sent[TreeConnect] == 1);
    for (i = 0; i < ARRAYSIZE(Handles); i++)
        Status = CloseHandleOf(Handles[i]);
    HOST_CHECK(Status == SMBC_STATUS_SUCCESS && Sent[Close] == ARRAYSIZE(Handles));
    Stop();
}

static VOID CloseFirst(VOID) { OtherStatus = CloseHandleOf(First); }
static VOID ReadSecond(VOID) { OtherStatus = ReadAt(Second, 4096, 100, &OtherReturned); }
static VOID LoseServer(VOID) { DropAll("the cable is out"); }

static NTSTATUS Watch(ULONGLONG Handle, ULONGLONG Xid, PULONG Returned)
{
    static UCHAR Changes[100];
    SMB2_NOTIFY_PARAMS Params = { 3 };
    SMB2_UPCALL_HEADER Header = { 0 };
    SMBC_CALL Call;
    ULONG Length = 0;
    CHAR Text[64];
    NTSTATUS Status;
    PSMBC_CALL Outer = Current;

    Header.Opcode = SMB2_OP_NOTIFY;
    Header.Handle = Handle;
    SmbcCallBegin(&Call, Xid);
    if (Xid == 13)
        SmbcCallCancel(13);
    Current = &Call;
    Status = SmbcEngineWritePath(&Header, (PSMB2_UPCALL_PARAMS)&Params, Changes, sizeof(Changes), &Length, Returned, Text,
                                 sizeof(Text));
    SmbcCallEnd(&Call);
    Current = Outer;
    HOST_CHECK(*Returned == Length && (Status == SMBC_STATUS_SUCCESS || Length == 0));
    return Status;
}

static VOID CancelOther(VOID);
static ULONGLONG Announced;
VOID SmbcCallSent(ULONGLONG Xid) { HOST_CHECK(Sent[Notify] + LockRequests != 0); Announced = Xid; }
static VOID SeeAnnounced(VOID) { HOST_CHECK_MSG(Announced == 9, "call %u", (unsigned)Announced); CancelOther(); }
static VOID CancelOther(VOID) { SmbcCallCancel(99); Silent[Notify] = FALSE; }
static VOID CancelFirst(VOID) { SmbcCallCancel(11); }
static VOID ReadThenCancel(VOID) { ReadSecond(); SmbcCallCancel(12); }

/* the server answers a watch when it has something to tell; the driver calls it off when nobody waits any more */
static void TestWatch(void)
{
    ULONG Returned;

    Start();
    HOST_CHECK(Open("server", "data", "folder", &First) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(Open("server", "data", "a", &Second) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(Watch(First, 10, &Returned) == SMBC_STATUS_SUCCESS && Returned == 24);

    /* the driver hears that the server was asked, before the answer */
    Silent[Notify] = TRUE;
    Meanwhile = SeeAnnounced;
    HOST_CHECK(Watch(First, 9, &Returned) == SMBC_STATUS_SUCCESS && Meanwhile == NULL);
    Silent[Notify] = TRUE;
    Meanwhile = CancelOther;
    HOST_CHECK(Watch(First, 10, &Returned) == SMBC_STATUS_SUCCESS && Sent[Cancel] == 0);
    HOST_CHECK(Waited == INFINITE);
    Silent[Notify] = TRUE;
    Meanwhile = CancelFirst;
    HOST_CHECK(Watch(First, 11, &Returned) == (NTSTATUS)SMBC_STATUS_CANCELLED && Sent[Cancel] == 1);
    Meanwhile = ReadThenCancel;
    HOST_CHECK(Watch(First, 12, &Returned) == (NTSTATUS)SMBC_STATUS_CANCELLED && Sent[Cancel] == 2);
    HOST_CHECK(OtherStatus == SMBC_STATUS_SUCCESS && OtherReturned == 100);
    HOST_CHECK(Watch(First, 13, &Returned) == (NTSTATUS)SMBC_STATUS_CANCELLED && Sent[Cancel] == 2);
    SmbcCallCancel(13);
    HOST_CHECK(Sent[Cancel] == 2 && Outstanding() == 0);

    Meanwhile = LoseServer;
    HOST_CHECK(Watch(First, 14, &Returned) == (NTSTATUS)SMBC_STATUS_CONNECTION_DISCONNECTED);
    Silent[Notify] = FALSE;
    HOST_CHECK(Open("server", "data", "folder", &First) == SMBC_STATUS_SUCCESS);
    Answers[Notify] = SMBC_STATUS_NOTIFY_ENUM_DIR;
    HOST_CHECK(Watch(First, 15, &Returned) == SMBC_STATUS_NOTIFY_ENUM_DIR);
    Stop();
}

/* a connection on which nothing happens is offered to the logon, which ends it when nobody uses it */
static void TestIdle(void)
{
    Start();
    Clock += 5000;
    HOST_CHECK(Open("server", "data", "a", &First) == SMBC_STATUS_SUCCESS);
    Clock += 5000;
    HOST_CHECK(CloseHandleOf(First) == SMBC_STATUS_SUCCESS);
    Quiet = 2;
    Expired = 0;
    RunReaders();
    HOST_CHECK(Quiet == 1 && Expired == 1 && Contexts == 0);
    Quiet = 0;
    Stop();
}

static VOID CloseThroughDrive(VOID) { OtherStatus = CloseHandleOf(Second); }

/* a drive that is disconnected by force takes the files opened through it along, and no other */
static void TestDrive(void)
{
    static ULONGLONG Handles[40];
    static const LUID Other = { 6, 0 };
    ULONGLONG ByName, OtherShare, OtherDrive;
    ULONG i, Returned, Good = 0;

    Start();
    HOST_CHECK(Open("nas", "data", "a", &ByName) == SMBC_STATUS_SUCCESS);
    Drive = 'Y';
    HOST_CHECK(Open("nas", "data", "a", &OtherDrive) == SMBC_STATUS_SUCCESS);
    Drive = 'X';
    HOST_CHECK(Open("nas", "other", "a", &OtherShare) == SMBC_STATUS_SUCCESS);
    for (i = 0; i < ARRAYSIZE(Handles); i++)
        Good += Open("nas", "data", "a", &Handles[i]) == SMBC_STATUS_SUCCESS;
    Drive = 0;
    HOST_CHECK(Good == ARRAYSIZE(Handles));
    HOST_CHECK(SmbcOpensCount(&Luid, L'X') == 41 && SmbcOpensCount(&Luid, L'Y') == 1);
    HOST_CHECK(SmbcFilesCount(&Luid, L"\\\\NAS\\data") == 1 && SmbcFilesCount(&Luid, L"\\\\nas\\other") == 1);
    HOST_CHECK(SmbcFilesCount(&Luid, L"\\\\nas\\dat") == 0 && SmbcFilesCount(&Luid, L"\\\\na\\data") == 0);
    HOST_CHECK(SmbcOpensCount(&Other, L'X') == 0 && SmbcFilesCount(&Other, L"\\\\nas\\data") == 0);

    /* one of them is closed by its owner while the server answers the first close */
    Second = Handles[39];
    Meanwhile = CloseThroughDrive;
    SmbcOpensRevoke(&Luid, L'X');
    HOST_CHECK(Meanwhile == NULL && OtherStatus == SMBC_STATUS_SUCCESS);
    HOST_CHECK_MSG(Sent[Close] == 41, "%u files closed on the server", Sent[Close]);
    HOST_CHECK(SmbcOpensCount(&Luid, L'X') == 0 && SmbcFilesCount(&Luid, L"\\\\nas\\data") == 1);
    HOST_CHECK(ReadAt(Handles[0], 0, 4, &Returned) == SMBC_STATUS_UNEXPECTED_NETWORK_ERROR);
    HOST_CHECK(ReadAt(ByName, 0, 4, &Returned) == SMBC_STATUS_SUCCESS && Returned == 4);
    HOST_CHECK(ReadAt(OtherDrive, 0, 4, &Returned) == SMBC_STATUS_SUCCESS && Returned == 4);
    for (i = 0; i < 39; i++)
        HOST_CHECK(CloseHandleOf(Handles[i]) == SMBC_STATUS_SUCCESS);
    HOST_CHECK_MSG(Sent[Close] == 41, "%u files closed on the server", Sent[Close]);
    HOST_CHECK(CloseHandleOf(ByName) == SMBC_STATUS_SUCCESS && Sent[Close] == 42);
    Stop();
}

static void TestLongPath(void)
{
    char Path[301];
    ULONGLONG Handle;
    PSMBC_OPEN Object;

    Start();
    memset(Path, 'p', sizeof(Path) - 1);
    Path[sizeof(Path) - 1] = 0;
    HOST_CHECK(Open("server", "data", Path, &Handle) == SMBC_STATUS_SUCCESS);
    Object = SmbcOpenAcquire(Handle);
    HOST_CHECK(Object != NULL && strcmp(Object->Path, Path) == 0);
    SmbcOpenRelease(Object);
    Stop();
}

static void TestInterleaved(void)
{
    ULONG Returned;
    NTSTATUS Status;

    Start();
    Open("server", "data", "a", &First);
    Open("server", "data", "b", &Second);

    OtherStatus = -1;
    Meanwhile = CloseFirst;
    Status = ReadAt(First, 10, 100, &Returned);
    HOST_CHECK_MSG(Status == SMBC_STATUS_SUCCESS && Returned == 100, "read while closed: %08X", (unsigned)Status);
    HOST_CHECK(OtherStatus == SMBC_STATUS_SUCCESS);
    HOST_CHECK(ReadAt(First, 10, 100, &Returned) == (NTSTATUS)SMBC_STATUS_FILE_CLOSED);
    HOST_CHECK(CloseHandleOf(First) == SMBC_STATUS_SUCCESS && Sent[Close] == 1);

    Open("server", "data", "a", &First);
    OtherStatus = -1;
    Meanwhile = ReadSecond;
    Status = ReadAt(First, 500000, 100, &Returned);
    HOST_CHECK_MSG(Status == SMBC_STATUS_SUCCESS && Returned == 100, "two reads: %08X", (unsigned)Status);
    HOST_CHECK(OtherStatus == SMBC_STATUS_SUCCESS && OtherReturned == 100);
    Stop();
}

static void TestSilentServer(void)
{
    ULONG Returned;
    NTSTATUS Status;

    Start();
    Open("server", "data", "a", &First);
    Silent[Read] = TRUE;
    Status = ReadAt(First, 0, 100, &Returned);
    HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_IO_TIMEOUT, "no answer: %08X", (unsigned)Status);
    HOST_CHECK_MSG(Outstanding() == 0, "%u commands refer to a call that is over", Outstanding());
    HOST_CHECK(Sent[Cancel] == 1);
    Silent[Read] = FALSE;
    HOST_CHECK(ReadAt(First, 0, 100, &Returned) == SMBC_STATUS_SUCCESS && Returned == 100);

    Silent[Read] = Silent[Cancel] = TRUE;
    Status = ReadAt(First, 0, 100, &Returned);
    HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_IO_TIMEOUT, "no answer to the cancel: %08X", (unsigned)Status);
    HOST_CHECK(Contexts == 0 && Pdus == 0);
    HOST_CHECK(ReadAt(First, 0, 100, &Returned) == (NTSTATUS)SMBC_STATUS_UNEXPECTED_NETWORK_ERROR);
    Stop();
}

static void TestLostConnection(void)
{
    ULONG Returned, Reads;
    ULONGLONG Handle;
    NTSTATUS Status;

    Start();
    Open("server", "data", "a", &First);
    Silent[Read] = TRUE;
    Meanwhile = LoseServer;
    Status = ReadAt(First, 0, 100, &Returned);
    HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_CONNECTION_DISCONNECTED, "lost while reading: %08X", (unsigned)Status);
    Silent[Read] = FALSE;

    /* the server numbers the trees of the new connection as those of the old one */
    NextTree = 0;
    HOST_CHECK(Open("server", "data", "a", &Handle) == SMBC_STATUS_SUCCESS);
    Reads = Sent[Read];
    Status = ReadAt(First, 0, 100, &Returned);
    HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_UNEXPECTED_NETWORK_ERROR, "an open of the lost one: %08X", (unsigned)Status);
    HOST_CHECK(Sent[Read] == Reads);
    HOST_CHECK(CloseHandleOf(First) == SMBC_STATUS_SUCCESS && Sent[Close] == 0);
    HOST_CHECK(ReadAt(Handle, 0, 100, &Returned) == SMBC_STATUS_SUCCESS && Returned == 100);

    /* the reader thread finds the connection closed */
    Server->Lost = TRUE;
    RunReaders();
    HOST_CHECK(Contexts == 0);
    HOST_CHECK(ReadAt(Handle, 0, 100, &Returned) == (NTSTATUS)SMBC_STATUS_UNEXPECTED_NETWORK_ERROR);

    Open("server", "data", "a", &Handle);
    Answers[Read] = (int)SMBC_STATUS_USER_SESSION_DELETED;
    Status = ReadAt(Handle, 0, 100, &Returned);
    HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_CONNECTION_DISCONNECTED, "the session ended: %08X", (unsigned)Status);
    HOST_CHECK(Contexts == 0);

    ConnectStatus = (NTSTATUS)SMBC_STATUS_LOGON_FAILURE;
    HOST_CHECK(Open("server", "data", "a", &Handle) == (NTSTATUS)SMBC_STATUS_LOGON_FAILURE);
    Stop();
}

static void TestShareComesBack(void)
{
    ULONGLONG Handle;
    NTSTATUS Status;

    Start();
    Open("server", "data", "a", &First);
    Answers[Create] = (int)SMBC_STATUS_NETWORK_NAME_DELETED;
    Status = Open("server", "data", "b", &Handle);
    HOST_CHECK_MSG(Status == SMBC_STATUS_SUCCESS, "the share came back: %08X", (unsigned)Status);
    HOST_CHECK(Sent[TreeConnect] == 2);
    Stop();
}

static VOID WriteSecond(VOID)
{
    struct { SMB2_UPCALL_HEADER Header; UCHAR Bytes[8]; } Request;
    SMB2_WRITE_PARAMS Params;

    RtlZeroMemory(&Request, sizeof(Request));
    RtlZeroMemory(&Params, sizeof(Params));
    Request.Header.Handle = Second;
    Request.Header.Data.Offset = sizeof(Request.Header);
    Request.Header.Data.Length = Params.Length = sizeof(Request.Bytes);
    OtherStatus = SmbcEngineWrite(&Request.Header, &Params, &OtherReturned);
}

static void ReadLeases(void)
{
    Start();
    Dialect = SMB2_VERSION_0311;
    LeaseOffer = SMB2_LEASE_READ_CACHING;
}

static void TestReadAhead(void)
{
    ULONGLONG Offset;
    ULONG Returned, Reads;

    ReadLeases();
    Open("server", "data", "a", &First);
    Open("server", "data", "A", &Second);
    for (Offset = 0; Offset < FILE_SIZE; Offset += Returned)
    {
        HOST_CHECK(ReadAt(First, Offset, CHUNK, &Returned) == SMBC_STATUS_SUCCESS);
        HOST_CHECK(Returned == min(CHUNK, FILE_SIZE - Offset));
        if (Returned == 0)
            break;
    }
    HOST_CHECK(ReadAt(First, FILE_SIZE, CHUNK, &Returned) == SMBC_STATUS_SUCCESS && Returned == 0);

    for (Offset = 0; Offset < 4 * CHUNK; Offset += CHUNK)
        ReadAt(First, Offset, CHUNK, &Returned);
    HOST_CHECK(Windows() == 1);
    WriteSecond();
    HOST_CHECK(OtherStatus == SMBC_STATUS_SUCCESS && OtherReturned == 8);
    HOST_CHECK(Windows() == 0);
    Reads = Sent[Read];
    HOST_CHECK(ReadAt(First, Offset, CHUNK, &Returned) == SMBC_STATUS_SUCCESS && Returned == CHUNK);
    HOST_CHECK(Sent[Read] > Reads);

    for (Offset = 0; Offset < 2 * CHUNK; Offset += CHUNK)
        ReadAt(First, Offset, CHUNK, &Returned);
    Meanwhile = CloseFirst;
    ReadAt(First, Offset, CHUNK, &Returned);
    HOST_CHECK(OtherStatus == SMBC_STATUS_SUCCESS && Windows() == 0);
    Stop();

    ReadLeases();
    Open("server", "data", "a", &First);
    for (Offset = 0; Offset < 2 * CHUNK; Offset += CHUNK)
        ReadAt(First, Offset, CHUNK, &Returned);
    Silent[Read] = TRUE;
    Meanwhile = LoseServer;
    HOST_CHECK(ReadAt(First, Offset, CHUNK, &Returned) == (NTSTATUS)SMBC_STATUS_CONNECTION_DISCONNECTED);
    Stop();
}

/* Files that nobody reads now do not keep the next ones from being read ahead */
static void TestReadAheadMany(void)
{
    ULONGLONG Files[9], Offset;
    ULONG Returned, Reads, i, Alone = 0;
    char Name[2] = "";

    for (i = 0; i < 2; i++)
    {
        ULONG k;

        ReadLeases();
        for (k = 0; k < (i == 0 ? 1 : ARRAYSIZE(Files)); k++)
        {
            Name[0] = (char)('a' + k);
            HOST_CHECK(Open("server", "data", Name, &Files[k]) == SMBC_STATUS_SUCCESS);
            Reads = Sent[Read];
            for (Offset = 0; Offset < 6 * CHUNK; Offset += CHUNK)
                HOST_CHECK(ReadAt(Files[k], Offset, CHUNK, &Returned) == SMBC_STATUS_SUCCESS && Returned == CHUNK);
            Reads = Sent[Read] - Reads;
            if (i == 0)
                Alone = Reads;
            HOST_CHECK_MSG(Reads == Alone, "file %u: %u reads, %u for a file alone", k, Reads, Alone);
            Clock += 3000;
        }
        Stop();
    }
}

static ULONG ReadsOfFile(ULONG Delay)
{
    ULONGLONG Offset;
    ULONG Returned, Reads;

    Start();
    Open("server", "data", "a", &First);
    AnswerMs = Delay;
    for (Offset = 0; Offset < FILE_SIZE; Offset += CHUNK)
        HOST_CHECK(ReadAt(First, Offset, CHUNK, &Returned) == SMBC_STATUS_SUCCESS && Returned == min(CHUNK, FILE_SIZE - Offset));
    AnswerMs = AnswerLeft = 0;
    Reads = Sent[Read];
    Stop();
    return Reads;
}

/* what is on its way over a slow connection is waited for, not asked for again */
static void TestReadAheadSlow(void)
{
    ULONG Fast = ReadsOfFile(0), Slow = ReadsOfFile(2500), Slower = ReadsOfFile(8000);

    HOST_CHECK_MSG(Slow == Fast, "%u reads, %u over a slow connection", Fast, Slow);
    HOST_CHECK_MSG(Slower == Fast, "%u reads, %u over a slower connection", Fast, Slower);
}

static UCHAR Entries[512];

static ULONG Entry(ULONG Offset, const char *Name, BOOL Last)
{
    ULONG Size = (64 + (ULONG)strlen(Name) * 2 + 7) & ~7u, i;

    RtlZeroMemory(Entries + Offset, Size);
    *(ULONG *)(Entries + Offset) = Last ? 0 : Size;
    *(ULONG *)(Entries + Offset + 60) = (ULONG)strlen(Name) * 2;
    for (i = 0; Name[i] != 0; i++)
        Entries[Offset + 64 + 2 * i] = Name[i];
    return Offset + Size;
}

static VOID DotsThenTwo(struct smb2_pdu *Query, struct smb2_query_directory_reply *Reply)
{
    ULONG Used;

    if (Query->Flags & SMB2_RESTART_SCANS)
        Used = Entry(Entry(0, ".", FALSE), "..", TRUE);
    else
        Used = Entry(Entry(0, "a", FALSE), "b", TRUE);
    Reply->output_buffer = Entries;
    Reply->output_buffer_length = Used;
}

static NTSTATUS List(ULONG Flags, PUCHAR Buffer, PULONG Returned)
{
    SMB2_UPCALL_HEADER Header = { 0 };
    SMB2_QUERY_DIRECTORY_PARAMS Params = { SMB2_FILE_DIRECTORY_INFORMATION, Flags };

    Header.Handle = First;
    return SmbcEngineQueryDirectory(&Header, &Params, Buffer, 512, Returned);
}

/* a look at the share itself, as when a drive is made, is no use of it, nor is anything through a drive letter, and a
 * file that is not there is one */
static void TestUsed(void)
{
    ULONGLONG Handle;
    UCHAR Buffer[1024];
    ULONG Returned;

    Start();
    HOST_CHECK(Open("NAS", "data", "", &Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(!SmbcShareWasUsed(Only(), L"data"));
    DirectoryAnswer = DotsThenTwo;
    First = Handle;
    HOST_CHECK(List(0, Buffer, &Returned) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(SmbcShareWasUsed(Only(), L"DATA") && !SmbcShareWasUsed(Only(), L"other"));
    HOST_CHECK(CloseHandleOf(Handle) == SMBC_STATUS_SUCCESS);
    Stop();

    Start();
    HOST_CHECK(Open("NAS", "data", "f", &Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(SmbcShareWasUsed(Only(), L"data"));
    HOST_CHECK(CloseHandleOf(Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(SmbcShareWasUsed(Only(), L"data") && !SmbcShareWasUsed(Only(), L"other"));
    HOST_CHECK(Open("NAS", "other", "", &Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(CloseHandleOf(Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(!SmbcShareWasUsed(Only(), L"other"));
    HOST_CHECK(Open("NAS", "Data", "g", &Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(CloseHandleOf(Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(Only()->UsedShares != NULL && Only()->UsedShares->Next == NULL);
    Stop();

    Start();
    Drive = L'X';
    HOST_CHECK(Open("NAS", "data", "f", &Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(CloseHandleOf(Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK_MSG(!SmbcShareWasUsed(Only(), L"data"), "a file of the drive");
    HOST_CHECK(Open("NAS", "data", "", &Handle) == SMBC_STATUS_SUCCESS);
    DirectoryAnswer = DotsThenTwo;
    First = Handle;
    HOST_CHECK(List(0, Buffer, &Returned) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(CloseHandleOf(Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK_MSG(!SmbcShareWasUsed(Only(), L"data"), "a list of the drive");
    Drive = 0;
    HOST_CHECK(Open("NAS", "data", "f", &Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(CloseHandleOf(Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(SmbcShareWasUsed(Only(), L"data"));
    Stop();
}

static void TestDirectory(void)
{
    UCHAR Buffer[512];
    ULONG Returned;
    NTSTATUS Status;

    Start();
    DirectoryAnswer = DotsThenTwo;
    Open("server", "data", "dir", &First);
    Status = List(SL_RESTART_SCAN | SL_RETURN_SINGLE_ENTRY, Buffer, &Returned);
    HOST_CHECK_MSG(Status == SMBC_STATUS_SUCCESS && Returned != 0 && Buffer[64] == '.' && *(ULONG *)Buffer == 0,
                   "the first: %08X, %u bytes", (unsigned)Status, Returned);
    HOST_CHECK(*(ULONG *)(Buffer + 60) == sizeof(WCHAR) && Sent[Directory] == 1);
    Status = List(SL_RETURN_SINGLE_ENTRY, Buffer, &Returned);
    HOST_CHECK(Status == SMBC_STATUS_SUCCESS && Buffer[64] == '.' && *(ULONG *)(Buffer + 60) == 2 * sizeof(WCHAR));
    HOST_CHECK(Sent[Directory] == 1);
    Status = List(SL_RETURN_SINGLE_ENTRY, Buffer, &Returned);
    HOST_CHECK(Status == SMBC_STATUS_SUCCESS && Buffer[64] == 'a' && Sent[Directory] == 2);
    Status = List(SL_RETURN_SINGLE_ENTRY, Buffer, &Returned);
    HOST_CHECK(Status == SMBC_STATUS_SUCCESS && Buffer[64] == 'b' && Sent[Directory] == 2);
    Answers[Directory] = (int)SMBC_STATUS_NO_MORE_FILES;
    Status = List(SL_RETURN_SINGLE_ENTRY, Buffer, &Returned);
    HOST_CHECK(Status == (NTSTATUS)SMBC_STATUS_NO_MORE_FILES && Returned == 0);
    Answers[Directory] = (int)SMBC_STATUS_NO_MORE_FILES;
    Status = List(SL_RESTART_SCAN, Buffer, &Returned);
    HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_NO_SUCH_FILE, "an empty listing: %08X", (unsigned)Status);
    Stop();
}

static NTSTATUS ListInto(ULONG Flags, UCHAR *Buffer, ULONG Capacity, ULONG *Returned)
{
    SMB2_UPCALL_HEADER Header = { 0 };
    SMB2_QUERY_DIRECTORY_PARAMS Params = { 0 };

    Header.Handle = First;
    Params.FileInformationClass = SMB2_FILE_DIRECTORY_INFORMATION;
    Params.Flags = Flags;
    return SmbcEngineQueryDirectory(&Header, &Params, Buffer, Capacity, Returned);
}

/* What is left of an answer goes out in what the caller has room for */
static void TestDirectoryRest(void)
{
    UCHAR Buffer[512];
    ULONG Returned, Size;
    NTSTATUS Status;

    Start();
    DirectoryAnswer = DotsThenTwo;
    Open("server", "data", "dir", &First);
    HOST_CHECK(List(SL_RESTART_SCAN | SL_RETURN_SINGLE_ENTRY, Buffer, &Returned) == SMBC_STATUS_SUCCESS);
    Size = Returned;
    Status = ListInto(0, Buffer, 16, &Returned);
    HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_BUFFER_TOO_SMALL && Returned <= 16, "16 bytes: %08X, %u bytes",
                   (unsigned)Status, Returned);
    Status = ListInto(SL_RETURN_SINGLE_ENTRY, Buffer, 16, &Returned);
    HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_BUFFER_TOO_SMALL && Returned <= 16, "one entry in 16 bytes: %08X, %u bytes",
                   (unsigned)Status, Returned);
    Status = ListInto(SL_RETURN_SINGLE_ENTRY, Buffer, sizeof(Buffer), &Returned);
    HOST_CHECK(Status == SMBC_STATUS_SUCCESS && Buffer[64] == '.' && *(ULONG *)(Buffer + 60) == 2 * sizeof(WCHAR));
    HOST_CHECK(Sent[Directory] == 1);
    Status = List(SL_RETURN_SINGLE_ENTRY | SL_RESTART_SCAN, Buffer, &Returned);
    HOST_CHECK(Status == SMBC_STATUS_SUCCESS && Buffer[64] == '.');
    Status = ListInto(0, Buffer, Size + 24, &Returned);
    HOST_CHECK_MSG(Status == SMBC_STATUS_SUCCESS && Returned <= Size + 24 && Buffer[64] == '.' && *(ULONG *)Buffer == 0,
                   "room for one of the rest: %08X, %u bytes", (unsigned)Status, Returned);
    Stop();
}

/* MS-FSCC 2.4: where an entry of each list has the length of its name, its name and its short name */
static const struct { UCHAR Class; ULONG Length, Name, Short; } Lists[] =
{
    { 1, 60, 64, 0 }, { 2, 60, 68, 0 }, { 3, 60, 94, 70 }, { 12, 8, 12, 0 },
    { 37, 60, 104, 70 }, { 38, 60, 80, 0 }, { 60, 60, 88, 0 }, { 63, 60, 114, 90 },
};
static ULONG ListAt, ListLength;

static VOID ListNames(struct smb2_pdu *Query, struct smb2_query_directory_reply *Reply)
{
    static const WCHAR First[] = { 'g', 'o', 'o', 'd' }, Second[] = { '.', '.', '\\', 'a', '/', 'b' };
    ULONG Size = (Lists[ListAt].Name + sizeof(Second) + 7) & ~7u;

    RtlZeroMemory(Entries, sizeof(Entries));
    *(ULONG *)Entries = Size;
    *(ULONG *)(Entries + Lists[ListAt].Length) = sizeof(First);
    memcpy(Entries + Lists[ListAt].Name, First, sizeof(First));
    *(ULONG *)(Entries + Size + Lists[ListAt].Length) = ListLength;
    if (Lists[ListAt].Short != 0)
        memcpy(Entries + Size + Lists[ListAt].Short, Second, sizeof(Second));
    memcpy(Entries + Size + Lists[ListAt].Name, Second, sizeof(Second));
    Reply->output_buffer = Entries;
    Reply->output_buffer_length = Size + Lists[ListAt].Name + sizeof(Second);
}

/* The programs that ask for a list trust its names: one that is longer than the list, or that leads out of the folder
 * when it is put behind the name of another one, comes only from a server that means harm */
static void TestDirectoryNames(void)
{
    static const WCHAR Safe[] = { '.', '.', 0xF05C, 'a', 0xF02F, 'b' };
    static const ULONG Bad[] = { 14, 0x100, 0xFFFFFFF0, 0xFFFFFFFF, 11 };
    SMB2_UPCALL_HEADER Header = { 0 };
    SMB2_QUERY_DIRECTORY_PARAMS Params = { 0 };
    ULONG Returned, Size, i;
    UCHAR Buffer[512];
    NTSTATUS Status;

    Start();
    DirectoryAnswer = ListNames;
    Open("server", "data", "dir", &Header.Handle);
    for (ListAt = 0; ListAt < sizeof(Lists) / sizeof(Lists[0]); ListAt++)
    {
        Params.FileInformationClass = Lists[ListAt].Class;
        Size = (Lists[ListAt].Name + sizeof(Safe) + 7) & ~7u;
        ListLength = sizeof(Safe);
        Status = SmbcEngineQueryDirectory(&Header, &Params, Buffer, sizeof(Buffer), &Returned);
        HOST_CHECK_MSG(Status == SMBC_STATUS_SUCCESS && Returned == Size + Lists[ListAt].Name + sizeof(Safe),
                       "class %u: %08X, %u bytes", Lists[ListAt].Class, (unsigned)Status, Returned);
        HOST_CHECK(memcmp(Buffer, Entries, Size) == 0);
        HOST_CHECK_MSG(memcmp(Buffer + Size + Lists[ListAt].Name, Safe, sizeof(Safe)) == 0,
                       "class %u: a name leads out of the folder", Lists[ListAt].Class);
        HOST_CHECK_MSG(Lists[ListAt].Short == 0 || memcmp(Buffer + Size + Lists[ListAt].Short, Safe, sizeof(Safe)) == 0,
                       "class %u: a short name leads out of the folder", Lists[ListAt].Class);
        for (i = 0; i < sizeof(Bad) / sizeof(Bad[0]); i++)
        {
            ListLength = Bad[i];
            Status = SmbcEngineQueryDirectory(&Header, &Params, Buffer, sizeof(Buffer), &Returned);
            HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_INVALID_NETWORK_RESPONSE && Returned == 0,
                           "class %u, a name of %u bytes: %08X", Lists[ListAt].Class, Bad[i], (unsigned)Status);
        }
    }
    HOST_CHECK(CloseHandleOf(Header.Handle) == SMBC_STATUS_SUCCESS);
    Stop();
}

static void TestVolume(void)
{
    SMB2_UPCALL_HEADER Header = { 0 };
    SMB2_QUERY_INFO_PARAMS Params = { SMB2_FILE_FS_FULL_SIZE_INFORMATION, SMB2_INFO_FILESYSTEM };
    UCHAR Buffer[64];
    ULONG Returned, i;
    NTSTATUS Status;

    Start();
    for (i = 0; i < sizeof(QueryAnswer); i++)
        QueryAnswer[i] = (UCHAR)(i + 1);
    Open("server", "data", "", &Header.Handle);
    memset(Buffer, 0xCC, sizeof(Buffer));
    Status = SmbcEngineQueryInfo(&Header, &Params, Buffer, sizeof(Buffer), &Returned);
    HOST_CHECK_MSG(Status == SMBC_STATUS_SUCCESS && Returned == sizeof(QueryAnswer), "%08X, %u bytes", (unsigned)Status, Returned);
    HOST_CHECK(memcmp(Buffer, QueryAnswer, sizeof(QueryAnswer)) == 0);
    HOST_CHECK(Sent[Query] == 1 && QueryType == SMB2_0_INFO_FILESYSTEM && QueryClass == SMB2_FILE_FS_FULL_SIZE_INFORMATION);
    Status = SmbcEngineQueryInfo(&Header, &Params, Buffer, 16, &Returned);
    HOST_CHECK(Status == SMBC_STATUS_SUCCESS && Returned == 16);
    Answers[Query] = (int)SMBC_STATUS_NOT_SUPPORTED;
    Status = SmbcEngineQueryInfo(&Header, &Params, Buffer, sizeof(Buffer), &Returned);
    HOST_CHECK(Status == (NTSTATUS)SMBC_STATUS_NOT_SUPPORTED && Returned == 0);
    HOST_CHECK(CloseHandleOf(Header.Handle) == SMBC_STATUS_SUCCESS);
    Stop();
}

/* the permissions of a file: the server's descriptor untouched, and the caller's with the parts to set */
static void TestSecurity(void)
{
    struct { SMB2_UPCALL_HEADER Header; UCHAR Data[36]; } Change = { { 0 } };
    SMB2_QUERY_INFO_PARAMS Params = { 0, SMB2_INFO_SECURITY, 0x80000007 };
    SMB2_SET_INFO_PARAMS Set = { 0, 0, SMB2_INFO_SECURITY, 0x80000004 };
    UCHAR Buffer[64];
    ULONG Returned, i;

    Start();
    for (i = 0; i < sizeof(QueryAnswer); i++)
        QueryAnswer[i] = (UCHAR)(i + 1);
    Open("server", "data", "f", &Change.Header.Handle);
    HOST_CHECK(SmbcEngineQueryInfo(&Change.Header, &Params, Buffer, sizeof(Buffer), &Returned) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(Returned == sizeof(QueryAnswer) && memcmp(Buffer, QueryAnswer, sizeof(QueryAnswer)) == 0);
    HOST_CHECK(Sent[Query] == 1 && QueryType == SMB2_0_INFO_SECURITY && QueryClass == 0 && QueryParts == 0x80000007);
    Answers[Query] = (int)0xC0000023;
    HOST_CHECK(SmbcEngineQueryInfo(&Change.Header, &Params, Buffer, 8, &Returned) == (NTSTATUS)0xC0000023 && Returned == 0);

    Change.Header.Data.Offset = FIELD_OFFSET(__typeof__(Change), Data);
    Change.Header.Data.Length = sizeof(Change.Data);
    HOST_CHECK(SmbcEngineSetInfo(&Change.Header, &Set) == SMBC_STATUS_SUCCESS && Sent[Other] == 1);
    HOST_CHECK(SetRequest.info_type == SMB2_0_INFO_SECURITY && SetRequest.file_info_class == 0);
    HOST_CHECK(SetRequest.additional_information == 0x80000004 && SetRequest.buffer_length == sizeof(Change.Data));
    HOST_CHECK(SetRequest.input_data == Change.Data);
    Change.Header.Data.Length = 19;
    HOST_CHECK(SmbcEngineSetInfo(&Change.Header, &Set) == (NTSTATUS)SMBC_STATUS_INVALID_PARAMETER && Sent[Other] == 1);
    HOST_CHECK(CloseHandleOf(Change.Header.Handle) == SMBC_STATUS_SUCCESS);
    Stop();
}

/* the error data of a link (MS-SMB2 2.2.2.2.1), as one reply of 3.1.1 or of the dialects before it */
static ULONG PutLink(PUCHAR Buffer, PCWSTR Name, ULONG Flags, USHORT Unparsed, BOOL Wrapped)
{
    USHORT Bytes = (USHORT)(wcslen(Name) * sizeof(WCHAR));
    PUCHAR Data = Buffer + (Wrapped ? 8 : 0);

    memset(Buffer, 0xEE, 256);
    *(PULONG)Data = 24 + Bytes;
    *(PULONG)(Data + 4) = 0x4C4D5953;
    *(PULONG)(Data + 8) = IO_REPARSE_TAG_SYMLINK;
    *(PUSHORT)(Data + 12) = 12 + Bytes;
    *(PUSHORT)(Data + 14) = Unparsed;
    *(PUSHORT)(Data + 16) = *(PUSHORT)(Data + 20) = 0;
    *(PUSHORT)(Data + 18) = *(PUSHORT)(Data + 22) = Bytes;
    *(PULONG)(Data + 24) = Flags;
    memcpy(Data + 28, Name, Bytes);
    LinkReply.error_context_count = Wrapped;
    LinkReply.byte_count = 28 + Bytes + (Wrapped ? 8 : 0);
    LinkReply.error_data = Buffer;
    return 20 + Bytes;
}

static NTSTATUS OpenLink(PUCHAR Buffer, ULONG Capacity, PULONG Length)
{
    SMB2_CREATE_PARAMS Params = { FILE_READ_DATA };
    ULONG Used = 0;

    RtlZeroMemory(&Record, sizeof(Record));
    Record.Header.LogonId = Luid;
    Region(&Record.Header.Server, &Used, "server");
    Region(&Record.Header.Share, &Used, "data");
    Region(&Record.Header.Path, &Used, "link");
    Answers[Create] = (int)SMBC_STATUS_STOPPED_ON_SYMLINK;
    return SmbcEngineCreate(Upcall, &Params, Buffer, Capacity, Length);
}

static void TestLinks(void)
{
    static const struct { PCWSTR Name; ULONG Flags; BOOL Local, Remote; NTSTATUS Status; } Links[] =
    {
        { L"target.txt", 1, FALSE, FALSE, SMBC_STATUS_SYMLINK_CLASS_DISABLED },
        { L"target.txt", 1, FALSE, TRUE, SMBC_STATUS_STOPPED_ON_SYMLINK },
        { L"target.txt", 1, TRUE, FALSE, SMBC_STATUS_NETWORK_ACCESS_DENIED },
        { L"\\dir\\target.txt", 1, FALSE, FALSE, SMBC_STATUS_SYMLINK_CLASS_DISABLED },
        { L"\\dir\\target.txt", 1, FALSE, TRUE, SMBC_STATUS_STOPPED_ON_SYMLINK },
        { L"\\??\\C:\\file", 0, FALSE, TRUE, SMBC_STATUS_SYMLINK_CLASS_DISABLED },
        { L"\\??\\C:\\file", 0, TRUE, FALSE, SMBC_STATUS_STOPPED_ON_SYMLINK },
        { L"\\??\\UNC\\s\\d", 0, FALSE, FALSE, SMBC_STATUS_SYMLINK_CLASS_DISABLED },
        { L"\\??\\UNC\\s\\d", 0, TRUE, FALSE, SMBC_STATUS_NETWORK_ACCESS_DENIED },
        { L"\\??\\unc\\s\\d", 0, FALSE, TRUE, SMBC_STATUS_STOPPED_ON_SYMLINK },
        { L"\\??\\UNCLE", 0, FALSE, TRUE, SMBC_STATUS_SYMLINK_CLASS_DISABLED },
    };
    /* a field of the reply that does not hold together: the offset from the reparse data, and what it says */
    static const struct { ULONG Offset; USHORT Value; } Wrong[] =
    {
        { 0, 3 }, { 4, 11 }, { 4, 34 }, { 6, 3 }, { 8, 2 }, { 8, 1 }, { 10, 22 }, { 10, 0 }, { 10, 0xFFFE }, { 8, 0xFFFE },
    };
    UCHAR Data[256], Buffer[256];
    ULONG Length, Expected, i, Wrapped;
    NTSTATUS Status;

    Start();
    for (Wrapped = 0; Wrapped < 2; Wrapped++)
    {
        for (i = 0; i < ARRAYSIZE(Links); i++)
        {
            LocalAllowed = Links[i].Local;
            RemoteAllowed = Links[i].Remote;
            Expected = PutLink(Data, Links[i].Name, Links[i].Flags, 6, Wrapped);
            memset(Buffer, 0xCC, sizeof(Buffer));
            Status = OpenLink(Buffer, 200, &Length);
            HOST_CHECK_MSG(Status == Links[i].Status, "link %u: 0x%08X", i, (unsigned)Status);
            if (Status == (NTSTATUS)SMBC_STATUS_STOPPED_ON_SYMLINK)
                HOST_CHECK(Length == Expected && !memcmp(Buffer, Data + 8 + 8 * Wrapped, Length));
            else
                HOST_CHECK(Length == 0);
        }
        for (i = 0; i < ARRAYSIZE(Wrong); i++)
        {
            PutLink(Data, L"target.txt", 1, 6, Wrapped);
            *(PUSHORT)(Data + 8 + 8 * Wrapped + Wrong[i].Offset) = Wrong[i].Value;
            Status = OpenLink(Buffer, 200, &Length);
            HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_INVALID_NETWORK_RESPONSE && Length == 0, "wrong %u: 0x%08X, %u bytes",
                           i, (unsigned)Status, Length);
        }
        PutLink(Data, L"target.txt", 1, 6, Wrapped);
        Data[4 + 8 * Wrapped]++;
        HOST_CHECK(OpenLink(Buffer, 200, &Length) == (NTSTATUS)SMBC_STATUS_INVALID_NETWORK_RESPONSE);
        for (i = 0; i < 48 + 8 * Wrapped; i++)
        {
            PutLink(Data, L"target.txt", 1, 6, Wrapped);
            LinkReply.byte_count = i;
            HOST_CHECK(OpenLink(Buffer, 200, &Length) == (NTSTATUS)SMBC_STATUS_INVALID_NETWORK_RESPONSE);
        }
    }

    /* data that does not fit is not cut */
    RemoteAllowed = TRUE;
    Expected = PutLink(Data, L"a name that is far too long for the room that the caller has for it, which is no more than an open needs", 1, 0, FALSE);
    memset(Buffer, 0xCC, sizeof(Buffer));
    HOST_CHECK(OpenLink(Buffer, sizeof(SMB2_CREATE_RESULT), &Length) == (NTSTATUS)SMBC_STATUS_STOPPED_ON_SYMLINK);
    HOST_CHECK(Expected > sizeof(SMB2_CREATE_RESULT) && Length == Expected && Buffer[sizeof(SMB2_CREATE_RESULT)] == 0xCC);
    LinkReply.error_data = NULL;
    LinkReply.byte_count = 0;
    HOST_CHECK(OpenLink(Buffer, 200, &Length) == (NTSTATUS)SMBC_STATUS_INVALID_NETWORK_RESPONSE && Length == 0);
    HOST_CHECK(OpenLink(Buffer, 8, &Length) == (NTSTATUS)SMBC_STATUS_INVALID_PARAMETER);
    Answers[Create] = 0;
    Stop();
}

/* one entry of a referral of Version (MS-DFSC 2.2.5), whose names follow it */
static VOID PutReferral(USHORT Version, USHORT Flags, ULONG Seconds, PCWSTR Target)
{
    static const UCHAR Sizes[] = { 0, 0, 22, 34, 34 };
    PUCHAR Entry = Referral + ReferralLength;
    ULONG Bytes = (ULONG)(wcslen(Target) + 1) * sizeof(WCHAR), Head = Version == 1 ? 8 : Sizes[Version];

    memset(Entry, 0, Head);
    memcpy(Entry + Head, Target, Bytes);
    *(PUSHORT)Entry = Version;
    *(PUSHORT)(Entry + 2) = Head + Bytes;
    *(PUSHORT)(Entry + 6) = Flags;
    if (Version >= 2)
    {
        *(PULONG)(Entry + (Version == 2 ? 12 : 8)) = Seconds;
        *(PUSHORT)(Entry + (Version == 2 ? 20 : 16)) = Head;
    }
    ReferralLength += Head + Bytes;
    (*(PUSHORT)(Referral + 2))++;
}

static VOID StartReferral(USHORT Consumed)
{
    memset(Referral, 0, sizeof(Referral));
    *(PUSHORT)Referral = Consumed * sizeof(WCHAR);
    ReferralLength = 8;
}

/* opens Path, which the server says it does not have; where the open goes on, or an empty name */
static NTSTATUS OpenDfs(PCSTR Share, PCSTR Path, NTSTATUS Refusal, PWSTR Where)
{
    SMB2_CREATE_PARAMS Params = { FILE_READ_DATA };
    union { SMBC_LINK_DATA Link; UCHAR Bytes[512]; } Buffer;
    ULONG Used = 0, Length;
    NTSTATUS Status;

    RtlZeroMemory(&Record, sizeof(Record));
    Record.Header.LogonId = Luid;
    Region(&Record.Header.Server, &Used, "server");
    Region(&Record.Header.Share, &Used, Share);
    Region(&Record.Header.Path, &Used, Path);
    Answers[Refusal == (NTSTATUS)SMBC_STATUS_BAD_NETWORK_NAME ? TreeConnect : Create] = Refusal;
    Where[0] = 0;
    Status = SmbcEngineCreate(Upcall, &Params, Buffer.Bytes, sizeof(Buffer), &Length);
    Answers[Create] = 0;
    if (Status == (NTSTATUS)SMBC_STATUS_STOPPED_ON_SYMLINK)
    {
        HOST_CHECK(Buffer.Link.Tag == IO_REPARSE_TAG_SYMLINK && Buffer.Link.Unparsed == 0 &&
                   Buffer.Link.Flags == 0 &&
                   Length == 8u + Buffer.Link.DataLength &&
                   Length == 20u + Buffer.Link.NameLength);
        memcpy(Where, Buffer.Bytes + 20, Length - 20);
        Where[(Length - 20) / 2] = 0;
    }
    return Status;
}

static void TestDfs(void)
{
    const NTSTATUS NotCovered = (NTSTATUS)SMBC_STATUS_PATH_NOT_COVERED, Elsewhere = (NTSTATUS)SMBC_STATUS_STOPPED_ON_SYMLINK;
    ULONGLONG Handle;
    WCHAR Where[256];
    NTSTATUS Status;
    USHORT Version;
    ULONG i, Full;

    for (Version = 1; Version <= 4; Version++)
    {
        Start();
        IsDfs = TRUE;
        StartReferral(16);      /* \\server\\dfs\\link */
        PutReferral(Version, 0, 60, L"\\other\\share\\dir");
        Status = OpenDfs("dfs", "link\\sub\\f", NotCovered, Where);
        HOST_CHECK_MSG(Status == Elsewhere && !wcscmp(Where, L"\\??\\UNC\\other\\share\\dir\\sub\\f"), "version %u: 0x%08X", Version,
                       (unsigned)Status);
        HOST_CHECK(ControlRequest.ctl_code == 0x00060194 && ControlRequest.file_id[0] == 0xFF &&
                   ControlRequest.input_count == 2 + 23 * 2 && !wcscmp(AskedPath, L"\\server\\dfs\\link\\sub\\f"));
        HOST_CHECK(DfsNames == 1 && strstr(Journal, " server\\dfs\\link\\sub\\f ") != NULL);

        /* the engine remembers it, for the link and all below it, and not for a name that only begins the same */
        HOST_CHECK(OpenDfs("dfs", "LINK", 0, Where) == Elsewhere && !wcscmp(Where, L"\\??\\UNC\\other\\share\\dir"));
        HOST_CHECK(Sent[Control] == 1 && Sent[Create] == 1);
        HOST_CHECK(OpenDfs("dfs", "links", 0, Where) == SMBC_STATUS_SUCCESS && Sent[Create] == 2);

        /* until its time is up */
        Clock += Version == 1 ? 300000 : 60000;
        HOST_CHECK(OpenDfs("dfs", "link\\f", NotCovered, Where) == Elsewhere && Sent[Control] == 2 && Sent[Create] == 3);
        Stop();
    }

    /* an ordinary share goes by its files' own names */
    Start();
    HOST_CHECK(Open("server", "data", "f", &Handle) == SMBC_STATUS_SUCCESS && DfsNames == 0 && strstr(Journal, " f ") != NULL);
    Stop();

    /* a share the server does not have can be a namespace; when it is not, the share is what is wrong */
    Start();
    StartReferral(11);
    PutReferral(3, 0, 60, L"\\root\\dfs");
    Status = OpenDfs("dfs", "a", (NTSTATUS)SMBC_STATUS_BAD_NETWORK_NAME, Where);
    HOST_CHECK_MSG(Status == Elsewhere && !wcscmp(Where, L"\\??\\UNC\\root\\dfs\\a"), "0x%08X", (unsigned)Status);
    Stop();
    Start();
    Answers[Control] = (int)0xC0000225;
    HOST_CHECK(OpenDfs("dfs", "a", (NTSTATUS)SMBC_STATUS_BAD_NETWORK_NAME, Where) == (NTSTATUS)SMBC_STATUS_BAD_NETWORK_NAME);
    Stop();
    Start();
    IsDfs = TRUE;
    Answers[Control] = (int)0xC0000225;
    HOST_CHECK(OpenDfs("dfs", "a", NotCovered, Where) == (NTSTATUS)0xC0000225);
    Stop();

    /* the first server that answers */
    Start();
    IsDfs = TRUE;
    StartReferral(16);
    PutReferral(4, 0, 60, L"\\dead\\share");
    PutReferral(4, 0, 60, L"\\other\\share");
    DeadServer = L"dead";
    Status = OpenDfs("dfs", "link\\f", NotCovered, Where);
    HOST_CHECK_MSG(Status == Elsewhere && !wcscmp(Where, L"\\??\\UNC\\other\\share\\f"), "0x%08X, a name of %u characters, %c",
                   (unsigned)Status, (unsigned)wcslen(Where), (char)Where[8]);
    DeadServer = NULL;
    Stop();

    /* the servers of a link are asked with the account of the server that has it, each time the link is used */
    Start();
    IsDfs = TRUE;
    HOST_CHECK(Open("server", "data", "f", &Handle) == SMBC_STATUS_SUCCESS);
    Only()->HaveCred = TRUE;
    strcpy(Only()->Cred.User, "nas");
    StartReferral(16);
    PutReferral(4, 0, 60, L"\\other\\share");
    Lent[0] = 0;
    HOST_CHECK(OpenDfs("dfs", "link\\f", NotCovered, Where) == Elsewhere);
    HOST_CHECK_MSG(!strcmp(Lent, "o5:nas "), "lent to \"%s\"", Lent);
    HOST_CHECK(OpenDfs("dfs", "link\\g", 0, Where) == Elsewhere);
    HOST_CHECK_MSG(!strcmp(Lent, "o5:nas o5:nas "), "lent to \"%s\"", Lent);
    HOST_CHECK(OpenDfs("dfs", "links", 0, Where) == SMBC_STATUS_SUCCESS && !strcmp(Lent, "o5:nas o5:nas "));
    Stop();

    /* what does not hold together is no referral */
    for (i = 0; i < 6; i++)
    {
        Start();
        IsDfs = TRUE;
        StartReferral(i == 0 ? 15 : i == 1 ? 200 : 16);
        PutReferral(3, i == 2 ? 2 : 0, 60, i == 3 ? L"other" : L"\\other\\share");
        if (i == 4)
            *(PUSHORT)(Referral + 2) = 0;
        if (i == 5)
            *(PUSHORT)(Referral + 10) = 4;
        Status = OpenDfs("dfs", "link\\f", NotCovered, Where);
        HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_INVALID_NETWORK_RESPONSE, "wrong referral %u: 0x%08X", i, (unsigned)Status);
        Stop();
    }
    StartReferral(16);
    PutReferral(3, 0, 60, L"\\other\\share");
    Full = ReferralLength;
    for (i = 1; i < Full; i++)
    {
        Start();
        IsDfs = TRUE;
        ReferralLength = i;
        HOST_CHECK_MSG(OpenDfs("dfs", "link\\f", NotCovered, Where) == (NTSTATUS)SMBC_STATUS_INVALID_NETWORK_RESPONSE,
                       "a referral of %u bytes", i);
        Stop();
    }

    /* referrals do not pile up */
    Start();
    IsDfs = TRUE;
    for (i = 0; i < 40; i++)
    {
        char Path[16];
        PSMBC_REFERRAL Next;
        ULONG Count = 0;

        snprintf(Path, sizeof(Path), "l%02u\\f", i);
        StartReferral(15);
        PutReferral(3, 0, 60, L"\\other\\share");
        HOST_CHECK(OpenDfs("dfs", Path, NotCovered, Where) == Elsewhere);
        for (Next = Only()->Referrals; Next != NULL; Next = Next->Next)
            Count++;
        HOST_CHECK(Count == min(i + 1, SMBC_REFERRALS));
    }
    Stop();
    ReferralLength = 0;
}

static void TestControl(void)
{
    struct { SMB2_UPCALL_HEADER Header; UCHAR Data[12]; } Ask = { { 0 }, "a question" };
    SMB2_FSCTL_PARAMS Params = { 0x000900A8, 40 };
    UCHAR Buffer[64];
    ULONG Returned, i;

    Start();
    for (i = 0; i < sizeof(QueryAnswer); i++)
        QueryAnswer[i] = (UCHAR)(i + 1);
    Open("server", "data", "f", &Ask.Header.Handle);
    Ask.Header.Data.Offset = FIELD_OFFSET(__typeof__(Ask), Data);
    Ask.Header.Data.Length = sizeof(Ask.Data);
    memset(Buffer, 0xCC, sizeof(Buffer));
    HOST_CHECK(SmbcEngineControl(&Ask.Header, &Params, Buffer, sizeof(Buffer), &Returned) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(Returned == 40 && !memcmp(Buffer, QueryAnswer, 40) && Buffer[40] == 0xCC && Sent[Control] == 1);
    HOST_CHECK(ControlRequest.ctl_code == 0x000900A8 && ControlRequest.max_output_response == 40 &&
               ControlRequest.flags == SMB2_0_IOCTL_IS_FSCTL && ControlRequest.input == Ask.Data &&
               ControlRequest.input_count == sizeof(Ask.Data));
    Params.OutputLength = 10;
    memset(Buffer, 0xCC, sizeof(Buffer));
    Answers[Control] = (int)SMBC_STATUS_BUFFER_OVERFLOW;
    HOST_CHECK(SmbcEngineControl(&Ask.Header, &Params, Buffer, sizeof(Buffer), &Returned) == (NTSTATUS)SMBC_STATUS_BUFFER_OVERFLOW);
    HOST_CHECK(Returned == 10 && !memcmp(Buffer, QueryAnswer, 10) && Buffer[10] == 0xCC);
    Answers[Control] = (int)0xC0000275;
    HOST_CHECK(SmbcEngineControl(&Ask.Header, &Params, Buffer, sizeof(Buffer), &Returned) == (NTSTATUS)0xC0000275 && Returned == 0);
    Params.OutputLength = sizeof(Buffer) + 1;
    HOST_CHECK(SmbcEngineControl(&Ask.Header, &Params, Buffer, sizeof(Buffer), &Returned) == (NTSTATUS)SMBC_STATUS_INVALID_PARAMETER &&
               Sent[Control] == 3);
    HOST_CHECK(CloseHandleOf(Ask.Header.Handle) == SMBC_STATUS_SUCCESS);
    Stop();
}

static NTSTATUS Put(ULONGLONG Handle)
{
    struct { SMB2_UPCALL_HEADER Header; UCHAR Data[8]; } Upcall = { { 0 } };
    SMB2_WRITE_PARAMS Params = { 0 };
    ULONG Written;

    Upcall.Header.Handle = Handle;
    Upcall.Header.Data.Offset = FIELD_OFFSET(__typeof__(Upcall), Data);
    Upcall.Header.Data.Length = Params.Length = sizeof(Upcall.Data);
    return SmbcEngineWrite(&Upcall.Header, &Params, &Written);
}

static NTSTATUS QueryFile(ULONGLONG Handle, ULONG Class, PUCHAR Buffer, ULONG Length, PULONG Returned)
{
    SMB2_UPCALL_HEADER Header = { 0 };
    SMB2_QUERY_INFO_PARAMS Params = { Class, SMB2_INFO_FILE };

    Header.Handle = Handle;
    return SmbcEngineQueryInfo(&Header, &Params, Buffer, Length, Returned);
}

/* what Windows 11 tells of its connections to servers of each dialect, FileRemoteProtocolInfo */
static void TestProtocol(void)
{
    static const struct { uint16_t Dialect; int Signed, Sealed; ULONG Version, Revision, Flags; } Known[] =
    {
        { 0x0202, 0, 0, 0x00000002, 2, 0x00 }, { 0x0210, 1, 0, 0x00010002, 0, 0x10 }, { 0x0300, 1, 0, 0x00000003, 0, 0x10 },
        { 0x0302, 1, 0, 0x00000003, 2, 0x10 }, { 0x0311, 1, 0, 0x00010003, 1, 0x10 }, { 0x0311, 1, 1, 0x00010003, 1, 0x18 },
        { 0x0311, 0, 1, 0x00010003, 1, 0x18 },   /* the library does not sign what it encrypts */
    };
    uint16_t Before = Dialect;
    ULONG Out[32], Returned, i, Queries;

    for (i = 0; i < ARRAYSIZE(Known); i++)
    {
        Start();
        Dialect = Known[i].Dialect;
        Signed = Known[i].Signed;
        Sealed = Known[i].Sealed;
        Open("server", "data", "a", &First);
        Queries = Sent[Query];
        HOST_CHECK(QueryFile(First, 55, (PUCHAR)Out, 115, &Returned) == (NTSTATUS)0xC0000004 && Returned == 0);
        HOST_CHECK(QueryFile(First, 55, (PUCHAR)Out, sizeof(Out), &Returned) == SMBC_STATUS_SUCCESS && Returned == 116);
        HOST_CHECK(Out[0] == 0x00740004 && Out[1] == 0x00020000);
        HOST_CHECK_MSG(Out[2] == Known[i].Version && Out[3] == Known[i].Revision && Out[4] == Known[i].Flags,
                       "%x: %x %x %x", Known[i].Dialect, Out[2], Out[3], Out[4]);
        HOST_CHECK(Out[13] == 0x4F && Out[14] == 0 && Out[15] == 0);
        HOST_CHECK(Sent[Query] == Queries);
        Stop();
    }
    Dialect = Before;
    Signed = Sealed = 0;
}

/* what the server says of the file is reported, and it is asked again once the open's own copy can be wrong */
static void TestFileInformation(void)
{
    static const struct { ULONG Class, Length; } Asked[] =
    {
        { SMB2_FILE_STANDARD_INFORMATION, 24 }, { SMB2_FILE_INTERNAL_INFORMATION, 8 }, { SMB2_FILE_STREAM_INFORMATION, 40 },
        { SMB2_FILE_EA_INFORMATION, 4 }, { SMB2_FILE_STANDARD_INFORMATION, 24 },
    };
    static const struct { ULONG Class, Length; } Kept[] =
    {
        { SMB2_FILE_BASIC_INFORMATION, 40 }, { SMB2_FILE_NETWORK_OPEN_INFORMATION, 56 },
        { SMB2_FILE_ATTRIBUTE_TAG_INFORMATION, 8 },
    };
    UCHAR Buffer[64];
    ULONG Returned, i, Round;
    ULONGLONG Handle;
    NTSTATUS Status;

    Start();
    for (i = 0; i < sizeof(QueryAnswer); i++)
        QueryAnswer[i] = (UCHAR)(i + 1);
    Open("server", "data", "file", &Handle);
    for (i = 0; i < ARRAYSIZE(Asked); i++)
    {
        Sent[Query] = Sent[Create] = Sent[Directory] = 0;
        Status = QueryFile(Handle, Asked[i].Class, Buffer, Asked[i].Length, &Returned);
        HOST_CHECK_MSG(Status == SMBC_STATUS_SUCCESS && Returned == Asked[i].Length &&
                       memcmp(Buffer, QueryAnswer, Asked[i].Length) == 0, "class %u: %08X, %u bytes", Asked[i].Class,
                       (unsigned)Status, Returned);
        HOST_CHECK_MSG(Sent[Query] == 1 && QueryType == SMB2_0_INFO_FILE && QueryClass == Asked[i].Class &&
                       Sent[Create] == 0 && Sent[Directory] == 0, "class %u: %u queries, %u opens", Asked[i].Class,
                       Sent[Query], Sent[Create]);
    }
    for (Round = 0; Round < 3; Round++)
    {
        if (Round == 1)
            HOST_CHECK(Put(Handle) == SMBC_STATUS_SUCCESS);
        if (Round == 2)
        {
            HOST_CHECK(CloseHandleOf(Handle) == SMBC_STATUS_SUCCESS);
            Open("server", "data", "file", &Handle);
            Clock += 10000;
        }
        for (i = 0; i < ARRAYSIZE(Kept); i++)
        {
            Sent[Query] = 0;
            Status = QueryFile(Handle, Kept[i].Class, Buffer, Kept[i].Length, &Returned);
            HOST_CHECK_MSG(Status == SMBC_STATUS_SUCCESS && Sent[Query] == (Round != 0) &&
                           Returned == (Round != 0 ? min(Kept[i].Length, sizeof(QueryAnswer)) : Kept[i].Length),
                           "round %u class %u: %08X, %u queries, %u bytes", Round, Kept[i].Class, (unsigned)Status,
                           Sent[Query], Returned);
        }
    }
    HOST_CHECK(CloseHandleOf(Handle) == SMBC_STATUS_SUCCESS);
    Stop();
}

/* ---- files that are kept open under a lease ---- */

#define CHANGE    (FILE_WRITE_DATA | SYNCHRONIZE)

static NTSTATUS OpenAs(const char *Path, ULONG Access, ULONG Share, ULONG Disposition, ULONG Options, ULONGLONG *Handle)
{
    SMB2_CREATE_PARAMS Params = { 0 };
    SMB2_CREATE_RESULT Result;
    NTSTATUS Status;
    ULONG Used = 0, Length;

    Params.DesiredAccess = Access;
    Params.ShareAccess = Share;
    Params.CreateDisposition = Disposition;
    Params.CreateOptions = Options;
    RtlZeroMemory(&Record, sizeof(Record));
    Record.Header.LogonId = Luid;
    Region(&Record.Header.Server, &Used, "server");
    Region(&Record.Header.Share, &Used, "data");
    Region(&Record.Header.Path, &Used, Path);
    Status = SmbcEngineCreate(Upcall, &Params, (PUCHAR)&Result, sizeof(Result), &Length);
    *Handle = Result.Handle;
    HOST_CHECK(Status != SMBC_STATUS_SUCCESS || (Result.CreateAction == CreateAction && Result.EndOfFile.QuadPart == FILE_SIZE));
    return Status;
}

static ULONGLONG Reader(const char *Path)
{
    ULONGLONG Handle;

    HOST_CHECK(OpenAs(Path, FILE_GENERIC_READ, SHARE_ALL, FILE_OPEN, FILE_NON_DIRECTORY_FILE, &Handle) == SMBC_STATUS_SUCCESS);
    return Handle;
}

static void ReadAndClose(const char *Path) { HOST_CHECK(CloseHandleOf(Reader(Path)) == SMBC_STATUS_SUCCESS); }

static void Leases(void)
{
    Start();
    Dialect = SMB2_VERSION_0311;
    LeaseOffer = SMB2_LEASE_READ_CACHING | SMB2_LEASE_HANDLE_CACHING;
}


/* everything on its way to the server gets there and is answered */
static void Settle(void)
{
    BOOL More = TRUE;

    /* an answer can be the reason of another request */
    while (More)
    {
        EnterCriticalSection(&Only()->Lock);
        if (Server != NULL)
            smb2_service_fd(Server, 0, 0);
        LeaveCriticalSection(&Only()->Lock);
        for (More = FALSE; Server != NULL && Answer(Server); More = TRUE)
            ;
    }
}

static void Break(const uint8_t *Key, uint32_t From, uint32_t To, BOOL Wait)
{
    struct smb2_oplock_or_lease_break_reply Notice = { 0 };
    uint8_t Level;
    uint32_t State = 0;

    Notice.break_type = SMB2_BREAK_TYPE_LEASE_NOTIFICATION;
    Notice.lock.lease.flags = Wait ? 1 : 0;
    memcpy(Notice.lock.lease.lease_key, Key, 16);
    Notice.lock.lease.current_lease_state = From;
    Notice.lock.lease.new_lease_state = To;
    EnterCriticalSection(&Only()->Lock);
    Server->Break(Server, 0, &Notice, &Level, &State);
    LeaveCriticalSection(&Only()->Lock);
    HOST_CHECK(State == SMB2_LEASE_STATE_NO_AUTO_ACK);
    Settle();
}

#define SAW(Text) HOST_CHECK_MSG(strcmp(Journal, Text) == 0, "line %d: the server saw \"%s\", not \"%s\"", __LINE__, Journal, Text)

/* a file counts once, however often it is open, and also while it is kept; a drive that goes away asks for the open ones */
static void TestFilesCount(void)
{
    static const PCWSTR Data = L"\\\\server\\data";
    ULONGLONG Handle, Again, Other, Root;

    Leases();
    HOST_CHECK(SmbcFilesCount(&Luid, Data) == 0);
    Drive = 'X';
    Handle = Reader("f");
    HOST_CHECK(SmbcFilesCount(&Luid, Data) == 1);
    Drive = 0;
    Again = Reader("F");
    HOST_CHECK(SmbcFilesCount(&Luid, Data) == 1);
    Other = Reader("dir\\f");
    HOST_CHECK(SmbcFilesCount(&Luid, Data) == 2);
    HOST_CHECK(CloseHandleOf(Again) == SMBC_STATUS_SUCCESS && Only()->HeldCount == 1);
    HOST_CHECK(SmbcFilesCount(&Luid, Data) == 2);
    HOST_CHECK(CloseHandleOf(Handle) == SMBC_STATUS_SUCCESS && Only()->HeldCount == 2);
    HOST_CHECK(SmbcFilesCount(&Luid, Data) == 2 && SmbcOpensCount(&Luid, 'X') == 0);
    HOST_CHECK(CloseHandleOf(Other) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(SmbcFilesCount(&Luid, Data) == 2 && Only()->OpenCount == 0);
    HOST_CHECK(OpenAs("", FILE_GENERIC_READ, SHARE_ALL, FILE_OPEN, FILE_DIRECTORY_FILE, &Root) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(SmbcFilesCount(&Luid, Data) == 3);
    HOST_CHECK(CloseHandleOf(Root) == SMBC_STATUS_SUCCESS && SmbcFilesCount(&Luid, Data) == 2);
    DropAll("the cable is out");
    HOST_CHECK(SmbcFilesCount(&Luid, Data) == 0);
    Stop();
}

/* a user may have thousands of files open, and everybody waits while they are counted */
static void TestManyFilesCount(void)
{
    static ULONGLONG Handles[2000];
    char Path[16];
    ULONG i;

    Start();
    for (i = 0; i < ARRAYSIZE(Handles); i++)
    {
        snprintf(Path, sizeof(Path), "%s%u", i % 2 ? "F" : "f", i / 2);
        Open("server", "data", Path, &Handles[i]);
    }
    Compares = 0;
    HOST_CHECK(SmbcFilesCount(&Luid, L"\\\\server\\data") == ARRAYSIZE(Handles) / 2);
    HOST_CHECK_MSG(Compares < 50 * ARRAYSIZE(Handles), "%u comparisons", Compares);
    for (i = 0; i < ARRAYSIZE(Handles); i++)
        CloseHandleOf(Handles[i]);
    Stop();
}

/* a server that nobody uses is not remembered, and one that somebody else looks at is */
static void TestUnlist(void)
{
    LUID Another = { 77, 0 }, Third = { 78, 0 };
    PSMBC_SESSION Session, Same, *All;

    Start();
    Session = SmbcSessionAcquire(L"nowhere", &Another);
    Same = SmbcSessionAcquire(L"NOWHERE", &Another);
    HOST_CHECK(Session == Same);
    SmbcSessionRelease(Same);
    /* the account of one user is none for another */
    Same = SmbcSessionAcquire(L"nowhere", &Third);
    HOST_CHECK(Session != Same && !Same->HaveCred && Same->LogonId.LowPart == Third.LowPart);
    SmbcSessionUnlist(Same);
    SmbcSessionRelease(Same);
    Same = SmbcSessionAcquire(L"NOWHERE", &Another);
    HOST_CHECK(Session == Same);
    SmbcSessionUnlist(Session);
    HOST_CHECK(Session->Listed);
    SmbcSessionRelease(Same);
    SmbcSessionUnlist(Session);
    HOST_CHECK(!Session->Listed && Session->References == 1);
    HOST_CHECK(SmbcSessionsSnapshot(&All) == 0);
    free(All);
    SmbcSessionRelease(Session);
    Stop();
}

static ULONG Stream(ULONGLONG Handle, ULONGLONG *Offset, ULONG Count)
{
    ULONG Returned, Reads = Sent[Read];

    for (; Count != 0; Count--, *Offset += CHUNK)
        HOST_CHECK(ReadAt(Handle, *Offset, CHUNK, &Returned) == SMBC_STATUS_SUCCESS && Returned == CHUNK);
    return Sent[Read] - Reads;
}

/* What was read ahead is as good as the server's promise to say when another client writes, and no longer */
static void TestReadAheadLease(void)
{
    ULONGLONG Offset = 0;
    UCHAR Key[16];

    ReadLeases();
    First = Reader("a");
    memcpy(Key, Asked.LeaseKey, sizeof(Key));
    Stream(First, &Offset, 4);
    HOST_CHECK(Windows() == 1);
    Break(Key, SMB2_LEASE_READ_CACHING, 0, FALSE);
    HOST_CHECK_MSG(Windows() == 0, "another client writes, and %d windows are left", (int)Windows());
    HOST_CHECK(Stream(First, &Offset, 1) != 0);
    HOST_CHECK_MSG(Stream(First, &Offset, 4) == 4 && Windows() == 0, "without a lease every read is the server's");
    Stop();

    /* a server that promises nothing */
    Start();
    Offset = 0;
    First = Reader("a");
    HOST_CHECK_MSG(Stream(First, &Offset, 5) == 5 && Windows() == 0, "no lease: %d windows", (int)Windows());
    Stop();

    /* the same computer empties the file */
    ReadLeases();
    Offset = 0;
    First = Reader("a");
    Stream(First, &Offset, 4);
    HOST_CHECK(Windows() == 1);
    CreateAction = FILE_OVERWRITTEN;
    HOST_CHECK(OpenAs("a", CHANGE, SHARE_ALL, FILE_OVERWRITE_IF, FILE_NON_DIRECTORY_FILE, &Second) == SMBC_STATUS_SUCCESS);
    CreateAction = FILE_OPENED;
    HOST_CHECK_MSG(Windows() == 0, "the file was emptied, and %d windows are left", (int)Windows());
    HOST_CHECK(Stream(First, &Offset, 1) != 0);
    Stop();
}

static void TestHeldReopen(void)
{
    static const struct { const char *Name; uint16_t Dialect; uint32_t Offer; ULONG Access, Options, Attributes; BOOL Kept, Asks; } Cases[] =
    {
        { "leases",          SMB2_VERSION_0311, 3, FILE_GENERIC_READ, 0, 0, TRUE, TRUE },
        { "2.1",             SMB2_VERSION_0210, 3, FILE_GENERIC_READ, 0, 0, TRUE, TRUE },
        { "2.0.2",           SMB2_VERSION_0202, 3, FILE_GENERIC_READ, 0, 0, FALSE, FALSE },
        { "none granted",    SMB2_VERSION_0311, 0, FILE_GENERIC_READ, 0, 0, FALSE, TRUE },
        { "data only",       SMB2_VERSION_0311, 1, FILE_GENERIC_READ, 0, 0, FALSE, TRUE },
        { "attributes",      SMB2_VERSION_0311, 3, FILE_READ_ATTRIBUTES, FILE_OPEN_REPARSE_POINT, 0, TRUE, TRUE },
        { "generic",         SMB2_VERSION_0311, 3, GENERIC_READ | GENERIC_EXECUTE, 0, 0, TRUE, TRUE },
        { "write",           SMB2_VERSION_0311, 3, FILE_GENERIC_READ | FILE_WRITE_DATA, 0, 0, FALSE, TRUE },
        { "attribute write", SMB2_VERSION_0311, 3, FILE_WRITE_ATTRIBUTES, 0, 0, FALSE, FALSE },
        { "delete",          SMB2_VERSION_0311, 3, DELETE, 0, 0, FALSE, FALSE },
        { "all allowed",     SMB2_VERSION_0311, 3, MAXIMUM_ALLOWED, 0, 0, FALSE, FALSE },
        { "all",             SMB2_VERSION_0311, 3, GENERIC_ALL, 0, 0, FALSE, TRUE },
        { "delete on close", SMB2_VERSION_0311, 3, FILE_GENERIC_READ, FILE_DELETE_ON_CLOSE, 0, FALSE, FALSE },
        { "folder",          SMB2_VERSION_0311, 3, FILE_GENERIC_READ, FILE_DIRECTORY_FILE, 0, FALSE, FALSE },
        { "turns out a folder", SMB2_VERSION_0311, 3, FILE_GENERIC_READ, 0, FILE_ATTRIBUTE_DIRECTORY, FALSE, TRUE },
        { "link",            SMB2_VERSION_0311, 3, FILE_GENERIC_READ, 0, FILE_ATTRIBUTE_REPARSE_POINT, FALSE, TRUE },
    };
    ULONGLONG Handle, Again;
    ULONG i, Returned;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Leases();
        Dialect = Cases[i].Dialect;
        LeaseOffer = Cases[i].Offer;
        CreateAttributes = Cases[i].Attributes;
        HOST_CHECK(OpenAs("dir\\file", Cases[i].Access, SHARE_ALL, FILE_OPEN, Cases[i].Options, &Handle) == SMBC_STATUS_SUCCESS);
        /* a server that gave a lease leaves the byte-range locks of its holder to the holder */
        HOST_CHECK_MSG((Asked.Oplock == SMB2_OPLOCK_LEVEL_LEASE) == (Cases[i].Asks), "%s: oplock %x", Cases[i].Name, Asked.Oplock);
        HOST_CHECK(CloseHandleOf(Handle) == SMBC_STATUS_SUCCESS);
        HOST_CHECK_MSG(Sent[Close] == !Cases[i].Kept, "%s: %u closes", Cases[i].Name, Sent[Close]);
        HOST_CHECK_MSG(Only()->OpenCount == 0, "%s: %d opens", Cases[i].Name, (int)Only()->OpenCount);
        HOST_CHECK(ReadAt(Handle, 0, 10, &Returned) == SMBC_STATUS_FILE_CLOSED);
        HOST_CHECK(OpenAs("DIR\\File", Cases[i].Access, SHARE_ALL, FILE_OPEN, Cases[i].Options, &Again) == SMBC_STATUS_SUCCESS);
        HOST_CHECK_MSG(Sent[Create] == 1 + !Cases[i].Kept, "%s: %u creates", Cases[i].Name, Sent[Create]);
        HOST_CHECK(Again != Handle);
        HOST_CHECK(ReadAt(Again, 100, 10, &Returned) == SMBC_STATUS_SUCCESS && Returned == 10);
        HOST_CHECK(CloseHandleOf(Again) == SMBC_STATUS_SUCCESS);
        Stop();
    }
}

/* a kept file answers only for an open the server would have let have the same handle */
static void TestHeldMatch(void)
{
    static const struct { const char *Name; ULONG Access, Share, Disposition, Options; const char *Seen; } Cases[] =
    {
        { "the same",       FILE_GENERIC_READ, SHARE_ALL, FILE_OPEN, 0, "" },
        { "less",           FILE_READ_ATTRIBUTES, SHARE_ALL, FILE_OPEN, 0, "" },
        { "or create",      FILE_GENERIC_READ, SHARE_ALL, FILE_OPEN_IF, 0, "" },
        { "for backup",     FILE_GENERIC_READ, SHARE_ALL, FILE_OPEN, FILE_OPEN_FOR_BACKUP_INTENT, "" },
        { "more rights",    FILE_GENERIC_READ | FILE_EXECUTE, SHARE_ALL, FILE_OPEN, 0, "f " },
        { "shares less",    FILE_GENERIC_READ, FILE_SHARE_READ, FILE_OPEN, 0, "f " },
        { "shares nothing", FILE_GENERIC_READ, 0, FILE_OPEN, 0, "-close f " },
        { "writes",         CHANGE, SHARE_ALL, FILE_OPEN, 0, "-close f " },
        { "replaces",       FILE_GENERIC_READ, SHARE_ALL, FILE_OVERWRITE_IF, 0, "-close f " },
        { "deletes",        DELETE, SHARE_ALL, FILE_OPEN, FILE_DELETE_ON_CLOSE, "-close f " },
        { "wants a folder", FILE_GENERIC_READ, SHARE_ALL, FILE_OPEN, FILE_DIRECTORY_FILE, "f " },
    };
    ULONGLONG Handle;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Leases();
        ReadAndClose("f");
        Journal[0] = 0;
        HOST_CHECK(OpenAs("f", Cases[i].Access, Cases[i].Share, Cases[i].Disposition, Cases[i].Options, &Handle) ==
                   SMBC_STATUS_SUCCESS);
        HOST_CHECK_MSG(strcmp(Journal, Cases[i].Seen) == 0, "%s: the server saw \"%s\"", Cases[i].Name, Journal);
        Stop();
    }

    /* opened for backup, it may not serve somebody who did not ask for that */
    Leases();
    HOST_CHECK(OpenAs("f", FILE_GENERIC_READ, SHARE_ALL, FILE_OPEN, FILE_OPEN_FOR_BACKUP_INTENT, &Handle) == SMBC_STATUS_SUCCESS);
    CloseHandleOf(Handle);
    Journal[0] = 0;
    ReadAndClose("f");
    SAW("f ");
    ReadAndClose("other");
    SAW("f other ");
    Stop();

    /* a kept file that shares nothing goes before anybody else opens it */
    Leases();
    HOST_CHECK(OpenAs("f", FILE_GENERIC_READ, 0, FILE_OPEN, 0, &Handle) == SMBC_STATUS_SUCCESS);
    CloseHandleOf(Handle);
    ReadAndClose("f");
    SAW("-other f -close f ");
    Stop();
}

/* a new file gets the descriptor of its creator, next to a lease and when the lease is refused too */
static void TestCreateSecurity(void)
{
    static const ULONG Lengths[] = { 0, 20, 21, 40, 64 };
    SMB2_CREATE_PARAMS Params = { FILE_READ_DATA };
    SMB2_CREATE_RESULT Result;
    ULONG Used, i, Round;

    for (Round = 0; Round < 4; Round++)
        for (i = 0; i < ARRAYSIZE(Lengths); i++)
        {
            if (Round == 0)
                Start();
            else
                Leases();
            LeaseRefused = Round == 3;
            Params.DesiredAccess = Round == 2 ? DELETE : FILE_READ_DATA;
            Params.ShareAccess = FILE_SHARE_READ;
            Params.CreateDisposition = FILE_OPEN_IF;
            RtlZeroMemory(&Record, sizeof(Record));
            Record.Header.LogonId = Luid;
            Used = 0;
            Region(&Record.Header.Server, &Used, "server");
            Region(&Record.Header.Share, &Used, "data");
            Region(&Record.Header.Path, &Used, "new");
            Record.Header.Data.Offset = FIELD_OFFSET(__typeof__(Record), Text) + Used * sizeof(WCHAR);
            Record.Header.Data.Length = Lengths[i];
            memset((PUCHAR)&Record + Record.Header.Data.Offset, 0x30 + i, Lengths[i]);
            HOST_CHECK(SmbcEngineCreate(Upcall, &Params, (PUCHAR)&Result, sizeof(Result), &Used) == SMBC_STATUS_SUCCESS && Result.Handle != 0);
            HOST_CHECK_MSG(DescriptorLength == Lengths[i], "round %u: %u of %u bytes", Round, DescriptorLength, Lengths[i]);
            HOST_CHECK(Lengths[i] == 0 || (Descriptor[0] == 0x30 + i && Descriptor[Lengths[i] - 1] == 0x30 + i));
            HOST_CHECK((Asked.LeaseState != 0) == (Round == 1) && Sent[Create] == (Round == 3 ? 2 : 1));
            HOST_CHECK(CloseHandleOf(Result.Handle) == SMBC_STATUS_SUCCESS);
            LeaseRefused = FALSE;
            Stop();
        }
}

/* nothing is kept that would stand in the way of a change made here */
/* a name without a folder stays in the one that the file is in, which an earlier rename may have changed */
static PSMBC_OPEN Watched;
static PSTR WatchedPath;
static ULONG FreeChanges;

/* who counts the open files has the lock of the tables only */
static VOID PathWatch(LPCRITICAL_SECTION Lock, BOOL Entered)
{
    if (Watched == NULL || Lock != &g_TablesLock)
        return;
    if (Entered && Lock->RecursionCount == 0 && Watched->Path != WatchedPath)
        FreeChanges++;
    WatchedPath = Watched->Path;
}

static void TestRenameTwice(void)
{
    static const struct { const char *Name; ULONG Class, Flags; const char *Sent, *Path; } Steps[] =
    {
        { "b", SMBC_FILE_RENAME_INFORMATION, SMB2_SET_INFO_FLAG_SAME_FOLDER, "dir\\b", "dir\\b" },
        { "dir\\sub\\c", SMBC_FILE_RENAME_INFORMATION, 0, "dir\\sub\\c", "dir\\sub\\c" },
        { "d", SMBC_FILE_RENAME_INFORMATION, SMB2_SET_INFO_FLAG_SAME_FOLDER, "dir\\sub\\d", "dir\\sub\\d" },
        { "e", SMBC_FILE_LINK_INFORMATION, SMB2_SET_INFO_FLAG_SAME_FOLDER, "dir\\sub\\e", "dir\\sub\\d" },
        { "f", SMBC_FILE_RENAME_INFORMATION, 0, "f", "f" },
        { "g", SMBC_FILE_RENAME_INFORMATION, SMB2_SET_INFO_FLAG_SAME_FOLDER, "g", "g" },
    };
    struct { SMB2_UPCALL_HEADER Header; WCHAR Text[16]; } Rename = { { 0 } };
    SMB2_SET_INFO_PARAMS Params = { 0 };
    ULONGLONG Handle;
    PSMBC_OPEN Open;
    ULONG i, k;

    Leases();
    HOST_CHECK(OpenAs("dir\\a", DELETE | SYNCHRONIZE, SHARE_ALL, FILE_OPEN, 0, &Handle) == SMBC_STATUS_SUCCESS);
    Rename.Header.Handle = Handle;
    Rename.Header.Path.Offset = FIELD_OFFSET(__typeof__(Rename), Text);
    HOST_CHECK(SmbcOpenEnter(&(SMB2_UPCALL_HEADER){ .Handle = Handle }, &Open) == SMBC_STATUS_SUCCESS);
    FreeChanges = 0;
    WatchedPath = Open->Path;
    Watched = Open;
    SmbcOpenLeave(Open);
    for (i = 0; i < ARRAYSIZE(Steps); i++)
    {
        char Name[64] = "";

        for (k = 0; Steps[i].Name[k] != 0; k++)
            Rename.Text[k] = Steps[i].Name[k];
        Rename.Header.Path.Length = k * sizeof(WCHAR);
        Params.FileInformationClass = Steps[i].Class;
        Params.Flags = Steps[i].Flags;
        HOST_CHECK(SmbcEngineSetInfo(&Rename.Header, &Params) == SMBC_STATUS_SUCCESS);
        for (k = 0; k < SetNameChars; k++)
            Name[k] = (char)SetName[k];
        HOST_CHECK_MSG(strcmp(Name, Steps[i].Sent) == 0, "step %u: the server is told \"%s\"", i, Name);
        HOST_CHECK(SmbcOpenEnter(&(SMB2_UPCALL_HEADER){ .Handle = Handle }, &Open) == SMBC_STATUS_SUCCESS);
        HOST_CHECK_MSG(strcmp(Open->Path, Steps[i].Path) == 0, "step %u: the file is \"%s\"", i, Open->Path);
        SmbcOpenLeave(Open);
    }
    Watched = NULL;
    HOST_CHECK_MSG(FreeChanges == 0, "%u names changed without the lock of the tables", (unsigned)FreeChanges);
    CloseHandleOf(Handle);
    Stop();
}

static void TestHeldChange(void)
{
    ULONGLONG Change, Handle, Folder;
    ULONG Used = 0;
    struct { SMB2_UPCALL_HEADER Header; WCHAR Text[16]; } Rename = { { 0 } };
    PSMBC_OPEN Renamed;
    SMB2_SET_INFO_PARAMS Params = { 0 };

    Leases();
    HOST_CHECK(OpenAs("f", CHANGE, SHARE_ALL, FILE_OPEN, 0, &Change) == SMBC_STATUS_SUCCESS);
    ReadAndClose("f");
    HOST_CHECK(Only()->HeldCount == 0 && Sent[Close] == 1);
    CloseHandleOf(Change);
    ReadAndClose("f");
    HOST_CHECK(Only()->HeldCount == 1 && Sent[Close] == 2);
    Stop();

    Leases();
    ReadAndClose("dir\\a");
    ReadAndClose("dir\\sub\\b");
    ReadAndClose("dir2\\c");
    Journal[0] = 0;
    HOST_CHECK(OpenAs("dir", FILE_LIST_DIRECTORY, SHARE_ALL, FILE_OPEN, FILE_DIRECTORY_FILE, &Handle) == SMBC_STATUS_SUCCESS);
    SAW("dir ");
    HOST_CHECK(OpenAs("DIR", DELETE | SYNCHRONIZE, SHARE_ALL, FILE_OPEN, FILE_DIRECTORY_FILE, &Folder) == SMBC_STATUS_SUCCESS);
    SAW("dir -close -close DIR ");
    HOST_CHECK(Only()->HeldCount == 1);
    ReadAndClose("dir\\a");
    ReadAndClose("dir2\\d");
    HOST_CHECK(Only()->HeldCount == 2);
    CloseHandleOf(Folder);
    ReadAndClose("dir\\a");
    HOST_CHECK(Only()->HeldCount == 3);
    Stop();

    /* the server deletes a file when its streams are closed too */
    Leases();
    ReadAndClose("f:s");
    ReadAndClose("f");
    ReadAndClose("fs");
    Journal[0] = 0;
    HOST_CHECK(OpenAs("F", DELETE | SYNCHRONIZE, SHARE_ALL, FILE_OPEN, 0, &Change) == SMBC_STATUS_SUCCESS);
    SAW("-close -close F ");
    HOST_CHECK(Only()->HeldCount == 1);
    ReadAndClose("f:s");
    HOST_CHECK(Only()->HeldCount == 1);
    CloseHandleOf(Change);
    Stop();

    /* a reader that was there before the change knows the size from before it; the server breaks no lease for its own key */
    Leases();
    First = Reader("f");
    Second = Reader("dir\\sub\\f");
    Handle = Reader("other");
    HOST_CHECK(OpenAs("F", CHANGE, SHARE_ALL, FILE_OPEN, 0, &Change) == SMBC_STATUS_SUCCESS);
    CloseHandleOf(Change);
    HOST_CHECK(OpenAs("dir", DELETE | SYNCHRONIZE, SHARE_ALL, FILE_OPEN, FILE_DIRECTORY_FILE, &Folder) == SMBC_STATUS_SUCCESS);
    CloseHandleOf(Folder);
    CloseHandleOf(First);
    CloseHandleOf(Second);
    HOST_CHECK_MSG(Only()->HeldCount == 0, "%u files from before a change are kept", Only()->HeldCount);
    CloseHandleOf(Handle);
    HOST_CHECK(Only()->HeldCount == 1);
    Stop();

    Leases();
    ReadAndClose("target");
    HOST_CHECK(OpenAs("source", DELETE | SYNCHRONIZE, SHARE_ALL, FILE_OPEN, 0, &Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(Only()->HeldCount == 1);
    Rename.Header.Handle = Handle;
    Rename.Header.Path.Offset = FIELD_OFFSET(__typeof__(Rename), Text);
    Rename.Header.Path.Length = 6 * sizeof(WCHAR);
    for (Used = 0; Used < 6; Used++)
        Rename.Text[Used] = "target"[Used];
    Params.FileInformationClass = SMBC_FILE_RENAME_INFORMATION;
    Params.Flags = SMB2_SET_INFO_FLAG_REPLACE_IF_EXISTS;
    Journal[0] = 0;
    HOST_CHECK(SmbcEngineSetInfo(&Rename.Header, &Params) == SMBC_STATUS_SUCCESS);
    SAW("-close -other ");
    HOST_CHECK(Only()->HeldCount == 0);

    /* a second name for the file: it keeps the first */
    Params.FileInformationClass = SMBC_FILE_LINK_INFORMATION;
    Params.Flags = 0;
    Rename.Text[0] = 'T';
    HOST_CHECK(SmbcEngineSetInfo(&Rename.Header, &Params) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(SetRequest.file_info_class == 11 && SetRequest.info_type == SMB2_0_INFO_FILE && SetRequest.buffer_length == 32 &&
               SetRequest.additional_information == 0);
    HOST_CHECK(SmbcOpenEnter(&(SMB2_UPCALL_HEADER){ .Handle = Handle }, &Renamed) == SMBC_STATUS_SUCCESS && strcmp(Renamed->Path, "target") == 0);
    SmbcOpenLeave(Renamed);
    Stop();

    Leases();
    Handle = Reader("f");
    {
        SMB2_LOCK_PARAMS Lock = { 0 };
        SMB2_UPCALL_HEADER Header = { 0 };

        Header.Handle = Handle;
        HOST_CHECK(SmbcEngineLock(&Header, &Lock) == SMBC_STATUS_SUCCESS);
    }
    CloseHandleOf(Handle);
    HOST_CHECK(Only()->HeldCount == 0 && Sent[Close] == 1);
    Stop();
}

/* the server takes the lease back: the file is closed first, and then the server is told */
static void TestHeldBreak(void)
{
    uint8_t Key[16], Another[16] = { 1, 2, 3 };
    ULONGLONG Handle;

    Leases();
    Handle = Reader("f");
    memcpy(Key, Asked.LeaseKey, 16);
    HOST_CHECK(Asked.LeaseState == 7);
    ReadAndClose("F");
    HOST_CHECK(memcmp(Key, Asked.LeaseKey, 16) == 0);
    HOST_CHECK(Only()->HeldCount == 1);
    ReadAndClose("g");
    HOST_CHECK(memcmp(Key, Asked.LeaseKey, 16) != 0 && Only()->HeldCount == 2);
    Journal[0] = 0;
    Break(Another, 3, 1, TRUE);
    SAW("-answer ");
    HOST_CHECK(Only()->HeldCount == 2);
    Journal[0] = 0;
    Break(Key, 3, 1, TRUE);
    SAW("-close -answer ");
    HOST_CHECK(Only()->HeldCount == 1);
    HOST_CHECK(Acknowledged.lease_state == 1 && Acknowledged.flags == 0 && memcmp(Acknowledged.lease_key, Key, 16) == 0);
    Journal[0] = 0;
    CloseHandleOf(Handle);
    SAW("-close ");
    HOST_CHECK(Only()->HeldCount == 1);
    ReadAndClose("f");
    HOST_CHECK(Only()->HeldCount == 2);
    Journal[0] = 0;
    Break(Asked.LeaseKey, 1, 0, FALSE);
    SAW("-close ");
    Stop();

    /* a server works on several requests at a time: it hears "go on" when it has closed all of them, not before */
    Leases();
    ReadAndClose("f");
    memcpy(Key, Asked.LeaseKey, 16);
    CloseHandleOf(Handle = Reader("f"));
    HOST_CHECK(Only()->HeldCount == 1);
    Silent[Close] = TRUE;
    Journal[0] = 0;
    Break(Key, 3, 0, TRUE);
    SAW("-close ");
    HOST_CHECK(Only()->HeldCount == 0);
    Silent[Close] = FALSE;
    Settle();
    SAW("-close -answer ");
    HOST_CHECK(Acknowledged.lease_state == 0 && memcmp(Acknowledged.lease_key, Key, 16) == 0);

    /* a connection that ends takes the answer with it */
    ReadAndClose("f");
    Silent[Close] = TRUE;
    Journal[0] = 0;
    Break(Asked.LeaseKey, 3, 0, TRUE);
    DropAll("the cable is out");
    Silent[Close] = FALSE;
    HOST_CHECK(strstr(Journal, "answer") == NULL);
    Stop();
}

static uint8_t OtherKeys[2][16];
static VOID OpenAnother(VOID)
{
    memcpy(OtherKeys[0], Asked.LeaseKey, 16);
    Second = Reader("h");
    memcpy(OtherKeys[1], Asked.LeaseKey, 16);
}
static VOID ReadAgain(VOID) { ReadAndClose("f"); }

/* a server may work on an open before it has worked on a CLOSE that was sent earlier (MS-SMB2 3.3.5.1) */
static void TestHeldInTheWay(void)
{
    struct { SMB2_UPCALL_HEADER Header; WCHAR Text[16]; } Rename = { { 0 } };
    SMB2_SET_INFO_PARAMS Params = { 0 };
    ULONGLONG Handle;
    ULONG i;

    Leases();
    ClosesLast = TRUE;
    ReadAndClose("f");
    HOST_CHECK(Only()->HeldCount == 1);
    HOST_CHECK(OpenAs("f", FILE_GENERIC_WRITE, 0, FILE_OVERWRITE_IF, 0, &Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK_MSG(InTheWay == 0, "%u opens met a file that was being closed", InTheWay);
    CloseHandleOf(Handle);

    /* the kept file is closed for its age, and the next program comes at once */
    ReadAndClose("f");
    EnterCriticalSection(&Only()->Lock);
    Only()->Held->Until = 0;
    SmbcHeldExpire(Only());
    LeaveCriticalSection(&Only()->Lock);
    HOST_CHECK(Only()->HeldCount == 0);
    HOST_CHECK(OpenAs("f", FILE_GENERIC_WRITE, 0, FILE_OVERWRITE_IF, 0, &Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK_MSG(InTheWay == 0, "%u opens met a file that was being closed", InTheWay);
    CloseHandleOf(Handle);

    /* somebody reads the file again while this one waits for the CLOSE */
    ReadAndClose("f");
    Meanwhile = ReadAgain;
    HOST_CHECK(OpenAs("f", FILE_GENERIC_WRITE, 0, FILE_OVERWRITE_IF, 0, &Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK_MSG(InTheWay == 0, "%u opens met a file that was being closed", InTheWay);
    CloseHandleOf(Handle);

    /* a file that does not stand in the way is not waited for */
    ReadAndClose("f");
    ReadAndClose("g");
    Journal[0] = 0;
    HOST_CHECK(OpenAs("f", CHANGE, SHARE_ALL, FILE_OPEN, 0, &Handle) == SMBC_STATUS_SUCCESS);
    SAW("-close f ");
    HOST_CHECK(Only()->HeldCount == 1);
    CloseHandleOf(Handle);
    Stop();

    Leases();
    ClosesLast = TRUE;
    ReadAndClose("target");
    HOST_CHECK(OpenAs("source", DELETE | SYNCHRONIZE, SHARE_ALL, FILE_OPEN, 0, &Handle) == SMBC_STATUS_SUCCESS);
    Rename.Header.Handle = Handle;
    Rename.Header.Path.Offset = FIELD_OFFSET(__typeof__(Rename), Text);
    Rename.Header.Path.Length = 6 * sizeof(WCHAR);
    for (i = 0; i < 6; i++)
        Rename.Text[i] = "target"[i];
    Params.FileInformationClass = SMBC_FILE_RENAME_INFORMATION;
    Params.Flags = SMB2_SET_INFO_FLAG_REPLACE_IF_EXISTS;
    HOST_CHECK(SmbcEngineSetInfo(&Rename.Header, &Params) == SMBC_STATUS_SUCCESS);
    HOST_CHECK_MSG(InTheWay == 0, "%u renames met a file that was being closed", InTheWay);
    Stop();

    /* the connection ends while the open waits */
    Leases();
    ReadAndClose("f");
    Silent[Close] = TRUE;
    Meanwhile = LoseServer;
    OpenAs("f", FILE_GENERIC_WRITE, 0, FILE_OVERWRITE_IF, 0, &Handle);
    Silent[Close] = FALSE;
    Stop();
}

/* A server may still be busy with the lease of the last open when it has answered that one. Every open of a file names one
 * key, and a file that nobody has open any more gets a new one (MS-SMB2 3.2.4.3, 3.2.5.7). */
static void TestLeaseKeys(void)
{
    uint8_t Key[16];
    ULONGLONG Handle;

    Leases();
    Answers[Create] = (int)SMBC_STATUS_STOPPED_ON_SYMLINK;
    HOST_CHECK(OpenAs("f", FILE_GENERIC_READ, SHARE_ALL, FILE_OPEN, 0, &Handle) != SMBC_STATUS_SUCCESS);
    HOST_CHECK(Asked.LeaseState != 0);
    memcpy(Key, Asked.LeaseKey, 16);
    First = Reader("f");
    HOST_CHECK_MSG(memcmp(Key, Asked.LeaseKey, 16) != 0, "the key of an open that failed is used again");
    memcpy(Key, Asked.LeaseKey, 16);

    /* while the file is open, by any spelling of its name */
    Second = Writer("F");
    HOST_CHECK(memcmp(Key, Asked.LeaseKey, 16) == 0);
    CloseHandleOf(First);
    First = Reader("f");
    HOST_CHECK(memcmp(Key, Asked.LeaseKey, 16) == 0);
    Handle = Reader("g");
    HOST_CHECK(memcmp(Key, Asked.LeaseKey, 16) != 0);
    CloseHandleOf(Handle);
    CloseHandleOf(Second);
    CloseHandleOf(First);
    HOST_CHECK(Only()->HeldCount == 1);

    /* nobody has it open any more */
    First = Reader("f");
    HOST_CHECK_MSG(memcmp(Key, Asked.LeaseKey, 16) != 0, "the key of a closed file is used again");
    memcpy(Key, Asked.LeaseKey, 16);
    CloseHandleOf(First);

    /* a file that is kept open here has its key still */
    HOST_CHECK(Only()->HeldCount == 2);
    HOST_CHECK(OpenAs("f", FILE_GENERIC_READ | FILE_GENERIC_EXECUTE, SHARE_ALL, FILE_OPEN, 0, &Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(memcmp(Key, Asked.LeaseKey, 16) == 0);

    /* two threads open it at the same time */
    CloseHandleOf(Handle);
    EnterCriticalSection(&Only()->Lock);
    SmbcHeldCloseAll(Only());
    LeaveCriticalSection(&Only()->Lock);
    Settle();
    Meanwhile = OpenAnother;
    First = Reader("h");
    HOST_CHECK_MSG(memcmp(OtherKeys[0], OtherKeys[1], 16) == 0, "two opens of one file have two keys");
    CloseHandleOf(First);
    CloseHandleOf(Second);
    Stop();
}

static void ONE_KEY(int Line, const char *What)
{
    HOST_CHECK_MSG(OwnBreaks == 0, "line %d, %s: %u opens broke a lease of this client", Line, What, OwnBreaks);
    HOST_CHECK_MSG(OldKeys == 0, "line %d, %s: %u opens named a key that was over", Line, What, OldKeys);
    OwnBreaks = OldKeys = 0;
}

static void RenameTo(ULONGLONG Handle, const char *Name)
{
    struct { SMB2_UPCALL_HEADER Header; WCHAR Text[16]; } Rename = { { 0 } };
    SMB2_SET_INFO_PARAMS Params = { 0 };
    ULONG i;

    Rename.Header.Handle = Handle;
    Rename.Header.Path.Offset = FIELD_OFFSET(__typeof__(Rename), Text);
    for (i = 0; Name[i] != 0; i++)
        Rename.Text[i] = Name[i];
    Rename.Header.Path.Length = i * sizeof(WCHAR);
    Params.FileInformationClass = SMBC_FILE_RENAME_INFORMATION;
    HOST_CHECK(SmbcEngineSetInfo(&Rename.Header, &Params) == SMBC_STATUS_SUCCESS);
}

static VOID OpenDuringClose(VOID) { Second = Reader("f"); }

/* the key of a file lives as long as the server has the file open for this client, whatever it is called by then */
static void TestLeaseKeyLives(void)
{
    uint8_t Key[16];
    ULONGLONG Handle, Third;
    ULONG Done;

    /* two opens at once, and one more */
    Leases();
    Meanwhile = OpenDuringClose;
    First = Reader("f");
    Third = Writer("f");
    ONE_KEY(__LINE__, "opens at once");
    CloseHandleOf(Third);
    CloseHandleOf(Second);
    CloseHandleOf(First);

    /* the kept file is being closed for its age when it is read again */
    ReadAndClose("f");
    HOST_CHECK(Only()->HeldCount == 1);
    EnterCriticalSection(&Only()->Lock);
    Only()->Held->Until = 0;
    SmbcHeldExpire(Only());
    LeaveCriticalSection(&Only()->Lock);
    HOST_CHECK(Only()->HeldCount == 0);
    First = Reader("f");
    ONE_KEY(__LINE__, "an open during the delayed close");

    /* and after the server has confirmed it */
    CloseHandleOf(First);
    HOST_CHECK(Only()->HeldCount == 1);
    EnterCriticalSection(&Only()->Lock);
    SmbcHeldCloseAll(Only());
    LeaveCriticalSection(&Only()->Lock);
    Settle();
    First = Reader("f");
    ONE_KEY(__LINE__, "an open after the close");
    CloseHandleOf(First);

    /* a file that is not kept, and another thread */
    First = Writer("f");
    Meanwhile = OpenDuringClose;
    CloseHandleOf(First);
    ONE_KEY(__LINE__, "an open during a close");
    CloseHandleOf(Second);
    Stop();

    /* an open without a lease keeps no key alive */
    Leases();
    HOST_CHECK(OpenAs("f", FILE_GENERIC_READ | DELETE, SHARE_ALL, FILE_OPEN, FILE_DELETE_ON_CLOSE, &Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(Asked.LeaseState == 0);
    First = Writer("f");
    CloseHandleOf(First);
    First = Writer("f");
    ONE_KEY(__LINE__, "an open without a lease");
    CloseHandleOf(First);
    CloseHandleOf(Handle);
    Stop();

    /* nor does a file of a drive that was disconnected by force */
    Leases();
    Drive = 'X';
    HOST_CHECK(Open("server", "data", "f", &First) == SMBC_STATUS_SUCCESS && Asked.LeaseState != 0);
    Drive = 0;
    SmbcOpensRevoke(&Luid, L'X');
    HOST_CHECK(Sent[Close] == 1);
    Second = Writer("f");
    ONE_KEY(__LINE__, "a drive that is gone");
    CloseHandleOf(First);
    CloseHandleOf(Second);
    Stop();

    /* the key moves with a file that gets another name, and does not stay with the old one */
    Leases();
    HOST_CHECK(OpenAs("f", CHANGE | DELETE, SHARE_ALL, FILE_OPEN, 0, &First) == SMBC_STATUS_SUCCESS);
    memcpy(Key, Asked.LeaseKey, 16);
    RenameTo(First, "moved");
    Second = Writer("moved");
    HOST_CHECK_MSG(Asked.LeaseState != 0 && memcmp(Key, Asked.LeaseKey, 16) == 0, "a renamed file has another key");
    Third = Writer("f");
    HOST_CHECK_MSG(Asked.LeaseState != 0 && memcmp(Key, Asked.LeaseKey, 16) != 0, "a new file has the key of the renamed one");
    CloseHandleOf(Third);
    CloseHandleOf(Second);
    CloseHandleOf(First);
    Stop();

    /* a file that comes back after the connection was lost */
    Keeping();
    HOST_CHECK(OpenAs("f", CHANGE | DELETE, SHARE_ALL, FILE_OPEN, 0, &First) == SMBC_STATUS_SUCCESS);
    memcpy(Key, Asked.LeaseKey, 16);
    RenameTo(First, "moved");
    DropAll("the cable is out");
    HOST_CHECK(WriteTo(First, &Done) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(Claims == 1 && Refused == 0 && memcmp(Key, Asked.LeaseKey, 16) == 0);
    Second = Writer("moved");
    HOST_CHECK_MSG(memcmp(Key, Asked.LeaseKey, 16) == 0, "a file that came back has another key");
    CloseHandleOf(Second);
    CloseHandleOf(First);
    Second = Writer("moved");
    HOST_CHECK_MSG(memcmp(Key, Asked.LeaseKey, 16) != 0, "the key of a closed file is used again");
    CloseHandleOf(Second);
    RunOthers();
    StopKeeping();
}

static NTSTATUS LockAs(ULONGLONG Handle, ULONGLONG Offset, ULONGLONG Length, ULONG Flags)
{
    SMB2_LOCK_PARAMS Lock = { 0 };
    SMB2_UPCALL_HEADER Header = { 0 };

    Header.Handle = Handle;
    Lock.ByteOffset.QuadPart = Offset;
    Lock.Length = Length;
    Lock.Flags = Flags;
    return SmbcEngineLock(&Header, &Lock);
}

/* the server does not look at the locks of the holder of a read lease, and every open of a file here has the same lease */
static void TestLocks(void)
{
    static const struct { ULONGLONG Offset; ULONG Length; BOOL Free; } Reads[] =
    {
        { 100, 16, FALSE }, { 90, 11, FALSE }, { 115, 1, FALSE }, { 90, 50, FALSE }, { 104, 4, FALSE },
        { 90, 10, TRUE }, { 116, 10, TRUE }, { 0, 1, TRUE },
    };
    struct { SMB2_UPCALL_HEADER Header; SMB2_LOCK_ELEMENT Elements[2]; } List = { { 0 } };
    SMB2_LOCK_PARAMS Params = { 0 };
    ULONGLONG Another;
    NTSTATUS Status;
    ULONG i, Returned;

    Leases();
    First = Reader("f");
    Second = Reader("F");
    Another = Reader("g");
    HOST_CHECK(LockAs(First, 100, 16, SMB2_LOCK_FLAG_EXCLUSIVE) == SMBC_STATUS_SUCCESS);
    for (i = 0; i < ARRAYSIZE(Reads); i++)
    {
        Status = ReadAt(Second, Reads[i].Offset, Reads[i].Length, &Returned);
        HOST_CHECK_MSG(Status == (Reads[i].Free ? SMBC_STATUS_SUCCESS : SMBC_STATUS_FILE_LOCK_CONFLICT) &&
                       Returned == (Reads[i].Free ? Reads[i].Length : 0), "read %u: %x, %u bytes", i, (unsigned)Status, Returned);
        HOST_CHECK(ReadAt(First, Reads[i].Offset, Reads[i].Length, &Returned) == SMBC_STATUS_SUCCESS);
        HOST_CHECK(ReadAt(Another, Reads[i].Offset, Reads[i].Length, &Returned) == SMBC_STATUS_SUCCESS);
    }
    HOST_CHECK(ReadAt(Second, 100, 0, &Returned) == SMBC_STATUS_SUCCESS);

    /* a lock the server refused is none, and neither is one that another range's unlock leaves */
    Answers[Other] = (int)(NTSTATUS)0xC0000055;
    HOST_CHECK(LockAs(First, 300, 16, SMB2_LOCK_FLAG_EXCLUSIVE) == (NTSTATUS)0xC0000055);
    Answers[Other] = (int)0xC0000055;
    HOST_CHECK(LockAs(First, 100, 16, SMB2_LOCK_FLAG_UNLOCK) == (NTSTATUS)0xC0000055);
    Answers[Other] = 0;
    HOST_CHECK(ReadAt(Second, 300, 16, &Returned) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(ReadAt(Second, 100, 16, &Returned) == SMBC_STATUS_FILE_LOCK_CONFLICT);
    HOST_CHECK(LockAs(First, 100, 16, SMB2_LOCK_FLAG_UNLOCK) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(ReadAt(Second, 100, 16, &Returned) == SMBC_STATUS_SUCCESS);

    HOST_CHECK(LockAs(First, 100, 16, SMB2_LOCK_FLAG_SHARED) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(ReadAt(Second, 100, 16, &Returned) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(LockAs(First, 100, 16, SMB2_LOCK_FLAG_UNLOCK) == SMBC_STATUS_SUCCESS);

    /* to the end of everything, and no bytes at all, which a read may not go across */
    HOST_CHECK(LockAs(First, 200, ~0ull, SMB2_LOCK_FLAG_EXCLUSIVE) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(ReadAt(Second, 5000, 16, &Returned) == SMBC_STATUS_FILE_LOCK_CONFLICT);
    HOST_CHECK(ReadAt(Second, 199, 1, &Returned) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(LockAs(First, 200, ~0ull, SMB2_LOCK_FLAG_UNLOCK) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(LockAs(First, 200, 0, SMB2_LOCK_FLAG_EXCLUSIVE) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(ReadAt(Second, 190, 20, &Returned) == SMBC_STATUS_FILE_LOCK_CONFLICT);
    HOST_CHECK(ReadAt(Second, 190, 10, &Returned) == SMBC_STATUS_SUCCESS && ReadAt(Second, 200, 10, &Returned) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(LockAs(First, 200, 0, SMB2_LOCK_FLAG_UNLOCK) == SMBC_STATUS_SUCCESS);

    /* the list of an unlock of everything */
    HOST_CHECK(LockAs(First, 10, 5, SMB2_LOCK_FLAG_EXCLUSIVE) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(LockAs(First, 20, 5, SMB2_LOCK_FLAG_EXCLUSIVE) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(LockAs(First, 30, 5, SMB2_LOCK_FLAG_EXCLUSIVE) == SMBC_STATUS_SUCCESS);
    List.Elements[0].Offset = 10;
    List.Elements[1].Offset = 30;
    List.Elements[0].Length = List.Elements[1].Length = 5;
    List.Elements[0].Flags = List.Elements[1].Flags = SMB2_LOCK_FLAG_UNLOCK;
    List.Header.Handle = First;
    List.Header.Data.Offset = FIELD_OFFSET(__typeof__(List), Elements);
    List.Header.Data.Length = sizeof(List.Elements);
    Params.Count = 2;
    HOST_CHECK(SmbcEngineLock(&List.Header, &Params) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(ReadAt(Second, 10, 5, &Returned) == SMBC_STATUS_SUCCESS && ReadAt(Second, 30, 5, &Returned) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(ReadAt(Second, 20, 5, &Returned) == SMBC_STATUS_FILE_LOCK_CONFLICT);
    CloseHandleOf(First);
    HOST_CHECK(ReadAt(Second, 20, 5, &Returned) == SMBC_STATUS_SUCCESS);
    Stop();
}

/* Whoever has the range may keep it for a day: the wait for it ends with the server's answer, or with the caller */
static VOID CancelAndLook(VOID) { SmbcCallCancel(11); HOST_CHECK(Sent[Cancel] == 1); }

static void TestLockWaits(void)
{
    SMB2_UPCALL_HEADER Header = { 0 };
    SMB2_LOCK_PARAMS Params = { 0 };
    NTSTATUS Status;
    ULONGLONG Xid;
    SMBC_CALL Call;

    Start();
    HOST_CHECK(Open("server", "data", "f", &First) == SMBC_STATUS_SUCCESS);
    Waited = 0;
    HOST_CHECK(LockAs(First, 100, 16, SMB2_LOCK_FLAG_EXCLUSIVE) == SMBC_STATUS_SUCCESS);
    HOST_CHECK_MSG(Waited == INFINITE, "a lock is waited for %u ms", Waited);
    Waited = 0;
    HOST_CHECK(LockAs(First, 200, 16, SMB2_LOCK_FLAG_EXCLUSIVE | SMB2_LOCK_FLAG_FAIL_IMMEDIATELY) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(Waited != 0 && Waited <= SMB2_RDR_BUDGET_MS);
    Waited = 0;
    HOST_CHECK(LockAs(First, 200, 16, SMB2_LOCK_FLAG_UNLOCK) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(Waited != 0 && Waited <= SMB2_RDR_BUDGET_MS);

    /* called off while the server has it, and before: that one is never sent */
    Silent[Other] = TRUE;
    for (Xid = 11; Xid <= 13; Xid += 2)
    {
        Sent[Other] = Sent[Cancel] = 0;
        SmbcCallBegin(&Call, Xid);
        if (Xid == 13)
            SmbcCallCancel(13);
        else
            Meanwhile = CancelAndLook;
        Current = &Call;
        Status = LockAs(First, 300, 16, SMB2_LOCK_FLAG_EXCLUSIVE);
        Current = NULL;
        SmbcCallEnd(&Call);
        HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_CANCELLED && Sent[Other] == (Xid == 11) && Sent[Cancel] == (Xid == 11),
                       "call %u: 0x%08X, %u locks, %u cancels", (unsigned)Xid, (unsigned)Status, (unsigned)Sent[Other],
                       (unsigned)Sent[Cancel]);
        HOST_CHECK(Outstanding() == 0 && Only()->Commands == 0 && Only()->Watches == 0);
    }
    Silent[Other] = FALSE;

    /* one that came too late */
    Header.Opcode = SMB2_OP_LOCK;
    Header.Handle = First;
    Params.ByteOffset.QuadPart = 100;
    Params.Length = 16;
    Params.Flags = SMB2_LOCK_FLAG_EXCLUSIVE;
    LockRequests = 0;
    SmbcEngineTooLate(&Header, (PSMB2_UPCALL_PARAMS)&Params);
    HOST_CHECK(LockRequests == 1 && Locking.LockCount == 1 && Locking.Locks[0].offset == 100 && Locking.Locks[0].length == 16 &&
               Locking.Locks[0].flags == SMB2_LOCK_FLAG_UNLOCK);
    Params.Flags = SMB2_LOCK_FLAG_UNLOCK;
    SmbcEngineTooLate(&Header, (PSMB2_UPCALL_PARAMS)&Params);
    Params.Flags = 0;
    Params.Count = 1;
    SmbcEngineTooLate(&Header, (PSMB2_UPCALL_PARAMS)&Params);
    Params.Flags = SMB2_LOCK_FLAG_EXCLUSIVE;
    Params.Count = 0;
    Header.Opcode = SMB2_OP_FLUSH;
    SmbcEngineTooLate(&Header, (PSMB2_UPCALL_PARAMS)&Params);
    HOST_CHECK(LockRequests == 1);
    HOST_CHECK(CloseHandleOf(First) == SMBC_STATUS_SUCCESS);
    Stop();
}

/* A Samba server tells nobody who waits for a range that its owner has closed a file without a lease */
static void TestLockedClose(void)
{
    ULONG i;

    Start();
    HOST_CHECK(Open("server", "data", "f", &First) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(LockAs(First, 100, 16, SMB2_LOCK_FLAG_EXCLUSIVE) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(LockAs(First, 200, 16, SMB2_LOCK_FLAG_EXCLUSIVE) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(LockAs(First, 200, 16, SMB2_LOCK_FLAG_UNLOCK) == SMBC_STATUS_SUCCESS);
    LockRequests = 0;
    HOST_CHECK(CloseHandleOf(First) == SMBC_STATUS_SUCCESS);
    HOST_CHECK_MSG(LockRequests == 1 && ClosesBeforeLock == 0 && Sent[Close] == 1, "%u requests for locks, %u closes before", LockRequests, ClosesBeforeLock);
    HOST_CHECK(Locking.LockCount == 1 && Locking.Locks[0].offset == 100 && Locking.Locks[0].length == 16 &&
               Locking.Locks[0].flags == SMB2_LOCK_FLAG_UNLOCK);

    /* one without locks, and one with more than a request takes */
    LockRequests = 0;
    HOST_CHECK(Open("server", "data", "f", &First) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(CloseHandleOf(First) == SMBC_STATUS_SUCCESS && LockRequests == 0);
    HOST_CHECK(Open("server", "data", "f", &First) == SMBC_STATUS_SUCCESS);
    for (i = 0; i < SMBC_LOCKS_HERE + 1; i++)
        HOST_CHECK(LockAs(First, 100 * i, 16, SMB2_LOCK_FLAG_EXCLUSIVE) == SMBC_STATUS_SUCCESS);
    LockRequests = 0;
    HOST_CHECK(CloseHandleOf(First) == SMBC_STATUS_SUCCESS);
    HOST_CHECK_MSG(LockRequests == 2 && Locking.LockCount == 1, "%u requests, %u in the last", LockRequests, Locking.LockCount);
    HOST_CHECK(Locking.Locks[0].offset == 0);
    Stop();

}

static VOID OpenMeanwhile(VOID) { ReadAndClose("meanwhile"); }

static void TestHeldEnd(void)
{
    char Name[16];
    ULONG i;

    Leases();
    ReadAndClose("f");
    Clock += SMBC_HELD_MS - 1;
    ReadAndClose("f");
    HOST_CHECK(Sent[Create] == 1);
    Clock += SMBC_HELD_MS;
    ReadAndClose("f");
    HOST_CHECK_MSG(Sent[Create] == 2, "a file is kept too long: %u", Sent[Create]);
    Clock += SMBC_HELD_MS;
    Quiet = 2;
    Expired = 0;
    Sent[Close] = 0;
    EnterCriticalSection(&Only()->Lock);
    SmbcHeldExpire(Only());
    LeaveCriticalSection(&Only()->Lock);
    HOST_CHECK_MSG(Only()->Held == NULL && Sent[Close] == 2, "%u closes", Sent[Close]);
    Quiet = 0;
    Stop();

    Leases();
    ReadAndClose("f");
    DropAll("the cable is out");
    HOST_CHECK(Only()->Held == NULL);
    ReadAndClose("f");
    HOST_CHECK(Sent[Create] == 2 && Sent[Close] == 0);
    Stop();

    Leases();
    for (i = 0; i < SMBC_HELD_MAX + 5; i++)
    {
        snprintf(Name, sizeof(Name), "f%u", i);
        ReadAndClose(Name);
    }
    HOST_CHECK(Only()->HeldCount == SMBC_HELD_MAX && Sent[Close] == 5);
    ReadAndClose("f5");
    HOST_CHECK(Sent[Create] == SMBC_HELD_MAX + 5);
    ReadAndClose("f4");
    HOST_CHECK(Sent[Create] == SMBC_HELD_MAX + 6);
    Stop();

    /* the key belongs to a file that has another name now */
    Leases();
    LeaseRefused = TRUE;
    ReadAndClose("f");
    HOST_CHECK(Sent[Create] == 2 && Sent[Close] == 1 && Asked.Oplock == SMB2_OPLOCK_LEVEL_NONE);
    Stop();

    /* the share goes away under a kept file */
    Leases();
    ReadAndClose("f");
    Answers[Create] = (int)SMBC_STATUS_NETWORK_NAME_DELETED;
    ReadAndClose("g");
    HOST_CHECK(Only()->HeldCount == 1 && Sent[TreeConnect] == 2);
    ReadAndClose("f");
    HOST_CHECK(Sent[Create] == 4);
    Stop();

    Leases();
    Meanwhile = OpenMeanwhile;
    ReadAndClose("f");
    HOST_CHECK(Only()->HeldCount == 2);
    Stop();
}

/* ---- files that are not there ---- */

static const char *Listed[] = { "dir", "dir\\prog.exe", "dir\\Data.TXT", "dir\\later.dll", "dir\\x~1.txt", "dir\\caf\xC3\xA9", NULL };
static UCHAR Page[64 * 1024];
static ULONG Pages, PageAt;
static VOID (*WhileListing)(VOID);

static ULONG NameEntry(ULONG At, const char *Name, BOOL Last)
{
    SMBC_NAME_ENTRY *Entry = (SMBC_NAME_ENTRY *)(Page + At);
    ULONG Length = (ULONG)strlen(Name), i, Size = (FIELD_OFFSET(SMBC_NAME_ENTRY, FileName) + Length * 2 + 7) & ~7u;

    Entry->FileNameLength = Length * 2;
    for (i = 0; i < Length; i++)
        Entry->FileName[i] = Name[i];
    Entry->NextEntryOffset = Last ? 0 : Size;
    return Last ? FIELD_OFFSET(SMBC_NAME_ENTRY, FileName) + Length * 2 : Size;
}

static VOID ListFolder(struct smb2_pdu *Query, struct smb2_query_directory_reply *Reply)
{
    ULONG Used;

    HOST_CHECK(Query->Class == 12 && Query->Flags == 0);
    if (PageAt == Pages)
    {
        PageAt = 0;
        Answers[Directory] = 0;
        Reply->output_buffer_length = 0;
        return;
    }
    RtlZeroMemory(Page, sizeof(Page));
    if (PageAt == 0)
    {
        Used = NameEntry(0, ".", FALSE);
        Used += NameEntry(Used, "prog.exe", FALSE);
        Used += NameEntry(Used, "Data.TXT", TRUE);
    }
    else
        Used = NameEntry(0, "later.dll", TRUE);
    if (++PageAt == Pages)
        Answers[Directory] = (int)SMBC_STATUS_NO_MORE_FILES;
    Reply->output_buffer = Page;
    Reply->output_buffer_length = Used;
    if (WhileListing != NULL)
        WhileListing();
}

static NTSTATUS Look(const char *Path)
{
    ULONGLONG Handle;
    NTSTATUS Status = OpenAs(Path, FILE_READ_ATTRIBUTES, SHARE_ALL, FILE_OPEN, 0, &Handle);

    if (Status == SMBC_STATUS_SUCCESS)
        CloseHandleOf(Handle);
    return Status;
}

#define GONE SMBC_STATUS_OBJECT_NAME_NOT_FOUND

static void Names(ULONG Count)
{
    Start();
    Files = Listed;
    DirectoryAnswer = ListFolder;
    Pages = Count;
    PageAt = 0;
    WhileListing = NULL;
}

static void TestNames(void)
{
    static const char *const Asking[] = { "dir\\pr\xC3\xB6g.dll", "dir\\prog~1.dll", "dir\\prog.", "dir\\prog ", "dir\\p.dll:s",
                                          "dir\\@GMT-2026.12.22-09.00.00" };
    char Long[4 + 256 + 1] = "dir\\";
    ULONGLONG Handle;
    ULONG i;

    Names(2);
    HOST_CHECK(Look("dir\\a.dll") == GONE);
    SAW("-other dir\\a.dll ");
    HOST_CHECK(Look("dir\\b.dll") == GONE);
    SAW("-other dir\\a.dll dir\\b.dll dir -list -list -list -close ");
    Journal[0] = 0;
    HOST_CHECK(Look("dir\\c.dll") == GONE && Look("DIR\\a.dll") == GONE && Look("dir\\dat") == GONE);
    SAW("");
    HOST_CHECK(Look("dir\\PROG.exe") == SMBC_STATUS_SUCCESS && Look("dir\\data.txt") == SMBC_STATUS_SUCCESS &&
               Look("dir\\later.dll") == SMBC_STATUS_SUCCESS);
    HOST_CHECK(Sent[Create] == 6);
    for (i = 0; i < ARRAYSIZE(Asking); i++)
    {
        Sent[Create] = 0;
        Look(Asking[i]);
        HOST_CHECK_MSG(Sent[Create] == 1, "%s: %u", Asking[i], Sent[Create]);
    }
    /* a name that no folder can hold is not missing, it is wrong, and the server says so */
    memset(Long + 4, 'n', 255);
    Sent[Create] = 0;
    HOST_CHECK(Look(Long) == GONE && Sent[Create] == 0);
    Long[4 + 255] = 'n';
    Look(Long);
    HOST_CHECK(Sent[Create] == 1);
    Sent[Create] = 0;
    HOST_CHECK(Look("dir2\\c.dll") == GONE && Look("c.dll") == GONE && Look("dir\\sub\\c.dll") == GONE);
    HOST_CHECK(Sent[Create] == 3);
    /* a program that makes the file is not told that it is missing */
    Sent[Create] = 0;
    CreateAction = FILE_CREATED;
    Files = NULL;
    HOST_CHECK(OpenAs("dir\\c.dll", CHANGE, SHARE_ALL, FILE_OPEN_IF, 0, &Handle) == SMBC_STATUS_SUCCESS && Sent[Create] == 1);
    CreateAction = FILE_OPENED;
    HOST_CHECK(Look("dir\\c.dll") == SMBC_STATUS_SUCCESS && Sent[Create] == 2);
    Stop();

    Names(1);
    Look("dir\\a.dll");
    Look("dir\\b.dll");
    Clock += SMBC_NAMES_MS;
    Sent[Create] = 0;
    HOST_CHECK(Look("dir\\a.dll") == GONE && Sent[Create] == 1);
    Stop();
}

/* another PC makes a file; the program that is told of it by its watch looks for the file at once */
static void TestNamesWatched(void)
{
    static const char *const Later[] = { "dir", "dir\\theirs.txt", NULL };
    static const int Told[] = { SMBC_STATUS_SUCCESS, SMBC_STATUS_NOTIFY_ENUM_DIR };
    ULONG i, Returned;

    for (i = 0; i < ARRAYSIZE(Told); i++)
    {
        Names(1);
        HOST_CHECK(Open("server", "data", "dir", &First) == SMBC_STATUS_SUCCESS);
        HOST_CHECK(Look("dir\\theirs.txt") == GONE && Look("dir\\theirs.txt") == GONE && Sent[Directory] != 0);
        Files = Later;
        Silent[Notify] = TRUE;
        Meanwhile = CancelFirst;
        HOST_CHECK(Watch(First, 11, &Returned) == (NTSTATUS)SMBC_STATUS_CANCELLED);
        Silent[Notify] = FALSE;
        Sent[Create] = 0;
        HOST_CHECK(Look("dir\\theirs.txt") == GONE && Sent[Create] == 0);
        Answers[Notify] = Told[i];
        HOST_CHECK(Watch(First, 10, &Returned) == Told[i]);
        HOST_CHECK_MSG(Look("dir\\theirs.txt") == SMBC_STATUS_SUCCESS && Sent[Create] == 1, "answer %u", i);
        Stop();
    }
}

static VOID MakeFile(VOID)
{
    ULONGLONG Handle;

    CreateAction = FILE_CREATED;
    Files = NULL;
    HOST_CHECK(OpenAs("dir\\new.txt", CHANGE, SHARE_ALL, FILE_CREATE, 0, &Handle) == SMBC_STATUS_SUCCESS);
    CreateAction = FILE_OPENED;
}

static VOID MakeSoon(VOID) { WhileListing = NULL; Meanwhile = MakeFile; }

static VOID ListBroken(struct smb2_pdu *Query, struct smb2_query_directory_reply *Reply)
{
    static const ULONG Bad[][3] = { { 0, 0, 0xFFFFFFF0 }, { 4, 0, 2 }, { 0x7FFFFFF8, 0, 2 }, { 0, 0, 6 } };

    RtlZeroMemory(Page, sizeof(Page));
    memcpy(Page, Bad[PageAt], sizeof(Bad[0]));
    Reply->output_buffer = Page;
    Reply->output_buffer_length = 14;
}

static VOID ListEndless(struct smb2_pdu *Query, struct smb2_query_directory_reply *Reply)
{
    ULONG Used = 0;

    RtlZeroMemory(Page, sizeof(Page));
    while (Used < sizeof(Page) - 64)
        Used += NameEntry(Used, "name", FALSE);
    Used += NameEntry(Used, "name", TRUE);
    Reply->output_buffer = Page;
    Reply->output_buffer_length = Used;
}

static void TestNamesWrong(void)
{
    ULONG i;

    /* a file that is made while the list is read is not in it */
    Names(2);
    WhileListing = MakeSoon;
    Look("dir\\a.dll");
    Look("dir\\b.dll");
    HOST_CHECK(Sent[Directory] == 3 && Only()->Names == NULL);
    HOST_CHECK(Look("dir\\new.txt") == SMBC_STATUS_SUCCESS);
    Stop();

    /* a folder that may not be listed is asked for its list once */
    Names(1);
    Answers[Directory] = (int)SMBC_STATUS_ACCESS_DENIED;
    Look("dir\\a.dll");
    Look("dir\\b.dll");
    HOST_CHECK(Sent[Directory] == 1 && Sent[Close] == 1);
    HOST_CHECK(Look("dir\\c.dll") == GONE && Sent[Directory] == 1 && Sent[Create] == 4);
    Stop();

    for (i = 0; i < 4; i++)
    {
        Names(1);
        DirectoryAnswer = ListBroken;
        PageAt = i;
        Look("dir\\a.dll");
        Look("dir\\b.dll");
        HOST_CHECK_MSG(Sent[Directory] == 1 && !Only()->Names->Listed, "broken list %u was used", i);
        Stop();
    }

    Names(1);
    DirectoryAnswer = ListEndless;
    Look("dir\\a.dll");
    Look("dir\\b.dll");
    HOST_CHECK(Sent[Directory] == SMBC_NAMES_MAX / SMBC_NAMES_REPLY + 1 && !Only()->Names->Listed && Sent[Close] == 1);
    Stop();

    /* the folders do not pile up */
    Names(1);
    for (i = 0; i < 3 * SMBC_NAMES_FOLDERS; i++)
    {
        char Path[32];
        PSMBC_NAMES Folder;
        ULONG Count = 0;

        snprintf(Path, sizeof(Path), "d%u\\a", i);
        Look(Path);
        for (Folder = Only()->Names; Folder != NULL; Folder = Folder->Next)
            Count++;
        HOST_CHECK(Count == min(i + 1, SMBC_NAMES_FOLDERS));
    }
    Stop();
}

static NTSTATUS PipeWrite(ULONGLONG Handle, PULONG Written)
{
    struct { SMB2_UPCALL_HEADER Header; UCHAR Data[72]; } Ask = { { 0 } };
    SMB2_WRITE_PARAMS Params = { { { 0 } }, sizeof(Ask.Data) };

    Ask.Header.Handle = Handle;
    Ask.Header.Data.Offset = FIELD_OFFSET(__typeof__(Ask), Data);
    Ask.Header.Data.Length = sizeof(Ask.Data);
    return SmbcEngineWrite(&Ask.Header, &Params, Written);
}

static NTSTATUS PipeAs(ULONGLONG Xid, NTSTATUS (*Request)(ULONGLONG, PULONG), PULONG Returned)
{
    PSMBC_CALL Outer = Current;
    SMBC_CALL Call;
    NTSTATUS Status;

    SmbcCallBegin(&Call, Xid);
    Current = &Call;
    Status = Request(First, Returned);
    SmbcCallEnd(&Call);
    Current = Outer;
    return Status;
}

static NTSTATUS PipeRead(ULONGLONG Handle, PULONG Returned) { return ReadAt(Handle, 0, 512, Returned); }

static NTSTATUS PipeWait(ULONGLONG Handle, PULONG Returned)
{
    struct { SMB2_UPCALL_HEADER Header; UCHAR Data[14]; } Ask = { { 0 } };
    SMB2_FSCTL_PARAMS Params = { 0x00110018, 0 };
    UCHAR Nothing[1];

    Ask.Header.Handle = Handle;
    Ask.Header.Data.Offset = FIELD_OFFSET(__typeof__(Ask), Data);
    Ask.Header.Data.Length = sizeof(Ask.Data);
    return SmbcEngineControl(&Ask.Header, &Params, Nothing, 0, Returned);
}

static ULONG PipeWritten;
static VOID WriteToPipe(VOID) { OtherStatus = PipeWrite(First, &PipeWritten); Silent[Read] = FALSE; }

/* a pipe answers when it has something to say: nothing of it is read ahead, kept or given up on */
static void TestPipe(void)
{
    static const UCHAR All[16] = { 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 };
    ULONG Returned, i;

    Start();
    LeaseOffer = SMB2_LEASE_READ_CACHING | SMB2_LEASE_HANDLE_CACHING;
    Dialect = SMB2_VERSION_0311;
    HOST_CHECK(Open("server", "IPC$", "srvsvc", &First) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(Asked.Oplock == SMB2_OPLOCK_LEVEL_NONE && Asked.LeaseState == 0 && !strcmp(Asked.Name, "srvsvc"));
    for (i = 0; i < 20; i++)
        HOST_CHECK(PipeAs(20, PipeRead, &Returned) == SMBC_STATUS_SUCCESS && Returned == 512 && Sent[Read] == i + 1);
    HOST_CHECK(Waited == INFINITE);
    Answers[Read] = (int)SMBC_STATUS_BUFFER_OVERFLOW;
    HOST_CHECK(PipeAs(20, PipeRead, &Returned) == (NTSTATUS)SMBC_STATUS_BUFFER_OVERFLOW && Returned == 512);
    Answers[Read] = 0;
    HOST_CHECK(PipeAs(20, PipeWrite, &Returned) == SMBC_STATUS_SUCCESS && Returned == 72 && Waited == INFINITE);

    /* the write that brings the answer goes past the read that waits for it */
    Silent[Read] = TRUE;
    Meanwhile = WriteToPipe;
    HOST_CHECK(PipeAs(20, PipeRead, &Returned) == SMBC_STATUS_SUCCESS && Returned == 512);
    HOST_CHECK(OtherStatus == SMBC_STATUS_SUCCESS && PipeWritten == 72 && Sent[Cancel] == 0);

    Silent[Read] = Silent[Write] = TRUE;
    Meanwhile = CancelFirst;
    HOST_CHECK(PipeAs(11, PipeRead, &Returned) == (NTSTATUS)SMBC_STATUS_CANCELLED && Returned == 0 && Sent[Cancel] == 1);
    Meanwhile = CancelFirst;
    HOST_CHECK(PipeAs(11, PipeWrite, &Returned) == (NTSTATUS)SMBC_STATUS_CANCELLED && Returned == 0 && Sent[Cancel] == 2);
    Silent[Read] = Silent[Write] = FALSE;
    HOST_CHECK(CloseHandleOf(First) == SMBC_STATUS_SUCCESS && Sent[Close] == 1 && Only()->HeldCount == 0);

    /* a name that is missing now may be there in a moment */
    for (i = 0; i < 3; i++)
    {
        Answers[Create] = (int)SMBC_STATUS_OBJECT_NAME_NOT_FOUND;
        HOST_CHECK(Open("server", "IPC$", "none", &First) == (NTSTATUS)SMBC_STATUS_OBJECT_NAME_NOT_FOUND && Sent[Create] == i + 2);
    }
    HOST_CHECK(Sent[Directory] == 0);

    /* the place to wait for a pipe is no file of the server */
    HOST_CHECK(Open("server", "ipc$", "", &First) == SMBC_STATUS_SUCCESS && Sent[Create] == 4);
    HOST_CHECK(PipeAs(20, PipeWait, &Returned) == SMBC_STATUS_SUCCESS && Waited == INFINITE);
    HOST_CHECK(ControlRequest.ctl_code == 0x00110018 && !memcmp(ControlRequest.file_id, All, sizeof(All)));
    Silent[Control] = TRUE;
    Meanwhile = CancelFirst;
    HOST_CHECK(PipeAs(11, PipeWait, &Returned) == (NTSTATUS)SMBC_STATUS_CANCELLED && Sent[Cancel] == 3);
    Silent[Control] = FALSE;
    HOST_CHECK(CloseHandleOf(First) == SMBC_STATUS_SUCCESS && Sent[Close] == 1);
    while (Answer(Server))
        ;
    HOST_CHECK(Outstanding() == 0);
    LeaseOffer = 0;
    Dialect = SMB2_VERSION_0202;
    Stop();
}

static VOID PipeCloseThenCancel(VOID) { OtherStatus = CloseHandleOf(First); SmbcCallCancel(11); }

/* A Samba server keeps a cancelled read of a pipe, and the close behind it, for as long as the pipe is silent. Windows 11
 * ends the read for its caller and goes on with the same connection. */
static void TestPipeDeafToCancel(void)
{
    static NTSTATUS (*const Requests[])(ULONGLONG, PULONG) = { PipeRead, PipeWrite, PipeWait };
    static const COMMAND Kinds[] = { Read, Write, Control };
    ULONG Returned, Calls, i;

    Start();
    HOST_CHECK(Open("server", "data", "a", &Second) == SMBC_STATUS_SUCCESS);
    for (i = 0; i < ARRAYSIZE(Requests); i++)
    {
        HOST_CHECK(Open("server", "IPC$", "srvsvc", &First) == SMBC_STATUS_SUCCESS);
        Silent[Kinds[i]] = Silent[Cancel] = Silent[Close] = TRUE;
        Calls = Sent[Cancel];
        Meanwhile = CancelFirst;
        HOST_CHECK(PipeAs(11, Requests[i], &Returned) == (NTSTATUS)SMBC_STATUS_CANCELLED && Returned == 0);
        HOST_CHECK(Sent[Cancel] == Calls + 1 && Only()->Commands == 0);
        Calls = Sent[Close];
        HOST_CHECK(CloseHandleOf(First) == SMBC_STATUS_SUCCESS && Sent[Close] == Calls + 1 && Only()->Commands == 0);
        HOST_CHECK(Outstanding() == 3 && Contexts == 1);

        /* what it says at last is nobody's */
        Silent[Kinds[i]] = Silent[Cancel] = Silent[Close] = FALSE;
        HOST_CHECK(ReadAt(Second, 600000 + i * CHUNK, 100, &Returned) == SMBC_STATUS_SUCCESS && Returned == 100);
        while (Answer(Server))
            ;
        HOST_CHECK(Outstanding() == 0 && Contexts == 1);
    }

    /* the close may reach the server before the cancel does */
    HOST_CHECK(Open("server", "IPC$", "srvsvc", &First) == SMBC_STATUS_SUCCESS);
    Silent[Read] = Silent[Cancel] = Silent[Close] = TRUE;
    Meanwhile = PipeCloseThenCancel;
    HOST_CHECK(PipeAs(11, PipeRead, &Returned) == (NTSTATUS)SMBC_STATUS_CANCELLED);
    HOST_CHECK(OtherStatus == SMBC_STATUS_SUCCESS && Contexts == 1);

    /* and a connection that ends takes along what is left on it */
    HOST_CHECK(Outstanding() == 3);
    Silent[Read] = Silent[Cancel] = Silent[Close] = FALSE;
    Stop();
}

/* Windows 11 never opens anything without this right: a Windows server refuses the audit right alone with another status */
static void TestAttributesRight(void)
{
    ULONGLONG Handle;

    Start();
    HOST_CHECK(OpenAs("file", ACCESS_SYSTEM_SECURITY, SHARE_ALL, FILE_OPEN, 0, &Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK_MSG(Asked.Access == (ACCESS_SYSTEM_SECURITY | FILE_READ_ATTRIBUTES), "0x%X", (unsigned)Asked.Access);
    HOST_CHECK(CloseHandleOf(Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(Open("server", "IPC$", "srvsvc", &Handle) == SMBC_STATUS_SUCCESS && (Asked.Access & FILE_READ_ATTRIBUTES));
    HOST_CHECK(CloseHandleOf(Handle) == SMBC_STATUS_SUCCESS);
    Stop();
}

/* a part of the path names the moment of a previous version; it goes to the server beside the name, the way Windows 11
 * was seen to send it */
static void TestSnapshots(void)
{
    static const struct { const char *Path, *Sent; BOOL Snapshot; ULONGLONG Time; } Cases[] =
    {
        { "@GMT-2026.12.01-10.00.00\\hello.txt",       "hello.txt",      TRUE, 0x01dd817aba259000ULL },
        { "@GMT-2026.11.15-08.30.00\\hello.txt",       "hello.txt",      TRUE, 0x01dd74db80e2f400ULL },
        { "@gmt-2026.12.01-10.00.00\\hello.txt",       "hello.txt",      TRUE, 0x01dd817aba259000ULL },
        { "sub\\@GMT-2026.12.01-10.00.00\\note.txt",  "sub\\note.txt", TRUE, 0x01dd817aba259000ULL },
        { "@GMT-2026.12.02-10.00.00\\sub\\note.txt",  "sub\\note.txt", TRUE, 0x01dd8243e48f5000ULL },
        { "@GMT-2026.12.01-10.00.00",                  "",               TRUE, 0x01dd817aba259000ULL },
        { "sub\\@GMT-2026.12.01-10.00.00",            "sub\\",         TRUE, 0x01dd817aba259000ULL },
        { "@GMT-2026.13.02-10.00.00\\hello.txt",       "hello.txt",      TRUE, 0 },
        { "@GMT-2026.12.01-10.00.00x\\hello.txt",      "x\\hello.txt",  TRUE, 0x01dd817aba259000ULL },
        { "@GMT-2026.12.01-10.00.00\\@GMT-2026.11.15-08.30.00\\a", "@GMT-2026.11.15-08.30.00\\a", TRUE, 0x01dd817aba259000ULL },
        { "@GMT-2024.02.29-23.59.59\\a",              "a",              TRUE, 0x01da6b6b66ba2980ULL },
        { "@GMT-1601.01.01-00.00.01\\a",              "a",              TRUE, 10000000 },
        { "@GMT-2026.02.29-10.00.00\\a",              "a",              TRUE, 0 },
        { "@GMT-2100.02.29-10.00.00\\a",              "a",              TRUE, 0 },
        { "@GMT-1600.12.31-10.00.00\\a",              "a",              TRUE, 0 },
        { "@GMT-2026.00.10-10.00.00\\a",              "a",              TRUE, 0 },
        { "@GMT-2026.10.00-10.00.00\\a",              "a",              TRUE, 0 },
        { "@GMT-2026.10.10-24.00.00\\a",              "a",              TRUE, 0 },
        { "@GMT-2026.10.10-10.60.00\\a",              "a",              TRUE, 0 },
        { "@GMT-2026.10.10-10.00.60\\a",              "a",              TRUE, 0 },
        { "hello.txt",                                "hello.txt",      FALSE },
        { "@GMT-2026.12.01-10.00.0\\a",               "@GMT-2026.12.01-10.00.0\\a", FALSE },
        { "@GMT-2026.12.01-10:00.00\\a",              "@GMT-2026.12.01-10:00.00\\a", FALSE },
        { "@GMT-2026.12.O1-10.00.00\\a",              "@GMT-2026.12.O1-10.00.00\\a", FALSE },
        { "a@GMT-2026.12.01-10.00.00\\a",             "a@GMT-2026.12.01-10.00.00\\a", FALSE },
        { "@GMT",                                     "@GMT",           FALSE },
    };
    ULONGLONG Now, Old, Older;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Leases();
        HOST_CHECK(OpenAs(Cases[i].Path, FILE_GENERIC_READ, SHARE_ALL, FILE_OPEN, 0, &Old) == SMBC_STATUS_SUCCESS);
        HOST_CHECK_MSG(strcmp(Asked.Name, Cases[i].Sent) == 0, "%s: %s", Cases[i].Path, Asked.Name);
        HOST_CHECK_MSG(Asked.Snapshot == Cases[i].Snapshot, "%s: snapshot %d", Cases[i].Path, Asked.Snapshot);
        HOST_CHECK_MSG(Asked.SnapshotTime == Cases[i].Time, "%s: %llx", Cases[i].Path, (unsigned long long)Asked.SnapshotTime);
        HOST_CHECK(CloseHandleOf(Old) == SMBC_STATUS_SUCCESS);
        Stop();
    }

    /* the versions of one file are different files: none is given for another, and they do not share a lease */
    Leases();
    Now = Reader("hello.txt");
    HOST_CHECK(!Asked.Snapshot && Asked.LeaseState != 0);
    memcpy(Descriptor, Asked.LeaseKey, 16);
    Old = Reader("@GMT-2026.12.01-10.00.00\\hello.txt");
    HOST_CHECK(Asked.LeaseState != 0 && memcmp(Descriptor, Asked.LeaseKey, 16) != 0);
    HOST_CHECK(CloseHandleOf(Now) == SMBC_STATUS_SUCCESS && CloseHandleOf(Old) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(Sent[Create] == 2 && Sent[Close] == 0);
    Older = Reader("@GMT-2026.11.15-08.30.00\\hello.txt");
    HOST_CHECK(Sent[Create] == 3 && Asked.SnapshotTime == 0x01dd74db80e2f400ULL);
    Old = Reader("@GMT-2026.12.01-10.00.00\\hello.txt");
    Now = Reader("hello.txt");
    HOST_CHECK(Sent[Create] == 3);
    HOST_CHECK(CloseHandleOf(Now) == SMBC_STATUS_SUCCESS && CloseHandleOf(Old) == SMBC_STATUS_SUCCESS &&
               CloseHandleOf(Older) == SMBC_STATUS_SUCCESS);
    Stop();
}

static VOID BreakAsked(VOID)
{
    HOST_CHECK(Asked.LeaseState != 0);
    Break(Asked.LeaseKey, 3, 0, TRUE);
}

/* the server takes a lease back before the thread that opened the file has seen that it got one */
static void TestLeaseBrokenAtOnce(void)
{
    ULONGLONG Handle;

    Leases();
    ReadAndClose("b");
    Answered = BreakAsked;
    Handle = Reader("a");
    HOST_CHECK(CloseHandleOf(Handle) == SMBC_STATUS_SUCCESS);
    SAW("-other b a -answer -close ");
    Stop();
}

static void ReadOk(ULONGLONG Handle, ULONGLONG Offset, ULONG Length, ULONG Expected)
{
    ULONG Returned;
    NTSTATUS Status = ReadAt(Handle, Offset, Length, &Returned);

    HOST_CHECK_MSG(Status == SMBC_STATUS_SUCCESS && Returned == Expected, "%u bytes at %llu: %08X, %u", Length,
                   (unsigned long long)Offset, (unsigned)Status, Returned);
}

static void ReadFrom(ULONGLONG Handle, ULONGLONG Offset, ULONG Length, ULONG Asks)
{
    ULONG Before = Sent[Read];

    ReadOk(Handle, Offset, Length, Offset >= FILE_SIZE ? 0 : (ULONG)min(Length, FILE_SIZE - Offset));
    HOST_CHECK_MSG(Sent[Read] - Before == Asks, "%u bytes at %llu: %u reads, not %u", Length, (unsigned long long)Offset,
                   Sent[Read] - Before, Asks);
}

static ULONGLONG Writer(const char *Path)
{
    ULONGLONG Handle;

    HOST_CHECK(OpenAs(Path, CHANGE, SHARE_ALL, FILE_OPEN, 0, &Handle) == SMBC_STATUS_SUCCESS);
    return Handle;
}

static VOID OpenWriter(VOID) { Second = Writer("a"); }
static VOID OpenReader(VOID) { First = Reader("a"); }
static VOID BreakAll(VOID) { Break(Asked.LeaseKey, 3, 0, TRUE); }

/* what was read stays here as long as the server promised to say when somebody changes the file */
static void TestData(void)
{
    ULONGLONG Handle, Offset;
    ULONG Returned, i;
    char Name[16];

    Leases();
    First = Reader("a");
    ReadFrom(First, 5000, 100, 1);
    ReadFrom(First, 5000, 100, 0);
    ReadFrom(First, 0, 4096, 0);
    ReadFrom(First, 32000, 100, 0);
    ReadFrom(First, 32700, 200, 1);
    ReadFrom(First, 40000, 100, 0);
    /* the end of the file is a part of what is known */
    ReadFrom(First, FILE_SIZE - 50, 4096, 1);
    ReadFrom(First, FILE_SIZE - 50, 4096, 0);
    ReadFrom(First, FILE_SIZE - 50, 50, 0);
    ReadFrom(First, FILE_SIZE, 10, 0);
    ReadFrom(First, FILE_SIZE + 10, 10, 0);
    /* so do another open of the file and a later one */
    Second = Reader("A");
    ReadFrom(Second, 0, 4096, 0);
    CloseHandleOf(First);
    ReadFrom(Second, 100, 4096, 0);
    CloseHandleOf(Second);
    First = Reader("a");
    ReadFrom(First, 0, 4096, 0);
    ReadFrom(First, 65536, 65536, 1);
    ReadFrom(First, 65536, 65536, 0);
    /* but not of another file */
    Second = Reader("b");
    ReadFrom(Second, 0, 4096, 1);
    /* the server takes its promise back */
    Handle = Reader("c");
    CloseHandleOf(Handle);
    SmbcLeaseKey(Only(), L"data", "a", Asked.LeaseKey);
    BreakAll();
    ReadFrom(First, 0, 4096, 1);
    ReadFrom(First, 0, 4096, 1);
    ReadFrom(Second, 0, 4096, 0);
    HOST_CHECK(Only()->DataBytes != 0);
    CloseHandleOf(First);
    CloseHandleOf(Second);
    Clock += SMBC_HELD_MS;
    EnterCriticalSection(&Only()->Lock);
    SmbcHeldExpire(Only());
    LeaveCriticalSection(&Only()->Lock);
    HOST_CHECK(Only()->DataBytes == 0);
    Stop();

    /* a program here that can change the file */
    Leases();
    First = Reader("a");
    ReadFrom(First, 0, 100, 1);
    Second = Writer("a");
    ReadFrom(First, 0, 100, 1);
    Handle = Reader("a");
    ReadFrom(Handle, 0, 100, 1);
    ReadFrom(Handle, 0, 100, 1);
    CloseHandleOf(Second);
    CloseHandleOf(Handle);
    CloseHandleOf(First);
    First = Reader("a");
    ReadFrom(First, 0, 100, 1);
    ReadFrom(First, 0, 100, 0);
    Stop();

    /* both open the file at the same time */
    Leases();
    ReadAndClose("b");
    Meanwhile = OpenReader;
    Second = Writer("a");
    ReadFrom(First, 0, 100, 1);
    ReadFrom(First, 0, 100, 1);
    Stop();
    Leases();
    ReadAndClose("b");
    Meanwhile = OpenWriter;
    First = Reader("a");
    ReadFrom(First, 0, 100, 1);
    ReadFrom(First, 0, 100, 1);
    Stop();

    /* the answer to a read is older than what happened since */
    Leases();
    First = Reader("a");
    Answered = BreakAsked;
    ReadFrom(First, 0, 100, 1);
    HOST_CHECK(Only()->DataBytes == 0);
    ReadFrom(First, 0, 100, 1);
    Stop();
    Leases();
    First = Reader("a");
    Answered = OpenWriter;
    ReadFrom(First, 0, 100, 1);
    HOST_CHECK(Only()->DataBytes == 0);
    ReadFrom(First, 0, 100, 1);
    Stop();
    Leases();
    First = Reader("a");
    Answered = CloseFirst;
    ReadFrom(First, 0, 100, 1);
    HOST_CHECK(Only()->DataBytes == 0);
    Stop();
    Leases();
    First = Reader("a");
    Answered = LoseServer;
    ReadFrom(First, 0, 100, 1);
    HOST_CHECK(ReadAt(First, 0, 100, &Returned) == (NTSTATUS)SMBC_STATUS_UNEXPECTED_NETWORK_ERROR);
    CloseHandleOf(First);
    HOST_CHECK(Only()->DataBytes == 0);
    First = Reader("a");
    ReadFrom(First, 0, 100, 1);
    Stop();

    /* no promise, and a caller that wants the server's own data */
    Leases();
    LeaseOffer = 0;
    First = Reader("a");
    ReadFrom(First, 0, 100, 1);
    ReadFrom(First, 0, 100, 1);
    Stop();
    Leases();
    First = Reader("a");
    ReadFrom(First, 0, 4096, 1);
    HOST_CHECK(OpenAs("a", FILE_GENERIC_READ, SHARE_ALL, FILE_OPEN, FILE_NO_INTERMEDIATE_BUFFERING, &Second) == SMBC_STATUS_SUCCESS);
    ReadFrom(Second, 0, 4096, 1);
    ReadFrom(Second, 0, 4096, 1);
    /* a kept file goes to the next open with the way that one wants to read */
    CloseHandleOf(Second);
    Handle = Reader("a");
    ReadFrom(Handle, 0, 4096, 0);
    CloseHandleOf(Handle);
    HOST_CHECK(OpenAs("a", FILE_GENERIC_READ, SHARE_ALL, FILE_OPEN, FILE_NO_INTERMEDIATE_BUFFERING, &Second) == SMBC_STATUS_SUCCESS);
    ReadFrom(Second, 0, 4096, 1);
    Stop();

    /* the server refuses more than the caller asked for: the caller's own question is put to it */
    Leases();
    First = Reader("a");
    Answers[Read] = (int)SMBC_STATUS_FILE_LOCK_CONFLICT;
    ReadFrom(First, 5000, 100, 2);
    Answers[Read] = (int)SMBC_STATUS_FILE_LOCK_CONFLICT;
    HOST_CHECK(ReadAt(First, 65536, 32768, &Returned) == (NTSTATUS)SMBC_STATUS_FILE_LOCK_CONFLICT);
    ReadFrom(First, 5000, 100, 1);
    Stop();

    /* a whole file from start to end, twice */
    Leases();
    for (i = 0; i < 2; i++)
    {
        ULONG Before = Sent[Read];

        First = Reader("a");
        for (Offset = 0; Offset < FILE_SIZE; Offset += CHUNK)
            ReadOk(First, Offset, CHUNK, (ULONG)min(CHUNK, FILE_SIZE - Offset));
        HOST_CHECK_MSG((Sent[Read] != Before) == (i == 0), "round %u: %u reads", i, Sent[Read] - Before);
        CloseHandleOf(First);
    }
    Stop();

    /* there is a limit to what is kept, and the oldest goes first */
    Leases();
    for (i = 0; i < 40; i++)
    {
        sprintf(Name, "f%u", i);
        Handle = Reader(Name);
        if (i == 0)
            First = Handle;
        for (Offset = 0; Offset < FILE_SIZE; Offset += CHUNK)
            ReadOk(Handle, Offset, CHUNK, (ULONG)min(CHUNK, FILE_SIZE - Offset));
        HOST_CHECK(Only()->DataBytes <= SMBC_DATA_MAX);
        if (i == 20)
            ReadFrom(First, 0, 100, 0);
    }
    HOST_CHECK(Only()->DataBytes > SMBC_DATA_MAX - SMBC_DATA_BLOCK);
    ReadFrom(First, 0, 100, 0);
    ReadFrom(First, 65536, 100, 1);
    ReadFrom(Handle, 65536, 100, 0);
    Stop();
}

/* a promise is worth nothing when the server may be gone: then nobody hears that it takes the promise back */
static void TestDataUnheard(void)
{
    ULONG Returned;

    Leases();
    First = Reader("a");
    ReadFrom(First, 0, 100, 1);
    Clock += SMBC_TRUST_MS - 1;
    ReadFrom(First, 0, 100, 0);
    /* silent for longer: a sign of life is enough */
    Clock += 1;
    Sent[Echo] = 0;
    ReadFrom(First, 0, 100, 0);
    ReadFrom(First, 0, 100, 0);
    HOST_CHECK_MSG(Sent[Echo] == 1, "%u echoes", Sent[Echo]);
    /* any answer of the server will do */
    Clock += SMBC_TRUST_MS - 1;
    ReadAndClose("b");
    Clock += SMBC_TRUST_MS - 1;
    ReadFrom(First, 0, 100, 0);
    /* a kept file */
    CloseHandleOf(First);
    Clock += 1;
    Sent[Create] = 0;
    First = Reader("a");
    HOST_CHECK(Sent[Create] == 0 && Sent[Echo] == 2);
    ReadFrom(First, 0, 100, 0);
    CloseHandleOf(First);
    Stop();

    /* the server is gone: an error, not what the file was */
    Leases();
    First = Reader("a");
    ReadFrom(First, 0, 100, 1);
    Clock += SMBC_TRUST_MS;
    Server->Dead = OutOfReach = TRUE;
    ConnectStatus = (NTSTATUS)SMBC_STATUS_BAD_NETWORK_PATH;
    HOST_CHECK(ReadAt(First, 0, 100, &Returned) != SMBC_STATUS_SUCCESS);
    OutOfReach = FALSE;
    Stop();
}

/* ---- a connection that was lost and comes back ---- */

static void Keeping(void)
{
    Leases();
    Keeps = TRUE;
}

static ULONG StillOpen(void)
{
    ULONG Count = 0, i;

    for (i = 0; i < ARRAYSIZE(Kept); i++)
        Count += Kept[i].Used;
    return Count;
}

static NTSTATUS WriteTo(ULONGLONG Handle, PULONG Written)
{
    struct { SMB2_UPCALL_HEADER Header; UCHAR Data[100]; } Ask = { { 0 } };
    SMB2_WRITE_PARAMS Params = { { { 0 } } };

    Ask.Header.Handle = Handle;
    Ask.Header.Data.Offset = FIELD_OFFSET(__typeof__(Ask), Data);
    Ask.Header.Data.Length = Params.Length = sizeof(Ask.Data);
    return SmbcEngineWrite(&Ask.Header, &Params, Written);
}

/* the server lets the holder of a lease write alone, whatever is locked: WriteTo writes the first 100 bytes */
static void TestLockedWrites(void)
{
    static const struct { ULONGLONG Offset, Length; BOOL Free; } Locks[] =
    {
        { 0, 16, FALSE }, { 99, 1, FALSE }, { 40, 1000, FALSE }, { 0, ~0ull, FALSE }, { 100, 16, TRUE }, { 5000, 1, TRUE },
    };
    ULONG i, Flags, Done;
    NTSTATUS Status;

    for (Flags = SMB2_LOCK_FLAG_SHARED; Flags <= SMB2_LOCK_FLAG_EXCLUSIVE; Flags++)
        for (i = 0; i < ARRAYSIZE(Locks); i++)
        {
            Leases();
            First = Writer("f");
            Second = Writer("F");
            HOST_CHECK(LockAs(First, Locks[i].Offset, Locks[i].Length, Flags) == SMBC_STATUS_SUCCESS);
            Status = WriteTo(Second, &Done);
            HOST_CHECK_MSG(Status == (Locks[i].Free ? SMBC_STATUS_SUCCESS : SMBC_STATUS_FILE_LOCK_CONFLICT) &&
                           Done == (Locks[i].Free ? 100 : 0), "lock %u of kind %u: %x, %u bytes", i, Flags, (unsigned)Status, Done);
            /* the owner writes to what it has for itself alone, and not to what it lets others read */
            Status = WriteTo(First, &Done);
            HOST_CHECK_MSG(Status == (Locks[i].Free || Flags == SMB2_LOCK_FLAG_EXCLUSIVE ? SMBC_STATUS_SUCCESS :
                           SMBC_STATUS_FILE_LOCK_CONFLICT), "own lock %u of kind %u: %x", i, Flags, (unsigned)Status);
            HOST_CHECK(LockAs(First, Locks[i].Offset, Locks[i].Length, SMB2_LOCK_FLAG_UNLOCK) == SMBC_STATUS_SUCCESS);
            HOST_CHECK(WriteTo(Second, &Done) == SMBC_STATUS_SUCCESS && Done == 100);
            HOST_CHECK(WriteTo(First, &Done) == SMBC_STATUS_SUCCESS && Done == 100);
            CloseHandleOf(Second);
            CloseHandleOf(First);
            Stop();
        }
}

/* the threads that wait to run, without those that listen to a connection */
static ULONG RunOthers(void)
{
    ULONG i, Count = ReaderCount, Ran = 0;
    READER Waiting[ARRAYSIZE(Readers)];

    memcpy(Waiting, Readers, sizeof(Waiting));
    ReaderCount = 0;
    for (i = 0; i < Count; i++)
        if (Waiting[i].Start == SmbcReaderThread)
            Readers[ReaderCount++] = Waiting[i];
    for (i = 0; i < Count; i++)
        if (Waiting[i].Start != SmbcReaderThread)
        {
            Waiting[i].Start(Waiting[i].Context);
            Ran++;
        }
    return Ran;
}

static void StopKeeping(void)
{
    HOST_CHECK_MSG(OldFiles == 0, "%u commands named a file of the old connection", OldFiles);
    HOST_CHECK_MSG(Stopped == 0, "a file was asked for that the server cannot give back");
    if (Only()->Connected)
    {
        EnterCriticalSection(&Only()->Lock);
        SmbcHeldCloseAll(Only());
        LeaveCriticalSection(&Only()->Lock);
        Settle();
    }
    HOST_CHECK_MSG(StillOpen() == 0, "the server still has %u files open", StillOpen());
    Stop();
}

static VOID LoseOnce(VOID) { DropAll("the cable is out"); Silent[Read] = Silent[Write] = FALSE; }

static const char LongName[] = "a-folder-of-the-share\\another-folder-of-the-share\\the-old-name";

/* The path that a claim began with is given up while the server is asked */
static VOID RenameMeanwhile(VOID)
{
    PSMBC_OPEN Open = SmbcOpenAcquire(First);
    PSTR Old;

    HOST_CHECK(Open != NULL && Open->Restoring);
    Old = SmbcOpenRename(Open, strdup("short"));
    memset(Old, 'X', strlen(Old));
    free(Old);
    SmbcOpenRelease(Open);
}

static void TestRenamedDuringClaim(void)
{
    Keeping();
    First = Writer(LongName);
    DropAll("the cable is out");
    Meanwhile = RenameMeanwhile;
    HOST_CHECK(RunOthers() == 1 && Meanwhile == NULL);
    HOST_CHECK_MSG(strcmp(Asked.Durable, "DH2C") == 0 && strcmp(Asked.Name, LongName) == 0, "the claim is for \"%s\"", Asked.Name);
    HOST_CHECK(CloseHandleOf(First) == SMBC_STATUS_SUCCESS);
    StopKeeping();
}

static ULONG Losses;

/* a server that ends the connection of a client that claims a file */
static VOID LoseEveryClaim(VOID)
{
    struct smb2_pdu *Pdu;

    for (Pdu = Server != NULL ? Server->Queue : NULL; Pdu != NULL && Pdu->Command != Create; Pdu = Pdu->Next)
        ;
    if (Losses >= 50)
        return;
    if (Pdu != NULL)
    {
        Losses++;
        DropAll("the server had enough");
    }
    Meanwhile = LoseEveryClaim;
}

static void TestClaimEndsConnection(void)
{
    ULONG Case;

    for (Case = 0; Case < 2; Case++)
    {
        Keeping();
        if (Case == 0)
            ReadAndClose("a");
        else
            First = Writer("a");
        DropAll("the cable is out");
        Losses = Pauses = 0;
        Meanwhile = LoseEveryClaim;
        while (RunOthers() != 0)
            ;
        Meanwhile = NULL;
        HOST_CHECK_MSG(Losses != 0 && Losses <= 5, "case %u: the server ended %u connections", Case, Losses);
        HOST_CHECK_MSG(Pauses >= Losses - 1, "case %u: %u connections with %u pauses", Case, Losses, Pauses);
        HOST_CHECK(Only()->Lost == NULL);
        if (Case == 1)
            CloseHandleOf(First);
        memset(Kept, 0, sizeof(Kept));
        StopKeeping();
    }
}

/* a file that is open stays usable when the connection is lost and there is a new one, as in Windows 11 */
static void TestComesBack(void)
{
    static const uint16_t Dialects[] = { SMB2_VERSION_0210, SMB2_VERSION_0300, SMB2_VERSION_0311 };
    UCHAR Guid[16];
    ULONGLONG Handle;
    ULONG i, Done;
    NTSTATUS Status;

    for (i = 0; i < ARRAYSIZE(Dialects); i++)
    {
        Keeping();
        Dialect = Dialects[i];
        First = Reader("a");
        HOST_CHECK_MSG(strcmp(Asked.Durable, Dialect >= SMB2_VERSION_0300 ? "DH2Q" : "DHnQ") == 0, "%x: \"%s\"", Dialect,
                       Asked.Durable);
        memcpy(Guid, Asked.CreateGuid, 16);
        Second = Writer("b");
        HOST_CHECK(Asked.Durable[0] != 0 && (Dialect < SMB2_VERSION_0300 || memcmp(Guid, Asked.CreateGuid, 16) != 0));
        DropAll("the cable is out");
        ReadOk(First, 4096, 100, 100);
        HOST_CHECK(Asked.Disposition == FILE_OPEN && Asked.Oplock == SMB2_OPLOCK_LEVEL_LEASE);
        HOST_CHECK(WriteTo(Second, &Done) == SMBC_STATUS_SUCCESS && Done == 100);
        HOST_CHECK_MSG(Claims == 2 && Refused == 0, "%x: %u asked for, %u refused", Dialect, Claims, Refused);
        /* and again */
        DropAll("the cable is out");
        HOST_CHECK(WriteTo(Second, &Done) == SMBC_STATUS_SUCCESS && Claims == 3 && Refused == 0);
        ReadOk(First, 0, 100, 100);
        HOST_CHECK(Claims == 4 && Refused == 0);
        HOST_CHECK(CloseHandleOf(First) == SMBC_STATUS_SUCCESS && CloseHandleOf(Second) == SMBC_STATUS_SUCCESS);
        RunOthers();
        StopKeeping();
    }

    /* the server gives no such promise */
    Keeping();
    Dialect = SMB2_VERSION_0202;
    First = Reader("a");
    HOST_CHECK(Asked.Durable[0] == 0);
    DropAll("the cable is out");
    HOST_CHECK(ReadAt(First, 0, 100, &Done) == (NTSTATUS)SMBC_STATUS_UNEXPECTED_NETWORK_ERROR && Claims == 0);
    CloseHandleOf(First);
    Stop();
    Keeping();
    LeaseOffer = SMB2_LEASE_READ_CACHING;
    First = Reader("a");
    DropAll("the cable is out");
    HOST_CHECK(ReadAt(First, 0, 100, &Done) == (NTSTATUS)SMBC_STATUS_UNEXPECTED_NETWORK_ERROR && Claims == 0);
    CloseHandleOf(First);
    Stop();

    /* it was gone for too long: the file is lost, and asked for once */
    Keeping();
    First = Reader("a");
    DropAll("the cable is out");
    RtlZeroMemory(Kept, sizeof(Kept));
    Status = ReadAt(First, 0, 100, &Done);
    HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_UNEXPECTED_NETWORK_ERROR && Claims == 1 && Refused == 1, "the first read: %08X", (unsigned)Status);
    Status = ReadAt(First, 0, 100, &Done);
    HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_UNEXPECTED_NETWORK_ERROR && Claims == 1, "the next one: %08X", (unsigned)Status);
    HOST_CHECK(OpenAs("a", FILE_GENERIC_READ, SHARE_ALL, FILE_OPEN, 0, &Handle) == SMBC_STATUS_SUCCESS);
    ReadOk(Handle, 0, 100, 100);
    CloseHandleOf(Handle);
    CloseHandleOf(First);
    RunOthers();
    StopKeeping();

    /* out of reach is not lost */
    Keeping();
    First = Reader("a");
    DropAll("the cable is out");
    ConnectStatus = (NTSTATUS)SMBC_STATUS_BAD_NETWORK_PATH;
    HOST_CHECK(ReadAt(First, 0, 100, &Done) == (NTSTATUS)SMBC_STATUS_BAD_NETWORK_PATH);
    HOST_CHECK(ReadAt(First, 0, 100, &Done) == (NTSTATUS)SMBC_STATUS_BAD_NETWORK_PATH && Claims == 0);
    InReachAgain();
    ReadOk(First, 0, 100, 100);
    HOST_CHECK(Claims == 1);
    CloseHandleOf(First);
    RunOthers();
    StopKeeping();
}

/* the server gave the connection up while nothing was said, and drops what still comes on it without a word */
static VOID ComesBackAlive(VOID) { Server->Dead = FALSE; }
static VOID InReach(VOID) { OutOfReach = FALSE; }
static VOID ReadOther(VOID)
{
    PSMBC_CALL Waiting = Current;
    ULONG Done;

    Current = NULL;
    OtherStatus = ReadAt(First, 8192, 100, &Done);
    Current = Waiting;
}

static VOID Forgotten(ULONG SilentMs)
{
    Clock += SilentMs;
    if (Server != NULL)
        Server->Dead = TRUE;
    Knocks = 0;
    Sent[Echo] = 0;
}

static void TestForgotten(void)
{
    ULONGLONG Handle, Asked;
    ULONG Done;

    /* a server that was just heard is not asked; one that was silent is, once */
    Knocks = Sent[Echo] = 0;
    Keeping();
    First = Reader("a");
    ReadOk(First, 0, 100, 100);
    Clock += SMBC_TRUST_MS - 1;
    ReadOk(First, 65536, 100, 100);
    HOST_CHECK(Sent[Echo] == 0);
    Clock += SMBC_TRUST_MS;
    ReadOk(First, 2 * 65536, 100, 100);
    ReadOk(First, 3 * 65536, 100, 100);
    HOST_CHECK_MSG(Sent[Echo] == 1 && Knocks == 0, "%u echoes, %u connects", Sent[Echo], Knocks);

    /* a read, a write, an open and a close go to a new connection within seconds, and nothing is sent twice */
    Second = Writer("b");
    Forgotten(180000);
    Asked = Clock;
    ReadOk(First, 4 * 65536, 100, 100);
    HOST_CHECK_MSG(Clock - Asked <= 11000, "a read took %u ms", (unsigned)(Clock - Asked));
    HOST_CHECK_MSG(Knocks == 1 && Claims == 1 && Refused == 0, "%u connects, %u claims, %u refused", Knocks, Claims, Refused);
    HOST_CHECK(WriteTo(Second, &Done) == SMBC_STATUS_SUCCESS && Done == 100 && Claims == 2);
    Forgotten(180000);
    Asked = Clock;
    Sent[Write] = 0;
    HOST_CHECK(WriteTo(Second, &Done) == SMBC_STATUS_SUCCESS && Done == 100);
    HOST_CHECK_MSG(Clock - Asked <= 11000 && Sent[Write] == 1, "a write took %u ms, sent %u times", (unsigned)(Clock - Asked),
                   Sent[Write]);
    Forgotten(180000);
    Asked = Clock;
    HOST_CHECK(OpenAs("c", FILE_GENERIC_READ, SHARE_ALL, FILE_OPEN, 0, &Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK_MSG(Clock - Asked <= 11000, "an open took %u ms", (unsigned)(Clock - Asked));
    CloseHandleOf(Handle);
    CloseHandleOf(First);
    CloseHandleOf(Second);
    RunOthers();
    StopKeeping();

    /* a close */
    Keeping();
    LeaseOffer = SMB2_LEASE_READ_CACHING;
    First = Reader("a");
    Forgotten(180000);
    Asked = Clock;
    CloseHandleOf(First);
    HOST_CHECK_MSG(Clock - Asked <= 11000, "a close took %u ms", (unsigned)(Clock - Asked));
    RunOthers();
    Stop();

    /* the cable is out for a while: the connection is still good when it is back, and stays */
    Keeping();
    First = Reader("a");
    Forgotten(30000);
    OutOfReach = TRUE;
    Knocked = ComesBackAlive;
    ReadOk(First, 0, 100, 100);
    HOST_CHECK_MSG(Knocks == 1 && Claims == 0 && Sent[Echo] == 1, "%u connects, %u claims, %u echoes", Knocks, Claims, Sent[Echo]);
    /* the server can be reached again, and its answer comes with the next time the echo is sent */
    Forgotten(30000);
    OutOfReach = FALSE;
    Knocked = ComesBackAlive;
    ReadOk(First, 65536, 100, 100);
    HOST_CHECK(Knocks == 1 && Claims == 0);
    /* it is out of reach at first, and has forgotten the connection */
    Forgotten(30000);
    OutOfReach = TRUE;
    Knocked = InReach;
    Asked = Clock;
    ReadOk(First, 2 * 65536, 100, 100);
    HOST_CHECK_MSG(Claims == 1 && Clock - Asked < 60000, "%u claims, %u ms", Claims, (unsigned)(Clock - Asked));
    /* it stays out of reach: an error in the end */
    Forgotten(30000);
    OutOfReach = TRUE;
    ConnectStatus = (NTSTATUS)SMBC_STATUS_BAD_NETWORK_PATH;
    Asked = Clock;
    HOST_CHECK(ReadAt(First, 3 * 65536, 100, &Done) != SMBC_STATUS_SUCCESS);
    HOST_CHECK_MSG(Clock - Asked >= 50000 && Clock - Asked <= 70000, "%u ms", (unsigned)(Clock - Asked));
    OutOfReach = FALSE;
    InReachAgain();
    ReadOk(First, 3 * 65536, 100, 100);
    CloseHandleOf(First);
    RunOthers();
    StopKeeping();

    /* two at the same time: one asks, the other sends nothing before that is known */
    Keeping();
    First = Reader("a");
    Second = Reader("b");
    Forgotten(180000);
    Knocked = ReadOther;
    OtherStatus = -1;
    AnswerMs = 1000;
    Sent[Read] = 0;
    ReadOk(Second, 0, 100, 100);
    AnswerMs = AnswerLeft = 0;
    HOST_CHECK_MSG(OtherStatus == (NTSTATUS)SMBC_STATUS_IO_TIMEOUT && Sent[Echo] == 1 && Knocks == 1 && Sent[Read] == 1,
                   "%08x, %u echoes, %u connects, %u reads", (unsigned)OtherStatus, Sent[Echo], Knocks, Sent[Read]);
    CloseHandleOf(First);
    CloseHandleOf(Second);
    RunOthers();
    StopKeeping();
}

/* a server that works on something for long is slow, not gone: the connection is not given up for a new one */
static VOID AskWhileBusy(VOID) { Clock += 20000; Meanwhile = ComesBackAlive; ReadOther(); }
static void TestBusyServer(void)
{
    ULONG Done;

    Keeping();
    First = Reader("a");
    Second = Reader("b");
    Knocks = Sent[Echo] = 0;
    Server->Dead = TRUE;
    Meanwhile = AskWhileBusy;
    HOST_CHECK(ReadAt(Second, 0, 100, &Done) == SMBC_STATUS_SUCCESS);
    HOST_CHECK_MSG(Sent[Echo] == 0 && Knocks == 0, "%u echoes, %u connects", Sent[Echo], Knocks);
    CloseHandleOf(First);
    CloseHandleOf(Second);
    RunOthers();
    StopKeeping();
}

/* a folder is watched all the time, which says nothing about the server */
static VOID ReadWhileWatched(VOID)
{
    PSMBC_CALL Waiting = Current;
    ULONG Done;

    Current = NULL;
    Forgotten(180000);
    OtherStatus = ReadAt(Second, 0, 100, &Done);
    Current = Waiting;
}

static void TestForgottenWatched(void)
{
    ULONG Returned;

    Keeping();
    Second = Reader("a");
    First = Reader("dir");
    Silent[Notify] = TRUE;
    OtherStatus = -1;
    Meanwhile = ReadWhileWatched;
    Watch(First, 21, &Returned);
    HOST_CHECK_MSG(OtherStatus == SMBC_STATUS_SUCCESS && Sent[Echo] == 1 && Knocks == 1, "%08x, %u echoes, %u connects",
                   (unsigned)OtherStatus, Sent[Echo], Knocks);
    Silent[Notify] = FALSE;
    CloseHandleOf(First);
    CloseHandleOf(Second);
    RunOthers();
    StopKeeping();
}

static ULONG OtherWritten;
static VOID WriteOther(VOID) { OtherStatus = WriteTo(Second, &OtherWritten); }
static VOID LoseClaim(VOID) { DropAll("out again"); }

/* what was on its way when the connection was lost is asked again, if asking twice does no harm */
static void TestLostOnTheWay(void)
{
    ULONGLONG Locked;
    ULONG Done;

    Keeping();
    First = Reader("a");
    Second = Writer("b");
    Silent[Read] = TRUE;
    Meanwhile = LoseOnce;
    ReadOk(First, 0, 100, 100);
    HOST_CHECK(Claims == 1);
    HOST_CHECK(WriteTo(Second, &Done) == SMBC_STATUS_SUCCESS && Claims == 2);
    Silent[Write] = TRUE;
    Meanwhile = LoseOnce;
    HOST_CHECK(WriteTo(Second, &Done) == SMBC_STATUS_SUCCESS && Done == 100 && Claims == 3);
    /* whether the server has the lock nobody knows */
    Locked = Writer("c");
    Silent[Other] = TRUE;
    Meanwhile = LoseClaim;
    HOST_CHECK(LockAs(Locked, 0, 1, SMB2_LOCK_FLAG_EXCLUSIVE) == (NTSTATUS)SMBC_STATUS_CONNECTION_DISCONNECTED);
    Silent[Other] = FALSE;
    HOST_CHECK(LockAs(Locked, 0, 1, SMB2_LOCK_FLAG_UNLOCK) == (NTSTATUS)SMBC_STATUS_UNEXPECTED_NETWORK_ERROR && Claims == 3);
    CloseHandleOf(Locked);
    HOST_CHECK(Kept[2].Used && Kept[2].On == NULL);
    Kept[2].Used = FALSE;       /* the server's minute is over */

    /* another thread uses its file while the files are asked for */
    Meanwhile = WriteOther;
    ReadOk(First, 200000, 100, 100);
    HOST_CHECK_MSG(OtherStatus == SMBC_STATUS_SUCCESS && OtherWritten == 100, "%08X", (unsigned)OtherStatus);
    HOST_CHECK_MSG(Claims == 5 && Refused == 0, "%u asked for, %u refused", Claims, Refused);

    /* the new connection is lost as well */
    DropAll("the cable is out");
    Silent[Create] = TRUE;
    Meanwhile = LoseClaim;
    HOST_CHECK(ReadAt(First, 0, 100, &Done) == (NTSTATUS)SMBC_STATUS_CONNECTION_DISCONNECTED);
    Silent[Create] = FALSE;
    ReadOk(First, 0, 100, 100);
    HOST_CHECK(WriteTo(Second, &Done) == SMBC_STATUS_SUCCESS && Refused == 0);
    CloseHandleOf(First);
    CloseHandleOf(Second);
    RunOthers();
    StopKeeping();
}

/* the server has files open for this client that nobody uses here any more: they do not stay in the way */
static void TestLeftBehind(void)
{
    ULONGLONG Handle;

    Keeping();
    ReadAndClose("a");
    First = Writer("b");
    Second = Reader("c");
    HOST_CHECK(StillOpen() == 3 && Only()->HeldCount == 1);
    DropAll("the cable is out");
    HOST_CHECK(Only()->HeldCount == 0 && StillOpen() == 3);
    CloseHandleOf(First);
    Journal[0] = 0;
    HOST_CHECK(OpenAs("a", FILE_GENERIC_READ, 0, FILE_OPEN, 0, &Handle) == SMBC_STATUS_SUCCESS);
    /* "b" does not concern this open */
    HOST_CHECK_MSG(StillOpen() == 3 && Refused == 0, "%u open, %u refused", StillOpen(), Refused);
    HOST_CHECK_MSG(strlen(Journal) > 2 && strcmp(Journal + strlen(Journal) - 3, " a ") == 0, "the new open is not last: %s", Journal);
    CloseHandleOf(Handle);
    ReadOk(Second, 0, 100, 100);
    CloseHandleOf(Second);
    RunOthers();
    StopKeeping();
}

/* A close that the server may never have seen is repeated. What it keeps is taken back at the first connection, however
 * late: its minute begins when it notices, which can be at that very moment. */
static void TestLeftBehindLate(void)
{
    ULONG Done;

    /* nobody waited for the answer to this close */
    Keeping();
    ReadAndClose("a");
    HOST_CHECK(StillOpen() == 1 && Only()->HeldCount == 1);
    Silent[Close] = TRUE;
    EnterCriticalSection(&Only()->Lock);
    SmbcHeldCloseAll(Only());
    LeaveCriticalSection(&Only()->Lock);
    DropAll("the cable is out");
    Silent[Close] = FALSE;
    HOST_CHECK(StillOpen() == 1);
    RunOthers();
    HOST_CHECK_MSG(StillOpen() == 0 && Claims == 1 && Refused == 0, "%u open, %u asked for", StillOpen(), Claims);
    StopKeeping();

    /* the caller waited for this one */
    Keeping();
    First = Writer("b");
    Silent[Close] = TRUE;
    Meanwhile = LoseClaim;
    CloseHandleOf(First);
    if (Only()->HeldCount != 0)
        DropAll("the cable is out");
    Meanwhile = NULL;
    Silent[Close] = FALSE;
    RunOthers();
    HOST_CHECK_MSG(StillOpen() == 0 && Claims == 1 && Refused == 0, "%u open, %u asked for", StillOpen(), Claims);
    StopKeeping();

    /* three minutes without a network, then one file is used */
    Keeping();
    ReadAndClose("a");
    First = Reader("b");
    Second = Writer("c");
    DropAll("the cable is out");
    ConnectStatus = (NTSTATUS)SMBC_STATUS_BAD_NETWORK_PATH;
    Clock += 180000;
    RunOthers();
    HOST_CHECK(Claims == 0);
    Clock += 10000;
    InReachAgain();
    ReadOk(First, 0, 100, 100);
    RunOthers();
    HOST_CHECK_MSG(StillOpen() == 2 && Claims == 3 && Refused == 0, "%u open, %u asked for", StillOpen(), Claims);
    HOST_CHECK(WriteTo(Second, &Done) == SMBC_STATUS_SUCCESS && Claims == 3);
    CloseHandleOf(First);
    CloseHandleOf(Second);
    RunOthers();
    StopKeeping();
}

/* the server took the lease back: with the right to keep the file open the promise is gone */
static void TestPromiseBroken(void)
{
    uint8_t Key[16];
    ULONG Done;

    Keeping();
    First = Writer("a");
    memcpy(Key, Asked.LeaseKey, 16);
    Break(Key, 3, 2, TRUE);
    DropAll("the cable is out");
    HOST_CHECK(WriteTo(First, &Done) == SMBC_STATUS_SUCCESS && Claims == 1);
    Break(Key, 2, 0, TRUE);
    DropAll("the cable is out");
    HOST_CHECK(WriteTo(First, &Done) == (NTSTATUS)SMBC_STATUS_UNEXPECTED_NETWORK_ERROR && Claims == 1);
    CloseHandleOf(First);
    Stop();
}

static VOID NetworkBack(VOID) { InReachAgain(); }

/* the server keeps a file for a minute: it is asked for without waiting until somebody uses it */
static void TestAskedForSoon(void)
{
    ULONG Done;

    Keeping();
    First = Reader("a");
    Second = Writer("b");
    DropAll("the cable is out");
    HOST_CHECK(RunOthers() == 1);
    HOST_CHECK_MSG(Claims == 2 && Refused == 0 && Only()->Connected, "%u asked for", Claims);
    ReadOk(First, 0, 100, 100);
    HOST_CHECK(WriteTo(Second, &Done) == SMBC_STATUS_SUCCESS && Claims == 2);

    /* nobody is there to answer the logon: that is not tried over and over */
    DropAll("the cable is out");
    ConnectStatus = (NTSTATUS)SMBC_STATUS_LOGON_FAILURE;
    HOST_CHECK(RunOthers() == 1 && Claims == 2);
    InReachAgain();
    ReadOk(First, 0, 100, 100);
    CloseHandleOf(First);
    CloseHandleOf(Second);
    HOST_CHECK(Claims == 4);

    /* the network comes back while the files are waited for */
    First = Reader("a");
    DropAll("the cable is out");
    ConnectStatus = (NTSTATUS)SMBC_STATUS_BAD_NETWORK_PATH;
    Meanwhile = NetworkBack;
    HOST_CHECK(RunOthers() == 1);
    HOST_CHECK_MSG(Claims == 5 && Refused == 0, "%u asked for, %u refused", Claims, Refused);
    CloseHandleOf(First);
    EnterCriticalSection(&Only()->Lock);
    SmbcHeldCloseAll(Only());
    LeaveCriticalSection(&Only()->Lock);
    Settle();

    /* without open files nothing is asked */
    DropAll("the cable is out");
    HOST_CHECK(RunOthers() == 0);
    Stop();
}

/* The server's minute begins when it notices the loss, which can be when the network is back, and nobody has to use the files
 * in that minute. */
static void TestNoticedLate(void)
{
    static const ULONG OutMs[] = { 50000, 61000, 180000, 900000 };
    ULONGLONG Began;
    ULONG Done, i;

    for (i = 0; i < ARRAYSIZE(OutMs); i++)
    {
        Keeping();
        First = Reader("a");
        Second = Writer("b");
        DropAll("the cable is out");
        ConnectStatus = (NTSTATUS)SMBC_STATUS_BAD_NETWORK_PATH;
        BackAt = Clock + OutMs[i];
        HOST_CHECK(RunOthers() == 1);
        HOST_CHECK_MSG(Claims == 2 && Refused == 0 && Clock >= BackAt && Clock - BackAt < 30000,
                       "out for %u ms: %u asked for, %d ms after", (unsigned)OutMs[i], Claims, (int)(Clock - BackAt));
        BackAt = 0;
        InReachAgain();
        ReadOk(First, 0, 100, 100);
        HOST_CHECK(WriteTo(Second, &Done) == SMBC_STATUS_SUCCESS && Claims == 2);
        CloseHandleOf(First);
        CloseHandleOf(Second);
        RunOthers();
        StopKeeping();
    }

    /* it stays away: this comes to an end, and a caller is not refused for long because of it */
    Keeping();
    First = Reader("a");
    DropAll("the cable is out");
    ConnectStatus = (NTSTATUS)SMBC_STATUS_BAD_NETWORK_PATH;
    Began = Clock;
    Connects = 0;
    HOST_CHECK(RunOthers() == 1 && Claims == 0);
    HOST_CHECK_MSG(Clock - Began >= 15 * 60000 && Clock - Began < 20 * 60000 && Connects < 150, "%u ms, %u connects",
                   (unsigned)(Clock - Began), Connects);
    HOST_CHECK_MSG(Only()->RetryAt <= Clock + 1000, "%d ms", (int)(Only()->RetryAt - Clock));
    InReachAgain();
    ReadOk(First, 0, 100, 100);
    HOST_CHECK(Claims == 1);
    CloseHandleOf(First);
    RunOthers();
    StopKeeping();

    /* nobody uses these files any more: a minute is enough */
    Keeping();
    ReadAndClose("a");
    DropAll("the cable is out");
    ConnectStatus = (NTSTATUS)SMBC_STATUS_BAD_NETWORK_PATH;
    Began = Clock;
    HOST_CHECK(RunOthers() == 1);
    HOST_CHECK_MSG(Clock - Began < 70000, "%u ms", (unsigned)(Clock - Began));
    InReachAgain();
    ReadAndClose("a");
    StopKeeping();
}

/* whether a computer took the connection is known after a failed logon as well */
static void TestReached(void)
{
    static const SMBC_CRED_RECORD Account;

    Start();
    Open("server", "data", "a", &First);
    DropAll("the cable is out");
    EnterCriticalSection(&Only()->Lock);
    Only()->Reached = FALSE;
    Dials = TRUE;
    HOST_CHECK(SmbcConnectionOpen(Only(), "server", &Account, FALSE, 30000, 700) != SMBC_STATUS_SUCCESS);
    HOST_CHECK_MSG(ReachAsked == 700 && !Only()->Reached, "%u ms, %d", (unsigned)ReachAsked, Only()->Reached);
    Arrives = TRUE;
    HOST_CHECK(SmbcConnectionOpen(Only(), "server", &Account, FALSE, 30000, 700) != SMBC_STATUS_SUCCESS);
    HOST_CHECK(Only()->Reached);
    Arrives = FALSE;
    HOST_CHECK(SmbcConnectionOpen(Only(), "server", &Account, FALSE, 30000, 700) != SMBC_STATUS_SUCCESS);
    HOST_CHECK_MSG(Only()->Reached, "the first of two connects was taken");
    Dials = FALSE;
    LeaveCriticalSection(&Only()->Lock);
    CloseHandleOf(First);
    Stop();
}

/* the server knows the client again, and ends what is left of the lost connection */
static void TestSameClient(void)
{
    static const SMBC_CRED_RECORD Account;
    UCHAR Guid[16];

    Start();
    Open("server", "data", "a", &First);
    DropAll("the cable is out");
    EnterCriticalSection(&Only()->Lock);
    SmbcConnectionOpen(Only(), "server", &Account, FALSE, 1000, 1000);
    HOST_CHECK(UsedPrevious == 0x5E55);
    memcpy(Guid, Only()->ClientGuid, 16);
    HOST_CHECK(memcmp(Guid, "a random client", 16) == 0);
    SmbcConnectionOpen(Only(), "server", &Account, FALSE, 1000, 1000);
    HOST_CHECK(memcmp(UsedGuid, Guid, 16) == 0);
    LeaveCriticalSection(&Only()->Lock);
    CloseHandleOf(First);
    Stop();
}

/* a server that was silent hears of the lost connection only when the next logon has ended its session: a Samba server
 * that hears of it during that logon loses the files */
static void TestOldConnection(void)
{
    static const SMBC_CRED_RECORD Account;
    PSMBC_SESSION Session;

    Keeping();
    First = Reader("a");
    Session = Only();
    DropAll("the server does not answer");
    HOST_CHECK(OldOpen);
    EnterCriticalSection(&Session->Lock);
    HOST_CHECK(SmbcConnectionOpen(Session, "server", &Account, FALSE, 1000, 1000) != SMBC_STATUS_SUCCESS);
    HOST_CHECK_MSG(OldAtLogon && OldOpen, "the old connection is over before the server was reached: %d %d", OldAtLogon, OldOpen);
    LogsOn = TRUE;
    OldAtLogon = FALSE;
    HOST_CHECK(SmbcConnectionOpen(Session, "server", &Account, FALSE, 1000, 1000) == SMBC_STATUS_SUCCESS);
    LogsOn = FALSE;
    LeaveCriticalSection(&Session->Lock);
    HOST_CHECK_MSG(OldAtLogon && !OldOpen, "during the logon %d, after it %d", OldAtLogon, OldOpen);
    ReadOk(First, 0, 100, 100);
    HOST_CHECK(Claims == 1 && Refused == 0);
    CloseHandleOf(First);
    RunOthers();
    StopKeeping();
    HOST_CHECK(!OldOpen);

    /* nothing to get back: the server hears of it at once */
    Start();
    HOST_CHECK(Open("server", "data", "a", &First) == SMBC_STATUS_SUCCESS);
    DropAll("the server does not answer");
    HOST_CHECK(!OldOpen);
    CloseHandleOf(First);
    Stop();
}

/* ---- byte-range locks stay on this side while the server lets this client write alone, as in Windows 11 ---- */

#define ALONE (SMB2_LEASE_READ_CACHING | SMB2_LEASE_HANDLE_CACHING | SMB2_LEASE_WRITE_CACHING)
#define LOCK_OK(Handle, Offset, Length, Flags) \
    HOST_CHECK_MSG(LockAs(Handle, Offset, Length, Flags) == SMBC_STATUS_SUCCESS, "line %d", __LINE__)
#define ASKED(Count) HOST_CHECK_MSG(LockRequests == (Count), "line %d: %u lock requests, not %u", __LINE__, LockRequests, Count)

static void KeepingAlone(void)
{
    Keeping();
    LeaseOffer = ALONE;
}

static VOID LockFirst(VOID) { OtherStatus = LockAs(First, 500, 1, SMB2_LOCK_FLAG_EXCLUSIVE); }
static VOID OpenSecond(VOID) { Second = Writer("a"); }

static void TestLocksHere(void)
{
    static const uint16_t Dialects[] = { SMB2_VERSION_0210, SMB2_VERSION_0300, SMB2_VERSION_0311 };
    ULONG i, Done;

    for (i = 0; i < ARRAYSIZE(Dialects); i++)
    {
        KeepingAlone();
        Dialect = Dialects[i];
        First = Writer("a");
        HOST_CHECK_MSG(Asked.LeaseState == ALONE, "asked for %x", Asked.LeaseState);
        LOCK_OK(First, 1000, 100, SMB2_LOCK_FLAG_EXCLUSIVE);
        HOST_CHECK(WriteTo(First, &Done) == SMBC_STATUS_SUCCESS);
        DropAll("the cable is out");
        HOST_CHECK(WriteTo(First, &Done) == SMBC_STATUS_SUCCESS && Done == 100 && Claims == 1);
        LOCK_OK(First, 1000, 100, SMB2_LOCK_FLAG_UNLOCK);
        LOCK_OK(First, 1000, 100, SMB2_LOCK_FLAG_EXCLUSIVE);
        ASKED(0);
        CloseHandleOf(First);
        StopKeeping();
    }

    /* a file that is only read, and one that is opened again without a question */
    KeepingAlone();
    First = Reader("a");
    LOCK_OK(First, 0, 10, SMB2_LOCK_FLAG_EXCLUSIVE);
    DropAll("the cable is out");
    ReadOk(First, 0, 100, 100);
    LOCK_OK(First, 0, 10, SMB2_LOCK_FLAG_UNLOCK);
    CloseHandleOf(First);
    ReadAndClose("b");
    i = Sent[Create];
    First = Reader("b");
    HOST_CHECK(Sent[Create] == i);
    LOCK_OK(First, 0, 10, SMB2_LOCK_FLAG_EXCLUSIVE);
    ASKED(0);
    CloseHandleOf(First);
    StopKeeping();

    /* the new connection does not let it write alone any more */
    KeepingAlone();
    First = Writer("a");
    LOCK_OK(First, 0, 10, SMB2_LOCK_FLAG_SHARED);
    DropAll("the cable is out");
    LeaseOffer = SMB2_LEASE_READ_CACHING | SMB2_LEASE_HANDLE_CACHING;
    LOCK_OK(First, 20, 10, SMB2_LOCK_FLAG_EXCLUSIVE);
    ASKED(2);
    CloseHandleOf(First);
    StopKeeping();
}

/* what only the server can say about locks, it is asked about, and it knows the locks from before then */
static void TestLocksUnusual(void)
{
    static const struct { ULONGLONG Offset, Length; ULONG Flags; } Cases[] =
    {
        { 110, 16, SMB2_LOCK_FLAG_EXCLUSIVE }, { 90, 50, SMB2_LOCK_FLAG_SHARED }, { 100, 16, SMB2_LOCK_FLAG_EXCLUSIVE },
        { 115, 1, SMB2_LOCK_FLAG_SHARED }, { 90, 11, SMB2_LOCK_FLAG_SHARED }, { 300, 0, SMB2_LOCK_FLAG_EXCLUSIVE },
        { 200, ~0ull, SMB2_LOCK_FLAG_EXCLUSIVE }, { 100, 15, SMB2_LOCK_FLAG_UNLOCK }, { 300, 16, SMB2_LOCK_FLAG_UNLOCK },
    };
    struct { SMB2_UPCALL_HEADER Header; SMB2_LOCK_ELEMENT Elements[2]; } List = { { 0 } };
    SMB2_LOCK_PARAMS Params = { 0 };
    ULONG i, Done;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        KeepingAlone();
        First = Writer("a");
        LOCK_OK(First, 100, 16, SMB2_LOCK_FLAG_SHARED);
        LOCK_OK(First, 116, 16, SMB2_LOCK_FLAG_EXCLUSIVE);
        LOCK_OK(First, 84, 6, SMB2_LOCK_FLAG_EXCLUSIVE);
        ASKED(0);
        LOCK_OK(First, Cases[i].Offset, Cases[i].Length, Cases[i].Flags);
        HOST_CHECK_MSG(LockRequests == 2 && Locking.LockCount == 1 && Locking.Locks[0].offset == Cases[i].Offset &&
                       Locking.Locks[0].length == Cases[i].Length, "case %u: %u requests", i, LockRequests);
        HOST_CHECK(Kept[0].Locks == (Cases[i].Flags & SMB2_LOCK_FLAG_UNLOCK ? 2 : 4));
        /* and it stays that way */
        LOCK_OK(First, 1000, 16, SMB2_LOCK_FLAG_EXCLUSIVE);
        ASKED(3);
        CloseHandleOf(First);
        StopKeeping();
    }

    /* the owner of a shared lock may not write there either, and the server need not hear of it */
    KeepingAlone();
    First = Writer("a");
    LOCK_OK(First, 100, 16, SMB2_LOCK_FLAG_SHARED);
    LOCK_OK(First, 0, 16, SMB2_LOCK_FLAG_EXCLUSIVE);
    HOST_CHECK(WriteTo(First, &Done) == SMBC_STATUS_SUCCESS);
    ASKED(0);
    LOCK_OK(First, 99, 1, SMB2_LOCK_FLAG_SHARED);
    Journal[0] = 0;
    HOST_CHECK(WriteTo(First, &Done) == SMBC_STATUS_FILE_LOCK_CONFLICT && Done == 0);
    SAW("");
    ASKED(0);
    CloseHandleOf(First);
    StopKeeping();

    /* a list that unlocks everything, and one that does not fit */
    KeepingAlone();
    First = Writer("a");
    LOCK_OK(First, 10, 5, SMB2_LOCK_FLAG_EXCLUSIVE);
    LOCK_OK(First, 30, 5, SMB2_LOCK_FLAG_SHARED);
    List.Elements[0].Offset = 10;
    List.Elements[1].Offset = 30;
    List.Elements[0].Length = List.Elements[1].Length = 5;
    List.Elements[0].Flags = List.Elements[1].Flags = SMB2_LOCK_FLAG_UNLOCK;
    List.Header.Handle = First;
    List.Header.Data.Offset = FIELD_OFFSET(__typeof__(List), Elements);
    List.Header.Data.Length = sizeof(List.Elements);
    Params.Count = 2;
    HOST_CHECK(SmbcEngineLock(&List.Header, &Params) == SMBC_STATUS_SUCCESS);
    ASKED(0);
    LOCK_OK(First, 10, 5, SMB2_LOCK_FLAG_EXCLUSIVE);
    LOCK_OK(First, 30, 5, SMB2_LOCK_FLAG_SHARED);
    ASKED(0);
    List.Elements[1].Offset = 10;
    HOST_CHECK(SmbcEngineLock(&List.Header, &Params) == SMBC_STATUS_SUCCESS);
    ASKED(2);
    CloseHandleOf(First);
    StopKeeping();

    /* very many */
    KeepingAlone();
    First = Writer("a");
    for (i = 0; i < 64; i++)
        LOCK_OK(First, i * 10, 5, SMB2_LOCK_FLAG_EXCLUSIVE);
    ASKED(0);
    LOCK_OK(First, 1000, 5, SMB2_LOCK_FLAG_EXCLUSIVE);
    ASKED(2);
    HOST_CHECK(Kept[0].Locks == 65);
    CloseHandleOf(First);
    StopKeeping();
}

/* another open of the file on this client: the server looks after the locks from then on */
static void TestLocksTwoOpens(void)
{
    ULONG Done, i;

    KeepingAlone();
    First = Writer("a");
    LOCK_OK(First, 100, 16, SMB2_LOCK_FLAG_EXCLUSIVE);
    LOCK_OK(First, 200, 16, SMB2_LOCK_FLAG_SHARED);
    Journal[0] = 0;
    Second = Reader("a");
    SAW("-lock a ");
    HOST_CHECK(Locking.LockCount == 2 && LockRequests == 1);
    /* a request with more than one lock may not wait (MS-SMB2 3.3.5.14.2) */
    for (i = 0; i < Locking.LockCount && i < 2; i++)
        HOST_CHECK((Locking.Locks[i].flags & ~(SMB2_LOCK_FLAG_SHARED | SMB2_LOCK_FLAG_EXCLUSIVE)) ==
                   SMB2_LOCK_FLAG_FAIL_IMMEDIATELY);
    HOST_CHECK(ReadAt(Second, 100, 16, &Done) == SMBC_STATUS_FILE_LOCK_CONFLICT);
    LOCK_OK(Second, 300, 16, SMB2_LOCK_FLAG_EXCLUSIVE);
    ASKED(2);
    LOCK_OK(Second, 300, 16, SMB2_LOCK_FLAG_UNLOCK);
    ASKED(3);

    /* a file with locks at the server is given up; the others come back */
    DropAll("the cable is out");
    HOST_CHECK(WriteTo(First, &Done) == (NTSTATUS)SMBC_STATUS_UNEXPECTED_NETWORK_ERROR);
    ReadOk(Second, 1000, 100, 100);
    RunOthers();
    HOST_CHECK_MSG(Claims == 1 && Refused == 0 && Stopped == 0, "%u asked for", Claims);
    CloseHandleOf(First);
    CloseHandleOf(Second);
    RunOthers();
    HOST_CHECK(Claims == 1 && Stopped == 0 && OldFiles == 0);
    Stop();

    /* ... and it comes back when it was unlocked in time, */
    KeepingAlone();
    First = Writer("a");
    Second = Writer("a");
    LOCK_OK(First, 100, 16, SMB2_LOCK_FLAG_EXCLUSIVE);
    LOCK_OK(First, 100, 16, SMB2_LOCK_FLAG_UNLOCK);
    ASKED(2);
    DropAll("the cable is out");
    HOST_CHECK(WriteTo(First, &Done) == SMBC_STATUS_SUCCESS && Claims == 1);
    /* ... but is not asked for to be closed when it was not */
    LOCK_OK(Second, 100, 16, SMB2_LOCK_FLAG_EXCLUSIVE);
    DropAll("the cable is out");
    CloseHandleOf(Second);
    CloseHandleOf(First);
    RunOthers();
    HOST_CHECK(Stopped == 0 && OldFiles == 0);
    Stop();

    /* a lock while the second one is being opened */
    KeepingAlone();
    First = Writer("a");
    Silent[Create] = TRUE;
    Meanwhile = LockFirst;
    Answered = NULL;
    HOST_CHECK(OpenAs("a", CHANGE, SHARE_ALL, FILE_OPEN, 0, &Second) != SMBC_STATUS_SUCCESS || LockRequests == 1);
    Silent[Create] = FALSE;
    HOST_CHECK(OtherStatus == SMBC_STATUS_SUCCESS);
    ASKED(1);
    if (Second != 0)
        CloseHandleOf(Second);
    CloseHandleOf(First);
    Stop();

    /* the first one is not back yet from the lost connection, or does not come back */
    for (i = 0; i < 2; i++)
    {
        KeepingAlone();
        First = Writer("a");
        LOCK_OK(First, 100, 16, SMB2_LOCK_FLAG_EXCLUSIVE);
        DropAll("the cable is out");
        if (i == 1)
            RtlZeroMemory(Kept, sizeof(Kept));
        Second = Reader("a");
        HOST_CHECK(Claims == 1 && Refused == i);
        ASKED(1 - i);
        HOST_CHECK(WriteTo(First, &Done) == (i == 0 ? SMBC_STATUS_SUCCESS : (NTSTATUS)SMBC_STATUS_UNEXPECTED_NETWORK_ERROR));
        LOCK_OK(Second, 200, 16, SMB2_LOCK_FLAG_EXCLUSIVE);
        ASKED(2 - i);
        CloseHandleOf(First);
        CloseHandleOf(Second);
        RunOthers();
        StopKeeping();
    }

    /* both at once */
    KeepingAlone();
    Meanwhile = OpenSecond;
    First = Writer("a");
    LOCK_OK(First, 100, 16, SMB2_LOCK_FLAG_EXCLUSIVE);
    ASKED(1);
    LOCK_OK(Second, 200, 16, SMB2_LOCK_FLAG_EXCLUSIVE);
    ASKED(2);
    CloseHandleOf(First);
    CloseHandleOf(Second);
    StopKeeping();
}

/* another client wants the file: the server has the locks before it hears that the client may come in */
static void TestLocksBreak(void)
{
    static const uint32_t States[] = { 3, 1, 0 };
    uint8_t Key[16];
    ULONG i, Reads, Done;

    for (i = 0; i < ARRAYSIZE(States); i++)
    {
        KeepingAlone();
        First = Writer("a");
        memcpy(Key, Asked.LeaseKey, 16);
        LOCK_OK(First, 100, 16, SMB2_LOCK_FLAG_EXCLUSIVE);
        LOCK_OK(First, 200, 16, SMB2_LOCK_FLAG_SHARED);
        Journal[0] = 0;
        Silent[Other] = TRUE;
        Break(Key, ALONE, States[i], TRUE);
        SAW("-lock ");
        Silent[Other] = FALSE;
        Settle();
        Settle();
        SAW("-lock -answer ");
        HOST_CHECK(Kept[0].Locks == 2 && Acknowledged.lease_state == States[i] && memcmp(Acknowledged.lease_key, Key, 16) == 0);
        LOCK_OK(First, 300, 16, SMB2_LOCK_FLAG_EXCLUSIVE);
        ASKED(2);
        CloseHandleOf(First);
        StopKeeping();
    }

    /* without locks the answer does not wait, and what the lease still allows goes on */
    KeepingAlone();
    First = Reader("a");
    memcpy(Key, Asked.LeaseKey, 16);
    ReadOk(First, 0, 100, 100);
    ReadAndClose("b");
    Journal[0] = 0;
    Break(Key, ALONE, 3, TRUE);
    SAW("-answer ");
    Reads = Sent[Read];
    ReadOk(First, 0, 100, 100);
    HOST_CHECK(Sent[Read] == Reads);
    CloseHandleOf(First);
    HOST_CHECK(Only()->HeldCount == 2);
    Break(Asked.LeaseKey, ALONE, 3, TRUE);
    HOST_CHECK(Only()->HeldCount == 2 && Acknowledged.lease_state == 3);
    First = Reader("b");
    LOCK_OK(First, 0, 10, SMB2_LOCK_FLAG_EXCLUSIVE);
    ASKED(1);
    CloseHandleOf(First);
    Break(Key, 3, 1, TRUE);
    HOST_CHECK(Only()->HeldCount == 0);
    StopKeeping();

    /* the connection is lost before the server has the locks */
    KeepingAlone();
    First = Writer("a");
    LOCK_OK(First, 100, 16, SMB2_LOCK_FLAG_EXCLUSIVE);
    Silent[Other] = TRUE;
    Break(Asked.LeaseKey, ALONE, 3, TRUE);
    DropAll("the cable is out");
    Silent[Other] = FALSE;
    HOST_CHECK(WriteTo(First, &Done) == (NTSTATUS)SMBC_STATUS_UNEXPECTED_NETWORK_ERROR && Claims == 0);
    CloseHandleOf(First);
    HOST_CHECK(OldFiles == 0);
    Stop();
}

static void TestShortReads(void)
{
    static const ULONG Most[] = { 4096, 5000, SMBC_DATA_BLOCK, SMBC_DATA_BLOCK + 100, CHUNK - 1 };
    ULONGLONG Offset;
    ULONG i, Round, Returned;

    for (i = 0; i < 2 * ARRAYSIZE(Most); i++)
    {
        if (i % 2 == 0)
            Start();
        else
            ReadLeases();
        First = Reader("a");
        for (Round = 0; Round < 3; Round++)
        {
            ReadMost = Round == 1 ? 0xFFFFFFFF : Most[i / 2];
            for (Offset = 0; Offset <= FILE_SIZE; Offset += CHUNK)
                ReadOk(First, Offset, CHUNK, (ULONG)min(CHUNK, FILE_SIZE - Offset));
            ReadOk(First, 300000, 60000, 60000);
        }
        ReadMost = 0xFFFFFFFF;
        Stop();
    }

    /* the end that the server named when the file was opened is not asked for again */
    Start();
    First = Reader("a");
    ReadFrom(First, FILE_SIZE - 100, 4096, 1);
    ReadFrom(First, FILE_SIZE - 5000, CHUNK, 1);
    /* the file became shorter */
    FileNow = 10000;
    ReadOk(First, 0, CHUNK, 10000);
    FileNow = FILE_SIZE;
    /* what comes after the short part cannot be read */
    ReadMost = 4096;
    ReadFails = 3;
    HOST_CHECK(ReadAt(First, 0, CHUNK, &Returned) == (NTSTATUS)SMBC_STATUS_FILE_LOCK_CONFLICT && Returned == 0);
    /* a server that hands out single bytes does not hold the caller longer than any other */
    ReadMost = 1;
    ReadTakes = 1000;
    Offset = Clock;
    HOST_CHECK(ReadAt(First, 0, CHUNK, &Returned) == (NTSTATUS)SMBC_STATUS_IO_TIMEOUT && Returned == 0);
    HOST_CHECK_MSG(Clock - Offset <= SMB2_RDR_BUDGET_MS + 1000, "%llu ms", (unsigned long long)(Clock - Offset));
    ReadTakes = 0;
    ReadMost = 0xFFFFFFFF;
    ReadOk(First, 0, CHUNK, CHUNK);
    Stop();
}

static void TestTraffic(void)
{
    const LUID Other = { 6, 0 };
    ULONGLONG Handle, In = 1, Out = 1;

    Start();
    HOST_CHECK(!SmbcSessionTraffic(L"counted", &Luid, &In, &Out));
    HOST_CHECK(Open("counted", "s", "a.txt", &Handle) == SMBC_STATUS_SUCCESS);
    HOST_CHECK(SmbcSessionTraffic(L"COUNTED", &Luid, &In, &Out) && In == 0 && Out == 0);
    EnterCriticalSection(&Only()->Lock);
    Traffic(Only()->Ctx, 0xFFFFFFF0u, 40);
    LeaveCriticalSection(&Only()->Lock);
    EnterCriticalSection(&Only()->Lock);
    Traffic(Only()->Ctx, 0x20, 2);
    LeaveCriticalSection(&Only()->Lock);
    HOST_CHECK(SmbcSessionTraffic(L"counted", &Luid, &In, &Out) && In == 0x100000010ull && Out == 42);
    HOST_CHECK(!SmbcSessionTraffic(L"counted", &Other, &In, &Out));
    HOST_CHECK(!SmbcSessionTraffic(L"count", &Luid, &In, &Out));

    /* a new connection goes on counting */
    DropAll("the cable is out");
    HOST_CHECK(CloseHandleOf(Handle) != SMBC_STATUS_PENDING);
    HOST_CHECK(Open("counted", "s", "a.txt", &Handle) == SMBC_STATUS_SUCCESS);
    EnterCriticalSection(&Only()->Lock);
    Traffic(Only()->Ctx, 1, 1);
    LeaveCriticalSection(&Only()->Lock);
    HOST_CHECK(SmbcSessionTraffic(L"counted", &Luid, &In, &Out) && In == 0x100000011ull && Out == 43);
    HOST_CHECK(CloseHandleOf(Handle) == SMBC_STATUS_SUCCESS);
    Stop();
}

/* who the server knows the user as */
static void TestAccount(void)
{
    const LUID Other = { 6, 0 };
    ULONGLONG Handle;
    WCHAR Name[32];

    Start();
    HOST_CHECK(!SmbcSessionAccount(L"nas", &Luid, Name, ARRAYSIZE(Name)));
    HOST_CHECK(Open("nas", "s", "a.txt", &Handle) == SMBC_STATUS_SUCCESS);
    Only()->HaveCred = TRUE;
    strcpy(Only()->Cred.User, "nasuser");
    HOST_CHECK(SmbcSessionAccount(L"NAS", &Luid, Name, ARRAYSIZE(Name)) && wcscmp(Name, L"nasuser") == 0);
    strcpy(Only()->Cred.Domain, "WORK");
    HOST_CHECK(SmbcSessionAccount(L"nas", &Luid, Name, ARRAYSIZE(Name)) && wcscmp(Name, L"WORK\\nasuser") == 0);
    HOST_CHECK(!SmbcSessionAccount(L"nas", &Luid, Name, 12) && !SmbcSessionAccount(L"nas", &Other, Name, ARRAYSIZE(Name)));
    Only()->Guest = TRUE;
    HOST_CHECK(SmbcSessionAccount(L"nas", &Luid, Name, ARRAYSIZE(Name)) && wcscmp(Name, L"Guest") == 0);
    Only()->Guest = FALSE;
    Only()->Cred.User[0] = 0;
    HOST_CHECK(!SmbcSessionAccount(L"nas", &Luid, Name, ARRAYSIZE(Name)));
    HOST_CHECK(LocksHeld == 0 && CloseHandleOf(Handle) == SMBC_STATUS_SUCCESS);
    DropAll("the cable is out");
    HOST_CHECK(!SmbcSessionAccount(L"nas", &Luid, Name, ARRAYSIZE(Name)));
    Stop();
}

static void TestRing(void)
{
    static CHAR Text[SMBC_RING_SIZE * 192];
    const LUID First = { 0x1111, 0 }, Second = { 0x1111, 1 }, Third = { 0x2222, 0 };
    SMB2_UPCALL_HEADER Upcall = { 0 };

    g_RingNext = g_RingCount = 0;
    Upcall.LogonId = First;
    SmbcEngineRingAdd(&Upcall, SMBC_STATUS_SUCCESS, 0, "create alice");
    Upcall.LogonId = Second;
    SmbcEngineRingAdd(&Upcall, SMBC_STATUS_SUCCESS, 0, "create bob");
    HOST_CHECK(SmbcEngineRingDump(&First, Text, sizeof(Text)) == strlen(Text));
    HOST_CHECK(strstr(Text, "alice") != NULL && strstr(Text, "bob") == NULL);
    SmbcEngineRingDump(&Second, Text, sizeof(Text));
    HOST_CHECK(strstr(Text, "alice") == NULL && strstr(Text, "bob") != NULL);
    HOST_CHECK(SmbcEngineRingDump(&Third, Text, sizeof(Text)) == 0 && Text[0] == 0);
    SmbcEngineRingDump(NULL, Text, sizeof(Text));
    HOST_CHECK(strstr(Text, "alice") != NULL && strstr(Text, "bob") != NULL);
    g_RingNext = g_RingCount = 0;
}

int main(void)
{
    TestRing();
    TestShortReads();
    TestTraffic();
    TestAccount();
    TestReached();
    TestSameClient();
    TestOldConnection();
    TestLocksHere();
    TestLocksUnusual();
    TestLocksTwoOpens();
    TestLocksBreak();
    TestRenamedDuringClaim();
    TestClaimEndsConnection();
    TestComesBack();
    TestLostOnTheWay();
    TestLeftBehind();
    TestLeftBehindLate();
    TestPromiseBroken();
    TestAskedForSoon();
    TestNoticedLate();
    TestDataUnheard();
    TestLeaseBrokenAtOnce();
    TestData();
    TestSnapshots();
    TestAttributesRight();
    TestPipe();
    TestPipeDeafToCancel();
    TestFilesCount();
    TestManyFilesCount();
    TestUnlist();
    TestReadAheadLease();
    TestHeldReopen();
    TestHeldMatch();
    TestHeldChange();
    TestRenameTwice();
    TestHeldBreak();
    TestHeldInTheWay();
    TestLeaseKeys();
    TestLeaseKeyLives();
    TestHeldEnd();
    TestLocks();
    TestLockWaits();
    TestLockedClose();
    TestLockedWrites();
    TestNames();
    TestNamesWatched();
    TestNamesWrong();
    TestDrive();
    TestIdle();
    TestUsed();
    TestWatch();
    TestLimits();
    TestLongPath();
    TestInterleaved();
    TestSilentServer();
    TestLostConnection();
    TestShareComesBack();
    TestReadAhead();
    TestReadAheadSlow();
    TestReadAheadMany();
    TestDirectory();
    TestDirectoryRest();
    TestDirectoryNames();
    TestVolume();
    TestSecurity();
    TestCreateSecurity();
    TestLinks();
    TestDfs();
    TestControl();
    TestForgotten();
    TestBusyServer();
    TestForgottenWatched();
    TestFileInformation();
    TestProtocol();
    return HOST_CHECK_DONE();
}
