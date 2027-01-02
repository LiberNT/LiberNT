/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Remote Desktop clients and accounts shared by the Remote Desktop server tests
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#define WIN32_LEAN_AND_MEAN
#include <apitest.h>
#include <winsock2.h>
#include <stdio.h>
#include <stdlib.h>
#include <freerdp/freerdp.h>
#include <freerdp/settings.h>
#include <freerdp/input.h>
#include <freerdp/session.h>
#include <freerdp/gdi/gdi.h>
#include <winsvc.h>
#include <lm.h>
#include "rdpclient.h"

#define TERMINAL_SERVER_KEY L"SYSTEM\\CurrentControlSet\\Control\\Terminal Server"

static BOOL
ServiceRunning(PCWSTR Name)
{
    SERVICE_STATUS Status = { 0 };
    SC_HANDLE Manager, Service;
    BOOL Running = FALSE;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!Manager)
        return FALSE;
    Service = OpenServiceW(Manager, Name, SERVICE_QUERY_STATUS);
    if (Service)
    {
        Running = QueryServiceStatus(Service, &Status) && Status.dwCurrentState == SERVICE_RUNNING;
        CloseServiceHandle(Service);
    }
    CloseServiceHandle(Manager);
    return Running;
}

static BOOL
WaitForListener(VOID)
{
    struct sockaddr_in Address = { 0 };
    DWORD Start = GetTickCount();
    SOCKET Socket;
    BOOL Listening;

    Address.sin_family = AF_INET;
    Address.sin_port = htons(3389);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    do
    {
        Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        Listening = Socket != INVALID_SOCKET && connect(Socket, (struct sockaddr *)&Address, sizeof(Address)) == 0;
        if (Socket != INVALID_SOCKET)
            closesocket(Socket);
        if (Listening)
            return TRUE;
        Sleep(500);
    } while (GetTickCount() - Start < 60000);
    return FALSE;
}

BOOL
RdpTestLiberNTServer(VOID)
{
    if (ServiceRunning(L"LiberNTRDPServer"))
        return TRUE;
    skip("No LiberNT RDP server is running\n");
    return FALSE;
}

BOOL
RdpTestEnableDebugPrivilege(VOID)
{
    TOKEN_PRIVILEGES Privileges = { 1 };
    HANDLE Token;
    BOOL Enabled;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
        return FALSE;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    Enabled = LookupPrivilegeValueW(NULL, L"SeDebugPrivilege", &Privileges.Privileges[0].Luid) &&
              AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS;
    CloseHandle(Token);
    return Enabled;
}

const char *
RdpTestPassword(VOID)
{
    static char Password[32];

    if (!Password[0])
        _snprintf(Password, sizeof(Password), "Rdp-%08lx!%08lx", GetTickCount(), GetCurrentProcessId() * 2654435761u);
    return Password;
}

BOOL
RdpTestStart(PRDP_TEST_SETUP Setup)
{
    DWORD Size = sizeof(Setup->Original), Type, Value = 0;
    WSADATA Data;

    ZeroMemory(Setup, sizeof(*Setup));
    if (!ServiceRunning(L"LiberNTRDPServer") && !ServiceRunning(L"TermService"))
    {
        skip("No Remote Desktop server is running\n");
        return FALSE;
    }
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, TERMINAL_SERVER_KEY, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Setup->Key))
    {
        skip("Changing fDenyTSConnections needs an administrator\n");
        return FALSE;
    }
    if (RegQueryValueExW(Setup->Key, L"fDenyTSConnections", NULL, &Type, (BYTE *)&Setup->Original, &Size) !=
            ERROR_SUCCESS ||
        Type != REG_DWORD)
    {
        Setup->Original = 1;
    }
    RegSetValueExW(Setup->Key, L"fDenyTSConnections", 0, REG_DWORD, (BYTE *)&Value, sizeof(Value));
    WSAStartup(MAKEWORD(2, 2), &Data);
    Setup->Started = TRUE;
    ok(WaitForListener(), "Port 3389 does not listen with Remote Desktop on\n");
    Sleep(2000);
    return TRUE;
}

