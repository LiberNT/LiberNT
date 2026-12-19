/*
 * PROJECT:     LiberNT Winlogon
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Session taken over by a Remote Desktop client and the lock display of the console
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "winlogon.h"

#include <winsvc.h>
#include <sddl.h>
#include <wtsapi32.h>
#include <winsvc_undoc.h>
#include <libernt/wtssession.h>
#include <remoteconsole.h>

/* MS-RDPBCGR 2.2.1.11.1.1.1 and 2.2.10.1.1.4 */
#define ERRINFO_RPC_INITIATED_DISCONNECT 0x00000001
#define ERRINFO_LOGOFF_BY_USER           0x0000000C
#define LOGON_MSG_DISCONNECT_REFUSED     0xFFFFFFF9
#define LOGON_MSG_BUMP_OPTIONS           0xFFFFFFFB
#define LOGON_MSG_SESSION_TERMINATE      0xFFFFFFFD
#define LOGON_FAILED_OTHER               0x00000002
#define LOGON_WARNING                    0x00000003

static PWLSESSION RemoteSession;
static DWORD RemoteSessionId;
static BOOL RemoteConnected;
static BOOL RemoteLeftSession;
static HANDLE RemoteLogonDone;
static BOOL RemoteLogonPending;
static WCHAR RemoteLogonUser[257];
static WCHAR RemoteLogonDomain[256];
static WCHAR RemoteLogonPassword[256];
static BOOL RemoteContention;
static BOOL RemoteContentionLogon;
static BOOL RemoteBusyQuestion;
static ULONG RemoteContentionConnection;
static UCHAR RemoteContentionSid[SECURITY_MAX_SID_SIZE];
static WCHAR RemoteContentionUser[514];

static
VOID
NotifyWindows(
    _In_ DWORD Event)
{
    NtUserCallTwoParam(Event, RemoteSessionId, ROS_WTS_NOTIFY);
}

/* FIXME: Windows 11 sends the windows of a session that connects WM_TIMECHANGE twice; where the second comes from is unknown */
static
VOID
NotifyTimeChange(VOID)
{
    DWORD Recipients = BSM_APPLICATIONS | BSM_ALLDESKTOPS;

    if (BroadcastSystemMessageW(BSF_POSTMESSAGE | BSF_FORCEIFHUNG, &Recipients, WM_TIMECHANGE, 0, 0) < 0)
        ERR("WL: Cannot tell session %lu that the time may have changed: %lu\n", RemoteSessionId, GetLastError());
}

static
VOID
CallSessionState(
    _Inout_ PSESSION_STATE_MESSAGE Message);

static
VOID
NotifyServices(
    _In_ DWORD Event,
    _In_ DWORD SessionId)
{
    WTSSESSION_NOTIFICATION Notification = { sizeof(Notification), SessionId };
    LPENUM_SERVICE_STATUS_PROCESSW Services = NULL;
    SESSION_STATE_MESSAGE Message;
    SERVICE_STATUS_HANDLE hStatus;
    SC_HANDLE hManager;
    DWORD Size = 0, Count = 0, Resume = 0, i;

    if (Event == WTS_CONSOLE_DISCONNECT || Event == WTS_REMOTE_DISCONNECT)
    {
        RtlZeroMemory(&Message, sizeof(Message));
        Message.Code = SESSION_STATE_DISCONNECTED;
        CallSessionState(&Message);
    }

    hManager = OpenSCManagerW(NULL, SERVICES_ACTIVE_DATABASEW, SC_MANAGER_CONNECT | SC_MANAGER_ENUMERATE_SERVICE);
    if (!hManager)
        return;
    if (!EnumServicesStatusExW(hManager, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_ACTIVE, NULL, 0,
                               &Size, &Count, &Resume, NULL) &&
        GetLastError() == ERROR_MORE_DATA)
    {
        Services = HeapAlloc(GetProcessHeap(), 0, Size);
        Resume = 0;
        if (Services && !EnumServicesStatusExW(hManager, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_ACTIVE,
                                               (PBYTE)Services, Size, &Size, &Count, &Resume, NULL))
        {
            Count = 0;
        }
    }
    for (i = 0; Services && i < Count; i++)
    {
        if (Services[i].ServiceStatusProcess.dwCurrentState != SERVICE_RUNNING ||
            !(Services[i].ServiceStatusProcess.dwControlsAccepted & SERVICE_ACCEPT_SESSIONCHANGE))
        {
            continue;
        }
        if (I_ScValidatePnpService(NULL, Services[i].lpServiceName, &hStatus) == ERROR_SUCCESS)
            I_ScSendPnPMessage(hStatus, SERVICE_CONTROL_SESSIONCHANGE, Event, &Notification);
    }
    if (Services)
        HeapFree(GetProcessHeap(), 0, Services);
    CloseServiceHandle(hManager);
}

static
BOOL
IsSystemService(
    _In_ DWORD ProcessId);

static SRWLOCK ReportLock = SRWLOCK_INIT;
static ULONG ReportedRemote;
static ULONG ReportedConnection;
static HANDLE ReportedToken;

