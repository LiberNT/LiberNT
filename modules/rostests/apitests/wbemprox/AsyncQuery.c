/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the objects and the final status of asynchronous queries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"

typedef struct _TEST_SINK
{
    IWbemObjectSink IWbemObjectSink_iface;
    LONG References;
    LONG Objects;
    LONG Finished;
    HRESULT Status;
    HANDLE Ended;
} TEST_SINK;

static
HRESULT
WINAPI
Sink_QueryInterface(IWbemObjectSink *Iface, REFIID Iid, void **Result)
{
    *Result = NULL;
    if (!IsEqualGUID(Iid, &IID_IUnknown) && !IsEqualGUID(Iid, &IID_IWbemObjectSink))
        return E_NOINTERFACE;
    *Result = Iface;
    IWbemObjectSink_AddRef(Iface);
    return S_OK;
}

static
ULONG
WINAPI
Sink_AddRef(IWbemObjectSink *Iface)
{
    return InterlockedIncrement(&CONTAINING_RECORD(Iface, TEST_SINK, IWbemObjectSink_iface)->References);
}

static
ULONG
WINAPI
Sink_Release(IWbemObjectSink *Iface)
{
    return InterlockedDecrement(&CONTAINING_RECORD(Iface, TEST_SINK, IWbemObjectSink_iface)->References);
}

static
HRESULT
WINAPI
Sink_Indicate(IWbemObjectSink *Iface, LONG Count, IWbemClassObject **Objects)
{
    InterlockedExchangeAdd(&CONTAINING_RECORD(Iface, TEST_SINK, IWbemObjectSink_iface)->Objects, Count);
    return S_OK;
}

static
HRESULT
WINAPI
Sink_SetStatus(IWbemObjectSink *Iface, LONG Flags, HRESULT Result, BSTR Text, IWbemClassObject *Object)
{
    TEST_SINK *Sink = CONTAINING_RECORD(Iface, TEST_SINK, IWbemObjectSink_iface);

    if (Flags == WBEM_STATUS_COMPLETE)
    {
        Sink->Status = Result;
        InterlockedIncrement(&Sink->Finished);
        SetEvent(Sink->Ended);
    }
    return S_OK;
}

static const IWbemObjectSinkVtbl SinkVtbl =
{
    Sink_QueryInterface, Sink_AddRef, Sink_Release, Sink_Indicate, Sink_SetStatus
};

/* Windows can release a sink after the query, the cancel and the services are gone, so no sink is freed or reused */
static
HRESULT
Start(IWbemServices *Services, TEST_SINK **Result, const WCHAR *Language, const WCHAR *Query)
{
    static TEST_SINK Sinks[32];
    static ULONG Used;
    TEST_SINK *Sink = &Sinks[Used++];
    BSTR LanguageText = Language ? SysAllocString(Language) : NULL, QueryText = Query ? SysAllocString(Query) : NULL;
    HRESULT hr;

    *Result = Sink;
    Sink->IWbemObjectSink_iface.lpVtbl = &SinkVtbl;
    Sink->References = 1;
    Sink->Status = UNTOUCHED_HR;
    Sink->Ended = CreateEventW(NULL, TRUE, FALSE, NULL);
    hr = IWbemServices_ExecQueryAsync(Services, LanguageText, QueryText, 0, NULL, &Sink->IWbemObjectSink_iface);
    SysFreeString(LanguageText);
    SysFreeString(QueryText);
    return hr;
}

static const struct
{
    const WCHAR *Namespace;
    const WCHAR *Language;
    const WCHAR *Query;
    HRESULT Status;
    LONG AtLeast;
    LONG AtMost;
} Queries[] =
{
    { L"root\\cimv2", L"WQL", L"SELECT Primary FROM Win32_OperatingSystem", S_OK, 1, 1 },
    { L"root\\cimv2", L"wql", L"SELECT Handle FROM Win32_Process", S_OK, 2, MAXLONG },
    { L"root\\cimv2", L"WQL", L"SELECT * FROM Win32_Process WHERE ProcessId=3", S_OK, 0, 0 },
    { L"root", L"WQL", L"SELECT * FROM __NAMESPACE", S_OK, 0, MAXLONG },
    { L"root\\cimv2", L"WQL", L"SELECT * FROM __SystemSecurity", S_OK, 1, 1 },
    { L"root\\default", L"WQL", L"SELECT * FROM __SystemSecurity", S_OK, 1, 1 },
    { L"root\\cimv2", L"WQL", L"SELECT * FROM __QUALIFIERS", WBEM_E_INVALID_CLASS, 0, 0 },
    { L"root\\cimv2", L"WQL", L"SELECT * FROM Lnt_Missing", WBEM_E_INVALID_CLASS, 0, 0 },
    { L"root\\cimv2", L"WQL", L"SELECT nonsense", WBEM_E_INVALID_QUERY, 0, 0 },
    { L"root\\cimv2", L"SQL", L"SELECT Primary FROM Win32_OperatingSystem", WBEM_E_INVALID_QUERY_TYPE, 0, 0 },
};

