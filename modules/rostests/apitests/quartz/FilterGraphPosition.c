/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the filter graph's current position across pause, run and EC_COMPLETE
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <ole2.h>
#include <dshow.h>

#define MS(x) ((LONGLONG)(x) * 10000)

struct test_clock
{
    IReferenceClock IReferenceClock_iface;
    REFERENCE_TIME time;
    LONG advise_calls;
};

struct test_renderer
{
    IBaseFilter IBaseFilter_iface;
    IMediaSeeking IMediaSeeking_iface;
    IEnumPins IEnumPins_iface;
    LONG ref;
    FILTER_STATE state;
    IFilterGraph *graph;
    IReferenceClock *clock;
    LONGLONG stop;
    REFERENCE_TIME start;
};

static struct test_clock *impl_from_IReferenceClock(IReferenceClock *iface)
{
    return CONTAINING_RECORD(iface, struct test_clock, IReferenceClock_iface);
}

static HRESULT WINAPI clock_QueryInterface(IReferenceClock *iface, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IReferenceClock))
    {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI clock_AddRef(IReferenceClock *iface)
{
    return 2;
}

static ULONG WINAPI clock_Release(IReferenceClock *iface)
{
    return 1;
}

static HRESULT WINAPI clock_GetTime(IReferenceClock *iface, REFERENCE_TIME *time)
{
    *time = impl_from_IReferenceClock(iface)->time;
    return S_OK;
}

static HRESULT WINAPI clock_AdviseTime(IReferenceClock *iface, REFERENCE_TIME base, REFERENCE_TIME offset,
                                       HEVENT event, DWORD_PTR *cookie)
{
    InterlockedIncrement(&impl_from_IReferenceClock(iface)->advise_calls);
    return E_NOTIMPL;
}

static HRESULT WINAPI clock_AdvisePeriodic(IReferenceClock *iface, REFERENCE_TIME start, REFERENCE_TIME period,
                                           HSEMAPHORE semaphore, DWORD_PTR *cookie)
{
    InterlockedIncrement(&impl_from_IReferenceClock(iface)->advise_calls);
    return E_NOTIMPL;
}

static HRESULT WINAPI clock_Unadvise(IReferenceClock *iface, DWORD_PTR cookie)
{
    return S_OK;
}

static const IReferenceClockVtbl clock_vtbl =
{
    clock_QueryInterface,
    clock_AddRef,
    clock_Release,
    clock_GetTime,
    clock_AdviseTime,
    clock_AdvisePeriodic,
    clock_Unadvise,
};

static struct test_renderer *impl_from_IBaseFilter(IBaseFilter *iface)
{
    return CONTAINING_RECORD(iface, struct test_renderer, IBaseFilter_iface);
}

static HRESULT WINAPI filter_QueryInterface(IBaseFilter *iface, REFIID iid, void **out)
{
    struct test_renderer *filter = impl_from_IBaseFilter(iface);

    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IPersist) ||
        IsEqualGUID(iid, &IID_IMediaFilter) || IsEqualGUID(iid, &IID_IBaseFilter))
        *out = &filter->IBaseFilter_iface;
    else if (IsEqualGUID(iid, &IID_IMediaSeeking))
        *out = &filter->IMediaSeeking_iface;
    else
    {
        *out = NULL;
        return E_NOINTERFACE;
    }
    IUnknown_AddRef((IUnknown *)*out);
    return S_OK;
}

static ULONG WINAPI filter_AddRef(IBaseFilter *iface)
{
    return InterlockedIncrement(&impl_from_IBaseFilter(iface)->ref);
}

static ULONG WINAPI filter_Release(IBaseFilter *iface)
{
    return InterlockedDecrement(&impl_from_IBaseFilter(iface)->ref);
}

static HRESULT WINAPI filter_GetClassID(IBaseFilter *iface, CLSID *clsid)
{
    *clsid = GUID_NULL;
    return S_OK;
}

static HRESULT WINAPI filter_Stop(IBaseFilter *iface)
{
    impl_from_IBaseFilter(iface)->state = State_Stopped;
    return S_OK;
}

