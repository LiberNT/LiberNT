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

#define SMBC_READER_POLL_MS 10000
#define SMBC_CANCEL_WAIT_MS 5000
#define SMBC_COMMAND_MS 60000

typedef struct _SMBC_READER {
    PSMBC_SESSION Session;
    LONG Generation;
    SOCKET Wake;
} SMBC_READER, *PSMBC_READER;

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
        else if (Ready > 0 && Fds[0].revents != 0 &&
                 smb2_service_fd(Session->Ctx, Fds[0].fd, Fds[0].revents) < 0)
            SmbcConnectionDrop(Session, "the server closed it");
    }
    LeaveCriticalSection(&Session->Lock);
    closesocket(Reader->Wake);
    SmbcSessionRelease(Session);
    free(Reader);
    SmbcWorkerLeave();
    return 0;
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
    Session->Wake = Reader->Wake;
    Session->Connected = TRUE;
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
SmbcConnectionOpen(PSMBC_SESSION Session, PCSTR Target, const SMBC_CRED_RECORD *Account, BOOL Sign, DWORD WaitMs)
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
    smb2_set_sign(Ctx, Sign);
    smb2_set_timeout(Ctx, (int)(WaitMs / 1000));
    smb2_set_workstation(Ctx, "LiberNT");
    smb2_set_user(Ctx, Account->User);
    smb2_set_password(Ctx, Account->User[0] != 0 ? (const char *)Account->Password : NULL);
    smb2_set_domain(Ctx, Account->Domain[0] != 0 ? Account->Domain : NULL);
    Result = smb2_connect_share_async(Ctx, Target, "IPC$", NULL, SmbcConnectionCallback, &Cb);
    if (Result == 0)
    {
        Result = SmbcContextWait(Ctx, &Cb, WaitMs);
        Status = SmbcContextStatus(Ctx, &Cb, Result);
    }
    else
        Status = Result == -ENOMEM ? SMBC_STATUS_INSUFFICIENT_RESOURCES : SMBC_STATUS_BAD_NETWORK_PATH;
    if (Status == SMBC_STATUS_SUCCESS)
    {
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

/* every command still on the connection ends here with a lost connection, and the opens of it are gone */
VOID
SmbcConnectionDrop(PSMBC_SESSION Session, const char *Why)
{
    struct smb2_context *Ctx = Session->Ctx;

    assert(SmbcOwnsSession(Session));
    if (Ctx == NULL)
        return;
    SmbcLog("smbc: %S: the connection ends: %s\n", Session->Server, Why);
    SmbcWakeReader(Session);
    Session->Wake = INVALID_SOCKET;
    Session->Connected = FALSE;
    InterlockedIncrement(&Session->Generation);
    Session->TreeCount = 0;
    Session->Ctx = NULL;
    smb2_destroy_context(Ctx);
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

/* Queues the command and waits for its answer with the lock free. When this returns nothing refers to Cb or
 * to the command's buffers any more: a command without an answer is cancelled, or ends with its connection. */
NTSTATUS
SmbcConnectionCommand(PSMBC_SESSION Session, struct smb2_pdu *Pdu, PSMBC_CB Cb, DWORD TimeoutMs, BOOL Cancellable)
{
    LONG Generation = Session->Generation;
    BOOL TimedOut = FALSE;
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
    smb2_queue_pdu(Session->Ctx, Pdu);
    MessageId = Cb->Done ? 0 : smb2_get_pdu_message_id(Session->Ctx, Pdu);
    if (!Cb->Done && SmbcConnectionFlush(Session) && !Cb->Done)
        SmbcCommandWait(Session, Cb, TimeoutMs);
    if (!Cb->Done)
    {
        TimedOut = TRUE;
        assert(Session->Connected && Session->Generation == Generation);
        if (Cancellable && (Pdu = smb2_cmd_cancel_async(Session->Ctx, MessageId, NULL, NULL)) != NULL)
        {
            smb2_queue_pdu(Session->Ctx, Pdu);
            if (SmbcConnectionFlush(Session) && !Cb->Done)
                SmbcCommandWait(Session, Cb, SMBC_CANCEL_WAIT_MS);
        }
        if (!Cb->Done)
            SmbcConnectionDrop(Session, "the server does not answer");
    }
    assert(Cb->Done);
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

/* the wait of one command of the upcall: the driver gives up on the upcall after its own budget */
DWORD
SmbcCommandBudget(PSMB2_UPCALL_HEADER Upcall)
{
    DWORD Budget = Upcall->TimeoutMs != 0 ? Upcall->TimeoutMs : SMB2_RDR_BUDGET_MS;

    Budget = Budget > 2 * SMBC_CANCEL_WAIT_MS ? Budget - SMBC_CANCEL_WAIT_MS : Budget / 2;
    return min(Budget, SMBC_COMMAND_MS);
}

NTSTATUS
SmbcOpenEnter(ULONGLONG Handle, PSMBC_OPEN *Entered)
{
    PSMBC_OPEN Open = SmbcOpenAcquire(Handle);
    NTSTATUS Status = SMBC_STATUS_CONNECTION_DISCONNECTED;

    *Entered = NULL;
    if (Open == NULL)
        return SMBC_STATUS_FILE_CLOSED;
    /* the session's lock is held over a connect, which an open of the lost connection need not wait for */
    if (Open->Generation == Open->Session->Generation)
    {
        EnterCriticalSection(&Open->Session->Lock);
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
