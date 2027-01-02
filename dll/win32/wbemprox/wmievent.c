/*
 * PROJECT:     LiberNT WMI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Instance events: reports the objects of a class that appear, change and disappear
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <oleauto.h>
#include <wchar.h>
#include <assert.h>
#include "wmirepo.h"

#define WMI_EVENT_CREATION     0x1
#define WMI_EVENT_DELETION     0x2
#define WMI_EVENT_MODIFICATION 0x4

typedef struct _WMI_WATCH_ITEM
{
    WCHAR *Path;
    IWbemClassObject *Object;
} WMI_WATCH_ITEM;

typedef struct _WMI_SNAPSHOT
{
    ULONG Count;
    ULONG Capacity;
    WMI_WATCH_ITEM *Items;
} WMI_SNAPSHOT;

struct _WMI_WATCH
{
    LONG Refs;
    WMI_QUERY *Query;
    ULONG Kinds;
    DWORD Interval;
    WCHAR *Namespace;
    WMI_WATCH_ENUMERATE Enumerate;
    ULONG_PTR Context;
    WMI_SNAPSHOT Snapshot;
    IUnknown *Identity;
    IStream *SinkStream;
    HANDLE Cancel;
    HANDLE Thread;
    DWORD ThreadId;
    SRWLOCK Lock;
    CONDITION_VARIABLE Arrived;
    ULONG PendingCount;
    ULONG PendingCapacity;
    IWbemClassObject **Pending;
};

typedef struct _WMI_EVENT_ENUM
{
    IEnumWbemClassObject IEnumWbemClassObject_iface;
    WMI_SECURITY Security;
    LONG Refs;
    WMI_WATCH *Watch;
} WMI_EVENT_ENUM;

static ULONG
WmiEventKinds(const WCHAR *Class)
{
    if (!_wcsicmp(Class, L"__InstanceCreationEvent"))
        return WMI_EVENT_CREATION;
    if (!_wcsicmp(Class, L"__InstanceDeletionEvent"))
        return WMI_EVENT_DELETION;
    if (!_wcsicmp(Class, L"__InstanceModificationEvent"))
        return WMI_EVENT_MODIFICATION;
    if (!_wcsicmp(Class, L"__InstanceOperationEvent"))
        return WMI_EVENT_CREATION | WMI_EVENT_DELETION | WMI_EVENT_MODIFICATION;
    return 0;
}

static void
WmiSnapshotFree(WMI_SNAPSHOT *Snapshot)
{
    ULONG Index;

    for (Index = 0; Index < Snapshot->Count; Index++)
    {
        free(Snapshot->Items[Index].Path);
        IWbemClassObject_Release(Snapshot->Items[Index].Object);
    }
    free(Snapshot->Items);
    memset(Snapshot, 0, sizeof(*Snapshot));
}

static int __cdecl
WmiCompareItems(const void *Left, const void *Right)
{
    return _wcsicmp(((const WMI_WATCH_ITEM *)Left)->Path, ((const WMI_WATCH_ITEM *)Right)->Path);
}

static HRESULT
WmiSingletonPath(const WMI_SNAPSHOT *Snapshot, WCHAR **Path)
{
    ULONG i;

    for (i = 0; i < Snapshot->Count; i++)
    {
        if (!wcscmp(Snapshot->Items[i].Path, L"@"))
            return S_FALSE;
    }
    *Path = _wcsdup(L"@");
    return *Path ? S_OK : WBEM_E_OUT_OF_MEMORY;
}

static HRESULT
WmiSnapshotAdd(WMI_SNAPSHOT *Snapshot, IWbemClassObject *Source)
{
    WMI_WATCH_ITEM Item = { NULL, NULL };
    HRESULT hr;

    if (Snapshot->Count == Snapshot->Capacity)
    {
        ULONG Capacity = Snapshot->Capacity ? Snapshot->Capacity * 2 : 16;
        WMI_WATCH_ITEM *Grown = realloc(Snapshot->Items, Capacity * sizeof(*Grown));

        if (!Grown)
            return WBEM_E_OUT_OF_MEMORY;
        Snapshot->Items = Grown;
        Snapshot->Capacity = Capacity;
    }
    hr = WmiObjectIsOurs(Source) ? IWbemClassObject_Clone(Source, &Item.Object) : WmiObjectImport(Source, &Item.Object);
    if (FAILED(hr))
        return hr;
    hr = WmiObjectRelativePath(Item.Object, &Item.Path);
    if (hr == WBEM_E_INVALID_OBJECT)
        hr = WmiSingletonPath(Snapshot, &Item.Path);
    if (hr != S_OK)
    {
        IWbemClassObject_Release(Item.Object);
        return FAILED(hr) ? hr : S_OK;
    }
    Snapshot->Items[Snapshot->Count++] = Item;
    return S_OK;
}

static HRESULT
WmiSnapshotTake(const WMI_WATCH *Watch, WMI_SNAPSHOT *Snapshot)
{
    IEnumWbemClassObject *Enum;
    IWbemClassObject *Object;
    ULONG Returned;
    HRESULT hr;

    memset(Snapshot, 0, sizeof(*Snapshot));
    hr = Watch->Enumerate(Watch->Context, WmiQueryTarget(Watch->Query), &Enum);
    if (FAILED(hr))
        return hr;
    while (SUCCEEDED(hr))
    {
        Object = NULL;
        Returned = 0;
        hr = IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Object, &Returned);
        if (FAILED(hr) || !Returned)
            break;
        hr = WmiSnapshotAdd(Snapshot, Object);
        IWbemClassObject_Release(Object);
    }
    IEnumWbemClassObject_Release(Enum);
    if (FAILED(hr))
    {
        WmiSnapshotFree(Snapshot);
        return hr;
    }
    if (Snapshot->Count)
        qsort(Snapshot->Items, Snapshot->Count, sizeof(*Snapshot->Items), WmiCompareItems);
    return S_OK;
}

static HRESULT
WmiPutObject(IWbemClassObject *Event, const WCHAR *Name, IWbemClassObject *Object)
{
    VARIANT Value;

    V_VT(&Value) = VT_UNKNOWN;
    V_UNKNOWN(&Value) = (IUnknown *)Object;
    return IWbemClassObject_Put(Event, Name, 0, &Value, CIM_OBJECT);
}

static HRESULT
WmiEventCreate(const WMI_WATCH *Watch, ULONG Kind, IWbemClassObject *Target, IWbemClassObject *Previous,
               IWbemClassObject **Event)
{
    const WCHAR *Name = Kind == WMI_EVENT_CREATION ? L"__InstanceCreationEvent" :
                        Kind == WMI_EVENT_DELETION ? L"__InstanceDeletionEvent" : L"__InstanceModificationEvent";
    IWbemClassObject *Class;
    ULARGE_INTEGER Time;
    FILETIME Now;
    WCHAR Text[32];
    VARIANT Value;
    HRESULT hr;

    *Event = NULL;
    hr = WmiRepoSystemClass(Watch->Namespace, Name, &Class);
    if (FAILED(hr))
        return hr;
    hr = WmiInstanceFromClass(Class, Event);
    IWbemClassObject_Release(Class);
    if (FAILED(hr))
        return hr;
    hr = WmiPutObject(*Event, L"TargetInstance", Target);
    if (SUCCEEDED(hr) && Previous)
        hr = WmiPutObject(*Event, L"PreviousInstance", Previous);
    if (SUCCEEDED(hr))
    {
        GetSystemTimeAsFileTime(&Now);
        Time.LowPart = Now.dwLowDateTime;
        Time.HighPart = Now.dwHighDateTime;
        swprintf(Text, ARRAYSIZE(Text), L"%I64u", Time.QuadPart);
        V_VT(&Value) = VT_BSTR;
        V_BSTR(&Value) = SysAllocString(Text);
        hr = V_BSTR(&Value) ? IWbemClassObject_Put(*Event, L"TIME_CREATED", 0, &Value, CIM_UINT64) : WBEM_E_OUT_OF_MEMORY;
        VariantClear(&Value);
    }
    if (FAILED(hr))
    {
        IWbemClassObject_Release(*Event);
        *Event = NULL;
    }
    return hr;
}

static void
WmiWatchQueue(WMI_WATCH *Watch, IWbemClassObject *Event)
{
    AcquireSRWLockExclusive(&Watch->Lock);
    if (Watch->PendingCount == Watch->PendingCapacity)
    {
        ULONG Capacity = Watch->PendingCapacity ? Watch->PendingCapacity * 2 : 16;
        IWbemClassObject **Grown = realloc(Watch->Pending, Capacity * sizeof(*Grown));

        if (Grown)
        {
            Watch->Pending = Grown;
            Watch->PendingCapacity = Capacity;
        }
    }
    if (Watch->PendingCount < Watch->PendingCapacity)
    {
        IWbemClassObject_AddRef(Event);
        Watch->Pending[Watch->PendingCount++] = Event;
    }
    ReleaseSRWLockExclusive(&Watch->Lock);
    WakeAllConditionVariable(&Watch->Arrived);
}

static void
WmiWatchReport(WMI_WATCH *Watch, IWbemObjectSink *Sink, ULONG Kind, IWbemClassObject *Target, IWbemClassObject *Previous)
{
    IWbemClassObject *Event;

    if (!(Watch->Kinds & Kind) || WaitForSingleObject(Watch->Cancel, 0) == WAIT_OBJECT_0 ||
        FAILED(WmiEventCreate(Watch, Kind, Target, Previous, &Event)))
    {
        return;
    }
    if (WmiObjectMatches(Event, Watch->Query))
    {
        if (Sink)
            IWbemObjectSink_Indicate(Sink, 1, &Event);
        else
            WmiWatchQueue(Watch, Event);
    }
    IWbemClassObject_Release(Event);
}

static void
WmiWatchPoll(WMI_WATCH *Watch, IWbemObjectSink *Sink)
{
    WMI_SNAPSHOT Now, Old = Watch->Snapshot;
    ULONG Left = 0, Right = 0;

    assert(Watch->Kinds);
    /* A failed enumeration says nothing about the objects: compare again at the next interval. */
    if (FAILED(WmiSnapshotTake(Watch, &Now)))
        return;
    while (Left < Old.Count || Right < Now.Count)
    {
        int Order = Left == Old.Count ? 1 : Right == Now.Count ? -1 : WmiCompareItems(&Old.Items[Left], &Now.Items[Right]);

        if (Order < 0)
            WmiWatchReport(Watch, Sink, WMI_EVENT_DELETION, Old.Items[Left++].Object, NULL);
        else if (Order > 0)
            WmiWatchReport(Watch, Sink, WMI_EVENT_CREATION, Now.Items[Right++].Object, NULL);
        else
        {
            if ((Watch->Kinds & WMI_EVENT_MODIFICATION) &&
                IWbemClassObject_CompareTo(Old.Items[Left].Object, 0, Now.Items[Right].Object) == WBEM_S_DIFFERENT)
            {
                WmiWatchReport(Watch, Sink, WMI_EVENT_MODIFICATION, Now.Items[Right].Object, Old.Items[Left].Object);
            }
            Left++;
            Right++;
        }
    }
    Watch->Snapshot = Now;
    WmiSnapshotFree(&Old);
}