/* A session state the session manager is not running to take is reported again when it starts */
static
VOID
CallSessionState(
    _Inout_ PSESSION_STATE_MESSAGE Message)
{
    DWORD Length, Server = 0, Mode = PIPE_READMODE_MESSAGE;
    HANDLE Pipe;

    Pipe = CreateFileW(SESSION_STATE_PIPE, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                       SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
    if (Pipe == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PIPE_BUSY && WaitNamedPipeW(SESSION_STATE_PIPE, 5000))
    {
        Pipe = CreateFileW(SESSION_STATE_PIPE, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                           SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
    }
    if (Pipe == INVALID_HANDLE_VALUE)
        return;
    if (!GetNamedPipeServerProcessId(Pipe, &Server) || !IsSystemService(Server) ||
        !SetNamedPipeHandleState(Pipe, &Mode, NULL, NULL) ||
        !WriteFile(Pipe, Message, sizeof(*Message), &Length, NULL) ||
        !ReadFile(Pipe, Message, sizeof(*Message), &Length, NULL) || Length != sizeof(*Message))
    {
        ERR("WL: The session manager did not take the state of session %lu\n", RemoteSessionId);
    }
    else if (Message->Status != ERROR_SUCCESS)
    {
        ERR("WL: The session manager refused the state of session %lu: %lu\n", RemoteSessionId, Message->Status);
    }
    CloseHandle(Pipe);
}

static
VOID
ReportSessionState(VOID)
{
    SESSION_STATE_MESSAGE Message;

    AcquireSRWLockExclusive(&ReportLock);
    RtlZeroMemory(&Message, sizeof(Message));
    Message.Code = ReportedToken ? SESSION_STATE_LOGON : SESSION_STATE_LOGOFF;
    Message.Token = (ULONG64)(ULONG_PTR)ReportedToken;
    CallSessionState(&Message);
    RtlZeroMemory(&Message, sizeof(Message));
    Message.Code = SESSION_STATE_REMOTE;
    Message.Flags = ReportedRemote;
    Message.Connection = ReportedConnection;
    CallSessionState(&Message);
    ReleaseSRWLockExclusive(&ReportLock);
}

static
VOID
SetRemoteRecord(
    _In_ BOOL Present,
    _In_ BOOL Connected,
    _In_ ULONG Connection)
{
    SESSION_STATE_MESSAGE Message;

    AcquireSRWLockExclusive(&ReportLock);
    ReportedRemote = Present ? SESSION_STATE_REMOTE_PRESENT : 0;
    if (Present && Connected)
        ReportedRemote |= SESSION_STATE_REMOTE_CONNECTED;
    ReportedConnection = (Present && Connected) ? Connection : 0;
    RtlZeroMemory(&Message, sizeof(Message));
    Message.Code = SESSION_STATE_REMOTE;
    Message.Flags = ReportedRemote;
    Message.Connection = ReportedConnection;
    CallSessionState(&Message);
    ReleaseSRWLockExclusive(&ReportLock);
}

static
BOOL
WriteRemoteMessage(
    _In_ HANDLE Pipe,
    _In_ PREMOTE_CONSOLE_MESSAGE Message)
{
    OVERLAPPED Overlapped = { 0 };
    DWORD Written = 0;
    BOOL bRet;

    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Overlapped.hEvent)
        return FALSE;
    bRet = WriteFile(Pipe, Message, sizeof(*Message), NULL, &Overlapped) || GetLastError() == ERROR_IO_PENDING;
    bRet = bRet && GetOverlappedResult(Pipe, &Overlapped, &Written, TRUE) && Written == sizeof(*Message);
    CloseHandle(Overlapped.hEvent);
    return bRet;
}

typedef struct _QUESTION
{
    HDESK Desktop;
    PCWSTR Text;
    PCWSTR Caption;
    UINT Type;
    DWORD Timeout;
    INT Answer;
} QUESTION, *PQUESTION;

static
DWORD
WINAPI
QuestionThread(
    _In_ PVOID Parameter)
{
    PQUESTION Question = Parameter;

    if (!Question->Desktop || SetThreadDesktop(Question->Desktop))
        Question->Answer = MessageBoxTimeoutW(NULL, Question->Text, Question->Caption, Question->Type, 0,
                                              Question->Timeout);
    return 0;
}

static
INT
AskOnDesktop(
    _In_opt_ HDESK Desktop,
    _In_ UINT TextId,
    _In_ UINT CaptionId,
    _In_ PCWSTR Name,
    _In_ UINT Type,
    _In_ DWORD Timeout)
{
    WCHAR Format[512], Text[1024], Caption[128];
    QUESTION Question = { Desktop, Text, Caption, Type, Timeout, 0 };
    HANDLE hThread;

    if (!LoadStringW(hAppInstance, TextId, Format, ARRAYSIZE(Format)) ||
        !LoadStringW(hAppInstance, CaptionId, Caption, ARRAYSIZE(Caption)) ||
        FAILED(StringCchPrintfW(Text, ARRAYSIZE(Text), Format, Name)))
    {
        return 0;
    }
    /* The thread whose windows are on the desktop asks itself, so activation does not wait on it */
    if (!Desktop)
    {
        QuestionThread(&Question);
        return Question.Answer;
    }
    hThread = CreateThread(NULL, 0, QuestionThread, &Question, 0, NULL);
    if (!hThread)
        return 0;
    WaitForSingleObject(hThread, INFINITE);
    CloseHandle(hThread);
    return Question.Answer;
}

/* The user of this session is asked to make way for a user who signed in at the console */
static
DWORD
AskToLeave(
    _In_ PWLSESSION Session,
    _In_ PREMOTE_CONSOLE_MESSAGE Message)
{
    WCHAR Name[ARRAYSIZE(Message->Domain) + ARRAYSIZE(Message->UserName) + 1];

    Message->UserName[ARRAYSIZE(Message->UserName) - 1] = 0;
    Message->Domain[ARRAYSIZE(Message->Domain) - 1] = 0;
    if (Message->Domain[0])
        StringCchPrintfW(Name, ARRAYSIZE(Name), L"%s\\%s", Message->Domain, Message->UserName);
    else
        StringCchCopyW(Name, ARRAYSIZE(Name), Message->UserName);
    if (AskOnDesktop(Session->ApplicationDesktop, IDS_REMOTE_CONTENTION_ASK, IDS_REMOTE_CONTENTION_TITLE, Name,
                     MB_OKCANCEL | MB_SETFOREGROUND | MB_TOPMOST, 30000) == IDCANCEL)
    {
        return ERROR_CANCELLED;
    }
    return ERROR_SUCCESS;
}

/* A session started for a remote client has no console display to hand over or to lock */
static
BOOL
RemoteOnlySession(VOID)
{
    DISPLAY_DEVICEW Device;
    DWORD Index;

    for (Index = 0;; Index++)
    {
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            return Index != 0;
        if (_wcsicmp(Device.DeviceID, L"RdpVdd_RemoteDisplay") != 0)
            return FALSE;
    }
}

static
DWORD
AttachUserSession(
    _In_ PWLSESSION Session);

static
BOOL
IsConsoleSession(VOID)
{
    return WTSGetActiveConsoleSessionId() == RemoteSessionId;
}

static
BOOL
AskRemoteContention(
    _In_ PSID Sid,
    _In_ ULONG NoticeData);

static
BOOL
GetSessionUserSid(
    _In_ PWLSESSION Session,
    _Out_writes_bytes_(Size) PUCHAR Sid,
    _In_ DWORD Size);

static
VOID
DropRemoteClient(
    _In_ ULONG ErrorInfo,
    _In_ ULONG Notice,
    _In_ ULONG NoticeData);

static
BOOL
AccountSid(
    _In_ PCWSTR User,
    _In_ PCWSTR Domain,
    _Out_writes_bytes_(SECURITY_MAX_SID_SIZE) PUCHAR Sid);

static
VOID
UnlockForClient(
    _In_ PWLSESSION Session,
    _In_ BOOL bLocked);

/*
 * The client names the account it signed in with and the session names the
 * account signed in at the console. The same account can be spelled in more
 * than one way: the domain a client sends may be empty, "." or the machine
 * name, and a user may be given as a UPN. Compare the accounts themselves, as
 * AccountSid does, so a client of the console user is not refused for how it
 * spelled the name.
 */
static
BOOL
SameAccount(
    _In_ PWLSESSION Session,
    _In_ PREMOTE_CONSOLE_MESSAGE Message)
{
    UCHAR SessionSid[SECURITY_MAX_SID_SIZE], MessageSid[SECURITY_MAX_SID_SIZE];

    if (!Session->UserName)
        return FALSE;
    if (!_wcsicmp(Session->UserName, Message->UserName) &&
        (!Session->Domain || !Message->Domain[0] || !_wcsicmp(Session->Domain, Message->Domain)))
    {
        return TRUE;
    }
    return GetSessionUserSid(Session, SessionSid, sizeof(SessionSid)) &&
           AccountSid(Message->UserName, Message->Domain, MessageSid) &&
           EqualSid((PSID)SessionSid, (PSID)MessageSid);
}

static
DWORD
ConnectRemote(
    _In_ PWLSESSION Session,
    _In_ PREMOTE_CONSOLE_MESSAGE Message)
{
    BOOL bLocked, bRemoteOnly, bConsole;
    LONG lRet;

    if (RemoteConnected)
        return ERROR_ALREADY_EXISTS;
    if (Session->LogonState == STATE_LOGGED_OFF && Message->UserName[0] && Message->Password[0] && RemoteLogonDone)
    {
        StringCchCopyW(RemoteLogonUser, ARRAYSIZE(RemoteLogonUser), Message->UserName);
        StringCchCopyW(RemoteLogonDomain, ARRAYSIZE(RemoteLogonDomain), Message->Domain);
        StringCchCopyW(RemoteLogonPassword, ARRAYSIZE(RemoteLogonPassword), Message->Password);
        if (!RemoteContention && AccountSid(RemoteLogonUser, RemoteLogonDomain, RemoteContentionSid) &&
            AskRemoteContention(RemoteContentionSid, LOGON_FAILED_OTHER))
        {
            /* The client sees the question in this session before anyone is signed in */
            RemoteContentionLogon = TRUE;
            RemoteContentionConnection = Message->Connection;
            PostMessageW(Session->SASWindow, WLX_WM_REMOTE_CONTENTION, 0, 0);
            return ERROR_SUCCESS;
        }
        RemoteLogonPending = TRUE;
        ResetEvent(RemoteLogonDone);
        PostMessageW(Session->SASWindow, WLX_WM_SAS, WLX_SAS_TYPE_AUTHENTICATED, 0);
        return ERROR_IO_PENDING;
    }
    if (Session->LogonState != STATE_LOGGED_ON && Session->LogonState != STATE_LOGGED_ON_SAS &&
        Session->LogonState != STATE_LOCKED && Session->LogonState != STATE_LOCKED_SAS)
    {
        /* TODO: sign in a client while the console sign-in screen is open */
        return ERROR_NOT_SUPPORTED;
    }
    if (!SameAccount(Session, Message))
    {
        /* TODO: offer to sign out the user of the console, as Windows 11 does */
        return ERROR_ACCESS_DENIED;
    }
    bRemoteOnly = RemoteOnlySession();
    bConsole = !bRemoteOnly && IsConsoleSession();

    bLocked = Session->LogonState == STATE_LOCKED || Session->LogonState == STATE_LOCKED_SAS;
    if (!RemoteLeftSession && bConsole)
    {
        NotifyWindows(WTS_CONSOLE_DISCONNECT);
        NotifyServices(WTS_CONSOLE_DISCONNECT, RemoteSessionId);
    }
    if (!bLocked)
        NotifyWindows(WTS_SESSION_LOCK);
    SetRemoteRecord(TRUE, TRUE, Message->Connection);
    NotifyWindows(WTS_REMOTE_CONNECT);
    NotifyTimeChange();
    NotifyServices(WTS_REMOTE_CONNECT, RemoteSessionId);
    if (!bLocked)
        NotifyServices(WTS_SESSION_LOCK, RemoteSessionId);

    RemoteLeftSession = FALSE;

    lRet = ERROR_SUCCESS;
    if (!bRemoteOnly)
    {
        lRet = SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_EXTERNAL);
        if (lRet != ERROR_SUCCESS)
            ERR("WL: Cannot move the desktop to the remote display: %ld\n", lRet);
    }
    if (bConsole && lRet == ERROR_SUCCESS)
    {
        /* The console gets a session of its own, as on Windows */
        lRet = (LONG)NtUserCallTwoParam(RemoteSessionId, 0, ROS_CONSOLE_DETACH);
        if (lRet != ERROR_SUCCESS)
            ERR("WL: Cannot give the console away: %ld\n", lRet);
    }

    RemoteConnected = TRUE;

    if (bLocked && !RemoteContention && GetSessionUserSid(Session, RemoteContentionSid, sizeof(RemoteContentionSid)) &&
        AskRemoteContention(RemoteContentionSid, LOGON_WARNING))
    {
        /* The session stays locked until the active user lets this user in */
        PostMessageW(Session->SASWindow, WLX_WM_REMOTE_CONTENTION, 0, 0);
        return lRet;
    }
    UnlockForClient(Session, bLocked);
    return lRet;
}

