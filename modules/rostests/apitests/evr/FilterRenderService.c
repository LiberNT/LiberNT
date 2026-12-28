/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests how the EVR filter answers IMFGetService for each service
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE

#include <apitest.h>
#include <dshow.h>
#include <d3d9.h>
#include <evr.h>
#include <mferror.h>
#include <initguid.h>
#include <evr9.h>
#include <dxva2api.h>
#include <mfapi.h>

struct test_object
{
    IMFTransform IMFTransform_iface;
    IMFVideoPresenter IMFVideoPresenter_iface;
    IMFGetService IMFGetService_iface;
    IMFTopologyServiceLookupClient IMFTopologyServiceLookupClient_iface;
    IMFVideoDeviceID IMFVideoDeviceID_iface;
    IMFVideoDisplayControl IMFVideoDisplayControl_iface;
    BOOL is_mixer;
    LONG refcount;
    LONG service_calls;
    GUID last_service;
    GUID last_iid;
};

static struct test_object Mixer, Presenter;
static IDirect3DDeviceManager9 *DeviceManager;
static IMFAttributes *MixerAttributes;
static LONG MixerSetManagerCalls;

static HRESULT object_qi(struct test_object *object, REFIID riid, void **out)
{
    if (IsEqualGUID(riid, &IID_IUnknown))
        *out = object->is_mixer ? (void *)&object->IMFTransform_iface : (void *)&object->IMFVideoPresenter_iface;
    else if (object->is_mixer && IsEqualGUID(riid, &IID_IMFTransform))
        *out = &object->IMFTransform_iface;
    else if (!object->is_mixer && (IsEqualGUID(riid, &IID_IMFVideoPresenter) || IsEqualGUID(riid, &IID_IMFClockStateSink)))
        *out = &object->IMFVideoPresenter_iface;
    else if (object->is_mixer && MixerAttributes && IsEqualGUID(riid, &IID_IMFAttributes))
    {
        IMFAttributes_AddRef(MixerAttributes);
        *out = MixerAttributes;
        return S_OK;
    }
    else if (IsEqualGUID(riid, &IID_IMFGetService))
        *out = &object->IMFGetService_iface;
    else if (IsEqualGUID(riid, &IID_IMFTopologyServiceLookupClient))
        *out = &object->IMFTopologyServiceLookupClient_iface;
    else if (IsEqualGUID(riid, &IID_IMFVideoDeviceID))
        *out = &object->IMFVideoDeviceID_iface;
    else if (!object->is_mixer && IsEqualGUID(riid, &IID_IMFVideoDisplayControl))
        *out = &object->IMFVideoDisplayControl_iface;
    else
    {
        *out = NULL;
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&object->refcount);
    return S_OK;
}

#define OBJECT_IUNKNOWN(prefix, type, field) \
    static struct test_object *prefix##_impl(type *iface) { return CONTAINING_RECORD(iface, struct test_object, field); } \
    static HRESULT WINAPI prefix##_QueryInterface(type *iface, REFIID riid, void **out) { return object_qi(prefix##_impl(iface), riid, out); } \
    static ULONG WINAPI prefix##_AddRef(type *iface) { return InterlockedIncrement(&prefix##_impl(iface)->refcount); } \
    static ULONG WINAPI prefix##_Release(type *iface) { return InterlockedDecrement(&prefix##_impl(iface)->refcount); }

OBJECT_IUNKNOWN(mt, IMFTransform, IMFTransform_iface)
OBJECT_IUNKNOWN(vp, IMFVideoPresenter, IMFVideoPresenter_iface)
OBJECT_IUNKNOWN(gs, IMFGetService, IMFGetService_iface)
OBJECT_IUNKNOWN(lc, IMFTopologyServiceLookupClient, IMFTopologyServiceLookupClient_iface)
OBJECT_IUNKNOWN(di, IMFVideoDeviceID, IMFVideoDeviceID_iface)
OBJECT_IUNKNOWN(dc, IMFVideoDisplayControl, IMFVideoDisplayControl_iface)

