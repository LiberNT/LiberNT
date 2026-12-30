/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The SMB operations behind the upcalls, the log and the ring of the last upcalls
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winternl.h> /* FILE_OPENED and the other create actions */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>

/* winioctl.h (through windows.h) defines these two as well, with the same values */
#undef FILE_DEVICE_CD_ROM
#undef FILE_DEVICE_DISK

#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include <smb2/libsmb2-raw.h>
#include <smb2/smb2-errors.h>

#include "engine_core.h"
#include "cache.h"
#include "snapshot.h"
#include "wait.h"
#include "servers.h" /* the known servers before the system resolver */
#include "pipeline.h"

/* NT layouts the QUERY_INFO conversions fill (the class values are the SMB2 ones) */
typedef struct _SMBC_FILE_BASIC_INFORMATION {
    LARGE_INTEGER CreationTime;
    LARGE_INTEGER LastAccessTime;
    LARGE_INTEGER LastWriteTime;
    LARGE_INTEGER ChangeTime;
    ULONG FileAttributes;
} SMBC_FILE_BASIC_INFORMATION;

typedef struct _SMBC_FILE_NETWORK_OPEN_INFORMATION {
    LARGE_INTEGER CreationTime;
    LARGE_INTEGER LastAccessTime;
    LARGE_INTEGER LastWriteTime;
    LARGE_INTEGER ChangeTime;
    LARGE_INTEGER AllocationSize;
    LARGE_INTEGER EndOfFile;
    ULONG FileAttributes;
} SMBC_FILE_NETWORK_OPEN_INFORMATION;

typedef struct _SMBC_FILE_ATTRIBUTE_TAG_INFORMATION {
    ULONG FileAttributes;
    ULONG ReparseTag;
} SMBC_FILE_ATTRIBUTE_TAG_INFORMATION;

static CRITICAL_SECTION g_RingLock;
static SMBC_RING_ENTRY g_Ring[SMBC_RING_SIZE];
static ULONG g_RingNext;
static ULONG g_RingCount;

/* ---- the ring ---------------------------------------------------------------------------------- */

VOID
SmbcEngineRingAdd(PSMB2_UPCALL_HEADER Upcall, NTSTATUS Status, ULONG Information, const char *Text)
{
    SMBC_RING_ENTRY *Entry;

    EnterCriticalSection(&g_RingLock);
    Entry = &g_Ring[g_RingNext];
    g_RingNext = (g_RingNext + 1) % SMBC_RING_SIZE;
    if (g_RingCount < SMBC_RING_SIZE)
        g_RingCount++;
    Entry->Xid = Upcall->Xid;
    Entry->Opcode = Upcall->Opcode;
    Entry->LogonId = Upcall->LogonId;
    Entry->Status = Status;
    Entry->Information = Information;
    Entry->Tick = GetTickCount();
    lstrcpynA(Entry->Text, Text != NULL ? Text : "", sizeof(Entry->Text));
    LeaveCriticalSection(&g_RingLock);
}

/* the ring oldest first as text; returns the bytes written */
ULONG
SmbcEngineRingDump(const LUID *LogonId, PSTR Buffer, ULONG Size)
{
    ULONG Index, Count, Used = 0;
    int Length;

    if (Size == 0)
        return 0;
    Buffer[0] = 0;
    EnterCriticalSection(&g_RingLock);
    for (Count = 0, Index = (g_RingNext + SMBC_RING_SIZE - g_RingCount) % SMBC_RING_SIZE;
         Count < g_RingCount; Count++, Index = (Index + 1) % SMBC_RING_SIZE)
    {
        if (LogonId != NULL && (g_Ring[Index].LogonId.LowPart != LogonId->LowPart ||
                                g_Ring[Index].LogonId.HighPart != LogonId->HighPart))
            continue;
        Length = _snprintf(Buffer + Used, Size - Used - 1,
                           "xid %I64u op %lu status %08lX info %lu t %lu %s\r\n",
                           g_Ring[Index].Xid, g_Ring[Index].Opcode, (ULONG)g_Ring[Index].Status,
                           g_Ring[Index].Information, g_Ring[Index].Tick, g_Ring[Index].Text);
        if (Length < 0 || (ULONG)Length >= Size - Used - 1)
            break; /* full: the rest is in the status file */
        Used += Length;
    }
    LeaveCriticalSection(&g_RingLock);
    Buffer[Used] = 0;
    return Used;
}

/* the whole ring into %SystemRoot%\system32\smbc-status.log (overwritten) */
VOID
SmbcEngineRingWrite(VOID)
{
    WCHAR Path[MAX_PATH];
    UINT Folder = GetSystemDirectoryW(Path, ARRAYSIZE(Path));
    DWORD Length, Written;
    HANDLE File;
    CHAR *Text;

    if (Folder == 0 || Folder + ARRAYSIZE(SMBC_STATUS_FILE) > ARRAYSIZE(Path))
        return;
    lstrcatW(Path, SMBC_STATUS_FILE);
    Text = malloc(SMBC_RING_SIZE * 192);
    if (Text == NULL)
        return;
    Length = SmbcEngineRingDump(NULL, Text, SMBC_RING_SIZE * 192);
    File = SmbcLogCreateFile(Path, GENERIC_WRITE, CREATE_ALWAYS);
    if (File != INVALID_HANDLE_VALUE)
    {
        WriteFile(File, Text, Length, &Written, NULL);
        CloseHandle(File);
    }
    free(Text);
}

/* ---- UTF-16 (the record's strings, not terminated) and UTF-8 (libsmb2's names) -------------------- */

/* a string of the record in UTF-8; the caller frees it */
NTSTATUS
SmbcRecordUtf8(PSMB2_UPCALL_HEADER Upcall, const SMB2_REGION *Region, PSTR *Utf8)
{
    PCWSTR Text = (PCWSTR)((PUCHAR)Upcall + Region->Offset);
    int Chars = Region->Length / sizeof(WCHAR), Size = 0;

    *Utf8 = NULL;
    if (Region->Length % sizeof(WCHAR) != 0)
        return SMBC_STATUS_INVALID_PARAMETER;
    if (Chars != 0 && (Size = WideCharToMultiByte(CP_UTF8, 0, Text, Chars, NULL, 0, NULL, NULL)) <= 0)
        return SMBC_STATUS_INVALID_PARAMETER;
    *Utf8 = malloc(Size + 1);
    if (*Utf8 == NULL)
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    if (Chars != 0)
        WideCharToMultiByte(CP_UTF8, 0, Text, Chars, *Utf8, Size, NULL, NULL);
    (*Utf8)[Size] = 0;
    return SMBC_STATUS_SUCCESS;
}

static BOOL
SmbcRecordString(PSMB2_UPCALL_HEADER Upcall, const SMB2_REGION *Region, WCHAR *Dst, ULONG DstChars)
{
    ULONG Chars = Region->Length / sizeof(WCHAR);

    if (Region->Length % sizeof(WCHAR) != 0 || Chars >= DstChars)
        return FALSE;
    if (Chars != 0)
        memcpy(Dst, (PCHAR)Upcall + Region->Offset, Region->Length);
    Dst[Chars] = 0;
    return TRUE;
}

/* ---- CONNECT ---------------------------------------------------------------- */

BOOL
SmbcEngineStart(VOID)
{
    WSADATA WsaData;

    SmbcTablesStart();
    InitializeCriticalSection(&g_RingLock);
    RtlZeroMemory(g_Ring, sizeof(g_Ring));
    SmbcLogOpen();
    SmbcLog("smbc: engine starting\n");
    if (WSAStartup(MAKEWORD(2, 2), &WsaData) != 0)
    {
        SmbcLog("smbc: WSAStartup failed with %d\n", WSAGetLastError());
        return FALSE;
    }
    return TRUE;
}

VOID
SmbcEngineStop(VOID)
{
    SmbcTablesStop();
    SmbcEngineRingWrite();
    WSACleanup();
    SmbcLogClose();
}

NTSTATUS
SmbcEngineConnect(PSMB2_UPCALL_HEADER Upcall, PSMB2_CONNECT_RESULT Result)
{
    WCHAR Server[SMBC_MAX_NAME + 1];
    PSMBC_SESSION Session;
    NTSTATUS Status;

    RtlZeroMemory(Result, sizeof(SMB2_CONNECT_RESULT));
    if (!SmbcRecordString(Upcall, &Upcall->Server, Server, ARRAYSIZE(Server)) || Server[0] == 0)
        return SMBC_STATUS_INVALID_PARAMETER;
    Session = SmbcSessionAcquire(Server, &Upcall->LogonId);
    if (Session == NULL)
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    EnterCriticalSection(&Session->Lock);
    Status = SmbcLinkConnect(Session, NULL, Upcall->TimeoutMs ? Upcall->TimeoutMs : SMB2_RDR_BUDGET_MS);
    Result->Session = Session->Id;
    Result->MaxReadSize = Session->MaxReadSize;
    LeaveCriticalSection(&Session->Lock);
    SmbcSessionRelease(Session);
    SmbcLog("smbc: CONNECT %S luid %08lX.%08lX -> %08lX\n", Server, Upcall->LogonId.HighPart, Upcall->LogonId.LowPart,
            (ULONG)Status);
    return Status;
}

/* ---- the shares: tree ids on the connection ------------------------------------------------------- */

typedef struct _SMBC_TREE_CB {
    SMBC_CB Core;
    UINT32 TreeId;
    ULONG Capabilities;
    ULONG Flags;
} SMBC_TREE_CB;

static void
SmbcTreeCallback(struct smb2_context *Ctx, int Status, void *CommandData, void *PrivateData)
{
    const struct smb2_tree_connect_reply *Reply = CommandData;
    SMBC_TREE_CB *Cb = PrivateData;

    if (Status == SMBC_STATUS_SUCCESS && Reply != NULL)
    {
        Cb->Capabilities = Reply->capabilities;
        Cb->Flags = Reply->share_flags;
    }
    /* the tree of the reply is the context's current one only here */
    if (Status == SMBC_STATUS_SUCCESS && smb2_get_tree_id_for_pdu(Ctx, NULL, &Cb->TreeId) != 0)
        Status = SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    SmbcConnectionComplete(&Cb->Core, Status);
}

