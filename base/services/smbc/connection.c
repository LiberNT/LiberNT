/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A session's connection: its reader thread, the commands on it and its end
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <winsock2.h>
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <assert.h>

#undef FILE_DEVICE_CD_ROM
#undef FILE_DEVICE_DISK

#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include <smb2/libsmb2-raw.h>
#include <smb2/smb2-errors.h>

#include "smbc.h"
#include "status.h"
#include "cache.h"

#define SMBC_READER_POLL_MS 10000
#define SMBC_CANCEL_WAIT_MS 5000
#define SMBC_COMMAND_MS 60000
#define SMBC_ECHO_MS 5000
#define SMBC_KNOCK_MS 5000

typedef struct _SMBC_READER {
    PSMBC_SESSION Session;
    LONG Generation;
    SOCKET Wake;
} SMBC_READER, *PSMBC_READER;

static SRWLOCK g_CallsLock = SRWLOCK_INIT;
static LIST_ENTRY g_Calls = { &g_Calls, &g_Calls };

#ifndef NDEBUG
static BOOL
SmbcOwnsSession(PSMBC_SESSION Session)
{
    return Session->Lock.OwningThread == (HANDLE)(ULONG_PTR)GetCurrentThreadId();
}
#endif

static SOCKET
SmbcWakeCreate(VOID)
{
    struct sockaddr_in Address;
    int Length = sizeof(Address);
    u_long NonBlocking = 1;
    SOCKET Wake = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);

    if (Wake == INVALID_SOCKET)
        return INVALID_SOCKET;
    memset(&Address, 0, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(Wake, (struct sockaddr *)&Address, sizeof(Address)) != 0 ||
        getsockname(Wake, (struct sockaddr *)&Address, &Length) != 0 ||
        connect(Wake, (struct sockaddr *)&Address, sizeof(Address)) != 0 ||
        ioctlsocket(Wake, FIONBIO, &NonBlocking) != 0)
    {
        closesocket(Wake);
        return INVALID_SOCKET;
    }
    return Wake;
}

static VOID
SmbcWakeReader(PSMBC_SESSION Session)
{
    char Byte = 0;

    if (Session->Wake != INVALID_SOCKET)
        send(Session->Wake, &Byte, 1, 0);
}

VOID
SmbcConnectionComplete(PSMBC_CB Cb, int Status)
{
    assert(!Cb->Done);
    if (Cb->Left)
    {
        free(Cb);
        return;
    }
    Cb->Status = Status;
    Cb->Done = 1;
    if (Cb->Event != NULL)
        SetEvent(Cb->Event);
}

/* the reply lives as long as this call: what the command's caller wants of it is copied here. The replies that
 * carry a buffer (QUERY_DIRECTORY, QUERY_INFO, CHANGE_NOTIFY) share one layout */
VOID
SmbcConnectionCallback(struct smb2_context *Ctx, int Status, void *CommandData, void *PrivateData)
{
    const struct smb2_query_directory_reply *Reply = CommandData;
    PSMBC_CB Cb = PrivateData;

    UNREFERENCED_PARAMETER(Ctx);
    if (Status == SMBC_STATUS_SUCCESS && CommandData != NULL)
    {
        if (Cb->Copy != NULL)
            memcpy(Cb->Copy, CommandData, Cb->CopySize);
        if (Cb->CopyBuffer != NULL && Reply->output_buffer != NULL)
        {
            Cb->CopyBufferLength = min(Reply->output_buffer_length, Cb->CopyBufferCapacity);
            memcpy(Cb->CopyBuffer, Reply->output_buffer, Cb->CopyBufferLength);
        }
    }
    SmbcConnectionComplete(Cb, Status);
}