static
VOID
UnlockForClient(
    _In_ PWLSESSION Session,
    _In_ BOOL bLocked)
{
    if (bLocked)
    {
        CloseAllDialogWindows();
        SwitchDesktop(Session->ApplicationDesktop);
        CallNotificationDlls(Session, UnlockHandler);
        Session->LogonState = STATE_LOGGED_ON;
    }
    else
    {
        NotifyWindows(WTS_SESSION_UNLOCK);
    }
    NotifyServices(WTS_SESSION_UNLOCK, RemoteSessionId);
}

static
DWORD
DisconnectRemote(
    _In_ PWLSESSION Session)
{
    LONG lRet;

    if (!RemoteConnected)
        return ERROR_SUCCESS;

    RemoteConnected = FALSE;

    SetRemoteRecord(TRUE, FALSE, 0);
    NotifyWindows(WTS_REMOTE_DISCONNECT);
    NotifyServices(WTS_REMOTE_DISCONNECT, RemoteSessionId);
    if (Session->LogonState == STATE_LOGGED_ON || Session->LogonState == STATE_LOGGED_ON_SAS)
    {
        Session->LogonState = STATE_LOCKED;
        SwitchDesktop(Session->WinlogonDesktop);
        CloseAllDialogWindows();
        CallNotificationDlls(Session, LockHandler);
        NotifyServices(WTS_SESSION_LOCK, RemoteSessionId);
    }

    lRet = ERROR_SUCCESS;
    if (!RemoteOnlySession())
    {
        lRet = SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_INTERNAL);
        if (lRet != ERROR_SUCCESS)
            ERR("WL: Cannot move the desktop back to the console display: %ld\n", lRet);
    }

    RemoteLeftSession = TRUE;
    PostMessageW(Session->SASWindow, WLX_WM_REMOTE_LOCKED, 0, 0);
    return lRet;
}

