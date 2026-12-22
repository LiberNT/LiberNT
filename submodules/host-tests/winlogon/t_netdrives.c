/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sign-in never waits for the network drives, they come back once the service runs, and they stay until the programs have ended
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "base/system/winlogon/netdrives.c"
#include <hostcheck.h>

#define USER    ((HANDLE)(ULONG_PTR)0x10)
#define EVENT   ((HANDLE)(ULONG_PTR)0x20)
#define THREAD  ((HANDLE)(ULONG_PTR)0x30)
#define MANAGER ((SC_HANDLE)(ULONG_PTR)0x40)
#define SERVICE ((SC_HANDLE)(ULONG_PTR)0x50)

static LPTHREAD_START_ROUTINE Routine;
static PVOID Argument;
static BOOL NoEvent, NoThread, NoService, NoUser, InThread, Impersonated, Cancelled, CancelledWait;
static DWORD Results[2];
static ULONG Handles, Restores, ServiceWaits, ThreadWaits, Ended, Cleared;
static SECURITY_ATTRIBUTES UserSecurity;
static DWORD WINAPI EndPrograms(PVOID Token);

static VOID RunThread(VOID)
{
    LPTHREAD_START_ROUTINE Run = Routine;

    Routine = NULL;
    InThread = TRUE;
    if (Run != NULL)
        Run(Argument);
    InThread = FALSE;
}

DWORD WINAPI GetLastError(VOID) { return ERROR_NOT_ENOUGH_MEMORY; }
BOOL WINAPI CloseHandle(HANDLE Handle) { HOST_CHECK(Handle == EVENT || Handle == THREAD); Handles--; return TRUE; }
BOOL WINAPI CloseServiceHandle(SC_HANDLE Handle) { HOST_CHECK(Handle == MANAGER || Handle == SERVICE); Handles--; return TRUE; }
BOOL WINAPI SetEvent(HANDLE Event) { HOST_CHECK(Event == EVENT); Cancelled = TRUE; return TRUE; }

HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Security, BOOL Manual, BOOL State, LPCWSTR Name)
{
    HOST_CHECK(Manual && !State);
    if (NoEvent)
        return NULL;
    Handles++;
    return EVENT;
}

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES Security, SIZE_T Stack, LPTHREAD_START_ROUTINE Start, LPVOID Context,
                           DWORD Flags, LPDWORD Id)
{
    HOST_CHECK(Security == (Start == EndPrograms ? &UserSecurity : NULL));
    if (NoThread)
        return NULL;
    Routine = Start;
    Argument = Context;
    Handles++;
    return THREAD;
}

DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Timeout)
{
    HOST_CHECK(Handle == THREAD && (Cancelled || Routine == EndPrograms) && Timeout == INFINITE);
    ThreadWaits++;
    RunThread();
    return WAIT_OBJECT_0;
}

SC_HANDLE WINAPI OpenSCManagerW(LPCWSTR Machine, LPCWSTR Database, DWORD Access)
{
    HOST_CHECK(InThread && !Impersonated);
    Handles++;
    return MANAGER;
}

SC_HANDLE WINAPI OpenServiceW(SC_HANDLE Manager, LPCWSTR Name, DWORD Access)
{
    HOST_CHECK(Manager == MANAGER && Name[0] == 's' && (Access & SERVICE_QUERY_CONFIG) && (Access & SERVICE_QUERY_STATUS));
    if (NoService)
        return NULL;
    Handles++;
    return SERVICE;
}

DWORD WINAPI WaitServiceState(SC_HANDLE Service, DWORD Notify, DWORD Timeout, HANDLE Cancel)
{
    HOST_CHECK(InThread && !Impersonated && Service == SERVICE && Cancel == EVENT);
    HOST_CHECK(Notify == SERVICE_NOTIFY_RUNNING && Timeout == INFINITE);
    ServiceWaits++;
    CancelledWait = Cancelled;
    return Cancelled ? 0 : SERVICE_RUNNING;
}

BOOL WINAPI ImpersonateLoggedOnUser(HANDLE Token)
{
    HOST_CHECK(Token == USER && !Impersonated);
    Impersonated = !NoUser;
    return Impersonated;
}

BOOL WINAPI RevertToSelf(VOID) { HOST_CHECK(Impersonated); Impersonated = FALSE; return TRUE; }

DWORD WINAPI LntRestoreConnections(VOID)
{
    HOST_CHECK(InThread && Impersonated && Restores < 2);
    return Results[Restores++];
}

static DWORD WINAPI EndPrograms(PVOID Token)
{
    HOST_CHECK(InThread && (Token == USER || Token == NULL) && !Impersonated);
    HOST_CHECK_MSG(Cleared == 0, "the drives are gone while programs run");
    Ended++;
    return TRUE;
}

