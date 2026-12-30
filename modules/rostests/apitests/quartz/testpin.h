/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pins that filters under test can be connected to, and a graph those filters can join
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static LONG AskedBufferSize;
static GUID QueriedSubtype;
static SIZE QueriedSize;
static HRESULT QueryAnswer = S_OK;
static IPin TestOutputPin, TestInputPin;
static HRESULT WINAPI MemInput_QueryInterface(IMemInputPin *iface, REFIID iid, void **out);
static ULONG WINAPI MemInput_AddRef(IMemInputPin *iface) { return 2; }
static ULONG WINAPI MemInput_Release(IMemInputPin *iface) { return 1; }
static HRESULT WINAPI MemInput_GetAllocator(IMemInputPin *iface, IMemAllocator **out) { *out = NULL; return VFW_E_NO_ALLOCATOR; }
static HRESULT WINAPI MemInput_NotifyAllocator(IMemInputPin *iface, IMemAllocator *allocator, BOOL readonly) { return S_OK; }

static HRESULT WINAPI
MemInput_GetAllocatorRequirements(IMemInputPin *iface, ALLOCATOR_PROPERTIES *props)
{
    if (!AskedBufferSize)
        return E_NOTIMPL;
    props->cBuffers = 1;
    props->cbBuffer = AskedBufferSize;
    props->cbAlign = 1;
    props->cbPrefix = 0;
    return S_OK;
}

static HRESULT WINAPI MemInput_Receive(IMemInputPin *iface, IMediaSample *sample) { return S_OK; }
static HRESULT WINAPI MemInput_ReceiveMultiple(IMemInputPin *iface, IMediaSample **samples, LONG count, LONG *done) { *done = count; return S_OK; }
static HRESULT WINAPI MemInput_ReceiveCanBlock(IMemInputPin *iface) { return S_FALSE; }

static IMemInputPinVtbl MemInputVtbl =
{
    MemInput_QueryInterface, MemInput_AddRef, MemInput_Release, MemInput_GetAllocator, MemInput_NotifyAllocator,
    MemInput_GetAllocatorRequirements, MemInput_Receive, MemInput_ReceiveMultiple, MemInput_ReceiveCanBlock
};

static IFilterGraph *TestFilterGraph;
static FILTER_STATE TestFilterState;
static IPin *TestOutputPeer;

typedef struct _TEST_PIN_LIST
{
    IEnumPins IEnumPins_iface;
    LONG References;
    ULONG Position;
} TEST_PIN_LIST;

static HRESULT WINAPI
PinList_QueryInterface(IEnumPins *iface, REFIID iid, void **out)
{
    *out = IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IEnumPins) ? iface : NULL;
    if (!*out)
        return E_NOINTERFACE;
    IEnumPins_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI
PinList_AddRef(IEnumPins *iface)
{
    return InterlockedIncrement(&CONTAINING_RECORD(iface, TEST_PIN_LIST, IEnumPins_iface)->References);
}

static ULONG WINAPI
PinList_Release(IEnumPins *iface)
{
    TEST_PIN_LIST *List = CONTAINING_RECORD(iface, TEST_PIN_LIST, IEnumPins_iface);
    ULONG References = InterlockedDecrement(&List->References);

    if (!References)
        HeapFree(GetProcessHeap(), 0, List);
    return References;
}

static HRESULT WINAPI
PinList_Next(IEnumPins *iface, ULONG count, IPin **pins, ULONG *fetched)
{
    TEST_PIN_LIST *List = CONTAINING_RECORD(iface, TEST_PIN_LIST, IEnumPins_iface);
    ULONG Found = 0;

    if (count && !List->Position)
    {
        pins[0] = &TestOutputPin;
        List->Position = 1;
        Found = 1;
    }
    if (fetched)
        *fetched = Found;
    return Found == count ? S_OK : S_FALSE;
}

static HRESULT WINAPI
PinList_Skip(IEnumPins *iface, ULONG count)
{
    TEST_PIN_LIST *List = CONTAINING_RECORD(iface, TEST_PIN_LIST, IEnumPins_iface);
    BOOL Enough = count <= 1 - List->Position;

    List->Position = Enough ? List->Position + count : 1;
    return Enough ? S_OK : S_FALSE;
}

static HRESULT WINAPI
PinList_Reset(IEnumPins *iface)
{
    CONTAINING_RECORD(iface, TEST_PIN_LIST, IEnumPins_iface)->Position = 0;
    return S_OK;
}

static HRESULT WINAPI PinList_Clone(IEnumPins *iface, IEnumPins **out) { *out = NULL; return E_NOTIMPL; }

static IEnumPinsVtbl PinListVtbl =
{
    PinList_QueryInterface, PinList_AddRef, PinList_Release, PinList_Next, PinList_Skip, PinList_Reset, PinList_Clone
};

static HRESULT WINAPI
Filter_QueryInterface(IBaseFilter *iface, REFIID iid, void **out)
{
    *out = IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IBaseFilter) ? iface : NULL;
    return *out ? S_OK : E_NOINTERFACE;
}