static HRESULT WINAPI mt_GetStreamLimits(IMFTransform *iface, DWORD *a, DWORD *b, DWORD *c, DWORD *d) { return E_NOTIMPL; }
static HRESULT WINAPI mt_GetStreamCount(IMFTransform *iface, DWORD *inputs, DWORD *outputs) { return E_NOTIMPL; }
static HRESULT WINAPI mt_GetStreamIDs(IMFTransform *iface, DWORD a, DWORD *b, DWORD c, DWORD *d) { return E_NOTIMPL; }
static HRESULT WINAPI mt_GetInputStreamInfo(IMFTransform *iface, DWORD id, MFT_INPUT_STREAM_INFO *info) { return E_NOTIMPL; }
static HRESULT WINAPI mt_GetOutputStreamInfo(IMFTransform *iface, DWORD id, MFT_OUTPUT_STREAM_INFO *info) { return E_NOTIMPL; }
static HRESULT WINAPI mt_GetAttributes(IMFTransform *iface, IMFAttributes **attributes) { return E_NOTIMPL; }
static HRESULT WINAPI mt_GetInputStreamAttributes(IMFTransform *iface, DWORD id, IMFAttributes **attributes) { return E_NOTIMPL; }
static HRESULT WINAPI mt_GetOutputStreamAttributes(IMFTransform *iface, DWORD id, IMFAttributes **attributes) { return E_NOTIMPL; }
static HRESULT WINAPI mt_DeleteInputStream(IMFTransform *iface, DWORD id) { return E_NOTIMPL; }
static HRESULT WINAPI mt_AddInputStreams(IMFTransform *iface, DWORD count, DWORD *ids) { return E_NOTIMPL; }
static HRESULT WINAPI mt_GetInputAvailableType(IMFTransform *iface, DWORD id, DWORD index, IMFMediaType **type) { return E_NOTIMPL; }
static HRESULT WINAPI mt_GetOutputAvailableType(IMFTransform *iface, DWORD id, DWORD index, IMFMediaType **type) { return E_NOTIMPL; }
static HRESULT WINAPI mt_SetInputType(IMFTransform *iface, DWORD id, IMFMediaType *type, DWORD flags) { return DeviceManager ? S_OK : E_NOTIMPL; }
static HRESULT WINAPI mt_SetOutputType(IMFTransform *iface, DWORD id, IMFMediaType *type, DWORD flags) { return E_NOTIMPL; }
static HRESULT WINAPI mt_GetInputCurrentType(IMFTransform *iface, DWORD id, IMFMediaType **type) { return E_NOTIMPL; }
static HRESULT WINAPI mt_GetOutputCurrentType(IMFTransform *iface, DWORD id, IMFMediaType **type) { return E_NOTIMPL; }
static HRESULT WINAPI mt_GetInputStatus(IMFTransform *iface, DWORD id, DWORD *flags) { return E_NOTIMPL; }
static HRESULT WINAPI mt_GetOutputStatus(IMFTransform *iface, DWORD *flags) { return E_NOTIMPL; }
static HRESULT WINAPI mt_SetOutputBounds(IMFTransform *iface, LONGLONG lower, LONGLONG upper) { return E_NOTIMPL; }
static HRESULT WINAPI mt_ProcessEvent(IMFTransform *iface, DWORD id, IMFMediaEvent *event) { return E_NOTIMPL; }
static HRESULT WINAPI mt_ProcessMessage(IMFTransform *iface, MFT_MESSAGE_TYPE message, ULONG_PTR param)
{
    if (message == MFT_MESSAGE_SET_D3D_MANAGER)
        InterlockedIncrement(&MixerSetManagerCalls);
    return S_OK;
}
static HRESULT WINAPI mt_ProcessInput(IMFTransform *iface, DWORD id, IMFSample *sample, DWORD flags) { return E_NOTIMPL; }
static HRESULT WINAPI mt_ProcessOutput(IMFTransform *iface, DWORD flags, DWORD count, MFT_OUTPUT_DATA_BUFFER *samples, DWORD *status) { return E_NOTIMPL; }

static const IMFTransformVtbl mt_vtbl =
{
    mt_QueryInterface, mt_AddRef, mt_Release,
    mt_GetStreamLimits, mt_GetStreamCount, mt_GetStreamIDs, mt_GetInputStreamInfo, mt_GetOutputStreamInfo,
    mt_GetAttributes, mt_GetInputStreamAttributes, mt_GetOutputStreamAttributes, mt_DeleteInputStream,
    mt_AddInputStreams, mt_GetInputAvailableType, mt_GetOutputAvailableType, mt_SetInputType, mt_SetOutputType,
    mt_GetInputCurrentType, mt_GetOutputCurrentType, mt_GetInputStatus, mt_GetOutputStatus, mt_SetOutputBounds,
    mt_ProcessEvent, mt_ProcessMessage, mt_ProcessInput, mt_ProcessOutput,
};

struct clock_event
{
    char kind;
    MFTIME time;
    LONGLONG offset;
};

static struct clock_event ClockEvents[16];
static LONG ClockEventCount;

static void record_clock_event(char kind, MFTIME time, LONGLONG offset)
{
    LONG index = InterlockedIncrement(&ClockEventCount) - 1;

    if (index < (LONG)ARRAYSIZE(ClockEvents))
    {
        ClockEvents[index].kind = kind;
        ClockEvents[index].time = time;
        ClockEvents[index].offset = offset;
    }
}

static HRESULT WINAPI vp_OnClockStart(IMFVideoPresenter *iface, MFTIME time, LONGLONG offset) { record_clock_event('S', time, offset); return S_OK; }
static HRESULT WINAPI vp_OnClockStop(IMFVideoPresenter *iface, MFTIME time) { record_clock_event('T', time, 0); return S_OK; }
static HRESULT WINAPI vp_OnClockPause(IMFVideoPresenter *iface, MFTIME time) { record_clock_event('P', time, 0); return S_OK; }
static HRESULT WINAPI vp_OnClockRestart(IMFVideoPresenter *iface, MFTIME time) { record_clock_event('R', time, 0); return S_OK; }
static HRESULT WINAPI vp_OnClockSetRate(IMFVideoPresenter *iface, MFTIME time, float rate) { record_clock_event('E', time, 0); return S_OK; }
static HRESULT WINAPI vp_ProcessMessage(IMFVideoPresenter *iface, MFVP_MESSAGE_TYPE message, ULONG_PTR param) { return S_OK; }
static HRESULT WINAPI vp_GetCurrentMediaType(IMFVideoPresenter *iface, IMFVideoMediaType **type) { return MF_E_NOT_INITIALIZED; }

