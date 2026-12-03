/*
 * PROJECT:     LiberNT RDP console server
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep the user and the remote connection of each session, as the local session manager does
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#define WIN32_NO_STATUS
#include "sessionstate.h"
#include "broker.h"
#include <remoteconsole.h>
#include <sddl.h>
#include <tlhelp32.h>
#include <ntsecapi.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>

typedef struct SESSION_RECORD
{
    struct SESSION_RECORD *Next;
    DWORD Session;
    DWORD Winlogon;
    ULONG Flags;
    ULONG Connection;
    HANDLE Token;
    LUID LogonId;
    LARGE_INTEGER LogonTime;
    BYTE Sid[SECURITY_MAX_SID_SIZE];
    WCHAR UserName[257];
    WCHAR Domain[256];
} SESSION_RECORD;

static SRWLOCK TableLock = SRWLOCK_INIT;
static SESSION_RECORD *Records;
static HANDLE StateStopEvent, StateThread;
static SECURITY_ATTRIBUTES StateAttributes = {sizeof(SECURITY_ATTRIBUTES), NULL, FALSE};
static SESSION_STATE_LOG Log;
static LONG SessionsCreated = 1, SessionsDisconnected;

static SESSION_RECORD *FindRecord(DWORD session)
{
    SESSION_RECORD *record;
    for (record = Records; record; record = record->Next)
        if (record->Session == session) return record;
    return NULL;
}

static SESSION_RECORD *RecordOf(DWORD session)
{
    SESSION_RECORD *record = FindRecord(session);
    if (record) return record;
    record = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*record));
    if (!record) return NULL;
    record->Session = session;
    record->Next = Records;
    Records = record;
    return record;
}

/* A session is counted when its Winlogon first reports, which also counts a reused session ID once more */
static void CountSession(DWORD session, DWORD winlogon)
{
    SESSION_RECORD *record;
    AcquireSRWLockExclusive(&TableLock);
    record = RecordOf(session);
    if (record && record->Winlogon != winlogon)
    {
        record->Winlogon = winlogon;
        InterlockedIncrement(&SessionsCreated);
    }
    ReleaseSRWLockExclusive(&TableLock);
}

static void CopyLsaString(WCHAR *destination, SIZE_T count, const LSA_UNICODE_STRING *source)
{
    SIZE_T length = source->Buffer ? source->Length / sizeof(WCHAR) : 0;
    if (length >= count) length = count - 1;
    if (length) memcpy(destination, source->Buffer, length * sizeof(WCHAR));
    destination[length] = 0;
}

static DWORD SetLogon(DWORD session, DWORD winlogon, ULONG64 value)
{
    BYTE buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    PSECURITY_LOGON_SESSION_DATA data = NULL;
    TOKEN_STATISTICS statistics;
    SESSION_RECORD *record;
    HANDLE process, token = NULL;
    DWORD length, status = ERROR_SUCCESS;

    process = OpenProcess(PROCESS_DUP_HANDLE, FALSE, winlogon);
    if (!process) return GetLastError();
    if (!DuplicateHandle(process, (HANDLE)(ULONG_PTR)value, GetCurrentProcess(), &token, 0, FALSE,
                         DUPLICATE_SAME_ACCESS))
        status = GetLastError();
    CloseHandle(process);
    if (status != ERROR_SUCCESS) return status;
    if (!GetTokenInformation(token, TokenStatistics, &statistics, sizeof(statistics), &length) ||
        !GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &length))
    {
        status = GetLastError();
        CloseHandle(token);
        return status;
    }
    if (LsaGetLogonSessionData(&statistics.AuthenticationId, &data) != STATUS_SUCCESS) data = NULL;

    AcquireSRWLockExclusive(&TableLock);
    record = RecordOf(session);
    if (record)
    {
        if (record->Token) CloseHandle(record->Token);
        record->Token = token;
        token = NULL;
        record->LogonId = statistics.AuthenticationId;
        CopySid(sizeof(record->Sid), record->Sid, ((TOKEN_USER *)buffer)->User.Sid);
        record->LogonTime.QuadPart = data ? data->LogonTime.QuadPart : 0;
        if (data)
        {
            CopyLsaString(record->UserName, ARRAYSIZE(record->UserName), &data->UserName);
            CopyLsaString(record->Domain, ARRAYSIZE(record->Domain), &data->LogonDomain);
        }
        else
        {
            DWORD nameCount = ARRAYSIZE(record->UserName), domainCount = ARRAYSIZE(record->Domain);
            SID_NAME_USE use;
            if (!LookupAccountSidW(NULL, record->Sid, record->UserName, &nameCount, record->Domain, &domainCount, &use))
                record->UserName[0] = record->Domain[0] = 0;
        }
        record->Flags |= SESSION_STATE_HAS_USER;
    }
    else
        status = ERROR_NOT_ENOUGH_MEMORY;
    ReleaseSRWLockExclusive(&TableLock);
    if (data) LsaFreeReturnBuffer(data);
    if (token) CloseHandle(token);
    return status;
}