NTSTATUS
SmbcConnectTree(PSMBC_SESSION Session, PCWSTR Share, DWORD TimeoutMs, PUINT32 TreeId)
{
    WCHAR Unc[2 * SMBC_MAX_NAME + 5];
    struct smb2_tree_connect_request Request;
    LONG Generation = Session->Generation;
    SMBC_TREE_CB Cb;
    PSMBC_TREE Trees;
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < Session->TreeCount; Index++)
        if (_wcsicmp(Session->Trees[Index].Share, Share) == 0)
        {
            *TreeId = Session->Trees[Index].TreeId;
            return SMBC_STATUS_SUCCESS;
        }
    _snwprintf(Unc, ARRAYSIZE(Unc) - 1, L"\\\\%s\\%s", Session->Server, Share);
    Unc[ARRAYSIZE(Unc) - 1] = 0;
    RtlZeroMemory(&Request, sizeof(Request));
    Request.path_length = (USHORT)(wcslen(Unc) * sizeof(WCHAR));
    Request.path = (uint16_t *)(void *)Unc;
    RtlZeroMemory(&Cb, sizeof(Cb));
    Status = SmbcConnectionCommand(Session, smb2_cmd_tree_connect_async(Session->Ctx, &Request, SmbcTreeCallback, &Cb),
                                   &Cb.Core, TimeoutMs, FALSE);
    if (Status == SMBC_STATUS_SUCCESS && Session->Generation != Generation)
        Status = SMBC_STATUS_CONNECTION_DISCONNECTED;
    if (Status != SMBC_STATUS_SUCCESS)
    {
        SmbcLog("smbc: TREE_CONNECT %S failed %08lX\n", Unc, (ULONG)Status);
        return Status;
    }
    if (Session->TreeCount == Session->TreeCapacity)
    {
        Trees = realloc(Session->Trees, (Session->TreeCapacity + 8) * sizeof(*Trees));
        if (Trees == NULL)
            return SMBC_STATUS_INSUFFICIENT_RESOURCES;
        Session->Trees = Trees;
        Session->TreeCapacity += 8;
    }
    wcscpy(Session->Trees[Session->TreeCount].Share, Share);
    Session->Trees[Session->TreeCount].Capabilities = Cb.Capabilities;
    Session->Trees[Session->TreeCount].Flags = Cb.Flags;
    Session->Trees[Session->TreeCount].Dfs = (Cb.Capabilities & SMB2_SHARE_CAP_DFS) != 0;
    Session->Trees[Session->TreeCount++].TreeId = Cb.TreeId;
    *TreeId = Cb.TreeId;
    return SMBC_STATUS_SUCCESS;
}

static BOOL
SmbcTreeIsDfs(PSMBC_SESSION Session, UINT32 TreeId)
{
    ULONG Index;

    for (Index = 0; Index < Session->TreeCount; Index++)
        if (Session->Trees[Index].TreeId == TreeId)
            return Session->Trees[Index].Dfs;
    return FALSE;
}

/* "server\share\path", which is how a server with a namespace knows the file */
static PSTR
SmbcDfsName(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path)
{
    WCHAR Head[2 * SMBC_MAX_NAME + 3];
    int Size, Tail = (int)strlen(Path);
    PSTR Name;

    _snwprintf(Head, ARRAYSIZE(Head) - 1, L"%s\\%s", Session->Server, Share);
    Head[ARRAYSIZE(Head) - 1] = 0;
    Size = WideCharToMultiByte(CP_UTF8, 0, Head, (int)wcslen(Head), NULL, 0, NULL, NULL);
    Name = malloc(Size + Tail + 2);
    if (Name == NULL)
        return NULL;
    WideCharToMultiByte(CP_UTF8, 0, Head, (int)wcslen(Head), Name, Size, NULL, NULL);
    if (Tail != 0)
        Name[Size++] = '\\';
    memcpy(Name + Size, Path, Tail + 1);
    return Name;
}

/* the server took the share away: the next open of it connects to it anew */
static VOID
SmbcForgetTree(PSMBC_SESSION Session, UINT32 TreeId)
{
    ULONG Index;

    for (Index = 0; Index < Session->TreeCount; Index++)
        if (Session->Trees[Index].TreeId == TreeId)
        {
            Session->Trees[Index] = Session->Trees[--Session->TreeCount];
            SmbcHeldForget(Session, &TreeId);
            SmbcNamesForget(Session);
            return;
        }
}

#define SMBC_LATE_MS 5000            /* what a command gets when a connect took the time */
#define SMBC_LEARN_MS 5000

/* ---- CREATE ------------------------------------------------------------------ */

/* The create reply's CreateAction (MS-SMB2 2.2.14) carries the NT values: FILE_SUPERSEDED,
 * FILE_OPENED, FILE_CREATED, FILE_OVERWRITTEN; anything else is not a decoded value */
static ULONG
SmbcNtCreateAction(ULONG Action)
{
    switch (Action)
    {
    case FILE_SUPERSEDED:
    case FILE_OPENED:
    case FILE_CREATED:
    case FILE_OVERWRITTEN:
        return Action;
    default:
        return FILE_OPENED;
    }
}

/* the caller holds the session's lock: from here on no other open takes the key of the lease over */
static VOID
SmbcEndingBegin(PSMBC_OPEN Open, PSMBC_ENDING Ending)
{
    assert(Open->Closing || !Open->Listed);
    Ending->Open = Open;
    if (!Open->LeaseAsked)
        return;
    Ending->Next = Open->Session->Endings;
    Open->Session->Endings = Ending;
}

static VOID
SmbcEndingDone(PSMBC_ENDING Ending)
{
    PSMBC_SESSION Session = Ending->Open->Session;
    PSMBC_ENDING *Link;

    for (Link = &Session->Endings; *Link != NULL; Link = &(*Link)->Next)
        if (*Link == Ending)
        {
            *Link = Ending->Next;
            WakeAllConditionVariable(&Session->Restored);
            return;
        }
}

typedef struct _SMBC_CLOSE_CB {
    SMBC_CB Core;                 /* first: the connection completes the block with it */
    PSMBC_ENDING Ending;
} SMBC_CLOSE_CB, *PSMBC_CLOSE_CB;

/* without an answer the server may still have the file */
static void
SmbcCloseAnswered(struct smb2_context *Ctx, int Status, void *CommandData, void *PrivateData)
{
    PSMBC_CLOSE_CB Cb = PrivateData;

    if (Cb->Ending != NULL && Status != (int)SMB2_STATUS_SHUTDOWN)
        SmbcEndingDone(Cb->Ending);
    SmbcConnectionCallback(Ctx, Status, CommandData, &Cb->Core);
}

static NTSTATUS
SmbcCloseLeased(PSMBC_SESSION Session, UINT32 TreeId, const UCHAR *FileId, PSMBC_ENDING Ending, DWORD TimeoutMs)
{
    struct smb2_close_request Request;
    SMBC_CLOSE_CB Cb;
    NTSTATUS Status;

    if (!Session->Connected || smb2_select_tree_id(Session->Ctx, TreeId) != 0)
        return SMBC_STATUS_CONNECTION_DISCONNECTED;
    RtlZeroMemory(&Request, sizeof(Request));
    memcpy(Request.file_id, FileId, sizeof(Request.file_id));
    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.Ending = Ending;
    Status = SmbcConnectionCommand(Session, smb2_cmd_close_async(Session->Ctx, &Request, SmbcCloseAnswered, &Cb),
                                   &Cb.Core, TimeoutMs, FALSE);
    if (Status != SMBC_STATUS_SUCCESS)
        SmbcLog("smbc: CLOSE on %S failed %08lX\n", Session->Server, (ULONG)Status);
    return Status;
}

NTSTATUS
SmbcCloseFile(PSMBC_SESSION Session, UINT32 TreeId, const UCHAR *FileId, DWORD TimeoutMs)
{
    return SmbcCloseLeased(Session, TreeId, FileId, NULL, TimeoutMs);
}

/* A pipe's close is not waited for: a Samba server holds it back while a read of the pipe has no answer, a cancelled one
 * included, and that is no reason to give up a connection that other files use */
static VOID
SmbcClosePipe(PSMBC_SESSION Session, UINT32 TreeId, const UCHAR *FileId)
{
    struct smb2_close_request Request;
    PSMBC_CB Cb;

    if (!Session->Connected || smb2_select_tree_id(Session->Ctx, TreeId) != 0)
        return;
    Cb = calloc(1, sizeof(*Cb));
    if (Cb == NULL)
        return;
    Cb->Owned = TRUE;
    RtlZeroMemory(&Request, sizeof(Request));
    memcpy(Request.file_id, FileId, sizeof(Request.file_id));
    SmbcConnectionLeave(Session, smb2_cmd_close_async(Session->Ctx, &Request, SmbcConnectionCallback, Cb), Cb);
}

/* the caller holds the session's lock, and nothing else closes the open */
static VOID
SmbcCloseOnServer(PSMBC_OPEN Open, PSMBC_ENDING Ending, DWORD TimeoutMs)
{
    assert(Open->Closing);
    if (!Open->Pipe)
    {
        SmbcConnectionAwake(Open->Session, TimeoutMs);
        if (Open->Generation == Open->Session->Generation)
        {
            SmbcLocksReturn(Open);
            SmbcCloseLeased(Open->Session, Open->TreeId, Open->FileId, Ending, TimeoutMs);
        }
        if (Open->Durable && Open->Generation != Open->Session->Generation)
            SmbcLostAdd(Open, TimeoutMs);
    }
    else if (Open->Path[0] != 0)
        SmbcClosePipe(Open->Session, Open->TreeId, Open->FileId);
}

typedef struct _SMBC_CREATE_CB {
    SMBC_CB Core;
    struct smb2_create_reply Reply;
    SMBC_LEASING Lease;
    BOOL Durable;
    PUCHAR Link;                  /* the reparse data of the link that stopped the open */
    ULONG LinkCapacity, LinkLength;
    NTSTATUS LinkStatus;
} SMBC_CREATE_CB;

