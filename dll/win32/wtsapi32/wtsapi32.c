/* Copyright 2005 Ulrich Czekalla
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "ntstatus.h"
#ifdef __REACTOS__
#define WIN32_NO_STATUS
#endif
#include <stdarg.h>
#include <stdlib.h>
#include "windef.h"
#include "winbase.h"
#ifdef __REACTOS__
#include "wine/winternl.h"
#else
#include "winternl.h"
#endif
#include "winnls.h"
#include "lmcons.h"
#include "wtsapi32.h"
#include <libernt/wtssession.h>
#ifdef __REACTOS__
#include <ntsecapi.h>
#include "winreg.h"
#include "winsvc.h"
#include <remoteconsole.h>
#endif
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wtsapi);


/************************************************************
 *                WTSCloseServer  (WTSAPI32.@)
 */
void WINAPI WTSCloseServer(HANDLE hServer)
{
    FIXME("Stub %p\n", hServer);
}

/************************************************************
 *                WTSConnectSessionA  (WTSAPI32.@)
 */
BOOL WINAPI WTSConnectSessionA(ULONG LogonId, ULONG TargetLogonId, PSTR pPassword, BOOL bWait)
{
    WCHAR *password = NULL;
    BOOL ret;
    int len = 0;

    TRACE("%ld %ld %d\n", LogonId, TargetLogonId, bWait);
    if (pPassword)
    {
        len = MultiByteToWideChar(CP_ACP, 0, pPassword, -1, NULL, 0);
        if (!len)
            return FALSE;
        if (!(password = malloc(len * sizeof(WCHAR))))
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        MultiByteToWideChar(CP_ACP, 0, pPassword, -1, password, len);
    }
    ret = WTSConnectSessionW(LogonId, TargetLogonId, password, bWait);
    if (password)
    {
        SecureZeroMemory(password, len * sizeof(WCHAR));
        free(password);
    }
    return ret;
}

/************************************************************
 *                WTSConnectSessionW  (WTSAPI32.@)
 */
#ifdef __REACTOS__
/* The RDP server, which runs in session 0, decides from the caller's identity */
static BOOL wts_session_control(SESSION_CONTROL_MESSAGE *message)
{
    DWORD bytes, mode = PIPE_READMODE_MESSAGE;
    ULONG server_session = MAXDWORD;
    HANDLE pipe;
    BOOL done;

    pipe = CreateFileW(SESSION_CONTROL_PIPE, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                       SECURITY_SQOS_PRESENT | SECURITY_IMPERSONATION, NULL);
    if (pipe == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PIPE_BUSY && WaitNamedPipeW(SESSION_CONTROL_PIPE, 60000))
        pipe = CreateFileW(SESSION_CONTROL_PIPE, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                           SECURITY_SQOS_PRESENT | SECURITY_IMPERSONATION, NULL);
    if (pipe == INVALID_HANDLE_VALUE)
    {
        SecureZeroMemory(message->Password, sizeof(message->Password));
        SetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }
    done = GetNamedPipeServerSessionId(pipe, &server_session) && server_session == 0 &&
           SetNamedPipeHandleState(pipe, &mode, NULL, NULL) &&
           WriteFile(pipe, message, sizeof(*message), &bytes, NULL) &&
           ReadFile(pipe, message, sizeof(*message), &bytes, NULL) && bytes == sizeof(*message);
    CloseHandle(pipe);
    SecureZeroMemory(message->Password, sizeof(message->Password));
    if (!done)
    {
        SetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }
    if (message->Status != ERROR_SUCCESS)
    {
        SetLastError(message->Status);
        return FALSE;
    }
    return TRUE;
}

BOOL WINAPI WTSConnectSessionW(ULONG LogonId, ULONG TargetLogonId, PWSTR pPassword, BOOL bWait)
{
    SESSION_CONTROL_MESSAGE message = { SESSION_CONTROL_CONNECT };

    TRACE("%ld %ld %d\n", LogonId, TargetLogonId, bWait);
    message.Session = LogonId;
    message.Target = TargetLogonId;
    if (TargetLogonId == WTS_CURRENT_SESSION && !ProcessIdToSessionId(GetCurrentProcessId(), &message.Target))
        return FALSE;
    if (pPassword)
        lstrcpynW(message.Password, pPassword, ARRAY_SIZE(message.Password));
    else
        message.Flags = SESSION_CONTROL_NO_PASSWORD;
    return wts_session_control(&message);
}

/************************************************************
 *                WTSDisconnectSession  (WTSAPI32.@)
 */
BOOL WINAPI WTSDisconnectSession(HANDLE hServer, DWORD SessionId, BOOL bWait)
{
    SESSION_CONTROL_MESSAGE message = { SESSION_CONTROL_DISCONNECT };

    TRACE("%p 0x%08lx %d\n", hServer, SessionId, bWait);
    if (hServer != WTS_CURRENT_SERVER_HANDLE)
    {
        SetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }
    message.Session = SessionId;
    if (SessionId == WTS_CURRENT_SESSION && !ProcessIdToSessionId(GetCurrentProcessId(), &message.Session))
        return FALSE;
    return wts_session_control(&message);
}
#else
BOOL WINAPI WTSConnectSessionW(ULONG LogonId, ULONG TargetLogonId, PWSTR pPassword, BOOL bWait)
{
   FIXME("Stub %ld %ld (%s) %d\n", LogonId, TargetLogonId, debugstr_w(pPassword), bWait);
   return TRUE;
}

/************************************************************
 *                WTSDisconnectSession  (WTSAPI32.@)
 */
BOOL WINAPI WTSDisconnectSession(HANDLE hServer, DWORD SessionId, BOOL bWait)
{
    FIXME("Stub %p 0x%08lx %d\n", hServer, SessionId, bWait);
    return TRUE;
}
#endif

/************************************************************
 *                WTSEnableChildSessions  (WTSAPI32.@)
 */
BOOL WINAPI WTSEnableChildSessions(BOOL enable)
{
    FIXME("Stub %d\n", enable);
    return TRUE;
}


/************************************************************
 *                WTSEnumerateProcessesExW  (WTSAPI32.@)
 */