static const IMFVideoPresenterVtbl vp_vtbl =
{
    vp_QueryInterface, vp_AddRef, vp_Release,
    vp_OnClockStart, vp_OnClockStop, vp_OnClockPause, vp_OnClockRestart, vp_OnClockSetRate,
    vp_ProcessMessage, vp_GetCurrentMediaType,
};

static HRESULT WINAPI gs_GetService(IMFGetService *iface, REFGUID service, REFIID riid, void **out)
{
    struct test_object *object = gs_impl(iface);

    InterlockedIncrement(&object->service_calls);
    object->last_service = *service;
    object->last_iid = *riid;
    *out = NULL;
    if (!object->is_mixer && IsEqualGUID(service, &MR_VIDEO_RENDER_SERVICE) && IsEqualGUID(riid, &IID_IMFVideoDisplayControl))
        return object_qi(object, riid, out);
    if (!object->is_mixer && DeviceManager && IsEqualGUID(service, &MR_VIDEO_RENDER_SERVICE) &&
        IsEqualGUID(riid, &IID_IDirect3DDeviceManager9))
    {
        IDirect3DDeviceManager9_AddRef(DeviceManager);
        *out = DeviceManager;
        return S_OK;
    }
    return E_NOINTERFACE;
}

static const IMFGetServiceVtbl gs_vtbl = { gs_QueryInterface, gs_AddRef, gs_Release, gs_GetService };

struct lookup_result
{
    HRESULT hr;
    DWORD count;
    IUnknown *object;
};

static LONG PresenterInitCalls, PresenterReleaseCalls;
static struct lookup_result ClockLookup;

static void lookup_render_service(IMFTopologyServiceLookup *lookup, REFIID riid, struct lookup_result *result)
{
    if (result->object)
        IUnknown_Release(result->object);
    result->object = NULL;
    result->count = 1;
    result->hr = IMFTopologyServiceLookup_LookupService(lookup, MF_SERVICE_LOOKUP_GLOBAL, 0, &MR_VIDEO_RENDER_SERVICE,
                                                        riid, (void **)&result->object, &result->count);
}

static HRESULT WINAPI lc_InitServicePointers(IMFTopologyServiceLookupClient *iface, IMFTopologyServiceLookup *lookup)
{
    if (lc_impl(iface)->is_mixer)
        return S_OK;
    InterlockedIncrement(&PresenterInitCalls);
    lookup_render_service(lookup, &IID_IMFClock, &ClockLookup);
    return S_OK;
}

static HRESULT WINAPI lc_ReleaseServicePointers(IMFTopologyServiceLookupClient *iface)
{
    if (!lc_impl(iface)->is_mixer)
        InterlockedIncrement(&PresenterReleaseCalls);
    return S_OK;
}

static const IMFTopologyServiceLookupClientVtbl lc_vtbl =
{
    lc_QueryInterface, lc_AddRef, lc_Release, lc_InitServicePointers, lc_ReleaseServicePointers,
};

static HRESULT WINAPI di_GetDeviceID(IMFVideoDeviceID *iface, IID *device_id)
{
    *device_id = IID_IDirect3DDevice9;
    return S_OK;
}

static const IMFVideoDeviceIDVtbl di_vtbl = { di_QueryInterface, di_AddRef, di_Release, di_GetDeviceID };

static HRESULT WINAPI dc_GetNativeVideoSize(IMFVideoDisplayControl *iface, SIZE *video, SIZE *aspect) { return E_NOTIMPL; }
static HRESULT WINAPI dc_GetIdealVideoSize(IMFVideoDisplayControl *iface, SIZE *min, SIZE *max) { return E_NOTIMPL; }
static HRESULT WINAPI dc_SetVideoPosition(IMFVideoDisplayControl *iface, const MFVideoNormalizedRect *source, const RECT *dest) { return S_OK; }
static HRESULT WINAPI dc_GetVideoPosition(IMFVideoDisplayControl *iface, MFVideoNormalizedRect *source, RECT *dest) { return E_NOTIMPL; }
static HRESULT WINAPI dc_SetAspectRatioMode(IMFVideoDisplayControl *iface, DWORD mode) { return S_OK; }
static HRESULT WINAPI dc_GetAspectRatioMode(IMFVideoDisplayControl *iface, DWORD *mode) { return E_NOTIMPL; }
static HRESULT WINAPI dc_SetVideoWindow(IMFVideoDisplayControl *iface, HWND window) { return S_OK; }
static HRESULT WINAPI dc_GetVideoWindow(IMFVideoDisplayControl *iface, HWND *window) { return E_NOTIMPL; }
static HRESULT WINAPI dc_RepaintVideo(IMFVideoDisplayControl *iface) { return S_OK; }
static HRESULT WINAPI dc_GetCurrentImage(IMFVideoDisplayControl *iface, BITMAPINFOHEADER *header, BYTE **dib, DWORD *size, LONGLONG *time) { return E_NOTIMPL; }
static HRESULT WINAPI dc_SetBorderColor(IMFVideoDisplayControl *iface, COLORREF color) { return S_OK; }
static HRESULT WINAPI dc_GetBorderColor(IMFVideoDisplayControl *iface, COLORREF *color) { return E_NOTIMPL; }
static HRESULT WINAPI dc_SetRenderingPrefs(IMFVideoDisplayControl *iface, DWORD flags) { return S_OK; }
static HRESULT WINAPI dc_GetRenderingPrefs(IMFVideoDisplayControl *iface, DWORD *flags) { return E_NOTIMPL; }
static HRESULT WINAPI dc_SetFullscreen(IMFVideoDisplayControl *iface, BOOL fullscreen) { return S_OK; }
static HRESULT WINAPI dc_GetFullscreen(IMFVideoDisplayControl *iface, BOOL *fullscreen) { return E_NOTIMPL; }

