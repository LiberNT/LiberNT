/*
 * PROJECT:     LiberNT RDP console server
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Accept RDP connections in session 0 and give each signed-in user the agent of its session
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#define WIN32_NO_STATUS
#include "broker.h"
#include "agent.h"
#include "sessionstate.h"
#include <remoteconsole.h>
#include <ws2tcpip.h>
#include <wtsapi32.h>
#include <cfgmgr32.h>
#include <swdevice.h>
#include <stdio.h>
#include <assert.h>
#include <bcrypt.h>
#include <tlhelp32.h>
#include <sddl.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#define NTOS_MODE_USER
#include <ndk/ntndk.h>
#include <sm/smmsg.h>

#define MAX_AGENTS 16

struct AGENT
{
    LONG References;
    CRITICAL_SECTION Lock;
    DWORD Session;
    BOOL Console;
    HANDLE Process;
    HANDLE Pipe, PipeEvent;
    WCHAR PipeKey[AGENT_PIPE_KEY_CHARS + 1];
    volatile LONG Broken;
    volatile LONG Owner;
    LONG Connections;
    HSWDEVICE Display;
    WCHAR DisplayInstance[MAX_DEVICE_ID_LEN];
    BYTE Sid[SECURITY_MAX_SID_SIZE];
    WCHAR User[257];
    HANDLE Winlogon;
    volatile LONG NoticeType;
    volatile LONG NoticeData;
    volatile LONG DropInfo;
    volatile LONG Ending;
    volatile LONG Busy;
    volatile LONG SigningIn;
    volatile LONG BusySince;
    BOOL Question;
};

static BROKER_LOG Log;
static BROKER_START_AGENT StartAgent;
static BROKER_ALLOWED Allowed;
static BROKER_ACCEPTED Accepted;
static HANDLE BrokerThread, SessionManagerThread, SessionControlThread, BrokerStopEvent;
static CRITICAL_SECTION TableLock, StartLock;
static AGENT *Console;
static DWORD ConsoleSession;
static AGENT *Agents[MAX_AGENTS];
static LONG NextDisplay, NextOwner;
static HANDLE ConsoleWinlogon;

static void SetNotice(AGENT *agent, UINT32 type, UINT32 data);

static AGENT *NewAgent(DWORD session, BOOL console)
{
    AGENT *agent = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*agent));
    if (!agent) return NULL;
    agent->References = 1;
    agent->Session = session;
    agent->Console = console;
    agent->PipeEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!agent->PipeEvent)
    {
        HeapFree(GetProcessHeap(), 0, agent);
        return NULL;
    }
    InitializeCriticalSection(&agent->Lock);
    return agent;
}

static BOOL ProcessAlive(HANDLE process)
{
    return process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
}

static void StopAgentProcess(AGENT *agent)
{
    if (agent->Pipe) CloseHandle(agent->Pipe);
    agent->Pipe = NULL;
    if (agent->Process)
    {
        if (WaitForSingleObject(agent->Process, 10000) == WAIT_TIMEOUT) TerminateProcess(agent->Process, 1);
        CloseHandle(agent->Process);
    }
    agent->Process = NULL;
    InterlockedExchange(&agent->Owner, 0);
    InterlockedExchange(&agent->Broken, TRUE);
}

static void ReleaseAgent(AGENT *agent)
{
    if (InterlockedDecrement(&agent->References)) return;
    assert(!agent->Connections);
    StopAgentProcess(agent);
    if (agent->Display) SwDeviceClose(agent->Display);
    if (agent->Winlogon) CloseHandle(agent->Winlogon);
    CloseHandle(agent->PipeEvent);
    DeleteCriticalSection(&agent->Lock);
    HeapFree(GetProcessHeap(), 0, agent);
}

static NTSTATUS StopSession(DWORD session)
{
    HANDLE port = NULL;
    NTSTATUS status = SmConnectToSm(NULL, NULL, 0, &port);
    if (NT_SUCCESS(status)) status = SmStopCsr(port, session);
    if (port) NtClose(port);
    return status;
}

typedef struct DISPLAY_CREATION
{
    LONG References;
    HANDLE Ready;
    HRESULT Result;
    WCHAR Instance[MAX_DEVICE_ID_LEN];
} DISPLAY_CREATION;

static void ReleaseCreation(DISPLAY_CREATION *creation)
{
    if (InterlockedDecrement(&creation->References)) return;
    if (creation->Ready) CloseHandle(creation->Ready);
    HeapFree(GetProcessHeap(), 0, creation);
}

static VOID WINAPI DisplayCreated(HSWDEVICE device, HRESULT result, PVOID context, PCWSTR instance)
{
    DISPLAY_CREATION *creation = context;
    (void)device;
    if (SUCCEEDED(result) && instance) lstrcpynW(creation->Instance, instance, ARRAYSIZE(creation->Instance));
    creation->Result = SUCCEEDED(result) && !instance ? E_UNEXPECTED : result;
    SetEvent(creation->Ready);
    ReleaseCreation(creation);
}

static BOOL DisplayStarted(const WCHAR *instance)
{
    ULONG status = 0, problem = 0;
    DEVINST node;
    return CM_Locate_DevNodeW(&node, (DEVINSTID_W)instance, CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS &&
           CM_Get_DevNode_Status(&status, &problem, node, 0) == CR_SUCCESS && (status & DN_STARTED);
}

/* A new session's win32k needs its display before csrss initializes, so the adapter is made first */
static BOOL WaitForWinlogon(AGENT *agent)
{
    WCHAR pipe[64];
    DWORD wait;
    _snwprintf(pipe, ARRAYSIZE(pipe), REMOTE_CONSOLE_PIPE_FORMAT, agent->Session);
    pipe[ARRAYSIZE(pipe) - 1] = 0;
    for (wait = 0; wait < WINLOGON_START_TIMEOUT / 100; ++wait)
    {
        if (WaitNamedPipeW(pipe, 1) || GetLastError() != ERROR_FILE_NOT_FOUND) return TRUE;
        if (WaitForSingleObject(agent->Winlogon, 100) == WAIT_OBJECT_0) return FALSE;
    }
    return FALSE;
}

