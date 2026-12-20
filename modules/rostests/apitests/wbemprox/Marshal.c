/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the WMI client interfaces across COM apartments
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"

static const struct
{
    const WCHAR *Name;
    const WCHAR *Iid;
    const WCHAR *Methods;
    const WCHAR *Proxy;
} Registrations[] =
{
    { L"IWbemObjectSink", L"{7C857801-7381-11CF-884D-00AA004B2E24}", L"5", L"{71285C44-1DC0-11D2-B5FB-00104B703EFD}" },
    { L"IWbemServices", L"{9556DC99-828C-11CF-A37E-00AA003240C7}", L"40", L"{D68AF00A-29CB-43FA-8504-CE99A996D9EA}" },
    { L"IEnumWbemClassObject", L"{027947E1-D731-11CE-A357-000000000001}", L"5", L"{1B1CAD8C-2DAB-11D2-B604-00104B703EFD}" },
    { L"IWbemCallResult", L"{44ACA675-E8FC-11D0-A07C-00C04FB68820}", L"7", L"{7C857801-7381-11CF-884D-00AA004B2E24}" },
    { L"IUnsecuredApartment", L"{1CFABA8C-1523-11D1-AD79-00C04FD8FDFF}", L"4", L"{7C857801-7381-11CF-884D-00AA004B2E24}" },
    { L"IWbemUnsecuredApartment", L"{31739D04-3471-4CF4-9A7C-57A44AE71956}", L"5", L"{7C857801-7381-11CF-884D-00AA004B2E24}" },
};

static LONG SinkStatusCalls;
static LONG SinkFlags;
static HRESULT SinkResult;
static WCHAR SinkText[32];
static IWbemClassObject *SinkObject;
static DWORD SinkThread;

static
HRESULT
STDMETHODCALLTYPE
Sink_QueryInterface(IWbemObjectSink *This, REFIID Iid, void **Object)
{
    *Object = NULL;
    if (!IsEqualGUID(Iid, &IID_IUnknown) && !IsEqualGUID(Iid, &IID_IWbemObjectSink))
        return E_NOINTERFACE;
    *Object = This;
    return S_OK;
}

static
ULONG
STDMETHODCALLTYPE
Sink_AddRef(IWbemObjectSink *This)
{
    return 2;
}

static
ULONG
STDMETHODCALLTYPE
Sink_Release(IWbemObjectSink *This)
{
    return 1;
}

static
HRESULT
STDMETHODCALLTYPE
Sink_Indicate(IWbemObjectSink *This, LONG Count, IWbemClassObject **Objects)
{
    return WBEM_E_NOT_SUPPORTED;
}

static
HRESULT
STDMETHODCALLTYPE
Sink_SetStatus(IWbemObjectSink *This, LONG Flags, HRESULT Result, BSTR Text, IWbemClassObject *Object)
{
    SinkFlags = Flags;
    SinkResult = Result;
    SinkObject = Object;
    SinkThread = GetCurrentThreadId();
    lstrcpynW(SinkText, Text ? Text : L"(null)", ARRAYSIZE(SinkText));
    InterlockedIncrement(&SinkStatusCalls);
    return WBEM_S_FALSE;
}

static IWbemObjectSinkVtbl SinkVtbl =
{
    Sink_QueryInterface,
    Sink_AddRef,
    Sink_Release,
    Sink_Indicate,
    Sink_SetStatus
};
static IWbemObjectSink Sink = { &SinkVtbl };

static
HRESULT
STDMETHODCALLTYPE
Enum_QueryInterface(IEnumWbemClassObject *This, REFIID Iid, void **Object)
{
    *Object = NULL;
    if (!IsEqualGUID(Iid, &IID_IUnknown) && !IsEqualGUID(Iid, &IID_IEnumWbemClassObject))
        return E_NOINTERFACE;
    *Object = This;
    return S_OK;
}

static
ULONG
STDMETHODCALLTYPE
Enum_AddRef(IEnumWbemClassObject *This)
{
    return 2;
}

static
ULONG
STDMETHODCALLTYPE
Enum_Release(IEnumWbemClassObject *This)
{
    return 1;
}

static
HRESULT
STDMETHODCALLTYPE
Enum_Reset(IEnumWbemClassObject *This)
{
    return WBEM_E_INVALID_OPERATION;
}

static
HRESULT
STDMETHODCALLTYPE
Enum_Next(IEnumWbemClassObject *This, LONG Timeout, ULONG Count, IWbemClassObject **Objects, ULONG *Returned)
{
    *Returned = 0;
    return Timeout == 5 && Count == 3 ? WBEM_S_FALSE : E_UNEXPECTED;
}

