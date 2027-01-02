/*
 * PROJECT:     LiberNT AppX Deployment Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RPC interface of the service
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxsvc.h"
#include <appxsvc_s.h>
#define NTOS_MODE_USER
#include <ndk/rtlfuncs.h>

#define APPX_PATH_LIMIT 32767
/* RPC has 500 threads for the calls of all users, and a call can wait here for a file for as long as its user wants */
/* FIXME: only calls that this service still works on count, not the time they spend in RPC */
#define APPX_USER_CALL_LIMIT 100

typedef struct _CALL
{
    LIST_ENTRY Entry;
    HANDLE Token;
    WCHAR Sid[APPX_INDEX_NAME_SIZE];
} CALL, *PCALL;

static LIST_ENTRY Calls = { &Calls, &Calls };
static SRWLOCK CallsLock = SRWLOCK_INIT;

void __RPC_FAR * __RPC_USER
midl_user_allocate(SIZE_T Length)
{
    return HeapAlloc(GetProcessHeap(), 0, Length);
}

void __RPC_USER
midl_user_free(void __RPC_FAR *Pointer)
{
    HeapFree(GetProcessHeap(), 0, Pointer);
}

/* The user is the one the connection was made as; nothing in a request can name another */
static
HRESULT
OpenCallerToken(
    _In_ handle_t Binding,
    _Out_ PHANDLE Token)
{
    SECURITY_IMPERSONATION_LEVEL Level;
    DWORD Size, AppContainer = 1;
    RPC_STATUS Status;
    HRESULT hr = S_OK;

    *Token = NULL;
    Status = RpcImpersonateClient(Binding);
    if (Status != RPC_S_OK)
        return HRESULT_FROM_WIN32(Status);
    if (!OpenThreadToken(GetCurrentThread(), TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_IMPERSONATE, TRUE, Token))
    {
        *Token = NULL;
        hr = HRESULT_FROM_WIN32(GetLastError());
    }
    Status = RpcRevertToSelf();
    if (Status != RPC_S_OK)
        TerminateProcess(GetCurrentProcess(), Status);
    if (FAILED(hr))
        return hr;

    if (!GetTokenInformation(*Token, TokenImpersonationLevel, &Level, sizeof(Level), &Size) ||
        Level < SecurityImpersonation ||
        !GetTokenInformation(*Token, TokenIsAppContainer, &AppContainer, sizeof(AppContainer), &Size) || AppContainer)
    {
        CloseHandle(*Token);
        *Token = NULL;
        return E_ACCESSDENIED;
    }
    return S_OK;
}

static
HRESULT
EnterCall(
    _In_ handle_t Binding,
    _Out_ PCALL Call)
{
    PLIST_ENTRY Entry;
    ULONG Count = 0;
    HRESULT hr;

    hr = OpenCallerToken(Binding, &Call->Token);
    if (FAILED(hr))
        return hr;
    hr = HRESULT_FROM_WIN32(AppxReadCallerSid(Call->Token, Call->Sid));
    if (SUCCEEDED(hr))
    {
        AcquireSRWLockExclusive(&CallsLock);
        for (Entry = Calls.Flink; Entry != &Calls; Entry = Entry->Flink)
            Count += !wcscmp(CONTAINING_RECORD(Entry, CALL, Entry)->Sid, Call->Sid);
        if (Count < APPX_USER_CALL_LIMIT)
            InsertTailList(&Calls, &Call->Entry);
        else
            hr = HRESULT_FROM_WIN32(RPC_S_SERVER_TOO_BUSY);
        ReleaseSRWLockExclusive(&CallsLock);
    }
    if (FAILED(hr))
        CloseHandle(Call->Token);
    return hr;
}

static
VOID
LeaveCall(
    _In_ PCALL Call)
{
    AcquireSRWLockExclusive(&CallsLock);
    RemoveEntryList(&Call->Entry);
    ReleaseSRWLockExclusive(&CallsLock);
    CloseHandle(Call->Token);
}

HRESULT
__stdcall
AppxRpcRegister(
    handle_t Binding,
    const WCHAR *ManifestPath,
    DWORD Options,
    HRESULT *Detail,
    WCHAR **Text)
{
    HRESULT hr;
    CALL Call;

    *Text = NULL;
    hr = wcslen(ManifestPath) > APPX_PATH_LIMIT ? E_INVALIDARG : EnterCall(Binding, &Call);
    *Detail = hr;
    if (FAILED(hr))
        return hr;
    hr = AppxDeployRegister(Call.Token, ManifestPath, Options, Detail, Text);
    LeaveCall(&Call);
    return hr;
}

