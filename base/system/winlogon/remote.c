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

static HANDLE RemotePipe;
static CRITICAL_SECTION RemotePipeLock;
static DWORD RemoteSessionId;
static BOOL RemoteConnected;
static BOOL RemoteLeftSession;
static HANDLE RemoteLogonDone;
static BOOL RemoteLogonPending;
static WCHAR RemoteLogonUser[257];
static WCHAR RemoteLogonDomain[256];
static WCHAR RemoteLogonPassword[256];

static
VOID
NotifyWindows(
    _In_ DWORD Event)
{
    NtUserCallTwoParam(Event, RemoteSessionId, ROS_WTS_NOTIFY);
}

static
VOID
NotifyServices(
    _In_ DWORD Event,
    _In_ DWORD SessionId)
{
    WTSSESSION_NOTIFICATION Notification = { sizeof(Notification), SessionId };
    LPENUM_SERVICE_STATUS_PROCESSW Services = NULL;
    SERVICE_STATUS_HANDLE hStatus;
    SC_HANDLE hManager;
    DWORD Size = 0, Count = 0, Resume = 0, i;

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
VOID
SetRemoteRecord(
    _In_ BOOL Present,
    _In_ BOOL Connected,
    _In_ ULONG Connection)
{
    WCHAR KeyName[MAX_PATH], StationName[32];
    DWORD Value;
    HKEY hKey;

    StringCchPrintfW(KeyName, ARRAYSIZE(KeyName), L"%s\\%lu", REMOTE_CONSOLE_KEY, RemoteSessionId);
    if (!Present)
    {
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, KeyName);
        return;
    }

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, REMOTE_CONSOLE_KEY, 0, NULL, REG_OPTION_VOLATILE,
                        KEY_CREATE_SUB_KEY, NULL, &hKey, NULL) == ERROR_SUCCESS)
    {
        RegCloseKey(hKey);
    }
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, KeyName, 0, NULL, REG_OPTION_VOLATILE,
                        KEY_SET_VALUE, NULL, &hKey, NULL) != ERROR_SUCCESS)
    {
        ERR("WL: Cannot record the remote connection of session %lu\n", RemoteSessionId);
        return;
    }

    if (Connected)
        StringCchPrintfW(StationName, ARRAYSIZE(StationName), L"RDP-Tcp#%lu", Connection);
    else
        StationName[0] = UNICODE_NULL;
    RegSetValueExW(hKey, L"WinStationName", 0, REG_SZ, (PBYTE)StationName,
                   (DWORD)(wcslen(StationName) + 1) * sizeof(WCHAR));
    Value = 2;
    RegSetValueExW(hKey, L"ProtocolType", 0, REG_DWORD, (PBYTE)&Value, sizeof(Value));
    Value = Connected ? WTSActive : WTSDisconnected;
    RegSetValueExW(hKey, L"ConnectState", 0, REG_DWORD, (PBYTE)&Value, sizeof(Value));
    RegCloseKey(hKey);
}

