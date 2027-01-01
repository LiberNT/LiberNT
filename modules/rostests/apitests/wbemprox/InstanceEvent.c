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
    LONG Events;
    HANDLE Released;
    LONG Finishes;
    IWbemServices *Services;
    HRESULT Cancelled;
    HANDLE Resume;
    HANDLE Resumed;
} EVENT_SINK;

static WCHAR ChildPath[MAX_PATH];
static const WCHAR *ChildName;
static WCHAR CreationQuery[512];
static const WCHAR RegistryQuery[] = L"SELECT * FROM RegistryTreeChangeEvent WHERE Hive = 'HKEY_LOCAL_MACHINE' "
                                     L"AND RootPath = 'SOFTWARE\\\\Microsoft'";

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
    HANDLE Released = SinkFromIface(Iface)->Released;
    LONG Refs = InterlockedDecrement(&SinkFromIface(Iface)->Refs);

    if (Refs == 1)
        SetEvent(Released);
    return Refs;
}

static HRESULT STDMETHODCALLTYPE
Sink_Indicate(IWbemObjectSink *Iface, LONG Count, IWbemClassObject **Objects)
{
    EVENT_SINK *Sink = SinkFromIface(Iface);

    if (InterlockedIncrement(&Sink->Events) == 1 && Sink->Services)
        Sink->Cancelled = IWbemServices_CancelAsyncCall(Sink->Services, Iface);
    if (Count == 1 && !Sink->Event)
    {
        IWbemClassObject_AddRef(Objects[0]);
        Sink->Event = Objects[0];
        SetEvent(Sink->Arrived);
    }
    if (Sink->Resume)
    {
        ok(WaitForSingleObject(Sink->Resume, LOST_EVENT) == WAIT_OBJECT_0, "the cancel waited for the sink\n");
        SetEvent(Sink->Resumed);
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
        InterlockedIncrement(&Sink->Finishes);
        ResetEvent(Sink->Released);
        SetEvent(Sink->Finished);
    }
    return WBEM_S_NO_ERROR;
}

static IWbemObjectSinkVtbl SinkVtbl =
{
    Sink_QueryInterface, Sink_AddRef, Sink_Release, Sink_Indicate, Sink_SetStatus
};

static void
CloseSinkEvents(EVENT_SINK *Sink)
{
    if (Sink->Arrived)
        CloseHandle(Sink->Arrived);
    if (Sink->Finished)
        CloseHandle(Sink->Finished);
    if (Sink->Released)
        CloseHandle(Sink->Released);
    if (Sink->Resumed)
        CloseHandle(Sink->Resumed);
    if (Sink->Resume)
        CloseHandle(Sink->Resume);
}

static BOOL
CreateSinkEvents(EVENT_SINK *Sink)
{
    if ((Sink->Arrived = CreateEventW(NULL, TRUE, FALSE, NULL)) &&
        (Sink->Finished = CreateEventW(NULL, TRUE, FALSE, NULL)) &&
        (Sink->Released = CreateEventW(NULL, TRUE, FALSE, NULL)) &&
        (Sink->Resumed = CreateEventW(NULL, TRUE, FALSE, NULL)))
    {
        return TRUE;
    }
    ok(0, "CreateEvent failed with %lu\n", GetLastError());
    CloseSinkEvents(Sink);
    return FALSE;
}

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

static BOOL
StopChild(HANDLE Process)
{
    BOOL Stopped = TerminateProcess(Process, 0);

    ok(Stopped, "TerminateProcess failed with %lu\n", GetLastError());
    if (Stopped)
        WaitForSingleObject(Process, INFINITE);
    CloseHandle(Process);
    return Stopped;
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
        if (StopChild(Process))
        {
            hr = IEnumWbemClassObject_Next(Enum, LOST_EVENT, 1, &Event, &Returned);
            ok(hr == S_OK, "got 0x%08lx\n", hr);
            ok(Returned == 1, "got %lu objects\n", Returned);
            if (Event)
            {
                CheckEvent(Event, L"__InstanceDeletionEvent", ProcessId);
                IWbemClassObject_Release(Event);
            }
        }
    }
    IEnumWbemClassObject_Release(Enum);
}