/* The console user made way for another user and keeps the session, locked and without the console */
static
DWORD
LeaveConsole(
    _In_ PWLSESSION Session)
{
    LONG lRet;

    if (RemoteConnected || !IsConsoleSession())
        return ERROR_INVALID_STATE;
    NotifyWindows(WTS_CONSOLE_DISCONNECT);
    NotifyServices(WTS_CONSOLE_DISCONNECT, RemoteSessionId);
    if (Session->LogonState == STATE_LOGGED_ON || Session->LogonState == STATE_LOGGED_ON_SAS)
    {
        Session->LogonState = STATE_LOCKED;
        SwitchDesktop(Session->WinlogonDesktop);
        CloseAllDialogWindows();
        CallNotificationDlls(Session, LockHandler);
        NotifyServices(WTS_SESSION_LOCK, RemoteSessionId);
    }
    SetRemoteRecord(TRUE, FALSE, 0);
    lRet = (LONG)NtUserCallTwoParam(RemoteSessionId, 0, ROS_CONSOLE_DETACH);
    if (lRet != ERROR_SUCCESS)
        ERR("WL: Session %lu cannot leave the console: %ld\n", RemoteSessionId, lRet);
    RemoteLeftSession = TRUE;
    PostMessageW(Session->SASWindow, WLX_WM_REMOTE_LOCKED, 0, 0);
    return lRet;
}

/* A session started for a remote client ends when its user signs out, as on Windows */
VOID
EndRemoteOnlySession(VOID)
{
    if (!RemoteOnlySession() && IsConsoleSession())
        return;
    RtlSetThreadIsCritical(FALSE, NULL, FALSE);
    RtlSetProcessIsCritical(FALSE, NULL, FALSE);
    ExitProcess(0);
}

/* The console session ends once the user's own session has the console */
VOID
EndConsoleSession(VOID)
{
    RtlSetThreadIsCritical(FALSE, NULL, FALSE);
    RtlSetProcessIsCritical(FALSE, NULL, FALSE);
    ExitProcess(0);
}

BOOL
QueryRemoteLogonCredentials(
    _Out_ PWLX_CLIENT_CREDENTIALS_INFO_V2_0 Credentials)
{
    SIZE_T cbUser, cbDomain, cbPassword;

    RtlZeroMemory(Credentials, sizeof(*Credentials));
    if (!RemoteLogonPending)
        return FALSE;

    cbUser = (wcslen(RemoteLogonUser) + 1) * sizeof(WCHAR);
    cbDomain = (wcslen(RemoteLogonDomain) + 1) * sizeof(WCHAR);
    cbPassword = (wcslen(RemoteLogonPassword) + 1) * sizeof(WCHAR);
    Credentials->pszUserName = LocalAlloc(LMEM_FIXED, cbUser);
    Credentials->pszDomain = LocalAlloc(LMEM_FIXED, cbDomain);
    Credentials->pszPassword = LocalAlloc(LMEM_FIXED, cbPassword);
    if (Credentials->pszPassword)
        RtlCopyMemory(Credentials->pszPassword, RemoteLogonPassword, cbPassword);
    SecureZeroMemory(RemoteLogonPassword, sizeof(RemoteLogonPassword));
    if (!Credentials->pszUserName || !Credentials->pszDomain || !Credentials->pszPassword)
    {
        LocalFree(Credentials->pszUserName);
        LocalFree(Credentials->pszDomain);
        if (Credentials->pszPassword)
        {
            SecureZeroMemory(Credentials->pszPassword, cbPassword);
            LocalFree(Credentials->pszPassword);
        }
        RtlZeroMemory(Credentials, sizeof(*Credentials));
        return FALSE;
    }
    RtlCopyMemory(Credentials->pszUserName, RemoteLogonUser, cbUser);
    RtlCopyMemory(Credentials->pszDomain, RemoteLogonDomain, cbDomain);
    Credentials->dwType = WLX_CREDENTIAL_TYPE_V2_0;
    Credentials->fPromptForPassword = FALSE;
    Credentials->fDisconnectOnLogonFailure = TRUE;
    return TRUE;
}