static void
SmbcCreateCallback(struct smb2_context *Ctx, int Status, void *CommandData, void *PrivateData)
{
    SMBC_CREATE_CB *Cb = PrivateData;

    UNREFERENCED_PARAMETER(Ctx);
    if (Status == SMBC_STATUS_SUCCESS && CommandData != NULL)
    {
        Cb->Reply = *(const struct smb2_create_reply *)CommandData;
        Cb->Lease.State = SmbcLeaseGranted(&Cb->Reply, Cb->Lease.Key);
        Cb->Durable = (Cb->Lease.State & SMB2_LEASE_HANDLE_CACHING) != 0 && SmbcDurableGranted(&Cb->Reply);
        Cb->Reply.create_context = NULL;
    }
    if (Status == (int)SMBC_STATUS_STOPPED_ON_SYMLINK && CommandData != NULL)
        Cb->LinkStatus = SmbcLinkData(CommandData, Cb->Link, Cb->LinkCapacity, &Cb->LinkLength);
    SmbcConnectionComplete(&Cb->Core, Status);
}

/* a create context starts at a multiple of 8 (MS-SMB2 2.2.13.2) */
#define SMBC_CONTEXT_BYTES(DataLength) (((DataLength) + 24 + 7) & ~7u)

static PUCHAR
SmbcContextPut(PUCHAR Place, const char *Tag, const void *Data, ULONG DataLength, PULONG *Last)
{
    struct { ULONG Next; USHORT Name, NameLength, Reserved, Data; ULONG DataLength; UCHAR Tag[8]; } Context =
        { SMBC_CONTEXT_BYTES(DataLength), 16, 4, 0, 24, DataLength, "" };

    C_ASSERT(sizeof(Context) == 24);
    memcpy(Context.Tag, Tag, 4);
    memcpy(Place, &Context, sizeof(Context));
    memcpy(Place + sizeof(Context), Data, DataLength);
    *Last = (PULONG)Place;
    return Place + SMBC_CONTEXT_BYTES(DataLength);
}

/* what a CREATE says besides its fields */
typedef struct _SMBC_CREATE_MORE {
    const void *Security;         /* the descriptor of a new file (MS-SMB2 2.2.13.2.2) */
    ULONG SecurityLength;
    const ULONGLONG *Snapshot;    /* the time of a previous version (2.2.13.2.7) */
    BOOL Lease;                   /* the file's key, for its data and its handle (2.2.13.2.8) */
    BOOL Dfs;
    const UCHAR *CreateGuid;      /* the server is to keep the file when the connection is lost (2.2.13.2.3, 2.2.13.2.11) */
    const UCHAR *Claimed;         /* ... and has kept this one (2.2.13.2.4, 2.2.13.2.12) */
} SMBC_CREATE_MORE;

/* SMB 2.1 knows the kept file by its id, SMB 3 also by the name the client gave the open */
static PUCHAR
SmbcDurablePut(PUCHAR Place, const SMBC_CREATE_MORE *More, BOOL Second, PULONG *Last)
{
    struct { ULONG Timeout, Flags; UCHAR Reserved[8], Guid[16]; } Asked = { 0 };
    struct { UCHAR FileId[16], Guid[16]; ULONG Flags; } Claimed = { { 0 } };

    C_ASSERT(sizeof(Asked) == 32 && sizeof(Claimed) == 36);
    memcpy(Asked.Guid, More->CreateGuid, sizeof(Asked.Guid));
    memcpy(Claimed.Guid, More->CreateGuid, sizeof(Claimed.Guid));
    if (More->Claimed == NULL)
        return Second ? SmbcContextPut(Place, "DH2Q", &Asked, sizeof(Asked), Last) :
                        SmbcContextPut(Place, "DHnQ", Claimed.FileId, sizeof(Claimed.FileId), Last);
    /* the half of the id that outlives the connection */
    memcpy(Claimed.FileId, More->Claimed, 8);
    return Second ? SmbcContextPut(Place, "DH2C", &Claimed, sizeof(Claimed), Last) :
                    SmbcContextPut(Place, "DHnC", Claimed.FileId, sizeof(Claimed.FileId), Last);
}

static NTSTATUS
SmbcAskCreate(PSMBC_SESSION Session, struct smb2_create_request *Request, const SMBC_CREATE_MORE *More,
              SMBC_CREATE_CB *Cb, DWORD TimeoutMs)
{
    struct { UCHAR Key[16]; ULONG State, Flags, Duration[2]; } Wanted = { { 0 } };
    PUCHAR Contexts, End;
    PULONG Last = NULL;
    PSMBC_LEASING *Link;
    struct smb2_pdu *Pdu;
    NTSTATUS Status;

    C_ASSERT(sizeof(Wanted) == 32);
    RtlZeroMemory(&Cb->Core, sizeof(Cb->Core));
    Cb->Lease.State = SMB2_LEASE_NONE;
    Cb->Durable = FALSE;
    End = Contexts = calloc(1, SMBC_CONTEXT_BYTES(More->SecurityLength) + SMBC_CONTEXT_BYTES(sizeof(*More->Snapshot)) +
                               SMBC_CONTEXT_BYTES(36) + SMBC_CONTEXT_BYTES(sizeof(Wanted)));
    if (Contexts == NULL)
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    if (More->SecurityLength != 0)
        End = SmbcContextPut(End, "SecD", More->Security, More->SecurityLength, &Last);
    if (More->Snapshot != NULL)
        End = SmbcContextPut(End, "TWrp", More->Snapshot, sizeof(*More->Snapshot), &Last);
    if (More->CreateGuid != NULL)
        End = SmbcDurablePut(End, More, smb2_get_dialect(Session->Ctx) >= SMB2_VERSION_0300, &Last);
    memcpy(Wanted.Key, Cb->Lease.Key, sizeof(Wanted.Key));
    Wanted.State = SMB2_LEASE_READ_CACHING | SMB2_LEASE_HANDLE_CACHING | SMB2_LEASE_WRITE_CACHING;
    if (More->Lease)
        End = SmbcContextPut(End, "RqLs", &Wanted, sizeof(Wanted), &Last);
    if (Last != NULL)
        *Last = 0;
    Request->create_context_length = (uint32_t)(End - Contexts);
    Request->create_context = Last != NULL ? Contexts : NULL;
    Request->requested_oplock_level = More->Lease ? SMB2_OPLOCK_LEVEL_LEASE : SMB2_OPLOCK_LEVEL_NONE;
    Pdu = smb2_cmd_create_async(Session->Ctx, Request, SmbcCreateCallback, Cb);
    if (More->Dfs && Pdu != NULL)
        smb2_pdu_set_dfs(Pdu);
    free(Contexts);
    Request->create_context = NULL;
    Request->create_context_length = 0;
    Cb->Lease.Asked = More->Lease;
    /* the server may take the lease back before this thread sees that there is one */
    Cb->Lease.Next = Session->Leasings;
    Session->Leasings = &Cb->Lease;
    Status = SmbcConnectionCommand(Session, Pdu, &Cb->Core, TimeoutMs, TRUE);
    for (Link = &Session->Leasings; *Link != &Cb->Lease; Link = &(*Link)->Next)
        assert(*Link != NULL);
    *Link = Cb->Lease.Next;
    if (Cb->Lease.State == SMB2_LEASE_NONE)
        Cb->Durable = FALSE;
    return Status;
}

static VOID
SmbcCreateFields(struct smb2_create_request *Request, const SMB2_CREATE_PARAMS *Params, PCSTR Name)
{
    RtlZeroMemory(Request, sizeof(*Request));
    Request->impersonation_level = Params->ImpersonationLevel;
    Request->desired_access = Params->DesiredAccess | FILE_READ_ATTRIBUTES;
    Request->file_attributes = Params->FileAttributes;
    Request->share_access = Params->ShareAccess;
    Request->create_disposition = Params->CreateDisposition;
    Request->create_options = Params->CreateOptions;
    Request->name = Name;
}

static VOID
SmbcCreateFacts(PSMB2_CREATE_RESULT Result, const struct smb2_create_reply *Reply)
{
    Result->FileAttributes = Reply->file_attributes;
    Result->CreationTime.QuadPart = (LONGLONG)Reply->creation_time;
    Result->LastAccessTime.QuadPart = (LONGLONG)Reply->last_access_time;
    Result->LastWriteTime.QuadPart = (LONGLONG)Reply->last_write_time;
    Result->ChangeTime.QuadPart = (LONGLONG)Reply->change_time;
    Result->AllocationSize.QuadPart = (LONGLONG)Reply->allocation_size;
    Result->EndOfFile.QuadPart = (LONGLONG)Reply->end_of_file;
    memcpy(Result->FileId, Reply->file_id, sizeof(Result->FileId));
}

/* The file that the server kept when the connection was lost. *Refused: the server does not have it any more. The claim
 * names no disposition that would change a file on a server that takes it for a new open. */
