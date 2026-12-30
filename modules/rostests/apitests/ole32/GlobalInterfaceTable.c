/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for the objects kept in the global interface table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE

#include <apitest.h>
#include <initguid.h>
#include <objbase.h>

DEFINE_GUID(CLSID_TestGit, 0x00000323, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46);
DEFINE_GUID(IID_TestAgile, 0x94ea2b94, 0xe9cc, 0x49e0, 0xc0, 0xff, 0xee, 0x64, 0xca, 0x8f, 0x5b, 0x90);
DEFINE_GUID(IID_TestNoMarshal, 0xecc8691b, 0xc1db, 0x4dc0, 0x85, 0x5e, 0x65, 0xf6, 0xc5, 0x51, 0xaf, 0x49);
DEFINE_GUID(IID_TestNoProxy, 0x6f2d1c3a, 0x8f0e, 0x4c5b, 0x9d, 0x21, 0x3a, 0x77, 0x10, 0x5e, 0xc4, 0x01);

typedef enum
{
    Plain,
    Agile,
    FreeThreaded,
    NoMarshal,
    AgileNoMarshal,
    KindCount
} OBJECT_KIND;

static const char *const KindNames[KindCount] = { "plain", "agile", "free threaded", "no marshal", "agile no marshal" };

typedef struct
{
    IClassFactory Factory;
    IUnknown *Marshaler;
    OBJECT_KIND Kind;
    LONG References;
    DWORD ReleaseThread;
    HANDLE Released;
} TEST_OBJECT;

typedef enum
{
    Get,
    Register,
    Revoke
} ACTION;

typedef struct
{
    TEST_OBJECT *Object;
    const IID *Iid;
    ACTION Action;
    BOOL Initialize;
    DWORD Model;
    DWORD Cookie;
    DWORD ThreadId;
    HRESULT Result;
    BOOL Same;
    LONG ReferencesInside;
    HANDLE Done;
    HANDLE Leave;
} THREAD_CALL;

static IGlobalInterfaceTable *Table;

static TEST_OBJECT *ObjectFromFactory(IClassFactory *Factory)
{
    return CONTAINING_RECORD(Factory, TEST_OBJECT, Factory);
}

static HRESULT STDMETHODCALLTYPE Factory_QueryInterface(IClassFactory *Factory, REFIID Iid, void **Result)
{
    TEST_OBJECT *Object = ObjectFromFactory(Factory);

    *Result = NULL;
    if (IsEqualIID(Iid, &IID_IMarshal) && Object->Kind == FreeThreaded)
        return IUnknown_QueryInterface(Object->Marshaler, Iid, Result);

    if (!IsEqualIID(Iid, &IID_IUnknown) &&
        !IsEqualIID(Iid, &IID_IClassFactory) &&
        !IsEqualIID(Iid, &IID_TestNoProxy) &&
        !(IsEqualIID(Iid, &IID_TestAgile) && (Object->Kind == Agile || Object->Kind == AgileNoMarshal)) &&
        !(IsEqualIID(Iid, &IID_TestNoMarshal) && (Object->Kind == NoMarshal || Object->Kind == AgileNoMarshal)))
    {
        return E_NOINTERFACE;
    }

    IClassFactory_AddRef(Factory);
    *Result = Factory;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE Factory_AddRef(IClassFactory *Factory)
{
    return InterlockedIncrement(&ObjectFromFactory(Factory)->References);
}

static ULONG STDMETHODCALLTYPE Factory_Release(IClassFactory *Factory)
{
    TEST_OBJECT *Object = ObjectFromFactory(Factory);
    LONG References;

    Object->ReleaseThread = GetCurrentThreadId();
    References = InterlockedDecrement(&Object->References);
    if (References == 1)
        SetEvent(Object->Released);
    return References;
}

static HRESULT STDMETHODCALLTYPE Factory_CreateInstance(IClassFactory *Factory, IUnknown *Outer, REFIID Iid, void **Result)
{
    *Result = NULL;
    return CLASS_E_NOAGGREGATION;
}

static HRESULT STDMETHODCALLTYPE Factory_LockServer(IClassFactory *Factory, BOOL Lock)
{
    return S_OK;
}

static const IClassFactoryVtbl FactoryVtbl =
{
    Factory_QueryInterface,
    Factory_AddRef,
    Factory_Release,
    Factory_CreateInstance,
    Factory_LockServer
};

static void InitObject(TEST_OBJECT *Object, OBJECT_KIND Kind)
{
    ZeroMemory(Object, sizeof(*Object));
    Object->Factory.lpVtbl = &FactoryVtbl;
    Object->Kind = Kind;
    Object->References = 1;
    Object->Released = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Kind == FreeThreaded)
        ok_hex(CoCreateFreeThreadedMarshaler((IUnknown *)&Object->Factory, &Object->Marshaler), S_OK);
}