static AGENT *StartNewSession(const BYTE *sid, const WCHAR *user, BOOL question)
{
    static const WCHAR hardwareIds[] = L"RdpVdd_RemoteDisplay\0";
    SW_DEVICE_CREATE_INFO info = {sizeof(info)};
    WCHAR name[64];
    HANDLE port = NULL, csrss = NULL, initial = NULL;
    AGENT *agent;
    AGENT **slot = NULL;
    DISPLAY_CREATION *creation;
    NTSTATUS status;
    ULONG session = 0;
    DWORD i, wait;
    BOOL created;
    EnterCriticalSection(&TableLock);
    for (i = 0; i < MAX_AGENTS && !slot; ++i)
        if (!Agents[i]) slot = &Agents[i];
    LeaveCriticalSection(&TableLock);
    if (!slot)
    {
        Log("No room for another session");
        return NULL;
    }
    slot = NULL;
    agent = NewAgent(0, FALSE);
    if (!agent)
    {
        Log("Cannot start a new session: out of memory");
        return NULL;
    }
    _snwprintf(name, ARRAYSIZE(name), BROKER_DISPLAY_PREFIX L"%ld", InterlockedIncrement(&NextDisplay));
    name[ARRAYSIZE(name) - 1] = 0;
    info.pszInstanceId = name;
    info.pszzHardwareIds = hardwareIds;
    info.pszzCompatibleIds = hardwareIds;
    info.CapabilityFlags = SWDeviceCapabilitiesRemovable | SWDeviceCapabilitiesSilentInstall |
                           SWDeviceCapabilitiesDriverRequired;
    info.pszDeviceDescription = L"LiberNT Remote Display Adapter";
    creation = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*creation));
    if (!creation || !(creation->Ready = CreateEventW(NULL, TRUE, FALSE, NULL)))
    {
        if (creation) HeapFree(GetProcessHeap(), 0, creation);
        Log("Cannot create the display of a new session: out of memory");
        goto failed;
    }
    creation->References = 2;
    creation->Result = E_FAIL;
    if (FAILED(SwDeviceCreate(L"RemoteDisplayEnum", L"HTREE\\ROOT\\0", &info, 0, NULL, DisplayCreated, creation,
                              &agent->Display)))
    {
        agent->Display = NULL;
        ReleaseCreation(creation);
        ReleaseCreation(creation);
        Log("Cannot create the display of a new session");
        goto failed;
    }
    created = WaitForSingleObject(creation->Ready, 15000) == WAIT_OBJECT_0 && SUCCEEDED(creation->Result);
    if (created) lstrcpynW(agent->DisplayInstance, creation->Instance, ARRAYSIZE(agent->DisplayInstance));
    else Log("Cannot create the display of a new session: 0x%08lx", creation->Result);
    ReleaseCreation(creation);
    if (!created) goto failed;
    for (wait = 0; wait < 150 && !DisplayStarted(agent->DisplayInstance); ++wait) Sleep(100);
    if (!DisplayStarted(agent->DisplayInstance))
    {
        Log("The display of a new session did not start");
        goto failed;
    }
    status = SmConnectToSm(NULL, NULL, 0, &port);
    if (NT_SUCCESS(status)) status = SmStartCsr(port, &session, NULL, &csrss, &initial);
    if (port) NtClose(port);
    if (!NT_SUCCESS(status))
    {
        Log("Cannot start a new session: 0x%08lx", status);
        goto failed;
    }
    agent->Session = session;
    agent->Winlogon = OpenProcess(SYNCHRONIZE, FALSE, HandleToUlong(initial));
    if (!agent->Winlogon)
    {
        Log("Cannot watch Winlogon of session %lu error=%lu: 0x%08lx", session, GetLastError(), StopSession(session));
        goto failed;
    }
    if (!WaitForWinlogon(agent))
    {
        Log("Winlogon of session %lu did not start: 0x%08lx", session, StopSession(session));
        goto failed;
    }
    CopySid(sizeof(agent->Sid), agent->Sid, (PSID)sid);
    lstrcpynW(agent->User, user, ARRAYSIZE(agent->User));
    agent->Question = question;
    EnterCriticalSection(&TableLock);
    for (i = 0; i < MAX_AGENTS && !slot; ++i)
        if (!Agents[i]) slot = &Agents[i];
    if (slot)
    {
        *slot = agent;
        InterlockedIncrement(&agent->References);
    }
    LeaveCriticalSection(&TableLock);
    if (!slot)
    {
        Log("No room for session %lu: 0x%08lx", session, StopSession(session));
        goto failed;
    }
    Log("Session %lu started for %ls on %ls", session, user, agent->DisplayInstance);
    return agent;
failed:
    ReleaseAgent(agent);
    return NULL;
}

static BOOL SessionBelongsTo(AGENT *agent, const BYTE *sid)
{
    BYTE user[SECURITY_MAX_SID_SIZE];
    if (SessionStateUserSid(agent->Session, user)) return EqualSid(user, (PSID)sid);
    return EqualSid(agent->Sid, (PSID)sid);
}

static AGENT *FindSession(const BYTE *sid)
{
    BYTE consoleUser[SECURITY_MAX_SID_SIZE];
    AGENT *agent = NULL;
    DWORD i;
    EnterCriticalSection(&TableLock);
    for (i = 0; i < MAX_AGENTS && !agent; ++i)
        if (Agents[i] && !Agents[i]->Ending && !Agents[i]->Question && SessionBelongsTo(Agents[i], sid))
            agent = Agents[i];
    if (!agent && ConsoleSession != 0 && SessionStateUserSid(ConsoleSession, consoleUser) &&
        EqualSid(consoleUser, (PSID)sid))
    {
        if (!Console) Console = NewAgent(ConsoleSession, TRUE);
        agent = Console;
    }
    if (agent) InterlockedIncrement(&agent->References);
    LeaveCriticalSection(&TableLock);
    return agent;
}

/* Any user can make a pipe, so the name of each agent's pipe cannot be guessed */
static BOOL NewPipeKey(AGENT *agent)
{
    BYTE key[AGENT_PIPE_KEY_CHARS / 2];
    DWORD i;
    if (!BCRYPT_SUCCESS(BCryptGenRandom(NULL, key, sizeof(key), BCRYPT_USE_SYSTEM_PREFERRED_RNG))) return FALSE;
    for (i = 0; i < sizeof(key); ++i)
        _snwprintf(agent->PipeKey + i * 2, 3, L"%02x", key[i]);
    agent->PipeKey[AGENT_PIPE_KEY_CHARS] = 0;
    return TRUE;
}

