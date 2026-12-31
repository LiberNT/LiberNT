/*
 * PROJECT:     LiberNT wtsapi32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Local WTS session information and client defaults
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdlib.h>
#include <wchar.h>
#include <stdio.h>
#include <assert.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <wtsapi32.h>
#include <remoteconsole.h>
#include "query.h"

WTS_CONNECTSTATE_CLASS
WtsDescribeSession(DWORD SessionId, SESSION_STATE_MESSAGE *Message, WCHAR *Station)
{
    BOOL LoggedOn;

    if (!wts_query_session_state(SessionId, Message))
        Message->Flags = 0;
    LoggedOn = (Message->Flags & SESSION_STATE_HAS_USER) != 0;
    if (!LoggedOn)
    {
        Message->UserName[0] = 0;
        Message->Domain[0] = 0;
        Message->LogonTime.QuadPart = 0;
    }

    Station[0] = 0;
    if (!SessionId)
    {
        lstrcpynW(Station, L"Services", WINSTATIONNAME_LENGTH + 1);
        return WTSDisconnected;
    }
    if (Message->Flags & SESSION_STATE_REMOTE_PRESENT)
    {
        if (!(Message->Flags & SESSION_STATE_REMOTE_CONNECTED))
            return WTSDisconnected;
        swprintf(Station, WINSTATIONNAME_LENGTH + 1, L"RDP-Tcp#%lu", Message->Connection);
        return WTSActive;
    }
    if (SessionId == WTSGetActiveConsoleSessionId())
    {
        lstrcpynW(Station, L"Console", WINSTATIONNAME_LENGTH + 1);
        return LoggedOn ? WTSActive : WTSConnected;
    }
    return LoggedOn ? WTSActive : WTSDisconnected;
}

static BOOL
ReturnValue(void **Buffer, DWORD *Count, DWORD Size, const void *Data, DWORD Error)
{
    void *Copy;

    assert(Size != 0);
    Copy = calloc(1, Size);
    if (!Copy)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    if (Data)
        memcpy(Copy, Data, Size);
    *Buffer = Copy;
    *Count = Size;
    SetLastError(Error);
    return TRUE;
}

static BOOL
ReturnString(void **Buffer, DWORD *Count, const WCHAR *Text, BOOL Wide)
{
    int Size;
    char *Copy;

    if (Wide)
        return ReturnValue(Buffer, Count, (lstrlenW(Text) + 1) * sizeof(WCHAR), Text, ERROR_NO_TOKEN);

    Size = WideCharToMultiByte(CP_ACP, 0, Text, -1, NULL, 0, NULL, NULL);
    if (!Size)
        return FALSE;
    Copy = malloc(Size);
    if (!Copy)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    if (!WideCharToMultiByte(CP_ACP, 0, Text, -1, Copy, Size, NULL, NULL))
    {
        DWORD Error = GetLastError();
        free(Copy);
        SetLastError(Error);
        return FALSE;
    }
    *Buffer = Copy;
    *Count = Size;
    SetLastError(ERROR_NO_TOKEN);
    return TRUE;
}

static BOOL
CopyName(char *Dest, int Capacity, const WCHAR *Source)
{
    int Length = lstrlenW(Source);
    int Bytes;

    while (Length > 0)
    {
        Bytes = WideCharToMultiByte(CP_ACP, 0, Source, Length, Dest, Capacity - 1, NULL, NULL);
        if (Bytes)
        {
            assert(Bytes < Capacity);
            Dest[Bytes] = 0;
            return TRUE;
        }
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER)
            return FALSE;
        --Length;
    }
    Dest[0] = 0;
    return TRUE;
}

static BOOL
ReturnSession(void **Buffer, DWORD *Count, BOOL Wide, BOOL Extended, DWORD Id, WTS_CONNECTSTATE_CLASS State,
              const WCHAR *Station, const SESSION_STATE_MESSAGE *Message)
{
    LARGE_INTEGER Now;
    FILETIME Time;

    GetSystemTimeAsFileTime(&Time);
    Now.LowPart = Time.dwLowDateTime;
    Now.HighPart = Time.dwHighDateTime;
    if (Extended)
    {
        if (Wide)
        {
            WTSINFOEXW Info = {0};
            WTSINFOEX_LEVEL1_W *Level = &Info.Data.WTSInfoExLevel1;

            Info.Level = 1;
            Level->SessionId = Id;
            Level->SessionState = State;
            Level->SessionFlags = WTS_SESSIONSTATE_UNKNOWN;
            lstrcpynW(Level->WinStationName, Station, ARRAYSIZE(Level->WinStationName));
            lstrcpynW(Level->UserName, Message->UserName, ARRAYSIZE(Level->UserName));
            lstrcpynW(Level->DomainName, Message->Domain, ARRAYSIZE(Level->DomainName));
            Level->LogonTime = Message->LogonTime;
            Level->CurrentTime = Now;
            return ReturnValue(Buffer, Count, sizeof(Info), &Info, ERROR_SUCCESS);
        }
        else
        {
            WTSINFOEXA Info = {0};
            WTSINFOEX_LEVEL1_A *Level = &Info.Data.WTSInfoExLevel1;

            Info.Level = 1;
            Level->SessionId = Id;
            Level->SessionState = State;
            Level->SessionFlags = WTS_SESSIONSTATE_UNKNOWN;
            if (!CopyName(Level->WinStationName, sizeof(Level->WinStationName), Station) ||
                !CopyName(Level->UserName, sizeof(Level->UserName), Message->UserName) ||
                !CopyName(Level->DomainName, sizeof(Level->DomainName), Message->Domain))
                return FALSE;
            Level->LogonTime = Message->LogonTime;
            Level->CurrentTime = Now;
            return ReturnValue(Buffer, Count, sizeof(Info), &Info, ERROR_SUCCESS);
        }
    }

    if (Wide)
    {
        WTSINFOW Info = {0};

        Info.SessionId = Id;
        Info.State = State;
        lstrcpynW(Info.WinStationName, Station, ARRAYSIZE(Info.WinStationName));
        lstrcpynW(Info.UserName, Message->UserName, ARRAYSIZE(Info.UserName));
        lstrcpynW(Info.Domain, Message->Domain, ARRAYSIZE(Info.Domain));
        Info.LogonTime = Message->LogonTime;
        Info.CurrentTime = Now;
        return ReturnValue(Buffer, Count, sizeof(Info), &Info, ERROR_NO_TOKEN);
    }
    else
    {
        WTSINFOA Info = {0};

        Info.SessionId = Id;
        Info.State = State;
        if (!CopyName(Info.WinStationName, sizeof(Info.WinStationName), Station) ||
            !CopyName(Info.UserName, sizeof(Info.UserName), Message->UserName) ||
            !CopyName(Info.Domain, sizeof(Info.Domain), Message->Domain))
            return FALSE;
        Info.LogonTime = Message->LogonTime;
        Info.CurrentTime = Now;
        return ReturnValue(Buffer, Count, sizeof(Info), &Info, ERROR_NO_TOKEN);
    }
}

BOOL
WtsQuerySession(DWORD SessionId, WTS_INFO_CLASS Class, BOOL Wide, void **Buffer, DWORD *Count)
{
    DWORD SavedError = GetLastError();
    SESSION_STATE_MESSAGE Message;
    WCHAR Station[WINSTATIONNAME_LENGTH + 1];
    WTS_CONNECTSTATE_CLASS State;
    USHORT Protocol;
    BYTE Remote;

    if (!Buffer || !Count)
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }
    switch (Class)
    {
        case WTSInitialProgram:
        case WTSApplicationName:
        case WTSWorkingDirectory:
        case WTSOEMId:
        case WTSClientName:
        case WTSClientDirectory:
            return ReturnValue(Buffer, Count, Wide ? sizeof(WCHAR) : sizeof(char), NULL, ERROR_SUCCESS);
        case WTSClientBuildNumber:
        case WTSClientHardwareId:
            return ReturnValue(Buffer, Count, sizeof(ULONG), NULL, ERROR_SUCCESS);
        case WTSClientProductId:
            return ReturnValue(Buffer, Count, sizeof(USHORT), NULL, ERROR_SUCCESS);
        case WTSClientAddress:
            return ReturnValue(Buffer, Count, sizeof(WTS_CLIENT_ADDRESS), NULL, ERROR_SUCCESS);
        case WTSClientDisplay:
            return ReturnValue(Buffer, Count, sizeof(WTS_CLIENT_DISPLAY), NULL, ERROR_SUCCESS);
        case WTSClientInfo:
            return ReturnValue(Buffer, Count, Wide ? sizeof(WTSCLIENTW) : sizeof(WTSCLIENTA), NULL, ERROR_SUCCESS);
        case WTSConfigInfo:
        {
            WTSCONFIGINFOW Config = {0};
            Config.version = 1;
            return ReturnValue(Buffer, Count, Wide ? sizeof(Config) : sizeof(WTSCONFIGINFOA), &Config, ERROR_SUCCESS);
        }
        case WTSIdleTime:
        case WTSLogonTime:
        case WTSIncomingBytes:
        case WTSOutgoingBytes:
        case WTSIncomingFrames:
        case WTSOutgoingFrames:
        case WTSValidationInfo:
            SetLastError(ERROR_NOT_SUPPORTED);
            return FALSE;
        case WTSSessionAddressV4:
            SetLastError(RPC_S_SERVER_UNAVAILABLE);
            return FALSE;
        case WTSSessionId:
        case WTSClientProtocolType:
        case WTSIsRemoteSession:
        case WTSUserName:
        case WTSDomainName:
        case WTSWinStationName:
        case WTSConnectState:
        case WTSSessionInfo:
        case WTSSessionInfoEx:
            break;
        default:
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
    }

    if (SessionId == WTS_CURRENT_SESSION && !ProcessIdToSessionId(GetCurrentProcessId(), &SessionId))
        return FALSE;
    if (Class == WTSSessionId)
        return ReturnValue(Buffer, Count, sizeof(SessionId), &SessionId, SavedError);
    if (Class != WTSClientProtocolType && !wts_session_exists(SessionId))
    {
        SetLastError(Class == WTSSessionInfoEx ? RPC_S_INVALID_TAG : ERROR_FILE_NOT_FOUND);
        return FALSE;
    }

    State = WtsDescribeSession(SessionId, &Message, Station);
    Remote = !!(Message.Flags & SESSION_STATE_REMOTE_PRESENT);
    switch (Class)
    {
        case WTSClientProtocolType:
            Protocol = Remote ? WTS_PROTOCOL_TYPE_RDP : WTS_PROTOCOL_TYPE_CONSOLE;
            return ReturnValue(Buffer, Count, sizeof(Protocol), &Protocol, ERROR_SUCCESS);
        case WTSIsRemoteSession:
            return ReturnValue(Buffer, Count, sizeof(Remote), &Remote, ERROR_SUCCESS);
        case WTSUserName:
            return ReturnString(Buffer, Count, Message.UserName, Wide);
        case WTSDomainName:
            return ReturnString(Buffer, Count, Message.Domain, Wide);
        case WTSWinStationName:
            return ReturnString(Buffer, Count, Station, Wide);
        case WTSConnectState:
            return ReturnValue(Buffer, Count, sizeof(State), &State, ERROR_NO_TOKEN);
        default:
            return ReturnSession(Buffer, Count, Wide, Class == WTSSessionInfoEx, SessionId, State, Station, &Message);
    }
}
