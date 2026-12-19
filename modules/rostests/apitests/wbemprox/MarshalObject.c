/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test WMI objects and a WMI connection across COM apartments
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"

static const CLSID ObjectProxy = { 0x4590f812, 0x1d3a, 0x11d0, { 0x89, 0x1f, 0x00, 0xaa, 0x00, 0x4b, 0x2e, 0x24 } };

typedef struct _MARSHAL_THREAD
{
    const WCHAR *Path;
    IWbemServices *Services;
    IWbemClassObject *Instance;
    IWbemClassObject *Class;
    IStream *ServicesStream;
    IStream *InstanceStream;
    IStream *ClassStream;
    HRESULT ServicesStatus;
    HRESULT InstanceStatus;
    HRESULT ClassStatus;
    HANDLE Ready;
    HANDLE Stop;
} MARSHAL_THREAD;

static
DWORD
WINAPI
MarshalThread(void *Parameter)
{
    MARSHAL_THREAD *Thread = Parameter;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    Thread->Services = WmiConnect(L"ROOT\\CIMV2", &hr);
    Thread->ServicesStatus = Thread->InstanceStatus = Thread->ClassStatus = hr;
    if (Thread->Services)
    {
        Thread->ServicesStatus = CoMarshalInterThreadInterfaceInStream(&IID_IWbemServices, (IUnknown *)Thread->Services,
                                                                       &Thread->ServicesStream);
        Thread->InstanceStatus = WmiGetObject(Thread->Services, Thread->Path, &Thread->Instance);
        if (Thread->InstanceStatus == S_OK)
            Thread->InstanceStatus = CoMarshalInterThreadInterfaceInStream(&IID_IWbemClassObject,
                                                                           (IUnknown *)Thread->Instance,
                                                                           &Thread->InstanceStream);
        Thread->ClassStatus = WmiGetObject(Thread->Services, L"Win32_Process", &Thread->Class);
        if (Thread->ClassStatus == S_OK)
            Thread->ClassStatus = CoMarshalInterThreadInterfaceInStream(&IID_IWbemClassObject, (IUnknown *)Thread->Class,
                                                                        &Thread->ClassStream);
    }
    SetEvent(Thread->Ready);
    WaitForSingleObject(Thread->Stop, INFINITE);
    if (Thread->Class)
        IWbemClassObject_Release(Thread->Class);
    if (Thread->Instance)
        IWbemClassObject_Release(Thread->Instance);
    if (Thread->Services)
        IWbemServices_Release(Thread->Services);
    CoUninitialize();
    return 0;
}

static
void
CheckSame(IWbemClassObject *Copy, IWbemClassObject *Original, const WCHAR *Name)
{
    CIMTYPE CopyType = 0, OriginalType = 0;
    VARIANT Left, Right;
    HRESULT hr;

    VariantInit(&Left);
    VariantInit(&Right);
    hr = IWbemClassObject_Get(Original, Name, 0, &Right, &OriginalType, NULL);
    ok(hr == S_OK, "%ls: the original returned 0x%08lx\n", Name, hr);
    hr = IWbemClassObject_Get(Copy, Name, 0, &Left, &CopyType, NULL);
    ok(hr == S_OK, "%ls: the copy returned 0x%08lx\n", Name, hr);
    ok(CopyType == OriginalType, "%ls: type %ld, the original has %ld\n", Name, CopyType, OriginalType);
    ok(V_VT(&Left) == V_VT(&Right), "%ls: variant type %u, the original has %u\n", Name, V_VT(&Left), V_VT(&Right));
    if (V_VT(&Left) == VT_BSTR && V_VT(&Right) == VT_BSTR)
        ok(!_wcsicmp(V_BSTR(&Left), V_BSTR(&Right)), "%ls: %ls, the original has %ls\n", Name, V_BSTR(&Left), V_BSTR(&Right));
    else if (V_VT(&Left) == VT_I4 && V_VT(&Right) == VT_I4)
        ok(V_I4(&Left) == V_I4(&Right), "%ls: %ld, the original has %ld\n", Name, V_I4(&Left), V_I4(&Right));
    VariantClear(&Left);
    VariantClear(&Right);
}