static void SetLogoff(DWORD session)
{
    SESSION_RECORD *record;
    HANDLE token = NULL;
    AcquireSRWLockExclusive(&TableLock);
    record = FindRecord(session);
    if (record)
    {
        token = record->Token;
        record->Token = NULL;
        record->Flags &= ~SESSION_STATE_HAS_USER;
        RtlZeroMemory(&record->LogonId, sizeof(record->LogonId));
        record->LogonTime.QuadPart = 0;
        record->UserName[0] = record->Domain[0] = 0;
    }
    ReleaseSRWLockExclusive(&TableLock);
    if (token) CloseHandle(token);
}

static DWORD SetRemote(DWORD session, ULONG flags, ULONG connection)
{
    SESSION_RECORD *record;
    DWORD status = ERROR_SUCCESS;
    AcquireSRWLockExclusive(&TableLock);
    record = RecordOf(session);
    if (record)
    {
        record->Flags = (record->Flags & SESSION_STATE_HAS_USER) |
                        (flags & (SESSION_STATE_REMOTE_PRESENT | SESSION_STATE_REMOTE_CONNECTED));
        record->Connection = (flags & SESSION_STATE_REMOTE_CONNECTED) ? connection : 0;
    }
    else
        status = ERROR_NOT_ENOUGH_MEMORY;
    ReleaseSRWLockExclusive(&TableLock);
    return status;
}

static void Query(SESSION_STATE_MESSAGE *message)
{
    SESSION_RECORD *record;
    AcquireSRWLockShared(&TableLock);
    record = FindRecord(message->Session);
    if (record)
    {
        message->Flags = record->Flags;
        message->Connection = record->Connection;
        message->LogonId = record->LogonId;
        message->LogonTime = record->LogonTime;
        memcpy(message->UserName, record->UserName, sizeof(message->UserName));
        memcpy(message->Domain, record->Domain, sizeof(message->Domain));
    }
    ReleaseSRWLockShared(&TableLock);
}

static BOOL CallerHasTcb(HANDLE pipe)
{
    PRIVILEGE_SET privileges = {1, PRIVILEGE_SET_ALL_NECESSARY};
    HANDLE token;
    BOOL held = FALSE;
    if (!LookupPrivilegeValueW(NULL, L"SeTcbPrivilege", &privileges.Privilege[0].Luid) || !ImpersonateNamedPipeClient(pipe))
        return FALSE;
    if (OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &token))
    {
        if (!PrivilegeCheck(token, &privileges, &held)) held = FALSE;
        CloseHandle(token);
    }
    RevertToSelf();
    return held;
}