static void CleanupObject(TEST_OBJECT *Object)
{
    if (Object->Marshaler)
        IUnknown_Release(Object->Marshaler);
    ok(Object->References == 1, "%s: %ld references are left\n", KindNames[Object->Kind], Object->References);
    CloseHandle(Object->Released);
}

static DWORD WINAPI CallThread(void *Argument)
{
    THREAD_CALL *Call = Argument;
    IUnknown *Result = NULL;

    Call->ThreadId = GetCurrentThreadId();
    if (Call->Initialize)
        CoInitializeEx(NULL, Call->Model);

    switch (Call->Action)
    {
        case Get:
            Call->Result = IGlobalInterfaceTable_GetInterfaceFromGlobal(Table, Call->Cookie, Call->Iid, (void **)&Result);
            Call->Same = Result == (IUnknown *)&Call->Object->Factory;
            if (Result)
                IUnknown_Release(Result);
            break;
        case Register:
            Call->Result = IGlobalInterfaceTable_RegisterInterfaceInGlobal(Table,
                                                                          (IUnknown *)&Call->Object->Factory,
                                                                          Call->Iid,
                                                                          &Call->Cookie);
            break;
        case Revoke:
            Call->Result = IGlobalInterfaceTable_RevokeInterfaceFromGlobal(Table, Call->Cookie);
            break;
    }
    Call->ReferencesInside = Call->Object->References;
    if (Call->Done)
    {
        SetEvent(Call->Done);
        WaitForSingleObject(Call->Leave, INFINITE);
    }

    if (Call->Initialize)
        CoUninitialize();
    return 0;
}

static HANDLE StartThread(THREAD_CALL *Call, ACTION Action, TEST_OBJECT *Object, const IID *Iid, DWORD Model)
{
    Call->Action = Action;
    Call->Object = Object;
    Call->Iid = Iid;
    Call->Model = Model;
    return CreateThread(NULL, 0, CallThread, Call, 0, NULL);
}

static void RunThread(THREAD_CALL *Call, ACTION Action, TEST_OBJECT *Object, const IID *Iid, DWORD Model, BOOL Pump)
{
    HANDLE Thread = StartThread(Call, Action, Object, Iid, Model);
    DWORD Index;

    if (Pump)
        ok_hex(CoWaitForMultipleHandles(0, INFINITE, 1, &Thread, &Index), S_OK);
    else
        WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
}

static void TestOwnApartment(OBJECT_KIND Kind, const IID *Iid)
{
    TEST_OBJECT Object;
    IUnknown *Result;
    DWORD Cookie = 0;
    HRESULT hr;

    InitObject(&Object, Kind);
    winetest_push_context("%s %s", KindNames[Kind], wine_dbgstr_guid(Iid));

    hr = IGlobalInterfaceTable_RegisterInterfaceInGlobal(Table, (IUnknown *)&Object.Factory, Iid, &Cookie);
    if (Kind == NoMarshal || Kind == AgileNoMarshal)
    {
        ok_hex(hr, CO_E_NOT_SUPPORTED);
        goto Done;
    }
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        goto Done;
    ok_long(Object.References, 2);

    Result = NULL;
    ok_hex(IGlobalInterfaceTable_GetInterfaceFromGlobal(Table, Cookie, &IID_TestNoProxy, (void **)&Result), S_OK);
    ok(Result == (IUnknown *)&Object.Factory, "Got %p\n", Result);
    ok_long(Object.References, 3);
    if (Result)
        IUnknown_Release(Result);

    Result = (IUnknown *)&Object.Factory;
    ok_hex(IGlobalInterfaceTable_GetInterfaceFromGlobal(Table, Cookie, &IID_IStream, (void **)&Result), E_NOINTERFACE);
    ok(Result == NULL, "Got %p\n", Result);

    ok_hex(IGlobalInterfaceTable_RevokeInterfaceFromGlobal(Table, Cookie), S_OK);
    ok_long(Object.References, 1);
    ok_hex(IGlobalInterfaceTable_GetInterfaceFromGlobal(Table, Cookie, Iid, (void **)&Result), E_INVALIDARG);
    ok_hex(IGlobalInterfaceTable_RevokeInterfaceFromGlobal(Table, Cookie), E_INVALIDARG);

Done:
    winetest_pop_context();
    CleanupObject(&Object);
}