static DWORD WINAPI
SmbcReaderThread(PVOID Context)
{
    PSMBC_READER Reader = Context;
    PSMBC_SESSION Session = Reader->Session;
    WSAPOLLFD Fds[2];
    char Bytes[16];
    int Ready;

    EnterCriticalSection(&Session->Lock);
    while (Session->Connected && Session->Generation == Reader->Generation)
    {
        Fds[0].fd = smb2_get_fd(Session->Ctx);
        Fds[0].events = (short)smb2_which_events(Session->Ctx);
        Fds[0].revents = 0;
        Fds[1].fd = Reader->Wake;
        Fds[1].events = POLLIN;
        Fds[1].revents = 0;
        LeaveCriticalSection(&Session->Lock);
        Ready = WSAPoll(Fds, ARRAYSIZE(Fds), SMBC_READER_POLL_MS);
        if (Ready > 0 && Fds[1].revents != 0)
            while (recv(Reader->Wake, Bytes, sizeof(Bytes), 0) > 0)
                ;
        EnterCriticalSection(&Session->Lock);
        if (!Session->Connected || Session->Generation != Reader->Generation)
            break;
        if (Ready == SOCKET_ERROR)
            SmbcConnectionDrop(Session, "its socket failed");
        else if (Ready == 0)
            SmbcLogonExpire(Session);
        else if (Ready > 0 && Fds[0].revents != 0 &&
                 smb2_service_fd(Session->Ctx, Fds[0].fd, Fds[0].revents) < 0)
            SmbcConnectionDrop(Session, "the server closed it");
        if (Session->Connected)
            SmbcHeldExpire(Session);
    }
    LeaveCriticalSection(&Session->Lock);
    closesocket(Reader->Wake);
    SmbcSessionRelease(Session);
    free(Reader);
    SmbcWorkerLeave();
    return 0;
}

static void
SmbcCountTraffic(struct smb2_context *Ctx, size_t Received, size_t Sent)
{
    PSMBC_SESSION Session = smb2_get_opaque(Ctx);

    assert(SmbcOwnsSession(Session));
    if (Received != 0)
        Session->ReceivedAt = GetTickCount64();
    InterlockedExchangeAdd64(&Session->Received, (LONG64)Received);
    InterlockedExchangeAdd64(&Session->Sent, (LONG64)Sent);
}

/* the context is logged on: from here on the reader thread takes what the server sends */
NTSTATUS
SmbcConnectionStart(PSMBC_SESSION Session)
{
    PSMBC_READER Reader = malloc(sizeof(*Reader));
    HANDLE Thread;

    assert(SmbcOwnsSession(Session));
    assert(Session->Ctx != NULL && !Session->Connected);
    if (Reader == NULL)
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    Reader->Session = Session;
    Reader->Generation = Session->Generation;
    Reader->Wake = SmbcWakeCreate();
    if (Reader->Wake == INVALID_SOCKET)
    {
        SmbcLog("smbc: %S: no wake socket: %d\n", Session->Server, WSAGetLastError());
        free(Reader);
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    }
    smb2_set_timeout(Session->Ctx, 0);
    smb2_set_opaque(Session->Ctx, Session);
    smb2_set_oplock_or_lease_break_callback(Session->Ctx, SmbcLeaseBroken);
    smb2_set_traffic_callback(Session->Ctx, SmbcCountTraffic);
    Session->Wake = Reader->Wake;
    Session->Connected = TRUE;
    Session->HeardAt = Session->ReceivedAt = GetTickCount64();
    SmbcSessionReference(Session);
    SmbcWorkerEnter();
    Thread = CreateThread(NULL, 0, SmbcReaderThread, Reader, 0, NULL);
    if (Thread == NULL)
    {
        SmbcWorkerLeave();
        Session->Connected = FALSE;
        Session->Wake = INVALID_SOCKET;
        closesocket(Reader->Wake);
        free(Reader);
        SmbcSessionRelease(Session);
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    }
    CloseHandle(Thread);
    SmbcRestoreLater(Session);
    return SMBC_STATUS_SUCCESS;
}

VOID
SmbcConnectionPeer(PSMBC_SESSION Session, PWSTR Address, ULONG Chars)
{
    struct sockaddr_storage Peer;
    int Length = sizeof(Peer);
    DWORD Size = Chars;

    Address[0] = 0;
    if (getpeername(smb2_get_fd(Session->Ctx), (struct sockaddr *)&Peer, &Length) != 0)
        return;
    ((struct sockaddr_in *)&Peer)->sin_port = 0;
    if (WSAAddressToStringW((struct sockaddr *)&Peer, (DWORD)Length, NULL, Address, &Size) != 0)
        Address[0] = 0;
}