BOOL WINAPI WTSEnumerateProcessesExW(HANDLE server, DWORD *level, DWORD session_id,
        WCHAR **ret_info, DWORD *ret_count)
{
    SYSTEM_PROCESS_INFORMATION *nt_info, *nt_process;
    WTS_PROCESS_INFOW *info;
    ULONG nt_size = 4096;
    DWORD count, size;
    NTSTATUS status;
    char *p;

    TRACE("server %p, level %lu, session_id %#lx, ret_info %p, ret_count %p\n",
            server, *level, session_id, ret_info, ret_count);

    if (!ret_info || !ret_count)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (session_id != WTS_ANY_SESSION)
        FIXME("ignoring session id %#lx\n", session_id);

    if (*level)
    {
        FIXME("unhandled level %lu\n", *level);
        SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
        return FALSE;
    }

    if (!(nt_info = malloc(nt_size)))
    {
        SetLastError(ERROR_OUTOFMEMORY);
        return FALSE;
    }

    while ((status = NtQuerySystemInformation(SystemProcessInformation, nt_info,
            nt_size, NULL)) == STATUS_INFO_LENGTH_MISMATCH)
    {
        SYSTEM_PROCESS_INFORMATION *new_info;

        nt_size *= 2;
        if (!(new_info = realloc(nt_info, nt_size)))
        {
            free(nt_info);
            SetLastError(ERROR_OUTOFMEMORY);
            return FALSE;
        }
        nt_info = new_info;
    }
    if (status)
    {
        free(nt_info);
        SetLastError(RtlNtStatusToDosError(status));
        return FALSE;
    }

    size = 0;
    count = 0;
    nt_process = nt_info;
    for (;;)
    {
        size += sizeof(WTS_PROCESS_INFOW) + nt_process->ProcessName.Length + sizeof(WCHAR);
        size += offsetof(SID, SubAuthority[SID_MAX_SUB_AUTHORITIES]);
        ++count;

        if (!nt_process->NextEntryOffset)
            break;
        nt_process = (SYSTEM_PROCESS_INFORMATION *)((char *)nt_process + nt_process->NextEntryOffset);
    }

    if (!(info = malloc(size)))
    {
        free(nt_info);
        SetLastError(ERROR_OUTOFMEMORY);
        return FALSE;
    }
    p = (char *)(info + count);

    count = 0;
    nt_process = nt_info;
    for (;;)
    {
        HANDLE process, token;

        info[count].SessionId = nt_process->SessionId;
        info[count].ProcessId = (DWORD_PTR)nt_process->UniqueProcessId;

        info[count].pProcessName = (WCHAR *)p;
        memcpy(p, nt_process->ProcessName.Buffer, nt_process->ProcessName.Length);
        info[count].pProcessName[nt_process->ProcessName.Length / sizeof(WCHAR)] = 0;
        p += nt_process->ProcessName.Length + sizeof(WCHAR);

        info[count].pUserSid = NULL;
        if ((process = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, info[count].ProcessId)))
        {
            if (OpenProcessToken(process, TOKEN_QUERY, &token))
            {
                char buffer[sizeof(TOKEN_USER) + offsetof(SID, SubAuthority) + SID_MAX_SUB_AUTHORITIES * sizeof(DWORD)];
                TOKEN_USER *user = (TOKEN_USER *)buffer;
                DWORD size;

#ifdef __REACTOS__
                if (GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &size))
                {
                    info[count].pUserSid = p;
                    size = GetLengthSid(user->User.Sid);
                    memcpy(p, user->User.Sid, size);
                    p += size;
                }
#else
                GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &size);
                info[count].pUserSid = p;
                size = GetLengthSid(user->User.Sid);
                memcpy(p, user->User.Sid, size);
                p += size;
#endif
                CloseHandle(token);
            }
            CloseHandle(process);
        }

        ++count;
        if (!nt_process->NextEntryOffset)
            break;
        nt_process = (SYSTEM_PROCESS_INFORMATION *)((char *)nt_process + nt_process->NextEntryOffset);
    }

    *ret_info = (WCHAR *)info;
    *ret_count = count;
    SetLastError(0);
    return TRUE;
}

/************************************************************
 *                WTSEnumerateProcessesExA  (WTSAPI32.@)
 */
BOOL WINAPI WTSEnumerateProcessesExA(HANDLE server, DWORD *level, DWORD session_id, char **info, DWORD *count)
{
    FIXME("Stub %p %p %ld %p %p\n", server, level, session_id, info, count);
    if (count) *count = 0;
    return FALSE;
}

/************************************************************
 *                WTSEnumerateProcessesA  (WTSAPI32.@)
 */
BOOL WINAPI WTSEnumerateProcessesA(HANDLE hServer, DWORD Reserved, DWORD Version,
    PWTS_PROCESS_INFOA* ppProcessInfo, DWORD* pCount)
{
#ifdef __REACTOS__
    WTS_PROCESS_INFOW *infoW = NULL;
    WTS_PROCESS_INFOA *info;
    DWORD count = 0, size, i;
    char *p;
    int len;

    TRACE("%p 0x%08lx 0x%08lx %p %p\n", hServer, Reserved, Version, ppProcessInfo, pCount);

    if (Reserved || Version != 1)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!ppProcessInfo || !pCount)
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }

    if (!WTSEnumerateProcessesW(hServer, Reserved, Version, &infoW, &count))
        return FALSE;

    size = count * sizeof(*info);
    for (i = 0; i < count; i++)
    {
        if (infoW[i].pUserSid)
            size += GetLengthSid(infoW[i].pUserSid);
        size += WideCharToMultiByte(CP_ACP, 0, infoW[i].pProcessName, -1, NULL, 0, NULL, NULL);
    }

    if (!(info = malloc(size)))
    {
        WTSFreeMemory(infoW);
        SetLastError(ERROR_OUTOFMEMORY);
        return FALSE;
    }
    p = (char *)(info + count);

    for (i = 0; i < count; i++)
    {
        info[i].SessionId = infoW[i].SessionId;
        info[i].ProcessId = infoW[i].ProcessId;
        info[i].pUserSid = NULL;
        if (infoW[i].pUserSid)
        {
            DWORD sid_size = GetLengthSid(infoW[i].pUserSid);

            info[i].pUserSid = p;
            memcpy(p, infoW[i].pUserSid, sid_size);
            p += sid_size;
        }
    }
    for (i = 0; i < count; i++)
    {
        info[i].pProcessName = p;
        len = WideCharToMultiByte(CP_ACP, 0, infoW[i].pProcessName, -1, p, (char *)info + size - p, NULL, NULL);
        p += len;
    }
    WTSFreeMemory(infoW);

    *ppProcessInfo = info;
    *pCount = count;
    SetLastError(0);
    return TRUE;
#else
    FIXME("Stub %p 0x%08lx 0x%08lx %p %p\n", hServer, Reserved, Version,
          ppProcessInfo, pCount);

    if (!ppProcessInfo || !pCount) return FALSE;

    *pCount = 0;
    *ppProcessInfo = NULL;

    return TRUE;
#endif
}

/************************************************************
 *                WTSEnumerateProcessesW  (WTSAPI32.@)
 */
BOOL WINAPI WTSEnumerateProcessesW(HANDLE server, DWORD reserved, DWORD version,
        WTS_PROCESS_INFOW **info, DWORD *count)
{
    DWORD level = 0;

    TRACE("server %p, reserved %#lx, version %lu, info %p, count %p\n", server, reserved, version, info, count);

    if (reserved || version != 1)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    return WTSEnumerateProcessesExW(server, &level, WTS_ANY_SESSION, (WCHAR **)info, count);
}

/************************************************************
 *                WTSEnumerateServersA  (WTSAPI32.@)
 */