VOID
HandleRemoteLogonDone(
    _In_ PWLSESSION Session)
{
    REMOTE_CONSOLE_MESSAGE Message = { REMOTE_CONSOLE_CONNECT };

    if (!RemoteLogonPending)
        return;
    RemoteLogonPending = FALSE;
    SecureZeroMemory(RemoteLogonPassword, sizeof(RemoteLogonPassword));
    SetEvent(RemoteLogonDone);
    if (RemoteContentionLogon)
    {
        RemoteContentionLogon = FALSE;
        Message.Connection = RemoteContentionConnection;
        StringCchCopyW(Message.UserName, ARRAYSIZE(Message.UserName), RemoteLogonUser);
        StringCchCopyW(Message.Domain, ARRAYSIZE(Message.Domain), RemoteLogonDomain);
        if (Session->LogonState == STATE_LOGGED_ON)
            ConnectRemote(Session, &Message);
        else
            DropRemoteClient(ERRINFO_LOGOFF_BY_USER, 0, 0);
    }
}

static
DWORD
AskSessionBusy(
    _In_ PWLSESSION Session,
    _In_ PREMOTE_CONSOLE_MESSAGE Message)
{
    WCHAR Minutes[16];
    INT Answer;

    if (Session->LogonState != STATE_LOGGED_OFF || RemoteConnected || !RemoteOnlySession())
        return ERROR_INVALID_STATE;
    RemoteBusyQuestion = TRUE;
    StringCchPrintfW(Minutes, ARRAYSIZE(Minutes), L"%lu", Message->Status);
    Answer = AskOnDesktop(NULL, IDS_SESSION_BUSY, IDS_CONSOLE_CONTENTION_TITLE, Minutes,
                          MB_YESNO | MB_DEFBUTTON2 | MB_SETFOREGROUND | MB_TOPMOST, 30000);
    return Answer == IDYES ? ERROR_SUCCESS : Answer == IDNO ? ERROR_CANCELLED : ERROR_TIMEOUT;
}

LRESULT
HandleRemoteConsoleMessage(
    _In_ PWLSESSION Session,
    _Inout_ PREMOTE_CONSOLE_MESSAGE Message)
{
    switch (Message->Code)
    {
        case REMOTE_CONSOLE_CONNECT:
            return ConnectRemote(Session, Message);
        case REMOTE_CONSOLE_DISCONNECT:
            return DisconnectRemote(Session);
        case REMOTE_CONSOLE_ATTACH:
            return AttachUserSession(Session);
        case REMOTE_CONSOLE_LEAVE:
            return LeaveConsole(Session);
        case REMOTE_CONSOLE_BUSY:
            return AskSessionBusy(Session, Message);
        default:
            return ERROR_INVALID_FUNCTION;
    }
}

VOID
HandleConsoleSignIn(
    _In_ PWLSESSION Session)
{
    if (RemoteLeftSession && Session->LogonState == STATE_LOGGED_ON)
    {
        RemoteLeftSession = FALSE;
        SetRemoteRecord(FALSE, FALSE, 0);
        NotifyWindows(WTS_CONSOLE_CONNECT);
        NotifyTimeChange();
        NotifyServices(WTS_CONSOLE_CONNECT, RemoteSessionId);
        NotifyServices(WTS_SESSION_UNLOCK, RemoteSessionId);
    }
}

static
BOOL
ReadRemoteMessage(
    _In_ HANDLE Pipe,
    _Out_ PREMOTE_CONSOLE_MESSAGE Message)
{
    OVERLAPPED Overlapped = { 0 };
    DWORD Read = 0;
    BOOL bRet;

    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Overlapped.hEvent)
        return FALSE;
    bRet = ReadFile(Pipe, Message, sizeof(*Message), NULL, &Overlapped) || GetLastError() == ERROR_IO_PENDING;
    bRet = bRet && GetOverlappedResult(Pipe, &Overlapped, &Read, TRUE) && Read == sizeof(*Message);
    CloseHandle(Overlapped.hEvent);
    return bRet;
}

