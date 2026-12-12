/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests WMI interfaces and objects used from another apartment
 * COPYRIGHT:   Copyright 2026 Anton Gerber <cagerber@gmail.com>
 */

#include "wmitest.h"

static const CLSID CLSID_ObjectMarshaler =
    { 0x4590f812, 0x1d3a, 0x11d0, { 0x89, 0x1f, 0x00, 0xaa, 0x00, 0x4b, 0x2e, 0x24 } };
static const CLSID CLSID_Context =
    { 0x674b6698, 0xee92, 0x11d0, { 0xad, 0x71, 0x00, 0xc0, 0x4f, 0xd8, 0xfd, 0xff } };
static const CLSID CLSID_WbemSvcProxy =
    { 0x7c857801, 0x7381, 0x11cf, { 0x88, 0x4d, 0x00, 0xaa, 0x00, 0x4b, 0x2e, 0x24 } };
static const IID IID_UnsecuredApartment =
    { 0x1cfaba8c, 0x1523, 0x11d1, { 0xad, 0x79, 0x00, 0xc0, 0x4f, 0xd8, 0xfd, 0xff } };
static const IID IID_WbemUnsecuredApartment =
    { 0x31739d04, 0x3471, 0x4cf4, { 0x9a, 0x7c, 0x57, 0xa4, 0x4a, 0xe7, 0x19, 0x56 } };

#define OS_QUERY L"select Caption from Win32_OperatingSystem"

typedef struct _MTA_STATE
{
    HANDLE Ready;
    HANDLE Finish;
    IStream *Services;
    IStream *Enum;
    IStream *Object;
    IStream *Instance;
    IStream *Context;
    IWbemClassObject *OriginalInstance;
    IWbemContext *OriginalContext;
} MTA_STATE;

static void
TestProxyStubClsid(const char *Name, REFIID Iid, HRESULT Expected, const CLSID *ExpectedClsid)
{
    CLSID Clsid;
    HRESULT hr;

    hr = CoGetPSClsid(Iid, &Clsid);
    ok(hr == Expected, "%s: CoGetPSClsid returned 0x%08lx, expected 0x%08lx\n", Name, hr, Expected);
    if (SUCCEEDED(hr) && ExpectedClsid)
        ok(IsEqualGUID(&Clsid, ExpectedClsid), "%s: proxy/stub class %s\n", Name, wine_dbgstr_guid(&Clsid));
}

static void
TestUnmarshalClass(const char *Name, IUnknown *Object, REFIID Iid, const CLSID *Expected)
{
    IMarshal *Marshal = NULL;
    CLSID Clsid;
    HRESULT hr;

    hr = IUnknown_QueryInterface(Object, &IID_IMarshal, (void **)&Marshal);
    if (!Expected)
    {
        ok(hr == E_NOINTERFACE, "%s: QueryInterface(IMarshal) returned 0x%08lx\n", Name, hr);
        if (SUCCEEDED(hr))
            IMarshal_Release(Marshal);
        return;
    }
    ok(hr == S_OK, "%s: QueryInterface(IMarshal) returned 0x%08lx\n", Name, hr);
    if (FAILED(hr))
        return;
    memset(&Clsid, 0, sizeof(Clsid));
    hr = IMarshal_GetUnmarshalClass(Marshal, Iid, Object, MSHCTX_INPROC, NULL, MSHLFLAGS_NORMAL, &Clsid);
    ok(hr == S_OK, "%s: GetUnmarshalClass returned 0x%08lx\n", Name, hr);
    ok(IsEqualGUID(&Clsid, Expected), "%s: unmarshal class %s\n", Name, wine_dbgstr_guid(&Clsid));
    IMarshal_Release(Marshal);
}

static void
CheckCaption(const char *Name, IWbemClassObject *Object)
{
    VARIANT Value;
    HRESULT hr;

    VariantInit(&Value);
    hr = IWbemClassObject_Get(Object, L"Caption", 0, &Value, NULL, NULL);
    ok(hr == S_OK, "%s: Get(Caption) returned 0x%08lx\n", Name, hr);
    ok(V_VT(&Value) == VT_BSTR && V_BSTR(&Value) && V_BSTR(&Value)[0],
       "%s: Caption has type %u\n", Name, V_VT(&Value));
    VariantClear(&Value);
}

