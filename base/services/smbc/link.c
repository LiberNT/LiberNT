/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The link under the sessions: an interface change or a sleep fails every
 *              pending command at once and the next request reconnects under a back-off
 *              (plan B3, A5.6)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The engine keeps one libsmb2 context per (server, logon) and a worker waits in its poll for
 * the reply. When the link under it goes (NotifyIpInterfaceChange: the interface deleted or its
 * media disconnected; power.c: the machine is going to sleep or just woke) the context is dead
 * but the worker would sit in its poll until the command's timeout. So this file:
 *   - marks the session down (LinkState) and starts its back-off (1, 2, 4 ... 60 s, per server);
 *   - fails the pending command at once by shutting the context's socket down: the library's
 *     poll returns, its read sees the end of the stream and the command ends with EIO, which the
 *     engine maps to STATUS_CONNECTION_DISCONNECTED (the server/share/open tables stay);
 *   - reconnects lazily: the next CREATE on the session (SmbcLinkEnsureConnected, the hook after
 *     the session lookup) builds a fresh context and logs on again with the session's own account
 *     (creds.c, no prompt), or answers STATUS_NETWORK_UNREACHABLE while the back-off runs;
 *   - refuses the opens of the dropped connection (SmbcLinkCheckOpen: their tree ids are not the
 *     session's any more) with STATUS_CONNECTION_DISCONNECTED instead of a library error.
 * The session table is engine.c's; the sessions this file acts on are the ones creds.c registered
 * when their CONNECT succeeded (SmbcLinkWatch). The table is static, so the pointers stay valid.
 */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <netiodef.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <stdint.h>

/* winioctl.h (through windows.h) defines these two as well, with the same values */
#undef FILE_DEVICE_CD_ROM
#undef FILE_DEVICE_DISK

#include <smb2/smb2.h>
#include <smb2/libsmb2.h>

#include "smbc.h"

#define SMBC_LINK_BACKOFF_STEPS  7              /* 1, 2, 4, 8, 16, 32, 60 s; then 60 s again */

static HANDLE g_InterfaceChange = NULL;        /* NotifyIpInterfaceChange's registration */
static PSMBC_SESSION g_Watched[SMBC_MAX_SESSIONS];
static LONG g_WatchedCount = 0;

/* the engine's private data for the callback (engine.c's SMBC_CB, field for field) */
typedef struct _SMBC_LINK_CB {
    int Done;
    int Status;
    void *Data;
} SMBC_LINK_CB, *PSMBC_LINK_CB;

static VOID
SmbcLinkCallback(struct smb2_context *Ctx, int Status, void *CommandData, void *PrivateData)
{
    PSMBC_LINK_CB Cb = PrivateData;

    UNREFERENCED_PARAMETER(Ctx);
    UNREFERENCED_PARAMETER(CommandData);
    Cb->Status = Status;
    Cb->Data = NULL;
    MemoryBarrier();
    Cb->Done = 1;
}

/* the back-off after the Index-th drop in a row: 1, 2, 4 ... 60 seconds */
static DWORD
SmbcLinkBackOffMs(ULONG Index)
{
    if (Index <= 1)
        return 1000;
    if (Index >= SMBC_LINK_BACKOFF_STEPS)
        return SMBC_LINK_BACKOFF_MAX_S * 1000;
    return 1000u << (Index - 1);
}

/* the context is dead from here on: fail what waits on it and time the next attempt */
static VOID
SmbcLinkMarkDown(PSMBC_SESSION Session, BOOL BackOff, const char *Why)
{
    struct smb2_context *Ctx = Session->Ctx;
    t_socket Fd;

    /* the socket, not the context: the worker that polls it may be inside the library right now */
    if (Ctx != NULL)
    {
        Fd = smb2_get_fd(Ctx);
        if (Fd != INVALID_SOCKET && Fd >= 0)
            shutdown(Fd, SD_BOTH);
    }
    if (BackOff)
    {
        if (Session->BackOffIndex < SMBC_LINK_BACKOFF_STEPS)
            Session->BackOffIndex++;
        Session->ReconnectAt = GetTickCount64() + SmbcLinkBackOffMs(Session->BackOffIndex);
    }
    else
    {
        Session->ReconnectAt = GetTickCount64(); /* after a sleep the next request reconnects at once */
    }
    Session->LinkState = SMBC_LINK_DOWN;
    SmbcLog("smbc: link: %S is down (%s); the next request reconnects %s\n", Session->Server, Why,
            BackOff ? "under its back-off" : "at once");
}

/* is the session's server reached through interface Index? Unresolvable means yes (be safe) */
static BOOL
SmbcLinkServerOnInterface(PSMBC_SESSION Session, ULONG Index)
{
    struct addrinfo Hints, *Address = NULL;
    CHAR Utf8[SMBC_MAX_NAME + 1];
    DWORD Best = 0;

    if (WideCharToMultiByte(CP_UTF8, 0, Session->Server, -1, Utf8, sizeof(Utf8) - 1, NULL, NULL) <= 0)
        return TRUE;
    RtlZeroMemory(&Hints, sizeof(Hints));
    Hints.ai_family = AF_UNSPEC;
    Hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(Utf8, NULL, &Hints, &Address) != 0 || Address == NULL)
        return TRUE;
    if (GetBestInterfaceEx(Address->ai_addr, &Best) != NO_ERROR)
    {
        freeaddrinfo(Address);
        return TRUE;
    }
    freeaddrinfo(Address);
    return Best == Index;
}