static
DWORD
WINAPI
RemoteConsoleThread(
    _In_ PVOID Parameter)
{
    PWLSESSION Session = RemoteSession;
    HANDLE Pipe = Parameter;
    REMOTE_CONSOLE_MESSAGE Message;
    OVERLAPPED Overlapped = { 0 };
    DWORD Bytes;
    BOOL bConnected, bCarriesClient;

    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Overlapped.hEvent)
        return GetLastError();

    for (;;)
    {
        ResetEvent(Overlapped.hEvent);
        bConnected = ConnectNamedPipe(Pipe, &Overlapped) || GetLastError() == ERROR_PIPE_CONNECTED ||
                     (GetLastError() == ERROR_IO_PENDING && GetOverlappedResult(Pipe, &Overlapped, &Bytes, TRUE));
        if (bConnected)
        {
            bCarriesClient = FALSE;
            while (ReadRemoteMessage(Pipe, &Message))
            {
                if (Message.Code == REMOTE_CONSOLE_END)
                {
                    Message.Status = Session->LogonState == STATE_LOGGED_OFF ? ERROR_SUCCESS : ERROR_INVALID_STATE;
                    if (!WriteRemoteMessage(Pipe, &Message))
                        break;
                    if (Message.Status == ERROR_SUCCESS)
                        PostMessageW(Session->SASWindow, WLX_WM_REMOTE_END, 0, 0);
                    continue;
                }
                if (Message.Code == REMOTE_CONSOLE_REPORT)
                {
                    ReportSessionState();
                    Message.Status = ERROR_SUCCESS;
                    if (!WriteRemoteMessage(Pipe, &Message))
                        break;
                    continue;
                }
                if (Message.Code == REMOTE_CONSOLE_ASK)
                {
                    Message.Status = AskToLeave(Session, &Message);
                    if (!WriteRemoteMessage(Pipe, &Message))
                        break;
                    continue;
                }
                Message.Status = (ULONG)SendMessageW(Session->SASWindow, WLX_WM_REMOTE_CONSOLE, 0, (LPARAM)&Message);
                if (Message.Status == ERROR_IO_PENDING)
                {
                    WaitForSingleObject(RemoteLogonDone, INFINITE);
                    SecureZeroMemory(Message.Password, sizeof(Message.Password));
                    Message.Status = (ULONG)SendMessageW(Session->SASWindow, WLX_WM_REMOTE_CONSOLE, 0, (LPARAM)&Message);
                    if (Message.Status == ERROR_NOT_SUPPORTED)
                        Message.Status = ERROR_LOGON_FAILURE;
                }
                SecureZeroMemory(Message.Password, sizeof(Message.Password));
                if (Message.Code == REMOTE_CONSOLE_CONNECT && Message.Status == ERROR_SUCCESS)
                    bCarriesClient = TRUE;
                else if (Message.Code == REMOTE_CONSOLE_DISCONNECT)
                    bCarriesClient = FALSE;
                if (!WriteRemoteMessage(Pipe, &Message))
                    break;
            }
            if (bCarriesClient)
            {
                RtlZeroMemory(&Message, sizeof(Message));
                Message.Code = REMOTE_CONSOLE_DISCONNECT;
                SendMessageW(Session->SASWindow, WLX_WM_REMOTE_CONSOLE, 0, (LPARAM)&Message);
            }
            if (RemoteBusyQuestion)
                PostMessageW(Session->SASWindow, WLX_WM_REMOTE_END, 0, 0);
        }
        if (!DisconnectNamedPipe(Pipe) && GetLastError() != ERROR_PIPE_NOT_CONNECTED)
        {
            ERR("WL: Cannot reset the remote console pipe: %lu\n", GetLastError());
            break;
        }
    }

    CloseHandle(Pipe);
    CloseHandle(Overlapped.hEvent);
    return 0;
}

static
LONG
TakeConsole(VOID)
{
    LONG lRet = ERROR_BUSY;
    ULONG Try;

    /* The session that gave the console away may still be releasing its displays */
    for (Try = 0; Try < 60 && lRet == ERROR_BUSY; Try++)
    {
        if (Try)
            Sleep(500);
        lRet = (LONG)NtUserCallTwoParam(RemoteSessionId, 0, ROS_CONSOLE_ATTACH);
    }
    if (lRet != ERROR_SUCCESS)
    {
        ERR("WL: Session %lu cannot take the console: %ld\n", RemoteSessionId, lRet);
        return lRet;
    }
    NotifyWindows(WTS_CONSOLE_CONNECT);
    NotifyTimeChange();
    NotifyServices(WTS_CONSOLE_CONNECT, RemoteSessionId);
    return ERROR_SUCCESS;
}

/* A session started while no session has the console is the new console session */
static
VOID
AttachConsole(VOID)
{
    if (WTSGetActiveConsoleSessionId() == MAXULONG && !RemoteOnlySession())
        TakeConsole();
}

/* The user signed in at the console has this session, which comes to the console unlocked */
static
DWORD
AttachUserSession(
    _In_ PWLSESSION Session)
{
    LONG lRet;

    if (RemoteConnected || IsConsoleSession())
        return ERROR_INVALID_STATE;
    lRet = TakeConsole();
    if (lRet != ERROR_SUCCESS)
        return lRet;
    RemoteLeftSession = FALSE;
    SetRemoteRecord(FALSE, FALSE, 0);
    if (Session->LogonState == STATE_LOCKED || Session->LogonState == STATE_LOCKED_SAS)
    {
        CloseAllDialogWindows();
        CallNotificationDlls(Session, UnlockHandler);
        SwitchDesktop(Session->ApplicationDesktop);
        Session->LogonState = STATE_LOGGED_ON;
        NotifyWindows(WTS_SESSION_UNLOCK);
        NotifyServices(WTS_SESSION_UNLOCK, RemoteSessionId);
    }
    return ERROR_SUCCESS;
}

static
BOOL
IsSystemService(
    _In_ DWORD ProcessId)
{
    UCHAR Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    DWORD Session = MAXULONG, Length;
    HANDLE hProcess, hToken;
    BOOL bSystem = FALSE;

    if (!ProcessIdToSessionId(ProcessId, &Session) || Session != 0)
        return FALSE;
    hProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, ProcessId);
    if (!hProcess)
        return FALSE;
    if (OpenProcessToken(hProcess, TOKEN_QUERY, &hToken))
    {
        bSystem = GetTokenInformation(hToken, TokenUser, Buffer, sizeof(Buffer), &Length) &&
                  IsWellKnownSid(((PTOKEN_USER)Buffer)->User.Sid, WinLocalSystemSid);
        CloseHandle(hToken);
    }
    CloseHandle(hProcess);
    return bSystem;
}

