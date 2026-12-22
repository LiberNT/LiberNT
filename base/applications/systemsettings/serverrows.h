/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the Network folders page says about a connection
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include <string>
#include <vector>

struct ServerConnection
{
    std::wstring Local;
    std::wstring Remote;
    bool Connected;
};

inline wchar_t
ServerLetter(wchar_t ch)
{
    return ch >= L'a' && ch <= L'z' ? (wchar_t)(ch - L'a' + L'A') : ch;
}

inline bool
ServerSameName(const std::wstring &a, const std::wstring &b)
{
    if (a.length() != b.length())
        return false;
    for (size_t i = 0; i < a.length(); i++)
        if (ServerLetter(a[i]) != ServerLetter(b[i]))
            return false;
    return true;
}

/* The connections that exist come first. A remembered one is added when it is not among them. */
inline void
AddServerConnection(std::vector<ServerConnection> &list, const std::wstring &local, const std::wstring &remote, bool connected)
{
    static const std::wstring Pipes = L"\\IPC$";

    if (remote.empty() ||
        (remote.length() > Pipes.length() && ServerSameName(remote.substr(remote.length() - Pipes.length()), Pipes)))
        return;
    for (const ServerConnection &other : list)
        if (ServerSameName(other.Local, local) && (!local.empty() || ServerSameName(other.Remote, remote)))
            return;
    list.push_back({ local, remote, connected });
}

inline std::wstring
ServerConnectionTitle(const ServerConnection &connection)
{
    return connection.Local.empty() ? connection.Remote : connection.Local + L"  " + connection.Remote;
}

#define SERVER_PROTOCOL_SMB       0x00020000
#define SERVER_PROTOCOL_PRIVACY   0x00000008
#define SERVER_PROTOCOL_INTEGRITY 0x00000010

/* FILE_REMOTE_PROTOCOL_INFO in words. An encrypted connection is signed as well, which goes without saying. */
inline std::wstring
ServerProtocolText(unsigned protocol, unsigned major, unsigned minor, unsigned revision, unsigned flags,
                   const std::wstring &encrypted, const std::wstring &hasSignature)
{
    std::wstring text;

    if (protocol != SERVER_PROTOCOL_SMB || major > 9 || minor > 9 || revision > 9)
        return text;
    text = L"SMB ";
    text += (wchar_t)(L'0' + major);
    text += L'.';
    text += (wchar_t)(L'0' + minor);
    if (revision)
    {
        text += L'.';
        text += (wchar_t)(L'0' + revision);
    }
    if (flags & SERVER_PROTOCOL_PRIVACY)
        text += L" \x00B7 " + encrypted;
    else if (flags & SERVER_PROTOCOL_INTEGRITY)
        text += L" \x00B7 " + hasSignature;
    return text;
}
