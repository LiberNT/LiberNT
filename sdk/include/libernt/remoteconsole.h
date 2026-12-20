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
#define REMOTE_CONSOLE_REPORT     8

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

#define SESSION_STATE_PIPE L"\\\\.\\pipe\\LiberNT-SessionState"

#define SESSION_STATE_LOGON  1
#define SESSION_STATE_LOGOFF 2
#define SESSION_STATE_REMOTE 3
#define SESSION_STATE_QUERY  4
#define SESSION_STATE_TOKEN  5
#define SESSION_STATE_DISCONNECTED 6
#define SESSION_STATE_COUNTERS     7

#define SESSION_STATE_HAS_USER         0x00000001
#define SESSION_STATE_REMOTE_PRESENT   0x00000002
#define SESSION_STATE_REMOTE_CONNECTED 0x00000004

typedef struct _SESSION_STATE_MESSAGE
{
    ULONG Code;
    ULONG Status;
    ULONG Session;
    ULONG Flags;
    ULONG Connection;
    ULONG64 Token;
    LUID LogonId;
    LARGE_INTEGER LogonTime;
    WCHAR UserName[257];
    WCHAR Domain[256];
    UCHAR Sid[68];
    ULONG Created;
    ULONG Disconnected;
    ULONG Reconnected;
} SESSION_STATE_MESSAGE, *PSESSION_STATE_MESSAGE;