static BOOL RunAgent(AGENT *agent)
{
    WCHAR pipe[128];
    DWORD tries, server = 0, mode = PIPE_READMODE_MESSAGE;
    if (agent->Pipe && !agent->Broken && ProcessAlive(agent->Process)) return TRUE;
    StopAgentProcess(agent);
    if (!NewPipeKey(agent)) return FALSE;
    agent->Process = StartAgent(agent->Session, agent->PipeKey, agent->DisplayInstance[0] ? agent->DisplayInstance : NULL);
    if (!agent->Process) return FALSE;
    _snwprintf(pipe, ARRAYSIZE(pipe), AGENT_PIPE_FORMAT, agent->Session, agent->PipeKey);
    pipe[ARRAYSIZE(pipe) - 1] = 0;
    for (tries = 0; tries < 300 && ProcessAlive(agent->Process); ++tries)
    {
        agent->Pipe = CreateFileW(pipe, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                                  FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
        if (agent->Pipe != INVALID_HANDLE_VALUE) break;
        agent->Pipe = NULL;
        Sleep(100);
    }
    if (!agent->Pipe)
    {
        Log("The agent of session %lu does not take connections", agent->Session);
        StopAgentProcess(agent);
        return FALSE;
    }
    if (!GetNamedPipeServerProcessId(agent->Pipe, &server) || server != GetProcessId(agent->Process) ||
        !SetNamedPipeHandleState(agent->Pipe, &mode, NULL, NULL))
    {
        Log("The pipe of session %lu belongs to process %lu, not to its agent", agent->Session, server);
        StopAgentProcess(agent);
        return FALSE;
    }
    InterlockedExchange(&agent->Broken, FALSE);
    return TRUE;
}

static AGENT *ConnectAgent(AGENT *agent, const WCHAR *user)
{
    BOOL running;
    if (!agent) return NULL;
    EnterCriticalSection(&agent->Lock);
    ++agent->Connections;
    running = RunAgent(agent);
    LeaveCriticalSection(&agent->Lock);
    if (running)
    {
        Log("Connection of %ls goes to session %lu", user, agent->Session);
        return agent;
    }
    BrokerDisconnect(agent);
    return NULL;
}

AGENT *BrokerConnect(const BYTE *sid, const WCHAR *user)
{
    AGENT *agent = FindSession(sid);
    if (!agent)
    {
        EnterCriticalSection(&StartLock);
        agent = FindSession(sid);
        if (!agent) agent = StartNewSession(sid, user, FALSE);
        LeaveCriticalSection(&StartLock);
    }
    return ConnectAgent(agent, user);
}

AGENT *BrokerConnectQuestion(const BYTE *sid, const WCHAR *user, UINT32 notice, UINT32 data)
{
    AGENT *agent = StartNewSession(sid, user, TRUE);
    if (agent) SetNotice(agent, notice, data);
    return ConnectAgent(agent, user);
}

void BrokerDisconnect(AGENT *agent)
{
    EnterCriticalSection(&agent->Lock);
    assert(agent->Connections > 0);
    if (!--agent->Connections) StopAgentProcess(agent);
    LeaveCriticalSection(&agent->Lock);
    ReleaseAgent(agent);
}

BOOL AgentEnter(AGENT *agent, LONG owner)
{
    EnterCriticalSection(&agent->Lock);
    if (agent->Pipe && !agent->Broken && (!owner || agent->Owner == owner)) return TRUE;
    LeaveCriticalSection(&agent->Lock);
    return FALSE;
}

void AgentLeave(AGENT *agent)
{
    LeaveCriticalSection(&agent->Lock);
}

static LONG TakeOver(AGENT *agent, UINT32 info)
{
    LONG owner = InterlockedIncrement(&NextOwner);
    InterlockedExchange(&agent->DropInfo, (LONG)info);
    InterlockedExchange(&agent->Owner, owner);
    return owner;
}

LONG AgentTakeOver(AGENT *agent, UINT32 info)
{
    return TakeOver(agent, info);
}

static void SetNotice(AGENT *agent, UINT32 type, UINT32 data)
{
    InterlockedExchange(&agent->NoticeData, (LONG)data);
    InterlockedExchange(&agent->NoticeType, (LONG)type);
}

BOOL AgentTakeNotice(AGENT *agent, UINT32 *type, UINT32 *data)
{
    *type = (UINT32)InterlockedExchange(&agent->NoticeType, 0);
    *data = (UINT32)InterlockedCompareExchange(&agent->NoticeData, 0, 0);
    return *type != 0;
}

BOOL AgentBusy(AGENT *agent)
{
    return InterlockedCompareExchange(&agent->Busy, 0, 0) || InterlockedCompareExchange(&agent->SigningIn, 0, 0);
}

ULONG AgentBusyMinutes(AGENT *agent)
{
    return (GetTickCount() - (DWORD)InterlockedCompareExchange(&agent->BusySince, 0, 0)) / 60000;
}

BOOL AgentSignInBegin(AGENT *agent)
{
    BYTE sid[SECURITY_MAX_SID_SIZE];
    if (agent->Console || agent->Question || SessionStateUserSid(agent->Session, sid)) return FALSE;
    if (InterlockedIncrement(&agent->SigningIn) == 1 && !InterlockedCompareExchange(&agent->Busy, 0, 0))
        InterlockedExchange(&agent->BusySince, (LONG)GetTickCount());
    return TRUE;
}

void AgentSignInEnd(AGENT *agent, BOOL began)
{
    if (began) InterlockedDecrement(&agent->SigningIn);
}

void AgentEndQuestion(AGENT *agent, UINT32 notice, UINT32 data, UINT32 info)
{
    assert(agent->Question);
    if (notice) SetNotice(agent, notice, data);
    TakeOver(agent, info);
}

UINT32 AgentDropInfo(AGENT *agent)
{
    return (UINT32)InterlockedCompareExchange(&agent->DropInfo, 0, 0);
}

BOOL AgentOwnedBy(AGENT *agent, LONG owner)
{
    return owner && InterlockedCompareExchange(&agent->Owner, 0, 0) == owner;
}

BOOL AgentBroken(AGENT *agent)
{
    return InterlockedCompareExchange(&agent->Broken, 0, 0) != 0;
}

DWORD AgentSession(AGENT *agent)
{
    return agent->Session;
}

void AgentAbandon(AGENT *agent)
{
    InterlockedExchange(&agent->Broken, TRUE);
}

/* An agent that does not answer in time is given up, so no connection or service stop waits on it forever */
static BOOL Transfer(AGENT *agent, BOOL write, void *buffer, DWORD size, DWORD *done, DWORD timeout)
{
    OVERLAPPED overlapped = {0};
    BOOL finished;
    *done = 0;
    overlapped.hEvent = agent->PipeEvent;
    ResetEvent(agent->PipeEvent);
    finished = write ? WriteFile(agent->Pipe, buffer, size, done, &overlapped)
                     : ReadFile(agent->Pipe, buffer, size, done, &overlapped);
    if (!finished && GetLastError() == ERROR_IO_PENDING)
    {
        if (WaitForSingleObject(agent->PipeEvent, timeout) != WAIT_OBJECT_0)
        {
            Log("The agent of session %lu did not answer in %lu ms", agent->Session, timeout);
            CancelIo(agent->Pipe);
        }
        finished = GetOverlappedResult(agent->Pipe, &overlapped, done, TRUE);
    }
    if (!finished) AgentAbandon(agent);
    return finished;
}

BOOL AgentWrite(AGENT *agent, const void *message, DWORD size)
{
    DWORD written;
    if (Transfer(agent, TRUE, (void *)message, size, &written, AGENT_TIMEOUT) && written == size) return TRUE;
    AgentAbandon(agent);
    return FALSE;
}

BOOL AgentRead(AGENT *agent, void *buffer, DWORD capacity, DWORD *size, DWORD timeout)
{
    if (Transfer(agent, FALSE, buffer, capacity, size, timeout) && *size >= sizeof(ULONG)) return TRUE;
    AgentAbandon(agent);
    return FALSE;
}

HANDLE AgentDuplicate(AGENT *agent, ULONG64 handle, DWORD access)
{
    HANDLE duplicate = NULL;
    if (!DuplicateHandle(agent->Process, (HANDLE)(ULONG_PTR)handle, GetCurrentProcess(), &duplicate, access, FALSE, 0))
        return NULL;
    return duplicate;
}

/* Winlogon of a session started for a user leaves when the user signs out, and the session ends with it */
static void EndSignedOutSessions(void)
{
    NTSTATUS status;
    DWORD i;
    EnterCriticalSection(&TableLock);
    for (i = 0; i < MAX_AGENTS; ++i)
    {
        AGENT *agent = Agents[i];
        if (!agent || !agent->Winlogon || WaitForSingleObject(agent->Winlogon, 0) != WAIT_OBJECT_0) continue;
        status = StopSession(agent->Session);
        Log("Session %lu of %ls ended after its user signed out: 0x%08lx", agent->Session, agent->User, status);
        Agents[i] = NULL;
        ReleaseAgent(agent);
    }
    LeaveCriticalSection(&TableLock);
}

static HANDLE OpenWinlogon(DWORD session);

BOOL ProcessIsSystem(DWORD id, DWORD session, const WCHAR *image)
{
    BYTE buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    WCHAR path[MAX_PATH];
    DWORD owner = (DWORD)-1, length = ARRAYSIZE(path);
    HANDLE process, token;
    const WCHAR *name;
    BOOL system = FALSE;
    if (!ProcessIdToSessionId(id, &owner) || owner != session) return FALSE;
    process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id);
    if (!process) return FALSE;
    if (OpenProcessToken(process, TOKEN_QUERY, &token))
    {
        system = GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &length) &&
                 IsWellKnownSid(((TOKEN_USER *)buffer)->User.Sid, WinLocalSystemSid);
        CloseHandle(token);
    }
    length = ARRAYSIZE(path);
    if (system && image)
    {
        system = QueryFullProcessImageNameW(process, 0, path, &length);
        name = system ? wcsrchr(path, L'\\') : NULL;
        system = name && !_wcsicmp(name + 1, image);
    }
    CloseHandle(process);
    return system;
}

