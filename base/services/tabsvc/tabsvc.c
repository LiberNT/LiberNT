/*
 * PROJECT:     LiberNT Text Input Management Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keeps ctfmon.exe running in every session with a signed-in user
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windows.h>
#include <winsvc.h>
#include <userenv.h>
#include <wtsapi32.h>

#define NTOS_MODE_USER
#include <ndk/rtlfuncs.h>

#define NDEBUG
#include <debug.h>

#define RESTART_DELAY 10000

typedef struct _INPUT_SESSION
{
    LIST_ENTRY Entry;
    DWORD SessionId;
    HANDLE EndEvent;
    HANDLE Thread;
} INPUT_SESSION, *PINPUT_SESSION;

static const WCHAR ServiceName[] = L"TextInputManagementService";
static SERVICE_STATUS_HANDLE StatusHandle;
static HANDLE StopEvent;
static CRITICAL_SECTION SessionLock;
static LIST_ENTRY SessionList;

static VOID
ReportState(DWORD State, DWORD Error)
{
    SERVICE_STATUS Status = { SERVICE_WIN32_SHARE_PROCESS, State };

    Status.dwWin32ExitCode = Error;
    if (State == SERVICE_RUNNING)
        Status.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN | SERVICE_ACCEPT_SESSIONCHANGE;
    if (State == SERVICE_START_PENDING || State == SERVICE_STOP_PENDING)
        Status.dwWaitHint = 30000;

    SetServiceStatus(StatusHandle, &Status);
}

static BOOL
PrepareMonitorToken(HANDLE Token)
{
    SID_IDENTIFIER_AUTHORITY LabelAuthority = { SECURITY_MANDATORY_LABEL_AUTHORITY };
    TOKEN_MANDATORY_LABEL Label = { { NULL, SE_GROUP_INTEGRITY } };
    ULONG UIAccess = TRUE;
    BOOL Success;

    if (!AllocateAndInitializeSid(&LabelAuthority, 1, SECURITY_MANDATORY_HIGH_RID, 0, 0, 0, 0, 0, 0, 0,
                                  &Label.Label.Sid))
    {
        return FALSE;
    }

    Success = SetTokenInformation(Token, TokenIntegrityLevel, &Label, sizeof(Label)) &&
              SetTokenInformation(Token, TokenUIAccess, &UIAccess, sizeof(UIAccess));
    FreeSid(Label.Label.Sid);
    return Success;
}

static HANDLE
StartMonitor(DWORD SessionId)
{
    static const WCHAR Name[] = L"\\ctfmon.exe";
    WCHAR Path[MAX_PATH], Desktop[] = L"winsta0\\default";
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process = { NULL };
    HANDLE UserToken, Token;
    PVOID Environment = NULL;
    UINT Length;

    Length = GetSystemDirectoryW(Path, ARRAYSIZE(Path));
    if (!Length || Length > ARRAYSIZE(Path) - ARRAYSIZE(Name))
        return NULL;
    CopyMemory(Path + Length, Name, sizeof(Name));

    if (!WTSQueryUserToken(SessionId, &UserToken))
    {
        DPRINT1("Session %lu has no user token, error %lu\n", SessionId, GetLastError());
        return NULL;
    }

    if (DuplicateTokenEx(UserToken, MAXIMUM_ALLOWED, NULL, SecurityIdentification, TokenPrimary, &Token))
    {
        Startup.lpDesktop = Desktop;
        if (!PrepareMonitorToken(Token) ||
            !CreateEnvironmentBlock(&Environment, Token, FALSE) ||
            !CreateProcessAsUserW(Token, Path, NULL, NULL, NULL, FALSE, CREATE_UNICODE_ENVIRONMENT, Environment, NULL,
                                  &Startup, &Process))
        {
            DPRINT1("Cannot start ctfmon.exe in session %lu, error %lu\n", SessionId, GetLastError());
        }

        if (Environment)
            DestroyEnvironmentBlock(Environment);
        CloseHandle(Token);
    }

    CloseHandle(UserToken);
    if (Process.hThread)
        CloseHandle(Process.hThread);
    return Process.hProcess;
}

static DWORD WINAPI
MonitorSession(PVOID Context)
{
    PINPUT_SESSION Session = Context;
    DWORD Delay = 0, ExitCode;
    HANDLE Waits[2];

    Waits[0] = Session->EndEvent;
    while ((Waits[1] = StartMonitor(Session->SessionId)) != NULL)
    {
        if (WaitForMultipleObjects(ARRAYSIZE(Waits), Waits, FALSE, INFINITE) == WAIT_OBJECT_0)
        {
            TerminateProcess(Waits[1], 0);
            CloseHandle(Waits[1]);
            break;
        }

        /* The end of the user's session also ends the process, with exit code 0 */
        if (!GetExitCodeProcess(Waits[1], &ExitCode))
            ExitCode = 0;
        CloseHandle(Waits[1]);
        if (ExitCode == 0 || WaitForSingleObject(Session->EndEvent, Delay) != WAIT_TIMEOUT)
            break;
        Delay = RESTART_DELAY;
    }

    return 0;
}