static ULONG WINAPI Filter_AddRef(IBaseFilter *iface) { return 2; }
static ULONG WINAPI Filter_Release(IBaseFilter *iface) { return 1; }
static HRESULT WINAPI Filter_GetClassID(IBaseFilter *iface, CLSID *id) { return E_NOTIMPL; }
static HRESULT WINAPI Filter_Stop(IBaseFilter *iface) { TestFilterState = State_Stopped; return S_OK; }
static HRESULT WINAPI Filter_Pause(IBaseFilter *iface) { TestFilterState = State_Paused; return S_OK; }
static HRESULT WINAPI Filter_Run(IBaseFilter *iface, REFERENCE_TIME start) { TestFilterState = State_Running; return S_OK; }
static HRESULT WINAPI Filter_GetState(IBaseFilter *iface, DWORD timeout, FILTER_STATE *state) { *state = TestFilterState; return S_OK; }
static HRESULT WINAPI Filter_SetSyncSource(IBaseFilter *iface, IReferenceClock *clock) { return S_OK; }
static HRESULT WINAPI Filter_GetSyncSource(IBaseFilter *iface, IReferenceClock **clock) { *clock = NULL; return S_OK; }

static HRESULT WINAPI
Filter_EnumPins(IBaseFilter *iface, IEnumPins **out)
{
    TEST_PIN_LIST *List = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*List));

    *out = NULL;
    if (!List)
        return E_OUTOFMEMORY;
    List->IEnumPins_iface.lpVtbl = &PinListVtbl;
    List->References = 1;
    *out = &List->IEnumPins_iface;
    return S_OK;
}

static HRESULT WINAPI Filter_FindPin(IBaseFilter *iface, const WCHAR *id, IPin **out) { *out = NULL; return VFW_E_NOT_FOUND; }

static HRESULT WINAPI
Filter_QueryFilterInfo(IBaseFilter *iface, FILTER_INFO *info)
{
    ZeroMemory(info, sizeof(*info));
    lstrcpyW(info->achName, L"source");
    info->pGraph = TestFilterGraph;
    if (info->pGraph)
        IFilterGraph_AddRef(info->pGraph);
    return S_OK;
}

static HRESULT WINAPI Filter_JoinFilterGraph(IBaseFilter *iface, IFilterGraph *graph, const WCHAR *name) { TestFilterGraph = graph; return S_OK; }
static HRESULT WINAPI Filter_QueryVendorInfo(IBaseFilter *iface, WCHAR **info) { return E_NOTIMPL; }

static IBaseFilterVtbl FilterVtbl =
{
    Filter_QueryInterface, Filter_AddRef, Filter_Release, Filter_GetClassID, Filter_Stop, Filter_Pause, Filter_Run,
    Filter_GetState, Filter_SetSyncSource, Filter_GetSyncSource, Filter_EnumPins, Filter_FindPin, Filter_QueryFilterInfo,
    Filter_JoinFilterGraph, Filter_QueryVendorInfo
};

static IBaseFilter TestFilter = { &FilterVtbl };

static HRESULT WINAPI
Graph_QueryInterface(IFilterGraph *iface, REFIID iid, void **out)
{
    *out = IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IFilterGraph) ? iface : NULL;
    return *out ? S_OK : E_NOINTERFACE;
}

static ULONG WINAPI Graph_AddRef(IFilterGraph *iface) { return 2; }
static ULONG WINAPI Graph_Release(IFilterGraph *iface) { return 1; }
static HRESULT WINAPI Graph_AddFilter(IFilterGraph *iface, IBaseFilter *filter, const WCHAR *name) { return E_NOTIMPL; }
static HRESULT WINAPI Graph_RemoveFilter(IFilterGraph *iface, IBaseFilter *filter) { return E_NOTIMPL; }
static HRESULT WINAPI Graph_EnumFilters(IFilterGraph *iface, IEnumFilters **out) { *out = NULL; return E_NOTIMPL; }
static HRESULT WINAPI Graph_FindFilterByName(IFilterGraph *iface, const WCHAR *name, IBaseFilter **out) { *out = NULL; return VFW_E_NOT_FOUND; }
static HRESULT WINAPI Graph_ConnectDirect(IFilterGraph *iface, IPin *source, IPin *sink, const AM_MEDIA_TYPE *mt) { return E_NOTIMPL; }
static HRESULT WINAPI Graph_Reconnect(IFilterGraph *iface, IPin *pin) { return S_OK; }
static HRESULT WINAPI Graph_Disconnect(IFilterGraph *iface, IPin *pin) { return E_NOTIMPL; }
static HRESULT WINAPI Graph_SetDefaultSyncSource(IFilterGraph *iface) { return S_OK; }

static IFilterGraphVtbl GraphVtbl =
{
    Graph_QueryInterface, Graph_AddRef, Graph_Release, Graph_AddFilter, Graph_RemoveFilter, Graph_EnumFilters,
    Graph_FindFilterByName, Graph_ConnectDirect, Graph_Reconnect, Graph_Disconnect, Graph_SetDefaultSyncSource
};