NTSTATUS
SmbcClaimFile(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path, const SMB2_CREATE_PARAMS *Params, const SMBC_CLAIM *Claim,
              DWORD TimeoutMs, PSMB2_CREATE_RESULT Facts, PUINT32 TreeId, PULONG LeaseState, PBOOL Refused)
{
    LONG Generation = Session->Generation;
    struct smb2_create_request Request;
    SMBC_CREATE_MORE More = { 0 };
    PSTR DfsName = NULL;
    SMBC_CREATE_CB Cb;
    NTSTATUS Status;

    *Refused = FALSE;
    Status = SmbcConnectTree(Session, Share, TimeoutMs, TreeId);
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    if (smb2_select_tree_id(Session->Ctx, *TreeId) != 0)
        return SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    if (SmbcTreeIsDfs(Session, *TreeId) && (DfsName = SmbcDfsName(Session, Share, Path)) == NULL)
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    SmbcCreateFields(&Request, Params, DfsName != NULL ? DfsName : Path);
    Request.create_disposition = FILE_OPEN;
    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.LinkStatus = SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    memcpy(Cb.Lease.Key, Claim->LeaseKey, sizeof(Cb.Lease.Key));
    Cb.Lease.Share = Share;
    Cb.Lease.Path = Path;
    More.Lease = TRUE;
    More.Dfs = DfsName != NULL;
    More.CreateGuid = Claim->CreateGuid;
    More.Claimed = Claim->FileId;
    Status = SmbcAskCreate(Session, &Request, &More, &Cb, TimeoutMs);
    free(DfsName);
    if (Session->Generation != Generation)
        return SMBC_STATUS_CONNECTION_DISCONNECTED;
    if (Status == (NTSTATUS)SMBC_STATUS_NETWORK_NAME_DELETED)
        SmbcForgetTree(Session, *TreeId);
    if (Status != SMBC_STATUS_SUCCESS)
    {
        *Refused = Status != (NTSTATUS)SMBC_STATUS_IO_TIMEOUT && Status != (NTSTATUS)SMBC_STATUS_NETWORK_NAME_DELETED &&
                   Status != (NTSTATUS)SMBC_STATUS_INSUFFICIENT_RESOURCES;
        return Status;
    }
    SmbcCreateFacts(Facts, &Cb.Reply);
    *LeaseState = Cb.Lease.State;
    return Status;
}

/* an open of the engine that needed no question */
static NTSTATUS
SmbcReopenHeld(PSMBC_SESSION Session, const SMB2_CREATE_PARAMS *Params, PSMBC_HELD Held, PCWSTR Share, PCSTR Path,
               DWORD TimeoutMs, PSMB2_CREATE_RESULT Result)
{
    PSMBC_OPEN Open;

    *Result = Held->Create;
    Result->CreateAction = FILE_OPENED;
    Open = SmbcOpenInsert(Session, Held->FileId, Held->TreeId, Result, FALSE, Path, Share, (WCHAR)Params->Drive);
    if (Open == NULL)
    {
        SmbcDataDrop(&Held->Data);
        SmbcCloseFile(Session, Held->TreeId, Held->FileId, TimeoutMs);
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    }
    /* the server knows the handle by the rights it was opened with */
    Open->Params = Held->Params;
    Open->CreatedAt = Held->CreatedAt;
    memcpy(Open->LeaseKey, Held->LeaseKey, sizeof(Open->LeaseKey));
    Open->LeaseAsked = TRUE;
    memcpy(Open->CreateGuid, Held->CreateGuid, sizeof(Open->CreateGuid));
    Open->Durable = Held->Durable;
    Open->Leased = Open->ReadCaching = TRUE;
    Open->Alone = Held->Alone && !SmbcOpensOthers(Open);
    Open->Data = Held->Data != NULL || SmbcOpensMayChange(Session, Share, Path) ? Held->Data :
                 SmbcHeldData(Session, Open->LeaseKey);
    Open->Direct = (Params->CreateOptions & FILE_NO_INTERMEDIATE_BUFFERING) != 0;
    Result->Handle = Open->Id;
    SmbcOpenRelease(Open);
    return SMBC_STATUS_SUCCESS;
}

/* a pipe has no lease and no name that is worth keeping; the empty name is the place to wait for a pipe of the server */
static NTSTATUS
SmbcCreatePipe(PSMBC_SESSION Session, const SMB2_CREATE_PARAMS *Params, PCWSTR Share, PCSTR Path, UINT32 TreeId,
               DWORD TimeoutMs, PSMB2_CREATE_RESULT Result)
{
    LONG Generation = Session->Generation;
    struct smb2_create_request Request;
    SMBC_CREATE_MORE More = { 0 };
    SMBC_CREATE_CB Cb;
    PSMBC_OPEN Open;
    NTSTATUS Status;

    RtlZeroMemory(&Cb, sizeof(Cb));
    memset(Cb.Reply.file_id, 0xFF, sizeof(Cb.Reply.file_id));
    Cb.Reply.file_attributes = FILE_ATTRIBUTE_NORMAL;
    if (Path[0] != 0)
    {
        if (smb2_select_tree_id(Session->Ctx, TreeId) != 0)
            return SMBC_STATUS_INVALID_NETWORK_RESPONSE;
        SmbcCreateFields(&Request, Params, Path);
        Cb.LinkStatus = SMBC_STATUS_INVALID_NETWORK_RESPONSE;
        Status = SmbcAskCreate(Session, &Request, &More, &Cb, TimeoutMs);
        if (Status == SMBC_STATUS_NETWORK_NAME_DELETED && Session->Generation == Generation)
            SmbcForgetTree(Session, TreeId);
        if (Status == SMBC_STATUS_SUCCESS && Session->Generation != Generation)
            Status = SMBC_STATUS_CONNECTION_DISCONNECTED;
        if (Status != SMBC_STATUS_SUCCESS)
            return Status;
    }
    Result->Session = Session->Id;
    Result->CreateAction = FILE_OPENED;
    Result->FileAttributes = Cb.Reply.file_attributes;
    memcpy(Result->FileId, Cb.Reply.file_id, sizeof(Result->FileId));
    Open = SmbcOpenInsert(Session, Cb.Reply.file_id, TreeId, Result, FALSE, Path, Share, 0);
    if (Open == NULL)
    {
        if (Path[0] != 0)
            SmbcCloseFile(Session, TreeId, Cb.Reply.file_id, TimeoutMs);
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    }
    Open->Params = *Params;
    Open->Pipe = TRUE;
    Result->Handle = Open->Id;
    SmbcOpenRelease(Open);
    return SMBC_STATUS_SUCCESS;
}