VOID
RdpTestEnd(PRDP_TEST_SETUP Setup)
{
    if (!Setup->Started)
        return;
    RegSetValueExW(Setup->Key, L"fDenyTSConnections", 0, REG_DWORD, (BYTE *)&Setup->Original,
                   sizeof(Setup->Original));
    RegCloseKey(Setup->Key);
    WSACleanup();
}

BOOL
RdpTestAddUser(PCWSTR Name)
{
    WCHAR Password[32];
    LOCALGROUP_MEMBERS_INFO_3 Member;
    USER_INFO_1 User = { 0 };
    SID_IDENTIFIER_AUTHORITY Nt = { SECURITY_NT_AUTHORITY };
    WCHAR Group[GNLEN + 1], Domain[DNLEN + 1];
    DWORD GroupLength = ARRAYSIZE(Group), DomainLength = ARRAYSIZE(Domain);
    SID_NAME_USE Use;
    PSID GroupSid;
    NET_API_STATUS Status;
    BOOL Added;

    MultiByteToWideChar(CP_ACP, 0, RdpTestPassword(), -1, Password, ARRAYSIZE(Password));
    User.usri1_name = (LPWSTR)Name;
    User.usri1_password = Password;
    User.usri1_priv = USER_PRIV_USER;
    User.usri1_flags = UF_SCRIPT | UF_DONT_EXPIRE_PASSWD;
    Status = NetUserAdd(NULL, 1, (LPBYTE)&User, NULL);
    if (Status == NERR_UserExists)
    {
        NetUserDel(NULL, Name);
        Status = NetUserAdd(NULL, 1, (LPBYTE)&User, NULL);
    }
    ok(Status == NERR_Success, "NetUserAdd(%ls) failed with %lu\n", Name, Status);
    if (Status != NERR_Success)
        return FALSE;
    if (!AllocateAndInitializeSid(&Nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_REMOTE_DESKTOP_USERS,
                                  0, 0, 0, 0, 0, 0, &GroupSid))
        return FALSE;
    Added = LookupAccountSidW(NULL, GroupSid, Group, &GroupLength, Domain, &DomainLength, &Use);
    FreeSid(GroupSid);
    ok(Added, "The Remote Desktop Users group has no name: %lu\n", GetLastError());
    if (!Added)
        return FALSE;
    Member.lgrmi3_domainandname = (LPWSTR)Name;
    Status = NetLocalGroupAddMembers(NULL, Group, 3, (LPBYTE)&Member, 1);
    ok(Status == NERR_Success, "Adding %ls to %ls failed with %lu\n", Name, Group, Status);
    return Status == NERR_Success;
}

typedef struct _CLIENT_CONTEXT
{
    rdpContext Context;
    PRDP_CLIENT Client;
} CLIENT_CONTEXT, *PCLIENT_CONTEXT;

typedef BOOL (WINAPI *ENUMERATE_SESSIONS)(HANDLE, DWORD, DWORD, PWTS_SESSION_INFOW *, DWORD *);
typedef VOID (WINAPI *FREE_MEMORY)(PVOID);

/* winpr links WTS functions of its own, so the system's come from wtsapi32.dll */
BOOL
RdpTestSessions(PRDP_SESSION_SET Set)
{
    static ENUMERATE_SESSIONS EnumerateSessions;
    static FREE_MEMORY FreeMemory;
    WTS_SESSION_INFOW *Sessions;
    HMODULE Wtsapi;
    DWORD Count, Index;

    Set->Complete = FALSE;
    Set->Count = 0;
    if (!FreeMemory && (Wtsapi = LoadLibraryW(L"wtsapi32.dll")))
    {
        EnumerateSessions = (ENUMERATE_SESSIONS)(void *)GetProcAddress(Wtsapi, "WTSEnumerateSessionsW");
        FreeMemory = (FREE_MEMORY)(void *)GetProcAddress(Wtsapi, "WTSFreeMemory");
    }
    if (!EnumerateSessions || !FreeMemory || !EnumerateSessions(WTS_CURRENT_SERVER_HANDLE, 0, 1, &Sessions, &Count))
        return FALSE;
    Set->Complete = TRUE;
    for (Index = 0; Index < Count; Index++)
    {
        if (Sessions[Index].State == WTSListen)
            continue;
        if (Set->Count == ARRAYSIZE(Set->Ids))
        {
            Set->Complete = FALSE;
            break;
        }
        Set->Ids[Set->Count++] = Sessions[Index].SessionId;
    }
    FreeMemory(Sessions);
    return Set->Complete;
}