static void
TestSink(IWbemServices *Services, const WCHAR *Class, BOOL Deletion)
{
    EVENT_SINK Sink = { { &SinkVtbl }, 1 };
    BSTR Language, Text;
    WCHAR Query[512];
    DWORD ProcessId = 0, Wait;
    HANDLE Process = NULL;
    HRESULT hr;
    BOOL Changed;

    if (!CreateSinkEvents(&Sink))
        return;
    if (Deletion && !(Process = StartChild(&ProcessId)))
    {
        CloseSinkEvents(&Sink);
        return;
    }
    Sink.Status = UNTOUCHED_HR;
    StringCchPrintfW(Query, _countof(Query), L"select * from %ls within 1 where TargetInstance ISA 'Win32_Process' "
                     L"and TargetInstance.Name = '%ls'", Class, ChildName);
    Language = SysAllocString(L"WQL");
    Text = SysAllocString(Query);
    hr = IWbemServices_ExecNotificationQueryAsync(Services, Language, Text, 0, NULL, &Sink.IWbemObjectSink_iface);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        if (Deletion)
        {
            Changed = StopChild(Process);
            Process = NULL;
        }
        else
        {
            Process = StartChild(&ProcessId);
            Changed = Process != NULL;
        }
        if (Changed)
        {
            Wait = WaitForSingleObject(Sink.Arrived, LOST_EVENT);
            ok(Wait == WAIT_OBJECT_0, "%ls did not arrive\n", Class);
        }
        if (Sink.Event)
            CheckEvent(Sink.Event, Class, ProcessId);
        hr = IWbemServices_CancelAsyncCall(Services, &Sink.IWbemObjectSink_iface);
        ok(hr == S_OK, "got 0x%08lx\n", hr);
        Wait = WaitForSingleObject(Sink.Finished, LOST_EVENT);
        ok(Wait == WAIT_OBJECT_0, "the query did not finish\n");
        ok(Sink.Status == WBEM_E_CALL_CANCELLED, "got 0x%08lx\n", Sink.Status);
        Wait = WaitForSingleObject(Sink.Released, LOST_EVENT);
        ok(Wait == WAIT_OBJECT_0, "the sink is still in use\n");
        ok(Sink.Finishes == 1, "got %ld final statuses\n", Sink.Finishes);
    }
    if (Process)
        StopChild(Process);
    if (Sink.Event)
        IWbemClassObject_Release(Sink.Event);
    SysFreeString(Text);
    SysFreeString(Language);
    CloseSinkEvents(&Sink);
}

static HRESULT
WatchAsync(IWbemServices *Services, const WCHAR *Text, EVENT_SINK *Sink)
{
    BSTR Language = SysAllocString(L"WQL"), Query = SysAllocString(Text);
    HRESULT hr;

    hr = IWbemServices_ExecNotificationQueryAsync(Services, Language, Query, 0, NULL, &Sink->IWbemObjectSink_iface);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    SysFreeString(Language);
    SysFreeString(Query);
    return hr;
}

static BOOL
WaitWithCalls(HANDLE Event)
{
    DWORD Index;

    return CoWaitForMultipleHandles(COWAIT_DEFAULT, LOST_EVENT, 1, &Event, &Index) == S_OK;
}

static void
CheckCancelled(EVENT_SINK *Sink)
{
    ok(WaitWithCalls(Sink->Finished), "the query did not finish\n");
    ok(Sink->Status == WBEM_E_CALL_CANCELLED, "got 0x%08lx\n", Sink->Status);
    ok(WaitWithCalls(Sink->Released), "the sink is still in use\n");
    ok(Sink->Finishes == 1, "got %ld final statuses\n", Sink->Finishes);
}

static void
CancelWatch(IWbemServices *Services, EVENT_SINK *Sink)
{
    HRESULT hr = IWbemServices_CancelAsyncCall(Services, &Sink->IWbemObjectSink_iface);

    ok(hr == S_OK, "got 0x%08lx\n", hr);
    CheckCancelled(Sink);
}

static void
CancelIdle(IWbemServices *Services, EVENT_SINK *Sink)
{
    if (SUCCEEDED(WatchAsync(Services, RegistryQuery, Sink)))
        CancelWatch(Services, Sink);
}

static void
CancelFromSink(IWbemServices *Services, EVENT_SINK *Sink)
{
    DWORD ProcessId;
    HANDLE Process;

    Sink->Services = Services;
    if (FAILED(WatchAsync(Services, CreationQuery, Sink)))
        return;
    Process = StartChild(&ProcessId);
    if (!Process)
    {
        CancelWatch(Services, Sink);
        return;
    }
    ok(WaitWithCalls(Sink->Arrived), "the event did not arrive\n");
    ok(Sink->Cancelled == S_OK, "got 0x%08lx\n", Sink->Cancelled);
    CheckCancelled(Sink);
    StopChild(Process);
}

static void
CancelPostedEvent(IWbemServices *Services, EVENT_SINK *Sink)
{
    DWORD ProcessId, Wait;
    HANDLE Process;
    MSG Message;
    HRESULT hr;

    if (FAILED(WatchAsync(Services, CreationQuery, Sink)))
        return;
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    Process = StartChild(&ProcessId);
    if (!Process)
    {
        CancelWatch(Services, Sink);
        return;
    }
    Wait = MsgWaitForMultipleObjects(0, NULL, FALSE, LOST_EVENT, QS_ALLPOSTMESSAGE);
    ok(Wait == WAIT_OBJECT_0, "got %lu\n", Wait);
    ok(Sink->Events == 0, "got %ld events\n", Sink->Events);
    hr = IWbemServices_CancelAsyncCall(Services, &Sink->IWbemObjectSink_iface);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    ok(Sink->Events != 0, "the posted event did not arrive\n");
    CheckCancelled(Sink);
    StopChild(Process);
}