static
void
CheckInstance(IWbemClassObject *Copy, IWbemClassObject *Original)
{
    WCHAR Expected[16], Text[64];
    IWbemQualifierSet *Qualifiers = NULL;
    IMarshal *Marshal = NULL;
    VARIANT Value;
    CLSID Class;
    HRESULT hr;

    ok(Copy != Original, "The object itself reached the other apartment\n");
    CheckSame(Copy, Original, L"__CLASS");
    CheckSame(Copy, Original, L"__GENUS");
    CheckSame(Copy, Original, L"__NAMESPACE");
    CheckSame(Copy, Original, L"__PATH");
    CheckSame(Copy, Original, L"__PROPERTY_COUNT");
    CheckSame(Copy, Original, L"__RELPATH");
    CheckSame(Copy, Original, L"__SERVER");
    CheckSame(Copy, Original, L"Caption");
    CheckSame(Copy, Original, L"CommandLine");
    CheckSame(Copy, Original, L"Handle");
    CheckSame(Copy, Original, L"ParentProcessId");
    CheckSame(Copy, Original, L"ProcessId");
    CheckSame(Copy, Original, L"ThreadCount");
    CheckSame(Copy, Original, L"WorkingSetSize");
    swprintf(Expected, ARRAYSIZE(Expected), L"%lu", GetCurrentProcessId());
    WmiCheckString(Copy, L"Handle", Expected);

    hr = IWbemClassObject_GetPropertyQualifierSet(Copy, L"Handle", &Qualifiers);
    ok(hr == S_OK, "GetPropertyQualifierSet returned 0x%08lx\n", hr);
    if (Qualifiers)
    {
        VariantInit(&Value);
        hr = IWbemQualifierSet_Get(Qualifiers, L"key", 0, &Value, NULL);
        ok(hr == S_OK && V_VT(&Value) == VT_BOOL && V_BOOL(&Value) == VARIANT_TRUE, "key: 0x%08lx, variant type %u\n", hr,
           V_VT(&Value));
        VariantClear(&Value);
        IWbemQualifierSet_Release(Qualifiers);
    }

    V_VT(&Value) = VT_BSTR;
    V_BSTR(&Value) = SysAllocString(L"changed in the copy");
    hr = IWbemClassObject_Put(Copy, L"Caption", 0, &Value, 0);
    ok(hr == S_OK, "Put returned 0x%08lx\n", hr);
    VariantClear(&Value);
    WmiCheckString(Copy, L"Caption", L"changed in the copy");
    ok(WmiGetString(Original, L"Caption", Text, ARRAYSIZE(Text)) && wcscmp(Text, L"changed in the copy"),
       "The original changed with its copy\n");

    hr = IWbemClassObject_QueryInterface(Original, &IID_IMarshal, (void **)&Marshal);
    ok(hr == S_OK, "QueryInterface(IMarshal) returned 0x%08lx\n", hr);
    if (hr == S_OK)
    {
        hr = IMarshal_GetUnmarshalClass(Marshal, &IID_IWbemClassObject, Original, MSHCTX_INPROC, NULL, MSHLFLAGS_NORMAL,
                                        &Class);
        ok(hr == S_OK && IsEqualGUID(&Class, &ObjectProxy), "GetUnmarshalClass returned 0x%08lx, {%08lx-...}\n", hr,
           Class.Data1);
        IMarshal_Release(Marshal);
    }
}

static
void
CheckClass(IWbemClassObject *Copy, IWbemClassObject *Original)
{
    IWbemClassObject *In = NULL, *Out = NULL, *Spawned = NULL;
    VARIANT Value;
    HRESULT hr;

    CheckSame(Copy, Original, L"__CLASS");
    CheckSame(Copy, Original, L"__RELPATH");
    hr = IWbemClassObject_GetMethod(Copy, L"Create", 0, &In, &Out);
    ok(hr == S_OK, "GetMethod returned 0x%08lx\n", hr);
    ok(In != NULL && Out != NULL, "GetMethod returned the signatures %p and %p\n", In, Out);
    if (In)
    {
        hr = IWbemClassObject_SpawnInstance(In, 0, &Spawned);
        ok(hr == S_OK, "SpawnInstance returned 0x%08lx\n", hr);
        if (Spawned)
        {
            V_VT(&Value) = VT_BSTR;
            V_BSTR(&Value) = SysAllocString(L"command");
            hr = IWbemClassObject_Put(Spawned, L"CommandLine", 0, &Value, 0);
            ok(hr == S_OK, "Put(CommandLine) returned 0x%08lx\n", hr);
            VariantClear(&Value);
            WmiCheckString(Spawned, L"CommandLine", L"command");
            IWbemClassObject_Release(Spawned);
        }
        IWbemClassObject_Release(In);
    }
    if (Out)
        IWbemClassObject_Release(Out);
}