static HRESULT WINAPI filter_Pause(IBaseFilter *iface)
{
    impl_from_IBaseFilter(iface)->state = State_Paused;
    return S_OK;
}

static HRESULT WINAPI filter_Run(IBaseFilter *iface, REFERENCE_TIME start)
{
    impl_from_IBaseFilter(iface)->state = State_Running;
    impl_from_IBaseFilter(iface)->start = start;
    return S_OK;
}

static HRESULT WINAPI filter_GetState(IBaseFilter *iface, DWORD timeout, FILTER_STATE *state)
{
    *state = impl_from_IBaseFilter(iface)->state;
    return S_OK;
}

static HRESULT WINAPI filter_SetSyncSource(IBaseFilter *iface, IReferenceClock *clock)
{
    impl_from_IBaseFilter(iface)->clock = clock;
    return S_OK;
}

static HRESULT WINAPI filter_GetSyncSource(IBaseFilter *iface, IReferenceClock **clock)
{
    *clock = impl_from_IBaseFilter(iface)->clock;
    if (*clock)
        IReferenceClock_AddRef(*clock);
    return S_OK;
}

static HRESULT WINAPI filter_EnumPins(IBaseFilter *iface, IEnumPins **out)
{
    struct test_renderer *filter = impl_from_IBaseFilter(iface);

    *out = &filter->IEnumPins_iface;
    IEnumPins_AddRef(*out);
    return S_OK;
}

static HRESULT WINAPI filter_FindPin(IBaseFilter *iface, const WCHAR *id, IPin **pin)
{
    *pin = NULL;
    return VFW_E_NOT_FOUND;
}

static HRESULT WINAPI filter_QueryFilterInfo(IBaseFilter *iface, FILTER_INFO *info)
{
    struct test_renderer *filter = impl_from_IBaseFilter(iface);

    wcscpy(info->achName, L"renderer");
    info->pGraph = filter->graph;
    if (info->pGraph)
        IFilterGraph_AddRef(info->pGraph);
    return S_OK;
}

static HRESULT WINAPI filter_JoinFilterGraph(IBaseFilter *iface, IFilterGraph *graph, const WCHAR *name)
{
    impl_from_IBaseFilter(iface)->graph = graph;
    return S_OK;
}

static HRESULT WINAPI filter_QueryVendorInfo(IBaseFilter *iface, WCHAR **info)
{
    return E_NOTIMPL;
}

static const IBaseFilterVtbl filter_vtbl =
{
    filter_QueryInterface,
    filter_AddRef,
    filter_Release,
    filter_GetClassID,
    filter_Stop,
    filter_Pause,
    filter_Run,
    filter_GetState,
    filter_SetSyncSource,
    filter_GetSyncSource,
    filter_EnumPins,
    filter_FindPin,
    filter_QueryFilterInfo,
    filter_JoinFilterGraph,
    filter_QueryVendorInfo,
};

static struct test_renderer *impl_from_IEnumPins(IEnumPins *iface)
{
    return CONTAINING_RECORD(iface, struct test_renderer, IEnumPins_iface);
}

