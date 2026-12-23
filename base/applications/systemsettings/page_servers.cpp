/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Network folders page: connected drives and folders, and the accounts saved for servers
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "settings.h"
#include "serverrows.h"
#include <wincred.h>
#include <winnetwk.h>
#include <libernt/logonprompt.h>
#include <logon.h>
#include <mapping_client.h>

#define DETAILS_LIFETIME 10000
#define SPEED_INTERVAL   1000
#define PROPERTY_PERSISTENT 1 /* of WNetSetConnectionW */

/* what the page is about, in its parameter */
static const std::wstring CONNECTION_PAGE = L"connection|";
static const std::wstring ACCOUNT_PAGE = L"account|";

struct ServerDetail
{
    std::wstring Remote;
    std::wstring Text;
    std::wstring Version;
    std::wstring Protection;
    std::wstring Account;
};

static std::vector<ServerDetail> Details;
static std::wstring DetailsFor;
static ULONGLONG DetailsAt;
static bool Asking;

static void
ReadConnections(DWORD scope, std::vector<ServerConnection> &list)
{
    std::vector<BYTE> buffer(16384);
    HANDLE handle;

    if (WNetOpenEnumW(scope, RESOURCETYPE_DISK, 0, NULL, &handle) != NO_ERROR)
        return;
    for (;;)
    {
        DWORD count = MAXDWORD, size = (DWORD)buffer.size();
        LPNETRESOURCEW resource = (LPNETRESOURCEW)buffer.data();
        DWORD error = WNetEnumResourceW(handle, &count, resource, &size);

        if (error == ERROR_MORE_DATA && size > buffer.size())
        {
            buffer.resize(size);
            continue;
        }
        if (error != NO_ERROR)
            break;
        for (DWORD i = 0; i < count; i++)
            AddServerConnection(list, resource[i].lpLocalName ? resource[i].lpLocalName : L"",
                                resource[i].lpRemoteName ? resource[i].lpRemoteName : L"", scope == RESOURCE_CONNECTED);
    }
    WNetCloseEnum(handle);
}

static std::wstring
ServerMessage(DWORD error)
{
    HMODULE credui = LoadLibraryW(L"credui.dll");
    PLNT_NETWORK_ERROR explain = credui ? (PLNT_NETWORK_ERROR)GetProcAddress(credui, LNT_NETWORK_ERROR_ENTRY) : NULL;
    WCHAR text[512];
    bool known = explain && explain(error, text, _countof(text));

    if (credui)
        FreeLibrary(credui);
    return known ? std::wstring(text) : Win32Message(error);
}

static std::wstring
SessionAccount(const std::wstring &server)
{
    static const WCHAR Name[] = SMBC_CTL_CMD_ACCOUNT L"|";
    WCHAR reply[SMBC_CTL_PAYLOAD_CHARS];
    ULONG chars;

    if (SmbcCtlExecute((Name + server).c_str(), reply, _countof(reply), &chars) != NO_ERROR ||
        wcsncmp(reply, Name, _countof(Name) - 1))
        return std::wstring();
    reply[wcscspn(reply, L"\r\n")] = 0;
    return reply + _countof(Name) - 1;
}

static void
DescribeConnection(ServerDetail &detail)
{
    FILE_REMOTE_PROTOCOL_INFO info = { };
    HANDLE folder = CreateFileW((detail.Remote + L"\\").c_str(), FILE_READ_ATTRIBUTES,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                                FILE_FLAG_BACKUP_SEMANTICS, NULL);

    if (folder == INVALID_HANDLE_VALUE)
    {
        detail.Text = ServerMessage(GetLastError());
        return;
    }
    if (GetFileInformationByHandleEx(folder, FileRemoteProtocolInfo, &info, sizeof(info)))
    {
        detail.Version = ServerProtocolText(info.Protocol, info.ProtocolMajorVersion, info.ProtocolMinorVersion,
                                            info.ProtocolRevision, 0, std::wstring(), std::wstring());
        detail.Text = ServerProtocolText(info.Protocol, info.ProtocolMajorVersion, info.ProtocolMinorVersion,
                                         info.ProtocolRevision, info.Flags, Str(IDS_SERVERS_ENCRYPTED),
                                         Str(IDS_SERVERS_SIGNED));
        detail.Protection = Str(info.Flags & SERVER_PROTOCOL_PRIVACY ? IDS_SERVERS_ENCRYPTED :
                                info.Flags & SERVER_PROTOCOL_INTEGRITY ? IDS_SERVERS_SIGNED : IDS_SERVERS_UNPROTECTED);
    }
    detail.Account = SessionAccount(ServerOfShare(detail.Remote));
    CloseHandle(folder);
}