BOOL
RdpTestNewSession(const RDP_SESSION_SET *Before, DWORD Session)
{
    RDP_SESSION_SET Now;
    DWORD Index;
    BOOL Found = FALSE;

    if (!Before->Complete)
        return FALSE;
    for (Index = 0; Index < Before->Count; Index++)
    {
        if (Before->Ids[Index] == Session)
            return FALSE;
    }
    if (!RdpTestSessions(&Now))
        return FALSE;
    for (Index = 0; Index < Now.Count && !Found; Index++)
        Found = Now.Ids[Index] == Session;
    return Found;
}

static BOOL
SaveSessionInfo(rdpContext *Context, UINT32 Type, const void *Data)
{
    PRDP_CLIENT Client = ((PCLIENT_CONTEXT)Context)->Client;
    const logon_info_ex *Info = Data;
    LONG Index;

    if (Type != INFO_TYPE_LOGON_EXTENDED_INF || !Info || !Info->haveErrorInfo)
        return TRUE;
    Index = Client->NotifyCount;
    if (Index >= (LONG)ARRAYSIZE(Client->NotifyType))
        return TRUE;
    Client->NotifyType[Index] = Info->ErrorNotificationType;
    Client->NotifyData[Index] = Info->ErrorNotificationData;
    Client->NotifyTime[Index] = GetTickCount();
    InterlockedExchange(&Client->NotifyCount, Index + 1);
    return TRUE;
}

static BOOL
StartDecoding(freerdp *Instance)
{
    return gdi_init(Instance, PIXEL_FORMAT_BGRX32);
}

static VOID
StopDecoding(freerdp *Instance)
{
    gdi_free(Instance);
}

static VOID
CopyWantedFrame(PRDP_CLIENT Client, rdpContext *Context)
{
    rdpGdi *Gdi = Context->gdi;
    UINT32 Row;

    if (!InterlockedExchange(&Client->FrameWanted, FALSE))
        return;
    if (Gdi && Gdi->primary_buffer && (UINT32)Gdi->width == Client->Width && (UINT32)Gdi->height == Client->Height)
    {
        for (Row = 0; Row < Client->Height; Row++)
            CopyMemory(Client->Frame + (SIZE_T)Row * Client->Width * 4, Gdi->primary_buffer + (SIZE_T)Row * Gdi->stride,
                       (SIZE_T)Client->Width * 4);
    }
    SetEvent(Client->FrameReady);
}

static VOID
SendPendingKey(PRDP_CLIENT Client, rdpContext *Context)
{
    UINT16 Scancode = (UINT16)InterlockedExchange(&Client->Key, 0);

    if (!Scancode)
        return;
    freerdp_input_send_keyboard_event(Context->input, KBD_FLAGS_DOWN, Scancode);
    freerdp_input_send_keyboard_event(Context->input, KBD_FLAGS_RELEASE, Scancode);
}

