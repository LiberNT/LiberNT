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
#define DRIVE_THREADS 0x100
#define MANAGER ((SC_HANDLE)(ULONG_PTR)0x40)
#define SERVICE ((SC_HANDLE)(ULONG_PTR)0x50)

static LPTHREAD_START_ROUTINE Routine, Late;
static PVOID Argument;
static BOOL NoEvent, NoThread, NoService, NoUser, InThread, Impersonated, Cancelled, CancelledWait, Stuck, StuckClose, NoToken, NoMemory;
static DWORD Results[2];
static ULONG OwnToken, Handles, Restores, ServiceWaits, ThreadWaits, Ended, Cleared, LateCleared, Blocks, DriveCount, Interrupted;
static PNETWORK_DRIVE Drives[4];
static BOOL SignOut, NoDriveThread;
static CHAR Opened[8];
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
    HOST_CHECK(Handle == OWN || Handle == EVENT || Handle == THREAD ||
               (ULONG_PTR)Handle - DRIVE_THREADS < DriveCount);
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
    if (Start == NetworkDriveConnectThread)
    {
        HOST_CHECK(InThread && !Impersonated && DriveCount < _countof(Drives));
        if (NoDriveThread)
            return NULL;
        Drives[DriveCount] = Context;
        Handles++;
        return (HANDLE)(ULONG_PTR)(DRIVE_THREADS + DriveCount++);
    }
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

/* C: is a disk, F:, P: and Z: are network drives, and the server of F: does not answer until the wait for it is cancelled */
UINT WINAPI GetDriveTypeW(LPCWSTR Root)
{
    HOST_CHECK(InThread && Impersonated && Restores != 0 && Root[0] >= 'A' && Root[0] <= 'Z');
    HOST_CHECK(Root[1] == ':' && Root[2] == '\\' && Root[3] == 0);
    return Root[0] == 'C' ? DRIVE_FIXED : Root[0] == 'F' || Root[0] == 'P' || Root[0] == 'Z' ? DRIVE_REMOTE : DRIVE_NO_ROOT_DIR;
}

DWORD WINAPI GetFileAttributesW(LPCWSTR Name)
{
    size_t Count = strlen(Opened);

    HOST_CHECK(InThread && Impersonated && !Cancelled && Count < sizeof(Opened) - 1);
    HOST_CHECK(Name[1] == ':' && Name[2] == '\\' && Name[3] == 0);
    Opened[Count] = (CHAR)Name[0];
    return Name[0] == 'P' ? INVALID_FILE_ATTRIBUTES : FILE_ATTRIBUTE_DIRECTORY;
}

static VOID RunDrive(ULONG Index)
{
    PNETWORK_DRIVE Drive = Drives[Index];

    HOST_CHECK(Drive != NULL && InThread && !Impersonated);
    Drives[Index] = NULL;
    NetworkDriveConnectThread(Drive);
}

/* the other drives end in turn, and then the user signs out, or the server of F: answers after all */
DWORD WINAPI WaitForMultipleObjects(DWORD Count, const HANDLE *Objects, BOOL All, DWORD Timeout)
{
    DWORD i, Dead = 0;

    HOST_CHECK(InThread && !Impersonated && !All && Timeout == INFINITE && Count > 1 && Objects[0] == EVENT);
    for (i = 1; i < Count; i++)
    {
        ULONG Index = (ULONG)((ULONG_PTR)Objects[i] - DRIVE_THREADS);

        HOST_CHECK(Index < DriveCount && Drives[Index] != NULL);
        if (Drives[Index]->Root[0] == 'F')
        {
            Dead = i;
            continue;
        }
        RunDrive(Index);
        return WAIT_OBJECT_0 + i;
    }
    HOST_CHECK(Dead != 0);
    if (SignOut)
    {
        Cancelled = TRUE;
        return WAIT_OBJECT_0;
    }
    RunDrive((ULONG)((ULONG_PTR)Objects[Dead] - DRIVE_THREADS));
    return WAIT_OBJECT_0 + Dead;
}

