/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sign-in never waits for the network drives, they come back once the service runs, and they stay until the programs have ended
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "base/system/winlogon/netdrives.c"
#include <hostcheck.h>
#include <stdlib.h>

#define USER    ((HANDLE)(ULONG_PTR)0x10)
#define OWN     ((HANDLE)(ULONG_PTR)0x18)
#define EVENT   ((HANDLE)(ULONG_PTR)0x20)
#define THREAD  ((HANDLE)(ULONG_PTR)0x30)
#define MANAGER ((SC_HANDLE)(ULONG_PTR)0x40)
#define SERVICE ((SC_HANDLE)(ULONG_PTR)0x50)

static LPTHREAD_START_ROUTINE Routine, Late;
static PVOID Argument;
static BOOL NoEvent, NoThread, NoService, NoUser, InThread, Impersonated, Cancelled, CancelledWait, Stuck, StuckClose, NoToken, NoMemory;
static DWORD Results[2];
static ULONG OwnToken, Handles, Restores, ServiceWaits, ThreadWaits, Ended, Cleared, LateCleared, Blocks;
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
BOOL WINAPI CloseHandle(HANDLE Handle)
{
    HOST_CHECK(Handle == OWN || Handle == EVENT || Handle == THREAD);
    OwnToken -= Handle == OWN;
    Handles--;
    return TRUE;
}

HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }

PVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes)
{
    HOST_CHECK(Flags == HEAP_ZERO_MEMORY);
    if (NoMemory)
        return NULL;
    Blocks++;
    return calloc(1, Bytes);
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, PVOID Block) { Blocks--; free(Block); return TRUE; }

HANDLE WINAPI GetCurrentProcess(VOID) { return (HANDLE)-1; }

BOOL WINAPI DuplicateHandle(HANDLE From, HANDLE Handle, HANDLE To, LPHANDLE Copy, DWORD Access, BOOL Inherit, DWORD Options)
{
    HOST_CHECK(Handle == USER && !Inherit && Options == DUPLICATE_SAME_ACCESS);
    if (NoToken)
        return FALSE;
    OwnToken++;
    Handles++;
    *Copy = OWN;
    return TRUE;
}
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
    if (Handle == EVENT)
    {
        HOST_CHECK(InThread && Timeout == 0);
        return Cancelled ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
    }
    HOST_CHECK(Handle == THREAD && (Cancelled || Routine == EndPrograms || Ended == 1));
    ThreadWaits++;
    if (Routine != EndPrograms && (Ended == 0 ? Stuck : StuckClose))
    {
        HOST_CHECK_MSG(Timeout != INFINITE, "a server that does not answer holds the sign-out");
        return WAIT_TIMEOUT;
    }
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
    HOST_CHECK(!Impersonated && (InThread ? Token == OWN && OwnToken : Token == USER));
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
    HOST_CHECK(Owner == NULL && Impersonated && (!StuckClose || InThread));
    if (InThread && (Ended == 0 || Late != NULL))
    {
        HOST_CHECK(Cancelled);
        LateCleared++;
        return NO_ERROR;
    }
    HOST_CHECK_MSG(Ended == 1 || NoThread, "programs still change files of the drives");
    Cleared++;
    return NO_ERROR;
}

static VOID Reset(DWORD First, DWORD Second)
{
    HOST_CHECK(Handles == 0 && Blocks == 0 && Routine == NULL && !Impersonated);
    NoEvent = NoThread = NoService = NoUser = Cancelled = CancelledWait = Stuck = StuckClose = NoToken = NoMemory = FALSE;
    Results[0] = First;
    Results[1] = Second;
    Restores = ServiceWaits = ThreadWaits = Ended = Cleared = LateCleared = 0;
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
    LPTHREAD_START_ROUTINE Kept;
    PVOID Context;

    /* the service runs already */
    Reset(NO_ERROR, NO_ERROR);
    SignIn(&Drives);
    RunThread();
    HOST_CHECK(Restores == 1 && ServiceWaits == 0);
    NetworkDrivesStop(&Drives);
    HOST_CHECK(Drives.Thread == NULL && Drives.Restore == NULL);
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
    Reset(NO_ERROR, NO_ERROR);
    NoToken = TRUE;
    HOST_CHECK(!NetworkDrivesStart(&Drives, USER));
    HOST_CHECK(Handles == 0 && Blocks == 0);
    Reset(NO_ERROR, NO_ERROR);
    NoMemory = TRUE;
    HOST_CHECK(!NetworkDrivesStart(&Drives, USER));
    HOST_CHECK(Handles == 0);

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

    /* a server that does not answer while its drives are closed: the thread does that without the sign-out */
    StuckClose = TRUE;
    NetworkDrivesClose(&Drives, EndPrograms, &UserSecurity, USER);
    HOST_CHECK(Ended == 1 && Cleared == 0 && ThreadWaits == 2 && OwnToken == 1 && Routine != NULL);
    RunThread();
    HOST_CHECK(Cleared == 1 && !OwnToken);
    Reset(NO_ERROR, NO_ERROR);
    NoToken = TRUE;
    NetworkDrivesClose(&Drives, EndPrograms, &UserSecurity, USER);
    HOST_CHECK(Ended == 1 && Cleared == 1);
    Reset(NO_ERROR, NO_ERROR);

    /* a server that does not answer holds the thread: the programs still end and the sign-out goes on */
    Stuck = TRUE;
    SignIn(&Drives);
    Kept = Routine;
    Context = Argument;
    NetworkDrivesClose(&Drives, EndPrograms, &UserSecurity, USER);
    HOST_CHECK(Ended == 1 && Cleared == 1 && Drives.Thread == NULL);
    /* the server answers when the user is gone: the thread has a token of its own, and takes back what it connected */
    HOST_CHECK(OwnToken == 1 && Restores == 0);
    Routine = Late = Kept;
    Argument = Context;
    RunThread();
    HOST_CHECK(Restores == 1 && LateCleared == 1 && !OwnToken && Handles == 0 && Blocks == 0);
    return HOST_CHECK_DONE();
}