DWORD WinlogonCall(DWORD session, REMOTE_CONSOLE_MESSAGE *message)
{
    WCHAR name[64];
    DWORD bytes, server = 0, mode = PIPE_READMODE_MESSAGE, wait;
    HANDLE pipe = INVALID_HANDLE_VALUE;
    _snwprintf(name, ARRAYSIZE(name), REMOTE_CONSOLE_PIPE_FORMAT, session);
    name[ARRAYSIZE(name) - 1] = 0;
    for (wait = 0; wait < 100 && pipe == INVALID_HANDLE_VALUE; ++wait)
    {
        pipe = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                           SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
        if (pipe == INVALID_HANDLE_VALUE) WaitNamedPipeW(name, 100);
    }
    if (pipe == INVALID_HANDLE_VALUE) return GetLastError();
    if (!GetNamedPipeServerProcessId(pipe, &server) || !ProcessIsSystem(server, session, L"winlogon.exe") ||
        !SetNamedPipeHandleState(pipe, &mode, NULL, NULL))
        message->Status = ERROR_ACCESS_DENIED;
    else if (!WriteFile(pipe, message, sizeof(*message), &bytes, NULL) ||
             !ReadFile(pipe, message, sizeof(*message), &bytes, NULL) || bytes != sizeof(*message))
        message->Status = ERROR_BROKEN_PIPE;
    CloseHandle(pipe);
    return message->Status;
}

/* Winlogon of the session takes the console for the user who signed in at the console */
static DWORD AttachSession(DWORD session)
{
    REMOTE_CONSOLE_MESSAGE message = {REMOTE_CONSOLE_ATTACH};
    return WinlogonCall(session, &message);
}

static BOOL AccountName(const BYTE *sid, WCHAR *domain, DWORD domainCount, WCHAR *name, DWORD nameCount)
{
    SID_NAME_USE use;
    return LookupAccountSidW(NULL, (PSID)sid, name, &nameCount, domain, &domainCount, &use);
}

/* Another user who is active, at the console or through a client, has to let go before a user signs in */
static AGENT *ContendingAgent(DWORD session, const BYTE *sid)
{
    BYTE user[SECURITY_MAX_SID_SIZE];
    AGENT *agent = NULL;
    LONG connections;
    DWORD i;
    EnterCriticalSection(&TableLock);
    for (i = 0; i < MAX_AGENTS && !agent; ++i)
    {
        if (!Agents[i] || Agents[i]->Ending || Agents[i]->Question || Agents[i]->Session == session ||
            SessionBelongsTo(Agents[i], sid))
            continue;
        EnterCriticalSection(&Agents[i]->Lock);
        connections = Agents[i]->Connections;
        LeaveCriticalSection(&Agents[i]->Lock);
        if (connections) agent = Agents[i];
    }
    if (!agent && ConsoleSession != 0 && ConsoleSession != session && SessionStateUserSid(ConsoleSession, user) &&
        !EqualSid(user, (PSID)sid))
    {
        if (!Console) Console = NewAgent(ConsoleSession, TRUE);
        agent = Console;
    }
    if (agent) InterlockedIncrement(&agent->References);
    LeaveCriticalSection(&TableLock);
    return agent;
}

static AGENT *CallerAgent(DWORD session)
{
    AGENT *agent = NULL;
    DWORD i;
    EnterCriticalSection(&TableLock);
    for (i = 0; i < MAX_AGENTS && !agent; ++i)
        if (Agents[i] && Agents[i]->Session == session) agent = Agents[i];
    if (!agent && Console && Console->Session == session) agent = Console;
    if (agent) InterlockedIncrement(&agent->References);
    LeaveCriticalSection(&TableLock);
    return agent;
}

static void AgentUserName(AGENT *agent, WCHAR *text, DWORD count)
{
    BYTE sid[SECURITY_MAX_SID_SIZE];
    WCHAR domain[256], name[257];
    const BYTE *user = SessionStateUserSid(agent->Session, sid) ? sid : agent->Sid;
    if (IsValidSid((PSID)user) && AccountName(user, domain, ARRAYSIZE(domain), name, ARRAYSIZE(name)))
        _snwprintf(text, count, L"%ls\\%ls", domain, name);
    else
        lstrcpynW(text, agent->User, count);
    text[count - 1] = 0;
}