static DWORD WINAPI
ClientThread(PVOID Parameter)
{
    PRDP_CLIENT Client = Parameter;
    HANDLE Events[MAXIMUM_WAIT_OBJECTS];
    char Routing[64];
    freerdp *Instance = Client->Instance;
    rdpSettings *Settings = Instance->context->settings;
    char Computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD Count, Size = sizeof(Computer);
    BOOL Set;

    /* Windows 11 refuses explicit NTLM credentials without a domain to SYSTEM on a loopback connection */
    Set = GetComputerNameA(Computer, &Size) &&
          freerdp_settings_set_string(Settings, FreeRDP_Domain, Computer) &&
          freerdp_settings_set_string(Settings, FreeRDP_ServerHostname, "127.0.0.1") &&
          freerdp_settings_set_uint32(Settings, FreeRDP_ServerPort, 3389) &&
          freerdp_settings_set_string(Settings, FreeRDP_Username, Client->User) &&
          freerdp_settings_set_string(Settings, FreeRDP_Password, Client->Password ? Client->Password : RdpTestPassword()) &&
          freerdp_settings_set_bool(Settings, FreeRDP_IgnoreCertificate, TRUE) &&
          freerdp_settings_set_bool(Settings, FreeRDP_NlaSecurity, TRUE) &&
          freerdp_settings_set_bool(Settings, FreeRDP_ExtSecurity, TRUE) &&
          freerdp_settings_set_bool(Settings, FreeRDP_DeactivateClientDecoding, !Client->Frame);
    if (Set && Client->Frame)
        Set = freerdp_settings_set_uint32(Settings, FreeRDP_DesktopWidth, Client->Width) &&
              freerdp_settings_set_uint32(Settings, FreeRDP_DesktopHeight, Client->Height);
    if (Set && Client->RoutingUser)
    {
        _snprintf(Routing, sizeof(Routing), "Cookie: msts=user=%s\r\n", Client->RoutingUser);
        Routing[sizeof(Routing) - 1] = 0;
        Set = freerdp_settings_set_pointer_len(Settings, FreeRDP_LoadBalanceInfo, Routing, strlen(Routing));
    }
    if (Set && freerdp_connect(Instance))
    {
        InterlockedExchange(&Client->Alive, TRUE);
        SetEvent(Client->Connected);
        while (WaitForSingleObject(Client->Stop, 0) == WAIT_TIMEOUT)
        {
            Count = freerdp_get_event_handles(Instance->context, Events, ARRAYSIZE(Events) - 1);
            if (!Count)
                break;
            Events[Count++] = Client->Stop;
            SendPendingKey(Client, Instance->context);
            CopyWantedFrame(Client, Instance->context);
            if (WaitForMultipleObjects(Count, Events, FALSE, 100) == WAIT_FAILED ||
                !freerdp_check_event_handles(Instance->context) || freerdp_shall_disconnect_context(Instance->context))
            {
                Client->Error = freerdp_get_last_error(Instance->context);
                Client->ErrorInfo = freerdp_error_info(Instance);
                InterlockedExchange(&Client->Disconnected, TRUE);
                break;
            }
        }
        freerdp_disconnect(Instance);
    }
    else
    {
        Client->Error = freerdp_get_last_error(Instance->context);
        SetEvent(Client->Connected);
    }
    InterlockedExchange(&Client->Alive, FALSE);
    return 0;
}

static BOOL
ClientStart(PRDP_CLIENT Client, const char *User, const char *RoutingUser, const char *Password, UINT32 Width,
            UINT32 Height)
{
    freerdp *Instance;

    ZeroMemory(Client, sizeof(*Client));
    Client->User = User;
    Client->RoutingUser = RoutingUser;
    Client->Password = Password;
    Client->Stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    Client->Connected = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Width && Height)
    {
        Client->Width = Width;
        Client->Height = Height;
        Client->Frame = calloc((SIZE_T)Width * Height, 4);
        Client->FrameReady = CreateEventW(NULL, FALSE, FALSE, NULL);
        ok(Client->Frame && Client->FrameReady, "Cannot keep a %lux%lu frame for %s\n", (ULONG)Width, (ULONG)Height, User);
        if (!Client->Frame || !Client->FrameReady)
            return FALSE;
    }
    Instance = freerdp_new();
    if (Instance)
        Instance->ContextSize = sizeof(CLIENT_CONTEXT);
    if (Instance && !freerdp_context_new(Instance))
    {
        freerdp_free(Instance);
        Instance = NULL;
    }
    if (Instance)
    {
        ((PCLIENT_CONTEXT)Instance->context)->Client = Client;
        Instance->context->update->SaveSessionInfo = SaveSessionInfo;
        if (Client->Frame)
        {
            Instance->PostConnect = StartDecoding;
            Instance->PostDisconnect = StopDecoding;
        }
    }
    ok(Instance != NULL, "Cannot make a client for %s\n", User);
    Client->Instance = Instance;
    if (Instance)
    {
        Client->Thread = CreateThread(NULL, 0, ClientThread, Client, 0, NULL);
        ok(Client->Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    }
    return Client->Thread != NULL;
}