/* a new connection of the session, logged on with Account; an account without a name is the anonymous one */
NTSTATUS
SmbcConnectionOpen(PSMBC_SESSION Session, PCSTR Target, const SMBC_CRED_RECORD *Account, BOOL Sign, DWORD WaitMs,
                   DWORD ReachMs)
{
    struct smb2_context *Ctx = smb2_init_context();
    SMBC_CB Cb;
    NTSTATUS Status;
    int Result;

    assert(SmbcOwnsSession(Session));
    assert(Session->Ctx == NULL && !Session->Connected);
    if (Ctx == NULL)
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.ConnectState = &Session->ConnectState;
    Cb.ReachMs = ReachMs;
    smb2_set_sign(Ctx, Sign);
    smb2_set_timeout(Ctx, (int)(WaitMs / 1000));
    smb2_set_workstation(Ctx, "LiberNT");
    smb2_set_user(Ctx, Account->User);
    smb2_set_password(Ctx, Account->User[0] != 0 ? (const char *)Account->Password : NULL);
    smb2_set_domain(Ctx, Account->Domain[0] != 0 ? Account->Domain : NULL);
    /* the server gives the files of a lost connection back to the client it knows, once that connection is over */
    if (Session->Known)
        smb2_set_client_guid(Ctx, Session->ClientGuid);
    else
        memcpy(Session->ClientGuid, smb2_get_client_guid(Ctx), sizeof(Session->ClientGuid));
    Session->Known = TRUE;
    smb2_set_previous_session_id(Ctx, Session->PreviousId);
    Result = smb2_connect_share_async(Ctx, Target, "IPC$", NULL, SmbcConnectionCallback, &Cb);
    if (Result == 0)
    {
        Result = SmbcContextWait(Ctx, &Cb, WaitMs);
        Status = SmbcContextStatus(Ctx, &Cb, Result);
        if (Cb.Reached)
            Session->Reached = TRUE;
    }
    else
        Status = Result == -ENOMEM ? SMBC_STATUS_INSUFFICIENT_RESOURCES : SMBC_STATUS_BAD_NETWORK_PATH;
    if (Status == SMBC_STATUS_SUCCESS)
    {
        SmbcConnectionForget(Session);
        Session->Ctx = Ctx;
        Session->MaxReadSize = smb2_get_max_read_size(Ctx);
        Session->Guest = smb2_is_guest(Ctx) != 0;
        Status = SmbcConnectionStart(Session);
        if (Status == SMBC_STATUS_SUCCESS)
            return Status;
        Session->Ctx = NULL;
    }
    SmbcLog("smbc: %S: no connection, %08lX: %s\n", Session->Server, (ULONG)Status, smb2_get_error(Ctx));
    Cb.Done = 0;
    smb2_destroy_context(Ctx);
    return Status;
}

VOID
SmbcConnectionForget(PSMBC_SESSION Session)
{
    if (Session->Old != INVALID_SOCKET)
        closesocket(Session->Old);
    Session->Old = INVALID_SOCKET;
}

/* every command still on the connection ends here with a lost connection, and the opens of it are gone */
VOID
SmbcConnectionDrop(PSMBC_SESSION Session, const char *Why)
{
    struct smb2_context *Ctx = Session->Ctx;
    uint64_t PreviousId;

    assert(SmbcOwnsSession(Session));
    if (Ctx == NULL)
        return;
    SmbcLog("smbc: %S: the connection ends: %s\n", Session->Server, Why);
    SmbcWakeReader(Session);
    Session->Wake = INVALID_SOCKET;
    Session->Connected = FALSE;
    InterlockedIncrement(&Session->Generation);
    Session->TreeCount = 0;
    if (smb2_get_session_id(Ctx, &PreviousId) == 0 && PreviousId != 0)
        Session->PreviousId = PreviousId;
    Session->LostAt = GetTickCount64();
    SmbcLostKeep(Session);
    SmbcNamesForget(Session);
    SmbcReferralsForget(Session);
    SmbcConnectionForget(Session);
    /* A server that was silent may not know of the loss. A reset of the old connection, in the middle of the logon that
     * ends its session, makes a Samba server lose the files of it, so it is closed after that logon. */
    if (SmbcLostAny(Session))
        Session->Old = smb2_take_fd(Ctx);
    Session->Ctx = NULL;
    smb2_destroy_context(Ctx);
    SmbcRestoreLater(Session);
}

BOOL
SmbcConnectionFlush(PSMBC_SESSION Session)
{
    assert(SmbcOwnsSession(Session));
    if (smb2_service_fd(Session->Ctx, smb2_get_fd(Session->Ctx), POLLOUT) < 0)
    {
        SmbcConnectionDrop(Session, "a command could not be sent");
        return FALSE;
    }
    if (smb2_which_events(Session->Ctx) & POLLOUT)
        SmbcWakeReader(Session);
    return TRUE;
}

