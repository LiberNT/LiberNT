/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The SMB engine's operations against a scripted server that answers, stays silent or goes away while they wait
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <string.h>
#define _strdup strdup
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

#include "base/services/smbc/engine.c"
#include "base/services/smbc/engine_write.c"
#include "base/services/smbc/engine_setinfo.c"
#include "base/services/smbc/table.c"
#include "base/services/smbc/connection.c"
#include "base/services/smbc/pipeline.c"
#include "base/services/smbc/readahead.c"
#include "base/services/smbc/status.c"
#include <hostcheck.h>

#define FILE_SIZE (1024 * 1024 + 100)
#define CHUNK     (64 * 1024)

typedef enum { TreeConnect, Create, Close, Read, Write, Directory, Query, Cancel, Notify, Other, Commands } COMMAND;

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
    smb2_command_cb Callback;
    void *Context;
};

struct smb2_context
{
    struct smb2_pdu *Queue;
    uint32_t Tree, LastTree;
    BOOL Lost;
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
static VOID (*Meanwhile)(VOID);
static VOID (*DirectoryAnswer)(struct smb2_pdu *Pdu, struct smb2_query_directory_reply *Reply);
static UCHAR QueryAnswer[40], QueryType, QueryClass;
static ULONGLONG Clock = 1;
static ULONG Quiet, Expired;

/* ---- the system ---- */

VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Lock) { RtlZeroMemory(Lock, sizeof(*Lock)); }
VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Lock) { HOST_CHECK(Lock->RecursionCount == 0); }
DWORD WINAPI GetCurrentThreadId(VOID) { return 7; }

VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Lock)
{
    Lock->OwningThread = (HANDLE)7;
    if (Lock->RecursionCount++ == 0)
        LocksHeld++;
}

VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Lock)
{
    HOST_CHECK(Lock->RecursionCount > 0);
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
VOID WINAPI InitializeConditionVariable(PCONDITION_VARIABLE Variable) { }
VOID WINAPI WakeAllConditionVariable(PCONDITION_VARIABLE Variable) { }
ULONGLONG WINAPI GetTickCount64(VOID) { return Clock; }
DWORD WINAPI GetTickCount(VOID) { return (DWORD)Clock; }
VOID SmbcLogOpen(VOID) { }
VOID SmbcLogClose(VOID) { }
VOID SmbcLog(const char *Format, ...) { }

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
int WSAAPI closesocket(SOCKET Socket) { return 0; }
int WSAAPI send(SOCKET Socket, const char *Buffer, int Length, int Flags) { return Length; }
int WSAAPI recv(SOCKET Socket, char *Buffer, int Length, int Flags) { return -1; }
int WSAAPI WSAGetLastError(VOID) { return 0; }

int WSAAPI WSAPoll(LPWSAPOLLFD Fds, ULONG Count, INT Timeout)
{
    HOST_CHECK(LocksHeld == 0);
    if (Quiet)
        return Quiet-- == 2 ? 0 : SOCKET_ERROR;
    Fds[0].revents = POLLIN;
    return 1;
}

/* ---- the server ---- */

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
    } Reply;
    struct smb2_pdu *Pdu, *Target;
    int Status;
    uint32_t i;

    for (Pdu = Ctx->Queue; Pdu != NULL && (!Pdu->Sent || Silent[Pdu->Command]); Pdu = Pdu->Next)
        ;
    if (Pdu == NULL)
        return FALSE;
    RtlZeroMemory(&Reply, sizeof(Reply));
    Status = Answers[Pdu->Command];
    Answers[Pdu->Command] = 0;
    EnterCriticalSection(&CONTAINING_RECORD(g_Sessions.Flink, SMBC_SESSION, Link)->Lock);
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
        Finish(Ctx, Pdu, Status, NULL);
        break;
    case Create:
        Reply.Create.end_of_file = Reply.Create.allocation_size = FILE_SIZE;
        Reply.Create.create_action = FILE_OPENED;
        memcpy(Reply.Create.file_id, &NextFile, sizeof(NextFile));
        NextFile++;
        Finish(Ctx, Pdu, Status, Status == 0 ? &Reply : NULL);
        break;
    case Read:
        if (Status == 0 && Pdu->Offset >= FILE_SIZE)
            Status = (int)SMBC_STATUS_END_OF_FILE;
        if (Status == 0)
        {
            Reply.Read.data_length = (uint32_t)min(Pdu->Length, FILE_SIZE - Pdu->Offset);
            for (i = 0; i < Reply.Read.data_length; i++)
                Pdu->Buffer[i] = Content(Pdu->Offset + i);
        }
        Finish(Ctx, Pdu, Status, Status == 0 ? &Reply : NULL);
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
        return WAIT_OBJECT_0;
    if (Timeout == INFINITE)
    {
        HOST_CHECK_MSG(FALSE, "a wait without an end");
        exit(1);
    }
    Clock += Timeout;
    return WAIT_TIMEOUT;
}

