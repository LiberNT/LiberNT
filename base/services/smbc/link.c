/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     When a session connects, and what ends its connection from outside: the network, a sleep, the service's stop
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <netiodef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "smbc.h"

#define SMBC_RETRY_MAX_MS 8000

static HANDLE g_InterfaceChange;
static volatile LONG g_Stopping;

#define SMBC_TEND_MS 60000

static HANDLE g_Tend, g_TendStop;

BOOL
SmbcLinkUnreachable(NTSTATUS Status)
{
    switch ((ULONG)Status)
    {
    case SMBC_STATUS_IO_TIMEOUT:
    case SMBC_STATUS_CONNECTION_DISCONNECTED:
    case SMBC_STATUS_CONNECTION_REFUSED:
    case SMBC_STATUS_NETWORK_UNREACHABLE:
    case SMBC_STATUS_BAD_NETWORK_PATH:
        return TRUE;
    default:
        return FALSE;
    }
}

BOOL
SmbcLinkStopping(VOID)
{
    return InterlockedCompareExchange(&g_Stopping, 0, 0) != 0;
}

/* A server that was just found unreachable is not tried again for a moment: the callers that queued behind the
 * attempt get its answer instead of waiting out one of their own each. A user who offers an account is not made to
 * wait. */
NTSTATUS
SmbcLinkConnect(PSMBC_SESSION Session, const SMBC_CRED_RECORD *Offered, DWORD WaitMs)
{
    NTSTATUS Status;

    Status = SmbcConnectionAwake(Session, WaitMs);
    if (Status != SMBC_STATUS_SUCCESS)
        return SMBC_STATUS_BAD_NETWORK_PATH;
    if (Session->Connected)
        return SMBC_STATUS_SUCCESS;
    if (Offered == NULL && GetTickCount64() < Session->RetryAt)
        return Session->ConnectStatus;
    InterlockedExchange(&Session->ConnectState, SMBC_CONNECT_RUNNING);
    Status = SmbcLinkStopping() ? SMBC_STATUS_CONNECTION_DISCONNECTED :
             SmbcLogonConnect(Session, Offered, WaitMs);
    if (InterlockedExchange(&Session->ConnectState, SMBC_CONNECT_IDLE) == SMBC_CONNECT_ABORTED)
    {
        SmbcConnectionDrop(Session, "the connect was given up");
        return SMBC_STATUS_CONNECTION_DISCONNECTED;
    }
    if (Status == (NTSTATUS)SMBC_STATUS_IO_TIMEOUT || Status == (NTSTATUS)SMBC_STATUS_CONNECTION_REFUSED ||
        Status == (NTSTATUS)SMBC_STATUS_NETWORK_UNREACHABLE)
        Status = SMBC_STATUS_BAD_NETWORK_PATH;
    Session->ConnectStatus = Status;
    Session->RetryAt = 0;
    if (!SmbcLinkUnreachable(Status))
        Session->FailedConnects = 0;
    else
    {
        Session->RetryAt = GetTickCount64() + min(1000u << min(Session->FailedConnects, 16), SMBC_RETRY_MAX_MS);
        Session->FailedConnects++;
    }
    return Status;
}

static BOOL
SmbcLinkUsesInterface(PSMBC_SESSION Session, ULONG Index)
{
    struct addrinfo Hints, *Address = NULL;
    CHAR Utf8[SMBC_MAX_NAME * 3 + 1];
    DWORD Best = 0;
    BOOL Uses;

    if (WideCharToMultiByte(CP_UTF8, 0, Session->Server, -1, Utf8, sizeof(Utf8), NULL, NULL) <= 0)
        return TRUE;
    RtlZeroMemory(&Hints, sizeof(Hints));
    Hints.ai_family = AF_UNSPEC;
    Hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(Utf8, NULL, &Hints, &Address) != 0 || Address == NULL)
        return TRUE;
    Uses = GetBestInterfaceEx(Address->ai_addr, &Best) != NO_ERROR || Best == Index;
    freeaddrinfo(Address);
    return Uses;
}

/* the connections over the interface end, or all of them when Index is 0; a connect that is under way gives up */
static VOID
SmbcLinkDrop(ULONG Index, const char *Why)
{
    PSMBC_SESSION *Sessions;
    ULONG Count = SmbcSessionsSnapshot(&Sessions), i;

    for (i = 0; i < Count; i++)
    {
        PSMBC_SESSION Session = Sessions[i];

        if ((Index == 0 || SmbcLinkUsesInterface(Session, Index)) &&
            InterlockedCompareExchange(&Session->ConnectState, SMBC_CONNECT_ABORTED, SMBC_CONNECT_RUNNING) ==
            SMBC_CONNECT_IDLE)
        {
            EnterCriticalSection(&Session->Lock);
            SmbcConnectionDrop(Session, Why);
            Session->RetryAt = 0;
            WakeAllConditionVariable(&Session->Restored);
            LeaveCriticalSection(&Session->Lock);
        }
        SmbcSessionRelease(Session);
    }
    free(Sessions);
}

/* this tree's iphlpapi reports "something changed" with a NULL row */
static VOID WINAPI
SmbcLinkInterfaceChanged(PVOID Context, PMIB_IPINTERFACE_ROW Row, MIB_NOTIFICATION_TYPE Type)
{
    UNREFERENCED_PARAMETER(Context);
    if (Row != NULL && Type == MibDeleteInstance)
        SmbcLinkDrop(Row->InterfaceIndex, "the network interface was removed");
}

static DWORD WINAPI
SmbcLinkTend(PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    while (WaitForSingleObject(g_TendStop, SMBC_TEND_MS) == WAIT_TIMEOUT)
        SmbcLogonTend();
    return 0;
}

VOID
SmbcLinkStart(VOID)
{
    NETIO_STATUS Status;

    g_TendStop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (g_TendStop != NULL)
        g_Tend = CreateThread(NULL, 0, SmbcLinkTend, NULL, 0, NULL);

    InterlockedExchange(&g_Stopping, 0);
    Status = NotifyIpInterfaceChange(AF_UNSPEC, SmbcLinkInterfaceChanged, NULL, FALSE, &g_InterfaceChange);
    if (Status != NO_ERROR)
    {
        g_InterfaceChange = NULL;
        SmbcLog("smbc: no notice of network changes: %ld\n", (LONG)Status);
    }
}

/* no session connects after this: what waits for a server ends, and the reader threads with it */
VOID
SmbcLinkStop(VOID)
{
    if (g_InterfaceChange != NULL)
        CancelMibChangeNotify2(g_InterfaceChange);
    g_InterfaceChange = NULL;
    InterlockedExchange(&g_Stopping, 1);
    if (g_TendStop != NULL)
        SetEvent(g_TendStop);
    SmbcLinkDrop(0, "the service stops");
    if (g_Tend != NULL)
    {
        WaitForSingleObject(g_Tend, INFINITE);
        CloseHandle(g_Tend);
    }
    if (g_TendStop != NULL)
        CloseHandle(g_TendStop);
    g_Tend = g_TendStop = NULL;
}
