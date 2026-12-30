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

#define NETWORK_DRIVES_STOP_MS 5000
#define NETWORK_DRIVES_CLOSE_MS 10000

/* The thread and the session own it together: the thread can still wait for a server when the user is gone */
typedef struct _NETWORK_RESTORE
{
    LONG References;
    HANDLE Token;
    HANDLE Cancel;
} NETWORK_RESTORE, *PNETWORK_RESTORE;

/* A drive that connects; its thread frees it and has a reference */
typedef struct _NETWORK_DRIVE
{
    PNETWORK_RESTORE Restore;
    WCHAR Root[4];
} NETWORK_DRIVE, *PNETWORK_DRIVE;

static
VOID
NetworkRestoreRelease(
    _In_ PNETWORK_RESTORE Restore)
{
    LONG References = InterlockedDecrement(&Restore->References);

    assert(References >= 0);
    if (References != 0)
        return;
    if (Restore->Cancel != NULL)
        CloseHandle(Restore->Cancel);
    if (Restore->Token != NULL)
        CloseHandle(Restore->Token);
    HeapFree(GetProcessHeap(), 0, Restore);
}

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
    _In_ PNETWORK_RESTORE Restore)
{
    DWORD Error;

    if (!ImpersonateLoggedOnUser(Restore->Token))
        return GetLastError();
    Error = LntRestoreConnections();
    /* the sign-out has closed the connections already, without the ones that came back after it */
    if (WaitForSingleObject(Restore->Cancel, 0) == WAIT_OBJECT_0)
        WNetClearConnections(NULL);
    RevertToSelf();
    return Error;
}

static
PNETWORK_RESTORE
NetworkRestoreCreate(
    _In_ HANDLE Token)
{
    PNETWORK_RESTORE Restore = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Restore));

    if (Restore == NULL)
        return NULL;
    Restore->References = 1;
    if (!DuplicateHandle(GetCurrentProcess(), Token, GetCurrentProcess(), &Restore->Token, 0, FALSE, DUPLICATE_SAME_ACCESS))
        Restore->Token = NULL;
    else
        Restore->Cancel = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Restore->Cancel != NULL)
        return Restore;
    NetworkRestoreRelease(Restore);
    return NULL;
}

/* The thread has a reference of its own */
static
HANDLE
NetworkRestoreRun(
    _In_ PNETWORK_RESTORE Restore,
    _In_ LPTHREAD_START_ROUTINE Routine)
{
    HANDLE Thread;

    InterlockedIncrement(&Restore->References);
    Thread = CreateThread(NULL, 0, Routine, Restore, 0, NULL);
    if (Thread == NULL)
        NetworkRestoreRelease(Restore);
    return Thread;
}

static
DWORD
WINAPI
NetworkDriveConnectThread(
    _In_ PVOID Parameter)
{
    PNETWORK_DRIVE Drive = Parameter;

    if (ImpersonateLoggedOnUser(Drive->Restore->Token))
    {
        if (WaitForSingleObject(Drive->Restore->Cancel, 0) != WAIT_OBJECT_0)
            GetFileAttributesW(Drive->Root);
        RevertToSelf();
    }
    NetworkRestoreRelease(Drive->Restore);
    HeapFree(GetProcessHeap(), 0, Drive);
    return NO_ERROR;
}

static
HANDLE
NetworkDriveConnect(
    _In_ PNETWORK_RESTORE Restore,
    _In_ WCHAR Letter)
{
    PNETWORK_DRIVE Drive = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Drive));
    HANDLE Thread;

    if (Drive == NULL)
        return NULL;
    Drive->Restore = Restore;
    Drive->Root[0] = Letter;
    Drive->Root[1] = L':';
    Drive->Root[2] = L'\\';
    InterlockedIncrement(&Restore->References);
    Thread = CreateThread(NULL, 0, NetworkDriveConnectThread, Drive, 0, NULL);
    if (Thread == NULL)
    {
        NetworkRestoreRelease(Restore);
        HeapFree(GetProcessHeap(), 0, Drive);
    }
    return Thread;
}