/* the open's connection is the session's present one, and its share is the one the next command names */
NTSTATUS
SmbcConnectionSelect(PSMBC_OPEN Open)
{
    PSMBC_SESSION Session = Open->Session;

    assert(SmbcOwnsSession(Session));
    if (Open->Closing)
        return SMBC_STATUS_FILE_CLOSED;
    if (!Session->Connected || Open->Generation != Session->Generation)
        return SMBC_STATUS_CONNECTION_DISCONNECTED;
    if (smb2_select_tree_id(Session->Ctx, Open->TreeId) != 0)
        return SMBC_STATUS_CONNECTION_DISCONNECTED;
    return SMBC_STATUS_SUCCESS;
}

static VOID
SmbcCommandWait(PSMBC_SESSION Session, PSMBC_CB Cb, DWORD TimeoutMs)
{
    LeaveCriticalSection(&Session->Lock);
    WaitForSingleObject(Cb->Event, TimeoutMs);
    EnterCriticalSection(&Session->Lock);
}

static VOID
SmbcCommandCancel(PSMBC_SESSION Session, UINT64 MessageId)
{
    struct smb2_pdu *Pdu = smb2_cmd_cancel_async(Session->Ctx, MessageId, NULL, NULL);

    assert(SmbcOwnsSession(Session));
    if (Pdu == NULL)
        return;
    smb2_queue_pdu(Session->Ctx, Pdu);
    SmbcConnectionFlush(Session);
}

VOID
SmbcCallBegin(PSMBC_CALL Call, ULONGLONG Xid)
{
    RtlZeroMemory(Call, sizeof(*Call));
    Call->Xid = Xid;
    AcquireSRWLockExclusive(&g_CallsLock);
    Call->Link.Flink = &g_Calls;
    Call->Link.Blink = g_Calls.Blink;
    g_Calls.Blink->Flink = &Call->Link;
    g_Calls.Blink = &Call->Link;
    ReleaseSRWLockExclusive(&g_CallsLock);
}

VOID
SmbcCallEnd(PSMBC_CALL Call)
{
    AcquireSRWLockExclusive(&g_CallsLock);
    assert(Call->Session == NULL);
    assert(Call->Link.Flink->Blink == &Call->Link && Call->Link.Blink->Flink == &Call->Link);
    Call->Link.Flink->Blink = Call->Link.Blink;
    Call->Link.Blink->Flink = Call->Link.Flink;
    ReleaseSRWLockExclusive(&g_CallsLock);
}

/* The call's command is on its way and waits from here on, or none does (Session is NULL). FALSE: the call was called off
 * before. The caller holds the session's lock, so a command that SmbcCallCancel finds under that lock stays the call's. */
static BOOL
SmbcCallWaits(PSMBC_CALL Call, PSMBC_SESSION Session, UINT64 MessageId, HANDLE Wake)
{
    BOOL Wanted;

    AcquireSRWLockExclusive(&g_CallsLock);
    assert(Session == NULL || Call->Session == NULL || (Call->Session == Session && Call->MessageId == 0));
    Call->Session = Session;
    Call->MessageId = MessageId;
    Call->Wake = Wake;
    Wanted = !Call->Cancelled;
    ReleaseSRWLockExclusive(&g_CallsLock);
    return Wanted;
}

static PSMBC_CALL
SmbcCallFind(ULONGLONG Xid)
{
    PLIST_ENTRY Entry;

    for (Entry = g_Calls.Flink; Entry != &g_Calls; Entry = Entry->Flink)
        if (CONTAINING_RECORD(Entry, SMBC_CALL, Link)->Xid == Xid)
            return CONTAINING_RECORD(Entry, SMBC_CALL, Link);
    return NULL;
}

/* nobody waits for the call's answer any more: its command is taken back from the server, which answers it at once or,
 * for the pipes of a Samba server, not before the pipe has something to say. When this returns the server has been told,
 * or the call's next command is not sent. */