BOOL WINAPI WTSEnumerateServersA(LPSTR pDomainName, DWORD Reserved, DWORD Version, PWTS_SERVER_INFOA *ppServerInfo, DWORD *pCount)
{
    FIXME("Stub %s 0x%08lx 0x%08lx %p %p\n", debugstr_a(pDomainName), Reserved, Version, ppServerInfo, pCount);
    return FALSE;
}

/************************************************************
 *                WTSEnumerateServersW  (WTSAPI32.@)
 */
BOOL WINAPI WTSEnumerateServersW(LPWSTR pDomainName, DWORD Reserved, DWORD Version, PWTS_SERVER_INFOW *ppServerInfo, DWORD *pCount)
{
    FIXME("Stub %s 0x%08lx 0x%08lx %p %p\n", debugstr_w(pDomainName), Reserved, Version, ppServerInfo, pCount);
    return FALSE;
}

/************************************************************
 *                WTSEnumerateEnumerateSessionsExW  (WTSAPI32.@)
 */
BOOL WINAPI WTSEnumerateSessionsExW(HANDLE server, DWORD *level, DWORD filter, WTS_SESSION_INFO_1W **info, DWORD *count)
{
    FIXME("Stub %p %p %ld %p %p\n", server, level, filter, info, count);
    if (count) *count = 0;
    return FALSE;
}

/************************************************************
 *                WTSEnumerateEnumerateSessionsExA  (WTSAPI32.@)
 */
BOOL WINAPI WTSEnumerateSessionsExA(HANDLE server, DWORD *level, DWORD filter, WTS_SESSION_INFO_1A **info, DWORD *count)
{
    FIXME("Stub %p %p %ld %p %p\n", server, level, filter, info, count);
    if (count) *count = 0;
    return FALSE;
}

/************************************************************
 *                WTSEnumerateEnumerateSessionsA  (WTSAPI32.@)
 */
BOOL WINAPI WTSEnumerateSessionsA(HANDLE server, DWORD reserved, DWORD version,
        PWTS_SESSION_INFOA *session_info, DWORD *count)
{
    PWTS_SESSION_INFOW infoW;
    DWORD size, offset;
    unsigned int i;
    int len;

    TRACE("%p 0x%08lx 0x%08lx %p %p.\n", server, reserved, version, session_info, count);

    if (!session_info || !count) return FALSE;

    if (!WTSEnumerateSessionsW(server, reserved, version, &infoW, count)) return FALSE;

    size = 0;
    for (i = 0; i < *count; ++i)
    {
        if (!(len = WideCharToMultiByte(CP_ACP, 0, infoW[i].pWinStationName, -1, NULL, 0, NULL, NULL)))
        {
            ERR("WideCharToMultiByte failed.\n");
            WTSFreeMemory(infoW);
            return FALSE;
        }
        size += sizeof(**session_info) + len;
    }

    if (!(*session_info = malloc(size)))
    {
        WTSFreeMemory(infoW);
        SetLastError(ERROR_OUTOFMEMORY);
        return FALSE;
    }

    offset = *count * sizeof(**session_info);
    for (i = 0; i < *count; ++i)
    {
        (*session_info)[i].State = infoW[i].State;
        (*session_info)[i].SessionId = infoW[i].SessionId;
        (*session_info)[i].pWinStationName = (char *)(*session_info) + offset;
        len = WideCharToMultiByte(CP_ACP, 0, infoW[i].pWinStationName, -1, (*session_info)[i].pWinStationName,
                size - offset, NULL, NULL);
        if (!len)
        {
            ERR("WideCharToMultiByte failed.\n");
            WTSFreeMemory(*session_info);
            WTSFreeMemory(infoW);
#ifdef __REACTOS__
            *session_info = NULL;
            *count = 0;
            return FALSE;
#endif
        }
        offset += len;
    }

    WTSFreeMemory(infoW);
    return TRUE;
}

/************************************************************
 *                WTSEnumerateEnumerateSessionsW  (WTSAPI32.@)
 */
#ifdef __REACTOS__
static const WCHAR wts_console_name[] = L"Console";
static const WCHAR wts_services_name[] = L"Services";

typedef struct _WTS_SESSION_USER
{
    LUID LogonId;
    LARGE_INTEGER LogonTime;
    WCHAR UserName[UNLEN + 1];
    WCHAR Domain[MAX_PATH];
} WTS_SESSION_USER;

static SYSTEM_PROCESS_INFORMATION *wts_query_processes(void)
{
    SYSTEM_PROCESS_INFORMATION *nt_info, *new_info;
    ULONG nt_size = 4096;
    NTSTATUS status;

    if (!(nt_info = malloc(nt_size)))
    {
        SetLastError(ERROR_OUTOFMEMORY);
        return NULL;
    }

    while ((status = NtQuerySystemInformation(SystemProcessInformation, nt_info,
            nt_size, NULL)) == STATUS_INFO_LENGTH_MISMATCH)
    {
        nt_size *= 2;
        if (!(new_info = realloc(nt_info, nt_size)))
        {
            free(nt_info);
            SetLastError(ERROR_OUTOFMEMORY);
            return NULL;
        }
        nt_info = new_info;
    }
    if (status)
    {
        free(nt_info);
        SetLastError(RtlNtStatusToDosError(status));
        return NULL;
    }
    return nt_info;
}

static SYSTEM_PROCESS_INFORMATION *wts_next_process(SYSTEM_PROCESS_INFORMATION *nt_process)
{
    if (!nt_process->NextEntryOffset)
        return NULL;
    return (SYSTEM_PROCESS_INFORMATION *)((char *)nt_process + nt_process->NextEntryOffset);
}

static BOOL wts_get_session_ids(ULONG *sessions, ULONG max_sessions, ULONG *session_count)
{
    SYSTEM_PROCESS_INFORMATION *nt_info, *nt_process;
    ULONG count = 1, i, j;

    if (!(nt_info = wts_query_processes()))
        return FALSE;

    sessions[0] = 0;
    for (nt_process = nt_info; nt_process; nt_process = wts_next_process(nt_process))
    {
        for (i = 0; i < count && sessions[i] < nt_process->SessionId; ++i) ;
        if ((i == count || sessions[i] != nt_process->SessionId) && count < max_sessions)
        {
            for (j = count; j > i; --j) sessions[j] = sessions[j - 1];
            sessions[i] = nt_process->SessionId;
            ++count;
        }
    }
    free(nt_info);
    *session_count = count;
    return TRUE;
}

static BOOL wts_session_exists(DWORD session_id)
{
    ULONG sessions[64], count = 0, i;

    if (!wts_get_session_ids(sessions, ARRAY_SIZE(sessions), &count))
        return FALSE;
    for (i = 0; i < count; ++i)
    {
        if (sessions[i] == session_id)
            return TRUE;
    }
    return FALSE;
}