static void
AskDetails(SettingsHost *host, const std::vector<ServerConnection> &list, const std::wstring &names)
{
    std::vector<ServerDetail> *found = new std::vector<ServerDetail>();

    for (const ServerConnection &connection : list)
    {
        ServerDetail detail;

        if (!connection.Connected)
            continue;
        detail.Remote = connection.Remote;
        found->push_back(detail);
    }
    Asking = true;
    host->RunJob([found]()
                 {
                     for (ServerDetail &detail : *found)
                         DescribeConnection(detail);
                 },
                 [host, found, names]()
                 {
                     Details.swap(*found);
                     delete found;
                     DetailsFor = names;
                     DetailsAt = GetTickCount64();
                     Asking = false;
                     host->Refresh();
                 });
}

static ServerDetail
KnownDetail(const std::wstring &remote)
{
    for (const ServerDetail &detail : Details)
        if (!lstrcmpiW(detail.Remote.c_str(), remote.c_str()))
            return detail;
    return ServerDetail();
}

static void
Disconnect(SettingsHost *host, const ServerConnection &connection, bool force)
{
    DWORD *result = new DWORD(NO_ERROR);
    std::wstring name = connection.Local.empty() ? connection.Remote : connection.Local;

    host->RunJob([result, name, force]()
                 {
                     *result = WNetCancelConnection2W(name.c_str(), CONNECT_UPDATE_PROFILE, force);
                 },
                 [host, result, connection, name]()
                 {
                     DWORD error = *result;

                     delete result;
                     if (error == ERROR_OPEN_FILES || error == ERROR_DEVICE_IN_USE)
                     {
                         if (Confirm(host->Window(), Format(IDS_SERVERS_IN_USE_TITLE, name.c_str()),
                                     Str(IDS_SERVERS_IN_USE), Str(IDS_DISCONNECT)))
                             Disconnect(host, connection, true);
                         return;
                     }
                     if (error != NO_ERROR && error != ERROR_NOT_CONNECTED)
                     {
                         ShowError(host->Window(), error);
                         host->Refresh();
                         return;
                     }
                     host->Back();
                 });
}

static void
ReadAll(SettingsHost *host, std::vector<ServerConnection> &list)
{
    std::wstring names;

    ReadConnections(RESOURCE_CONNECTED, list);
    ReadConnections(RESOURCE_REMEMBERED, list);
    for (const ServerConnection &connection : list)
        if (connection.Connected)
            names += connection.Remote + L"\n";
    if (!Asking && !names.empty() && (names != DetailsFor || GetTickCount64() - DetailsAt >= DETAILS_LIFETIME))
        AskDetails(host, list, names);
}

static void
AddConnections(PageBuilder &page)
{
    SettingsHost *host = page.Host;
    std::vector<ServerConnection> list;

    page.Group(Str(IDS_SERVERS_CONNECTED));
    page.Button(Str(IDS_SERVERS_MAP), Str(IDS_SERVERS_MAP_DESC), L"hard_drive_20_regular", Str(IDS_ADD),
                [host](int)
                {
                    WNetConnectionDialog(host->Window(), RESOURCETYPE_DISK);
                    host->Refresh();
                });
    if (page.Indexing)
        return;
    ReadAll(host, list);
    if (list.empty())
        page.Text(Str(IDS_SERVERS_NONE));
    for (const ServerConnection &connection : list)
        page.Navigate(ServerConnectionTitle(connection),
                      connection.Connected ? KnownDetail(connection.Remote).Text : Str(IDS_SERVERS_NOT_CONNECTED),
                      connection.Local.empty() ? L"folder_open_20_regular" : L"hard_drive_20_regular", PageId::Servers,
                      CONNECTION_PAGE + connection.Local + L"|" + connection.Remote);
}