static void
WmiWatchRelease(WMI_WATCH *Watch)
{
    LONG Refs = InterlockedDecrement(&Watch->Refs);

    assert(Refs >= 0);
    if (Refs)
        return;
    while (Watch->PendingCount)
        IWbemClassObject_Release(Watch->Pending[--Watch->PendingCount]);
    free(Watch->Pending);
    WmiSnapshotFree(&Watch->Snapshot);
    WmiFreeQuery(Watch->Query);
    free(Watch->Namespace);
    if (Watch->Cancel)
        CloseHandle(Watch->Cancel);
    if (Watch->Thread)
        CloseHandle(Watch->Thread);
    free(Watch);
}

static DWORD WINAPI
WmiWatchThread(void *Parameter)
{
    WMI_WATCH *Watch = Parameter;
    IWbemObjectSink *Sink = NULL;
    HRESULT Init = CoInitializeEx(NULL, COINIT_MULTITHREADED), hr = S_OK;

    if (Watch->SinkStream)
    {
        hr = CoGetInterfaceAndReleaseStream(Watch->SinkStream, &IID_IWbemObjectSink, (void **)&Sink);
        Watch->SinkStream = NULL;
    }
    while (SUCCEEDED(hr) && WaitForSingleObject(Watch->Cancel, Watch->Interval) == WAIT_TIMEOUT)
        WmiWatchPoll(Watch, Sink);
    if (Sink)
    {
        IWbemObjectSink_SetStatus(Sink, WBEM_STATUS_COMPLETE, WBEM_E_CALL_CANCELLED, NULL, NULL);
        IWbemObjectSink_Release(Sink);
    }
    WmiWatchRelease(Watch);
    if (SUCCEEDED(Init))
        CoUninitialize();
    return 0;
}