static void WaitForClientsToLeave(AGENT *agent)
{
    LONG connections = 0;
    DWORD wait;
    for (wait = 0; wait < 150; ++wait)
    {
        EnterCriticalSection(&agent->Lock);
        connections = agent->Connections;
        LeaveCriticalSection(&agent->Lock);
        if (!connections) break;
        Sleep(100);
    }
    if (connections) Log("The client of session %lu is still connected", agent->Session);
}

/* A user who signs in at the console and has a session of their own gets that session at the console */
static void ConsoleSignIn(HANDLE pipe, SESSION_MANAGER_MESSAGE *message)
{
    HANDLE winlogon = NULL;
    AGENT *agent = NULL, *other = NULL;
    DWORD i, bytes;
    NTSTATUS status;
    EnterCriticalSection(&TableLock);
    for (i = 0; i < MAX_AGENTS && !agent; ++i)
        if (Agents[i] && !Agents[i]->Question && Agents[i]->Session != message->Session &&
            SessionBelongsTo(Agents[i], message->Sid))
            agent = Agents[i];
    if (agent) InterlockedIncrement(&agent->References);
    LeaveCriticalSection(&TableLock);
    if (!agent) other = ContendingAgent(message->Session, message->Sid);
    message->Status = agent ? ERROR_SUCCESS : other ? ERROR_BUSY : ERROR_NOT_FOUND;
    if (other)
    {
        AgentUserName(other, message->User, ARRAYSIZE(message->User));
        ReleaseAgent(other);
    }
    if (agent) winlogon = OpenWinlogon(message->Session);
    WriteFile(pipe, message, sizeof(*message), &bytes, NULL);
    if (!agent) return;

    Log("The user of session %lu signed in at console session %lu", agent->Session, message->Session);
    AgentTakeOver(agent, AGENT_DROP_SUPERSEDED);
    WaitForClientsToLeave(agent);
    if (winlogon)
    {
        WaitForSingleObject(winlogon, 15000);
        CloseHandle(winlogon);
    }
    status = StopSession(message->Session);
    Log("Console session %lu ended: 0x%08lx; session %lu takes the console: %lu", message->Session, status,
        agent->Session, AttachSession(agent->Session));
    ReleaseAgent(agent);
}

/* A client of another user's session asks to sign in while this user is active */
static void RemoteSignIn(HANDLE pipe, SESSION_MANAGER_MESSAGE *message)
{
    AGENT *other, *caller;
    DWORD bytes;
    BrokerSetConsoleSession(WTSGetActiveConsoleSessionId());
    other = ContendingAgent(message->Session, message->Sid);
    message->Status = other ? ERROR_BUSY : ERROR_NOT_FOUND;
    if (other)
    {
        AgentUserName(other, message->User, ARRAYSIZE(message->User));
        ReleaseAgent(other);
        caller = CallerAgent(message->Session);
        if (caller)
        {
            if (!InterlockedCompareExchange(&caller->SigningIn, 0, 0))
                InterlockedExchange(&caller->BusySince, (LONG)GetTickCount());
            InterlockedExchange(&caller->Busy, TRUE);
            SetNotice(caller, message->Notice, message->NoticeData);
            ReleaseAgent(caller);
        }
    }
    WriteFile(pipe, message, sizeof(*message), &bytes, NULL);
}

/* The active user is asked to let the user who signs in have the computer */
static void ConsoleBump(HANDLE pipe, SESSION_MANAGER_MESSAGE *message)
{
    REMOTE_CONSOLE_MESSAGE ask = {REMOTE_CONSOLE_ASK};
    AGENT *agent, *caller;
    DWORD bytes, status;
    BrokerSetConsoleSession(WTSGetActiveConsoleSessionId());
    agent = ContendingAgent(message->Session, message->Sid);
    message->Status = ERROR_SUCCESS;
    if (agent)
    {
        if (!AccountName(message->Sid, ask.Domain, ARRAYSIZE(ask.Domain), ask.UserName, ARRAYSIZE(ask.UserName)))
            ask.UserName[0] = ask.Domain[0] = 0;
        message->Status = WinlogonCall(agent->Session, &ask) == ERROR_CANCELLED ? ERROR_CANCELLED : ERROR_SUCCESS;
        Log("The user of session %lu %ls session %lu", agent->Session,
            message->Status == ERROR_SUCCESS ? L"makes way for" : L"stays against", message->Session);
        if (message->Status == ERROR_SUCCESS && agent->Console)
        {
            REMOTE_CONSOLE_MESSAGE leave = {REMOTE_CONSOLE_LEAVE};
            status = WinlogonCall(agent->Session, &leave);
            if (status != ERROR_SUCCESS) Log("Session %lu cannot leave the console: %lu", agent->Session, status);
        }
        else if (message->Status == ERROR_SUCCESS)
        {
            AgentTakeOver(agent, AGENT_DROP_SUPERSEDED);
            WaitForClientsToLeave(agent);
        }
        else if ((caller = CallerAgent(message->Session)) != NULL)
        {
            SetNotice(caller, message->Notice, message->NoticeData);
            ReleaseAgent(caller);
        }
        ReleaseAgent(agent);
    }
    if ((caller = CallerAgent(message->Session)) != NULL)
    {
        InterlockedExchange(&caller->Busy, FALSE);
        ReleaseAgent(caller);
    }
    WriteFile(pipe, message, sizeof(*message), &bytes, NULL);
}

/* Winlogon of a session ends the client that was not let in */
static void DropClient(HANDLE pipe, SESSION_MANAGER_MESSAGE *message)
{
    AGENT *agent = CallerAgent(message->Session);
    DWORD bytes;
    if (agent)
    {
        if (message->Flags & SESSION_MANAGER_SESSION_ENDS) InterlockedExchange(&agent->Ending, TRUE);
        InterlockedExchange(&agent->Busy, FALSE);
        if (message->Notice) SetNotice(agent, message->Notice, message->NoticeData);
        TakeOver(agent, message->Status);
        WaitForClientsToLeave(agent);
        ReleaseAgent(agent);
    }
    message->Status = agent ? ERROR_SUCCESS : ERROR_NOT_FOUND;
    WriteFile(pipe, message, sizeof(*message), &bytes, NULL);
}