BOOL WINAPI SleepConditionVariableCS(PCONDITION_VARIABLE Variable, PCRITICAL_SECTION Lock, DWORD Timeout)
{
    BOOL Answered;

    LeaveCriticalSection(Lock);
    HOST_CHECK(LocksHeld == 0);
    RunMeanwhile();
    Answered = Server != NULL && Answer(Server);
    EnterCriticalSection(Lock);
    return Answered;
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
    while (Ctx->Queue != NULL)
        Finish(Ctx, Ctx->Queue, SMB2_STATUS_SHUTDOWN, NULL);
    if (Server == Ctx)
        Server = NULL;
    free(Ctx);
    Contexts--;
}

const char *smb2_get_error(struct smb2_context *Ctx) { return ""; }
t_socket smb2_get_fd(struct smb2_context *Ctx) { return 5; }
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

int smb2_connect_share_async(struct smb2_context *Ctx, const char *Name, const char *Share, const char *User,
                             smb2_command_cb Callback, void *Context)
{
    return -1;
}

int SmbcContextWait(struct smb2_context *Ctx, PSMBC_CB Cb, DWORD TimeoutMs) { return -1; }
NTSTATUS SmbcContextStatus(struct smb2_context *Ctx, const SMBC_CB *Cb, int Status) { return SMBC_STATUS_IO_TIMEOUT; }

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
        }
    return 0;
}

struct smb2_pdu *smb2_cmd_tree_connect_async(struct smb2_context *Ctx, struct smb2_tree_connect_request *Request,
                                             smb2_command_cb Callback, void *Context)
{
    return Pdu(Ctx, TreeConnect, NULL, Callback, Context);
}

struct smb2_pdu *smb2_cmd_create_async(struct smb2_context *Ctx, struct smb2_create_request *Request,
                                       smb2_command_cb Callback, void *Context)
{
    return Pdu(Ctx, Create, NULL, Callback, Context);
}

struct smb2_pdu *smb2_cmd_close_async(struct smb2_context *Ctx, struct smb2_close_request *Request,
                                      smb2_command_cb Callback, void *Context)
{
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
    return New;
}

