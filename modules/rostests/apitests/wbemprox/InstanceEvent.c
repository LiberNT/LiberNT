/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests event queries for the objects of a class that appear and disappear
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"
#include <strsafe.h>

/* Ends a wait that has already failed; no check depends on its length. */
#define LOST_EVENT (60 * 1000)

typedef struct _EVENT_SINK
{
    IWbemObjectSink IWbemObjectSink_iface;
    LONG Refs;
    HANDLE Arrived;
    HANDLE Finished;
    IWbemClassObject *Event;
    LONG Flags;
    HRESULT Status;
} EVENT_SINK;

static WCHAR ChildPath[MAX_PATH];
static const WCHAR *ChildName;

static EVENT_SINK *
SinkFromIface(IWbemObjectSink *Iface)
{
    return CONTAINING_RECORD(Iface, EVENT_SINK, IWbemObjectSink_iface);
}

static HRESULT STDMETHODCALLTYPE
Sink_QueryInterface(IWbemObjectSink *Iface, REFIID Iid, void **Result)
{
    *Result = NULL;
    if (!IsEqualGUID(Iid, &IID_IUnknown) && !IsEqualGUID(Iid, &IID_IWbemObjectSink))
        return E_NOINTERFACE;
    *Result = Iface;
    InterlockedIncrement(&SinkFromIface(Iface)->Refs);
    return S_OK;
}

static ULONG STDMETHODCALLTYPE
Sink_AddRef(IWbemObjectSink *Iface)
{
    return InterlockedIncrement(&SinkFromIface(Iface)->Refs);
}

static ULONG STDMETHODCALLTYPE
Sink_Release(IWbemObjectSink *Iface)
{
    return InterlockedDecrement(&SinkFromIface(Iface)->Refs);
}

static HRESULT STDMETHODCALLTYPE
Sink_Indicate(IWbemObjectSink *Iface, LONG Count, IWbemClassObject **Objects)
{
    EVENT_SINK *Sink = SinkFromIface(Iface);

    if (Count == 1 && !Sink->Event)
    {
        IWbemClassObject_AddRef(Objects[0]);
        Sink->Event = Objects[0];
        SetEvent(Sink->Arrived);
    }
    return WBEM_S_NO_ERROR;
}

static HRESULT STDMETHODCALLTYPE
Sink_SetStatus(IWbemObjectSink *Iface, LONG Flags, HRESULT Result, BSTR Parameter, IWbemClassObject *Object)
{
    EVENT_SINK *Sink = SinkFromIface(Iface);

    if (Flags == WBEM_STATUS_COMPLETE)
    {
        Sink->Flags = Flags;
        Sink->Status = Result;
        SetEvent(Sink->Finished);
    }
    return WBEM_S_NO_ERROR;
}

static IWbemObjectSinkVtbl SinkVtbl =
{
    Sink_QueryInterface, Sink_AddRef, Sink_Release, Sink_Indicate, Sink_SetStatus
};

static HRESULT
EventQuery(IWbemServices *Services, const WCHAR *Text, IEnumWbemClassObject **Enum)
{
    BSTR Language = SysAllocString(L"WQL"), Query = SysAllocString(Text);
    HRESULT hr;

    *Enum = NULL;
    hr = IWbemServices_ExecNotificationQuery(Services, Language, Query,
                                             WBEM_FLAG_RETURN_IMMEDIATELY | WBEM_FLAG_FORWARD_ONLY, NULL, Enum);
    SysFreeString(Language);
    SysFreeString(Query);
    return hr;
}

static HANDLE
StartChild(DWORD *ProcessId)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;

    if (!CreateProcessW(ChildPath, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW, NULL, NULL, &Startup,
                        &Process))
    {
        ok(0, "CreateProcess(%ls) failed with %lu\n", ChildPath, GetLastError());
        return NULL;
    }
    CloseHandle(Process.hThread);
    *ProcessId = Process.dwProcessId;
    return Process.hProcess;
}

static void
StopChild(HANDLE Process)
{
    TerminateProcess(Process, 0);
    WaitForSingleObject(Process, INFINITE);
    CloseHandle(Process);
}