static const IMFVideoDisplayControlVtbl dc_vtbl =
{
    dc_QueryInterface, dc_AddRef, dc_Release,
    dc_GetNativeVideoSize, dc_GetIdealVideoSize, dc_SetVideoPosition, dc_GetVideoPosition,
    dc_SetAspectRatioMode, dc_GetAspectRatioMode, dc_SetVideoWindow, dc_GetVideoWindow, dc_RepaintVideo,
    dc_GetCurrentImage, dc_SetBorderColor, dc_GetBorderColor, dc_SetRenderingPrefs, dc_GetRenderingPrefs,
    dc_SetFullscreen, dc_GetFullscreen,
};

static void init_object(struct test_object *object, BOOL is_mixer)
{
    memset(object, 0, sizeof(*object));
    object->IMFTransform_iface.lpVtbl = &mt_vtbl;
    object->IMFVideoPresenter_iface.lpVtbl = &vp_vtbl;
    object->IMFGetService_iface.lpVtbl = &gs_vtbl;
    object->IMFTopologyServiceLookupClient_iface.lpVtbl = &lc_vtbl;
    object->IMFVideoDeviceID_iface.lpVtbl = &di_vtbl;
    object->IMFVideoDisplayControl_iface.lpVtbl = &dc_vtbl;
    object->is_mixer = is_mixer;
    object->refcount = 1;
}

static void test_get_service(IMFGetService *service, REFGUID guid, REFIID riid, HRESULT expect_hr,
                             LONG expect_mixer, LONG expect_presenter, const char *name)
{
    IUnknown *unk = NULL;
    HRESULT hr;

    Mixer.service_calls = Presenter.service_calls = 0;
    hr = IMFGetService_GetService(service, guid, riid, (void **)&unk);
    ok(hr == expect_hr, "%s: GetService returned %#lx, expected %#lx\n", name, hr, expect_hr);
    ok((unk != NULL) == SUCCEEDED(expect_hr), "%s: GetService returned %p\n", name, unk);
    ok(Mixer.service_calls == expect_mixer, "%s: mixer GetService called %ld times, expected %ld\n",
       name, Mixer.service_calls, expect_mixer);
    ok(Presenter.service_calls == expect_presenter, "%s: presenter GetService called %ld times, expected %ld\n",
       name, Presenter.service_calls, expect_presenter);
    if (expect_mixer)
        ok(IsEqualGUID(&Mixer.last_service, guid) && IsEqualGUID(&Mixer.last_iid, riid), "%s: mixer got another request\n", name);
    if (expect_presenter)
        ok(IsEqualGUID(&Presenter.last_service, guid) && IsEqualGUID(&Presenter.last_iid, riid), "%s: presenter got another request\n", name);
    if (unk)
        IUnknown_Release(unk);
}