static BOOL wts_is_session_user_sid(PSID sid)
{
    static const SID_IDENTIFIER_AUTHORITY nt_authority = { SECURITY_NT_AUTHORITY };

    if (!sid || !IsValidSid(sid))
        return FALSE;
    if (memcmp(GetSidIdentifierAuthority(sid), &nt_authority, sizeof(nt_authority)))
        return TRUE;
    if (!*GetSidSubAuthorityCount(sid))
        return FALSE;

    switch (*GetSidSubAuthority(sid, 0))
    {
        case SECURITY_LOCAL_SYSTEM_RID:
        case SECURITY_LOCAL_SERVICE_RID:
        case SECURITY_NETWORK_SERVICE_RID:
        case SECURITY_WINDOW_MANAGER_BASE_RID:
        case SECURITY_UMFD_BASE_RID:
            return FALSE;
    }
    return TRUE;
}

static void wts_copy_lsa_string(WCHAR *dst, SIZE_T dst_count, const LSA_UNICODE_STRING *src)
{
    SIZE_T length = src->Buffer ? src->Length / sizeof(WCHAR) : 0;

    if (length >= dst_count)
        length = dst_count - 1;
    if (length)
        memcpy(dst, src->Buffer, length * sizeof(WCHAR));
    dst[length] = 0;
}

/* FIXME: Windows keeps the user signed in to a session in the local session manager; here Winlogon records it */
static BOOL wts_get_session_user(DWORD session_id, WTS_SESSION_USER *user)
{
    PSECURITY_LOGON_SESSION_DATA data = NULL;
    WCHAR key_name[MAX_PATH];
    ULONGLONG value;
    DWORD size = sizeof(value), type;
    LUID logon_id;
    HKEY key;
    BOOL found;

    swprintf(key_name, ARRAY_SIZE(key_name), L"%s\\%lu", SESSION_LOGON_KEY, session_id);
    if (!session_id || RegOpenKeyExW(HKEY_LOCAL_MACHINE, key_name, 0, KEY_QUERY_VALUE, &key))
        return FALSE;
    found = !RegQueryValueExW(key, L"LogonId", NULL, &type, (BYTE *)&value, &size) && type == REG_QWORD &&
            size == sizeof(value);
    RegCloseKey(key);
    if (!found)
        return FALSE;

    logon_id.LowPart = (DWORD)value;
    logon_id.HighPart = (LONG)(value >> 32);
    if (LsaGetLogonSessionData(&logon_id, &data) != STATUS_SUCCESS || !data)
        return FALSE;
    found = data->Session == session_id && wts_is_session_user_sid(data->Sid);
    if (found)
    {
        user->LogonId = data->LogonId;
        user->LogonTime = data->LogonTime;
        wts_copy_lsa_string(user->UserName, ARRAY_SIZE(user->UserName), &data->UserName);
        wts_copy_lsa_string(user->Domain, ARRAY_SIZE(user->Domain), &data->LogonDomain);
    }
    LsaFreeReturnBuffer(data);
    return found;
}

typedef struct
{
    WCHAR station[32];
    DWORD protocol;
    DWORD state;
} WTS_REMOTE_RECORD;

/* FIXME: Windows keeps the state of a remote connection in the local session manager; here Winlogon records it */
static BOOL wts_get_remote_record(DWORD session_id, WTS_REMOTE_RECORD *record)
{
    WCHAR key_name[MAX_PATH];
    DWORD size, type;
    HKEY key;
    BOOL found;

    swprintf(key_name, ARRAY_SIZE(key_name), L"%s\\%lu", REMOTE_CONSOLE_KEY, session_id);
    if (!session_id || RegOpenKeyExW(HKEY_LOCAL_MACHINE, key_name, 0, KEY_QUERY_VALUE, &key))
        return FALSE;
    memset(record, 0, sizeof(*record));
    size = sizeof(record->station) - sizeof(WCHAR);
    found = !RegQueryValueExW(key, L"WinStationName", NULL, &type, (BYTE *)record->station, &size) && type == REG_SZ;
    size = sizeof(record->protocol);
    found = found && !RegQueryValueExW(key, L"ProtocolType", NULL, &type, (BYTE *)&record->protocol, &size) &&
            type == REG_DWORD && size == sizeof(record->protocol);
    size = sizeof(record->state);
    found = found && !RegQueryValueExW(key, L"ConnectState", NULL, &type, (BYTE *)&record->state, &size) &&
            type == REG_DWORD && size == sizeof(record->state);
    RegCloseKey(key);
    if (!found)
        memset(record, 0, sizeof(*record));
    return found;
}

static WTS_CONNECTSTATE_CLASS wts_session_state(DWORD session_id, BOOL has_user)
{
    WTS_REMOTE_RECORD record;

    if (wts_get_remote_record(session_id, &record))
        return record.state;
    if (session_id && session_id == WTSGetActiveConsoleSessionId())
        return has_user ? WTSActive : WTSConnected;
    return (session_id && has_user) ? WTSActive : WTSDisconnected;
}

static void wts_session_station(DWORD session_id, WCHAR *station, DWORD count)
{
    WTS_REMOTE_RECORD record;

    if (!session_id)
        lstrcpynW(station, wts_services_name, count);
    else if (wts_get_remote_record(session_id, &record))
        lstrcpynW(station, record.station, count);
    else if (session_id == WTSGetActiveConsoleSessionId())
        lstrcpynW(station, wts_console_name, count);
    else
        lstrcpynW(station, L"", count);
}

#define WTS_RDP_LISTENER_ID 65536

/* The Remote Desktop listener is listed while the RDP server takes connections */
static BOOL wts_rdp_listening(void)
{
    SERVICE_STATUS status = { 0 };
    SC_HANDLE manager, service;
    DWORD deny = 1, size = sizeof(deny);

    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Terminal Server", L"fDenyTSConnections",
                     RRF_RT_REG_DWORD, NULL, &deny, &size) || deny)
        return FALSE;
    manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!manager)
        return FALSE;
    service = OpenServiceW(manager, L"LiberNTRDPServer", SERVICE_QUERY_STATUS);
    if (service)
    {
        QueryServiceStatus(service, &status);
        CloseServiceHandle(service);
    }
    CloseServiceHandle(manager);
    return status.dwCurrentState == SERVICE_RUNNING;
}

