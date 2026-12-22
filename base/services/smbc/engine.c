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
#include "wait.h"
#include "servers.h" /* the known-servers cache and the LLMNR resolver before the system resolver */
#include "pipeline.h" /* INTEGRATION HOOK (lane F): the read-ahead window */
#include "index.h"

/* NT layouts the QUERY_INFO conversions fill (the class values are the SMB2 ones) */
typedef struct _SMBC_FILE_BASIC_INFORMATION {
    LARGE_INTEGER CreationTime;
    LARGE_INTEGER LastAccessTime;
    LARGE_INTEGER LastWriteTime;
    LARGE_INTEGER ChangeTime;
    ULONG FileAttributes;
} SMBC_FILE_BASIC_INFORMATION;

typedef struct _SMBC_FILE_STANDARD_INFORMATION {
    LARGE_INTEGER AllocationSize;
    LARGE_INTEGER EndOfFile;
    ULONG NumberOfLinks;
    UCHAR DeletePending;
    UCHAR Directory;
} SMBC_FILE_STANDARD_INFORMATION;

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
static FILE *g_LogFile;                 /* %SystemRoot%\\system32\\smbc.log, appended: a service's stderr goes nowhere */

VOID
SmbcLog(const char *Format, ...)
{
    char Text[512];
    va_list Args;
    int Length;

    va_start(Args, Format);
    Length = _vsnprintf(Text, sizeof(Text), Format, Args);
    va_end(Args);
    if (Length > 0)
    {
        OutputDebugStringA(Text);
        fprintf(stderr, "%s", Text);
        if (g_LogFile != NULL)
        {
            fprintf(g_LogFile, "%lu %s", (ULONG)GetTickCount(), Text);
            fflush(g_LogFile);
        }
    }
}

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
    SmbcLog("smbc: ring (%lu records)\n%s", Length ? g_RingCount : 0, Text);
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
    WCHAR WindowsDirectory[MAX_PATH];
    CHAR Path[MAX_PATH + 32];

    SmbcTablesStart();
    InitializeCriticalSection(&g_RingLock);
    RtlZeroMemory(g_Ring, sizeof(g_Ring));
    if (GetWindowsDirectoryW(WindowsDirectory, ARRAYSIZE(WindowsDirectory)) != 0)
    {
        _snprintf(Path, sizeof(Path) - 1, "%S\\system32\\smbc.log", WindowsDirectory);
        Path[sizeof(Path) - 1] = 0;
        g_LogFile = fopen(Path, "a");
    }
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
    if (g_LogFile != NULL)
    {
        fclose(g_LogFile);
        g_LogFile = NULL;
    }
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
    if (Session->Connected && SmbcCredsSessionConflict(Session))
        Status = SMBC_STATUS_NETWORK_CREDENTIAL_CONFLICT;
    else
        Status = SmbcLinkConnect(Session, Upcall->TimeoutMs ? Upcall->TimeoutMs : SMB2_RDR_BUDGET_MS);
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
} SMBC_TREE_CB;

static void
SmbcTreeCallback(struct smb2_context *Ctx, int Status, void *CommandData, void *PrivateData)
{
    SMBC_TREE_CB *Cb = PrivateData;

    UNREFERENCED_PARAMETER(CommandData);
    /* the tree of the reply is the context's current one only here */
    if (Status == SMBC_STATUS_SUCCESS && smb2_get_tree_id_for_pdu(Ctx, NULL, &Cb->TreeId) != 0)
        Status = SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    SmbcConnectionComplete(&Cb->Core, Status);
}

static NTSTATUS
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
    Session->Trees[Session->TreeCount++].TreeId = Cb.TreeId;
    *TreeId = Cb.TreeId;
    return SMBC_STATUS_SUCCESS;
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
            return;
        }
}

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

static const char *
SmbcCreateActionName(ULONG Action)
{
    switch (Action)
    {
    case FILE_SUPERSEDED: return "FILE_SUPERSEDED";
    case FILE_OPENED: return "FILE_OPENED";
    case FILE_CREATED: return "FILE_CREATED";
    case FILE_OVERWRITTEN: return "FILE_OVERWRITTEN";
    default: return "?";
    }
}

static VOID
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

