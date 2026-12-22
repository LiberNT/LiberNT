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

/* The name of the server in "\\\\server\\share" */
inline std::wstring
ServerOfShare(const std::wstring &remote)
{
    size_t end;

    if (remote.length() < 3 || remote[0] != L'\\' || remote[1] != L'\\')
        return std::wstring();
    end = remote.find(L'\\', 2);
    return remote.substr(2, end == std::wstring::npos ? end : end - 2);
}

/* Bytes per second between two readings of a counter. One that went back belongs to a new connection. */
inline unsigned long long
ServerRate(unsigned long long before, unsigned long long now, unsigned long long milliseconds)
{
    if (milliseconds == 0 || now < before)
        return 0;
    return (now - before) * 1000 / milliseconds;
}

/* "TRAFFIC|received|sent" */
inline bool
ServerTraffic(const wchar_t *reply, unsigned long long &received, unsigned long long &sent)
{
    static const wchar_t Name[] = L"TRAFFIC|";
    unsigned long long *values[] = { &received, &sent };

    for (size_t i = 0; Name[i]; i++)
        if (*reply++ != Name[i])
            return false;
    for (int i = 0; i < 2; i++)
    {
        if (*reply < L'0' || *reply > L'9')
            return false;
        for (*values[i] = 0; *reply >= L'0' && *reply <= L'9'; reply++)
            *values[i] = *values[i] * 10 + (*reply - L'0');
        if (i == 0 && *reply++ != L'|')
            return false;
    }
    return *reply == 0 || *reply == L'\r';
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
