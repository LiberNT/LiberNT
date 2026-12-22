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

#define DETAILS_LIFETIME 10000

struct ServerDetail
{
    std::wstring Remote;
    std::wstring Text;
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
DescribeConnection(const std::wstring &remote)
{
    FILE_REMOTE_PROTOCOL_INFO info = { };
    std::wstring text;
    HANDLE folder = CreateFileW((remote + L"\\").c_str(), FILE_READ_ATTRIBUTES,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                                FILE_FLAG_BACKUP_SEMANTICS, NULL);

    if (folder == INVALID_HANDLE_VALUE)
        return Win32Message(GetLastError());
    if (GetFileInformationByHandleEx(folder, FileRemoteProtocolInfo, &info, sizeof(info)))
        text = ServerProtocolText(info.Protocol, info.ProtocolMajorVersion, info.ProtocolMinorVersion,
                                  info.ProtocolRevision, info.Flags, Str(IDS_SERVERS_ENCRYPTED), Str(IDS_SERVERS_SIGNED));
    CloseHandle(folder);
    return text;
}

static void
AskDetails(SettingsHost *host, const std::vector<ServerConnection> &list, const std::wstring &names)
{
    std::vector<ServerDetail> *found = new std::vector<ServerDetail>();

    for (const ServerConnection &connection : list)
        if (connection.Connected)
            found->push_back({ connection.Remote, std::wstring() });
    Asking = true;
    host->RunJob([found]()
                 {
                     for (ServerDetail &detail : *found)
                         detail.Text = DescribeConnection(detail.Remote);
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

static std::wstring
KnownDetail(const std::wstring &remote)
{
    for (const ServerDetail &detail : Details)
        if (!lstrcmpiW(detail.Remote.c_str(), remote.c_str()))
            return detail.Text;
    return std::wstring();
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
                         ShowError(host->Window(), error);
                     host->Refresh();
                 });
}

static void
AddConnections(PageBuilder &page)
{
    SettingsHost *host = page.Host;
    std::vector<ServerConnection> list;
    std::wstring names;

    page.Group(Str(IDS_SERVERS_CONNECTED));
    page.Button(Str(IDS_SERVERS_MAP), Str(IDS_SERVERS_MAP_DESC), L"hard_drive_20_regular", Str(IDS_ADD),
                [host](int)
                {
                    WNetConnectionDialog(host->Window(), RESOURCETYPE_DISK);
                    host->Refresh();
                });
    if (page.Indexing)
        return;
    ReadConnections(RESOURCE_CONNECTED, list);
    ReadConnections(RESOURCE_REMEMBERED, list);
    if (list.empty())
        page.Text(Str(IDS_SERVERS_NONE));
    for (const ServerConnection &connection : list)
        if (connection.Connected)
            names += connection.Remote + L"\n";
    if (!Asking && !names.empty() && (names != DetailsFor || GetTickCount64() - DetailsAt >= DETAILS_LIFETIME))
        AskDetails(host, list, names);
    for (const ServerConnection &connection : list)
        page.Button(ServerConnectionTitle(connection),
                    connection.Connected ? KnownDetail(connection.Remote) : Str(IDS_SERVERS_NOT_CONNECTED),
                    connection.Local.empty() ? L"folder_open_20_regular" : L"hard_drive_20_regular", Str(IDS_DISCONNECT),
                    [host, connection](int) { Disconnect(host, connection, false); });
}

static void
RemoveAccount(SettingsHost *host, const std::wstring &target, DWORD type)
{
    if (!Confirm(host->Window(), Format(IDS_SERVERS_REMOVE_TITLE, target.c_str()), Str(IDS_SERVERS_REMOVE_TEXT),
                 Str(IDS_REMOVE)))
        return;
    if (!CredDeleteW(target.c_str(), type, 0) && GetLastError() != ERROR_NOT_FOUND)
        ShowError(host->Window(), GetLastError());
    host->Refresh();
}

static void
AddAccounts(PageBuilder &page)
{
    SettingsHost *host = page.Host;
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
            page.Button(target, list[i]->UserName ? list[i]->UserName : L"", L"key_20_regular", Str(IDS_REMOVE),
                        [host, target, type](int) { RemoveAccount(host, target, type); });
        }
        CredFree(list);
    }
    if (!any)
        page.Text(Str(IDS_SERVERS_NO_ACCOUNTS));
}

void
BuildServers(PageBuilder &page)
{
    AddConnections(page);
    AddAccounts(page);
}