/* the caller holds Session->Lock */
static NTSTATUS
SmbcCreateFile(PSMB2_UPCALL_HEADER Upcall, const SMB2_CREATE_PARAMS *Params, PSMBC_SESSION Session, PCWSTR Share,
               PCSTR Path, PSMB2_CREATE_RESULT Result, PUCHAR Link, ULONG LinkCapacity, PULONG LinkLength)
{
    DWORD TimeoutMs = SmbcCommandBudget(Upcall);
    struct smb2_create_request Request;
    LONG Generation;
    SMBC_CREATE_CB Cb;
    SMBC_HELD Held;
    PSMBC_OPEN Open;
    UINT32 TreeId;
    PSTR DfsName = NULL, Plain;
    SMBC_CREATE_MORE More = { 0 };
    ULONGLONG Moment, Until;
    NTSTATUS Status;
    GUID CreateGuid;
    BOOL Shared;

    SmbcLostYield(Session, Share, Path, TimeoutMs);
    if (!Session->Connected)
        return SMBC_STATUS_CONNECTION_DISCONNECTED;
    Status = SmbcConnectTree(Session, Share, TimeoutMs, &TreeId);
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    if (_wcsicmp(Share, L"IPC$") == 0)
        return SmbcCreatePipe(Session, Params, Share, Path, TreeId, TimeoutMs, Result);
    if (Path[0] != 0 && Params->Drive == 0)
        SmbcShareUse(Session, Share);
    Generation = Session->Generation;
    RtlZeroMemory(&Cb, sizeof(Cb));
    Until = GetTickCount64() + TimeoutMs;
    for (;;)
    {
        Status = SmbcLocksYield(Session, Share, Path, TimeoutMs);
        if (Status == SMBC_STATUS_SUCCESS && Session->Generation != Generation)
            Status = SMBC_STATUS_CONNECTION_DISCONNECTED;
        if (Status != SMBC_STATUS_SUCCESS)
            return Status;
        if (SmbcNamesMissing(Session, Share, Path, Params->CreateDisposition))
            return SMBC_STATUS_OBJECT_NAME_NOT_FOUND;
        if (SmbcHeldTake(Session, Share, Path, Params, &Held))
            return SmbcReopenHeld(Session, Params, &Held, Share, Path, TimeoutMs, Result);
        SmbcHeldYield(Session, Share, Path, Params);
        Shared = SmbcLeaseKey(Session, Share, Path, Cb.Lease.Key);
        if (!SmbcHeldInTheWay(Session, Share, Path, Params) &&
            (Shared || !SmbcLeaseWanted(Session, Params, Path) || !SmbcLeaseEnds(Session, Share, Path)))
            break;
        if (!SmbcHeldWait(Session, Until))
            return SMBC_STATUS_IO_TIMEOUT;
    }
    if (!Shared)
        SmbcLeaseNew(Session, Share, Path, Cb.Lease.Key);
    Cb.Lease.Share = Share;
    Cb.Lease.Path = Path;
    if (smb2_select_tree_id(Session->Ctx, TreeId) != 0)
        return SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    /* here the path keeps the moment, which tells the versions of a file from each other */
    if (!SmbcSnapshotSplit(Path, &Plain, &Moment))
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    More.Snapshot = Plain != NULL ? &Moment : NULL;
    SmbcCreateFields(&Request, Params, Plain != NULL ? Plain : Path);
    if (SmbcTreeIsDfs(Session, TreeId))
    {
        Request.name = DfsName = SmbcDfsName(Session, Share, Request.name);
        if (DfsName == NULL)
        {
            free(Plain);
            return SMBC_STATUS_INSUFFICIENT_RESOURCES;
        }
    }
    Cb.Link = Link;
    Cb.LinkCapacity = LinkCapacity;
    Cb.LinkStatus = SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    More.Security = (const UCHAR *)Upcall + Upcall->Data.Offset;
    More.SecurityLength = Upcall->Data.Length;
    More.Dfs = DfsName != NULL;
    More.Lease = SmbcLeaseWanted(Session, Params, Path);
    RtlZeroMemory(&CreateGuid, sizeof(CreateGuid));
    if (More.Lease && More.Snapshot == NULL && UuidCreate(&CreateGuid) >= 0)
        More.CreateGuid = (const UCHAR *)&CreateGuid;
    Status = SmbcAskCreate(Session, &Request, &More, &Cb, TimeoutMs);
    /* a file that was renamed while it is open still has the key of its old name (MS-SMB2 3.3.5.9.8) */
    if (Status == SMBC_STATUS_INVALID_PARAMETER && More.Lease && Session->Generation == Generation &&
        smb2_select_tree_id(Session->Ctx, TreeId) == 0)
    {
        More.Lease = FALSE;
        More.CreateGuid = NULL;
        Status = SmbcAskCreate(Session, &Request, &More, &Cb, TimeoutMs);
    }
    free(DfsName);
    free(Plain);
    if (Status == SMBC_STATUS_NETWORK_NAME_DELETED && Session->Generation == Generation)
        SmbcForgetTree(Session, TreeId);
    if (Status == SMBC_STATUS_SUCCESS && Session->Generation != Generation)
        Status = SMBC_STATUS_CONNECTION_DISCONNECTED;
    if (Status == SMBC_STATUS_OBJECT_NAME_NOT_FOUND && Session->Generation == Generation && More.Snapshot == NULL)
        SmbcNamesLearn(Session, TreeId, Share, Path, min(TimeoutMs, SMBC_LEARN_MS));
    if (Status == SMBC_STATUS_SUCCESS ? Cb.Reply.create_action != FILE_OPENED :
        Params->CreateDisposition != FILE_OPEN && Params->CreateDisposition != FILE_OVERWRITE)
        SmbcNamesForget(Session);
    if (Status == (NTSTATUS)SMBC_STATUS_STOPPED_ON_SYMLINK)
    {
        *LinkLength = Cb.LinkLength;
        return Cb.LinkStatus;
    }
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;

    Result->Session = Session->Id;
    Result->CreateAction = SmbcNtCreateAction(Cb.Reply.create_action);
    SmbcCreateFacts(Result, &Cb.Reply);
    Result->IsDirectory = (Cb.Reply.file_attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
                          (Params->CreateOptions & FILE_DIRECTORY_FILE) != 0;
    Open = SmbcOpenInsert(Session, Cb.Reply.file_id, TreeId, Result, Result->IsDirectory, Path, Share,
                          (WCHAR)Params->Drive);
    if (Open == NULL)
    {
        SmbcCloseFile(Session, TreeId, Cb.Reply.file_id, TimeoutMs);
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    }
    Open->Params = *Params;
    memcpy(Open->LeaseKey, Cb.Lease.Key, sizeof(Open->LeaseKey));
    Open->LeaseAsked = More.Lease;
    Open->ReadCaching = (Cb.Lease.State & SMB2_LEASE_READ_CACHING) != 0;
    Open->Leased = (Cb.Lease.State & (SMB2_LEASE_READ_CACHING | SMB2_LEASE_HANDLE_CACHING)) ==
                   (SMB2_LEASE_READ_CACHING | SMB2_LEASE_HANDLE_CACHING) &&
                   SmbcOnlyReads(Params) && !SmbcOpensMayChange(Session, Share, Path);
    Open->Durable = Cb.Durable && !Open->IsDirectory;
    Open->Alone = (Cb.Lease.State & SMB2_LEASE_WRITE_CACHING) && !Open->IsDirectory && !SmbcOpensOthers(Open);
    memcpy(Open->CreateGuid, &CreateGuid, sizeof(Open->CreateGuid));
    Open->Direct = (Params->CreateOptions & FILE_NO_INTERMEDIATE_BUFFERING) != 0;
    /* the file may have been opened by others here while the server made up its mind */
    if (SmbcMayChange(Params))
        SmbcHeldYield(Session, Share, Path, Params);
    else if (Open->Leased && !Open->IsDirectory)
        Open->Data = SmbcHeldData(Session, Open->LeaseKey);
    Result->Handle = Open->Id;
    SmbcOpenRelease(Open);
    return SMBC_STATUS_SUCCESS;
}

/* the name of a file in a referral request: "\server\share\path" */
static PWSTR
SmbcDfsPath(PCWSTR Server, PCWSTR Share, const WCHAR *Path, ULONG Chars)
{
    SIZE_T Head = wcslen(Server) + wcslen(Share) + 2;
    PWSTR Full = calloc(Head + Chars + 2, sizeof(WCHAR));

    if (Full == NULL)
        return NULL;
    _snwprintf(Full, Head + 1, L"\\%s\\%s", Server, Share);
    if (Chars != 0)
    {
        if (Path[0] != '\\')
            Full[Head++] = '\\';
        memcpy(Full + Head, Path, Chars * sizeof(WCHAR));
    }
    return Full;
}

NTSTATUS
SmbcEngineCreate(PSMB2_UPCALL_HEADER Upcall, const SMB2_CREATE_PARAMS *Params, PUCHAR Buffer, ULONG Capacity,
                 PULONG Length)
{
    PSMB2_CREATE_RESULT Result = (PSMB2_CREATE_RESULT)Buffer;
    WCHAR Server[SMBC_MAX_NAME + 1], Share[SMBC_MAX_NAME + 1];
    PWSTR DfsPath = NULL;
    PUCHAR Referral = NULL;
    ULONG ReferralLength;
    SMBC_CRED_RECORD Account;
    BOOL HaveAccount = FALSE;
    PSMBC_SESSION Session;
    NTSTATUS Status;
    PSTR Path;

    *Length = 0;
    if (Capacity < sizeof(SMB2_CREATE_RESULT))
        return SMBC_STATUS_INVALID_PARAMETER;
    RtlZeroMemory(Result, sizeof(SMB2_CREATE_RESULT));
    if (!SmbcRecordString(Upcall, &Upcall->Server, Server, ARRAYSIZE(Server)) || Server[0] == 0 ||
        !SmbcRecordString(Upcall, &Upcall->Share, Share, ARRAYSIZE(Share)))
        return SMBC_STATUS_INVALID_PARAMETER;
    if (Params->EaLength != 0)
        return SMBC_STATUS_NOT_SUPPORTED;
    Status = SmbcRecordUtf8(Upcall, &Upcall->Path, &Path);
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    Session = SmbcSessionAcquire(Server, &Upcall->LogonId);
    if (Session == NULL)
    {
        free(Path);
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    }
    DfsPath = SmbcDfsPath(Server, Share, (const WCHAR *)((PUCHAR)Upcall + Upcall->Path.Offset),
                          Upcall->Path.Length / sizeof(WCHAR));
    EnterCriticalSection(&Session->Lock);
    Status = SmbcLinkConnect(Session, NULL, SmbcCommandBudget(Upcall));
    SmbcLogonArrived(Session);
    if (Status == SMBC_STATUS_SUCCESS && DfsPath != NULL && SmbcReferralFind(Session, DfsPath, &Referral, &ReferralLength))
        Status = SMBC_STATUS_PATH_NOT_COVERED;
    if (Status == SMBC_STATUS_SUCCESS)
        Status = SmbcCreateFile(Upcall, Params, Session, Share, Path, Result, Buffer, Capacity, Length);
    /* the share came back under a new tree id: the refused create did nothing */
    if (Status == SMBC_STATUS_NETWORK_NAME_DELETED && Session->Connected)
        Status = SmbcCreateFile(Upcall, Params, Session, Share, Path, Result, Buffer, Capacity, Length);
    if (Status == SMBC_STATUS_SUCCESS)
        *Length = sizeof(SMB2_CREATE_RESULT);
    /* a share that this server does not have may be the name of a namespace, of which it knows where it is */
    if ((Status == (NTSTATUS)SMBC_STATUS_PATH_NOT_COVERED || Status == (NTSTATUS)SMBC_STATUS_BAD_NETWORK_NAME) &&
        Referral == NULL && DfsPath != NULL && Session->Connected)
    {
        NTSTATUS Asked = SmbcReferralAsk(Session, DfsPath, SmbcCommandBudget(Upcall), &Referral, &ReferralLength);

        if (Status == (NTSTATUS)SMBC_STATUS_PATH_NOT_COVERED && Asked != SMBC_STATUS_SUCCESS)
            Status = Asked;
    }
    if (Referral != NULL && Session->HaveCred)
    {
        Account = Session->Cred;
        HaveAccount = TRUE;
    }
    LeaveCriticalSection(&Session->Lock);
    SmbcSessionRelease(Session);
    if (Referral != NULL)
        Status = SmbcReferralLink(Referral, ReferralLength, DfsPath, &Upcall->LogonId, HaveAccount ? &Account : NULL,
                                  SmbcCommandBudget(Upcall), Buffer, Capacity, Length);
    if (HaveAccount)
        SecureZeroMemory(&Account, sizeof(Account));
    free(Referral);
    free(DfsPath);
    free(Path);
    return Status;
}

/* ---- CLOSE ------------------------------------------------------------------- */

/* The chain of a directory buffer (MS-FSCC 2.4): each entry begins where the previous entry's
 * NextEntryOffset says, on an 8-byte boundary, and the last entry's offset is 0. Returns the
 * size of the first entry (its NextEntryOffset, or the rest of the buffer when it is 0) and the
 * number of entries; FALSE when the chain does not end inside the buffer. */
static BOOL
SmbcDirChain(const UCHAR *Buffer, ULONG Length, PULONG FirstSize, PULONG Entries)
{
    ULONG Offset = 0, Next;

    *FirstSize = 0;
    *Entries = 0;
    while (Length - Offset >= 2 * sizeof(ULONG))
    {
        Next = *(const ULONG *)(Buffer + Offset);
        (*Entries)++;
        if (*Entries == 1)
            *FirstSize = Next != 0 ? Next : Length;
        if (Next == 0)
            return TRUE;
        if (Next < 2 * sizeof(ULONG) || (Next & 7) != 0 || Next > Length - Offset)
            return FALSE;
        Offset += Next;
    }
    return FALSE;
}

#define SMBC_FILE_ID_EXTD_DIRECTORY_INFORMATION 60
#define SMBC_FILE_ID_EXTD_BOTH_DIRECTORY_INFORMATION 63

/* a separator in a name stands as Windows writes the characters that no name may have, in the private use area */
static VOID
SmbcDirNameMend(PUCHAR Name, ULONG Length)
{
    ULONG i;

    for (i = 0; i < Length; i += sizeof(WCHAR))
        if (Name[i + 1] == 0 && (Name[i] == '\\' || Name[i] == '/'))
            Name[i + 1] = 0xF0;
}

/* The names of a checked chain. Programs put them behind the name of a folder of their own, so none may lead out of it. */
static BOOL
SmbcDirNames(PUCHAR Buffer, ULONG Length, ULONG Class)
{
    static const struct { UCHAR Class, NameLength, Name, ShortName; } Lists[] =
    {
        { SMB2_FILE_DIRECTORY_INFORMATION, 60, 64, 0 }, { SMB2_FILE_FULL_DIRECTORY_INFORMATION, 60, 68, 0 },
        { SMB2_FILE_BOTH_DIRECTORY_INFORMATION, 60, 94, 70 }, { SMB2_FILE_NAMES_INFORMATION, 8, 12, 0 },
        { SMB2_FILE_ID_BOTH_DIRECTORY_INFORMATION, 60, 104, 70 }, { SMB2_FILE_ID_FULL_DIRECTORY_INFORMATION, 60, 80, 0 },
        { SMBC_FILE_ID_EXTD_DIRECTORY_INFORMATION, 60, 88, 0 }, { SMBC_FILE_ID_EXTD_BOTH_DIRECTORY_INFORMATION, 60, 114, 90 },
    };
    ULONG Offset = 0, Next, Size, NameLength, i;

    for (i = 0; i < ARRAYSIZE(Lists) && Lists[i].Class != Class; i++)
        ;
    if (i == ARRAYSIZE(Lists))
        return TRUE;
    do
    {
        Next = *(const ULONG *)(Buffer + Offset);
        Size = Next != 0 ? Next : Length - Offset;
        if (Size < Lists[i].Name)
            return FALSE;
        NameLength = *(const ULONG *)(Buffer + Offset + Lists[i].NameLength);
        if (NameLength > Size - Lists[i].Name || NameLength % sizeof(WCHAR) != 0)
            return FALSE;
        SmbcDirNameMend(Buffer + Offset + Lists[i].Name, NameLength);
        if (Lists[i].ShortName != 0)
            SmbcDirNameMend(Buffer + Offset + Lists[i].ShortName, 12 * sizeof(WCHAR));
        Offset += Next;
    } while (Next != 0);
    return TRUE;
}

static VOID
SmbcDirQueueFree(PSMBC_OPEN Open)
{
    if (Open->DirQueue != NULL)
    {
        free(Open->DirQueue);
        Open->DirQueue = NULL;
    }
    Open->DirQueueLength = 0;
}

static NTSTATUS
SmbcCloseOpen(ULONGLONG Handle, DWORD TimeoutMs)
{
    PSMBC_OPEN Open = SmbcOpenAcquire(Handle);
    PSMBC_SESSION Session;
    SMBC_ENDING Ending;

    if (Open == NULL)
        return SMBC_STATUS_SUCCESS;
    Session = Open->Session;
    if (!Open->Durable && Open->Generation != Session->Generation)
    {
        SmbcOpenRemove(Open);
        SmbcOpenRelease(Open);
        return SMBC_STATUS_SUCCESS;
    }
    EnterCriticalSection(&Session->Lock);
    if (SmbcOpenRemove(Open) && !Open->Closing)
    {
        SmbcEndingBegin(Open, &Ending);
        SmbcOpenSettle(Open);
        if (!Open->Closing)
        {
            SmbcReadAheadStop(Open);
            Open->Closing = TRUE;
            if (Open->Durable && Open->Generation != Session->Generation)
                SmbcLostAdd(Open, TimeoutMs);
            else if (Open->Generation == Session->Generation && (Open->Pipe || !SmbcHeldKeep(Open)))
                SmbcCloseOnServer(Open, &Ending, TimeoutMs);
            SmbcDataDrop(&Open->Data);
        }
        SmbcEndingDone(&Ending);
    }
    LeaveCriticalSection(&Session->Lock);
    SmbcOpenRelease(Open);
    return SMBC_STATUS_SUCCESS;
}

NTSTATUS
SmbcEngineClose(PSMB2_UPCALL_HEADER Upcall)
{
    return SmbcCloseOpen(Upcall->Handle, SmbcCommandBudget(Upcall));
}

NTSTATUS
SmbcEngineCloseHandle(ULONGLONG Handle)
{
    return SmbcCloseOpen(Handle, SMB2_RDR_COMMAND_BUDGET_MS);
}

ULONG
SmbcOpensCount(const LUID *LogonId, WCHAR Drive)
{
    return SmbcOpensSnapshot(LogonId, Drive, NULL, 0);
}

/* the files a forced disconnect of a drive leaves behind: closed on the server, dead for their owners */
VOID
SmbcOpensRevoke(const LUID *LogonId, WCHAR Drive)
{
    PSMBC_OPEN Opens[32];
    SMBC_ENDING Ending;
    ULONG Count, i;

    do
    {
        Count = SmbcOpensSnapshot(LogonId, Drive, Opens, ARRAYSIZE(Opens));
        for (i = 0; i < Count && i < ARRAYSIZE(Opens); i++)
        {
            PSMBC_SESSION Session = Opens[i]->Session;

            EnterCriticalSection(&Session->Lock);
            SmbcOpenSettle(Opens[i]);
            if (InterlockedExchange(&Opens[i]->Revoked, TRUE) == FALSE && !Opens[i]->Closing &&
                (Opens[i]->Durable || Opens[i]->Generation == Session->Generation))
            {
                SmbcReadAheadStop(Opens[i]);
                SmbcDataDrop(&Opens[i]->Data);
                Opens[i]->Closing = TRUE;
                SmbcEndingBegin(Opens[i], &Ending);
                if (Opens[i]->Generation != Session->Generation)
                    SmbcLostAdd(Opens[i], SMB2_RDR_COMMAND_BUDGET_MS);
                else
                    SmbcCloseOnServer(Opens[i], &Ending, SMB2_RDR_COMMAND_BUDGET_MS);
                SmbcEndingDone(&Ending);
            }
            LeaveCriticalSection(&Session->Lock);
            SmbcOpenRelease(Opens[i]);
        }
    } while (Count > ARRAYSIZE(Opens));
}

/* ---- READ -------------------------------------------------------------------- */

/* a message that is longer than the buffer comes with a warning, and with what fits */
static void
SmbcPipeReadCallback(struct smb2_context *Ctx, int Status, void *CommandData, void *PrivateData)
{
    PSMBC_CB Cb = PrivateData;

    UNREFERENCED_PARAMETER(Ctx);
    if ((Status == SMBC_STATUS_SUCCESS || Status == (int)SMBC_STATUS_BUFFER_OVERFLOW) && CommandData != NULL)
        memcpy(Cb->Copy, CommandData, Cb->CopySize);
    SmbcConnectionComplete(Cb, Status);
}

typedef struct _SMBC_PIPE_READ {
    SMBC_CB Core;                 /* first: the connection frees the block with it */
    struct smb2_read_reply Reply;
    UCHAR Data[ANYSIZE_ARRAY];
} SMBC_PIPE_READ, *PSMBC_PIPE_READ;

/* entered with the lock of the session, which is free while the pipe has nothing to read */
static NTSTATUS
SmbcPipeRead(PSMBC_OPEN Open, ULONG Length, PUCHAR Buffer, PULONG Returned)
{
    struct smb2_read_request Request;
    PSMBC_PIPE_READ Read;
    NTSTATUS Status;

    Read = calloc(1, FIELD_OFFSET(SMBC_PIPE_READ, Data) + (SIZE_T)Length);
    if (Read == NULL)
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(&Request, sizeof(Request));
    Request.length = Length;
    Request.buf = Read->Data;
    memcpy(Request.file_id, Open->FileId, sizeof(Request.file_id));
    Read->Core.Owned = TRUE;
    Read->Core.Copy = &Read->Reply;
    Read->Core.CopySize = sizeof(Read->Reply);
    Status = SmbcConnectionCommand(Open->Session,
                                   smb2_cmd_read_async(Open->Session->Ctx, &Request, SmbcPipeReadCallback, &Read->Core),
                                   &Read->Core, INFINITE, TRUE);
    if (Read->Core.Left)
        return Status;
    if (Status == SMBC_STATUS_SUCCESS || Status == (NTSTATUS)SMBC_STATUS_BUFFER_OVERFLOW)
    {
        *Returned = min(Read->Reply.data_length, Length);
        memcpy(Buffer, Read->Data, *Returned);
    }
    free(Read);
    return Status;
}

/* The caller holds the open and has selected it. An answer that is too short is not yet the end of the file
 * (MS-SMB2 3.3.5.12): the rest is asked for. */
static NTSTATUS
SmbcAskRead(PSMBC_OPEN Open, ULONGLONG Offset, ULONG Length, PUCHAR Buffer, PULONG Returned, DWORD TimeoutMs)
{
    ULONGLONG Until = GetTickCount64() + TimeoutMs, Now;
    struct smb2_read_request Request;
    struct smb2_read_reply Reply;
    ULONG Done = 0, Got;
    NTSTATUS Status;
    SMBC_CB Cb;

    *Returned = 0;
    do
    {
        Now = GetTickCount64();
        if (Done != 0 && Now >= Until)
            return SMBC_STATUS_IO_TIMEOUT;
        if (Done != 0 && (Status = SmbcConnectionSelect(Open)) != SMBC_STATUS_SUCCESS)
            return Status;
        RtlZeroMemory(&Request, sizeof(Request));
        Request.length = Length - Done;
        Request.offset = Offset + Done;
        Request.buf = Buffer + Done;
        memcpy(Request.file_id, Open->FileId, sizeof(Request.file_id));
        RtlZeroMemory(&Cb, sizeof(Cb));
        Cb.Copy = &Reply;
        Cb.CopySize = sizeof(Reply);
        Status = SmbcConnectionCommand(Open->Session,
                                       smb2_cmd_read_async(Open->Session->Ctx, &Request, SmbcConnectionCallback, &Cb),
                                       &Cb, Done == 0 ? TimeoutMs : (DWORD)(Until - Now), TRUE);
        Got = Status == SMBC_STATUS_SUCCESS ? min(Reply.data_length, Length - Done) : 0;
        Done += Got;
    } while (Got != 0 && Done < Length && !SmbcOpenEndsAt(Open, Offset + Done));
    if (Status != SMBC_STATUS_SUCCESS && Status != SMBC_STATUS_END_OF_FILE)
        return Status;
    assert(Done <= Length);
    *Returned = Done;
    SmbcDataKeep(Open, Offset, Buffer, Length, Done);
    return SMBC_STATUS_SUCCESS;
}

/* the whole blocks around a range whose data can be kept; FALSE when the server has not said what is in the range */
static BOOL
SmbcAskBlocks(PSMBC_OPEN Open, ULONGLONG Offset, ULONG Length, PUCHAR Buffer, PULONG Returned, DWORD TimeoutMs,
              PNTSTATUS Status)
{
    ULONG Head = (ULONG)(Offset % SMBC_DATA_BLOCK), Size = (Head + Length + SMBC_DATA_BLOCK - 1) & ~(SMBC_DATA_BLOCK - 1);
    PUCHAR Blocks;
    ULONG Got;

    if (Open->Data == NULL || Open->Direct || Length == 0 || Size == Length || Size > Open->Session->MaxReadSize)
        return FALSE;
    Blocks = malloc(Size);
    if (Blocks == NULL)
        return FALSE;
    *Status = SmbcAskRead(Open, Offset - Head, Size, Blocks, &Got, TimeoutMs);
    if (*Status == SMBC_STATUS_SUCCESS)
    {
        *Returned = Got > Head ? min(Got - Head, Length) : 0;
        memcpy(Buffer, Blocks + Head, *Returned);
    }
    free(Blocks);
    return *Status != (NTSTATUS)SMBC_STATUS_FILE_LOCK_CONFLICT;
}

NTSTATUS
SmbcEngineRead(PSMB2_UPCALL_HEADER Upcall, const SMB2_READ_PARAMS *Params, PUCHAR Buffer, ULONG Capacity,
               PULONG Returned)
{
    DWORD TimeoutMs = SmbcCommandBudget(Upcall);
    ULONGLONG Start = GetTickCount64(), Spent;
    BOOL Retried = FALSE, Again;
    PSMBC_OPEN Open;
    NTSTATUS Status;

    *Returned = 0;
    if (Params->Length > Capacity || Params->ByteOffset.QuadPart < 0)
        return SMBC_STATUS_INVALID_PARAMETER;
    do
    {
        Status = SmbcOpenEnter(Upcall, &Open);
        if (Status != SMBC_STATUS_SUCCESS)
            return Status;
        if (Open->Pipe)
            Status = SmbcPipeRead(Open, Params->Length, Buffer, Returned);
        else if (SmbcOpenRangeLocked(Open, Params->ByteOffset.QuadPart, Params->Length, FALSE))
            Status = SMBC_STATUS_FILE_LOCK_CONFLICT;
        else if (SmbcDataServe(Open, Params->ByteOffset.QuadPart, Params->Length, Buffer, Returned))
            SmbcReadAheadSeen(Open, Params->ByteOffset.QuadPart, Params->Length);
        else if (!Open->IsDirectory && Params->Length != 0 &&
            SmbcReadAheadServe(Open, Params->ByteOffset.QuadPart, Params->Length, Buffer, TimeoutMs))
            *Returned = Params->Length;
        else if ((Status = SmbcConnectionSelect(Open)) == SMBC_STATUS_SUCCESS)
        {
            Spent = GetTickCount64() - Start;
            TimeoutMs = Spent + SMBC_LATE_MS < TimeoutMs ? TimeoutMs - (DWORD)Spent : SMBC_LATE_MS;
            if (!SmbcAskBlocks(Open, Params->ByteOffset.QuadPart, Params->Length, Buffer, Returned, TimeoutMs, &Status) &&
                (Status = SmbcConnectionSelect(Open)) == SMBC_STATUS_SUCCESS)
                Status = SmbcAskRead(Open, Params->ByteOffset.QuadPart, Params->Length, Buffer, Returned, TimeoutMs);
        }
        Again = SmbcOpenAgain(Open, Status, &Retried);
        SmbcOpenLeave(Open);
    } while (Again);
    return Status;
}

/* the caller holds the open: the server's bytes for a class, which are the NT structure */
static NTSTATUS
SmbcOpenQuery(PSMBC_OPEN Open, const SMB2_QUERY_INFO_PARAMS *Params, PUCHAR Buffer, ULONG Capacity, PULONG Returned,
              DWORD TimeoutMs)
{
    PSMBC_SESSION Session = Open->Session;
    struct smb2_query_info_request Query;
    SMBC_CB Cb;
    NTSTATUS Status;

    C_ASSERT(FIELD_OFFSET(struct smb2_query_info_reply, output_buffer_length) ==
             FIELD_OFFSET(struct smb2_query_directory_reply, output_buffer_length));
    C_ASSERT(FIELD_OFFSET(struct smb2_query_info_reply, output_buffer) ==
             FIELD_OFFSET(struct smb2_query_directory_reply, output_buffer));

    if (Params->FileInformationClass > 0xFF)
        return SMBC_STATUS_NOT_SUPPORTED;
    RtlZeroMemory(&Query, sizeof(Query));
    Query.info_type = Params->InfoType == SMB2_INFO_FILE ? SMB2_0_INFO_FILE :
                      Params->InfoType == SMB2_INFO_SECURITY ? SMB2_0_INFO_SECURITY : SMB2_0_INFO_FILESYSTEM;
    Query.file_info_class = (UCHAR)Params->FileInformationClass;
    Query.additional_information = Params->SecurityInformation;
    Query.output_buffer_length = Capacity;
    memcpy(Query.file_id, Open->FileId, sizeof(Query.file_id));
    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.CopyBuffer = Buffer;
    Cb.CopyBufferCapacity = Capacity;
    Status = SmbcConnectionSelect(Open);
    if (Status == SMBC_STATUS_SUCCESS)
        Status = SmbcConnectionCommand(Session,
                                       smb2_cmd_query_info_raw_async(Session->Ctx, &Query, SmbcConnectionCallback, &Cb),
                                       &Cb, TimeoutMs, TRUE);
    if (Status == SMBC_STATUS_SUCCESS)
        *Returned = Cb.CopyBufferLength;
    return Status;
}

/* ---- QUERY_INFO --------------------------------------------------------------------------------------
 * The create reply answers for the times, attributes and sizes while it is young and nothing was changed through
 * the open, as Windows does for FileInfoCacheLifetime; everything else is the server's to say. */
#define SMBC_FILE_INFO_LIFETIME_MS 10000

static ULONG
SmbcOpenKnown(PSMBC_OPEN Open, ULONG Class, PUCHAR Buffer, ULONG Capacity)
{
    const SMB2_CREATE_RESULT *Info = &Open->Create;

    if (Open->Changed || GetTickCount64() - Open->CreatedAt >= SMBC_FILE_INFO_LIFETIME_MS)
        return 0;
    if (Class == SMB2_FILE_BASIC_INFORMATION && Capacity >= sizeof(SMBC_FILE_BASIC_INFORMATION))
    {
        SMBC_FILE_BASIC_INFORMATION Out;

        RtlZeroMemory(&Out, sizeof(Out));
        Out.CreationTime = Info->CreationTime;
        Out.LastAccessTime = Info->LastAccessTime;
        Out.LastWriteTime = Info->LastWriteTime;
        Out.ChangeTime = Info->ChangeTime;
        Out.FileAttributes = Info->FileAttributes;
        memcpy(Buffer, &Out, sizeof(Out));
        return sizeof(Out);
    }
    if (Class == SMB2_FILE_NETWORK_OPEN_INFORMATION && Capacity >= sizeof(SMBC_FILE_NETWORK_OPEN_INFORMATION))
    {
        SMBC_FILE_NETWORK_OPEN_INFORMATION Out;

        RtlZeroMemory(&Out, sizeof(Out));
        Out.CreationTime = Info->CreationTime;
        Out.LastAccessTime = Info->LastAccessTime;
        Out.LastWriteTime = Info->LastWriteTime;
        Out.ChangeTime = Info->ChangeTime;
        Out.AllocationSize = Info->AllocationSize;
        Out.EndOfFile = Info->EndOfFile;
        Out.FileAttributes = Info->FileAttributes;
        memcpy(Buffer, &Out, sizeof(Out));
        return sizeof(Out);
    }
    if (Class == SMB2_FILE_ATTRIBUTE_TAG_INFORMATION && Capacity >= sizeof(SMBC_FILE_ATTRIBUTE_TAG_INFORMATION) &&
        !(Info->FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
    {
        SMBC_FILE_ATTRIBUTE_TAG_INFORMATION Out = { Info->FileAttributes, 0 };

        memcpy(Buffer, &Out, sizeof(Out));
        return sizeof(Out);
    }
    return 0;
}

#define SMBC_FILE_REMOTE_PROTOCOL_INFORMATION 55

/* FILE_REMOTE_PROTOCOL_INFO of the Windows 11 SDK; the header the engine is built with has it for Windows 7 */
typedef struct _SMBC_FILE_REMOTE_PROTOCOL
{
    USHORT StructureVersion;
    USHORT StructureSize;
    ULONG Protocol;
    USHORT ProtocolMajorVersion;
    USHORT ProtocolMinorVersion;
    USHORT ProtocolRevision;
    USHORT Reserved;
    ULONG Flags;
    ULONG GenericReserved[8];
    ULONG ServerCapabilities;
    ULONG ShareCapabilities;
    ULONG ShareFlags;
    ULONG SpecificReserved[13];
} SMBC_FILE_REMOTE_PROTOCOL;
C_ASSERT(sizeof(SMBC_FILE_REMOTE_PROTOCOL) == 116);

/* the flags of encryption and of signing are in no header: Windows 11 sets them for the servers that do so */
#define SMBC_REMOTE_PROTOCOL_PRIVACY    0x00000008
#define SMBC_REMOTE_PROTOCOL_INTEGRITY  0x00000010
/* RPI_SMB2_SHAREFLAG_ENCRYPT_DATA */
#define SMBC_REMOTE_SHARE_ENCRYPT       0x00000001

static NTSTATUS
SmbcOpenProtocol(PSMBC_OPEN Open, PUCHAR Buffer, ULONG Capacity, PULONG Returned)
{
    PSMBC_SESSION Session = Open->Session;
    SMBC_FILE_REMOTE_PROTOCOL Out = { 4, sizeof(Out), WNNC_NET_LANMAN };
    NTSTATUS Status;
    USHORT Dialect;
    ULONG i;

    if (Capacity < sizeof(Out))
        return SMBC_STATUS_INFO_LENGTH_MISMATCH;
    Status = SmbcConnectionSelect(Open);
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    Dialect = smb2_get_dialect(Session->Ctx);
    Out.ProtocolMajorVersion = Dialect >> 8;
    Out.ProtocolMinorVersion = (Dialect >> 4) & 0xF;
    Out.ProtocolRevision = Dialect & 0xF;
    if (smb2_is_sealed(Session->Ctx))
        Out.Flags |= SMBC_REMOTE_PROTOCOL_PRIVACY | SMBC_REMOTE_PROTOCOL_INTEGRITY;
    if (smb2_is_signed(Session->Ctx))
        Out.Flags |= SMBC_REMOTE_PROTOCOL_INTEGRITY;
    Out.ServerCapabilities = smb2_get_server_capabilities(Session->Ctx);
    for (i = 0; i < Session->TreeCount; i++)
        if (Session->Trees[i].TreeId == Open->TreeId)
        {
            Out.ShareCapabilities = Session->Trees[i].Capabilities;
            if (Session->Trees[i].Flags & SMB2_SHAREFLAG_ENCRYPT_DATA)
                Out.ShareFlags |= SMBC_REMOTE_SHARE_ENCRYPT;
        }
    memcpy(Buffer, &Out, sizeof(Out));
    *Returned = sizeof(Out);
    return SMBC_STATUS_SUCCESS;
}

NTSTATUS
SmbcEngineQueryInfo(PSMB2_UPCALL_HEADER Upcall, const SMB2_QUERY_INFO_PARAMS *Params,
                    PUCHAR Buffer, ULONG Capacity, PULONG Returned)
{
    BOOL Retried = FALSE, Again;
    PSMBC_OPEN Open;
    NTSTATUS Status;

    *Returned = 0;
    if (Params->InfoType != SMB2_INFO_FILE && Params->InfoType != SMB2_INFO_FILESYSTEM &&
        Params->InfoType != SMB2_INFO_SECURITY)
        return SMBC_STATUS_INVALID_PARAMETER;
    do
    {
        Status = SmbcOpenEnter(Upcall, &Open);
        if (Status != SMBC_STATUS_SUCCESS)
            return Status;
        RtlZeroMemory(Buffer, Capacity);
        if (Params->InfoType == SMB2_INFO_FILE && !Open->Pipe)
            *Returned = SmbcOpenKnown(Open, Params->FileInformationClass, Buffer, Capacity);
        if (Params->InfoType == SMB2_INFO_FILE && Params->FileInformationClass == SMBC_FILE_REMOTE_PROTOCOL_INFORMATION)
            Status = SmbcOpenProtocol(Open, Buffer, Capacity, Returned);
        else if (*Returned == 0)
            Status = SmbcOpenQuery(Open, Params, Buffer, Capacity, Returned, SmbcCommandBudget(Upcall));
        Again = SmbcOpenAgain(Open, Status, &Retried);
        SmbcOpenLeave(Open);
    } while (Again);
    return Status;
}

/* ---- QUERY_DIRECTORY: the class and the filter passed through ----------------- */

/* the entries a single-entry call left over, one per call while the caller keeps asking for one */
static NTSTATUS
SmbcDirQueueServe(PSMBC_OPEN Open, const SMB2_QUERY_DIRECTORY_PARAMS *Params, PUCHAR Buffer,
                  ULONG Capacity, PULONG Returned)
{
    ULONG FirstSize, Entries, Length, Last = 0, Next;

    if (!SmbcDirChain(Open->DirQueue, Open->DirQueueLength, &FirstSize, &Entries))
    {
        SmbcDirQueueFree(Open);
        return SMBC_STATUS_NO_MORE_FILES;
    }
    if (FirstSize > Capacity)
        return SMBC_STATUS_BUFFER_TOO_SMALL;
    if (Params->Flags & SL_RETURN_SINGLE_ENTRY)
    {
        Length = FirstSize;
    }
    else if (Open->DirQueueLength <= Capacity)
    {
        Length = Open->DirQueueLength;
    }
    else
    {
        /* as many of the entries as there is room for */
        Length = FirstSize;
        while ((Next = *(ULONG *)(Open->DirQueue + Length)) != 0 && Next <= Capacity - Length)
        {
            Last = Length;
            Length += Next;
        }
    }
    memcpy(Buffer, Open->DirQueue, Length);
    *Returned = Length;
    if (Length < Open->DirQueueLength)
    {
        /* what is handed out ends there */
        *(ULONG *)(Buffer + Last) = 0;
        Open->DirQueueLength -= Length;
        memmove(Open->DirQueue, Open->DirQueue + Length, Open->DirQueueLength);
    }
    else
    {
        SmbcDirQueueFree(Open);
    }
    return SMBC_STATUS_SUCCESS;
}

/* one question to the server */
static NTSTATUS
SmbcDirAsk(PSMBC_OPEN Open, struct smb2_query_directory_request *Request, DWORD TimeoutMs, PUCHAR Buffer, ULONG Capacity,
           PULONG Returned)
{
    ULONG FirstSize, Entries;
    SMBC_CB Cb;
    NTSTATUS Status;

    *Returned = 0;
    Status = SmbcConnectionSelect(Open);
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.CopyBuffer = Buffer;
    Cb.CopyBufferCapacity = Capacity;
    Status = SmbcConnectionCommand(Open->Session,
                                   smb2_cmd_query_directory_async(Open->Session->Ctx, Request, SmbcConnectionCallback, &Cb),
                                   &Cb, TimeoutMs, TRUE);
    if (Status != SMBC_STATUS_SUCCESS || Cb.CopyBufferLength == 0)
        return Status;
    /* the kernel walks the chain: it is checked before it is handed out */
    if (!SmbcDirChain(Buffer, Cb.CopyBufferLength, &FirstSize, &Entries) ||
        !SmbcDirNames(Buffer, Cb.CopyBufferLength, Request->file_information_class))
        return SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    *Returned = Cb.CopyBufferLength;
    return SMBC_STATUS_SUCCESS;
}

NTSTATUS
SmbcEngineQueryDirectory(PSMB2_UPCALL_HEADER Upcall, const SMB2_QUERY_DIRECTORY_PARAMS *Params, PUCHAR Buffer,
                         ULONG Capacity, PULONG Returned)
{
    struct smb2_query_directory_request Request;
    ULONG FirstSize, Entries;
    PSMBC_OPEN Open;
    NTSTATUS Status;
    PUCHAR Rest;
    PSTR Filter;

    *Returned = 0;
    Status = SmbcRecordUtf8(Upcall, &Upcall->Path, &Filter);
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    Status = SmbcOpenEnter(Upcall, &Open);
    if (Status != SMBC_STATUS_SUCCESS)
    {
        free(Filter);
        return Status;
    }
    if (Open->Drive == 0)
        SmbcShareUse(Open->Session, Open->Share);
    /* the entries that an earlier single-entry call left over go first, unless the listing starts over */
    if (Params->Flags & SL_RESTART_SCAN)
        SmbcDirQueueFree(Open);
    else if (Open->DirQueueLength != 0)
    {
        Status = SmbcDirQueueServe(Open, Params, Buffer, Capacity, Returned);
        goto out;
    }

    RtlZeroMemory(&Request, sizeof(Request));
    Request.file_information_class = (uint8_t)Params->FileInformationClass;
    if (Params->Flags & SL_RESTART_SCAN)
        Request.flags |= SMB2_RESTART_SCANS;
    if (Params->Flags & SL_RETURN_SINGLE_ENTRY)
        Request.flags |= SMB2_RETURN_SINGLE_ENTRY;
    if (Params->Flags & SL_INDEX_SPECIFIED)
        Request.flags |= SMB2_INDEX_SPECIFIED;
    Request.file_index = Params->FileIndex;
    memcpy(Request.file_id, Open->FileId, sizeof(Request.file_id));
    Request.output_buffer_length = Capacity;
    Request.name = Filter[0] != 0 ? Filter : NULL;
    Status = SmbcDirAsk(Open, &Request, SmbcCommandBudget(Upcall), Buffer, Capacity, Returned);
    if (Status == SMBC_STATUS_SUCCESS && *Returned == 0)
        Status = SMBC_STATUS_NO_MORE_FILES;
    if (Status == SMBC_STATUS_NO_MORE_FILES && (Params->Flags & SL_RESTART_SCAN))
        Status = SMBC_STATUS_NO_SUCH_FILE;
    /* a server may answer a question for one entry with several: the rest waits for the calls that follow */
    if (Status == SMBC_STATUS_SUCCESS && (Params->Flags & SL_RETURN_SINGLE_ENTRY) &&
        SmbcDirChain(Buffer, *Returned, &FirstSize, &Entries) && Entries > 1)
    {
        Rest = malloc(*Returned - FirstSize);
        if (Rest == NULL)
        {
            *Returned = 0;
            Status = SMBC_STATUS_INSUFFICIENT_RESOURCES;
            goto out;
        }
        memcpy(Rest, Buffer + FirstSize, *Returned - FirstSize);
        SmbcDirQueueFree(Open);
        Open->DirQueue = Rest;
        Open->DirQueueLength = *Returned - FirstSize;
        *(ULONG *)Buffer = 0;
        *Returned = FirstSize;
    }

out:
    SmbcOpenLeave(Open);
    free(Filter);
    return Status;
}
