/*
 * PROJECT:     LiberNT Remote Desktop
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private pipe between the RDP server and Winlogon for a session taken over remotely
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#pragma once

#define REMOTE_CONSOLE_PIPE_FORMAT L"\\\\.\\pipe\\LiberNT-RemoteConsole-%lu"

#define REMOTE_CONSOLE_CONNECT    1
#define REMOTE_CONSOLE_DISCONNECT 2
#define REMOTE_CONSOLE_ATTACH     3
#define REMOTE_CONSOLE_ASK        4
#define REMOTE_CONSOLE_LEAVE      5
#define REMOTE_CONSOLE_END        6
#define REMOTE_CONSOLE_BUSY       7

#define REMOTE_CONSOLE_KEY L"SYSTEM\\CurrentControlSet\\Control\\Terminal Server\\RemoteSessions"
#define SESSION_LOGON_KEY L"SYSTEM\\CurrentControlSet\\Control\\Terminal Server\\SessionLogons"

typedef struct _REMOTE_CONSOLE_MESSAGE
{
    ULONG Code;
    ULONG Status;
    ULONG Connection;
    WCHAR UserName[257];
    WCHAR Domain[256];
    WCHAR Password[256];
} REMOTE_CONSOLE_MESSAGE, *PREMOTE_CONSOLE_MESSAGE;

#define SESSION_MANAGER_PIPE L"\\\\.\\pipe\\LiberNT-SessionManager"

#define SESSION_MANAGER_CONSOLE_SIGNIN 1
#define SESSION_MANAGER_CONSOLE_BUMP   2
#define SESSION_MANAGER_REMOTE_SIGNIN  3
#define SESSION_MANAGER_DROP_CLIENT    4

#define SESSION_MANAGER_SESSION_ENDS   0x00000001

typedef struct _SESSION_MANAGER_MESSAGE
{
    ULONG Code;
    ULONG Status;
    ULONG Session;
    UCHAR Sid[68];
    WCHAR User[514];
    ULONG Notice;
    ULONG NoticeData;
    ULONG Flags;
} SESSION_MANAGER_MESSAGE, *PSESSION_MANAGER_MESSAGE;

#define SESSION_CONTROL_PIPE L"\\\\.\\pipe\\LiberNT-SessionControl"

#define SESSION_CONTROL_DISCONNECT 1
#define SESSION_CONTROL_CONNECT    2

#define SESSION_CONTROL_NO_PASSWORD 0x00000001

typedef struct _SESSION_CONTROL_MESSAGE
{
    ULONG Code;
    ULONG Status;
    ULONG Session;
    ULONG Target;
    ULONG Flags;
    WCHAR Password[256];
} SESSION_CONTROL_MESSAGE, *PSESSION_CONTROL_MESSAGE;