/* Like Windows, sign-in connects the drives and does not leave that to their first use; no drive waits for the server of another */
static
VOID
NetworkDrivesConnect(
    _In_ PNETWORK_RESTORE Restore)
{
    HANDLE Handles[1 + 26];
    WCHAR Root[] = L"A:\\";
    ULONG Drives = 0, Count = 1, Letter;
    DWORD Wait;

    if (!ImpersonateLoggedOnUser(Restore->Token))
        return;
    for (Letter = 0; Letter < 26; Letter++)
    {
        Root[0] = (WCHAR)(L'A' + Letter);
        if (GetDriveTypeW(Root) == DRIVE_REMOTE)
            Drives |= 1 << Letter;
    }
    RevertToSelf();

    Handles[0] = Restore->Cancel;
    for (Letter = 0; Letter < 26; Letter++)
    {
        if (!(Drives & (1 << Letter)))
            continue;
        Handles[Count] = NetworkDriveConnect(Restore, (WCHAR)(L'A' + Letter));
        if (Handles[Count] != NULL)
            Count++;
    }
    while (Count > 1)
    {
        assert(Count <= ARRAYSIZE(Handles));
        Wait = WaitForMultipleObjects(Count, Handles, FALSE, INFINITE);
        if (Wait <= WAIT_OBJECT_0 || Wait >= WAIT_OBJECT_0 + Count)
            break;
        CloseHandle(Handles[Wait - WAIT_OBJECT_0]);
        Handles[Wait - WAIT_OBJECT_0] = Handles[--Count];
    }
    while (Count > 1)
    {
        CancelSynchronousIo(Handles[--Count]);
        CloseHandle(Handles[Count]);
    }
}

static
DWORD
WINAPI
NetworkDrivesThread(
    _In_ PVOID Parameter)
{
    PNETWORK_RESTORE Restore = Parameter;
    DWORD Error;

    Error = NetworkDrivesRestore(Restore);
    if (Error != NO_ERROR && NetworkDrivesWaitForService(Restore->Cancel))
        Error = NetworkDrivesRestore(Restore);
    NetworkDrivesConnect(Restore);
    NetworkRestoreRelease(Restore);
    return Error;
}

BOOL
NetworkDrivesStart(
    _Out_ PNETWORK_DRIVES Drives,
    _In_ HANDLE Token)
{
    PNETWORK_RESTORE Restore;

    assert(Token != NULL);
    ZeroMemory(Drives, sizeof(*Drives));
    Restore = NetworkRestoreCreate(Token);
    if (Restore == NULL)
        return FALSE;
    Drives->Thread = NetworkRestoreRun(Restore, NetworkDrivesThread);
    if (Drives->Thread == NULL)
    {
        NetworkRestoreRelease(Restore);
        return FALSE;
    }
    Drives->Restore = Restore;
    return TRUE;
}

static
VOID
NetworkDrivesClear(
    _In_ HANDLE Token)
{
    if (!ImpersonateLoggedOnUser(Token))
        return;
    WNetClearConnections(NULL);
    RevertToSelf();
}

static
DWORD
WINAPI
NetworkDrivesClearThread(
    _In_ PVOID Parameter)
{
    PNETWORK_RESTORE Restore = Parameter;

    NetworkDrivesClear(Restore->Token);
    NetworkRestoreRelease(Restore);
    return NO_ERROR;
}

/* Every drive of a server that does not answer takes its time, and the thread goes on with the rest without the user */
static
VOID
NetworkDrivesClearInTime(
    _In_ HANDLE Token)
{
    PNETWORK_RESTORE Restore = NetworkRestoreCreate(Token);
    HANDLE Thread = Restore != NULL ? NetworkRestoreRun(Restore, NetworkDrivesClearThread) : NULL;

    if (Restore != NULL)
        NetworkRestoreRelease(Restore);
    if (Thread == NULL)
    {
        NetworkDrivesClear(Token);
        return;
    }
    WaitForSingleObject(Thread, NETWORK_DRIVES_CLOSE_MS);
    CloseHandle(Thread);
}

/* The token may be closed after this */
VOID
NetworkDrivesStop(
    _Inout_ PNETWORK_DRIVES Drives)
{
    if (Drives->Thread == NULL)
        return;
    assert(Drives->Restore != NULL);
    SetEvent(Drives->Restore->Cancel);
    WaitForSingleObject(Drives->Thread, NETWORK_DRIVES_STOP_MS);
    CloseHandle(Drives->Thread);
    NetworkRestoreRelease(Drives->Restore);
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
    if (Token != NULL)
        NetworkDrivesClearInTime(Token);
}