static struct
{
    std::wstring Server;
    unsigned long long Received;
    unsigned long long Sent;
    ULONGLONG At;
    std::wstring Text;
    bool Busy;
} Speed;

static std::wstring
SizeText(unsigned long long bytes)
{
    WCHAR text[64] = L"";

    StrFormatByteSizeW((LONGLONG)bytes, text, _countof(text));
    return text;
}

struct SpeedSample
{
    std::wstring Server;
    unsigned long long Received;
    unsigned long long Sent;
    bool Known;
};

/* The counters of the client are read once a second while the page is open. */
static void
AskSpeed(SettingsHost *host, const std::wstring &server)
{
    SpeedSample *sample;

    host->SetTimerRefresh(SPEED_INTERVAL);
    if (Speed.Busy || (Speed.Server == server && GetTickCount64() - Speed.At < SPEED_INTERVAL * 9 / 10))
        return;
    sample = new SpeedSample { server, 0, 0, false };
    Speed.Busy = true;
    host->RunJob([sample]()
                 {
                     WCHAR reply[128];
                     ULONG chars;

                     sample->Known = SmbcCtlExecute((SMBC_CTL_CMD_TRAFFIC L"|" + sample->Server).c_str(), reply,
                                                    _countof(reply), &chars) == NO_ERROR &&
                                     ServerTraffic(reply, sample->Received, sample->Sent);
                 },
                 [sample]()
                 {
                     ULONGLONG now = GetTickCount64();
                     bool again = Speed.Server == sample->Server && Speed.At != 0;

                     Speed.Text = !sample->Known ? std::wstring() :
                         Format(IDS_SERVERS_SPEED_TEXT,
                                SizeText(again ? ServerRate(Speed.Received, sample->Received, now - Speed.At) : 0).c_str(),
                                SizeText(again ? ServerRate(Speed.Sent, sample->Sent, now - Speed.At) : 0).c_str());
                     Speed.Server = sample->Server;
                     Speed.Received = sample->Received;
                     Speed.Sent = sample->Sent;
                     Speed.At = sample->Known ? now : 0;
                     Speed.Busy = false;
                     delete sample;
                 });
}

static std::wstring TestedRemote, TestText;
static bool Testing;

static void
TestConnection(SettingsHost *host, const std::wstring &remote)
{
    std::wstring *text;

    if (Testing)
        return;
    text = new std::wstring();
    Testing = true;
    TestedRemote = remote;
    TestText = Str(IDS_SERVERS_TESTING);
    host->RunJob([text, remote]()
                 {
                     ULONGLONG start = GetTickCount64();
                     ULARGE_INTEGER available;

                     if (GetDiskFreeSpaceExW((remote + L"\\").c_str(), &available, NULL, NULL))
                         *text = Format(IDS_SERVERS_TEST_OK, Printf(L"%lu", (ULONG)(GetTickCount64() - start)).c_str());
                     else
                         *text = ServerMessage(GetLastError());
                 },
                 [host, text]()
                 {
                     TestText.swap(*text);
                     delete text;
                     Testing = false;
                     host->Refresh();
                 });
    host->Refresh();
}

static void
SetReconnect(SettingsHost *host, const std::wstring &local, bool on)
{
    DWORD value = on, error = WNetSetConnectionW(local.c_str(), PROPERTY_PERSISTENT, &value);

    if (error != NO_ERROR)
        ShowError(host->Window(), error);
    host->Refresh();
}