static DWORD WINAPI SessionManagerMain(void *unused)
{
    SECURITY_ATTRIBUTES attributes = {sizeof(attributes), NULL, FALSE};
    SESSION_MANAGER_MESSAGE message;
    HANDLE pipe;
    DWORD bytes, client;
    (void)unused;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;SY)", SDDL_REVISION_1,
                                                              &attributes.lpSecurityDescriptor, NULL))
        return GetLastError();
    pipe = CreateNamedPipeW(SESSION_MANAGER_PIPE, PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
                            PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT, 1, sizeof(message),
                            sizeof(message), 0, &attributes);
    LocalFree(attributes.lpSecurityDescriptor);
    if (pipe == INVALID_HANDLE_VALUE)
    {
        Log("Cannot create the session manager pipe: %lu", GetLastError());
        return GetLastError();
    }
    while (WaitForSingleObject(BrokerStopEvent, 0) == WAIT_TIMEOUT)
    {
        if (!ConnectNamedPipe(pipe, NULL) && GetLastError() != ERROR_PIPE_CONNECTED) break;
        if (WaitForSingleObject(BrokerStopEvent, 0) != WAIT_TIMEOUT) break;
        if (ReadFile(pipe, &message, sizeof(message), &bytes, NULL) && bytes == sizeof(message) &&
            message.Code >= SESSION_MANAGER_CONSOLE_SIGNIN && message.Code <= SESSION_MANAGER_DROP_CLIENT &&
            GetNamedPipeClientProcessId(pipe, &client) && ProcessIsSystem(client, message.Session, L"winlogon.exe") &&
            (message.Code == SESSION_MANAGER_DROP_CLIENT ||
             (IsValidSid(message.Sid) && GetLengthSid(message.Sid) <= sizeof(message.Sid))))
        {
            if (message.Code == SESSION_MANAGER_CONSOLE_SIGNIN) ConsoleSignIn(pipe, &message);
            else if (message.Code == SESSION_MANAGER_CONSOLE_BUMP) ConsoleBump(pipe, &message);
            else if (message.Code == SESSION_MANAGER_REMOTE_SIGNIN) RemoteSignIn(pipe, &message);
            else DropClient(pipe, &message);
        }
        FlushFileBuffers(pipe);
        DisconnectNamedPipe(pipe);
    }
    CloseHandle(pipe);
    return 0;
}

static BOOL SessionExists(DWORD session)
{
    HANDLE winlogon;
    if (!session) return TRUE;
    winlogon = OpenWinlogon(session);
    if (!winlogon) return FALSE;
    CloseHandle(winlogon);
    return TRUE;
}

static BOOL CallerIdentity(HANDLE pipe, BYTE *sid, BOOL *admin, DWORD *session)
{
    BYTE buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE], administrators[SECURITY_MAX_SID_SIZE];
    DWORD client = 0, length, size = sizeof(administrators);
    HANDLE token;
    BOOL known;
    if (!GetNamedPipeClientProcessId(pipe, &client) || !ProcessIdToSessionId(client, session) ||
        !ImpersonateNamedPipeClient(pipe))
        return FALSE;
    known = OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &token);
    RevertToSelf();
    if (!known) return FALSE;
    known = GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &length) &&
            CopySid(SECURITY_MAX_SID_SIZE, sid, ((TOKEN_USER *)buffer)->User.Sid) &&
            CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, administrators, &size) &&
            CheckTokenMembership(token, administrators, admin);
    CloseHandle(token);
    return known;
}

static BOOL PasswordOf(const BYTE *sid, const WCHAR *password)
{
    WCHAR domain[256], name[257];
    HANDLE token;
    if (!AccountName(sid, domain, ARRAYSIZE(domain), name, ARRAYSIZE(name)) ||
        !LogonUserW(name, domain, password, LOGON32_LOGON_INTERACTIVE, LOGON32_PROVIDER_DEFAULT, &token))
        return FALSE;
    CloseHandle(token);
    return TRUE;
}

static LONG ClientsOf(AGENT *agent)
{
    LONG connections;
    EnterCriticalSection(&agent->Lock);
    connections = agent->Connections;
    LeaveCriticalSection(&agent->Lock);
    return connections;
}

/* WTSDisconnectSession: the client of the session goes, or the console user leaves the console */
static DWORD DisconnectSessionOf(DWORD session)
{
    REMOTE_CONSOLE_MESSAGE leave = {REMOTE_CONSOLE_LEAVE};
    BYTE user[SECURITY_MAX_SID_SIZE];
    AGENT *agent;
    HANDLE winlogon;
    DWORD status = ERROR_SUCCESS;
    BrokerSetConsoleSession(WTSGetActiveConsoleSessionId());
    agent = CallerAgent(session);
    winlogon = agent ? NULL : OpenWinlogon(session);
    if (!agent && !winlogon)
        status = ERROR_FILE_NOT_FOUND;
    else if (agent && ClientsOf(agent))
    {
        TakeOver(agent, AGENT_DROP_LOGOFF);
        WaitForClientsToLeave(agent);
    }
    else if (session == WTSGetActiveConsoleSessionId() && SessionStateUserSid(session, user))
    {
        EnterCriticalSection(&TableLock);
        if (!Console && ConsoleSession == session) Console = NewAgent(ConsoleSession, TRUE);
        LeaveCriticalSection(&TableLock);
        status = WinlogonCall(session, &leave);
    }
    if (winlogon) CloseHandle(winlogon);
    if (agent) ReleaseAgent(agent);
    Log("Session %lu disconnected through wtsapi32: %lu", session, status);
    return status;
}

/* WTSConnectSession to the console: the console session nobody signed in to gives the console to the session */
static DWORD ConnectSessionTo(DWORD session, DWORD target)
{
    REMOTE_CONSOLE_MESSAGE end = {REMOTE_CONSOLE_END};
    BYTE user[SECURITY_MAX_SID_SIZE];
    HANDLE winlogon;
    AGENT *agent;
    NTSTATUS status;
    if (session == target || target != WTSGetActiveConsoleSessionId())
        return ERROR_NOT_SUPPORTED;
    /* TODO: ask a user signed in at the console to make way, as a console sign-in does */
    if (SessionStateUserSid(target, user) || GetLastError() != ERROR_NO_SUCH_LOGON_SESSION)
        return ERROR_ACCESS_DENIED;
    agent = CallerAgent(session);
    if (agent && ClientsOf(agent))
    {
        TakeOver(agent, AGENT_DROP_SUPERSEDED);
        WaitForClientsToLeave(agent);
    }
    if (agent) ReleaseAgent(agent);
    winlogon = OpenWinlogon(target);
    WinlogonCall(target, &end);
    if (winlogon)
    {
        WaitForSingleObject(winlogon, 15000);
        CloseHandle(winlogon);
    }
    status = StopSession(target);
    Log("Console session %lu ended for session %lu: 0x%08lx", target, session, status);
    return AttachSession(session);
}