BOOL
RdpClientStart(PRDP_CLIENT Client, const char *User, const char *RoutingUser)
{
    return ClientStart(Client, User, RoutingUser, NULL, 0, 0);
}

BOOL
RdpClientStartAs(PRDP_CLIENT Client, const char *User, const char *Password)
{
    return ClientStart(Client, User, NULL, Password, 0, 0);
}

BOOL
RdpClientStartSized(PRDP_CLIENT Client, const char *User, UINT32 Width, UINT32 Height)
{
    return ClientStart(Client, User, NULL, NULL, Width, Height);
}

BOOL
RdpClientStartSizedAs(PRDP_CLIENT Client, const char *User, const char *Password, UINT32 Width, UINT32 Height)
{
    return ClientStart(Client, User, NULL, Password, Width, Height);
}

BOOL
RdpClientWaitConnected(PRDP_CLIENT Client)
{
    BOOL Finished = WaitForSingleObject(Client->Connected, 120000) == WAIT_OBJECT_0;

    ok(Finished, "%s never finished connecting\n", Client->User);
    return Finished && Client->Alive;
}

VOID
RdpClientStop(PRDP_CLIENT Client)
{
    freerdp *Instance = Client->Instance;

    SetEvent(Client->Stop);
    if (Client->Thread)
    {
        freerdp_abort_connect_context(Instance->context);
        ok(WaitForSingleObject(Client->Thread, 60000) == WAIT_OBJECT_0, "the client of %s did not end\n",
           Client->User);
        CloseHandle(Client->Thread);
    }
    if (Instance)
    {
        freerdp_context_free(Instance);
        freerdp_free(Instance);
    }
    CloseHandle(Client->Stop);
    CloseHandle(Client->Connected);
    if (Client->FrameReady)
        CloseHandle(Client->FrameReady);
    free(Client->Frame);
}

BOOL
RdpClientCopyFrame(PRDP_CLIENT Client)
{
    if (!Client->Frame || !Client->Alive)
        return FALSE;
    InterlockedExchange(&Client->FrameWanted, TRUE);
    return WaitForSingleObject(Client->FrameReady, 5000) == WAIT_OBJECT_0;
}

VOID
RdpClientPressKey(PRDP_CLIENT Client, UINT16 Scancode)
{
    InterlockedExchange(&Client->Key, Scancode);
}

BOOL
RdpClientWaitNotify(PRDP_CLIENT Client, UINT32 Type, DWORD Timeout)
{
    DWORD Start = GetTickCount();
    LONG Index;

    for (;;)
    {
        for (Index = 0; Index < Client->NotifyCount; Index++)
        {
            if (Client->NotifyType[Index] == Type)
                return TRUE;
        }
        if (GetTickCount() - Start >= Timeout || Client->Disconnected)
            return FALSE;
        Sleep(100);
    }
}

/* A user who is active at the console makes the server ask the client first; Tab moves to Yes, as on Windows 11 */
BOOL
RdpClientAcceptBump(PRDP_CLIENT Client)
{
    if (!RdpClientWaitNotify(Client, LOGON_MSG_BUMP_OPTIONS, 15000))
        return FALSE;
    trace("%s answers the question to bump the active user\n", Client->User);
    Sleep(3000);
    RdpClientPressKey(Client, 0x0F);
    Sleep(1000);
    RdpClientPressKey(Client, 0x1C);
    return TRUE;
}
