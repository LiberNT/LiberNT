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

static HRESULT object_qi(struct test_object *object, REFIID riid, void **out)
{
    if (IsEqualGUID(riid, &IID_IUnknown))
        *out = object->is_mixer ? (void *)&object->IMFTransform_iface : (void *)&object->IMFVideoPresenter_iface;
    else if (object->is_mixer && IsEqualGUID(riid, &IID_IMFTransform))
        *out = &object->IMFTransform_iface;
    else if (!object->is_mixer && (IsEqualGUID(riid, &IID_IMFVideoPresenter) || IsEqualGUID(riid, &IID_IMFClockStateSink)))
        *out = &object->IMFVideoPresenter_iface;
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
static HRESULT WINAPI mt_SetInputType(IMFTransform *iface, DWORD id, IMFMediaType *type, DWORD flags) { return E_NOTIMPL; }
static HRESULT WINAPI mt_SetOutputType(IMFTransform *iface, DWORD id, IMFMediaType *type, DWORD flags) { return E_NOTIMPL; }
static HRESULT WINAPI mt_GetInputCurrentType(IMFTransform *iface, DWORD id, IMFMediaType **type) { return E_NOTIMPL; }
static HRESULT WINAPI mt_GetOutputCurrentType(IMFTransform *iface, DWORD id, IMFMediaType **type) { return E_NOTIMPL; }
static HRESULT WINAPI mt_GetInputStatus(IMFTransform *iface, DWORD id, DWORD *flags) { return E_NOTIMPL; }
static HRESULT WINAPI mt_GetOutputStatus(IMFTransform *iface, DWORD *flags) { return E_NOTIMPL; }
static HRESULT WINAPI mt_SetOutputBounds(IMFTransform *iface, LONGLONG lower, LONGLONG upper) { return E_NOTIMPL; }
static HRESULT WINAPI mt_ProcessEvent(IMFTransform *iface, DWORD id, IMFMediaEvent *event) { return E_NOTIMPL; }
static HRESULT WINAPI mt_ProcessMessage(IMFTransform *iface, MFT_MESSAGE_TYPE message, ULONG_PTR param) { return S_OK; }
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

static HRESULT WINAPI vp_OnClockStart(IMFVideoPresenter *iface, MFTIME time, LONGLONG offset) { return S_OK; }
static HRESULT WINAPI vp_OnClockStop(IMFVideoPresenter *iface, MFTIME time) { return S_OK; }
static HRESULT WINAPI vp_OnClockPause(IMFVideoPresenter *iface, MFTIME time) { return S_OK; }
static HRESULT WINAPI vp_OnClockRestart(IMFVideoPresenter *iface, MFTIME time) { return S_OK; }
static HRESULT WINAPI vp_OnClockSetRate(IMFVideoPresenter *iface, MFTIME time, float rate) { return S_OK; }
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
    return E_NOINTERFACE;
}

static const IMFGetServiceVtbl gs_vtbl = { gs_QueryInterface, gs_AddRef, gs_Release, gs_GetService };

static HRESULT WINAPI lc_InitServicePointers(IMFTopologyServiceLookupClient *iface, IMFTopologyServiceLookup *lookup) { return S_OK; }
static HRESULT WINAPI lc_ReleaseServicePointers(IMFTopologyServiceLookupClient *iface) { return S_OK; }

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