static void
CheckString(const char *Name, IWbemClassObject *Object, const WCHAR *Property, const WCHAR *Expected)
{
    WCHAR Buffer[64];

    ok(WmiGetString(Object, Property, Buffer, ARRAYSIZE(Buffer)), "%s: no %s\n", Name, wine_dbgstr_w(Property));
    ok(!wcscmp(Buffer, Expected), "%s: %s is %s, expected %s\n", Name, wine_dbgstr_w(Property),
       wine_dbgstr_w(Buffer), wine_dbgstr_w(Expected));
}

static void
Marshal(const char *Name, REFIID Iid, IUnknown *Object, IStream **Stream)
{
    HRESULT hr;

    *Stream = NULL;
    hr = CoMarshalInterThreadInterfaceInStream(Iid, Object, Stream);
    ok(hr == S_OK, "%s: CoMarshalInterThreadInterfaceInStream returned 0x%08lx\n", Name, hr);
}

static DWORD WINAPI
MtaThread(void *Parameter)
{
    MTA_STATE *State = Parameter;
    IWbemServices *Services = NULL;
    IEnumWbemClassObject *Enum = NULL;
    IWbemClassObject *Object = NULL, *Class = NULL;
    IWbemQualifierSet *Qualifiers = NULL;
    BSTR Language, Query;
    ULONG Count = 0;
    VARIANT Value;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%08lx\n", hr);
    Services = WmiConnect(L"root\\cimv2", &hr);
    ok(hr == S_OK, "ConnectServer returned 0x%08lx\n", hr);
    if (!Services)
        goto Done;
    Marshal("services", &IID_IWbemServices, (IUnknown *)Services, &State->Services);

    Language = SysAllocString(L"WQL");
    Query = SysAllocString(OS_QUERY);
    hr = IWbemServices_ExecQuery(Services, Language, Query, WBEM_FLAG_FORWARD_ONLY, NULL, &Enum);
    ok(hr == S_OK, "ExecQuery returned 0x%08lx\n", hr);
    SysFreeString(Query);
    SysFreeString(Language);
    if (SUCCEEDED(hr))
    {
        hr = IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Object, &Count);
        ok(hr == S_OK && Count == 1, "Next returned 0x%08lx, count %lu\n", hr, Count);
        Marshal("enum", &IID_IEnumWbemClassObject, (IUnknown *)Enum, &State->Enum);
        IEnumWbemClassObject_Release(Enum);
    }
    if (Object)
    {
        TestUnmarshalClass("object", (IUnknown *)Object, &IID_IWbemClassObject, &CLSID_ObjectMarshaler);
        hr = IWbemClassObject_GetQualifierSet(Object, &Qualifiers);
        ok(hr == S_OK, "GetQualifierSet returned 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            TestUnmarshalClass("qualifier set", (IUnknown *)Qualifiers, &IID_IWbemQualifierSet, NULL);
            IWbemQualifierSet_Release(Qualifiers);
        }
        Marshal("object", &IID_IWbemClassObject, (IUnknown *)Object, &State->Object);
        IWbemClassObject_Release(Object);
    }

    hr = WmiGetObject(Services, L"Win32_Process", &Class);
    ok(hr == S_OK, "GetObject(Win32_Process) returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IWbemClassObject_SpawnInstance(Class, 0, &State->OriginalInstance);
        ok(hr == S_OK, "SpawnInstance returned 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = WmiPutString(State->OriginalInstance, L"Name", L"first");
            ok(hr == S_OK, "Put(Name) returned 0x%08lx\n", hr);
            Marshal("instance", &IID_IWbemClassObject, (IUnknown *)State->OriginalInstance, &State->Instance);
            hr = WmiPutString(State->OriginalInstance, L"Name", L"second");
            ok(hr == S_OK, "Put(Name) returned 0x%08lx\n", hr);
        }
        IWbemClassObject_Release(Class);
    }
    IWbemServices_Release(Services);

    hr = CoCreateInstance(&CLSID_Context, NULL, CLSCTX_INPROC_SERVER, &IID_IWbemContext,
                          (void **)&State->OriginalContext);
    ok(hr == S_OK, "CoCreateInstance(WbemContext) returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        V_VT(&Value) = VT_I4;
        V_I4(&Value) = 5;
        hr = IWbemContext_SetValue(State->OriginalContext, L"Value", 0, &Value);
        ok(hr == S_OK, "SetValue returned 0x%08lx\n", hr);
        TestUnmarshalClass("context", (IUnknown *)State->OriginalContext, &IID_IWbemContext, &CLSID_Context);
        Marshal("context", &IID_IWbemContext, (IUnknown *)State->OriginalContext, &State->Context);
        V_I4(&Value) = 7;
        hr = IWbemContext_SetValue(State->OriginalContext, L"Value", 0, &Value);
        ok(hr == S_OK, "SetValue returned 0x%08lx\n", hr);
    }