DWORD WINAPI WNetClearConnections(HWND Owner)
{
    HOST_CHECK(Owner == NULL && Impersonated && !InThread);
    HOST_CHECK_MSG(Ended == 1 || NoThread, "programs still change files of the drives");
    Cleared++;
    return NO_ERROR;
}

static VOID Reset(DWORD First, DWORD Second)
{
    HOST_CHECK(Handles == 0 && Routine == NULL && !Impersonated);
    NoEvent = NoThread = NoService = NoUser = Cancelled = CancelledWait = FALSE;
    Results[0] = First;
    Results[1] = Second;
    Restores = ServiceWaits = ThreadWaits = Ended = Cleared = 0;
}

static VOID SignIn(PNETWORK_DRIVES Drives)
{
    HOST_CHECK(NetworkDrivesStart(Drives, USER));
    /* sign-in goes on here with nothing asked and nothing waited for */
    HOST_CHECK(Restores == 0 && ServiceWaits == 0 && ThreadWaits == 0 && Routine != NULL);
}

int main(void)
{
    NETWORK_DRIVES Drives;

    /* the service runs already */
    Reset(NO_ERROR, NO_ERROR);
    SignIn(&Drives);
    RunThread();
    HOST_CHECK(Restores == 1 && ServiceWaits == 0);
    NetworkDrivesStop(&Drives);
    HOST_CHECK(Drives.Thread == NULL && Drives.Cancel == NULL);
    NetworkDrivesStop(&Drives);
    HOST_CHECK(ThreadWaits == 1);

    /* the service starts after the sign-in */
    Reset(ERROR_NO_NETWORK, NO_ERROR);
    SignIn(&Drives);
    RunThread();
    HOST_CHECK(Restores == 2 && ServiceWaits == 1);
    NetworkDrivesStop(&Drives);

    /* a drive that cannot come back is not tried for ever */
    Reset(ERROR_BAD_PROVIDER, ERROR_BAD_PROVIDER);
    SignIn(&Drives);
    RunThread();
    HOST_CHECK(Restores == 2 && ServiceWaits == 1);
    NetworkDrivesStop(&Drives);

    /* the user signs out before the service runs */
    Reset(ERROR_NO_NETWORK, NO_ERROR);
    SignIn(&Drives);
    NetworkDrivesStop(&Drives);
    HOST_CHECK(Restores == 1 && ServiceWaits == 1 && CancelledWait);

    Reset(ERROR_NO_NETWORK, NO_ERROR);
    NoService = TRUE;
    SignIn(&Drives);
    RunThread();
    HOST_CHECK(Restores == 1 && ServiceWaits == 0);
    NetworkDrivesStop(&Drives);

    Reset(NO_ERROR, NO_ERROR);
    NoUser = TRUE;
    SignIn(&Drives);
    RunThread();
    HOST_CHECK(Restores == 0);
    NetworkDrivesStop(&Drives);

    Reset(NO_ERROR, NO_ERROR);
    NoEvent = TRUE;
    HOST_CHECK(!NetworkDrivesStart(&Drives, USER));
    NetworkDrivesStop(&Drives);
    Reset(NO_ERROR, NO_ERROR);
    NoThread = TRUE;
    HOST_CHECK(!NetworkDrivesStart(&Drives, USER));
    NetworkDrivesStop(&Drives);
    HOST_CHECK(Handles == 0 && ThreadWaits == 0);

    /* the sign-out, also while the drives come back, and when something of it cannot be done */
    Reset(ERROR_NO_NETWORK, NO_ERROR);
    SignIn(&Drives);
    NetworkDrivesClose(&Drives, EndPrograms, &UserSecurity, USER);
    HOST_CHECK(Restores == 1 && Ended == 1 && Cleared == 1 && Drives.Thread == NULL);
    Reset(NO_ERROR, NO_ERROR);
    NoThread = TRUE;
    NetworkDrivesClose(&Drives, EndPrograms, &UserSecurity, USER);
    HOST_CHECK(Ended == 0 && Cleared == 1);
    Reset(NO_ERROR, NO_ERROR);
    NoUser = TRUE;
    NetworkDrivesClose(&Drives, EndPrograms, &UserSecurity, USER);
    HOST_CHECK(Ended == 1 && Cleared == 0);
    Reset(NO_ERROR, NO_ERROR);
    NetworkDrivesClose(&Drives, EndPrograms, &UserSecurity, NULL);
    HOST_CHECK(Ended == 1 && Cleared == 0);
    Reset(NO_ERROR, NO_ERROR);
    return HOST_CHECK_DONE();
}