/* S_OK for a query for instance events, S_FALSE for one for other events */
HRESULT
WmiCheckInstanceEventQuery(const WCHAR *Text)
{
    WMI_QUERY *Query;
    HRESULT hr;

    hr = WmiParseEventQuery(Text, &Query);
    if (FAILED(hr))
        return hr == WBEM_E_INVALID_QUERY ? WBEM_E_UNPARSABLE_QUERY : hr;
    hr = WmiEventKinds(WmiQueryClass(Query)) ? S_OK : S_FALSE;
    WmiFreeQuery(Query);
    return hr;
}

HRESULT
WmiWatchCreate(const WCHAR *Namespace, const WCHAR *Text, WMI_WATCH_ENUMERATE Enumerate, ULONG_PTR Context,
               IWbemObjectSink *Sink, WMI_WATCH **Result)
{
    WMI_WATCH *Watch;
    double Seconds;
    HRESULT hr;

    *Result = NULL;
    if (!(Watch = calloc(1, sizeof(*Watch))))
        return WBEM_E_OUT_OF_MEMORY;
    Watch->Refs = 1;
    InitializeSRWLock(&Watch->Lock);
    InitializeConditionVariable(&Watch->Arrived);
    Watch->Enumerate = Enumerate;
    Watch->Context = Context;
    hr = WmiParseEventQuery(Text, &Watch->Query);
    if (SUCCEEDED(hr))
        Watch->Kinds = WmiEventKinds(WmiQueryClass(Watch->Query));
    if (SUCCEEDED(hr) && Watch->Kinds && !WmiQueryTarget(Watch->Query))
        hr = WBEM_E_PROVIDER_NOT_CAPABLE;
    /* TODO: events of classes whose provider reports them itself need no WITHIN clause */
    if (SUCCEEDED(hr) && Watch->Kinds && !WmiQueryInterval(Watch->Query, &Seconds))
        hr = WBEMESS_E_REGISTRATION_TOO_PRECISE;
    if (SUCCEEDED(hr))
    {
        if (!Watch->Kinds)
            Watch->Interval = INFINITE;
        else
            Watch->Interval = Seconds * 1000 >= INFINITE - 1 ? INFINITE - 1 : (DWORD)(Seconds * 1000);
        Watch->Cancel = CreateEventW(NULL, TRUE, FALSE, NULL);
        Watch->Namespace = _wcsdup(Namespace);
        if (!Watch->Cancel || !Watch->Namespace)
            hr = WBEM_E_OUT_OF_MEMORY;
    }
    if (SUCCEEDED(hr) && Watch->Kinds)
        hr = WmiSnapshotTake(Watch, &Watch->Snapshot);
    if (SUCCEEDED(hr) && Sink)
    {
        hr = CoMarshalInterThreadInterfaceInStream(&IID_IWbemObjectSink, (IUnknown *)Sink, &Watch->SinkStream);
        Watch->Identity = (IUnknown *)Sink;
    }
    if (SUCCEEDED(hr))
    {
        Watch->Refs = 2;
        if (!(Watch->Thread = CreateThread(NULL, 0, WmiWatchThread, Watch, CREATE_SUSPENDED, &Watch->ThreadId)))
        {
            hr = HRESULT_FROM_WIN32(GetLastError());
            Watch->Refs = 1;
            if (Watch->SinkStream)
            {
                CoReleaseMarshalData(Watch->SinkStream);
                IStream_Release(Watch->SinkStream);
            }
        }
    }
    if (FAILED(hr))
    {
        WmiWatchRelease(Watch);
        return hr;
    }
    *Result = Watch;
    ResumeThread(Watch->Thread);
    return S_OK;
}