Done:
    SetEvent(State->Ready);
    WaitForSingleObject(State->Finish, INFINITE);
    CoUninitialize();
    return 0;
}

static void
TestServicesFromSta(IStream *Stream)
{
    IWbemServices *Services = NULL;
    IEnumWbemClassObject *Enum = NULL;
    IWbemClassObject *Object = NULL;
    BSTR Language, Query;
    ULONG Count = 0;
    HRESULT hr;

    hr = CoGetInterfaceAndReleaseStream(Stream, &IID_IWbemServices, (void **)&Services);
    ok(hr == S_OK, "services: CoGetInterfaceAndReleaseStream returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    Language = SysAllocString(L"WQL");
    Query = SysAllocString(OS_QUERY);
    hr = IWbemServices_ExecQuery(Services, Language, Query, WBEM_FLAG_FORWARD_ONLY, NULL, &Enum);
    ok(hr == S_OK, "services: ExecQuery returned 0x%08lx\n", hr);
    SysFreeString(Query);
    SysFreeString(Language);
    if (SUCCEEDED(hr))
    {
        hr = IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Object, &Count);
        ok(hr == S_OK && Count == 1, "services: Next returned 0x%08lx, count %lu\n", hr, Count);
        if (Object)
        {
            CheckCaption("services", Object);
            TestUnmarshalClass("services object", (IUnknown *)Object, &IID_IWbemClassObject,
                               &CLSID_ObjectMarshaler);
            IWbemClassObject_Release(Object);
        }
        IEnumWbemClassObject_Release(Enum);
    }
    Query = SysAllocString(L"Win32_OperatingSystem");
    Object = NULL;
    hr = IWbemServices_GetObject(Services, Query, 0, NULL, &Object, NULL);
    ok(hr == S_OK, "services: GetObject returned 0x%08lx\n", hr);
    ok(Object != NULL, "services: GetObject returned no object\n");
    if (Object)
        IWbemClassObject_Release(Object);
    hr = IWbemServices_GetObject(Services, Query, 0, NULL, NULL, NULL);
    ok(hr == S_OK, "services: GetObject without outputs returned 0x%08lx\n", hr);
    SysFreeString(Query);
    Query = SysAllocString(L"LiberNTNoSuchClass.Name=\"x\"");
    hr = IWbemServices_DeleteInstance(Services, Query, 0, NULL, NULL);
    ok(hr != RPC_X_NULL_REF_POINTER, "services: DeleteInstance returned 0x%08lx\n", hr);
    todo_ros ok(hr == WBEM_E_INVALID_CLASS, "services: DeleteInstance returned 0x%08lx\n", hr);
    SysFreeString(Query);
    IWbemServices_Release(Services);
}