static
void
CheckServices(IWbemServices *Services, const WCHAR *Path)
{
    IWbemClassObject *Object = NULL;
    IEnumWbemClassObject *Enum = NULL;
    BSTR Language = SysAllocString(L"WQL"), Query;
    WCHAR Text[128], Expected[16];
    ULONG Returned = 0;
    HRESULT hr;

    swprintf(Expected, ARRAYSIZE(Expected), L"%lu", GetCurrentProcessId());
    hr = WmiGetObject(Services, Path, &Object);
    ok(hr == S_OK, "GetObject returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr) && Object)
    {
        WmiCheckString(Object, L"Handle", Expected);
        IWbemClassObject_Release(Object);
        Object = NULL;
    }

    swprintf(Text, ARRAYSIZE(Text), L"SELECT * FROM Win32_Process WHERE ProcessId = %ls", Expected);
    Query = SysAllocString(Text);
    hr = IWbemServices_ExecQuery(Services, Language, Query, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, NULL,
                                 &Enum);
    ok(hr == S_OK, "ExecQuery returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr) && Enum)
    {
        hr = IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Object, &Returned);
        ok(hr == S_OK && Returned == 1, "Next returned 0x%08lx, %lu objects\n", hr, Returned);
        if (hr == S_OK && Returned == 1)
        {
            WmiCheckString(Object, L"Handle", Expected);
            IWbemClassObject_Release(Object);
        }
        hr = IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Object, &Returned);
        ok(hr == WBEM_S_FALSE && Returned == 0, "The last Next returned 0x%08lx, %lu objects\n", hr, Returned);
        IEnumWbemClassObject_Release(Enum);
    }
    SysFreeString(Language);
    SysFreeString(Query);
}

static
void
AllowImpersonation(IWbemServices *Services)
{
    CoSetProxyBlanket((IUnknown *)Services, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, NULL, RPC_C_AUTHN_LEVEL_CALL,
                      RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE);
}

START_TEST(MarshalObject)
{
    MARSHAL_THREAD Thread = { 0 };
    IWbemServices *Services = NULL;
    IWbemClassObject *Object;
    WCHAR Path[64];
    HANDLE Handle;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%08lx\n", hr);
    CoInitializeSecurity(NULL, -1, NULL, NULL, RPC_C_AUTHN_LEVEL_DEFAULT, RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE, NULL);
    swprintf(Path, ARRAYSIZE(Path), L"Win32_Process.Handle=\"%lu\"", GetCurrentProcessId());
    Thread.Path = Path;
    Thread.Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread.Stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    Handle = CreateThread(NULL, 0, MarshalThread, &Thread, 0, NULL);
    WaitForSingleObject(Thread.Ready, INFINITE);

    ok(Thread.InstanceStatus == S_OK, "Marshalling the instance returned 0x%08lx\n", Thread.InstanceStatus);
    if (Thread.InstanceStream)
    {
        hr = CoGetInterfaceAndReleaseStream(Thread.InstanceStream, &IID_IWbemClassObject, (void **)&Object);
        ok(hr == S_OK, "Unmarshalling the instance returned 0x%08lx\n", hr);
        if (hr == S_OK)
        {
            CheckInstance(Object, Thread.Instance);
            IWbemClassObject_Release(Object);
        }
    }
    ok(Thread.ClassStatus == S_OK, "Marshalling the class returned 0x%08lx\n", Thread.ClassStatus);
    if (Thread.ClassStream)
    {
        hr = CoGetInterfaceAndReleaseStream(Thread.ClassStream, &IID_IWbemClassObject, (void **)&Object);
        ok(hr == S_OK, "Unmarshalling the class returned 0x%08lx\n", hr);
        if (hr == S_OK)
        {
            CheckClass(Object, Thread.Class);
            IWbemClassObject_Release(Object);
        }
    }
    ok(Thread.ServicesStatus == S_OK, "Marshalling the connection returned 0x%08lx\n", Thread.ServicesStatus);
    if (Thread.ServicesStream)
    {
        hr = CoGetInterfaceAndReleaseStream(Thread.ServicesStream, &IID_IWbemServices, (void **)&Services);
        ok(hr == S_OK, "Unmarshalling the connection returned 0x%08lx\n", hr);
        if (hr == S_OK)
        {
            AllowImpersonation(Services);
            CheckServices(Services, Path);
            IWbemServices_Release(Services);
        }
    }

    SetEvent(Thread.Stop);
    WaitForSingleObject(Handle, INFINITE);
    CloseHandle(Handle);
    CloseHandle(Thread.Ready);
    CloseHandle(Thread.Stop);
    CoUninitialize();
}