START_TEST(FilterRenderService)
{
    IMFVideoRenderer *renderer = NULL, *queried = NULL;
    IEVRFilterConfig *config = NULL, *config_service = NULL;
    IMFGetService *service = NULL;
    IBaseFilter *filter = NULL;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx returned %#lx\n", hr);

    init_object(&Mixer, TRUE);
    init_object(&Presenter, FALSE);

    hr = CoCreateInstance(&CLSID_EnhancedVideoRenderer, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IBaseFilter, (void **)&filter);
    ok(hr == S_OK, "CoCreateInstance returned %#lx\n", hr);
    if (FAILED(hr))
    {
        CoUninitialize();
        return;
    }

    hr = IBaseFilter_QueryInterface(filter, &IID_IMFVideoRenderer, (void **)&queried);
    ok(hr == S_OK, "QueryInterface(IMFVideoRenderer) returned %#lx\n", hr);
    hr = IMFVideoRenderer_InitializeRenderer(queried, &Mixer.IMFTransform_iface, &Presenter.IMFVideoPresenter_iface);
    ok(hr == S_OK, "InitializeRenderer returned %#lx\n", hr);

    hr = IBaseFilter_QueryInterface(filter, &IID_IMFGetService, (void **)&service);
    ok(hr == S_OK, "QueryInterface(IMFGetService) returned %#lx\n", hr);

    Mixer.service_calls = Presenter.service_calls = 0;
    hr = IMFGetService_GetService(service, &MR_VIDEO_RENDER_SERVICE, &IID_IMFVideoRenderer, (void **)&renderer);
    ok(hr == S_OK, "GetService(IMFVideoRenderer) returned %#lx\n", hr);
    ok(renderer == queried, "GetService(IMFVideoRenderer) returned %p, expected %p\n", renderer, queried);
    ok(Presenter.service_calls == 0, "presenter GetService called %ld times\n", Presenter.service_calls);
    if (renderer)
        IMFVideoRenderer_Release(renderer);

    hr = IBaseFilter_QueryInterface(filter, &IID_IEVRFilterConfig, (void **)&config);
    ok(hr == S_OK, "QueryInterface(IEVRFilterConfig) returned %#lx\n", hr);
    hr = IMFGetService_GetService(service, &MR_VIDEO_RENDER_SERVICE, &IID_IEVRFilterConfig, (void **)&config_service);
    ok(hr == S_OK, "GetService(IEVRFilterConfig) returned %#lx\n", hr);
    ok(config_service == config, "GetService(IEVRFilterConfig) returned %p, expected %p\n", config_service, config);
    if (config_service)
        IEVRFilterConfig_Release(config_service);
    if (config)
        IEVRFilterConfig_Release(config);

    test_get_service(service, &MR_VIDEO_RENDER_SERVICE, &IID_IBaseFilter, S_OK, 0, 0, "render IBaseFilter");
    test_get_service(service, &MR_VIDEO_RENDER_SERVICE, &IID_IMFVideoDisplayControl, S_OK, 0, 1, "render IMFVideoDisplayControl");
    test_get_service(service, &MR_VIDEO_RENDER_SERVICE, &IID_IMFVideoMixerControl, E_NOINTERFACE, 0, 1, "render IMFVideoMixerControl");
    test_get_service(service, &MR_VIDEO_MIXER_SERVICE, &IID_IMFVideoMixerControl, E_NOINTERFACE, 1, 0, "mixer IMFVideoMixerControl");
    test_get_service(service, &MR_VIDEO_MIXER_SERVICE, &IID_IMFVideoRenderer, E_NOINTERFACE, 1, 0, "mixer IMFVideoRenderer");
    test_get_service(service, &MR_VIDEO_ACCELERATION_SERVICE, &IID_IDirect3DDeviceManager9, E_NOINTERFACE, 0, 1, "acceleration IDirect3DDeviceManager9");
    test_get_service(service, &MR_VIDEO_ACCELERATION_SERVICE, &IID_IMFVideoRenderer, E_NOINTERFACE, 0, 1, "acceleration IMFVideoRenderer");
    test_get_service(service, &IID_IUnknown, &IID_IMFVideoRenderer, MF_E_UNSUPPORTED_SERVICE, 0, 0, "unknown service");

    IMFGetService_Release(service);
    IMFVideoRenderer_Release(queried);
    IBaseFilter_Release(filter);
    ok(Mixer.refcount == 1, "mixer refcount %ld\n", Mixer.refcount);
    ok(Presenter.refcount == 1, "presenter refcount %ld\n", Presenter.refcount);
    CoUninitialize();
}