VOID
SmbcCallCancel(ULONGLONG Xid)
{
    PSMBC_SESSION Session = NULL;
    UINT64 MessageId;
    PSMBC_CALL Call;
    HANDLE Wake;
    BOOL Waits;

    AcquireSRWLockExclusive(&g_CallsLock);
    Call = SmbcCallFind(Xid);
    if (Call != NULL)
    {
        Call->Cancelled = TRUE;
        Session = Call->Session;
        if (Session != NULL)
            SmbcSessionReference(Session);
    }
    ReleaseSRWLockExclusive(&g_CallsLock);
    if (Session == NULL)
        return;
    EnterCriticalSection(&Session->Lock);
    AcquireSRWLockExclusive(&g_CallsLock);
    Call = SmbcCallFind(Xid);
    Waits = Call != NULL && Call->Session == Session && Call->MessageId != 0;
    MessageId = Waits ? Call->MessageId : 0;
    Wake = Waits ? Call->Wake : NULL;
    ReleaseSRWLockExclusive(&g_CallsLock);
    if (Waits && Session->Connected)
        SmbcCommandCancel(Session, MessageId);
    if (Waits && Wake != NULL)
        SetEvent(Wake);
    LeaveCriticalSection(&Session->Lock);
    SmbcSessionRelease(Session);
}

/* TRUE: the server takes a new connection, so its path is good. The caller holds the session's lock, which is free
 * meanwhile */
static BOOL
SmbcServerTakesConnections(PSMBC_SESSION Session)
{
    struct sockaddr_storage Peer;
    int Length = sizeof(Peer), Error = SOCKET_ERROR, Size = sizeof(Error);
    u_long NonBlocking = 1;
    BOOL Taken = FALSE;
    WSAPOLLFD Fd;

    assert(SmbcOwnsSession(Session));
    if (getpeername(smb2_get_fd(Session->Ctx), (struct sockaddr *)&Peer, &Length) != 0)
        return FALSE;
    LeaveCriticalSection(&Session->Lock);
    Fd.fd = socket(Peer.ss_family, SOCK_STREAM, IPPROTO_TCP);
    if (Fd.fd != INVALID_SOCKET)
    {
        Fd.events = POLLOUT;
        Fd.revents = 0;
        if (ioctlsocket(Fd.fd, FIONBIO, &NonBlocking) == 0 &&
            (connect(Fd.fd, (struct sockaddr *)&Peer, Length) == 0 || WSAGetLastError() == WSAEWOULDBLOCK) &&
            WSAPoll(&Fd, 1, SMBC_KNOCK_MS) > 0 && (Fd.revents & POLLOUT) != 0 &&
            getsockopt(Fd.fd, SOL_SOCKET, SO_ERROR, (char *)&Error, &Size) == 0)
            Taken = Error == 0;
        closesocket(Fd.fd);
    }
    EnterCriticalSection(&Session->Lock);
    return Taken;
}

/* A server may give a connection up while nothing is said on it, or while it is out of reach, and drop without a word
 * what still comes. So one that was silent for a while is asked for a sign of life before it gets a command. When there
 * is none though it takes new connections, this one ends and the caller makes the next. What the server still works on
 * can keep it from answering, so it is not asked then. */