BOOL WINAPI WTSEnumerateSessionsW(HANDLE server, DWORD reserved, DWORD version,
        PWTS_SESSION_INFOW *session_info, DWORD *count)
{
    ULONG sessions[64], session_count = 0, i;
    BOOL listening;
    WTS_SESSION_USER user;
    WTS_SESSION_INFOW *info;
    WCHAR *name;

    TRACE("%p 0x%08lx 0x%08lx %p %p\n", server, reserved, version, session_info, count);

    if (!session_info || !count) return FALSE;

    if (!wts_get_session_ids(sessions, ARRAY_SIZE(sessions), &session_count))
        return FALSE;
    listening = wts_rdp_listening();

    if (!(info = malloc((session_count + listening) * (sizeof(*info) + (WINSTATIONNAME_LENGTH + 1) * sizeof(WCHAR)))))
    {
        SetLastError(ERROR_OUTOFMEMORY);
        return FALSE;
    }

    name = (WCHAR *)(info + session_count + listening);
    for (i = 0; i < session_count; ++i)
    {
        info[i].SessionId = sessions[i];
        info[i].State = wts_session_state(sessions[i], sessions[i] && wts_get_session_user(sessions[i], &user));
        info[i].pWinStationName = name;
        wts_session_station(sessions[i], name, WINSTATIONNAME_LENGTH + 1);
        name += WINSTATIONNAME_LENGTH + 1;
    }
    if (listening)
    {
        info[i].SessionId = WTS_RDP_LISTENER_ID;
        info[i].State = WTSListen;
        info[i].pWinStationName = name;
        lstrcpynW(name, L"RDP-Tcp", WINSTATIONNAME_LENGTH + 1);
    }

    *session_info = info;
    *count = session_count + listening;
    return TRUE;
}
#else
BOOL WINAPI WTSEnumerateSessionsW(HANDLE server, DWORD reserved, DWORD version,
        PWTS_SESSION_INFOW *session_info, DWORD *count)
{
    static const WCHAR session_name[] = L"Console";

    FIXME("%p 0x%08lx 0x%08lx %p %p semi-stub.\n", server, reserved, version, session_info, count);

    if (!session_info || !count) return FALSE;

    if (!(*session_info = malloc(sizeof(**session_info) + sizeof(session_name))))
    {
        SetLastError(ERROR_OUTOFMEMORY);
        return FALSE;
    }
    if (!ProcessIdToSessionId( GetCurrentProcessId(), &(*session_info)->SessionId))
    {
        WTSFreeMemory(*session_info);
        return FALSE;
    }
    *count = 1;
    (*session_info)->State = WTSActive;
    (*session_info)->pWinStationName = (WCHAR *)((char *)*session_info + sizeof(**session_info));
    memcpy((*session_info)->pWinStationName, session_name, sizeof(session_name));

    return TRUE;
}
#endif

/************************************************************
 *                WTSFreeMemory (WTSAPI32.@)
 */
void WINAPI WTSFreeMemory(PVOID pMemory)
{
    free(pMemory);
}

/************************************************************
 *                WTSFreeMemoryExA (WTSAPI32.@)
 */
BOOL WINAPI WTSFreeMemoryExA(WTS_TYPE_CLASS type, void *ptr, ULONG nmemb)
{
    TRACE("%d %p %ld\n", type, ptr, nmemb);
    free(ptr);
    return TRUE;
}

/************************************************************
 *                WTSFreeMemoryExW (WTSAPI32.@)
 */
BOOL WINAPI WTSFreeMemoryExW(WTS_TYPE_CLASS type, void *ptr, ULONG nmemb)
{
    TRACE("%d %p %ld\n", type, ptr, nmemb);
    free(ptr);
    return TRUE;
}


/************************************************************
 *                WTSLogoffSession (WTSAPI32.@)
 */
BOOL WINAPI WTSLogoffSession(HANDLE hserver, DWORD session_id, BOOL bwait)
{
    FIXME("(%p, 0x%lx, %d): stub\n", hserver, session_id, bwait);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}


/************************************************************
 *                WTSOpenServerExW (WTSAPI32.@)
 */
HANDLE WINAPI WTSOpenServerExW(WCHAR *server_name)
{
    FIXME("(%s) stub\n", debugstr_w(server_name));
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return NULL;
}

/************************************************************
 *                WTSOpenServerExA (WTSAPI32.@)
 */
HANDLE WINAPI WTSOpenServerExA(char *server_name)
{
    FIXME("(%s) stub\n", debugstr_a(server_name));
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return NULL;
}

/************************************************************
 *                WTSOpenServerA (WTSAPI32.@)
 */
HANDLE WINAPI WTSOpenServerA(LPSTR pServerName)
{
    FIXME("(%s) stub\n", debugstr_a(pServerName));
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return NULL;
}

/************************************************************
 *                WTSOpenServerW (WTSAPI32.@)
 */
HANDLE WINAPI WTSOpenServerW(LPWSTR pServerName)
{
    FIXME("(%s) stub\n", debugstr_w(pServerName));
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return NULL;
}

/************************************************************
 *                WTSQuerySessionInformationA  (WTSAPI32.@)
 */
BOOL WINAPI WTSQuerySessionInformationA(HANDLE server, DWORD session_id, WTS_INFO_CLASS class, char **buffer, DWORD *count)
{
    WCHAR *bufferW = NULL;

    TRACE("%p 0x%08lx %d %p %p\n", server, session_id, class, buffer, count);

    if (!buffer || !count)
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }

    if (class == WTSClientProtocolType || class == WTSConnectState
#ifdef __REACTOS__
        || class == WTSSessionId || class == WTSIsRemoteSession
#endif
        )
        return WTSQuerySessionInformationW(server, session_id, class, (WCHAR **)buffer, count);

    if (class == WTSSessionInfo)
    {
        DWORD size;
        WTSINFOA *info;
        WTSINFOW *infoW;

        if (!WTSQuerySessionInformationW(server, session_id, class, (WCHAR **)&infoW, &size))
            return FALSE;

        if (!(info = malloc(sizeof(*info))))
        {
            WTSFreeMemory(infoW);
            return FALSE;
        }
        memset(info, 0, sizeof(*info));
        info->State = infoW->State;
        info->SessionId = infoW->SessionId;
        size = sizeof(info->WinStationName);
        if (!WideCharToMultiByte(CP_ACP, 0, infoW->WinStationName, -1, info->WinStationName, size, NULL, NULL))
        {
            WTSFreeMemory(infoW);
            free(info);
            return FALSE;
        }
        size = sizeof(info->Domain);
        if (!WideCharToMultiByte(CP_ACP, 0, infoW->Domain, -1, info->Domain, size, NULL, NULL))
        {
            WTSFreeMemory(infoW);
            free(info);
            return FALSE;
        }
        size = sizeof(info->UserName);
        if (!WideCharToMultiByte(CP_ACP, 0, infoW->UserName, -1, info->UserName, size, NULL, NULL))
        {
            WTSFreeMemory(infoW);
            free(info);
            return FALSE;
        }
        info->CurrentTime = infoW->CurrentTime;
        WTSFreeMemory(infoW);
        *buffer = (char *)info;
        *count = sizeof(*info);
        return TRUE;
    }

    if (!WTSQuerySessionInformationW(server, session_id, class, &bufferW, count))
        return FALSE;

    *count = WideCharToMultiByte(CP_ACP, 0, bufferW, -1, NULL, 0, NULL, NULL);
    if (!*count)
    {
        WTSFreeMemory(bufferW);
        return FALSE;
    }

    if (!(*buffer = malloc(*count)))
    {
        WTSFreeMemory(bufferW);
        return FALSE;
    }

    if (!(*count = WideCharToMultiByte(CP_ACP, 0, bufferW, -1, *buffer, *count, NULL, NULL)))
    {
        WTSFreeMemory(bufferW);
        free(*buffer);
        return FALSE;
    }

    WTSFreeMemory(bufferW);
    return TRUE;
}