static HRESULT WINAPI pin_QueryInterface(IPin *iface, REFIID riid, void **out)
{
    if (IsEqualGUID(riid, &IID_IUnknown) || IsEqualGUID(riid, &IID_IPin))
    {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI pin_AddRef(IPin *iface) { return 2; }
static ULONG WINAPI pin_Release(IPin *iface) { return 1; }
static HRESULT WINAPI pin_Connect(IPin *iface, IPin *peer, const AM_MEDIA_TYPE *mt) { return E_NOTIMPL; }
static HRESULT WINAPI pin_ReceiveConnection(IPin *iface, IPin *peer, const AM_MEDIA_TYPE *mt) { return E_NOTIMPL; }
static HRESULT WINAPI pin_Disconnect(IPin *iface) { return S_OK; }
static HRESULT WINAPI pin_ConnectedTo(IPin *iface, IPin **peer) { return E_NOTIMPL; }
static HRESULT WINAPI pin_ConnectionMediaType(IPin *iface, AM_MEDIA_TYPE *mt) { return E_NOTIMPL; }

static HRESULT WINAPI pin_QueryPinInfo(IPin *iface, PIN_INFO *info)
{
    info->pFilter = NULL;
    info->dir = PINDIR_OUTPUT;
    lstrcpyW(info->achName, L"Output");
    return S_OK;
}

static HRESULT WINAPI pin_QueryDirection(IPin *iface, PIN_DIRECTION *dir)
{
    *dir = PINDIR_OUTPUT;
    return S_OK;
}

static HRESULT WINAPI pin_QueryId(IPin *iface, WCHAR **id) { return E_NOTIMPL; }
static HRESULT WINAPI pin_QueryAccept(IPin *iface, const AM_MEDIA_TYPE *mt) { return S_OK; }
static HRESULT WINAPI pin_EnumMediaTypes(IPin *iface, IEnumMediaTypes **types) { return E_NOTIMPL; }
static HRESULT WINAPI pin_QueryInternalConnections(IPin *iface, IPin **pins, ULONG *count) { return E_NOTIMPL; }
static HRESULT WINAPI pin_EndOfStream(IPin *iface) { return S_OK; }
static HRESULT WINAPI pin_BeginFlush(IPin *iface) { return S_OK; }
static HRESULT WINAPI pin_EndFlush(IPin *iface) { return S_OK; }
static HRESULT WINAPI pin_NewSegment(IPin *iface, REFERENCE_TIME start, REFERENCE_TIME stop, double rate) { return S_OK; }

static const IPinVtbl pin_vtbl =
{
    pin_QueryInterface, pin_AddRef, pin_Release, pin_Connect, pin_ReceiveConnection, pin_Disconnect,
    pin_ConnectedTo, pin_ConnectionMediaType, pin_QueryPinInfo, pin_QueryDirection, pin_QueryId,
    pin_QueryAccept, pin_EnumMediaTypes, pin_QueryInternalConnections, pin_EndOfStream, pin_BeginFlush,
    pin_EndFlush, pin_NewSegment,
};

static IPin SourcePin = { &pin_vtbl };

static BOOL create_device_manager(HWND window)
{
    D3DPRESENT_PARAMETERS params = { 0 };
    IDirect3DDevice9 *device = NULL;
    IDirect3D9 *d3d;
    UINT token;
    HRESULT hr;

    if (!(d3d = Direct3DCreate9(D3D_SDK_VERSION)))
        return FALSE;
    params.Windowed = TRUE;
    params.SwapEffect = D3DSWAPEFFECT_DISCARD;
    params.BackBufferWidth = 64;
    params.BackBufferHeight = 64;
    params.hDeviceWindow = window;
    hr = IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window,
                                 D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED, &params, &device);
    IDirect3D9_Release(d3d);
    if (FAILED(hr))
        return FALSE;
    hr = DXVA2CreateDirect3DDeviceManager9(&token, &DeviceManager);
    if (SUCCEEDED(hr))
        hr = IDirect3DDeviceManager9_ResetDevice(DeviceManager, device, token);
    IDirect3DDevice9_Release(device);
    if (FAILED(hr) && DeviceManager)
    {
        IDirect3DDeviceManager9_Release(DeviceManager);
        DeviceManager = NULL;
    }
    return DeviceManager != NULL;
}

static void events_string(char *out)
{
    LONG index;

    for (index = 0; index < ClockEventCount && index < (LONG)ARRAYSIZE(ClockEvents); index++)
        out[index] = ClockEvents[index].kind;
    out[index] = 0;
}

static void check_events(const char *expect, int line)
{
    char kinds[ARRAYSIZE(ClockEvents) + 1];

    events_string(kinds);
    ok_(__FILE__, line)(!strcmp(kinds, expect), "clock sink calls \"%s\", expected \"%s\"\n", kinds, expect);
}

static void check_last_time(IReferenceClock *reference, REFERENCE_TIME before, REFERENCE_TIME after, int line)
{
    LONG last = ClockEventCount - 1;
    LONGLONG value;

    if (last < 0 || last >= (LONG)ARRAYSIZE(ClockEvents))
        return;
    value = ClockEvents[last].kind == 'S' ? ClockEvents[last].offset : ClockEvents[last].time;
    ok_(__FILE__, line)(value >= before && value <= after, "%c got reference time %I64d, expected %I64d..%I64d\n",
                        ClockEvents[last].kind, value, before, after);
}

static void check_clock_state(IMFClock *clock, MFCLOCK_STATE expect, int line)
{
    MFCLOCK_STATE state = 0xdead;
    HRESULT hr;

    hr = IMFClock_GetState(clock, 0, &state);
    ok_(__FILE__, line)(hr == S_OK, "GetState returned %#lx\n", hr);
    ok_(__FILE__, line)(state == expect, "clock state %d, expected %d\n", state, expect);
}

static void test_clock_object(IMFClock *clock)
{
    MFCLOCK_PROPERTIES props;
    MFCLOCK_STATE state;
    LONGLONG clock_time;
    MFTIME system_time;
    DWORD value;
    HRESULT hr;

    check_clock_state(clock, MFCLOCK_STATE_INVALID, __LINE__);
    hr = IMFClock_GetState(clock, 1, &state);
    ok(hr == MF_E_CLOCK_INVALID_CONTINUITY_KEY, "GetState(1) returned %#lx\n", hr);
    hr = IMFClock_GetState(clock, 0, NULL);
    ok(hr == E_POINTER, "GetState(NULL) returned %#lx\n", hr);
    value = 0xdead;
    hr = IMFClock_GetClockCharacteristics(clock, &value);
    ok(hr == S_OK && value == MFCLOCK_CHARACTERISTICS_FLAG_FREQUENCY_10MHZ, "GetClockCharacteristics %#lx %#lx\n", hr, value);
    value = 0xdead;
    hr = IMFClock_GetContinuityKey(clock, &value);
    ok(hr == S_OK && value == 0, "GetContinuityKey %#lx %#lx\n", hr, value);
    memset(&props, 0xcc, sizeof(props));
    hr = IMFClock_GetProperties(clock, &props);
    ok(hr == S_OK, "GetProperties returned %#lx\n", hr);
    ok(props.qwCorrelationRate == 0 && IsEqualGUID(&props.guidClockId, &GUID_NULL) && props.dwClockFlags == 0,
       "properties rate %I64u id %s flags %#lx\n", props.qwCorrelationRate, wine_dbgstr_guid(&props.guidClockId), props.dwClockFlags);
    ok(props.qwClockFrequency == MFCLOCK_FREQUENCY_HNS && props.dwClockTolerance == MFCLOCK_TOLERANCE_UNKNOWN &&
       props.dwClockJitter == 1, "properties frequency %I64u tolerance %lu jitter %lu\n",
       props.qwClockFrequency, props.dwClockTolerance, props.dwClockJitter);
    hr = IMFClock_GetCorrelatedTime(clock, 1, &clock_time, &system_time);
    ok(hr == MF_E_CLOCK_INVALID_CONTINUITY_KEY, "GetCorrelatedTime(1) returned %#lx\n", hr);
    hr = IMFClock_GetCorrelatedTime(clock, 0, NULL, &system_time);
    ok(hr == E_POINTER, "GetCorrelatedTime(NULL) returned %#lx\n", hr);
}

static void test_connected_clock(IBaseFilter *filter)
{
    REFERENCE_TIME before, after, start;
    IReferenceClock *reference = NULL;
    LONGLONG clock_time;
    MFTIME system_time;
    IMFClock *clock = NULL;
    HRESULT hr;

    ok(ClockLookup.hr == E_NOINTERFACE, "IMFClock lookup without a reference clock returned %#lx\n", ClockLookup.hr);
    ok(ClockLookup.object == NULL, "IMFClock lookup without a reference clock returned %p\n", ClockLookup.object);

    hr = CoCreateInstance(&CLSID_SystemClock, NULL, CLSCTX_INPROC_SERVER, &IID_IReferenceClock, (void **)&reference);
    ok(hr == S_OK, "CoCreateInstance(SystemClock) returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    ok(MixerSetManagerCalls != 0, "the mixer never got the device manager\n");
    PresenterInitCalls = PresenterReleaseCalls = MixerSetManagerCalls = 0;
    hr = IBaseFilter_SetSyncSource(filter, reference);
    ok(hr == S_OK, "SetSyncSource returned %#lx\n", hr);
    ok(MixerSetManagerCalls == 0, "SetSyncSource sent the device manager to the mixer %ld times\n", MixerSetManagerCalls);
    ok(PresenterReleaseCalls == 1, "SetSyncSource released the presenter services %ld times\n", PresenterReleaseCalls);
    ok(PresenterInitCalls == 1, "SetSyncSource initialized the presenter services %ld times\n", PresenterInitCalls);
    ok(ClockLookup.hr == S_OK, "IMFClock lookup returned %#lx\n", ClockLookup.hr);
    if (ClockLookup.object)
        IUnknown_QueryInterface(ClockLookup.object, &IID_IMFClock, (void **)&clock);
    ok(clock != NULL, "IMFClock lookup returned no clock\n");
    if (!clock)
    {
        IReferenceClock_Release(reference);
        return;
    }
    test_clock_object(clock);
    check_events("", __LINE__);

    hr = IBaseFilter_Pause(filter);
    ok(SUCCEEDED(hr), "Pause returned %#lx\n", hr);
    check_events("", __LINE__);

    IReferenceClock_GetTime(reference, &before);
    start = before + 10000000;
    hr = IBaseFilter_Run(filter, start);
    IReferenceClock_GetTime(reference, &after);
    ok(SUCCEEDED(hr), "Run returned %#lx\n", hr);
    check_events("S", __LINE__);
    check_last_time(reference, before, after, __LINE__);
    check_clock_state(clock, MFCLOCK_STATE_RUNNING, __LINE__);
    IReferenceClock_GetTime(reference, &before);
    hr = IMFClock_GetCorrelatedTime(clock, 0, &clock_time, &system_time);
    IReferenceClock_GetTime(reference, &after);
    ok(SUCCEEDED(hr), "GetCorrelatedTime returned %#lx\n", hr);
    ok(clock_time >= before - start && clock_time <= after - start, "clock time %I64d, expected %I64d..%I64d\n",
       clock_time, before - start, after - start);
    ok(system_time > 0, "system time %I64d\n", system_time);

    IReferenceClock_GetTime(reference, &before);
    hr = IBaseFilter_Pause(filter);
    IReferenceClock_GetTime(reference, &after);
    ok(SUCCEEDED(hr), "Pause returned %#lx\n", hr);
    check_events("SP", __LINE__);
    check_last_time(reference, before, after, __LINE__);
    check_clock_state(clock, MFCLOCK_STATE_PAUSED, __LINE__);

    IReferenceClock_GetTime(reference, &before);
    hr = IBaseFilter_Run(filter, start);
    IReferenceClock_GetTime(reference, &after);
    ok(SUCCEEDED(hr), "Run returned %#lx\n", hr);
    check_events("SPR", __LINE__);
    check_last_time(reference, before, after, __LINE__);
    check_clock_state(clock, MFCLOCK_STATE_RUNNING, __LINE__);

    IReferenceClock_GetTime(reference, &before);
    hr = IBaseFilter_Stop(filter);
    IReferenceClock_GetTime(reference, &after);
    ok(hr == S_OK, "Stop returned %#lx\n", hr);
    check_events("SPRT", __LINE__);
    check_last_time(reference, before, after, __LINE__);
    check_clock_state(clock, MFCLOCK_STATE_STOPPED, __LINE__);

    hr = IBaseFilter_SetSyncSource(filter, NULL);
    ok(hr == S_OK, "SetSyncSource(NULL) returned %#lx\n", hr);
    ok(ClockLookup.hr == E_NOINTERFACE, "IMFClock lookup without a reference clock returned %#lx\n", ClockLookup.hr);

    IMFClock_Release(clock);
    IReferenceClock_Release(reference);
}

START_TEST(FilterPresenterClock)
{
    IMFVideoRenderer *renderer = NULL;
    VIDEOINFOHEADER format = { 0 };
    AM_MEDIA_TYPE mt = { 0 };
    IBaseFilter *filter = NULL;
    IEnumPins *pins = NULL;
    IPin *sink = NULL;
    HWND window;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    init_object(&Mixer, TRUE);
    init_object(&Presenter, FALSE);

    hr = CoCreateInstance(&CLSID_EnhancedVideoRenderer, NULL, CLSCTX_INPROC_SERVER, &IID_IBaseFilter, (void **)&filter);
    ok(hr == S_OK, "CoCreateInstance(EVR) returned %#lx\n", hr);
    if (FAILED(hr))
    {
        CoUninitialize();
        return;
    }
    hr = IBaseFilter_QueryInterface(filter, &IID_IMFVideoRenderer, (void **)&renderer);
    ok(hr == S_OK, "QueryInterface(IMFVideoRenderer) returned %#lx\n", hr);
    if (SUCCEEDED(hr))
        hr = IMFVideoRenderer_InitializeRenderer(renderer, &Mixer.IMFTransform_iface, &Presenter.IMFVideoPresenter_iface);
    ok(hr == S_OK, "InitializeRenderer returned %#lx\n", hr);
    if (FAILED(hr))
    {
        if (renderer)
            IMFVideoRenderer_Release(renderer);
        IBaseFilter_Release(filter);
        CoUninitialize();
        return;
    }

    hr = MFCreateAttributes(&MixerAttributes, 1);
    ok(hr == S_OK, "MFCreateAttributes returned %#lx\n", hr);
    if (MixerAttributes)
        IMFAttributes_SetUINT32(MixerAttributes, &MF_SA_D3D_AWARE, 1);

    window = CreateWindowW(L"static", L"evr", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, NULL, NULL, NULL, NULL);
    if (!window || !create_device_manager(window))
    {
        skip("No Direct3D 9 device\n");
        if (window)
            DestroyWindow(window);
        if (MixerAttributes)
            IMFAttributes_Release(MixerAttributes);
        MixerAttributes = NULL;
        IMFVideoRenderer_Release(renderer);
        IBaseFilter_Release(filter);
        CoUninitialize();
        return;
    }

    hr = IBaseFilter_EnumPins(filter, &pins);
    ok(hr == S_OK, "EnumPins returned %#lx\n", hr);
    if (pins)
    {
        IEnumPins_Next(pins, 1, &sink, NULL);
        IEnumPins_Release(pins);
    }
    ok(sink != NULL, "EVR has no input pin\n");

    format.bmiHeader.biSize = sizeof(format.bmiHeader);
    format.bmiHeader.biWidth = 64;
    format.bmiHeader.biHeight = 64;
    format.bmiHeader.biPlanes = 1;
    format.bmiHeader.biBitCount = 32;
    format.bmiHeader.biCompression = BI_RGB;
    format.bmiHeader.biSizeImage = 64 * 64 * 4;
    mt.majortype = MEDIATYPE_Video;
    mt.subtype = MEDIASUBTYPE_RGB32;
    mt.bFixedSizeSamples = TRUE;
    mt.lSampleSize = format.bmiHeader.biSizeImage;
    mt.formattype = FORMAT_VideoInfo;
    mt.cbFormat = sizeof(format);
    mt.pbFormat = (BYTE *)&format;
    hr = sink ? IPin_ReceiveConnection(sink, &SourcePin, &mt) : E_FAIL;
    ok(hr == S_OK, "ReceiveConnection returned %#lx\n", hr);
    if (SUCCEEDED(hr))
        test_connected_clock(filter);

    if (sink)
    {
        IPin_Disconnect(sink);
        IPin_Release(sink);
    }
    if (ClockLookup.object)
        IUnknown_Release(ClockLookup.object);
    ClockLookup.object = NULL;
    IMFVideoRenderer_Release(renderer);
    IBaseFilter_Release(filter);
    IDirect3DDeviceManager9_Release(DeviceManager);
    DeviceManager = NULL;
    if (MixerAttributes)
        IMFAttributes_Release(MixerAttributes);
    MixerAttributes = NULL;
    DestroyWindow(window);
    CoUninitialize();
}