HRESULT
__stdcall
AppxRpcAdd(
    handle_t Binding,
    const WCHAR *PackagePath,
    DWORD Options,
    HRESULT *Detail,
    WCHAR **Text)
{
    HRESULT hr;
    CALL Call;

    *Text = NULL;
    hr = wcslen(PackagePath) > APPX_PATH_LIMIT ? E_INVALIDARG : EnterCall(Binding, &Call);
    *Detail = hr;
    if (FAILED(hr))
        return hr;
    hr = AppxDeployAdd(Call.Token, PackagePath, Options, Detail, Text);
    LeaveCall(&Call);
    return hr;
}

HRESULT
__stdcall
AppxRpcRemove(
    handle_t Binding,
    const WCHAR *FullName,
    DWORD Options,
    HRESULT *Detail,
    WCHAR **Text)
{
    HRESULT hr;
    CALL Call;

    *Text = NULL;
    hr = EnterCall(Binding, &Call);
    *Detail = hr;
    if (FAILED(hr))
        return hr;
    hr = AppxDeployRemove(Call.Token, FullName, Options, Detail, Text);
    LeaveCall(&Call);
    return hr;
}

HRESULT
__stdcall
AppxRpcLaunch(
    handle_t Binding,
    const WCHAR *ApplicationUserModelId,
    const WCHAR *Arguments,
    const WCHAR *Directory,
    DWORD *ProcessId)
{
    HRESULT hr;
    CALL Call;

    *ProcessId = 0;
    hr = EnterCall(Binding, &Call);
    if (FAILED(hr))
        return hr;
    hr = AppxLaunch(Call.Token, ApplicationUserModelId, Arguments, Directory, ProcessId);
    LeaveCall(&Call);
    return hr;
}

static
HRESULT
OpenCallerProcess(
    _In_ handle_t Binding,
    _In_ LONGLONG ProcessCreated,
    _Out_ PHANDLE Process)
{
    FILETIME Created, Exited, Kernel, User;
    RPC_STATUS Status;
    HRESULT hr = S_OK;

    Status = I_RpcOpenClientProcess(Binding, PROCESS_DUP_HANDLE | PROCESS_QUERY_LIMITED_INFORMATION, Process);
    if (Status != RPC_S_OK)
        return HRESULT_FROM_WIN32(Status);
    if (!GetProcessTimes(*Process, &Created, &Exited, &Kernel, &User))
        hr = LastErrorResult();
    else if (Created.dwLowDateTime != (DWORD)ProcessCreated || Created.dwHighDateTime != (DWORD)(ProcessCreated >> 32))
        hr = E_ACCESSDENIED;
    if (FAILED(hr))
        CloseHandle(*Process);
    return hr;
}

HRESULT
__stdcall
AppxRpcOpenToken(
    handle_t Binding,
    const WCHAR *Family,
    const WCHAR *ApplicationUserModelId,
    const WCHAR *Program,
    hyper ProcessCreated,
    DWORD *Token)
{
    HANDLE NewToken, Process, Remote;
    HRESULT hr;
    CALL Call;

    *Token = 0;
    hr = EnterCall(Binding, &Call);
    if (FAILED(hr))
        return hr;
    hr = AppxOpenApplicationToken(Call.Token, Family, ApplicationUserModelId, Program, &NewToken);
    LeaveCall(&Call);
    if (FAILED(hr))
        return hr;

    hr = OpenCallerProcess(Binding, ProcessCreated, &Process);
    if (SUCCEEDED(hr))
    {
        if (DuplicateHandle(GetCurrentProcess(), NewToken, Process, &Remote,
                            TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY, FALSE, 0))
        {
            *Token = HandleToULong(Remote);
        }
        else
        {
            hr = LastErrorResult();
        }
        CloseHandle(Process);
    }
    CloseHandle(NewToken);
    return hr;
}

DWORD
AppxStartRpcServer(VOID)
{
    RPC_STATUS Status;

    Status = RpcServerUseProtseqEpW((RPC_WSTR)L"ncalrpc", RPC_C_PROTSEQ_MAX_REQS_DEFAULT, (RPC_WSTR)L"AppXSvc", NULL);
    if (Status != RPC_S_OK && Status != RPC_S_DUPLICATE_ENDPOINT)
        return Status;
    Status = RpcServerRegisterIfEx(IAppxDeployment_v1_0_s_ifspec, NULL, NULL, RPC_IF_ALLOW_LOCAL_ONLY,
                                   RPC_C_LISTEN_MAX_CALLS_DEFAULT, NULL);
    if (Status != RPC_S_OK)
        return Status;
    Status = RpcServerListen(1, RPC_C_LISTEN_MAX_CALLS_DEFAULT, TRUE);
    if (Status == RPC_S_ALREADY_LISTENING)
        Status = RPC_S_OK;
    if (Status != RPC_S_OK)
        RpcServerUnregisterIf(IAppxDeployment_v1_0_s_ifspec, NULL, TRUE);
    return Status;
}

VOID
AppxStopRpcServer(VOID)
{
    RpcServerUnregisterIf(IAppxDeployment_v1_0_s_ifspec, NULL, TRUE);
}