struct smb2_pdu *smb2_cmd_query_info_raw_async(struct smb2_context *Ctx, struct smb2_query_info_request *Request,
                                               smb2_command_cb Callback, void *Context)
{
    struct smb2_pdu *New = Pdu(Ctx, Query, Request->file_id, Callback, Context);

    New->Length = Request->output_buffer_length;
    QueryType = Request->info_type;
    QueryClass = Request->file_info_class;
    return New;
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

struct smb2_pdu *smb2_cmd_set_info_async(struct smb2_context *Ctx, struct smb2_set_info_request *Request,
                                         smb2_command_cb Callback, void *Context)
{
    return Pdu(Ctx, Other, Request->file_id, Callback, Context);
}

struct smb2_pdu *smb2_cmd_lock_async(struct smb2_context *Ctx, struct smb2_lock_request *Request, smb2_command_cb Callback,
                                     void *Context)
{
    return Pdu(Ctx, Other, Request->file_id, Callback, Context);
}

struct smb2_pdu *smb2_cmd_flush_async(struct smb2_context *Ctx, struct smb2_flush_request *Request,
                                      smb2_command_cb Callback, void *Context)
{
    return Pdu(Ctx, Other, Request->file_id, Callback, Context);
}

void smb2_set_passthrough(struct smb2_context *Ctx, int Passthrough) { }

/* ---- the logon ---- */

static NTSTATUS ConnectStatus;

NTSTATUS SmbcLinkConnect(PSMBC_SESSION Session, const SMBC_CRED_RECORD *Offered, DWORD WaitMs)
{
    if (Session->Connected)
        return SMBC_STATUS_SUCCESS;
    if (ConnectStatus != SMBC_STATUS_SUCCESS)
        return ConnectStatus;
    Session->Ctx = smb2_init_context();
    Session->MaxReadSize = smb2_get_max_read_size(Session->Ctx);
    return SmbcConnectionStart(Session);
}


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
static const LUID Luid = { 5, 0 };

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
    ULONG Used = 0;

    Params.Drive = Drive;
    RtlZeroMemory(&Record, sizeof(Record));
    Record.Header.LogonId = Luid;
    Region(&Record.Header.Server, &Used, Name);
    Region(&Record.Header.Share, &Used, Share);
    Region(&Record.Header.Path, &Used, Path);
    Status = SmbcEngineCreate(Upcall, &Params, &Result);
    HOST_CHECK((Status == SMBC_STATUS_SUCCESS) == (Result.Handle != 0));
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

static void Start(void)
{
    RtlZeroMemory(Answers, sizeof(Answers));
    RtlZeroMemory(Silent, sizeof(Silent));
    RtlZeroMemory(Sent, sizeof(Sent));
    ConnectStatus = SMBC_STATUS_SUCCESS;
    Meanwhile = NULL;
    SmbcTablesStart();
}

/* nothing that a test made is left behind */
static void Stop(void)
{
    DropAll("the test ends");
    RunReaders();
    SmbcTablesStop();
    HOST_CHECK_MSG(Contexts == 0 && Pdus == 0 && EventCount == 0 && Workers == 0 && LocksHeld == 0 && g_Armed == 0,
                   "contexts %u commands %u events %u workers %u locks %u windows %d", Contexts, Pdus, EventCount, Workers,
                   LocksHeld, (int)g_Armed);
}

/* ---- the tests ---- */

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
    HOST_CHECK(Watch(First, 13, &Returned) == (NTSTATUS)SMBC_STATUS_CANCELLED && Sent[Cancel] == 3);
    SmbcCallCancel(13);
    HOST_CHECK(Sent[Cancel] == 3 && Outstanding() == 0);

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
    HOST_CHECK(SmbcOpensCount(&Luid, NULL, L'X') == 41 && SmbcOpensCount(&Luid, NULL, L'Y') == 1);
    HOST_CHECK(SmbcOpensCount(&Luid, L"\\\\NAS\\data", 0) == 42 && SmbcOpensCount(&Luid, L"\\\\nas\\other", 0) == 1);
    HOST_CHECK(SmbcOpensCount(&Luid, L"\\\\nas\\dat", 0) == 0 && SmbcOpensCount(&Luid, L"\\\\na\\data", 0) == 0);
    HOST_CHECK(SmbcOpensCount(&Other, NULL, L'X') == 0 && SmbcOpensCount(&Other, L"\\\\nas\\data", 0) == 0);

    /* one of them is closed by its owner while the server answers the first close */
    Second = Handles[39];
    Meanwhile = CloseThroughDrive;
    SmbcOpensRevoke(&Luid, L'X');
    HOST_CHECK(Meanwhile == NULL && OtherStatus == SMBC_STATUS_SUCCESS);
    HOST_CHECK_MSG(Sent[Close] == 41, "%u files closed on the server", Sent[Close]);
    HOST_CHECK(SmbcOpensCount(&Luid, NULL, L'X') == 0 && SmbcOpensCount(&Luid, L"\\\\nas\\data", 0) == 2);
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
    HOST_CHECK(ReadAt(First, 0, 100, &Returned) == (NTSTATUS)SMBC_STATUS_CONNECTION_DISCONNECTED);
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
    HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_CONNECTION_DISCONNECTED, "an open of the lost one: %08X", (unsigned)Status);
    HOST_CHECK(Sent[Read] == Reads);
    HOST_CHECK(CloseHandleOf(First) == SMBC_STATUS_SUCCESS && Sent[Close] == 0);
    HOST_CHECK(ReadAt(Handle, 0, 100, &Returned) == SMBC_STATUS_SUCCESS && Returned == 100);

    /* the reader thread finds the connection closed */
    Server->Lost = TRUE;
    RunReaders();
    HOST_CHECK(Contexts == 0);
    HOST_CHECK(ReadAt(Handle, 0, 100, &Returned) == (NTSTATUS)SMBC_STATUS_CONNECTION_DISCONNECTED);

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

static void TestReadAhead(void)
{
    ULONGLONG Offset;
    ULONG Returned, Reads;

    Start();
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
    HOST_CHECK(g_Armed == 1);
    WriteSecond();
    HOST_CHECK(OtherStatus == SMBC_STATUS_SUCCESS && OtherReturned == 8);
    HOST_CHECK(g_Armed == 0);
    Reads = Sent[Read];
    HOST_CHECK(ReadAt(First, Offset, CHUNK, &Returned) == SMBC_STATUS_SUCCESS && Returned == CHUNK);
    HOST_CHECK(Sent[Read] > Reads);

    for (Offset = 0; Offset < 2 * CHUNK; Offset += CHUNK)
        ReadAt(First, Offset, CHUNK, &Returned);
    Meanwhile = CloseFirst;
    ReadAt(First, Offset, CHUNK, &Returned);
    HOST_CHECK(OtherStatus == SMBC_STATUS_SUCCESS && g_Armed == 0);
    Stop();

    Start();
    Open("server", "data", "a", &First);
    for (Offset = 0; Offset < 2 * CHUNK; Offset += CHUNK)
        ReadAt(First, Offset, CHUNK, &Returned);
    Silent[Read] = TRUE;
    Meanwhile = LoseServer;
    HOST_CHECK(ReadAt(First, Offset, CHUNK, &Returned) == (NTSTATUS)SMBC_STATUS_CONNECTION_DISCONNECTED);
    Stop();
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

int main(void)
{
    TestDrive();
    TestIdle();
    TestWatch();
    TestLimits();
    TestLongPath();
    TestInterleaved();
    TestSilentServer();
    TestLostConnection();
    TestShareComesBack();
    TestReadAhead();
    TestDirectory();
    TestVolume();
    TestFileInformation();
    return HOST_CHECK_DONE();
}
