/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The SMB operations behind the upcalls: sessions, opens, the
 *              libsmb2 event loop, the ring of the last upcalls
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * One libsmb2 context per (server, logon LUID) (A5.5): the CONNECT upcall builds it
 * (TCP, NEGOTIATE, SESSION_SETUP with signing required), every share is a tree id
 * on it, connected lazily by the first CREATE that names it (A2: tree connects are
 * tree ids on the session's one connection). Each operation runs the context's
 * event loop on the worker thread until the command's callback (libsmb2 is one
 * thread per context, so the session's lock serializes the workers). The raw async
 * API carries the NT parameters 1:1 (A2) and reports the SMB2 NTSTATUS, which the
 * completion passes through unchanged (A2.5); the local failures are mapped here.
 * Design: M1a-channel-design.md, sections 15 to 19.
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

#include "smbc.h"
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

static CRITICAL_SECTION g_SessionsLock;   /* the session table and the connect sequence */
static SMBC_SESSION g_Sessions[SMBC_MAX_SESSIONS];
static CRITICAL_SECTION g_OpensLock;      /* the open table */
static SMBC_OPEN g_Opens[SMBC_MAX_OPENS];
static ULONGLONG g_NextSession = 1;
static ULONGLONG g_NextHandle = 1;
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

/* ---- the sessions and the opens ----------------------------------------------------------------- */

static PSMBC_SESSION
SmbcFindSessionLocked(PCWSTR Server, const LUID *LogonId)
{
    ULONG i;

    for (i = 0; i < SMBC_MAX_SESSIONS; i++)
        if (g_Sessions[i].InUse && g_Sessions[i].LogonId.LowPart == LogonId->LowPart &&
            g_Sessions[i].LogonId.HighPart == LogonId->HighPart &&
            _wcsicmp(g_Sessions[i].Server, Server) == 0)
            return &g_Sessions[i];
    return NULL;
}

static PSMBC_SESSION
SmbcSessionById(ULONGLONG Id)
{
    ULONG i;
    PSMBC_SESSION Session = NULL;

    EnterCriticalSection(&g_SessionsLock);
    for (i = 0; i < SMBC_MAX_SESSIONS; i++)
        if (g_Sessions[i].InUse && g_Sessions[i].Id == Id)
        {
            Session = &g_Sessions[i];
            break;
        }
    LeaveCriticalSection(&g_SessionsLock);
    return Session;
}

static PSMBC_OPEN
SmbcOpenById(ULONGLONG Id)
{
    ULONG i;
    PSMBC_OPEN Open = NULL;

    EnterCriticalSection(&g_OpensLock);
    for (i = 0; i < SMBC_MAX_OPENS; i++)
        if (g_Opens[i].InUse && g_Opens[i].Id == Id)
        {
            Open = &g_Opens[i];
            break;
        }
    LeaveCriticalSection(&g_OpensLock);
    return Open;
}

static PSMBC_OPEN
SmbcOpenAlloc(PSMBC_SESSION Session, const UCHAR *FileId, UINT32 TreeId, BOOL IsDirectory)
{
    ULONG i;
    PSMBC_OPEN Open = NULL;

    EnterCriticalSection(&g_OpensLock);
    for (i = 0; i < SMBC_MAX_OPENS; i++)
        if (!g_Opens[i].InUse)
        {
            Open = &g_Opens[i];
            Open->InUse = TRUE;
            Open->Id = g_NextHandle++;
            Open->SessionId = Session->Id;
            Open->TreeId = TreeId;
            memcpy(Open->FileId, FileId, 16);
            Open->IsDirectory = IsDirectory;
            Open->DirQueue = NULL;
            Open->DirQueueLength = 0;
            break;
        }
    LeaveCriticalSection(&g_OpensLock);
    return Open;
}

/* ---- UTF-16 (the record's strings, not terminated) and UTF-8 (libsmb2's names) -------------------- */

static BOOL
SmbcUnicodeToUtf8(const WCHAR *Src, ULONG Bytes, char *Dst, ULONG DstSize)
{
    int Length;

    if (Bytes > DstSize * 3)
        return FALSE;
    if (Bytes == 0)
    {
        Dst[0] = 0; /* the share root: an empty path is a valid create name */
        return TRUE;
    }
    Length = WideCharToMultiByte(CP_UTF8, 0, Src, Bytes / sizeof(WCHAR), Dst, DstSize - 1, NULL, NULL);
    if (Length <= 0)
        return FALSE;
    Dst[Length] = 0;
    return TRUE;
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

/* ---- the libsmb2 event loop ---------------------------------------------------------------------- */

typedef struct _SMBC_CB {
    int Done;
    int Status;
    void *Data;
    PVOID Copy;        /* the callback copies the reply here: the library frees it when the callback returns */
    ULONG CopySize;
    PUCHAR CopyBuffer; /* and, for QUERY_DIRECTORY, the reply's buffer */
    ULONG CopyBufferCapacity;
    ULONG CopyBufferLength;
} SMBC_CB, *PSMBC_CB;

static void
SmbcLibCallback(struct smb2_context *Ctx, int Status, void *CommandData, void *PrivateData)
{
    PSMBC_CB Cb = PrivateData;

    UNREFERENCED_PARAMETER(Ctx);
    Cb->Status = Status;
    Cb->Data = CommandData;
    /* the reply (a PDU payload, libsmb2.c: smb2_free_pdu after the callback) is read after the
     * wait, so it is taken here while it is valid; a reply that points into the payload
     * (QUERY_DIRECTORY) has its data copied as well */
    if (Cb->Copy != NULL && CommandData != NULL)
    {
        memcpy(Cb->Copy, CommandData, Cb->CopySize);
        if (Cb->CopyBuffer != NULL)
        {
            struct smb2_query_directory_reply *Reply = CommandData;

            Cb->CopyBufferLength = Reply->output_buffer_length;
            if (Cb->CopyBufferLength > Cb->CopyBufferCapacity)
                Cb->CopyBufferLength = Cb->CopyBufferCapacity;
            if (Reply->output_buffer != NULL && Cb->CopyBufferLength != 0)
                memcpy(Cb->CopyBuffer, Reply->output_buffer, Cb->CopyBufferLength);
            else
                Cb->CopyBufferLength = 0;
        }
    }
    Cb->Done = 1;
}

/* A2.5: the library's NT status unchanged; a local failure (a negative errno) by cause */
static NTSTATUS
SmbcStatusFromLib(PSMBC_SESSION Session, int Status)
{
    int Error;

    if (Status == 0)
        return SMBC_STATUS_SUCCESS;
    /* The raw command callbacks report an NTSTATUS in their int, so 0xC00000B5 arrives as a
     * negative number of large magnitude; only small negatives are errnos (the connect path) */
    if (Status < -4096 || Status > 0)
        return (NTSTATUS)Status;
    Error = smb2_get_nterror(Session->Ctx);
    if (Error != 0 && Error != SMB2_STATUS_SUCCESS)
        return (NTSTATUS)Error;
    Error = -Status;
    /* libsmb2's Windows port reports the socket errors as ETIMEDOUT/ECONNREFUSED (compat.h:90,94) */
    if (Error == ETIMEDOUT || Error == WSAETIMEDOUT)
        return SMBC_STATUS_IO_TIMEOUT;
    if (Error == ECONNREFUSED || Error == WSAECONNREFUSED)
        return SMBC_STATUS_CONNECTION_REFUSED;
    if (Error == EHOSTUNREACH || Error == ENETUNREACH || Error == ENETDOWN)
        return SMBC_STATUS_NETWORK_UNREACHABLE;
    if (Error == EACCES || Error == EPERM)
        return SMBC_STATUS_ACCESS_DENIED;
    if (Error == ENOMEM)
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    if (Error == ENOENT)
        return SMBC_STATUS_OBJECT_NAME_NOT_FOUND;
    if (Error == EINVAL)
        return SMBC_STATUS_INVALID_PARAMETER;
    if (Error == ENOSYS || Error == EOPNOTSUPP)
        return SMBC_STATUS_NOT_SUPPORTED;
    if (Error == ENOTCONN || Error == EIO)
        return SMBC_STATUS_CONNECTION_DISCONNECTED;
    SmbcLog("smbc: unmapped library failure %d (nterror %08lX): %s\n", Error,
            (ULONG)smb2_get_nterror(Session->Ctx), smb2_get_error(Session->Ctx));
    return SMBC_STATUS_UNSUCCESSFUL;
}

/* run the context's loop until the callback; a negative errno on a local failure.
 * The fds come from smb2_get_fds with the connect fallback, as the in-tree consumer does
 * (smb-session.c:146-173): while the TCP connection is in flight smb2_get_fd is not valid yet. */
static int
SmbcLibWait(PSMBC_SESSION Session, PSMBC_CB Cb, DWORD TimeoutMs)
{
    ULONGLONG Deadline = GetTickCount64() + TimeoutMs;

    while (!Cb->Done)
    {
        const t_socket *Sockets;
        WSAPOLLFD PollFds[8];
        size_t Count = 0, i;
        int Fallback = -1, Wait, Ready;
        ULONGLONG Now = GetTickCount64();

        if (Now >= Deadline)
            return WSAETIMEDOUT;
        Sockets = smb2_get_fds(Session->Ctx, &Count, &Fallback);
        if (Count == 0 || Count > ARRAYSIZE(PollFds))
        {
            SmbcLog("smbc: wait: %u sockets to poll (%s)\n", (ULONG)Count, smb2_get_error(Session->Ctx));
            return EIO;
        }
        for (i = 0; i < Count; i++)
        {
            PollFds[i].fd = Sockets[i];
            PollFds[i].events = (short)smb2_which_events(Session->Ctx);
            PollFds[i].revents = 0;
        }
        /* the library's command timeout wants to be serviced at least every second */
        Wait = (int)(Deadline - Now);
        if (Wait > 1000)
            Wait = 1000;
        if (Fallback >= 0 && Fallback < Wait)
            Wait = Fallback;
        Ready = WSAPoll(PollFds, (ULONG)Count, Wait);
        if (Ready == SOCKET_ERROR)
            return -WSAGetLastError(); /* a negative errno, as the library reports local failures */
        if (Ready == 0 && Wait == Fallback)
        {
            /* the connect step's own timeout: try the next address */
            if (smb2_service_fd(Session->Ctx, INVALID_SOCKET, 0) < 0 && !Cb->Done)
                return EIO;
        }
        else if (Ready == 0)
        {
            /* an idle tick: the library's command timeouts only advance when it is serviced */
            if (smb2_service_fd(Session->Ctx, PollFds[0].fd, 0) < 0 && !Cb->Done)
                return EIO;
        }
        else
        {
            for (i = 0; i < Count; i++)
            {
                if (PollFds[i].revents == 0)
                    continue;
                if (smb2_service_fd(Session->Ctx, PollFds[i].fd, PollFds[i].revents) < 0 && !Cb->Done)
                    return EIO;
                break; /* servicing one socket can replace the other pending ones */
            }
        }
    }
    return Cb->Status;
}

/* the one library call pattern: issue, queue, wait, map */
static NTSTATUS
SmbcLibCommand(PSMBC_SESSION Session, struct smb2_pdu *Pdu, PSMBC_CB Cb, DWORD TimeoutMs)
{
    int Status;

    if (Pdu == NULL)
    {
        SmbcLog("smbc: command refused: %s\n", smb2_get_error(Session->Ctx));
        return SmbcStatusFromLib(Session, -ENOMEM);
    }
    smb2_queue_pdu(Session->Ctx, Pdu);
    Status = SmbcLibWait(Session, Cb, TimeoutMs);
    if (Status == WSAETIMEDOUT)
        return SMBC_STATUS_IO_TIMEOUT;
    if (Status == EIO)
        return SMBC_STATUS_CONNECTION_DISCONNECTED;
    return SmbcStatusFromLib(Session, Status);
}

/* a LOCK's command (round 4b, item e): queued like every command, but waited without the session's
 * lock (SmbcLibNotifyWait), so the UNLOCK upcall of another handle runs and answers the server while
 * this lock is pending; the caller holds Session->Lock and holds it again when this returns */
int SmbcLibNotifyWait(PSMBC_SESSION Session, PSMBC_CB Cb, DWORD TimeoutMs);

static NTSTATUS
SmbcLibLockWait(PSMBC_SESSION Session, struct smb2_pdu *Pdu, PSMBC_CB Cb, DWORD TimeoutMs)
{
    int Status;

    if (Pdu == NULL)
    {
        SmbcLog("smbc: command refused: %s\n", smb2_get_error(Session->Ctx));
        return SmbcStatusFromLib(Session, -ENOMEM);
    }
    smb2_queue_pdu(Session->Ctx, Pdu);
    LeaveCriticalSection(&Session->Lock);
    Status = SmbcLibNotifyWait(Session, Cb, TimeoutMs);
    EnterCriticalSection(&Session->Lock);
    if (Status == WSAETIMEDOUT)
        return SMBC_STATUS_IO_TIMEOUT;
    if (Status == EIO)
        return SMBC_STATUS_CONNECTION_DISCONNECTED;
    return SmbcStatusFromLib(Session, Status);
}

/* One service tick of the session's context: its sockets polled for zero ms, what is ready serviced.
 * The caller holds Session->Lock (the context is one thread at a time). */
static int
SmbcLibService(PSMBC_SESSION Session)
{
    const t_socket *Sockets;
    WSAPOLLFD PollFds[8];
    size_t Count = 0, i;
    int Fallback = -1, Ready;

    Sockets = smb2_get_fds(Session->Ctx, &Count, &Fallback);
    if (Count == 0 || Count > ARRAYSIZE(PollFds))
        return EIO;
    for (i = 0; i < Count; i++)
    {
        PollFds[i].fd = Sockets[i];
        PollFds[i].events = (short)smb2_which_events(Session->Ctx);
        PollFds[i].revents = 0;
    }
    Ready = WSAPoll(PollFds, (ULONG)Count, 0);
    if (Ready == SOCKET_ERROR)
        return -WSAGetLastError();
    if (Ready == 0)
        return smb2_service_fd(Session->Ctx, PollFds[0].fd, 0) < 0 ? EIO : 0;   /* the timeouts advance */
    for (i = 0; i < Count; i++)
    {
        if (PollFds[i].revents == 0)
            continue;
        if (smb2_service_fd(Session->Ctx, PollFds[i].fd, PollFds[i].revents) < 0)
            return EIO;
        break;
    }
    return 0;
}

/* The wait of a CHANGE_NOTIFY (round 4, item 5): the command is queued and the session's lock is free,
 * so the session's other upcalls run while the server holds the notify; this thread ticks the context
 * when nobody else does (another upcall's wait services it too, and the callback then sets Cb->Done).
 * WSAETIMEDOUT when nothing came in TimeoutMs: the command stays with the library and the callback's
 * memory stays valid until the caller marks it abandoned, under the lock, after this returns. */
int
SmbcLibNotifyWait(PSMBC_SESSION Session, PSMBC_CB Cb, DWORD TimeoutMs)
{
    ULONGLONG Deadline = GetTickCount64() + TimeoutMs;
    int Serviced;

    while (!Cb->Done && GetTickCount64() < Deadline)
    {
        if (TryEnterCriticalSection(&Session->Lock))
        {
            Serviced = SmbcLibService(Session);
            LeaveCriticalSection(&Session->Lock);
            if (Serviced < 0 && !Cb->Done)
                return Serviced;
        }
        if (!Cb->Done)
            Sleep(20);
    }
    return Cb->Done ? Cb->Status : WSAETIMEDOUT;
}

/* ---- CONNECT (design section 15) ---------------------------------------------------------------- */

BOOL
SmbcEngineStart(VOID)
{
    WSADATA WsaData;
    WCHAR WindowsDirectory[MAX_PATH];
    CHAR Path[MAX_PATH + 32];

    InitializeCriticalSection(&g_SessionsLock);
    InitializeCriticalSection(&g_OpensLock);
    InitializeCriticalSection(&g_RingLock);
    RtlZeroMemory(g_Sessions, sizeof(g_Sessions));
    RtlZeroMemory(g_Opens, sizeof(g_Opens));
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
    ULONG i;

    EnterCriticalSection(&g_SessionsLock);
    for (i = 0; i < SMBC_MAX_SESSIONS; i++)
        if (g_Sessions[i].InUse)
        {
            smb2_destroy_context(g_Sessions[i].Ctx);
            g_Sessions[i].Ctx = NULL;
            g_Sessions[i].InUse = FALSE;
        }
    LeaveCriticalSection(&g_SessionsLock);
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
    CHAR Utf8[SMBC_MAX_NAME * 3 + 1];
    PSMBC_SESSION Session = NULL;
    SMBC_CB Cb;
    NTSTATUS Status;
    ULONG i;
    int Length;
    DWORD Started = GetTickCount();
    SMBC_RESOLVE Resolve;

    RtlZeroMemory(Result, sizeof(SMB2_CONNECT_RESULT));
    if (!SmbcRecordString(Upcall, &Upcall->Server, Server, ARRAYSIZE(Server)) || Server[0] == 0)
        return SMBC_STATUS_INVALID_PARAMETER;
    SmbcResolveServerBegin(Server, &Resolve);
    /* the resolve's share of the connect chain (DELAY.md): asked in the background, joined before the logon */
    SmbcLog("smbc: connect %S: %s after %lu ms (upcall budget %lu ms)\n", Server,
            Resolve.Way == SMBC_RESOLVE_CACHED ? "the known-servers cache has an address" :
            Resolve.Way == SMBC_RESOLVE_ASKING ? "LLMNR asked in the background" :
            "nothing to ask, an address or a dotted name", GetTickCount() - Started, Upcall->TimeoutMs);

    /* the whole connect sequence under the table lock: one context per (server, LUID) */
    EnterCriticalSection(&g_SessionsLock);
    Session = SmbcFindSessionLocked(Server, &Upcall->LogonId);
    if (Session != NULL)
    {
        /* a live session for this server and logon session: the same account reuses it, other
         * credentials offered now are refused (ERROR_SESSION_CREDENTIAL_CONFLICT through the caller) */
        if (SmbcCredsSessionConflict(Upcall, Session))
        {
            SmbcLog("smbc: CONNECT %S luid %08lX.%08lX: other credentials for a live session, refused\n", Server,
                    Upcall->LogonId.HighPart, Upcall->LogonId.LowPart);
            LeaveCriticalSection(&g_SessionsLock);
            SmbcResolveServerEnd(&Resolve, 0, Server);
            return SMBC_STATUS_NETWORK_CREDENTIAL_CONFLICT;
        }
        Result->Session = Session->Id;
        Result->MaxReadSize = Session->MaxReadSize;
        LeaveCriticalSection(&g_SessionsLock);
        SmbcResolveServerEnd(&Resolve, 0, Server);
        return SMBC_STATUS_SUCCESS;
    }
    for (i = 0; i < SMBC_MAX_SESSIONS && Session == NULL; i++)
        if (!g_Sessions[i].InUse)
            Session = &g_Sessions[i];
    if (Session == NULL)
    {
        LeaveCriticalSection(&g_SessionsLock);
        SmbcResolveServerEnd(&Resolve, 0, Server);
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(Session, sizeof(SMBC_SESSION));
    InitializeCriticalSection(&Session->Lock);
    wcscpy(Session->Server, Server);
    Session->LogonId = Upcall->LogonId;
    Session->Ctx = smb2_init_context();
    if (Session->Ctx == NULL)
    {
        LeaveCriticalSection(&g_SessionsLock);
        SmbcResolveServerEnd(&Resolve, 0, Server);
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    }
    smb2_set_sign(Session->Ctx, 1);          /* signing required (B1 policy) unless a switch of the server's says otherwise */
    smb2_set_timeout(Session->Ctx, 30);
    smb2_set_workstation(Session->Ctx, "LiberNT");

    RtlZeroMemory(&Cb, sizeof(Cb));
    Length = WideCharToMultiByte(CP_UTF8, 0, Server, -1, Utf8, sizeof(Utf8) - 1, NULL, NULL);
    Utf8[Length > 0 ? Length : 0] = 0;
    /* The public smb2_connect_async is TCP and NEGOTIATE only (socket.c); the session —
     * SESSION_SETUP with the account, the signing key, the credits — is built by
     * smb2_connect_share_async (libsmb2.c:1442-1528), which also tree-connects a share. IPC$ is
     * the share every server has; the shares the driver names are tree connects on this session. */
    /* lane C: the store, the policy and the prompt decide who logs on; the logon and its wait run inside */
    Length = SmbcCredsConnect(Upcall, Session, Utf8, SmbcLibCallback, &Cb, &Resolve);
    Status = Length < 0 ? SmbcStatusFromLib(Session, Length) : SMBC_STATUS_SUCCESS;
    if (Status != SMBC_STATUS_SUCCESS)
    {
        SmbcLog("smbc: CONNECT %S luid %08lX.%08lX failed %08lX: %s\n", Server,
                Upcall->LogonId.HighPart, Upcall->LogonId.LowPart, (ULONG)Status,
                smb2_get_error(Session->Ctx));
        smb2_destroy_context(Session->Ctx);
        LeaveCriticalSection(&g_SessionsLock);
        return Status;
    }

    Session->InUse = TRUE;
    Session->Id = g_NextSession++;
    Session->MaxReadSize = smb2_get_max_read_size(Session->Ctx);
    Result->Session = Session->Id;
    Result->MaxReadSize = Session->MaxReadSize;
    SmbcLog("smbc: CONNECT %S luid %08lX.%08lX session %I64u max read %lu\n", Server,
            Upcall->LogonId.HighPart, Upcall->LogonId.LowPart, Session->Id, Session->MaxReadSize);
    LeaveCriticalSection(&g_SessionsLock);
    return SMBC_STATUS_SUCCESS;
}

/* ---- the shares: tree ids on the session (A2) ---------------------------------------------------- */

/* "\\\\server\\share" in UTF-16 as the TREE_CONNECT request names it (libsmb2.c:1095-1097) */
static NTSTATUS
SmbcConnectTree(PSMBC_SESSION Session, PCWSTR Share, PUINT32 TreeId)
{
    WCHAR Unc[2 * SMBC_MAX_NAME + 5];
    struct smb2_tree_connect_request Request;
    struct smb2_pdu *Pdu;
    SMBC_CB Cb;
    NTSTATUS Status;
    ULONG Index;
    UINT32 Tree;

    for (Index = 0; Index < Session->TreeCount; Index++)
        if (_wcsicmp(Session->Trees[Index].Share, Share) == 0)
        {
            *TreeId = Session->Trees[Index].TreeId;
            return SMBC_STATUS_SUCCESS;
        }
    if (Session->TreeCount >= SMBC_MAX_TREES)
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;

    _snwprintf(Unc, ARRAYSIZE(Unc) - 1, L"\\\\%s\\%s", Session->Server, Share);
    Unc[ARRAYSIZE(Unc) - 1] = 0;
    RtlZeroMemory(&Request, sizeof(Request));
    Request.path_length = (USHORT)(wcslen(Unc) * sizeof(WCHAR));
    Request.path = (uint16_t *)(void *)Unc;
    RtlZeroMemory(&Cb, sizeof(Cb));
    Pdu = smb2_cmd_tree_connect_async(Session->Ctx, &Request, SmbcLibCallback, &Cb);
    Status = SmbcLibCommand(Session, Pdu, &Cb, SMB2_RDR_CONNECT_BUDGET_MS + SMB2_RDR_COMMAND_BUDGET_MS);
    if (Status != SMBC_STATUS_SUCCESS)
    {
        SmbcLog("smbc: TREE_CONNECT %S failed %08lX: %s\n", Unc, (ULONG)Status, smb2_get_error(Session->Ctx));
        return Status;
    }
    /* the reply registered the tree (smb2-cmd-tree-connect.c:223); learn its id and keep it */
    Tree = 0;
    if (smb2_get_tree_id_for_pdu(Session->Ctx, NULL, &Tree) < 0)
        return SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    wcsncpy(Session->Trees[Session->TreeCount].Share, Share, SMBC_MAX_NAME);
    Session->Trees[Session->TreeCount].Share[SMBC_MAX_NAME] = 0;
    Session->Trees[Session->TreeCount].TreeId = Tree;
    *TreeId = Tree;
    Session->TreeCount++;
    SmbcLog("smbc: TREE_CONNECT %S tree %lu\n", Unc, *TreeId);
    return SMBC_STATUS_SUCCESS;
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

NTSTATUS
SmbcEngineCreate(PSMB2_UPCALL_HEADER Upcall, const SMB2_CREATE_PARAMS *Params,
                 PSMB2_CREATE_RESULT Result)
{
    WCHAR Share[SMBC_MAX_NAME + 1], Path[1024];
    CHAR Utf8[3072];
    PSMBC_SESSION Session;
    PSMBC_OPEN Open;
    struct smb2_create_request Request;
    struct smb2_create_reply ReplyStorage, *Reply;
    struct smb2_pdu *Pdu;
    SMBC_CB Cb;
    NTSTATUS Status;
    UINT32 TreeId;
    BOOL IsDirectory;

    RtlZeroMemory(Result, sizeof(SMB2_CREATE_RESULT));
    Session = SmbcSessionById(Upcall->Session);
    if (Session == NULL)
        return SMBC_STATUS_CONNECTION_DISCONNECTED;
    if ((Status = SmbcLinkEnsureConnected(Upcall, Session)) != SMBC_STATUS_SUCCESS) /* lane C: a dropped link reconnects here, under its back-off */
        return Status;
    if (!SmbcRecordString(Upcall, &Upcall->Share, Share, ARRAYSIZE(Share)) ||
        !SmbcRecordString(Upcall, &Upcall->Path, Path, ARRAYSIZE(Path)) ||
        !SmbcUnicodeToUtf8(Path, (ULONG)(wcslen(Path) * sizeof(WCHAR)), Utf8, sizeof(Utf8)))
        return SMBC_STATUS_INVALID_PARAMETER;
    if (Params->EaLength != 0)
        return SMBC_STATUS_NOT_SUPPORTED; /* no EAs this round */

    EnterCriticalSection(&Session->Lock);
    Status = SmbcConnectTree(Session, Share, &TreeId);
    if (Status != SMBC_STATUS_SUCCESS)
        goto out;

    if (smb2_select_tree_id(Session->Ctx, TreeId) < 0)
    {
        Status = SMBC_STATUS_INVALID_NETWORK_RESPONSE;
        goto out;
    }
    RtlZeroMemory(&Request, sizeof(Request));
    Request.requested_oplock_level = SMB2_OPLOCK_LEVEL_NONE; /* no leases or oplocks (A2) */
    Request.impersonation_level = Params->ImpersonationLevel;
    Request.desired_access = Params->DesiredAccess;
    Request.file_attributes = Params->FileAttributes;
    Request.share_access = Params->ShareAccess;
    Request.create_disposition = Params->CreateDisposition;
    Request.create_options = Params->CreateOptions;
    Request.name = Utf8;
    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.Copy = &ReplyStorage;
    Cb.CopySize = sizeof(ReplyStorage);
    Pdu = smb2_cmd_create_async(Session->Ctx, &Request, SmbcLibCallback, &Cb);
    Status = SmbcLibCommand(Session, Pdu, &Cb, Upcall->TimeoutMs ? Upcall->TimeoutMs : SMB2_RDR_BUDGET_MS);
    if (Status != SMBC_STATUS_SUCCESS)
    {
        SmbcLinkCommandFailed(Session, Status); /* lane C: a timeout or a disconnect marks the server down */
        /* the NT create parameters in full: a refused create is told apart by them (a directory
         * create that arrives as FILE_OPEN is a follow-up open, design note 28.4) */
        SmbcLog("smbc: CREATE \\%S\\%S access %08lX disposition %lu options %08lX share %lu attrs %08lX "
                "impersonation %lu failed %08lX: %s\n",
                Session->Server, Path, Params->DesiredAccess, Params->CreateDisposition, Params->CreateOptions,
                Params->ShareAccess, Params->FileAttributes, Params->ImpersonationLevel, (ULONG)Status,
                smb2_get_error(Session->Ctx));
        goto out;
    }
    Reply = &ReplyStorage;
    IsDirectory = (Reply->file_attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
                  (Params->CreateOptions & FILE_DIRECTORY_FILE) != 0;
    Open = SmbcOpenAlloc(Session, Reply->file_id, TreeId, IsDirectory);
    if (Open == NULL)
    {
        Status = SMBC_STATUS_INSUFFICIENT_RESOURCES;
        goto out;
    }
    Result->Session = Session->Id;
    Result->Handle = Open->Id;
    Result->CreateAction = SmbcNtCreateAction(Reply->create_action);
    Result->FileAttributes = Reply->file_attributes;
    Result->CreationTime.QuadPart = (LONGLONG)Reply->creation_time;
    Result->LastAccessTime.QuadPart = (LONGLONG)Reply->last_access_time;
    Result->LastWriteTime.QuadPart = (LONGLONG)Reply->last_write_time;
    Result->ChangeTime.QuadPart = (LONGLONG)Reply->change_time;
    Result->AllocationSize.QuadPart = (LONGLONG)Reply->allocation_size;
    Result->EndOfFile.QuadPart = (LONGLONG)Reply->end_of_file;
    memcpy(Result->FileId, Reply->file_id, 16);
    Result->IsDirectory = IsDirectory ? 1 : 0;
    Open->Create = *Result;
    lstrcpynA(Open->Path, Utf8, sizeof(Open->Path));
    Open->IndexKnown = FALSE;
    SmbcLog("smbc: CREATE \\%S\\%S handle %I64u action %s attrs %08lX size %I64d%s\n", Session->Server, Path,
            Open->Id, SmbcCreateActionName(Result->CreateAction), Reply->file_attributes,
            Result->EndOfFile.QuadPart, IsDirectory ? " directory" : "");

out:
    LeaveCriticalSection(&Session->Lock);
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

NTSTATUS
SmbcEngineClose(PSMB2_UPCALL_HEADER Upcall)
{
    PSMBC_OPEN Open;
    PSMBC_SESSION Session;
    struct smb2_close_request Request;
    struct smb2_pdu *Pdu;
    SMBC_CB Cb;
    NTSTATUS Status;

    Open = SmbcOpenById(Upcall->Handle);
    Session = SmbcSessionById(Upcall->Session);
    if (Open == NULL || Session == NULL)
        return SMBC_STATUS_SUCCESS; /* gone with a lost session: nothing to close */
    EnterCriticalSection(&Session->Lock);
    RtlZeroMemory(&Request, sizeof(Request));
    memcpy(Request.file_id, Open->FileId, 16);
    RtlZeroMemory(&Cb, sizeof(Cb));
    if (smb2_select_tree_id(Session->Ctx, Open->TreeId) == 0)
    {
        Pdu = smb2_cmd_close_async(Session->Ctx, &Request, SmbcLibCallback, &Cb);
        Status = SmbcLibCommand(Session, Pdu, &Cb, Upcall->TimeoutMs ? Upcall->TimeoutMs : SMB2_RDR_BUDGET_MS);
    }
    else
        Status = SMBC_STATUS_SUCCESS;
    if (Status != SMBC_STATUS_SUCCESS)
        SmbcLog("smbc: CLOSE handle %I64u failed %08lX\n", Upcall->Handle, (ULONG)Status);
    else
        SmbcLog("smbc: CLOSE handle %I64u\n", Upcall->Handle);
    LeaveCriticalSection(&Session->Lock);
    SmbcDirQueueFree(Open);
    Open->InUse = FALSE;
    return Status;
}

/* ---- READ (design section 18) -------------------------------------------------------------------- */

NTSTATUS
SmbcEngineRead(PSMB2_UPCALL_HEADER Upcall, const SMB2_READ_PARAMS *Params,
               PUCHAR Buffer, ULONG Capacity, PULONG Returned)
{
    PSMBC_OPEN Open;
    PSMBC_SESSION Session;
    struct smb2_read_request Request;
    struct smb2_read_reply ReplyStorage, *Reply;
    struct smb2_pdu *Pdu;
    SMBC_CB Cb;
    NTSTATUS Status;

    *Returned = 0;
    Open = SmbcOpenById(Upcall->Handle);
    Session = SmbcSessionById(Upcall->Session);
    if (Open == NULL || Session == NULL)
        return SMBC_STATUS_FILE_CLOSED;
    if ((Status = SmbcLinkCheckOpen(Session, Open->TreeId)) != SMBC_STATUS_SUCCESS) /* lane C: an open of a dropped connection */
        return Status;
    if (Params->Length > Capacity)
        return SMBC_STATUS_INVALID_PARAMETER;
    if (SmbcReadAheadServe(Upcall, Open, Session, Params, Buffer, Capacity, Returned)) /* INTEGRATION HOOK (lane F): TRUE = served from the window */
        return SMBC_STATUS_SUCCESS;
    EnterCriticalSection(&Session->Lock);
    RtlZeroMemory(&Request, sizeof(Request));
    Request.length = Params->Length;
    Request.offset = Params->ByteOffset.QuadPart;
    Request.buf = Buffer;
    memcpy(Request.file_id, Open->FileId, 16);
    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.Copy = &ReplyStorage;
    Cb.CopySize = sizeof(ReplyStorage);
    if (smb2_select_tree_id(Session->Ctx, Open->TreeId) == 0)
    {
        Pdu = smb2_cmd_read_async(Session->Ctx, &Request, SmbcLibCallback, &Cb);
        Status = SmbcLibCommand(Session, Pdu, &Cb, Upcall->TimeoutMs ? Upcall->TimeoutMs : SMB2_RDR_BUDGET_MS);
    }
    else
        Status = SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    if (Status == SMBC_STATUS_SUCCESS)
    {
        Reply = &ReplyStorage;
        *Returned = Reply->data_length;
        if (*Returned > Params->Length)
            *Returned = Params->Length;
    }
    else if (Status == SMBC_STATUS_END_OF_FILE)
        Status = SMBC_STATUS_SUCCESS; /* a read at the end of the file: no bytes */
    else
    {
        SmbcLinkCommandFailed(Session, Status); /* lane C: a timeout or a disconnect marks the server down */
        SmbcLog("smbc: READ handle %I64u offset %I64d length %lu failed %08lX\n", Upcall->Handle,
                Params->ByteOffset.QuadPart, Params->Length, (ULONG)Status);
    }
    LeaveCriticalSection(&Session->Lock);
    return Status;
}

/* ---- QUERY_INFO FileInternalInformation (round 4c): the parent directory entry's file id ---------------
 * The server's file id is per open (Samba gives two opens of a file two ids), so it is no file index. The
 * index Windows reports is the one the directory listing carries for the entry: the parent is opened, asked
 * for the leaf's name, closed again, and the answer is kept per open. A failed lookup keeps the per-open id
 * (the caller is told by the log). The session's lock is held throughout, as for a directory listing. */
static int
SmbcOpenIndexNameMatch(const USHORT *Name, unsigned int NameChars, const USHORT *Leaf, unsigned int LeafChars)
{
    return NameChars == LeafChars && _wcsnicmp((const WCHAR *)Name, (const WCHAR *)Leaf, (int)NameChars) == 0;
}

static NTSTATUS
SmbcOpenLookupIndex(PSMBC_OPEN Open, PSMBC_SESSION Session)
{
#define INDEX_REPLY_BYTES 1024
    struct smb2_create_request Create;
    struct smb2_create_reply CreateReply;
    struct smb2_query_directory_request Query;
    struct smb2_query_directory_reply QueryReply;
    struct smb2_close_request Close;
    struct smb2_pdu *Pdu;
    SMBC_CB Cb;
    PUCHAR Entries = NULL;
    CHAR Parent[1024];
    WCHAR LeafW[512];
    const char *Leaf, *Slash;
    ULONG Length, Returned;
    ULONGLONG Found = 0;
    BOOL IndexFound = FALSE;
    NTSTATUS Status;

    Slash = strrchr(Open->Path, '\\');
    if (Slash == NULL)
    {
        Parent[0] = 0;
        Leaf = Open->Path;
    }
    else
    {
        Length = (ULONG)(Slash - Open->Path);
        if (Length >= sizeof(Parent))
            return SMBC_STATUS_INVALID_PARAMETER;
        memcpy(Parent, Open->Path, Length);
        Parent[Length] = 0;
        Leaf = Slash + 1;
    }
    if (*Leaf == 0)
        return SMBC_STATUS_NOT_SUPPORTED;   /* the share root has no entry to ask for */

    RtlZeroMemory(&Create, sizeof(Create));
    Create.requested_oplock_level = SMB2_OPLOCK_LEVEL_NONE;
    Create.impersonation_level = 2;   /* SecurityImpersonation, what the redirector asks for */
    Create.desired_access = FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES;
    Create.share_access = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    Create.create_disposition = SMB2_FILE_OPEN;
    Create.create_options = SMB2_FILE_DIRECTORY_FILE;
    Create.name = Parent;
    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.Copy = &CreateReply;
    Cb.CopySize = sizeof(CreateReply);
    if (smb2_select_tree_id(Session->Ctx, Open->TreeId) < 0)
        return SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    Pdu = smb2_cmd_create_async(Session->Ctx, &Create, SmbcLibCallback, &Cb);
    Status = SmbcLibCommand(Session, Pdu, &Cb, SMB2_RDR_BUDGET_MS);
    if (Status != SMBC_STATUS_SUCCESS)
    {
        SmbcLog("smbc: INDEX handle %I64u: the parent '%s' did not open: %08lX\n", Open->Id, Parent, (ULONG)Status);
        return Status;
    }

    Entries = malloc(INDEX_REPLY_BYTES);
    if (Entries == NULL)
    {
        Status = SMBC_STATUS_INSUFFICIENT_RESOURCES;
        goto out;
    }
    RtlZeroMemory(Entries, INDEX_REPLY_BYTES);
    RtlZeroMemory(&Query, sizeof(Query));
    Query.file_information_class = SMB2_FILE_ID_FULL_DIRECTORY_INFORMATION;
    Query.flags = SMB2_RESTART_SCANS;
    memcpy(Query.file_id, CreateReply.file_id, 16);
    Query.output_buffer_length = INDEX_REPLY_BYTES;
    Query.name = Leaf;
    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.Copy = &QueryReply;
    Cb.CopySize = sizeof(QueryReply);
    Cb.CopyBuffer = Entries;
    Cb.CopyBufferCapacity = INDEX_REPLY_BYTES;
    Pdu = smb2_cmd_query_directory_async(Session->Ctx, &Query, SmbcLibCallback, &Cb);
    Status = SmbcLibCommand(Session, Pdu, &Cb, SMB2_RDR_BUDGET_MS);
    if (Status != SMBC_STATUS_SUCCESS)
    {
        SmbcLog("smbc: INDEX handle %I64u: the parent did not list '%s': %08lX\n", Open->Id, Leaf, (ULONG)Status);
        goto out;
    }
    /* the entry chain in either layout servers send (index.h): the CRT compares the names */
    LeafW[0] = 0;
    MultiByteToWideChar(CP_UTF8, 0, Leaf, -1, LeafW, ARRAYSIZE(LeafW));
    Returned = Cb.CopyBufferLength;
    if (SmbcIndexFindFileId(Entries, Returned, LeafW, (ULONG)wcslen(LeafW), SmbcOpenIndexNameMatch, &Found))
        IndexFound = TRUE;
    if (!IndexFound)
    {
        SmbcLog("smbc: INDEX handle %I64u: no entry '%s' in '%s': %lu reply bytes, first entry next %lu, name %lu bytes\n",
                Open->Id, Leaf, Parent, Returned, Returned >= 4 ? *(PULONG)Entries : 0,
                Returned >= 0x40 ? *(PULONG)(Entries + 0x3C) : 0);
        Status = SMBC_STATUS_OBJECT_NAME_NOT_FOUND;
        goto out;
    }
    Open->IndexNumber = Found;
    Open->IndexKnown = TRUE;
    SmbcLog("smbc: INDEX handle %I64u: '%s' is %08lX%08lX (%lu reply bytes)\n", Open->Id, Leaf, (ULONG)(Found >> 32),
            (ULONG)Found, Returned);
    Status = SMBC_STATUS_SUCCESS;

out:
    free(Entries);
    RtlZeroMemory(&Close, sizeof(Close));
    memcpy(Close.file_id, CreateReply.file_id, 16);
    RtlZeroMemory(&Cb, sizeof(Cb));
    Pdu = smb2_cmd_close_async(Session->Ctx, &Close, SmbcLibCallback, &Cb);
    if (SmbcLibCommand(Session, Pdu, &Cb, SMB2_RDR_BUDGET_MS) != SMBC_STATUS_SUCCESS)
        SmbcLog("smbc: INDEX handle %I64u: the parent did not close\n", Open->Id);
    return Status;
#undef INDEX_REPLY_BYTES
}

/* ---- QUERY_INFO (design section 19): the four NT classes RDBSS forwards, from the create reply --- */

NTSTATUS
SmbcEngineQueryInfo(PSMB2_UPCALL_HEADER Upcall, const SMB2_QUERY_INFO_PARAMS *Params,
                    PUCHAR Buffer, ULONG Capacity, PULONG Returned)
{
    PSMBC_OPEN Open;
    const SMB2_CREATE_RESULT *Info;
    ULONG Length = 0;

    *Returned = 0;
    Open = SmbcOpenById(Upcall->Handle);
    if (Open == NULL)
        return SMBC_STATUS_FILE_CLOSED;
    Info = &Open->Create;
    RtlZeroMemory(Buffer, Capacity);
    SmbcLog("smbc: QUERY_INFO handle %I64u class %lu (from the create reply: size %I64d)\n", Upcall->Handle,
            Params->FileInformationClass, Info->EndOfFile.QuadPart);
    if (Params->FileInformationClass == SMB2_FILE_INTERNAL_INFORMATION && !Open->IndexKnown)
    {
        PSMBC_SESSION Session = SmbcSessionById(Upcall->Session);

        if (Session != NULL)
        {
            EnterCriticalSection(&Session->Lock);
            if (SmbcLinkCheckOpen(Session, Open->TreeId) == SMBC_STATUS_SUCCESS)
                SmbcOpenLookupIndex(Open, Session);
            LeaveCriticalSection(&Session->Lock);
        }
        if (!Open->IndexKnown)
            SmbcLog("smbc: QUERY_INFO handle %I64u: the index is the per-open file id\n", Upcall->Handle);
    }

    /* The create reply carries the attributes, the times and the sizes, so the four classes
     * RDBSS forwards are answered from it without a round trip: the library's QUERY_INFO
     * decode for FileBasicInformation crashed the engine in the VM (M1a-2, run 22), and
     * nothing in this round writes, so the values cannot be stale. */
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
        return SMBC_STATUS_NOT_SUPPORTED;
    }
    if (Length > Capacity)
    {
        *Returned = Length;
        return SMBC_STATUS_BUFFER_TOO_SMALL;
    }
    *Returned = Length;
    return SMBC_STATUS_SUCCESS;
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

NTSTATUS
SmbcEngineQueryDirectory(PSMB2_UPCALL_HEADER Upcall, const SMB2_QUERY_DIRECTORY_PARAMS *Params,
                         PUCHAR Buffer, ULONG Capacity, PULONG Returned)
{
    PSMBC_OPEN Open;
    PSMBC_SESSION Session;
    struct smb2_query_directory_request Request;
    struct smb2_query_directory_reply ReplyStorage;
    struct smb2_pdu *Pdu;
    SMBC_CB Cb;
    PUCHAR ReplyBuffer;
    WCHAR Filter[256];
    CHAR Utf8[768];
    ULONG Attempt, Dropped;
    NTSTATUS Status;

    *Returned = 0;
    Open = SmbcOpenById(Upcall->Handle);
    Session = SmbcSessionById(Upcall->Session);
    if (Open == NULL || Session == NULL)
        return SMBC_STATUS_FILE_CLOSED;
    if ((Status = SmbcLinkCheckOpen(Session, Open->TreeId)) != SMBC_STATUS_SUCCESS) /* lane C: an open of a dropped connection */
        return Status;
    if (!SmbcRecordString(Upcall, &Upcall->Path, Filter, ARRAYSIZE(Filter)))
        return SMBC_STATUS_INVALID_PARAMETER;
    Utf8[0] = 0;
    if (Filter[0] != 0 && !SmbcUnicodeToUtf8(Filter, (ULONG)(wcslen(Filter) * sizeof(WCHAR)), Utf8, sizeof(Utf8)))
        return SMBC_STATUS_INVALID_PARAMETER;

    EnterCriticalSection(&Session->Lock);
    /* a restart begins at the server again; otherwise the entries kept from an earlier
     * single-entry reply go first, so the kernel's one-entry-per-call walk sees them all */
    if (Params->Flags & SL_RESTART_SCAN)
        SmbcDirQueueFree(Open);
    else if (Open->DirQueueLength != 0)
    {
        Status = SmbcDirQueueServe(Open, Params, Buffer, Capacity, Returned);
        LeaveCriticalSection(&Session->Lock);
        return Status;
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
    memcpy(Request.file_id, Open->FileId, 16);
    Request.output_buffer_length = Capacity;
    Request.name = Utf8[0] != 0 ? Utf8 : NULL;
    /* The server may answer with "." and ".." alone (Samba does): they are dropped and the
     * question is asked again, the server's cursor being past them, without the restart flag,
     * until an entry or the end of the listing comes. */
    for (Attempt = 0; ; Attempt++)
    {
        RtlZeroMemory(&Cb, sizeof(Cb));
        ReplyBuffer = malloc(Capacity);
        if (ReplyBuffer == NULL)
        {
            LeaveCriticalSection(&Session->Lock);
            return SMBC_STATUS_INSUFFICIENT_RESOURCES;
        }
        Cb.Copy = &ReplyStorage;
        Cb.CopySize = sizeof(ReplyStorage);
        Cb.CopyBuffer = ReplyBuffer;
        Cb.CopyBufferCapacity = Capacity;
        if (smb2_select_tree_id(Session->Ctx, Open->TreeId) == 0)
        {
            Pdu = smb2_cmd_query_directory_async(Session->Ctx, &Request, SmbcLibCallback, &Cb);
            Status = SmbcLibCommand(Session, Pdu, &Cb, Upcall->TimeoutMs ? Upcall->TimeoutMs : SMB2_RDR_BUDGET_MS);
        }
        else
            Status = SMBC_STATUS_INVALID_NETWORK_RESPONSE;
        if (Status != SMBC_STATUS_SUCCESS)
        {
            SmbcLinkCommandFailed(Session, Status); /* lane C: a timeout or a disconnect marks the server down */
            if (Status == SMBC_STATUS_NO_MORE_FILES && (Params->Flags & SL_RESTART_SCAN))
            {
                /* the first question of a listing that has no entry is "no such file" to the caller, as a
                 * Windows server's redirector answers an empty directory; a later one is "no more files" */
                LeaveCriticalSection(&Session->Lock);
                return SMBC_STATUS_OBJECT_NAME_NOT_FOUND;
            }
            if (Status != SMBC_STATUS_NO_MORE_FILES && Status != SMB2_STATUS_OBJECT_NAME_NOT_FOUND)
                SmbcLog("smbc: QUERY_DIRECTORY handle %I64u class %lu filter '%s' failed %08lX\n",
                        Upcall->Handle, Params->FileInformationClass, Utf8, (ULONG)Status);
            free(ReplyBuffer);
            LeaveCriticalSection(&Session->Lock);
            return Status;
        }
        *Returned = Cb.CopyBufferLength;
        if (*Returned != 0)
            memcpy(Buffer, ReplyBuffer, *Returned);
        free(ReplyBuffer);
        /* the chain is checked before it is handed out: the kernel walks NextEntryOffset */
        if (*Returned == 0)
            break;
        {
            ULONG FirstSize, Entries;

            if (!SmbcDirChain(Buffer, *Returned, &FirstSize, &Entries))
            {
                SmbcLog("smbc: QUERY_DIRECTORY handle %I64u class %lu filter '%s': malformed chain of %lu bytes\n",
                        Upcall->Handle, Params->FileInformationClass, Utf8, *Returned);
                LeaveCriticalSection(&Session->Lock);
                return SMBC_STATUS_INVALID_NETWORK_RESPONSE;
            }
            *Returned = SmbcDirDropDots(Buffer, *Returned, Params->FileInformationClass, &Dropped);
            if (Dropped != 0)
                SmbcLog("smbc: QUERY_DIRECTORY handle %I64u: %lu dot entr%s dropped, %lu bytes left\n",
                        Upcall->Handle, Dropped, Dropped == 1 ? "y" : "ies", *Returned);
        }
        if (*Returned != 0 || Attempt >= 32)
            break;
        Request.flags &= ~(uint32_t)SMB2_RESTART_SCANS;
    }
    if (*Returned == 0)
    {
        /* nothing (but dots) was left: the listing is at its end. The first question of a listing
         * (the restart flag) of an empty directory is "no such file" to the caller, as a
         * Windows server's redirector answers it; a later one is "no more files" */
        SmbcLog("smbc: QUERY_DIRECTORY handle %I64u class %lu filter '%s': only dots, no more files\n",
                Upcall->Handle, Params->FileInformationClass, Utf8);
        LeaveCriticalSection(&Session->Lock);
        return (Params->Flags & SL_RESTART_SCAN) ? SMBC_STATUS_OBJECT_NAME_NOT_FOUND : SMBC_STATUS_NO_MORE_FILES;
    }
    if (*Returned != 0)
    {
        ULONG FirstSize, Entries;

        if (!SmbcDirChain(Buffer, *Returned, &FirstSize, &Entries))
        {
            LeaveCriticalSection(&Session->Lock);
            return SMBC_STATUS_INVALID_NETWORK_RESPONSE;
        }
        /* SL_RETURN_SINGLE_ENTRY (MS-SMB2 2.2.33 asks the server for one entry): the server may
         * answer with several, and kernel32's FindFirstFileW asserts a single one (find.c:918);
         * the first goes out now with a zero offset, the rest wait in the open for the calls
         * that follow, which would otherwise skip them (the server's cursor is past them) */
        if ((Params->Flags & SL_RETURN_SINGLE_ENTRY) && Entries > 1)
        {
            PUCHAR Rest = malloc(*Returned - FirstSize);

            if (Rest == NULL)
            {
                SmbcLog("smbc: QUERY_DIRECTORY handle %I64u: cannot keep %lu bytes of %lu entries\n",
                        Upcall->Handle, *Returned - FirstSize, Entries);
                LeaveCriticalSection(&Session->Lock);
                return SMBC_STATUS_INSUFFICIENT_RESOURCES;
            }
            memcpy(Rest, Buffer + FirstSize, *Returned - FirstSize);
            SmbcDirQueueFree(Open);
            Open->DirQueue = Rest;
            Open->DirQueueLength = *Returned - FirstSize;
            *(ULONG *)Buffer = 0;
            *Returned = FirstSize;
        }
    }
    SmbcLog("smbc: QUERY_DIRECTORY handle %I64u class %lu filter '%s' flags %02lX -> %lu bytes\n", Upcall->Handle,
            Params->FileInformationClass, Utf8, Params->Flags, *Returned);
    LeaveCriticalSection(&Session->Lock);
    return SMBC_STATUS_SUCCESS;
}

/* Integration hook (the write path): the one line engine_write.c and engine_setinfo.c need
 * to reach this file's static helpers (engine_core.inc holds the wrappers) */
#include "engine_core.inc"