/************************************************************
 *                WTSQuerySessionInformationW  (WTSAPI32.@)
 */
#ifdef __REACTOS__
static BOOL wts_return_data(WCHAR **buffer, DWORD *count, const void *data, DWORD size)
{
    void *copy;

    if (!(copy = malloc(size)))
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    memcpy(copy, data, size);
    *buffer = copy;
    *count = size;
    return TRUE;
}

static BOOL wts_return_string(WCHAR **buffer, DWORD *count, const WCHAR *string)
{
    return wts_return_data(buffer, count, string, (wcslen(string) + 1) * sizeof(WCHAR));
}

static BOOL wts_query_session_info(DWORD session_id, BOOL has_user, const WTS_SESSION_USER *user, WCHAR **buffer, DWORD *count)
{
    WTSINFOW info;
    FILETIME ft;

    memset(&info, 0, sizeof(info));
    info.State = wts_session_state(session_id, has_user);
    info.SessionId = session_id;
    wts_session_station(session_id, info.WinStationName, ARRAY_SIZE(info.WinStationName));
    if (has_user)
    {
        lstrcpynW(info.UserName, user->UserName, ARRAY_SIZE(info.UserName));
        lstrcpynW(info.Domain, user->Domain, ARRAY_SIZE(info.Domain));
        info.LogonTime = user->LogonTime;
    }
    GetSystemTimeAsFileTime(&ft);
    info.CurrentTime.LowPart = ft.dwLowDateTime;
    info.CurrentTime.HighPart = ft.dwHighDateTime;
    /* TODO: connect, disconnect and last input times and the I/O counters of the session */
    return wts_return_data(buffer, count, &info, sizeof(info));
}

BOOL WINAPI WTSQuerySessionInformationW(HANDLE server, DWORD session_id, WTS_INFO_CLASS class, WCHAR **buffer, DWORD *count)
{
    WTS_SESSION_USER user;
    BOOL has_user;

    TRACE("%p 0x%08lx %d %p %p\n", server, session_id, class, buffer, count);

    if (!buffer || !count)
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }

    if (session_id == WTS_CURRENT_SESSION && !ProcessIdToSessionId(GetCurrentProcessId(), &session_id))
        return FALSE;
    if (!wts_session_exists(session_id))
    {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return FALSE;
    }
    has_user = session_id && wts_get_session_user(session_id, &user);

    switch (class)
    {
        case WTSConnectState:
        {
            WTS_CONNECTSTATE_CLASS state = wts_session_state(session_id, has_user);
            return wts_return_data(buffer, count, &state, sizeof(state));
        }
        case WTSClientProtocolType:
        {
            WTS_REMOTE_RECORD record;
            USHORT protocol = wts_get_remote_record(session_id, &record) ? (USHORT)record.protocol : 0;
            return wts_return_data(buffer, count, &protocol, sizeof(protocol));
        }
        case WTSSessionId:
            return wts_return_data(buffer, count, &session_id, sizeof(session_id));
        case WTSIsRemoteSession:
        {
            WTS_REMOTE_RECORD record;
            BYTE remote = wts_get_remote_record(session_id, &record);
            return wts_return_data(buffer, count, &remote, sizeof(remote));
        }
        case WTSUserName:
            return wts_return_string(buffer, count, has_user ? user.UserName : L"");
        case WTSDomainName:
            return wts_return_string(buffer, count, has_user ? user.Domain : L"");
        case WTSWinStationName:
        {
            WCHAR station[WINSTATIONNAME_LENGTH + 1];
            wts_session_station(session_id, station, ARRAY_SIZE(station));
            return wts_return_string(buffer, count, station);
        }
        case WTSSessionInfo:
            return wts_query_session_info(session_id, has_user, &user, buffer, count);
        default:
            break;
    }

    FIXME("Unimplemented class %d\n", class);

    *buffer = NULL;
    *count = 0;
    return FALSE;
}

static BOOL wts_caller_has_tcb(void)
{
    TOKEN_PRIVILEGES *privileges;
    HANDLE token;
    DWORD size = 0, i;
    BOOL enabled = FALSE;
    LUID tcb;

    if (!LookupPrivilegeValueW(NULL, L"SeTcbPrivilege", &tcb))
        return FALSE;
    if (!OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &token) &&
        !OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return FALSE;

    GetTokenInformation(token, TokenPrivileges, NULL, 0, &size);
    if (size && (privileges = malloc(size)))
    {
        if (GetTokenInformation(token, TokenPrivileges, privileges, size, &size))
        {
            for (i = 0; i < privileges->PrivilegeCount; ++i)
            {
                if (privileges->Privileges[i].Luid.LowPart == tcb.LowPart &&
                    privileges->Privileges[i].Luid.HighPart == tcb.HighPart &&
                    (privileges->Privileges[i].Attributes & SE_PRIVILEGE_ENABLED))
                {
                    enabled = TRUE;
                }
            }
        }
        free(privileges);
    }
    CloseHandle(token);
    return enabled;
}

/* FIXME: Windows hands out the token the local session manager kept at logon; here it is duplicated from a process of that logon */
static BOOL wts_duplicate_logon_token(DWORD session_id, const LUID *logon_id, PHANDLE token)
{
    SYSTEM_PROCESS_INFORMATION *nt_info, *nt_process;
    TOKEN_STATISTICS statistics;
    HANDLE process, process_token;
    DWORD size;
    BOOL found = FALSE;

    if (!(nt_info = wts_query_processes()))
        return FALSE;

    for (nt_process = nt_info; nt_process && !found; nt_process = wts_next_process(nt_process))
    {
        if (nt_process->SessionId != session_id || !nt_process->UniqueProcessId)
            continue;
        if (!(process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, HandleToUlong(nt_process->UniqueProcessId))))
            continue;
        if (OpenProcessToken(process, TOKEN_QUERY | TOKEN_DUPLICATE, &process_token))
        {
            if (GetTokenInformation(process_token, TokenStatistics, &statistics, sizeof(statistics), &size) &&
                statistics.AuthenticationId.LowPart == logon_id->LowPart &&
                statistics.AuthenticationId.HighPart == logon_id->HighPart)
            {
                found = DuplicateTokenEx(process_token, MAXIMUM_ALLOWED, NULL, SecurityImpersonation, TokenPrimary, token);
            }
            CloseHandle(process_token);
        }
        CloseHandle(process);
    }
    free(nt_info);

    if (!found)
        SetLastError(ERROR_NO_TOKEN);
    return found;
}

/************************************************************
 *                WTSQueryUserToken (WTSAPI32.@)
 */