static void
CheckEvent(IWbemClassObject *Event, const WCHAR *Class, DWORD ProcessId)
{
    IWbemClassObject *Target = NULL;
    CIMTYPE Type = 0;
    VARIANT Value;
    HRESULT hr;

    WmiCheckString(Event, L"__CLASS", Class);
    WmiCheckString(Event, L"__SUPERCLASS", L"__InstanceOperationEvent");
    VariantInit(&Value);
    hr = IWbemClassObject_Get(Event, L"TIME_CREATED", 0, &Value, &Type, NULL);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    ok(Type == CIM_UINT64, "got type %ld\n", Type);
    ok(V_VT(&Value) == VT_BSTR, "got vt %u\n", V_VT(&Value));
    VariantClear(&Value);
    hr = IWbemClassObject_Get(Event, L"TargetInstance", 0, &Value, &Type, NULL);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    ok(Type == CIM_OBJECT, "got type %ld\n", Type);
    ok(V_VT(&Value) == VT_UNKNOWN, "got vt %u\n", V_VT(&Value));
    if (V_VT(&Value) == VT_UNKNOWN &&
        SUCCEEDED(IUnknown_QueryInterface(V_UNKNOWN(&Value), &IID_IWbemClassObject, (void **)&Target)))
    {
        WmiCheckString(Target, L"__CLASS", L"Win32_Process");
        WmiCheckString(Target, L"Name", ChildName);
        ok(WmiGetLong(Target, L"ProcessId", 0) == (LONG)ProcessId, "got process %ld, expected %lu\n",
           WmiGetLong(Target, L"ProcessId", 0), ProcessId);
        IWbemClassObject_Release(Target);
    }
    VariantClear(&Value);
}

static void
TestRejected(IWbemServices *Services)
{
    static const struct
    {
        const WCHAR *Query;
        HRESULT Expected;
    } Tests[] =
    {
        { L"SELECT * FROM __InstanceCreationEvent WHERE TargetInstance ISA 'Win32_Process'",
          WBEMESS_E_REGISTRATION_TOO_PRECISE },
        { L"SELECT * FROM __InstanceCreationEvent WITHIN 1 WHERE TargetInstance ISA 'LiberNT_NoSuchClass'",
          WBEM_E_INVALID_CLASS },
        { L"SELECT * FROM __InstanceCreationEvent WITHIN WHERE TargetInstance ISA 'Win32_Process'",
          WBEM_E_UNPARSABLE_QUERY },
        { L"SELECT * FROM __InstanceCreationEvent WITHIN 1 WHERE TargetInstance ISA", WBEM_E_UNPARSABLE_QUERY },
    };
    IEnumWbemClassObject *Enum;
    ULONG Index;
    HRESULT hr;

    for (Index = 0; Index < _countof(Tests); Index++)
    {
        hr = EventQuery(Services, Tests[Index].Query, &Enum);
        if (SUCCEEDED(hr))
        {
            IWbemClassObject *Object = NULL;
            ULONG Returned = 0;

            hr = IEnumWbemClassObject_Next(Enum, LOST_EVENT, 1, &Object, &Returned);
            if (Object)
                IWbemClassObject_Release(Object);
            IEnumWbemClassObject_Release(Enum);
        }
        ok(hr == Tests[Index].Expected, "%ls: got 0x%08lx, expected 0x%08lx\n", Tests[Index].Query, hr,
           Tests[Index].Expected);
    }

    /* The error of a query for every object of the namespace differs between runs. */
    hr = EventQuery(Services, L"SELECT * FROM __InstanceCreationEvent WITHIN 1", &Enum);
    if (SUCCEEDED(hr))
    {
        IWbemClassObject *Object = NULL;
        ULONG Returned = 0;

        hr = IEnumWbemClassObject_Next(Enum, LOST_EVENT, 1, &Object, &Returned);
        if (Object)
            IWbemClassObject_Release(Object);
        IEnumWbemClassObject_Release(Enum);
    }
    ok(FAILED(hr), "got 0x%08lx\n", hr);
}

static void
TestEnumerator(IWbemServices *Services)
{
    IEnumWbemClassObject *Enum, *Clone = NULL;
    IWbemClassObject *Event = NULL;
    WCHAR Query[512];
    DWORD ProcessId = 0;
    ULONG Returned;
    HANDLE Process;
    HRESULT hr;

    StringCchPrintfW(Query, _countof(Query), L"SELECT * FROM __InstanceOperationEvent WITHIN 1 WHERE "
                     L"TargetInstance ISA 'Win32_Process' AND TargetInstance.Name = '%ls' AND "
                     L"(__CLASS = '__InstanceCreationEvent' OR __CLASS = '__InstanceDeletionEvent')", ChildName);
    hr = EventQuery(Services, Query, &Enum);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    Returned = 0xdead;
    hr = IEnumWbemClassObject_Next(Enum, 0, 1, &Event, &Returned);
    ok(hr == WBEM_S_TIMEDOUT, "got 0x%08lx\n", hr);
    ok(Returned == 0, "got %lu objects\n", Returned);
    hr = IEnumWbemClassObject_Reset(Enum);
    ok(hr == WBEM_E_INVALID_OPERATION, "got 0x%08lx\n", hr);
    hr = IEnumWbemClassObject_Clone(Enum, &Clone);
    ok(hr == WBEM_E_INVALID_OPERATION, "got 0x%08lx\n", hr);

    Process = StartChild(&ProcessId);
    if (Process)
    {
        hr = IEnumWbemClassObject_Next(Enum, LOST_EVENT, 1, &Event, &Returned);
        ok(hr == S_OK, "got 0x%08lx\n", hr);
        ok(Returned == 1, "got %lu objects\n", Returned);
        if (Event)
        {
            CheckEvent(Event, L"__InstanceCreationEvent", ProcessId);
            IWbemClassObject_Release(Event);
            Event = NULL;
        }
        StopChild(Process);
        hr = IEnumWbemClassObject_Next(Enum, LOST_EVENT, 1, &Event, &Returned);
        ok(hr == S_OK, "got 0x%08lx\n", hr);
        ok(Returned == 1, "got %lu objects\n", Returned);
        if (Event)
        {
            CheckEvent(Event, L"__InstanceDeletionEvent", ProcessId);
            IWbemClassObject_Release(Event);
        }
    }
    IEnumWbemClassObject_Release(Enum);
}

