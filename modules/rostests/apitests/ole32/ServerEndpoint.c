/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the local RPC endpoint a process gets for its COM objects
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <wine/test.h>
#include <objbase.h>
#include <rpc.h>

static const CLSID TestClass = { 0x5d0b7c1e, 0x3f52, 0x4a0c, { 0x9b, 0x1d, 0x60, 0x2e, 0x8c, 0x47, 0xa1, 0x35 } };

static HRESULT WINAPI Factory_QueryInterface(IClassFactory *This, REFIID Iid, void **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IClassFactory))
    {
        *Object = This;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Factory_AddRef(IClassFactory *This)
{
    return 2;
}

static ULONG WINAPI Factory_Release(IClassFactory *This)
{
    return 1;
}

static HRESULT WINAPI Factory_CreateInstance(IClassFactory *This, IUnknown *Outer, REFIID Iid, void **Object)
{
    *Object = NULL;
    return E_NOTIMPL;
}

static HRESULT WINAPI Factory_LockServer(IClassFactory *This, BOOL Lock)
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

static void TestEndpoint(RPC_BINDING_HANDLE Server)
{
    RPC_BINDING_HANDLE Client;
    RPC_WSTR String, Protseq, Endpoint;
    RPC_STATUS Status;

    Status = RpcBindingToStringBindingW(Server, &String);
    ok(Status == RPC_S_OK, "RpcBindingToStringBinding returned %ld\n", Status);
    if (Status != RPC_S_OK) return;
    Status = RpcStringBindingParseW(String, NULL, &Protseq, NULL, &Endpoint, NULL);
    ok(Status == RPC_S_OK, "RpcStringBindingParse returned %ld\n", Status);
    if (Status == RPC_S_OK)
    {
        ok(!wcscmp(Protseq, L"ncalrpc"), "Unexpected protocol in %ls\n", String);
        ok(!wcsncmp(Endpoint, L"OLE", 3), "Unexpected endpoint name in %ls\n", String);
        ok(!wcschr(Endpoint, L'\\'), "Path separator in %ls\n", String);
        RpcStringFreeW(&Protseq);
        RpcStringFreeW(&Endpoint);
    }

    Status = RpcBindingFromStringBindingW(String, &Client);
    ok(Status == RPC_S_OK, "RpcBindingFromStringBinding returned %ld for %ls\n", Status, String);
    if (Status == RPC_S_OK)
    {
        Status = RpcMgmtIsServerListening(Client);
        ok(Status == RPC_S_NOT_LISTENING, "RpcMgmtIsServerListening returned %ld for %ls\n", Status, String);
        RpcBindingFree(&Client);
    }
    RpcStringFreeW(&String);
}

START_TEST(ServerEndpoint)
{
    RPC_BINDING_VECTOR *Bindings;
    RPC_STATUS Status;
    DWORD Cookie;
    HRESULT hr;
    ULONG i;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%lx\n", hr);
    hr = CoRegisterClassObject(&TestClass, (IUnknown *)&Factory, CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &Cookie);
    ok(hr == S_OK, "CoRegisterClassObject returned 0x%lx\n", hr);
    if (hr == S_OK)
    {
        Status = RpcServerInqBindings(&Bindings);
        ok(Status == RPC_S_OK, "RpcServerInqBindings returned %ld\n", Status);
        if (Status == RPC_S_OK)
        {
            ok(Bindings->Count == 1, "Got %lu bindings\n", Bindings->Count);
            for (i = 0; i < Bindings->Count; i++)
                TestEndpoint(Bindings->BindingH[i]);
            RpcBindingVectorFree(&Bindings);
        }
        hr = CoRevokeClassObject(Cookie);
        ok(hr == S_OK, "CoRevokeClassObject returned 0x%lx\n", hr);
    }
    CoUninitialize();
}