static
BOOL
CallSessionManager(
    _Inout_ PSESSION_MANAGER_MESSAGE Message)
{
    DWORD Length, Server = 0, Mode = PIPE_READMODE_MESSAGE;
    HANDLE Pipe;
    BOOL bRet;

    for (;;)
    {
        Pipe = CreateFileW(SESSION_MANAGER_PIPE, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                           SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
        if (Pipe != INVALID_HANDLE_VALUE)
            break;
        /* The RDP server serves one request at a time; asking another user can take its 30 seconds */
        if (GetLastError() != ERROR_PIPE_BUSY || !WaitNamedPipeW(SESSION_MANAGER_PIPE, 60000))
            return FALSE;
    }
    Message->Session = RemoteSessionId;
    bRet = GetNamedPipeServerProcessId(Pipe, &Server) && IsSystemService(Server) &&
           SetNamedPipeHandleState(Pipe, &Mode, NULL, NULL) &&
           WriteFile(Pipe, Message, sizeof(*Message), &Length, NULL) &&
           ReadFile(Pipe, Message, sizeof(*Message), &Length, NULL) && Length == sizeof(*Message);
    CloseHandle(Pipe);
    Message->User[ARRAYSIZE(Message->User) - 1] = 0;
    return bRet;
}

static
BOOL
GetSessionUserSid(
    _In_ PWLSESSION Session,
    _Out_writes_bytes_(Size) PUCHAR Sid,
    _In_ DWORD Size)
{
    UCHAR Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    DWORD Length;

    return Session->UserToken &&
           GetTokenInformation(Session->UserToken, TokenUser, Buffer, sizeof(Buffer), &Length) &&
           CopySid(Size, Sid, ((PTOKEN_USER)Buffer)->User.Sid);
}

static
BOOL
AccountSid(
    _In_ PCWSTR User,
    _In_ PCWSTR Domain,
    _Out_writes_bytes_(SECURITY_MAX_SID_SIZE) PUCHAR Sid)
{
    WCHAR Name[ARRAYSIZE(RemoteLogonDomain) + ARRAYSIZE(RemoteLogonUser) + 1], Referenced[256];
    DWORD SidSize = SECURITY_MAX_SID_SIZE, ReferencedSize = ARRAYSIZE(Referenced);
    SID_NAME_USE Use;

    if (Domain[0] && wcscmp(Domain, L"."))
        StringCchPrintfW(Name, ARRAYSIZE(Name), L"%s\\%s", Domain, User);
    else
        StringCchCopyW(Name, ARRAYSIZE(Name), User);
    return LookupAccountNameW(NULL, Name, Sid, &SidSize, Referenced, &ReferencedSize, &Use);
}

/* The user signed in at the console; another user's connected session has to make way first */
static
BOOL
ResolveConsoleContention(
    _In_ PWLSESSION Session,
    _In_ PCWSTR OtherUser)
{
    SESSION_MANAGER_MESSAGE Message = { SESSION_MANAGER_CONSOLE_BUMP };
    WCHAR Format[256], Text[256 + ARRAYSIZE(Message.User)];

    RemoveStatusMessage(Session);
    if (AskOnDesktop(NULL, IDS_CONSOLE_CONTENTION, IDS_CONSOLE_CONTENTION_TITLE, L"",
                     MB_YESNO | MB_DEFBUTTON2 | MB_SETFOREGROUND | MB_TOPMOST, INFINITE) != IDYES ||
        !GetSessionUserSid(Session, Message.Sid, sizeof(Message.Sid)))
    {
        return FALSE;
    }
    if (Session->Gina.Initialized && Session->Gina.Version >= WLX_VERSION_1_3 &&
        LoadStringW(hAppInstance, IDS_CONSOLE_CONTENTION_WAIT, Format, ARRAYSIZE(Format)) &&
        SUCCEEDED(StringCchPrintfW(Text, ARRAYSIZE(Text), Format, OtherUser)))
    {
        Session->Gina.Functions.WlxDisplayStatusMessage(Session->Gina.Context, Session->WinlogonDesktop, 0, NULL,
                                                        Text);
    }
    if (!CallSessionManager(&Message))
        Message.Status = ERROR_BROKEN_PIPE;
    RemoveStatusMessage(Session);
    if (Message.Status == ERROR_CANCELLED)
        AskOnDesktop(NULL, IDS_CONTENTION_REFUSED, IDS_CONSOLE_CONTENTION_TITLE, OtherUser,
                     MB_OK | MB_SETFOREGROUND | MB_TOPMOST, INFINITE);
    return Message.Status == ERROR_SUCCESS;
}

/* The client of this session is told about the active user it would bump, as Windows 11 does */
static
BOOL
AskRemoteContention(
    _In_ PSID Sid,
    _In_ ULONG NoticeData)
{
    SESSION_MANAGER_MESSAGE Message = { SESSION_MANAGER_REMOTE_SIGNIN };

    if (!CopySid(sizeof(Message.Sid), Message.Sid, Sid))
        return FALSE;
    Message.Notice = LOGON_MSG_BUMP_OPTIONS;
    Message.NoticeData = NoticeData;
    if (!CallSessionManager(&Message) || Message.Status != ERROR_BUSY)
        return FALSE;
    StringCchCopyW(RemoteContentionUser, ARRAYSIZE(RemoteContentionUser), Message.User);
    RemoteContention = TRUE;
    return TRUE;
}

static
VOID
DropRemoteClient(
    _In_ ULONG ErrorInfo,
    _In_ ULONG Notice,
    _In_ ULONG NoticeData)
{
    SESSION_MANAGER_MESSAGE Message = { SESSION_MANAGER_DROP_CLIENT };

    if (RemoteContentionLogon && RemoteOnlySession())
        Message.Flags = SESSION_MANAGER_SESSION_ENDS;
    Message.Status = ErrorInfo;
    Message.Notice = Notice;
    Message.NoticeData = NoticeData;
    if (!CallSessionManager(&Message) || Message.Status != ERROR_SUCCESS)
        ERR("WL: Cannot end the client of session %lu\n", RemoteSessionId);
}

/* The client of this session asked to bump the active user; it signs in or unlocks only if that user lets it */
VOID
ResolveRemoteContention(
    _In_ PWLSESSION Session)
{
    SESSION_MANAGER_MESSAGE Message = { SESSION_MANAGER_CONSOLE_BUMP };
    WCHAR Format[256], Text[256 + ARRAYSIZE(RemoteContentionUser)];
    INT Answer;

    if (!RemoteContention)
        return;
    RemoveStatusMessage(Session);
    Answer = AskOnDesktop(NULL, IDS_CONSOLE_CONTENTION, IDS_CONSOLE_CONTENTION_TITLE, L"",
                          MB_YESNO | MB_DEFBUTTON2 | MB_SETFOREGROUND | MB_TOPMOST, 30000);
    if (Answer == IDYES)
    {
        CopySid(sizeof(Message.Sid), Message.Sid, RemoteContentionSid);
        Message.Notice = LOGON_MSG_DISCONNECT_REFUSED;
        Message.NoticeData = LOGON_WARNING;
        if (Session->Gina.Initialized && Session->Gina.Version >= WLX_VERSION_1_3 &&
            LoadStringW(hAppInstance, IDS_CONSOLE_CONTENTION_WAIT, Format, ARRAYSIZE(Format)) &&
            SUCCEEDED(StringCchPrintfW(Text, ARRAYSIZE(Text), Format, RemoteContentionUser)))
        {
            Session->Gina.Functions.WlxDisplayStatusMessage(Session->Gina.Context, Session->WinlogonDesktop, 0, NULL,
                                                            Text);
        }
        if (!CallSessionManager(&Message))
            Message.Status = ERROR_BROKEN_PIPE;
        RemoveStatusMessage(Session);
        if (Message.Status == ERROR_SUCCESS)
        {
            RemoteContention = FALSE;
            if (RemoteContentionLogon)
            {
                RemoteLogonPending = TRUE;
                ResetEvent(RemoteLogonDone);
                PostMessageW(Session->SASWindow, WLX_WM_SAS, WLX_SAS_TYPE_AUTHENTICATED, 0);
            }
            else
            {
                UnlockForClient(Session, TRUE);
            }
            return;
        }
        if (Message.Status == ERROR_CANCELLED)
            AskOnDesktop(NULL, IDS_CONTENTION_REFUSED, IDS_CONSOLE_CONTENTION_TITLE, RemoteContentionUser,
                         MB_OK | MB_SETFOREGROUND | MB_TOPMOST, INFINITE);
        DropRemoteClient(ERRINFO_RPC_INITIATED_DISCONNECT, 0, 0);
    }
    else if (Answer == IDNO)
    {
        DropRemoteClient(ERRINFO_LOGOFF_BY_USER, LOGON_MSG_SESSION_TERMINATE, LOGON_WARNING);
    }
    else
    {
        DropRemoteClient(ERRINFO_LOGOFF_BY_USER, 0, 0);
    }
    RemoteContention = FALSE;
    SecureZeroMemory(RemoteLogonPassword, sizeof(RemoteLogonPassword));
    if (RemoteContentionLogon)
    {
        RemoteContentionLogon = FALSE;
        EndRemoteOnlySession();
    }
}

/* Signing in at the console as a user who has another session moves that session here, as on Windows */
DWORD
HandOverConsoleSignIn(
    _In_ PWLSESSION Session)
{
    SESSION_MANAGER_MESSAGE Message = { SESSION_MANAGER_CONSOLE_SIGNIN };

    if (RemoteLogonPending || !IsConsoleSession() || !GetSessionUserSid(Session, Message.Sid, sizeof(Message.Sid)))
        return ERROR_NOT_FOUND;
    if (!CallSessionManager(&Message))
        return ERROR_NOT_FOUND;
    if (Message.Status == ERROR_BUSY && !ResolveConsoleContention(Session, Message.User))
        return ERROR_CANCELLED;
    return Message.Status == ERROR_BUSY ? ERROR_NOT_FOUND : Message.Status;
}

/* The user signed in to this session, for wtsapi32 */
VOID
SetSessionLogon(
    _In_opt_ HANDLE UserToken)
{
    SESSION_STATE_MESSAGE Message;

    AcquireSRWLockExclusive(&ReportLock);
    ReportedToken = UserToken;
    RtlZeroMemory(&Message, sizeof(Message));
    Message.Code = UserToken ? SESSION_STATE_LOGON : SESSION_STATE_LOGOFF;
    Message.Token = (ULONG64)(ULONG_PTR)UserToken;
    CallSessionState(&Message);
    ReleaseSRWLockExclusive(&ReportLock);
}

BOOL
StartRemoteConsole(
    _In_ PWLSESSION Session)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, FALSE };
    WCHAR PipeName[64];
    HANDLE Pipe, hThread;
    ULONG Instance;

    if (!ProcessIdToSessionId(GetCurrentProcessId(), &RemoteSessionId) || RemoteSessionId == 0)
        return FALSE;

    RemoteSession = Session;
    RemoteLogonDone = CreateEventW(NULL, TRUE, FALSE, NULL);
    SetRemoteRecord(FALSE, FALSE, 0);
    AttachConsole();

    StringCchPrintfW(PipeName, ARRAYSIZE(PipeName), REMOTE_CONSOLE_PIPE_FORMAT, RemoteSessionId);
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;SY)", SDDL_REVISION_1,
                                                              &Attributes.lpSecurityDescriptor, NULL))
    {
        return FALSE;
    }
    /* One instance carries the client of the session, the other lets the RDP server ask while it is connected */
    for (Instance = 0; Instance < 2; Instance++)
    {
        Pipe = CreateNamedPipeW(PipeName,
                                PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (Instance ? 0 : FILE_FLAG_FIRST_PIPE_INSTANCE),
                                PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
                                2, sizeof(REMOTE_CONSOLE_MESSAGE), sizeof(REMOTE_CONSOLE_MESSAGE), 0, &Attributes);
        if (Pipe == INVALID_HANDLE_VALUE)
        {
            ERR("WL: Cannot create %S: %lu\n", PipeName, GetLastError());
            break;
        }
        hThread = CreateThread(NULL, 0, RemoteConsoleThread, Pipe, 0, NULL);
        if (!hThread)
        {
            CloseHandle(Pipe);
            break;
        }
        CloseHandle(hThread);
    }
    LocalFree(Attributes.lpSecurityDescriptor);
    return Instance != 0;
}