BOOL WINAPI CancelSynchronousIo(HANDLE Thread)
{
    ULONG Index = (ULONG)((ULONG_PTR)Thread - DRIVE_THREADS);

    HOST_CHECK(InThread && Cancelled && Index < DriveCount && Drives[Index] != NULL && Drives[Index]->Root[0] == 'F');
    Interrupted++;
    return TRUE;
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
    Restores = ServiceWaits = ThreadWaits = Ended = Cleared = LateCleared = DriveCount = Interrupted = 0;
    SignOut = NoDriveThread = FALSE;
    ZeroMemory(Opened, sizeof(Opened));
}

static VOID SignIn(PNETWORK_DRIVES Drives)
{
    HOST_CHECK(NetworkDrivesStart(Drives, USER));
    /* sign-in goes on here with nothing asked and nothing waited for */
    HOST_CHECK(Restores == 0 && ServiceWaits == 0 && ThreadWaits == 0 && Routine != NULL);
}

int main(void)
{
    NETWORK_DRIVES Session;
    LPTHREAD_START_ROUTINE Kept;
    PVOID Context;

    /* the service runs already */
    Reset(NO_ERROR, NO_ERROR);
    SignIn(&Session);
    RunThread();
    HOST_CHECK(Restores == 1 && ServiceWaits == 0);
    HOST_CHECK_MSG(!strcmp(Opened, "PZF"), "connected without a program that uses them: %s", Opened);
    NetworkDrivesStop(&Session);
    HOST_CHECK(Session.Thread == NULL && Session.Restore == NULL);
    NetworkDrivesStop(&Session);
    HOST_CHECK(ThreadWaits == 1);

    /* the service starts after the sign-in */
    Reset(ERROR_NO_NETWORK, NO_ERROR);
    SignIn(&Session);
    RunThread();
    HOST_CHECK(Restores == 2 && ServiceWaits == 1);
    NetworkDrivesStop(&Session);

    HOST_CHECK(!strcmp(Opened, "PZF"));

    /* the user signs out while a server does not answer: the others are connected, and nothing waits for that one */
    Reset(NO_ERROR, NO_ERROR);
    SignOut = TRUE;
    SignIn(&Session);
    RunThread();
    HOST_CHECK_MSG(!strcmp(Opened, "PZ"), "connected: %s", Opened);
    HOST_CHECK(Interrupted == 1 && DriveCount == 3 && Drives[0] != NULL);
    NetworkDrivesStop(&Session);
    HOST_CHECK(OwnToken == 1 && Blocks == 2);
    InThread = TRUE;
    RunDrive(0);
    InThread = FALSE;
    HOST_CHECK_MSG(!strcmp(Opened, "PZ"), "connected after the sign-out: %s", Opened);

    Reset(NO_ERROR, NO_ERROR);
    NoDriveThread = TRUE;
    SignIn(&Session);
    RunThread();
    HOST_CHECK(Restores == 1 && Opened[0] == 0);
    NetworkDrivesStop(&Session);

    /* a drive that cannot come back is not tried for ever */
    Reset(ERROR_BAD_PROVIDER, ERROR_BAD_PROVIDER);
    SignIn(&Session);
    RunThread();
    HOST_CHECK(Restores == 2 && ServiceWaits == 1);
    HOST_CHECK_MSG(!strcmp(Opened, "PZF"), "one drive keeps the others from connecting: %s", Opened);
    NetworkDrivesStop(&Session);

    /* the user signs out before the service runs */
    Reset(ERROR_NO_NETWORK, NO_ERROR);
    SignIn(&Session);
    NetworkDrivesStop(&Session);
    HOST_CHECK(Restores == 1 && ServiceWaits == 1 && CancelledWait);

    Reset(ERROR_NO_NETWORK, NO_ERROR);
    NoService = TRUE;
    SignIn(&Session);
    RunThread();
    HOST_CHECK(Restores == 1 && ServiceWaits == 0);
    NetworkDrivesStop(&Session);

    Reset(NO_ERROR, NO_ERROR);
    NoUser = TRUE;
    SignIn(&Session);
    RunThread();
    HOST_CHECK(Restores == 0);
    NetworkDrivesStop(&Session);

    Reset(NO_ERROR, NO_ERROR);
    NoEvent = TRUE;
    HOST_CHECK(!NetworkDrivesStart(&Session, USER));
    NetworkDrivesStop(&Session);
    Reset(NO_ERROR, NO_ERROR);
    NoThread = TRUE;
    HOST_CHECK(!NetworkDrivesStart(&Session, USER));
    NetworkDrivesStop(&Session);
    HOST_CHECK(Handles == 0 && ThreadWaits == 0);
    Reset(NO_ERROR, NO_ERROR);
    NoToken = TRUE;
    HOST_CHECK(!NetworkDrivesStart(&Session, USER));
    HOST_CHECK(Handles == 0 && Blocks == 0);
    Reset(NO_ERROR, NO_ERROR);
    NoMemory = TRUE;
    HOST_CHECK(!NetworkDrivesStart(&Session, USER));
    HOST_CHECK(Handles == 0);

    /* the sign-out, also while the drives come back, and when something of it cannot be done */
    Reset(ERROR_NO_NETWORK, NO_ERROR);
    SignIn(&Session);
    NetworkDrivesClose(&Session, EndPrograms, &UserSecurity, USER);
    HOST_CHECK(Restores == 1 && Ended == 1 && Cleared == 1 && Session.Thread == NULL);
    Reset(NO_ERROR, NO_ERROR);
    NoThread = TRUE;
    NetworkDrivesClose(&Session, EndPrograms, &UserSecurity, USER);
    HOST_CHECK(Ended == 0 && Cleared == 1);
    Reset(NO_ERROR, NO_ERROR);
    NoUser = TRUE;
    NetworkDrivesClose(&Session, EndPrograms, &UserSecurity, USER);
    HOST_CHECK(Ended == 1 && Cleared == 0);
    Reset(NO_ERROR, NO_ERROR);
    NetworkDrivesClose(&Session, EndPrograms, &UserSecurity, NULL);
    HOST_CHECK(Ended == 1 && Cleared == 0);
    Reset(NO_ERROR, NO_ERROR);

    /* a server that does not answer while its drives are closed: the thread does that without the sign-out */
    StuckClose = TRUE;
    NetworkDrivesClose(&Session, EndPrograms, &UserSecurity, USER);
    HOST_CHECK(Ended == 1 && Cleared == 0 && ThreadWaits == 2 && OwnToken == 1 && Routine != NULL);
    RunThread();
    HOST_CHECK(Cleared == 1 && !OwnToken);
    Reset(NO_ERROR, NO_ERROR);
    NoToken = TRUE;
    NetworkDrivesClose(&Session, EndPrograms, &UserSecurity, USER);
    HOST_CHECK(Ended == 1 && Cleared == 1);
    Reset(NO_ERROR, NO_ERROR);

    /* a server that does not answer holds the thread: the programs still end and the sign-out goes on */
    Stuck = TRUE;
    SignIn(&Session);
    Kept = Routine;
    Context = Argument;
    NetworkDrivesClose(&Session, EndPrograms, &UserSecurity, USER);
    HOST_CHECK(Ended == 1 && Cleared == 1 && Session.Thread == NULL);
    /* the server answers when the user is gone: the thread has a token of its own, and takes back what it connected */
    HOST_CHECK(OwnToken == 1 && Restores == 0);
    Routine = Late = Kept;
    Argument = Context;
    RunThread();
    HOST_CHECK(Restores == 1 && LateCleared == 1 && !OwnToken && Handles == 0 && Blocks == 0);
    return HOST_CHECK_DONE();
}