NTSTATUS
SmbcConnectionAwake(PSMBC_SESSION Session, DWORD TimeoutMs)
{
    ULONGLONG AskedAt = GetTickCount64(), Until = AskedAt + TimeoutMs, Now;
    LONG Generation;
    struct smb2_pdu *Pdu;
    BOOL Reached = FALSE;
    NTSTATUS Status = SMBC_STATUS_SUCCESS;
    SMBC_CB Cb;

    assert(SmbcOwnsSession(Session));
    while (Session->Asking)
        if (!SmbcRestoredWait(Session, Until))
            return SMBC_STATUS_IO_TIMEOUT;
    assert(Session->Watches <= Session->Commands);
    if (!Session->Connected || Session->Commands != Session->Watches ||
        GetTickCount64() - Session->ReceivedAt < SMBC_TRUST_MS)
        return SMBC_STATUS_SUCCESS;
    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Cb.Event == NULL)
        return SMBC_STATUS_SUCCESS;
    Pdu = smb2_cmd_echo_async(Session->Ctx, SmbcConnectionCallback, &Cb);
    if (Pdu == NULL)
    {
        CloseHandle(Cb.Event);
        return SMBC_STATUS_SUCCESS;
    }
    AskedAt = GetTickCount64();
    Generation = Session->Generation;
    Session->Asking = TRUE;
    Session->Commands++;
    smb2_queue_pdu(Session->Ctx, Pdu);
    SmbcConnectionFlush(Session);
    while (!Cb.Done)
    {
        assert(Session->Connected && Session->Generation == Generation);
        Now = GetTickCount64();
        if (Now >= Until)
        {
            Status = Reached ? SMBC_STATUS_SUCCESS : SMBC_STATUS_IO_TIMEOUT;
            SmbcConnectionDrop(Session, Reached ? "the server has forgotten it" : "the server does not answer");
            break;
        }
        SmbcCommandWait(Session, &Cb, (DWORD)min(Until - Now, SMBC_ECHO_MS));
        if (!Cb.Done && !Reached && SmbcServerTakesConnections(Session))
        {
            /* the echo is sent again and again, each time after twice the time: once more is within what has passed */
            Reached = TRUE;
            Now = GetTickCount64();
            Until = min(Until, Now + max(Now - AskedAt, SMBC_ECHO_MS));
        }
    }
    assert(Cb.Done);
    if (Session->Generation == Generation)
    {
        Session->HeardAt = max(Session->HeardAt, AskedAt);
        if (Cb.Status != SMBC_STATUS_SUCCESS)
            SmbcConnectionDrop(Session, "the server ended the session");
    }
    assert(Session->Commands != 0 && Session->Asking);
    Session->Commands--;
    Session->UsedAt = GetTickCount64();
    Session->Asking = FALSE;
    WakeAllConditionVariable(&Session->Restored);
    CloseHandle(Cb.Event);
    return Status;
}

/* Queues the command and waits for its answer with the lock free. When this returns nothing refers to Cb or
 * to the command's buffers any more: a command without an answer is cancelled, or ends with its connection. The one
 * exception is an owned Cb whose call was called off: it may be Left to the answer, and is not the caller's then. */
NTSTATUS
SmbcConnectionCommand(PSMBC_SESSION Session, struct smb2_pdu *Pdu, PSMBC_CB Cb, DWORD TimeoutMs, BOOL Cancellable)
{
    PSMBC_CALL Call = Cancellable ? SmbcCallCurrent() : NULL;
    LONG Generation = Session->Generation;
    BOOL TimedOut = FALSE, Wanted = TRUE, Watch = Cb->Announce;
    ULONGLONG AskedAt = GetTickCount64();
    uint64_t MessageId;
    NTSTATUS Status;

    assert(SmbcOwnsSession(Session));
    assert(Session->Lock.RecursionCount == 1);
    if (Pdu == NULL)
    {
        SmbcLog("smbc: %S: a command was not built: %s\n", Session->Server, smb2_get_error(Session->Ctx));
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    }
    Cb->Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Cb->Event == NULL)
    {
        smb2_free_pdu(Session->Ctx, Pdu);
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    }
    if (Call != NULL && !SmbcCallWaits(Call, Session, 0, NULL))
    {
        SmbcCallWaits(Call, NULL, 0, NULL);
        smb2_free_pdu(Session->Ctx, Pdu);
        CloseHandle(Cb->Event);
        Cb->Event = NULL;
        return SMBC_STATUS_CANCELLED;
    }
    Session->Commands++;
    Session->Watches += Watch;
    smb2_queue_pdu(Session->Ctx, Pdu);
    MessageId = Cb->Done ? 0 : smb2_get_pdu_message_id(Session->Ctx, Pdu);
    if (!Cb->Done && SmbcConnectionFlush(Session) && !Cb->Done)
    {
        /* whoever calls it off from here on waits for the session's lock, and then tells the server */
        if (Call != NULL)
            SmbcCallWaits(Call, Session, MessageId, Cb->Owned ? Cb->Event : NULL);
        if (Cb->Announce && Call != NULL)
            SmbcCallSent(Call->Xid);
        SmbcCommandWait(Session, Cb, TimeoutMs);
    }
    if (Call != NULL)
        Wanted = SmbcCallWaits(Call, NULL, 0, NULL);
    if (!Cb->Done && Cb->Owned && !Wanted)
    {
        assert(Session->Connected && Session->Generation == Generation);
        assert(Session->Commands != 0 && Session->Watches >= (ULONG)Watch);
        Session->Commands--;
        Session->Watches -= Watch;
        Session->UsedAt = GetTickCount64();
        CloseHandle(Cb->Event);
        Cb->Event = NULL;
        Cb->Left = TRUE;
        return SMBC_STATUS_CANCELLED;
    }
    if (!Cb->Done)
    {
        TimedOut = TRUE;
        assert(Session->Connected && Session->Generation == Generation);
        if (Cancellable)
        {
            SmbcCommandCancel(Session, MessageId);
            if (!Cb->Done)
                SmbcCommandWait(Session, Cb, SMBC_CANCEL_WAIT_MS);
        }
        if (!Cb->Done)
            SmbcConnectionDrop(Session, "the server does not answer");
    }
    assert(Cb->Done);
    if (Session->Generation == Generation)
        Session->HeardAt = max(Session->HeardAt, AskedAt);
    assert(Session->Commands != 0 && Session->Watches >= (ULONG)Watch);
    Session->Commands--;
    Session->Watches -= Watch;
    Session->UsedAt = GetTickCount64();
    CloseHandle(Cb->Event);
    Cb->Event = NULL;
    Status = Cb->Status == (int)SMB2_STATUS_SHUTDOWN ? (NTSTATUS)SMBC_STATUS_CONNECTION_DISCONNECTED :
             SmbcStatusFromLibrary(Cb->Status, 0);
    if (TimedOut && Status != SMBC_STATUS_SUCCESS)
        Status = SMBC_STATUS_IO_TIMEOUT;
    if (Status == (NTSTATUS)SMBC_STATUS_USER_SESSION_DELETED || Status == (NTSTATUS)SMBC_STATUS_NETWORK_SESSION_EXPIRED)
    {
        if (Session->Generation == Generation)
            SmbcConnectionDrop(Session, "the server ended the session");
        Status = SMBC_STATUS_CONNECTION_DISCONNECTED;
    }
    return Status;
}

