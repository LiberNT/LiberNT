/*
 * PROJECT:     LiberNT Local Session Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep the user and the remote connection of each session, as the local session manager does
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#define WIN32_NO_STATUS
#include "sessionstate.h"
#include <remoteconsole.h>
#include <sddl.h>
#include <tlhelp32.h>
#include <ntsecapi.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>

#define STATE_INSTANCES 16
#define STATE_TIMEOUT 5000

C_ASSERT(STATE_INSTANCES <= MAXIMUM_WAIT_OBJECTS);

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
static HANDLE StateStopEvent, StateThreads[STATE_INSTANCES];
static struct STATE_WORKER { HANDLE Pipe, Event; } StateWorkers[STATE_INSTANCES];
static DWORD StateThreadCount;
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
        if (record->Flags & SESSION_STATE_HAS_USER)
            CopySid(sizeof(message->Sid), message->Sid, record->Sid);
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

/* A client that does not send its request or take its reply in time is dropped, so it cannot hold an instance */
static BOOL StateTransfer(HANDLE pipe, HANDLE event, BOOL write, void *buffer, DWORD size, DWORD *done)
{
    OVERLAPPED overlapped = {0};
    HANDLE waits[2] = {event, StateStopEvent};
    BOOL finished;
    *done = 0;
    overlapped.hEvent = event;
    ResetEvent(event);
    finished = write ? WriteFile(pipe, buffer, size, done, &overlapped) : ReadFile(pipe, buffer, size, done, &overlapped);
    if (!finished && GetLastError() == ERROR_IO_PENDING)
    {
        if (WaitForMultipleObjects(ARRAYSIZE(waits), waits, FALSE, STATE_TIMEOUT) != WAIT_OBJECT_0) CancelIo(pipe);
        finished = GetOverlappedResult(pipe, &overlapped, done, TRUE);
    }
    return finished;
}

static void StateClient(HANDLE pipe, HANDLE event)
{
    SESSION_STATE_MESSAGE message;
    DWORD bytes, client = 0, session = 0;
    BYTE rest;
    if (StateTransfer(pipe, event, FALSE, &message, sizeof(message), &bytes) && bytes == sizeof(message) &&
        GetNamedPipeClientProcessId(pipe, &client) && ProcessIdToSessionId(client, &session))
    {
        Handle(pipe, client, session, &message);
        if (StateTransfer(pipe, event, TRUE, &message, sizeof(message), &bytes))
            StateTransfer(pipe, event, FALSE, &rest, sizeof(rest), &bytes);
    }
}

static HANDLE NewStateInstance(BOOL first)
{
    HANDLE pipe = CreateNamedPipeW(SESSION_STATE_PIPE,
                                   PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
                                   PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT, STATE_INSTANCES,
                                   sizeof(SESSION_STATE_MESSAGE), sizeof(SESSION_STATE_MESSAGE), 0, &StateAttributes);
    if (pipe == INVALID_HANDLE_VALUE) Log("Cannot create the session state pipe: %lu", GetLastError());
    return pipe;
}

static DWORD WINAPI StateServer(void *parameter)
{
    struct STATE_WORKER *worker = parameter;
    HANDLE pipe = worker->Pipe, event = worker->Event;
    HANDLE waits[2] = {event, StateStopEvent};
    OVERLAPPED overlapped;
    DWORD bytes, error;
    while (WaitForSingleObject(StateStopEvent, 0) == WAIT_TIMEOUT)
    {
        RtlZeroMemory(&overlapped, sizeof(overlapped));
        overlapped.hEvent = event;
        ResetEvent(event);
        error = ConnectNamedPipe(pipe, &overlapped) ? ERROR_SUCCESS : GetLastError();
        if (error == ERROR_IO_PENDING)
        {
            if (WaitForMultipleObjects(ARRAYSIZE(waits), waits, FALSE, INFINITE) != WAIT_OBJECT_0) CancelIo(pipe);
            error = GetOverlappedResult(pipe, &overlapped, &bytes, TRUE) ? ERROR_SUCCESS : GetLastError();
        }
        if (error != ERROR_SUCCESS && error != ERROR_PIPE_CONNECTED && error != ERROR_NO_DATA) break;
        if (WaitForSingleObject(StateStopEvent, 0) != WAIT_TIMEOUT)
        {
            DisconnectNamedPipe(pipe);
            break;
        }
        if (error != ERROR_NO_DATA) StateClient(pipe, event);
        DisconnectNamedPipe(pipe);
    }
    CloseHandle(event);
    CloseHandle(pipe);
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

static void CloseState(void)
{
    CloseHandle(StateStopEvent);
    StateStopEvent = NULL;
    LocalFree(StateAttributes.lpSecurityDescriptor);
    StateAttributes.lpSecurityDescriptor = NULL;
}

static BOOL StartStateServer(DWORD index)
{
    struct STATE_WORKER *worker = &StateWorkers[index];
    worker->Pipe = NewStateInstance(index == 0);
    if (worker->Pipe == INVALID_HANDLE_VALUE) return FALSE;
    worker->Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (worker->Event)
    {
        StateThreads[index] = CreateThread(NULL, 0, StateServer, worker, 0, NULL);
        if (StateThreads[index]) return TRUE;
        CloseHandle(worker->Event);
    }
    CloseHandle(worker->Pipe);
    return FALSE;
}

BOOL SessionStateStart(SESSION_STATE_LOG log)
{
    HANDLE thread;
    Log = log;
    StateStopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!StateStopEvent) return FALSE;
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;SY)(A;;0x12019b;;;AU)", SDDL_REVISION_1,
                                                             &StateAttributes.lpSecurityDescriptor, NULL))
    {
        while (StateThreadCount < ARRAYSIZE(StateThreads) && StartStateServer(StateThreadCount)) ++StateThreadCount;
    }
    if (!StateThreadCount)
    {
        CloseState();
        return FALSE;
    }
    thread = CreateThread(NULL, 0, AskForReports, NULL, 0, NULL);
    if (thread) CloseHandle(thread);
    return TRUE;
}

void SessionStateStop(void)
{
    DWORD i;
    if (!StateThreadCount) return;
    SetEvent(StateStopEvent);
    WaitForMultipleObjects(StateThreadCount, StateThreads, TRUE, INFINITE);
    for (i = 0; i < StateThreadCount; i++)
    {
        CloseHandle(StateThreads[i]);
        StateThreads[i] = NULL;
    }
    StateThreadCount = 0;
    CloseState();
}