static const struct
{
    const WCHAR *Language;
    const WCHAR *Query;
} Invalid[] =
{
    { L"WQL", NULL },
    { L"WQL", L"" },
    { NULL, L"SELECT * FROM Win32_OperatingSystem" },
};

static
VOID
TestInvalid(IWbemServices *Services)
{
    TEST_SINK *Sink;
    HRESULT hr;
    ULONG i;

    for (i = 0; i < _countof(Invalid); i++)
    {
        winetest_push_context("invalid %lu", i);
        hr = Start(Services, &Sink, Invalid[i].Language, Invalid[i].Query);
        ok_hex(hr, WBEM_E_INVALID_PARAMETER);
        if (SUCCEEDED(hr))
            IWbemServices_CancelAsyncCall(Services, &Sink->IWbemObjectSink_iface);
        ok_long(Sink->Finished, 0);
        ok_long(Sink->References, 1);
        CloseHandle(Sink->Ended);
        winetest_pop_context();
    }
}

static
VOID
TestRepositoryObject(IWbemServices *Services)
{
    IWbemServices *Child;
    TEST_SINK *Sink;
    HRESULT hr;

    WmiDeleteNamespace(Services, L"LntAsyncQuery");
    hr = WmiCreateNamespace(Services, L"LntAsyncQuery");
    if (hr == WBEM_E_ACCESS_DENIED)
    {
        skip("Creating a namespace needs an administrator\n");
        return;
    }
    ok_hex(hr, S_OK);
    hr = Start(Services, &Sink, L"WQL", L"SELECT * FROM __NAMESPACE WHERE Name='LntAsyncQuery'");
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        ok_long(WaitForSingleObject(Sink->Ended, INFINITE), WAIT_OBJECT_0);
        ok_hex(IWbemServices_CancelAsyncCall(Services, &Sink->IWbemObjectSink_iface), S_OK);
        ok_hex(Sink->Status, S_OK);
        ok_long(Sink->Objects, 1);
    }
    CloseHandle(Sink->Ended);
    Child = WmiConnect(L"root\\cimv2\\LntAsyncQuery", &hr);
    ok_hex(hr, S_OK);
    if (Child)
    {
        TestInvalid(Child);
        IWbemServices_Release(Child);
    }
    ok_hex(WmiDeleteNamespace(Services, L"LntAsyncQuery"), S_OK);
}

START_TEST(AsyncQuery)
{
    IWbemServices *Services;
    TEST_SINK *Sink;
    LONG Expected;
    BSTR Class;
    HRESULT hr;
    ULONG i;

    ok_hex(WmiInitialize(), S_OK);
    for (i = 0; i < _countof(Queries); i++)
    {
        winetest_push_context("%ls: %ls", Queries[i].Language, Queries[i].Query);
        Services = WmiConnect(Queries[i].Namespace, &hr);
        ok_hex(hr, S_OK);
        if (!Services)
        {
            winetest_pop_context();
            continue;
        }
        hr = Start(Services, &Sink, Queries[i].Language, Queries[i].Query);
        ok_hex(hr, S_OK);
        if (SUCCEEDED(hr))
        {
            ok_long(WaitForSingleObject(Sink->Ended, INFINITE), WAIT_OBJECT_0);
            ok_hex(IWbemServices_CancelAsyncCall(Services, &Sink->IWbemObjectSink_iface), S_OK);
            ok_hex(Sink->Status, Queries[i].Status);
            ok_long(Sink->Finished, 1);
            ok(Sink->Objects >= Queries[i].AtLeast && Sink->Objects <= Queries[i].AtMost, "%ld objects\n", Sink->Objects);
            if (wcsstr(Queries[i].Query, L"FROM __") && Queries[i].Status == S_OK)
            {
                ok_hex(WmiQuery(Services, Queries[i].Query, &Expected), S_OK);
                ok_long(Sink->Objects, Expected);
            }
        }
        CloseHandle(Sink->Ended);
        IWbemServices_Release(Services);
        winetest_pop_context();
    }
    Services = WmiConnect(L"root\\cimv2", &hr);
    ok_hex(hr, S_OK);
    if (Services)
    {
        Class = SysAllocString(L"__SystemSecurity");
        ok_hex(IWbemServices_DeleteClass(Services, Class, 0, NULL, NULL), WBEM_E_INVALID_OPERATION);
        SysFreeString(Class);
        TestInvalid(Services);
        TestRepositoryObject(Services);
        IWbemServices_Release(Services);
    }
    CoUninitialize();
}
