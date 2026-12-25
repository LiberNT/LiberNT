/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests local server activation after the server process ends
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <wine/test.h>
#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <stdio.h>

static const CLSID CLSID_TestLocalServer = { 0x5c1f2a90, 0x6b1e, 0x4d1a, { 0x9e, 0x51, 0x3a, 0x7d, 0x21, 0x40, 0x88, 0x01 } };

static HRESULT WINAPI Factory_QueryInterface(IClassFactory *iface, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IClassFactory))
    {
        *ppv = iface;
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Factory_AddRef(IClassFactory *iface)
{
    return 2;
}

static ULONG WINAPI Factory_Release(IClassFactory *iface)
{
    return 1;
}

static IServerSecurity *CompletedCall;
static LONG Calls;

static void TestCallContext(void)
{
    SECURITY_IMPERSONATION_LEVEL Level;
    IServerSecurity *Security;
    HANDLE Token;
    DWORD Size, Authn, Authz, LevelOfAuthn, Capabilities;
    HRESULT hr;
    BOOL Result;
    LONG Call = InterlockedIncrement(&Calls);

    hr = CoGetCallContext(&IID_IServerSecurity, (void **)&Security);
    ok(hr == S_OK, "Call %ld, CoGetCallContext returned %#lx\n", Call, hr);
    if (FAILED(hr))
        return;

    hr = CoQueryClientBlanket(&Authn, &Authz, NULL, &LevelOfAuthn, NULL, NULL, &Capabilities);
    ok(hr == S_OK, "CoQueryClientBlanket returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(Authn == RPC_C_AUTHN_WINNT, "Authentication service %lu\n", Authn);
        ok(Authz == RPC_C_AUTHZ_NONE, "Authorization service %lu\n", Authz);
        ok(LevelOfAuthn == RPC_C_AUTHN_LEVEL_PKT_PRIVACY, "Authentication level %lu\n", LevelOfAuthn);
        ok(Capabilities == EOAC_NONE, "Capabilities %#lx\n", Capabilities);
    }

    ok(!IServerSecurity_IsImpersonating(Security), "Already impersonating on call %ld\n", Call);
    hr = CoImpersonateClient();
    ok(hr == S_OK, "Call %ld, CoImpersonateClient returned %#lx\n", Call, hr);
    if (SUCCEEDED(hr))
    {
        ok(IServerSecurity_IsImpersonating(Security), "No impersonation on call %ld\n", Call);
        Result = OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &Token);
        ok(Result, "OpenThreadToken failed, error %lu\n", GetLastError());
        if (Result)
        {
            Result = GetTokenInformation(Token, TokenImpersonationLevel, &Level, sizeof(Level), &Size);
            ok(Result, "GetTokenInformation failed, error %lu\n", GetLastError());
            if (Result)
                ok(Level == (Call == 1 ? SecurityIdentification : SecurityImpersonation), "Call %ld, level %u\n", Call, Level);
            CloseHandle(Token);
        }
        hr = CoImpersonateClient();
        ok(hr == S_OK, "Second CoImpersonateClient returned %#lx\n", hr);
        hr = CoRevertToSelf();
        ok(hr == S_OK, "CoRevertToSelf returned %#lx\n", hr);
        ok(!IServerSecurity_IsImpersonating(Security), "Still impersonating on call %ld\n", Call);
        Result = OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &Token);
        ok(!Result && GetLastError() == ERROR_NO_TOKEN, "After revert, token present %d, error %lu\n", Result, GetLastError());
        if (Result)
            CloseHandle(Token);
        hr = CoRevertToSelf();
        ok(hr == S_OK, "Second CoRevertToSelf returned %#lx\n", hr);
    }

    if (InterlockedCompareExchangePointer((void **)&CompletedCall, Security, NULL))
        IServerSecurity_Release(Security);
}

static HRESULT WINAPI Factory_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID riid, void **ppv)
{
    TestCallContext();
    *ppv = NULL;
    return E_NOTIMPL;
}

static HRESULT WINAPI Factory_LockServer(IClassFactory *iface, BOOL lock)
{
    return S_OK;
}

static IClassFactoryVtbl FactoryVtbl =
{
    Factory_QueryInterface,
    Factory_AddRef,
    Factory_Release,
    Factory_CreateInstance,
    Factory_LockServer
};

static IClassFactory Factory = { &FactoryVtbl };

static void RunServer(const char *EventString)
{
    HANDLE Event;
    DWORD Cookie;
    HRESULT hr;

    if (sscanf(EventString, "%p", &Event) != 1)
        return;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoRegisterClassObject(&CLSID_TestLocalServer, (IUnknown *)&Factory, CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &Cookie);
    ok(hr == S_OK, "CoRegisterClassObject failed, hr %#lx\n", hr);
    SetEvent(Event);
    Sleep(INFINITE);
}