static void
BuildConnection(PageBuilder &page, const std::wstring &name)
{
    SettingsHost *host = page.Host;
    std::vector<ServerConnection> list, remembered;
    ServerConnection connection = ServerConnection();
    size_t bar = name.find(L'|');
    std::wstring local = name.substr(0, bar), remote = bar == std::wstring::npos ? L"" : name.substr(bar + 1);
    bool reconnect = false;

    ReadAll(host, list);
    for (const ServerConnection &other : list)
        if (ServerSameName(other.Local, local) && ServerSameName(other.Remote, remote))
            connection = other;
    page.Title = local.empty() ? remote : local + L" " + remote;
    page.Group();
    if (connection.Remote.empty())
    {
        page.Text(Str(IDS_SERVERS_NOT_CONNECTED));
        return;
    }
    if (connection.Connected)
    {
        ServerDetail detail = KnownDetail(remote);

        if (detail.Version.empty())
            page.Info(Str(IDS_SERVERS_VERSION), detail.Text, L"info_20_regular");
        else
        {
            page.Info(Str(IDS_SERVERS_VERSION), detail.Version, L"info_20_regular");
            page.Info(Str(IDS_SERVERS_PROTECTION), detail.Protection, L"shield_20_regular");
        }
        if (!detail.Account.empty())
            page.Info(Str(IDS_SERVERS_ACCOUNT), detail.Account, L"person_20_regular");
        AskSpeed(host, ServerOfShare(remote));
        page.Info(Str(IDS_SERVERS_SPEED), Speed.Server == ServerOfShare(remote) ? Speed.Text : L"",
                  L"arrow_sort_20_regular");
    }
    else
    {
        page.Text(Str(IDS_SERVERS_OFFLINE));
    }
    page.Group();
    if (connection.Connected && !local.empty())
    {
        ReadConnections(RESOURCE_REMEMBERED, remembered);
        for (const ServerConnection &other : remembered)
            reconnect = reconnect || ServerSameName(other.Local, local);
        page.Toggle(Str(IDS_SERVERS_RECONNECT), Str(IDS_SERVERS_RECONNECT_DESC), L"arrow_sync_20_regular", reconnect,
                    [host, local](int on) { SetReconnect(host, local, on != 0); });
    }
    page.Button(Str(IDS_SERVERS_TEST), ServerSameName(TestedRemote, remote) ? TestText : Str(IDS_SERVERS_TEST_DESC),
                L"globe_20_regular", Str(IDS_SERVERS_TEST_ACTION),
                [host, remote](int) { TestConnection(host, remote); });
    page.Button(Str(IDS_DISCONNECT), L"", L"plug_disconnected_20_regular", Str(IDS_DISCONNECT),
                [host, connection](int) { Disconnect(host, connection, false); });
}

static void
RemoveAccount(SettingsHost *host, const std::wstring &target, DWORD type)
{
    if (host->Window() && !Confirm(host->Window(), Format(IDS_SERVERS_REMOVE_TITLE, target.c_str()),
                                   Str(IDS_SERVERS_REMOVE_TEXT), Str(IDS_REMOVE)))
        return;
    if (!CredDeleteW(target.c_str(), type, 0) && GetLastError() != ERROR_NOT_FOUND)
    {
        ShowError(host->Window(), GetLastError());
        host->Refresh();
        return;
    }
    host->Back();
}

struct PasswordChange
{
    std::wstring Target;
    DWORD Persist;
    bool Saved;
};

static DWORD
CheckAccount(const std::wstring &server, PCWSTR user, PCWSTR password)
{
    WCHAR request[SMBC_CTL_PAYLOAD_CHARS], reply[64];
    ULONG chars;
    DWORD error;

    if (!SmbcLogonEncodeCommand(SMBC_LOGON_CHECK_COMMAND, server.c_str(), user, password, request, _countof(request)))
        return ERROR_BAD_USERNAME;
    error = SmbcCtlExecuteWait(request, reply, _countof(reply), &chars, SMBC_LOGON_TIMEOUT_MS);
    SecureZeroMemory(request, sizeof(request));
    if (error == NO_ERROR && !SmbcCtlParseStatus(reply, &error))
        error = ERROR_INVALID_DATA;
    return error;
}

static DWORD CALLBACK
TryPassword(PVOID context, PCWSTR user, PCWSTR password, BOOL save, BOOL *retry)
{
    PasswordChange *change = (PasswordChange *)context;
    CREDENTIALW credential = { };
    DWORD error = CheckAccount(change->Target, user, password);

    *retry = error != NO_ERROR;
    if (error != NO_ERROR || !save)
        return error;
    credential.Type = CRED_TYPE_DOMAIN_PASSWORD;
    credential.TargetName = &change->Target[0];
    credential.UserName = (PWSTR)user;
    credential.CredentialBlob = (LPBYTE)password;
    credential.CredentialBlobSize = lstrlenW(password) * sizeof(WCHAR);
    credential.Persist = change->Persist;
    change->Saved = CredWriteW(&credential, 0) != FALSE;
    return change->Saved ? NO_ERROR : GetLastError();
}