static void SessionControl(HANDLE pipe, SESSION_CONTROL_MESSAGE *message)
{
    BYTE caller[SECURITY_MAX_SID_SIZE], owner[SECURITY_MAX_SID_SIZE];
    DWORD session = 0;
    BOOL admin = FALSE;
    message->Password[ARRAYSIZE(message->Password) - 1] = 0;
    if (!CallerIdentity(pipe, caller, &admin, &session))
        message->Status = ERROR_ACCESS_DENIED;
    else if (message->Code == SESSION_CONTROL_DISCONNECT)
        message->Status = session == message->Session || admin ? DisconnectSessionOf(message->Session)
                                                               : ERROR_ACCESS_DENIED;
    else if (message->Code == SESSION_CONTROL_CONNECT && !SessionExists(message->Session))
        message->Status = ERROR_FILE_NOT_FOUND;
    else if (message->Code == SESSION_CONTROL_CONNECT && (message->Flags & SESSION_CONTROL_NO_PASSWORD))
        message->Status = RPC_X_NULL_REF_POINTER;
    else if (message->Code == SESSION_CONTROL_CONNECT && !SessionExists(message->Target))
        message->Status = ERROR_FILE_NOT_FOUND;
    else if (message->Code == SESSION_CONTROL_CONNECT && message->Session == message->Target)
        message->Status = ERROR_CTX_WINSTATION_ACCESS_DENIED;
    else if (message->Code == SESSION_CONTROL_CONNECT)
        message->Status = SessionStateUserSid(message->Session, owner) &&
                                  (EqualSid(caller, owner) || (admin && PasswordOf(owner, message->Password)))
                              ? ConnectSessionTo(message->Session, message->Target)
                              : ERROR_ACCESS_DENIED;
    else
        message->Status = ERROR_INVALID_FUNCTION;
    SecureZeroMemory(message->Password, sizeof(message->Password));
}

/* A client that does not send its request or take its reply in time is dropped, so it cannot hold the pipe */
static BOOL ControlTransfer(HANDLE pipe, HANDLE event, BOOL write, void *buffer, DWORD size, DWORD *done)
{
    OVERLAPPED overlapped = {0};
    HANDLE waits[2] = {event, BrokerStopEvent};
    BOOL finished;
    *done = 0;
    overlapped.hEvent = event;
    ResetEvent(event);
    finished = write ? WriteFile(pipe, buffer, size, done, &overlapped) : ReadFile(pipe, buffer, size, done, &overlapped);
    if (!finished && GetLastError() == ERROR_IO_PENDING)
    {
        if (WaitForMultipleObjects(ARRAYSIZE(waits), waits, FALSE, AGENT_TIMEOUT) != WAIT_OBJECT_0) CancelIo(pipe);
        finished = GetOverlappedResult(pipe, &overlapped, done, TRUE);
    }
    return finished;
}

/* Any user may ask; the caller's identity decides what is done */
static DWORD WINAPI SessionControlMain(void *unused)
{
    SECURITY_ATTRIBUTES attributes = {sizeof(attributes), NULL, FALSE};
    SESSION_CONTROL_MESSAGE message;
    HANDLE pipe, event;
    DWORD bytes;
    BYTE rest;
    (void)unused;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;SY)(A;;0x12019b;;;AU)", SDDL_REVISION_1,
                                                              &attributes.lpSecurityDescriptor, NULL))
        return GetLastError();
    pipe = CreateNamedPipeW(SESSION_CONTROL_PIPE, PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE | FILE_FLAG_OVERLAPPED,
                            PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT, 1, sizeof(message),
                            sizeof(message), 0, &attributes);
    LocalFree(attributes.lpSecurityDescriptor);
    if (pipe == INVALID_HANDLE_VALUE)
    {
        Log("Cannot create the session control pipe: %lu", GetLastError());
        return GetLastError();
    }
    event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!event)
    {
        CloseHandle(pipe);
        return GetLastError();
    }
    while (WaitForSingleObject(BrokerStopEvent, 0) == WAIT_TIMEOUT)
    {
        OVERLAPPED overlapped = {0};
        HANDLE waits[2] = {event, BrokerStopEvent};
        overlapped.hEvent = event;
        ResetEvent(event);
        if (!ConnectNamedPipe(pipe, &overlapped))
        {
            if (GetLastError() == ERROR_IO_PENDING)
            {
                if (WaitForMultipleObjects(ARRAYSIZE(waits), waits, FALSE, INFINITE) != WAIT_OBJECT_0) CancelIo(pipe);
                if (!GetOverlappedResult(pipe, &overlapped, &bytes, TRUE)) break;
            }
            else if (GetLastError() == ERROR_NO_DATA)
            {
                DisconnectNamedPipe(pipe);
                continue;
            }
            else if (GetLastError() != ERROR_PIPE_CONNECTED) break;
        }
        if (WaitForSingleObject(BrokerStopEvent, 0) != WAIT_TIMEOUT)
        {
            DisconnectNamedPipe(pipe);
            break;
        }
        if (ControlTransfer(pipe, event, FALSE, &message, sizeof(message), &bytes) && bytes == sizeof(message))
        {
            SessionControl(pipe, &message);
            if (ControlTransfer(pipe, event, TRUE, &message, sizeof(message), &bytes))
                ControlTransfer(pipe, event, FALSE, &rest, sizeof(rest), &bytes);
        }
        SecureZeroMemory(&message, sizeof(message));
        DisconnectNamedPipe(pipe);
    }
    CloseHandle(event);
    CloseHandle(pipe);
    return 0;
}

static SOCKET Listen(void)
{
    struct sockaddr_in6 address = {0};
    DWORD off = 0;
    SOCKET listener = socket(AF_INET6, SOCK_STREAM, IPPROTO_TCP);
    if (listener != INVALID_SOCKET)
    {
        setsockopt(listener, IPPROTO_IPV6, IPV6_V6ONLY, (const char *)&off, sizeof(off));
        address.sin6_family = AF_INET6;
        address.sin6_port = htons(3389);
        if (!bind(listener, (struct sockaddr *)&address, sizeof(address)) && !listen(listener, SOMAXCONN))
            return listener;
        closesocket(listener);
    }
    {
        struct sockaddr_in address4 = {0};
        listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listener == INVALID_SOCKET) return INVALID_SOCKET;
        address4.sin_family = AF_INET;
        address4.sin_port = htons(3389);
        if (!bind(listener, (struct sockaddr *)&address4, sizeof(address4)) && !listen(listener, SOMAXCONN))
            return listener;
        closesocket(listener);
    }
    return INVALID_SOCKET;
}