static inline IFilterGraph *
TestGraph(void)
{
    static IFilterGraph Graph = { &GraphVtbl };

    return &Graph;
}

static IMemInputPin TestMemInput = { &MemInputVtbl };

static HRESULT WINAPI
Pin_QueryInterface(IPin *iface, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IPin))
    {
        *out = iface;
        return S_OK;
    }
    if (iface == &TestInputPin && IsEqualGUID(iid, &IID_IMemInputPin))
    {
        *out = &TestMemInput;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Pin_AddRef(IPin *iface) { return 2; }
static ULONG WINAPI Pin_Release(IPin *iface) { return 1; }
static HRESULT WINAPI Pin_Connect(IPin *iface, IPin *peer, const AM_MEDIA_TYPE *mt) { return E_NOTIMPL; }
static HRESULT WINAPI Pin_ReceiveConnection(IPin *iface, IPin *peer, const AM_MEDIA_TYPE *mt) { return iface == &TestInputPin ? S_OK : E_NOTIMPL; }
static HRESULT WINAPI Pin_Disconnect(IPin *iface) { return S_OK; }

static HRESULT WINAPI
Pin_ConnectedTo(IPin *iface, IPin **peer)
{
    *peer = iface == &TestOutputPin ? TestOutputPeer : NULL;
    if (!*peer)
        return VFW_E_NOT_CONNECTED;
    IPin_AddRef(*peer);
    return S_OK;
}

static HRESULT WINAPI Pin_ConnectionMediaType(IPin *iface, AM_MEDIA_TYPE *mt) { return VFW_E_NOT_CONNECTED; }
static HRESULT WINAPI Pin_QueryDirection(IPin *iface, PIN_DIRECTION *dir) { *dir = iface == &TestInputPin ? PINDIR_INPUT : PINDIR_OUTPUT; return S_OK; }

static HRESULT WINAPI
Pin_QueryPinInfo(IPin *iface, PIN_INFO *info)
{
    ZeroMemory(info, sizeof(*info));
    info->pFilter = &TestFilter;
    return Pin_QueryDirection(iface, &info->dir);
}

static HRESULT WINAPI Pin_QueryId(IPin *iface, WCHAR **id) { return E_NOTIMPL; }

static HRESULT WINAPI
Pin_QueryAccept(IPin *iface, const AM_MEDIA_TYPE *mt)
{
    QueriedSubtype = mt->subtype;
    if (IsEqualGUID(&mt->formattype, &FORMAT_VideoInfo))
    {
        QueriedSize.cx = ((VIDEOINFOHEADER *)mt->pbFormat)->bmiHeader.biWidth;
        QueriedSize.cy = abs(((VIDEOINFOHEADER *)mt->pbFormat)->bmiHeader.biHeight);
    }
    return QueryAnswer;
}

static HRESULT WINAPI Pin_EnumMediaTypes(IPin *iface, IEnumMediaTypes **out) { *out = NULL; return E_NOTIMPL; }
static HRESULT WINAPI Pin_QueryInternalConnections(IPin *iface, IPin **pins, ULONG *count) { return E_NOTIMPL; }
static HRESULT WINAPI Pin_EndOfStream(IPin *iface) { return S_OK; }
static HRESULT WINAPI Pin_BeginFlush(IPin *iface) { return S_OK; }
static HRESULT WINAPI Pin_EndFlush(IPin *iface) { return S_OK; }
static HRESULT WINAPI Pin_NewSegment(IPin *iface, REFERENCE_TIME start, REFERENCE_TIME stop, double rate) { return S_OK; }

static IPinVtbl PinVtbl =
{
    Pin_QueryInterface, Pin_AddRef, Pin_Release, Pin_Connect, Pin_ReceiveConnection, Pin_Disconnect, Pin_ConnectedTo,
    Pin_ConnectionMediaType, Pin_QueryPinInfo, Pin_QueryDirection, Pin_QueryId, Pin_QueryAccept, Pin_EnumMediaTypes,
    Pin_QueryInternalConnections, Pin_EndOfStream, Pin_BeginFlush, Pin_EndFlush, Pin_NewSegment
};

static IPin TestOutputPin = { &PinVtbl }, TestInputPin = { &PinVtbl };

static HRESULT WINAPI
MemInput_QueryInterface(IMemInputPin *iface, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IMemInputPin))
    {
        *out = iface;
        return S_OK;
    }
    return Pin_QueryInterface(&TestInputPin, iid, out);
}

static inline IPin *
FindPin(IBaseFilter *Filter, PIN_DIRECTION Direction)
{
    PIN_DIRECTION Found;
    IEnumPins *Pins;
    IPin *Pin;

    if (IBaseFilter_EnumPins(Filter, &Pins) != S_OK)
        return NULL;
    while (IEnumPins_Next(Pins, 1, &Pin, NULL) == S_OK)
    {
        if (IPin_QueryDirection(Pin, &Found) == S_OK && Found == Direction)
        {
            IEnumPins_Release(Pins);
            return Pin;
        }
        IPin_Release(Pin);
    }
    IEnumPins_Release(Pins);
    return NULL;
}