static
BOOL
WriteRemoteMessage(
    _In_ PREMOTE_CONSOLE_MESSAGE Message)
{
    OVERLAPPED Overlapped = { 0 };
    DWORD Written = 0;
    BOOL bRet = FALSE;

    EnterCriticalSection(&RemotePipeLock);
    if (RemotePipe)
    {
        Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
        if (Overlapped.hEvent)
        {
            bRet = WriteFile(RemotePipe, Message, sizeof(*Message), NULL, &Overlapped) ||
                   GetLastError() == ERROR_IO_PENDING;
            bRet = bRet && GetOverlappedResult(RemotePipe, &Overlapped, &Written, TRUE) &&
                   Written == sizeof(*Message);
            CloseHandle(Overlapped.hEvent);
        }
    }
    LeaveCriticalSection(&RemotePipeLock);
    return bRet;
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
    if (!Session->UserName || _wcsicmp(Session->UserName, Message->UserName) ||
        (Session->Domain && Message->Domain[0] && _wcsicmp(Session->Domain, Message->Domain)))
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
    return lRet;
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
    UNREFERENCED_PARAMETER(Session);

    if (!RemoteLogonPending)
        return;
    RemoteLogonPending = FALSE;
    SecureZeroMemory(RemoteLogonPassword, sizeof(RemoteLogonPassword));
    SetEvent(RemoteLogonDone);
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
    PWLSESSION Session = Parameter;
    REMOTE_CONSOLE_MESSAGE Message;
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, FALSE };
    OVERLAPPED Overlapped = { 0 };
    WCHAR PipeName[64];
    HANDLE Pipe;
    DWORD Bytes;
    BOOL bConnected;

    StringCchPrintfW(PipeName, ARRAYSIZE(PipeName), REMOTE_CONSOLE_PIPE_FORMAT, RemoteSessionId);
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;SY)", SDDL_REVISION_1,
                                                              &Attributes.lpSecurityDescriptor, NULL))
    {
        return GetLastError();
    }
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Overlapped.hEvent)
        return GetLastError();

    Pipe = CreateNamedPipeW(PipeName, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                            PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
                            1, sizeof(Message), sizeof(Message), 0, &Attributes);
    if (Pipe == INVALID_HANDLE_VALUE)
        ERR("WL: Cannot create %S: %lu\n", PipeName, GetLastError());

    while (Pipe != INVALID_HANDLE_VALUE)
    {
        ResetEvent(Overlapped.hEvent);
        bConnected = ConnectNamedPipe(Pipe, &Overlapped) || GetLastError() == ERROR_PIPE_CONNECTED ||
                     (GetLastError() == ERROR_IO_PENDING && GetOverlappedResult(Pipe, &Overlapped, &Bytes, TRUE));
        if (bConnected)
        {
            EnterCriticalSection(&RemotePipeLock);
            RemotePipe = Pipe;
            LeaveCriticalSection(&RemotePipeLock);
            while (ReadRemoteMessage(Pipe, &Message))
            {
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
                if (!WriteRemoteMessage(&Message))
                    break;
            }
            EnterCriticalSection(&RemotePipeLock);
            RemotePipe = NULL;
            LeaveCriticalSection(&RemotePipeLock);
            RtlZeroMemory(&Message, sizeof(Message));
            Message.Code = REMOTE_CONSOLE_DISCONNECT;
            SendMessageW(Session->SASWindow, WLX_WM_REMOTE_CONSOLE, 0, (LPARAM)&Message);
        }
        if (!DisconnectNamedPipe(Pipe) && GetLastError() != ERROR_PIPE_NOT_CONNECTED)
        {
            ERR("WL: Cannot reset %S: %lu\n", PipeName, GetLastError());
            break;
        }
    }

    if (Pipe != INVALID_HANDLE_VALUE)
        CloseHandle(Pipe);
    CloseHandle(Overlapped.hEvent);
    LocalFree(Attributes.lpSecurityDescriptor);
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

/* Signing in at the console as a user who has another session moves that session here, as on Windows */
BOOL
HandOverConsoleSignIn(
    _In_ PWLSESSION Session)
{
    SESSION_MANAGER_MESSAGE Message = { SESSION_MANAGER_CONSOLE_SIGNIN };
    UCHAR Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    DWORD Length, Server = 0, Mode = PIPE_READMODE_MESSAGE;
    HANDLE Pipe;
    BOOL bMoved;

    if (RemoteLogonPending || !IsConsoleSession() || !Session->UserToken ||
        !GetTokenInformation(Session->UserToken, TokenUser, Buffer, sizeof(Buffer), &Length) ||
        !CopySid(sizeof(Message.Sid), Message.Sid, ((PTOKEN_USER)Buffer)->User.Sid))
    {
        return FALSE;
    }
    Pipe = CreateFileW(SESSION_MANAGER_PIPE, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                       SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
    if (Pipe == INVALID_HANDLE_VALUE)
        return FALSE;
    Message.Session = RemoteSessionId;
    bMoved = GetNamedPipeServerProcessId(Pipe, &Server) && IsSystemService(Server) &&
             SetNamedPipeHandleState(Pipe, &Mode, NULL, NULL) &&
             WriteFile(Pipe, &Message, sizeof(Message), &Length, NULL) &&
             ReadFile(Pipe, &Message, sizeof(Message), &Length, NULL) && Length == sizeof(Message) &&
             Message.Status == ERROR_SUCCESS;
    CloseHandle(Pipe);
    return bMoved;
}

BOOL
StartRemoteConsole(
    _In_ PWLSESSION Session)
{
    HANDLE hThread;

    if (!ProcessIdToSessionId(GetCurrentProcessId(), &RemoteSessionId) || RemoteSessionId == 0)
        return FALSE;

    InitializeCriticalSection(&RemotePipeLock);
    RemoteLogonDone = CreateEventW(NULL, TRUE, FALSE, NULL);
    SetRemoteRecord(FALSE, FALSE, 0);
    AttachConsole();
    hThread = CreateThread(NULL, 0, RemoteConsoleThread, Session, 0, NULL);
    if (!hThread)
        return FALSE;
    CloseHandle(hThread);
    return TRUE;
}