static DWORD GiveToken(HANDLE pipe, DWORD client, SESSION_STATE_MESSAGE *message)
{
    SESSION_RECORD *record;
    HANDLE process, primary = NULL, remote = NULL;
    DWORD status = ERROR_SUCCESS;
    if (!CallerHasTcb(pipe)) return ERROR_PRIVILEGE_NOT_HELD;
    AcquireSRWLockShared(&TableLock);
    record = FindRecord(message->Session);
    if (!record || !record->Token)
        status = ERROR_NO_TOKEN;
    else if (!DuplicateTokenEx(record->Token, MAXIMUM_ALLOWED, NULL, SecurityImpersonation, TokenPrimary, &primary))
        status = GetLastError();
    ReleaseSRWLockShared(&TableLock);
    if (status != ERROR_SUCCESS) return status;
    process = OpenProcess(PROCESS_DUP_HANDLE, FALSE, client);
    if (!process || !DuplicateHandle(GetCurrentProcess(), primary, process, &remote, 0, FALSE, DUPLICATE_SAME_ACCESS))
        status = GetLastError();
    if (process) CloseHandle(process);
    CloseHandle(primary);
    message->Token = (ULONG64)(ULONG_PTR)remote;
    return status;
}

static void Handle(HANDLE pipe, DWORD client, DWORD session, SESSION_STATE_MESSAGE *message)
{
    BOOL winlogon = (message->Code == SESSION_STATE_LOGON || message->Code == SESSION_STATE_LOGOFF ||
                     message->Code == SESSION_STATE_REMOTE || message->Code == SESSION_STATE_DISCONNECTED);
    if (winlogon && (!session || !ProcessIsSystem(client, session, L"winlogon.exe")))
    {
        message->Status = ERROR_ACCESS_DENIED;
        return;
    }
    if (winlogon) CountSession(session, client);
    switch (message->Code)
    {
        case SESSION_STATE_LOGON:
            message->Status = SetLogon(session, client, message->Token);
            break;
        case SESSION_STATE_LOGOFF:
            SetLogoff(session);
            message->Status = ERROR_SUCCESS;
            break;
        case SESSION_STATE_REMOTE:
            message->Status = SetRemote(session, message->Flags, message->Connection);
            break;
        case SESSION_STATE_QUERY:
            message->Flags = message->Connection = 0;
            message->Status = ERROR_SUCCESS;
            Query(message);
            break;
        case SESSION_STATE_DISCONNECTED:
            InterlockedIncrement(&SessionsDisconnected);
            message->Status = ERROR_SUCCESS;
            break;
        case SESSION_STATE_COUNTERS:
            message->Created = (ULONG)SessionsCreated;
            message->Disconnected = (ULONG)SessionsDisconnected;
            /* FIXME: Windows 11 keeps its reconnected count at 0 through RDP reconnects; what raises it is unknown */
            message->Reconnected = 0;
            message->Status = ERROR_SUCCESS;
            break;
        case SESSION_STATE_TOKEN:
            message->Token = 0;
            message->Status = GiveToken(pipe, client, message);
            break;
        default:
            message->Status = ERROR_INVALID_FUNCTION;
            break;
    }
}

static DWORD WINAPI StateClient(void *parameter)
{
    SESSION_STATE_MESSAGE message;
    HANDLE pipe = parameter;
    DWORD bytes, client = 0, session = 0;
    if (ReadFile(pipe, &message, sizeof(message), &bytes, NULL) && bytes == sizeof(message) &&
        GetNamedPipeClientProcessId(pipe, &client) && ProcessIdToSessionId(client, &session))
    {
        Handle(pipe, client, session, &message);
        if (WriteFile(pipe, &message, sizeof(message), &bytes, NULL))
            FlushFileBuffers(pipe);
    }
    DisconnectNamedPipe(pipe);
    CloseHandle(pipe);
    return 0;
}