/* every watched session on the interface (all of them when Index is 0) */
VOID
SmbcLinkDropInterface(ULONG Index, BOOL BackOff, const char *Why)
{
    int i;

    for (i = 0; i < g_WatchedCount && i < SMBC_MAX_SESSIONS; i++)
    {
        if (!g_Watched[i]->InUse || g_Watched[i]->Ctx == NULL)
            continue;
        if (Index != 0 && !SmbcLinkServerOnInterface(g_Watched[i], Index))
            continue;
        SmbcLinkMarkDown(g_Watched[i], BackOff, Why);
    }
}

VOID
SmbcLinkDropAll(const char *Why)
{
    SmbcLinkDropInterface(0, FALSE, Why);
}

/* creds.c: a session whose CONNECT succeeded; this file may drop and reconnect it from now on */
VOID
SmbcLinkWatch(PSMBC_SESSION Session)
{
    LONG Slot = InterlockedIncrement(&g_WatchedCount) - 1;

    if (Slot < SMBC_MAX_SESSIONS)
        g_Watched[Slot] = Session;
    else
        SmbcLog("smbc: link: %S is not watched (the watch table is full)\n", Session->Server);
}

/* a zero-timeout poll: the stack reports a dead socket (reset, closed, shut down) as HUP/ERR */
static BOOL
SmbcLinkSocketDead(PSMBC_SESSION Session)
{
    WSAPOLLFD PollFd;
    t_socket Fd;

    if (Session->Ctx == NULL)
        return TRUE;
    Fd = smb2_get_fd(Session->Ctx);
    if (Fd == INVALID_SOCKET || Fd < 0)
        return TRUE;
    PollFd.fd = Fd;
    PollFd.events = 0;
    PollFd.revents = 0;
    if (WSAPoll(&PollFd, 1, 0) == SOCKET_ERROR)
        return TRUE;
    return (PollFd.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0;
}

/* the context is connected: a socket and the state up */
static BOOL
SmbcLinkAlive(PSMBC_SESSION Session)
{
    return Session->LinkState == SMBC_LINK_UP && !SmbcLinkSocketDead(Session);
}

/* the library's result as the status the engine answers with (engine.c's mapping, for the reconnect) */
static NTSTATUS
SmbcLinkStatus(int Result)
{
    int Error = -Result;

    if (Result < -4096 || Result > 0)
        return (NTSTATUS)(LONG)Result;
    if (Error == WSAETIMEDOUT || Error == ETIMEDOUT)
        return SMBC_STATUS_IO_TIMEOUT;
    if (Error == WSAECONNREFUSED || Error == ECONNREFUSED)
        return SMBC_STATUS_CONNECTION_REFUSED;
    if (Error == WSAEHOSTUNREACH || Error == EHOSTUNREACH || Error == WSAENETUNREACH || Error == ENETUNREACH ||
        Error == WSAENETDOWN || Error == ENETDOWN)
        return SMBC_STATUS_NETWORK_UNREACHABLE;
    if (Error == WSAEACCES || Error == EACCES || Error == EPERM)
        return SMBC_STATUS_ACCESS_DENIED;
    if (Error == ENOMEM)
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    if (Error == WSAENOTCONN || Error == ENOTCONN || Error == EIO)
        return SMBC_STATUS_CONNECTION_DISCONNECTED;
    SmbcLog("smbc: link: unmapped library failure %d\n", Result);
    return SMBC_STATUS_UNSUCCESSFUL;
}

/* CREATE's hook: the session is connected, or is reconnected now, or its back-off answers */
NTSTATUS
SmbcLinkEnsureConnected(PSMB2_UPCALL_HEADER Upcall, PSMBC_SESSION Session)
{
    CHAR Utf8[SMBC_MAX_NAME + 1];
    SMBC_LINK_CB Cb;
    struct smb2_context *Old;
    NTSTATUS Status;
    DWORD WaitMs;
    int Result;

    if (SmbcLinkAlive(Session))
        return SMBC_STATUS_SUCCESS;
    EnterCriticalSection(&Session->Lock);
    if (SmbcLinkAlive(Session))
    {
        LeaveCriticalSection(&Session->Lock);
        return SMBC_STATUS_SUCCESS;
    }
    if (GetTickCount64() < Session->ReconnectAt)
    {
        SmbcLog("smbc: link: %S: backing off for %lu ms more\n", Session->Server,
                (ULONG)(Session->ReconnectAt - GetTickCount64()));
        LeaveCriticalSection(&Session->Lock);
        return SMBC_STATUS_NETWORK_UNREACHABLE;
    }
    Old = Session->Ctx;
    Session->Ctx = NULL;
    Session->TreeCount = 0;
    if (Old != NULL)
        smb2_destroy_context(Old);
    Session->Ctx = smb2_init_context();
    if (Session->Ctx == NULL)
    {
        LeaveCriticalSection(&Session->Lock);
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    }
    smb2_set_timeout(Session->Ctx, (int)(SMB2_RDR_COMMAND_BUDGET_MS / 1000));
    RtlZeroMemory(&Cb, sizeof(Cb));
    WideCharToMultiByte(CP_UTF8, 0, Session->Server, -1, Utf8, sizeof(Utf8) - 1, NULL, NULL);
    Utf8[sizeof(Utf8) - 1] = 0;
    WaitMs = Upcall->TimeoutMs ? Upcall->TimeoutMs : SMB2_RDR_BUDGET_MS;
    SmbcLog("smbc: link: reconnecting %S\n", Session->Server);
    Result = SmbcCredsReconnect(Session, Utf8, SmbcLinkCallback, &Cb, WaitMs);
    if (Result == 0)
    {
        Session->LinkState = SMBC_LINK_UP;
        Session->BackOffIndex = 0;
        Session->ReconnectAt = 0;
        Session->MaxReadSize = smb2_get_max_read_size(Session->Ctx);
        Status = SMBC_STATUS_SUCCESS;
    }
    else
    {
        SmbcLinkMarkDown(Session, TRUE, "the reconnect failed");
        Status = SmbcLinkStatus(Result);
    }
    LeaveCriticalSection(&Session->Lock);
    return Status;
}

/* READ's and QUERY_DIRECTORY's hook: an open of a dropped connection is disconnected, not a library error */
NTSTATUS
SmbcLinkCheckOpen(PSMBC_SESSION Session, UINT32 TreeId)
{
    ULONG i;

    if (SmbcLinkSocketDead(Session))
        SmbcLinkMarkDown(Session, TRUE, "the socket is gone");
    if (Session->LinkState == SMBC_LINK_DOWN)
        return SMBC_STATUS_CONNECTION_DISCONNECTED;
    for (i = 0; i < Session->TreeCount; i++)
        if (Session->Trees[i].TreeId == TreeId)
            return SMBC_STATUS_SUCCESS;
    return SMBC_STATUS_CONNECTION_DISCONNECTED;
}

/* the engine's hook after a command failed (engine.c, one line): a timeout or a disconnect on a
 * session means its server is not answering any more, so the next request reconnects under the
 * back-off instead of waiting the command budget again on the same dead context */
VOID
SmbcLinkCommandFailed(PSMBC_SESSION Session, NTSTATUS Status)
{
    if (Session == NULL || !Session->InUse || Session->Ctx == NULL)
        return;
    if (Status != SMBC_STATUS_IO_TIMEOUT && Status != SMBC_STATUS_CONNECTION_DISCONNECTED &&
        Status != SMBC_STATUS_NETWORK_UNREACHABLE && Status != SMBC_STATUS_CONNECTION_REFUSED)
        return;
    if (Session->LinkState == SMBC_LINK_DOWN)
        return;
    SmbcLinkMarkDown(Session, TRUE, "a command timed out or lost the connection");
}

/* iphlpapi's thread: the interface went, or came, or a row changed.
 * The callback must tolerate Row == NULL: this tree's iphlpapi reports "something changed, no row"
 * that way. Its MIB_IPINTERFACE_ROW never fills Connected, so a parameter change says nothing
 * about the media: only an interface that disappears is a drop here. Media loss without removal
 * is seen by the commands (POLLERR / the timeout) and goes through SmbcLinkMarkDown as well. */
static VOID WINAPI
SmbcLinkInterfaceChanged(PVOID Context, PMIB_IPINTERFACE_ROW Row, MIB_NOTIFICATION_TYPE Type)
{
    UNREFERENCED_PARAMETER(Context);
    if (Row == NULL || Type == MibInitialNotification || Type == MibAddInstance)
        return;
    SmbcLog("smbc: link: interface %lu (%s) %s\n", Row->InterfaceIndex,
            Row->Family == AF_INET6 ? "v6" : "v4",
            Type == MibDeleteInstance ? "removed" : Type == MibParameterNotification ? "changed" : "event");
    if (Type != MibDeleteInstance)
        return;
    SmbcLinkDropInterface(Row->InterfaceIndex, TRUE, "the interface was removed");
}

VOID
SmbcLinkStart(VOID)
{
    NETIO_STATUS Rc;

    g_InterfaceChange = NULL;
    Rc = NotifyIpInterfaceChange(AF_UNSPEC, SmbcLinkInterfaceChanged, NULL, FALSE, &g_InterfaceChange);
    if (Rc != NO_ERROR)
    {
        g_InterfaceChange = NULL;
        SmbcLog("smbc: link: NotifyIpInterfaceChange failed with %ld: a drop is seen by the commands only\n", (LONG)Rc);
    }
}

VOID
SmbcLinkStop(VOID)
{
    if (g_InterfaceChange != NULL)
    {
        CancelMibChangeNotify2(g_InterfaceChange);
        g_InterfaceChange = NULL;
    }
    /* the service stops: fail what waits (they complete with STATUS_CONNECTION_DISCONNECTED)
     * before the engine frees the sessions under them */
    SmbcLinkDropAll("the service stops");
}