static
HRESULT
STDMETHODCALLTYPE
Enum_NextAsync(IEnumWbemClassObject *This, ULONG Count, IWbemObjectSink *Response)
{
    return E_NOTIMPL;
}

static
HRESULT
STDMETHODCALLTYPE
Enum_Clone(IEnumWbemClassObject *This, IEnumWbemClassObject **Enum)
{
    *Enum = NULL;
    return E_NOTIMPL;
}

static
HRESULT
STDMETHODCALLTYPE
Enum_Skip(IEnumWbemClassObject *This, LONG Timeout, ULONG Count)
{
    return Timeout == -1 && Count == 7 ? WBEM_S_FALSE : E_UNEXPECTED;
}

static IEnumWbemClassObjectVtbl EnumVtbl =
{
    Enum_QueryInterface,
    Enum_AddRef,
    Enum_Release,
    Enum_Reset,
    Enum_Next,
    Enum_NextAsync,
    Enum_Clone,
    Enum_Skip
};
static IEnumWbemClassObject Enum = { &EnumVtbl };

typedef struct _MARSHAL_THREAD
{
    IStream *SinkStream;
    IStream *SinkUnknownStream;
    IStream *EnumStream;
    HRESULT SinkStatus;
    HRESULT SinkUnknownStatus;
    HRESULT EnumStatus;
    HANDLE Ready;
    HANDLE Stop;
} MARSHAL_THREAD;

static
DWORD
WINAPI
MarshalThread(void *Parameter)
{
    MARSHAL_THREAD *Thread = Parameter;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    Thread->SinkStatus = CoMarshalInterThreadInterfaceInStream(&IID_IWbemObjectSink, (IUnknown *)&Sink,
                                                               &Thread->SinkStream);
    Thread->SinkUnknownStatus = CoMarshalInterThreadInterfaceInStream(&IID_IUnknown, (IUnknown *)&Sink,
                                                                      &Thread->SinkUnknownStream);
    Thread->EnumStatus = CoMarshalInterThreadInterfaceInStream(&IID_IEnumWbemClassObject, (IUnknown *)&Enum,
                                                               &Thread->EnumStream);
    SetEvent(Thread->Ready);
    WaitForSingleObject(Thread->Stop, INFINITE);
    CoUninitialize();
    return 0;
}

static
void
CheckRegistration(void)
{
    WCHAR Key[128], Value[64];
    LONG Size, Error;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Registrations); Index++)
    {
        swprintf(Key, ARRAYSIZE(Key), L"Interface\\%ls\\ProxyStubClsid32", Registrations[Index].Iid);
        Size = sizeof(Value);
        Value[0] = 0;
        Error = RegQueryValueW(HKEY_CLASSES_ROOT, Key, Value, &Size);
        ok(Error == ERROR_SUCCESS && !_wcsicmp(Value, Registrations[Index].Proxy), "%ls: proxy class %ls (%ld)\n",
           Registrations[Index].Name, Value, Error);
        swprintf(Key, ARRAYSIZE(Key), L"Interface\\%ls\\NumMethods", Registrations[Index].Iid);
        Size = sizeof(Value);
        Value[0] = 0;
        Error = RegQueryValueW(HKEY_CLASSES_ROOT, Key, Value, &Size);
        ok(Error == ERROR_SUCCESS && !wcscmp(Value, Registrations[Index].Methods), "%ls: %ls methods (%ld)\n",
           Registrations[Index].Name, Value, Error);
    }
}

static
void
CheckSink(IWbemObjectSink *Remote, const char *Name)
{
    LONG Calls = SinkStatusCalls;
    BSTR Text = SysAllocString(L"status text");
    HRESULT hr;

    ok(Remote != &Sink, "%s: the sink was not marshalled\n", Name);
    hr = IWbemObjectSink_SetStatus(Remote, WBEM_STATUS_PROGRESS, WBEM_E_CALL_CANCELLED, Text, NULL);
    ok(hr == WBEM_S_FALSE, "%s: SetStatus returned 0x%08lx\n", Name, hr);
    ok(SinkStatusCalls == Calls + 1, "%s: the sink got %ld calls\n", Name, SinkStatusCalls - Calls);
    ok(SinkFlags == WBEM_STATUS_PROGRESS, "%s: flags %ld\n", Name, SinkFlags);
    ok(SinkResult == WBEM_E_CALL_CANCELLED, "%s: result 0x%08lx\n", Name, SinkResult);
    ok(!wcscmp(SinkText, L"status text"), "%s: text %ls\n", Name, SinkText);
    ok(SinkObject == NULL, "%s: object %p\n", Name, SinkObject);
    ok(SinkThread != GetCurrentThreadId(), "%s: the sink ran in the calling apartment\n", Name);
    SysFreeString(Text);

    hr = IWbemObjectSink_SetStatus(Remote, WBEM_STATUS_COMPLETE, WBEM_S_NO_ERROR, NULL, NULL);
    ok(hr == WBEM_S_FALSE, "%s: SetStatus without a text returned 0x%08lx\n", Name, hr);
    ok(!wcscmp(SinkText, L"(null)"), "%s: text %ls\n", Name, SinkText);
}