static HANDLE NewStateInstance(BOOL first)
{
    HANDLE pipe = CreateNamedPipeW(SESSION_STATE_PIPE, PIPE_ACCESS_DUPLEX | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
                                   PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT, PIPE_UNLIMITED_INSTANCES,
                                   sizeof(SESSION_STATE_MESSAGE), sizeof(SESSION_STATE_MESSAGE), 0, &StateAttributes);
    if (pipe == INVALID_HANDLE_VALUE) Log("Cannot create the session state pipe: %lu", GetLastError());
    return pipe;
}

/* A new instance listens before a connected one is handed over, so the pipe never disappears between clients */
static DWORD WINAPI StateServer(void *parameter)
{
    HANDLE pipe = parameter, next, thread;
    while (pipe != INVALID_HANDLE_VALUE)
    {
        if ((!ConnectNamedPipe(pipe, NULL) && GetLastError() != ERROR_PIPE_CONNECTED) ||
            WaitForSingleObject(StateStopEvent, 0) != WAIT_TIMEOUT)
        {
            CloseHandle(pipe);
            break;
        }
        next = NewStateInstance(FALSE);
        thread = CreateThread(NULL, 0, StateClient, pipe, 0, NULL);
        if (thread)
            CloseHandle(thread);
        else
        {
            DisconnectNamedPipe(pipe);
            CloseHandle(pipe);
        }
        pipe = next;
    }
    return 0;
}

/* Winlogon of each running session reports its user and connection again, for a service that started late */
static DWORD WINAPI AskForReports(void *unused)
{
    PROCESSENTRY32W entry = {sizeof(entry)};
    REMOTE_CONSOLE_MESSAGE message;
    HANDLE snapshot;
    DWORD session;
    BOOL more;
    (void)unused;
    snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return GetLastError();
    for (more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry))
    {
        if (_wcsicmp(entry.szExeFile, L"winlogon.exe") || !ProcessIdToSessionId(entry.th32ProcessID, &session) ||
            !session)
            continue;
        CountSession(session, entry.th32ProcessID);
        RtlZeroMemory(&message, sizeof(message));
        message.Code = REMOTE_CONSOLE_REPORT;
        if (WinlogonCall(session, &message) != ERROR_SUCCESS)
            Log("Winlogon of session %lu did not report its session: %lu", session, message.Status);
    }
    CloseHandle(snapshot);
    return 0;
}

BOOL SessionStateStart(SESSION_STATE_LOG log)
{
    HANDLE thread, pipe;
    Log = log;
    StateStopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!StateStopEvent) return FALSE;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;SY)(A;;0x12019b;;;AU)", SDDL_REVISION_1,
                                                              &StateAttributes.lpSecurityDescriptor, NULL))
        return FALSE;
    pipe = NewStateInstance(TRUE);
    if (pipe == INVALID_HANDLE_VALUE) return FALSE;
    StateThread = CreateThread(NULL, 0, StateServer, pipe, 0, NULL);
    if (!StateThread)
    {
        CloseHandle(pipe);
        return FALSE;
    }
    thread = CreateThread(NULL, 0, AskForReports, NULL, 0, NULL);
    if (thread) CloseHandle(thread);
    return TRUE;
}

void SessionStateStop(void)
{
    HANDLE wake;
    if (!StateThread) return;
    SetEvent(StateStopEvent);
    wake = CreateFileW(SESSION_STATE_PIPE, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (wake != INVALID_HANDLE_VALUE) CloseHandle(wake);
    WaitForSingleObject(StateThread, INFINITE);
    CloseHandle(StateThread);
    StateThread = NULL;
    LocalFree(StateAttributes.lpSecurityDescriptor);
    StateAttributes.lpSecurityDescriptor = NULL;
}

BOOL SessionStateUserSid(DWORD session, BYTE *sid)
{
    SESSION_RECORD *record;
    BOOL found = FALSE;
    AcquireSRWLockShared(&TableLock);
    record = FindRecord(session);
    if (record && (record->Flags & SESSION_STATE_HAS_USER))
        found = CopySid(SECURITY_MAX_SID_SIZE, sid, record->Sid);
    ReleaseSRWLockShared(&TableLock);
    return found;
}
