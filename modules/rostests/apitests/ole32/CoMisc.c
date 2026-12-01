/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test CoAllowUnmarshalerCLSID, CoInvalidateRemoteMachineBindings, CoQueryAuthenticationServices and CoDisconnectContext
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>

typedef HRESULT (WINAPI *PFN_ALLOW_UNMARSHALER)(REFCLSID);

static const CLSID CLSID_TestUnmarshaler = { 0x6b0c5c2e, 0x1d6f, 0x4d4a, { 0x9e, 0x51, 0x3f, 0x0e, 0x2a, 0x77, 0x1c, 0x42 } };

typedef struct _TEST_OBJECT
{
    IUnknown IUnknown_iface;
    LONG Ref;
} TEST_OBJECT;

static HRESULT WINAPI
Object_QueryInterface(IUnknown *iface, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUnknown))
    {
        *ppv = iface;
        IUnknown_AddRef(iface);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Object_AddRef(IUnknown *iface) { return InterlockedIncrement(&CONTAINING_RECORD(iface, TEST_OBJECT, IUnknown_iface)->Ref); }
static ULONG WINAPI Object_Release(IUnknown *iface) { return InterlockedDecrement(&CONTAINING_RECORD(iface, TEST_OBJECT, IUnknown_iface)->Ref); }
static IUnknownVtbl ObjectVtbl = { Object_QueryInterface, Object_AddRef, Object_Release };

static void
TestDisconnectContext(void)
{
    TEST_OBJECT Object = { { &ObjectVtbl }, 1 };
    IStream *Stream = NULL;
    IUnknown *Unmarshaled = NULL;
    LARGE_INTEGER Zero = { { 0 } };
    HRESULT hr;

    hr = CoDisconnectContext(INFINITE);
    ok(hr == RPC_E_NO_CONTEXT, "uninitialized: CoDisconnectContext returned 0x%lx\n", hr);

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(CreateStreamOnHGlobal(NULL, TRUE, &Stream) == S_OK, "CreateStreamOnHGlobal failed\n");
    hr = CoMarshalInterface(Stream, &IID_IUnknown, &Object.IUnknown_iface, MSHCTX_INPROC, NULL, MSHLFLAGS_TABLESTRONG);
    ok(hr == S_OK, "CoMarshalInterface returned 0x%lx\n", hr);
    ok(Object.Ref > 1, "the stub holds no reference: %ld\n", Object.Ref);

    hr = CoDisconnectContext(INFINITE);
    ok(hr == CO_E_NOT_SUPPORTED, "CoDisconnectContext in the default context returned 0x%lx\n", hr);
    ok(Object.Ref > 1, "the default context was disconnected: %ld references\n", Object.Ref);

    IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    hr = CoUnmarshalInterface(Stream, &IID_IUnknown, (void **)&Unmarshaled);
    ok(hr == S_OK, "unmarshaling an object of the default context returned 0x%lx\n", hr);
    if (Unmarshaled)
        IUnknown_Release(Unmarshaled);
    IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    CoReleaseMarshalData(Stream);
    IStream_Release(Stream);

    hr = CoDisconnectContext(INFINITE);
    ok(hr == CO_E_NOT_SUPPORTED, "CoDisconnectContext with nothing exported returned 0x%lx\n", hr);
    CoUninitialize();
}

START_TEST(CoMisc)
{
    SOLE_AUTHENTICATION_SERVICE *Services = (SOLE_AUTHENTICATION_SERVICE *)0xdeadbeef;
    DWORD Count = 0xdeadbeef, i;
    PFN_ALLOW_UNMARSHALER pAllow;
    HRESULT hr;

    pAllow = (PFN_ALLOW_UNMARSHALER)GetProcAddress(LoadLibraryW(L"combase.dll"), "CoAllowUnmarshalerCLSID");
    ok(pAllow != NULL, "combase does not export CoAllowUnmarshalerCLSID\n");
    if (pAllow)
    {
        hr = pAllow(&CLSID_TestUnmarshaler);
        ok(hr == CO_E_NOTINITIALIZED, "CoAllowUnmarshalerCLSID before CoInitializeEx returned 0x%lx\n", hr);
        CoInitializeEx(NULL, COINIT_MULTITHREADED);
        hr = pAllow(&CLSID_TestUnmarshaler);
        ok(hr == E_FAIL, "CoAllowUnmarshalerCLSID returned 0x%lx\n", hr);
        hr = pAllow(NULL);
        trace("CoAllowUnmarshalerCLSID(NULL) returned 0x%lx\n", hr);
        CoUninitialize();
    }

    hr = CoInvalidateRemoteMachineBindings(L"LiberNTNoSuchMachine");
    ok(hr == CO_S_MACHINENAMENOTFOUND, "unknown machine: 0x%lx\n", hr);

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoQueryAuthenticationServices(&Count, &Services);
    ok(hr == S_OK, "CoQueryAuthenticationServices returned 0x%lx\n", hr);
    if (hr == S_OK)
    {
        trace("%lu authentication services\n", Count);
        ok(Count == 0 || Services != NULL, "count %lu with no list\n", Count);
        for (i = 0; i < Count; i++)
            trace("service %lu: authn %lu authz %lu\n", i, Services[i].dwAuthnSvc, Services[i].dwAuthzSvc);
        CoTaskMemFree(Services);
    }
    CoUninitialize();

    TestDisconnectContext();
}