BOOL WINAPI WTSQueryUserToken(ULONG session_id, PHANDLE token)
{
    WTS_SESSION_USER user;

    TRACE("%lu %p\n", session_id, token);

    if (!token)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!wts_caller_has_tcb())
    {
        SetLastError(ERROR_PRIVILEGE_NOT_HELD);
        return FALSE;
    }
    if (session_id == WTS_CURRENT_SESSION && !ProcessIdToSessionId(GetCurrentProcessId(), &session_id))
        return FALSE;
    if (!session_id || !wts_get_session_user(session_id, &user))
    {
        SetLastError(ERROR_NO_TOKEN);
        return FALSE;
    }
    return wts_duplicate_logon_token(session_id, &user.LogonId, token);
}
#else
BOOL WINAPI WTSQuerySessionInformationW(HANDLE server, DWORD session_id, WTS_INFO_CLASS class, WCHAR **buffer, DWORD *count)
{
    TRACE("%p 0x%08lx %d %p %p\n", server, session_id, class, buffer, count);

    if (!buffer || !count)
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }

    if (class == WTSConnectState)
    {
        WTS_CONNECTSTATE_CLASS *state;

        if (!(state = malloc(sizeof(*state)))) return FALSE;
        *state = WTSActive;
        *buffer = (WCHAR *)state;
        *count = sizeof(*state);
        return TRUE;
    }

    if (class == WTSClientProtocolType)
    {
        USHORT *protocol;

        if (!(protocol = malloc(sizeof(*protocol)))) return FALSE;
        FIXME("returning 0 protocol type\n");
        *protocol = 0;
        *buffer = (WCHAR *)protocol;
        *count = sizeof(*protocol);
        return TRUE;
    }

    if (class == WTSUserName)
    {
        DWORD size = UNLEN + 1;
        WCHAR *username;

        if (!(username = malloc(size * sizeof(WCHAR)))) return FALSE;
        GetUserNameW(username, &size);
        *buffer = username;
        *count = size * sizeof(WCHAR);
        return TRUE;
    }

    if (class ==  WTSDomainName)
    {
        DWORD size = MAX_COMPUTERNAME_LENGTH + 1;
        WCHAR *computername;

        if (!(computername = malloc(size * sizeof(WCHAR)))) return FALSE;
        GetComputerNameW(computername, &size);
        *buffer = computername;
        /* GetComputerNameW() return size doesn't include terminator */
        size++;
        *count = size * sizeof(WCHAR);
        return TRUE;
    }

    if (class == WTSSessionInfo)
    {
        WTSINFOW *info;
        FILETIME ft;
        DWORD size;

        if (!(info = malloc(sizeof(*info)))) return FALSE;
        FIXME("returning partial WTSINFO\n");
        memset(info, 0, sizeof(*info));
        info->State = WTSActive;
        if (!ProcessIdToSessionId(GetCurrentProcessId(), &info->SessionId))
        {
            free(info);
            return FALSE;
        }
        wcscpy(info->WinStationName, L"Console");
        size = sizeof(info->Domain) / sizeof(WCHAR);
        GetComputerNameW(info->Domain, &size);
        size = sizeof(info->UserName) / sizeof(WCHAR);
        GetUserNameW(info->UserName, &size);
        GetSystemTimeAsFileTime(&ft);
        info->CurrentTime.LowPart = ft.dwLowDateTime;
        info->CurrentTime.HighPart = ft.dwHighDateTime;
        /* TODO: fill remaining timestamps with real data */
        *buffer = (WCHAR *)info;
        *count = sizeof(*info);
        return TRUE;
    }

    FIXME("Unimplemented class %d\n", class);

    *buffer = NULL;
    *count = 0;
    return FALSE;
}

/************************************************************
 *                WTSQueryUserToken (WTSAPI32.@)
 */
BOOL WINAPI WTSQueryUserToken(ULONG session_id, PHANDLE token)
{
    FIXME("%lu %p semi-stub!\n", session_id, token);

    if (!token)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    return DuplicateHandle(GetCurrentProcess(), GetCurrentProcessToken(),
                           GetCurrentProcess(), token,
                           0, FALSE, DUPLICATE_SAME_ACCESS);
}

#endif

/************************************************************
 *                WTSQueryUserConfigA (WTSAPI32.@)
 */
BOOL WINAPI WTSQueryUserConfigA(LPSTR pServerName, LPSTR pUserName, WTS_CONFIG_CLASS WTSConfigClass, LPSTR *ppBuffer, DWORD *pBytesReturned)
{
   FIXME("Stub (%s) (%s) 0x%08x %p %p\n", debugstr_a(pServerName), debugstr_a(pUserName), WTSConfigClass,
        ppBuffer, pBytesReturned);
   return FALSE;
}

/************************************************************
 *                WTSQueryUserConfigW (WTSAPI32.@)
 */
BOOL WINAPI WTSQueryUserConfigW(LPWSTR pServerName, LPWSTR pUserName, WTS_CONFIG_CLASS WTSConfigClass, LPWSTR *ppBuffer, DWORD *pBytesReturned)
{
   FIXME("Stub (%s) (%s) 0x%08x %p %p\n", debugstr_w(pServerName), debugstr_w(pUserName), WTSConfigClass,
        ppBuffer, pBytesReturned);
   return FALSE;
}


/************************************************************
 *                WTSRegisterSessionNotification (WTSAPI32.@)
 */
BOOL WINAPI WTSRegisterSessionNotification(HWND hWnd, DWORD dwFlags)
{
    return WTSRegisterSessionNotificationEx(WTS_CURRENT_SERVER_HANDLE, hWnd, dwFlags);
}

/************************************************************
 *                WTSRegisterSessionNotificationEx (WTSAPI32.@)
 */
BOOL WINAPI WTSRegisterSessionNotificationEx(HANDLE hServer, HWND hWnd, DWORD dwFlags)
{
    if (hServer != WTS_CURRENT_SERVER_HANDLE)
    {
        SetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }
    return NtUserCallTwoParam((DWORD_PTR)hWnd, dwFlags, ROS_WTS_REGISTER);
}


/************************************************************
 *                WTSSendMessageA (WTSAPI32.@)
 */
BOOL WINAPI WTSSendMessageA(HANDLE hServer, DWORD SessionId, LPSTR pTitle, DWORD TitleLength, LPSTR pMessage,
   DWORD MessageLength, DWORD Style, DWORD Timeout, DWORD *pResponse, BOOL bWait)
{
   FIXME("Stub %p 0x%08lx (%s) %ld (%s) %ld 0x%08lx %ld %p %d\n", hServer, SessionId, debugstr_a(pTitle), TitleLength, debugstr_a(pMessage), MessageLength, Style, Timeout, pResponse, bWait);
   return FALSE;
}

/************************************************************
 *                WTSSendMessageW (WTSAPI32.@)
 */
BOOL WINAPI WTSSendMessageW(HANDLE hServer, DWORD SessionId, LPWSTR pTitle, DWORD TitleLength, LPWSTR pMessage,
   DWORD MessageLength, DWORD Style, DWORD Timeout, DWORD *pResponse, BOOL bWait)
{
   FIXME("Stub %p 0x%08lx (%s) %ld (%s) %ld 0x%08lx %ld %p %d\n", hServer, SessionId, debugstr_w(pTitle), TitleLength, debugstr_w(pMessage), MessageLength, Style, Timeout, pResponse, bWait);
   return FALSE;
}