static void TestOtherApartment(OBJECT_KIND Kind, const IID *Iid, DWORD Model)
{
    BOOL Direct = Kind == Agile || Kind == FreeThreaded;
    THREAD_CALL Call = { NULL };
    TEST_OBJECT Object;
    DWORD Cookie = 0;
    HRESULT hr;

    InitObject(&Object, Kind);
    winetest_push_context("%s %s model %lu", KindNames[Kind], wine_dbgstr_guid(Iid), Model);

    hr = IGlobalInterfaceTable_RegisterInterfaceInGlobal(Table, (IUnknown *)&Object.Factory, Iid, &Cookie);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        Call.Initialize = TRUE;
        Call.Cookie = Cookie;
        RunThread(&Call, Get, &Object, Iid, Model, TRUE);
        if (!Direct && IsEqualIID(Iid, &IID_TestNoProxy))
            ok_hex(Call.Result, E_UNEXPECTED);
        else
            ok_hex(Call.Result, S_OK);
        ok_long(Call.Same, Direct);

        RunThread(&Call, Get, &Object, Iid, Model, TRUE);
        ok_long(Call.Same, Direct);

        ok_hex(IGlobalInterfaceTable_RevokeInterfaceFromGlobal(Table, Cookie), S_OK);
        ok_long(Object.References, 1);
    }

    winetest_pop_context();
    CleanupObject(&Object);
}

static void TestOwnerEnds(OBJECT_KIND Kind, DWORD Model)
{
    THREAD_CALL Call = { NULL };
    IUnknown *Result = NULL;
    TEST_OBJECT Object;

    InitObject(&Object, Kind);
    winetest_push_context("%s model %lu", KindNames[Kind], Model);

    Call.Initialize = TRUE;
    RunThread(&Call, Register, &Object, &IID_IClassFactory, Model, TRUE);
    ok_hex(Call.Result, S_OK);
    ok_long(Call.ReferencesInside, 2);
    ok_long(Object.References, 1);
    ok_hex(Object.ReleaseThread, Call.ThreadId);

    ok_hex(IGlobalInterfaceTable_GetInterfaceFromGlobal(Table, Call.Cookie, &IID_IClassFactory, (void **)&Result), E_INVALIDARG);
    if (Result)
        IUnknown_Release(Result);
    ok_hex(IGlobalInterfaceTable_RevokeInterfaceFromGlobal(Table, Call.Cookie), E_INVALIDARG);

    winetest_pop_context();
    CleanupObject(&Object);
}

static void TestWithoutCom(void)
{
    THREAD_CALL Call = { NULL };
    TEST_OBJECT Object;
    DWORD Cookie = 0;

    InitObject(&Object, Agile);

    RunThread(&Call, Register, &Object, &IID_IClassFactory, 0, FALSE);
    ok_hex(Call.Result, CO_E_NOTINITIALIZED);
    ok_long(Object.References, 1);

    ok_hex(IGlobalInterfaceTable_RegisterInterfaceInGlobal(Table, (IUnknown *)&Object.Factory, &IID_IClassFactory, &Cookie), S_OK);
    Call.Cookie = Cookie;
    RunThread(&Call, Get, &Object, &IID_IClassFactory, 0, FALSE);
    ok_hex(Call.Result, CO_E_NOTINITIALIZED);
    RunThread(&Call, Revoke, &Object, &IID_IClassFactory, 0, FALSE);
    ok_hex(Call.Result, CO_E_NOTINITIALIZED);
    ok_long(Object.References, 2);
    IGlobalInterfaceTable_RevokeInterfaceFromGlobal(Table, Cookie);

    CleanupObject(&Object);
}