static std::wstring ChangedTarget;

static void
ChangePassword(SettingsHost *host, const std::wstring &target, const std::wstring &user, DWORD persist)
{
    HMODULE credui = LoadLibraryW(L"credui.dll");
    PLNT_LOGON_PROMPT prompt = credui ? (PLNT_LOGON_PROMPT)GetProcAddress(credui, LNT_LOGON_PROMPT_ENTRY) : NULL;
    PasswordChange change = { target, persist, false };
    DWORD error;

    if (!prompt)
        ShowError(host->Window(), ERROR_PROC_NOT_FOUND);
    else
    {
        error = prompt(host->Window(), target.c_str(), user.c_str(), NO_ERROR, TRUE, TryPassword, &change);
        if (change.Saved)
            ChangedTarget = target;
        if (error != NO_ERROR && error != ERROR_CANCELLED)
            ShowError(host->Window(), error);
    }
    if (credui)
        FreeLibrary(credui);
    host->Refresh();
}

static void
BuildAccount(PageBuilder &page, const std::wstring &target)
{
    SettingsHost *host = page.Host;
    std::wstring user;
    PCREDENTIALW credential;
    DWORD persist;

    page.Title = target;
    page.Group();
    if (!CredReadW(target.c_str(), CRED_TYPE_DOMAIN_PASSWORD, 0, &credential))
    {
        page.Text(Win32Message(GetLastError()));
        return;
    }
    user = credential->UserName ? credential->UserName : L"";
    persist = credential->Persist;
    CredFree(credential);
    page.Info(Str(IDS_USER_NAME), user, L"person_20_regular");
    page.Group();
    if (target.find_first_of(L"*/\\|") == std::wstring::npos)
        page.Button(Str(IDS_SERVERS_CHANGE_PASSWORD),
                    Str(ServerSameName(ChangedTarget, target) ? IDS_SERVERS_PASSWORD_SAVED : IDS_SERVERS_PASSWORD_DESC),
                    L"key_20_regular", Str(IDS_CHANGE),
                    [host, target, user, persist](int) { ChangePassword(host, target, user, persist); });
    page.Button(Str(IDS_SERVERS_REMOVE_ACCOUNT), Str(IDS_SERVERS_REMOVE_TEXT), L"delete_20_regular", Str(IDS_REMOVE),
                [host, target](int) { RemoveAccount(host, target, CRED_TYPE_DOMAIN_PASSWORD); });
}

static void
AddAccounts(PageBuilder &page)
{
    PCREDENTIALW *list = NULL;
    DWORD count = 0;
    bool any = false;

    if (page.Indexing)
        return;
    page.Group(Str(IDS_SERVERS_ACCOUNTS));
    if (CredEnumerateW(NULL, 0, &count, &list))
    {
        for (DWORD i = 0; i < count; i++)
        {
            DWORD type = list[i]->Type;
            std::wstring target = list[i]->TargetName ? list[i]->TargetName : L"";

            if (type != CRED_TYPE_DOMAIN_PASSWORD || target.empty())
                continue;
            any = true;
            page.Navigate(target, list[i]->UserName ? list[i]->UserName : L"", L"key_20_regular", PageId::Servers,
                          ACCOUNT_PAGE + target);
        }
        CredFree(list);
    }
    if (!any)
        page.Text(Str(IDS_SERVERS_NO_ACCOUNTS));
}

void
BuildServers(PageBuilder &page)
{
    if (page.Param.compare(0, CONNECTION_PAGE.length(), CONNECTION_PAGE) == 0)
        return BuildConnection(page, page.Param.substr(CONNECTION_PAGE.length()));
    if (page.Param.compare(0, ACCOUNT_PAGE.length(), ACCOUNT_PAGE) == 0)
        return BuildAccount(page, page.Param.substr(ACCOUNT_PAGE.length()));
    ChangedTarget.clear();
    if (!Testing)
        TestedRemote.clear();
    AddConnections(page);
    AddAccounts(page);
}