static DWORD WINAPI BrokerMain(void *unused)
{
    SOCKET listener = INVALID_SOCKET, client;
    WSAEVENT accepted = WSACreateEvent();
    HANDLE waits[2];
    DWORD wait;
    (void)unused;
    waits[0] = BrokerStopEvent;
    waits[1] = accepted;
    for (;;)
    {
        if (!Allowed())
        {
            if (listener != INVALID_SOCKET)
            {
                closesocket(listener);
                listener = INVALID_SOCKET;
                Log("Stopped listening on port 3389");
            }
        }
        else if (listener == INVALID_SOCKET && (listener = Listen()) != INVALID_SOCKET)
        {
            if (WSAEventSelect(listener, accepted, FD_ACCEPT))
            {
                closesocket(listener);
                listener = INVALID_SOCKET;
            }
            else
            {
                Log("Listening on port 3389 with NLA");
            }
        }
        EndSignedOutSessions();
        wait = WaitForMultipleObjects(2, waits, FALSE, 2000);
        if (wait == WAIT_OBJECT_0 || wait == WAIT_FAILED) break;
        if (wait != WAIT_OBJECT_0 + 1 || listener == INVALID_SOCKET) continue;
        WSAResetEvent(accepted);
        while ((client = accept(listener, NULL, NULL)) != INVALID_SOCKET)
        {
            if (!Allowed() || !Accepted(client)) closesocket(client);
        }
    }
    if (listener != INVALID_SOCKET) closesocket(listener);
    WSACloseEvent(accepted);
    return 0;
}

BOOL BrokerStart(BROKER_LOG log, BROKER_START_AGENT start, BROKER_ALLOWED allowed, BROKER_ACCEPTED accepted)
{
    Log = log;
    StartAgent = start;
    Allowed = allowed;
    Accepted = accepted;
    InitializeCriticalSection(&TableLock);
    InitializeCriticalSection(&StartLock);
    BrokerStopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!BrokerStopEvent) return FALSE;
    BrokerThread = CreateThread(NULL, 0, BrokerMain, NULL, 0, NULL);
    SessionManagerThread = CreateThread(NULL, 0, SessionManagerMain, NULL, 0, NULL);
    SessionControlThread = CreateThread(NULL, 0, SessionControlMain, NULL, 0, NULL);
    return BrokerThread != NULL && SessionManagerThread != NULL && SessionControlThread != NULL;
}

void BrokerClose(void)
{
    HANDLE wake;
    if (!BrokerThread) return;
    SetEvent(BrokerStopEvent);
    WaitForSingleObject(BrokerThread, INFINITE);
    CloseHandle(BrokerThread);
    BrokerThread = NULL;
    if (!SessionManagerThread) return;
    wake = CreateFileW(SESSION_MANAGER_PIPE, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (wake != INVALID_HANDLE_VALUE) CloseHandle(wake);
    WaitForSingleObject(SessionManagerThread, INFINITE);
    CloseHandle(SessionManagerThread);
    SessionManagerThread = NULL;
    if (!SessionControlThread) return;
    wake = CreateFileW(SESSION_CONTROL_PIPE, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (wake != INVALID_HANDLE_VALUE) CloseHandle(wake);
    WaitForSingleObject(SessionControlThread, INFINITE);
    CloseHandle(SessionControlThread);
    SessionControlThread = NULL;
}

void BrokerStop(void)
{
    DWORD i;
    BrokerClose();
    EnterCriticalSection(&StartLock);
    EnterCriticalSection(&TableLock);
    for (i = 0; i < MAX_AGENTS; ++i)
    {
        AGENT *agent = Agents[i];
        if (!agent) continue;
        /* The display of a session goes away with this process, so a session left behind could never be shown again */
        Log("Session %lu of %ls ended with the service: 0x%08lx", agent->Session, agent->User,
            StopSession(agent->Session));
        Agents[i] = NULL;
        ReleaseAgent(agent);
    }
    if (Console) ReleaseAgent(Console);
    Console = NULL;
    LeaveCriticalSection(&TableLock);
    LeaveCriticalSection(&StartLock);
}

static HANDLE OpenWinlogon(DWORD session)
{
    PROCESSENTRY32W entry = {sizeof(entry)};
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0), process = NULL;
    DWORD owner;
    BOOL more;
    if (snapshot == INVALID_HANDLE_VALUE) return NULL;
    for (more = Process32FirstW(snapshot, &entry); more && !process; more = Process32NextW(snapshot, &entry))
    {
        if (!_wcsicmp(entry.szExeFile, L"winlogon.exe") && ProcessIdToSessionId(entry.th32ProcessID, &owner) &&
            owner == session)
            process = OpenProcess(SYNCHRONIZE, FALSE, entry.th32ProcessID);
    }
    CloseHandle(snapshot);
    return process;
}

/* The console always has a session: one is started when the console session goes to a client */
static void StartConsoleSession(void)
{
    HANDLE port = NULL, csrss = NULL, initial = NULL;
    NTSTATUS status;
    ULONG session = 0;
    if (ConsoleWinlogon && WaitForSingleObject(ConsoleWinlogon, 0) == WAIT_TIMEOUT) return;
    if (ConsoleWinlogon) CloseHandle(ConsoleWinlogon);
    ConsoleWinlogon = NULL;
    status = SmConnectToSm(NULL, NULL, 0, &port);
    if (NT_SUCCESS(status)) status = SmStartCsr(port, &session, NULL, &csrss, &initial);
    if (port) NtClose(port);
    if (!NT_SUCCESS(status))
    {
        Log("Cannot start a console session: 0x%08lx", status);
        return;
    }
    ConsoleWinlogon = OpenProcess(SYNCHRONIZE, FALSE, HandleToUlong(initial));
    Log("Session %lu started for the console", session);
}

/* A console session shown to a client stays that user's session when the console gets another one */
static BOOL KeepSession(AGENT *agent)
{
    DWORD i;
    for (i = 0; i < MAX_AGENTS; ++i)
    {
        if (Agents[i]) continue;
        if (!SessionStateUserSid(agent->Session, agent->Sid)) return FALSE;
        agent->Winlogon = OpenWinlogon(agent->Session);
        agent->Console = FALSE;
        Agents[i] = agent;
        Log("Session %lu left the console for its client", agent->Session);
        return TRUE;
    }
    return FALSE;
}

void BrokerSetConsoleSession(DWORD session)
{
    AGENT *old = NULL;
    EnterCriticalSection(&TableLock);
    if (session == 0xFFFFFFFF)
    {
        StartConsoleSession();
    }
    else if (session != ConsoleSession)
    {
        old = Console;
        Console = NULL;
        ConsoleSession = session;
        if (ConsoleWinlogon) CloseHandle(ConsoleWinlogon);
        ConsoleWinlogon = NULL;
        if (old && KeepSession(old)) old = NULL;
    }
    LeaveCriticalSection(&TableLock);
    if (!old) return;
    EnterCriticalSection(&old->Lock);
    StopAgentProcess(old);
    LeaveCriticalSection(&old->Lock);
    ReleaseAgent(old);
}

#if DBG
BOOL BrokerKernelDebuggerOn(void)
{
    SYSTEM_KERNEL_DEBUGGER_INFORMATION debugger = {0};
    return NT_SUCCESS(NtQuerySystemInformation(SystemKernelDebuggerInformation, &debugger, sizeof(debugger), NULL)) &&
           debugger.KernelDebuggerEnabled;
}
#endif
