/*
 * PROJECT:     LiberNT Management Infrastructure
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Event subscriptions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <wbemcli.h>
#include <stdlib.h>
#include <wchar.h>
#include <assert.h>

#include "mi_client.h"

typedef struct _MI_EVENT_SINK
{
    IWbemObjectSink IWbemObjectSink_iface;
    LONG References;
    SRWLOCK Lock;
    MI_EVENT_DELIVER Deliver;
    void *Context;
    HRESULT Status;
    HANDLE Finished;
} MI_EVENT_SINK;

static inline MI_EVENT_SINK *
MiSinkFromIface(IWbemObjectSink *Iface)
{
    return CONTAINING_RECORD(Iface, MI_EVENT_SINK, IWbemObjectSink_iface);
}

static HRESULT WINAPI
MiEventSink_QueryInterface(IWbemObjectSink *Iface, REFIID Iid, void **Result)
{
    if (!Result)
        return E_POINTER;
    *Result = NULL;
    if (!IsEqualGUID(Iid, &IID_IUnknown) && !IsEqualGUID(Iid, &IID_IWbemObjectSink))
        return E_NOINTERFACE;
    *Result = Iface;
    IWbemObjectSink_AddRef(Iface);
    return S_OK;
}

static ULONG WINAPI
MiEventSink_AddRef(IWbemObjectSink *Iface)
{
    LONG References = InterlockedIncrement(&MiSinkFromIface(Iface)->References);

    assert(References > 1);
    return References;
}

static ULONG WINAPI
MiEventSink_Release(IWbemObjectSink *Iface)
{
    MI_EVENT_SINK *Sink = MiSinkFromIface(Iface);
    LONG References = InterlockedDecrement(&Sink->References);

    assert(References >= 0);
    if (!References)
    {
        CloseHandle(Sink->Finished);
        free(Sink);
    }
    return References;
}

static HRESULT WINAPI
MiEventSink_Indicate(IWbemObjectSink *Iface, LONG Count, IWbemClassObject **Objects)
{
    MI_EVENT_SINK *Sink = MiSinkFromIface(Iface);
    LONG i;

    AcquireSRWLockExclusive(&Sink->Lock);
    for (i = 0; Sink->Deliver && i < Count; i++)
        Sink->Deliver(Sink->Context, Objects[i]);
    ReleaseSRWLockExclusive(&Sink->Lock);
    return WBEM_S_NO_ERROR;
}

static HRESULT WINAPI
MiEventSink_SetStatus(IWbemObjectSink *Iface, LONG Flags, HRESULT Result, BSTR Text, IWbemClassObject *Object)
{
    MI_EVENT_SINK *Sink = MiSinkFromIface(Iface);

    if (Flags == WBEM_STATUS_COMPLETE)
    {
        Sink->Status = Result;
        SetEvent(Sink->Finished);
    }
    return WBEM_S_NO_ERROR;
}

static const IWbemObjectSinkVtbl MiEventSinkVtbl =
{
    MiEventSink_QueryInterface, MiEventSink_AddRef, MiEventSink_Release, MiEventSink_Indicate, MiEventSink_SetStatus
};

HRESULT
MiRunSubscription(IWbemServices *Services, const MI_Char *Dialect, const MI_Char *Query, HANDLE Cancel,
                  MI_EVENT_DELIVER Deliver, void *Context)
{
    BSTR Language, Text;
    MI_EVENT_SINK *Sink;
    HANDLE Handles[2];
    HRESULT hr;

    if (Dialect && _wcsicmp(Dialect, L"WQL"))
        return WBEM_E_NOT_SUPPORTED;
    if (!(Sink = calloc(1, sizeof(*Sink))))
        return E_OUTOFMEMORY;
    Sink->IWbemObjectSink_iface.lpVtbl = &MiEventSinkVtbl;
    Sink->References = 1;
    InitializeSRWLock(&Sink->Lock);
    Sink->Deliver = Deliver;
    Sink->Context = Context;
    Sink->Finished = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Sink->Finished)
    {
        free(Sink);
        return E_OUTOFMEMORY;
    }
    Language = SysAllocString(L"WQL");
    Text = SysAllocString(Query);
    hr = Language && Text ? IWbemServices_ExecNotificationQueryAsync(Services, Language, Text, 0, NULL,
                                                                     &Sink->IWbemObjectSink_iface)
                          : E_OUTOFMEMORY;
    SysFreeString(Language);
    SysFreeString(Text);
    if (SUCCEEDED(hr))
    {
        AcquireSRWLockExclusive(&Sink->Lock);
        Deliver(Context, NULL);
        ReleaseSRWLockExclusive(&Sink->Lock);
        Handles[0] = Cancel;
        Handles[1] = Sink->Finished;
        if (WaitForMultipleObjects(ARRAYSIZE(Handles), Handles, FALSE, INFINITE) == WAIT_OBJECT_0)
        {
            IWbemServices_CancelAsyncCall(Services, &Sink->IWbemObjectSink_iface);
            hr = WBEM_E_CALL_CANCELLED;
        }
        else
            hr = Sink->Status;
    }
    AcquireSRWLockExclusive(&Sink->Lock);
    Sink->Deliver = NULL;
    Sink->Context = NULL;
    ReleaseSRWLockExclusive(&Sink->Lock);
    IWbemObjectSink_Release(&Sink->IWbemObjectSink_iface);
    return hr;
}