/* a command whose answer nobody waits for */
VOID
SmbcConnectionLeave(PSMBC_SESSION Session, struct smb2_pdu *Pdu, PSMBC_CB Cb)
{
    assert(SmbcOwnsSession(Session));
    assert(Cb->Owned && !Cb->Done);
    if (Pdu == NULL)
    {
        free(Cb);
        return;
    }
    Cb->Left = TRUE;
    smb2_queue_pdu(Session->Ctx, Pdu);
    SmbcConnectionFlush(Session);
}

/* the wait of one command of the upcall: the driver gives up on the upcall after its own budget */
DWORD
SmbcCommandBudget(PSMB2_UPCALL_HEADER Upcall)
{
    DWORD Budget = Upcall->TimeoutMs != 0 ? Upcall->TimeoutMs : SMB2_RDR_BUDGET_MS;

    Budget = Budget > 2 * SMBC_CANCEL_WAIT_MS ? Budget - SMBC_CANCEL_WAIT_MS : Budget / 2;
    return min(Budget, SMBC_COMMAND_MS);
}

NTSTATUS
SmbcOpenEnter(PSMB2_UPCALL_HEADER Upcall, PSMBC_OPEN *Entered)
{
    PSMBC_OPEN Open = SmbcOpenAcquire(Upcall->Handle);
    NTSTATUS Status = SMBC_STATUS_UNEXPECTED_NETWORK_ERROR;

    *Entered = NULL;
    if (Open == NULL)
        return SMBC_STATUS_FILE_CLOSED;
    if (Open->Revoked)
    {
        SmbcOpenRelease(Open);
        return SMBC_STATUS_UNEXPECTED_NETWORK_ERROR;
    }
    /* the session's lock is held over a connect, which an open that is gone with its connection need not wait for */
    if (Open->Durable || Open->Generation == Open->Session->Generation)
    {
        EnterCriticalSection(&Open->Session->Lock);
        Status = SmbcOpenRestore(Open, SmbcCommandBudget(Upcall));
        if (Status == SMBC_STATUS_SUCCESS)
            Status = SmbcConnectionSelect(Open);
        if (Status == SMBC_STATUS_SUCCESS)
        {
            *Entered = Open;
            return Status;
        }
        LeaveCriticalSection(&Open->Session->Lock);
    }
    SmbcOpenRelease(Open);
    return Status;
}

VOID
SmbcOpenLeave(PSMBC_OPEN Open)
{
    LeaveCriticalSection(&Open->Session->Lock);
    SmbcOpenRelease(Open);
}