static void
TestSink(IWbemServices *Services, const WCHAR *Class, BOOL Deletion)
{
    EVENT_SINK Sink = { { &SinkVtbl }, 1 };
    BSTR Language = SysAllocString(L"WQL"), Text;
    WCHAR Query[512];
    DWORD ProcessId = 0, Wait;
    HANDLE Process = NULL;
    HRESULT hr;

    Sink.Arrived = CreateEventW(NULL, TRUE, FALSE, NULL);
    Sink.Finished = CreateEventW(NULL, TRUE, FALSE, NULL);
    Sink.Status = UNTOUCHED_HR;
    StringCchPrintfW(Query, _countof(Query), L"select * from %ls within 1 where TargetInstance ISA 'Win32_Process' "
                     L"and TargetInstance.Name = '%ls'", Class, ChildName);
    Text = SysAllocString(Query);
    if (Deletion)
        Process = StartChild(&ProcessId);
    hr = IWbemServices_ExecNotificationQueryAsync(Services, Language, Text, 0, NULL, &Sink.IWbemObjectSink_iface);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        if (!Deletion)
            Process = StartChild(&ProcessId);
        else if (Process)
        {
            StopChild(Process);
            Process = NULL;
        }
        Wait = WaitForSingleObject(Sink.Arrived, LOST_EVENT);
        ok(Wait == WAIT_OBJECT_0, "%ls did not arrive\n", Class);
        if (Sink.Event)
            CheckEvent(Sink.Event, Class, ProcessId);
        hr = IWbemServices_CancelAsyncCall(Services, &Sink.IWbemObjectSink_iface);
        ok(hr == S_OK, "got 0x%08lx\n", hr);
        Wait = WaitForSingleObject(Sink.Finished, LOST_EVENT);
        ok(Wait == WAIT_OBJECT_0, "the query did not finish\n");
        ok(Sink.Status == WBEM_E_CALL_CANCELLED, "got 0x%08lx\n", Sink.Status);
    }
    if (Process)
        StopChild(Process);
    if (Sink.Event)
        IWbemClassObject_Release(Sink.Event);
    SysFreeString(Text);
    SysFreeString(Language);
    CloseHandle(Sink.Arrived);
    CloseHandle(Sink.Finished);
}

START_TEST(InstanceEvent)
{
    WCHAR Module[MAX_PATH], Directory[MAX_PATH];
    IWbemServices *Services;
    HRESULT hr;
    BOOL Copied;

    GetModuleFileNameW(NULL, Module, _countof(Module));
    GetTempPathW(_countof(Directory), Directory);
    StringCchPrintfW(ChildPath, _countof(ChildPath), L"%lsinstanceevent%lu.exe", Directory, GetCurrentProcessId());
    ChildName = ChildPath + wcslen(Directory);
    Copied = CopyFileW(Module, ChildPath, FALSE);
    ok(Copied, "cannot copy the test to %ls: %lu\n", ChildPath, GetLastError());

    hr = WmiInitialize();
    ok(SUCCEEDED(hr), "got 0x%08lx\n", hr);
    Services = WmiConnect(L"ROOT\\CIMV2", &hr);
    ok(Services != NULL, "cannot connect: 0x%08lx\n", hr);
    if (Copied && Services)
    {
        TestRejected(Services);
        TestEnumerator(Services);
        TestSink(Services, L"__InstanceCreationEvent", FALSE);
        TestSink(Services, L"__InstanceDeletionEvent", TRUE);
    }
    if (Services)
        IWbemServices_Release(Services);
    CoUninitialize();
    DeleteFileW(ChildPath);
}