static void TestRevokeFromOtherApartment(BOOL Marshaled, DWORD Model)
{
    THREAD_CALL Call = { NULL };
    TEST_OBJECT Object;
    IUnknown *Result = NULL;
    DWORD Cookie = 0, Index;
    HANDLE Thread;

    InitObject(&Object, Plain);
    winetest_push_context("marshaled %d model %lu", Marshaled, Model);

    ok_hex(IGlobalInterfaceTable_RegisterInterfaceInGlobal(Table, (IUnknown *)&Object.Factory, &IID_IClassFactory, &Cookie), S_OK);
    Call.Initialize = TRUE;
    Call.Cookie = Cookie;
    if (Marshaled)
    {
        RunThread(&Call, Get, &Object, &IID_IClassFactory, Model, TRUE);
        ok_hex(Call.Result, S_OK);
    }
    ResetEvent(Object.Released);

    Call.Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    Call.Leave = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = StartThread(&Call, Revoke, &Object, &IID_IClassFactory, Model);
    WaitForSingleObject(Call.Done, INFINITE);
    ok_hex(Call.Result, S_OK);
    ok(Object.References > 1, "The object was released outside its apartment\n");
    ok_hex(IGlobalInterfaceTable_GetInterfaceFromGlobal(Table, Cookie, &IID_IClassFactory, (void **)&Result), S_OK);
    if (Result)
        IUnknown_Release(Result);

    ok_hex(CoWaitForMultipleHandles(0, INFINITE, 1, &Object.Released, &Index), S_OK);
    ok_hex(Object.ReleaseThread, GetCurrentThreadId());
    ok_hex(IGlobalInterfaceTable_GetInterfaceFromGlobal(Table, Cookie, &IID_IClassFactory, (void **)&Result), E_INVALIDARG);

    SetEvent(Call.Leave);
    ok_hex(CoWaitForMultipleHandles(0, INFINITE, 1, &Thread, &Index), S_OK);
    CloseHandle(Thread);
    CloseHandle(Call.Done);
    CloseHandle(Call.Leave);

    winetest_pop_context();
    CleanupObject(&Object);
}

static void TestUnsupportedInterface(void)
{
    THREAD_CALL Call = { NULL };
    IUnknown *Result = NULL;
    TEST_OBJECT Object;
    DWORD Cookie = 0;
    HRESULT hr;

    InitObject(&Object, Plain);
    hr = IGlobalInterfaceTable_RegisterInterfaceInGlobal(Table, (IUnknown *)&Object.Factory, &IID_IStream, &Cookie);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        ok_hex(IGlobalInterfaceTable_GetInterfaceFromGlobal(Table, Cookie, &IID_IClassFactory, (void **)&Result), S_OK);
        ok(Result == (IUnknown *)&Object.Factory, "Got %p\n", Result);
        if (Result)
            IUnknown_Release(Result);

        Call.Initialize = TRUE;
        Call.Cookie = Cookie;
        RunThread(&Call, Get, &Object, &IID_IClassFactory, COINIT_APARTMENTTHREADED, TRUE);
        ok_hex(Call.Result, E_UNEXPECTED);
        ok_hex(IGlobalInterfaceTable_RevokeInterfaceFromGlobal(Table, Cookie), S_OK);
    }
    CleanupObject(&Object);
}

START_TEST(GlobalInterfaceTable)
{
    static const DWORD Models[] = { COINIT_MULTITHREADED, COINIT_APARTMENTTHREADED };
    static const IID *const Iids[] = { &IID_IClassFactory, &IID_TestNoProxy };
    OBJECT_KIND Kind;
    DWORD i, j;
    HRESULT hr;

    ok_hex(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED), S_OK);
    hr = CoCreateInstance(&CLSID_TestGit, NULL, CLSCTX_INPROC_SERVER, &IID_IGlobalInterfaceTable, (void **)&Table);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    for (i = 0; i < ARRAYSIZE(Iids); i++)
    {
        for (Kind = Plain; Kind < KindCount; Kind++)
            TestOwnApartment(Kind, Iids[i]);
        for (Kind = Plain; Kind <= FreeThreaded; Kind++)
            for (j = 0; j < ARRAYSIZE(Models); j++)
                TestOtherApartment(Kind, Iids[i], Models[j]);
    }
    for (Kind = Plain; Kind <= FreeThreaded; Kind++)
        for (j = 0; j < ARRAYSIZE(Models); j++)
            TestOwnerEnds(Kind, Models[j]);
    for (j = 0; j < ARRAYSIZE(Models); j++)
    {
        TestRevokeFromOtherApartment(FALSE, Models[j]);
        TestRevokeFromOtherApartment(TRUE, Models[j]);
    }
    TestUnsupportedInterface();
    TestWithoutCom();

    IGlobalInterfaceTable_Release(Table);
    CoUninitialize();
}