static void
TestEnumFromSta(IStream *Stream)
{
    IEnumWbemClassObject *Enum = NULL;
    IWbemClassObject *Object = NULL;
    ULONG Count = 1;
    HRESULT hr;

    hr = CoGetInterfaceAndReleaseStream(Stream, &IID_IEnumWbemClassObject, (void **)&Enum);
    ok(hr == S_OK, "enum: CoGetInterfaceAndReleaseStream returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Object, &Count);
    ok(hr == WBEM_S_FALSE && Count == 0, "enum: Next returned 0x%08lx, count %lu\n", hr, Count);
    if (Object)
        IWbemClassObject_Release(Object);
    IEnumWbemClassObject_Release(Enum);
}

static void
TestObjectFromSta(const char *Name, IStream *Stream, IWbemClassObject *Original, BOOL Caption)
{
    IWbemClassObject *Object = NULL;
    HRESULT hr;

    hr = CoGetInterfaceAndReleaseStream(Stream, &IID_IWbemClassObject, (void **)&Object);
    ok(hr == S_OK, "%s: CoGetInterfaceAndReleaseStream returned 0x%08lx\n", Name, hr);
    if (FAILED(hr))
        return;
    ok(Object != Original, "%s: got the original object\n", Name);
    if (Caption)
        CheckCaption(Name, Object);
    else
        CheckString(Name, Object, L"Name", L"first");
    IWbemClassObject_Release(Object);
}

static void
TestContextFromSta(IStream *Stream, IWbemContext *Original)
{
    IWbemContext *Context = NULL;
    VARIANT Value;
    HRESULT hr;

    hr = CoGetInterfaceAndReleaseStream(Stream, &IID_IWbemContext, (void **)&Context);
    ok(hr == S_OK, "context: CoGetInterfaceAndReleaseStream returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    ok(Context != Original, "context: got the original object\n");
    VariantInit(&Value);
    hr = IWbemContext_GetValue(Context, L"Value", 0, &Value);
    ok(hr == S_OK, "context: GetValue returned 0x%08lx\n", hr);
    ok(V_VT(&Value) == VT_I4 && V_I4(&Value) == 5, "context: value has type %u, %ld\n", V_VT(&Value),
       V_I4(&Value));
    VariantClear(&Value);
    IWbemContext_Release(Context);
}

static void
TestForeignMarshalData(void)
{
    static const LARGE_INTEGER Zero;
    IWbemContext *Context = NULL;
    IMarshal *Marshal = NULL;
    IStream *Stream = NULL;
    IUnknown *Result;
    HGLOBAL Global;
    BYTE *Data;
    DWORD Size = 0;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_Context, NULL, CLSCTX_INPROC_SERVER, &IID_IWbemContext, (void **)&Context);
    ok(hr == S_OK, "foreign data: CoCreateInstance returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IWbemContext_QueryInterface(Context, &IID_IMarshal, (void **)&Marshal);
    ok(hr == S_OK, "foreign data: QueryInterface(IMarshal) returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
        hr = IMarshal_GetMarshalSizeMax(Marshal, &IID_IWbemContext, (IUnknown *)Context, MSHCTX_INPROC, NULL,
                                        MSHLFLAGS_NORMAL, &Size);
    if (FAILED(hr) || Size != 2 * sizeof(DWORD) + sizeof(ULONG64) + sizeof(GUID))
    {
        skip("the context is not marshaled by reference within the process\n");
        if (Marshal)
            IMarshal_Release(Marshal);
        IWbemContext_Release(Context);
        return;
    }

    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(hr == S_OK, "foreign data: CreateStreamOnHGlobal returned 0x%08lx\n", hr);
    hr = IMarshal_MarshalInterface(Marshal, Stream, &IID_IWbemContext, (IUnknown *)Context, MSHCTX_INPROC, NULL,
                                   MSHLFLAGS_NORMAL);
    ok(hr == S_OK, "foreign data: MarshalInterface returned 0x%08lx\n", hr);
    GetHGlobalFromStream(Stream, &Global);
    Data = GlobalLock(Global);
    Data[Size - 1] ^= 0xff;
    GlobalUnlock(Global);

    Result = (IUnknown *)0xdeadbeef;
    IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    hr = IMarshal_UnmarshalInterface(Marshal, Stream, &IID_IWbemContext, (void **)&Result);
    ok(hr == E_UNEXPECTED, "foreign data: UnmarshalInterface returned 0x%08lx\n", hr);
    ok(Result == NULL, "foreign data: UnmarshalInterface returned %p\n", Result);
    IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    hr = IMarshal_ReleaseMarshalData(Marshal, Stream);
    ok(hr == S_OK, "foreign data: ReleaseMarshalData returned 0x%08lx\n", hr);

    Data = GlobalLock(Global);
    Data[Size - 1] ^= 0xff;
    GlobalUnlock(Global);
    Result = NULL;
    IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    hr = IMarshal_UnmarshalInterface(Marshal, Stream, &IID_IWbemContext, (void **)&Result);
    ok(hr == S_OK, "own data: UnmarshalInterface returned 0x%08lx\n", hr);
    ok(Result != NULL && Result != (IUnknown *)Context, "own data: UnmarshalInterface returned %p\n", Result);
    if (Result)
        IUnknown_Release(Result);

    IStream_Release(Stream);
    IMarshal_Release(Marshal);
    IWbemContext_Release(Context);
}

START_TEST(Marshal)
{
    MTA_STATE State;
    HANDLE Thread;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%08lx\n", hr);
    hr = CoInitializeSecurity(NULL, -1, NULL, NULL, RPC_C_AUTHN_LEVEL_DEFAULT, RPC_C_IMP_LEVEL_IMPERSONATE, NULL,
                              EOAC_NONE, NULL);
    ok(hr == S_OK, "CoInitializeSecurity returned 0x%08lx\n", hr);

    TestProxyStubClsid("IWbemServices", &IID_IWbemServices, S_OK, NULL);
    TestProxyStubClsid("IEnumWbemClassObject", &IID_IEnumWbemClassObject, S_OK, NULL);
    TestProxyStubClsid("IWbemObjectSink", &IID_IWbemObjectSink, S_OK, NULL);
    TestProxyStubClsid("IWbemCallResult", &IID_IWbemCallResult, S_OK, &CLSID_WbemSvcProxy);
    TestProxyStubClsid("IUnsecuredApartment", &IID_UnsecuredApartment, S_OK, &CLSID_WbemSvcProxy);
    TestProxyStubClsid("IWbemUnsecuredApartment", &IID_WbemUnsecuredApartment, S_OK, &CLSID_WbemSvcProxy);
    TestProxyStubClsid("IWbemClassObject", &IID_IWbemClassObject, REGDB_E_IIDNOTREG, NULL);
    TestProxyStubClsid("IWbemQualifierSet", &IID_IWbemQualifierSet, REGDB_E_IIDNOTREG, NULL);
    TestProxyStubClsid("IWbemContext", &IID_IWbemContext, REGDB_E_IIDNOTREG, NULL);
    TestProxyStubClsid("IWbemLocator", &IID_IWbemLocator, REGDB_E_IIDNOTREG, NULL);
    TestForeignMarshalData();

    memset(&State, 0, sizeof(State));
    State.Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    State.Finish = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, MtaThread, &State, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!Thread)
        return;
    WaitForSingleObject(State.Ready, INFINITE);

    if (State.Services)
        TestServicesFromSta(State.Services);
    if (State.Enum)
        TestEnumFromSta(State.Enum);
    if (State.Object)
        TestObjectFromSta("object", State.Object, NULL, TRUE);
    if (State.Instance)
        TestObjectFromSta("instance", State.Instance, State.OriginalInstance, FALSE);
    if (State.Context)
        TestContextFromSta(State.Context, State.OriginalContext);
    if (State.OriginalInstance)
    {
        CheckString("original instance", State.OriginalInstance, L"Name", L"second");
        IWbemClassObject_Release(State.OriginalInstance);
    }
    if (State.OriginalContext)
        IWbemContext_Release(State.OriginalContext);

    SetEvent(State.Finish);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    CloseHandle(State.Finish);
    CloseHandle(State.Ready);
    CoUninitialize();
}