START_TEST(localserver)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    STARTUPINFOA StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    char CommandLine[MAX_PATH + 64];
    IClassFactory *ClassFactory;
    HANDLE Event;
    HRESULT hr;
    char **Argv;
    int Argc;

    Argc = winetest_get_mainargs(&Argv);
    if (Argc >= 4 && !strcmp(Argv[2], "server"))
    {
        RunServer(Argv[3]);
        return;
    }

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    Event = CreateEventA(&Attributes, FALSE, FALSE, NULL);
    ok(Event != NULL, "CreateEventA failed with error %lu\n", GetLastError());
    snprintf(CommandLine, sizeof(CommandLine), "\"%s\" localserver server %p", Argv[0], Event);
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        skip("CreateProcessA failed with error %lu\n", GetLastError());
        CloseHandle(Event);
        CoUninitialize();
        return;
    }
    ok(WaitForSingleObject(Event, 10000) == WAIT_OBJECT_0, "The server did not register its class\n");

    hr = CoGetClassObject(&CLSID_TestLocalServer, CLSCTX_LOCAL_SERVER, NULL, &IID_IClassFactory, (void **)&ClassFactory);
    ok(hr == S_OK, "CoGetClassObject from the running server failed, hr %#lx\n", hr);
    if (SUCCEEDED(hr))
        IClassFactory_Release(ClassFactory);

    TerminateProcess(ProcessInfo.hProcess, 1);
    ok(WaitForSingleObject(ProcessInfo.hProcess, 10000) == WAIT_OBJECT_0, "The server did not end\n");

    ClassFactory = (IClassFactory *)(ULONG_PTR)0xdeadbeef;
    hr = CoGetClassObject(&CLSID_TestLocalServer, CLSCTX_LOCAL_SERVER, NULL, &IID_IClassFactory, (void **)&ClassFactory);
    ok(hr == REGDB_E_CLASSNOTREG, "CoGetClassObject after the server ended returned %#lx\n", hr);
    ok(ClassFactory == NULL, "ClassFactory is %p\n", ClassFactory);

    CloseHandle(ProcessInfo.hProcess);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(Event);
    CoUninitialize();
}

static void RunClient(void)
{
    IClassFactory *ClassFactory;
    IUnknown *Object;
    HRESULT hr;

    hr = CoGetClassObject(&CLSID_TestLocalServer, CLSCTX_LOCAL_SERVER, NULL, &IID_IClassFactory, (void **)&ClassFactory);
    ok(hr == S_OK, "CoGetClassObject returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    hr = IClassFactory_CreateInstance(ClassFactory, NULL, &IID_IUnknown, (void **)&Object);
    ok(hr == E_NOTIMPL, "First CreateInstance returned %#lx\n", hr);
    hr = CoSetProxyBlanket((IUnknown *)ClassFactory, RPC_C_AUTHN_DEFAULT, RPC_C_AUTHZ_DEFAULT, COLE_DEFAULT_PRINCIPAL, RPC_C_AUTHN_LEVEL_DEFAULT, RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_DEFAULT);
    ok(hr == S_OK, "CoSetProxyBlanket returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IClassFactory_CreateInstance(ClassFactory, NULL, &IID_IUnknown, (void **)&Object);
        ok(hr == E_NOTIMPL, "Second CreateInstance returned %#lx\n", hr);
    }
    IClassFactory_Release(ClassFactory);
}

START_TEST(ServerSecurity)
{
    STARTUPINFOA StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    char CommandLine[MAX_PATH + 64];
    IServerSecurity *Security;
    DWORD Cookie, Code;
    HRESULT hr;
    BOOL Result;
    LONG Count;
    char **Argv;
    int Argc;

    Argc = winetest_get_mainargs(&Argv);
    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = CoInitializeSecurity(NULL, -1, NULL, NULL, RPC_C_AUTHN_LEVEL_DEFAULT, RPC_C_IMP_LEVEL_IDENTIFY, NULL, EOAC_NONE, NULL);
    ok(hr == S_OK, "CoInitializeSecurity returned %#lx\n", hr);
    if (FAILED(hr))
        goto Done;
    if (Argc >= 3 && !strcmp(Argv[2], "client"))
    {
        RunClient();
        goto Done;
    }

    hr = CoRegisterClassObject(&CLSID_TestLocalServer, (IUnknown *)&Factory, CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &Cookie);
    ok(hr == S_OK, "CoRegisterClassObject returned %#lx\n", hr);
    if (FAILED(hr))
        goto Done;

    snprintf(CommandLine, sizeof(CommandLine), "\"%s\" ServerSecurity client", Argv[0]);
    Result = CreateProcessA(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo);
    ok(Result, "CreateProcessA failed, error %lu\n", GetLastError());
    if (Result)
    {
        Code = WaitForSingleObject(ProcessInfo.hProcess, 10000);
        ok(Code == WAIT_OBJECT_0, "Client wait returned %#lx\n", Code);
        if (Code != WAIT_OBJECT_0)
            TerminateProcess(ProcessInfo.hProcess, 1);
        else
        {
            Result = GetExitCodeProcess(ProcessInfo.hProcess, &Code);
            ok(Result && !Code, "Client exit code %#lx, error %lu\n", Code, GetLastError());
        }
        CloseHandle(ProcessInfo.hThread);
        CloseHandle(ProcessInfo.hProcess);
    }
    CoRevokeClassObject(Cookie);
    Count = InterlockedCompareExchange(&Calls, 0, 0);
    ok(Count == 2, "Got %ld calls\n", Count);
    Security = InterlockedExchangePointer((void **)&CompletedCall, NULL);
    if (Security)
    {
        hr = IServerSecurity_ImpersonateClient(Security);
        ok(hr == RPC_E_CALL_COMPLETE, "Impersonation after return gave %#lx\n", hr);
        if (SUCCEEDED(hr))
            IServerSecurity_RevertToSelf(Security);
        IServerSecurity_Release(Security);
    }
Done:
    CoUninitialize();
}