static VOID
FreeSession(PINPUT_SESSION Session)
{
    if (Session->Thread)
        CloseHandle(Session->Thread);
    if (Session->EndEvent)
        CloseHandle(Session->EndEvent);
    HeapFree(GetProcessHeap(), 0, Session);
}

static PINPUT_SESSION
FindSession(DWORD SessionId)
{
    PLIST_ENTRY Entry;

    for (Entry = SessionList.Flink; Entry != &SessionList; Entry = Entry->Flink)
    {
        PINPUT_SESSION Session = CONTAINING_RECORD(Entry, INPUT_SESSION, Entry);

        if (Session->SessionId == SessionId)
            return Session;
    }

    return NULL;
}

static VOID
EndSession(PINPUT_SESSION Session)
{
    RemoveEntryList(&Session->Entry);
    SetEvent(Session->EndEvent);
    WaitForSingleObject(Session->Thread, INFINITE);
    FreeSession(Session);
}

static VOID
AddSession(DWORD SessionId)
{
    PINPUT_SESSION Session;

    EnterCriticalSection(&SessionLock);
    if (!FindSession(SessionId) && WaitForSingleObject(StopEvent, 0) == WAIT_TIMEOUT)
    {
        Session = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Session));
        if (Session)
        {
            Session->SessionId = SessionId;
            Session->EndEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
            if (Session->EndEvent)
                Session->Thread = CreateThread(NULL, 0, MonitorSession, Session, 0, NULL);
            if (Session->Thread)
                InsertTailList(&SessionList, &Session->Entry);
            else
                FreeSession(Session);
        }
    }
    LeaveCriticalSection(&SessionLock);
}

static VOID
RemoveSession(DWORD SessionId)
{
    PINPUT_SESSION Session;

    EnterCriticalSection(&SessionLock);
    Session = FindSession(SessionId);
    if (Session)
        EndSession(Session);
    LeaveCriticalSection(&SessionLock);
}

static VOID
AddSignedInSessions(VOID)
{
    PWTS_SESSION_INFOW Sessions;
    DWORD Count, Index, Size;
    PWSTR User;

    if (!WTSEnumerateSessionsW(WTS_CURRENT_SERVER_HANDLE, 0, 1, &Sessions, &Count))
        return;

    for (Index = 0; Index < Count; Index++)
    {
        if (!Sessions[Index].SessionId ||
            !WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, Sessions[Index].SessionId, WTSUserName, &User,
                                         &Size))
        {
            continue;
        }

        if (User[0])
            AddSession(Sessions[Index].SessionId);
        WTSFreeMemory(User);
    }

    WTSFreeMemory(Sessions);
}

static DWORD WINAPI
HandleControl(DWORD Control, DWORD EventType, PVOID EventData, PVOID Context)
{
    PWTSSESSION_NOTIFICATION Notification = EventData;

    switch (Control)
    {
        case SERVICE_CONTROL_STOP:
        case SERVICE_CONTROL_SHUTDOWN:
            ReportState(SERVICE_STOP_PENDING, NO_ERROR);
            SetEvent(StopEvent);
            return NO_ERROR;

        case SERVICE_CONTROL_SESSIONCHANGE:
            if (EventType == WTS_SESSION_LOGON && Notification)
                AddSession(Notification->dwSessionId);
            else if (EventType == WTS_SESSION_LOGOFF && Notification)
                RemoveSession(Notification->dwSessionId);
            return NO_ERROR;

        case SERVICE_CONTROL_INTERROGATE:
            return NO_ERROR;
    }

    return ERROR_CALL_NOT_IMPLEMENTED;
}

VOID WINAPI
ServiceMain(DWORD ArgumentCount, PWSTR *Arguments)
{
    InitializeListHead(&SessionList);
    InitializeCriticalSection(&SessionLock);
    StopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);

    StatusHandle = RegisterServiceCtrlHandlerExW(ServiceName, HandleControl, NULL);
    if (StatusHandle && !StopEvent)
        ReportState(SERVICE_STOPPED, ERROR_NOT_ENOUGH_MEMORY);

    if (StatusHandle && StopEvent)
    {
        ReportState(SERVICE_RUNNING, NO_ERROR);
        AddSignedInSessions();
        WaitForSingleObject(StopEvent, INFINITE);

        EnterCriticalSection(&SessionLock);
        while (!IsListEmpty(&SessionList))
            EndSession(CONTAINING_RECORD(SessionList.Flink, INPUT_SESSION, Entry));
        LeaveCriticalSection(&SessionLock);

        ReportState(SERVICE_STOPPED, NO_ERROR);
    }
}

VOID WINAPI
SvchostPushServiceGlobals(PVOID Globals)
{
}