/************************************************************
 *                WTSSetUserConfigA (WTSAPI32.@)
 */
BOOL WINAPI WTSSetUserConfigA(LPSTR pServerName, LPSTR pUserName, WTS_CONFIG_CLASS WTSConfigClass, LPSTR pBuffer, DWORD DataLength)
{
   FIXME("Stub (%s) (%s) 0x%08x %p %ld\n", debugstr_a(pServerName), debugstr_a(pUserName), WTSConfigClass,pBuffer, DataLength);
   return FALSE;
}

/************************************************************
 *                WTSSetUserConfigW (WTSAPI32.@)
 */
BOOL WINAPI WTSSetUserConfigW(LPWSTR pServerName, LPWSTR pUserName, WTS_CONFIG_CLASS WTSConfigClass, LPWSTR pBuffer, DWORD DataLength)
{
   FIXME("Stub (%s) (%s) 0x%08x %p %ld\n", debugstr_w(pServerName), debugstr_w(pUserName), WTSConfigClass,pBuffer, DataLength);
   return FALSE;
}

/************************************************************
 *                WTSShutdownSystem (WTSAPI32.@)
 */
BOOL WINAPI WTSShutdownSystem(HANDLE hServer, DWORD ShutdownFlag)
{
   FIXME("Stub %p 0x%08lx\n", hServer,ShutdownFlag);
   return FALSE;
}

/************************************************************
 *                WTSStartRemoteControlSessionA (WTSAPI32.@)
 */
BOOL WINAPI WTSStartRemoteControlSessionA(LPSTR pTargetServerName, ULONG TargetLogonId, BYTE HotkeyVk, USHORT HotkeyModifiers)
{
   FIXME("Stub (%s) %ld %d %d\n", debugstr_a(pTargetServerName), TargetLogonId, HotkeyVk, HotkeyModifiers);
   return FALSE;
}

/************************************************************
 *                WTSStartRemoteControlSessionW (WTSAPI32.@)
 */
BOOL WINAPI WTSStartRemoteControlSessionW(LPWSTR pTargetServerName, ULONG TargetLogonId, BYTE HotkeyVk, USHORT HotkeyModifiers)
{
   FIXME("Stub (%s) %ld %d %d\n", debugstr_w(pTargetServerName), TargetLogonId, HotkeyVk, HotkeyModifiers);
   return FALSE;
}

/************************************************************
 *                WTSStopRemoteControlSession (WTSAPI32.@)
 */
BOOL WINAPI WTSStopRemoteControlSession(ULONG LogonId)
{
   FIXME("Stub %ld\n",  LogonId);
   return FALSE;
}

/************************************************************
 *                WTSTerminateProcess (WTSAPI32.@)
 */
BOOL WINAPI WTSTerminateProcess(HANDLE hServer, DWORD ProcessId, DWORD ExitCode)
{
   FIXME("Stub %p %ld %ld\n", hServer, ProcessId, ExitCode);
   return FALSE;
}

/************************************************************
 *                WTSUnRegisterSessionNotification (WTSAPI32.@)
 */
BOOL WINAPI WTSUnRegisterSessionNotification(HWND hWnd)
{
    return WTSUnRegisterSessionNotificationEx(WTS_CURRENT_SERVER_HANDLE, hWnd);
}

/************************************************************
 *                WTSUnRegisterSessionNotification (WTSAPI32.@)
 */
BOOL WINAPI WTSUnRegisterSessionNotificationEx(HANDLE hServer, HWND hWnd)
{
    if (hServer != WTS_CURRENT_SERVER_HANDLE)
    {
        SetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }
    return NtUserCallTwoParam((DWORD_PTR)hWnd, 0, ROS_WTS_UNREGISTER);
}


/************************************************************
 *                WTSVirtualChannelClose (WTSAPI32.@)
 */
BOOL WINAPI WTSVirtualChannelClose(HANDLE hChannelHandle)
{
   FIXME("Stub %p\n", hChannelHandle);
   return FALSE;
}

/************************************************************
 *                WTSVirtualChannelOpen (WTSAPI32.@)
 */
HANDLE WINAPI WTSVirtualChannelOpen(HANDLE hServer, DWORD SessionId, LPSTR pVirtualName)
{
   FIXME("Stub %p %ld (%s)\n", hServer, SessionId, debugstr_a(pVirtualName));
   return NULL;
}

/************************************************************
 *                WTSVirtualChannelOpen (WTSAPI32.@)
 */
HANDLE WINAPI WTSVirtualChannelOpenEx(DWORD SessionId, LPSTR pVirtualName, DWORD flags)
{
   FIXME("Stub %ld (%s) %ld\n",  SessionId, debugstr_a(pVirtualName), flags);
   return NULL;
}

/************************************************************
 *                WTSVirtualChannelPurgeInput (WTSAPI32.@)
 */
BOOL WINAPI WTSVirtualChannelPurgeInput(HANDLE hChannelHandle)
{
   FIXME("Stub %p\n", hChannelHandle);
   return FALSE;
}

/************************************************************
 *                WTSVirtualChannelPurgeOutput (WTSAPI32.@)
 */
BOOL WINAPI WTSVirtualChannelPurgeOutput(HANDLE hChannelHandle)
{
   FIXME("Stub %p\n", hChannelHandle);
   return FALSE;
}


/************************************************************
 *                WTSVirtualChannelQuery (WTSAPI32.@)
 */
BOOL WINAPI WTSVirtualChannelQuery(HANDLE hChannelHandle, WTS_VIRTUAL_CLASS WtsVirtualClass, PVOID *ppBuffer, DWORD *pBytesReturned)
{
   FIXME("Stub %p %d %p %p\n", hChannelHandle, WtsVirtualClass, ppBuffer, pBytesReturned);
   return FALSE;
}

/************************************************************
 *                WTSVirtualChannelRead (WTSAPI32.@)
 */
BOOL WINAPI WTSVirtualChannelRead(HANDLE hChannelHandle, ULONG TimeOut, PCHAR Buffer, ULONG BufferSize, PULONG pBytesRead)
{
   FIXME("Stub %p %ld %p %ld %p\n", hChannelHandle, TimeOut, Buffer, BufferSize, pBytesRead);
   return FALSE;
}

/************************************************************
 *                WTSVirtualChannelWrite (WTSAPI32.@)
 */
BOOL WINAPI WTSVirtualChannelWrite(HANDLE hChannelHandle, PCHAR Buffer, ULONG Length, PULONG pBytesWritten)
{
   FIXME("Stub %p %p %ld %p\n", hChannelHandle, Buffer, Length, pBytesWritten);
   return FALSE;
}

/************************************************************
 *                WTSWaitSystemEvent (WTSAPI32.@)
 */
BOOL WINAPI WTSWaitSystemEvent(HANDLE hServer, DWORD Mask, DWORD* Flags)
{
    /* FIXME: Forward request to winsta.dll::WinStationWaitSystemEvent */
    FIXME("Stub %p 0x%08lx %p\n", hServer, Mask, Flags);
    return FALSE;
}