/* the caller holds Session->Lock */
static NTSTATUS
SmbcCreateFile(PSMB2_UPCALL_HEADER Upcall, const SMB2_CREATE_PARAMS *Params, PSMBC_SESSION Session, PCWSTR Share,
               PCSTR Path, PSMB2_CREATE_RESULT Result)
{
    DWORD TimeoutMs = SmbcCommandBudget(Upcall);
    struct smb2_create_request Request;
    struct smb2_create_reply Reply;
    LONG Generation;
    PSMBC_OPEN Open;
    UINT32 TreeId;
    SMBC_CB Cb;
    NTSTATUS Status;

    Status = SmbcConnectTree(Session, Share, TimeoutMs, &TreeId);
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    Generation = Session->Generation;
    if (smb2_select_tree_id(Session->Ctx, TreeId) != 0)
        return SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    RtlZeroMemory(&Request, sizeof(Request));
    Request.requested_oplock_level = SMB2_OPLOCK_LEVEL_NONE;
    Request.impersonation_level = Params->ImpersonationLevel;
    Request.desired_access = Params->DesiredAccess;
    Request.file_attributes = Params->FileAttributes;
    Request.share_access = Params->ShareAccess;
    Request.create_disposition = Params->CreateDisposition;
    Request.create_options = Params->CreateOptions;
    Request.name = Path;
    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.Copy = &Reply;
    Cb.CopySize = sizeof(Reply);
    Status = SmbcConnectionCommand(Session, smb2_cmd_create_async(Session->Ctx, &Request, SmbcConnectionCallback, &Cb),
                                   &Cb, TimeoutMs, TRUE);
    if (Status == SMBC_STATUS_NETWORK_NAME_DELETED && Session->Generation == Generation)
        SmbcForgetTree(Session, TreeId);
    if (Status == SMBC_STATUS_SUCCESS && Session->Generation != Generation)
        Status = SMBC_STATUS_CONNECTION_DISCONNECTED;
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;

    Result->Session = Session->Id;
    Result->CreateAction = SmbcNtCreateAction(Reply.create_action);
    Result->FileAttributes = Reply.file_attributes;
    Result->CreationTime.QuadPart = (LONGLONG)Reply.creation_time;
    Result->LastAccessTime.QuadPart = (LONGLONG)Reply.last_access_time;
    Result->LastWriteTime.QuadPart = (LONGLONG)Reply.last_write_time;
    Result->ChangeTime.QuadPart = (LONGLONG)Reply.change_time;
    Result->AllocationSize.QuadPart = (LONGLONG)Reply.allocation_size;
    Result->EndOfFile.QuadPart = (LONGLONG)Reply.end_of_file;
    memcpy(Result->FileId, Reply.file_id, sizeof(Result->FileId));
    Result->IsDirectory = (Reply.file_attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
                          (Params->CreateOptions & FILE_DIRECTORY_FILE) != 0;
    Open = SmbcOpenInsert(Session, Reply.file_id, TreeId, Result, Result->IsDirectory, Path);
    if (Open == NULL)
    {
        SmbcCloseFile(Session, TreeId, Reply.file_id, TimeoutMs);
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    }
    Result->Handle = Open->Id;
    SmbcOpenRelease(Open);
    return SMBC_STATUS_SUCCESS;
}

NTSTATUS
SmbcEngineCreate(PSMB2_UPCALL_HEADER Upcall, const SMB2_CREATE_PARAMS *Params, PSMB2_CREATE_RESULT Result)
{
    WCHAR Server[SMBC_MAX_NAME + 1], Share[SMBC_MAX_NAME + 1];
    PSMBC_SESSION Session;
    NTSTATUS Status;
    PSTR Path;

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
    EnterCriticalSection(&Session->Lock);
    Status = SmbcLinkConnect(Session, SmbcCommandBudget(Upcall));
    if (Status == SMBC_STATUS_SUCCESS)
        Status = SmbcCreateFile(Upcall, Params, Session, Share, Path, Result);
    /* the share came back under a new tree id: the refused create did nothing */
    if (Status == SMBC_STATUS_NETWORK_NAME_DELETED && Session->Connected)
        Status = SmbcCreateFile(Upcall, Params, Session, Share, Path, Result);
    LeaveCriticalSection(&Session->Lock);
    SmbcSessionRelease(Session);
    if (Status == SMBC_STATUS_SUCCESS)
        SmbcLog("smbc: CREATE \\%S\\%S\\%s handle %I64u action %s attrs %08lX size %I64d\n", Server, Share, Path,
                Result->Handle, SmbcCreateActionName(Result->CreateAction), Result->FileAttributes,
                Result->EndOfFile.QuadPart);
    else
        SmbcLog("smbc: CREATE \\%S\\%S\\%s access %08lX disposition %lu options %08lX share %lu failed %08lX\n", Server,
                Share, Path, Params->DesiredAccess, Params->CreateDisposition, Params->CreateOptions,
                Params->ShareAccess, (ULONG)Status);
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

/* the fixed part of a directory entry for the classes the driver asks for (MS-FSCC 2.4);
 * the file name follows it. 0 for a class this does not know (the buffer is left as it came) */
static ULONG
SmbcDirEntryFixed(ULONG Class)
{
    switch (Class)
    {
    case SMB2_FILE_DIRECTORY_INFORMATION:
        return 64;
    case SMB2_FILE_FULL_DIRECTORY_INFORMATION:
        return 68;
    case SMB2_FILE_BOTH_DIRECTORY_INFORMATION:
        return 94;  /* kernel32's FindFirstFileW asks for this one (find.c) */
    case SMB2_FILE_ID_FULL_DIRECTORY_INFORMATION:
        return 80;  /* SMB2FILEID_FULL_DIRECTORY_INFORMATION_SIZE (libsmb2 smb2.h), server-only there */
    case SMB2_FILE_ID_BOTH_DIRECTORY_INFORMATION:
        return 104; /* SMB2FILEID_BOTH_DIRECTORY_INFORMATION_SIZE */
    default:
        return 0;
    }
}

/* "." and ".." are not reported: a Windows redirector never shows them, and Samba sends them.
 * The chain (validated by SmbcDirChain) is compacted in place, each kept entry's NextEntryOffset
 * pointing at the next kept one and the last one's being 0; the new length comes back, 0 when
 * the chain held nothing but dots. FileNameLength is at offset 60 in all four classes; an entry
 * whose name does not fit in its size is kept as it is. */
static ULONG
SmbcDirDropDots(PUCHAR Buffer, ULONG Length, ULONG Class, PULONG Dropped)
{
    ULONG Fixed = SmbcDirEntryFixed(Class), Offset = 0, Write = 0, PrevKept = 0, Size, NameLength, Next;
    PUCHAR Entry;
    PWCHAR Name;
    BOOL Dot, HaveKept = FALSE;

    *Dropped = 0;
    if (Fixed == 0 || Fixed > Length)
        return Length;
    while (Length - Offset >= Fixed)
    {
        Next = *(ULONG *)(Buffer + Offset);
        Entry = Buffer + Offset;
        Size = Next != 0 ? Next : Length - Offset;
        NameLength = *(ULONG *)(Entry + 60);
        Dot = FALSE;
        if (Fixed + NameLength <= Size && (NameLength & 1) == 0)
        {
            Name = (PWCHAR)(Entry + Fixed);
            if (NameLength == sizeof(WCHAR) && Name[0] == L'.')
                Dot = TRUE;
            else if (NameLength == 2 * sizeof(WCHAR) && Name[0] == L'.' && Name[1] == L'.')
                Dot = TRUE;
        }
        if (Dot)
        {
            (*Dropped)++;
        }
        else
        {
            /* compaction only moves an entry toward the start, never over a later entry */
            if (Write != Offset)
                memmove(Buffer + Write, Entry, Size);
            if (HaveKept)
                *(ULONG *)(Buffer + PrevKept) = Write - PrevKept;
            *(ULONG *)(Buffer + Write) = 0;
            PrevKept = Write;
            HaveKept = TRUE;
            Write += Size;
        }
        if (Next == 0)
            break;
        Offset += Next;
    }
    return Write;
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
        SmbcReadAheadStop(Open);
        Open->Closing = TRUE;
        if (Open->Generation == Session->Generation)
            SmbcCloseFile(Session, Open->TreeId, Open->FileId, TimeoutMs);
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

/* ---- READ (design section 18) -------------------------------------------------------------------- */

NTSTATUS
SmbcEngineRead(PSMB2_UPCALL_HEADER Upcall, const SMB2_READ_PARAMS *Params, PUCHAR Buffer, ULONG Capacity,
               PULONG Returned)
{
    struct smb2_read_request Request;
    struct smb2_read_reply Reply;
    PSMBC_OPEN Open;
    SMBC_CB Cb;
    NTSTATUS Status;

    *Returned = 0;
    if (Params->Length > Capacity || Params->ByteOffset.QuadPart < 0)
        return SMBC_STATUS_INVALID_PARAMETER;
    Status = SmbcOpenEnter(Upcall->Handle, &Open);
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    if (!Open->IsDirectory && Params->Length != 0 &&
        SmbcReadAheadServe(Open, Params->ByteOffset.QuadPart, Params->Length, Buffer))
        *Returned = Params->Length;
    else if ((Status = SmbcConnectionSelect(Open)) == SMBC_STATUS_SUCCESS)
    {
        RtlZeroMemory(&Request, sizeof(Request));
        Request.length = Params->Length;
        Request.offset = Params->ByteOffset.QuadPart;
        Request.buf = Buffer;
        memcpy(Request.file_id, Open->FileId, sizeof(Request.file_id));
        RtlZeroMemory(&Cb, sizeof(Cb));
        Cb.Copy = &Reply;
        Cb.CopySize = sizeof(Reply);
        Status = SmbcConnectionCommand(Open->Session,
                                       smb2_cmd_read_async(Open->Session->Ctx, &Request, SmbcConnectionCallback, &Cb),
                                       &Cb, SmbcCommandBudget(Upcall), TRUE);
        if (Status == SMBC_STATUS_SUCCESS)
            *Returned = min(Reply.data_length, Params->Length);
        else if (Status == SMBC_STATUS_END_OF_FILE)
            Status = SMBC_STATUS_SUCCESS;
        else
            SmbcLog("smbc: READ handle %I64u offset %I64d length %lu failed %08lX\n", Upcall->Handle,
                    Params->ByteOffset.QuadPart, Params->Length, (ULONG)Status);
    }
    SmbcOpenLeave(Open);
    return Status;
}

/* ---- QUERY_INFO FileInternalInformation: the parent directory entry's file id ------------------------
 * The server's file id is per open, so it is no file index. The index Windows reports is the one the directory
 * listing carries: the parent is opened, asked for the leaf's name and closed, and the answer is kept with the
 * open. The caller holds the session's lock, which each command lets go of. */
static int
SmbcOpenIndexNameMatch(const USHORT *Name, unsigned int NameChars, const USHORT *Leaf, unsigned int LeafChars)
{
    return NameChars == LeafChars && _wcsnicmp((const WCHAR *)Name, (const WCHAR *)Leaf, (int)NameChars) == 0;
}

static NTSTATUS
SmbcOpenLookupIndex(PSMBC_OPEN Open, DWORD TimeoutMs)
{
    PSMBC_SESSION Session = Open->Session;
    struct smb2_create_request Create;
    struct smb2_create_reply CreateReply;
    struct smb2_query_directory_request Query;
    SMBC_CB Cb;
    UCHAR Entries[1024];
    WCHAR LeafW[512];
    PSTR Parent, Leaf;
    ULONGLONG Found = 0;
    NTSTATUS Status;

    Parent = _strdup(Open->Path);
    if (Parent == NULL)
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    Leaf = strrchr(Parent, '\\');
    if (Leaf != NULL)
        *Leaf++ = 0;
    else
        Leaf = Parent;
    if (*Leaf == 0 || MultiByteToWideChar(CP_UTF8, 0, Leaf, -1, LeafW, ARRAYSIZE(LeafW)) == 0)
    {
        free(Parent);
        return SMBC_STATUS_NOT_SUPPORTED;   /* the share root has no entry to ask for */
    }

    RtlZeroMemory(&Create, sizeof(Create));
    Create.requested_oplock_level = SMB2_OPLOCK_LEVEL_NONE;
    Create.impersonation_level = SMB2_IMPERSONATION_IMPERSONATION;
    Create.desired_access = FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES;
    Create.share_access = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    Create.create_disposition = SMB2_FILE_OPEN;
    Create.create_options = SMB2_FILE_DIRECTORY_FILE;
    Create.name = Leaf == Parent ? "" : Parent;
    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.Copy = &CreateReply;
    Cb.CopySize = sizeof(CreateReply);
    Status = SmbcConnectionSelect(Open);
    if (Status == SMBC_STATUS_SUCCESS)
        Status = SmbcConnectionCommand(Session,
                                       smb2_cmd_create_async(Session->Ctx, &Create, SmbcConnectionCallback, &Cb), &Cb,
                                       TimeoutMs, TRUE);
    if (Status != SMBC_STATUS_SUCCESS)
        goto out;

    RtlZeroMemory(Entries, sizeof(Entries));
    RtlZeroMemory(&Query, sizeof(Query));
    Query.file_information_class = SMB2_FILE_ID_FULL_DIRECTORY_INFORMATION;
    Query.flags = SMB2_RESTART_SCANS;
    memcpy(Query.file_id, CreateReply.file_id, sizeof(Query.file_id));
    Query.output_buffer_length = sizeof(Entries);
    Query.name = Leaf;
    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.CopyBuffer = Entries;
    Cb.CopyBufferCapacity = sizeof(Entries);
    Status = SmbcConnectionSelect(Open);
    if (Status == SMBC_STATUS_SUCCESS)
        Status = SmbcConnectionCommand(Session,
                                       smb2_cmd_query_directory_async(Session->Ctx, &Query, SmbcConnectionCallback, &Cb),
                                       &Cb, TimeoutMs, TRUE);
    if (Status == SMBC_STATUS_SUCCESS)
    {
        if (SmbcIndexFindFileId(Entries, Cb.CopyBufferLength, LeafW, (ULONG)wcslen(LeafW), SmbcOpenIndexNameMatch,
                                &Found))
        {
            Open->IndexNumber = Found;
            Open->IndexKnown = TRUE;
        }
        else
            Status = SMBC_STATUS_OBJECT_NAME_NOT_FOUND;
    }
    if (Open->Generation == Session->Generation)
        SmbcCloseFile(Session, Open->TreeId, CreateReply.file_id, TimeoutMs);

out:
    free(Parent);
    return Status;
}

/* ---- QUERY_INFO (design section 19): the four NT classes RDBSS forwards, from the create reply --- */

NTSTATUS
SmbcEngineQueryInfo(PSMB2_UPCALL_HEADER Upcall, const SMB2_QUERY_INFO_PARAMS *Params,
                    PUCHAR Buffer, ULONG Capacity, PULONG Returned)
{
    PSMBC_OPEN Open;
    const SMB2_CREATE_RESULT *Info;
    ULONG Length = 0;
    NTSTATUS Status;

    *Returned = 0;
    Status = SmbcOpenEnter(Upcall->Handle, &Open);
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    Info = &Open->Create;
    RtlZeroMemory(Buffer, Capacity);
    if (Params->FileInformationClass == SMB2_FILE_INTERNAL_INFORMATION && !Open->IndexKnown &&
        SmbcOpenLookupIndex(Open, SmbcCommandBudget(Upcall) / 4) != SMBC_STATUS_SUCCESS)
        SmbcLog("smbc: QUERY_INFO handle %I64u: the index is the per-open file id\n", Upcall->Handle);

    switch (Params->FileInformationClass)
    {
    case SMB2_FILE_BASIC_INFORMATION:
    {
        SMBC_FILE_BASIC_INFORMATION Out;

        Length = sizeof(Out);
        if (Length > Capacity)
            break;
        Out.CreationTime = Info->CreationTime;
        Out.LastAccessTime = Info->LastAccessTime;
        Out.LastWriteTime = Info->LastWriteTime;
        Out.ChangeTime = Info->ChangeTime;
        Out.FileAttributes = Info->FileAttributes;
        memcpy(Buffer, &Out, sizeof(Out));
        break;
    }
    case SMB2_FILE_STANDARD_INFORMATION:
    {
        SMBC_FILE_STANDARD_INFORMATION Out;

        Length = sizeof(Out);
        if (Length > Capacity)
            break;
        Out.AllocationSize = Info->AllocationSize;
        Out.EndOfFile = Info->EndOfFile;
        Out.NumberOfLinks = 1;
        Out.DeletePending = 0;
        Out.Directory = Info->IsDirectory;
        memcpy(Buffer, &Out, sizeof(Out));
        break;
    }
    case SMB2_FILE_NETWORK_OPEN_INFORMATION:
    {
        SMBC_FILE_NETWORK_OPEN_INFORMATION Out;

        Length = sizeof(Out);
        if (Length > Capacity)
            break;
        Out.CreationTime = Info->CreationTime;
        Out.LastAccessTime = Info->LastAccessTime;
        Out.LastWriteTime = Info->LastWriteTime;
        Out.ChangeTime = Info->ChangeTime;
        Out.AllocationSize = Info->AllocationSize;
        Out.EndOfFile = Info->EndOfFile;
        Out.FileAttributes = Info->FileAttributes;
        memcpy(Buffer, &Out, sizeof(Out));
        break;
    }
    case SMB2_FILE_INTERNAL_INFORMATION:
    {
        ULONGLONG IndexNumber;   /* FILE_INTERNAL_INFORMATION: the 8-byte index alone */

        Length = sizeof(IndexNumber);
        if (Length > Capacity)
            break;
        IndexNumber = Open->IndexKnown ? Open->IndexNumber : *(PULONGLONG)Open->FileId;
        memcpy(Buffer, &IndexNumber, sizeof(IndexNumber));
        break;
    }
    case SMB2_FILE_ATTRIBUTE_TAG_INFORMATION:
    {
        SMBC_FILE_ATTRIBUTE_TAG_INFORMATION Out;

        Length = sizeof(Out);
        if (Length > Capacity)
            break;
        Out.FileAttributes = Info->FileAttributes;
        Out.ReparseTag = 0;
        memcpy(Buffer, &Out, sizeof(Out));
        break;
    }
    default:
        Status = SMBC_STATUS_NOT_SUPPORTED;
        break;
    }
    SmbcOpenLeave(Open);
    if (Length > Capacity)
        Status = SMBC_STATUS_BUFFER_TOO_SMALL;
    *Returned = Length;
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
    SmbcLog("smbc: QUERY_DIRECTORY handle %I64u class %lu from the queue: %lu bytes, %lu entries%s\n",
            Open->Id, Params->FileInformationClass, Length, Entries,
            (Params->Flags & SL_RETURN_SINGLE_ENTRY) ? ", single" : "");
    return Status;
}

/* one question to the server; the dot entries of its answer are dropped, *Returned is 0 when nothing else came */
static NTSTATUS
SmbcDirAsk(PSMBC_OPEN Open, struct smb2_query_directory_request *Request, DWORD TimeoutMs, PUCHAR Buffer, ULONG Capacity,
           PULONG Returned)
{
    ULONG FirstSize, Entries, Dropped;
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
    *Returned = SmbcDirDropDots(Buffer, Cb.CopyBufferLength, Request->file_information_class, &Dropped);
    return SMBC_STATUS_SUCCESS;
}

NTSTATUS
SmbcEngineQueryDirectory(PSMB2_UPCALL_HEADER Upcall, const SMB2_QUERY_DIRECTORY_PARAMS *Params, PUCHAR Buffer,
                         ULONG Capacity, PULONG Returned)
{
    struct smb2_query_directory_request Request;
    ULONG FirstSize, Entries, Attempt;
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
    /* an answer of nothing but "." and "..": the server's cursor is past them, it is asked again */
    for (Attempt = 0; Attempt < 32 && Status == SMBC_STATUS_SUCCESS && *Returned == 0; Attempt++)
    {
        Status = SmbcDirAsk(Open, &Request, SmbcCommandBudget(Upcall), Buffer, Capacity, Returned);
        Request.flags &= ~SMB2_RESTART_SCANS;
    }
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
    SmbcLog("smbc: QUERY_DIRECTORY handle %I64u class %lu filter '%s' flags %02lX -> %08lX, %lu bytes\n", Upcall->Handle,
            Params->FileInformationClass, Filter, Params->Flags, (ULONG)Status, *Returned);
    free(Filter);
    return Status;
}
