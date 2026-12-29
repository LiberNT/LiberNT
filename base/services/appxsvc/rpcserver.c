/*
 * PROJECT:     LiberNT AppX Deployment Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RPC interface of the service
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxsvc.h"
#include <appxsvc_s.h>

#define APPX_PATH_LIMIT 32767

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

HRESULT
__stdcall
AppxRpcRegister(
    handle_t Binding,
    const WCHAR *ManifestPath,
    DWORD Options,
    HRESULT *Detail,
    WCHAR **Text)
{
    HANDLE Token;
    HRESULT hr;

    *Text = NULL;
    hr = wcslen(ManifestPath) > APPX_PATH_LIMIT ? E_INVALIDARG : OpenCallerToken(Binding, &Token);
    *Detail = hr;
    if (FAILED(hr))
        return hr;
    hr = AppxDeployRegister(Token, ManifestPath, Options, Detail, Text);
    CloseHandle(Token);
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
    HANDLE Token;
    HRESULT hr;

    *Text = NULL;
    hr = wcslen(PackagePath) > APPX_PATH_LIMIT ? E_INVALIDARG : OpenCallerToken(Binding, &Token);
    *Detail = hr;
    if (FAILED(hr))
        return hr;
    hr = AppxDeployAdd(Token, PackagePath, Options, Detail, Text);
    CloseHandle(Token);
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
    HANDLE Token;
    HRESULT hr;

    *Text = NULL;
    hr = OpenCallerToken(Binding, &Token);
    *Detail = hr;
    if (FAILED(hr))
        return hr;
    hr = AppxDeployRemove(Token, FullName, Options, Detail, Text);
    CloseHandle(Token);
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
    HANDLE Token;
    HRESULT hr;

    *ProcessId = 0;
    hr = OpenCallerToken(Binding, &Token);
    if (FAILED(hr))
        return hr;
    hr = AppxLaunch(Token, ApplicationUserModelId, Arguments, Directory, ProcessId);
    CloseHandle(Token);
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
    HANDLE CallerToken, NewToken, Process, Remote;
    HRESULT hr;

    *Token = 0;
    hr = OpenCallerToken(Binding, &CallerToken);
    if (FAILED(hr))
        return hr;
    hr = AppxOpenApplicationToken(CallerToken, Family, ApplicationUserModelId, Program, &NewToken);
    CloseHandle(CallerToken);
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