static void
CancelBusySink(IWbemServices *Services, EVENT_SINK *Sink)
{
    DWORD ProcessId;
    HANDLE Process;
    HRESULT hr;

    Sink->Resume = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Sink->Resume != NULL, "CreateEvent failed with %lu\n", GetLastError());
    if (!Sink->Resume || FAILED(WatchAsync(Services, CreationQuery, Sink)))
        return;
    Process = StartChild(&ProcessId);
    if (!Process)
    {
        CancelWatch(Services, Sink);
        return;
    }
    ok(WaitWithCalls(Sink->Arrived), "the event did not arrive\n");
    hr = IWbemServices_CancelAsyncCall(Services, &Sink->IWbemObjectSink_iface);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    SetEvent(Sink->Resume);
    CheckCancelled(Sink);
    ok(WaitWithCalls(Sink->Resumed), "the sink did not return\n");
    StopChild(Process);
}

static void
ReleaseEnumerator(IWbemServices *Services, EVENT_SINK *Sink)
{
    IEnumWbemClassObject *Enum;
    HRESULT hr;

    hr = EventQuery(Services, CreationQuery, &Enum);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
        IEnumWbemClassObject_Release(Enum);
}

static void
LeaveWatch(IWbemServices *Services, EVENT_SINK *Sink)
{
    WatchAsync(Services, RegistryQuery, Sink);
}

typedef struct _CANCEL_TEST
{
    const char *Name;
    void (*Run)(IWbemServices *Services, EVENT_SINK *Sink);
    DWORD Model;
    EVENT_SINK Sink;
} CANCEL_TEST;

static DWORD WINAPI
CancelThread(void *Parameter)
{
    CANCEL_TEST *Test = Parameter;
    IWbemServices *Services;
    HRESULT hr;

    hr = CoInitializeEx(NULL, Test->Model);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (FAILED(hr))
        return 0;
    Services = WmiConnect(L"ROOT\\CIMV2", &hr);
    ok(Services != NULL, "cannot connect: 0x%08lx\n", hr);
    if (Services)
    {
        Test->Run(Services, &Test->Sink);
        IWbemServices_Release(Services);
    }
    CoUninitialize();
    return 0;
}

static void
TestCancel(void)
{
    static CANCEL_TEST Tests[] =
    {
        { "idle, MTA", CancelIdle, COINIT_MULTITHREADED },
        { "idle, STA", CancelIdle, COINIT_APARTMENTTHREADED },
        { "from the sink, MTA", CancelFromSink, COINIT_MULTITHREADED },
        { "from the sink, STA", CancelFromSink, COINIT_APARTMENTTHREADED },
        { "posted event, STA", CancelPostedEvent, COINIT_APARTMENTTHREADED },
        { "busy sink, MTA", CancelBusySink, COINIT_MULTITHREADED },
        { "enumerator, MTA", ReleaseEnumerator, COINIT_MULTITHREADED },
        { "enumerator, STA", ReleaseEnumerator, COINIT_APARTMENTTHREADED },
        { "not cancelled, STA", LeaveWatch, COINIT_APARTMENTTHREADED },
    };
    HANDLE Threads[_countof(Tests)] = { NULL }, Started[_countof(Tests)];
    ULONG Index, Count = 0;
    DWORD Wait;

    StringCchPrintfW(CreationQuery, _countof(CreationQuery), L"SELECT * FROM __InstanceCreationEvent WITHIN 1 WHERE "
                     L"TargetInstance ISA 'Win32_Process' AND TargetInstance.Name = '%ls'", ChildName);
    for (Index = 0; Index < _countof(Tests); Index++)
    {
        EVENT_SINK *Sink = &Tests[Index].Sink;

        Sink->IWbemObjectSink_iface.lpVtbl = &SinkVtbl;
        Sink->Refs = 1;
        Sink->Status = Sink->Cancelled = UNTOUCHED_HR;
        if (!CreateSinkEvents(Sink))
            continue;
        Threads[Index] = CreateThread(NULL, 0, CancelThread, &Tests[Index], 0, NULL);
        ok(Threads[Index] != NULL, "%s: CreateThread failed with %lu\n", Tests[Index].Name, GetLastError());
        if (Threads[Index])
            Started[Count++] = Threads[Index];
        else
            CloseSinkEvents(Sink);
    }
    if (Count)
        WaitForMultipleObjects(Count, Started, TRUE, LOST_EVENT);
    for (Index = 0; Index < _countof(Tests); Index++)
    {
        EVENT_SINK *Sink = &Tests[Index].Sink;

        if (!Threads[Index])
            continue;
        Wait = WaitForSingleObject(Threads[Index], 0);
        ok(Wait == WAIT_OBJECT_0, "%s: the thread is blocked\n", Tests[Index].Name);
        CloseHandle(Threads[Index]);
        if (Wait != WAIT_OBJECT_0)
            continue;
        if (Tests[Index].Model == COINIT_APARTMENTTHREADED)
            ok(Sink->Refs == 1, "%s: got %ld references\n", Tests[Index].Name, Sink->Refs);
        if (Sink->Event)
            IWbemClassObject_Release(Sink->Event);
        CloseSinkEvents(Sink);
    }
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
        TestCancel();
    }
    if (Services)
        IWbemServices_Release(Services);
    CoUninitialize();
    DeleteFileW(ChildPath);
}