static HRESULT WINAPI enum_pins_QueryInterface(IEnumPins *iface, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IEnumPins))
    {
        *out = iface;
        IEnumPins_AddRef(iface);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI enum_pins_AddRef(IEnumPins *iface)
{
    return InterlockedIncrement(&impl_from_IEnumPins(iface)->ref);
}

static ULONG WINAPI enum_pins_Release(IEnumPins *iface)
{
    return InterlockedDecrement(&impl_from_IEnumPins(iface)->ref);
}

static HRESULT WINAPI enum_pins_Next(IEnumPins *iface, ULONG count, IPin **pins, ULONG *fetched)
{
    if (fetched)
        *fetched = 0;
    return count ? S_FALSE : S_OK;
}

static HRESULT WINAPI enum_pins_Skip(IEnumPins *iface, ULONG count)
{
    return count ? S_FALSE : S_OK;
}

static HRESULT WINAPI enum_pins_Reset(IEnumPins *iface)
{
    return S_OK;
}

static HRESULT WINAPI enum_pins_Clone(IEnumPins *iface, IEnumPins **out)
{
    *out = iface;
    IEnumPins_AddRef(iface);
    return S_OK;
}

static const IEnumPinsVtbl enum_pins_vtbl =
{
    enum_pins_QueryInterface,
    enum_pins_AddRef,
    enum_pins_Release,
    enum_pins_Next,
    enum_pins_Skip,
    enum_pins_Reset,
    enum_pins_Clone,
};

static struct test_renderer *impl_from_IMediaSeeking(IMediaSeeking *iface)
{
    return CONTAINING_RECORD(iface, struct test_renderer, IMediaSeeking_iface);
}

static HRESULT WINAPI seeking_QueryInterface(IMediaSeeking *iface, REFIID iid, void **out)
{
    return filter_QueryInterface(&impl_from_IMediaSeeking(iface)->IBaseFilter_iface, iid, out);
}

static ULONG WINAPI seeking_AddRef(IMediaSeeking *iface)
{
    return filter_AddRef(&impl_from_IMediaSeeking(iface)->IBaseFilter_iface);
}

static ULONG WINAPI seeking_Release(IMediaSeeking *iface)
{
    return filter_Release(&impl_from_IMediaSeeking(iface)->IBaseFilter_iface);
}

static HRESULT WINAPI seeking_GetCapabilities(IMediaSeeking *iface, DWORD *caps)
{
    *caps = AM_SEEKING_CanSeekAbsolute | AM_SEEKING_CanGetStopPos | AM_SEEKING_CanGetDuration;
    return S_OK;
}

static HRESULT WINAPI seeking_CheckCapabilities(IMediaSeeking *iface, DWORD *caps)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI seeking_IsFormatSupported(IMediaSeeking *iface, const GUID *format)
{
    return IsEqualGUID(format, &TIME_FORMAT_MEDIA_TIME) ? S_OK : S_FALSE;
}

static HRESULT WINAPI seeking_QueryPreferredFormat(IMediaSeeking *iface, GUID *format)
{
    *format = TIME_FORMAT_MEDIA_TIME;
    return S_OK;
}

static HRESULT WINAPI seeking_GetTimeFormat(IMediaSeeking *iface, GUID *format)
{
    *format = TIME_FORMAT_MEDIA_TIME;
    return S_OK;
}

static HRESULT WINAPI seeking_IsUsingTimeFormat(IMediaSeeking *iface, const GUID *format)
{
    return IsEqualGUID(format, &TIME_FORMAT_MEDIA_TIME) ? S_OK : S_FALSE;
}

static HRESULT WINAPI seeking_SetTimeFormat(IMediaSeeking *iface, const GUID *format)
{
    return IsEqualGUID(format, &TIME_FORMAT_MEDIA_TIME) ? S_OK : E_INVALIDARG;
}

static HRESULT WINAPI seeking_GetDuration(IMediaSeeking *iface, LONGLONG *duration)
{
    *duration = impl_from_IMediaSeeking(iface)->stop;
    return S_OK;
}

static HRESULT WINAPI seeking_GetStopPosition(IMediaSeeking *iface, LONGLONG *stop)
{
    *stop = impl_from_IMediaSeeking(iface)->stop;
    return S_OK;
}

static HRESULT WINAPI seeking_GetCurrentPosition(IMediaSeeking *iface, LONGLONG *current)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI seeking_ConvertTimeFormat(IMediaSeeking *iface, LONGLONG *target, const GUID *target_format,
                                                LONGLONG source, const GUID *source_format)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI seeking_SetPositions(IMediaSeeking *iface, LONGLONG *current, DWORD current_flags,
                                           LONGLONG *stop, DWORD stop_flags)
{
    struct test_renderer *filter = impl_from_IMediaSeeking(iface);

    if (stop && (stop_flags & AM_SEEKING_PositioningBitsMask) == AM_SEEKING_AbsolutePositioning)
        filter->stop = *stop;
    if (stop && (stop_flags & AM_SEEKING_ReturnTime))
        *stop = filter->stop;
    return S_OK;
}

static HRESULT WINAPI seeking_GetPositions(IMediaSeeking *iface, LONGLONG *current, LONGLONG *stop)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI seeking_GetAvailable(IMediaSeeking *iface, LONGLONG *earliest, LONGLONG *latest)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI seeking_SetRate(IMediaSeeking *iface, double rate)
{
    return rate == 1.0 ? S_OK : E_NOTIMPL;
}

static HRESULT WINAPI seeking_GetRate(IMediaSeeking *iface, double *rate)
{
    *rate = 1.0;
    return S_OK;
}

static HRESULT WINAPI seeking_GetPreroll(IMediaSeeking *iface, LONGLONG *preroll)
{
    *preroll = 0;
    return S_OK;
}

static const IMediaSeekingVtbl seeking_vtbl =
{
    seeking_QueryInterface,
    seeking_AddRef,
    seeking_Release,
    seeking_GetCapabilities,
    seeking_CheckCapabilities,
    seeking_IsFormatSupported,
    seeking_QueryPreferredFormat,
    seeking_GetTimeFormat,
    seeking_IsUsingTimeFormat,
    seeking_SetTimeFormat,
    seeking_GetDuration,
    seeking_GetStopPosition,
    seeking_GetCurrentPosition,
    seeking_ConvertTimeFormat,
    seeking_SetPositions,
    seeking_GetPositions,
    seeking_GetAvailable,
    seeking_SetRate,
    seeking_GetRate,
    seeking_GetPreroll,
};

static LONGLONG
CurrentPosition(IMediaSeeking *Seeking)
{
    LONGLONG Time = -1;
    HRESULT hr;

    hr = IMediaSeeking_GetCurrentPosition(Seeking, &Time);
    ok(hr == S_OK, "GetCurrentPosition returned %#lx\n", hr);
    return Time;
}

START_TEST(FilterGraphPosition)
{
    struct test_clock Clock = { { &clock_vtbl } };
    struct test_renderer Renderer = { { &filter_vtbl }, { &seeking_vtbl }, { &enum_pins_vtbl }, 1, State_Stopped };
    IMediaEventSink *EventSink = NULL;
    IMediaControl *Control = NULL;
    IMediaSeeking *Seeking = NULL;
    IFilterGraph2 *Graph;
    IMediaFilter *Filter = NULL;
    LONGLONG Time;
    HRESULT hr;

    Renderer.stop = MS(6000);

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = CoCreateInstance(&CLSID_FilterGraph, NULL, CLSCTX_INPROC_SERVER, &IID_IFilterGraph2, (void **)&Graph);
    ok(hr == S_OK, "CoCreateInstance returned %#lx\n", hr);
    if (FAILED(hr))
    {
        CoUninitialize();
        return;
    }

    hr = IFilterGraph2_AddFilter(Graph, &Renderer.IBaseFilter_iface, L"renderer");
    ok(hr == S_OK, "AddFilter returned %#lx\n", hr);
    hr = IFilterGraph2_QueryInterface(Graph, &IID_IMediaControl, (void **)&Control);
    ok(hr == S_OK, "QueryInterface IMediaControl returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IFilterGraph2_QueryInterface(Graph, &IID_IMediaSeeking, (void **)&Seeking);
        ok(hr == S_OK, "QueryInterface IMediaSeeking returned %#lx\n", hr);
    }
    if (SUCCEEDED(hr))
    {
        hr = IFilterGraph2_QueryInterface(Graph, &IID_IMediaFilter, (void **)&Filter);
        ok(hr == S_OK, "QueryInterface IMediaFilter returned %#lx\n", hr);
    }
    if (SUCCEEDED(hr))
    {
        hr = IFilterGraph2_QueryInterface(Graph, &IID_IMediaEventSink, (void **)&EventSink);
        ok(hr == S_OK, "QueryInterface IMediaEventSink returned %#lx\n", hr);
    }
    if (FAILED(hr))
        goto Cleanup;

    hr = IMediaFilter_SetSyncSource(Filter, &Clock.IReferenceClock_iface);
    ok(hr == S_OK, "SetSyncSource returned %#lx\n", hr);

    Clock.time = MS(10000);
    hr = IMediaControl_Run(Control);
    ok(SUCCEEDED(hr), "Run returned %#lx\n", hr);
    ok(Renderer.start == MS(10010), "Run started the renderer at %I64d\n", Renderer.start);
    Time = CurrentPosition(Seeking);
    ok(Time == 0, "Position after Run is %I64d\n", Time);
    hr = IMediaEventSink_Notify(EventSink, EC_COMPLETE, S_OK, (LONG_PTR)&Renderer.IBaseFilter_iface);
    ok(hr == S_OK, "Notify returned %#lx\n", hr);

    Clock.time = MS(13000);
    Time = CurrentPosition(Seeking);
    ok(Time == MS(6000), "Position running after EC_COMPLETE is %I64d\n", Time);

    hr = IMediaControl_Pause(Control);
    ok(hr == S_OK, "Pause returned %#lx\n", hr);
    Time = CurrentPosition(Seeking);
    ok(Time == MS(6000), "Position paused after EC_COMPLETE is %I64d\n", Time);

    hr = IMediaControl_Stop(Control);
    ok(hr == S_OK, "Stop returned %#lx\n", hr);
    Time = CurrentPosition(Seeking);
    ok(Time == MS(6000), "Position stopped after EC_COMPLETE is %I64d\n", Time);

    Time = 0;
    hr = IMediaSeeking_SetPositions(Seeking, &Time, AM_SEEKING_AbsolutePositioning, NULL, AM_SEEKING_NoPositioning);
    ok(hr == S_OK, "SetPositions returned %#lx\n", hr);
    Time = CurrentPosition(Seeking);
    ok(Time == 0, "Position after the rewind is %I64d\n", Time);

    Clock.time = MS(20000);
    hr = IMediaControl_Run(Control);
    ok(SUCCEEDED(hr), "Run returned %#lx\n", hr);
    ok(Renderer.start == MS(20010), "First Run started the renderer at %I64d\n", Renderer.start);
    Time = CurrentPosition(Seeking);
    ok(Time == 0, "Position after the first Run is %I64d\n", Time);
    Clock.time = MS(20005);
    Time = CurrentPosition(Seeking);
    ok(Time == 0, "Position 5 ms after the first Run is %I64d\n", Time);
    Clock.time = MS(21000);
    Time = CurrentPosition(Seeking);
    ok(Time == MS(990), "Position after one second of the first run is %I64d\n", Time);
    hr = IMediaControl_Pause(Control);
    ok(hr == S_OK, "Pause returned %#lx\n", hr);
    Time = CurrentPosition(Seeking);
    ok(Time == MS(990), "Position after the first Pause is %I64d\n", Time);

    Clock.time = MS(30000);
    hr = IMediaControl_Run(Control);
    ok(SUCCEEDED(hr), "Run returned %#lx\n", hr);
    ok(Renderer.start == MS(29020), "Second Run started the renderer at %I64d\n", Renderer.start);
    Time = CurrentPosition(Seeking);
    ok(Time == MS(980), "Position after the second Run is %I64d\n", Time);
    Clock.time = MS(31000);
    Time = CurrentPosition(Seeking);
    ok(Time == MS(1980), "Position after one second of the second run is %I64d\n", Time);
    hr = IMediaControl_Pause(Control);
    ok(hr == S_OK, "Pause returned %#lx\n", hr);
    Time = CurrentPosition(Seeking);
    ok(Time == MS(1980), "Position after the second Pause is %I64d\n", Time);

    hr = IMediaControl_Stop(Control);
    ok(hr == S_OK, "Stop returned %#lx\n", hr);
    trace("clock advise calls %ld\n", Clock.advise_calls);

Cleanup:
    if (Filter)
        IMediaFilter_Release(Filter);
    if (Control)
        IMediaControl_Release(Control);
    if (Seeking)
        IMediaSeeking_Release(Seeking);
    if (EventSink)
        IMediaEventSink_Release(EventSink);
    IFilterGraph2_Release(Graph);
    CoUninitialize();
}
