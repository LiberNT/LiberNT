/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the stubless client and proxy forwarding thunks of combase
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>
#include <rpcproxy.h>
#include <stdio.h>
#include <initguid.h>
#include "stubless_p.h"

extern CStdPSFactoryBuffer gPFactory;
extern const ProxyFileInfo *aProxyFileList;

typedef int (STDMETHODCALLTYPE *SQUARE_FN)(void *, int);
typedef int (STDMETHODCALLTYPE *ADD3_FN)(void *, int, int, int);

static HMODULE Combase;
static HANDLE ReadyEvent, StopEvent;
static IStream *MarshalStream;

static HRESULT STDMETHODCALLTYPE Test_QueryInterface(ITestStubless *iface, REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IPersist) || IsEqualIID(riid, &IID_ITestStubless))
    {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE Test_AddRef(ITestStubless *iface)
{
    return 2;
}

static ULONG STDMETHODCALLTYPE Test_Release(ITestStubless *iface)
{
    return 1;
}

static HRESULT STDMETHODCALLTYPE Test_GetClassID(ITestStubless *iface, CLSID *clsid)
{
    *clsid = CLSID_TestStublessPS;
    return S_OK;
}

static int STDMETHODCALLTYPE Test_Square(ITestStubless *iface, int x)
{
    return x * x;
}

static int STDMETHODCALLTYPE Test_Add3(ITestStubless *iface, int a, int b, int c)
{
    return a * 100 + b * 10 + c;
}

static HRESULT STDMETHODCALLTYPE Test_Next(ITestStubless *iface, ULONG Count, IUnknown **Objects, ULONG *Fetched)
{
    Objects[0] = (IUnknown *)iface;
    *Fetched = 1;
    return S_FALSE;
}

static HRESULT STDMETHODCALLTYPE Test_Fill(ITestStubless *iface, ULONG Count, ULONG *Values, ULONG *Filled)
{
    Values[0] = 5;
    Values[1] = 6;
    *Filled = 2;
    return S_FALSE;
}

static ITestStublessVtbl TestVtbl =
{
    Test_QueryInterface, Test_AddRef, Test_Release, Test_GetClassID, Test_Square, Test_Add3, Test_Next, Test_Fill
};

static ITestStubless TestObject = { &TestVtbl };

static
HRESULT
RegisterProxy(
    _Out_ DWORD *Cookie)
{
    IPSFactoryBuffer *Factory;
    HRESULT hr;

    hr = NdrDllGetClassObject(&CLSID_TestStublessPS, &IID_IPSFactoryBuffer, (void **)&Factory, &aProxyFileList,
                              &CLSID_TestStublessPS, &gPFactory);
    if (FAILED(hr))
        return hr;
    hr = CoRegisterClassObject(&CLSID_TestStublessPS, (IUnknown *)Factory, CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE,
                               Cookie);
    IPSFactoryBuffer_Release(Factory);
    if (FAILED(hr))
        return hr;
    return CoRegisterPSClsid(&IID_ITestStubless, &CLSID_TestStublessPS);
}

static DWORD WINAPI ServerThread(void *Parameter)
{
    DWORD Cookie = 0, Index;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    hr = RegisterProxy(&Cookie);
    ok(hr == S_OK, "server proxy registration: %lx\n", hr);
    hr = CoMarshalInterThreadInterfaceInStream(&IID_ITestStubless, (IUnknown *)&TestObject, &MarshalStream);
    ok(hr == S_OK, "marshal: %lx\n", hr);
    SetEvent(ReadyEvent);
    CoWaitForMultipleHandles(0, 10000, 1, &StopEvent, &Index);
    if (Cookie)
        CoRevokeClassObject(Cookie);
    CoUninitialize();
    return 0;
}

static
VOID
TestCountedArrays(
    _In_ ITestStubless *Proxy)
{
    IUnknown *Objects[3];
    ULONG Values[3], Count;
    HRESULT hr;

    memset(Objects, 0xCC, sizeof(Objects));
    Objects[0] = NULL;
    Count = 9;
    hr = ITestStubless_Next(Proxy, RTL_NUMBER_OF(Objects), Objects, &Count);
    ok(hr == S_FALSE && Count == 1, "Next returned %lx and %lu objects\n", hr, Count);
    ok(Objects[0] && !Objects[1] && !Objects[2], "Next: %p, %p, %p\n", Objects[0], Objects[1], Objects[2]);
    if (hr == S_FALSE && Count == 1 && Objects[0])
        IUnknown_Release(Objects[0]);

    memset(Values, 0xCC, sizeof(Values));
    Count = 9;
    hr = ITestStubless_Fill(Proxy, RTL_NUMBER_OF(Values), Values, &Count);
    ok(hr == S_FALSE && Count == 2, "Fill returned %lx and %lu values\n", hr, Count);
    ok(Values[0] == 5 && Values[1] == 6 && Values[2] == 0, "Fill: %lx, %lx, %lx\n", Values[0], Values[1], Values[2]);

    memset(Objects, 0xCC, sizeof(Objects));
    hr = ITestStubless_Next(Proxy, RTL_NUMBER_OF(Objects), Objects, NULL);
    ok(hr == HRESULT_FROM_WIN32(RPC_X_NULL_REF_POINTER), "Next without a count returned %lx\n", hr);
    ok(!Objects[0] && !Objects[1] && !Objects[2], "Next without a count: %p, %p, %p\n", Objects[0], Objects[1],
       Objects[2]);

    memset(Values, 0xCC, sizeof(Values));
    hr = ITestStubless_Fill(Proxy, RTL_NUMBER_OF(Values), Values, NULL);
    ok(hr == HRESULT_FROM_WIN32(RPC_X_NULL_REF_POINTER), "Fill without a count returned %lx\n", hr);
    ok(!Values[0] && !Values[1] && !Values[2], "Fill without a count: %lx, %lx, %lx\n", Values[0], Values[1],
       Values[2]);

    Count = 9;
    hr = ITestStubless_Next(Proxy, RTL_NUMBER_OF(Objects), NULL, &Count);
    ok(hr == HRESULT_FROM_WIN32(RPC_X_NULL_REF_POINTER), "Next without an array returned %lx\n", hr);
    ok(Count == 0, "Next without an array: count %lu\n", Count);
}

static
VOID
TestStublessClients(VOID)
{
    ITestStubless *Proxy = NULL;
    HANDLE Thread;
    DWORD Cookie = 0;
    SQUARE_FN Square4;
    ADD3_FN Add5;
    void **Vtbl;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = RegisterProxy(&Cookie);
    ok(hr == S_OK, "client proxy registration: %lx\n", hr);
    ReadyEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    StopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    MarshalStream = NULL;
    Thread = CreateThread(NULL, 0, ServerThread, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed, error %lu\n", GetLastError());
    if (Thread)
        ok(WaitForSingleObject(ReadyEvent, INFINITE) == WAIT_OBJECT_0, "the server thread did not start\n");
    if (MarshalStream)
    {
        hr = CoGetInterfaceAndReleaseStream(MarshalStream, &IID_ITestStubless, (void **)&Proxy);
        ok(hr == S_OK, "unmarshal: %lx\n", hr);
    }
    if (Proxy)
    {
        ok(Proxy != &TestObject, "no proxy\n");
        ok(ITestStubless_Square(Proxy, 3) == 9, "Square through the proxy\n");
        ok(ITestStubless_Add3(Proxy, 1, 2, 3) == 123, "Add3 through the proxy\n");

        Square4 = (SQUARE_FN)GetProcAddress(Combase, "ObjectStublessClient4");
        Add5 = (ADD3_FN)GetProcAddress(Combase, "ObjectStublessClient5");
        ok(Square4 != NULL && Add5 != NULL, "missing stubless client thunks\n");
        if (Square4 && Add5)
        {
            ok(Square4(Proxy, 7) == 49, "ObjectStublessClient4\n");
            ok(Add5(Proxy, 4, 5, 6) == 456, "ObjectStublessClient5\n");
        }
        Vtbl = *(void ***)Proxy;
        ok(Vtbl[4] == (void *)Square4 && Vtbl[5] == (void *)Add5, "the proxy does not use the combase thunks\n");
        TestCountedArrays(Proxy);
        ITestStubless_Release(Proxy);
    }
    SetEvent(StopEvent);
    if (Thread)
    {
        ok(WaitForSingleObject(Thread, INFINITE) == WAIT_OBJECT_0, "the server thread did not stop\n");
        CloseHandle(Thread);
    }
    CloseHandle(ReadyEvent);
    CloseHandle(StopEvent);
    if (Cookie)
        CoRevokeClassObject(Cookie);
    CoUninitialize();
}

typedef struct _FORWARD_TARGET
{
    void **Vtbl;
    int Id;
} FORWARD_TARGET;

static void *SeenThis;

#define TARGET_METHOD(n) \
    static int STDMETHODCALLTYPE Target##n(void *This, int a, int b) \
    { \
        SeenThis = This; \
        return n * 1000 + a * 10 + b; \
    }

TARGET_METHOD(3) TARGET_METHOD(4) TARGET_METHOD(10) TARGET_METHOD(31) TARGET_METHOD(32)

static
VOID
TestForwardingFunctions(VOID)
{
    static const ULONG Methods[] = { 3, 4, 10, 31, 32 };
    void *Slots[33] = { 0 };
    FORWARD_TARGET Target = { Slots, 42 };
    struct
    {
        void *Unused[4];
        FORWARD_TARGET *Target;
    } Forwarder = { { 0 }, &Target };
    char Name[64];
    ULONG Index;

    Slots[3] = (void *)Target3;
    Slots[4] = (void *)Target4;
    Slots[10] = (void *)Target10;
    Slots[31] = (void *)Target31;
    Slots[32] = (void *)Target32;
    for (Index = 0; Index < RTL_NUMBER_OF(Methods); Index++)
    {
        int (STDMETHODCALLTYPE *Forward)(void *, int, int);

        sprintf(Name, "NdrProxyForwardingFunction%lu", Methods[Index]);
        Forward = (void *)GetProcAddress(Combase, Name);
        ok(Forward != NULL, "%s is missing\n", Name);
        if (!Forward)
            continue;
        SeenThis = NULL;
        ok(Forward(&Forwarder, 7, 8) == (int)(Methods[Index] * 1000 + 78), "%s: wrong result\n", Name);
        ok(SeenThis == &Target, "%s: called with %p\n", Name, SeenThis);
    }
}

static LONG (RPC_ENTRY *StubCall3)(void *, void *, PRPC_MESSAGE, DWORD *);
static LONG Calls;

static void __RPC_STUB Dispatch3(IRpcStubBuffer *Stub, IRpcChannelBuffer *Channel, PRPC_MESSAGE Message, DWORD *Phase)
{
    InterlockedIncrement(&Calls);
    StubCall3(Stub, Channel, Message, Phase);
}

START_TEST(NdrStubCall3)
{
    static RPC_SYNTAX_IDENTIFIER Ndr = {{0x8a885d04, 0x1ceb, 0x11c9, {0x9f, 0xe8, 8, 0, 0x2b, 0x10, 0x48, 0x60}}, {2, 0}};
    CInterfaceStubHeader *Header = &aProxyFileList->pStubVtblList[0]->header;
    CInterfaceStubHeader Saved = *Header;
    MIDL_SERVER_INFO Server = *Header->pServerInfo;
    MIDL_SYNTAX_INFO Syntax = {0};
    PRPC_STUB_FUNCTION Methods[8] = {0};
    HMODULE Rpc = GetModuleHandleW(L"rpcrt4.dll");

    StubCall3 = (void *)GetProcAddress(Rpc, "NdrStubCall3");
    ok(!StubCall3 == (sizeof(PVOID) == 4), "NdrStubCall3 is %p\n", StubCall3);
    if (!StubCall3)
        return;

    Syntax.TransferSyntax = Ndr;
    Syntax.ProcString = Server.ProcString;
    Syntax.FmtStringOffset = Server.FmtStringOffset;
    Syntax.TypeString = Server.pStubDesc->pFormatTypes;
    Server.pTransferSyntax = &Ndr;
    Server.nCount = 1;
    Server.pSyntaxInfo = &Syntax;
    Methods[3] = Header->pDispatchTable[3];
    Methods[4] = Methods[5] = Dispatch3;
    Methods[6] = Header->pDispatchTable[6];
    Methods[7] = Header->pDispatchTable[7];
    Header->pServerInfo = &Server;
    Header->pDispatchTable = Methods;

    Combase = LoadLibraryW(L"combase.dll");
    TestStublessClients();
    ok(Calls == 4, "Expected four NdrStubCall3 invocations, got %ld\n", Calls);
    FreeLibrary(Combase);
    *Header = Saved;
}

START_TEST(ProxyThunks)
{
    Combase = LoadLibraryW(L"combase.dll");
    TestForwardingFunctions();
    TestStublessClients();
}

START_TEST(ProxyExports)
{
    static const char * const Names[] = { "ObjectStublessClient", "NdrProxyForwardingFunction" };
    HMODULE Ole32 = GetModuleHandleW(L"ole32.dll");
    HMODULE Base = LoadLibraryW(L"combase.dll");
    ULONG Index, Method;
    char Name[64];

    ok(Ole32 != NULL, "ole32.dll is not loaded\n");
    ok(Base != NULL, "Failed to load combase.dll, error %lu\n", GetLastError());
    if (!Base)
        return;

    for (Index = 0; Index < RTL_NUMBER_OF(Names); ++Index)
    {
        for (Method = 2; Method <= 33; ++Method)
        {
            FARPROC Client, Target;

            sprintf(Name, "%s%lu", Names[Index], Method);
            Client = GetProcAddress(Ole32, Name);
            Target = GetProcAddress(Base, Name);
            if (Method == 2 || Method == 33)
                ok(!Client && !Target, "Unexpected export %s\n", Name);
            else
                ok(Target && Client == Target, "%s resolved to %p in ole32, %p in combase\n", Name, Client, Target);
        }
    }
    FreeLibrary(Base);
}