START_TEST(Marshal)
{
    MARSHAL_THREAD Thread = { 0 };
    IWbemClassObject *Objects[3];
    IEnumWbemClassObject *RemoteEnum = NULL;
    IWbemObjectSink *Remote = NULL;
    IUnknown *Unknown = NULL;
    ULONG Returned;
    HANDLE Handle;
    HRESULT hr;

    CheckRegistration();

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%08lx\n", hr);
    Thread.Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread.Stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    Handle = CreateThread(NULL, 0, MarshalThread, &Thread, 0, NULL);
    WaitForSingleObject(Thread.Ready, INFINITE);

    ok(Thread.SinkStatus == S_OK, "Marshalling IWbemObjectSink returned 0x%08lx\n", Thread.SinkStatus);
    if (Thread.SinkStatus == S_OK)
    {
        hr = CoGetInterfaceAndReleaseStream(Thread.SinkStream, &IID_IWbemObjectSink, (void **)&Remote);
        ok(hr == S_OK, "Unmarshalling IWbemObjectSink returned 0x%08lx\n", hr);
        if (hr == S_OK)
        {
            CheckSink(Remote, "IWbemObjectSink");
            IWbemObjectSink_Release(Remote);
        }
    }

    ok(Thread.SinkUnknownStatus == S_OK, "Marshalling IUnknown returned 0x%08lx\n", Thread.SinkUnknownStatus);
    hr = CoGetInterfaceAndReleaseStream(Thread.SinkUnknownStream, &IID_IUnknown, (void **)&Unknown);
    ok(hr == S_OK, "Unmarshalling IUnknown returned 0x%08lx\n", hr);
    if (hr == S_OK)
    {
        hr = IUnknown_QueryInterface(Unknown, &IID_IWbemObjectSink, (void **)&Remote);
        ok(hr == S_OK, "The proxy returned 0x%08lx for IWbemObjectSink\n", hr);
        if (hr == S_OK)
        {
            CheckSink(Remote, "IUnknown");
            IWbemObjectSink_Release(Remote);
        }
        IUnknown_Release(Unknown);
    }

    ok(Thread.EnumStatus == S_OK, "Marshalling IEnumWbemClassObject returned 0x%08lx\n", Thread.EnumStatus);
    if (Thread.EnumStatus == S_OK)
    {
        hr = CoGetInterfaceAndReleaseStream(Thread.EnumStream, &IID_IEnumWbemClassObject, (void **)&RemoteEnum);
        ok(hr == S_OK, "Unmarshalling IEnumWbemClassObject returned 0x%08lx\n", hr);
        if (hr == S_OK)
        {
            hr = IEnumWbemClassObject_Reset(RemoteEnum);
            ok(hr == WBEM_E_INVALID_OPERATION, "Reset returned 0x%08lx\n", hr);
            hr = IEnumWbemClassObject_Skip(RemoteEnum, -1, 7);
            ok(hr == WBEM_S_FALSE, "Skip returned 0x%08lx\n", hr);
            Returned = 9;
            memset(Objects, 0, sizeof(Objects));
            hr = IEnumWbemClassObject_Next(RemoteEnum, 5, 3, Objects, &Returned);
            ok(hr == WBEM_S_FALSE, "Next returned 0x%08lx\n", hr);
            ok(Returned == 0, "Next returned %lu objects\n", Returned);
            IEnumWbemClassObject_Release(RemoteEnum);
        }
    }

    SetEvent(Thread.Stop);
    WaitForSingleObject(Handle, INFINITE);
    CloseHandle(Handle);
    CloseHandle(Thread.Ready);
    CloseHandle(Thread.Stop);
    CoUninitialize();
}