BOOL
WmiWatchReportsTo(const WMI_WATCH *Watch, const IWbemObjectSink *Sink)
{
    return Watch->Identity == (const IUnknown *)Sink;
}

void
WmiWatchClose(WMI_WATCH *Watch)
{
    DWORD Index;

    SetEvent(Watch->Cancel);
    WakeAllConditionVariable(&Watch->Arrived);
    /* The sink may close its own watch from a call of the watch. */
    if (GetCurrentThreadId() != Watch->ThreadId &&
        FAILED(CoWaitForMultipleHandles(CWMO_DISPATCH_CALLS, INFINITE, 1, &Watch->Thread, &Index)))
    {
        WaitForSingleObject(Watch->Thread, INFINITE);
    }
    WmiWatchRelease(Watch);
}

/* IEnumWbemClassObject of the events of one watch */

static inline WMI_EVENT_ENUM *
WmiEventEnumFromIface(IEnumWbemClassObject *Iface)
{
    return CONTAINING_RECORD(Iface, WMI_EVENT_ENUM, IEnumWbemClassObject_iface);
}

static HRESULT WINAPI
WmiEventEnum_QueryInterface(IEnumWbemClassObject *Iface, REFIID Iid, void **Result)
{
    if (!Result)
        return E_POINTER;
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IEnumWbemClassObject))
    {
        *Result = Iface;
        IEnumWbemClassObject_AddRef(Iface);
        return S_OK;
    }
    if (IsEqualGUID(Iid, &IID_IClientSecurity))
    {
        *Result = &WmiEventEnumFromIface(Iface)->Security.IClientSecurity_iface;
        IEnumWbemClassObject_AddRef(Iface);
        return S_OK;
    }
    *Result = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
