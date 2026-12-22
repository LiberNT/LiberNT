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
#include "servers.h" /* the known-servers cache and the LLMNR resolver before the system resolver */
#include "pipeline.h" /* INTEGRATION HOOK (lane F): the read-ahead window */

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
SmbcEngineRingAdd(ULONGLONG Xid, ULONG Opcode, NTSTATUS Status, ULONG Information, const char *Text)
{
    SMBC_RING_ENTRY *Entry;

    EnterCriticalSection(&g_RingLock);
    Entry = &g_Ring[g_RingNext];
    g_RingNext = (g_RingNext + 1) % SMBC_RING_SIZE;
    if (g_RingCount < SMBC_RING_SIZE)
        g_RingCount++;
    Entry->Xid = Xid;
    Entry->Opcode = Opcode;
    Entry->Status = Status;
    Entry->Information = Information;
    Entry->Tick = GetTickCount();
    lstrcpynA(Entry->Text, Text != NULL ? Text : "", sizeof(Entry->Text));
    LeaveCriticalSection(&g_RingLock);
}

/* the ring oldest first as text; returns the bytes written */
ULONG
SmbcEngineRingDump(PSTR Buffer, ULONG Size)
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
    WCHAR WindowsDirectory[MAX_PATH];
    CHAR Path[MAX_PATH + 32];
    CHAR *Text;
    FILE *File;
    ULONG Length;

    Text = malloc(SMBC_RING_SIZE * 192);
    if (Text == NULL)
        return;
    Length = SmbcEngineRingDump(Text, SMBC_RING_SIZE * 192);
    if (GetWindowsDirectoryW(WindowsDirectory, ARRAYSIZE(WindowsDirectory)) != 0)
    {
        _snprintf(Path, sizeof(Path) - 1, "%S" SMBC_STATUS_FILE, WindowsDirectory);
        Path[sizeof(Path) - 1] = 0;
        File = fopen(Path, "w");
        if (File != NULL)
        {
            fwrite(Text, 1, Length, File);
            fclose(File);
        }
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

/* ---- CONNECT (design section 15) ---------------------------------------------------------------- */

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

#define SMBC_LEARN_MS 5000

/* ---- CREATE (design section 16) ------------------------------------------------------------------ */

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

VOID
SmbcCloseFile(PSMBC_SESSION Session, UINT32 TreeId, const UCHAR *FileId, DWORD TimeoutMs)
{
    struct smb2_close_request Request;
    SMBC_CB Cb;
    NTSTATUS Status;

    if (!Session->Connected || smb2_select_tree_id(Session->Ctx, TreeId) != 0)
        return;
    RtlZeroMemory(&Request, sizeof(Request));
    memcpy(Request.file_id, FileId, sizeof(Request.file_id));
    RtlZeroMemory(&Cb, sizeof(Cb));
    Status = SmbcConnectionCommand(Session, smb2_cmd_close_async(Session->Ctx, &Request, SmbcConnectionCallback, &Cb),
                                   &Cb, TimeoutMs, FALSE);
    if (Status != SMBC_STATUS_SUCCESS)
        SmbcLog("smbc: CLOSE on %S failed %08lX\n", Session->Server, (ULONG)Status);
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
SmbcCloseOnServer(PSMBC_OPEN Open, DWORD TimeoutMs)
{
    assert(Open->Closing);
    if (!Open->Pipe)
        SmbcCloseFile(Open->Session, Open->TreeId, Open->FileId, TimeoutMs);
    else if (Open->Path[0] != 0)
        SmbcClosePipe(Open->Session, Open->TreeId, Open->FileId);
}

typedef struct _SMBC_CREATE_CB {
    SMBC_CB Core;
    struct smb2_create_reply Reply;
    SMBC_LEASING Lease;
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
        Cb->Reply.create_context = NULL;
    }
    if (Status == (int)SMBC_STATUS_STOPPED_ON_SYMLINK && CommandData != NULL)
        Cb->LinkStatus = SmbcLinkData(CommandData, Cb->Link, Cb->LinkCapacity, &Cb->LinkLength);
    SmbcConnectionComplete(&Cb->Core, Status);
}

/* a create context starts at a multiple of 8 (MS-SMB2 2.2.13.2) */
#define SMBC_CONTEXT_BYTES(DataLength) (((DataLength) + 24 + 7) & ~7u)

static PUCHAR
SmbcContextPut(PUCHAR Place, const char *Tag, const void *Data, ULONG DataLength, BOOL Last)
{
    struct { ULONG Next; USHORT Name, NameLength, Reserved, Data; ULONG DataLength; UCHAR Tag[8]; } Context =
        { Last ? 0 : SMBC_CONTEXT_BYTES(DataLength), 16, 4, 0, 24, DataLength, "" };

    C_ASSERT(sizeof(Context) == 24);
    memcpy(Context.Tag, Tag, 4);
    memcpy(Place, &Context, sizeof(Context));
    memcpy(Place + sizeof(Context), Data, DataLength);
    return Place + SMBC_CONTEXT_BYTES(DataLength);
}

/* one CREATE, of a previous version when Snapshot has its time (MS-SMB2 2.2.13.2.7); with a lease it names the file's key
 * and asks for its data and its handle (2.2.13.2.8), and a new file gets the caller's security descriptor (2.2.13.2.2) */
static NTSTATUS
SmbcAskCreate(PSMBC_SESSION Session, struct smb2_create_request *Request, const void *Security, ULONG SecurityLength,
              const ULONGLONG *Snapshot, BOOL Lease, BOOL Dfs, SMBC_CREATE_CB *Cb, DWORD TimeoutMs)
{
    struct { UCHAR Key[16]; ULONG State, Flags, Duration[2]; } Wanted = { { 0 } };
    PUCHAR Contexts = NULL, End;
    PSMBC_LEASING *Link;
    struct smb2_pdu *Pdu;
    NTSTATUS Status;

    C_ASSERT(sizeof(Wanted) == 32);
    RtlZeroMemory(&Cb->Core, sizeof(Cb->Core));
    Cb->Lease.State = SMB2_LEASE_NONE;
    if (SecurityLength != 0 || Snapshot != NULL || Lease)
    {
        End = Contexts = calloc(1, SMBC_CONTEXT_BYTES(SecurityLength) + SMBC_CONTEXT_BYTES(sizeof(*Snapshot)) +
                                   SMBC_CONTEXT_BYTES(sizeof(Wanted)));
        if (Contexts == NULL)
            return SMBC_STATUS_INSUFFICIENT_RESOURCES;
        if (SecurityLength != 0)
            End = SmbcContextPut(End, "SecD", Security, SecurityLength, Snapshot == NULL && !Lease);
        if (Snapshot != NULL)
            End = SmbcContextPut(End, "TWrp", Snapshot, sizeof(*Snapshot), !Lease);
        memcpy(Wanted.Key, Cb->Lease.Key, sizeof(Wanted.Key));
        Wanted.State = SMB2_LEASE_READ_CACHING | SMB2_LEASE_HANDLE_CACHING;
        if (Lease)
            End = SmbcContextPut(End, "RqLs", &Wanted, sizeof(Wanted), TRUE);
        Request->create_context_length = (uint32_t)(End - Contexts);
    }
    Request->create_context = Contexts;
    Request->requested_oplock_level = Lease ? SMB2_OPLOCK_LEVEL_LEASE : SMB2_OPLOCK_LEVEL_NONE;
    Pdu = smb2_cmd_create_async(Session->Ctx, Request, SmbcCreateCallback, Cb);
    if (Dfs && Pdu != NULL)
        smb2_pdu_set_dfs(Pdu);
    free(Contexts);
    Request->create_context = NULL;
    Request->create_context_length = 0;
    /* the server may take the lease back before this thread sees that there is one */
    Cb->Lease.Next = Session->Leasings;
    Session->Leasings = &Cb->Lease;
    Status = SmbcConnectionCommand(Session, Pdu, &Cb->Core, TimeoutMs, TRUE);
    for (Link = &Session->Leasings; *Link != &Cb->Lease; Link = &(*Link)->Next)
        assert(*Link != NULL);
    *Link = Cb->Lease.Next;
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
    Open->Leased = TRUE;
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
        RtlZeroMemory(&Request, sizeof(Request));
        Request.impersonation_level = Params->ImpersonationLevel;
        Request.desired_access = Params->DesiredAccess | FILE_READ_ATTRIBUTES;
        Request.file_attributes = Params->FileAttributes;
        Request.share_access = Params->ShareAccess;
        Request.create_disposition = Params->CreateDisposition;
        Request.create_options = Params->CreateOptions;
        Request.name = Path;
        Cb.LinkStatus = SMBC_STATUS_INVALID_NETWORK_RESPONSE;
        Status = SmbcAskCreate(Session, &Request, NULL, 0, NULL, FALSE, FALSE, &Cb, TimeoutMs);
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
    const UCHAR *Security = (const UCHAR *)Upcall + Upcall->Data.Offset;
    DWORD TimeoutMs = SmbcCommandBudget(Upcall);
    struct smb2_create_request Request;
    LONG Generation;
    SMBC_CREATE_CB Cb;
    SMBC_HELD Held;
    PSMBC_OPEN Open;
    UINT32 TreeId;
    PSTR DfsName = NULL, Plain;
    const ULONGLONG *Snapshot;
    ULONGLONG Moment;
    NTSTATUS Status;
    BOOL Lease;

    Status = SmbcConnectTree(Session, Share, TimeoutMs, &TreeId);
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    if (_wcsicmp(Share, L"IPC$") == 0)
        return SmbcCreatePipe(Session, Params, Share, Path, TreeId, TimeoutMs, Result);
    if (SmbcNamesMissing(Session, Share, Path, Params->CreateDisposition))
        return SMBC_STATUS_OBJECT_NAME_NOT_FOUND;
    if (SmbcHeldTake(Session, Share, Path, Params, &Held))
        return SmbcReopenHeld(Session, Params, &Held, Share, Path, TimeoutMs, Result);
    SmbcHeldYield(Session, Share, Path, Params);
    Generation = Session->Generation;
    if (smb2_select_tree_id(Session->Ctx, TreeId) != 0)
        return SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    /* here the path keeps the moment, which tells the versions of a file from each other */
    if (!SmbcSnapshotSplit(Path, &Plain, &Moment))
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    Snapshot = Plain != NULL ? &Moment : NULL;
    RtlZeroMemory(&Request, sizeof(Request));
    Request.impersonation_level = Params->ImpersonationLevel;
    Request.desired_access = Params->DesiredAccess | FILE_READ_ATTRIBUTES;
    Request.file_attributes = Params->FileAttributes;
    Request.share_access = Params->ShareAccess;
    Request.create_disposition = Params->CreateDisposition;
    Request.create_options = Params->CreateOptions;
    Request.name = Plain != NULL ? Plain : Path;
    if (SmbcTreeIsDfs(Session, TreeId))
    {
        Request.name = DfsName = SmbcDfsName(Session, Share, Request.name);
        if (DfsName == NULL)
        {
            free(Plain);
            return SMBC_STATUS_INSUFFICIENT_RESOURCES;
        }
    }
    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.Link = Link;
    Cb.LinkCapacity = LinkCapacity;
    Cb.LinkStatus = SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    SmbcLeaseKey(Session, Share, Path, Cb.Lease.Key);
    Lease = SmbcLeaseWanted(Session, Params, Path);
    Status = SmbcAskCreate(Session, &Request, Security, Upcall->Data.Length, Snapshot, Lease, DfsName != NULL, &Cb,
                           TimeoutMs);
    /* a file that was renamed while it is open still has the key of its old name (MS-SMB2 3.3.5.9.8) */
    if (Status == SMBC_STATUS_INVALID_PARAMETER && Lease && Session->Generation == Generation &&
        smb2_select_tree_id(Session->Ctx, TreeId) == 0)
        Status = SmbcAskCreate(Session, &Request, Security, Upcall->Data.Length, Snapshot, FALSE, DfsName != NULL, &Cb,
                               TimeoutMs);
    free(DfsName);
    free(Plain);
    if (Status == SMBC_STATUS_NETWORK_NAME_DELETED && Session->Generation == Generation)
        SmbcForgetTree(Session, TreeId);
    if (Status == SMBC_STATUS_SUCCESS && Session->Generation != Generation)
        Status = SMBC_STATUS_CONNECTION_DISCONNECTED;
    if (Status == SMBC_STATUS_OBJECT_NAME_NOT_FOUND && Session->Generation == Generation && Snapshot == NULL)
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
    Result->FileAttributes = Cb.Reply.file_attributes;
    Result->CreationTime.QuadPart = (LONGLONG)Cb.Reply.creation_time;
    Result->LastAccessTime.QuadPart = (LONGLONG)Cb.Reply.last_access_time;
    Result->LastWriteTime.QuadPart = (LONGLONG)Cb.Reply.last_write_time;
    Result->ChangeTime.QuadPart = (LONGLONG)Cb.Reply.change_time;
    Result->AllocationSize.QuadPart = (LONGLONG)Cb.Reply.allocation_size;
    Result->EndOfFile.QuadPart = (LONGLONG)Cb.Reply.end_of_file;
    memcpy(Result->FileId, Cb.Reply.file_id, sizeof(Result->FileId));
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
    Open->Leased = (Cb.Lease.State & (SMB2_LEASE_READ_CACHING | SMB2_LEASE_HANDLE_CACHING)) ==
                   (SMB2_LEASE_READ_CACHING | SMB2_LEASE_HANDLE_CACHING);
    Open->Direct = (Params->CreateOptions & FILE_NO_INTERMEDIATE_BUFFERING) != 0;
    /* the file may have been opened by others here while the server made up its mind */
    if (SmbcMayChange(Params))
        SmbcHeldYield(Session, Share, Path, Params);
    else if (Open->Leased && !Open->IsDirectory && !SmbcOpensMayChange(Session, Share, Path))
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
    LeaveCriticalSection(&Session->Lock);
    SmbcSessionRelease(Session);
    if (Referral != NULL)
        Status = SmbcReferralLink(Referral, ReferralLength, DfsPath, &Upcall->LogonId, SmbcCommandBudget(Upcall), Buffer,
                                  Capacity, Length);
    free(Referral);
    free(DfsPath);
    free(Path);
    return Status;
}

/* ---- CLOSE (design section 17) ------------------------------------------------------------------- */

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

    if (Open == NULL)
        return SMBC_STATUS_SUCCESS;
    Session = Open->Session;
    if (SmbcOpenRemove(Open) && Open->Generation == Session->Generation)
    {
        EnterCriticalSection(&Session->Lock);
        if (!Open->Closing)
        {
            SmbcReadAheadStop(Open);
            Open->Closing = TRUE;
            if (Open->Generation == Session->Generation && (Open->Pipe || !SmbcHeldKeep(Open)))
                SmbcCloseOnServer(Open, TimeoutMs);
            SmbcDataDrop(&Open->Data);
        }
        LeaveCriticalSection(&Session->Lock);
    }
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
SmbcOpensCount(const LUID *LogonId, PCWSTR Remote, WCHAR Drive)
{
    return SmbcOpensSnapshot(LogonId, Remote, Drive, NULL, 0);
}

/* the files a forced disconnect of a drive leaves behind: closed on the server, dead for their owners */
VOID
SmbcOpensRevoke(const LUID *LogonId, WCHAR Drive)
{
    PSMBC_OPEN Opens[32];
    ULONG Count, i;

    do
    {
        Count = SmbcOpensSnapshot(LogonId, NULL, Drive, Opens, ARRAYSIZE(Opens));
        for (i = 0; i < Count && i < ARRAYSIZE(Opens); i++)
        {
            PSMBC_SESSION Session = Opens[i]->Session;

            EnterCriticalSection(&Session->Lock);
            if (InterlockedExchange(&Opens[i]->Revoked, TRUE) == FALSE && !Opens[i]->Closing &&
                Opens[i]->Generation == Session->Generation)
            {
                SmbcReadAheadStop(Opens[i]);
                SmbcDataDrop(&Opens[i]->Data);
                Opens[i]->Closing = TRUE;
                if (Opens[i]->Generation == Session->Generation)
                    SmbcCloseOnServer(Opens[i], SMB2_RDR_COMMAND_BUDGET_MS);
            }
            LeaveCriticalSection(&Session->Lock);
            SmbcOpenRelease(Opens[i]);
        }
    } while (Count > ARRAYSIZE(Opens));
}

/* ---- READ (design section 18) -------------------------------------------------------------------- */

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

/* the caller holds the open and has selected it */
static NTSTATUS
SmbcAskRead(PSMBC_OPEN Open, ULONGLONG Offset, ULONG Length, PUCHAR Buffer, PULONG Returned, DWORD TimeoutMs)
{
    struct smb2_read_request Request;
    struct smb2_read_reply Reply;
    NTSTATUS Status;
    SMBC_CB Cb;

    *Returned = 0;
    RtlZeroMemory(&Request, sizeof(Request));
    Request.length = Length;
    Request.offset = Offset;
    Request.buf = Buffer;
    memcpy(Request.file_id, Open->FileId, sizeof(Request.file_id));
    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.Copy = &Reply;
    Cb.CopySize = sizeof(Reply);
    Status = SmbcConnectionCommand(Open->Session,
                                   smb2_cmd_read_async(Open->Session->Ctx, &Request, SmbcConnectionCallback, &Cb), &Cb,
                                   TimeoutMs, TRUE);
    if (Status == SMBC_STATUS_SUCCESS)
        *Returned = min(Reply.data_length, Length);
    else if (Status == SMBC_STATUS_END_OF_FILE)
        Status = SMBC_STATUS_SUCCESS;
    if (Status == SMBC_STATUS_SUCCESS)
        SmbcDataKeep(Open, Offset, Buffer, Length, *Returned);
    return Status;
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
    PSMBC_OPEN Open;
    NTSTATUS Status;

    *Returned = 0;
    if (Params->Length > Capacity || Params->ByteOffset.QuadPart < 0)
        return SMBC_STATUS_INVALID_PARAMETER;
    Status = SmbcOpenEnter(Upcall->Handle, &Open);
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    if (Open->Pipe)
        Status = SmbcPipeRead(Open, Params->Length, Buffer, Returned);
    else if (SmbcOpenReadLocked(Open, Params->ByteOffset.QuadPart, Params->Length))
        Status = SMBC_STATUS_FILE_LOCK_CONFLICT;
    else if (SmbcDataServe(Open, Params->ByteOffset.QuadPart, Params->Length, Buffer, Returned))
        SmbcReadAheadSeen(Open, Params->ByteOffset.QuadPart, Params->Length);
    else if (!Open->IsDirectory && Params->Length != 0 &&
        SmbcReadAheadServe(Open, Params->ByteOffset.QuadPart, Params->Length, Buffer, TimeoutMs))
        *Returned = Params->Length;
    else if ((Status = SmbcConnectionSelect(Open)) == SMBC_STATUS_SUCCESS)
    {
        Spent = GetTickCount64() - Start;
        TimeoutMs = Spent < TimeoutMs ? TimeoutMs - (DWORD)Spent : 0;
        if (!SmbcAskBlocks(Open, Params->ByteOffset.QuadPart, Params->Length, Buffer, Returned, TimeoutMs, &Status) &&
            (Status = SmbcConnectionSelect(Open)) == SMBC_STATUS_SUCCESS)
            Status = SmbcAskRead(Open, Params->ByteOffset.QuadPart, Params->Length, Buffer, Returned, TimeoutMs);
    }
    SmbcOpenLeave(Open);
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
        Out.Flags |= SMBC_REMOTE_PROTOCOL_PRIVACY;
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
    PSMBC_OPEN Open;
    NTSTATUS Status;

    *Returned = 0;
    if (Params->InfoType != SMB2_INFO_FILE && Params->InfoType != SMB2_INFO_FILESYSTEM &&
        Params->InfoType != SMB2_INFO_SECURITY)
        return SMBC_STATUS_INVALID_PARAMETER;
    Status = SmbcOpenEnter(Upcall->Handle, &Open);
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    RtlZeroMemory(Buffer, Capacity);
    if (Params->InfoType == SMB2_INFO_FILE && !Open->Pipe)
        *Returned = SmbcOpenKnown(Open, Params->FileInformationClass, Buffer, Capacity);
    if (Params->InfoType == SMB2_INFO_FILE && Params->FileInformationClass == SMBC_FILE_REMOTE_PROTOCOL_INFORMATION)
        Status = SmbcOpenProtocol(Open, Buffer, Capacity, Returned);
    else if (*Returned == 0)
        Status = SmbcOpenQuery(Open, Params, Buffer, Capacity, Returned, SmbcCommandBudget(Upcall));
    SmbcOpenLeave(Open);
    return Status;
}

/* ---- QUERY_DIRECTORY (design section 19): the class and the filter passed through ----------------- */

/* the entries a single-entry call left over, one per call while the caller keeps asking for one */
static NTSTATUS
SmbcDirQueueServe(PSMBC_OPEN Open, const SMB2_QUERY_DIRECTORY_PARAMS *Params, PUCHAR Buffer,
                  ULONG Capacity, PULONG Returned)
{
    ULONG FirstSize, Entries, Length;
    NTSTATUS Status = SMBC_STATUS_SUCCESS;

    if (!SmbcDirChain(Open->DirQueue, Open->DirQueueLength, &FirstSize, &Entries))
    {
        SmbcDirQueueFree(Open);
        return SMBC_STATUS_NO_MORE_FILES;
    }
    Length = (Params->Flags & SL_RETURN_SINGLE_ENTRY) ? FirstSize : Open->DirQueueLength;
    if (Length > Capacity)
    {
        *Returned = Length;
        return SMBC_STATUS_BUFFER_TOO_SMALL;
    }
    memcpy(Buffer, Open->DirQueue, Length);
    *Returned = Length;
    if (Params->Flags & SL_RETURN_SINGLE_ENTRY)
    {
        /* the one entry is the last of the chain we hand out */
        *(ULONG *)Buffer = 0;
        Open->DirQueueLength -= Length;
        if (Open->DirQueueLength != 0)
            memmove(Open->DirQueue, Open->DirQueue + Length, Open->DirQueueLength);
        else
            SmbcDirQueueFree(Open);
    }
    else
    {
        SmbcDirQueueFree(Open);
    }
    return Status;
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
    if (!SmbcDirChain(Buffer, Cb.CopyBufferLength, &FirstSize, &Entries))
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
    Status = SmbcOpenEnter(Upcall->Handle, &Open);
    if (Status != SMBC_STATUS_SUCCESS)
    {
        free(Filter);
        return Status;
    }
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
