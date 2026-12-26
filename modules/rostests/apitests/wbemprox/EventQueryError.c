/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which event queries a sink can be given to
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"

typedef struct _TEST_SINK
{
    IWbemObjectSink IWbemObjectSink_iface;
    LONG References;
    LONG Events;
    HRESULT Status;
    HANDLE Ended;
} TEST_SINK;

static HRESULT WINAPI
Sink_QueryInterface(IWbemObjectSink *Iface, REFIID Iid, void **Result)
{
    *Result = NULL;
    if (!IsEqualGUID(Iid, &IID_IUnknown) && !IsEqualGUID(Iid, &IID_IWbemObjectSink))
        return E_NOINTERFACE;
    *Result = Iface;
    IWbemObjectSink_AddRef(Iface);
    return S_OK;
}

static ULONG WINAPI
Sink_AddRef(IWbemObjectSink *Iface)
{
    return InterlockedIncrement(&CONTAINING_RECORD(Iface, TEST_SINK, IWbemObjectSink_iface)->References);
}

static ULONG WINAPI
Sink_Release(IWbemObjectSink *Iface)
{
    return InterlockedDecrement(&CONTAINING_RECORD(Iface, TEST_SINK, IWbemObjectSink_iface)->References);
}

static HRESULT WINAPI
Sink_Indicate(IWbemObjectSink *Iface, LONG Count, IWbemClassObject **Objects)
{
    InterlockedExchangeAdd(&CONTAINING_RECORD(Iface, TEST_SINK, IWbemObjectSink_iface)->Events, Count);
    return S_OK;
}

static HRESULT WINAPI
Sink_SetStatus(IWbemObjectSink *Iface, LONG Flags, HRESULT Result, BSTR Text, IWbemClassObject *Object)
{
    TEST_SINK *Sink = CONTAINING_RECORD(Iface, TEST_SINK, IWbemObjectSink_iface);

    if (Flags == WBEM_STATUS_COMPLETE)
    {
        Sink->Status = Result;
        SetEvent(Sink->Ended);
    }
    return S_OK;
}

static const IWbemObjectSinkVtbl SinkVtbl =
{
    Sink_QueryInterface, Sink_AddRef, Sink_Release, Sink_Indicate, Sink_SetStatus
};

static const struct
{
    const char *Name;
    const WCHAR *Language;
    const WCHAR *Query;
    HRESULT Result;
} Queries[] =
{
    { "no query", L"WQL", L"this is no query", WBEM_E_UNPARSABLE_QUERY },
    { "no event class", L"WQL", L"SELECT * FROM Win32_Process", WBEM_E_NOT_EVENT_CLASS },
    { "missing class", L"WQL", L"SELECT * FROM Win32_NoSuch", WBEM_E_INVALID_CLASS },
    { "no interval", L"WQL", L"SELECT * FROM __InstanceCreationEvent WHERE TargetInstance ISA 'Win32_Process'",
      WBEMESS_E_REGISTRATION_TOO_PRECISE },
    { "other language", L"CQL", L"SELECT * FROM __InstanceCreationEvent WITHIN 1", WBEM_E_INVALID_QUERY_TYPE },
    { "empty query", L"WQL", L"", WBEM_E_UNPARSABLE_QUERY }
};

static
HRESULT
Subscribe(IWbemServices *Services, TEST_SINK *Sink, const WCHAR *Language, const WCHAR *Query)
{
    BSTR LanguageText = SysAllocString(Language), QueryText = SysAllocString(Query);
    HRESULT hr;

    memset(Sink, 0, sizeof(*Sink));
    Sink->IWbemObjectSink_iface.lpVtbl = &SinkVtbl;
    Sink->References = 1;
    Sink->Ended = CreateEventW(NULL, TRUE, FALSE, NULL);
    hr = IWbemServices_ExecNotificationQueryAsync(Services, LanguageText, QueryText, 0, NULL,
                                                  &Sink->IWbemObjectSink_iface);
    SysFreeString(LanguageText);
    SysFreeString(QueryText);
    return hr;
}

static
VOID
TestProviderEvent(IWbemServices *Services)
{
    TEST_SINK Sink;

    ok_hex(Subscribe(Services, &Sink, L"WQL", L"SELECT * FROM Win32_ProcessStartTrace"), S_OK);
    ok_hex(IWbemServices_CancelAsyncCall(Services, &Sink.IWbemObjectSink_iface), S_OK);
    ok_long(WaitForSingleObject(Sink.Ended, INFINITE), WAIT_OBJECT_0);
    ok_hex(Sink.Status, WBEM_E_CALL_CANCELLED);
    CloseHandle(Sink.Ended);
}

static
VOID
TestEventClass(IWbemServices *Services)
{
    BSTR Path = SysAllocString(L"__InstanceCreationEvent");
    IWbemClassObject *Class = NULL;
    VARIANT Value;

    ok_hex(IWbemServices_GetObject(Services, Path, 0, NULL, &Class, NULL), S_OK);
    SysFreeString(Path);
    if (!Class)
        return;
    VariantInit(&Value);
    ok_hex(IWbemClassObject_Get(Class, L"__SUPERCLASS", 0, &Value, NULL, NULL), S_OK);
    ok(V_VT(&Value) == VT_BSTR && !wcscmp(V_BSTR(&Value), L"__InstanceOperationEvent"), "Wrong base class\n");
    VariantClear(&Value);
    IWbemClassObject_Release(Class);
}

START_TEST(EventQueryError)
{
    IEnumWbemClassObject *Enum;
    IWbemServices *Services;
    BSTR Language, Query;
    TEST_SINK Sink;
    HRESULT hr;
    ULONG i;

    ok_hex(WmiInitialize(), S_OK);
    Services = WmiConnect(L"root\\cimv2", &hr);
    ok_hex(hr, S_OK);
    if (!Services)
        return;
    for (i = 0; i < _countof(Queries); i++)
    {
        winetest_push_context("%s", Queries[i].Name);
        Language = SysAllocString(Queries[i].Language);
        Query = SysAllocString(Queries[i].Query);
        Enum = NULL;
        ok_hex(IWbemServices_ExecNotificationQuery(Services, Language, Query,
                                                   WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, NULL, &Enum),
               Queries[i].Result);
        ok(!Enum, "An enumerator\n");
        SysFreeString(Language);
        SysFreeString(Query);
        hr = Subscribe(Services, &Sink, Queries[i].Language, Queries[i].Query);
        ok_hex(hr, Queries[i].Result);
        if (SUCCEEDED(hr))
            IWbemServices_CancelAsyncCall(Services, &Sink.IWbemObjectSink_iface);
        ok_long(Sink.Events, 0);
        CloseHandle(Sink.Ended);
        winetest_pop_context();
    }
    ok_hex(Subscribe(Services, &Sink, L"WQL",
                     L"SELECT * FROM __InstanceCreationEvent WITHIN 1 WHERE TargetInstance ISA 'Win32_Process'"), S_OK);
    ok_hex(IWbemServices_CancelAsyncCall(Services, &Sink.IWbemObjectSink_iface), S_OK);
    ok_long(WaitForSingleObject(Sink.Ended, INFINITE), WAIT_OBJECT_0);
    ok_hex(Sink.Status, WBEM_E_CALL_CANCELLED);
    CloseHandle(Sink.Ended);
    TestProviderEvent(Services);
    TestEventClass(Services);
    IWbemServices_Release(Services);
}
