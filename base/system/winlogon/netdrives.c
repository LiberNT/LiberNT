/*
 * PROJECT:     LiberNT Winlogon
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The network drives of the user come back in the background
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <winsvc.h>
#include <libernt/undocmpr.h>
#include <assert.h>
#include <libernt/netrestore.h>
#include "netdrives.h"

static
BOOL
NetworkDrivesWaitForService(
    _In_ HANDLE Cancel)
{
    SC_HANDLE Manager, Service;
    DWORD State = 0;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (Manager == NULL)
        return FALSE;
    Service = OpenServiceW(Manager, LNT_NETWORK_SERVICE_NAME, SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS);
    if (Service != NULL)
    {
        State = WaitServiceState(Service, SERVICE_NOTIFY_RUNNING, INFINITE, Cancel);
        CloseServiceHandle(Service);
    }
    CloseServiceHandle(Manager);
    return State == SERVICE_RUNNING;
}

static
DWORD
NetworkDrivesRestore(
    _In_ HANDLE Token)
{
    DWORD Error;

    if (!ImpersonateLoggedOnUser(Token))
        return GetLastError();
    Error = LntRestoreConnections();
    RevertToSelf();
    return Error;
}

static
DWORD
WINAPI
NetworkDrivesThread(
    _In_ PVOID Parameter)
{
    PNETWORK_DRIVES Drives = Parameter;
    DWORD Error;

    Error = NetworkDrivesRestore(Drives->Token);
    if (Error != NO_ERROR && NetworkDrivesWaitForService(Drives->Cancel))
        Error = NetworkDrivesRestore(Drives->Token);
    return Error;
}

BOOL
NetworkDrivesStart(
    _Out_ PNETWORK_DRIVES Drives,
    _In_ HANDLE Token)
{
    assert(Token != NULL);
    ZeroMemory(Drives, sizeof(*Drives));
    Drives->Token = Token;
    Drives->Cancel = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Drives->Cancel == NULL)
        return FALSE;
    Drives->Thread = CreateThread(NULL, 0, NetworkDrivesThread, Drives, 0, NULL);
    if (Drives->Thread != NULL)
        return TRUE;
    CloseHandle(Drives->Cancel);
    Drives->Cancel = NULL;
    return FALSE;
}

/* The token may be closed after this */
VOID
NetworkDrivesStop(
    _Inout_ PNETWORK_DRIVES Drives)
{
    if (Drives->Thread == NULL)
        return;
    assert(Drives->Cancel != NULL);
    SetEvent(Drives->Cancel);
    WaitForSingleObject(Drives->Thread, INFINITE);
    CloseHandle(Drives->Thread);
    CloseHandle(Drives->Cancel);
    ZeroMemory(Drives, sizeof(*Drives));
}

/* A program that still runs changes its files until it ends, and these files go away with their drive */
VOID
NetworkDrivesClose(
    _Inout_ PNETWORK_DRIVES Drives,
    _In_ LPTHREAD_START_ROUTINE EndPrograms,
    _In_opt_ LPSECURITY_ATTRIBUTES Security,
    _In_opt_ HANDLE Token)
{
    HANDLE Thread;

    NetworkDrivesStop(Drives);
    Thread = CreateThread(Security, 0, EndPrograms, Token, 0, NULL);
    if (Thread != NULL)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    if (Token != NULL && ImpersonateLoggedOnUser(Token))
    {
        WNetClearConnections(NULL);
        RevertToSelf();
    }
}