WmiEventEnum_AddRef(IEnumWbemClassObject *Iface)
{
    return InterlockedIncrement(&WmiEventEnumFromIface(Iface)->Refs);
}

static ULONG WINAPI
WmiEventEnum_Release(IEnumWbemClassObject *Iface)
{
    WMI_EVENT_ENUM *Enum = WmiEventEnumFromIface(Iface);
    LONG Refs = InterlockedDecrement(&Enum->Refs);

    assert(Refs >= 0);
    if (!Refs)
    {
        WmiWatchClose(Enum->Watch);
        free(Enum);
    }
    return Refs;
}

static HRESULT WINAPI
WmiEventEnum_Reset(IEnumWbemClassObject *Iface)
{
    return WBEM_E_INVALID_OPERATION;
}

static HRESULT WINAPI
WmiEventEnum_Next(IEnumWbemClassObject *Iface, LONG Timeout, ULONG Count, IWbemClassObject **Objects, ULONG *Returned)
{
    WMI_WATCH *Watch = WmiEventEnumFromIface(Iface)->Watch;
    ULONGLONG Deadline;
    ULONG Taken;

    if (!Objects || !Returned || (Timeout < 0 && Timeout != WBEM_INFINITE))
        return WBEM_E_INVALID_PARAMETER;
    *Returned = 0;
    Deadline = GetTickCount64() + (ULONG)Timeout;
    AcquireSRWLockExclusive(&Watch->Lock);
    while (Watch->PendingCount < Count)
    {
        ULONGLONG Now = GetTickCount64();
        DWORD Wait = Timeout == WBEM_INFINITE ? INFINITE : Now >= Deadline ? 0 : (DWORD)(Deadline - Now);

        if (!Wait || !SleepConditionVariableSRW(&Watch->Arrived, &Watch->Lock, Wait, 0))
            break;
    }
    Taken = min(Count, Watch->PendingCount);
    memcpy(Objects, Watch->Pending, Taken * sizeof(*Objects));
    Watch->PendingCount -= Taken;
    memmove(Watch->Pending, Watch->Pending + Taken, Watch->PendingCount * sizeof(*Watch->Pending));
    ReleaseSRWLockExclusive(&Watch->Lock);
    *Returned = Taken;
    return Taken == Count ? WBEM_S_NO_ERROR : WBEM_S_TIMEDOUT;
}

static HRESULT WINAPI
WmiEventEnum_NextAsync(IEnumWbemClassObject *Iface, ULONG Count, IWbemObjectSink *Sink)
{
    /* TODO: deliver the events of a semisynchronous query to a sink */
    return E_NOTIMPL;
}

static HRESULT WINAPI
WmiEventEnum_Clone(IEnumWbemClassObject *Iface, IEnumWbemClassObject **Result)
{
    return WBEM_E_INVALID_OPERATION;
}

static HRESULT WINAPI
WmiEventEnum_Skip(IEnumWbemClassObject *Iface, LONG Timeout, ULONG Count)
{
    return WBEM_E_INVALID_OPERATION;
}

static const IEnumWbemClassObjectVtbl WmiEventEnumVtbl =
{
    WmiEventEnum_QueryInterface, WmiEventEnum_AddRef, WmiEventEnum_Release, WmiEventEnum_Reset,
    WmiEventEnum_Next, WmiEventEnum_NextAsync, WmiEventEnum_Clone, WmiEventEnum_Skip
};

HRESULT
WmiEventEnumCreate(const WCHAR *Namespace, const WCHAR *Text, WMI_WATCH_ENUMERATE Enumerate, ULONG_PTR Context,
                   IEnumWbemClassObject **Result)
{
    WMI_EVENT_ENUM *Enum = calloc(1, sizeof(*Enum));
    HRESULT hr;

    *Result = NULL;
    if (!Enum)
        return WBEM_E_OUT_OF_MEMORY;
    Enum->IEnumWbemClassObject_iface.lpVtbl = &WmiEventEnumVtbl;
    WmiSecurityInitialize(&Enum->Security, (IUnknown *)&Enum->IEnumWbemClassObject_iface);
    Enum->Refs = 1;
    hr = WmiWatchCreate(Namespace, Text, Enumerate, Context, NULL, &Enum->Watch);
    if (FAILED(hr))
    {
        free(Enum);
        return hr;
    }
    *Result = &Enum->IEnumWbemClassObject_iface;
    return S_OK;
}
