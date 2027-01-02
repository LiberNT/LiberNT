/*
 * PROJECT:     ReactOS Direct3D 11 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Direct3D 11 user-mode display driver backend
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <winternl.h>
#include <d3d11_4.h>
#include <d3d10_1.h>
#include <d3d11on12.h>
#include <d3d12.h>
#include <dxgi1_5.h>
#include <d3dkmthk.h>
#include <d3d10umddi.h>
#include <drivers/directx/umd_adapter.h>
#include <wine/winedxgi.h>
#include <dwmframe.h>
#include <dwmoutput.h>
#include <dwmoverlay.h>
#include <dxgi_dcomp.h>
#include <d3d11guard.h>
#include <vkd3d_shader.h>
#include <wine/debug.h>
#include <assert.h>
#include <float.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include "native_wddm20.h"
#include "nativeerror.h"
#include "nativeadapter.h"
#include "native_display.h"
#include <libernt/dwmflip.h>
#include "nativeremoved.h"
#include "primary_reuse.h"
#include "../d3d12/native12_shared.h"
#include "../dxgi/swapchain_rules.h"

WINE_DEFAULT_DEBUG_CHANNEL(d3d11);

extern "C" BOOL d3d11_native_adapter_is_software_render(IDXGIAdapter *adapter);

static_assert(sizeof(D3D10DDI_DEVICEFUNCS) == 101 * sizeof(void *), "D3D10 device DDI layout");
static_assert(sizeof(D3D10_1DDI_DEVICEFUNCS) == 103 * sizeof(void *), "D3D10.1 device DDI layout");
static_assert(sizeof(D3D11DDI_DEVICEFUNCS) == 150 * sizeof(void *), "D3D11 device DDI layout");
static_assert(offsetof(D3D11_QUERY_DATA_PIPELINE_STATISTICS, HSInvocations)
        == sizeof(D3D10_DDI_QUERY_DATA_PIPELINE_STATISTICS), "D3D10 pipeline statistics prefix");
#ifdef _WIN64
static_assert(offsetof(D3D10DDIARG_CREATEDEVICE, Flags) == 72, "CreateDevice flags layout");
#endif

static HRESULT StatusToHresult(NTSTATUS status)
{
    return status >= 0 ? S_OK : HRESULT_FROM_NT(status);
}

/* TODO: a frame dropped before the compositor runs is not shown once it starts */
static HRESULT PublicationToHresult(NTSTATUS status)
{
    if (status == STATUS_INSUFFICIENT_RESOURCES) return E_OUTOFMEMORY;
    return status == STATUS_NOT_FOUND || status == STATUS_DEVICE_NOT_READY ? S_OK : StatusToHresult(status);
}

/* Named objects live in the session's BaseNamedObjects directory, as kernel32's do. */
static void NativeSharedObjectAttributes(OBJECT_ATTRIBUTES *object, UNICODE_STRING *string,
        const SECURITY_ATTRIBUTES *attributes, const WCHAR *name)
{
    typedef NTSTATUS (WINAPI *GET_DIRECTORY)(HANDLE *);
    static GET_DIRECTORY get_directory;
    HANDLE directory = NULL;

    memset(object, 0, sizeof(*object));
    object->Length = sizeof(*object);
    object->Attributes = attributes && attributes->bInheritHandle ? OBJ_INHERIT : 0;
    object->SecurityDescriptor = attributes ? attributes->lpSecurityDescriptor : NULL;
    if (!name) return;
    if (!get_directory)
        get_directory = reinterpret_cast<GET_DIRECTORY>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"),
                "BaseGetNamedObjectDirectory"));
    if (get_directory) get_directory(&directory);
    RtlInitUnicodeString(string, name);
    object->ObjectName = string;
    object->RootDirectory = directory;
}

class NativeAllocation
{
public:
    static void *operator new(size_t size) noexcept { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size); }
    static void operator delete(void *ptr) noexcept { HeapFree(GetProcessHeap(), 0, ptr); }
};

class NativePrivateData
{
    struct Entry
    {
        Entry *next;
        GUID guid;
        UINT size;
        IUnknown *object;
        BYTE data[1];
    };
    Entry *head = NULL;
public:
    ~NativePrivateData() { while (head) Set(head->guid, 0, NULL, NULL); }
    HRESULT Get(REFGUID guid, UINT *size, void *data)
    {
        if (!size) return E_INVALIDARG;
        for (Entry *e = head; e; e = e->next)
        {
            if (!IsEqualGUID(guid, e->guid)) continue;
            UINT capacity = *size;
            *size = e->size;
            if (!data) return S_OK;
            if (capacity < e->size) return DXGI_ERROR_MORE_DATA;
            memcpy(data, e->data, e->size);
            if (e->object) e->object->AddRef();
            return S_OK;
        }
        *size = 0;
        return DXGI_ERROR_NOT_FOUND;
    }
    HRESULT Set(REFGUID guid, UINT size, const void *data, IUnknown *object)
    {
        /* NULL data removes an entry regardless of the supplied byte count.
         * An interface setter supplies &object even when object is NULL. */
        Entry *replacement = NULL;
        if (data)
        {
            SIZE_T bytes = size;
            if (bytes + offsetof(Entry, data) < bytes) return E_OUTOFMEMORY;
            replacement = static_cast<Entry *>(HeapAlloc(GetProcessHeap(), 0, offsetof(Entry, data) + size));
            if (!replacement) return E_OUTOFMEMORY;
            replacement->guid = guid;
            replacement->size = size;
            replacement->object = object;
            memcpy(replacement->data, data, size);
            if (object) object->AddRef();
        }
        Entry **link = &head;
        while (*link && !IsEqualGUID(guid, (*link)->guid)) link = &(*link)->next;
        Entry *old = *link;
        if (replacement)
        {
            replacement->next = old ? old->next : NULL;
            *link = replacement;
        }
        else if (old) *link = old->next;
        if (old)
        {
            if (old->object) old->object->Release();
            HeapFree(GetProcessHeap(), 0, old);
        }
        return replacement || old ? S_OK : S_FALSE;
    }
};

class NativeDevice;
class NativeContext;
class NativeDeviceContextState;
class NativeTexture2D;
class NativeRenderTargetView;
/* DWM holds the frame it shows and the one it composes, and one is published: a present always finds a free transport. */
static const UINT NATIVE_MAX_CHAIN_LATENCY = 40;
static const UINT NATIVE_TRANSPORTS = 4;

class NativeSwapChain;
class NativeShaderResourceView;

#include "native_commands.h"

static UINT NativeVertexFormatSize(DXGI_FORMAT format);
static UINT NativeBufferFormatSize(DXGI_FORMAT format);
static bool NativeTypedUavFormat(DXGI_FORMAT format);
static DXGI_FORMAT NativeFormatFamily(DXGI_FORMAT format);
static bool NativeUploadFormat(DXGI_FORMAT, UINT, UINT, UINT *, UINT *);
static void NativeRetainResource(ID3D11Resource *resource);
static void NativeDropResource(ID3D11Resource *resource);

static DXGI_FORMAT NativeDepthResourceFormat(DXGI_FORMAT format)
{
    switch (format)
    {
        case DXGI_FORMAT_D16_UNORM: return DXGI_FORMAT_R16_TYPELESS;
        case DXGI_FORMAT_D24_UNORM_S8_UINT: return DXGI_FORMAT_R24G8_TYPELESS;
        case DXGI_FORMAT_D32_FLOAT: return DXGI_FORMAT_R32_TYPELESS;
        case DXGI_FORMAT_D32_FLOAT_S8X24_UINT: return DXGI_FORMAT_R32G8X24_TYPELESS;
        default: return DXGI_FORMAT_UNKNOWN;
    }
}

static_assert(sizeof(Native12SharedObjectData) != sizeof(NativeSharedTextureData)
        && sizeof(Native12SharedObjectData) != sizeof(NativeSharedResourceData)
        && sizeof(Native12SharedObjectData) != sizeof(DWM_DX_SHARED_SURFACE_INFO), "Shared runtime data sizes must differ");
static_assert(sizeof(NativeSharedResourceData) != sizeof(NativeSharedTextureData)
        && sizeof(NativeSharedResourceData) != sizeof(DWM_DX_SHARED_SURFACE_INFO), "Shared runtime data sizes must differ");
static HRESULT APIENTRY NativePresent(HANDLE, DXGIDDICB_PRESENT *);

/* An object that was released while work of the immediate context waits for a fence. */
class NativeRetired
{
public:
    NativeRetired *next_retired = NULL;
    bool retired = false;
    virtual bool Reclaim() = 0;
protected:
    ~NativeRetired() {}
};

/* A fence wait of the immediate context that was not reached when it was queued. */
struct NativeHold
{
    NativeHold *next;
    class NativeFence *fence;
    UINT64 value;
};

/* Weak entries preserve COM identity while an object is alive, including
 * private context bindings. Final child destruction and lookups share lock. */
struct NativeStateCacheEntry
{
    NativeStateCacheEntry *next = NULL, **previous = NULL;
    IUnknown *object = NULL;
    const void *description = NULL;
    SIZE_T size = 0;
    ~NativeStateCacheEntry()
    {
        if (!previous) return;
        *previous = next;
        if (next) next->previous = previous;
    }
    void Insert(NativeStateCacheEntry **head, IUnknown *value, const void *desc, SIZE_T bytes)
    {
        next = *head;
        if (next) next->previous = &next;
        previous = head;
        *head = this;
        object = value;
        description = desc;
        size = bytes;
    }
};

enum NativeStateKind { NativeSamplerKind, NativeBlendKind, NativeDepthKind, NativeRasterizerKind };

class NativeD3D10Device;
struct NativePresentContext;
struct NativePublishRecord;

class NativeDevice final : public ID3D11Device5, public IDXGIDevice4, public ID3D11Multithread,
        public IWineDXGISwapChainFactory, public ID3D11VideoDevice2, public ILiberNTGuardedDevice, public NativeAllocation
{
public:
    NativeD3D10Device *d3d10 = NULL;
    bool d3d10_exposed = false;
    D3D_FEATURE_LEVEL d3d10_feature_level = D3D_FEATURE_LEVEL_10_0;
    UINT d3d10_flags = 0;
    NativeRemovedState removed;
    IUnknown *on12 = NULL;
    class NativeFence *on12_fence = NULL;
    NativeHold *holds = NULL;
    NativeRetired *retired_first = NULL, *retired_last = NULL;
    UINT plane_slice = 0;
    UINT query_context = 1;
    HRESULT (WINAPI *signal_fence)(HANDLE, D3DKMT_HANDLE, UINT64) = NULL;
    HRESULT (WINAPI *wait_fence)(HANDLE, D3DKMT_HANDLE, UINT64) = NULL;
    HRESULT (WINAPI *open_sync_from_nt_handle)(HANDLE, HANDLE, D3DKMT_HANDLE *, PVOID *, D3DGPU_VIRTUAL_ADDRESS *) = NULL;
    HRESULT (WINAPI *set_context_priority)(HANDLE, INT) = NULL;
    INT gpu_thread_priority = 0;
    LONG references = 1;
    LONG total_references = 1;
    LONG children = 0;
    LONG multithread_protected = FALSE;
    bool clearing = false;
    ID3D11BlendState *default_blend_state = NULL;
    ID3D11DepthStencilState *default_depth_stencil_state = NULL;
    ID3D11RasterizerState *default_rasterizer_state = NULL;
    ID3D11RasterizerState *guard_rasterizer_state = NULL;
    ID3D11RasterizerState *RasterizerForGuard(ID3D11RasterizerState *state);
    HRESULT STDMETHODCALLTYPE SetGuardRect(ID3D11Texture2D *texture, const RECT *rect) override;
    HRESULT STDMETHODCALLTYPE GetGuardRect(ID3D11Texture2D *texture, RECT *rect) override;
    ID3D11SamplerState *default_sampler_state = NULL;
    void HoldDefaultStates();
    IDXGIAdapter *adapter = NULL;
    D3DKMT_HANDLE km_adapter = 0;
    D3DKMT_HANDLE km_device = 0;
    D3DKMT_HANDLE removal_fence = 0;
    const volatile UINT64 *removal_value = NULL;
    HANDLE runtime_device = NULL;
    HMODULE umd = NULL;
    HMODULE runtime = NULL;
    HRESULT (WINAPI *destroy_callbacks)(HANDLE) = NULL;
    HRESULT (WINAPI *register_resource)(HANDLE, HANDLE, D3DKMT_CREATEALLOCATIONFLAGS, const void *, UINT) = NULL;
    HRESULT (WINAPI *get_resource_handles)(HANDLE, HANDLE, D3DKMT_HANDLE *, D3DKMT_HANDLE *) = NULL;
    HRESULT (WINAPI *get_single_allocation)(HANDLE, HANDLE, D3DKMT_HANDLE *) = NULL;
    HRESULT (WINAPI *adopt_resource)(HANDLE, HANDLE, D3DKMT_HANDLE, D3DKMT_HANDLE, D3DKMT_HANDLE) = NULL;
    HRESULT (WINAPI *release_resource)(HANDLE, HANDLE) = NULL;
    HRESULT (WINAPI *rotate_resources)(HANDLE, const HANDLE *, UINT) = NULL;
    HRESULT (WINAPI *enqueue_event)(HANDLE, HANDLE) = NULL;
    D3D10DDI_HADAPTER driver_adapter = {};
    D3D10DDI_HDEVICE driver_device = {};
    D3D10_2DDI_ADAPTERFUNCS adapter_functions = {};
    D3D11DDI_DEVICEFUNCS functions = {};
    D3D10DDI_DEVICEFUNCS ddi10_functions = {};
    D3D10_1DDI_DEVICEFUNCS ddi10_1_functions = {};
    D3DWDDM2_0DDI_DEVICEFUNCS wddm20_functions = {};
    D3D11_1DDI_DEVICEFUNCS ddi11_1_functions = {};
    D3DWDDM2_0DDI_CORELAYER_DEVICECALLBACKS wddm20_callbacks = {};
    DXGI1_4_DDI_BASE_FUNCTIONS wddm20_dxgi = {};
    PFND3D10DDI_RETRIEVESUBOBJECT retrieve_subobject = NULL;
    D3DWDDM2_1DDI_VIDEODEVICEFUNCS video_functions = {};
    bool video = false;
    bool video2_0 = false;
    bool video2_1 = false;
    bool video_decoding = false;
    bool video_processing = false;
    void *driver_device_storage = NULL;
    bool wddm20 = false;
    bool ddi11_1 = false;
    bool ddi10 = false;
    bool ddi10_1 = false;
    bool software_render = false;
    bool null_render = false;
    bool composition_only = false;
    LUID adapter_luid = {};
    LUID display_luid = {};
    ROS_UMD_ADAPTER_CALLBACKS adapter_callbacks = {};
    D3DDDI_DEVICECALLBACKS kernel_callbacks = {};
    D3D11DDI_CORELAYER_DEVICECALLBACKS core_callbacks = {};
    DXGI_DDI_BASE_CALLBACKS dxgi_callbacks = {};
    DXGI1_1_DDI_BASE_FUNCTIONS dxgi_functions = {};
    NativePrivateData private_data;
    NativeContext *context = NULL;
    D3D_FEATURE_LEVEL feature_level = D3D_FEATURE_LEVEL_11_0;
    UINT ComputeUavSlots() const
    {
        return feature_level >= D3D_FEATURE_LEVEL_11_1 ? D3D11_1_UAV_SLOT_COUNT
                : feature_level >= D3D_FEATURE_LEVEL_11_0 ? D3D11_PS_CS_UAV_REGISTER_COUNT : 1;
    }
    UINT OutputUavSlots() const
    {
        return feature_level >= D3D_FEATURE_LEVEL_11_1 ? D3D11_1_UAV_SLOT_COUNT : D3D11_PS_CS_UAV_REGISTER_COUNT;
    }
    UINT maximum_frame_latency = 3;
    volatile LONG pending_releases = 0;
    UINT threading_caps = 0;
    UINT shader_caps = 0;
    D3D11_1DDI_D3D11_OPTIONS_DATA options_caps = {};
    D3D11_1DDI_ARCHITECTURE_INFO_DATA architecture_caps = {};
    D3D11_DDI_SHADER_MIN_PRECISION_SUPPORT_DATA precision_caps = {};
    D3DWDDM1_3DDI_D3D11_OPTIONS_DATA1 options1_caps = {};
    D3DWDDM2_0DDI_D3D11_OPTIONS2_DATA options2_caps = {};
    D3DWDDM2_0DDI_D3D11_OPTIONS3_DATA options3_caps = {};
    D3DWDDM2_0DDI_MEMORY_ARCHITECTURE_CAPS memory_caps = {};
    D3DWDDM2_0DDI_GPUVA_CAPS_DATA gpuva_caps = {};
    UINT flags = 0;
    UINT exception_mode = 0;
    HRESULT operation_error = S_OK;
    CRITICAL_SECTION lock;
    bool initialized = false;
    bool driver_created = false;
    ULONG_PTR resource_sequence = 0;
    NativeStateCacheEntry *state_cache[4][64] = {};
    D3D10DDI_HBLENDSTATE default_blend = {};
    D3D10DDI_HDEPTHSTENCILSTATE default_depth = {};
    D3D10DDI_HRASTERIZERSTATE default_rasterizer = {};
    D3D10DDI_HSAMPLER default_sampler = {};

    D3D10DDI_HRTRESOURCE AllocateResourceIdentity()
    {
        /* Called with lock held. The UMD may deallocate a resource after its
         * COM object has been destroyed. Never reuse that object's address as
         * the callback cookie, or delayed callbacks can target a new resource.
         * Exhaustion must fail rather than wrap into a still-live identity. */
        D3D10DDI_HRTRESOURCE identity = {};
        if (resource_sequence != ~(ULONG_PTR)0)
            identity.handle = reinterpret_cast<HANDLE>(++resource_sequence);
        return identity;
    }

    NativeDevice *next_presenting = NULL;
    NativePresentContext *pending_present = NULL;
    NativePublishRecord *unanswered = NULL;
    ULONG_PTR present_token = 0;
    bool present_answered = true;
    D3DKMT_HANDLE present_context = 0;
    void AcceptAnswers();
    void RefuseAnswers();
    HRESULT SignalFrame(NativePublishRecord *record);
    void ForgetAnswer(NativePublishRecord *record);
    NativeDevice() { InitializeCriticalSection(&lock); AcceptAnswers(); }
    ~NativeDevice();
    HRESULT Initialize(IDXGIAdapter *, UINT, const D3D_FEATURE_LEVEL *, UINT);
    void QueryAdapterCaps(D3D10_2DDICAPS_TYPE type, void *data, UINT size)
    {
        D3D10_2DDIARG_GETCAPS caps = {};
        caps.Type = type;
        caps.pData = data;
        caps.DataSize = size;
        if (FAILED(adapter_functions.pfnGetCaps(driver_adapter, &caps))) ZeroMemory(data, size);
    }
    HRESULT InitializeDefaultStates();
    bool BufferFlagsValid(const D3D11_BUFFER_DESC &desc) const;
    HRESULT CreateTexture(const D3D11_TEXTURE2D_DESC *, const D3D11_SUBRESOURCE_DATA *, ID3D11Texture2D **,
            bool present = false, DXGI_DDI_PRIMARY_DESC *primary = NULL);
    HRESULT STDMETHODCALLTYPE create_swapchain(IDXGIFactory *, HWND, const DXGI_SWAP_CHAIN_DESC1 *,
            const DXGI_SWAP_CHAIN_FULLSCREEN_DESC *, IDXGIOutput *, IDXGISwapChain1 **) override;
    bool ClearViewSupportsDepth() const
    {
        return options1_caps.TiledResourcesSupportFlags & D3DWDDM1_3DDI_TILED_RESOURCES_TIER_1_SUPPORTED;
    }
    D3D11_TILED_RESOURCES_TIER TiledResourcesTier() const
    {
        /* Windows 11 grants tier 1 at most on feature level 11_0 and none below it. */
        D3D11_TILED_RESOURCES_TIER tier = DriverTiledResourcesTier();
        if (feature_level < D3D_FEATURE_LEVEL_11_0) return D3D11_TILED_RESOURCES_NOT_SUPPORTED;
        if (feature_level < D3D_FEATURE_LEVEL_11_1 && tier > D3D11_TILED_RESOURCES_TIER_1) return D3D11_TILED_RESOURCES_TIER_1;
        return tier;
    }
    D3D11_TILED_RESOURCES_TIER DriverTiledResourcesTier() const
    {
        if (options1_caps.TiledResourcesSupportFlags & D3DWDDM2_0DDI_TILED_RESOURCES_TIER_3_SUPPORTED)
            return D3D11_TILED_RESOURCES_TIER_3;
        if (options1_caps.TiledResourcesSupportFlags & D3DWDDM1_3DDI_TILED_RESOURCES_TIER_2_SUPPORTED)
            return D3D11_TILED_RESOURCES_TIER_2;
        if (options1_caps.TiledResourcesSupportFlags & D3DWDDM1_3DDI_TILED_RESOURCES_TIER_1_SUPPORTED)
            return D3D11_TILED_RESOURCES_TIER_1;
        return D3D11_TILED_RESOURCES_NOT_SUPPORTED;
    }
    void Retain() { InterlockedIncrement(&total_references); }
    void Drop() { if (!InterlockedDecrement(&total_references)) delete this; }
    void ChildAddRef() { Retain(); InterlockedIncrement(&children); }
    void ChildRelease() { InterlockedDecrement(&children); MaybeDestroy(); Drop(); }
    void MaybeDestroy();
    void HoldWork(class NativeFence *fence, UINT64 value);
    void DropReachedHolds(bool all);
    bool Retire(NativeRetired *object);
    void ReclaimRetired(bool all = false);
    HRESULT OpenSharedResourceData(D3DKMT_OPENRESOURCE &open, const NativeSharedResourceData &data, REFIID iid, void **out);
    void Unimplemented(const char *method) { FIXME("Native D3D11 %s is not implemented.\n", method); operation_error = E_NOTIMPL; }
    void BeginCall() { operation_error = FAILED(removed.Reason()) ? DXGI_ERROR_DEVICE_REMOVED : S_OK; }
    void WatchRemoval();
    bool Lost(bool pending);
    D3D11_CONSERVATIVE_RASTERIZATION_TIER ConservativeRasterizationTier() const
    {
        if (feature_level < D3D_FEATURE_LEVEL_11_1) return D3D11_CONSERVATIVE_RASTERIZATION_NOT_SUPPORTED;
        return static_cast<D3D11_CONSERVATIVE_RASTERIZATION_TIER>(options2_caps.ConservativeRasterizationTier);
    }
    bool MapOnDefaultBuffers() const
    {
        return wddm20 && !ddi11_1 && feature_level >= D3D_FEATURE_LEVEL_11_0
                && functions.pfnStagingResourceMap && functions.pfnStagingResourceUnmap;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override;
    ULONG STDMETHODCALLTYPE AddRef() override { Retain(); return InterlockedIncrement(&references); }
    ULONG STDMETHODCALLTYPE Release() override;
    void STDMETHODCALLTYPE Enter() override { EnterCriticalSection(&lock); }
    void STDMETHODCALLTYPE Leave() override { LeaveCriticalSection(&lock); }
    BOOL STDMETHODCALLTYPE SetMultithreadProtected(BOOL enable) override
    {
        /* Native calls also take this lock to protect shared UMD bookkeeping.
         * Keep that internal protection when the caller disables its optional
         * context protection; Enter/Leave still serialize a whole call group. */
        return InterlockedExchange(&multithread_protected, !!enable);
    }
    BOOL STDMETHODCALLTYPE GetMultithreadProtected() override
    {
        return InterlockedCompareExchange(&multithread_protected, FALSE, FALSE);
    }
    HRESULT STDMETHODCALLTYPE GetParent(REFIID iid, void **out) override { return adapter->QueryInterface(iid, out); }
    HRESULT STDMETHODCALLTYPE GetAdapter(IDXGIAdapter **out) override
    {
        if (!out) return E_INVALIDARG;
        *out = adapter;
        adapter->AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CreateSurface(const DXGI_SURFACE_DESC *desc, UINT count, DXGI_USAGE usage,
            const DXGI_SHARED_RESOURCE *shared, IDXGISurface **out) override;
    HRESULT STDMETHODCALLTYPE QueryResourceResidency(IUnknown *const *resources, DXGI_RESIDENCY *status, UINT count) override;
    HRESULT STDMETHODCALLTYPE SetGPUThreadPriority(INT priority) override;
    HRESULT STDMETHODCALLTYPE GetGPUThreadPriority(INT *priority) override;
    HRESULT STDMETHODCALLTYPE SetMaximumFrameLatency(UINT latency) override;
    HRESULT STDMETHODCALLTYPE GetMaximumFrameLatency(UINT *latency) override;
    HRESULT STDMETHODCALLTYPE OfferResources(UINT count, IDXGIResource *const *resources, DXGI_OFFER_RESOURCE_PRIORITY priority) override
    {
        return OfferResources1(count, resources, priority, 0);
    }
    HRESULT STDMETHODCALLTYPE ReclaimResources(UINT count, IDXGIResource *const *resources, BOOL *discarded) override
    {
        return Reclaim(count, resources, discarded, NULL);
    }
    void STDMETHODCALLTYPE Trim() override;
    HRESULT STDMETHODCALLTYPE OfferResources1(UINT count, IDXGIResource *const *resources, DXGI_OFFER_RESOURCE_PRIORITY priority, UINT flags) override;
    HRESULT STDMETHODCALLTYPE ReclaimResources1(UINT count, IDXGIResource *const *resources, DXGI_RECLAIM_RESOURCE_RESULTS *results) override
    {
        return Reclaim(count, resources, NULL, results);
    }
    HRESULT Reclaim(UINT count, IDXGIResource *const *resources, BOOL *discarded, DXGI_RECLAIM_RESOURCE_RESULTS *results);
    void SetResourcePriority(const D3D10DDI_HRESOURCE &resource, UINT priority);
    HRESULT STDMETHODCALLTYPE EnqueueSetEvent(HANDLE event) override;
    HRESULT STDMETHODCALLTYPE CreateBuffer(const D3D11_BUFFER_DESC *pDesc, const D3D11_SUBRESOURCE_DATA *pInitialData, ID3D11Buffer **ppBuffer) override;
    HRESULT CreateBufferObject(const D3D11_BUFFER_DESC &desc, const D3D11_SUBRESOURCE_DATA *initial, ID3D11Buffer **out,
            D3D11_1DDI_VIDEO_DECODER_BUFFER_TYPE decoder_buffer_type = D3D11_1DDI_VIDEO_DECODER_BUFFER_UNKNOWN);
    void RetrieveVideoFunctions();
    HRESULT STDMETHODCALLTYPE CreateVideoDecoder(const D3D11_VIDEO_DECODER_DESC *desc,
            const D3D11_VIDEO_DECODER_CONFIG *config, ID3D11VideoDecoder **out) override;
    HRESULT STDMETHODCALLTYPE CreateVideoProcessor(ID3D11VideoProcessorEnumerator *enumerator, UINT rate_index,
            ID3D11VideoProcessor **out) override;
    /* TODO: authenticated channels and crypto sessions through the 11.1 video DDI */
    HRESULT STDMETHODCALLTYPE CreateAuthenticatedChannel(D3D11_AUTHENTICATED_CHANNEL_TYPE, ID3D11AuthenticatedChannel **out) override
    { if (out) *out = NULL; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateCryptoSession(const GUID *, const GUID *, const GUID *, ID3D11CryptoSession **out) override
    { if (out) *out = NULL; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateVideoDecoderOutputView(ID3D11Resource *resource,
            const D3D11_VIDEO_DECODER_OUTPUT_VIEW_DESC *desc, ID3D11VideoDecoderOutputView **out) override;
    HRESULT STDMETHODCALLTYPE CreateVideoProcessorInputView(ID3D11Resource *resource, ID3D11VideoProcessorEnumerator *enumerator,
            const D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC *desc, ID3D11VideoProcessorInputView **out) override;
    HRESULT STDMETHODCALLTYPE CreateVideoProcessorOutputView(ID3D11Resource *resource, ID3D11VideoProcessorEnumerator *enumerator,
            const D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC *desc, ID3D11VideoProcessorOutputView **out) override;
    HRESULT STDMETHODCALLTYPE CreateVideoProcessorEnumerator(const D3D11_VIDEO_PROCESSOR_CONTENT_DESC *desc,
            ID3D11VideoProcessorEnumerator **out) override;
    UINT STDMETHODCALLTYPE GetVideoDecoderProfileCount() override;
    HRESULT STDMETHODCALLTYPE GetVideoDecoderProfile(UINT index, GUID *profile) override;
    HRESULT STDMETHODCALLTYPE CheckVideoDecoderFormat(const GUID *profile, DXGI_FORMAT format, BOOL *supported) override;
    HRESULT STDMETHODCALLTYPE GetVideoDecoderConfigCount(const D3D11_VIDEO_DECODER_DESC *desc, UINT *count) override;
    HRESULT STDMETHODCALLTYPE GetVideoDecoderConfig(const D3D11_VIDEO_DECODER_DESC *desc, UINT index,
            D3D11_VIDEO_DECODER_CONFIG *config) override;
    HRESULT STDMETHODCALLTYPE GetContentProtectionCaps(const GUID *, const GUID *, D3D11_VIDEO_CONTENT_PROTECTION_CAPS *) override
    { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CheckCryptoKeyExchange(const GUID *, const GUID *, UINT, GUID *) override
    { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetCryptoSessionPrivateDataSize(const GUID *crypto_type, const GUID *profile,
            const GUID *key_exchange_type, UINT *input_size, UINT *output_size) override;
    HRESULT STDMETHODCALLTYPE GetVideoDecoderCaps(const GUID *profile, UINT width, UINT height,
            const DXGI_RATIONAL *framerate, UINT bitrate, const GUID *crypto_type, UINT *caps) override;
    HRESULT STDMETHODCALLTYPE CheckVideoDecoderDownsampling(const D3D11_VIDEO_DECODER_DESC *input_desc,
            DXGI_COLOR_SPACE_TYPE input_space, const D3D11_VIDEO_DECODER_CONFIG *input_config,
            const DXGI_RATIONAL *framerate, const D3D11_VIDEO_SAMPLE_DESC *output_desc, BOOL *supported,
            BOOL *real_time) override;
    HRESULT STDMETHODCALLTYPE CheckFeatureSupport(D3D11_FEATURE_VIDEO feature, void *data, UINT size) override;
    /* TODO: crypto sessions through the 2.0 video DDI; none can be created, so every session is refused */
    HRESULT STDMETHODCALLTYPE NegotiateCryptoSessionKeyExchangeMT(ID3D11CryptoSession *,
            D3D11_CRYPTO_SESSION_KEY_EXCHANGE_FLAGS, UINT, void *) override { return E_INVALIDARG; }
    HRESULT STDMETHODCALLTYPE RecommendVideoDecoderDownsampleParameters(const D3D11_VIDEO_DECODER_DESC *input_desc,
            DXGI_COLOR_SPACE_TYPE input_space, const D3D11_VIDEO_DECODER_CONFIG *input_config,
            const DXGI_RATIONAL *framerate, D3D11_VIDEO_SAMPLE_DESC *output_desc) override;
    HRESULT STDMETHODCALLTYPE CreateTexture1D(const D3D11_TEXTURE1D_DESC *, const D3D11_SUBRESOURCE_DATA *, ID3D11Texture1D **) override;
    HRESULT STDMETHODCALLTYPE CreateTexture2D(const D3D11_TEXTURE2D_DESC *pDesc, const D3D11_SUBRESOURCE_DATA *pInitialData, ID3D11Texture2D **ppTexture2D) override;
    HRESULT STDMETHODCALLTYPE CreateTexture3D(const D3D11_TEXTURE3D_DESC *, const D3D11_SUBRESOURCE_DATA *, ID3D11Texture3D **) override;
    HRESULT CreateShaderView(ID3D11Resource *resource, const D3D11_SHADER_RESOURCE_VIEW_DESC *input, UINT plane, ID3D11ShaderResourceView **out);
    HRESULT CreateAccessView(ID3D11Resource *resource, const D3D11_UNORDERED_ACCESS_VIEW_DESC *input, UINT plane, ID3D11UnorderedAccessView **out);
    HRESULT CreateTargetView(ID3D11Resource *resource, const D3D11_RENDER_TARGET_VIEW_DESC *input, UINT plane, ID3D11RenderTargetView **out);
    HRESULT STDMETHODCALLTYPE CreateShaderResourceView(ID3D11Resource *pResource, const D3D11_SHADER_RESOURCE_VIEW_DESC *pDesc, ID3D11ShaderResourceView **ppSRView) override;
    HRESULT STDMETHODCALLTYPE CreateUnorderedAccessView(ID3D11Resource *pResource, const D3D11_UNORDERED_ACCESS_VIEW_DESC *pDesc, ID3D11UnorderedAccessView **ppUAView) override;
    HRESULT STDMETHODCALLTYPE CreateRenderTargetView(ID3D11Resource *pResource, const D3D11_RENDER_TARGET_VIEW_DESC *pDesc, ID3D11RenderTargetView **ppRTView) override;
    HRESULT STDMETHODCALLTYPE CreateDepthStencilView(ID3D11Resource *pResource, const D3D11_DEPTH_STENCIL_VIEW_DESC *pDesc, ID3D11DepthStencilView **ppDepthStencilView) override;
    HRESULT STDMETHODCALLTYPE CreateInputLayout(const D3D11_INPUT_ELEMENT_DESC *pInputElementDescs, UINT NumElements, const void *pShaderBytecodeWithInputSignature, SIZE_T BytecodeLength, ID3D11InputLayout **ppInputLayout) override;
    HRESULT STDMETHODCALLTYPE CreateVertexShader(const void *pShaderBytecode, SIZE_T BytecodeLength, ID3D11ClassLinkage *pClassLinkage, ID3D11VertexShader **ppVertexShader) override;
    HRESULT STDMETHODCALLTYPE CreateGeometryShader(const void *pShaderBytecode, SIZE_T BytecodeLength, ID3D11ClassLinkage *pClassLinkage, ID3D11GeometryShader **ppGeometryShader) override;
    HRESULT STDMETHODCALLTYPE CreateGeometryShaderWithStreamOutput(const void *pShaderBytecode, SIZE_T BytecodeLength, const D3D11_SO_DECLARATION_ENTRY *pSODeclaration, UINT NumEntries, const UINT *pBufferStrides, UINT NumStrides, UINT RasterizedStream, ID3D11ClassLinkage *pClassLinkage, ID3D11GeometryShader **ppGeometryShader) override;
    HRESULT STDMETHODCALLTYPE CreatePixelShader(const void *pShaderBytecode, SIZE_T BytecodeLength, ID3D11ClassLinkage *pClassLinkage, ID3D11PixelShader **ppPixelShader) override;
    HRESULT STDMETHODCALLTYPE CreateHullShader(const void *pShaderBytecode, SIZE_T BytecodeLength, ID3D11ClassLinkage *pClassLinkage, ID3D11HullShader **ppHullShader) override;
    HRESULT STDMETHODCALLTYPE CreateDomainShader(const void *pShaderBytecode, SIZE_T BytecodeLength, ID3D11ClassLinkage *pClassLinkage, ID3D11DomainShader **ppDomainShader) override;
    HRESULT STDMETHODCALLTYPE CreateComputeShader(const void *pShaderBytecode, SIZE_T BytecodeLength, ID3D11ClassLinkage *pClassLinkage, ID3D11ComputeShader **ppComputeShader) override;
    HRESULT STDMETHODCALLTYPE CreateClassLinkage(ID3D11ClassLinkage **ppLinkage) override;
    HRESULT STDMETHODCALLTYPE CreateBlendState(const D3D11_BLEND_DESC *pBlendStateDesc, ID3D11BlendState **ppBlendState) override;
    HRESULT STDMETHODCALLTYPE CreateDepthStencilState(const D3D11_DEPTH_STENCIL_DESC *pDepthStencilDesc, ID3D11DepthStencilState **ppDepthStencilState) override;
    HRESULT STDMETHODCALLTYPE CreateRasterizerState(const D3D11_RASTERIZER_DESC *pRasterizerDesc, ID3D11RasterizerState **ppRasterizerState) override;
    HRESULT STDMETHODCALLTYPE CreateSamplerState(const D3D11_SAMPLER_DESC *pSamplerDesc, ID3D11SamplerState **ppSamplerState) override;
    HRESULT STDMETHODCALLTYPE CreateQuery(const D3D11_QUERY_DESC *pQueryDesc, ID3D11Query **ppQuery) override;
    HRESULT STDMETHODCALLTYPE CreatePredicate(const D3D11_QUERY_DESC *, ID3D11Predicate **) override;
    HRESULT STDMETHODCALLTYPE CreateCounter(const D3D11_COUNTER_DESC *pCounterDesc, ID3D11Counter **ppCounter) override;
    HRESULT STDMETHODCALLTYPE CreateDeferredContext(UINT ContextFlags, ID3D11DeviceContext **ppDeferredContext) override;
    HRESULT STDMETHODCALLTYPE OpenSharedResource(HANDLE hResource, REFIID ReturnedInterface, void **ppResource) override;
    HRESULT STDMETHODCALLTYPE CheckFormatSupport(DXGI_FORMAT Format, UINT *pFormatSupport) override;
    HRESULT ValidateTextureBindings(DXGI_FORMAT format, UINT bind, D3D10DDIRESOURCE_TYPE dimension);
    HRESULT STDMETHODCALLTYPE CheckMultisampleQualityLevels(DXGI_FORMAT Format, UINT SampleCount, UINT *pNumQualityLevels) override;
    void STDMETHODCALLTYPE CheckCounterInfo(D3D11_COUNTER_INFO *pCounterInfo) override;
    HRESULT STDMETHODCALLTYPE CheckCounter(const D3D11_COUNTER_DESC *pDesc, D3D11_COUNTER_TYPE *pType, UINT *pActiveCounters, LPSTR szName, UINT *pNameLength, LPSTR szUnits, UINT *pUnitsLength, LPSTR szDescription, UINT *pDescriptionLength) override;
    HRESULT STDMETHODCALLTYPE CheckFeatureSupport(D3D11_FEATURE Feature, void *pFeatureSupportData, UINT FeatureSupportDataSize) override;
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID guid, UINT *pDataSize, void *pData) override;
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID guid, UINT DataSize, const void *pData) override;
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID guid, const IUnknown *pData) override;
    D3D_FEATURE_LEVEL STDMETHODCALLTYPE GetFeatureLevel() override;
    UINT STDMETHODCALLTYPE GetCreationFlags() override;
    HRESULT STDMETHODCALLTYPE GetDeviceRemovedReason() override;
    void STDMETHODCALLTYPE GetImmediateContext(ID3D11DeviceContext **ppImmediateContext) override;
    HRESULT STDMETHODCALLTYPE SetExceptionMode(UINT RaiseFlags) override;
    UINT STDMETHODCALLTYPE GetExceptionMode() override;
    void STDMETHODCALLTYPE GetImmediateContext1(ID3D11DeviceContext1 **ppImmediateContext) override;
    HRESULT STDMETHODCALLTYPE CreateDeferredContext1(UINT ContextFlags, ID3D11DeviceContext1 **ppDeferredContext) override;
    HRESULT STDMETHODCALLTYPE CreateBlendState1(const D3D11_BLEND_DESC1 *pBlendStateDesc, ID3D11BlendState1 **ppBlendState) override;
    HRESULT STDMETHODCALLTYPE CreateRasterizerState1(const D3D11_RASTERIZER_DESC1 *pRasterizerDesc, ID3D11RasterizerState1 **ppRasterizerState) override;
    HRESULT STDMETHODCALLTYPE CreateDeviceContextState(UINT Flags, const D3D_FEATURE_LEVEL *pFeatureLevels,
            UINT FeatureLevels, UINT SDKVersion, REFIID EmulatedInterface,
            D3D_FEATURE_LEVEL *pChosenFeatureLevel, ID3DDeviceContextState **ppContextState) override;
    HRESULT STDMETHODCALLTYPE OpenSharedResource1(HANDLE hResource, REFIID ReturnedInterface, void **ppResource) override;
    HRESULT OpenSharedTexture(HANDLE nt_handle, D3DKMT_HANDLE global, REFIID iid, void **out, bool on12_wrap = false);
    HRESULT STDMETHODCALLTYPE OpenSharedResourceByName(LPCWSTR lpName, DWORD dwDesiredAccess,
            REFIID ReturnedInterface, void **ppResource) override;
    void STDMETHODCALLTYPE GetImmediateContext2(ID3D11DeviceContext2 **context) override;
    HRESULT STDMETHODCALLTYPE CreateDeferredContext2(UINT flags, ID3D11DeviceContext2 **context) override;
    void STDMETHODCALLTYPE GetResourceTiling(ID3D11Resource *resource, UINT *tile_count,
            D3D11_PACKED_MIP_DESC *mip_desc, D3D11_TILE_SHAPE *tile_shape, UINT *subresource_tiling_count,
            UINT first_subresource_tiling, D3D11_SUBRESOURCE_TILING *subresource_tiling) override;
    HRESULT STDMETHODCALLTYPE CheckMultisampleQualityLevels1(DXGI_FORMAT format, UINT sample_count,
            UINT flags, UINT *quality_level_count) override;
    HRESULT STDMETHODCALLTYPE CreateTexture2D1(const D3D11_TEXTURE2D_DESC1 *desc,
            const D3D11_SUBRESOURCE_DATA *initial_data, ID3D11Texture2D1 **texture) override;
    HRESULT STDMETHODCALLTYPE CreateTexture3D1(const D3D11_TEXTURE3D_DESC1 *desc,
            const D3D11_SUBRESOURCE_DATA *initial_data, ID3D11Texture3D1 **texture) override;
    HRESULT STDMETHODCALLTYPE CreateRasterizerState2(const D3D11_RASTERIZER_DESC2 *desc,
            ID3D11RasterizerState2 **state) override;
    HRESULT STDMETHODCALLTYPE CreateShaderResourceView1(ID3D11Resource *resource,
            const D3D11_SHADER_RESOURCE_VIEW_DESC1 *desc, ID3D11ShaderResourceView1 **view) override;
    HRESULT STDMETHODCALLTYPE CreateUnorderedAccessView1(ID3D11Resource *resource,
            const D3D11_UNORDERED_ACCESS_VIEW_DESC1 *desc, ID3D11UnorderedAccessView1 **view) override;
    HRESULT STDMETHODCALLTYPE CreateRenderTargetView1(ID3D11Resource *resource,
            const D3D11_RENDER_TARGET_VIEW_DESC1 *desc, ID3D11RenderTargetView1 **view) override;
    HRESULT STDMETHODCALLTYPE CreateQuery1(const D3D11_QUERY_DESC1 *desc, ID3D11Query1 **query) override;
    void STDMETHODCALLTYPE GetImmediateContext3(ID3D11DeviceContext3 **context) override;
    HRESULT STDMETHODCALLTYPE CreateDeferredContext3(UINT flags, ID3D11DeviceContext3 **context) override;
    void STDMETHODCALLTYPE WriteToSubresource(ID3D11Resource *dst_resource, UINT dst_subresource,
            const D3D11_BOX *dst_box, const void *src_data, UINT src_row_pitch, UINT src_depth_pitch) override;
    void STDMETHODCALLTYPE ReadFromSubresource(void *dst_data, UINT dst_row_pitch, UINT dst_depth_pitch,
            ID3D11Resource *src_resource, UINT src_subresource, const D3D11_BOX *src_box) override;
    HRESULT STDMETHODCALLTYPE RegisterDeviceRemovedEvent(HANDLE event, DWORD *cookie) override;
    void STDMETHODCALLTYPE UnregisterDeviceRemoved(DWORD cookie) override;
    HRESULT STDMETHODCALLTYPE OpenSharedFence(HANDLE handle, REFIID iid, void **fence) override;
    HRESULT STDMETHODCALLTYPE CreateFence(UINT64 initial_value, D3D11_FENCE_FLAG flags, REFIID iid,
            void **fence) override;
};

void *NativeD3D10DeviceInterface(NativeDevice *device, REFIID iid);
void NativeD3D10DestroyDevice(NativeD3D10Device *d3d10);

class NativeLock
{
    NativeDevice *device;
public:
    explicit NativeLock(NativeDevice *d) : device(d) { EnterCriticalSection(&device->lock); }
    ~NativeLock() { LeaveCriticalSection(&device->lock); }
};

template<class Desc>
static NativeStateCacheEntry **NativeStateBucket(NativeDevice *device, NativeStateKind kind, const Desc &desc)
{
    const BYTE *bytes = reinterpret_cast<const BYTE *>(&desc);
    UINT hash = 2166136261u;
    for (SIZE_T i = 0; i < sizeof(desc); ++i) hash = (hash ^ bytes[i]) * 16777619u;
    return &device->state_cache[kind][hash % 64];
}

template<class Interface, class Desc>
static Interface *NativeFindState(NativeDevice *device, NativeStateKind kind, const Desc &desc)
{
    for (NativeStateCacheEntry *entry = *NativeStateBucket(device, kind, desc); entry; entry = entry->next)
        if (entry->size == sizeof(desc) && !memcmp(entry->description, &desc, sizeof(desc)))
        {
            entry->object->AddRef();
            return static_cast<Interface *>(entry->object);
        }
    return NULL;
}

class NativeContext;

class NativeAnnotation final : public ID3DUserDefinedAnnotation
{
public:
    NativeContext *context = NULL;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;
    INT STDMETHODCALLTYPE BeginEvent(LPCWSTR) override { return -1; }
    INT STDMETHODCALLTYPE EndEvent() override { return -1; }
    void STDMETHODCALLTYPE SetMarker(LPCWSTR) override {}
    BOOL STDMETHODCALLTYPE GetStatus() override { return FALSE; }
};

class NativeContext final : public ID3D11DeviceContext4, public ID3D11Multithread,
        public ID3D11VideoContext3, public NativeAllocation
{
public:
    NativeAnnotation annotation;
    BOOL hardware_protection = FALSE;
    HRESULT STDMETHODCALLTYPE GetDecoderBuffer(ID3D11VideoDecoder *, D3D11_VIDEO_DECODER_BUFFER_TYPE, UINT *, void **) override;
    HRESULT STDMETHODCALLTYPE ReleaseDecoderBuffer(ID3D11VideoDecoder *, D3D11_VIDEO_DECODER_BUFFER_TYPE) override;
    HRESULT STDMETHODCALLTYPE DecoderBeginFrame(ID3D11VideoDecoder *, ID3D11VideoDecoderOutputView *, UINT, const void *) override;
    HRESULT STDMETHODCALLTYPE DecoderEndFrame(ID3D11VideoDecoder *) override;
    HRESULT STDMETHODCALLTYPE SubmitDecoderBuffers(ID3D11VideoDecoder *, UINT, const D3D11_VIDEO_DECODER_BUFFER_DESC *) override;
    HRESULT STDMETHODCALLTYPE DecoderExtension(ID3D11VideoDecoder *, const D3D11_VIDEO_DECODER_EXTENSION *) override;
    HRESULT STDMETHODCALLTYPE SubmitDecoderBuffers1(ID3D11VideoDecoder *, UINT, const D3D11_VIDEO_DECODER_BUFFER_DESC1 *) override;
    HRESULT STDMETHODCALLTYPE DecoderBeginFrame1(ID3D11VideoDecoder *, ID3D11VideoDecoderOutputView *, UINT, const void *,
            UINT, const UINT *, ID3D11Buffer *const *) override;
    HRESULT STDMETHODCALLTYPE SubmitDecoderBuffers2(ID3D11VideoDecoder *, UINT, const D3D11_VIDEO_DECODER_BUFFER_DESC2 *) override;
    /* TODO: crypto sessions through the 2.0 video DDI */
    HRESULT STDMETHODCALLTYPE GetDataForNewHardwareKey(ID3D11CryptoSession *, UINT, const void *, UINT64 *) override
    { return E_INVALIDARG; }
    HRESULT STDMETHODCALLTYPE CheckCryptoSessionStatus(ID3D11CryptoSession *, D3D11_CRYPTO_SESSION_STATUS *) override
    { return E_INVALIDARG; }
    HRESULT STDMETHODCALLTYPE DecoderEnableDownsampling(ID3D11VideoDecoder *, DXGI_COLOR_SPACE_TYPE,
            const D3D11_VIDEO_SAMPLE_DESC *, UINT) override;
    HRESULT STDMETHODCALLTYPE DecoderUpdateDownsampling(ID3D11VideoDecoder *, const D3D11_VIDEO_SAMPLE_DESC *) override;
    void STDMETHODCALLTYPE VideoProcessorSetOutputColorSpace1(ID3D11VideoProcessor *, DXGI_COLOR_SPACE_TYPE) override;
    void STDMETHODCALLTYPE VideoProcessorSetOutputShaderUsage(ID3D11VideoProcessor *, BOOL) override;
    void STDMETHODCALLTYPE VideoProcessorGetOutputColorSpace1(ID3D11VideoProcessor *, DXGI_COLOR_SPACE_TYPE *) override;
    void STDMETHODCALLTYPE VideoProcessorGetOutputShaderUsage(ID3D11VideoProcessor *, BOOL *) override;
    void STDMETHODCALLTYPE VideoProcessorSetStreamColorSpace1(ID3D11VideoProcessor *, UINT, DXGI_COLOR_SPACE_TYPE) override;
    void STDMETHODCALLTYPE VideoProcessorSetStreamMirror(ID3D11VideoProcessor *, UINT, BOOL, BOOL, BOOL) override;
    void STDMETHODCALLTYPE VideoProcessorGetStreamColorSpace1(ID3D11VideoProcessor *, UINT, DXGI_COLOR_SPACE_TYPE *) override;
    void STDMETHODCALLTYPE VideoProcessorGetStreamMirror(ID3D11VideoProcessor *, UINT, BOOL *, BOOL *, BOOL *) override;
    HRESULT STDMETHODCALLTYPE VideoProcessorGetBehaviorHints(ID3D11VideoProcessor *, UINT, UINT, DXGI_FORMAT, UINT,
            const D3D11_VIDEO_PROCESSOR_STREAM_BEHAVIOR_HINT *, UINT *) override;
    void STDMETHODCALLTYPE VideoProcessorSetOutputHDRMetaData(ID3D11VideoProcessor *, DXGI_HDR_METADATA_TYPE, UINT,
            const void *) override;
    void STDMETHODCALLTYPE VideoProcessorGetOutputHDRMetaData(ID3D11VideoProcessor *, DXGI_HDR_METADATA_TYPE *, UINT,
            void *) override;
    void STDMETHODCALLTYPE VideoProcessorSetStreamHDRMetaData(ID3D11VideoProcessor *, UINT, DXGI_HDR_METADATA_TYPE, UINT,
            const void *) override;
    void STDMETHODCALLTYPE VideoProcessorGetStreamHDRMetaData(ID3D11VideoProcessor *, UINT, DXGI_HDR_METADATA_TYPE *,
            UINT, void *) override;
    void STDMETHODCALLTYPE VideoProcessorSetOutputTargetRect(ID3D11VideoProcessor *, BOOL, const RECT *) override;
    void STDMETHODCALLTYPE VideoProcessorSetOutputBackgroundColor(ID3D11VideoProcessor *, BOOL, const D3D11_VIDEO_COLOR *) override;
    void STDMETHODCALLTYPE VideoProcessorSetOutputColorSpace(ID3D11VideoProcessor *, const D3D11_VIDEO_PROCESSOR_COLOR_SPACE *) override;
    void STDMETHODCALLTYPE VideoProcessorSetOutputAlphaFillMode(ID3D11VideoProcessor *, D3D11_VIDEO_PROCESSOR_ALPHA_FILL_MODE, UINT) override;
    void STDMETHODCALLTYPE VideoProcessorSetOutputConstriction(ID3D11VideoProcessor *, BOOL, SIZE) override;
    void STDMETHODCALLTYPE VideoProcessorSetOutputStereoMode(ID3D11VideoProcessor *, BOOL) override;
    HRESULT STDMETHODCALLTYPE VideoProcessorSetOutputExtension(ID3D11VideoProcessor *, const GUID *, UINT, void *) override;
    void STDMETHODCALLTYPE VideoProcessorGetOutputTargetRect(ID3D11VideoProcessor *, BOOL *, RECT *) override;
    void STDMETHODCALLTYPE VideoProcessorGetOutputBackgroundColor(ID3D11VideoProcessor *, BOOL *, D3D11_VIDEO_COLOR *) override;
    void STDMETHODCALLTYPE VideoProcessorGetOutputColorSpace(ID3D11VideoProcessor *, D3D11_VIDEO_PROCESSOR_COLOR_SPACE *) override;
    void STDMETHODCALLTYPE VideoProcessorGetOutputAlphaFillMode(ID3D11VideoProcessor *, D3D11_VIDEO_PROCESSOR_ALPHA_FILL_MODE *, UINT *) override;
    void STDMETHODCALLTYPE VideoProcessorGetOutputConstriction(ID3D11VideoProcessor *, BOOL *, SIZE *) override;
    void STDMETHODCALLTYPE VideoProcessorGetOutputStereoMode(ID3D11VideoProcessor *, BOOL *) override;
    HRESULT STDMETHODCALLTYPE VideoProcessorGetOutputExtension(ID3D11VideoProcessor *, const GUID *, UINT, void *) override;
    void STDMETHODCALLTYPE VideoProcessorSetStreamFrameFormat(ID3D11VideoProcessor *, UINT, D3D11_VIDEO_FRAME_FORMAT) override;
    void STDMETHODCALLTYPE VideoProcessorSetStreamColorSpace(ID3D11VideoProcessor *, UINT, const D3D11_VIDEO_PROCESSOR_COLOR_SPACE *) override;
    void STDMETHODCALLTYPE VideoProcessorSetStreamOutputRate(ID3D11VideoProcessor *, UINT, D3D11_VIDEO_PROCESSOR_OUTPUT_RATE, BOOL, const DXGI_RATIONAL *) override;
    void STDMETHODCALLTYPE VideoProcessorSetStreamSourceRect(ID3D11VideoProcessor *, UINT, BOOL, const RECT *) override;
    void STDMETHODCALLTYPE VideoProcessorSetStreamDestRect(ID3D11VideoProcessor *, UINT, BOOL, const RECT *) override;
    void STDMETHODCALLTYPE VideoProcessorSetStreamAlpha(ID3D11VideoProcessor *, UINT, BOOL, float) override;
    void STDMETHODCALLTYPE VideoProcessorSetStreamPalette(ID3D11VideoProcessor *, UINT, UINT, const UINT *) override;
    void STDMETHODCALLTYPE VideoProcessorSetStreamPixelAspectRatio(ID3D11VideoProcessor *, UINT, BOOL, const DXGI_RATIONAL *, const DXGI_RATIONAL *) override;
    void STDMETHODCALLTYPE VideoProcessorSetStreamLumaKey(ID3D11VideoProcessor *, UINT, BOOL, float, float) override;
    void STDMETHODCALLTYPE VideoProcessorSetStreamStereoFormat(ID3D11VideoProcessor *, UINT, BOOL, D3D11_VIDEO_PROCESSOR_STEREO_FORMAT, BOOL, BOOL, D3D11_VIDEO_PROCESSOR_STEREO_FLIP_MODE, int) override;
    void STDMETHODCALLTYPE VideoProcessorSetStreamAutoProcessingMode(ID3D11VideoProcessor *, UINT, BOOL) override;
    void STDMETHODCALLTYPE VideoProcessorSetStreamFilter(ID3D11VideoProcessor *, UINT, D3D11_VIDEO_PROCESSOR_FILTER, BOOL, int) override;
    HRESULT STDMETHODCALLTYPE VideoProcessorSetStreamExtension(ID3D11VideoProcessor *, UINT, const GUID *, UINT, void *) override;
    void STDMETHODCALLTYPE VideoProcessorGetStreamFrameFormat(ID3D11VideoProcessor *, UINT, D3D11_VIDEO_FRAME_FORMAT *) override;
    void STDMETHODCALLTYPE VideoProcessorGetStreamColorSpace(ID3D11VideoProcessor *, UINT, D3D11_VIDEO_PROCESSOR_COLOR_SPACE *) override;
    void STDMETHODCALLTYPE VideoProcessorGetStreamOutputRate(ID3D11VideoProcessor *, UINT, D3D11_VIDEO_PROCESSOR_OUTPUT_RATE *, BOOL *, DXGI_RATIONAL *) override;
    void STDMETHODCALLTYPE VideoProcessorGetStreamSourceRect(ID3D11VideoProcessor *, UINT, BOOL *, RECT *) override;
    void STDMETHODCALLTYPE VideoProcessorGetStreamDestRect(ID3D11VideoProcessor *, UINT, BOOL *, RECT *) override;
    void STDMETHODCALLTYPE VideoProcessorGetStreamAlpha(ID3D11VideoProcessor *, UINT, BOOL *, float *) override;
    void STDMETHODCALLTYPE VideoProcessorGetStreamPalette(ID3D11VideoProcessor *, UINT, UINT, UINT *) override;
    void STDMETHODCALLTYPE VideoProcessorGetStreamPixelAspectRatio(ID3D11VideoProcessor *, UINT, BOOL *, DXGI_RATIONAL *, DXGI_RATIONAL *) override;
    void STDMETHODCALLTYPE VideoProcessorGetStreamLumaKey(ID3D11VideoProcessor *, UINT, BOOL *, float *, float *) override;
    void STDMETHODCALLTYPE VideoProcessorGetStreamStereoFormat(ID3D11VideoProcessor *, UINT, BOOL *, D3D11_VIDEO_PROCESSOR_STEREO_FORMAT *, BOOL *, BOOL *, D3D11_VIDEO_PROCESSOR_STEREO_FLIP_MODE *, int *) override;
    void STDMETHODCALLTYPE VideoProcessorGetStreamAutoProcessingMode(ID3D11VideoProcessor *, UINT, BOOL *) override;
    void STDMETHODCALLTYPE VideoProcessorGetStreamFilter(ID3D11VideoProcessor *, UINT, D3D11_VIDEO_PROCESSOR_FILTER, BOOL *, int *) override;
    HRESULT STDMETHODCALLTYPE VideoProcessorGetStreamExtension(ID3D11VideoProcessor *, UINT, const GUID *, UINT, void *) override;
    HRESULT STDMETHODCALLTYPE VideoProcessorBlt(ID3D11VideoProcessor *, ID3D11VideoProcessorOutputView *, UINT, UINT, const D3D11_VIDEO_PROCESSOR_STREAM *) override;
    HRESULT STDMETHODCALLTYPE NegotiateCryptoSessionKeyExchange(ID3D11CryptoSession *, UINT, void *) override { return E_INVALIDARG; }
    void STDMETHODCALLTYPE EncryptionBlt(ID3D11CryptoSession *, ID3D11Texture2D *, ID3D11Texture2D *, UINT, void *) override {}
    void STDMETHODCALLTYPE DecryptionBlt(ID3D11CryptoSession *, ID3D11Texture2D *, ID3D11Texture2D *, D3D11_ENCRYPTED_BLOCK_INFO *, UINT, const void *, UINT, void *) override {}
    void STDMETHODCALLTYPE StartSessionKeyRefresh(ID3D11CryptoSession *, UINT, void *) override {}
    void STDMETHODCALLTYPE FinishSessionKeyRefresh(ID3D11CryptoSession *) override {}
    HRESULT STDMETHODCALLTYPE GetEncryptionBltKey(ID3D11CryptoSession *, UINT, void *) override { return E_INVALIDARG; }
    HRESULT STDMETHODCALLTYPE NegotiateAuthenticatedChannelKeyExchange(ID3D11AuthenticatedChannel *, UINT, void *) override { return E_INVALIDARG; }
    HRESULT STDMETHODCALLTYPE QueryAuthenticatedChannel(ID3D11AuthenticatedChannel *, UINT, const void *, UINT, void *) override { return E_INVALIDARG; }
    HRESULT STDMETHODCALLTYPE ConfigureAuthenticatedChannel(ID3D11AuthenticatedChannel *, UINT, const void *, D3D11_AUTHENTICATED_CONFIGURE_OUTPUT *) override { return E_INVALIDARG; }
    void STDMETHODCALLTYPE VideoProcessorSetStreamRotation(ID3D11VideoProcessor *, UINT, BOOL, D3D11_VIDEO_PROCESSOR_ROTATION) override;
    void STDMETHODCALLTYPE VideoProcessorGetStreamRotation(ID3D11VideoProcessor *, UINT, BOOL *, D3D11_VIDEO_PROCESSOR_ROTATION *) override;
    NativeDevice *device;
    LONG references = 0;
    bool deferred = false;
    bool recording_disabled = false;
    HRESULT recording_error = S_OK;
    NativeRecordedCommand *commands = NULL, **command_tail = &commands;
    NativeDeferredMapping *mappings = NULL;
    NativeDeviceContextState *active_state = NULL;
    bool d3d10_state = false;
    UINT state_bypass = 0;
    bool StateCallIgnored() const { return d3d10_state && !state_bypass; }
    template<class F> void Record(const F &call)
    {
        if (recording_disabled || FAILED(recording_error)) return;
        NativeRecordedCommand *command = new NativeRecordedCall<F>(call);
        if (!command) { recording_error = E_OUTOFMEMORY; return; }
        *command_tail = command;
        command_tail = &command->next;
    }
    template<class T> bool Captured(const NativeCommandArray<T> &values)
    {
        if (values.Valid()) return true;
        recording_error = E_OUTOFMEMORY;
        return false;
    }
    void CopyStateTo(NativeContext *destination);
    void ClearLocalState();
    void ClearMappings();
    void ReleaseContextState();
    HRESULT MapDeferred(ID3D11Resource *, UINT, D3D11_MAP, UINT, D3D11_MAPPED_SUBRESOURCE *);
    void UnmapDeferred(ID3D11Resource *, UINT);
    void UpdateDeferred(ID3D11Resource *, UINT, const D3D11_BOX *, const void *, UINT, UINT, UINT);
    void CopyRegion(ID3D11Resource *, UINT, UINT, UINT, UINT, ID3D11Resource *, UINT, const D3D11_BOX *, UINT);
    void Update(ID3D11Resource *, UINT, const D3D11_BOX *, const void *, UINT, UINT, UINT);
    void Discard(ID3D11DeviceChild *, const D3D11_RECT *, UINT);
    NativePrivateData private_data;
    ID3D11VertexShader *vertex_shader = NULL;
    ID3D11PixelShader *pixel_shader = NULL;
    ID3D11GeometryShader *geometry_shader = NULL;
    ID3D11HullShader *hull_shader = NULL;
    ID3D11DomainShader *domain_shader = NULL;
    ID3D11ComputeShader *compute_shader = NULL;
    ID3D11ShaderResourceView *shader_resources[6][128] = {};
    ID3D11SamplerState *samplers[6][16] = {};
    ID3D11Buffer *constant_buffers[6][14] = {};
    UINT constant_first[6][14] = {}, constant_counts[6][14] = {};
    bool constant_ranged[6][14] = {};
    ID3D11RenderTargetView *render_targets[8] = {};
    ID3D11DepthStencilView *depth_view = NULL;
    ID3D11UnorderedAccessView *compute_uavs[D3D11_1_UAV_SLOT_COUNT] = {}, *pixel_uavs[D3D11_1_UAV_SLOT_COUNT] = {};
    UINT render_target_count = 0, driver_uav_end = 0, driver_target_count = 0;
    ID3D11Buffer *stream_outputs[4] = {};
    void RefreshStreamOutput();
    void RefreshOutputBindings(const UINT *initial = NULL);
    ID3D11InputLayout *input_layout = NULL;
    ID3D11Buffer *vertex_buffers[32] = {};
    UINT vertex_strides[32] = {}, vertex_offsets[32] = {};
    ID3D11Buffer *index_buffer = NULL;
    DXGI_FORMAT index_format = DXGI_FORMAT_UNKNOWN;
    UINT index_offset = 0;
    ID3D11BlendState *blend_state = NULL;
    ID3D11RasterizerState *rasterizer_state = NULL;
    ID3D11DepthStencilState *depth_stencil_state = NULL;
    ID3D11Predicate *predicate = NULL;
    BOOL predicate_value = FALSE;
    FLOAT blend_factor[4] = {1, 1, 1, 1};
    UINT sample_mask = ~0u;
    UINT stencil_ref = 0;
    D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
    D3D11_VIEWPORT viewports[16] = {};
    D3D11_RECT scissors[16] = {};
    UINT viewport_count = 0, scissor_count = 0;
    bool guard_applied = false;
    void ApplyGuardRect();
    void SetConstantBuffers(UINT stage, UINT start, UINT count, ID3D11Buffer *const *buffers,
            const UINT *first = NULL, const UINT *constants = NULL);
    void RestoreConstantBuffers(NativeContext *destination, UINT stage, UINT start, UINT count);
    void SetSamplers(UINT stage, UINT start, UINT count, ID3D11SamplerState *const *states);
    void SetShaderResources(UINT stage, UINT start, UINT count, ID3D11ShaderResourceView *const *views);
    UINT CountBindings(const void *object) const;
    void UnbindObject(const void *object);
    explicit NativeContext(NativeDevice *d, bool recording = false) : device(d), deferred(recording)
    {
        annotation.context = this;
    }
    ~NativeContext();
    void STDMETHODCALLTYPE GetDevice(ID3D11Device **out) override { if (out) { *out = device; device->AddRef(); } }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID guid, UINT *size, void *data) override { NativeLock guard(device); return private_data.Get(guid, size, data); }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID guid, UINT size, const void *data) override { NativeLock guard(device); return private_data.Set(guid, size, data, NULL); }
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID guid, const IUnknown *object) override { NativeLock guard(device); return private_data.Set(guid, sizeof(object), &object, const_cast<IUnknown *>(object)); }

    void Unimplemented(const char *method)
    {
        if (deferred) { FIXME("Native deferred D3D11 %s is not implemented.\n", method); recording_error = E_NOTIMPL; }
        else device->Unimplemented(method);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;
    void STDMETHODCALLTYPE Enter() override { device->Enter(); }
    void STDMETHODCALLTYPE Leave() override { device->Leave(); }
    BOOL STDMETHODCALLTYPE SetMultithreadProtected(BOOL enable) override { return device->SetMultithreadProtected(enable); }
    BOOL STDMETHODCALLTYPE GetMultithreadProtected() override { return device->GetMultithreadProtected(); }
    /* No annotation consumer is attached to this runtime. The interface stays
     * available, with the documented inactive-capture return values. */
    BOOL STDMETHODCALLTYPE IsAnnotationEnabled() override { return FALSE; }
    void STDMETHODCALLTYPE SetMarkerInt(const WCHAR *, int) override {}
    void STDMETHODCALLTYPE BeginEventInt(const WCHAR *, int) override {}
    void STDMETHODCALLTYPE EndEvent() override {}
    void STDMETHODCALLTYPE VSSetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppConstantBuffers) override;
    void STDMETHODCALLTYPE PSSetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView *const *ppShaderResourceViews) override;
    void STDMETHODCALLTYPE PSSetShader(ID3D11PixelShader *pPixelShader, ID3D11ClassInstance *const *ppClassInstances, UINT NumClassInstances) override;
    void STDMETHODCALLTYPE PSSetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState *const *ppSamplers) override;
    void STDMETHODCALLTYPE VSSetShader(ID3D11VertexShader *pVertexShader, ID3D11ClassInstance *const *ppClassInstances, UINT NumClassInstances) override;
    void STDMETHODCALLTYPE DrawIndexed(UINT IndexCount, UINT StartIndexLocation, INT BaseVertexLocation) override;
    void STDMETHODCALLTYPE Draw(UINT VertexCount, UINT StartVertexLocation) override;
    HRESULT STDMETHODCALLTYPE Map(ID3D11Resource *pResource, UINT Subresource, D3D11_MAP MapType, UINT MapFlags, D3D11_MAPPED_SUBRESOURCE *pMappedResource) override;
    void STDMETHODCALLTYPE Unmap(ID3D11Resource *pResource, UINT Subresource) override;
    void STDMETHODCALLTYPE PSSetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppConstantBuffers) override;
    void STDMETHODCALLTYPE IASetInputLayout(ID3D11InputLayout *pInputLayout) override;
    void STDMETHODCALLTYPE IASetVertexBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppVertexBuffers, const UINT *pStrides, const UINT *pOffsets) override;
    void STDMETHODCALLTYPE IASetIndexBuffer(ID3D11Buffer *pIndexBuffer, DXGI_FORMAT Format, UINT Offset) override;
    void STDMETHODCALLTYPE DrawIndexedInstanced(UINT IndexCountPerInstance, UINT InstanceCount, UINT StartIndexLocation, INT BaseVertexLocation, UINT StartInstanceLocation) override;
    void STDMETHODCALLTYPE DrawInstanced(UINT VertexCountPerInstance, UINT InstanceCount, UINT StartVertexLocation, UINT StartInstanceLocation) override;
    void STDMETHODCALLTYPE GSSetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppConstantBuffers) override;
    void STDMETHODCALLTYPE GSSetShader(ID3D11GeometryShader *pShader, ID3D11ClassInstance *const *ppClassInstances, UINT NumClassInstances) override;
    void STDMETHODCALLTYPE IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY Topology) override;
    void STDMETHODCALLTYPE VSSetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView *const *ppShaderResourceViews) override;
    void STDMETHODCALLTYPE VSSetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState *const *ppSamplers) override;
    void STDMETHODCALLTYPE Begin(ID3D11Asynchronous *pAsync) override;
    void STDMETHODCALLTYPE End(ID3D11Asynchronous *pAsync) override;
    HRESULT STDMETHODCALLTYPE GetData(ID3D11Asynchronous *pAsync, void *pData, UINT DataSize, UINT GetDataFlags) override;
    void STDMETHODCALLTYPE SetPredication(ID3D11Predicate *, BOOL) override;
    void STDMETHODCALLTYPE GSSetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView *const *ppShaderResourceViews) override;
    void STDMETHODCALLTYPE GSSetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState *const *ppSamplers) override;
    void STDMETHODCALLTYPE OMSetRenderTargets(UINT NumViews, ID3D11RenderTargetView *const *ppRenderTargetViews, ID3D11DepthStencilView *pDepthStencilView) override;
    void STDMETHODCALLTYPE OMSetRenderTargetsAndUnorderedAccessViews(UINT NumRTVs, ID3D11RenderTargetView *const *ppRenderTargetViews, ID3D11DepthStencilView *pDepthStencilView, UINT UAVStartSlot, UINT NumUAVs, ID3D11UnorderedAccessView *const *ppUnorderedAccessViews, const UINT *pUAVInitialCounts) override;
    void STDMETHODCALLTYPE OMSetBlendState(ID3D11BlendState *pBlendState, const FLOAT BlendFactor[4], UINT SampleMask) override;
    void STDMETHODCALLTYPE OMSetDepthStencilState(ID3D11DepthStencilState *pDepthStencilState, UINT StencilRef) override;
    void STDMETHODCALLTYPE SOSetTargets(UINT NumBuffers, ID3D11Buffer *const *ppSOTargets, const UINT *pOffsets) override;
    void STDMETHODCALLTYPE DrawAuto() override;
    void STDMETHODCALLTYPE DrawIndexedInstancedIndirect(ID3D11Buffer *pBufferForArgs, UINT AlignedByteOffsetForArgs) override;
    void STDMETHODCALLTYPE DrawInstancedIndirect(ID3D11Buffer *pBufferForArgs, UINT AlignedByteOffsetForArgs) override;
    void STDMETHODCALLTYPE Dispatch(UINT ThreadGroupCountX, UINT ThreadGroupCountY, UINT ThreadGroupCountZ) override;
    void STDMETHODCALLTYPE DispatchIndirect(ID3D11Buffer *pBufferForArgs, UINT AlignedByteOffsetForArgs) override;
    void STDMETHODCALLTYPE RSSetState(ID3D11RasterizerState *pRasterizerState) override;
    void STDMETHODCALLTYPE RSSetViewports(UINT NumViewports, const D3D11_VIEWPORT *pViewports) override;
    void STDMETHODCALLTYPE RSSetScissorRects(UINT NumRects, const D3D11_RECT *pRects) override;
    void STDMETHODCALLTYPE CopySubresourceRegion(ID3D11Resource *pDstResource, UINT DstSubresource, UINT DstX, UINT DstY, UINT DstZ, ID3D11Resource *pSrcResource, UINT SrcSubresource, const D3D11_BOX *pSrcBox) override;
    void STDMETHODCALLTYPE CopyResource(ID3D11Resource *pDstResource, ID3D11Resource *pSrcResource) override;
    void STDMETHODCALLTYPE UpdateSubresource(ID3D11Resource *pDstResource, UINT DstSubresource, const D3D11_BOX *pDstBox, const void *pSrcData, UINT SrcRowPitch, UINT SrcDepthPitch) override;
    void STDMETHODCALLTYPE CopyStructureCount(ID3D11Buffer *pDstBuffer, UINT DstAlignedByteOffset, ID3D11UnorderedAccessView *pSrcView) override;
    void STDMETHODCALLTYPE ClearRenderTargetView(ID3D11RenderTargetView *pRenderTargetView, const FLOAT ColorRGBA[4]) override;
    void STDMETHODCALLTYPE ClearUnorderedAccessViewUint(ID3D11UnorderedAccessView *pUnorderedAccessView, const UINT Values[4]) override;
    void STDMETHODCALLTYPE ClearUnorderedAccessViewFloat(ID3D11UnorderedAccessView *pUnorderedAccessView, const FLOAT Values[4]) override;
    void STDMETHODCALLTYPE ClearDepthStencilView(ID3D11DepthStencilView *pDepthStencilView, UINT ClearFlags, FLOAT Depth, UINT8 Stencil) override;
    void STDMETHODCALLTYPE GenerateMips(ID3D11ShaderResourceView *pShaderResourceView) override;
    void STDMETHODCALLTYPE SetResourceMinLOD(ID3D11Resource *pResource, FLOAT MinLOD) override;
    FLOAT STDMETHODCALLTYPE GetResourceMinLOD(ID3D11Resource *pResource) override;
    void STDMETHODCALLTYPE ResolveSubresource(ID3D11Resource *, UINT, ID3D11Resource *, UINT, DXGI_FORMAT) override;
    void STDMETHODCALLTYPE ExecuteCommandList(ID3D11CommandList *pCommandList, BOOL RestoreContextState) override;
    void STDMETHODCALLTYPE HSSetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView *const *ppShaderResourceViews) override;
    void STDMETHODCALLTYPE HSSetShader(ID3D11HullShader *pHullShader, ID3D11ClassInstance *const *ppClassInstances, UINT NumClassInstances) override;
    void STDMETHODCALLTYPE HSSetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState *const *ppSamplers) override;
    void STDMETHODCALLTYPE HSSetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppConstantBuffers) override;
    void STDMETHODCALLTYPE DSSetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView *const *ppShaderResourceViews) override;
    void STDMETHODCALLTYPE DSSetShader(ID3D11DomainShader *pDomainShader, ID3D11ClassInstance *const *ppClassInstances, UINT NumClassInstances) override;
    void STDMETHODCALLTYPE DSSetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState *const *ppSamplers) override;
    void STDMETHODCALLTYPE DSSetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppConstantBuffers) override;
    void STDMETHODCALLTYPE CSSetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView *const *ppShaderResourceViews) override;
    void STDMETHODCALLTYPE CSSetUnorderedAccessViews(UINT StartSlot, UINT NumUAVs, ID3D11UnorderedAccessView *const *ppUnorderedAccessViews, const UINT *pUAVInitialCounts) override;
    void STDMETHODCALLTYPE CSSetShader(ID3D11ComputeShader *pComputeShader, ID3D11ClassInstance *const *ppClassInstances, UINT NumClassInstances) override;
    void STDMETHODCALLTYPE CSSetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState *const *ppSamplers) override;
    void STDMETHODCALLTYPE CSSetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppConstantBuffers) override;
    void STDMETHODCALLTYPE VSGetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppConstantBuffers) override;
    void STDMETHODCALLTYPE PSGetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView **ppShaderResourceViews) override;
    void STDMETHODCALLTYPE PSGetShader(ID3D11PixelShader **ppPixelShader, ID3D11ClassInstance **ppClassInstances, UINT *pNumClassInstances) override;
    void STDMETHODCALLTYPE PSGetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState **ppSamplers) override;
    void STDMETHODCALLTYPE VSGetShader(ID3D11VertexShader **ppVertexShader, ID3D11ClassInstance **ppClassInstances, UINT *pNumClassInstances) override;
    void STDMETHODCALLTYPE PSGetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppConstantBuffers) override;
    void STDMETHODCALLTYPE IAGetInputLayout(ID3D11InputLayout **ppInputLayout) override;
    void STDMETHODCALLTYPE IAGetVertexBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppVertexBuffers, UINT *pStrides, UINT *pOffsets) override;
    void STDMETHODCALLTYPE IAGetIndexBuffer(ID3D11Buffer **pIndexBuffer, DXGI_FORMAT *Format, UINT *Offset) override;
    void STDMETHODCALLTYPE GSGetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppConstantBuffers) override;
    void STDMETHODCALLTYPE GSGetShader(ID3D11GeometryShader **ppGeometryShader, ID3D11ClassInstance **ppClassInstances, UINT *pNumClassInstances) override;
    void STDMETHODCALLTYPE IAGetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY *pTopology) override;
    void STDMETHODCALLTYPE VSGetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView **ppShaderResourceViews) override;
    void STDMETHODCALLTYPE VSGetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState **ppSamplers) override;
    void STDMETHODCALLTYPE GetPredication(ID3D11Predicate **, BOOL *) override;
    void STDMETHODCALLTYPE GSGetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView **ppShaderResourceViews) override;
    void STDMETHODCALLTYPE GSGetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState **ppSamplers) override;
    void STDMETHODCALLTYPE OMGetRenderTargets(UINT NumViews, ID3D11RenderTargetView **ppRenderTargetViews, ID3D11DepthStencilView **ppDepthStencilView) override;
    void STDMETHODCALLTYPE OMGetRenderTargetsAndUnorderedAccessViews(UINT NumRTVs, ID3D11RenderTargetView **ppRenderTargetViews, ID3D11DepthStencilView **ppDepthStencilView, UINT UAVStartSlot, UINT NumUAVs, ID3D11UnorderedAccessView **ppUnorderedAccessViews) override;
    void STDMETHODCALLTYPE OMGetBlendState(ID3D11BlendState **ppBlendState, FLOAT BlendFactor[4], UINT *pSampleMask) override;
    void STDMETHODCALLTYPE OMGetDepthStencilState(ID3D11DepthStencilState **ppDepthStencilState, UINT *pStencilRef) override;
    void STDMETHODCALLTYPE SOGetTargets(UINT NumBuffers, ID3D11Buffer **ppSOTargets) override;
    void STDMETHODCALLTYPE RSGetState(ID3D11RasterizerState **ppRasterizerState) override;
    void STDMETHODCALLTYPE RSGetViewports(UINT *pNumViewports, D3D11_VIEWPORT *pViewports) override;
    void STDMETHODCALLTYPE RSGetScissorRects(UINT *pNumRects, D3D11_RECT *pRects) override;
    void STDMETHODCALLTYPE HSGetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView **ppShaderResourceViews) override;
    void STDMETHODCALLTYPE HSGetShader(ID3D11HullShader **ppHullShader, ID3D11ClassInstance **ppClassInstances, UINT *pNumClassInstances) override;
    void STDMETHODCALLTYPE HSGetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState **ppSamplers) override;
    void STDMETHODCALLTYPE HSGetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppConstantBuffers) override;
    void STDMETHODCALLTYPE DSGetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView **ppShaderResourceViews) override;
    void STDMETHODCALLTYPE DSGetShader(ID3D11DomainShader **ppDomainShader, ID3D11ClassInstance **ppClassInstances, UINT *pNumClassInstances) override;
    void STDMETHODCALLTYPE DSGetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState **ppSamplers) override;
    void STDMETHODCALLTYPE DSGetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppConstantBuffers) override;
    void STDMETHODCALLTYPE CSGetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView **ppShaderResourceViews) override;
    void STDMETHODCALLTYPE CSGetUnorderedAccessViews(UINT StartSlot, UINT NumUAVs, ID3D11UnorderedAccessView **ppUnorderedAccessViews) override;
    void STDMETHODCALLTYPE CSGetShader(ID3D11ComputeShader **ppComputeShader, ID3D11ClassInstance **ppClassInstances, UINT *pNumClassInstances) override;
    void STDMETHODCALLTYPE CSGetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState **ppSamplers) override;
    void STDMETHODCALLTYPE CSGetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppConstantBuffers) override;
    void STDMETHODCALLTYPE ClearState() override;
    void STDMETHODCALLTYPE Flush() override;
    D3D11_DEVICE_CONTEXT_TYPE STDMETHODCALLTYPE GetType() override;
    UINT STDMETHODCALLTYPE GetContextFlags() override;
    HRESULT STDMETHODCALLTYPE FinishCommandList(BOOL RestoreDeferredContextState, ID3D11CommandList **ppCommandList) override;
    void STDMETHODCALLTYPE CopySubresourceRegion1(ID3D11Resource *pDstResource, UINT DstSubresource,
            UINT DstX, UINT DstY, UINT DstZ, ID3D11Resource *pSrcResource, UINT SrcSubresource,
            const D3D11_BOX *pSrcBox, UINT CopyFlags) override;
    void STDMETHODCALLTYPE UpdateSubresource1(ID3D11Resource *pDstResource, UINT DstSubresource,
            const D3D11_BOX *pDstBox, const void *pSrcData, UINT SrcRowPitch,
            UINT SrcDepthPitch, UINT CopyFlags) override;
    void STDMETHODCALLTYPE DiscardResource(ID3D11Resource *pResource) override;
    void STDMETHODCALLTYPE DiscardView(ID3D11View *pResourceView) override;
    void STDMETHODCALLTYPE VSSetConstantBuffers1(UINT StartSlot, UINT NumBuffers,
            ID3D11Buffer *const *ppConstantBuffers, const UINT *pFirstConstant,
            const UINT *pNumConstants) override;
    void STDMETHODCALLTYPE HSSetConstantBuffers1(UINT StartSlot, UINT NumBuffers,
            ID3D11Buffer *const *ppConstantBuffers, const UINT *pFirstConstant,
            const UINT *pNumConstants) override;
    void STDMETHODCALLTYPE DSSetConstantBuffers1(UINT StartSlot, UINT NumBuffers,
            ID3D11Buffer *const *ppConstantBuffers, const UINT *pFirstConstant,
            const UINT *pNumConstants) override;
    void STDMETHODCALLTYPE GSSetConstantBuffers1(UINT StartSlot, UINT NumBuffers,
            ID3D11Buffer *const *ppConstantBuffers, const UINT *pFirstConstant,
            const UINT *pNumConstants) override;
    void STDMETHODCALLTYPE PSSetConstantBuffers1(UINT StartSlot, UINT NumBuffers,
            ID3D11Buffer *const *ppConstantBuffers, const UINT *pFirstConstant,
            const UINT *pNumConstants) override;
    void STDMETHODCALLTYPE CSSetConstantBuffers1(UINT StartSlot, UINT NumBuffers,
            ID3D11Buffer *const *ppConstantBuffers, const UINT *pFirstConstant,
            const UINT *pNumConstants) override;
    void STDMETHODCALLTYPE VSGetConstantBuffers1(UINT StartSlot, UINT NumBuffers,
            ID3D11Buffer **ppConstantBuffers, UINT *pFirstConstant, UINT *pNumConstants) override;
    void STDMETHODCALLTYPE HSGetConstantBuffers1(UINT StartSlot, UINT NumBuffers,
            ID3D11Buffer **ppConstantBuffers, UINT *pFirstConstant, UINT *pNumConstants) override;
    void STDMETHODCALLTYPE DSGetConstantBuffers1(UINT StartSlot, UINT NumBuffers,
            ID3D11Buffer **ppConstantBuffers, UINT *pFirstConstant, UINT *pNumConstants) override;
    void STDMETHODCALLTYPE GSGetConstantBuffers1(UINT StartSlot, UINT NumBuffers,
            ID3D11Buffer **ppConstantBuffers, UINT *pFirstConstant, UINT *pNumConstants) override;
    void STDMETHODCALLTYPE PSGetConstantBuffers1(UINT StartSlot, UINT NumBuffers,
            ID3D11Buffer **ppConstantBuffers, UINT *pFirstConstant, UINT *pNumConstants) override;
    void STDMETHODCALLTYPE CSGetConstantBuffers1(UINT StartSlot, UINT NumBuffers,
            ID3D11Buffer **ppConstantBuffers, UINT *pFirstConstant, UINT *pNumConstants) override;
    void STDMETHODCALLTYPE SwapDeviceContextState(ID3DDeviceContextState *pState,
            ID3DDeviceContextState **ppPreviousState) override;
    void STDMETHODCALLTYPE ClearView(ID3D11View *pView, const FLOAT Color[4],
            const D3D11_RECT *pRect, UINT NumRects) override;
    void STDMETHODCALLTYPE DiscardView1(ID3D11View *pResourceView,
            const D3D11_RECT *pRects, UINT NumRects) override;
    HRESULT STDMETHODCALLTYPE UpdateTileMappings(ID3D11Resource *resource, UINT region_count,
            const D3D11_TILED_RESOURCE_COORDINATE *region_start_coordinates,
            const D3D11_TILE_REGION_SIZE *region_sizes, ID3D11Buffer *pool, UINT range_count,
            const UINT *range_flags, const UINT *pool_start_offsets, const UINT *range_tile_counts,
            UINT flags) override;
    HRESULT STDMETHODCALLTYPE CopyTileMappings(ID3D11Resource *dst_resource,
            const D3D11_TILED_RESOURCE_COORDINATE *dst_start_coordinate, ID3D11Resource *src_resource,
            const D3D11_TILED_RESOURCE_COORDINATE *src_start_coordinate,
            const D3D11_TILE_REGION_SIZE *region_size, UINT flags) override;
    void STDMETHODCALLTYPE CopyTiles(ID3D11Resource *resource,
            const D3D11_TILED_RESOURCE_COORDINATE *start_coordinate, const D3D11_TILE_REGION_SIZE *size,
            ID3D11Buffer *buffer, UINT64 start_offset, UINT flags) override;
    void STDMETHODCALLTYPE UpdateTiles(ID3D11Resource *dst_resource,
            const D3D11_TILED_RESOURCE_COORDINATE *dst_start_coordinate,
            const D3D11_TILE_REGION_SIZE *dst_region_size, const void *src_data, UINT flags) override;
    HRESULT STDMETHODCALLTYPE ResizeTilePool(ID3D11Buffer *pool, UINT64 size) override;
    void STDMETHODCALLTYPE TiledResourceBarrier(ID3D11DeviceChild *before_barrier,
            ID3D11DeviceChild *after_barrier) override;
    void STDMETHODCALLTYPE Flush1(D3D11_CONTEXT_TYPE type, HANDLE event) override;
    void STDMETHODCALLTYPE SetHardwareProtectionState(BOOL enable) override;
    void STDMETHODCALLTYPE GetHardwareProtectionState(BOOL *enable) override;
    HRESULT STDMETHODCALLTYPE Signal(ID3D11Fence *fence, UINT64 value) override;
    HRESULT STDMETHODCALLTYPE Wait(ID3D11Fence *fence, UINT64 value) override;
};

class NativeStateBypass
{
    NativeContext *context;
public:
    explicit NativeStateBypass(NativeContext *target) : context(target) { ++context->state_bypass; }
    NativeStateBypass(NativeStateBypass &&other) : context(other.context) { other.context = NULL; }
    NativeStateBypass(const NativeStateBypass &) = delete;
    NativeStateBypass &operator=(const NativeStateBypass &) = delete;
    ~NativeStateBypass() { if (context) --context->state_bypass; }
    NativeContext *operator->() const { return context; }
};

class NativeD3D10Facet
{
public:
    virtual ~NativeD3D10Facet() {}
};

static void NativeDropWeakBindings(NativeDevice *device, const void *object, const LONG *private_references);

template<class Interface, const GUID *iid>
class NativeChild : public Interface, public NativeAllocation, public NativeRetired
{
public:
    NativeDevice *device;
    LONG references = 1;
    LONG private_references = 1;
    NativePrivateData private_data;
    NativeD3D10Facet *d3d10_facet = NULL;
    explicit NativeChild(NativeDevice *d) : device(d) { device->ChildAddRef(); device->AddRef(); }
    virtual ~NativeChild() { delete d3d10_facet; }
    virtual bool Extends(REFIID) { return false; }
    virtual IUnknown *D3D10Facet(REFIID) { return NULL; }
    template<class Facet, class... Args> IUnknown *D3D10FacetOf(Args... args)
    {
        if (!d3d10_facet)
        {
            Facet *created = new Facet(args...);
            if (!created) return NULL;
            if (InterlockedCompareExchangePointer(reinterpret_cast<void **>(&d3d10_facet),
                    static_cast<NativeD3D10Facet *>(created), NULL))
                delete created;
        }
        return static_cast<Facet *>(d3d10_facet)->Interface();
    }
    void Retain() { InterlockedIncrement(&private_references); }
    /* A cache lookup may have taken the object back meanwhile. */
    bool Reclaim() override
    {
        if (private_references) return false;
        delete this;
        return true;
    }
    void Drop()
    {
        NativeDevice *owner = device;
        if (owner->retired_first) owner->ReclaimRetired();
        {
            /* A cache lookup must not resurrect a child whose final private
             * reference is already being destroyed. ChildRelease stays outside
             * the guard because it may destroy the device and its lock. */
            NativeLock guard(owner);
            if (InterlockedDecrement(&private_references)) return;
            if (owner->Retire(this)) return;
            delete this;
        }
        owner->ChildRelease();
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID requested, void **out) override
    {
        if (!out) return E_INVALIDARG;
        *out = NULL;
        if (!IsEqualGUID(requested, *iid) && !IsEqualGUID(requested, IID_IUnknown)
                && !IsEqualGUID(requested, IID_ID3D11DeviceChild) && !Extends(requested))
        {
            IUnknown *facet = D3D10Facet(requested);
            if (!facet) return E_NOINTERFACE;
            *out = facet;
            AddRef();
            return S_OK;
        }
        *out = static_cast<Interface *>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override
    {
        ULONG count = InterlockedIncrement(&references);
        if (count == 1) { Retain(); device->AddRef(); }
        return count;
    }
    ULONG STDMETHODCALLTYPE Release() override
    {
        ULONG count = InterlockedDecrement(&references);
        if (!count)
        {
            NativeDevice *d = device;
            NativeDropWeakBindings(d, static_cast<Interface *>(this), &private_references);
            Drop();
            d->Release();
        }
        return count;
    }
    void STDMETHODCALLTYPE GetDevice(ID3D11Device **out) override { if (out) { *out = device; device->AddRef(); } }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID guid, UINT *size, void *data) override { NativeLock guard(device); return private_data.Get(guid, size, data); }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID guid, UINT size, const void *data) override { NativeLock guard(device); return private_data.Set(guid, size, data, NULL); }
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID guid, const IUnknown *object) override { NativeLock guard(device); return private_data.Set(guid, sizeof(object), &object, const_cast<IUnknown *>(object)); }
};

class NativeTextureResource final : public IDXGIResource1, public IDXGISurface2
{
    ID3D11Resource *texture;
    NativeDevice *device;
    const DXGI_USAGE *usage;
public:
    NativeTextureResource(ID3D11Resource *t, NativeDevice *d, const DXGI_USAGE *u) : texture(t), device(d), usage(u) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID, UINT *, void *) override;
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID, UINT, const void *) override;
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID, const IUnknown *) override;
    HRESULT STDMETHODCALLTYPE GetParent(REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE GetDevice(REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE GetSharedHandle(HANDLE *) override;
    HRESULT STDMETHODCALLTYPE CreateSubresourceSurface(UINT, IDXGISurface2 **) override;
    HRESULT STDMETHODCALLTYPE CreateSharedHandle(const SECURITY_ATTRIBUTES *, DWORD, const WCHAR *, HANDLE *) override;
    HRESULT STDMETHODCALLTYPE GetUsage(DXGI_USAGE *) override;
    HRESULT STDMETHODCALLTYPE SetEvictionPriority(UINT) override;
    HRESULT STDMETHODCALLTYPE GetEvictionPriority(UINT *) override;
    HRESULT STDMETHODCALLTYPE GetDesc(DXGI_SURFACE_DESC *) override;
    HRESULT STDMETHODCALLTYPE Map(DXGI_MAPPED_RECT *, UINT) override;
    HRESULT STDMETHODCALLTYPE Unmap() override;
    HRESULT STDMETHODCALLTYPE GetDC(BOOL, HDC *) override;
    HRESULT STDMETHODCALLTYPE ReleaseDC(RECT *) override;
    HRESULT STDMETHODCALLTYPE GetResource(REFIID, void **, UINT *) override;
};

class NativeKeyedMutex final : public IDXGIKeyedMutex
{
    ID3D11Resource *resource;
    NativeDevice *device;
    NativeTextureResource *dxgi;
    D3DKMT_HANDLE *keyed_mutex;
    bool *held;
    UINT64 fence_value = 0;
public:
    /* The fence shared next to the mutex: whoever releases the mutex names the
     * value its rendering signals. */
    D3DKMT_HANDLE sync = 0;
    NativeKeyedMutex(ID3D11Resource *r, NativeDevice *d, NativeTextureResource *x, D3DKMT_HANDLE *k, bool *h)
        : resource(r), device(d), dxgi(x), keyed_mutex(k), held(h) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID, UINT, const void *) override;
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID, const IUnknown *) override;
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID, UINT *, void *) override;
    HRESULT STDMETHODCALLTYPE GetParent(REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE GetDevice(REFIID, void **) override;
    HRESULT STDMETHODCALLTYPE AcquireSync(UINT64, DWORD) override;
    HRESULT STDMETHODCALLTYPE ReleaseSync(UINT64) override;
};

static void NativeDestroySync(D3DKMT_HANDLE sync)
{
    if (!sync) return;
    D3DKMT_DESTROYSYNCHRONIZATIONOBJECT destroy = {};
    destroy.hSyncObject = sync;
    D3DKMTDestroySynchronizationObject(&destroy);
}

static HRESULT NativeCreateNtKeyedMutex(D3DKMT_HANDLE km_device, D3DKMT_HANDLE *mutex, D3DKMT_HANDLE *sync)
{
    D3DKMT_CREATEKEYEDMUTEX2 keyed = {};
    keyed.Flags.NtSecuritySharing = 1;
    HRESULT hr = StatusToHresult(D3DKMTCreateKeyedMutex2(&keyed));
    if (FAILED(hr)) return hr;
    *mutex = keyed.hKeyedMutex;
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 fence = {};
    fence.hDevice = km_device;
    fence.Info.Type = D3DDDI_FENCE;
    fence.Info.Flags.Shared = 1;
    fence.Info.Flags.NtSecuritySharing = 1;
    if (SUCCEEDED(hr = StatusToHresult(D3DKMTCreateSynchronizationObject2(&fence)))) *sync = fence.hSyncObject;
    return hr;
}

static HRESULT NativeCreateKeyedMutex(D3DKMT_HANDLE km_device, D3DKMT_HANDLE *mutex, D3DKMT_HANDLE *sync,
        D3DKMT_HANDLE *shared_mutex, D3DKMT_HANDLE *shared_sync)
{
    D3DKMT_CREATEKEYEDMUTEX keyed = {};
    HRESULT hr = StatusToHresult(D3DKMTCreateKeyedMutex(&keyed));
    if (FAILED(hr)) return hr;
    *mutex = keyed.hKeyedMutex;
    *shared_mutex = keyed.hSharedHandle;
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 fence = {};
    fence.hDevice = km_device;
    fence.Info.Type = D3DDDI_FENCE;
    fence.Info.Flags.Shared = 1;
    if (FAILED(hr = StatusToHresult(D3DKMTCreateSynchronizationObject2(&fence)))) return hr;
    *sync = fence.hSyncObject;
    *shared_sync = fence.Info.SharedHandle;
    return S_OK;
}

static HRESULT NativeOpenKeyedMutex(D3DKMT_HANDLE shared_mutex, D3DKMT_HANDLE shared_sync, D3DKMT_HANDLE *mutex,
        D3DKMT_HANDLE *sync)
{
    D3DKMT_OPENKEYEDMUTEX keyed = {};
    keyed.hSharedHandle = shared_mutex;
    HRESULT hr = StatusToHresult(D3DKMTOpenKeyedMutex(&keyed));
    if (FAILED(hr)) return hr;
    *mutex = keyed.hKeyedMutex;
    D3DKMT_OPENSYNCHRONIZATIONOBJECT fence = {};
    fence.hSharedHandle = shared_sync;
    if (SUCCEEDED(hr = StatusToHresult(D3DKMTOpenSynchronizationObject(&fence)))) *sync = fence.hSyncObject;
    return hr;
}

static DXGI_USAGE NativeCpuUsage(D3D11_USAGE usage)
{
    return usage == D3D11_USAGE_DYNAMIC ? DXGI_CPU_ACCESS_DYNAMIC : usage == D3D11_USAGE_STAGING ? DXGI_CPU_ACCESS_SCRATCH : DXGI_CPU_ACCESS_NONE;
}

static HRESULT NativeLegacySharedHandle(NativeDevice *device, D3D10DDI_HRTRESOURCE runtime_handle, UINT misc, HANDLE *out)
{
    if (!out || (misc & D3D11_RESOURCE_MISC_SHARED_NTHANDLE)) return E_INVALIDARG;
    *out = NULL;
    if (!(misc & (D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX))) return S_OK;
    NativeLock guard(device);
    D3DKMT_HANDLE share = 0;
    HRESULT hr = device->get_resource_handles(device->runtime_device, runtime_handle.handle, NULL, &share);
    /* Windows 11 reports success and no handle for a resource the driver could not share. */
    if (FAILED(hr) || !share) return S_OK;
    *out = reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(share));
    return S_OK;
}

static void NativeReleaseSharedState(NativeDevice *device, D3D10DDI_HRTRESOURCE runtime_handle, bool registered,
        D3DKMT_HANDLE keyed_mutex, D3DKMT_HANDLE keyed_sync)
{
    NativeDestroySync(keyed_sync);
    if (keyed_mutex)
    {
        D3DKMT_DESTROYKEYEDMUTEX destroy = {};
        destroy.hKeyedMutex = keyed_mutex;
        D3DKMTDestroyKeyedMutex(&destroy);
    }
    if (registered) device->release_resource(device->runtime_device, runtime_handle.handle);
}

static void NativeDestroyFailedOpenResource(NativeDevice *device, D3D10DDI_HRTRESOURCE runtime_handle)
{
    if (!device->kernel_callbacks.pfnDeallocateCb) return;
    D3DDDICB_DEALLOCATE deallocate = {};
    deallocate.hResource = runtime_handle.handle;
    device->kernel_callbacks.pfnDeallocateCb(device->runtime_device, &deallocate);
}

class NativeTexture1D final : public NativeChild<ID3D11Texture1D, &IID_ID3D11Texture1D>
{
public:
    IUnknown *D3D10Facet(REFIID requested) override;
    D3D11_TEXTURE1D_DESC desc = {};
    FLOAT min_lod = 0;
    D3D10DDI_HRESOURCE handle = {};
    D3D10DDI_HRTRESOURCE runtime_handle;
    UINT priority = DXGI_RESOURCE_PRIORITY_NORMAL;
    bool offered = false;
    bool created = false;
    DXGI_USAGE usage = 0;
    NativeTextureResource dxgi_resource;
    BYTE *mapped = NULL;
    bool registered = false;
    D3DKMT_HANDLE keyed_mutex = 0;
    bool keyed_mutex_held = false;
    NativeKeyedMutex dxgi_keyed_mutex;
    explicit NativeTexture1D(NativeDevice *d)
        : NativeChild(d), runtime_handle(d->AllocateResourceIdentity()), dxgi_resource(this, d, &usage),
          dxgi_keyed_mutex(this, d, &dxgi_resource, &keyed_mutex, &keyed_mutex_held) {}
    ~NativeTexture1D()
    {
        NativeLock guard(device);
        if (created) device->functions.pfnDestroyResource(device->driver_device, handle);
        NativeReleaseSharedState(device, runtime_handle, registered, keyed_mutex, dxgi_keyed_mutex.sync);
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
        HeapFree(GetProcessHeap(), 0, mapped);
    }
    HRESULT GetSharedHandle(HANDLE *out) { return NativeLegacySharedHandle(device, runtime_handle, desc.MiscFlags, out); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override
    {
        if (!out) return E_INVALIDARG;
        if (IsEqualGUID(iid, IID_IDXGIObject) || IsEqualGUID(iid, IID_IDXGIDeviceSubObject)
                || IsEqualGUID(iid, IID_IDXGIResource) || IsEqualGUID(iid, IID_IDXGIResource1))
        {
            *out = static_cast<IDXGIResource1 *>(&dxgi_resource); AddRef(); return S_OK;
        }
        if ((IsEqualGUID(iid, IID_IDXGISurface) || IsEqualGUID(iid, IID_IDXGISurface1) || IsEqualGUID(iid, IID_IDXGISurface2))
                && desc.MipLevels == 1 && desc.ArraySize == 1)
        {
            *out = static_cast<IDXGISurface2 *>(&dxgi_resource); AddRef(); return S_OK;
        }
        if (IsEqualGUID(iid, IID_ID3D11Resource))
        {
            *out = static_cast<ID3D11Resource *>(this); AddRef(); return S_OK;
        }
        if (IsEqualGUID(iid, IID_IDXGIKeyedMutex) && keyed_mutex)
        {
            *out = static_cast<IDXGIKeyedMutex *>(&dxgi_keyed_mutex); AddRef(); return S_OK;
        }
        return NativeChild::QueryInterface(iid, out);
    }
    void STDMETHODCALLTYPE GetType(D3D11_RESOURCE_DIMENSION *out) override { if (out) *out = D3D11_RESOURCE_DIMENSION_TEXTURE1D; }
    void STDMETHODCALLTYPE SetEvictionPriority(UINT value) override { priority = value; if (created) device->SetResourcePriority(handle, value); }
    UINT STDMETHODCALLTYPE GetEvictionPriority() override { return priority; }
    void STDMETHODCALLTYPE GetDesc(D3D11_TEXTURE1D_DESC *out) override { if (out) *out = desc; }
};

class NativeTexture2D : public NativeChild<ID3D11Texture2D1, &IID_ID3D11Texture2D>
{
public:
    IUnknown *D3D10Facet(REFIID requested) override;
    D3D11_TEXTURE2D_DESC desc = {};
    bool Extends(REFIID iid) override { return !!IsEqualGUID(iid, IID_ID3D11Texture2D1); }
    void STDMETHODCALLTYPE GetDesc1(D3D11_TEXTURE2D_DESC1 *out) override
    {
        if (!out) return;
        memcpy(out, &desc, sizeof(desc));
        out->TextureLayout = D3D11_TEXTURE_LAYOUT_UNDEFINED;
    }
    FLOAT min_lod = 0;
    D3D10DDI_HRESOURCE handle = {};
    D3D10DDI_HRTRESOURCE runtime_handle;
    UINT priority = DXGI_RESOURCE_PRIORITY_NORMAL;
    bool offered = false;
    bool created = false;
    bool registered = false;
    bool read_only = false;
    bool guarded = false;
    RECT guard_rect = {};
    DXGI_USAGE usage = 0;
    NativeTextureResource dxgi_resource;
    NativeKeyedMutex dxgi_keyed_mutex;
    D3DKMT_HANDLE keyed_mutex = 0;
    bool keyed_mutex_held = false;
    BYTE *mapped = NULL;
    HDC gdi_dc = NULL;
    HANDLE gdi_bitmap = NULL;
    BYTE *gdi_memory = NULL;
    ID3D11Resource *tile_pool = NULL;
    HANDLE pending_release = NULL;
    HANDLE pending_scanout = NULL;
    NativeSwapChain *chain = NULL; /* the swap chain owning this back buffer, guarded by the device lock */
    explicit NativeTexture2D(NativeDevice *d)
        : NativeChild(d), runtime_handle(d->AllocateResourceIdentity()), dxgi_resource(this, d, &usage),
          dxgi_keyed_mutex(this, d, &dxgi_resource, &keyed_mutex, &keyed_mutex_held) {}
    ~NativeTexture2D()
    {
        if (pending_scanout) CloseHandle(pending_scanout);
        if (pending_release)
        {
            CloseHandle(pending_release);
            InterlockedDecrement(&device->pending_releases);
        }
        NativeDestroySync(dxgi_keyed_mutex.sync);
        if (keyed_mutex)
        {
            D3DKMT_DESTROYKEYEDMUTEX destroy = {};
            destroy.hKeyedMutex = keyed_mutex;
            D3DKMTDestroyKeyedMutex(&destroy);
        }
        if (gdi_dc)
        {
            D3DKMT_DESTROYDCFROMMEMORY destroy = {};
            destroy.hDc = gdi_dc;
            destroy.hBitmap = gdi_bitmap;
            D3DKMTDestroyDCFromMemory(&destroy);
        }
        HeapFree(GetProcessHeap(), 0, gdi_memory);
        NativeLock guard(device);
        if (created) device->functions.pfnDestroyResource(device->driver_device, handle);
        if (registered) device->release_resource(device->runtime_device, runtime_handle.handle);
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
        HeapFree(GetProcessHeap(), 0, mapped);
        if (tile_pool) NativeDropResource(tile_pool);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override
    {
        if (!out) return E_INVALIDARG;
        if (IsEqualGUID(iid, IID_IDXGIObject) || IsEqualGUID(iid, IID_IDXGIDeviceSubObject)
                || IsEqualGUID(iid, IID_IDXGIResource) || IsEqualGUID(iid, IID_IDXGIResource1))
        {
            *out = static_cast<IDXGIResource1 *>(&dxgi_resource); AddRef(); return S_OK;
        }
        if (IsEqualGUID(iid, IID_ID3D11Resource))
        {
            if (!out) return E_INVALIDARG;
            *out = static_cast<ID3D11Texture2D *>(this); AddRef(); return S_OK;
        }
        if ((IsEqualGUID(iid, IID_IDXGISurface) || IsEqualGUID(iid, IID_IDXGISurface1) || IsEqualGUID(iid, IID_IDXGISurface2))
                && desc.MipLevels == 1 && desc.ArraySize == 1)
        {
            *out = static_cast<IDXGISurface2 *>(&dxgi_resource); AddRef(); return S_OK;
        }
        if (IsEqualGUID(iid, IID_IDXGIKeyedMutex) && keyed_mutex)
        {
            *out = static_cast<IDXGIKeyedMutex *>(&dxgi_keyed_mutex); AddRef(); return S_OK;
        }
        return NativeChild::QueryInterface(iid, out);
    }
    HRESULT GetSharedHandle(HANDLE *out)
    {
        if (!out || (desc.MiscFlags & D3D11_RESOURCE_MISC_SHARED_NTHANDLE) || (usage & DXGI_USAGE_BACK_BUFFER)) return E_INVALIDARG;
        *out = NULL;
        if (!(desc.MiscFlags & (D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX))) return S_OK;
        NativeLock guard(device);
        D3DKMT_HANDLE share = 0;
        HRESULT hr = device->get_resource_handles(device->runtime_device, runtime_handle.handle, NULL, &share);
        if (FAILED(hr) || !share) return S_OK;
        *out = reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(share));
        return S_OK;
    }
    HRESULT CreateSharedHandle(const SECURITY_ATTRIBUTES *attributes, DWORD access, const WCHAR *name, HANDLE *out)
    {
        if (!out) return DXGI_ERROR_INVALID_CALL;
        *out = NULL;
        if (!(desc.MiscFlags & D3D11_RESOURCE_MISC_SHARED_NTHANDLE)) return E_INVALIDARG;
        NativeLock guard(device);
        D3DKMT_HANDLE resource = 0;
        HRESULT hr = device->get_resource_handles(device->runtime_device, runtime_handle.handle, &resource, NULL);
        if (FAILED(hr)) return hr;
        OBJECT_ATTRIBUTES object;
        UNICODE_STRING object_name;
        NativeSharedObjectAttributes(&object, &object_name, attributes, name);
        HANDLE handle = NULL;
        const D3DKMT_HANDLE objects[] = {resource, keyed_mutex, dxgi_keyed_mutex.sync};
        NTSTATUS status = D3DKMTShareObjects(keyed_mutex ? ARRAYSIZE(objects) : 1, objects, &object, access, &handle);
        hr = status == STATUS_OBJECT_NAME_COLLISION ? DXGI_ERROR_NAME_ALREADY_EXISTS : StatusToHresult(status);
        if (SUCCEEDED(hr)) *out = handle;
        return hr;
    }
    void STDMETHODCALLTYPE GetType(D3D11_RESOURCE_DIMENSION *out) override { if (out) *out = D3D11_RESOURCE_DIMENSION_TEXTURE2D; }
    void STDMETHODCALLTYPE SetEvictionPriority(UINT value) override { priority = value; if (created) device->SetResourcePriority(handle, value); }
    UINT STDMETHODCALLTYPE GetEvictionPriority() override { return priority; }
    void STDMETHODCALLTYPE GetDesc(D3D11_TEXTURE2D_DESC *out) override { if (out) *out = desc; }
};

HRESULT STDMETHODCALLTYPE NativeTextureResource::QueryInterface(REFIID iid, void **out) { return texture->QueryInterface(iid, out); }
ULONG STDMETHODCALLTYPE NativeTextureResource::AddRef() { return texture->AddRef(); }
ULONG STDMETHODCALLTYPE NativeTextureResource::Release() { return texture->Release(); }
HRESULT STDMETHODCALLTYPE NativeTextureResource::GetPrivateData(REFGUID guid, UINT *size, void *data) { return texture->GetPrivateData(guid, size, data); }
HRESULT STDMETHODCALLTYPE NativeTextureResource::SetPrivateData(REFGUID guid, UINT size, const void *data) { return texture->SetPrivateData(guid, size, data); }
HRESULT STDMETHODCALLTYPE NativeTextureResource::SetPrivateDataInterface(REFGUID guid, const IUnknown *data) { return texture->SetPrivateDataInterface(guid, data); }
HRESULT STDMETHODCALLTYPE NativeTextureResource::GetDevice(REFIID iid, void **out) { return device->QueryInterface(iid, out); }
HRESULT STDMETHODCALLTYPE NativeKeyedMutex::QueryInterface(REFIID iid, void **out) { return resource->QueryInterface(iid, out); }
ULONG STDMETHODCALLTYPE NativeKeyedMutex::AddRef() { return resource->AddRef(); }
ULONG STDMETHODCALLTYPE NativeKeyedMutex::Release() { return resource->Release(); }
HRESULT STDMETHODCALLTYPE NativeKeyedMutex::SetPrivateData(REFGUID guid, UINT size, const void *data) { return dxgi->SetPrivateData(guid, size, data); }
HRESULT STDMETHODCALLTYPE NativeKeyedMutex::SetPrivateDataInterface(REFGUID guid, const IUnknown *data) { return dxgi->SetPrivateDataInterface(guid, data); }
HRESULT STDMETHODCALLTYPE NativeKeyedMutex::GetPrivateData(REFGUID guid, UINT *size, void *data) { return dxgi->GetPrivateData(guid, size, data); }
HRESULT STDMETHODCALLTYPE NativeKeyedMutex::GetParent(REFIID iid, void **out) { return dxgi->GetParent(iid, out); }
HRESULT STDMETHODCALLTYPE NativeKeyedMutex::GetDevice(REFIID iid, void **out) { return dxgi->GetDevice(iid, out); }
HRESULT STDMETHODCALLTYPE NativeKeyedMutex::AcquireSync(UINT64 key, DWORD milliseconds)
{
    if (*held) return DXGI_ERROR_INVALID_CALL;
    LARGE_INTEGER timeout;
    timeout.QuadPart = -static_cast<LONGLONG>(milliseconds) * 10000;
    D3DKMT_ACQUIREKEYEDMUTEX acquire = {};
    acquire.hKeyedMutex = *keyed_mutex;
    acquire.Key = key;
    acquire.pTimeout = milliseconds == INFINITE ? NULL : &timeout;
    NTSTATUS status = D3DKMTAcquireKeyedMutex(&acquire);
    if (status == STATUS_TIMEOUT) return WAIT_TIMEOUT;
    if (status == STATUS_ABANDONED) return WAIT_ABANDONED;
    if (status != STATUS_SUCCESS) return StatusToHresult(status);
    fence_value = acquire.FenceValue;
    if (sync && fence_value)
    {
        NativeLock guard(device);
        /* Work recorded before the wait does not depend on it, and work recorded after it has to follow it. */
        device->context->Flush();
        HRESULT hr = device->wait_fence ? device->wait_fence(device->runtime_device, sync, fence_value) : E_NOTIMPL;
        if (FAILED(hr))
        {
            D3DKMT_RELEASEKEYEDMUTEX release = {};
            release.hKeyedMutex = *keyed_mutex;
            release.Key = key;
            release.FenceValue = fence_value;
            D3DKMTReleaseKeyedMutex(&release);
            return hr;
        }
    }
    *held = true;
    return S_OK;
}
HRESULT STDMETHODCALLTYPE NativeKeyedMutex::ReleaseSync(UINT64 key)
{
    if (!*held) return DXGI_ERROR_INVALID_CALL;
    HRESULT hr = E_NOTIMPL;
    NTSTATUS status;
    {
        NativeLock guard(device);
        device->context->Flush();
        if (sync && device->signal_fence) hr = device->signal_fence(device->runtime_device, sync, fence_value + 1);
    }
    if (SUCCEEDED(hr)) ++fence_value;
    else
    {
        static LONG reported;
        if (!InterlockedExchange(&reported, 1)) ERR("No GPU signal for a keyed mutex, waiting for the device instead, hr %#lx.\n", hr);
        D3DKMT_WAITFORIDLE idle = {};
        idle.hDevice = device->km_device;
        status = D3DKMTWaitForIdle(&idle);
        if (status != STATUS_SUCCESS) return StatusToHresult(status);
    }
    D3DKMT_RELEASEKEYEDMUTEX release = {};
    release.hKeyedMutex = *keyed_mutex;
    release.Key = key;
    release.FenceValue = fence_value;
    status = D3DKMTReleaseKeyedMutex(&release);
    if (status == STATUS_INVALID_PARAMETER) return DXGI_ERROR_INVALID_CALL;
    if (status != STATUS_SUCCESS) return StatusToHresult(status);
    *held = false;
    return S_OK;
}
HRESULT STDMETHODCALLTYPE NativeTextureResource::GetUsage(DXGI_USAGE *out) { if (!out) return E_INVALIDARG; *out = *usage; return S_OK; }
HRESULT STDMETHODCALLTYPE NativeTextureResource::SetEvictionPriority(UINT value) { texture->SetEvictionPriority(value); return S_OK; }
HRESULT STDMETHODCALLTYPE NativeTextureResource::GetEvictionPriority(UINT *out) { if (!out) return E_INVALIDARG; *out = texture->GetEvictionPriority(); return S_OK; }

class NativeTexture3D : public NativeChild<ID3D11Texture3D1, &IID_ID3D11Texture3D>
{
public:
    IUnknown *D3D10Facet(REFIID requested) override;
    D3D11_TEXTURE3D_DESC desc = {};
    bool Extends(REFIID iid) override { return !!IsEqualGUID(iid, IID_ID3D11Texture3D1); }
    void STDMETHODCALLTYPE GetDesc1(D3D11_TEXTURE3D_DESC1 *out) override
    {
        if (!out) return;
        memcpy(out, &desc, sizeof(desc));
        out->TextureLayout = D3D11_TEXTURE_LAYOUT_UNDEFINED;
    }
    FLOAT min_lod = 0;
    D3D10DDI_HRESOURCE handle = {};
    D3D10DDI_HRTRESOURCE runtime_handle;
    UINT priority = DXGI_RESOURCE_PRIORITY_NORMAL;
    bool offered = false;
    bool created = false;
    BYTE *mapped = NULL;
    DXGI_USAGE usage = 0;
    NativeTextureResource dxgi_resource;
    ID3D11Resource *tile_pool = NULL;
    bool registered = false;
    D3DKMT_HANDLE keyed_mutex = 0;
    bool keyed_mutex_held = false;
    NativeKeyedMutex dxgi_keyed_mutex;
    explicit NativeTexture3D(NativeDevice *d)
        : NativeChild(d), runtime_handle(d->AllocateResourceIdentity()), dxgi_resource(this, d, &usage),
          dxgi_keyed_mutex(this, d, &dxgi_resource, &keyed_mutex, &keyed_mutex_held) {}
    ~NativeTexture3D()
    {
        NativeLock guard(device);
        if (created) device->functions.pfnDestroyResource(device->driver_device, handle);
        NativeReleaseSharedState(device, runtime_handle, registered, keyed_mutex, dxgi_keyed_mutex.sync);
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
        HeapFree(GetProcessHeap(), 0, mapped);
        if (tile_pool) NativeDropResource(tile_pool);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override
    {
        if (!out) return E_INVALIDARG;
        if (IsEqualGUID(iid, IID_ID3D11Resource))
        {
            *out = static_cast<ID3D11Texture3D *>(this); AddRef(); return S_OK;
        }
        if (IsEqualGUID(iid, IID_IDXGIObject) || IsEqualGUID(iid, IID_IDXGIDeviceSubObject)
                || IsEqualGUID(iid, IID_IDXGIResource) || IsEqualGUID(iid, IID_IDXGIResource1))
        {
            *out = static_cast<IDXGIResource1 *>(&dxgi_resource); AddRef(); return S_OK;
        }
        if ((IsEqualGUID(iid, IID_IDXGISurface) || IsEqualGUID(iid, IID_IDXGISurface1) || IsEqualGUID(iid, IID_IDXGISurface2))
                && desc.MipLevels == 1 && desc.Depth == 1)
        {
            *out = static_cast<IDXGISurface2 *>(&dxgi_resource); AddRef(); return S_OK;
        }
        if (IsEqualGUID(iid, IID_IDXGIKeyedMutex) && keyed_mutex)
        {
            *out = static_cast<IDXGIKeyedMutex *>(&dxgi_keyed_mutex); AddRef(); return S_OK;
        }
        return NativeChild::QueryInterface(iid, out);
    }
    HRESULT GetSharedHandle(HANDLE *out) { return NativeLegacySharedHandle(device, runtime_handle, desc.MiscFlags, out); }
    void STDMETHODCALLTYPE GetType(D3D11_RESOURCE_DIMENSION *out) override { if (out) *out = D3D11_RESOURCE_DIMENSION_TEXTURE3D; }
    void STDMETHODCALLTYPE SetEvictionPriority(UINT value) override { priority = value; if (created) device->SetResourcePriority(handle, value); }
    UINT STDMETHODCALLTYPE GetEvictionPriority() override { return priority; }
    void STDMETHODCALLTYPE GetDesc(D3D11_TEXTURE3D_DESC *out) override { if (out) *out = desc; }
};

/* A borrowed description for operations shared by 2D, cube and volume textures.
 * Volume subresources index mips only; depth slices are not array subresources. */
struct NativeTextureInfo
{
    ID3D11Resource *resource;
    D3D11_TEXTURE2D_DESC desc;
    D3D10DDI_HRESOURCE handle;
    FLOAT *min_lod;
    BYTE *mapped;
    UINT depth;
    D3D10DDIRESOURCE_TYPE dimension;
};

static NativeTextureInfo *GetNativeTexture(ID3D11Resource *resource, NativeDevice *device, NativeTextureInfo *info)
{
    if (!resource) return NULL;
    ID3D11Device *owner = NULL;
    resource->GetDevice(&owner);
    bool same = owner == static_cast<ID3D11Device *>(device);
    if (owner) owner->Release();
    if (!same) return NULL;
    D3D11_RESOURCE_DIMENSION dimension;
    resource->GetType(&dimension);
    if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE1D)
    {
        NativeTexture1D *texture = static_cast<NativeTexture1D *>(static_cast<ID3D11Texture1D *>(resource));
        info->min_lod = &texture->min_lod;
        info->desc = {};
        info->desc.Width = texture->desc.Width;
        info->desc.Height = info->desc.SampleDesc.Count = 1;
        info->desc.MipLevels = texture->desc.MipLevels;
        info->desc.ArraySize = texture->desc.ArraySize;
        info->desc.Format = texture->desc.Format;
        info->desc.Usage = texture->desc.Usage;
        info->desc.BindFlags = texture->desc.BindFlags;
        info->desc.CPUAccessFlags = texture->desc.CPUAccessFlags;
        info->desc.MiscFlags = texture->desc.MiscFlags;
        info->handle = texture->handle;
        info->mapped = texture->mapped;
        info->depth = 1;
        info->dimension = D3D10DDIRESOURCE_TEXTURE1D;
    }
    else if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D)
    {
        NativeTexture2D *texture = static_cast<NativeTexture2D *>(static_cast<ID3D11Texture2D *>(resource));
        info->min_lod = &texture->min_lod;
        info->desc = texture->desc;
        info->handle = texture->handle;
        info->mapped = texture->mapped;
        info->depth = 1;
        info->dimension = texture->desc.MiscFlags & D3D11_RESOURCE_MISC_TEXTURECUBE
                ? D3D10DDIRESOURCE_TEXTURECUBE : D3D10DDIRESOURCE_TEXTURE2D;
    }
    else if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE3D)
    {
        NativeTexture3D *texture = static_cast<NativeTexture3D *>(static_cast<ID3D11Texture3D *>(resource));
        info->min_lod = &texture->min_lod;
        info->desc = {};
        info->desc.Width = texture->desc.Width;
        info->desc.Height = texture->desc.Height;
        info->desc.MipLevels = texture->desc.MipLevels;
        info->desc.ArraySize = info->desc.SampleDesc.Count = 1;
        info->desc.Format = texture->desc.Format;
        info->desc.Usage = texture->desc.Usage;
        info->desc.BindFlags = texture->desc.BindFlags;
        info->desc.CPUAccessFlags = texture->desc.CPUAccessFlags;
        info->desc.MiscFlags = texture->desc.MiscFlags;
        info->handle = texture->handle;
        info->mapped = texture->mapped;
        info->depth = texture->desc.Depth;
        info->dimension = D3D10DDIRESOURCE_TEXTURE3D;
    }
    else return NULL;
    info->resource = resource;
    return info;
}

static bool NativeSubresourceLayout(ID3D11Resource *resource, NativeDevice *device, UINT index,
        DXGI_SURFACE_DESC *desc, bool *buffer, bool *whole);
static bool NativeBufferMapped(ID3D11Resource *resource, NativeDevice *device, bool *mapped);

HRESULT STDMETHODCALLTYPE NativeTextureResource::GetDesc(DXGI_SURFACE_DESC *out)
{
    bool buffer, whole;
    if (!out) return E_INVALIDARG;
    DXGI_SURFACE_DESC layout = {};
    if (!NativeSubresourceLayout(texture, device, 0, &layout, &buffer, &whole)) return E_INVALIDARG;
    *out = layout;
    return S_OK;
}

static bool NativeDxgiMapType(UINT flags, D3D11_MAP *map)
{
    if (flags & ~(DXGI_MAP_READ | DXGI_MAP_WRITE | DXGI_MAP_DISCARD)
            || !(flags & (DXGI_MAP_READ | DXGI_MAP_WRITE))
            || ((flags & DXGI_MAP_DISCARD) && (flags & DXGI_MAP_READ))) return false;
    *map = flags & DXGI_MAP_DISCARD ? D3D11_MAP_WRITE_DISCARD
            : flags & DXGI_MAP_READ ? (flags & DXGI_MAP_WRITE ? D3D11_MAP_READ_WRITE : D3D11_MAP_READ)
            : D3D11_MAP_WRITE;
    return true;
}

HRESULT STDMETHODCALLTYPE NativeTextureResource::Map(DXGI_MAPPED_RECT *out, UINT flags)
{
    D3D11_MAP map;
    if (!out) return E_INVALIDARG;
    *out = {};
    if (!NativeDxgiMapType(flags, &map)) return E_INVALIDARG;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    HRESULT hr = device->context->Map(texture, 0, map, 0, &mapped);
    if (FAILED(hr)) return hr;
    DXGI_SURFACE_DESC layout = {};
    bool buffer = false, whole;
    NativeSubresourceLayout(texture, device, 0, &layout, &buffer, &whole);
    out->Pitch = static_cast<INT>(buffer ? layout.Width : mapped.RowPitch);
    out->pBits = static_cast<BYTE *>(mapped.pData);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeTextureResource::Unmap()
{
    NativeTextureInfo info;
    bool buffer_mapped;
    if (NativeBufferMapped(texture, device, &buffer_mapped))
    {
        if (!buffer_mapped) return DXGI_ERROR_INVALID_CALL;
    }
    else if (!GetNativeTexture(texture, device, &info) || !info.mapped[0]) return DXGI_ERROR_INVALID_CALL;
    device->context->Unmap(texture, 0);
    return S_OK;
}

static NativeTexture2D *NativeGdiTexture(ID3D11Resource *resource, NativeDevice *device)
{
    NativeTextureInfo info;
    if (!GetNativeTexture(resource, device, &info) || info.dimension == D3D10DDIRESOURCE_TEXTURE1D
            || info.dimension == D3D10DDIRESOURCE_TEXTURE3D
            || !(info.desc.MiscFlags & D3D11_RESOURCE_MISC_GDI_COMPATIBLE)) return NULL;
    return static_cast<NativeTexture2D *>(static_cast<ID3D11Texture2D *>(resource));
}

HRESULT STDMETHODCALLTYPE NativeTextureResource::GetDC(BOOL discard, HDC *hdc)
{
    if (!hdc) return E_INVALIDARG;
    NativeTexture2D *object = NativeGdiTexture(texture, device);
    if (!object || object->gdi_dc) return DXGI_ERROR_INVALID_CALL;
    UINT pitch = object->desc.Width * 4;
    BYTE *memory = static_cast<BYTE *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, pitch * object->desc.Height));
    if (!memory) return E_OUTOFMEMORY;
    if (!discard)
    {
        D3D11_TEXTURE2D_DESC staging_desc = object->desc;
        staging_desc.Usage = D3D11_USAGE_STAGING;
        staging_desc.BindFlags = 0;
        staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        staging_desc.MiscFlags = 0;
        ID3D11Texture2D *staging = NULL;
        HRESULT hr = device->CreateTexture2D(&staging_desc, NULL, &staging);
        if (SUCCEEDED(hr))
        {
            D3D11_MAPPED_SUBRESOURCE mapped = {};
            device->context->CopyResource(staging, texture);
            hr = device->context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped);
            if (SUCCEEDED(hr))
            {
                for (UINT y = 0; y < object->desc.Height; ++y)
                    memcpy(memory + y * pitch, static_cast<BYTE *>(mapped.pData) + y * mapped.RowPitch, pitch);
                device->context->Unmap(staging, 0);
            }
            staging->Release();
        }
        if (FAILED(hr))
        {
            HeapFree(GetProcessHeap(), 0, memory);
            return hr;
        }
    }
    D3DKMT_CREATEDCFROMMEMORY create = {};
    create.pMemory = memory;
    create.Format = D3DDDIFMT_A8R8G8B8;
    create.Width = object->desc.Width;
    create.Height = object->desc.Height;
    create.Pitch = pitch;
    create.hDeviceDc = CreateCompatibleDC(NULL);
    NTSTATUS status = D3DKMTCreateDCFromMemory(&create);
    DeleteDC(create.hDeviceDc);
    if (status < 0)
    {
        HeapFree(GetProcessHeap(), 0, memory);
        return E_FAIL;
    }
    object->gdi_dc = create.hDc;
    object->gdi_bitmap = create.hBitmap;
    object->gdi_memory = memory;
    *hdc = create.hDc;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeTextureResource::ReleaseDC(RECT *dirty)
{
    NativeTexture2D *object = NativeGdiTexture(texture, device);
    if (!object || !object->gdi_dc) return DXGI_ERROR_INVALID_CALL;
    UINT pitch = object->desc.Width * 4;
    RECT bounds = {0, 0, static_cast<LONG>(object->desc.Width), static_cast<LONG>(object->desc.Height)};
    RECT update = bounds;
    if (dirty && !IntersectRect(&update, dirty, &bounds)) SetRectEmpty(&update);
    if (!IsRectEmpty(&update))
    {
        D3D11_BOX box = {static_cast<UINT>(update.left), static_cast<UINT>(update.top), 0,
                static_cast<UINT>(update.right), static_cast<UINT>(update.bottom), 1};
        device->context->UpdateSubresource(texture, 0, &box,
                object->gdi_memory + update.top * pitch + update.left * 4, pitch, 0);
    }
    D3DKMT_DESTROYDCFROMMEMORY destroy = {};
    destroy.hDc = object->gdi_dc;
    destroy.hBitmap = object->gdi_bitmap;
    D3DKMTDestroyDCFromMemory(&destroy);
    HeapFree(GetProcessHeap(), 0, object->gdi_memory);
    object->gdi_dc = NULL;
    object->gdi_bitmap = NULL;
    object->gdi_memory = NULL;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeTextureResource::GetResource(REFIID iid, void **out, UINT *index)
{
    if (!out) return E_POINTER;
    *out = NULL;
    HRESULT hr = texture->QueryInterface(iid, out);
    if (SUCCEEDED(hr) && index) *index = 0;
    return hr;
}

class NativeRenderTargetView : public NativeChild<ID3D11RenderTargetView1, &IID_ID3D11RenderTargetView>
{
public:
    IUnknown *D3D10Facet(REFIID requested) override;
    ID3D11Resource *texture = NULL;
    D3D10DDI_HRESOURCE resource_handle = {};
    D3D11_RENDER_TARGET_VIEW_DESC desc = {};
    UINT plane_slice = 0;
    bool Extends(REFIID iid) override { return !!IsEqualGUID(iid, IID_ID3D11RenderTargetView1); }
    void STDMETHODCALLTYPE GetDesc1(D3D11_RENDER_TARGET_VIEW_DESC1 *out) override
    {
        if (!out) return;
        ZeroMemory(out, sizeof(*out));
        memcpy(out, &desc, sizeof(desc));
        if (desc.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D) out->Texture2D.PlaneSlice = plane_slice;
        if (desc.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2DARRAY) out->Texture2DArray.PlaneSlice = plane_slice;
    }
    D3D10DDI_HRENDERTARGETVIEW handle = {};
    bool created = false;
    explicit NativeRenderTargetView(NativeDevice *d) : NativeChild(d) {}
    ~NativeRenderTargetView()
    {
        NativeLock guard(device);
        if (created) device->functions.pfnDestroyRenderTargetView(device->driver_device, handle);
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
        if (texture) NativeDropResource(texture);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override
    {
        if (IsEqualGUID(iid, IID_ID3D11View))
        {
            if (!out) return E_INVALIDARG;
            *out = static_cast<ID3D11RenderTargetView *>(this); AddRef(); return S_OK;
        }
        return NativeChild::QueryInterface(iid, out);
    }
    void STDMETHODCALLTYPE GetResource(ID3D11Resource **out) override { if (out) { *out = texture; texture->AddRef(); } }
    void STDMETHODCALLTYPE GetDesc(D3D11_RENDER_TARGET_VIEW_DESC *out) override { if (out) *out = desc; }
};

class NativeDepthView : public NativeChild<ID3D11DepthStencilView, &IID_ID3D11DepthStencilView>
{
public:
    IUnknown *D3D10Facet(REFIID requested) override;
    ID3D11Resource *texture = NULL;
    D3D10DDI_HRESOURCE resource_handle = {};
    D3D11_DEPTH_STENCIL_VIEW_DESC desc = {};
    D3D10DDI_HDEPTHSTENCILVIEW handle = {};
    UINT mip_slice = 0, first_slice = 0, slice_count = 1;
    bool created = false;
    explicit NativeDepthView(NativeDevice *d) : NativeChild(d) {}
    bool ConflictsWith(const NativeShaderResourceView *) const;
    ~NativeDepthView()
    {
        NativeLock guard(device);
        if (created) device->functions.pfnDestroyDepthStencilView(device->driver_device, handle);
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
        if (texture) NativeDropResource(texture);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override
    {
        if (IsEqualGUID(iid, IID_ID3D11View))
        {
            if (!out) return E_INVALIDARG;
            *out = static_cast<ID3D11DepthStencilView *>(this); AddRef(); return S_OK;
        }
        return NativeChild::QueryInterface(iid, out);
    }
    void STDMETHODCALLTYPE GetResource(ID3D11Resource **out) override { if (out) { *out = texture; texture->AddRef(); } }
    void STDMETHODCALLTYPE GetDesc(D3D11_DEPTH_STENCIL_VIEW_DESC *out) override { if (out) *out = desc; }
};

class NativeClassLinkage : public NativeChild<ID3D11ClassLinkage, &IID_ID3D11ClassLinkage>
{
public:
    explicit NativeClassLinkage(NativeDevice *d) : NativeChild(d) {}
    HRESULT STDMETHODCALLTYPE GetClassInstance(const char *name, UINT index, ID3D11ClassInstance **out) override
    {
        if (out) *out = NULL;
        FIXME("Class instance %s[%u] is not available without shader interfaces.\n", debugstr_a(name), index);
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE CreateClassInstance(const char *type, UINT, UINT, UINT, UINT, ID3D11ClassInstance **out) override
    {
        if (out) *out = NULL;
        FIXME("Class instance of type %s is not available without shader interfaces.\n", debugstr_a(type));
        return E_NOTIMPL;
    }
};

HRESULT STDMETHODCALLTYPE NativeDevice::CreateClassLinkage(ID3D11ClassLinkage **out)
{
    if (!out) return E_INVALIDARG;
    *out = new NativeClassLinkage(this);
    return *out ? S_OK : E_OUTOFMEMORY;
}

class NativeInputLayout : public NativeChild<ID3D11InputLayout, &IID_ID3D11InputLayout>
{
public:
    IUnknown *D3D10Facet(REFIID requested) override;
    D3D10DDI_HELEMENTLAYOUT handle = {};
    bool created = false;
    explicit NativeInputLayout(NativeDevice *d) : NativeChild(d) {}
    ~NativeInputLayout()
    {
        NativeLock guard(device);
        if (created) device->functions.pfnDestroyElementLayout(device->driver_device, handle);
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
    }
};

template<class Interface, const GUID *iid, class Desc, class Handle>
class NativeState : public NativeChild<Interface, iid>
{
public:
    IUnknown *D3D10Facet(REFIID requested) override;
    Desc desc = {};
    NativeStateCacheEntry cache_entry;
    Handle handle = {};
    void (APIENTRY *destroy)(D3D10DDI_HDEVICE, Handle) = NULL;
    bool created = false;
    explicit NativeState(NativeDevice *d) : NativeChild<Interface, iid>(d) {}
    ~NativeState()
    {
        NativeLock guard(this->device);
        if (created) destroy(this->device->driver_device, handle);
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
    }
    void STDMETHODCALLTYPE GetDesc(Desc *out) override { if (out) *out = desc; }
};

using NativeSampler = NativeState<ID3D11SamplerState, &IID_ID3D11SamplerState, D3D11_SAMPLER_DESC, D3D10DDI_HSAMPLER>;
using NativeDepthStencil = NativeState<ID3D11DepthStencilState, &IID_ID3D11DepthStencilState, D3D11_DEPTH_STENCIL_DESC, D3D10DDI_HDEPTHSTENCILSTATE>;

class NativeBlend : public NativeChild<ID3D11BlendState1, &IID_ID3D11BlendState1>
{
public:
    IUnknown *D3D10Facet(REFIID requested) override;
    D3D11_BLEND_DESC1 desc = {};
    NativeStateCacheEntry cache_entry;
    D3D10DDI_HBLENDSTATE handle = {};
    void (APIENTRY *destroy)(D3D10DDI_HDEVICE, D3D10DDI_HBLENDSTATE) = NULL;
    bool created = false;
    explicit NativeBlend(NativeDevice *d) : NativeChild(d) {}
    ~NativeBlend()
    {
        NativeLock guard(device);
        if (created) destroy(device->driver_device, handle);
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override
    {
        if (IsEqualGUID(iid, IID_ID3D11BlendState))
        {
            if (!out) return E_INVALIDARG;
            *out = static_cast<ID3D11BlendState *>(this);
            AddRef();
            return S_OK;
        }
        return NativeChild::QueryInterface(iid, out);
    }
    void STDMETHODCALLTYPE GetDesc(D3D11_BLEND_DESC *out) override
    {
        if (!out) return;
        out->AlphaToCoverageEnable = desc.AlphaToCoverageEnable;
        out->IndependentBlendEnable = desc.IndependentBlendEnable;
        for (UINT i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
        {
            out->RenderTarget[i].BlendEnable = desc.RenderTarget[i].BlendEnable;
            out->RenderTarget[i].SrcBlend = desc.RenderTarget[i].SrcBlend;
            out->RenderTarget[i].DestBlend = desc.RenderTarget[i].DestBlend;
            out->RenderTarget[i].BlendOp = desc.RenderTarget[i].BlendOp;
            out->RenderTarget[i].SrcBlendAlpha = desc.RenderTarget[i].SrcBlendAlpha;
            out->RenderTarget[i].DestBlendAlpha = desc.RenderTarget[i].DestBlendAlpha;
            out->RenderTarget[i].BlendOpAlpha = desc.RenderTarget[i].BlendOpAlpha;
            out->RenderTarget[i].RenderTargetWriteMask = desc.RenderTarget[i].RenderTargetWriteMask;
        }
    }
    void STDMETHODCALLTYPE GetDesc1(D3D11_BLEND_DESC1 *out) override { if (out) *out = desc; }
};

class NativeRasterizer : public NativeChild<ID3D11RasterizerState2, &IID_ID3D11RasterizerState1>
{
public:
    IUnknown *D3D10Facet(REFIID requested) override;
    D3D11_RASTERIZER_DESC2 desc = {};
    bool Extends(REFIID iid) override { return !!IsEqualGUID(iid, IID_ID3D11RasterizerState2); }
    void STDMETHODCALLTYPE GetDesc2(D3D11_RASTERIZER_DESC2 *out) override { if (out) *out = desc; }
    NativeStateCacheEntry cache_entry;
    D3D10DDI_HRASTERIZERSTATE handle = {};
    void (APIENTRY *destroy)(D3D10DDI_HDEVICE, D3D10DDI_HRASTERIZERSTATE) = NULL;
    bool created = false;
    explicit NativeRasterizer(NativeDevice *d) : NativeChild(d) {}
    ~NativeRasterizer()
    {
        NativeLock guard(device);
        if (created) destroy(device->driver_device, handle);
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override
    {
        if (IsEqualGUID(iid, IID_ID3D11RasterizerState))
        {
            if (!out) return E_INVALIDARG;
            *out = static_cast<ID3D11RasterizerState *>(this);
            AddRef();
            return S_OK;
        }
        return NativeChild::QueryInterface(iid, out);
    }
    void STDMETHODCALLTYPE GetDesc(D3D11_RASTERIZER_DESC *out) override
    {
        if (out) memcpy(out, &desc, sizeof(*out));
    }
    void STDMETHODCALLTYPE GetDesc1(D3D11_RASTERIZER_DESC1 *out) override
    {
        if (out) memcpy(out, &desc, sizeof(*out));
    }
};

template<class Interface, const GUID *iid>
class NativeShader : public NativeChild<Interface, iid>
{
public:
    IUnknown *D3D10Facet(REFIID requested) override;
    D3D10DDI_HSHADER handle = {};
    bool created = false;
    explicit NativeShader(NativeDevice *d) : NativeChild<Interface, iid>(d) {}
    ~NativeShader()
    {
        NativeLock guard(this->device);
        if (created) this->device->functions.pfnDestroyShader(this->device->driver_device, handle);
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
    }
};
using NativeVertexShader = NativeShader<ID3D11VertexShader, &IID_ID3D11VertexShader>;
using NativePixelShader = NativeShader<ID3D11PixelShader, &IID_ID3D11PixelShader>;
using NativeGeometryShader = NativeShader<ID3D11GeometryShader, &IID_ID3D11GeometryShader>;

using NativeHullShader = NativeShader<ID3D11HullShader, &IID_ID3D11HullShader>;

using NativeDomainShader = NativeShader<ID3D11DomainShader, &IID_ID3D11DomainShader>;

using NativeComputeShader = NativeShader<ID3D11ComputeShader, &IID_ID3D11ComputeShader>;

class NativeShaderResourceView : public NativeChild<ID3D11ShaderResourceView1, &IID_ID3D11ShaderResourceView>
{
public:
    IUnknown *D3D10Facet(REFIID requested) override;
    ID3D11Resource *texture = NULL;
    D3D10DDI_HRESOURCE resource_handle = {};
    D3D11_SHADER_RESOURCE_VIEW_DESC desc = {};
    UINT plane_slice = 0;
    bool Extends(REFIID iid) override { return !!IsEqualGUID(iid, IID_ID3D11ShaderResourceView1); }
    void STDMETHODCALLTYPE GetDesc1(D3D11_SHADER_RESOURCE_VIEW_DESC1 *out) override
    {
        if (!out) return;
        ZeroMemory(out, sizeof(*out));
        memcpy(out, &desc, sizeof(desc));
        if (desc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D) out->Texture2D.PlaneSlice = plane_slice;
        if (desc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2DARRAY) out->Texture2DArray.PlaneSlice = plane_slice;
    }
    D3D10DDI_HSHADERRESOURCEVIEW handle = {};
    bool created = false;
    explicit NativeShaderResourceView(NativeDevice *d) : NativeChild(d) {}
    ~NativeShaderResourceView()
    {
        NativeLock guard(device);
        if (created) device->functions.pfnDestroyShaderResourceView(device->driver_device, handle);
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
        if (texture) NativeDropResource(texture);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override
    {
        if (IsEqualGUID(iid, IID_ID3D11View))
        {
            if (!out) return E_INVALIDARG;
            *out = static_cast<ID3D11ShaderResourceView *>(this); AddRef(); return S_OK;
        }
        return NativeChild::QueryInterface(iid, out);
    }
    void STDMETHODCALLTYPE GetResource(ID3D11Resource **out) override { if (out) { *out = texture; texture->AddRef(); } }
    void STDMETHODCALLTYPE GetDesc(D3D11_SHADER_RESOURCE_VIEW_DESC *out) override { if (out) *out = desc; }
};

class NativeUnorderedAccessView : public NativeChild<ID3D11UnorderedAccessView1, &IID_ID3D11UnorderedAccessView>
{
public:
    ID3D11Resource *texture = NULL;
    D3D10DDI_HRESOURCE resource_handle = {};
    D3D11_UNORDERED_ACCESS_VIEW_DESC desc = {};
    UINT plane_slice = 0;
    bool Extends(REFIID iid) override { return !!IsEqualGUID(iid, IID_ID3D11UnorderedAccessView1); }
    void STDMETHODCALLTYPE GetDesc1(D3D11_UNORDERED_ACCESS_VIEW_DESC1 *out) override
    {
        if (!out) return;
        ZeroMemory(out, sizeof(*out));
        memcpy(out, &desc, sizeof(desc));
        if (desc.ViewDimension == D3D11_UAV_DIMENSION_TEXTURE2D) out->Texture2D.PlaneSlice = plane_slice;
        if (desc.ViewDimension == D3D11_UAV_DIMENSION_TEXTURE2DARRAY) out->Texture2DArray.PlaneSlice = plane_slice;
    }
    D3D11DDI_HUNORDEREDACCESSVIEW handle = {};
    bool created = false;
    explicit NativeUnorderedAccessView(NativeDevice *d) : NativeChild(d) {}
    ~NativeUnorderedAccessView()
    {
        NativeLock guard(device);
        if (created) device->functions.pfnDestroyUnorderedAccessView(device->driver_device, handle);
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
        if (texture) NativeDropResource(texture);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override
    {
        if (IsEqualGUID(iid, IID_ID3D11View))
        {
            if (!out) return E_INVALIDARG;
            *out = static_cast<ID3D11UnorderedAccessView *>(this); AddRef(); return S_OK;
        }
        return NativeChild::QueryInterface(iid, out);
    }
    void STDMETHODCALLTYPE GetResource(ID3D11Resource **out) override { if (out) { *out = texture; texture->AddRef(); } }
    void STDMETHODCALLTYPE GetDesc(D3D11_UNORDERED_ACCESS_VIEW_DESC *out) override { if (out) *out = desc; }
};

bool NativeDepthView::ConflictsWith(const NativeShaderResourceView *view) const
{
    if (!view || view->texture != texture) return false;
    UINT mip, mips, first, count;
    switch (view->desc.ViewDimension)
    {
        case D3D11_SRV_DIMENSION_TEXTURE1D:
        case D3D11_SRV_DIMENSION_TEXTURE2D:
            mip = view->desc.Texture2D.MostDetailedMip;
            mips = view->desc.Texture2D.MipLevels;
            first = 0;
            count = 1;
            break;
        case D3D11_SRV_DIMENSION_TEXTURE1DARRAY:
        case D3D11_SRV_DIMENSION_TEXTURE2DARRAY:
            mip = view->desc.Texture2DArray.MostDetailedMip;
            mips = view->desc.Texture2DArray.MipLevels;
            first = view->desc.Texture2DArray.FirstArraySlice;
            count = view->desc.Texture2DArray.ArraySize;
            break;
        default: return true;
    }
    if (mip_slice < mip || mip_slice - mip >= mips
            || first_slice >= first + count || first >= first_slice + slice_count) return false;
    bool stencil = view->desc.Format == DXGI_FORMAT_X24_TYPELESS_G8_UINT
            || view->desc.Format == DXGI_FORMAT_X32_TYPELESS_G8X24_UINT;
    return !(desc.Flags & (stencil ? D3D11_DSV_READ_ONLY_STENCIL : D3D11_DSV_READ_ONLY_DEPTH));
}

/* Bind hazards are per subresource. Buffer elements and 3D depth slices share
 * one subresource; array slices, mip levels and planes can be bound independently. */
struct NativeViewRange
{
    ID3D11Resource *resource = NULL;
    UINT mip = 0, mips = 1, first = 0, count = 1, plane = 0;
};

template<class Interface, UINT capacity> static UINT NativeSlotEnd(Interface *const (&slots)[capacity])
{
    UINT end = capacity;
    while (end && !slots[end - 1]) --end;
    return end;
}

static NativeViewRange NativeRange(ID3D11ShaderResourceView *object)
{
    NativeViewRange range;
    if (!object) return range;
    auto *view = static_cast<NativeShaderResourceView *>(object);
    range.resource = view->texture;
    range.plane = view->plane_slice;
    const auto &d = view->desc;
    switch (d.ViewDimension)
    {
        case D3D11_SRV_DIMENSION_TEXTURE1D:
        case D3D11_SRV_DIMENSION_TEXTURE2D:
        case D3D11_SRV_DIMENSION_TEXTURE3D:
            range.mip = d.Texture2D.MostDetailedMip; range.mips = d.Texture2D.MipLevels; break;
        case D3D11_SRV_DIMENSION_TEXTURE1DARRAY:
        case D3D11_SRV_DIMENSION_TEXTURE2DARRAY:
            range.mip = d.Texture2DArray.MostDetailedMip; range.mips = d.Texture2DArray.MipLevels;
            range.first = d.Texture2DArray.FirstArraySlice; range.count = d.Texture2DArray.ArraySize; break;
        case D3D11_SRV_DIMENSION_TEXTURE2DMSARRAY:
            range.first = d.Texture2DMSArray.FirstArraySlice; range.count = d.Texture2DMSArray.ArraySize; break;
        case D3D11_SRV_DIMENSION_TEXTURECUBE:
            range.mip = d.TextureCube.MostDetailedMip; range.mips = d.TextureCube.MipLevels; range.count = 6; break;
        case D3D11_SRV_DIMENSION_TEXTURECUBEARRAY:
            range.mip = d.TextureCubeArray.MostDetailedMip; range.mips = d.TextureCubeArray.MipLevels;
            range.first = d.TextureCubeArray.First2DArrayFace; range.count = 6 * d.TextureCubeArray.NumCubes; break;
        default: break;
    }
    return range;
}

static NativeViewRange NativeRange(ID3D11RenderTargetView *object)
{
    NativeViewRange range;
    if (!object) return range;
    auto *view = static_cast<NativeRenderTargetView *>(object);
    range.resource = view->texture;
    range.plane = view->plane_slice;
    const auto &d = view->desc;
    switch (d.ViewDimension)
    {
        case D3D11_RTV_DIMENSION_TEXTURE1D:
        case D3D11_RTV_DIMENSION_TEXTURE2D:
        case D3D11_RTV_DIMENSION_TEXTURE3D: range.mip = d.Texture2D.MipSlice; break;
        case D3D11_RTV_DIMENSION_TEXTURE1DARRAY:
        case D3D11_RTV_DIMENSION_TEXTURE2DARRAY:
            range.mip = d.Texture2DArray.MipSlice; range.first = d.Texture2DArray.FirstArraySlice;
            range.count = d.Texture2DArray.ArraySize; break;
        case D3D11_RTV_DIMENSION_TEXTURE2DMSARRAY:
            range.first = d.Texture2DMSArray.FirstArraySlice; range.count = d.Texture2DMSArray.ArraySize; break;
        default: break;
    }
    return range;
}

static NativeViewRange NativeRange(ID3D11UnorderedAccessView *object)
{
    NativeViewRange range;
    if (!object) return range;
    auto *view = static_cast<NativeUnorderedAccessView *>(object);
    range.resource = view->texture;
    range.plane = view->plane_slice;
    const auto &d = view->desc;
    if (d.ViewDimension != D3D11_UAV_DIMENSION_BUFFER) range.mip = d.Texture2D.MipSlice;
    if (d.ViewDimension == D3D11_UAV_DIMENSION_TEXTURE1DARRAY || d.ViewDimension == D3D11_UAV_DIMENSION_TEXTURE2DARRAY)
    {
        range.first = d.Texture2DArray.FirstArraySlice;
        range.count = d.Texture2DArray.ArraySize;
    }
    return range;
}

static NativeViewRange NativeRange(ID3D11DepthStencilView *object)
{
    NativeViewRange range;
    if (!object) return range;
    auto *view = static_cast<NativeDepthView *>(object);
    range.resource = view->texture;
    range.mip = view->mip_slice;
    range.first = view->first_slice;
    range.count = view->slice_count;
    return range;
}

template<class A, class B> static bool NativeViewsOverlap(A *a, B *b)
{
    NativeViewRange x = NativeRange(a), y = NativeRange(b);
    return x.resource && x.resource == y.resource && x.plane == y.plane
            && x.mip < y.mip + y.mips && y.mip < x.mip + x.mips
            && x.first < y.first + y.count && y.first < x.first + x.count;
}

#define NATIVE_QUERY_POLLS_BEFORE_FLUSH 0xfe
#define NATIVE_QUERY_FLUSH_REQUESTED 0xff

class NativeQuery : public NativeChild<ID3D11Query1, &IID_ID3D11Query>
{
public:
    IUnknown *D3D10Facet(REFIID requested) override;
    D3D11_QUERY_DESC desc = {};
    D3D11_CONTEXT_TYPE context_type = D3D11_CONTEXT_TYPE_ALL;
    bool Extends(REFIID iid) override { return !!IsEqualGUID(iid, IID_ID3D11Query1); }
    ID3D11Predicate *Predicate() { return reinterpret_cast<ID3D11Predicate *>(static_cast<ID3D11Query *>(this)); }
    static NativeQuery *FromPredicate(ID3D11Predicate *predicate)
    {
        return static_cast<NativeQuery *>(static_cast<ID3D11Query *>(predicate));
    }
    void STDMETHODCALLTYPE GetDesc1(D3D11_QUERY_DESC1 *out) override
    {
        if (!out) return;
        out->Query = desc.Query;
        out->MiscFlags = desc.MiscFlags;
        out->ContextType = context_type;
    }
    D3D10DDI_HQUERY handle = {};
    UINT data_size = 0;
    bool created = false;
    bool ended = false;
    bool active = false;
    UINT8 pending_polls = 0;
    bool is_predicate = false;
    bool is_counter = false;
    explicit NativeQuery(NativeDevice *d) : NativeChild(d) {}
    ~NativeQuery()
    {
        NativeLock guard(device);
        if (created) device->functions.pfnDestroyQuery(device->driver_device, handle);
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override
    {
        if (is_counter)
        {
            /* A counter shares the query object; it answers only its own interfaces. */
            if (!out) return E_INVALIDARG;
            *out = NULL;
            if (!IsEqualGUID(iid, IID_IUnknown) && !IsEqualGUID(iid, IID_ID3D11DeviceChild)
                    && !IsEqualGUID(iid, IID_ID3D11Asynchronous) && !IsEqualGUID(iid, IID_ID3D11Counter))
                return E_NOINTERFACE;
            *out = Counter(); AddRef(); return S_OK;
        }
        if (IsEqualGUID(iid, IID_ID3D11Asynchronous)
                || (is_predicate && IsEqualGUID(iid, IID_ID3D11Predicate)))
        {
            if (!out) return E_INVALIDARG;
            *out = Predicate(); AddRef(); return S_OK;
        }
        return NativeChild::QueryInterface(iid, out);
    }
    ID3D11Counter *Counter() { return reinterpret_cast<ID3D11Counter *>(static_cast<ID3D11Query *>(this)); }
    void STDMETHODCALLTYPE GetDesc(D3D11_QUERY_DESC *out) override { if (out) *out = desc; }
    UINT STDMETHODCALLTYPE GetDataSize() override { return data_size; }
};

static HRESULT APIENTRY NativeQueryAdapter(HANDLE handle, const D3DDDICB_QUERYADAPTERINFO *args)
{
    if (!args || !handle || reinterpret_cast<ULONG_PTR>(handle) > ~0u) return E_INVALIDARG;
    D3DKMT_QUERYADAPTERINFO query = {};
    query.hAdapter = static_cast<D3DKMT_HANDLE>(reinterpret_cast<ULONG_PTR>(handle));
    query.Type = KMTQAITYPE_UMDRIVERPRIVATE;
    query.pPrivateDriverData = args->pPrivateDriverData;
    query.PrivateDriverDataSize = args->PrivateDriverDataSize;
    return StatusToHresult(D3DKMTQueryAdapterInfo(&query));
}

static void APIENTRY NativeSetError(D3D10DDI_HRTCORELAYER layer, HRESULT error)
{
    NativeDevice *device = static_cast<NativeDevice *>(layer.handle);
    error = NativeDriverErrorToApi(error);
    if (FAILED(error) && error != DXGI_ERROR_WAS_STILL_DRAWING)
        WARN("Native UMD reported error %#lx.\n", error);
    if (NativeRemovedState::IsRemoval(error)) device->removed.Set(error);
    /* A lost device stays lost, whatever the driver reports afterwards. */
    device->operation_error = FAILED(device->removed.Reason()) ? DXGI_ERROR_DEVICE_REMOVED : error;
}

static HRESULT APIENTRY NativeQueryAdapter2(HANDLE handle, const D3DDDICB_QUERYADAPTERINFO2 *args)
{
    return RosUmdQueryAdapterInfo2(handle, args, D3DKMTQueryAdapterInfo);
}

#include "native_wddm20.inl"
#include "native_ddi10.inl"

template<class Desc, class DriverHandle, class RuntimeHandle, class Calc, class Create>
static HRESULT CreateNativeDefaultState(NativeDevice *device, const Desc &desc,
        DriverHandle &handle, RuntimeHandle runtime_handle, Calc calc, Create create)
{
    SIZE_T size = calc(device->driver_device, &desc);
    handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!handle.pDrvPrivate) return E_OUTOFMEMORY;
    device->BeginCall();
    create(device->driver_device, &desc, handle, runtime_handle);
    if (FAILED(device->operation_error))
    {
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
        handle.pDrvPrivate = NULL;
    }
    return device->operation_error;
}

static void NativeNormalizeSamplerDesc(D3D11_SAMPLER_DESC *desc)
{
    if (!D3D11_DECODE_IS_ANISOTROPIC_FILTER(desc->Filter)) desc->MaxAnisotropy = 0;
    if (!D3D11_DECODE_IS_COMPARISON_FILTER(desc->Filter)) desc->ComparisonFunc = D3D11_COMPARISON_NEVER;
    if (desc->AddressU != D3D11_TEXTURE_ADDRESS_BORDER && desc->AddressV != D3D11_TEXTURE_ADDRESS_BORDER
            && desc->AddressW != D3D11_TEXTURE_ADDRESS_BORDER) memset(desc->BorderColor, 0, sizeof(desc->BorderColor));
}

HRESULT NativeDevice::InitializeDefaultStates()
{
    if (!functions.pfnCalcPrivateBlendStateSize || !functions.pfnCreateBlendState
            || !functions.pfnDestroyBlendState || !functions.pfnSetBlendState
            || !functions.pfnCalcPrivateDepthStencilStateSize || !functions.pfnCreateDepthStencilState
            || !functions.pfnDestroyDepthStencilState || !functions.pfnSetDepthStencilState
            || !functions.pfnCalcPrivateRasterizerStateSize || !functions.pfnCreateRasterizerState
            || !functions.pfnDestroyRasterizerState || !functions.pfnSetRasterizerState) return E_NOINTERFACE;

    /* NULL API bindings select default state objects; they do not supply a
     * valid driver state. Keep the internal DDI objects outside COM ownership
     * so they neither appear in GetState nor keep their device alive. */
    D3D10_1_DDI_BLEND_DESC blend = {};
    for (UINT i = 0; i < ARRAYSIZE(blend.RenderTarget); ++i)
    {
        blend.RenderTarget[i].SrcBlend = blend.RenderTarget[i].SrcBlendAlpha = D3D10_DDI_BLEND_ONE;
        blend.RenderTarget[i].DestBlend = blend.RenderTarget[i].DestBlendAlpha = D3D10_DDI_BLEND_ZERO;
        blend.RenderTarget[i].BlendOp = blend.RenderTarget[i].BlendOpAlpha = D3D10_DDI_BLEND_OP_ADD;
        blend.RenderTarget[i].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    }
    D3D10DDI_HRTBLENDSTATE runtime_blend = {&default_blend};
    HRESULT hr = CreateNativeDefaultState(this, blend, default_blend, runtime_blend,
            functions.pfnCalcPrivateBlendStateSize, functions.pfnCreateBlendState);
    if (FAILED(hr)) return hr;

    D3D10_DDI_DEPTH_STENCIL_DESC depth = {};
    depth.DepthEnable = TRUE;
    depth.DepthWriteMask = D3D10_DDI_DEPTH_WRITE_MASK_ALL;
    depth.DepthFunc = D3D10_DDI_COMPARISON_LESS;
    depth.StencilReadMask = depth.StencilWriteMask = 0xff;
    depth.FrontFace.StencilFailOp = depth.FrontFace.StencilDepthFailOp = depth.FrontFace.StencilPassOp = D3D10_DDI_STENCIL_OP_KEEP;
    depth.FrontFace.StencilFunc = D3D10_DDI_COMPARISON_ALWAYS;
    depth.BackFace = depth.FrontFace;
    D3D10DDI_HRTDEPTHSTENCILSTATE runtime_depth = {&default_depth};
    hr = CreateNativeDefaultState(this, depth, default_depth, runtime_depth,
            functions.pfnCalcPrivateDepthStencilStateSize, functions.pfnCreateDepthStencilState);
    if (FAILED(hr)) return hr;

    D3D10_DDI_RASTERIZER_DESC rasterizer = {};
    rasterizer.FillMode = D3D10_DDI_FILL_SOLID;
    rasterizer.CullMode = D3D10_DDI_CULL_BACK;
    rasterizer.DepthClipEnable = TRUE;
    D3D10DDI_HRTRASTERIZERSTATE runtime_rasterizer = {&default_rasterizer};
    hr = CreateNativeDefaultState(this, rasterizer, default_rasterizer, runtime_rasterizer,
            functions.pfnCalcPrivateRasterizerStateSize, functions.pfnCreateRasterizerState);
    if (FAILED(hr) || !functions.pfnCalcPrivateSamplerSize || !functions.pfnCreateSampler
            || !functions.pfnDestroySampler) return hr;

    D3D11_SAMPLER_DESC sampler = {D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_CLAMP,
            D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP, 0.0f, 1, D3D11_COMPARISON_NEVER,
            {1.0f, 1.0f, 1.0f, 1.0f}, -FLT_MAX, FLT_MAX};
    NativeNormalizeSamplerDesc(&sampler);
    static_assert(sizeof(sampler) == sizeof(D3D10_DDI_SAMPLER_DESC), "Sampler descriptor ABI");
    D3D10DDI_HRTSAMPLER runtime_sampler = {&default_sampler};
    return CreateNativeDefaultState(this, *reinterpret_cast<const D3D10_DDI_SAMPLER_DESC *>(&sampler),
            default_sampler, runtime_sampler, functions.pfnCalcPrivateSamplerSize, functions.pfnCreateSampler);
}

static bool d3d11_umd_is_bridge_or_software(const WCHAR *path)
{
    const WCHAR *base = path;
    if (!path || !path[0])
        return true;
    for (const WCHAR *p = path; *p; ++p)
    {
        if (*p == L'\\' || *p == L'/')
            base = p + 1;
    }
    return !_wcsicmp(base, L"d3d12vk.dll")
            || !_wcsicmp(base, L"softgpud3d12.dll")
            || !_wcsicmp(base, L"d3d10warp.dll");
}

static bool d3d11_vk_manifest_is_bridge_or_software(const WCHAR *path)
{
    const WCHAR *base = path;
    if (!path || !path[0])
        return true;
    for (const WCHAR *p = path; *p; ++p)
    {
        if (*p == L'\\' || *p == L'/')
            base = p + 1;
    }
    return !_wcsicmp(base, L"lvp_icd.json")
            || !_wcsicmp(base, L"dzn_icd.json");
}

static bool d3d11_adapter_has_native_dx12_umd(D3DKMT_HANDLE km_adapter)
{
    D3DKMT_UMDFILENAMEINFO name = {};
    D3DKMT_QUERYADAPTERINFO query = {};
    name.Version = KMTUMDVERSION_DX12;
    query.hAdapter = km_adapter;
    query.Type = KMTQAITYPE_UMDRIVERNAME;
    query.pPrivateDriverData = &name;
    query.PrivateDriverDataSize = sizeof(name);
    if (D3DKMTQueryAdapterInfo(&query) < 0)
        return false;
    name.UmdFileName[MAX_PATH - 1] = 0;
    return !d3d11_umd_is_bridge_or_software(name.UmdFileName);
}

static bool d3d11_adapter_has_native_vulkan_icd(D3DKMT_HANDLE km_adapter)
{
    const WCHAR *value_name = L"VulkanDriverName";
    BOOL wow64 = FALSE;
    if (sizeof(void *) == sizeof(ULONG) && IsWow64Process(GetCurrentProcess(), &wow64) && wow64)
        value_name = L"VulkanDriverNameWow";

    static const UINT value_types[] = { REG_MULTI_SZ, REG_SZ };
    for (UINT ti = 0; ti < ARRAY_SIZE(value_types); ++ti)
    {
        SIZE_T buf_size = sizeof(D3DDDI_QUERYREGISTRY_INFO) + 1024 * sizeof(WCHAR);
        D3DDDI_QUERYREGISTRY_INFO *info = static_cast<D3DDDI_QUERYREGISTRY_INFO *>(
                HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, buf_size));
        if (!info)
            return false;

        info->QueryType = D3DDDI_QUERYREGISTRY_ADAPTERKEY;
        info->ValueType = value_types[ti];
        wcsncpy(info->ValueName, value_name, ARRAY_SIZE(info->ValueName) - 1);

        D3DKMT_QUERYADAPTERINFO query = {};
        query.hAdapter = km_adapter;
        query.Type = KMTQAITYPE_QUERYREGISTRY;
        query.pPrivateDriverData = info;
        query.PrivateDriverDataSize = static_cast<UINT>(buf_size);

        bool found = false;
        if (D3DKMTQueryAdapterInfo(&query) >= 0 &&
                info->Status == D3DDDI_QUERYREGISTRY_STATUS_SUCCESS &&
                info->OutputValueSize >= sizeof(WCHAR))
        {
            SIZE_T max_chars = (buf_size - FIELD_OFFSET(D3DDDI_QUERYREGISTRY_INFO, OutputString)) / sizeof(WCHAR);
            SIZE_T chars = info->OutputValueSize / sizeof(WCHAR);
            if (chars >= max_chars)
                chars = max_chars ? max_chars - 1 : 0;
            info->OutputString[chars] = 0;
            for (const WCHAR *p = info->OutputString; *p; p += wcslen(p) + 1)
            {
                if (!d3d11_vk_manifest_is_bridge_or_software(p))
                {
                    found = true;
                    break;
                }
                if (value_types[ti] == REG_SZ)
                    break;
            }
        }
        HeapFree(GetProcessHeap(), 0, info);
        if (found)
            return true;
    }
    return false;
}

static bool d3d11_find_open_adapter(HMODULE mod, PFND3D10DDI_OPENADAPTER *open_out, bool *open_10_2_out)
{
    PFND3D10DDI_OPENADAPTER fn = reinterpret_cast<PFND3D10DDI_OPENADAPTER>(
            GetProcAddress(mod, "OpenAdapter10_2"));
    if (fn)
    {
        *open_out = fn;
        *open_10_2_out = true;
        return true;
    }
    fn = reinterpret_cast<PFND3D10DDI_OPENADAPTER>(GetProcAddress(mod, "OpenAdapter10"));
    if (fn)
    {
        *open_out = fn;
        *open_10_2_out = false;
        return true;
    }
    return false;
}

static HMODULE d3d11_load_umd_module(const WCHAR *path, PFND3D10DDI_OPENADAPTER *open_out, bool *open_10_2_out)
{
    DWORD load_flags = 0;
    if ((path[0] == L'\\' && path[1] == L'\\')
            || (path[0] && path[1] == L':' && path[2] == L'\\'))
        load_flags = LOAD_WITH_ALTERED_SEARCH_PATH;
    HMODULE mod = LoadLibraryExW(path, NULL, load_flags);
    if (!mod)
        return NULL;
    if (!d3d11_find_open_adapter(mod, open_out, open_10_2_out))
    {
        FreeLibrary(mod);
        return NULL;
    }
    return mod;
}

static HRESULT d3d11_native_open_umd(D3DKMT_HANDLE km_adapter, bool software_render,
        HMODULE *umd_out, PFND3D10DDI_OPENADAPTER *open_out, bool *open_10_2_out,
        WCHAR umd_name_out[MAX_PATH])
{
    static const KMTUMDVERSION versions[] = {KMTUMDVERSION_DX11, KMTUMDVERSION_DX10};
    for (UINT i = 0; i < ARRAYSIZE(versions); ++i)
    {
        D3DKMT_UMDFILENAMEINFO name = {};
        name.Version = versions[i];
        D3DKMT_QUERYADAPTERINFO query = {};
        query.hAdapter = km_adapter;
        query.Type = KMTQAITYPE_UMDRIVERNAME;
        query.pPrivateDriverData = &name;
        query.PrivateDriverDataSize = sizeof(name);
        if (D3DKMTQueryAdapterInfo(&query) >= 0 && name.UmdFileName[0])
        {
            name.UmdFileName[MAX_PATH - 1] = 0;
            *umd_out = d3d11_load_umd_module(name.UmdFileName, open_out, open_10_2_out);
            if (*umd_out)
            {
                wcsncpy(umd_name_out, name.UmdFileName, MAX_PATH - 1);
                umd_name_out[MAX_PATH - 1] = 0;
                return S_OK;
            }
        }
    }

    if (software_render)
        return DXGI_ERROR_UNSUPPORTED;

    if (d3d11_adapter_has_native_dx12_umd(km_adapter))
    {
        *umd_out = d3d11_load_umd_module(L"d3d10d3d12.dll", open_out, open_10_2_out);
        if (*umd_out)
        {
            wcscpy(umd_name_out, L"d3d10d3d12.dll");
            return S_OK;
        }
    }

    if (d3d11_adapter_has_native_vulkan_icd(km_adapter))
    {
        *umd_out = d3d11_load_umd_module(L"d3d10zink.dll", open_out, open_10_2_out);
        if (*umd_out)
        {
            wcscpy(umd_name_out, L"d3d10zink.dll");
            return S_OK;
        }
    }

    return DXGI_ERROR_UNSUPPORTED;
}

HRESULT NativeDevice::Initialize(IDXGIAdapter *selected_adapter, UINT creation_flags,
        const D3D_FEATURE_LEVEL *levels, UINT count)
{
    DXGI_ADAPTER_DESC desc;
    HRESULT hr = selected_adapter->GetDesc(&desc);
    if (FAILED(hr)) return hr;
    adapter_luid = desc.AdapterLuid;
    HMODULE software_umd = NULL;
    if (HMODULE dxgi_mod = GetModuleHandleW(L"dxgi.dll"))
    {
        auto is_null_fn = reinterpret_cast<BOOL (WINAPI *)(IDXGIAdapter *)>(
                GetProcAddress(dxgi_mod, "RosDxgiIsNullAdapter"));
        if (is_null_fn && is_null_fn(selected_adapter))
        {
            null_render = true;
            software_render = true;
        }
        auto get_sw_fn = reinterpret_cast<HMODULE (WINAPI *)(IDXGIAdapter *)>(
                GetProcAddress(dxgi_mod, "RosDxgiGetSoftwareModule"));
        if (get_sw_fn)
        {
            software_umd = get_sw_fn(selected_adapter);
            if (software_umd) software_render = true;
        }
        if ((null_render || software_umd) && !adapter_luid.LowPart && !adapter_luid.HighPart)
        {
            IDXGIFactory4 *factory4 = NULL;
            IDXGIAdapter *warp_adapter = NULL;
            if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory4), reinterpret_cast<void **>(&factory4))))
            {
                if (SUCCEEDED(factory4->EnumWarpAdapter(__uuidof(IDXGIAdapter), reinterpret_cast<void **>(&warp_adapter))))
                {
                    DXGI_ADAPTER_DESC warp_desc = {};
                    if (SUCCEEDED(warp_adapter->GetDesc(&warp_desc)))
                        adapter_luid = warp_desc.AdapterLuid;
                    warp_adapter->Release();
                }
                factory4->Release();
            }
        }
    }
    if (!null_render && !software_umd)
        software_render = !!d3d11_native_adapter_is_software_render(selected_adapter);
    hr = NativeOpenRenderAdapter(&adapter_luid, &km_adapter);
    if (FAILED(hr)) return hr;
    if (!null_render && !software_umd
            && (adapter_luid.LowPart != desc.AdapterLuid.LowPart || adapter_luid.HighPart != desc.AdapterLuid.HighPart))
    {
        display_luid = desc.AdapterLuid;
        software_render = true;
    }
    PFND3D10DDI_OPENADAPTER open_adapter = NULL;
    bool open_10_2 = true;
    D3DKMT_UMDFILENAMEINFO name = {};
    if (software_umd)
    {
        if (!d3d11_find_open_adapter(software_umd, &open_adapter, &open_10_2))
            return DXGI_ERROR_UNSUPPORTED;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                reinterpret_cast<LPCWSTR>(open_adapter), &umd))
            return HRESULT_FROM_WIN32(GetLastError());
        GetModuleFileNameW(umd, name.UmdFileName, ARRAYSIZE(name.UmdFileName));
        name.UmdFileName[ARRAYSIZE(name.UmdFileName) - 1] = 0;
    }
    else if (FAILED(hr = d3d11_native_open_umd(km_adapter, software_render, &umd, &open_adapter,
            &open_10_2, name.UmdFileName)))
        return hr;
    typedef BOOL (APIENTRY *SupportsComposition)(D3D10DDI_HADAPTER);
    SupportsComposition supports_composition = NULL;
    if (composition_only)
    {
        supports_composition = reinterpret_cast<SupportsComposition>(GetProcAddress(umd, "RosD3D11SupportsComposition"));
        if (software_render || !supports_composition) return DXGI_ERROR_UNSUPPORTED;
    }
    adapter_callbacks.pfnQueryAdapterInfoCb = NativeQueryAdapter;
    adapter_callbacks.pfnQueryAdapterInfoCb2 = NativeQueryAdapter2;
    D3D10DDIARG_OPENADAPTER args = {};
    D3D10DDI_ADAPTERFUNCS adapter10_functions = {};
    args.hRTAdapter.handle = reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(km_adapter));
    args.pAdapterCallbacks = reinterpret_cast<const D3DDDI_ADAPTERCALLBACKS *>(&adapter_callbacks);
    UINT ddi10_interface = 0;
    UINT ddi10_version = 0;
    if (open_10_2)
    {
        args.Interface = NATIVE_WDDM20_INTERFACE;
        args.Version = NATIVE_WDDM20_BUILD << 16;
        args.pAdapterFuncs_2 = &adapter_functions;
        if (FAILED(hr = open_adapter(&args))) return hr;
    }
    else
    {
        /* OpenAdapter10-only drivers negotiate directly via Interface/Version.
         * Probe D3D10.1 first, then fall back to D3D10.0. */
        static const struct
        {
            UINT iface;
            UINT version;
            bool is_10_1;
        } legacy_probes[] = {
            { D3D10_1_DDI_INTERFACE_VERSION, D3D10_1_DDI_BUILD_VERSION << 16, true },
            { D3D10_0_DDI_INTERFACE_VERSION, D3D10_0_DDI_BUILD_VERSION << 16, false },
        };
        hr = DXGI_ERROR_UNSUPPORTED;
        for (UINT i = 0; i < ARRAYSIZE(legacy_probes); ++i)
        {
            ZeroMemory(&adapter10_functions, sizeof(adapter10_functions));
            args.hAdapter.pDrvPrivate = NULL;
            args.Interface = legacy_probes[i].iface;
            args.Version = legacy_probes[i].version;
            args.pAdapterFuncs = &adapter10_functions;
            hr = open_adapter(&args);
            if (SUCCEEDED(hr))
            {
                ddi10 = true;
                ddi10_1 = legacy_probes[i].is_10_1;
                ddi10_interface = legacy_probes[i].iface;
                ddi10_version = legacy_probes[i].version;
                break;
            }
        }
        if (FAILED(hr)) return hr;
        adapter_functions.pfnCalcPrivateDeviceSize = adapter10_functions.pfnCalcPrivateDeviceSize;
        adapter_functions.pfnCreateDevice = adapter10_functions.pfnCreateDevice;
        adapter_functions.pfnCloseAdapter = adapter10_functions.pfnCloseAdapter;
    }
    driver_adapter = args.hAdapter;
    if (!adapter_functions.pfnCalcPrivateDeviceSize || !adapter_functions.pfnCreateDevice
            || !adapter_functions.pfnCloseAdapter) return DXGI_ERROR_UNSUPPORTED;
    if (open_10_2)
    {
        if (!adapter_functions.pfnGetSupportedVersions || !adapter_functions.pfnGetCaps)
            return DXGI_ERROR_UNSUPPORTED;
        UINT versions_count = 0;
        if (FAILED(hr = adapter_functions.pfnGetSupportedVersions(driver_adapter, &versions_count, NULL))) return hr;
        if (!versions_count || versions_count > 4096) return E_FAIL;
        UINT64 *versions = static_cast<UINT64 *>(HeapAlloc(GetProcessHeap(), 0, versions_count * sizeof(*versions)));
        if (!versions) return E_OUTOFMEMORY;
        UINT capacity = versions_count;
        hr = adapter_functions.pfnGetSupportedVersions(driver_adapter, &versions_count, versions);
        bool supported = false, supported11_1 = false;
        UINT ddi10_rank = 0;
        if (SUCCEEDED(hr) && versions_count <= capacity)
            for (UINT i = 0; i < versions_count; ++i)
            {
                if (versions[i] == ((UINT64)D3D11_0_DDI_INTERFACE_VERSION << 32 | (UINT64)D3D11_0_DDI_BUILD_VERSION << 16)) supported = true;
                if (versions[i] == D3D11_1_DDI_SUPPORTED) supported11_1 = true;
                if (versions[i] == ((UINT64)NATIVE_WDDM20_INTERFACE << 32 | (UINT64)NATIVE_WDDM20_BUILD << 16))
                    wddm20 = true;
                UINT iface = static_cast<UINT>(versions[i] >> 32);
                UINT rank = 0;
                switch (iface)
                {
                    case D3D10_1_7_DDI_INTERFACE_VERSION: rank = 6; break;
                    case D3D10_1_x_DDI_INTERFACE_VERSION: rank = 5; break;
                    case D3D10_1_DDI_INTERFACE_VERSION:   rank = 4; break;
                    case D3D10_0_7_DDI_INTERFACE_VERSION: rank = 3; break;
                    case D3D10_0_x_DDI_INTERFACE_VERSION: rank = 2; break;
                    case D3D10_0_DDI_INTERFACE_VERSION:   rank = 1; break;
                    default: break;
                }
                if (rank > ddi10_rank)
                {
                    ddi10_rank = rank;
                    ddi10_interface = iface;
                    ddi10_version = static_cast<UINT>(versions[i]);
                }
            }
        HeapFree(GetProcessHeap(), 0, versions);
        if (!wddm20 && supported11_1) wddm20 = ddi11_1 = true;
        if (!supported && !wddm20)
        {
            if (!ddi10_rank) return DXGI_ERROR_UNSUPPORTED;
            ddi10 = true;
            ddi10_1 = ddi10_rank >= 4;
        }
    }

    D3D11DDI_3DPIPELINESUPPORT_CAPS pipeline = {};
    D3D10_2DDIARG_GETCAPS caps = {};
    if (adapter_functions.pfnGetCaps)
    {
        caps.Type = D3D11DDICAPS_3DPIPELINESUPPORT;
        caps.pData = &pipeline;
        caps.DataSize = sizeof(pipeline);
        hr = adapter_functions.pfnGetCaps(driver_adapter, &caps);
        if (FAILED(hr) && !ddi10) return hr;
        if (FAILED(hr)) pipeline.Caps = 0;
    }
    if (ddi10 && !pipeline.Caps)
    {
        pipeline.Caps = D3D11DDI_ENCODE_3DPIPELINESUPPORT_CAP(D3D11DDI_3DPIPELINELEVEL_10_0);
        if (ddi10_1)
            pipeline.Caps |= D3D11DDI_ENCODE_3DPIPELINESUPPORT_CAP(D3D11DDI_3DPIPELINELEVEL_10_1);
    }

    if (!ddi10 && adapter_functions.pfnGetCaps)
    {
        D3D11DDI_THREADING_CAPS threading = {};
        caps.Type = D3D11DDICAPS_THREADING;
        caps.pData = &threading;
        caps.DataSize = sizeof(threading);
        if (SUCCEEDED(adapter_functions.pfnGetCaps(driver_adapter, &caps)))
            threading_caps = threading.Caps;

        D3D11DDI_SHADER_CAPS shader = {};
        caps.Type = D3D11DDICAPS_SHADER;
        caps.pData = &shader;
        caps.DataSize = sizeof(shader);
        if (SUCCEEDED(adapter_functions.pfnGetCaps(driver_adapter, &caps)))
            shader_caps = shader.Caps;
    }

    if (wddm20)
    {
        QueryAdapterCaps(D3D11_1DDICAPS_D3D11_OPTIONS, &options_caps, sizeof(options_caps));
        QueryAdapterCaps(D3D11_1DDICAPS_ARCHITECTURE_INFO, &architecture_caps, sizeof(architecture_caps));
        QueryAdapterCaps(D3D11_1DDICAPS_SHADER_MIN_PRECISION_SUPPORT, &precision_caps, sizeof(precision_caps));
    }
    if (wddm20 && !ddi11_1)
    {
        QueryAdapterCaps(D3DWDDM1_3DDICAPS_D3D11_OPTIONS1, &options1_caps, sizeof(options1_caps));
        QueryAdapterCaps(D3DWDDM2_0DDICAPS_D3D11_OPTIONS2, &options2_caps, sizeof(options2_caps));
        QueryAdapterCaps(D3DWDDM2_0DDICAPS_D3D11_OPTIONS3, &options3_caps, sizeof(options3_caps));
        QueryAdapterCaps(D3DWDDM2_0DDICAPS_MEMORY_ARCHITECTURE, &memory_caps, sizeof(memory_caps));
        QueryAdapterCaps(D3DWDDM2_0DDICAPS_GPUVA_CAPS, &gpuva_caps, sizeof(gpuva_caps));
    }

    UINT pipeline_level = ~0u;
    for (UINT i = 0; i < count; ++i)
    {
        UINT level;
        switch (levels[i])
        {
            /* The D3D10 DDI has no level 9 pipeline, so level 9 runs on the 10.0 one. */
            case D3D_FEATURE_LEVEL_9_1:
            case D3D_FEATURE_LEVEL_9_2:
            case D3D_FEATURE_LEVEL_9_3:
            case D3D_FEATURE_LEVEL_10_0: level = D3D11DDI_3DPIPELINELEVEL_10_0; break;
            case D3D_FEATURE_LEVEL_10_1: level = D3D11DDI_3DPIPELINELEVEL_10_1; break;
            case D3D_FEATURE_LEVEL_11_0: level = D3D11DDI_3DPIPELINELEVEL_11_0; break;
            case D3D_FEATURE_LEVEL_11_1: level = D3D11_1DDI_3DPIPELINELEVEL_11_1; break;
            case D3D_FEATURE_LEVEL_12_0: level = D3DWDDM2_0DDI_3DPIPELINELEVEL_12_0; break;
            case D3D_FEATURE_LEVEL_12_1: level = D3DWDDM2_0DDI_3DPIPELINELEVEL_12_1; break;
            default: continue;
        }
        if (ddi10 && level > (ddi10_1 ? D3D11DDI_3DPIPELINELEVEL_10_1 : D3D11DDI_3DPIPELINELEVEL_10_0)) continue;
        if (level > D3D11DDI_3DPIPELINELEVEL_11_0 && !wddm20) continue;
        if (level > D3D11_1DDI_3DPIPELINELEVEL_11_1 && ddi11_1) continue;
        if (!(pipeline.Caps & D3D11DDI_ENCODE_3DPIPELINESUPPORT_CAP(level))) continue;
        feature_level = levels[i];
        pipeline_level = level;
        break;
    }
    if (composition_only)
    {
        if (!wddm20 || ddi11_1 || pipeline.Caps || !supports_composition(driver_adapter))
            return DXGI_ERROR_UNSUPPORTED;
        /* Use SM4 validation and DDI encoding internally, without advertising a public feature level. */
        feature_level = D3D_FEATURE_LEVEL_10_0;
        pipeline_level = D3D11DDI_3DPIPELINELEVEL_10_0;
    }
    if (pipeline_level == ~0u) return DXGI_ERROR_UNSUPPORTED;

    D3DKMT_CREATEDEVICE create = {};
    create.hAdapter = km_adapter;
    if (FAILED(hr = StatusToHresult(D3DKMTCreateDevice(&create)))) return hr;
    km_device = create.hDevice;
    WatchRemoval();
    runtime = LoadLibraryW(L"d3dumdrt.dll");
    if (!runtime) return HRESULT_FROM_WIN32(GetLastError());
    typedef HRESULT (WINAPI *CreateCallbacks)(D3DKMT_HANDLE, D3DKMT_HANDLE, D3DDDI_DEVICECALLBACKS *, HANDLE *);
    CreateCallbacks create_callbacks = reinterpret_cast<CreateCallbacks>(GetProcAddress(runtime, "D3DUmdRtCreateDeviceCallbacks"));
    destroy_callbacks = reinterpret_cast<HRESULT (WINAPI *)(HANDLE)>(GetProcAddress(runtime, "D3DUmdRtDestroyDeviceCallbacks"));
    register_resource = reinterpret_cast<decltype(register_resource)>(GetProcAddress(runtime, "D3DUmdRtRegisterResource"));
    get_resource_handles = reinterpret_cast<decltype(get_resource_handles)>(GetProcAddress(runtime, "D3DUmdRtGetResourceHandles"));
    get_single_allocation = reinterpret_cast<decltype(get_single_allocation)>(GetProcAddress(runtime, "D3DUmdRtGetSingleResourceAllocation"));
    adopt_resource = reinterpret_cast<decltype(adopt_resource)>(GetProcAddress(runtime, "D3DUmdRtAdoptResource"));
    release_resource = reinterpret_cast<decltype(release_resource)>(GetProcAddress(runtime, "D3DUmdRtReleaseResource"));
    rotate_resources = reinterpret_cast<decltype(rotate_resources)>(GetProcAddress(runtime, "D3DUmdRtRotateResourceIdentities"));
    enqueue_event = reinterpret_cast<decltype(enqueue_event)>(GetProcAddress(runtime, "D3DUmdRtEnqueueSetEvent"));
    signal_fence = reinterpret_cast<decltype(signal_fence)>(GetProcAddress(runtime, "D3DUmdRtSignalFence"));
    wait_fence = reinterpret_cast<decltype(wait_fence)>(GetProcAddress(runtime, "D3DUmdRtWaitFence"));
    open_sync_from_nt_handle = reinterpret_cast<decltype(open_sync_from_nt_handle)>(
            GetProcAddress(runtime, "D3DUmdRtOpenSyncObjectFromNtHandle"));
    set_context_priority = reinterpret_cast<decltype(set_context_priority)>(
            GetProcAddress(runtime, "D3DUmdRtSetContextSchedulingPriority"));
    if (!create_callbacks || !destroy_callbacks || !register_resource || !get_resource_handles
            || !adopt_resource || !release_resource) return E_NOINTERFACE;
    /* D3D10/11 AllocateCb uses D3DDDI_ALLOCATIONINFO; pAllocationInfo2 is
     * reserved in this callback contract. Neither a WDDM 2.x kernel driver
     * nor GPU virtual-address support changes the UMD's allocation stride.
     * Selecting INFO2 from those capabilities reads past the driver's array. */
    if (FAILED(hr = create_callbacks(km_adapter, km_device, &kernel_callbacks, &runtime_device))) return hr;

    D3D10DDIARG_CALCPRIVATEDEVICESIZE size_args = {};
    size_args.Interface = ddi10 ? ddi10_interface
            : ddi11_1 ? D3D11_1_DDI_INTERFACE_VERSION
            : wddm20 ? NATIVE_WDDM20_INTERFACE : D3D11_0_DDI_INTERFACE_VERSION;
    size_args.Version = ddi10 ? ddi10_version
            : ((ddi11_1 ? D3D11_1_DDI_BUILD_VERSION : wddm20 ? NATIVE_WDDM20_BUILD : D3D11_0_DDI_BUILD_VERSION) << 16);
    const bool win7_device_flags = !ddi10 || ddi10_interface == D3D10_0_7_DDI_INTERFACE_VERSION
            || ddi10_interface == D3D10_1_7_DDI_INTERFACE_VERSION;
    if (!ddi10)
    {
        size_args.Flags = ((pipeline_level << D3D11DDI_CREATEDEVICE_FLAG_3DPIPELINESUPPORT_SHIFT)
                & D3D11DDI_CREATEDEVICE_FLAG_3DPIPELINESUPPORT_MASK)
                | ((pipeline_level << D3D11DDI_CREATEDEVICE_FLAG_3DPIPELINESUPPORT_SHIFT2)
                & D3D11DDI_CREATEDEVICE_FLAG_3DPIPELINESUPPORT_MASK2);
    }
    if (win7_device_flags && (creation_flags & D3D11_CREATE_DEVICE_SINGLETHREADED))
        size_args.Flags |= D3D11DDI_CREATEDEVICE_FLAG_SINGLETHREADED;
    SIZE_T private_size = adapter_functions.pfnCalcPrivateDeviceSize(driver_adapter, &size_args);
    if (!private_size) return E_FAIL;
    SIZE_T prefix_size = (wddm20 || ddi10) ? sizeof(NativeWddm20DeviceHeader) : 0;
    if (private_size > MAXULONG_PTR - prefix_size) return E_OUTOFMEMORY;
    driver_device_storage = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, private_size + prefix_size);
    if (!driver_device_storage) return E_OUTOFMEMORY;
    driver_device.pDrvPrivate = static_cast<BYTE *>(driver_device_storage) + prefix_size;
    if (wddm20 || ddi10)
        static_cast<NativeWddm20DeviceHeader *>(driver_device_storage)->device = this;
    if (wddm20)
        NativeWddm20InitializeCallbacks(this);
    NativeInitializeCoreLayerCallbacks(core_callbacks);
    dxgi_callbacks.pfnPresentCb = NativePresent;
    D3D10DDIARG_CREATEDEVICE create_args = {};
    create_args.hRTDevice.handle = runtime_device;
    create_args.Interface = size_args.Interface;
    create_args.Version = size_args.Version;
    create_args.Flags = size_args.Flags;
    create_args.pKTCallbacks = &kernel_callbacks;
    if (ddi10)
    {
        if (ddi10_1) create_args.p10_1DeviceFuncs = &ddi10_1_functions;
        else create_args.pDeviceFuncs = &ddi10_functions;
    }
    else
    {
        create_args.p11DeviceFuncs = ddi11_1 ? reinterpret_cast<D3D11DDI_DEVICEFUNCS *>(&ddi11_1_functions)
                : wddm20 ? reinterpret_cast<D3D11DDI_DEVICEFUNCS *>(&wddm20_functions) : &functions;
    }
    create_args.hDrvDevice = driver_device;
    create_args.hRTCoreLayer.handle = this;
    if (ddi10)
        create_args.pUMCallbacks = reinterpret_cast<const D3D10DDI_CORELAYER_DEVICECALLBACKS *>(&core_callbacks);
    else
        create_args.p11UMCallbacks = wddm20 && !ddi11_1 ? reinterpret_cast<D3D11DDI_CORELAYER_DEVICECALLBACKS *>(&wddm20_callbacks) : &core_callbacks;
    create_args.DXGIBaseDDI.pDXGIBaseCallbacks = &dxgi_callbacks;
    if (ddi10)
        create_args.DXGIBaseDDI.pDXGIDDIBaseFunctions = reinterpret_cast<DXGI_DDI_BASE_FUNCTIONS *>(&dxgi_functions);
    else
        create_args.DXGIBaseDDI.pDXGIDDIBaseFunctions2 = wddm20 ? reinterpret_cast<DXGI1_1_DDI_BASE_FUNCTIONS *>(&wddm20_dxgi) : &dxgi_functions;
    if (wddm20) create_args.ppfnRetrieveSubObject = &retrieve_subobject;
    if (FAILED(hr = adapter_functions.pfnCreateDevice(driver_adapter, &create_args)))
    {
        WARN("Native UMD failed to create a DDI %#x device, hr %#lx.\n", size_args.Interface, hr);
        return hr;
    }
    driver_created = true;
    if (ddi10) NativeDdi10InstallFunctions(this);
    if (ddi11_1) NativeDdi11_1BridgeFunctions(this);
    if (wddm20) NativeWddm20InstallFunctions(this);
    if (ddi11_1) NativeDdi11_1InstallViewFunctions(this);
    if (composition_only && (!functions.pfnDraw || !wddm20_functions.pfnCreateVertexShader
            || !wddm20_functions.pfnCreatePixelShader || !functions.pfnCalcPrivateOpenedResourceSize
            || !functions.pfnOpenResource || !dxgi_functions.pfnPresent)) return DXGI_ERROR_UNSUPPORTED;
    RetrieveVideoFunctions();
    if (!functions.pfnDestroyDevice || !functions.pfnCalcPrivateResourceSize
            || !functions.pfnCreateResource || !functions.pfnDestroyResource
            || !functions.pfnCalcPrivateRenderTargetViewSize || !functions.pfnCreateRenderTargetView
            || !functions.pfnDestroyRenderTargetView || !functions.pfnClearRenderTargetView
            || !functions.pfnResourceCopy || !functions.pfnStagingResourceMap
            || !functions.pfnStagingResourceUnmap || !functions.pfnFlush) return E_NOINTERFACE;
    if (FAILED(hr = InitializeDefaultStates())) return hr;
    context = new NativeContext(this);
    if (!context) return E_OUTOFMEMORY;
    context->OMSetBlendState(NULL, NULL, ~0u);
    context->OMSetDepthStencilState(NULL, 0);
    context->RSSetState(NULL);
    ID3D11SamplerState *default_samplers[16] = {};
    for (UINT stage = 0; stage < 6; ++stage) context->SetSamplers(stage, 0, ARRAYSIZE(default_samplers), default_samplers);
    HoldDefaultStates();
    adapter = selected_adapter;
    adapter->AddRef();
    flags = creation_flags;
    d3d10_flags = creation_flags;
    d3d10_feature_level = feature_level > D3D_FEATURE_LEVEL_10_1 ? D3D_FEATURE_LEVEL_10_1 : feature_level;
    initialized = true;
    TRACE("Native UMD %s created D3D11 device %p, feature level %#x.\n", debugstr_w(name.UmdFileName), this, GetFeatureLevel());
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateSurface(const DXGI_SURFACE_DESC *desc, UINT count, DXGI_USAGE usage,
        const DXGI_SHARED_RESOURCE *shared, IDXGISurface **out)
{
    if (!desc || !count || !out) return E_INVALIDARG;
    if (shared) FIXME("Shared surface resources are not supported.\n");
    D3D11_TEXTURE2D_DESC texture_desc = {};
    texture_desc.Width = desc->Width;
    texture_desc.Height = desc->Height;
    texture_desc.MipLevels = 1;
    texture_desc.ArraySize = 1;
    texture_desc.Format = desc->Format;
    texture_desc.SampleDesc = desc->SampleDesc;
    texture_desc.Usage = D3D11_USAGE_DEFAULT;
    if (usage & DXGI_USAGE_SHADER_INPUT) texture_desc.BindFlags |= D3D11_BIND_SHADER_RESOURCE;
    if (usage & DXGI_USAGE_RENDER_TARGET_OUTPUT) texture_desc.BindFlags |= D3D11_BIND_RENDER_TARGET;
    if (usage & DXGI_USAGE_UNORDERED_ACCESS) texture_desc.BindFlags |= D3D11_BIND_UNORDERED_ACCESS;
    for (UINT i = 0; i < count; ++i)
    {
        ID3D11Texture2D *texture = NULL;
        HRESULT hr = CreateTexture2D(&texture_desc, NULL, &texture);
        if (SUCCEEDED(hr))
        {
            hr = texture->QueryInterface(IID_IDXGISurface, reinterpret_cast<void **>(&out[i]));
            texture->Release();
        }
        if (FAILED(hr))
        {
            while (i--) { out[i]->Release(); out[i] = NULL; }
            return hr;
        }
    }
    return S_OK;
}

extern "C" void d3d11_native_on12_free(IUnknown *on12);

static SRWLOCK native_present_lock = SRWLOCK_INIT;
static CONDITION_VARIABLE native_present_answered = CONDITION_VARIABLE_INIT;
static NativeDevice *native_present_devices;

void NativeDevice::AcceptAnswers()
{
    AcquireSRWLockExclusive(&native_present_lock);
    next_presenting = native_present_devices;
    native_present_devices = this;
    ReleaseSRWLockExclusive(&native_present_lock);
}

void NativeDevice::RefuseAnswers()
{
    AcquireSRWLockExclusive(&native_present_lock);
    assert(!pending_present);
    assert(!unanswered);
    NativeDevice **link = &native_present_devices;
    while (*link != this) link = &(*link)->next_presenting;
    *link = next_presenting;
    ReleaseSRWLockExclusive(&native_present_lock);
}

NativeDevice::~NativeDevice()
{
    clearing = true;
    NativeD3D10DestroyDevice(d3d10);
    d3d10 = NULL;
    if (on12) d3d11_native_on12_free(on12);
    on12 = NULL;
    if (context) delete context;
    context = NULL;
    /* Unbind internal defaults before destroying them. There is no later draw
     * on this device, so a null DDI state is only used during teardown. */
    if (default_blend.pDrvPrivate)
    {
        D3D10DDI_HBLENDSTATE empty = {};
        const FLOAT factors[4] = {1, 1, 1, 1};
        functions.pfnSetBlendState(driver_device, empty, factors, ~0u);
        functions.pfnDestroyBlendState(driver_device, default_blend);
        HeapFree(GetProcessHeap(), 0, default_blend.pDrvPrivate);
    }
    if (default_depth.pDrvPrivate)
    {
        D3D10DDI_HDEPTHSTENCILSTATE empty = {};
        functions.pfnSetDepthStencilState(driver_device, empty, 0);
        functions.pfnDestroyDepthStencilState(driver_device, default_depth);
        HeapFree(GetProcessHeap(), 0, default_depth.pDrvPrivate);
    }
    if (default_rasterizer.pDrvPrivate)
    {
        D3D10DDI_HRASTERIZERSTATE empty = {};
        functions.pfnSetRasterizerState(driver_device, empty);
        functions.pfnDestroyRasterizerState(driver_device, default_rasterizer);
        HeapFree(GetProcessHeap(), 0, default_rasterizer.pDrvPrivate);
    }
    if (default_sampler.pDrvPrivate)
    {
        const D3D10DDI_HSAMPLER empty[D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT] = {};
        const PFND3D10DDI_SETSAMPLERS set[] = {functions.pfnVsSetSamplers, functions.pfnPsSetSamplers,
                functions.pfnGsSetSamplers, functions.pfnHsSetSamplers, functions.pfnDsSetSamplers,
                functions.pfnCsSetSamplers};
        for (UINT stage = 0; stage < ARRAYSIZE(set); ++stage)
            if (set[stage]) set[stage](driver_device, 0, ARRAYSIZE(empty), empty);
        functions.pfnDestroySampler(driver_device, default_sampler);
        HeapFree(GetProcessHeap(), 0, default_sampler.pDrvPrivate);
    }
    if (driver_created && functions.pfnDestroyDevice) functions.pfnDestroyDevice(driver_device);
    RefuseAnswers();
    if (runtime_device && destroy_callbacks)
    {
        HRESULT hr = destroy_callbacks(runtime_device);
        if (FAILED(hr)) ERR("Native UMD retained runtime objects at device teardown: %#lx.\n", hr);
    }
    HeapFree(GetProcessHeap(), 0, driver_device_storage);
    if (removal_fence)
    {
        D3DKMT_DESTROYSYNCHRONIZATIONOBJECT args = {removal_fence};
        D3DKMTDestroySynchronizationObject(&args);
    }
    if (km_device)
    {
        D3DKMT_DESTROYDEVICE args = {};
        args.hDevice = km_device;
        D3DKMTDestroyDevice(&args);
    }
    if (driver_adapter.pDrvPrivate && adapter_functions.pfnCloseAdapter) adapter_functions.pfnCloseAdapter(driver_adapter);
    if (km_adapter)
    {
        D3DKMT_CLOSEADAPTER args = {};
        args.hAdapter = km_adapter;
        D3DKMTCloseAdapter(&args);
    }
    if (umd) FreeLibrary(umd);
    if (runtime) FreeLibrary(runtime);
    if (adapter) adapter->Release();
    DeleteCriticalSection(&lock);
}

static const GUID NativeDevicePrivateGuid =
    { 0x3d0c8f6a, 0x91e4, 0x4b57, { 0x8c, 0x2d, 0x7e, 0x15, 0xa9, 0x40, 0x6b, 0xd3 } };

HRESULT STDMETHODCALLTYPE NativeDevice::QueryInterface(REFIID iid, void **out)
{
    if (!out) return E_INVALIDARG;
    *out = NULL;
    if (IsEqualGUID(iid, IID_IUnknown) || IsEqualGUID(iid, IID_ID3D11Device))
        *out = static_cast<ID3D11Device *>(this);
    else if (IsEqualGUID(iid, IID_ID3D11Device1) || IsEqualGUID(iid, IID_ID3D11Device2)
            || IsEqualGUID(iid, IID_ID3D11Device3) || IsEqualGUID(iid, IID_ID3D11Device4)
            || IsEqualGUID(iid, IID_ID3D11Device5))
        *out = static_cast<ID3D11Device5 *>(this);
    else if (IsEqualGUID(iid, IID_IDXGIObject) || IsEqualGUID(iid, IID_IDXGIDevice)
            || IsEqualGUID(iid, IID_IDXGIDevice1) || IsEqualGUID(iid, IID_IDXGIDevice2)
            || IsEqualGUID(iid, IID_IDXGIDevice3) || IsEqualGUID(iid, IID_IDXGIDevice4))
        *out = static_cast<IDXGIDevice4 *>(this);
    else if (IsEqualGUID(iid, IID_IWineDXGISwapChainFactory))
        *out = static_cast<IWineDXGISwapChainFactory *>(this);
    else if (IsEqualGUID(iid, IID_ID3D11Multithread))
        *out = static_cast<ID3D11Multithread *>(this);
    else if (IsEqualGUID(iid, IID_ILiberNTGuardedDevice))
        *out = static_cast<ILiberNTGuardedDevice *>(this);
    else if (video && !on12 && (IsEqualGUID(iid, IID_ID3D11VideoDevice) || IsEqualGUID(iid, IID_ID3D11VideoDevice1)
            || IsEqualGUID(iid, IID_ID3D11VideoDevice2)))
        *out = static_cast<ID3D11VideoDevice2 *>(this);
    else if (on12 && (IsEqualGUID(iid, IID_ID3D11On12Device) || IsEqualGUID(iid, IID_ID3D11On12Device1)
            || IsEqualGUID(iid, IID_ID3D11On12Device2)))
        *out = on12;
    else if (IsEqualGUID(iid, NativeDevicePrivateGuid))
        *out = static_cast<ID3D11Device *>(this);
    else if (d3d10_exposed && (IsEqualGUID(iid, IID_ID3D10Device) || IsEqualGUID(iid, IID_ID3D10Device1)
            || IsEqualGUID(iid, IID_ID3D10Multithread)))
        *out = NativeD3D10DeviceInterface(this, iid);
    if (!*out) return E_NOINTERFACE;
    AddRef();
    return S_OK;
}

template<class Interface> static void NativeDropDefault(Interface *&state);
template<class Interface> static void NativeHoldDefault(Interface *&slot, Interface *created);
static void NativeDropFence(NativeFence *fence);

void NativeDevice::MaybeDestroy()
{
    NativeLock guard(this);
    if (references || (context && context->references) || clearing) return;
    clearing = true;
    if (context)
    {
        NativeStateBypass(context)->ClearState();
        context->ReleaseContextState();
    }
    clearing = false;
    NativeDropDefault(default_blend_state);
    NativeDropDefault(default_depth_stencil_state);
    NativeDropDefault(default_rasterizer_state);
    NativeDropDefault(guard_rasterizer_state);
    NativeDropDefault(default_sampler_state);
    if (on12_fence)
    {
        NativeFence *fence = on12_fence;
        on12_fence = NULL;
        NativeDropFence(fence);
    }
    clearing = true;
    ReclaimRetired(true);
    clearing = false;
}

/* The driver may finish the work that uses an object before it destroys it. While that work waits for a fence, the
 * calling thread would wait with it, so the object is kept until the fence is reached. */
bool NativeDevice::Retire(NativeRetired *object)
{
    DropReachedHolds(false);
    if (!holds) return false;
    if (object->retired) return true;
    object->retired = true;
    object->next_retired = NULL;
    if (retired_last) retired_last->next_retired = object;
    else retired_first = object;
    retired_last = object;
    return true;
}

void NativeDevice::ReclaimRetired(bool all)
{
    UINT reclaimed = 0;

    Retain();
    {
        NativeLock guard(this);
        DropReachedHolds(all);
        while (!holds && retired_first)
        {
            NativeRetired *object = retired_first;
            retired_first = object->next_retired;
            if (!retired_first) retired_last = NULL;
            object->retired = false;
            if (object->Reclaim()) ++reclaimed;
        }
    }
    while (reclaimed--) ChildRelease();
    Drop();
}

ULONG STDMETHODCALLTYPE NativeDevice::Release()
{
    ULONG count = InterlockedDecrement(&references);
    MaybeDestroy();
    Drop();
    return count;
}

HRESULT STDMETHODCALLTYPE NativeContext::QueryInterface(REFIID iid, void **out)
{
    if (!out) return E_INVALIDARG;
    *out = NULL;
    if (IsEqualGUID(iid, IID_IUnknown) || IsEqualGUID(iid, IID_ID3D11DeviceChild)
            || IsEqualGUID(iid, IID_ID3D11DeviceContext))
        *out = static_cast<ID3D11DeviceContext *>(this);
    else if (IsEqualGUID(iid, IID_ID3D11DeviceContext1) || IsEqualGUID(iid, IID_ID3D11DeviceContext2)
            || IsEqualGUID(iid, IID_ID3D11DeviceContext3) || IsEqualGUID(iid, IID_ID3D11DeviceContext4))
        *out = static_cast<ID3D11DeviceContext4 *>(this);
    else if (IsEqualGUID(iid, IID_ID3D11Multithread) && !deferred)
        *out = static_cast<ID3D11Multithread *>(this);
    else if (IsEqualGUID(iid, IID_ID3DUserDefinedAnnotation))
        *out = static_cast<ID3DUserDefinedAnnotation *>(&annotation);
    else if (!deferred && (IsEqualGUID(iid, IID_ID3D11VideoContext) || IsEqualGUID(iid, IID_ID3D11VideoContext1)
            || IsEqualGUID(iid, IID_ID3D11VideoContext2) || IsEqualGUID(iid, IID_ID3D11VideoContext3)))
        *out = static_cast<ID3D11VideoContext3 *>(this);
    else return E_NOINTERFACE;
    AddRef();
    return S_OK;
}

ULONG STDMETHODCALLTYPE NativeContext::AddRef()
{
    NativeLock guard(device);
    ULONG count = InterlockedIncrement(&references);
    /* The device owns the immediate context's storage. External context
     * references collectively retain one public device reference. */
    if (count == 1) device->AddRef();
    return count;
}

ULONG STDMETHODCALLTYPE NativeContext::Release()
{
    NativeDevice *owner = device;
    ULONG count;
    {
        NativeLock guard(owner);
        count = InterlockedDecrement(&references);
    }
    /* Releasing the last device reference can also delete this context and
     * its lock, so do it after the lock guard has gone out of scope. */
    if (!count)
    {
        if (deferred) delete this;
        owner->Release();
    }
    return count;
}

HRESULT STDMETHODCALLTYPE NativeDevice::GetPrivateData(REFGUID guid, UINT *size, void *data) { NativeLock guard(this); return private_data.Get(guid, size, data); }
HRESULT STDMETHODCALLTYPE NativeDevice::SetPrivateData(REFGUID guid, UINT size, const void *data) { NativeLock guard(this); return private_data.Set(guid, size, data, NULL); }
HRESULT STDMETHODCALLTYPE NativeDevice::SetPrivateDataInterface(REFGUID guid, const IUnknown *object) { NativeLock guard(this); return private_data.Set(guid, sizeof(object), &object, const_cast<IUnknown *>(object)); }
D3D_FEATURE_LEVEL STDMETHODCALLTYPE NativeDevice::GetFeatureLevel()
{
    return composition_only ? static_cast<D3D_FEATURE_LEVEL>(0) : feature_level;
}
UINT STDMETHODCALLTYPE NativeDevice::GetCreationFlags() { return flags; }
/* The kernel signals the monitored fences of a lost device to the maximum value, so one read tells whether it is gone. */
void NativeDevice::WatchRemoval()
{
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 create = {};
    create.hDevice = km_device;
    create.Info.Type = D3DDDI_MONITORED_FENCE;
    create.Info.Flags.NoGPUAccess = 1;
    if (FAILED(StatusToHresult(D3DKMTCreateSynchronizationObject2(&create)))) return;
    removal_fence = create.hSyncObject;
    removal_value = static_cast<const volatile UINT64 *>(create.Info.MonitoredFence.FenceValueCPUVirtualAddress);
}

bool NativeDevice::Lost(bool pending)
{
    if (FAILED(removed.Reason())) return true;
    /* An adapter without monitored fences is asked only while the caller has to wait. */
    if (removal_value ? *removal_value != ~0ull : !pending) return false;
    GetDeviceRemovedReason();
    return FAILED(removed.Reason());
}

HRESULT STDMETHODCALLTYPE NativeDevice::GetDeviceRemovedReason()
{
    NativeLock guard(this);
    if (FAILED(removed.Reason())) return removed.Reason();

    D3DKMT_GETDEVICESTATE state = {};
    state.hDevice = km_device;
    state.StateType = D3DKMT_DEVICESTATE_EXECUTION;
    NTSTATUS status = D3DKMTGetDeviceState(&state);
    if (status == STATUS_DEVICE_REMOVED)
    {
        removed.Set(DXGI_ERROR_DEVICE_REMOVED);
        return removed.Reason();
    }
    if (status == STATUS_GRAPHICS_ADAPTER_WAS_RESET)
    {
        removed.Set(DXGI_ERROR_DEVICE_RESET);
        return removed.Reason();
    }
    if (status == STATUS_GRAPHICS_GPU_EXCEPTION_ON_DEVICE)
    {
        removed.Set(DXGI_ERROR_DRIVER_INTERNAL_ERROR);
        return removed.Reason();
    }
    /* A failed query does not establish removal, and must not become a
     * cached success or prevent a later successful state query. */
    if (status != STATUS_SUCCESS)
        return status < 0 ? StatusToHresult(status) : E_UNEXPECTED;

    switch (state.ExecutionState)
    {
        case D3DKMT_DEVICEEXECUTION_ACTIVE:
            return S_OK;
        case D3DKMT_DEVICEEXECUTION_RESET:
            removed.Set(DXGI_ERROR_DEVICE_RESET);
            break;
        case D3DKMT_DEVICEEXECUTION_HUNG:
            removed.Set(DXGI_ERROR_DEVICE_HUNG);
            break;
        case D3DKMT_DEVICEEXECUTION_STOPPED:
            removed.Set(DXGI_ERROR_DEVICE_REMOVED);
            break;
        case D3DKMT_DEVICEEXECUTION_ERROR_OUTOFMEMORY:
        case D3DKMT_DEVICEEXECUTION_ERROR_DMAFAULT:
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_0)
        case D3DKMT_DEVICEEXECUTION_ERROR_DMAPAGEFAULT:
#endif
        default:
            removed.Set(DXGI_ERROR_DRIVER_INTERNAL_ERROR);
            break;
    }
    return removed.Reason();
}
void STDMETHODCALLTYPE NativeDevice::GetImmediateContext(ID3D11DeviceContext **out) { if (out) { *out = context; context->AddRef(); } }
void STDMETHODCALLTYPE NativeDevice::GetImmediateContext1(ID3D11DeviceContext1 **out) { if (out) { *out = context; context->AddRef(); } }
HRESULT STDMETHODCALLTYPE NativeDevice::CreateDeferredContext1(UINT flags, ID3D11DeviceContext1 **out)
{
    if (out) *out = NULL;
    ID3D11DeviceContext *base = NULL;
    HRESULT hr = CreateDeferredContext(flags, out ? &base : NULL);
    if (SUCCEEDED(hr) && out)
    {
        hr = base->QueryInterface(IID_ID3D11DeviceContext1, reinterpret_cast<void **>(out));
        base->Release();
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE NativeDevice::OpenSharedResource1(HANDLE shared, REFIID iid, void **out)
{
    if (!out) return E_INVALIDARG;
    *out = NULL;
    if (!shared) return E_INVALIDARG;
    return OpenSharedTexture(shared, 0, iid, out);
}

HRESULT STDMETHODCALLTYPE NativeDevice::OpenSharedResourceByName(LPCWSTR name, DWORD access, REFIID iid, void **out)
{
    OBJECT_ATTRIBUTES object;
    UNICODE_STRING object_name;
    if (!out) return E_INVALIDARG;
    *out = NULL;
    if (!name) return E_INVALIDARG;
    NativeSharedObjectAttributes(&object, &object_name, NULL, name);
    D3DKMT_OPENNTHANDLEFROMNAME open = {};
    open.dwDesiredAccess = access;
    open.pObjAttrib = &object;
    NTSTATUS status = D3DKMTOpenNtHandleFromName(&open);
    if (status == STATUS_OBJECT_NAME_NOT_FOUND) return E_INVALIDARG;
    HRESULT hr = StatusToHresult(status);
    if (FAILED(hr)) return hr;
    hr = OpenSharedTexture(open.hNtHandle, 0, iid, out);
    CloseHandle(open.hNtHandle);
    return hr;
}
HRESULT STDMETHODCALLTYPE NativeDevice::SetExceptionMode(UINT mode) { if (mode & ~D3D11_RAISE_FLAG_DRIVER_INTERNAL_ERROR) return E_INVALIDARG; exception_mode = mode; return S_OK; }
UINT STDMETHODCALLTYPE NativeDevice::GetExceptionMode() { return exception_mode; }
HRESULT STDMETHODCALLTYPE NativeDevice::SetGPUThreadPriority(INT priority)
{
    if (!set_context_priority) return E_NOTIMPL;
    NativeLock guard(this);
    HRESULT hr = set_context_priority(runtime_device, priority);
    if (SUCCEEDED(hr) && (priority < 0 || !(priority & D3DKMT_SETCONTEXTSCHEDULINGPRIORITY_ABSOLUTE)))
        gpu_thread_priority = priority;
    return hr;
}
HRESULT STDMETHODCALLTYPE NativeDevice::GetGPUThreadPriority(INT *out)
{
    if (!out) return E_INVALIDARG;
    *out = gpu_thread_priority;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeDevice::SetMaximumFrameLatency(UINT latency)
{
    if (latency > 16) return DXGI_ERROR_INVALID_CALL;
    NativeLock guard(this);
    D3DKMT_SETQUEUEDLIMIT limit = {};
    limit.hDevice = km_device;
    limit.Type = D3DKMT_SET_QUEUEDLIMIT_PRESENT;
    limit.QueuedPresentLimit = latency;
    HRESULT hr = StatusToHresult(D3DKMTSetQueuedLimit(&limit));
    if (SUCCEEDED(hr)) maximum_frame_latency = latency;
    return hr;
}

HRESULT STDMETHODCALLTYPE NativeDevice::GetMaximumFrameLatency(UINT *latency)
{
    if (!latency) return DXGI_ERROR_INVALID_CALL;
    NativeLock guard(this);
    *latency = maximum_frame_latency;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeDevice::EnqueueSetEvent(HANDLE event)
{
    if (!event) return E_INVALIDARG;
    NativeLock guard(this);
    if (!enqueue_event) return E_NOTIMPL;
    /* Device removal also releases completion waiters. This event says
     * nothing about whether a swapchain image was actually displayed. */
    if (FAILED(GetDeviceRemovedReason())) return SetEvent(event) ? S_OK : E_INVALIDARG;
    context->Flush();
    if (FAILED(GetDeviceRemovedReason())) return SetEvent(event) ? S_OK : E_INVALIDARG;
    return enqueue_event(runtime_device, event);
}

class NativeBuffer : public NativeChild<ID3D11Buffer, &IID_ID3D11Buffer>
{
public:
    IUnknown *D3D10Facet(REFIID requested) override;
    D3D11_BUFFER_DESC desc = {};
    D3D10DDI_HRESOURCE handle = {};
    D3D10DDI_HRTRESOURCE runtime_handle;
    UINT priority = DXGI_RESOURCE_PRIORITY_NORMAL;
    bool offered = false;
    bool created = false;
    bool mapped = false;
    NativeBuffer *map_shadow = NULL;
    bool map_shadow_write = false;
    DXGI_USAGE usage = 0;
    NativeTextureResource dxgi_resource;
    ID3D11Resource *tile_pool = NULL;
    bool registered = false;
    D3DKMT_HANDLE keyed_mutex = 0;
    bool keyed_mutex_held = false;
    NativeKeyedMutex dxgi_keyed_mutex;
    explicit NativeBuffer(NativeDevice *d)
        : NativeChild(d), runtime_handle(d->AllocateResourceIdentity()), dxgi_resource(this, d, &usage),
          dxgi_keyed_mutex(this, d, &dxgi_resource, &keyed_mutex, &keyed_mutex_held) {}
    ~NativeBuffer()
    {
        NativeLock guard(device);
        if (map_shadow) map_shadow->Release();
        if (created) device->functions.pfnDestroyResource(device->driver_device, handle);
        NativeReleaseSharedState(device, runtime_handle, registered, keyed_mutex, dxgi_keyed_mutex.sync);
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
        if (tile_pool) NativeDropResource(tile_pool);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override
    {
        if (IsEqualGUID(iid, IID_ID3D11Resource))
        {
            if (!out) return E_INVALIDARG;
            *out = static_cast<ID3D11Buffer *>(this); AddRef(); return S_OK;
        }
        if (IsEqualGUID(iid, IID_IDXGIObject) || IsEqualGUID(iid, IID_IDXGIDeviceSubObject)
                || IsEqualGUID(iid, IID_IDXGIResource) || IsEqualGUID(iid, IID_IDXGIResource1))
        {
            if (!out) return E_INVALIDARG;
            *out = static_cast<IDXGIResource1 *>(&dxgi_resource); AddRef(); return S_OK;
        }
        if (IsEqualGUID(iid, IID_IDXGISurface) || IsEqualGUID(iid, IID_IDXGISurface1) || IsEqualGUID(iid, IID_IDXGISurface2))
        {
            if (!out) return E_INVALIDARG;
            *out = static_cast<IDXGISurface2 *>(&dxgi_resource); AddRef(); return S_OK;
        }
        if (IsEqualGUID(iid, IID_IDXGIKeyedMutex) && keyed_mutex)
        {
            if (!out) return E_INVALIDARG;
            *out = static_cast<IDXGIKeyedMutex *>(&dxgi_keyed_mutex); AddRef(); return S_OK;
        }
        return NativeChild::QueryInterface(iid, out);
    }
    HRESULT GetSharedHandle(HANDLE *out) { return NativeLegacySharedHandle(device, runtime_handle, desc.MiscFlags, out); }
    void STDMETHODCALLTYPE GetType(D3D11_RESOURCE_DIMENSION *out) override { if (out) *out = D3D11_RESOURCE_DIMENSION_BUFFER; }
    void STDMETHODCALLTYPE SetEvictionPriority(UINT value) override { priority = value; if (created) device->SetResourcePriority(handle, value); }
    UINT STDMETHODCALLTYPE GetEvictionPriority() override { return priority; }
    void STDMETHODCALLTYPE GetDesc(D3D11_BUFFER_DESC *out) override { if (out) *out = desc; }
};

HRESULT STDMETHODCALLTYPE NativeTextureResource::GetSharedHandle(HANDLE *out)
{
    if (!out) return E_INVALIDARG;
    D3D11_RESOURCE_DIMENSION dimension;
    texture->GetType(&dimension);
    switch (dimension)
    {
        case D3D11_RESOURCE_DIMENSION_BUFFER:
            return static_cast<NativeBuffer *>(static_cast<ID3D11Buffer *>(texture))->GetSharedHandle(out);
        case D3D11_RESOURCE_DIMENSION_TEXTURE1D:
            return static_cast<NativeTexture1D *>(static_cast<ID3D11Texture1D *>(texture))->GetSharedHandle(out);
        case D3D11_RESOURCE_DIMENSION_TEXTURE2D:
            return static_cast<NativeTexture2D *>(static_cast<ID3D11Texture2D *>(texture))->GetSharedHandle(out);
        case D3D11_RESOURCE_DIMENSION_TEXTURE3D:
            return static_cast<NativeTexture3D *>(static_cast<ID3D11Texture3D *>(texture))->GetSharedHandle(out);
        default:
            *out = NULL;
            return DXGI_ERROR_INVALID_CALL;
    }
}
HRESULT STDMETHODCALLTYPE NativeTextureResource::CreateSharedHandle(const SECURITY_ATTRIBUTES *attributes, DWORD access,
        const WCHAR *name, HANDLE *out)
{
    if (!out) return DXGI_ERROR_INVALID_CALL;
    *out = NULL;
    D3D11_RESOURCE_DIMENSION dimension;
    texture->GetType(&dimension);
    if (dimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D) return E_INVALIDARG;
    return static_cast<NativeTexture2D *>(static_cast<ID3D11Texture2D *>(texture))->CreateSharedHandle(attributes, access,
            name, out);
}

static NativeBuffer *GetNativeBuffer(ID3D11Resource *resource, NativeDevice *device)
{
    if (!resource) return NULL;
    D3D11_RESOURCE_DIMENSION dimension;
    resource->GetType(&dimension);
    if (dimension != D3D11_RESOURCE_DIMENSION_BUFFER) return NULL;
    ID3D11Device *owner = NULL;
    resource->GetDevice(&owner);
    bool same = owner == static_cast<ID3D11Device *>(device);
    if (owner) owner->Release();
    return same ? static_cast<NativeBuffer *>(static_cast<ID3D11Buffer *>(resource)) : NULL;
}

static bool NativeBufferMapped(ID3D11Resource *resource, NativeDevice *device, bool *mapped)
{
    NativeBuffer *buffer = GetNativeBuffer(resource, device);
    if (!buffer) return false;
    *mapped = buffer->mapped;
    return true;
}

/* One mip of one array slice; a volume deeper than one slice has no subresource surfaces. */
static bool NativeSubresourceLayout(ID3D11Resource *resource, NativeDevice *device, UINT index,
        DXGI_SURFACE_DESC *desc, bool *buffer, bool *whole)
{
    if (NativeBuffer *object = GetNativeBuffer(resource, device))
    {
        if (index) return false;
        desc->Width = object->desc.ByteWidth;
        desc->Height = 1;
        desc->Format = DXGI_FORMAT_UNKNOWN;
        desc->SampleDesc = {1, 0};
        *buffer = *whole = true;
        return true;
    }
    NativeTextureInfo info;
    if (!GetNativeTexture(resource, device, &info) || !info.desc.MipLevels || !info.desc.ArraySize) return false;
    if (info.dimension == D3D10DDIRESOURCE_TEXTURE3D && info.depth > 1) return false;
    UINT mips = info.desc.MipLevels, count = mips * info.desc.ArraySize;
    if (index >= count) return false;
    UINT mip = index % mips;
    desc->Width = max(info.desc.Width >> mip, 1u);
    desc->Height = max(info.desc.Height >> mip, 1u);
    desc->Format = info.desc.Format;
    desc->SampleDesc = info.desc.SampleDesc;
    *buffer = false;
    *whole = count == 1;
    return true;
}

class NativeSubresourceSurface final : public IDXGISurface2, public NativeAllocation
{
    LONG references = 1;
    IDXGIResource1 *parent;
    IDXGISurface2 *parent_surface;
    ID3D11Resource *resource;
    NativeDevice *device;
    UINT index;
    DXGI_SURFACE_DESC desc;
    bool buffer, whole, mapped = false, dc = false;
    NativePrivateData private_data;
public:
    NativeSubresourceSurface(NativeTextureResource *owner, ID3D11Resource *r, NativeDevice *d, UINT i,
            const DXGI_SURFACE_DESC &layout, bool is_buffer, bool is_whole)
        : parent(owner), parent_surface(owner), resource(r), device(d), index(i), desc(layout), buffer(is_buffer),
          whole(is_whole)
    {
        parent->AddRef();
    }
    ~NativeSubresourceSurface()
    {
        if (mapped) device->context->Unmap(resource, index);
        if (dc) parent_surface->ReleaseDC(NULL);
        parent->Release();
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override
    {
        if (!out) return E_INVALIDARG;
        if (IsEqualGUID(iid, IID_IUnknown) || IsEqualGUID(iid, IID_IDXGIObject) || IsEqualGUID(iid, IID_IDXGIDeviceSubObject)
                || IsEqualGUID(iid, IID_IDXGISurface) || IsEqualGUID(iid, IID_IDXGISurface1) || IsEqualGUID(iid, IID_IDXGISurface2))
        {
            *out = static_cast<IDXGISurface2 *>(this);
            AddRef();
            return S_OK;
        }
        *out = NULL;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&references); }
    ULONG STDMETHODCALLTYPE Release() override
    {
        ULONG count = InterlockedDecrement(&references);
        if (!count) delete this;
        return count;
    }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID guid, UINT size, const void *data) override
    {
        NativeLock guard(device);
        return private_data.Set(guid, size, data, NULL);
    }
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID guid, const IUnknown *object) override
    {
        NativeLock guard(device);
        return private_data.Set(guid, sizeof(object), &object, const_cast<IUnknown *>(object));
    }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID guid, UINT *size, void *data) override
    {
        NativeLock guard(device);
        return private_data.Get(guid, size, data);
    }
    HRESULT STDMETHODCALLTYPE GetParent(REFIID iid, void **out) override { return device->QueryInterface(iid, out); }
    HRESULT STDMETHODCALLTYPE GetDevice(REFIID iid, void **out) override { return device->QueryInterface(iid, out); }
    HRESULT STDMETHODCALLTYPE GetDesc(DXGI_SURFACE_DESC *out) override
    {
        if (!out) return E_INVALIDARG;
        *out = desc;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Map(DXGI_MAPPED_RECT *out, UINT flags) override
    {
        D3D11_MAPPED_SUBRESOURCE data = {};
        D3D11_MAP map;
        if (!out) return E_INVALIDARG;
        *out = {};
        if (!NativeDxgiMapType(flags, &map)) return E_INVALIDARG;
        if (mapped) return DXGI_ERROR_INVALID_CALL;
        HRESULT hr = device->context->Map(resource, index, map, 0, &data);
        if (FAILED(hr)) return hr;
        mapped = true;
        out->Pitch = static_cast<INT>(buffer ? desc.Width : data.RowPitch);
        out->pBits = static_cast<BYTE *>(data.pData);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Unmap() override
    {
        if (!mapped) return DXGI_ERROR_INVALID_CALL;
        device->context->Unmap(resource, index);
        mapped = false;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetDC(BOOL discard, HDC *hdc) override
    {
        if (!hdc) return E_INVALIDARG;
        /* TODO: GDI DCs of a subresource of a texture with several subresources */
        if (!whole || buffer || dc) return DXGI_ERROR_INVALID_CALL;
        HRESULT hr = parent_surface->GetDC(discard, hdc);
        dc = SUCCEEDED(hr);
        return hr;
    }
    HRESULT STDMETHODCALLTYPE ReleaseDC(RECT *dirty) override
    {
        if (!dc) return DXGI_ERROR_INVALID_CALL;
        dc = false;
        return parent_surface->ReleaseDC(dirty);
    }
    HRESULT STDMETHODCALLTYPE GetResource(REFIID iid, void **out, UINT *subresource) override
    {
        if (!out) return E_POINTER;
        *out = NULL;
        HRESULT hr = parent->QueryInterface(iid, out);
        if (SUCCEEDED(hr) && subresource) *subresource = index;
        return hr;
    }
};

HRESULT STDMETHODCALLTYPE NativeTextureResource::CreateSubresourceSurface(UINT index, IDXGISurface2 **out)
{
    DXGI_SURFACE_DESC layout = {};
    bool buffer, whole;
    if (!out || !NativeSubresourceLayout(texture, device, index, &layout, &buffer, &whole)) return E_INVALIDARG;
    NativeSubresourceSurface *surface = new NativeSubresourceSurface(this, texture, device, index, layout, buffer, whole);
    if (!surface) return E_OUTOFMEMORY;
    *out = surface;
    return S_OK;
}

static bool *NativeOfferState(ID3D11Resource *resource)
{
    D3D11_RESOURCE_DIMENSION dimension;
    resource->GetType(&dimension);
    switch (dimension)
    {
    case D3D11_RESOURCE_DIMENSION_BUFFER: return &static_cast<NativeBuffer *>(static_cast<ID3D11Buffer *>(resource))->offered;
    case D3D11_RESOURCE_DIMENSION_TEXTURE1D: return &static_cast<NativeTexture1D *>(static_cast<ID3D11Texture1D *>(resource))->offered;
    case D3D11_RESOURCE_DIMENSION_TEXTURE2D: return &static_cast<NativeTexture2D *>(static_cast<ID3D11Texture2D *>(resource))->offered;
    case D3D11_RESOURCE_DIMENSION_TEXTURE3D: return &static_cast<NativeTexture3D *>(static_cast<ID3D11Texture3D *>(resource))->offered;
    default: return NULL;
    }
}

struct NativeResidencyTarget
{
    NativeDevice *device;
    DXGI_DDI_HDEVICE driver_device;
    DXGI_DDI_HRESOURCE handle;
    bool *offered;
};

/* Windows 11 accepts the resources of any device; each is handed to the driver of the device that created it. */
class NativeResidencyTargets
{
    NativeResidencyTarget *items = NULL;
    UINT count = 0;
public:
    ~NativeResidencyTargets()
    {
        for (UINT i = 0; i < count; ++i)
            if (items[i].device) items[i].device->Release();
        HeapFree(GetProcessHeap(), 0, items);
    }
    NativeResidencyTarget &operator[](UINT i) { return items[i]; }
    HRESULT Resolve(IUnknown *const *objects, UINT n)
    {
        if (!n) return S_OK;
        SIZE_T bytes = static_cast<SIZE_T>(n) * sizeof(*items);
        if (bytes / sizeof(*items) != n) return E_OUTOFMEMORY;
        items = static_cast<NativeResidencyTarget *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, bytes));
        if (!items) return E_OUTOFMEMORY;
        count = n;
        for (UINT i = 0; i < n; ++i)
            if (!Resolve(objects[i], &items[i])) return E_INVALIDARG;
        return S_OK;
    }
private:
    static bool Resolve(IUnknown *object, NativeResidencyTarget *target)
    {
        ID3D11Resource *resource = NULL;
        ID3D11Device *owner = NULL, *native = NULL;
        if (!object || FAILED(object->QueryInterface(IID_ID3D11Resource, reinterpret_cast<void **>(&resource))))
            return false;
        resource->GetDevice(&owner);
        if (owner && SUCCEEDED(owner->QueryInterface(NativeDevicePrivateGuid, reinterpret_cast<void **>(&native))))
        {
            NativeDevice *device = static_cast<NativeDevice *>(native);
            NativeBuffer *buffer = GetNativeBuffer(resource, device);
            NativeTextureInfo info;
            if (buffer || GetNativeTexture(resource, device, &info))
            {
                target->device = device;
                target->driver_device = reinterpret_cast<DXGI_DDI_HDEVICE>(device->driver_device.pDrvPrivate);
                target->handle = reinterpret_cast<DXGI_DDI_HRESOURCE>((buffer ? buffer->handle : info.handle).pDrvPrivate);
                target->offered = NativeOfferState(resource);
                native = NULL;
            }
        }
        if (native) native->Release();
        if (owner) owner->Release();
        resource->Release();
        return target->device && target->offered;
    }
};

static_assert(static_cast<int>(DXGI_RESIDENCY_FULLY_RESIDENT) == static_cast<int>(DXGI_DDI_RESIDENCY_FULLY_RESIDENT), "residency");
static_assert(static_cast<int>(DXGI_RESIDENCY_RESIDENT_IN_SHARED_MEMORY) == static_cast<int>(DXGI_DDI_RESIDENCY_RESIDENT_IN_SHARED_MEMORY), "residency");
static_assert(static_cast<int>(DXGI_RESIDENCY_EVICTED_TO_DISK) == static_cast<int>(DXGI_DDI_RESIDENCY_EVICTED_TO_DISK), "residency");
static_assert(static_cast<int>(DXGI_OFFER_RESOURCE_PRIORITY_LOW) == static_cast<int>(D3DDDI_OFFER_PRIORITY_LOW), "offer priority");
static_assert(static_cast<int>(DXGI_OFFER_RESOURCE_PRIORITY_HIGH) == static_cast<int>(D3DDDI_OFFER_PRIORITY_HIGH), "offer priority");

HRESULT STDMETHODCALLTYPE NativeDevice::QueryResourceResidency(IUnknown *const *resources, DXGI_RESIDENCY *status, UINT count)
{
    NativeResidencyTargets targets;
    if (!resources || !status) return E_INVALIDARG;
    HRESULT hr = targets.Resolve(resources, count);
    if (FAILED(hr)) return hr;
    for (UINT i = 0; i < count; ++i)
    {
        NativeDevice *owner = targets[i].device;
        DXGI_DDI_RESIDENCY residency = DXGI_DDI_RESIDENCY_FULLY_RESIDENT;
        DXGI_DDI_ARG_QUERYRESOURCERESIDENCY args = { targets[i].driver_device, &targets[i].handle, &residency, 1 };
        if (!owner->dxgi_functions.pfnQueryResourceResidency) return DXGI_ERROR_UNSUPPORTED;
        {
            NativeLock guard(owner);
            hr = owner->dxgi_functions.pfnQueryResourceResidency(&args);
        }
        if (FAILED(hr)) return hr;
        status[i] = static_cast<DXGI_RESIDENCY>(residency);
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeDevice::OfferResources1(UINT count, IDXGIResource *const *resources,
        DXGI_OFFER_RESOURCE_PRIORITY priority, UINT flags)
{
    NativeResidencyTargets targets;
    if (!resources || priority < DXGI_OFFER_RESOURCE_PRIORITY_LOW || priority > DXGI_OFFER_RESOURCE_PRIORITY_HIGH)
        return E_INVALIDARG;
    /* TODO: DXGI_OFFER_RESOURCE_FLAG_ALLOW_DECOMMIT needs the DXGI 1.5 pfnOfferResources1 DDI; the offer keeps its commitment */
    (void)flags;
    HRESULT hr = targets.Resolve(reinterpret_cast<IUnknown *const *>(resources), count);
    if (FAILED(hr)) return hr;
    for (UINT i = 0; i < count; ++i)
        if (*targets[i].offered) return E_INVALIDARG;
    for (UINT i = 0; i < count; ++i)
    {
        NativeDevice *owner = targets[i].device;
        if (*targets[i].offered) return E_INVALIDARG;
        if (owner->wddm20 && owner->wddm20_dxgi.pfnOfferResources)
        {
            DXGI_DDI_ARG_OFFERRESOURCES args = { targets[i].driver_device, &targets[i].handle, 1,
                    static_cast<D3DDDI_OFFER_PRIORITY>(priority) };
            NativeLock guard(owner);
            hr = owner->wddm20_dxgi.pfnOfferResources(&args);
            if (FAILED(hr)) return hr;
        }
        *targets[i].offered = true;
    }
    return S_OK;
}

HRESULT NativeDevice::Reclaim(UINT count, IDXGIResource *const *resources, BOOL *discarded,
        DXGI_RECLAIM_RESOURCE_RESULTS *results)
{
    NativeResidencyTargets targets;
    if (!resources) return E_INVALIDARG;
    HRESULT hr = targets.Resolve(reinterpret_cast<IUnknown *const *>(resources), count);
    if (FAILED(hr)) return hr;
    for (UINT i = 0; i < count; ++i)
        if (!*targets[i].offered) return E_INVALIDARG;
    for (UINT i = 0; i < count; ++i)
    {
        NativeDevice *owner = targets[i].device;
        BOOL lost = FALSE;
        if (!*targets[i].offered) return E_INVALIDARG;
        if (owner->wddm20 && owner->wddm20_dxgi.pfnReclaimResources)
        {
            DXGI_DDI_ARG_RECLAIMRESOURCES args = { targets[i].driver_device, &targets[i].handle, &lost, 1 };
            NativeLock guard(owner);
            hr = owner->wddm20_dxgi.pfnReclaimResources(&args);
            if (FAILED(hr)) return hr;
        }
        *targets[i].offered = false;
        if (discarded) discarded[i] = lost;
        if (results) results[i] = lost ? DXGI_RECLAIM_RESOURCE_RESULT_DISCARDED : DXGI_RECLAIM_RESOURCE_RESULT_OK;
    }
    return S_OK;
}

void STDMETHODCALLTYPE NativeDevice::Trim()
{
    NativeLock guard(this);
    if (wddm20 && wddm20_functions.pfnFlush) wddm20_functions.pfnFlush(driver_device, 0, D3DWDDM1_3DDI_TRIM_MEMORY);
    else functions.pfnFlush(driver_device);
}

void NativeDevice::SetResourcePriority(const D3D10DDI_HRESOURCE &resource, UINT value)
{
    if (!resource.pDrvPrivate || !dxgi_functions.pfnSetResourcePriority) return;
    DXGI_DDI_ARG_SETRESOURCEPRIORITY args = { reinterpret_cast<DXGI_DDI_HDEVICE>(driver_device.pDrvPrivate),
            reinterpret_cast<DXGI_DDI_HRESOURCE>(resource.pDrvPrivate), value };
    NativeLock guard(this);
    dxgi_functions.pfnSetResourcePriority(&args);
}

#define NATIVE_RESOURCE_REFERENCE(Name, Method) \
static void Name(ID3D11Resource *resource) \
{ \
    D3D11_RESOURCE_DIMENSION dimension; \
    resource->GetType(&dimension); \
    switch (dimension) \
    { \
        case D3D11_RESOURCE_DIMENSION_BUFFER: static_cast<NativeBuffer *>(static_cast<ID3D11Buffer *>(resource))->Method(); break; \
        case D3D11_RESOURCE_DIMENSION_TEXTURE1D: static_cast<NativeTexture1D *>(static_cast<ID3D11Texture1D *>(resource))->Method(); break; \
        case D3D11_RESOURCE_DIMENSION_TEXTURE2D: static_cast<NativeTexture2D *>(static_cast<ID3D11Texture2D *>(resource))->Method(); break; \
        case D3D11_RESOURCE_DIMENSION_TEXTURE3D: static_cast<NativeTexture3D *>(static_cast<ID3D11Texture3D *>(resource))->Method(); break; \
        default: break; \
    } \
}
NATIVE_RESOURCE_REFERENCE(NativeRetainResource, Retain)
NATIVE_RESOURCE_REFERENCE(NativeDropResource, Drop)
#undef NATIVE_RESOURCE_REFERENCE

static const UINT native_cpu_access = D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE;

static bool NativeUsageValid(D3D11_USAGE usage, UINT bind_flags, UINT cpu_access, bool map_on_default)
{
    const UINT gpu_output = D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_RENDER_TARGET
            | D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_UNORDERED_ACCESS;

    if (cpu_access & ~native_cpu_access) return false;
    switch (usage)
    {
        case D3D11_USAGE_DEFAULT:
            return !cpu_access || map_on_default;
        case D3D11_USAGE_IMMUTABLE:
            return !cpu_access && bind_flags && !(bind_flags & gpu_output);
        case D3D11_USAGE_DYNAMIC:
            return cpu_access == D3D11_CPU_ACCESS_WRITE && bind_flags && !(bind_flags & gpu_output);
        case D3D11_USAGE_STAGING:
            return cpu_access != 0;
        default:
            return false;
    }
}

static UINT NativeDriverMiscFlags(UINT flags)
{
    UINT value = flags & (D3D11_RESOURCE_MISC_GENERATE_MIPS | D3D11_RESOURCE_MISC_SHARED
            | D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS
            | D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS | D3D11_RESOURCE_MISC_BUFFER_STRUCTURED
            | D3D11_RESOURCE_MISC_RESOURCE_CLAMP);
    if (flags & D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX) value |= D3D10_DDI_RESOURCE_MISC_SHARED;
    if (flags & D3D11_RESOURCE_MISC_RESTRICTED_CONTENT) value |= D3D11_1DDI_RESOURCE_MISC_RESTRICTED_CONTENT;
    if (flags & D3D11_RESOURCE_MISC_RESTRICT_SHARED_RESOURCE_DRIVER)
        value |= D3D11_1DDI_RESOURCE_MISC_RESTRICT_SHARED_RESOURCE_DRIVER;
    if (flags & D3D11_RESOURCE_MISC_TILED) value |= D3DWDDM1_3DDI_RESOURCE_MISC_TILED;
    if (flags & D3D11_RESOURCE_MISC_TILE_POOL) value |= D3DWDDM1_3DDI_RESOURCE_MISC_TILE_POOL;
    if (flags & D3D11_RESOURCE_MISC_HW_PROTECTED) value |= D3DWDDM2_0DDI_RESOURCE_MISC_HW_PROTECTED;
    return value;
}

static bool NativeSharingFlagsValid(UINT misc, D3D11_USAGE usage, UINT cpu_access)
{
    const UINT sharing = misc & (D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX);

    if (!sharing) return !(misc & D3D11_RESOURCE_MISC_SHARED_NTHANDLE);
    if (sharing == (D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX)) return false;
    return usage != D3D11_USAGE_DYNAMIC && (usage != D3D11_USAGE_DEFAULT || !cpu_access);
}

static const UINT native_plain_texture_flags = D3D11_RESOURCE_MISC_GENERATE_MIPS | D3D11_RESOURCE_MISC_RESOURCE_CLAMP
        | D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX | D3D11_RESOURCE_MISC_RESTRICT_SHARED_RESOURCE
        | D3D11_RESOURCE_MISC_RESTRICT_SHARED_RESOURCE_DRIVER | D3D11_RESOURCE_MISC_GUARDED;

/* The flags that textures of every dimension take under the same conditions. */
static bool NativeTextureFlagsValid(D3D_FEATURE_LEVEL feature_level, bool ddi10, UINT misc, D3D11_USAGE usage, UINT bind, UINT cpu_access)
{
    const UINT sharing = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
    const UINT generated = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

    if (!NativeSharingFlagsValid(misc, usage, cpu_access)) return false;
    if ((misc & D3D11_RESOURCE_MISC_GENERATE_MIPS) && (bind & generated) != generated) return false;
    if ((misc & D3D11_RESOURCE_MISC_RESOURCE_CLAMP) && (feature_level < D3D_FEATURE_LEVEL_11_0 || cpu_access
            || (misc & (D3D11_RESOURCE_MISC_GENERATE_MIPS | sharing)))) return false;
    if (ddi10 && (misc & D3D11_RESOURCE_MISC_RESTRICT_SHARED_RESOURCE_DRIVER)) return false;
    if ((misc & (D3D11_RESOURCE_MISC_RESTRICT_SHARED_RESOURCE | D3D11_RESOURCE_MISC_RESTRICT_SHARED_RESOURCE_DRIVER))
            && !(misc & sharing)) return false;
    return usage != D3D11_USAGE_STAGING || !bind;
}

static HRESULT NativeRegisterSharedResource(NativeDevice *device, D3D10DDI_HRTRESOURCE runtime_handle,
        D3D11_RESOURCE_DIMENSION dimension, const void *desc, SIZE_T size, UINT misc, D3DKMT_HANDLE *keyed_mutex,
        D3DKMT_HANDLE *keyed_sync)
{
    NativeSharedResourceData data = {};
    data.signature = native_shared_resource_signature;
    data.version = 1;
    data.dimension = dimension;
    memcpy(&data.desc, desc, size);
    if (misc & D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX)
    {
        HRESULT hr = NativeCreateKeyedMutex(device->km_device, keyed_mutex, keyed_sync, &data.keyed_mutex, &data.keyed_sync);
        if (FAILED(hr)) return hr;
    }
    D3DKMT_CREATEALLOCATIONFLAGS flags = {};
    flags.CreateShared = 1;
    return device->register_resource(device->runtime_device, runtime_handle.handle, flags, &data, sizeof(data));
}

static PFND3D11_1DDI_SETCONSTANTBUFFERS NativeRangedConstantBuffers(NativeDevice *device, UINT stage);

static bool NativeTiledFlagsValid(UINT misc, D3D11_USAGE usage, const D3D11_SUBRESOURCE_DATA *initial)
{
    return usage == D3D11_USAGE_DEFAULT && !initial && !(misc & ~(D3D11_RESOURCE_MISC_TILED | D3D11_RESOURCE_MISC_TEXTURECUBE
            | D3D11_RESOURCE_MISC_GENERATE_MIPS | D3D11_RESOURCE_MISC_RESOURCE_CLAMP));
}

bool NativeDevice::BufferFlagsValid(const D3D11_BUFFER_DESC &desc) const
{
    const UINT views = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
    const UINT fixed_function = D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_INDEX_BUFFER | D3D11_BIND_CONSTANT_BUFFER
            | D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_RENDER_TARGET;
    const UINT known_binds = fixed_function | views | D3D11_BIND_DECODER | D3D11_BIND_VIDEO_ENCODER | 0x100;
    const UINT raw = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, structured = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    const UINT tiled = D3D11_RESOURCE_MISC_TILED | D3D11_RESOURCE_MISC_TILE_POOL;
    UINT known_misc = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX | D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS
            | raw | structured | D3D11_RESOURCE_MISC_GUARDED | D3D11_RESOURCE_MISC_SHARED_DISPLAYABLE
            | D3D11_RESOURCE_MISC_SHARED_EXCLUSIVE_WRITER;
    const UINT bind = desc.BindFlags, misc = desc.MiscFlags;

    if (TiledResourcesTier() != D3D11_TILED_RESOURCES_NOT_SUPPORTED) known_misc |= tiled;
    if (wddm20 && !ddi11_1) known_misc |= D3D11_RESOURCE_MISC_HW_PROTECTED;
    if (ddi10 && ((bind & (D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_DECODER | D3D11_BIND_VIDEO_ENCODER | 0x100))
            || (misc & (raw | structured | D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS))))
        return false;
    if ((bind & ~known_binds) || (misc & ~known_misc)) return false;
    if (!NativeUsageValid(desc.Usage, bind, desc.CPUAccessFlags, MapOnDefaultBuffers() && (bind & views) && !(bind & ~views)
            && !(misc & ~(raw | structured)))) return false;
    if (!NativeSharingFlagsValid(misc, desc.Usage, desc.CPUAccessFlags)) return false;
    if ((bind & D3D11_BIND_CONSTANT_BUFFER) && (bind != D3D11_BIND_CONSTANT_BUFFER
            || (misc & D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS))) return false;
    if ((bind & D3D11_BIND_STREAM_OUTPUT) && (bind & D3D11_BIND_UNORDERED_ACCESS)) return false;
    if ((misc & raw) && (!(bind & views) || (misc & structured))) return false;
    if ((misc & structured) && (bind & fixed_function)) return false;
    if ((misc & D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS) && (misc & (structured | D3D11_RESOURCE_MISC_SHARED
            | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX))) return false;
    if ((misc & (tiled | D3D11_RESOURCE_MISC_HW_PROTECTED)) && desc.Usage != D3D11_USAGE_DEFAULT) return false;
    if ((misc & D3D11_RESOURCE_MISC_TILED) && (bind & (fixed_function & ~D3D11_BIND_RENDER_TARGET))) return false;
    if ((misc & D3D11_RESOURCE_MISC_TILE_POOL) && (bind || desc.ByteWidth % D3D11_2_TILED_RESOURCE_TILE_SIZE_IN_BYTES)) return false;
    /* A staging buffer takes the video decoder binding, alone or with others. */
    return desc.Usage != D3D11_USAGE_STAGING || ((!bind || (bind & D3D11_BIND_DECODER))
            && !(misc & D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS));
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateBuffer(const D3D11_BUFFER_DESC *desc,
        const D3D11_SUBRESOURCE_DATA *initial, ID3D11Buffer **out)
{
    if (out) *out = NULL;
    if (!desc || !desc->ByteWidth || desc->Usage > D3D11_USAGE_STAGING) return E_INVALIDARG;
    if (!BufferFlagsValid(*desc)) return E_INVALIDARG;
    if (initial && !initial->pSysMem) return E_INVALIDARG;
    if ((desc->BindFlags & D3D11_BIND_CONSTANT_BUFFER) && (desc->ByteWidth % 16
            || (desc->ByteWidth > D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT * 16
            && !NativeRangedConstantBuffers(this, 0)))) return E_INVALIDARG;
    if (desc->Usage == D3D11_USAGE_IMMUTABLE && !initial) return E_INVALIDARG;
    D3D11_BUFFER_DESC normalized = *desc;
    if (normalized.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_STRUCTURED)
    {
        if (!normalized.StructureByteStride || normalized.StructureByteStride % 4
                || normalized.StructureByteStride > D3D11_REQ_MULTI_ELEMENT_STRUCTURE_SIZE_IN_BYTES
                || normalized.ByteWidth % normalized.StructureByteStride) return E_INVALIDARG;
    }
    else
    {
        /* StructureByteStride is ignored for ordinary buffers.  The native
         * runtime must not expose or forward the application's unused value. */
        normalized.StructureByteStride = 0;
    }
    if (!out) return S_FALSE;
    return CreateBufferObject(normalized, initial, out);
}

HRESULT NativeDevice::CreateBufferObject(const D3D11_BUFFER_DESC &normalized,
        const D3D11_SUBRESOURCE_DATA *initial, ID3D11Buffer **out,
        D3D11_1DDI_VIDEO_DECODER_BUFFER_TYPE decoder_buffer_type)
{
    NativeLock guard(this);
    NativeBuffer *buffer = new NativeBuffer(this);
    if (!buffer) return E_OUTOFMEMORY;
    if (!buffer->runtime_handle.handle) { buffer->Release(); return E_OUTOFMEMORY; }
    buffer->desc = normalized;
    buffer->usage = NativeCpuUsage(normalized.Usage);
    if (normalized.BindFlags & D3D11_BIND_SHADER_RESOURCE) buffer->usage |= DXGI_USAGE_SHADER_INPUT;
    if (normalized.BindFlags & D3D11_BIND_RENDER_TARGET) buffer->usage |= DXGI_USAGE_RENDER_TARGET_OUTPUT;
    if (normalized.BindFlags & D3D11_BIND_UNORDERED_ACCESS) buffer->usage |= DXGI_USAGE_UNORDERED_ACCESS;
    D3D10DDI_MIPINFO mip = {normalized.ByteWidth, 1, 1, normalized.ByteWidth, 1, 1};
    D3D11DDIARG_CREATERESOURCE args = {};
    args.pMipInfoList = &mip;
    args.pInitialDataUP = reinterpret_cast<const D3D10_DDIARG_SUBRESOURCE_UP *>(initial);
    args.ResourceDimension = D3D10DDIRESOURCE_BUFFER;
    args.Usage = normalized.Usage;
    args.BindFlags = normalized.BindFlags & ~D3D11_BIND_UNORDERED_ACCESS;
    if (normalized.BindFlags & D3D11_BIND_UNORDERED_ACCESS) args.BindFlags |= 0x100;
    /* The DDI never maps a DEFAULT resource; its CPU access goes through a staging copy. */
    args.MapFlags = normalized.Usage == D3D11_USAGE_DEFAULT ? 0 : normalized.CPUAccessFlags >> 16;
    args.MiscFlags = NativeDriverMiscFlags(normalized.MiscFlags);
    args.Format = DXGI_FORMAT_UNKNOWN;
    args.SampleDesc.Count = 1;
    args.MipLevels = args.ArraySize = 1;
    args.ByteStride = normalized.StructureByteStride;
    args.DecoderBufferType = decoder_buffer_type;
    SIZE_T size = functions.pfnCalcPrivateResourceSize(driver_device, &args);
    buffer->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!buffer->handle.pDrvPrivate) { buffer->Release(); return E_OUTOFMEMORY; }
    HRESULT hr;
    if (normalized.MiscFlags & (D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX))
    {
        hr = NativeRegisterSharedResource(this, buffer->runtime_handle, D3D11_RESOURCE_DIMENSION_BUFFER,
                &buffer->desc, sizeof(buffer->desc), normalized.MiscFlags, &buffer->keyed_mutex,
                &buffer->dxgi_keyed_mutex.sync);
        if (FAILED(hr)) { buffer->Release(); return hr; }
        buffer->registered = true;
    }
    BeginCall();
    functions.pfnCreateResource(driver_device, &args, buffer->handle, buffer->runtime_handle);
    hr = operation_error;
    if (FAILED(hr)) { buffer->Release(); return hr; }
    buffer->created = true;
    *out = buffer;
    return S_OK;
}

static HRESULT MapDefaultBuffer(NativeDevice *device, NativeBuffer *buffer, D3D11_MAP type, UINT flags,
        D3D11_MAPPED_SUBRESOURCE *mapped)
{
    if (!device->functions.pfnStagingResourceMap || !device->functions.pfnStagingResourceUnmap) return E_NOTIMPL;
    NativeLock guard(device);
    if (!buffer->map_shadow)
    {
        D3D11_BUFFER_DESC desc = {};
        desc.ByteWidth = buffer->desc.ByteWidth;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE;
        ID3D11Buffer *shadow = NULL;
        HRESULT hr = device->CreateBuffer(&desc, NULL, &shadow);
        if (FAILED(hr)) return hr;
        buffer->map_shadow = static_cast<NativeBuffer *>(shadow);
    }
    device->BeginCall();
    device->context->CopyResource(buffer->map_shadow, buffer);
    if (FAILED(device->operation_error)) return device->operation_error;
    device->BeginCall();
    D3D10DDI_MAPPED_SUBRESOURCE result = {};
    device->functions.pfnStagingResourceMap(device->driver_device, buffer->map_shadow->handle, 0,
            type == D3D11_MAP_READ ? D3D10_DDI_MAP_READ : D3D10_DDI_MAP_READWRITE, flags, &result);
    if (FAILED(device->operation_error)) return device->operation_error;
    if (!result.pData) return E_FAIL;
    mapped->pData = result.pData;
    mapped->RowPitch = result.RowPitch;
    mapped->DepthPitch = result.DepthPitch;
    buffer->map_shadow_write = type != D3D11_MAP_READ;
    buffer->mapped = true;
    return S_OK;
}

static bool NativeNoOverwriteAllowed(NativeDevice *device, NativeBuffer *buffer)
{
    if (buffer->desc.BindFlags & D3D11_BIND_CONSTANT_BUFFER)
        return device->wddm20 && device->wddm20_functions.pfnDynamicConstantBufferMapNoOverwrite;
    return (device->wddm20 && device->feature_level >= D3D_FEATURE_LEVEL_10_0)
            || !(buffer->desc.BindFlags & D3D11_BIND_SHADER_RESOURCE);
}

static HRESULT MapBuffer(NativeDevice *device, NativeBuffer *buffer, UINT subresource,
        D3D11_MAP type, UINT flags, D3D11_MAPPED_SUBRESOURCE *mapped)
{
    if (subresource || type < D3D11_MAP_READ || type > D3D11_MAP_WRITE_NO_OVERWRITE
            || (flags & ~D3D11_MAP_FLAG_DO_NOT_WAIT)) return E_INVALIDARG;
    if ((type == D3D11_MAP_READ || type == D3D11_MAP_READ_WRITE) && !(buffer->desc.CPUAccessFlags & D3D11_CPU_ACCESS_READ)) return E_INVALIDARG;
    if (type != D3D11_MAP_READ && !(buffer->desc.CPUAccessFlags & D3D11_CPU_ACCESS_WRITE)) return E_INVALIDARG;
    bool constant = !!(buffer->desc.BindFlags & D3D11_BIND_CONSTANT_BUFFER);
    if (type >= D3D11_MAP_WRITE_DISCARD && (flags || buffer->desc.Usage != D3D11_USAGE_DYNAMIC)) return E_INVALIDARG;
    if (type == D3D11_MAP_WRITE_NO_OVERWRITE && !NativeNoOverwriteAllowed(device, buffer)) return E_INVALIDARG;
    if (type < D3D11_MAP_WRITE_DISCARD && buffer->desc.Usage == D3D11_USAGE_DYNAMIC) return E_INVALIDARG;
    NativeLock guard(device);
    /* The driver keeps one mapping of a resource, and the caller ends all of them with one call. */
    if (buffer->mapped) device->context->Unmap(buffer, 0);
    if (buffer->desc.Usage == D3D11_USAGE_DEFAULT) return MapDefaultBuffer(device, buffer, type, flags, mapped);
    PFND3D10DDI_RESOURCEMAP map;
    if (buffer->desc.Usage == D3D11_USAGE_STAGING) map = device->functions.pfnStagingResourceMap;
    else if (type == D3D11_MAP_WRITE_DISCARD) map = constant
            ? device->functions.pfnDynamicConstantBufferMapDiscard : device->functions.pfnDynamicIABufferMapDiscard;
    else if (type == D3D11_MAP_WRITE_NO_OVERWRITE) map = constant
            ? device->wddm20_functions.pfnDynamicConstantBufferMapNoOverwrite : device->functions.pfnDynamicIABufferMapNoOverwrite;
    else return E_INVALIDARG;
    if (!map) return E_NOTIMPL;
    device->BeginCall();
    D3D10DDI_MAPPED_SUBRESOURCE result = {};
    map(device->driver_device, buffer->handle, 0, static_cast<D3D10_DDI_MAP>(type), flags, &result);
    if (FAILED(device->operation_error)) return device->operation_error;
    if (!result.pData) return E_FAIL;
    mapped->pData = result.pData;
    mapped->RowPitch = result.RowPitch;
    mapped->DepthPitch = result.DepthPitch;
    buffer->mapped = true;
    return S_OK;
}


static NativeTexture2D *NativeTexture(ID3D11Resource *resource, NativeDevice *device)
{
    if (!resource) return NULL;
    D3D11_RESOURCE_DIMENSION dimension;
    resource->GetType(&dimension);
    if (dimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D) return NULL;
    ID3D11Device *owner = NULL;
    resource->GetDevice(&owner);
    bool same = owner == static_cast<ID3D11Device *>(device);
    if (owner) owner->Release();
    return same ? static_cast<NativeTexture2D *>(static_cast<ID3D11Texture2D *>(resource)) : NULL;
}

static void NativeWaitPendingRelease(NativeTexture2D *texture)
{
    if (!texture || !texture->pending_release) return;
    WaitForSingleObject(texture->pending_release, texture->pending_scanout ? INFINITE : 5000);
    if (texture->pending_scanout)
    {
        WaitForSingleObject(texture->pending_scanout, INFINITE);
        CloseHandle(texture->pending_scanout);
        texture->pending_scanout = NULL;
    }
    CloseHandle(texture->pending_release);
    texture->pending_release = NULL;
    InterlockedDecrement(&texture->device->pending_releases);
}

static void NativeWaitPendingRelease(ID3D11Resource *resource, NativeDevice *device)
{
    if (!resource || !device->pending_releases) return;
    NativeWaitPendingRelease(NativeTexture(resource, device));
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateTexture2D(const D3D11_TEXTURE2D_DESC *input,
        const D3D11_SUBRESOURCE_DATA *initial, ID3D11Texture2D **out)
{
    return CreateTexture(input, initial, out);
}

/* A typeless allocation inherits the output capabilities of its typed views.
 * Do not ask the UMD to interpret a typeless format as a render target. */
static DXGI_FORMAT NativeColorViewFormat(DXGI_FORMAT format)
{
    switch (format)
    {
        case DXGI_FORMAT_R32G32B32A32_TYPELESS: return DXGI_FORMAT_R32G32B32A32_FLOAT;
        case DXGI_FORMAT_R32G32B32_TYPELESS: return DXGI_FORMAT_R32G32B32_FLOAT;
        case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
        case DXGI_FORMAT_R32G32_TYPELESS: return DXGI_FORMAT_R32G32_FLOAT;
        case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
        case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
        case DXGI_FORMAT_R16G16_TYPELESS: return DXGI_FORMAT_R16G16_FLOAT;
        case DXGI_FORMAT_R32_TYPELESS: return DXGI_FORMAT_R32_FLOAT;
        case DXGI_FORMAT_R8G8_TYPELESS: return DXGI_FORMAT_R8G8_UNORM;
        case DXGI_FORMAT_R16_TYPELESS: return DXGI_FORMAT_R16_FLOAT;
        case DXGI_FORMAT_R8_TYPELESS: return DXGI_FORMAT_R8_UNORM;
        case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
        case DXGI_FORMAT_B8G8R8X8_TYPELESS: return DXGI_FORMAT_B8G8R8X8_UNORM;
        default: return format;
    }
}

/* Formats with 32 bits for each texel, which an unordered access view may take as one word. */
static bool NativeWordViewCompatible(DXGI_FORMAT texture, DXGI_FORMAT format)
{
    switch (texture)
    {
        case DXGI_FORMAT_R10G10B10A2_TYPELESS:
        case DXGI_FORMAT_R8G8B8A8_TYPELESS:
        case DXGI_FORMAT_R16G16_TYPELESS:
        case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        case DXGI_FORMAT_B8G8R8X8_TYPELESS:
            return format == DXGI_FORMAT_R32_FLOAT || format == DXGI_FORMAT_R32_UINT || format == DXGI_FORMAT_R32_SINT;
        case DXGI_FORMAT_AYUV:
        case DXGI_FORMAT_Y410:
        case DXGI_FORMAT_YUY2:
            return format == DXGI_FORMAT_R32_UINT;
        default:
            return false;
    }
}

/* The chroma pairs of these formats, which an unordered access view may also take as one word. */
static bool NativeChromaWordView(DXGI_FORMAT texture, DXGI_FORMAT format)
{
    return (texture == DXGI_FORMAT_P010 || texture == DXGI_FORMAT_P016) && format == DXGI_FORMAT_R32_UINT;
}

HRESULT NativeDevice::ValidateTextureBindings(DXGI_FORMAT format, UINT bind, D3D10DDIRESOURCE_TYPE dimension)
{
    UINT allowed = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET
            | D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_UNORDERED_ACCESS;
    if (dimension == D3D10DDIRESOURCE_TEXTURE2D && !ddi10) allowed |= D3D11_BIND_DECODER | D3D11_BIND_VIDEO_ENCODER;
    if ((bind & ~allowed) || format == DXGI_FORMAT_R1_UNORM) return E_INVALIDARG;
    bool typed_depth = NativeDepthResourceFormat(format) != DXGI_FORMAT_UNKNOWN;
    bool depth_stencil_family = (format >= DXGI_FORMAT_R32G8X24_TYPELESS && format <= DXGI_FORMAT_X32_TYPELESS_G8X24_UINT)
            || (format >= DXGI_FORMAT_R24G8_TYPELESS && format <= DXGI_FORMAT_X24_TYPELESS_G8_UINT);
    bool depth_resource = typed_depth || format == DXGI_FORMAT_R16_TYPELESS || format == DXGI_FORMAT_R32_TYPELESS
            || format == DXGI_FORMAT_R24G8_TYPELESS || format == DXGI_FORMAT_R32G8X24_TYPELESS;
    if (dimension == D3D10DDIRESOURCE_TEXTURE3D && (typed_depth || depth_stencil_family)) return E_INVALIDARG;
    if ((bind & D3D11_BIND_DEPTH_STENCIL) && (!depth_resource || dimension == D3D10DDIRESOURCE_TEXTURE3D
            || (bind & (D3D11_BIND_RENDER_TARGET | D3D11_BIND_UNORDERED_ACCESS)))) return E_INVALIDARG;
    if (typed_depth && (bind & ~D3D11_BIND_DEPTH_STENCIL)) return E_INVALIDARG;
    if (depth_stencil_family && (bind & (D3D11_BIND_RENDER_TARGET | D3D11_BIND_UNORDERED_ACCESS))) return E_INVALIDARG;
    if ((bind & D3D11_BIND_UNORDERED_ACCESS) && feature_level < D3D_FEATURE_LEVEL_11_0) return E_INVALIDARG;
    /* Only views of other formats can use these texels. */
    const bool cast_only = format == DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM;
    if ((bind & D3D11_BIND_SHADER_RESOURCE) && feature_level >= D3D_FEATURE_LEVEL_10_0)
    {
        const UINT wanted = D3D11_FORMAT_SUPPORT_SHADER_LOAD | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE
                | D3D11_FORMAT_SUPPORT_CAST_WITHIN_BIT_LAYOUT;
        UINT support = 0;
        if (FAILED(CheckFormatSupport(format, &support)) || !(support & wanted)) return E_INVALIDARG;
    }
    if ((bind & D3D11_BIND_RENDER_TARGET) && !cast_only)
    {
        UINT support = 0;
        if (FAILED(CheckFormatSupport(NativeColorViewFormat(format), &support))
                || !(support & D3D11_FORMAT_SUPPORT_RENDER_TARGET)) return E_INVALIDARG;
    }
    if (bind & (D3D11_BIND_DECODER | D3D11_BIND_VIDEO_ENCODER))
    {
        const UINT codec = D3D11_BIND_DECODER | D3D11_BIND_VIDEO_ENCODER;
        UINT support = 0;
        if (FAILED(CheckFormatSupport(format, &support))) return E_INVALIDARG;
        if ((bind & D3D11_BIND_DECODER) && (!(support & D3D11_FORMAT_SUPPORT_DECODER_OUTPUT)
                || (bind & (D3D11_BIND_RENDER_TARGET | D3D11_BIND_DEPTH_STENCIL)))) return E_INVALIDARG;
        if ((bind & D3D11_BIND_VIDEO_ENCODER) && (!(support & D3D11_FORMAT_SUPPORT_VIDEO_ENCODER)
                || (bind & D3D11_BIND_DEPTH_STENCIL))) return E_INVALIDARG;
        if ((bind & codec) == D3D11_BIND_VIDEO_ENCODER && (bind & D3D11_BIND_SHADER_RESOURCE)
                && !(bind & (D3D11_BIND_RENDER_TARGET | D3D11_BIND_UNORDERED_ACCESS))) return E_INVALIDARG;
    }
    if ((bind & D3D11_BIND_UNORDERED_ACCESS) && !cast_only)
    {
        UINT support = 0;
        DXGI_FORMAT family = NativeFormatFamily(format);
        if (FAILED(CheckFormatSupport(NativeColorViewFormat(family == DXGI_FORMAT_UNKNOWN ? format : family), &support))
                || (!(support & D3D11_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW)
                && !NativeWordViewCompatible(format, DXGI_FORMAT_R32_UINT))) return E_INVALIDARG;
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateTexture1D(const D3D11_TEXTURE1D_DESC *input,
        const D3D11_SUBRESOURCE_DATA *initial, ID3D11Texture1D **out)
{
    if (out) *out = NULL;
    UINT limit = feature_level >= D3D_FEATURE_LEVEL_11_0 ? 16384 : 8192;
    UINT array_limit = feature_level >= D3D_FEATURE_LEVEL_11_0 ? 2048 : 512;
    if (!input || !input->Width || input->Width > limit || !input->ArraySize || input->ArraySize > array_limit
            || input->Usage > D3D11_USAGE_STAGING || input->Format == DXGI_FORMAT_UNKNOWN
            || (input->Format >= DXGI_FORMAT_AYUV && input->Format != DXGI_FORMAT_B4G4R4A4_UNORM)) return E_INVALIDARG;
    bool compressed = (input->Format >= DXGI_FORMAT_BC1_TYPELESS && input->Format <= DXGI_FORMAT_BC5_SNORM)
            || (input->Format >= DXGI_FORMAT_BC6H_TYPELESS && input->Format <= DXGI_FORMAT_BC7_UNORM_SRGB);
    UINT row_bytes, rows;
    if (compressed || input->Format == DXGI_FORMAT_R8G8_B8G8_UNORM || input->Format == DXGI_FORMAT_G8R8_G8B8_UNORM
            || !NativeUploadFormat(input->Format, input->Width, 1, &row_bytes, &rows)) return E_INVALIDARG;
    HRESULT validation = ValidateTextureBindings(input->Format, input->BindFlags, D3D10DDIRESOURCE_TEXTURE1D);
    if (FAILED(validation)) return validation;
    if (input->MiscFlags & ~native_plain_texture_flags) return E_INVALIDARG;
    if (!NativeUsageValid(input->Usage, input->BindFlags, input->CPUAccessFlags, false)
            || !NativeTextureFlagsValid(feature_level, ddi10, input->MiscFlags, input->Usage, input->BindFlags, input->CPUAccessFlags)
            || (input->Usage == D3D11_USAGE_IMMUTABLE && !initial)
            || (input->Usage == D3D11_USAGE_DYNAMIC && input->ArraySize != 1)) return E_INVALIDARG;
    UINT maximum_mips = 1;
    for (UINT width = input->Width; width > 1; width >>= 1) ++maximum_mips;
    UINT mip_count = input->MipLevels ? input->MipLevels : maximum_mips;
    if (mip_count > maximum_mips || (input->Usage == D3D11_USAGE_DYNAMIC && mip_count != 1)) return E_INVALIDARG;
    UINT subresources = mip_count * input->ArraySize;
    if (initial)
        for (UINT i = 0; i < subresources; ++i) if (!initial[i].pSysMem) return E_INVALIDARG;
    if (!out) return S_FALSE;

    NativeLock guard(this);
    NativeTexture1D *texture = new NativeTexture1D(this);
    if (!texture) return E_OUTOFMEMORY;
    if (!texture->runtime_handle.handle) { texture->Release(); return E_OUTOFMEMORY; }
    texture->desc = *input;
    texture->desc.MipLevels = mip_count;
    texture->usage = NativeCpuUsage(input->Usage);
    if (input->BindFlags & D3D11_BIND_SHADER_RESOURCE) texture->usage |= DXGI_USAGE_SHADER_INPUT;
    if (input->BindFlags & D3D11_BIND_RENDER_TARGET) texture->usage |= DXGI_USAGE_RENDER_TARGET_OUTPUT;
    if (input->BindFlags & D3D11_BIND_UNORDERED_ACCESS) texture->usage |= DXGI_USAGE_UNORDERED_ACCESS;
    D3D10DDI_MIPINFO mips[15] = {};
    for (UINT i = 0; i < mip_count; ++i)
    {
        mips[i].TexelWidth = mips[i].PhysicalWidth = max(1u, input->Width >> i);
        mips[i].TexelHeight = mips[i].PhysicalHeight = mips[i].TexelDepth = mips[i].PhysicalDepth = 1;
    }
    D3D11DDIARG_CREATERESOURCE args = {};
    NativeCommandArray<D3D10_DDIARG_SUBRESOURCE_UP> normalized;
    if (initial)
    {
        normalized = NativeCommandArray<D3D10_DDIARG_SUBRESOURCE_UP>(subresources, NULL);
        if (!normalized.Valid()) { texture->Release(); return E_OUTOFMEMORY; }
        for (UINT i = 0; i < subresources; ++i)
        {
            NativeUploadFormat(input->Format, mips[i % mip_count].TexelWidth, 1, &row_bytes, &rows);
            normalized.Data()[i].pSysMem = const_cast<void *>(initial[i].pSysMem);
            normalized.Data()[i].SysMemPitch = normalized.Data()[i].SysMemSlicePitch = row_bytes;
        }
        args.pInitialDataUP = normalized.Data();
    }
    args.pMipInfoList = mips;
    args.ResourceDimension = D3D10DDIRESOURCE_TEXTURE1D;
    args.Usage = input->Usage;
    args.BindFlags = input->BindFlags & ~D3D11_BIND_UNORDERED_ACCESS;
    if (input->BindFlags & D3D11_BIND_UNORDERED_ACCESS) args.BindFlags |= 0x100;
    args.MapFlags = input->CPUAccessFlags >> 16;
    args.MiscFlags = NativeDriverMiscFlags(input->MiscFlags);
    args.Format = input->Format;
    args.SampleDesc.Count = 1;
    args.ArraySize = input->ArraySize;
    args.MipLevels = mip_count;
    SIZE_T size = functions.pfnCalcPrivateResourceSize(driver_device, &args);
    texture->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    texture->mapped = static_cast<BYTE *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, subresources));
    if (!texture->handle.pDrvPrivate || !texture->mapped) { texture->Release(); return E_OUTOFMEMORY; }
    HRESULT hr;
    if (input->MiscFlags & (D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX))
    {
        hr = NativeRegisterSharedResource(this, texture->runtime_handle, D3D11_RESOURCE_DIMENSION_TEXTURE1D,
                &texture->desc, sizeof(texture->desc), input->MiscFlags, &texture->keyed_mutex,
                &texture->dxgi_keyed_mutex.sync);
        if (FAILED(hr)) { texture->Release(); return hr; }
        texture->registered = true;
    }
    BeginCall();
    functions.pfnCreateResource(driver_device, &args, texture->handle, texture->runtime_handle);
    hr = operation_error;
    if (FAILED(hr)) { texture->Release(); return hr; }
    texture->created = true;
    *out = texture;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateTexture3D(const D3D11_TEXTURE3D_DESC *input,
        const D3D11_SUBRESOURCE_DATA *initial, ID3D11Texture3D **out)
{
    if (out) *out = NULL;
    if (!input || !input->Width || !input->Height || !input->Depth
            || input->Width > D3D11_REQ_TEXTURE3D_U_V_OR_W_DIMENSION
            || input->Height > D3D11_REQ_TEXTURE3D_U_V_OR_W_DIMENSION
            || input->Depth > D3D11_REQ_TEXTURE3D_U_V_OR_W_DIMENSION
            || input->Format == DXGI_FORMAT_UNKNOWN || input->Usage > D3D11_USAGE_STAGING
            || (input->BindFlags & D3D11_BIND_DEPTH_STENCIL)) return E_INVALIDARG;
    HRESULT validation = ValidateTextureBindings(input->Format, input->BindFlags, D3D10DDIRESOURCE_TEXTURE3D);
    if (FAILED(validation)) return validation;
    if (input->MiscFlags & ~(native_plain_texture_flags | D3D11_RESOURCE_MISC_TILED)) return E_INVALIDARG;
    if (!NativeUsageValid(input->Usage, input->BindFlags, input->CPUAccessFlags, false)
            || !NativeTextureFlagsValid(feature_level, ddi10, input->MiscFlags, input->Usage, input->BindFlags, input->CPUAccessFlags)
            || (input->Usage == D3D11_USAGE_IMMUTABLE && !initial)) return E_INVALIDARG;
    if ((input->MiscFlags & D3D11_RESOURCE_MISC_TILED) && (TiledResourcesTier() < D3D11_TILED_RESOURCES_TIER_3
            || !NativeTiledFlagsValid(input->MiscFlags, input->Usage, initial))) return E_INVALIDARG;
    UINT maximum_mips = 1;
    for (UINT dimension = max(input->Depth, max(input->Width, input->Height)); dimension > 1; dimension >>= 1) ++maximum_mips;
    UINT mip_count = input->MipLevels ? input->MipLevels : maximum_mips;
    if (mip_count > maximum_mips || (input->Usage == D3D11_USAGE_DYNAMIC && mip_count != 1)) return E_INVALIDARG;
    if (initial)
        for (UINT i = 0; i < mip_count; ++i) if (!initial[i].pSysMem) return E_INVALIDARG;
    if (!out) return S_FALSE;
    NativeLock guard(this);
    NativeTexture3D *texture = new NativeTexture3D(this);
    if (!texture) return E_OUTOFMEMORY;
    if (!texture->runtime_handle.handle) { texture->Release(); return E_OUTOFMEMORY; }
    texture->desc = *input;
    texture->usage = NativeCpuUsage(input->Usage);
    if (input->BindFlags & D3D11_BIND_SHADER_RESOURCE) texture->usage |= DXGI_USAGE_SHADER_INPUT;
    if (input->BindFlags & D3D11_BIND_RENDER_TARGET) texture->usage |= DXGI_USAGE_RENDER_TARGET_OUTPUT;
    if (input->BindFlags & D3D11_BIND_UNORDERED_ACCESS) texture->usage |= DXGI_USAGE_UNORDERED_ACCESS;
    texture->desc.MipLevels = mip_count;
    D3D10DDI_MIPINFO mips[12] = {};
    for (UINT i = 0; i < mip_count; ++i)
    {
        mips[i].TexelWidth = mips[i].PhysicalWidth = max(1u, input->Width >> i);
        mips[i].TexelHeight = mips[i].PhysicalHeight = max(1u, input->Height >> i);
        mips[i].TexelDepth = mips[i].PhysicalDepth = max(1u, input->Depth >> i);
    }
    D3D11DDIARG_CREATERESOURCE args = {};
    args.pMipInfoList = mips;
    args.pInitialDataUP = reinterpret_cast<const D3D10_DDIARG_SUBRESOURCE_UP *>(initial);
    args.ResourceDimension = D3D10DDIRESOURCE_TEXTURE3D;
    args.Usage = input->Usage;
    args.BindFlags = input->BindFlags & ~D3D11_BIND_UNORDERED_ACCESS;
    if (input->BindFlags & D3D11_BIND_UNORDERED_ACCESS) args.BindFlags |= 0x100;
    args.MapFlags = input->CPUAccessFlags >> 16;
    args.MiscFlags = NativeDriverMiscFlags(input->MiscFlags);
    args.Format = input->Format;
    args.SampleDesc.Count = args.ArraySize = 1;
    args.MipLevels = mip_count;
    SIZE_T size = functions.pfnCalcPrivateResourceSize(driver_device, &args);
    texture->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    texture->mapped = static_cast<BYTE *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, mip_count));
    if (!texture->handle.pDrvPrivate || !texture->mapped) { texture->Release(); return E_OUTOFMEMORY; }
    HRESULT hr;
    if (input->MiscFlags & (D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX))
    {
        hr = NativeRegisterSharedResource(this, texture->runtime_handle, D3D11_RESOURCE_DIMENSION_TEXTURE3D,
                &texture->desc, sizeof(texture->desc), input->MiscFlags, &texture->keyed_mutex,
                &texture->dxgi_keyed_mutex.sync);
        if (FAILED(hr)) { texture->Release(); return hr; }
        texture->registered = true;
    }
    BeginCall();
    functions.pfnCreateResource(driver_device, &args, texture->handle, texture->runtime_handle);
    hr = operation_error;
    if (FAILED(hr)) { texture->Release(); return hr; }
    texture->created = true;
    *out = texture;
    return S_OK;
}

/* The format families a texture shared through an NT handle can use. */
static bool NativeShareableFormat(DXGI_FORMAT format, D3D_FEATURE_LEVEL level)
{
    if (level < D3D_FEATURE_LEVEL_10_0)
        return format == DXGI_FORMAT_R16G16B16A16_FLOAT || format == DXGI_FORMAT_R10G10B10A2_UNORM
                || format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB
                || format == DXGI_FORMAT_R8G8_UNORM || format == DXGI_FORMAT_R8_UNORM || format == DXGI_FORMAT_A8_UNORM
                || format == DXGI_FORMAT_BC1_UNORM || format == DXGI_FORMAT_BC1_UNORM_SRGB
                || format == DXGI_FORMAT_BC2_UNORM || format == DXGI_FORMAT_BC2_UNORM_SRGB
                || format == DXGI_FORMAT_BC3_UNORM || format == DXGI_FORMAT_BC3_UNORM_SRGB
                || format == DXGI_FORMAT_B8G8R8A8_UNORM || format == DXGI_FORMAT_B8G8R8X8_UNORM
                || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB || format == DXGI_FORMAT_B8G8R8X8_UNORM_SRGB;
    return (format >= DXGI_FORMAT_R32G32B32A32_TYPELESS && format <= DXGI_FORMAT_R32G32B32A32_SINT)
            || (format >= DXGI_FORMAT_R16G16B16A16_TYPELESS && format <= DXGI_FORMAT_R16G16B16A16_SINT)
            || (format >= DXGI_FORMAT_R10G10B10A2_TYPELESS && format <= DXGI_FORMAT_R32_SINT)
            || (format >= DXGI_FORMAT_R8G8_TYPELESS && format <= DXGI_FORMAT_A8_UNORM)
            || (format >= DXGI_FORMAT_BC1_TYPELESS && format <= DXGI_FORMAT_BC3_UNORM_SRGB)
            || (format >= DXGI_FORMAT_B8G8R8A8_UNORM && format <= DXGI_FORMAT_B8G8R8X8_UNORM_SRGB)
            || (format >= DXGI_FORMAT_AYUV && format <= DXGI_FORMAT_NV11);
}

HRESULT NativeDevice::CreateTexture(const D3D11_TEXTURE2D_DESC *input,
        const D3D11_SUBRESOURCE_DATA *initial, ID3D11Texture2D **out,
        bool present, DXGI_DDI_PRIMARY_DESC *primary)
{
    if (out) *out = NULL;
    UINT dimension_limit = feature_level >= D3D_FEATURE_LEVEL_11_0 ? 16384 : 8192;
    UINT array_limit = feature_level >= D3D_FEATURE_LEVEL_11_0 ? 2048 : 512;
    if (!input || !input->Width || !input->Height || !input->ArraySize
            || input->Width > dimension_limit || input->Height > dimension_limit
            || input->ArraySize > array_limit
            || !input->SampleDesc.Count || input->Format == DXGI_FORMAT_UNKNOWN) return E_INVALIDARG;
    switch (input->Format)
    {
        case DXGI_FORMAT_NV12: case DXGI_FORMAT_P010: case DXGI_FORMAT_P016: case DXGI_FORMAT_420_OPAQUE:
            if ((input->Width | input->Height) & 1) return E_INVALIDARG;
            break;
        case DXGI_FORMAT_YUY2: case DXGI_FORMAT_Y210: case DXGI_FORMAT_Y216:
            if (input->Width & 1) return E_INVALIDARG;
            break;
        case DXGI_FORMAT_NV11:
            if (input->Width & 3) return E_INVALIDARG;
            break;
        default:
            break;
    }
    UINT validated_bind = input->BindFlags;
    /* An XR_BIAS swap chain buffer is a render target only through its back-buffer cast. */
    if (present && input->Format == DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM) validated_bind &= ~D3D11_BIND_RENDER_TARGET;
    HRESULT validation = ValidateTextureBindings(input->Format, validated_bind, D3D10DDIRESOURCE_TEXTURE2D);
    if (FAILED(validation)) return validation;
    UINT known_misc = native_plain_texture_flags | D3D11_RESOURCE_MISC_TEXTURECUBE | D3D11_RESOURCE_MISC_GDI_COMPATIBLE
            | D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_RESTRICTED_CONTENT;
    if (ddi10) known_misc &= ~D3D11_RESOURCE_MISC_RESTRICTED_CONTENT;
    if (TiledResourcesTier() != D3D11_TILED_RESOURCES_NOT_SUPPORTED) known_misc |= D3D11_RESOURCE_MISC_TILED;
    if (wddm20 && !ddi11_1) known_misc |= D3D11_RESOURCE_MISC_HW_PROTECTED;
    if (input->MiscFlags & ~known_misc) return E_INVALIDARG;
    if (!NativeUsageValid(input->Usage, input->BindFlags, input->CPUAccessFlags, false)
            || !NativeTextureFlagsValid(feature_level, ddi10, input->MiscFlags, input->Usage, input->BindFlags, input->CPUAccessFlags)
            || (input->Usage == D3D11_USAGE_IMMUTABLE && !initial)
            || (input->Usage == D3D11_USAGE_DYNAMIC && input->ArraySize != 1)) return E_INVALIDARG;
    if ((input->MiscFlags & (D3D11_RESOURCE_MISC_RESTRICTED_CONTENT | D3D11_RESOURCE_MISC_HW_PROTECTED))
            && input->Usage != D3D11_USAGE_DEFAULT) return E_INVALIDARG;
    if ((input->MiscFlags & D3D11_RESOURCE_MISC_TILED)
            && !NativeTiledFlagsValid(input->MiscFlags, input->Usage, initial)) return E_INVALIDARG;
    if ((input->MiscFlags & D3D11_RESOURCE_MISC_TEXTURECUBE) && (input->Width != input->Height
            || input->ArraySize < 6 || input->SampleDesc.Count != 1
            || (feature_level < D3D_FEATURE_LEVEL_10_1 && input->ArraySize != 6))) return E_INVALIDARG;
    if (feature_level < D3D_FEATURE_LEVEL_10_0 && (input->MiscFlags & (D3D11_RESOURCE_MISC_SHARED
            | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX | D3D11_RESOURCE_MISC_SHARED_NTHANDLE))) return E_INVALIDARG;
    if ((input->MiscFlags & D3D11_RESOURCE_MISC_GDI_COMPATIBLE) && ((input->Format != DXGI_FORMAT_B8G8R8A8_UNORM
            && input->Format != DXGI_FORMAT_B8G8R8A8_TYPELESS && input->Format != DXGI_FORMAT_B8G8R8A8_UNORM_SRGB)
            || input->Usage != D3D11_USAGE_DEFAULT || !(input->BindFlags & D3D11_BIND_RENDER_TARGET)
            || input->MipLevels != 1 || input->SampleDesc.Count != 1
            || (input->MiscFlags & (D3D11_RESOURCE_MISC_RESOURCE_CLAMP | D3D11_RESOURCE_MISC_HW_PROTECTED)))) return E_INVALIDARG;
    if ((input->MiscFlags & D3D11_RESOURCE_MISC_SHARED_NTHANDLE) && (!NativeShareableFormat(input->Format, feature_level)
            || input->Usage != D3D11_USAGE_DEFAULT
            || (input->MiscFlags & (D3D11_RESOURCE_MISC_TEXTURECUBE | D3D11_RESOURCE_MISC_RESOURCE_CLAMP))
            || input->SampleDesc.Count != 1 || input->SampleDesc.Quality)) return E_INVALIDARG;
    UINT maximum_mips = 1;
    for (UINT dimension = max(input->Width, input->Height); dimension > 1; dimension >>= 1) ++maximum_mips;
    UINT mip_count = input->MipLevels ? input->MipLevels : maximum_mips;
    if (mip_count > maximum_mips || (input->Usage == D3D11_USAGE_DYNAMIC && mip_count != 1)) return E_INVALIDARG;
    if (input->SampleDesc.Count > 1)
    {
        const UINT sampled = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET | D3D11_BIND_DEPTH_STENCIL;
        if (input->MipLevels != 1 || initial || !input->BindFlags || (input->BindFlags & ~sampled)) return E_INVALIDARG;
    }
    if (mip_count > 1)
    {
        UINT support = 0;
        if (FAILED(CheckFormatSupport(input->Format, &support)) || !(support & D3D11_FORMAT_SUPPORT_MIP))
            return E_INVALIDARG;
    }
    bool fixed_pattern = input->SampleDesc.Quality == D3D11_STANDARD_MULTISAMPLE_PATTERN
            || input->SampleDesc.Quality == D3D11_CENTER_MULTISAMPLE_PATTERN;
    if (input->SampleDesc.Count == 1)
    {
        if (input->SampleDesc.Quality && (!fixed_pattern || feature_level < D3D_FEATURE_LEVEL_10_1)) return E_INVALIDARG;
    }
    else
    {
        UINT quality_count = 0;
        DXGI_FORMAT sample_format = NativeColorViewFormat(input->Format);
        if (input->Format == DXGI_FORMAT_R24G8_TYPELESS) sample_format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        if (input->Format == DXGI_FORMAT_R32G8X24_TYPELESS) sample_format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
        validation = CheckMultisampleQualityLevels(sample_format, input->SampleDesc.Count, &quality_count);
        if (FAILED(validation) || !quality_count) return E_INVALIDARG;
        if (fixed_pattern)
        {
            if (feature_level < D3D_FEATURE_LEVEL_10_1 || input->SampleDesc.Count > 16
                    || (input->SampleDesc.Count & (input->SampleDesc.Count - 1))) return E_INVALIDARG;
        }
        else if (input->SampleDesc.Quality >= quality_count) return E_INVALIDARG;
    }
    if (initial)
        for (UINT i = 0; i < mip_count * input->ArraySize; ++i) if (!initial[i].pSysMem) return E_INVALIDARG;
    if (!out) return S_FALSE;
    NativeLock guard(this);
    NativeTexture2D *texture = new NativeTexture2D(this);
    if (!texture) return E_OUTOFMEMORY;
    if (!texture->runtime_handle.handle) { texture->Release(); return E_OUTOFMEMORY; }
    texture->desc = *input;
    texture->desc.MipLevels = mip_count;
    texture->usage = NativeCpuUsage(input->Usage);
    if (input->BindFlags & D3D11_BIND_SHADER_RESOURCE) texture->usage |= DXGI_USAGE_SHADER_INPUT;
    if (input->BindFlags & D3D11_BIND_RENDER_TARGET) texture->usage |= DXGI_USAGE_RENDER_TARGET_OUTPUT;
    if (input->BindFlags & D3D11_BIND_UNORDERED_ACCESS) texture->usage |= DXGI_USAGE_UNORDERED_ACCESS;
    if (present) texture->usage |= DXGI_USAGE_BACK_BUFFER;
    D3D10DDI_MIPINFO mips[15] = {};
    for (UINT i = 0; i < mip_count; ++i)
    {
        mips[i].TexelWidth = mips[i].PhysicalWidth = max(1u, input->Width >> i);
        mips[i].TexelHeight = mips[i].PhysicalHeight = max(1u, input->Height >> i);
        mips[i].TexelDepth = mips[i].PhysicalDepth = 1;
    }
    D3D11DDIARG_CREATERESOURCE args = {};
    args.pMipInfoList = mips;
    args.pInitialDataUP = reinterpret_cast<const D3D10_DDIARG_SUBRESOURCE_UP *>(initial);
    args.ResourceDimension = input->MiscFlags & D3D11_RESOURCE_MISC_TEXTURECUBE
            ? D3D10DDIRESOURCE_TEXTURECUBE : D3D10DDIRESOURCE_TEXTURE2D;
    args.Usage = input->Usage;
    args.BindFlags = input->BindFlags & ~D3D11_BIND_UNORDERED_ACCESS;
    if (input->BindFlags & D3D11_BIND_UNORDERED_ACCESS) args.BindFlags |= 0x100;
    args.MapFlags = input->CPUAccessFlags >> 16;
    args.MiscFlags = NativeDriverMiscFlags(input->MiscFlags);
    BOOL shared_present = NativePresentBindings(&args, present, primary, wddm20 && !ddi11_1);
    args.Format = input->Format;
    args.SampleDesc = input->SampleDesc;
    args.MipLevels = mip_count;
    args.ArraySize = input->ArraySize;
    if (input->MiscFlags & D3D11_RESOURCE_MISC_TEXTURECUBE) args.ArraySize -= input->ArraySize % 6;
    SIZE_T size = functions.pfnCalcPrivateResourceSize(driver_device, &args);
    texture->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    texture->mapped = static_cast<BYTE *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, mip_count * input->ArraySize));
    if (!texture->handle.pDrvPrivate || !texture->mapped) { texture->Release(); return E_OUTOFMEMORY; }
    NativeProjectedTextureData projected = {{native_shared_texture_signature, 1, texture->desc}, display_luid};
    NativeSharedTextureData &shared_data = projected.texture;
    D3DKMT_CREATEALLOCATIONFLAGS allocation_flags = {};
    allocation_flags.CreateShared = !!(input->MiscFlags & (D3D11_RESOURCE_MISC_SHARED
            | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX)) || shared_present;
    allocation_flags.NtSecuritySharing = !!(input->MiscFlags & D3D11_RESOURCE_MISC_SHARED_NTHANDLE);
    if (allocation_flags.CreateShared && !(input->MiscFlags & D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX))
        shared_data.desc.MiscFlags |= D3D11_RESOURCE_MISC_SHARED;
    if (shared_present) shared_data.desc.BindFlags |= D3D11_BIND_SHADER_RESOURCE;
    if ((input->MiscFlags & D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX) && (input->MiscFlags & D3D11_RESOURCE_MISC_SHARED_NTHANDLE))
    {
        HRESULT keyed_hr = NativeCreateNtKeyedMutex(km_device, &texture->keyed_mutex, &texture->dxgi_keyed_mutex.sync);
        if (FAILED(keyed_hr)) { texture->Release(); return keyed_hr; }
    }
    else if (input->MiscFlags & D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX)
    {
        HRESULT keyed_hr = NativeCreateKeyedMutex(km_device, &texture->keyed_mutex, &texture->dxgi_keyed_mutex.sync,
                &shared_data.keyed_mutex, &shared_data.keyed_sync);
        if (FAILED(keyed_hr)) { texture->Release(); return keyed_hr; }
    }
    bool expose_display = allocation_flags.CreateShared && !present && (display_luid.LowPart || display_luid.HighPart);
    HRESULT hr = register_resource(runtime_device, texture->runtime_handle.handle, allocation_flags, &projected,
            expose_display ? sizeof(projected) : sizeof(shared_data));
    if (FAILED(hr))
    {
        WARN("Failed to register native texture, hr %#lx.\n", hr);
        texture->Release();
        return hr;
    }
    texture->registered = true;
    BeginCall();
    functions.pfnCreateResource(driver_device, &args, texture->handle, texture->runtime_handle);
    hr = operation_error;
    if (FAILED(hr)) { texture->Release(); return hr; }
    texture->created = true;
    *out = texture;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeDevice::OpenSharedResource(HANDLE shared, REFIID iid, void **out)
{
    if (!out) return E_INVALIDARG;
    *out = NULL;
    ULONG_PTR value = reinterpret_cast<ULONG_PTR>(shared);
    if (!value || value > ~0u) return E_INVALIDARG;
    return OpenSharedTexture(NULL, static_cast<D3DKMT_HANDLE>(value), iid, out);
}

static bool NativeAllocateMapped(NativeTexture1D *texture, UINT subresources)
{
    texture->mapped = static_cast<BYTE *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, subresources));
    return texture->mapped != NULL;
}
static bool NativeAllocateMapped(NativeTexture3D *texture, UINT subresources)
{
    texture->mapped = static_cast<BYTE *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, subresources));
    return texture->mapped != NULL;
}
static bool NativeAllocateMapped(NativeBuffer *, UINT) { return true; }

template<class Object, class Desc>
static HRESULT NativeOpenSharedObject(NativeDevice *device, D3DKMT_OPENRESOURCE &open, const Desc &desc,
        UINT subresources, D3DKMT_HANDLE keyed_mutex, D3DKMT_HANDLE keyed_sync, REFIID iid, void **out)
{
    Object *object = new Object(device);
    if (!object) return E_OUTOFMEMORY;
    if (!object->runtime_handle.handle) { object->Release(); return E_OUTOFMEMORY; }
    object->desc = desc;
    if (desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) object->usage |= DXGI_USAGE_SHADER_INPUT;
    if (desc.BindFlags & D3D11_BIND_RENDER_TARGET) object->usage |= DXGI_USAGE_RENDER_TARGET_OUTPUT;
    if (desc.BindFlags & D3D11_BIND_UNORDERED_ACCESS) object->usage |= DXGI_USAGE_UNORDERED_ACCESS;
    D3D10DDIARG_OPENRESOURCE args = {};
    args.NumAllocations = open.NumAllocations;
    args.pOpenAllocationInfo = open.pOpenAllocationInfo;
    args.hKMResource.handle = open.hResource;
    args.pPrivateDriverData = open.pResourcePrivateDriverData;
    args.PrivateDriverDataSize = open.ResourcePrivateDriverDataSize;
    SIZE_T size = device->functions.pfnCalcPrivateOpenedResourceSize(device->driver_device, &args);
    object->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!object->handle.pDrvPrivate || !NativeAllocateMapped(object, subresources)) { object->Release(); return E_OUTOFMEMORY; }
    HRESULT hr = device->adopt_resource(device->runtime_device, object->runtime_handle.handle, open.hResource,
            open.hGlobalShare, open.NumAllocations == 1 ? open.pOpenAllocationInfo[0].hAllocation : 0);
    if (FAILED(hr)) { object->Release(); return hr; }
    open.hResource = 0;
    object->registered = true;
    device->BeginCall();
    device->functions.pfnOpenResource(device->driver_device, &args, object->handle, object->runtime_handle);
    hr = device->operation_error;
    if (FAILED(hr)) NativeDestroyFailedOpenResource(device, object->runtime_handle);
    if (SUCCEEDED(hr))
    {
        object->created = true;
        if (keyed_mutex)
            hr = NativeOpenKeyedMutex(keyed_mutex, keyed_sync, &object->keyed_mutex, &object->dxgi_keyed_mutex.sync);
        if (SUCCEEDED(hr)) hr = object->QueryInterface(iid, out);
    }
    object->Release();
    return hr;
}

HRESULT NativeDevice::OpenSharedResourceData(D3DKMT_OPENRESOURCE &open, const NativeSharedResourceData &data,
        REFIID iid, void **out)
{
    if (data.signature != native_shared_resource_signature || data.version != 1) return DXGI_ERROR_UNSUPPORTED;
    switch (data.dimension)
    {
        case D3D11_RESOURCE_DIMENSION_BUFFER:
            return NativeOpenSharedObject<NativeBuffer>(this, open, data.desc.buffer, 1, data.keyed_mutex, data.keyed_sync, iid, out);
        case D3D11_RESOURCE_DIMENSION_TEXTURE1D:
            return NativeOpenSharedObject<NativeTexture1D>(this, open, data.desc.texture1d,
                    data.desc.texture1d.MipLevels * data.desc.texture1d.ArraySize, data.keyed_mutex, data.keyed_sync, iid, out);
        case D3D11_RESOURCE_DIMENSION_TEXTURE3D:
            return NativeOpenSharedObject<NativeTexture3D>(this, open, data.desc.texture3d,
                    data.desc.texture3d.MipLevels, data.keyed_mutex, data.keyed_sync, iid, out);
        default:
            return DXGI_ERROR_UNSUPPORTED;
    }
}

static bool NativeSharedHandleInvalid(NTSTATUS status)
{
    return status == STATUS_INVALID_HANDLE || status == STATUS_INVALID_PARAMETER || status == STATUS_OBJECT_TYPE_MISMATCH;
}

static bool NativeDescribeShared12(const Native12SharedObjectData &object, NativeSharedTextureData *texture,
        NativeSharedResourceData *resource)
{
    const D3D12_RESOURCE_DESC &desc = object.resource;
    const UINT bind = Native12SharedBindFlags(desc.Flags);
    const UINT misc = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;

    if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D)
    {
        resource->signature = native_shared_resource_signature;
        resource->version = 1;
    }
    switch (desc.Dimension)
    {
        case D3D12_RESOURCE_DIMENSION_BUFFER:
            if (desc.Width > ~0u) return false;
            resource->dimension = D3D11_RESOURCE_DIMENSION_BUFFER;
            resource->desc.buffer.ByteWidth = static_cast<UINT>(desc.Width);
            resource->desc.buffer.Usage = D3D11_USAGE_DEFAULT;
            resource->desc.buffer.BindFlags = bind;
            resource->desc.buffer.MiscFlags = misc;
            return true;
        case D3D12_RESOURCE_DIMENSION_TEXTURE1D:
            resource->dimension = D3D11_RESOURCE_DIMENSION_TEXTURE1D;
            resource->desc.texture1d.Width = static_cast<UINT>(desc.Width);
            resource->desc.texture1d.MipLevels = desc.MipLevels;
            resource->desc.texture1d.ArraySize = desc.DepthOrArraySize;
            resource->desc.texture1d.Format = desc.Format;
            resource->desc.texture1d.Usage = D3D11_USAGE_DEFAULT;
            resource->desc.texture1d.BindFlags = bind;
            resource->desc.texture1d.MiscFlags = misc;
            return true;
        case D3D12_RESOURCE_DIMENSION_TEXTURE2D:
            texture->signature = native_shared_texture_signature;
            texture->version = 1;
            texture->desc.Width = static_cast<UINT>(desc.Width);
            texture->desc.Height = desc.Height;
            texture->desc.MipLevels = desc.MipLevels;
            texture->desc.ArraySize = desc.DepthOrArraySize;
            texture->desc.Format = desc.Format;
            texture->desc.SampleDesc = desc.SampleDesc;
            texture->desc.Usage = D3D11_USAGE_DEFAULT;
            texture->desc.BindFlags = bind;
            texture->desc.MiscFlags = misc;
            return true;
        case D3D12_RESOURCE_DIMENSION_TEXTURE3D:
            resource->dimension = D3D11_RESOURCE_DIMENSION_TEXTURE3D;
            resource->desc.texture3d.Width = static_cast<UINT>(desc.Width);
            resource->desc.texture3d.Height = desc.Height;
            resource->desc.texture3d.Depth = desc.DepthOrArraySize;
            resource->desc.texture3d.MipLevels = desc.MipLevels;
            resource->desc.texture3d.Format = desc.Format;
            resource->desc.texture3d.Usage = D3D11_USAGE_DEFAULT;
            resource->desc.texture3d.BindFlags = bind;
            resource->desc.texture3d.MiscFlags = misc;
            return true;
        default:
            return false;
    }
}

HRESULT NativeDevice::OpenSharedTexture(HANDLE nt_handle, D3DKMT_HANDLE global, REFIID iid, void **out, bool on12_wrap)
{
    if (!functions.pfnCalcPrivateOpenedResourceSize || !functions.pfnOpenResource) return E_NOTIMPL;
    NativeLock guard(this);
    D3DKMT_QUERYRESOURCEINFO query = {};
    query.hDevice = km_device;
    query.hGlobalShare = global;
    HRESULT hr;
    if (nt_handle)
    {
        D3DKMT_QUERYRESOURCEINFOFROMNTHANDLE nt_query = {};
        nt_query.hDevice = km_device;
        nt_query.hNtHandle = nt_handle;
        NTSTATUS status = D3DKMTQueryResourceInfoFromNtHandle(&nt_query);
        hr = NativeSharedHandleInvalid(status) ? E_INVALIDARG : StatusToHresult(status);
        query.PrivateRuntimeDataSize = nt_query.PrivateRuntimeDataSize;
        query.TotalPrivateDriverDataSize = nt_query.TotalPrivateDriverDataSize;
        query.ResourcePrivateDriverDataSize = nt_query.ResourcePrivateDriverDataSize;
        query.NumAllocations = nt_query.NumAllocations;
    }
    else
    {
        NTSTATUS status = D3DKMTQueryResourceInfo(&query);
        hr = NativeSharedHandleInvalid(status) ? E_INVALIDARG : StatusToHresult(status);
    }
    if (FAILED(hr)) return hr;
    if ((query.PrivateRuntimeDataSize != sizeof(NativeSharedTextureData)
            && query.PrivateRuntimeDataSize != sizeof(NativeProjectedTextureData)
            && query.PrivateRuntimeDataSize != sizeof(NativeSharedResourceData)
            && query.PrivateRuntimeDataSize != sizeof(Native12SharedObjectData)
            && query.PrivateRuntimeDataSize != sizeof(DWM_DX_SHARED_SURFACE_INFO)) || !query.NumAllocations
            || query.NumAllocations > ~0u / sizeof(D3DDDI_OPENALLOCATIONINFO)) return DXGI_ERROR_UNSUPPORTED;
    NativeProjectedTextureData projected = {};
    NativeSharedTextureData &data = projected.texture;
    NativeSharedResourceData resource_data = {};
    Native12SharedObjectData object12 = {};
    DWM_DX_SHARED_SURFACE_INFO composition_data = {};
    bool other_dimension = query.PrivateRuntimeDataSize == sizeof(resource_data);
    D3DKMT_OPENRESOURCE open = {};
    open.hDevice = km_device;
    open.hGlobalShare = query.hGlobalShare;
    open.NumAllocations = query.NumAllocations;
    open.pPrivateRuntimeData = query.PrivateRuntimeDataSize == sizeof(data) || query.PrivateRuntimeDataSize == sizeof(projected)
            ? static_cast<void *>(&projected)
            : query.PrivateRuntimeDataSize == sizeof(resource_data) ? static_cast<void *>(&resource_data)
            : query.PrivateRuntimeDataSize == sizeof(object12) ? static_cast<void *>(&object12)
            : static_cast<void *>(&composition_data);
    open.PrivateRuntimeDataSize = query.PrivateRuntimeDataSize;
    open.ResourcePrivateDriverDataSize = query.ResourcePrivateDriverDataSize;
    open.TotalPrivateDriverDataBufferSize = query.TotalPrivateDriverDataSize;
    open.pOpenAllocationInfo = static_cast<D3DDDI_OPENALLOCATIONINFO *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
            query.NumAllocations * sizeof(*open.pOpenAllocationInfo)));
    open.pResourcePrivateDriverData = HeapAlloc(GetProcessHeap(), 0, query.ResourcePrivateDriverDataSize ? query.ResourcePrivateDriverDataSize : 1);
    open.pTotalPrivateDriverDataBuffer = HeapAlloc(GetProcessHeap(), 0, query.TotalPrivateDriverDataSize ? query.TotalPrivateDriverDataSize : 1);
    NativeTexture2D *texture = NULL;
    D3DKMT_HANDLE opened_mutex = 0, opened_sync = 0;
    if (!open.pOpenAllocationInfo || !open.pResourcePrivateDriverData || !open.pTotalPrivateDriverDataBuffer)
        hr = E_OUTOFMEMORY;
    else if (nt_handle)
    {
        D3DKMT_OPENRESOURCEFROMNTHANDLE nt_open = {};
        nt_open.hDevice = km_device;
        nt_open.hNtHandle = nt_handle;
        nt_open.NumAllocations = open.NumAllocations;
        nt_open.pOpenAllocationInfo2 = static_cast<D3DDDI_OPENALLOCATIONINFO2 *>(HeapAlloc(GetProcessHeap(),
                HEAP_ZERO_MEMORY, open.NumAllocations * sizeof(*nt_open.pOpenAllocationInfo2)));
        nt_open.PrivateRuntimeDataSize = open.PrivateRuntimeDataSize;
        nt_open.pPrivateRuntimeData = open.pPrivateRuntimeData;
        nt_open.ResourcePrivateDriverDataSize = open.ResourcePrivateDriverDataSize;
        nt_open.pResourcePrivateDriverData = open.pResourcePrivateDriverData;
        nt_open.TotalPrivateDriverDataBufferSize = open.TotalPrivateDriverDataBufferSize;
        nt_open.pTotalPrivateDriverDataBuffer = open.pTotalPrivateDriverDataBuffer;
        if (!nt_open.pOpenAllocationInfo2)
            hr = E_OUTOFMEMORY;
        else if (SUCCEEDED(hr = StatusToHresult(D3DKMTOpenResourceFromNtHandle(&nt_open))))
        {
            open.hResource = nt_open.hResource;
            opened_mutex = nt_open.hKeyedMutex;
            opened_sync = nt_open.hSyncObject;
            open.TotalPrivateDriverDataBufferSize = nt_open.TotalPrivateDriverDataBufferSize;
            for (UINT i = 0; i < open.NumAllocations; ++i)
            {
                open.pOpenAllocationInfo[i].hAllocation = nt_open.pOpenAllocationInfo2[i].hAllocation;
                open.pOpenAllocationInfo[i].pPrivateDriverData = nt_open.pOpenAllocationInfo2[i].pPrivateDriverData;
                open.pOpenAllocationInfo[i].PrivateDriverDataSize = nt_open.pOpenAllocationInfo2[i].PrivateDriverDataSize;
            }
        }
        HeapFree(GetProcessHeap(), 0, nt_open.pOpenAllocationInfo2);
    }
    else
        hr = StatusToHresult(D3DKMTOpenResource(&open));
    if (SUCCEEDED(hr) && query.PrivateRuntimeDataSize == sizeof(object12))
    {
        if (!Native12ValidSharedObject(object12) || object12.type != NATIVE12_SHARED_RESOURCE
                || (!object12.d3d11_openable && !on12_wrap) || !NativeDescribeShared12(object12, &data, &resource_data))
            hr = E_INVALIDARG;
        other_dimension = object12.resource.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    }
    if (SUCCEEDED(hr) && other_dimension)
        hr = OpenSharedResourceData(open, resource_data, iid, out);
    else if (SUCCEEDED(hr))
    {
        /* A CPU-visible OS surface has a linear pitch; a producer's GPU
         * buffer has none, its layout being the driver's. */
        if (query.PrivateRuntimeDataSize == sizeof(composition_data)
                && composition_data.Magic == DWM_DX_SURFACE_INFO_MAGIC
                && composition_data.Format == DWM_DX_FORMAT_B8G8R8A8_UNORM
                && composition_data.Width <= D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION
                && ((composition_data.Version == DWM_DX_SURFACE_INFO_VERSION
                     && composition_data.Pitch >= composition_data.Width * 4)
                    || (composition_data.Version == DWM_DX_SURFACE_INFO_VERSION_GPU
                        && composition_data.Pitch == 0)))
        {
            /* This describes the shared surface. The miniport's private
             * allocation payload is still passed unchanged to OpenResource. */
            data.signature = native_shared_texture_signature;
            data.version = 1;
            data.desc.Width = composition_data.Width;
            data.desc.Height = composition_data.Height;
            data.desc.MipLevels = data.desc.ArraySize = data.desc.SampleDesc.Count = 1;
            data.desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            data.desc.Usage = D3D11_USAGE_DEFAULT;
            data.desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            data.desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
        }
        if (data.signature != native_shared_texture_signature || data.version != 1 || !data.desc.Width
                || !data.desc.Height || data.desc.Width > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION
                || data.desc.Height > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION
                || !data.desc.MipLevels || !data.desc.ArraySize
                || !data.desc.SampleDesc.Count || data.desc.SampleDesc.Count > D3D11_MAX_MULTISAMPLE_SAMPLE_COUNT
                || (data.desc.SampleDesc.Count > 1 && data.desc.MipLevels != 1)
                || !(data.desc.MiscFlags & (D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX)))
            hr = DXGI_ERROR_UNSUPPORTED;
        else if (!(texture = new NativeTexture2D(this)))
            hr = E_OUTOFMEMORY;
        else if (!texture->runtime_handle.handle)
            hr = E_OUTOFMEMORY;
        else
        {
            texture->desc = data.desc;
            if (data.desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) texture->usage |= DXGI_USAGE_SHADER_INPUT;
            if (data.desc.BindFlags & D3D11_BIND_RENDER_TARGET) texture->usage |= DXGI_USAGE_RENDER_TARGET_OUTPUT;
            D3D10DDIARG_OPENRESOURCE args = {};
            args.NumAllocations = open.NumAllocations;
            args.pOpenAllocationInfo = open.pOpenAllocationInfo;
            args.hKMResource.handle = open.hResource;
            args.pPrivateDriverData = open.pResourcePrivateDriverData;
            args.PrivateDriverDataSize = open.ResourcePrivateDriverDataSize;
            SIZE_T size = functions.pfnCalcPrivateOpenedResourceSize(driver_device, &args);
            texture->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
            texture->mapped = static_cast<BYTE *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
                    data.desc.MipLevels * data.desc.ArraySize));
            if (!texture->handle.pDrvPrivate || !texture->mapped)
                hr = E_OUTOFMEMORY;
            else if (SUCCEEDED(hr = adopt_resource(runtime_device, texture->runtime_handle.handle, open.hResource, open.hGlobalShare,
                    open.NumAllocations == 1 ? open.pOpenAllocationInfo[0].hAllocation : 0)))
            {
                open.hResource = 0;
                texture->registered = true;
                BeginCall();
                functions.pfnOpenResource(driver_device, &args, texture->handle, texture->runtime_handle);
                hr = operation_error;
                if (FAILED(hr)) NativeDestroyFailedOpenResource(this, texture->runtime_handle);
                if (SUCCEEDED(hr))
                {
                    texture->created = true;
                    if (opened_mutex)
                    {
                        texture->keyed_mutex = opened_mutex;
                        texture->dxgi_keyed_mutex.sync = opened_sync;
                        opened_mutex = opened_sync = 0;
                    }
                    else if (data.keyed_mutex)
                    {
                        hr = NativeOpenKeyedMutex(data.keyed_mutex, data.keyed_sync, &texture->keyed_mutex,
                                &texture->dxgi_keyed_mutex.sync);
                    }
                    if (SUCCEEDED(hr)) hr = texture->QueryInterface(iid, out);
                }
            }
        }
    }
    if (texture) texture->Release();
    NativeDestroySync(opened_sync);
    if (opened_mutex)
    {
        D3DKMT_DESTROYKEYEDMUTEX destroy = {};
        destroy.hKeyedMutex = opened_mutex;
        D3DKMTDestroyKeyedMutex(&destroy);
    }
    if (open.hResource)
    {
        D3DKMT_DESTROYALLOCATION destroy = {};
        destroy.hDevice = km_device;
        destroy.hResource = open.hResource;
        D3DKMTDestroyAllocation(&destroy);
    }
    HeapFree(GetProcessHeap(), 0, open.pOpenAllocationInfo);
    HeapFree(GetProcessHeap(), 0, open.pResourcePrivateDriverData);
    HeapFree(GetProcessHeap(), 0, open.pTotalPrivateDriverDataBuffer);
    return hr;
}

static bool NativeViewSliceRange(UINT first, UINT &count, UINT total)
{
    if (first >= total) return false;
    if (count == ~0u) count = total - first;
    return count && count <= total - first;
}

static DXGI_FORMAT NativeFormatFamily(DXGI_FORMAT format)
{
#define NATIVE_FORMAT_FAMILY(first, last) \
    if (format >= DXGI_FORMAT_##first##_TYPELESS && format <= DXGI_FORMAT_##last) return DXGI_FORMAT_##first##_TYPELESS
    NATIVE_FORMAT_FAMILY(R32G32B32A32, R32G32B32A32_SINT);
    NATIVE_FORMAT_FAMILY(R32G32B32, R32G32B32_SINT);
    NATIVE_FORMAT_FAMILY(R16G16B16A16, R16G16B16A16_SINT);
    NATIVE_FORMAT_FAMILY(R32G32, R32G32_SINT);
    NATIVE_FORMAT_FAMILY(R32G8X24, X32_TYPELESS_G8X24_UINT);
    NATIVE_FORMAT_FAMILY(R10G10B10A2, R10G10B10A2_UINT);
    NATIVE_FORMAT_FAMILY(R8G8B8A8, R8G8B8A8_SINT);
    NATIVE_FORMAT_FAMILY(R16G16, R16G16_SINT);
    NATIVE_FORMAT_FAMILY(R32, R32_SINT);
    NATIVE_FORMAT_FAMILY(R24G8, X24_TYPELESS_G8_UINT);
    NATIVE_FORMAT_FAMILY(R8G8, R8G8_SINT);
    NATIVE_FORMAT_FAMILY(R16, R16_SINT);
    NATIVE_FORMAT_FAMILY(R8, R8_SINT);
    NATIVE_FORMAT_FAMILY(BC1, BC1_UNORM_SRGB);
    NATIVE_FORMAT_FAMILY(BC2, BC2_UNORM_SRGB);
    NATIVE_FORMAT_FAMILY(BC3, BC3_UNORM_SRGB);
    NATIVE_FORMAT_FAMILY(BC4, BC4_SNORM);
    NATIVE_FORMAT_FAMILY(BC5, BC5_SNORM);
    NATIVE_FORMAT_FAMILY(BC6H, BC6H_SF16);
    NATIVE_FORMAT_FAMILY(BC7, BC7_UNORM_SRGB);
#undef NATIVE_FORMAT_FAMILY
    if (format == DXGI_FORMAT_B8G8R8A8_TYPELESS || format == DXGI_FORMAT_B8G8R8A8_UNORM
            || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) return DXGI_FORMAT_B8G8R8A8_TYPELESS;
    if (format == DXGI_FORMAT_B8G8R8X8_TYPELESS || format == DXGI_FORMAT_B8G8R8X8_UNORM
            || format == DXGI_FORMAT_B8G8R8X8_UNORM_SRGB) return DXGI_FORMAT_B8G8R8X8_TYPELESS;
    return DXGI_FORMAT_UNKNOWN;
}

static UINT NativeCompressedBlockBits(DXGI_FORMAT family)
{
    switch (family)
    {
        case DXGI_FORMAT_BC1_TYPELESS: case DXGI_FORMAT_BC4_TYPELESS: return 64;
        case DXGI_FORMAT_BC2_TYPELESS: case DXGI_FORMAT_BC3_TYPELESS: case DXGI_FORMAT_BC5_TYPELESS:
        case DXGI_FORMAT_BC6H_TYPELESS: case DXGI_FORMAT_BC7_TYPELESS: return 128;
        default: return 0;
    }
}

static UINT NativeBlockEdge(DXGI_FORMAT format)
{
    return NativeCompressedBlockBits(NativeFormatFamily(format)) ? 4 : 1;
}

static bool NativeCopyCompatible(DXGI_FORMAT dst, DXGI_FORMAT src, D3D_FEATURE_LEVEL level)
{
    if (dst == src) return true;
    DXGI_FORMAT dst_family = NativeFormatFamily(dst), src_family = NativeFormatFamily(src);
    if (dst_family != DXGI_FORMAT_UNKNOWN && dst_family == src_family) return true;
    if (level < D3D_FEATURE_LEVEL_10_1) return false;
    if (dst == DXGI_FORMAT_R9G9B9E5_SHAREDEXP || src == DXGI_FORMAT_R9G9B9E5_SHAREDEXP)
        return (dst == DXGI_FORMAT_R9G9B9E5_SHAREDEXP ? src_family : dst_family) == DXGI_FORMAT_R32_TYPELESS;
    UINT dst_block = NativeCompressedBlockBits(dst_family), src_block = NativeCompressedBlockBits(src_family);
    if (!dst_block == !src_block) return false;
    DXGI_FORMAT plain = dst_block ? src_family : dst_family;
    UINT block = dst_block ? dst_block : src_block;
    if (block == 64) return plain == DXGI_FORMAT_R16G16B16A16_TYPELESS || plain == DXGI_FORMAT_R32G32_TYPELESS;
    return plain == DXGI_FORMAT_R32G32B32A32_TYPELESS;
}

#define NATIVE_PLANE_OF_FORMAT (~0u)

/* The format of a view selects its plane; a plane the caller names has to be that one. */
static bool NativeViewPlane(DXGI_FORMAT texture, DXGI_FORMAT view, UINT requested, UINT *plane)
{
    bool planar = texture == DXGI_FORMAT_NV12 || texture == DXGI_FORMAT_NV11
            || texture == DXGI_FORMAT_P010 || texture == DXGI_FORMAT_P016;
    *plane = planar && (view == DXGI_FORMAT_R8G8_UNORM || view == DXGI_FORMAT_R8G8_UINT
            || view == DXGI_FORMAT_R16G16_UNORM || view == DXGI_FORMAT_R16G16_UINT
            || NativeChromaWordView(texture, view));
    return requested == NATIVE_PLANE_OF_FORMAT || requested == *plane;
}

static bool NativeViewFormatCompatible(const NativeTextureInfo &texture, DXGI_FORMAT format)
{
    DXGI_FORMAT family = NativeFormatFamily(format);
    if (format == DXGI_FORMAT_UNKNOWN || format == family) return false;
    if (texture.desc.Format == DXGI_FORMAT_NV12 || texture.desc.Format == DXGI_FORMAT_NV11)
        return format == DXGI_FORMAT_R8_UNORM || format == DXGI_FORMAT_R8_UINT
                || format == DXGI_FORMAT_R8G8_UNORM || format == DXGI_FORMAT_R8G8_UINT;
    if (texture.desc.Format == DXGI_FORMAT_P010 || texture.desc.Format == DXGI_FORMAT_P016)
        return format == DXGI_FORMAT_R16_UNORM || format == DXGI_FORMAT_R16_UINT
                || format == DXGI_FORMAT_R16G16_UNORM || format == DXGI_FORMAT_R16G16_UINT;
    if (texture.desc.Format == DXGI_FORMAT_AYUV || texture.desc.Format == DXGI_FORMAT_YUY2)
        return format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_R8G8B8A8_UINT
                || (texture.desc.Format == DXGI_FORMAT_YUY2 && format == DXGI_FORMAT_R8G8_B8G8_UNORM);
    if (texture.desc.Format == DXGI_FORMAT_Y410)
        return format == DXGI_FORMAT_R10G10B10A2_UNORM || format == DXGI_FORMAT_R10G10B10A2_UINT;
    if (texture.desc.Format == DXGI_FORMAT_Y416 || texture.desc.Format == DXGI_FORMAT_Y210
            || texture.desc.Format == DXGI_FORMAT_Y216)
        return format == DXGI_FORMAT_R16G16B16A16_UNORM || format == DXGI_FORMAT_R16G16B16A16_UINT;
    if (format == texture.desc.Format || family == texture.desc.Format) return true;
    /* DXGI back buffers allow the UNORM/sRGB view pair without a typeless
     * allocation. Ordinary fully typed resources do not allow this cast. */
    if (texture.dimension == D3D10DDIRESOURCE_TEXTURE2D)
    {
        NativeTexture2D *object = static_cast<NativeTexture2D *>(static_cast<ID3D11Texture2D *>(texture.resource));
        if ((object->usage & DXGI_USAGE_BACK_BUFFER) && family == NativeFormatFamily(texture.desc.Format))
        {
            DXGI_FORMAT unorm = family == DXGI_FORMAT_R8G8B8A8_TYPELESS ? DXGI_FORMAT_R8G8B8A8_UNORM
                    : family == DXGI_FORMAT_B8G8R8A8_TYPELESS ? DXGI_FORMAT_B8G8R8A8_UNORM
                    : family == DXGI_FORMAT_B8G8R8X8_TYPELESS ? DXGI_FORMAT_B8G8R8X8_UNORM : DXGI_FORMAT_UNKNOWN;
            DXGI_FORMAT srgb = family == DXGI_FORMAT_R8G8B8A8_TYPELESS ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB
                    : family == DXGI_FORMAT_B8G8R8A8_TYPELESS ? DXGI_FORMAT_B8G8R8A8_UNORM_SRGB
                    : family == DXGI_FORMAT_B8G8R8X8_TYPELESS ? DXGI_FORMAT_B8G8R8X8_UNORM_SRGB : DXGI_FORMAT_UNKNOWN;
            return unorm != DXGI_FORMAT_UNKNOWN && (format == unorm || format == srgb)
                    && (texture.desc.Format == unorm || texture.desc.Format == srgb);
        }
    }
    return false;
}

static bool NativeBufferViewRange(UINT first, UINT count, UINT stride, UINT bytes)
{
    /* Divide first to avoid overflowing either element-to-byte product. */
    return stride && count && first < bytes / stride && count <= bytes / stride - first;
}

static HRESULT NativeBufferViewStride(NativeDevice *device, DXGI_FORMAT format, bool target, UINT *stride)
{
    if (format == DXGI_FORMAT_UNKNOWN || format == NativeFormatFamily(format)) return E_INVALIDARG;
    UINT support = 0, rows = 0;
    HRESULT hr = device->CheckFormatSupport(format, &support);
    if (FAILED(hr)) return hr;
    if (!(support & D3D11_FORMAT_SUPPORT_BUFFER)
            || (target && !(support & D3D11_FORMAT_SUPPORT_RENDER_TARGET))
            || !NativeUploadFormat(format, 1, 1, stride, &rows) || rows != 1) return E_INVALIDARG;
    return S_OK;
}

/* The driver arguments of the newer interface take the plane from the device while a view is made. */
struct NativePlaneScope
{
    NativeDevice *device;
    NativePlaneScope(NativeDevice *object, UINT plane) : device(object) { device->plane_slice = plane; }
    ~NativePlaneScope() { device->plane_slice = 0; }
};

static HRESULT NativeBuildRenderTargetView(NativeDevice *device, ID3D11Resource *resource,
        const D3D10DDIARG_CREATERENDERTARGETVIEW &args, const D3D11_RENDER_TARGET_VIEW_DESC &desc, UINT plane, ID3D11RenderTargetView **out)
{
    if (!out) return S_FALSE;
    NativeLock guard(device);
    NativePlaneScope scope(device, plane);
    NativeRenderTargetView *view = new NativeRenderTargetView(device);
    if (!view) return E_OUTOFMEMORY;
    view->texture = resource;
    view->plane_slice = plane;
    NativeRetainResource(resource);
    view->resource_handle = args.hDrvResource;
    view->desc = desc;
    view->desc.Format = args.Format;
    SIZE_T size = device->functions.pfnCalcPrivateRenderTargetViewSize(device->driver_device, &args);
    view->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!view->handle.pDrvPrivate) { view->Release(); return E_OUTOFMEMORY; }
    D3D10DDI_HRTRENDERTARGETVIEW runtime_view = {view};
    device->BeginCall();
    device->functions.pfnCreateRenderTargetView(device->driver_device, &args, view->handle, runtime_view);
    HRESULT hr = device->operation_error;
    if (FAILED(hr)) { view->Release(); return hr; }
    view->created = true;
    *out = view;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateRenderTargetView(ID3D11Resource *resource,
        const D3D11_RENDER_TARGET_VIEW_DESC *input, ID3D11RenderTargetView **out)
{
    return CreateTargetView(resource, input, NATIVE_PLANE_OF_FORMAT, out);
}

HRESULT NativeDevice::CreateTargetView(ID3D11Resource *resource,
        const D3D11_RENDER_TARGET_VIEW_DESC *input, UINT plane, ID3D11RenderTargetView **out)
{
    if (out) *out = NULL;
    if (NativeTexture2D *texture = NativeTexture(resource, this))
        if (texture->read_only) return E_INVALIDARG;
    if (NativeBuffer *buffer = GetNativeBuffer(resource, this))
    {
        if (!input || input->ViewDimension != D3D11_RTV_DIMENSION_BUFFER
                || !(buffer->desc.BindFlags & D3D11_BIND_RENDER_TARGET)) return E_INVALIDARG;
        UINT stride = 0;
        HRESULT hr = NativeBufferViewStride(this, input->Format, true, &stride);
        if (FAILED(hr)) return hr;
        if (!NativeBufferViewRange(input->Buffer.FirstElement, input->Buffer.NumElements, stride, buffer->desc.ByteWidth))
            return E_INVALIDARG;
        D3D10DDIARG_CREATERENDERTARGETVIEW args = {};
        args.hDrvResource = buffer->handle;
        args.ResourceDimension = D3D10DDIRESOURCE_BUFFER;
        args.Format = input->Format;
        args.Buffer.FirstElement = input->Buffer.FirstElement;
        args.Buffer.NumElements = input->Buffer.NumElements;
        return NativeBuildRenderTargetView(this, resource, args, *input, 0, out);
    }
    NativeTextureInfo info;
    NativeTextureInfo *texture = GetNativeTexture(resource, this, &info);
    if (!texture || !(texture->desc.BindFlags & D3D11_BIND_RENDER_TARGET)) return E_INVALIDARG;
    D3D11_RENDER_TARGET_VIEW_DESC desc;
    ZeroMemory(&desc, sizeof(desc));
    if (input) desc = *input;
    else
    {
        desc.Format = texture->desc.Format;
        if (texture->dimension == D3D10DDIRESOURCE_TEXTURE1D)
        {
            desc.ViewDimension = texture->desc.ArraySize > 1 ? D3D11_RTV_DIMENSION_TEXTURE1DARRAY : D3D11_RTV_DIMENSION_TEXTURE1D;
            desc.Texture1DArray.ArraySize = texture->desc.ArraySize;
        }
        else if (texture->dimension == D3D10DDIRESOURCE_TEXTURE3D)
        {
            desc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE3D;
            desc.Texture3D.WSize = texture->depth;
        }
        else if (texture->desc.SampleDesc.Count > 1)
            desc.ViewDimension = texture->desc.ArraySize > 1 ? D3D11_RTV_DIMENSION_TEXTURE2DMSARRAY : D3D11_RTV_DIMENSION_TEXTURE2DMS;
        else
            desc.ViewDimension = texture->desc.ArraySize > 1 ? D3D11_RTV_DIMENSION_TEXTURE2DARRAY : D3D11_RTV_DIMENSION_TEXTURE2D;
        if (desc.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2DARRAY) desc.Texture2DArray.ArraySize = texture->desc.ArraySize;
        if (desc.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2DMSARRAY) desc.Texture2DMSArray.ArraySize = texture->desc.ArraySize;
    }
    D3D10DDIARG_CREATERENDERTARGETVIEW args = {};
    args.hDrvResource = texture->handle;
    args.Format = desc.Format == DXGI_FORMAT_UNKNOWN ? texture->desc.Format : desc.Format;
    if (!NativeViewFormatCompatible(*texture, args.Format)
            || !NativeViewPlane(texture->desc.Format, args.Format, plane, &plane)) return E_INVALIDARG;
    UINT support = 0;
    HRESULT format_status = CheckFormatSupport(args.Format, &support);
    if (FAILED(format_status)) return format_status;
    if (!(support & D3D11_FORMAT_SUPPORT_RENDER_TARGET)) return E_INVALIDARG;
    args.ResourceDimension = texture->dimension;
    if ((desc.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE1D || desc.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE1DARRAY)
            != (texture->dimension == D3D10DDIRESOURCE_TEXTURE1D)) return E_INVALIDARG;
    if ((desc.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE3D) != (texture->dimension == D3D10DDIRESOURCE_TEXTURE3D)) return E_INVALIDARG;
    switch (desc.ViewDimension)
    {
        /* 1D and 2D view unions have identical mip/array fields. */
        case D3D11_RTV_DIMENSION_TEXTURE1D:
        case D3D11_RTV_DIMENSION_TEXTURE2D:
            if (texture->desc.SampleDesc.Count != 1) return E_INVALIDARG;
            args.Tex2D.MipSlice = desc.Texture2D.MipSlice;
            args.Tex2D.ArraySize = 1;
            break;
        case D3D11_RTV_DIMENSION_TEXTURE1DARRAY:
        case D3D11_RTV_DIMENSION_TEXTURE2DARRAY:
            if (texture->desc.SampleDesc.Count != 1) return E_INVALIDARG;
            if (!NativeViewSliceRange(desc.Texture2DArray.FirstArraySlice, desc.Texture2DArray.ArraySize,
                    texture->desc.ArraySize)) return E_INVALIDARG;
            args.Tex2D.MipSlice = desc.Texture2DArray.MipSlice;
            args.Tex2D.FirstArraySlice = desc.Texture2DArray.FirstArraySlice;
            args.Tex2D.ArraySize = desc.Texture2DArray.ArraySize;
            break;
        case D3D11_RTV_DIMENSION_TEXTURE2DMS:
            args.Tex2D.ArraySize = 1;
            break;
        case D3D11_RTV_DIMENSION_TEXTURE2DMSARRAY:
            if (!NativeViewSliceRange(desc.Texture2DMSArray.FirstArraySlice, desc.Texture2DMSArray.ArraySize,
                    texture->desc.ArraySize)) return E_INVALIDARG;
            args.Tex2D.FirstArraySlice = desc.Texture2DMSArray.FirstArraySlice;
            args.Tex2D.ArraySize = desc.Texture2DMSArray.ArraySize;
            break;
        case D3D11_RTV_DIMENSION_TEXTURE3D:
        {
            UINT mip = desc.Texture3D.MipSlice;
            if (mip >= texture->desc.MipLevels) return E_INVALIDARG;
            UINT depth = max(1u, texture->depth >> mip);
            if (desc.Texture3D.FirstWSlice >= depth) return E_INVALIDARG;
            if (desc.Texture3D.WSize == ~0u) desc.Texture3D.WSize = depth - desc.Texture3D.FirstWSlice;
            if (!desc.Texture3D.WSize || desc.Texture3D.WSize > depth - desc.Texture3D.FirstWSlice) return E_INVALIDARG;
            args.Tex3D.MipSlice = mip;
            args.Tex3D.FirstW = desc.Texture3D.FirstWSlice;
            args.Tex3D.WSize = desc.Texture3D.WSize;
            break;
        }
        default: return E_INVALIDARG;
    }
    if (texture->dimension != D3D10DDIRESOURCE_TEXTURE3D && (args.Tex2D.MipSlice >= texture->desc.MipLevels || !args.Tex2D.ArraySize
            || args.Tex2D.FirstArraySlice >= texture->desc.ArraySize
            || args.Tex2D.ArraySize > texture->desc.ArraySize - args.Tex2D.FirstArraySlice)) return E_INVALIDARG;
    return NativeBuildRenderTargetView(this, resource, args, desc, plane, out);
}

static bool NativeDisplayFormat(DXGI_FORMAT format);

struct NATIVE_FORMAT_REQUIREMENT
{
    DXGI_FORMAT Format;
    UINT Support[3];
    UINT Allowed[3];
    UINT RequiredLevels;
};

struct NATIVE_LEVEL9_FORMAT
{
    DXGI_FORMAT Format;
    UINT Required[3];
    UINT Allowed[3];
    UINT Optional;
};

#include "native_formats.inl"

/* Back-buffer cast and encoder have no list column. */
static const UINT NativeFormatListedSupport = ~(D3D11_FORMAT_SUPPORT_BACK_BUFFER_CAST
        | D3D11_FORMAT_SUPPORT_VIDEO_ENCODER);

/* No public header names this bit of D3D11_FORMAT_SUPPORT. */
#define NATIVE_FORMAT_SUPPORT_CAPTURE 0x80000000u

static const UINT NativeFormatVideoSupport = D3D11_FORMAT_SUPPORT_DECODER_OUTPUT
        | D3D11_FORMAT_SUPPORT_VIDEO_PROCESSOR_OUTPUT | D3D11_FORMAT_SUPPORT_VIDEO_PROCESSOR_INPUT;

/* A feature level requires its video bits from hardware only; a software adapter reports what its driver does. */
static UINT NativeListedFormatSupport(DXGI_FORMAT format, D3D_FEATURE_LEVEL level, UINT support, bool refused, bool software)
{
    const UINT required = software ? ~NativeFormatVideoSupport : ~0u;
    if (level < D3D_FEATURE_LEVEL_10_0)
    {
        UINT column = level >= D3D_FEATURE_LEVEL_9_3 ? 2 : level >= D3D_FEATURE_LEVEL_9_2 ? 1 : 0;

        for (const NATIVE_LEVEL9_FORMAT &entry : NativeLevel9Formats)
        {
            if (entry.Format == format && entry.Optional && refused) return 0;
            if (entry.Format == format) return (support & entry.Allowed[column]) | (entry.Required[column] & required);
        }
        return 0;
    }
    UINT index = level >= D3D_FEATURE_LEVEL_11_0 ? 2 : level >= D3D_FEATURE_LEVEL_10_1 ? 1 : 0;
    const NATIVE_FORMAT_REQUIREMENT *found = NULL;
    for (const NATIVE_FORMAT_REQUIREMENT &entry : NativeFormatRequirements)
    {
        if (entry.Format == format) found = &entry;
    }
    if (format <= DXGI_FORMAT_B4G4R4A4_UNORM)
        support &= ~NativeFormatListedSupport | (found ? found->Allowed[index] : 0);
    if (found && !(found->RequiredLevels & (1u << index)) && refused) return 0;
    if (found) support |= found->Support[index] & required;
    const UINT mip_generation = D3D11_FORMAT_SUPPORT_RENDER_TARGET | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE | D3D11_FORMAT_SUPPORT_MIP;
    if ((support & mip_generation) == mip_generation) support |= D3D11_FORMAT_SUPPORT_MIP_AUTOGEN;
    return support;
}

static UINT NativeProcessVaBits(D3DKMT_HANDLE adapter)
{
    const UINT unknown = 38;
    D3DKMT_WDDM_2_0_CAPS caps = {};
    D3DKMT_QUERYADAPTERINFO query = {};
    UINT bits = 64;

    query.hAdapter = adapter;
    query.Type = KMTQAITYPE_WDDM_2_0_CAPS;
    query.pPrivateDriverData = &caps;
    query.PrivateDriverDataSize = sizeof(caps);
    if (!adapter || !NT_SUCCESS(D3DKMTQueryAdapterInfo(&query))) return unknown;
    if (caps.IoMmuSupported)
    {
        SYSTEM_INFO info;
        GetSystemInfo(&info);
        bits = 0;
        for (ULONG_PTR highest = reinterpret_cast<ULONG_PTR>(info.lpMaximumApplicationAddress); highest; highest >>= 1)
            ++bits;
    }
    if (caps.GpuMmuSupported)
    {
        /* TODO: take the smallest address size of every linked adapter; only the first one is asked */
        D3DKMT_QUERY_GPUMMU_CAPS mmu = {};
        query.Type = KMTQAITYPE_QUERY_GPUMMU_CAPS;
        query.pPrivateDriverData = &mmu;
        query.PrivateDriverDataSize = sizeof(mmu);
        if (!NT_SUCCESS(D3DKMTQueryAdapterInfo(&query))) return unknown;
        bits = min(bits, mmu.Caps.VirtualAddressBitCount);
    }
    return bits;
}

static bool NativeVideoFormat(DXGI_FORMAT format)
{
    return (format >= DXGI_FORMAT_AYUV && format <= DXGI_FORMAT_A8P8) || (format >= DXGI_FORMAT_P208 && format <= DXGI_FORMAT_V408);
}

static bool NativeLogicOpFormat(DXGI_FORMAT format)
{
    switch (format)
    {
        case DXGI_FORMAT_R32G32B32A32_UINT: case DXGI_FORMAT_R32G32B32_UINT:
        case DXGI_FORMAT_R16G16B16A16_UINT: case DXGI_FORMAT_R32G32_UINT:
        case DXGI_FORMAT_R10G10B10A2_UINT: case DXGI_FORMAT_R8G8B8A8_UINT:
        case DXGI_FORMAT_R16G16_UINT: case DXGI_FORMAT_R32_UINT:
        case DXGI_FORMAT_R8G8_UINT: case DXGI_FORMAT_R16_UINT: case DXGI_FORMAT_R8_UINT:
            return true;
        default:
            return false;
    }
}

static bool NativeTiledFormat(DXGI_FORMAT format)
{
    if (format > DXGI_FORMAT_B4G4R4A4_UNORM || (format >= DXGI_FORMAT_AYUV && format <= DXGI_FORMAT_A8P8))
        return false;
    switch (format)
    {
        case DXGI_FORMAT_R32G32B32_TYPELESS: case DXGI_FORMAT_R32G32B32_FLOAT:
        case DXGI_FORMAT_R32G32B32_UINT: case DXGI_FORMAT_R32G32B32_SINT:
        case DXGI_FORMAT_R32G8X24_TYPELESS: case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
        case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS: case DXGI_FORMAT_X32_TYPELESS_G8X24_UINT:
        case DXGI_FORMAT_R24G8_TYPELESS: case DXGI_FORMAT_D24_UNORM_S8_UINT:
        case DXGI_FORMAT_R24_UNORM_X8_TYPELESS: case DXGI_FORMAT_X24_TYPELESS_G8_UINT:
        case DXGI_FORMAT_R1_UNORM: case DXGI_FORMAT_R8G8_B8G8_UNORM: case DXGI_FORMAT_G8R8_G8B8_UNORM:
            return false;
        default:
            return true;
    }
}

static bool NativeDisplayableFormat(DXGI_FORMAT format)
{
    return format == DXGI_FORMAT_R16G16B16A16_FLOAT || format == DXGI_FORMAT_R10G10B10A2_UNORM
            || format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM
            || format == DXGI_FORMAT_NV12 || format == DXGI_FORMAT_P010 || format == DXGI_FORMAT_YUY2;
}

static bool NativeIntegerFormat(DXGI_FORMAT format)
{
    switch (format)
    {
        case DXGI_FORMAT_R32G32B32A32_UINT: case DXGI_FORMAT_R32G32B32A32_SINT:
        case DXGI_FORMAT_R32G32B32_UINT: case DXGI_FORMAT_R32G32B32_SINT:
        case DXGI_FORMAT_R16G16B16A16_UINT: case DXGI_FORMAT_R16G16B16A16_SINT:
        case DXGI_FORMAT_R32G32_UINT: case DXGI_FORMAT_R32G32_SINT:
        case DXGI_FORMAT_X32_TYPELESS_G8X24_UINT: case DXGI_FORMAT_R10G10B10A2_UINT:
        case DXGI_FORMAT_R8G8B8A8_UINT: case DXGI_FORMAT_R8G8B8A8_SINT:
        case DXGI_FORMAT_R16G16_UINT: case DXGI_FORMAT_R16G16_SINT:
        case DXGI_FORMAT_R32_UINT: case DXGI_FORMAT_R32_SINT: case DXGI_FORMAT_X24_TYPELESS_G8_UINT:
        case DXGI_FORMAT_R8G8_UINT: case DXGI_FORMAT_R8G8_SINT:
        case DXGI_FORMAT_R16_UINT: case DXGI_FORMAT_R16_SINT:
        case DXGI_FORMAT_R8_UINT: case DXGI_FORMAT_R8_SINT:
            return true;
        default:
            return false;
    }
}

static bool NativeSnormFormat(DXGI_FORMAT format)
{
    switch (format)
    {
        case DXGI_FORMAT_R16G16B16A16_SNORM: case DXGI_FORMAT_R8G8B8A8_SNORM:
        case DXGI_FORMAT_R16G16_SNORM: case DXGI_FORMAT_R8G8_SNORM:
        case DXGI_FORMAT_R16_SNORM: case DXGI_FORMAT_R8_SNORM:
            return true;
        default:
            return false;
    }
}

static bool NativeTexture1DFormat(DXGI_FORMAT format)
{
    if (format == DXGI_FORMAT_R1_UNORM || format == DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM) return false;
    return format <= DXGI_FORMAT_G8R8_G8B8_UNORM
            || (format >= DXGI_FORMAT_B5G6R5_UNORM && format <= DXGI_FORMAT_B8G8R8X8_UNORM_SRGB)
            || format == DXGI_FORMAT_B4G4R4A4_UNORM;
}

static bool NativeKnownFormat(DXGI_FORMAT format)
{
    return static_cast<UINT>(format) <= DXGI_FORMAT_B4G4R4A4_UNORM && format != DXGI_FORMAT_R1_UNORM;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CheckFormatSupport(DXGI_FORMAT format, UINT *support)
{
    if (!support) return E_INVALIDARG;
    *support = 0;
    if (!NativeKnownFormat(format)) return E_FAIL;
    if (format == DXGI_FORMAT_UNKNOWN)
    {
        if (feature_level < D3D_FEATURE_LEVEL_10_0) return E_FAIL;
        *support = D3D11_FORMAT_SUPPORT_BUFFER | D3D11_FORMAT_SUPPORT_CPU_LOCKABLE;
        return S_OK;
    }
    if (!functions.pfnCheckFormatSupport) return E_NOTIMPL;
    NativeLock guard(this);
    BeginCall();
    UINT ddi_support = 0;
    functions.pfnCheckFormatSupport(driver_device, format, &ddi_support);
    if (FAILED(operation_error)) return operation_error;
    /* The DDI describes format capabilities; API dimension/use flags are
     * derived by the runtime, rather than exposed as the DDI bit mask. */
    bool integer = NativeIntegerFormat(format);
    if ((ddi_support & 0x1) && !integer) *support |= D3D11_FORMAT_SUPPORT_SHADER_SAMPLE;
    if (ddi_support & 0x2) *support |= D3D11_FORMAT_SUPPORT_RENDER_TARGET;
    if ((ddi_support & 0x4) && !integer && (feature_level >= D3D_FEATURE_LEVEL_10_1 || !NativeSnormFormat(format)))
        *support |= D3D11_FORMAT_SUPPORT_BLENDABLE;
    if (composition_only)
    {
        if (!*support) return E_FAIL;
        *support |= D3D11_FORMAT_SUPPORT_TEXTURE2D | D3D11_FORMAT_SUPPORT_CPU_LOCKABLE;
        return S_OK;
    }
    if (ddi_support & 0x8) *support |= D3D11_FORMAT_SUPPORT_MULTISAMPLE_RENDERTARGET;
    if (ddi_support & 0x10) *support |= D3D11_FORMAT_SUPPORT_MULTISAMPLE_LOAD;
    /* Core vertex formats are required by feature level 10.0 and later.
     * CheckFormatSupport's DDI vertex bit describes additional format support;
     * it is not a complete list of the runtime's input-assembler capabilities.
     * In particular, Intel returns only SHADER_SAMPLE for R32G32B32_FLOAT. */
    if (NativeVertexFormatSize(format) || (ddi_support & D3D11_1DDI_FORMAT_SUPPORT_VERTEX_BUFFER))
        *support |= D3D11_FORMAT_SUPPORT_IA_VERTEX_BUFFER;
    if (format == DXGI_FORMAT_R16_UINT || format == DXGI_FORMAT_R32_UINT)
        *support |= D3D11_FORMAT_SUPPORT_IA_INDEX_BUFFER;
    if ((ddi_support & D3D11_1DDI_FORMAT_SUPPORT_UAV_WRITES)
            || (feature_level >= D3D_FEATURE_LEVEL_11_0 && NativeTypedUavFormat(format)))
        *support |= D3D11_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW;
    if (NativeBufferFormatSize(format) || (ddi_support & D3D11_1DDI_FORMAT_SUPPORT_BUFFER))
        *support |= D3D11_FORMAT_SUPPORT_BUFFER | D3D11_FORMAT_SUPPORT_SHADER_LOAD;
    if (ddi_support & 0x4000) *support |= D3D11_FORMAT_SUPPORT_SHADER_GATHER;
    if (!(ddi_support & 0x80000000) && (ddi_support & 0x7))
    {
        *support |= D3D11_FORMAT_SUPPORT_TEXTURE2D | D3D11_FORMAT_SUPPORT_TEXTURECUBE
                | D3D11_FORMAT_SUPPORT_MIP | D3D11_FORMAT_SUPPORT_SHADER_LOAD;
        bool block_compressed = (format >= DXGI_FORMAT_BC1_TYPELESS && format <= DXGI_FORMAT_BC5_SNORM)
                || (format >= DXGI_FORMAT_BC6H_TYPELESS && format <= DXGI_FORMAT_BC7_UNORM_SRGB);
        bool depth_stencil = NativeDepthResourceFormat(format) != DXGI_FORMAT_UNKNOWN
                || (format >= DXGI_FORMAT_R32G8X24_TYPELESS && format <= DXGI_FORMAT_X32_TYPELESS_G8X24_UINT)
                || (format >= DXGI_FORMAT_R24G8_TYPELESS && format <= DXGI_FORMAT_X24_TYPELESS_G8_UINT);
        if (!block_compressed && !depth_stencil) *support |= D3D11_FORMAT_SUPPORT_TEXTURE3D;
    }
    /* The DDI has no depth-stencil bit. For a supported typed depth format,
     * its output-merger role follows from the format itself. */
    if (!(ddi_support & 0x80000000) && NativeDepthResourceFormat(format) != DXGI_FORMAT_UNKNOWN)
        *support |= D3D11_FORMAT_SUPPORT_DEPTH_STENCIL | D3D11_FORMAT_SUPPORT_TEXTURE2D | D3D11_FORMAT_SUPPORT_MIP;
    if (*support & D3D11_FORMAT_SUPPORT_TEXTURE2D)
    {
        if (NativeTexture1DFormat(format)) *support |= D3D11_FORMAT_SUPPORT_TEXTURE1D;
        if (format != DXGI_FORMAT_NV12) *support |= D3D11_FORMAT_SUPPORT_CPU_LOCKABLE;
    }
    if (NativeDisplayFormat(format) && (*support & D3D11_FORMAT_SUPPORT_RENDER_TARGET))
        *support |= D3D11_FORMAT_SUPPORT_DISPLAY;
    if (ddi_support & D3D11_1DDI_FORMAT_SUPPORT_DECODER_OUTPUT) *support |= D3D11_FORMAT_SUPPORT_DECODER_OUTPUT;
    if (ddi_support & D3D11_1DDI_FORMAT_SUPPORT_VIDEO_PROCESSOR_OUTPUT) *support |= D3D11_FORMAT_SUPPORT_VIDEO_PROCESSOR_OUTPUT;
    if (ddi_support & D3D11_1DDI_FORMAT_SUPPORT_VIDEO_PROCESSOR_INPUT) *support |= D3D11_FORMAT_SUPPORT_VIDEO_PROCESSOR_INPUT;
    *support = NativeListedFormatSupport(format, feature_level, *support,
            ddi_support == D3D10_DDI_FORMAT_SUPPORT_NOT_SUPPORTED, software_render);
    if (!(*support & D3D11_FORMAT_SUPPORT_RENDER_TARGET)) *support &= ~D3D11_FORMAT_SUPPORT_BLENDABLE;
    const bool video_format = format >= DXGI_FORMAT_AYUV && format <= DXGI_FORMAT_NV11;
    const bool encoder_format = video_format || (feature_level >= D3D_FEATURE_LEVEL_11_1 && NativeDisplayFormat(format));
    if ((ddi_support & D3D11_1DDI_FORMAT_SUPPORT_VIDEO_ENCODER) && encoder_format) *support |= D3D11_FORMAT_SUPPORT_VIDEO_ENCODER;
    if ((ddi_support & D3D11_1DDI_FORMAT_SUPPORT_CAPTURE) && video_format) *support |= NATIVE_FORMAT_SUPPORT_CAPTURE;
    if ((*support & D3D11_FORMAT_SUPPORT_DISPLAY) && (format == DXGI_FORMAT_R8G8B8A8_UNORM
            || format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || format == DXGI_FORMAT_R10G10B10A2_UNORM
            || format == DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM
            || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB))
        *support |= D3D11_FORMAT_SUPPORT_BACK_BUFFER_CAST;
    return *support ? S_OK : E_FAIL;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CheckMultisampleQualityLevels(DXGI_FORMAT format, UINT samples, UINT *quality)
{
    if (!quality || !NativeKnownFormat(format) || (feature_level < D3D_FEATURE_LEVEL_11_0
            && format >= DXGI_FORMAT_BC6H_TYPELESS && format <= DXGI_FORMAT_BC7_UNORM_SRGB)) return E_INVALIDARG;
    if (samples == 1) { *quality = 1; return S_OK; }
    *quality = 0;
    if (!samples || samples > D3D11_MAX_MULTISAMPLE_SAMPLE_COUNT) return E_FAIL;
    if (!functions.pfnCheckMultisampleQualityLevels) return E_NOTIMPL;
    NativeLock guard(this);
    UINT levels = 0;
    BeginCall();
    functions.pfnCheckMultisampleQualityLevels(driver_device, format, samples, &levels);
    *quality = min(levels, 0x80000000u);
    return S_OK;
}

static bool NativeFeatureData(void *data, UINT size, SIZE_T expected)
{
    return data && size == expected;
}

/* The D3D11.1 and later DDIs bind constant buffer ranges; the 11.0 DDI cannot */
static PFND3D11_1DDI_SETCONSTANTBUFFERS NativeRangedConstantBuffers(NativeDevice *device, UINT stage)
{
    if (device->ddi11_1)
    {
        const D3D11_1DDI_DEVICEFUNCS &f = device->ddi11_1_functions;
        return stage == 0 ? f.pfnVsSetConstantBuffers : stage == 1 ? f.pfnPsSetConstantBuffers
                : stage == 2 ? f.pfnGsSetConstantBuffers : stage == 3 ? f.pfnHsSetConstantBuffers
                : stage == 4 ? f.pfnDsSetConstantBuffers : f.pfnCsSetConstantBuffers;
    }
    if (device->wddm20)
    {
        const D3DWDDM2_0DDI_DEVICEFUNCS &f = device->wddm20_functions;
        return stage == 0 ? f.pfnVsSetConstantBuffers : stage == 1 ? f.pfnPsSetConstantBuffers
                : stage == 2 ? f.pfnGsSetConstantBuffers : stage == 3 ? f.pfnHsSetConstantBuffers
                : stage == 4 ? f.pfnDsSetConstantBuffers : f.pfnCsSetConstantBuffers;
    }
    return NULL;
}

static PFND3D11_1DDI_CLEARVIEW NativeClearViewFunction(NativeDevice *device)
{
    if (device->ddi11_1)
        return device->ddi11_1_functions.pfnClearView;
    if (device->wddm20)
        return device->wddm20_functions.pfnClearView;
    return NULL;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CheckFeatureSupport(D3D11_FEATURE feature, void *data, UINT size)
{
    switch (feature)
    {
        case D3D11_FEATURE_THREADING:
        {
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_THREADING))) return E_INVALIDARG;
            D3D11_FEATURE_DATA_THREADING *caps = static_cast<D3D11_FEATURE_DATA_THREADING *>(data);
            caps->DriverConcurrentCreates = !!(threading_caps & D3D11DDICAPS_FREETHREADED);
            caps->DriverCommandLists = !!(threading_caps
                    & (D3D11DDICAPS_COMMANDLISTS | D3D11DDICAPS_COMMANDLISTS_BUILD_2));
            return S_OK;
        }
        case D3D11_FEATURE_DOUBLES:
        {
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_DOUBLES))) return E_INVALIDARG;
            static_cast<D3D11_FEATURE_DATA_DOUBLES *>(data)->DoublePrecisionFloatShaderOps =
                    feature_level >= D3D_FEATURE_LEVEL_11_0 && (shader_caps & D3D11DDICAPS_SHADER_DOUBLES);
            return S_OK;
        }
        case D3D11_FEATURE_FORMAT_SUPPORT:
        {
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_FORMAT_SUPPORT))) return E_INVALIDARG;
            D3D11_FEATURE_DATA_FORMAT_SUPPORT *caps = static_cast<D3D11_FEATURE_DATA_FORMAT_SUPPORT *>(data);
            return CheckFormatSupport(caps->InFormat, &caps->OutFormatSupport);
        }
        case D3D11_FEATURE_FORMAT_SUPPORT2:
        {
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_FORMAT_SUPPORT2))) return E_INVALIDARG;
            D3D11_FEATURE_DATA_FORMAT_SUPPORT2 *caps = static_cast<D3D11_FEATURE_DATA_FORMAT_SUPPORT2 *>(data);
            DXGI_FORMAT format = caps->InFormat;
            caps->OutFormatSupport2 = 0;
            UINT support = 0, ddi_support = 0, second = 0;
            if (format == DXGI_FORMAT_UNKNOWN || !NativeKnownFormat(format)) return E_FAIL;
            CheckFormatSupport(format, &support);
            {
                NativeLock guard(this);
                BeginCall();
                functions.pfnCheckFormatSupport(driver_device, format, &ddi_support);
                if (FAILED(operation_error)) return operation_error;
            }
            if (!support && (ddi_support & D3D10_DDI_FORMAT_SUPPORT_NOT_SUPPORTED)) return E_FAIL;
            if (support & D3D11_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW)
            {
                second |= D3D11_FORMAT_SUPPORT2_UAV_TYPED_STORE;
                if ((ddi_support & D3DWDDM2_0DDI_FORMAT_SUPPORT_UAV_READS) && !NativeVideoFormat(format))
                    second |= D3D11_FORMAT_SUPPORT2_UAV_TYPED_LOAD;
            }
            bool integer32 = format == DXGI_FORMAT_R32_UINT || format == DXGI_FORMAT_R32_SINT;
            if (feature_level >= D3D_FEATURE_LEVEL_11_0 && integer32)
                second |= D3D11_FORMAT_SUPPORT2_UAV_ATOMIC_ADD
                        | D3D11_FORMAT_SUPPORT2_UAV_ATOMIC_BITWISE_OPS
                        | D3D11_FORMAT_SUPPORT2_UAV_ATOMIC_COMPARE_STORE_OR_COMPARE_EXCHANGE
                        | D3D11_FORMAT_SUPPORT2_UAV_ATOMIC_SIGNED_MIN_OR_MAX
                        | D3D11_FORMAT_SUPPORT2_UAV_ATOMIC_UNSIGNED_MIN_OR_MAX;
            if (feature_level >= D3D_FEATURE_LEVEL_11_0 && (integer32 || format == DXGI_FORMAT_R32_FLOAT))
                second |= D3D11_FORMAT_SUPPORT2_UAV_ATOMIC_EXCHANGE | D3D11_FORMAT_SUPPORT2_UAV_TYPED_LOAD;
            if (options_caps.OutputMergerLogicOp && NativeLogicOpFormat(format) && feature_level >= D3D_FEATURE_LEVEL_10_0)
                second |= D3D11_FORMAT_SUPPORT2_OUTPUT_MERGER_LOGIC_OP;
            if (TiledResourcesTier() != D3D11_TILED_RESOURCES_NOT_SUPPORTED && NativeTiledFormat(format))
                second |= D3D11_FORMAT_SUPPORT2_TILED;
            if (ddi_support & D3D11_1DDI_FORMAT_SUPPORT_MULTIPLANE_OVERLAY)
                second |= D3D11_FORMAT_SUPPORT2_MULTIPLANE_OVERLAY;
            if (NativeShareableFormat(format, feature_level))
                second |= D3D11_FORMAT_SUPPORT2_SHAREABLE;
            if (NativeDisplayableFormat(format))
                second |= D3D11_FORMAT_SUPPORT2_DISPLAYABLE;
            caps->OutFormatSupport2 = second;
            return second ? S_OK : E_FAIL;
        }
        case D3D11_FEATURE_D3D10_X_HARDWARE_OPTIONS:
        {
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_D3D10_X_HARDWARE_OPTIONS))) return E_INVALIDARG;
            D3D11_FEATURE_DATA_D3D10_X_HARDWARE_OPTIONS *caps =
                    static_cast<D3D11_FEATURE_DATA_D3D10_X_HARDWARE_OPTIONS *>(data);
            caps->ComputeShaders_Plus_RawAndStructuredBuffers_Via_Shader_4_x = !!(shader_caps
                    & D3D11DDICAPS_SHADER_COMPUTE_PLUS_RAW_AND_STRUCTURED_BUFFERS_IN_SHADER_4_X);
            return S_OK;
        }
        case D3D11_FEATURE_D3D11_OPTIONS:
        {
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_D3D11_OPTIONS))) return E_INVALIDARG;
            D3D11_FEATURE_DATA_D3D11_OPTIONS *caps = static_cast<D3D11_FEATURE_DATA_D3D11_OPTIONS *>(data);
            ZeroMemory(caps, sizeof(*caps));
            caps->OutputMergerLogicOp = !!options_caps.OutputMergerLogicOp;
            caps->ConstantBufferOffsetting = NativeRangedConstantBuffers(this, 0) != NULL;
            caps->ClearView = NativeClearViewFunction(this) != NULL;
            caps->UAVOnlyRenderingForcedSampleCount = wddm20 && feature_level >= D3D_FEATURE_LEVEL_11_0;
            caps->MultisampleRTVWithForcedSampleCountOne = wddm20;
            caps->SAD4ShaderInstructions = wddm20 && feature_level >= D3D_FEATURE_LEVEL_11_0;
            caps->ExtendedDoublesShaderInstructions = wddm20 && feature_level >= D3D_FEATURE_LEVEL_11_0
                    && (shader_caps & D3D11DDICAPS_SHADER_DOUBLES);
            caps->DiscardAPIsSeenByDriver = wddm20 && wddm20_functions.pfnDiscard;
            caps->FlagsForUpdateAndCopySeenByDriver = wddm20;
            caps->CopyWithOverlap = wddm20;
            caps->ConstantBufferPartialUpdate = wddm20;
            caps->MapNoOverwriteOnDynamicConstantBuffer = wddm20 && wddm20_functions.pfnDynamicConstantBufferMapNoOverwrite;
            caps->MapNoOverwriteOnDynamicBufferSRV = wddm20 && feature_level >= D3D_FEATURE_LEVEL_10_0;
            caps->ExtendedResourceSharing = wddm20;
            return S_OK;
        }
        case D3D11_FEATURE_ARCHITECTURE_INFO:
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_ARCHITECTURE_INFO))) return E_INVALIDARG;
            static_cast<D3D11_FEATURE_DATA_ARCHITECTURE_INFO *>(data)->TileBasedDeferredRenderer =
                    !!architecture_caps.TileBasedDeferredRenderer;
            return S_OK;
        case D3D11_FEATURE_D3D9_OPTIONS:
        {
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_D3D9_OPTIONS))) return E_INVALIDARG;
            static_cast<D3D11_FEATURE_DATA_D3D9_OPTIONS *>(data)->FullNonPow2TextureSupport = TRUE;
            return S_OK;
        }
        case D3D11_FEATURE_SHADER_MIN_PRECISION_SUPPORT:
        {
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_SHADER_MIN_PRECISION_SUPPORT))) return E_INVALIDARG;
            D3D11_FEATURE_DATA_SHADER_MIN_PRECISION_SUPPORT *caps =
                    static_cast<D3D11_FEATURE_DATA_SHADER_MIN_PRECISION_SUPPORT *>(data);
            caps->PixelShaderMinPrecision = precision_caps.PixelShaderMinPrecision;
            caps->AllOtherShaderStagesMinPrecision = precision_caps.AllOtherStagesMinPrecision;
            return S_OK;
        }
        case D3D11_FEATURE_D3D9_SHADOW_SUPPORT:
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_D3D9_SHADOW_SUPPORT))) return E_INVALIDARG;
            static_cast<D3D11_FEATURE_DATA_D3D9_SHADOW_SUPPORT *>(data)->SupportsDepthAsTextureWithLessEqualComparisonFilter = TRUE;
            return S_OK;
        case D3D11_FEATURE_D3D11_OPTIONS1:
        {
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_D3D11_OPTIONS1))) return E_INVALIDARG;
            D3D11_FEATURE_DATA_D3D11_OPTIONS1 *caps = static_cast<D3D11_FEATURE_DATA_D3D11_OPTIONS1 *>(data);
            ZeroMemory(caps, sizeof(*caps));
            caps->TiledResourcesTier = TiledResourcesTier() > D3D11_TILED_RESOURCES_TIER_2
                    ? D3D11_TILED_RESOURCES_TIER_2 : TiledResourcesTier();
            caps->MinMaxFiltering = DriverTiledResourcesTier() >= D3D11_TILED_RESOURCES_TIER_2;
            caps->ClearViewAlsoSupportsDepthOnlyFormats = ClearViewSupportsDepth();
            caps->MapOnDefaultBuffers = MapOnDefaultBuffers();
            return S_OK;
        }
        case D3D11_FEATURE_D3D9_SIMPLE_INSTANCING_SUPPORT:
        {
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_D3D9_SIMPLE_INSTANCING_SUPPORT))) return E_INVALIDARG;
            static_cast<D3D11_FEATURE_DATA_D3D9_SIMPLE_INSTANCING_SUPPORT *>(data)->SimpleInstancingSupported = TRUE;
            return S_OK;
        }
        case D3D11_FEATURE_MARKER_SUPPORT:
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_MARKER_SUPPORT))) return E_INVALIDARG;
            /* TODO: profile markers, the runtime never sets the driver's marker mode */
            ZeroMemory(data, size);
            return S_OK;
        case D3D11_FEATURE_D3D9_OPTIONS1:
        {
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_D3D9_OPTIONS1))) return E_INVALIDARG;
            D3D11_FEATURE_DATA_D3D9_OPTIONS1 *caps = static_cast<D3D11_FEATURE_DATA_D3D9_OPTIONS1 *>(data);
            ZeroMemory(caps, sizeof(*caps));
            caps->FullNonPow2TextureSupported = TRUE;
            caps->DepthAsTextureWithLessEqualComparisonFilterSupported = TRUE;
            caps->SimpleInstancingSupported = TRUE;
            caps->TextureCubeFaceRenderTargetWithNonCubeDepthStencilSupported = TRUE;
            return S_OK;
        }
        case D3D11_FEATURE_D3D11_OPTIONS2:
        {
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_D3D11_OPTIONS2))) return E_INVALIDARG;
            D3D11_FEATURE_DATA_D3D11_OPTIONS2 *caps = static_cast<D3D11_FEATURE_DATA_D3D11_OPTIONS2 *>(data);
            ZeroMemory(caps, sizeof(*caps));
            caps->PSSpecifiedStencilRefSupported = feature_level >= D3D_FEATURE_LEVEL_11_1
                    && (shader_caps & D3D11DDICAPS_SHADER_SPECIFIED_STENCIL_REF);
            caps->TypedUAVLoadAdditionalFormats = feature_level >= D3D_FEATURE_LEVEL_11_0
                    && (shader_caps & D3D11DDICAPS_SHADER_TYPED_UAV_LOAD_ADDITIONAL_FORMATS);
            caps->ROVsSupported = feature_level >= D3D_FEATURE_LEVEL_11_1 && (shader_caps & D3D11DDICAPS_SHADER_ROVS);
            caps->ConservativeRasterizationTier = ConservativeRasterizationTier();
            caps->TiledResourcesTier = TiledResourcesTier();
            /* FIXME: Windows 11 reports MapOnDefaultTextures; CPU-accessible default textures are not supported here */
            caps->UnifiedMemoryArchitecture = !!memory_caps.UMA;
            return S_OK;
        }
        case D3D11_FEATURE_D3D11_OPTIONS3:
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_D3D11_OPTIONS3))) return E_INVALIDARG;
            static_cast<D3D11_FEATURE_DATA_D3D11_OPTIONS3 *>(data)->VPAndRTArrayIndexFromAnyShaderFeedingRasterizer =
                    !!options3_caps.VPAndRTArrayIndexFromAnyShaderFeedingRasterizer;
            return S_OK;
        case D3D11_FEATURE_GPU_VIRTUAL_ADDRESS_SUPPORT:
        {
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_GPU_VIRTUAL_ADDRESS_SUPPORT))) return E_INVALIDARG;
            D3D11_FEATURE_DATA_GPU_VIRTUAL_ADDRESS_SUPPORT *caps =
                    static_cast<D3D11_FEATURE_DATA_GPU_VIRTUAL_ADDRESS_SUPPORT *>(data);
            caps->MaxGPUVirtualAddressBitsPerProcess = NativeProcessVaBits(km_adapter);
            caps->MaxGPUVirtualAddressBitsPerResource = caps->MaxGPUVirtualAddressBitsPerProcess;
            if (gpuva_caps.MaxGPUVirtualAddressBitsPerResource)
                caps->MaxGPUVirtualAddressBitsPerResource = min(caps->MaxGPUVirtualAddressBitsPerResource,
                        gpuva_caps.MaxGPUVirtualAddressBitsPerResource);
            return S_OK;
        }
        case D3D11_FEATURE_SHADER_CACHE:
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_SHADER_CACHE))) return E_INVALIDARG;
            ZeroMemory(data, size);
            return S_OK;
        case D3D11_FEATURE_D3D11_OPTIONS5:
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_D3D11_OPTIONS5))) return E_INVALIDARG;
            static_cast<D3D11_FEATURE_DATA_D3D11_OPTIONS5 *>(data)->SharedResourceTier = D3D11_SHARED_RESOURCE_TIER_3;
            return S_OK;
        case D3D11_FEATURE_D3D11_OPTIONS4:
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_D3D11_OPTIONS4))) return E_INVALIDARG;
            static_cast<D3D11_FEATURE_DATA_D3D11_OPTIONS4 *>(data)->ExtendedNV12SharedTextureSupported = TRUE;
            return S_OK;
        case D3D11_FEATURE_DISPLAYABLE:
            if (!NativeFeatureData(data, size, sizeof(D3D11_FEATURE_DATA_DISPLAYABLE))) return E_INVALIDARG;
            /* TODO: displayable textures */
            ZeroMemory(data, size);
            static_cast<D3D11_FEATURE_DATA_DISPLAYABLE *>(data)->SharedResourceTier = D3D11_SHARED_RESOURCE_TIER_3;
            return S_OK;
        default:
            return E_INVALIDARG;
    }
}

HRESULT STDMETHODCALLTYPE NativeContext::Map(ID3D11Resource *resource, UINT subresource,
        D3D11_MAP type, UINT flags, D3D11_MAPPED_SUBRESOURCE *mapped)
{
    if (deferred) return MapDeferred(resource, subresource, type, flags, mapped);

    if (!mapped) return E_INVALIDARG;
    mapped->pData = NULL;
    if (NativeBuffer *buffer = GetNativeBuffer(resource, device))
        return MapBuffer(device, buffer, subresource, type, flags, mapped);
    NativeTextureInfo info;
    NativeTextureInfo *texture = GetNativeTexture(resource, device, &info);
    if (!texture || subresource >= texture->desc.MipLevels * texture->desc.ArraySize
            || (flags & ~D3D11_MAP_FLAG_DO_NOT_WAIT)) return E_INVALIDARG;
    if (type < D3D11_MAP_READ || type > D3D11_MAP_WRITE_NO_OVERWRITE) return E_INVALIDARG;
    if ((type == D3D11_MAP_READ || type == D3D11_MAP_READ_WRITE) && !(texture->desc.CPUAccessFlags & D3D11_CPU_ACCESS_READ)) return E_INVALIDARG;
    if (type != D3D11_MAP_READ && !(texture->desc.CPUAccessFlags & D3D11_CPU_ACCESS_WRITE)) return E_INVALIDARG;
    if (type == D3D11_MAP_WRITE_NO_OVERWRITE) return E_INVALIDARG;
    if ((type == D3D11_MAP_WRITE_DISCARD) != (texture->desc.Usage == D3D11_USAGE_DYNAMIC)) return E_INVALIDARG;
    if (type == D3D11_MAP_WRITE_DISCARD && flags) return E_INVALIDARG;
    NativeLock guard(device);
    if (texture->mapped[subresource]) Unmap(resource, subresource);
    device->BeginCall();
    D3D10DDI_MAPPED_SUBRESOURCE result = {};
    PFND3D10DDI_RESOURCEMAP map = texture->desc.Usage == D3D11_USAGE_STAGING
            ? device->functions.pfnStagingResourceMap : device->functions.pfnDynamicResourceMapDiscard;
    if (!map) return E_NOTIMPL;
    map(device->driver_device, texture->handle, subresource, static_cast<D3D10_DDI_MAP>(type), flags, &result);
    if (FAILED(device->operation_error)) return device->operation_error;
    if (!result.pData) return E_FAIL;
    mapped->pData = result.pData;
    mapped->RowPitch = result.RowPitch;
    mapped->DepthPitch = result.DepthPitch;
    texture->mapped[subresource] = 1;
    return S_OK;
}

void STDMETHODCALLTYPE NativeContext::Unmap(ID3D11Resource *resource, UINT subresource)
{
    if (deferred) { UnmapDeferred(resource, subresource); return; }

    if (NativeBuffer *buffer = GetNativeBuffer(resource, device))
    {
        if (subresource || !buffer->mapped) return;
        if (buffer->desc.Usage == D3D11_USAGE_DEFAULT)
        {
            NativeLock guard(device);
            device->functions.pfnStagingResourceUnmap(device->driver_device, buffer->map_shadow->handle, 0);
            buffer->mapped = false;
            if (buffer->map_shadow_write) device->context->CopyResource(buffer, buffer->map_shadow);
            return;
        }
        PFND3D10DDI_RESOURCEUNMAP unmap = buffer->desc.Usage == D3D11_USAGE_STAGING ? device->functions.pfnStagingResourceUnmap
                : (buffer->desc.BindFlags & D3D11_BIND_CONSTANT_BUFFER) ? device->functions.pfnDynamicConstantBufferUnmap
                : device->functions.pfnDynamicIABufferUnmap;
        if (!unmap) { Unimplemented("Unmap"); return; }
        NativeLock guard(device);
        unmap(device->driver_device, buffer->handle, 0);
        buffer->mapped = false;
        return;
    }
    NativeTextureInfo info;
    NativeTextureInfo *texture = GetNativeTexture(resource, device, &info);
    if (!texture || subresource >= texture->desc.MipLevels * texture->desc.ArraySize || !texture->mapped[subresource]) return;
    NativeLock guard(device);
    PFND3D10DDI_RESOURCEUNMAP unmap = texture->desc.Usage == D3D11_USAGE_STAGING
            ? device->functions.pfnStagingResourceUnmap : device->functions.pfnDynamicResourceUnmap;
    if (!unmap) { Unimplemented("Unmap"); return; }
    unmap(device->driver_device, texture->handle, subresource);
    texture->mapped[subresource] = 0;
}

static void NativeClearColor(const FLOAT color[4], FLOAT value[4])
{
    for (UINT i = 0; i < 4; ++i)
        value[i] = color[i] > -FLT_MIN && color[i] < FLT_MIN ? color[i] * 0.0f : color[i];
}

static NativeTexture2D *NativeGuardableTexture(ID3D11Resource *resource)
{
    D3D11_RESOURCE_DIMENSION dimension;
    if (!resource) return NULL;
    resource->GetType(&dimension);
    return dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D ? static_cast<NativeTexture2D *>(
            static_cast<ID3D11Texture2D *>(resource)) : NULL;
}

static bool NativeGuardOfResource(ID3D11Resource *resource, UINT subresource, RECT *area)
{
    NativeTexture2D *texture = NativeGuardableTexture(resource);
    if (!texture || !texture->guarded || subresource % texture->desc.MipLevels) return false;
    *area = texture->guard_rect;
    return true;
}

static bool NativeGuardOfView(NativeRenderTargetView *view, RECT *area)
{
    NativeTexture2D *texture = view ? NativeGuardableTexture(view->texture) : NULL;
    if (!texture || !texture->guarded) return false;
    *area = texture->guard_rect;
    return true;
}

HRESULT STDMETHODCALLTYPE NativeDevice::SetGuardRect(ID3D11Texture2D *texture, const RECT *rect)
{
    NativeTexture2D *native = NativeGuardableTexture(texture);
    if (!native || native->device != this) return E_INVALIDARG;
    NativeLock guard(this);
    native->guarded = rect != NULL;
    if (!rect) return S_OK;
    RECT bounds = {0, 0, static_cast<LONG>(native->desc.Width), static_cast<LONG>(native->desc.Height)};
    if (!IntersectRect(&native->guard_rect, &bounds, rect)) SetRectEmpty(&native->guard_rect);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeDevice::GetGuardRect(ID3D11Texture2D *texture, RECT *rect)
{
    NativeTexture2D *native = NativeGuardableTexture(texture);
    if (!native || native->device != this || !rect) return E_INVALIDARG;
    NativeLock guard(this);
    if (!native->guarded) return S_FALSE;
    *rect = native->guard_rect;
    return S_OK;
}

void STDMETHODCALLTYPE NativeContext::ClearRenderTargetView(ID3D11RenderTargetView *target, const FLOAT color[4])
{
    if (deferred)
    {
        if (!target || !color) return;
        NativeLock guard(device);
        NativeCommandRef<ID3D11RenderTargetView> retained(target);
        NativeCommandArray<FLOAT> values(4, color);
        if (Captured(values)) Record([=](NativeContext *context) { context->ClearRenderTargetView(retained.Get(), values.Data()); });
        return;
    }

    if (!target || !color) return;
    NativeRenderTargetView *view = static_cast<NativeRenderTargetView *>(target);
    if (view->device != device) return;
    NativeLock guard(device);
    NativeWaitPendingRelease(view->texture, device);
    FLOAT value[4];
    NativeClearColor(color, value);
    RECT area;
    if (NativeGuardOfView(view, &area))
    {
        PFND3D11_1DDI_CLEARVIEW clear = NativeClearViewFunction(device);
        /* TODO: a guarded clear on a driver without the ClearView DDI, which changes nothing now */
        if (clear && !IsRectEmpty(&area))
            clear(device->driver_device, D3D10DDI_HT_RENDERTARGETVIEW, view->handle.pDrvPrivate, value, &area, 1);
        return;
    }
    device->functions.pfnClearRenderTargetView(device->driver_device, view->handle, value);
}

void STDMETHODCALLTYPE NativeContext::GenerateMips(ID3D11ShaderResourceView *resource_view)
{
    if (deferred)
    {
        NativeLock guard(device);
        NativeCommandRef<ID3D11ShaderResourceView> retained(resource_view);
        Record([=](NativeContext *context) { context->GenerateMips(retained.Get()); });
        return;
    }

    if (!resource_view || !device->functions.pfnGenMips) return;
    NativeShaderResourceView *view = static_cast<NativeShaderResourceView *>(resource_view);
    NativeTextureInfo info;
    NativeTextureInfo *texture = GetNativeTexture(view->texture, device, &info);
    if (view->device != device || !view->created || !texture
            || texture->desc.MipLevels <= 1
            || !(texture->desc.MiscFlags & D3D11_RESOURCE_MISC_GENERATE_MIPS)
            || !(texture->desc.BindFlags & D3D11_BIND_RENDER_TARGET)) return;
    NativeLock guard(device);
    device->BeginCall();
    device->functions.pfnGenMips(device->driver_device, view->handle);
}

void STDMETHODCALLTYPE NativeContext::SetResourceMinLOD(ID3D11Resource *resource, FLOAT min_lod)
{
    /* This DDI is excluded from deferred-context function tables. Ignore the
     * invalid call without marking the rest of the command list unsupported. */
    if (deferred) return;
    NativeTextureInfo info;
    NativeLock guard(device);
    if (!GetNativeTexture(resource, device, &info)
            || !(info.desc.MiscFlags & D3D11_RESOURCE_MISC_RESOURCE_CLAMP)) return;
    if (!device->functions.pfnSetResourceMinLOD) { Unimplemented("SetResourceMinLOD DDI"); return; }
    device->BeginCall();
    device->functions.pfnSetResourceMinLOD(device->driver_device, info.handle, min_lod);
    if (SUCCEEDED(device->operation_error)) *info.min_lod = min_lod;
}

FLOAT STDMETHODCALLTYPE NativeContext::GetResourceMinLOD(ID3D11Resource *resource)
{
    if (deferred) return 0;
    NativeTextureInfo info;
    NativeLock guard(device);
    if (!GetNativeTexture(resource, device, &info)) return 0;
    return *info.min_lod;
}

void STDMETHODCALLTYPE NativeContext::CopyResource(ID3D11Resource *dst, ID3D11Resource *src)
{
    if (deferred)
    {
        NativeLock guard(device);
        NativeCommandRef<ID3D11Resource> destination(dst), source(src);
        Record([=](NativeContext *context) { context->CopyResource(destination.Get(), source.Get()); });
        return;
    }

    if (NativeBuffer *d = GetNativeBuffer(dst, device))
    {
        NativeBuffer *s = GetNativeBuffer(src, device);
        if (!s || s == d || d->desc.ByteWidth != s->desc.ByteWidth || d->mapped || s->mapped || d->desc.Usage == D3D11_USAGE_IMMUTABLE) return;
        NativeLock guard(device);
        device->functions.pfnResourceCopy(device->driver_device, d->handle, s->handle);
        return;
    }
    NativeTextureInfo dst_info, src_info;
    NativeTextureInfo *d = GetNativeTexture(dst, device, &dst_info), *s = GetNativeTexture(src, device, &src_info);
    if (!d || !s || dst == src || d->depth != s->depth
            || (d->dimension == D3D10DDIRESOURCE_TEXTURE3D) != (s->dimension == D3D10DDIRESOURCE_TEXTURE3D)
            || (d->desc.Width + NativeBlockEdge(d->desc.Format) - 1) / NativeBlockEdge(d->desc.Format)
                != (s->desc.Width + NativeBlockEdge(s->desc.Format) - 1) / NativeBlockEdge(s->desc.Format)
            || (d->desc.Height + NativeBlockEdge(d->desc.Format) - 1) / NativeBlockEdge(d->desc.Format)
                != (s->desc.Height + NativeBlockEdge(s->desc.Format) - 1) / NativeBlockEdge(s->desc.Format)
            || d->desc.ArraySize != s->desc.ArraySize || d->desc.MipLevels != s->desc.MipLevels
            || !NativeCopyCompatible(d->desc.Format, s->desc.Format, device->feature_level)
            || d->desc.SampleDesc.Count != s->desc.SampleDesc.Count
            || d->desc.SampleDesc.Quality != s->desc.SampleDesc.Quality || d->desc.Usage == D3D11_USAGE_IMMUTABLE) return;
    if ((d->desc.BindFlags & D3D11_BIND_DEPTH_STENCIL) && device->feature_level < D3D_FEATURE_LEVEL_10_1) return;
    NativeLock guard(device);
    RECT area;
    if (NativeGuardOfResource(dst, 0, &area))
    {
        for (UINT i = 0; i < d->desc.MipLevels * d->desc.ArraySize; ++i) CopyRegion(dst, i, 0, 0, 0, src, i, NULL, 0);
        return;
    }
    NativeWaitPendingRelease(dst, device);
    device->functions.pfnResourceCopy(device->driver_device, d->handle, s->handle);
}

/* Copies into 4:2:0 planar textures are ignored unless every box edge and the destination are even. */
static bool NativeBoxInside(const NativeTextureInfo *texture, UINT subresource, const D3D11_BOX *box)
{
    if (!box) return true;
    UINT level = subresource % texture->desc.MipLevels, edge = NativeBlockEdge(texture->desc.Format);
    UINT width = max(1u, texture->desc.Width >> level), height = max(1u, texture->desc.Height >> level);
    width = (width + edge - 1) / edge * edge;
    height = (height + edge - 1) / edge * edge;
    return box->right <= width && box->bottom <= height && box->back <= max(1u, texture->depth >> level);
}

static bool NativeChromaRegionAligned(DXGI_FORMAT format, const D3D11_BOX *box, UINT x, UINT y)
{
    /* TODO: the alignment rule for P010, P016 and the other subsampled formats */
    if (format == DXGI_FORMAT_YUY2) return !(x & 1) && (!box || !((box->left | box->right) & 1));
    if (format != DXGI_FORMAT_NV12) return true;
    if ((x | y) & 1) return false;
    return !box || !((box->left | box->right | box->top | box->bottom) & 1);
}

static void NativeCopyRegion(NativeDevice *device, D3D10DDI_HRESOURCE dst, UINT dst_subresource, UINT x, UINT y, UINT z,
        D3D10DDI_HRESOURCE src, UINT src_subresource, const D3D10_DDI_BOX *box, UINT flags)
{
    if (device->wddm20 && device->wddm20_functions.pfnResourceCopyRegion)
        device->wddm20_functions.pfnResourceCopyRegion(device->driver_device, dst, dst_subresource, x, y, z, src,
                src_subresource, box, flags);
    else
        device->functions.pfnResourceCopyRegion(device->driver_device, dst, dst_subresource, x, y, z, src,
                src_subresource, box);
}

static bool NativeCopyStrideValid(UINT dst_stride, UINT src_stride, UINT x, const D3D11_BOX *box)
{
    if (dst_stride && ((src_stride && src_stride != dst_stride) || x % dst_stride)) return false;
    if (!box) return true;
    if (src_stride) return !(box->left % src_stride) && !(box->right % src_stride);
    return !dst_stride || !((box->right - box->left) % dst_stride);
}

static UINT NativeStructureStride(const NativeBuffer *buffer)
{
    return buffer->desc.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_STRUCTURED ? buffer->desc.StructureByteStride : 0;
}

void NativeContext::CopyRegion(ID3D11Resource *dst, UINT dst_subresource, UINT x, UINT y, UINT z,
        ID3D11Resource *src, UINT src_subresource, const D3D11_BOX *box, UINT flags)
{
    if (deferred)
    {
        NativeLock guard(device);
        NativeCommandRef<ID3D11Resource> destination(dst), source(src);
        NativeCommandArray<D3D11_BOX> region(box ? 1 : 0, box);
        if (!Captured(region)) return;
        Record([=](NativeContext *context) { context->CopyRegion(destination.Get(), dst_subresource, x, y, z, source.Get(), src_subresource, region.Data(), flags); });
        return;
    }
    if (box && (box->left >= box->right || box->top >= box->bottom || box->front >= box->back)) return;
    if (dst == src && dst_subresource == src_subresource && !device->wddm20) return;

    if (NativeBuffer *db = GetNativeBuffer(dst, device))
    {
        /* A buffer is one subresource addressed in bytes along the box's x axis. */
        NativeBuffer *sb = GetNativeBuffer(src, device);
        if (!sb || dst_subresource || src_subresource || y || z || db->mapped || sb->mapped
                || db->desc.Usage == D3D11_USAGE_IMMUTABLE || !device->functions.pfnResourceCopyRegion) return;
        if (!NativeCopyStrideValid(NativeStructureStride(db), NativeStructureStride(sb), x, box)) return;
        D3D10_DDI_BOX bytes = {0, 0, 0, static_cast<LONG>(sb->desc.ByteWidth), 1, 1};
        if (box)
        {
            if (box->left >= box->right || box->top >= box->bottom || box->front >= box->back) return;
            if (box->top || box->bottom != 1 || box->front || box->back != 1 || box->right > sb->desc.ByteWidth) return;
            bytes.left = static_cast<LONG>(box->left);
            bytes.right = static_cast<LONG>(box->right);
        }
        UINT count = static_cast<UINT>(bytes.right - bytes.left);
        if (x > db->desc.ByteWidth || count > db->desc.ByteWidth - x) return;
        NativeLock guard(device);
        NativeCopyRegion(device, db->handle, 0, x, 0, 0, sb->handle, 0, &bytes, flags);
        return;
    }
    NativeTextureInfo dst_info, src_info;
    NativeTextureInfo *d = GetNativeTexture(dst, device, &dst_info), *s = GetNativeTexture(src, device, &src_info);
    if (!d || !s || dst_subresource >= d->desc.MipLevels * d->desc.ArraySize
            || src_subresource >= s->desc.MipLevels * s->desc.ArraySize || !device->functions.pfnResourceCopyRegion) return;
    if (!NativeCopyCompatible(d->desc.Format, s->desc.Format, device->feature_level)) return;
    if (!NativeChromaRegionAligned(d->desc.Format, box, x, y)) return;
    if ((d->desc.BindFlags & D3D11_BIND_DEPTH_STENCIL) || (s->desc.BindFlags & D3D11_BIND_DEPTH_STENCIL)
            || d->desc.SampleDesc.Count > 1 || s->desc.SampleDesc.Count > 1)
    {
        UINT level = src_subresource % s->desc.MipLevels;
        if (x || y || z || (box && (box->left || box->top || box->front
                || box->right != max(1u, s->desc.Width >> level)
                || box->bottom != max(1u, s->desc.Height >> level)))) return;
    }
    if ((d->desc.BindFlags & D3D11_BIND_DEPTH_STENCIL) && device->feature_level < D3D_FEATURE_LEVEL_10_1) return;
    NativeLock guard(device);
    RECT area;
    D3D11_BOX part;
    if (NativeGuardOfResource(dst, dst_subresource, &area))
    {
        UINT level = src_subresource % s->desc.MipLevels;
        part = {0, 0, 0, max(1u, s->desc.Width >> level), max(1u, s->desc.Height >> level), max(1u, s->depth >> level)};
        if (box) part = *box;
        RECT wanted = {static_cast<LONG>(x), static_cast<LONG>(y), static_cast<LONG>(x + part.right - part.left),
                static_cast<LONG>(y + part.bottom - part.top)};
        if (!IntersectRect(&area, &area, &wanted)) return;
        part.left += area.left - wanted.left;
        part.top += area.top - wanted.top;
        part.right = part.left + (area.right - area.left);
        part.bottom = part.top + (area.bottom - area.top);
        x = area.left;
        y = area.top;
        box = &part;
    }
    NativeWaitPendingRelease(dst, device);
    NativeCopyRegion(device, d->handle, dst_subresource, x, y, z, s->handle, src_subresource,
            reinterpret_cast<const D3D10_DDI_BOX *>(box), flags);
}

void STDMETHODCALLTYPE NativeContext::CopySubresourceRegion(ID3D11Resource *dst, UINT dst_subresource,
        UINT x, UINT y, UINT z, ID3D11Resource *src, UINT src_subresource, const D3D11_BOX *box)
{
    CopyRegion(dst, dst_subresource, x, y, z, src, src_subresource, box, 0);
}

static bool NativeResolveFormatValid(DXGI_FORMAT format, DXGI_FORMAT resource)
{
    if (format == resource) return NativeFormatFamily(format) != format;
    DXGI_FORMAT family = NativeFormatFamily(resource);
    return family == resource && family != DXGI_FORMAT_UNKNOWN && NativeFormatFamily(format) == family
            && format != family;
}

void STDMETHODCALLTYPE NativeContext::ResolveSubresource(ID3D11Resource *dst, UINT dst_subresource,
        ID3D11Resource *src, UINT src_subresource, DXGI_FORMAT format)
{
    if (deferred)
    {
        NativeLock guard(device);
        NativeCommandRef<ID3D11Resource> destination(dst), source(src);
        Record([=](NativeContext *context) { context->ResolveSubresource(destination.Get(), dst_subresource, source.Get(), src_subresource, format); });
        return;
    }

    NativeTexture2D *d = NativeTexture(dst, device), *s = NativeTexture(src, device);
    if (!d || !s || d == s || !device->functions.pfnResourceResolveSubresource
            || d->desc.SampleDesc.Count != 1
            || d->desc.Usage != D3D11_USAGE_DEFAULT || !NativeResolveFormatValid(format, d->desc.Format)
            || !NativeResolveFormatValid(format, s->desc.Format)
            || NativeDepthResourceFormat(format) != DXGI_FORMAT_UNKNOWN
            || dst_subresource >= d->desc.MipLevels * d->desc.ArraySize
            || src_subresource >= s->desc.MipLevels * s->desc.ArraySize
            || max(1u, d->desc.Width >> (dst_subresource % d->desc.MipLevels))
                    != max(1u, s->desc.Width >> (src_subresource % s->desc.MipLevels))
            || max(1u, d->desc.Height >> (dst_subresource % d->desc.MipLevels))
                    != max(1u, s->desc.Height >> (src_subresource % s->desc.MipLevels))) return;
    NativeLock guard(device);
    NativeWaitPendingRelease(d);
    device->BeginCall();
    if (s->desc.SampleDesc.Count == 1)
    {
        if (device->functions.pfnResourceCopyRegion)
            device->functions.pfnResourceCopyRegion(device->driver_device, d->handle, dst_subresource, 0, 0, 0,
                    s->handle, src_subresource, NULL);
        return;
    }
    device->functions.pfnResourceResolveSubresource(device->driver_device, d->handle, dst_subresource,
            s->handle, src_subresource, format);
}

static void NativeUpdate(NativeDevice *device, bool constant, D3D10DDI_HRESOURCE resource, UINT subresource,
        const D3D10_DDI_BOX *box, const void *data, UINT row_pitch, UINT depth_pitch, UINT flags)
{
    const auto wide = constant ? device->wddm20_functions.pfnDefaultConstantBufferUpdateSubresourceUP
            : device->wddm20_functions.pfnResourceUpdateSubresourceUP;
    const auto plain = constant ? device->functions.pfnDefaultConstantBufferUpdateSubresourceUP
            : device->functions.pfnResourceUpdateSubresourceUP;
    if (device->wddm20 && wide) wide(device->driver_device, resource, subresource, box, data, row_pitch, depth_pitch, flags);
    else if (plain) plain(device->driver_device, resource, subresource, box, data, row_pitch, depth_pitch);
}

void NativeContext::Update(ID3D11Resource *resource, UINT subresource, const D3D11_BOX *box, const void *data,
        UINT row_pitch, UINT depth_pitch, UINT flags)
{
    if (box && (box->left >= box->right || box->top >= box->bottom || box->front >= box->back)) return;
    if (deferred) { UpdateDeferred(resource, subresource, box, data, row_pitch, depth_pitch, flags); return; }

    if (NativeBuffer *buffer = GetNativeBuffer(resource, device))
    {
        if (!data || subresource || buffer->desc.Usage != D3D11_USAGE_DEFAULT || buffer->mapped) return;
        const bool constant = !!(buffer->desc.BindFlags & D3D11_BIND_CONSTANT_BUFFER);
        const UINT stride = NativeStructureStride(buffer);
        D3D10_DDI_BOX bytes = {};
        if (box)
        {
            /* Windows 11 hands a box past the end to the driver; dropping it keeps the write inside the buffer. */
            if (box->right > buffer->desc.ByteWidth) return;
            if (constant && (!flags || ((box->left | box->right) & 15))) return;
            if (stride && (box->left % stride || box->right % stride)) return;
            bytes.left = static_cast<LONG>(box->left);
            bytes.right = static_cast<LONG>(box->right);
            bytes.bottom = bytes.back = 1;
        }
        NativeLock guard(device);
        NativeUpdate(device, constant, buffer->handle, 0, box ? &bytes : NULL, data, row_pitch, depth_pitch, flags);
        return;
    }
    NativeTextureInfo info;
    NativeTextureInfo *texture = GetNativeTexture(resource, device, &info);
    if (!texture || !data || texture->desc.Usage != D3D11_USAGE_DEFAULT
            || subresource >= texture->desc.MipLevels * texture->desc.ArraySize) return;
    /* FIXME: an update box past the subresource is dropped; Windows 11 behaviour (drop or clip) is unmeasured */
    if (!NativeChromaRegionAligned(texture->desc.Format, box, 0, 0) || !NativeBoxInside(texture, subresource, box)) return;
    /* Only volumes have a depth pitch; drivers look for the second plane of a video texture there. */
    if (texture->dimension != D3D10DDIRESOURCE_TEXTURE3D) depth_pitch = 0;
    NativeLock guard(device);
    NativeWaitPendingRelease(resource, device);
    UINT level = subresource % texture->desc.MipLevels, edge = NativeBlockEdge(texture->desc.Format);
    D3D11_BOX region = {0, 0, 0, max(1u, texture->desc.Width >> level), max(1u, texture->desc.Height >> level),
            max(1u, texture->depth >> level)};
    if (box) region = *box;
    RECT area, wanted = {static_cast<LONG>(region.left), static_cast<LONG>(region.top), static_cast<LONG>(region.right),
            static_cast<LONG>(region.bottom)};
    UINT block, lines;
    if (edge == 1 && NativeGuardOfResource(resource, subresource, &area) && NativeUploadFormat(texture->desc.Format, 1, 1, &block, &lines))
    {
        if (!IntersectRect(&area, &area, &wanted)) return;
        data = static_cast<const BYTE *>(data) + static_cast<SIZE_T>(area.top - wanted.top) * row_pitch
                + static_cast<SIZE_T>(area.left - wanted.left) * block;
        region.left = area.left;
        region.top = area.top;
        region.right = area.right;
        region.bottom = area.bottom;
        box = &region;
    }
    UINT rows = (region.bottom - region.top + edge - 1) / edge, slices = region.back - region.front;
    if ((row_pitch || rows < 2) && (depth_pitch || slices < 2))
    {
        NativeUpdate(device, false, texture->handle, subresource, reinterpret_cast<const D3D10_DDI_BOX *>(box), data,
                row_pitch, depth_pitch, flags);
        return;
    }
    /* A zero pitch repeats one source row or slice; each row and slice goes down as its own box. */
    for (UINT z = 0; z < slices; ++z)
    {
        for (UINT r = 0; r < rows; ++r)
        {
            D3D11_BOX part = {region.left, region.top + r * edge, region.front + z, region.right,
                    min(region.top + (r + 1) * edge, region.bottom), region.front + z + 1};
            const BYTE *source = static_cast<const BYTE *>(data) + (SIZE_T)z * depth_pitch + (SIZE_T)r * row_pitch;
            NativeUpdate(device, false, texture->handle, subresource, reinterpret_cast<const D3D10_DDI_BOX *>(&part), source,
                    row_pitch, depth_pitch, z || r ? flags & ~D3D11_COPY_DISCARD : flags);
        }
    }
}

/* A command list the runtime emulates takes the data of UpdateSubresource from the offset the box has in the resource,
 * and applications that see no driver command lists move their pointer back to make up for it. */
static const void *NativeEmulatedUpdateData(NativeDevice *device, ID3D11Resource *resource, const D3D11_BOX *box,
        const void *data, UINT row_pitch, UINT depth_pitch)
{
    if (!box || !data || (device->threading_caps & (D3D11DDICAPS_COMMANDLISTS | D3D11DDICAPS_COMMANDLISTS_BUILD_2))) return data;
    UINT block = 1, edge = 1, rows;
    if (!GetNativeBuffer(resource, device))
    {
        NativeTextureInfo info;
        if (!GetNativeTexture(resource, device, &info)) return data;
        edge = NativeBlockEdge(info.desc.Format);
        if (!NativeUploadFormat(info.desc.Format, edge * 2, edge * 2, &block, &rows)) return data;
        block /= 2;
    }
    return static_cast<const BYTE *>(data) + static_cast<SIZE_T>(box->front) * depth_pitch
            + static_cast<SIZE_T>(box->top / edge) * row_pitch + static_cast<SIZE_T>(box->left / edge) * block;
}

void STDMETHODCALLTYPE NativeContext::UpdateSubresource(ID3D11Resource *resource, UINT subresource,
        const D3D11_BOX *box, const void *data, UINT row_pitch, UINT depth_pitch)
{
    if (deferred) data = NativeEmulatedUpdateData(device, resource, box, data, row_pitch, depth_pitch);
    Update(resource, subresource, box, data, row_pitch, depth_pitch, 0);
}

void STDMETHODCALLTYPE NativeContext::CopySubresourceRegion1(ID3D11Resource *dst, UINT dst_subresource,
        UINT x, UINT y, UINT z, ID3D11Resource *src, UINT src_subresource,
        const D3D11_BOX *box, UINT flags)
{
    const UINT exclusive = D3D11_COPY_NO_OVERWRITE | D3D11_COPY_DISCARD;
    /* Windows 11 also forwards flag 4, which the public headers do not name. */
    if ((flags & exclusive) == exclusive || (flags & ~7u)) return;
    CopyRegion(dst, dst_subresource, x, y, z, src, src_subresource, box, flags);
}

void STDMETHODCALLTYPE NativeContext::UpdateSubresource1(ID3D11Resource *resource, UINT subresource,
        const D3D11_BOX *box, const void *data, UINT row_pitch, UINT depth_pitch, UINT flags)
{
    if (flags > D3D11_COPY_DISCARD) return;
    Update(resource, subresource, box, data, row_pitch, depth_pitch, flags);
}

void STDMETHODCALLTYPE NativeContext::VSSetConstantBuffers1(UINT start, UINT count,
        ID3D11Buffer *const *buffers, const UINT *first, const UINT *constants)
{
    if (StateCallIgnored()) return;
    SetConstantBuffers(0, start, count, buffers, first, constants);
}

void STDMETHODCALLTYPE NativeContext::HSSetConstantBuffers1(UINT start, UINT count,
        ID3D11Buffer *const *buffers, const UINT *first, const UINT *constants)
{
    if (StateCallIgnored()) return;
    SetConstantBuffers(3, start, count, buffers, first, constants);
}

void STDMETHODCALLTYPE NativeContext::DSSetConstantBuffers1(UINT start, UINT count,
        ID3D11Buffer *const *buffers, const UINT *first, const UINT *constants)
{
    if (StateCallIgnored()) return;
    SetConstantBuffers(4, start, count, buffers, first, constants);
}

void STDMETHODCALLTYPE NativeContext::GSSetConstantBuffers1(UINT start, UINT count,
        ID3D11Buffer *const *buffers, const UINT *first, const UINT *constants)
{
    if (StateCallIgnored()) return;
    SetConstantBuffers(2, start, count, buffers, first, constants);
}

void STDMETHODCALLTYPE NativeContext::PSSetConstantBuffers1(UINT start, UINT count,
        ID3D11Buffer *const *buffers, const UINT *first, const UINT *constants)
{
    if (StateCallIgnored()) return;
    SetConstantBuffers(1, start, count, buffers, first, constants);
}

void STDMETHODCALLTYPE NativeContext::CSSetConstantBuffers1(UINT start, UINT count,
        ID3D11Buffer *const *buffers, const UINT *first, const UINT *constants)
{
    if (StateCallIgnored()) return;
    SetConstantBuffers(5, start, count, buffers, first, constants);
}

static void NativeGetConstantBuffers1(NativeDevice *device, ID3D11Buffer *const *slots,
        const bool *ranged, const UINT *slot_first, const UINT *slot_counts,
        UINT capacity, UINT start, UINT count, ID3D11Buffer **buffers,
        UINT *first, UINT *constants)
{
    NativeLock guard(device);
    for (UINT i = 0; i < count; ++i)
    {
        const bool exists = start < capacity && i < capacity - start;
        ID3D11Buffer *buffer = exists ? slots[start + i] : NULL;
        if (buffers)
        {
            buffers[i] = buffer;
            if (buffer) buffer->AddRef();
        }
        const bool limited = buffer && ranged[start + i];
        if (first) first[i] = limited ? slot_first[start + i] : 0;
        if (constants) constants[i] = limited ? slot_counts[start + i] : D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT;
    }
}

void STDMETHODCALLTYPE NativeContext::VSGetConstantBuffers1(UINT start, UINT count,
        ID3D11Buffer **buffers, UINT *first, UINT *constants)
{
    NativeGetConstantBuffers1(device, constant_buffers[0], constant_ranged[0], constant_first[0], constant_counts[0],
            ARRAYSIZE(constant_buffers[0]),
            start, count, buffers, first, constants);
}

void STDMETHODCALLTYPE NativeContext::HSGetConstantBuffers1(UINT start, UINT count,
        ID3D11Buffer **buffers, UINT *first, UINT *constants)
{
    NativeGetConstantBuffers1(device, constant_buffers[3], constant_ranged[3], constant_first[3], constant_counts[3],
            ARRAYSIZE(constant_buffers[3]),
            start, count, buffers, first, constants);
}

void STDMETHODCALLTYPE NativeContext::DSGetConstantBuffers1(UINT start, UINT count,
        ID3D11Buffer **buffers, UINT *first, UINT *constants)
{
    NativeGetConstantBuffers1(device, constant_buffers[4], constant_ranged[4], constant_first[4], constant_counts[4],
            ARRAYSIZE(constant_buffers[4]),
            start, count, buffers, first, constants);
}

void STDMETHODCALLTYPE NativeContext::GSGetConstantBuffers1(UINT start, UINT count,
        ID3D11Buffer **buffers, UINT *first, UINT *constants)
{
    NativeGetConstantBuffers1(device, constant_buffers[2], constant_ranged[2], constant_first[2], constant_counts[2],
            ARRAYSIZE(constant_buffers[2]),
            start, count, buffers, first, constants);
}

void STDMETHODCALLTYPE NativeContext::PSGetConstantBuffers1(UINT start, UINT count,
        ID3D11Buffer **buffers, UINT *first, UINT *constants)
{
    NativeGetConstantBuffers1(device, constant_buffers[1], constant_ranged[1], constant_first[1], constant_counts[1],
            ARRAYSIZE(constant_buffers[1]),
            start, count, buffers, first, constants);
}

void STDMETHODCALLTYPE NativeContext::CSGetConstantBuffers1(UINT start, UINT count,
        ID3D11Buffer **buffers, UINT *first, UINT *constants)
{
    NativeGetConstantBuffers1(device, constant_buffers[5], constant_ranged[5], constant_first[5], constant_counts[5],
            ARRAYSIZE(constant_buffers[5]),
            start, count, buffers, first, constants);
}

void STDMETHODCALLTYPE NativeContext::ClearView(ID3D11View *view, const FLOAT color[4],
        const D3D11_RECT *rects, UINT count)
{
    if (!view || !color || (count && !rects)) return;
    if (deferred)
    {
        NativeLock guard(device);
        NativeCommandRef<ID3D11View> retained(view);
        NativeCommandArray<FLOAT> values(4, color);
        NativeCommandArray<D3D11_RECT> regions(count, rects);
        if (Captured(values) && Captured(regions))
            Record([=](NativeContext *context) { context->ClearView(retained.Get(), values.Data(), regions.Data(), count); });
        return;
    }

    PFND3D11_1DDI_CLEARVIEW clear = NativeClearViewFunction(device);
    ID3D11RenderTargetView *target = NULL;
    ID3D11UnorderedAccessView *unordered = NULL;
    ID3D11DepthStencilView *depth = NULL;
    FLOAT value[4];
    NativeClearColor(color, value);
    if (SUCCEEDED(view->QueryInterface(IID_ID3D11RenderTargetView, reinterpret_cast<void **>(&target))))
    {
        NativeRenderTargetView *native = static_cast<NativeRenderTargetView *>(target);
        if (native->device == device && clear)
        {
            NativeLock guard(device);
            NativeWaitPendingRelease(native->texture, device);
            RECT area, part;
            if (!NativeGuardOfView(native, &area))
                clear(device->driver_device, D3D10DDI_HT_RENDERTARGETVIEW, native->handle.pDrvPrivate, value,
                      reinterpret_cast<const D3D10_DDI_RECT *>(rects), count);
            else if (!count && !IsRectEmpty(&area))
                clear(device->driver_device, D3D10DDI_HT_RENDERTARGETVIEW, native->handle.pDrvPrivate, value, &area, 1);
            for (UINT i = 0; i < count && native->texture && NativeGuardOfView(native, &area); ++i)
                if (IntersectRect(&part, &area, &rects[i]))
                    clear(device->driver_device, D3D10DDI_HT_RENDERTARGETVIEW, native->handle.pDrvPrivate, value, &part, 1);
        }
        else if (native->device == device && !count)
        {
            ClearRenderTargetView(target, color);
        }
        target->Release();
        return;
    }
    if (SUCCEEDED(view->QueryInterface(IID_ID3D11UnorderedAccessView, reinterpret_cast<void **>(&unordered))))
    {
        NativeUnorderedAccessView *native = static_cast<NativeUnorderedAccessView *>(unordered);
        if (native->device == device && clear)
        {
            NativeLock guard(device);
            NativeWaitPendingRelease(native->texture, device);
            clear(device->driver_device, D3D11DDI_HT_UNORDEREDACCESSVIEW, native->handle.pDrvPrivate, value,
                  reinterpret_cast<const D3D10_DDI_RECT *>(rects), count);
        }
        unordered->Release();
        return;
    }
    if (SUCCEEDED(view->QueryInterface(IID_ID3D11DepthStencilView, reinterpret_cast<void **>(&depth))))
    {
        NativeDepthView *native = static_cast<NativeDepthView *>(depth);
        if (native->device == device && clear && device->ClearViewSupportsDepth())
        {
            NativeLock guard(device);
            NativeWaitPendingRelease(native->texture, device);
            clear(device->driver_device, D3D10DDI_HT_DEPTHSTENCILVIEW, native->handle.pDrvPrivate, value,
                  reinterpret_cast<const D3D10_DDI_RECT *>(rects), count);
        }
        depth->Release();
        return;
    }
    /* TODO: ClearView on video processor input/output and decoder output views */
}

void STDMETHODCALLTYPE NativeContext::Flush()
{
    if (deferred) return;
    NativeLock guard(device);
    device->functions.pfnFlush(device->driver_device);
    if (device->retired_first) device->ReclaimRetired();
}

D3D11_DEVICE_CONTEXT_TYPE STDMETHODCALLTYPE NativeContext::GetType() { return deferred ? D3D11_DEVICE_CONTEXT_DEFERRED : D3D11_DEVICE_CONTEXT_IMMEDIATE; }
UINT STDMETHODCALLTYPE NativeContext::GetContextFlags() { return 0; }

extern "C" BOOL d3d11_native_adapter_is_software_render(IDXGIAdapter *adapter)
{
    DXGI_ADAPTER_DESC desc;
    if (FAILED(adapter->GetDesc(&desc))) return FALSE;
    D3DKMT_OPENADAPTERFROMLUID open = {};
    open.AdapterLuid = desc.AdapterLuid;
    if (!NT_SUCCESS(D3DKMTOpenAdapterFromLuid(&open))) return FALSE;
    D3DKMT_ADAPTERTYPE type = {};
    D3DKMT_QUERYADAPTERINFO query = {};
    query.hAdapter = open.hAdapter;
    query.Type = KMTQAITYPE_ADAPTERTYPE;
    query.pPrivateDriverData = &type;
    query.PrivateDriverDataSize = sizeof(type);
    NTSTATUS status = D3DKMTQueryAdapterInfo(&query);
    D3DKMT_CLOSEADAPTER close = {};
    close.hAdapter = open.hAdapter;
    D3DKMTCloseAdapter(&close);
    return NT_SUCCESS(status) && type.RenderSupported && type.SoftwareDevice;
}

static HRESULT CreateNativeDevice(IDXGIAdapter *adapter, UINT flags, const D3D_FEATURE_LEVEL *levels,
        UINT count, bool composition_only, ID3D11Device **out)
{
    if (!out) return E_INVALIDARG;
    *out = NULL;
    if (!adapter) return E_INVALIDARG;
    NativeDevice *device = new NativeDevice;
    if (!device) return E_OUTOFMEMORY;
    device->composition_only = composition_only;
    HRESULT hr = device->Initialize(adapter, flags, levels, count);
    if (FAILED(hr)) { delete device; return hr; }
    *out = static_cast<ID3D11Device *>(device);
    return S_OK;
}

extern "C" HRESULT d3d11_native_create_device(IDXGIAdapter *adapter, UINT flags,
        const D3D_FEATURE_LEVEL *levels, UINT count, ID3D11Device **out)
{
    return CreateNativeDevice(adapter, flags, levels, count, false, out);
}

extern "C" HRESULT WINAPI RosD3D11CreateCompositionDevice(IDXGIAdapter *adapter, ID3D11Device **out)
{
    return CreateNativeDevice(adapter, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, true, out);
}

class NativeLuidAdapter final : public IDXGIAdapter
{
    LONG references = 1;
    LUID luid;
public:
    explicit NativeLuidAdapter(const LUID &adapter_luid) : luid(adapter_luid) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override
    {
        if (!out) return E_INVALIDARG;
        *out = NULL;
        if (!IsEqualGUID(iid, IID_IUnknown) && !IsEqualGUID(iid, IID_IDXGIObject) && !IsEqualGUID(iid, IID_IDXGIAdapter))
            return E_NOINTERFACE;
        *out = static_cast<IDXGIAdapter *>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&references); }
    ULONG STDMETHODCALLTYPE Release() override
    {
        ULONG count = InterlockedDecrement(&references);
        if (!count) delete this;
        return count;
    }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID, UINT, const void *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID, const IUnknown *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID, UINT *, void *) override { return DXGI_ERROR_NOT_FOUND; }
    HRESULT STDMETHODCALLTYPE GetParent(REFIID, void **out) override
    {
        if (out) *out = NULL;
        return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE EnumOutputs(UINT, IDXGIOutput **out) override
    {
        if (out) *out = NULL;
        return DXGI_ERROR_NOT_FOUND;
    }
    HRESULT STDMETHODCALLTYPE GetDesc(DXGI_ADAPTER_DESC *desc) override
    {
        if (!desc) return E_INVALIDARG;
        memset(desc, 0, sizeof(*desc));
        desc->AdapterLuid = luid;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CheckInterfaceSupport(REFGUID, LARGE_INTEGER *) override { return DXGI_ERROR_UNSUPPORTED; }
};

extern "C" HRESULT WINAPI RosD3D11CreateDeviceForAdapterLuid(const LUID *luid, UINT flags, ID3D11Device **out)
{
    static const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
            D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
    if (!out) return E_INVALIDARG;
    *out = NULL;
    if (!luid) return E_INVALIDARG;
    NativeLuidAdapter *adapter = new NativeLuidAdapter(*luid);
    if (!adapter) return E_OUTOFMEMORY;
    HRESULT hr = d3d11_native_create_device(adapter, flags, levels, ARRAYSIZE(levels), out);
    adapter->Release();
    return hr;
}

static bool NativeAddressModeValid(D3D11_TEXTURE_ADDRESS_MODE mode)
{
    return mode >= D3D11_TEXTURE_ADDRESS_WRAP && mode <= D3D11_TEXTURE_ADDRESS_MIRROR_ONCE;
}

static bool NativeComparisonValid(D3D11_COMPARISON_FUNC function)
{
    return function >= D3D11_COMPARISON_NEVER && function <= D3D11_COMPARISON_ALWAYS;
}

static bool NativeFilterValid(UINT filter, bool reduction)
{
    const UINT linear = D3D11_FILTER_MIN_MAG_MIP_LINEAR;

    if (filter & ~((D3D11_FILTER_REDUCTION_TYPE_MASK << D3D11_FILTER_REDUCTION_TYPE_SHIFT)
            | D3D11_ANISOTROPIC_FILTERING_BIT | linear))
        return false;
    if ((filter & D3D11_ANISOTROPIC_FILTERING_BIT) && (filter & linear) != linear) return false;
    return reduction || D3D11_DECODE_FILTER_REDUCTION(filter) < D3D11_FILTER_REDUCTION_TYPE_MINIMUM;
}

static bool NativeBlendFactorValid(D3D11_BLEND factor, bool alpha)
{
    switch (factor)
    {
        case D3D11_BLEND_SRC_COLOR: case D3D11_BLEND_INV_SRC_COLOR:
        case D3D11_BLEND_DEST_COLOR: case D3D11_BLEND_INV_DEST_COLOR:
        case D3D11_BLEND_SRC1_COLOR: case D3D11_BLEND_INV_SRC1_COLOR:
            return !alpha;
        case D3D11_BLEND_ZERO: case D3D11_BLEND_ONE:
        case D3D11_BLEND_SRC_ALPHA: case D3D11_BLEND_INV_SRC_ALPHA:
        case D3D11_BLEND_DEST_ALPHA: case D3D11_BLEND_INV_DEST_ALPHA:
        case D3D11_BLEND_SRC_ALPHA_SAT:
        case D3D11_BLEND_BLEND_FACTOR: case D3D11_BLEND_INV_BLEND_FACTOR:
        case D3D11_BLEND_SRC1_ALPHA: case D3D11_BLEND_INV_SRC1_ALPHA:
            return true;
        default:
            return false;
    }
}

static bool NativeBlendSecondSource(D3D11_BLEND factor)
{
    return factor >= D3D11_BLEND_SRC1_COLOR && factor <= D3D11_BLEND_INV_SRC1_ALPHA;
}

static bool NativeBlendTargetValid(const D3D11_BLEND_DESC1 *desc, UINT slot)
{
    const D3D11_RENDER_TARGET_BLEND_DESC1 &target = desc->RenderTarget[slot];

    if (target.RenderTargetWriteMask > D3D11_COLOR_WRITE_ENABLE_ALL) return false;
    if (!target.BlendEnable) return true;
    if (!NativeBlendFactorValid(target.SrcBlend, false) || !NativeBlendFactorValid(target.DestBlend, false)
            || !NativeBlendFactorValid(target.SrcBlendAlpha, true) || !NativeBlendFactorValid(target.DestBlendAlpha, true)
            || target.BlendOp < D3D11_BLEND_OP_ADD || target.BlendOp > D3D11_BLEND_OP_MAX
            || target.BlendOpAlpha < D3D11_BLEND_OP_ADD || target.BlendOpAlpha > D3D11_BLEND_OP_MAX)
        return false;

    const bool color = NativeBlendSecondSource(target.SrcBlend) || NativeBlendSecondSource(target.DestBlend);
    const bool alpha = NativeBlendSecondSource(target.SrcBlendAlpha) || NativeBlendSecondSource(target.DestBlendAlpha);
    if (!color && !alpha) return true;
    if (slot || (color && target.BlendOp >= D3D11_BLEND_OP_MIN) || (alpha && target.BlendOpAlpha >= D3D11_BLEND_OP_MIN))
        return false;
    for (UINT i = 1; desc->IndependentBlendEnable && i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
        if (desc->RenderTarget[i].BlendEnable) return false;
    return true;
}

static bool NativeSamplerValidLevel9(const D3D11_SAMPLER_DESC *desc, D3D_FEATURE_LEVEL level)
{
    const D3D11_TEXTURE_ADDRESS_MODE modes[] = {desc->AddressU, desc->AddressV, desc->AddressW};
    const bool comparison = D3D11_DECODE_IS_COMPARISON_FILTER(desc->Filter);
    const bool anisotropic = !!(desc->Filter & D3D11_ANISOTROPIC_FILTERING_BIT);
    bool border = false;

    for (UINT i = 0; i < ARRAYSIZE(modes); ++i)
    {
        if (modes[i] == D3D11_TEXTURE_ADDRESS_MIRROR_ONCE && level < D3D_FEATURE_LEVEL_9_2) return false;
        border |= modes[i] == D3D11_TEXTURE_ADDRESS_BORDER;
    }
    if (border && !comparison && level < D3D_FEATURE_LEVEL_9_3) return false;
    for (UINT i = 0; border && i < ARRAYSIZE(desc->BorderColor); ++i)
        if (desc->BorderColor[i] < 0.0f || desc->BorderColor[i] > 1.0f) return false;
    if (comparison && (anisotropic || desc->ComparisonFunc != D3D11_COMPARISON_LESS_EQUAL)) return false;
    if (anisotropic && desc->MaxAnisotropy > D3D_FL9_1_DEFAULT_MAX_ANISOTROPY && level < D3D_FEATURE_LEVEL_9_2)
        return false;
    /* Level 9 hardware starts at a whole mip level and has no last one. */
    return desc->MaxLOD == D3D11_FLOAT32_MAX && desc->MinLOD > -65536.0f && desc->MinLOD < 65536.0f
            && desc->MinLOD == static_cast<float>(static_cast<INT>(desc->MinLOD));
}

static bool NativeBlendFunctionsEqual(const D3D11_BLEND_DESC1 *desc)
{
    const D3D11_RENDER_TARGET_BLEND_DESC1 *first = NULL;

    for (UINT i = 0; desc->IndependentBlendEnable && i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
    {
        const D3D11_RENDER_TARGET_BLEND_DESC1 *target = &desc->RenderTarget[i];

        if (!target->BlendEnable) continue;
        if (first && (first->SrcBlend != target->SrcBlend || first->DestBlend != target->DestBlend
                || first->BlendOp != target->BlendOp || first->SrcBlendAlpha != target->SrcBlendAlpha
                || first->DestBlendAlpha != target->DestBlendAlpha || first->BlendOpAlpha != target->BlendOpAlpha))
            return false;
        first = target;
    }
    return true;
}

static bool NativeBlendValidLevel9(const D3D11_BLEND_DESC1 *desc, D3D_FEATURE_LEVEL level)
{
    const UINT count = desc->IndependentBlendEnable ? D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT : 1;

    if (desc->AlphaToCoverageEnable) return false;
    for (UINT i = 0; i < count; ++i)
    {
        const D3D11_RENDER_TARGET_BLEND_DESC1 &target = desc->RenderTarget[i];

        if (i < D3D_FL9_3_SIMULTANEOUS_RENDER_TARGET_COUNT && !target.BlendEnable != !desc->RenderTarget[0].BlendEnable)
            return false;
        if (i > 1 && i < D3D_FL9_3_SIMULTANEOUS_RENDER_TARGET_COUNT && level < D3D_FEATURE_LEVEL_9_3
                && target.RenderTargetWriteMask != desc->RenderTarget[1].RenderTargetWriteMask)
            return false;
        if (target.BlendEnable && (target.DestBlend == D3D11_BLEND_SRC_ALPHA_SAT
                || target.DestBlendAlpha == D3D11_BLEND_SRC_ALPHA_SAT
                || NativeBlendSecondSource(target.SrcBlend) || NativeBlendSecondSource(target.DestBlend)))
            return false;
    }
    return true;
}

static bool NativeStencilFaceValid(const D3D11_DEPTH_STENCILOP_DESC &face)
{
    return face.StencilFailOp >= D3D11_STENCIL_OP_KEEP && face.StencilFailOp <= D3D11_STENCIL_OP_DECR
            && face.StencilDepthFailOp >= D3D11_STENCIL_OP_KEEP && face.StencilDepthFailOp <= D3D11_STENCIL_OP_DECR
            && face.StencilPassOp >= D3D11_STENCIL_OP_KEEP && face.StencilPassOp <= D3D11_STENCIL_OP_DECR
            && NativeComparisonValid(face.StencilFunc);
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateSamplerState(const D3D11_SAMPLER_DESC *input, ID3D11SamplerState **out)
{
    if (out) *out = NULL;
    if (!input) return E_INVALIDARG;
    if (!NativeAddressModeValid(input->AddressU) || !NativeAddressModeValid(input->AddressV)
            || !NativeAddressModeValid(input->AddressW)
            || !NativeFilterValid(input->Filter, DriverTiledResourcesTier() >= D3D11_TILED_RESOURCES_TIER_2)
            || !(input->MipLODBias >= D3D11_MIP_LOD_BIAS_MIN && input->MipLODBias <= D3D11_MIP_LOD_BIAS_MAX)
            || input->MaxAnisotropy > D3D11_MAX_MAXANISOTROPY
            || (D3D11_DECODE_IS_COMPARISON_FILTER(input->Filter) && !NativeComparisonValid(input->ComparisonFunc))
            || input->MinLOD != input->MinLOD || input->MaxLOD != input->MaxLOD
            || (feature_level < D3D_FEATURE_LEVEL_10_0 && !NativeSamplerValidLevel9(input, feature_level)))
        return E_INVALIDARG;
    if (!functions.pfnCalcPrivateSamplerSize || !functions.pfnCreateSampler || !functions.pfnDestroySampler)
        return E_NOTIMPL;
    D3D11_SAMPLER_DESC desc = *input;
    NativeNormalizeSamplerDesc(&desc);
    if (!out) return S_FALSE;
    NativeLock guard(this);
    if ((*out = NativeFindState<ID3D11SamplerState>(this, NativeSamplerKind, desc))) return S_OK;
    NativeSampler *state = new NativeSampler(this);
    if (!state) return E_OUTOFMEMORY;
    state->desc = desc;
    state->destroy = functions.pfnDestroySampler;
    static_assert(sizeof(desc) == sizeof(D3D10_DDI_SAMPLER_DESC), "Sampler descriptor ABI");
    const D3D10_DDI_SAMPLER_DESC *ddi_desc = reinterpret_cast<const D3D10_DDI_SAMPLER_DESC *>(&desc);
    SIZE_T size = functions.pfnCalcPrivateSamplerSize(driver_device, ddi_desc);
    state->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!state->handle.pDrvPrivate) { state->Release(); return E_OUTOFMEMORY; }
    D3D10DDI_HRTSAMPLER runtime_state = {state};
    BeginCall();
    functions.pfnCreateSampler(driver_device, ddi_desc, state->handle, runtime_state);
    HRESULT hr = operation_error;
    if (FAILED(hr)) { state->Release(); return hr; }
    state->created = true;
    state->cache_entry.Insert(NativeStateBucket(this, NativeSamplerKind, desc), state, &state->desc, sizeof(desc));
    *out = state;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateBlendState(const D3D11_BLEND_DESC *input, ID3D11BlendState **out)
{
    if (out) *out = NULL;
    if (!input) return E_INVALIDARG;

    D3D11_BLEND_DESC1 desc = {};
    desc.AlphaToCoverageEnable = input->AlphaToCoverageEnable;
    desc.IndependentBlendEnable = input->IndependentBlendEnable;
    for (UINT i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
    {
        desc.RenderTarget[i].BlendEnable = input->RenderTarget[i].BlendEnable;
        desc.RenderTarget[i].LogicOpEnable = FALSE;
        desc.RenderTarget[i].SrcBlend = input->RenderTarget[i].SrcBlend;
        desc.RenderTarget[i].DestBlend = input->RenderTarget[i].DestBlend;
        desc.RenderTarget[i].BlendOp = input->RenderTarget[i].BlendOp;
        desc.RenderTarget[i].SrcBlendAlpha = input->RenderTarget[i].SrcBlendAlpha;
        desc.RenderTarget[i].DestBlendAlpha = input->RenderTarget[i].DestBlendAlpha;
        desc.RenderTarget[i].BlendOpAlpha = input->RenderTarget[i].BlendOpAlpha;
        desc.RenderTarget[i].LogicOp = D3D11_LOGIC_OP_COPY;
        desc.RenderTarget[i].RenderTargetWriteMask = input->RenderTarget[i].RenderTargetWriteMask;
    }

    ID3D11BlendState1 *state = NULL;
    HRESULT hr = CreateBlendState1(&desc, out ? &state : NULL);
    if (SUCCEEDED(hr) && out) *out = state;
    return hr;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateBlendState1(const D3D11_BLEND_DESC1 *input,
        ID3D11BlendState1 **out)
{
    if (out) *out = NULL;
    if (!input) return E_INVALIDARG;
    if (!functions.pfnCalcPrivateBlendStateSize || !functions.pfnCreateBlendState
            || !functions.pfnDestroyBlendState) return E_NOTIMPL;

    if ((feature_level < D3D_FEATURE_LEVEL_10_0 && !NativeBlendValidLevel9(input, feature_level))
            || (feature_level < D3D_FEATURE_LEVEL_10_1 && !NativeBlendFunctionsEqual(input)))
        return E_INVALIDARG;

    /* The API ignores render targets 1..7 unless independent blending is
     * enabled, and ignores blend factors and operations for disabled targets.
     * Canonicalize those don't-care fields before crossing the DDI boundary;
     * UMDs receive valid enum values in every slot and GetDesc() exposes the
     * same normalized state as the system D3D11 runtime. */
    D3D11_BLEND_DESC1 desc = {};
    D3D11_BLEND_DESC driver_desc = {};
    desc.AlphaToCoverageEnable = driver_desc.AlphaToCoverageEnable = !!input->AlphaToCoverageEnable;
    desc.IndependentBlendEnable = driver_desc.IndependentBlendEnable = !!input->IndependentBlendEnable;
    for (UINT i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
    {
        const D3D11_RENDER_TARGET_BLEND_DESC1 &source =
                input->RenderTarget[input->IndependentBlendEnable ? i : 0];
        D3D11_RENDER_TARGET_BLEND_DESC1 &target = desc.RenderTarget[i];
        D3D11_RENDER_TARGET_BLEND_DESC &driver_target = driver_desc.RenderTarget[i];

        /* D3D11_FEATURE_DATA_D3D11_OPTIONS reports OutputMergerLogicOp as
         * false for a D3D11.0 DDI.  The 11.1 runtime interface still exists,
         * but must not manufacture logic-op support that the UMD did not
         * advertise. */
        if (source.LogicOpEnable && (!wddm20 || !options_caps.OutputMergerLogicOp || input->IndependentBlendEnable
                || source.BlendEnable || source.LogicOp > D3D11_LOGIC_OP_OR_INVERTED))
            return E_INVALIDARG;
        if (!NativeBlendTargetValid(input, input->IndependentBlendEnable ? i : 0))
            return E_INVALIDARG;

        target.BlendEnable = driver_target.BlendEnable = !!source.BlendEnable;
        target.LogicOpEnable = !!source.LogicOpEnable;
        target.LogicOp = source.LogicOpEnable ? source.LogicOp : D3D11_LOGIC_OP_COPY;
        target.RenderTargetWriteMask = driver_target.RenderTargetWriteMask = source.RenderTargetWriteMask;
        if (driver_target.BlendEnable)
        {
            target.SrcBlend = driver_target.SrcBlend = source.SrcBlend;
            target.DestBlend = driver_target.DestBlend = source.DestBlend;
            target.BlendOp = driver_target.BlendOp = source.BlendOp;
            target.SrcBlendAlpha = driver_target.SrcBlendAlpha = source.SrcBlendAlpha;
            target.DestBlendAlpha = driver_target.DestBlendAlpha = source.DestBlendAlpha;
            target.BlendOpAlpha = driver_target.BlendOpAlpha = source.BlendOpAlpha;
        }
        else
        {
            target.SrcBlend = driver_target.SrcBlend = D3D11_BLEND_ONE;
            target.SrcBlendAlpha = driver_target.SrcBlendAlpha = D3D11_BLEND_ONE;
            target.DestBlend = driver_target.DestBlend = D3D11_BLEND_ZERO;
            target.DestBlendAlpha = driver_target.DestBlendAlpha = D3D11_BLEND_ZERO;
            target.BlendOp = driver_target.BlendOp = D3D11_BLEND_OP_ADD;
            target.BlendOpAlpha = driver_target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
        }
    }

    if (!out) return S_FALSE;
    static_assert(sizeof(D3D11_BLEND_DESC) == sizeof(D3D10_1_DDI_BLEND_DESC), "Blend descriptor ABI");
    const D3D10_1_DDI_BLEND_DESC *ddi_desc =
            reinterpret_cast<const D3D10_1_DDI_BLEND_DESC *>(&driver_desc);
    NativeLock guard(this);
    if ((*out = NativeFindState<ID3D11BlendState1>(this, NativeBlendKind, desc))) return S_OK;
    NativeBlend *state = new NativeBlend(this);
    if (!state) return E_OUTOFMEMORY;
    state->desc = desc;
    state->destroy = functions.pfnDestroyBlendState;
    D3D11_1_DDI_BLEND_DESC wide_desc = NativeWddm20Convert(*ddi_desc);
    for (UINT i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
    {
        wide_desc.RenderTarget[i].LogicOpEnable = desc.RenderTarget[i].LogicOpEnable;
        wide_desc.RenderTarget[i].LogicOp = static_cast<D3D11_1_DDI_LOGIC_OP>(desc.RenderTarget[i].LogicOp);
    }
    bool wide = wddm20 && wddm20_functions.pfnCalcPrivateBlendStateSize && wddm20_functions.pfnCreateBlendState;
    SIZE_T size = wide ? wddm20_functions.pfnCalcPrivateBlendStateSize(driver_device, &wide_desc)
            : functions.pfnCalcPrivateBlendStateSize(driver_device, ddi_desc);
    state->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!state->handle.pDrvPrivate) { state->Release(); return E_OUTOFMEMORY; }
    D3D10DDI_HRTBLENDSTATE runtime_state = {state};
    BeginCall();
    if (wide) wddm20_functions.pfnCreateBlendState(driver_device, &wide_desc, state->handle, runtime_state);
    else functions.pfnCreateBlendState(driver_device, ddi_desc, state->handle, runtime_state);
    HRESULT hr = operation_error;
    if (FAILED(hr)) { state->Release(); return hr; }
    state->created = true;
    state->cache_entry.Insert(NativeStateBucket(this, NativeBlendKind, desc), state, &state->desc, sizeof(desc));
    *out = state;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateRasterizerState(const D3D11_RASTERIZER_DESC *input,
        ID3D11RasterizerState **out)
{
    if (out) *out = NULL;
    if (!input) return E_INVALIDARG;
    D3D11_RASTERIZER_DESC1 desc = {};
    memcpy(&desc, input, sizeof(*input));
    desc.ForcedSampleCount = 0;
    ID3D11RasterizerState1 *state = NULL;
    HRESULT hr = CreateRasterizerState1(&desc, out ? &state : NULL);
    if (SUCCEEDED(hr) && out) *out = state;
    return hr;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateRasterizerState1(const D3D11_RASTERIZER_DESC1 *input,
        ID3D11RasterizerState1 **out)
{
    if (out) *out = NULL;
    if (!input) return E_INVALIDARG;
    D3D11_RASTERIZER_DESC2 desc = {};
    memcpy(&desc, input, sizeof(*input));
    desc.ConservativeRaster = D3D11_CONSERVATIVE_RASTERIZATION_MODE_OFF;
    ID3D11RasterizerState2 *state = NULL;
    HRESULT hr = CreateRasterizerState2(&desc, out ? &state : NULL);
    if (SUCCEEDED(hr) && out) *out = state;
    return hr;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateRasterizerState2(const D3D11_RASTERIZER_DESC2 *input,
        ID3D11RasterizerState2 **out)
{
    if (out) *out = NULL;
    if (!input) return E_INVALIDARG;
    if ((input->FillMode != D3D11_FILL_WIREFRAME && input->FillMode != D3D11_FILL_SOLID)
            || input->CullMode < D3D11_CULL_NONE || input->CullMode > D3D11_CULL_BACK
            || input->DepthBiasClamp != input->DepthBiasClamp || input->SlopeScaledDepthBias != input->SlopeScaledDepthBias)
        return E_INVALIDARG;
    bool extended = wddm20 && wddm20_functions.pfnCalcPrivateRasterizerStateSize
            && wddm20_functions.pfnCreateRasterizerState;
    if (feature_level <= D3D_FEATURE_LEVEL_9_3 && (input->DepthBiasClamp != 0.0f || !input->DepthClipEnable))
        return E_OUTOFMEMORY;
    if (input->ConservativeRaster > D3D11_CONSERVATIVE_RASTERIZATION_MODE_ON) return E_INVALIDARG;
    if (input->ConservativeRaster && (!extended || !ConservativeRasterizationTier() || input->FillMode != D3D11_FILL_SOLID))
        return E_INVALIDARG;
    switch (input->ForcedSampleCount)
    {
        case 0: break;
        case 1:
            if (!extended || (input->MultisampleEnable && feature_level < D3D_FEATURE_LEVEL_11_1)) return E_INVALIDARG;
            break;
        case 4: case 8:
            if (!extended || feature_level < D3D_FEATURE_LEVEL_11_0) return E_INVALIDARG;
            break;
        case 16:
            if (!extended || feature_level < D3D_FEATURE_LEVEL_11_1) return E_INVALIDARG;
            break;
        default: return E_INVALIDARG;
    }
    if (!functions.pfnCalcPrivateRasterizerStateSize || !functions.pfnCreateRasterizerState
            || !functions.pfnDestroyRasterizerState) return E_NOTIMPL;
    if (!out) return S_FALSE;

    D3D11_RASTERIZER_DESC2 desc = *input;
    desc.FrontCounterClockwise = !!desc.FrontCounterClockwise;
    desc.DepthClipEnable = !!desc.DepthClipEnable;
    desc.ScissorEnable = !!desc.ScissorEnable;
    desc.MultisampleEnable = !!desc.MultisampleEnable;
    desc.AntialiasedLineEnable = !!desc.AntialiasedLineEnable;
    D3D11_RASTERIZER_DESC driver_desc;
    memcpy(&driver_desc, &desc, sizeof(driver_desc));
    static_assert(sizeof(D3D11_RASTERIZER_DESC) == sizeof(D3D10_DDI_RASTERIZER_DESC),
            "Rasterizer descriptor ABI");
    const D3D10_DDI_RASTERIZER_DESC *ddi_desc =
            reinterpret_cast<const D3D10_DDI_RASTERIZER_DESC *>(&driver_desc);
    static_assert(sizeof(D3D11_RASTERIZER_DESC2) == sizeof(D3DWDDM2_0DDI_RASTERIZER_DESC)
            && offsetof(D3D11_RASTERIZER_DESC2, ConservativeRaster)
            == offsetof(D3DWDDM2_0DDI_RASTERIZER_DESC, ConservativeRasterizationMode),
            "Rasterizer descriptor 2 ABI");
    const D3DWDDM2_0DDI_RASTERIZER_DESC *wide_desc =
            reinterpret_cast<const D3DWDDM2_0DDI_RASTERIZER_DESC *>(&desc);
    NativeLock guard(this);
    if ((*out = NativeFindState<ID3D11RasterizerState2>(this, NativeRasterizerKind, desc))) return S_OK;
    NativeRasterizer *state = new NativeRasterizer(this);
    if (!state) return E_OUTOFMEMORY;
    state->desc = desc;
    state->destroy = functions.pfnDestroyRasterizerState;
    SIZE_T size = extended ? wddm20_functions.pfnCalcPrivateRasterizerStateSize(driver_device, wide_desc)
            : functions.pfnCalcPrivateRasterizerStateSize(driver_device, ddi_desc);
    state->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!state->handle.pDrvPrivate) { state->Release(); return E_OUTOFMEMORY; }
    D3D10DDI_HRTRASTERIZERSTATE runtime_state = {state};
    BeginCall();
    if (extended) wddm20_functions.pfnCreateRasterizerState(driver_device, wide_desc, state->handle, runtime_state);
    else functions.pfnCreateRasterizerState(driver_device, ddi_desc, state->handle, runtime_state);
    HRESULT hr = operation_error;
    if (FAILED(hr)) { state->Release(); return hr; }
    state->created = true;
    state->cache_entry.Insert(NativeStateBucket(this, NativeRasterizerKind, desc), state, &state->desc, sizeof(desc));
    *out = state;
    return S_OK;
}

static UINT ReadDword(const BYTE *data)
{
    UINT value;
    memcpy(&value, data, sizeof(value));
    return value;
}

static UINT NativeSignatureSystemValue(UINT name, UINT index)
{
    /* DXBC reflection groups tessellation factors by semantic; the DDI uses
     * the scalar system-value names from the shader instruction encoding. */
    switch (name)
    {
        case D3D_NAME_FINAL_QUAD_EDGE_TESSFACTOR:
            return D3D11_SB_NAME_FINAL_QUAD_U_EQ_0_EDGE_TESSFACTOR + index;
        case D3D_NAME_FINAL_QUAD_INSIDE_TESSFACTOR:
            return D3D11_SB_NAME_FINAL_QUAD_U_INSIDE_TESSFACTOR + index;
        case D3D_NAME_FINAL_TRI_EDGE_TESSFACTOR:
            return D3D11_SB_NAME_FINAL_TRI_U_EQ_0_EDGE_TESSFACTOR + index;
        case D3D_NAME_FINAL_TRI_INSIDE_TESSFACTOR:
            return D3D11_SB_NAME_FINAL_TRI_INSIDE_TESSFACTOR;
        case D3D_NAME_FINAL_LINE_DETAIL_TESSFACTOR:
            return D3D11_SB_NAME_FINAL_LINE_DETAIL_TESSFACTOR;
        case D3D_NAME_FINAL_LINE_DENSITY_TESSFACTOR:
            return D3D11_SB_NAME_FINAL_LINE_DENSITY_TESSFACTOR;
        default:
            return name < D3D_NAME_TARGET ? name : D3D10_SB_NAME_UNDEFINED;
    }
}

class NativeShaderBytecode
{
    const BYTE *output_signature = NULL;
    UINT output_signature_size = 0, output_signature_stride = 0;
    bool output_signature_streams = false;
public:
    const UINT *tokens = NULL;
    bool interfaces = false;
    D3D10DDIARG_STAGE_IO_SIGNATURES signatures = {};
    D3D11_1DDIARG_STAGE_IO_SIGNATURES modern_signatures = {};
    D3D11DDIARG_TESSELLATION_IO_SIGNATURES tessellation = {};
    D3D11_1DDIARG_TESSELLATION_IO_SIGNATURES modern_tessellation = {};
    ~NativeShaderBytecode()
    {
        HeapFree(GetProcessHeap(), 0, signatures.pInputSignature);
        HeapFree(GetProcessHeap(), 0, signatures.pOutputSignature);
        HeapFree(GetProcessHeap(), 0, modern_signatures.pInputSignature);
        HeapFree(GetProcessHeap(), 0, modern_signatures.pOutputSignature);
        HeapFree(GetProcessHeap(), 0, tessellation.pPatchConstantSignature);
        HeapFree(GetProcessHeap(), 0, modern_tessellation.pPatchConstantSignature);
    }
    HRESULT ReadSignature(const BYTE *data, UINT size, UINT tag, UINT kind)
    {
        if (size < 8) return E_INVALIDARG;
        UINT count = ReadDword(data);
        bool stream = tag == 0x31475349 || tag == 0x3147534f || tag == 0x3547534f || tag == 0x31475350;
        UINT stride = stream ? (tag == 0x3547534f ? 28 : 32) : 24;
        if (count > (size - 8) / stride) return E_INVALIDARG;
        D3D10DDIARG_SIGNATURE_ENTRY *entries = static_cast<D3D10DDIARG_SIGNATURE_ENTRY *>(
                HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, count ? count * sizeof(*entries) : 1));
        if (!entries) return E_OUTOFMEMORY;
        D3D11_1DDIARG_SIGNATURE_ENTRY2 *modern = static_cast<D3D11_1DDIARG_SIGNATURE_ENTRY2 *>(
                HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, count ? count * sizeof(*modern) : 1));
        if (!modern)
        {
            HeapFree(GetProcessHeap(), 0, entries);
            return E_OUTOFMEMORY;
        }
        for (UINT i = 0; i < count; ++i)
        {
            const BYTE *entry = data + 8 + i * stride + (stream ? 4 : 0);
            entries[i].SystemValue = NativeSignatureSystemValue(ReadDword(entry + 8), ReadDword(entry + 4));
            entries[i].Register = ReadDword(entry + 16);
            entries[i].Mask = entry[20] & 0x0f;
            modern[i].SystemValue = static_cast<D3D10_SB_NAME>(entries[i].SystemValue);
            modern[i].Register = entries[i].Register;
            modern[i].Mask = entries[i].Mask;
            modern[i].RegisterComponentType = static_cast<D3D10_SB_REGISTER_COMPONENT_TYPE>(ReadDword(entry + 12));
            modern[i].Stream = stream ? ReadDword(data + 8 + i * stride) : 0;
            modern[i].MinPrecision = static_cast<D3D11_SB_OPERAND_MIN_PRECISION>(stride == 32 ? ReadDword(entry + 24) : 0);
        }
        if (kind == 0)
        {
            HeapFree(GetProcessHeap(), 0, signatures.pInputSignature);
            signatures.pInputSignature = entries;
            signatures.NumInputSignatureEntries = count;
            HeapFree(GetProcessHeap(), 0, modern_signatures.pInputSignature);
            modern_signatures.pInputSignature = modern;
            modern_signatures.NumInputSignatureEntries = count;
        }
        else if (kind == 1)
        {
            output_signature = data;
            output_signature_size = size;
            output_signature_stride = stride;
            output_signature_streams = stream;
            HeapFree(GetProcessHeap(), 0, signatures.pOutputSignature);
            signatures.pOutputSignature = entries;
            signatures.NumOutputSignatureEntries = count;
            HeapFree(GetProcessHeap(), 0, modern_signatures.pOutputSignature);
            modern_signatures.pOutputSignature = modern;
            modern_signatures.NumOutputSignatureEntries = count;
        }
        else
        {
            HeapFree(GetProcessHeap(), 0, tessellation.pPatchConstantSignature);
            tessellation.pPatchConstantSignature = entries;
            tessellation.NumPatchConstantSignatureEntries = count;
            HeapFree(GetProcessHeap(), 0, modern_tessellation.pPatchConstantSignature);
            modern_tessellation.pPatchConstantSignature = modern;
            modern_tessellation.NumPatchConstantSignatureEntries = count;
        }
        return S_OK;
    }
    bool level9 = false;

    /* A driver sees the outputs of the stream that is drawn, and none when no stream is. */
    void KeepOutputStream(UINT stream)
    {
        auto *entries = const_cast<D3D10DDIARG_SIGNATURE_ENTRY *>(signatures.pOutputSignature);
        auto *modern = const_cast<D3D11_1DDIARG_SIGNATURE_ENTRY2 *>(modern_signatures.pOutputSignature);
        const UINT count = signatures.NumOutputSignatureEntries;
        UINT kept = 0;

        assert(count == modern_signatures.NumOutputSignatureEntries);
        for (UINT i = 0; i < count; ++i)
        {
            if (modern[i].Stream != stream) continue;
            entries[kept] = entries[i];
            modern[kept] = modern[i];
            ++kept;
        }
        assert(kept <= count);
        signatures.NumOutputSignatureEntries = kept;
        modern_signatures.NumOutputSignatureEntries = kept;
    }

    HRESULT Parse(const void *code, SIZE_T length, UINT shader_type)
    {
        if (!code || length < 32) return E_INVALIDARG;
        const BYTE *data = static_cast<const BYTE *>(code);
        if (ReadDword(data) != 0x43425844) return E_INVALIDARG;
        UINT size = ReadDword(data + 24), chunks = ReadDword(data + 28);
        if (size > length || size < 32 || chunks > (size - 32) / 4) return E_INVALIDARG;
        for (UINT i = 0; i < chunks; ++i)
        {
            UINT offset = ReadDword(data + 32 + i * 4);
            if ((offset & 3) || offset > size - 8) return E_INVALIDARG;
            UINT tag = ReadDword(data + offset), chunk_size = ReadDword(data + offset + 4);
            if (chunk_size > size - offset - 8) return E_INVALIDARG;
            const BYTE *chunk = data + offset + 8;
            if (tag == 0x52444853 || tag == 0x58454853)
            {
                if (chunk_size < 8 || (shader_type != ~0u && (ReadDword(chunk) >> 16) != shader_type)
                        || ReadDword(chunk + 4) < 2 || ReadDword(chunk + 4) > chunk_size / 4) return E_INVALIDARG;
                tokens = reinterpret_cast<const UINT *>(chunk);
            }
            else if (tag == 0x396e6f41)
                level9 = true;
            else if (tag == 0x45434649)
                interfaces = true;
            else if (tag == 0x4e475349 || tag == 0x31475349 || tag == 0x4e47534f || tag == 0x3147534f
                    || tag == 0x3547534f || tag == 0x47534350 || tag == 0x31475350)
            {
                HRESULT hr = ReadSignature(chunk, chunk_size, tag, tag == 0x4e475349 || tag == 0x31475349 ? 0
                        : tag == 0x47534350 || tag == 0x31475350 ? 2 : 1);
                if (FAILED(hr)) return hr;
            }
        }
        tessellation.pInputSignature = signatures.pInputSignature;
        tessellation.NumInputSignatureEntries = signatures.NumInputSignatureEntries;
        tessellation.pOutputSignature = signatures.pOutputSignature;
        tessellation.NumOutputSignatureEntries = signatures.NumOutputSignatureEntries;
        modern_tessellation.pInputSignature = modern_signatures.pInputSignature;
        modern_tessellation.NumInputSignatureEntries = modern_signatures.NumInputSignatureEntries;
        modern_tessellation.pOutputSignature = modern_signatures.pOutputSignature;
        modern_tessellation.NumOutputSignatureEntries = modern_signatures.NumOutputSignatureEntries;
        return tokens || (shader_type == ~0u && output_signature) ? S_OK : E_INVALIDARG;
    }
    const D3D11_1DDIARG_SIGNATURE_ENTRY2 *FindOutput(const char *semantic, UINT index, UINT stream) const
    {
        for (UINT i = 0; i < modern_signatures.NumOutputSignatureEntries; ++i)
        {
            const BYTE *entry = output_signature + 8 + i * output_signature_stride
                    + (output_signature_streams ? 4 : 0);
            UINT name = ReadDword(entry);
            if (name >= output_signature_size
                    || !memchr(output_signature + name, 0, output_signature_size - name)) return NULL;
            const auto *signature = &modern_signatures.pOutputSignature[i];
            if (signature->Stream == stream && ReadDword(entry + 4) == index
                    && !stricmp(reinterpret_cast<const char *>(output_signature + name), semantic))
                return signature;
        }
        return NULL;
    }
};

#ifndef D3D11_SB_GLOBAL_FLAG_ENABLE_DOUBLE_PRECISION_FLOAT_OPS
#define D3D11_SB_GLOBAL_FLAG_ENABLE_DOUBLE_PRECISION_FLOAT_OPS (1u << 12)
#endif
#ifndef D3D11_SB_GLOBAL_FLAG_ENABLE_RAW_AND_STRUCTURED_BUFFERS
#define D3D11_SB_GLOBAL_FLAG_ENABLE_RAW_AND_STRUCTURED_BUFFERS (1u << 14)
#endif

static bool NativeShaderFeaturesSupported(NativeDevice *device, const UINT *tokens, UINT model)
{
    if (tokens[1] < 3 || (tokens[2] & 0x7ff) != D3D10_SB_OPCODE_DCL_GLOBAL_FLAGS) return true;
    UINT flags = tokens[2];
    if ((flags & D3D11_SB_GLOBAL_FLAG_ENABLE_DOUBLE_PRECISION_FLOAT_OPS)
            && !(device->shader_caps & D3D11DDICAPS_SHADER_DOUBLES)) return false;
    return model >= 0x50 || !(flags & D3D11_SB_GLOBAL_FLAG_ENABLE_RAW_AND_STRUCTURED_BUFFERS)
            || (device->shader_caps & D3D11DDICAPS_SHADER_COMPUTE_PLUS_RAW_AND_STRUCTURED_BUFFERS_IN_SHADER_4_X);
}

template<class Interface, const GUID *iid>
static HRESULT CreateNativeShader(NativeDevice *device, const void *code, SIZE_T length,
        ID3D11ClassLinkage *linkage, Interface **out, UINT type)
{
    if (out) *out = NULL;
    NativeShaderBytecode bytecode;
    HRESULT hr = bytecode.Parse(code, length, type);
    if (FAILED(hr)) return hr;
    if (device->feature_level < D3D_FEATURE_LEVEL_10_0 && !bytecode.level9) return E_INVALIDARG;
    UINT model = bytecode.tokens[0] & 0xff;
    UINT maximum = device->feature_level >= D3D_FEATURE_LEVEL_11_0 ? 0x50
            : device->feature_level >= D3D_FEATURE_LEVEL_10_1 ? 0x41 : 0x40;
    bool tessellation = type == 3 || type == 4;
    bool compute = type == 5;
    if ((model != 0x40 && model != 0x41 && model != 0x50) || model > maximum
            || (tessellation && (model != 0x50 || device->feature_level < D3D_FEATURE_LEVEL_11_0))
            || (compute && device->feature_level < D3D_FEATURE_LEVEL_11_0
                && !(device->shader_caps & D3D11DDICAPS_SHADER_COMPUTE_PLUS_RAW_AND_STRUCTURED_BUFFERS_IN_SHADER_4_X))
            || !NativeShaderFeaturesSupported(device, bytecode.tokens, model))
        return E_INVALIDARG;
    if ((type == 1 || type == 4) && !device->options3_caps.VPAndRTArrayIndexFromAnyShaderFeedingRasterizer)
    {
        for (UINT i = 0; i < bytecode.signatures.NumOutputSignatureEntries; ++i)
        {
            UINT system_value = bytecode.signatures.pOutputSignature[i].SystemValue;
            if (system_value == D3D10_SB_NAME_RENDER_TARGET_ARRAY_INDEX
                    || system_value == D3D10_SB_NAME_VIEWPORT_ARRAY_INDEX) return E_INVALIDARG;
        }
    }
    if (linkage && bytecode.interfaces) return E_NOTIMPL;
    auto &f = device->functions;
    auto &m = device->wddm20_functions;
    PFND3D10DDI_CREATEVERTEXSHADER create = type == 0 ? f.pfnCreatePixelShader
            : type == 1 ? f.pfnCreateVertexShader : f.pfnCreateGeometryShader;
    PFND3D11_1DDI_CREATEVERTEXSHADER modern_create = type == 0 ? m.pfnCreatePixelShader
            : type == 1 ? m.pfnCreateVertexShader : m.pfnCreateGeometryShader;
    PFND3D11DDI_CREATEHULLSHADER create_tessellation = type == 3 ? f.pfnCreateHullShader : f.pfnCreateDomainShader;
    PFND3D11_1DDI_CREATEHULLSHADER modern_create_tessellation = type == 3 ? m.pfnCreateHullShader : m.pfnCreateDomainShader;
    if (!f.pfnDestroyShader) return E_NOTIMPL;
    if (tessellation)
    {
        if (device->wddm20 ? (!m.pfnCalcPrivateTessellationShaderSize || !modern_create_tessellation)
                : (!f.pfnCalcPrivateTessellationShaderSize || !create_tessellation)) return E_NOTIMPL;
    }
    else if ((compute && !f.pfnCreateComputeShader) || (device->wddm20
            ? (!m.pfnCalcPrivateShaderSize || (!compute && !modern_create))
            : (!f.pfnCalcPrivateShaderSize || (!compute && !create)))) return E_NOTIMPL;
    if (!out) return S_FALSE;
    if (type == 2) bytecode.KeepOutputStream(0);
    NativeLock guard(device);
    NativeShader<Interface, iid> *shader = new NativeShader<Interface, iid>(device);
    if (!shader) return E_OUTOFMEMORY;
    device->BeginCall();
    SIZE_T size;
    if (tessellation)
        size = device->wddm20
                ? m.pfnCalcPrivateTessellationShaderSize(device->driver_device, bytecode.tokens, &bytecode.modern_tessellation)
                : f.pfnCalcPrivateTessellationShaderSize(device->driver_device, bytecode.tokens, &bytecode.tessellation);
    else
        size = device->wddm20
                ? m.pfnCalcPrivateShaderSize(device->driver_device, bytecode.tokens, &bytecode.modern_signatures)
                : f.pfnCalcPrivateShaderSize(device->driver_device, bytecode.tokens, &bytecode.signatures);
    if (FAILED(device->operation_error)) { hr = device->operation_error; shader->Release(); return hr; }
    shader->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!shader->handle.pDrvPrivate) { shader->Release(); return E_OUTOFMEMORY; }
    D3D10DDI_HRTSHADER runtime_shader = {shader};
    device->BeginCall();
    if (compute)
        f.pfnCreateComputeShader(device->driver_device, bytecode.tokens, shader->handle, runtime_shader);
    else if (tessellation)
    {
        if (device->wddm20)
            modern_create_tessellation(device->driver_device, bytecode.tokens, shader->handle, runtime_shader, &bytecode.modern_tessellation);
        else
            create_tessellation(device->driver_device, bytecode.tokens, shader->handle, runtime_shader, &bytecode.tessellation);
    }
    else if (device->wddm20)
        modern_create(device->driver_device, bytecode.tokens, shader->handle, runtime_shader, &bytecode.modern_signatures);
    else
        create(device->driver_device, bytecode.tokens, shader->handle, runtime_shader, &bytecode.signatures);
    hr = device->operation_error;
    if (FAILED(hr)) { shader->Release(); return hr; }
    shader->created = true;
    *out = shader;
    return S_OK;
}

#define NATIVE_CREATE_SHADER(Kind, Type) \
HRESULT STDMETHODCALLTYPE NativeDevice::Create##Kind##Shader(const void *code, SIZE_T length, \
        ID3D11ClassLinkage *linkage, ID3D11##Kind##Shader **out) \
{ \
    return CreateNativeShader<ID3D11##Kind##Shader, &IID_ID3D11##Kind##Shader>(this, code, length, linkage, out, Type); \
}
NATIVE_CREATE_SHADER(Pixel, 0)
NATIVE_CREATE_SHADER(Vertex, 1)
NATIVE_CREATE_SHADER(Geometry, 2)
NATIVE_CREATE_SHADER(Hull, 3)
NATIVE_CREATE_SHADER(Domain, 4)
NATIVE_CREATE_SHADER(Compute, 5)
#undef NATIVE_CREATE_SHADER

#include "native_so.inl"

static HRESULT NativeBuildShaderResourceView(NativeDevice *device, ID3D11Resource *resource,
        const D3D11DDIARG_CREATESHADERRESOURCEVIEW &args, const D3D11_SHADER_RESOURCE_VIEW_DESC &desc, UINT plane, ID3D11ShaderResourceView **out)
{
    if (!out) return S_FALSE;
    NativeLock guard(device);
    NativePlaneScope scope(device, plane);
    NativeShaderResourceView *view = new NativeShaderResourceView(device);
    if (!view) return E_OUTOFMEMORY;
    view->texture = resource;
    view->plane_slice = plane;
    NativeRetainResource(resource);
    view->resource_handle = args.hDrvResource;
    view->desc = desc;
    view->desc.Format = args.Format;
    SIZE_T size = device->functions.pfnCalcPrivateShaderResourceViewSize(device->driver_device, &args);
    view->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!view->handle.pDrvPrivate) { view->Release(); return E_OUTOFMEMORY; }
    D3D10DDI_HRTSHADERRESOURCEVIEW runtime_view = {view};
    device->BeginCall();
    device->functions.pfnCreateShaderResourceView(device->driver_device, &args, view->handle, runtime_view);
    HRESULT hr = device->operation_error;
    if (FAILED(hr)) { view->Release(); return hr; }
    view->created = true;
    *out = view;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateShaderResourceView(ID3D11Resource *resource,
        const D3D11_SHADER_RESOURCE_VIEW_DESC *input, ID3D11ShaderResourceView **out)
{
    return CreateShaderView(resource, input, NATIVE_PLANE_OF_FORMAT, out);
}

HRESULT NativeDevice::CreateShaderView(ID3D11Resource *resource,
        const D3D11_SHADER_RESOURCE_VIEW_DESC *input, UINT plane, ID3D11ShaderResourceView **out)
{
    if (out) *out = NULL;
    if (!functions.pfnCalcPrivateShaderResourceViewSize || !functions.pfnCreateShaderResourceView
            || !functions.pfnDestroyShaderResourceView) return E_NOTIMPL;
    if (NativeBuffer *buffer = GetNativeBuffer(resource, this))
    {
        if (!(buffer->desc.BindFlags & D3D11_BIND_SHADER_RESOURCE)) return E_INVALIDARG;
        bool structured = !!(buffer->desc.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_STRUCTURED);
        D3D11_SHADER_RESOURCE_VIEW_DESC desc = {};
        if (input) desc = *input;
        else if (structured)
        {
            desc.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
            desc.Buffer.NumElements = buffer->desc.ByteWidth / buffer->desc.StructureByteStride;
        }
        else return E_INVALIDARG;
        if (desc.ViewDimension != D3D11_SRV_DIMENSION_BUFFER && desc.ViewDimension != D3D11_SRV_DIMENSION_BUFFEREX)
            return E_INVALIDARG;
        UINT flags = desc.ViewDimension == D3D11_SRV_DIMENSION_BUFFEREX ? desc.BufferEx.Flags & D3D11_BUFFEREX_SRV_FLAG_RAW : 0;
        UINT stride = 0;
        if (flags)
        {
            if (ddi10 || structured || !(buffer->desc.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS)
                    || desc.Format != DXGI_FORMAT_R32_TYPELESS
                    || desc.BufferEx.FirstElement * sizeof(UINT) % D3D11_RAW_UAV_SRV_BYTE_ALIGNMENT) return E_INVALIDARG;
            stride = sizeof(UINT);
        }
        else if (structured)
        {
            if (desc.Format != DXGI_FORMAT_UNKNOWN) return E_INVALIDARG;
            stride = buffer->desc.StructureByteStride;
        }
        else
        {
            HRESULT hr = NativeBufferViewStride(this, desc.Format, false, &stride);
            if (FAILED(hr)) return hr;
        }
        if (!NativeBufferViewRange(desc.Buffer.FirstElement, desc.Buffer.NumElements, stride, buffer->desc.ByteWidth))
            return E_INVALIDARG;
        D3D11DDIARG_CREATESHADERRESOURCEVIEW args = {};
        args.hDrvResource = buffer->handle;
        args.Format = desc.Format;
        args.ResourceDimension = desc.ViewDimension == D3D11_SRV_DIMENSION_BUFFEREX
                ? D3D11DDIRESOURCE_BUFFEREX : D3D10DDIRESOURCE_BUFFER;
        args.BufferEx.FirstElement = desc.Buffer.FirstElement;
        args.BufferEx.NumElements = desc.Buffer.NumElements;
        args.BufferEx.Flags = flags;
        return NativeBuildShaderResourceView(this, resource, args, desc, 0, out);
    }
    NativeTextureInfo info;
    NativeTextureInfo *texture = GetNativeTexture(resource, this, &info);
    if (!texture || !(texture->desc.BindFlags & D3D11_BIND_SHADER_RESOURCE)) return E_INVALIDARG;
    D3D11_SHADER_RESOURCE_VIEW_DESC desc;
    /* The first union member is shorter than the cube/array descriptors.
     * Zero all storage before selecting a default view dimension. */
    ZeroMemory(&desc, sizeof(desc));
    if (input) desc = *input;
    else
    {
        desc.Format = texture->desc.Format;
        if (texture->dimension == D3D10DDIRESOURCE_TEXTURE1D)
        {
            desc.ViewDimension = texture->desc.ArraySize > 1 ? D3D11_SRV_DIMENSION_TEXTURE1DARRAY : D3D11_SRV_DIMENSION_TEXTURE1D;
            desc.Texture1DArray.MipLevels = texture->desc.MipLevels;
            desc.Texture1DArray.ArraySize = texture->desc.ArraySize;
        }
        else if (texture->dimension == D3D10DDIRESOURCE_TEXTURE3D)
        {
            desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE3D;
            desc.Texture3D.MipLevels = texture->desc.MipLevels;
        }
        else if (texture->dimension == D3D10DDIRESOURCE_TEXTURECUBE)
        {
            desc.ViewDimension = texture->desc.ArraySize < 12 ? D3D11_SRV_DIMENSION_TEXTURECUBE : D3D11_SRV_DIMENSION_TEXTURECUBEARRAY;
            desc.TextureCubeArray.MipLevels = texture->desc.MipLevels;
            desc.TextureCubeArray.NumCubes = texture->desc.ArraySize / 6;
        }
        else
        {
            desc.ViewDimension = texture->desc.ArraySize > 1 ? D3D11_SRV_DIMENSION_TEXTURE2DARRAY : D3D11_SRV_DIMENSION_TEXTURE2D;
            desc.Texture2DArray.MipLevels = texture->desc.MipLevels;
            desc.Texture2DArray.ArraySize = texture->desc.ArraySize;
            if (texture->desc.SampleDesc.Count > 1)
            {
                desc.ViewDimension = texture->desc.ArraySize > 1 ? D3D11_SRV_DIMENSION_TEXTURE2DMSARRAY : D3D11_SRV_DIMENSION_TEXTURE2DMS;
                desc.Texture2DMSArray.FirstArraySlice = 0;
                desc.Texture2DMSArray.ArraySize = texture->desc.ArraySize;
            }
        }
    }
    D3D11DDIARG_CREATESHADERRESOURCEVIEW args = {};
    args.hDrvResource = texture->handle;
    args.Format = desc.Format == DXGI_FORMAT_UNKNOWN ? texture->desc.Format : desc.Format;
    if (!NativeViewFormatCompatible(*texture, args.Format) || NativeDepthResourceFormat(args.Format) != DXGI_FORMAT_UNKNOWN
            || args.Format == DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM
            || !NativeViewPlane(texture->desc.Format, args.Format, plane, &plane)) return E_INVALIDARG;
    UINT mip = 0, mips = 1, first = 0, slices = 1;
    bool volume = texture->dimension == D3D10DDIRESOURCE_TEXTURE3D;
    bool one_dimensional = texture->dimension == D3D10DDIRESOURCE_TEXTURE1D;
    if ((desc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE1D || desc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE1DARRAY)
            != one_dimensional) return E_INVALIDARG;
    if ((desc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE3D) != volume) return E_INVALIDARG;
    bool multisample = desc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2DMS
            || desc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2DMSARRAY;
    if (!multisample && texture->desc.SampleDesc.Count > 1) return E_INVALIDARG;
    args.ResourceDimension = one_dimensional ? D3D10DDIRESOURCE_TEXTURE1D : D3D10DDIRESOURCE_TEXTURE2D;
    switch (desc.ViewDimension)
    {
        case D3D11_SRV_DIMENSION_TEXTURE1D:
        case D3D11_SRV_DIMENSION_TEXTURE2D:
            mip = desc.Texture2D.MostDetailedMip;
            mips = desc.Texture2D.MipLevels;
            break;
        case D3D11_SRV_DIMENSION_TEXTURE1DARRAY:
        case D3D11_SRV_DIMENSION_TEXTURE2DARRAY:
            if (!NativeViewSliceRange(desc.Texture2DArray.FirstArraySlice, desc.Texture2DArray.ArraySize,
                    texture->desc.ArraySize)) return E_INVALIDARG;
            mip = desc.Texture2DArray.MostDetailedMip;
            mips = desc.Texture2DArray.MipLevels;
            first = desc.Texture2DArray.FirstArraySlice;
            slices = desc.Texture2DArray.ArraySize;
            break;
        case D3D11_SRV_DIMENSION_TEXTURE2DMS:
            break;
        case D3D11_SRV_DIMENSION_TEXTURE2DMSARRAY:
            if (!NativeViewSliceRange(desc.Texture2DMSArray.FirstArraySlice, desc.Texture2DMSArray.ArraySize,
                    texture->desc.ArraySize)) return E_INVALIDARG;
            first = desc.Texture2DMSArray.FirstArraySlice;
            slices = desc.Texture2DMSArray.ArraySize;
            break;
        case D3D11_SRV_DIMENSION_TEXTURE3D:
            args.ResourceDimension = D3D10DDIRESOURCE_TEXTURE3D;
            mip = desc.Texture3D.MostDetailedMip;
            mips = desc.Texture3D.MipLevels;
            break;
        case D3D11_SRV_DIMENSION_TEXTURECUBE:
            if (texture->dimension != D3D10DDIRESOURCE_TEXTURECUBE) return E_INVALIDARG;
            args.ResourceDimension = D3D10DDIRESOURCE_TEXTURECUBE;
            mip = desc.TextureCube.MostDetailedMip;
            mips = desc.TextureCube.MipLevels;
            slices = 6;
            break;
        case D3D11_SRV_DIMENSION_TEXTURECUBEARRAY:
            if (texture->dimension != D3D10DDIRESOURCE_TEXTURECUBE || feature_level < D3D_FEATURE_LEVEL_10_1
                    || desc.TextureCubeArray.First2DArrayFace >= texture->desc.ArraySize) return E_INVALIDARG;
            if (desc.TextureCubeArray.NumCubes == ~0u)
                desc.TextureCubeArray.NumCubes = (texture->desc.ArraySize - desc.TextureCubeArray.First2DArrayFace) / 6;
            if (desc.TextureCubeArray.NumCubes > (texture->desc.ArraySize - desc.TextureCubeArray.First2DArrayFace) / 6)
                return E_INVALIDARG;
            args.ResourceDimension = D3D10DDIRESOURCE_TEXTURECUBE;
            mip = desc.TextureCubeArray.MostDetailedMip;
            mips = desc.TextureCubeArray.MipLevels;
            first = desc.TextureCubeArray.First2DArrayFace;
            slices = desc.TextureCubeArray.NumCubes * 6;
            break;
        default: return E_INVALIDARG;
    }
    if (mip >= texture->desc.MipLevels) return E_INVALIDARG;
    if (mips == ~0u) mips = texture->desc.MipLevels - mip;
    if (!mips || mips > texture->desc.MipLevels - mip || !slices
            || first >= texture->desc.ArraySize || slices > texture->desc.ArraySize - first) return E_INVALIDARG;
    if (args.ResourceDimension == D3D10DDIRESOURCE_TEXTURE3D)
    {
        args.Tex3D.MostDetailedMip = mip;
        args.Tex3D.MipLevels = mips;
        desc.Texture3D.MipLevels = mips;
    }
    else if (args.ResourceDimension == D3D10DDIRESOURCE_TEXTURECUBE)
    {
        args.TexCube.MostDetailedMip = mip;
        args.TexCube.MipLevels = mips;
        args.TexCube.First2DArrayFace = first;
        args.TexCube.NumCubes = slices / 6;
        desc.TextureCube.MipLevels = mips;
    }
    else
    {
        args.Tex2D.MostDetailedMip = mip;
        args.Tex2D.MipLevels = mips;
        args.Tex2D.FirstArraySlice = first;
        args.Tex2D.ArraySize = slices;
        if (!multisample) desc.Texture2D.MipLevels = mips;
    }
    return NativeBuildShaderResourceView(this, resource, args, desc, plane, out);
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateQuery(const D3D11_QUERY_DESC *desc, ID3D11Query **out)
{
    if (out) *out = NULL;
    if (!desc || (desc->MiscFlags & ~D3D11_QUERY_MISC_PREDICATEHINT)
            || (desc->MiscFlags && desc->Query != D3D11_QUERY_OCCLUSION_PREDICATE)) return E_INVALIDARG;
    if (desc->Query >= D3D11_QUERY_SO_STATISTICS_STREAM0 && feature_level < D3D_FEATURE_LEVEL_11_0)
        return E_INVALIDARG;
    D3D10DDIARG_CREATEQUERY args = {};
    args.MiscFlags = desc->MiscFlags;
    bool predicate = false;
    UINT data_size;
    switch (desc->Query)
    {
        case D3D11_QUERY_EVENT: args.Query = D3D10DDI_QUERY_EVENT; data_size = sizeof(BOOL); break;
        case D3D11_QUERY_OCCLUSION: args.Query = D3D10DDI_QUERY_OCCLUSION; data_size = sizeof(UINT64); break;
        case D3D11_QUERY_TIMESTAMP: args.Query = D3D10DDI_QUERY_TIMESTAMP; data_size = sizeof(UINT64); break;
        case D3D11_QUERY_TIMESTAMP_DISJOINT: args.Query = D3D10DDI_QUERY_TIMESTAMPDISJOINT; data_size = sizeof(D3D11_QUERY_DATA_TIMESTAMP_DISJOINT); break;
        case D3D11_QUERY_PIPELINE_STATISTICS:
            args.Query = ddi10 ? D3D10DDI_QUERY_PIPELINESTATS : D3D11DDI_QUERY_PIPELINESTATS;
            data_size = sizeof(D3D11_QUERY_DATA_PIPELINE_STATISTICS); break;
        case D3D11_QUERY_OCCLUSION_PREDICATE:
            args.Query = D3D10DDI_QUERY_OCCLUSIONPREDICATE; data_size = sizeof(BOOL); predicate = true; break;
        case D3D11_QUERY_SO_STATISTICS:
            args.Query = D3D10DDI_QUERY_STREAMOUTPUTSTATS; data_size = sizeof(D3D11_QUERY_DATA_SO_STATISTICS); break;
        case D3D11_QUERY_SO_OVERFLOW_PREDICATE:
            args.Query = D3D10DDI_QUERY_STREAMOVERFLOWPREDICATE; data_size = sizeof(BOOL); predicate = true; break;
        case D3D11_QUERY_SO_STATISTICS_STREAM0:
        case D3D11_QUERY_SO_STATISTICS_STREAM1:
        case D3D11_QUERY_SO_STATISTICS_STREAM2:
        case D3D11_QUERY_SO_STATISTICS_STREAM3:
            args.Query = static_cast<D3D10DDI_QUERY>(D3D11DDI_QUERY_STREAMOUTPUTSTATS_STREAM0
                    + (desc->Query - D3D11_QUERY_SO_STATISTICS_STREAM0) / 2);
            data_size = sizeof(D3D11_QUERY_DATA_SO_STATISTICS); break;
        case D3D11_QUERY_SO_OVERFLOW_PREDICATE_STREAM0:
        case D3D11_QUERY_SO_OVERFLOW_PREDICATE_STREAM1:
        case D3D11_QUERY_SO_OVERFLOW_PREDICATE_STREAM2:
        case D3D11_QUERY_SO_OVERFLOW_PREDICATE_STREAM3:
            args.Query = static_cast<D3D10DDI_QUERY>(D3D11DDI_QUERY_STREAMOVERFLOWPREDICATE_STREAM0
                    + (desc->Query - D3D11_QUERY_SO_OVERFLOW_PREDICATE_STREAM0) / 2);
            data_size = sizeof(BOOL); predicate = true; break;
        default: return E_INVALIDARG;
    }
    if (!functions.pfnCalcPrivateQuerySize || !functions.pfnCreateQuery || !functions.pfnDestroyQuery
            || !functions.pfnQueryGetData || !functions.pfnQueryEnd) return E_NOTIMPL;
    if (!out) return S_FALSE;
    NativeLock guard(this);
    NativeQuery *query = new NativeQuery(this);
    if (!query) return E_OUTOFMEMORY;
    query->desc = *desc;
    query->data_size = data_size;
    query->is_predicate = predicate;
    SIZE_T size = functions.pfnCalcPrivateQuerySize(driver_device, &args);
    query->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!query->handle.pDrvPrivate) { query->Release(); return E_OUTOFMEMORY; }
    D3D10DDI_HRTQUERY runtime_query = {query};
    BeginCall();
    functions.pfnCreateQuery(driver_device, &args, query->handle, runtime_query);
    HRESULT hr = operation_error;
    if (FAILED(hr)) { query->Release(); return hr; }
    query->created = true;
    *out = query;
    return S_OK;
}

void STDMETHODCALLTYPE NativeDevice::CheckCounterInfo(D3D11_COUNTER_INFO *info)
{
    if (!info) return;
    memset(info, 0, sizeof(*info));
    if (!functions.pfnCheckCounterInfo) return;
    D3D10DDI_COUNTER_INFO driver_info = {};
    NativeLock guard(this);
    functions.pfnCheckCounterInfo(driver_device, &driver_info);
    info->LastDeviceDependentCounter = static_cast<D3D11_COUNTER>(driver_info.LastDeviceDependentCounter);
    info->NumSimultaneousCounters = driver_info.NumSimultaneousCounters;
    info->NumDetectableParallelUnits = driver_info.NumDetectableParallelUnits;
}

static UINT NativeCounterDataSize(D3D11_COUNTER_TYPE type)
{
    switch (type)
    {
        case D3D11_COUNTER_TYPE_FLOAT32: return sizeof(FLOAT);
        case D3D11_COUNTER_TYPE_UINT16: return sizeof(UINT16);
        case D3D11_COUNTER_TYPE_UINT32: return sizeof(UINT32);
        default: return sizeof(UINT64);
    }
}

HRESULT STDMETHODCALLTYPE NativeDevice::CheckCounter(const D3D11_COUNTER_DESC *desc, D3D11_COUNTER_TYPE *type,
        UINT *active_counters, LPSTR name, UINT *name_length, LPSTR units, UINT *units_length,
        LPSTR description, UINT *description_length)
{
    if (!desc || !type || desc->MiscFlags) return E_INVALIDARG;
    if (desc->Counter < D3D11_COUNTER_DEVICE_DEPENDENT_0) return E_INVALIDARG;
    D3D11_COUNTER_INFO info;
    CheckCounterInfo(&info);
    if (!functions.pfnCheckCounter || desc->Counter > info.LastDeviceDependentCounter) return E_INVALIDARG;
    D3D10DDI_COUNTER_TYPE driver_type = static_cast<D3D10DDI_COUNTER_TYPE>(-1);
    UINT active = 0;
    NativeLock guard(this);
    BeginCall();
    functions.pfnCheckCounter(driver_device, static_cast<D3D10DDI_QUERY>(desc->Counter), &driver_type, &active,
            name, name_length, units, units_length, description, description_length);
    if (operation_error == E_INVALIDARG) return E_INVALIDARG;
    switch (driver_type)
    {
        case D3D10DDI_COUNTER_TYPE_FLOAT32: *type = D3D11_COUNTER_TYPE_FLOAT32; break;
        case D3D10DDI_COUNTER_TYPE_UINT16: *type = D3D11_COUNTER_TYPE_UINT16; break;
        case D3D10DDI_COUNTER_TYPE_UINT32: *type = D3D11_COUNTER_TYPE_UINT32; break;
        default: *type = D3D11_COUNTER_TYPE_UINT64; break;
    }
    if (active_counters) *active_counters = active;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateCounter(const D3D11_COUNTER_DESC *desc, ID3D11Counter **out)
{
    if (out) *out = NULL;
    D3D11_COUNTER_TYPE type = D3D11_COUNTER_TYPE_FLOAT32;
    UINT active = 0;
    HRESULT hr = CheckCounter(desc, &type, &active, NULL, NULL, NULL, NULL, NULL, NULL);
    if (FAILED(hr)) return hr;
    UINT data_size = NativeCounterDataSize(type);
    if (!functions.pfnCalcPrivateQuerySize || !functions.pfnCreateQuery || !functions.pfnDestroyQuery
            || !functions.pfnQueryGetData || !functions.pfnQueryEnd) return DXGI_ERROR_UNSUPPORTED;
    if (!out) return S_FALSE;
    D3D10DDIARG_CREATEQUERY args = {};
    args.Query = static_cast<D3D10DDI_QUERY>(desc->Counter);
    NativeLock guard(this);
    NativeQuery *query = new NativeQuery(this);
    if (!query) return E_OUTOFMEMORY;
    query->desc.Query = static_cast<D3D11_QUERY>(desc->Counter);
    query->desc.MiscFlags = desc->MiscFlags;
    query->data_size = data_size;
    query->is_counter = true;
    SIZE_T size = functions.pfnCalcPrivateQuerySize(driver_device, &args);
    query->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!query->handle.pDrvPrivate) { query->Release(); return E_OUTOFMEMORY; }
    D3D10DDI_HRTQUERY runtime_query = {query};
    BeginCall();
    functions.pfnCreateQuery(driver_device, &args, query->handle, runtime_query);
    hr = operation_error;
    if (FAILED(hr)) { query->Release(); return hr; }
    query->created = true;
    *out = query->Counter();
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreatePredicate(const D3D11_QUERY_DESC *desc, ID3D11Predicate **out)
{
    if (out) *out = NULL;
    /* The stream-specific overflow predicates are exposed through CreateQuery. */
    if (!desc || (desc->Query != D3D11_QUERY_OCCLUSION_PREDICATE
            && desc->Query != D3D11_QUERY_SO_OVERFLOW_PREDICATE)) return E_INVALIDARG;
    ID3D11Query *query = NULL;
    HRESULT hr = CreateQuery(desc, out ? &query : NULL);
    if (SUCCEEDED(hr) && out) *out = static_cast<NativeQuery *>(query)->Predicate();
    return hr;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateDepthStencilState(const D3D11_DEPTH_STENCIL_DESC *input, ID3D11DepthStencilState **out)
{
    if (out) *out = NULL;
    if (!input) return E_INVALIDARG;
    if (static_cast<UINT>(input->DepthWriteMask) > D3D11_DEPTH_WRITE_MASK_ALL
            || (input->DepthEnable && !NativeComparisonValid(input->DepthFunc))
            || (input->StencilEnable && (!NativeStencilFaceValid(input->FrontFace) || !NativeStencilFaceValid(input->BackFace))))
        return E_INVALIDARG;
    /* Build a canonical key with deterministic padding and defaults for
     * disabled depth/stencil fields, shared by GetDesc and the driver. */
    D3D11_DEPTH_STENCIL_DESC normalized = {};
    normalized.DepthEnable = !!input->DepthEnable;
    normalized.DepthWriteMask = input->DepthEnable ? input->DepthWriteMask : D3D11_DEPTH_WRITE_MASK_ALL;
    normalized.DepthFunc = input->DepthEnable ? input->DepthFunc : D3D11_COMPARISON_LESS;
    normalized.StencilEnable = !!input->StencilEnable;
    normalized.StencilReadMask = input->StencilEnable ? input->StencilReadMask : D3D11_DEFAULT_STENCIL_READ_MASK;
    normalized.StencilWriteMask = input->StencilEnable ? input->StencilWriteMask : D3D11_DEFAULT_STENCIL_WRITE_MASK;
    if (input->StencilEnable)
    {
        normalized.FrontFace = input->FrontFace;
        normalized.BackFace = input->BackFace;
        if (!input->DepthEnable)
            normalized.FrontFace.StencilDepthFailOp = normalized.BackFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
    }
    else
    {
        normalized.FrontFace.StencilFailOp = D3D11_STENCIL_OP_KEEP;
        normalized.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
        normalized.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
        normalized.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
        normalized.BackFace = normalized.FrontFace;
    }
    const D3D11_DEPTH_STENCIL_DESC *desc = &normalized;
    if (!functions.pfnCalcPrivateDepthStencilStateSize || !functions.pfnCreateDepthStencilState || !functions.pfnDestroyDepthStencilState) return E_NOTIMPL;
    if (!out) return S_FALSE;
    NativeLock guard(this);
    if ((*out = NativeFindState<ID3D11DepthStencilState>(this, NativeDepthKind, normalized))) return S_OK;
    NativeDepthStencil *state = new NativeDepthStencil(this);
    if (!state) return E_OUTOFMEMORY;
    state->desc = *desc;
    state->destroy = functions.pfnDestroyDepthStencilState;
    D3D10_DDI_DEPTH_STENCIL_DESC args = {};
    args.DepthEnable = desc->DepthEnable;
    args.DepthWriteMask = static_cast<D3D10_DDI_DEPTH_WRITE_MASK>(desc->DepthWriteMask);
    args.DepthFunc = static_cast<D3D10_DDI_COMPARISON_FUNC>(desc->DepthFunc);
    args.StencilEnable = args.FrontEnable = args.BackEnable = desc->StencilEnable;
    args.StencilReadMask = desc->StencilReadMask;
    args.StencilWriteMask = desc->StencilWriteMask;
    memcpy(&args.FrontFace, &desc->FrontFace, sizeof(args.FrontFace));
    memcpy(&args.BackFace, &desc->BackFace, sizeof(args.BackFace));
    SIZE_T size = functions.pfnCalcPrivateDepthStencilStateSize(driver_device, &args);
    state->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!state->handle.pDrvPrivate) { state->Release(); return E_OUTOFMEMORY; }
    D3D10DDI_HRTDEPTHSTENCILSTATE runtime_state = {state};
    BeginCall();
    functions.pfnCreateDepthStencilState(driver_device, &args, state->handle, runtime_state);
    HRESULT hr = operation_error;
    if (FAILED(hr)) { state->Release(); return hr; }
    state->created = true;
    state->cache_entry.Insert(NativeStateBucket(this, NativeDepthKind, normalized), state, &state->desc, sizeof(normalized));
    *out = state;
    return S_OK;
}

/* Context bindings are private references. Public child references retain the
 * device, so using AddRef for bindings would create a device/context cycle. */
#define NATIVE_BINDING(Interface, Object) \
static Object *NativeBindingObject(Interface *object) { return static_cast<Object *>(object); }
static NativeQuery *NativeBindingObject(ID3D11Predicate *object) { return NativeQuery::FromPredicate(object); }
NATIVE_BINDING(ID3D11Buffer, NativeBuffer)
NATIVE_BINDING(ID3D11VertexShader, NativeVertexShader)
NATIVE_BINDING(ID3D11PixelShader, NativePixelShader)
NATIVE_BINDING(ID3D11GeometryShader, NativeGeometryShader)
NATIVE_BINDING(ID3D11ShaderResourceView, NativeShaderResourceView)
NATIVE_BINDING(ID3D11RenderTargetView, NativeRenderTargetView)
NATIVE_BINDING(ID3D11DepthStencilView, NativeDepthView)
NATIVE_BINDING(ID3D11InputLayout, NativeInputLayout)
NATIVE_BINDING(ID3D11SamplerState, NativeSampler)
NATIVE_BINDING(ID3D11BlendState, NativeBlend)
NATIVE_BINDING(ID3D11DepthStencilState, NativeDepthStencil)
NATIVE_BINDING(ID3D11RasterizerState, NativeRasterizer)
NATIVE_BINDING(ID3D11HullShader, NativeHullShader)
NATIVE_BINDING(ID3D11DomainShader, NativeDomainShader)
NATIVE_BINDING(ID3D11ComputeShader, NativeComputeShader)
NATIVE_BINDING(ID3D11UnorderedAccessView, NativeUnorderedAccessView)
#undef NATIVE_BINDING

template<class Interface>
static void ReplaceObject(Interface *&slot, Interface *value)
{
    if (slot == value) return;
    if (value) NativeBindingObject(value)->Retain();
    Interface *old = slot;
    slot = value;
    if (old) NativeBindingObject(old)->Drop();
}

#define NATIVE_SET_SHADER(Method, Interface, Object, Member, Function) \
void STDMETHODCALLTYPE NativeContext::Method(Interface *shader, ID3D11ClassInstance *const *, UINT count) \
{ \
    if (StateCallIgnored()) return; \
    if (count) { Unimplemented(#Method " class instances"); return; } \
    Object *object = static_cast<Object *>(shader); \
    if ((object && object->device != device) || !device->functions.Function) return; \
    NativeLock guard(device); \
    D3D10DDI_HSHADER handle = {}; \
    if (object) handle = object->handle; \
    if (deferred && !recording_disabled) \
    { \
        NativeCommandRef<Interface> retained(shader); \
        Record([=](NativeContext *context) { context->Method(retained.Get(), NULL, 0); }); \
    } \
    if (!deferred) device->functions.Function(device->driver_device, handle); \
    ReplaceObject(Member, shader); \
}
NATIVE_SET_SHADER(VSSetShader, ID3D11VertexShader, NativeVertexShader, vertex_shader, pfnVsSetShader)
NATIVE_SET_SHADER(PSSetShader, ID3D11PixelShader, NativePixelShader, pixel_shader, pfnPsSetShader)
NATIVE_SET_SHADER(GSSetShader, ID3D11GeometryShader, NativeGeometryShader, geometry_shader, pfnGsSetShader)
NATIVE_SET_SHADER(HSSetShader, ID3D11HullShader, NativeHullShader, hull_shader, pfnHsSetShader)
NATIVE_SET_SHADER(DSSetShader, ID3D11DomainShader, NativeDomainShader, domain_shader, pfnDsSetShader)
NATIVE_SET_SHADER(CSSetShader, ID3D11ComputeShader, NativeComputeShader, compute_shader, pfnCsSetShader)
#undef NATIVE_SET_SHADER

void NativeContext::SetConstantBuffers(UINT stage, UINT start, UINT count, ID3D11Buffer *const *buffers,
        const UINT *first, const UINT *constants)
{
    if (start > 14 || count > 14 - start || (count && !buffers)) return;
    if (!first != !constants) return;
    for (UINT i = 0; first && i < count; ++i)
        if (constants[i] > D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT || first[i] % 16 || constants[i] % 16) return;
    PFND3D11_1DDI_SETCONSTANTBUFFERS ranged = first ? NativeRangedConstantBuffers(device, stage) : NULL;
    if (first && !ranged) return;
    D3D10DDI_HRESOURCE handles[14] = {};
    for (UINT i = 0; i < count; ++i)
    {
        if (!buffers[i]) continue;
        NativeBuffer *buffer = GetNativeBuffer(buffers[i], device);
        if (!buffer || !(buffer->desc.BindFlags & D3D11_BIND_CONSTANT_BUFFER)) return;
        handles[i] = buffer->handle;
    }
    PFND3D10DDI_SETCONSTANTBUFFERS set = stage == 0 ? device->functions.pfnVsSetConstantBuffers
            : stage == 1 ? device->functions.pfnPsSetConstantBuffers
            : stage == 2 ? device->functions.pfnGsSetConstantBuffers
            : stage == 3 ? device->functions.pfnHsSetConstantBuffers
            : stage == 4 ? device->functions.pfnDsSetConstantBuffers : device->functions.pfnCsSetConstantBuffers;
    if (!set && !ranged)
    {
        for (UINT i = 0; i < count; ++i) if (buffers[i]) { Unimplemented("SetConstantBuffers"); break; }
        return;
    }
    NativeLock guard(device);
    if (deferred && !recording_disabled)
    {
        NativeCommandArray<ID3D11Buffer *> values(count, buffers);
        NativeCommandArray<UINT> offsets(first ? count : 0, first), sizes(first ? count : 0, constants);
        if (Captured(values) && Captured(offsets) && Captured(sizes))
            Record([=](NativeContext *context) { context->SetConstantBuffers(stage, start, count, values.Data(),
                    first ? offsets.Data() : NULL, first ? sizes.Data() : NULL); });
    }
    if (!deferred && ranged) ranged(device->driver_device, start, count, handles, first, constants);
    else if (!deferred) set(device->driver_device, start, count, handles);
    for (UINT i = 0; i < count; ++i)
    {
        ReplaceObject(constant_buffers[stage][start + i], buffers[i]);
        constant_ranged[stage][start + i] = first != NULL;
        constant_first[stage][start + i] = first ? first[i] : 0;
        constant_counts[stage][start + i] = first ? constants[i] : 0;
    }
}

void NativeContext::RestoreConstantBuffers(NativeContext *destination, UINT stage, UINT start, UINT count)
{
    bool ranged = false;
    for (UINT slot = start; slot < start + count; ++slot) ranged |= constant_ranged[stage][slot];
    if (!ranged)
    {
        destination->SetConstantBuffers(stage, start, count, &constant_buffers[stage][start]);
        return;
    }
    for (UINT slot = start; slot < start + count; ++slot)
        destination->SetConstantBuffers(stage, slot, 1, &constant_buffers[stage][slot],
                constant_ranged[stage][slot] ? &constant_first[stage][slot] : NULL,
                constant_ranged[stage][slot] ? &constant_counts[stage][slot] : NULL);
}
void STDMETHODCALLTYPE NativeContext::VSSetConstantBuffers(UINT start, UINT count, ID3D11Buffer *const *buffers) { if (StateCallIgnored()) return; SetConstantBuffers(0, start, count, buffers); }
void STDMETHODCALLTYPE NativeContext::PSSetConstantBuffers(UINT start, UINT count, ID3D11Buffer *const *buffers) { if (StateCallIgnored()) return; SetConstantBuffers(1, start, count, buffers); }
void STDMETHODCALLTYPE NativeContext::GSSetConstantBuffers(UINT start, UINT count, ID3D11Buffer *const *buffers) { if (StateCallIgnored()) return; SetConstantBuffers(2, start, count, buffers); }
void STDMETHODCALLTYPE NativeContext::CSSetConstantBuffers(UINT start, UINT count, ID3D11Buffer *const *buffers) { if (StateCallIgnored()) return; SetConstantBuffers(5, start, count, buffers); }
void STDMETHODCALLTYPE NativeContext::DSSetConstantBuffers(UINT start, UINT count, ID3D11Buffer *const *buffers) { if (StateCallIgnored()) return; SetConstantBuffers(4, start, count, buffers); }
void STDMETHODCALLTYPE NativeContext::HSSetConstantBuffers(UINT start, UINT count, ID3D11Buffer *const *buffers) { if (StateCallIgnored()) return; SetConstantBuffers(3, start, count, buffers); }

void NativeContext::SetSamplers(UINT stage, UINT start, UINT count, ID3D11SamplerState *const *states)
{
    if (start > 16 || count > 16 - start || (count && !states)) return;
    D3D10DDI_HSAMPLER handles[16] = {};
    for (UINT i = 0; i < count; ++i)
    {
        if (!states[i]) continue;
        NativeSampler *state = static_cast<NativeSampler *>(states[i]);
        if (state->device != device) return;
        handles[i] = state->handle;
    }
    PFND3D10DDI_SETSAMPLERS set = stage == 0 ? device->functions.pfnVsSetSamplers
            : stage == 1 ? device->functions.pfnPsSetSamplers
            : stage == 2 ? device->functions.pfnGsSetSamplers
            : stage == 3 ? device->functions.pfnHsSetSamplers
            : stage == 4 ? device->functions.pfnDsSetSamplers : device->functions.pfnCsSetSamplers;
    if (!set)
    {
        for (UINT i = 0; i < count; ++i) if (states[i]) { Unimplemented("SetSamplers"); break; }
        return;
    }
    NativeLock guard(device);
    if (deferred && !recording_disabled)
    {
        NativeCommandArray<ID3D11SamplerState *> values(count, states);
        if (Captured(values)) Record([=](NativeContext *context) { context->SetSamplers(stage, start, count, values.Data()); });
    }
    if (!deferred)
    {
        for (UINT i = 0; i < count; ++i) if (!states[i]) handles[i] = device->default_sampler;
        set(device->driver_device, start, count, handles);
    }
    for (UINT i = 0; i < count; ++i) ReplaceObject(samplers[stage][start + i], states[i]);
}
void STDMETHODCALLTYPE NativeContext::VSSetSamplers(UINT start, UINT count, ID3D11SamplerState *const *states) { if (StateCallIgnored()) return; SetSamplers(0, start, count, states); }
void STDMETHODCALLTYPE NativeContext::PSSetSamplers(UINT start, UINT count, ID3D11SamplerState *const *states) { if (StateCallIgnored()) return; SetSamplers(1, start, count, states); }
void STDMETHODCALLTYPE NativeContext::GSSetSamplers(UINT start, UINT count, ID3D11SamplerState *const *states) { if (StateCallIgnored()) return; SetSamplers(2, start, count, states); }
void STDMETHODCALLTYPE NativeContext::CSSetSamplers(UINT start, UINT count, ID3D11SamplerState *const *states) { if (StateCallIgnored()) return; SetSamplers(5, start, count, states); }
void STDMETHODCALLTYPE NativeContext::DSSetSamplers(UINT start, UINT count, ID3D11SamplerState *const *states) { if (StateCallIgnored()) return; SetSamplers(4, start, count, states); }
void STDMETHODCALLTYPE NativeContext::HSSetSamplers(UINT start, UINT count, ID3D11SamplerState *const *states) { if (StateCallIgnored()) return; SetSamplers(3, start, count, states); }

void NativeContext::SetShaderResources(UINT stage, UINT start, UINT count, ID3D11ShaderResourceView *const *views)
{
    if (start > 128 || count > 128 - start || (count && !views)) return;
    PFND3D10DDI_SETSHADERRESOURCES set = stage == 0 ? device->functions.pfnVsSetShaderResources
            : stage == 1 ? device->functions.pfnPsSetShaderResources
            : stage == 2 ? device->functions.pfnGsSetShaderResources
            : stage == 3 ? device->functions.pfnHsSetShaderResources
            : stage == 4 ? device->functions.pfnDsSetShaderResources : device->functions.pfnCsSetShaderResources;
    if (!set)
    {
        for (UINT i = 0; i < count; ++i) if (views[i]) { Unimplemented("SetShaderResources"); break; }
        return;
    }
    NativeLock guard(device);
    D3D10DDI_HSHADERRESOURCEVIEW handles[128] = {};
    ID3D11ShaderResourceView *accepted[128] = {};
    const UINT compute_end = NativeSlotEnd(compute_uavs), pixel_end = NativeSlotEnd(pixel_uavs);
    for (UINT i = 0; i < count; ++i)
    {
        NativeShaderResourceView *view = static_cast<NativeShaderResourceView *>(views[i]);
        if (!view) continue;
        if (view->device != device) return;
        bool conflict = false;
        for (UINT j = 0; j < 8; ++j)
            if (NativeViewsOverlap(render_targets[j], view)) conflict = true;
        for (UINT j = 0; j < compute_end; ++j)
            if (NativeViewsOverlap(compute_uavs[j], view)) conflict = true;
        for (UINT j = 0; j < pixel_end; ++j)
            if (NativeViewsOverlap(pixel_uavs[j], view)) conflict = true;
        for (UINT j = 0; j < 4; ++j) if (stream_outputs[j] == view->texture) conflict = true;
        if (depth_view && static_cast<NativeDepthView *>(depth_view)->ConflictsWith(view)) conflict = true;
        if (conflict) continue;
        handles[i] = view->handle;
        accepted[i] = view;
        if (!deferred && device->functions.pfnShaderResourceViewReadAfterWriteHazard)
            device->functions.pfnShaderResourceViewReadAfterWriteHazard(device->driver_device, view->handle, view->resource_handle);
    }
    if (deferred && !recording_disabled)
    {
        NativeCommandArray<ID3D11ShaderResourceView *> values(count, accepted);
        if (Captured(values)) Record([=](NativeContext *context) { context->SetShaderResources(stage, start, count, values.Data()); });
    }
    if (!deferred) set(device->driver_device, start, count, handles);
    for (UINT i = 0; i < count; ++i) ReplaceObject(shader_resources[stage][start + i], accepted[i]);
}
void STDMETHODCALLTYPE NativeContext::VSSetShaderResources(UINT start, UINT count, ID3D11ShaderResourceView *const *views) { if (StateCallIgnored()) return; SetShaderResources(0, start, count, views); }
void STDMETHODCALLTYPE NativeContext::PSSetShaderResources(UINT start, UINT count, ID3D11ShaderResourceView *const *views) { if (StateCallIgnored()) return; SetShaderResources(1, start, count, views); }
void STDMETHODCALLTYPE NativeContext::GSSetShaderResources(UINT start, UINT count, ID3D11ShaderResourceView *const *views) { if (StateCallIgnored()) return; SetShaderResources(2, start, count, views); }
void STDMETHODCALLTYPE NativeContext::CSSetShaderResources(UINT start, UINT count, ID3D11ShaderResourceView *const *views) { if (StateCallIgnored()) return; SetShaderResources(5, start, count, views); }
void STDMETHODCALLTYPE NativeContext::DSSetShaderResources(UINT start, UINT count, ID3D11ShaderResourceView *const *views) { if (StateCallIgnored()) return; SetShaderResources(4, start, count, views); }
void STDMETHODCALLTYPE NativeContext::HSSetShaderResources(UINT start, UINT count, ID3D11ShaderResourceView *const *views) { if (StateCallIgnored()) return; SetShaderResources(3, start, count, views); }

void STDMETHODCALLTYPE NativeContext::OMSetRenderTargets(UINT count, ID3D11RenderTargetView *const *targets, ID3D11DepthStencilView *depth)
{
    OMSetRenderTargetsAndUnorderedAccessViews(count, targets, depth, count, 0, NULL, NULL);
}

void STDMETHODCALLTYPE NativeContext::OMSetBlendState(ID3D11BlendState *state, const FLOAT factors[4], UINT mask)
{
    if (StateCallIgnored()) return;
    NativeBlend *blend = static_cast<NativeBlend *>(state);
    if ((blend && blend->device != device) || !device->functions.pfnSetBlendState) return;
    NativeLock guard(device);
    D3D10DDI_HBLENDSTATE handle = blend ? blend->handle : device->default_blend;
    for (UINT i = 0; i < 4; ++i) blend_factor[i] = factors ? factors[i] : 1.0f;
    sample_mask = mask;
    if (deferred && !recording_disabled)
    {
        NativeCommandRef<ID3D11BlendState> retained(state);
        NativeCommandArray<FLOAT> values(4, blend_factor);
        if (!Captured(values)) return;
        Record([=](NativeContext *context) { context->OMSetBlendState(retained.Get(), values.Data(), mask); });
    }
    if (!deferred) device->functions.pfnSetBlendState(device->driver_device, handle, blend_factor, mask);
    ReplaceObject(blend_state, state);
}
void STDMETHODCALLTYPE NativeContext::OMSetDepthStencilState(ID3D11DepthStencilState *state, UINT reference)
{
    if (StateCallIgnored()) return;
    NativeDepthStencil *depth = static_cast<NativeDepthStencil *>(state);
    if ((depth && depth->device != device) || !device->functions.pfnSetDepthStencilState) return;
    NativeLock guard(device);
    D3D10DDI_HDEPTHSTENCILSTATE handle = depth ? depth->handle : device->default_depth;
    reference &= 0xff;
    stencil_ref = reference;
    if (deferred && !recording_disabled)
    {
        NativeCommandRef<ID3D11DepthStencilState> retained(state);
        Record([=](NativeContext *context) { context->OMSetDepthStencilState(retained.Get(), reference); });
    }
    if (!deferred) device->functions.pfnSetDepthStencilState(device->driver_device, handle, reference);
    ReplaceObject(depth_stencil_state, state);
}
void STDMETHODCALLTYPE NativeContext::RSSetState(ID3D11RasterizerState *state)
{
    if (StateCallIgnored()) return;
    NativeRasterizer *rasterizer = static_cast<NativeRasterizer *>(state);
    if ((rasterizer && rasterizer->device != device) || !device->functions.pfnSetRasterizerState) return;
    NativeLock guard(device);
    D3D10DDI_HRASTERIZERSTATE handle = rasterizer ? rasterizer->handle : device->default_rasterizer;
    if (deferred && !recording_disabled)
    {
        NativeCommandRef<ID3D11RasterizerState> retained(state);
        Record([=](NativeContext *context) { context->RSSetState(retained.Get()); });
    }
    if (!deferred) device->functions.pfnSetRasterizerState(device->driver_device, handle);
    ReplaceObject(rasterizer_state, state);
}
static FLOAT NativeTruncateViewportExtent(FLOAT value)
{
    return value > -8388608.0f && value < 8388608.0f ? static_cast<FLOAT>(static_cast<INT>(value)) : value;
}
void STDMETHODCALLTYPE NativeContext::RSSetViewports(UINT count, const D3D11_VIEWPORT *values)
{
    if (StateCallIgnored()) return;
    if (count > 16 || (count && !values) || !device->functions.pfnSetViewports) return;
    for (UINT i = 0; i < count; ++i)
    {
        if (!(values[i].MinDepth >= 0.0f && values[i].MinDepth <= values[i].MaxDepth && values[i].MaxDepth <= 1.0f
                && values[i].Width >= 0.0f && values[i].Height >= 0.0f)) return;
    }
    NativeLock guard(device);
    UINT old_count = viewport_count;
    viewport_count = count;
    if (count) memcpy(viewports, values, count * sizeof(*values));
    if (device->feature_level < D3D_FEATURE_LEVEL_11_0)
    {
        for (UINT i = 0; i < count; ++i)
        {
            viewports[i].TopLeftX = NativeTruncateViewportExtent(viewports[i].TopLeftX);
            viewports[i].TopLeftY = NativeTruncateViewportExtent(viewports[i].TopLeftY);
            viewports[i].Width = NativeTruncateViewportExtent(viewports[i].Width);
            viewports[i].Height = NativeTruncateViewportExtent(viewports[i].Height);
        }
    }
    if (deferred && !recording_disabled)
    {
        NativeCommandArray<D3D11_VIEWPORT> copied(count, viewports);
        if (Captured(copied)) Record([=](NativeContext *context) { context->RSSetViewports(count, copied.Data()); });
    }
    if (!deferred) device->functions.pfnSetViewports(device->driver_device, count, old_count > count ? old_count - count : 0,
            count ? reinterpret_cast<const D3D10_DDI_VIEWPORT *>(viewports) : NULL);
}
void STDMETHODCALLTYPE NativeContext::RSSetScissorRects(UINT count, const D3D11_RECT *values)
{
    if (StateCallIgnored()) return;
    if (count > 16 || (count && !values) || !device->functions.pfnSetScissorRects) return;
    NativeLock guard(device);
    UINT old_count = scissor_count;
    scissor_count = count;
    if (count) memcpy(scissors, values, count * sizeof(*values));
    if (deferred && !recording_disabled)
    {
        NativeCommandArray<D3D11_RECT> copied(count, values);
        if (Captured(copied)) Record([=](NativeContext *context) { context->RSSetScissorRects(count, copied.Data()); });
    }
    if (!deferred) device->functions.pfnSetScissorRects(device->driver_device, count, old_count > count ? old_count - count : 0,
            reinterpret_cast<const D3D10_DDI_RECT *>(values));
}
void STDMETHODCALLTYPE NativeContext::IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY value)
{
    if (StateCallIgnored()) return;
    if (!device->functions.pfnIaSetTopology) return;
    NativeLock guard(device);
    topology = value;
    if (deferred && !recording_disabled)
        Record([=](NativeContext *context) { context->IASetPrimitiveTopology(value); });
    if (!deferred) device->functions.pfnIaSetTopology(device->driver_device, static_cast<D3D10_DDI_PRIMITIVE_TOPOLOGY>(value));
}
ID3D11RasterizerState *NativeDevice::RasterizerForGuard(ID3D11RasterizerState *state)
{
    D3D11_RASTERIZER_DESC2 desc = {}, held = {};
    ID3D11RasterizerState2 *created;
    desc.FillMode = D3D11_FILL_SOLID;
    desc.CullMode = D3D11_CULL_BACK;
    desc.DepthClipEnable = TRUE;
    if (state) static_cast<NativeRasterizer *>(state)->GetDesc2(&desc);
    desc.ScissorEnable = TRUE;
    if (guard_rasterizer_state) static_cast<NativeRasterizer *>(guard_rasterizer_state)->GetDesc2(&held);
    if (!guard_rasterizer_state || memcmp(&held, &desc, sizeof(desc)))
    {
        if (FAILED(CreateRasterizerState2(&desc, &created))) return NULL;
        NativeDropDefault(guard_rasterizer_state);
        ID3D11RasterizerState *base = created;
        NativeHoldDefault(guard_rasterizer_state, base);
    }
    return guard_rasterizer_state;
}

void NativeContext::ApplyGuardRect()
{
    RECT area = {}, other, parts[16];
    bool guarded = false;
    for (UINT i = 0; i < ARRAY_SIZE(render_targets); ++i)
    {
        if (!NativeGuardOfView(static_cast<NativeRenderTargetView *>(render_targets[i]), &other)) continue;
        if (!guarded) area = other;
        else if (!IntersectRect(&area, &area, &other)) SetRectEmpty(&area);
        guarded = true;
    }
    if ((!guarded && !guard_applied) || !device->functions.pfnSetScissorRects || !device->functions.pfnSetRasterizerState)
        return;

    NativeRasterizer *own = static_cast<NativeRasterizer *>(rasterizer_state);
    if (!guarded)
    {
        guard_applied = false;
        device->functions.pfnSetRasterizerState(device->driver_device, own ? own->handle : device->default_rasterizer);
        device->functions.pfnSetScissorRects(device->driver_device, scissor_count, ARRAY_SIZE(parts) - scissor_count, scissors);
        return;
    }
    for (UINT i = 0; i < ARRAY_SIZE(parts); ++i)
    {
        parts[i] = area;
        if (own && own->desc.ScissorEnable && (i >= scissor_count || !IntersectRect(&parts[i], &area, &scissors[i])))
            SetRectEmpty(&parts[i]);
    }
    if (NativeRasterizer *state = static_cast<NativeRasterizer *>(device->RasterizerForGuard(rasterizer_state)))
        device->functions.pfnSetRasterizerState(device->driver_device, state->handle);
    device->functions.pfnSetScissorRects(device->driver_device, ARRAY_SIZE(parts), 0, parts);
    guard_applied = true;
}

void STDMETHODCALLTYPE NativeContext::Draw(UINT vertices, UINT start) {
    if (deferred) { NativeLock guard(device); Record([=](NativeContext *context) { context->Draw(vertices, start); }); return; }
 NativeLock guard(device); ApplyGuardRect(); if (device->functions.pfnDraw) device->functions.pfnDraw(device->driver_device, vertices, start); }
void STDMETHODCALLTYPE NativeContext::DrawInstanced(UINT vertices, UINT instances, UINT start, UINT first_instance) {
    if (deferred) { NativeLock guard(device); Record([=](NativeContext *context) { context->DrawInstanced(vertices, instances, start, first_instance); }); return; }
 NativeLock guard(device); ApplyGuardRect(); if (device->functions.pfnDrawInstanced) device->functions.pfnDrawInstanced(device->driver_device, vertices, instances, start, first_instance); }
void STDMETHODCALLTYPE NativeContext::DrawIndexed(UINT indices, UINT start, INT vertex) {
    if (deferred) { NativeLock guard(device); Record([=](NativeContext *context) { context->DrawIndexed(indices, start, vertex); }); return; }
 NativeLock guard(device); ApplyGuardRect(); if (device->functions.pfnDrawIndexed) device->functions.pfnDrawIndexed(device->driver_device, indices, start, vertex); }
void STDMETHODCALLTYPE NativeContext::DrawIndexedInstanced(UINT indices, UINT instances, UINT start, INT vertex, UINT first_instance) {
    if (deferred) { NativeLock guard(device); Record([=](NativeContext *context) { context->DrawIndexedInstanced(indices, instances, start, vertex, first_instance); }); return; }
 NativeLock guard(device); ApplyGuardRect(); if (device->functions.pfnDrawIndexedInstanced) device->functions.pfnDrawIndexedInstanced(device->driver_device, indices, instances, start, vertex, first_instance); }

void STDMETHODCALLTYPE NativeContext::SetPredication(ID3D11Predicate *value, BOOL expected)
{
    if (StateCallIgnored()) return;
    NativeQuery *query = NativeQuery::FromPredicate(value);
    if (query && (query->device != device || !query->is_predicate)) return;
    if (!device->functions.pfnSetPredication) { Unimplemented("SetPredication DDI"); return; }
    NativeLock guard(device);
    if (deferred && !recording_disabled)
    {
        NativeCommandRef<ID3D11Predicate> retained(value);
        Record([=](NativeContext *context) { context->SetPredication(retained.Get(), expected); });
    }
    if (!deferred)
    {
        D3D10DDI_HQUERY handle = {};
        if (query && !query->active) handle = query->handle;
        device->functions.pfnSetPredication(device->driver_device, handle, expected);
    }
    ReplaceObject(predicate, value);
    predicate_value = expected;
}

void STDMETHODCALLTYPE NativeContext::GetPredication(ID3D11Predicate **out, BOOL *value)
{
    NativeLock guard(device);
    if (out) { *out = predicate; if (*out) (*out)->AddRef(); }
    if (value) *value = predicate_value;
}

void STDMETHODCALLTYPE NativeContext::Begin(ID3D11Asynchronous *async)
{
    if (deferred)
    {
        NativeLock guard(device);
        NativeCommandRef<ID3D11Asynchronous> retained(async);
        Record([=](NativeContext *context) { context->Begin(retained.Get()); });
        return;
    }

    if (!async || !device->functions.pfnQueryBegin) return;
    NativeQuery *query = static_cast<NativeQuery *>(static_cast<ID3D11Query *>(async));
    if (query->device != device || query->desc.Query == D3D11_QUERY_EVENT || query->desc.Query == D3D11_QUERY_TIMESTAMP) return;
    NativeLock guard(device);
    query->ended = false;
    /* QueryBegin never reaches the driver for the predicate it predicates on: predication stops until End */
    if (query->is_predicate && predicate && NativeQuery::FromPredicate(predicate) == query && device->functions.pfnSetPredication)
    {
        D3D10DDI_HQUERY none = {};
        device->functions.pfnSetPredication(device->driver_device, none, predicate_value);
    }
    /* Begin on a query that has begun restarts it; the driver would count both */
    if (query->active && device->functions.pfnQueryEnd)
        device->functions.pfnQueryEnd(device->driver_device, query->handle);
    query->active = true;
    device->functions.pfnQueryBegin(device->driver_device, query->handle);
}
void STDMETHODCALLTYPE NativeContext::End(ID3D11Asynchronous *async)
{
    if (deferred)
    {
        NativeLock guard(device);
        NativeCommandRef<ID3D11Asynchronous> retained(async);
        Record([=](NativeContext *context) { context->End(retained.Get()); });
        return;
    }

    if (!async || !device->functions.pfnQueryEnd) return;
    NativeQuery *query = static_cast<NativeQuery *>(static_cast<ID3D11Query *>(async));
    if (query->device != device) return;
    NativeLock guard(device);
    /* The driver counts between Begin and End, so End on a query that never began completes an empty interval */
    if (!query->active && query->desc.Query != D3D11_QUERY_EVENT && query->desc.Query != D3D11_QUERY_TIMESTAMP)
    {
        if (query->ended || !device->functions.pfnQueryBegin) return;
        Begin(async);
    }
    device->functions.pfnQueryEnd(device->driver_device, query->handle);
    query->ended = true;
    query->pending_polls = 0;
    if (query->active && query->is_predicate && predicate && NativeQuery::FromPredicate(predicate) == query &&
        device->functions.pfnSetPredication)
    {
        device->functions.pfnSetPredication(device->driver_device, query->handle, predicate_value);
    }
    query->active = false;
}
HRESULT STDMETHODCALLTYPE NativeContext::GetData(ID3D11Asynchronous *async, void *data, UINT size, UINT flags)
{
    if (deferred) return DXGI_ERROR_INVALID_CALL;

    if (!async || (flags & ~D3D11_ASYNC_GETDATA_DONOTFLUSH)) return E_INVALIDARG;
    NativeQuery *query = static_cast<NativeQuery *>(static_cast<ID3D11Query *>(async));
    if (query->device != device || (size && (!data || size != query->data_size))) return E_INVALIDARG;
    NativeLock guard(device);
    if (!query->ended || (query->desc.MiscFlags & D3D11_QUERY_MISC_PREDICATEHINT)) return DXGI_ERROR_INVALID_CALL;
    /* A non-NULL pointer with zero size is a readiness poll, not a data read. */
    if (!size) data = NULL;
    /* An app that only polls with DONOTFLUSH would otherwise wait forever on work the driver still holds back. */
    if (query->pending_polls == NATIVE_QUERY_POLLS_BEFORE_FLUSH) flags &= ~D3D11_ASYNC_GETDATA_DONOTFLUSH;
    device->BeginCall();
    if (device->ddi10 && query->desc.Query == D3D11_QUERY_PIPELINE_STATISTICS && data)
    {
        D3D10_DDI_QUERY_DATA_PIPELINE_STATISTICS stats10 = {};
        device->functions.pfnQueryGetData(device->driver_device, query->handle, &stats10, sizeof(stats10), flags);
        if (SUCCEEDED(device->operation_error))
        {
            D3D11_QUERY_DATA_PIPELINE_STATISTICS stats11 = {};
            memcpy(&stats11, &stats10, sizeof(stats10));
            memcpy(data, &stats11, sizeof(stats11));
        }
    }
    else
        device->functions.pfnQueryGetData(device->driver_device, query->handle, data, size, flags);
    bool pending = device->operation_error == DXGI_DDI_ERR_WASSTILLDRAWING || device->operation_error == DXGI_ERROR_WAS_STILL_DRAWING;
    if (!(flags & D3D11_ASYNC_GETDATA_DONOTFLUSH)) query->pending_polls = NATIVE_QUERY_FLUSH_REQUESTED;
    else if (pending && query->pending_polls < NATIVE_QUERY_POLLS_BEFORE_FLUSH) ++query->pending_polls;
    if (!(flags & D3D11_ASYNC_GETDATA_DONOTFLUSH) && device->Lost(pending)) return DXGI_ERROR_DEVICE_REMOVED;
    return pending ? S_FALSE : device->operation_error;
}

void STDMETHODCALLTYPE NativeContext::ClearState()
{
    if (StateCallIgnored()) return;
    NativeLock guard(device);
    if (deferred && !recording_disabled) Record([](NativeContext *context) { context->ClearState(); });
    bool previous = recording_disabled;
    recording_disabled = true;
    SetPredication(NULL, FALSE);
    if (vertex_shader) VSSetShader(NULL, NULL, 0);
    if (pixel_shader) PSSetShader(NULL, NULL, 0);
    if (geometry_shader) GSSetShader(NULL, NULL, 0);
    if (hull_shader) HSSetShader(NULL, NULL, 0);
    if (domain_shader) DSSetShader(NULL, NULL, 0);
    if (compute_shader) CSSetShader(NULL, NULL, 0);
    ID3D11ShaderResourceView *views[128] = {};
    ID3D11SamplerState *states[16] = {};
    ID3D11Buffer *buffers[14] = {};
    for (UINT i = 0; i < 6; ++i)
    {
        UINT bound = ARRAYSIZE(shader_resources[i]);
        while (bound && !shader_resources[i][bound - 1]) --bound;
        if (bound) SetShaderResources(i, 0, bound, views);
        bound = ARRAYSIZE(samplers[i]);
        while (bound && !samplers[i][bound - 1]) --bound;
        if (bound) SetSamplers(i, 0, bound, states);
        bound = ARRAYSIZE(constant_buffers[i]);
        while (bound && !constant_buffers[i][bound - 1]) --bound;
        if (bound) SetConstantBuffers(i, 0, bound, buffers);
    }
    ID3D11UnorderedAccessView *uavs[D3D11_1_UAV_SLOT_COUNT] = {};
    UINT bound_uavs = device->ComputeUavSlots();
    while (bound_uavs && !compute_uavs[bound_uavs - 1]) --bound_uavs;
    if (bound_uavs) CSSetUnorderedAccessViews(0, bound_uavs, uavs, NULL);
    if (stream_outputs[0] || stream_outputs[1] || stream_outputs[2] || stream_outputs[3]) SOSetTargets(0, NULL, NULL);
    OMSetRenderTargetsAndUnorderedAccessViews(0, NULL, NULL, 0, 0, NULL, NULL);
    OMSetBlendState(NULL, NULL, ~0u);
    OMSetDepthStencilState(NULL, 0);
    IASetInputLayout(NULL);
    IASetVertexBuffers(0, 32, NULL, NULL, NULL);
    IASetIndexBuffer(NULL, DXGI_FORMAT_UNKNOWN, 0);
    RSSetState(NULL);
    RSSetViewports(0, NULL);
    RSSetScissorRects(0, NULL);
    IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED);
    recording_disabled = previous;
}

void STDMETHODCALLTYPE NativeContext::IASetInputLayout(ID3D11InputLayout *layout)
{
    if (StateCallIgnored()) return;
    NativeInputLayout *object = static_cast<NativeInputLayout *>(layout);
    if (object && object->device != device) return;
    if (!device->functions.pfnIaSetInputLayout) return;
    NativeLock guard(device);
    D3D10DDI_HELEMENTLAYOUT handle = {};
    if (object) handle = object->handle;
    if (deferred && !recording_disabled)
    {
        NativeCommandRef<ID3D11InputLayout> retained(layout);
        Record([=](NativeContext *context) { context->IASetInputLayout(retained.Get()); });
    }
    if (!deferred) device->functions.pfnIaSetInputLayout(device->driver_device, handle);
    ReplaceObject(input_layout, layout);
}

static ULONGLONG NativeTraceNow()
{
    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    return counter.QuadPart;
}
static int NativeTraceCompare(const void *a, const void *b)
{
    ULONGLONG x = *(const ULONGLONG *)a, y = *(const ULONGLONG *)b;
    return (x > y) - (x < y);
}

/* A retained frame is handed to DWM once the kernel reports that its GPU
 * work retired, so Present returns without waiting for the GPU. One thread
 * publishes the frames of every chain strictly in presentation order. */
struct NativePublishRecord
{
    NativePublishRecord *next;
    NativePublishRecord *next_unanswered;
    ULONG_PTR token;
    bool waits_for_answer;
    RXGK_PRIMARY_FRAME primary;
    UINT count;
    NativeSwapChain *swapchain;
    bool composition;
    union
    {
        DWM_DX_SURFACE_EXCHANGE exchange;
        DWM_DCOMP_EXCHANGE surface;
    };
    HANDLE completion; /* set by the kernel when the frame's GPU work retires */
    HANDLE release;    /* the chain's release event of the published buffer */
    bool busy;
};

static HRESULT NativeCheckHdrMetadata(DXGI_HDR_METADATA_TYPE type, UINT size, const void *data)
{
    /* TODO: hand the metadata to a high dynamic range output; it is checked and dropped */
    switch (type)
    {
        case DXGI_HDR_METADATA_TYPE_NONE: return size ? E_INVALIDARG : S_OK;
        case DXGI_HDR_METADATA_TYPE_HDR10: return size == sizeof(DXGI_HDR_METADATA_HDR10) && data ? S_OK : E_INVALIDARG;
        case DXGI_HDR_METADATA_TYPE_HDR10PLUS: return size == sizeof(DXGI_HDR_METADATA_HDR10PLUS) && data ? S_OK : E_INVALIDARG;
        default: return E_INVALIDARG;
    }
}

typedef void (WINAPI *PFN_SET_OUTPUT_OWNED)(IDXGIOutput *, BOOL);

static void NativeSetOutputOwned(IDXGIOutput *output, BOOL owned)
{
    HMODULE dxgi = GetModuleHandleW(L"dxgi.dll");
    PFN_SET_OUTPUT_OWNED set = dxgi ? reinterpret_cast<PFN_SET_OUTPUT_OWNED>(GetProcAddress(dxgi, "RosDxgiSetOutputOwned")) : NULL;
    if (set) set(output, owned);
}

#include "native_capture.h"

class NativeSwapChain final : public IDXGISwapChain4, public IDwmOverlaySwapChain, public NativeAllocation
{
public:
    LONG references = 1;
    NativeDevice *device;
    IDXGIFactory *factory;
    HWND window;
    DXGI_SWAP_CHAIN_DESC1 desc = {};
    DXGI_SWAP_CHAIN_FULLSCREEN_DESC fullscreen_desc = {};
    DXGI_RGBA background = {0.0f, 0.0f, 0.0f, 1.0f};
    NativePrivateData private_data;
    NativeTexture2D *buffers[16] = {};
    /* A chain whose buffers cannot be handed to DWM copies each frame into
     * the free member of this ring. One frame is on screen and one may be
     * waiting to be picked up, so a third keeps Present from blocking. */
    NativeTexture2D *transports[NATIVE_TRANSPORTS] = {};
    UINT transport_frame[NATIVE_TRANSPORTS] = {}, transport_fills = 0;
    NativeTexture2D *transport = NULL; /* the latest frame, one of transports */
    NativeTexture2D *resolved = NULL;
    RECT frame_damage[8] = {};
    RECT back_damage[16] = {};
    UINT back_presents = 0;
    DWM_DX_SURFACE_EXCHANGE publication = {};
    /* Queued frames publish after Present returned, so the first one makes sure that the window has a surface */
    LONG surface_reserved = 0;
    /* Presents track frames they could not queue, the sending thread those DWM refused; the next one is sent whole */
    bool present_lost = true, send_lost = true;
    LONG layer_x = 0, layer_y = 0;
    RECT layer_clip = {};
    bool layer_has_clip = false;
    UINT source_width = 0, source_height = 0;
    DXGI_MODE_ROTATION rotation = DXGI_MODE_ROTATION_IDENTITY;
    DXGI_COLOR_SPACE_TYPE color_space = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    /* The overlay planes of the compositor output's present in progress. */
    UINT overlay_count = 0;
    D3DKMT_MULTIPLANE_OVERLAY overlays[DWM_MAX_OVERLAY_PLANES] = {};
    /* Client publications are retained: DWM samples each frame in place and
     * sets that buffer's release event once it no longer reads it. */
    D3DKMT_HANDLE release_shares[16] = {};
    HANDLE release_events[16] = {};
    RXGK_PRIMARY_SET primaries = {};
    HANDLE scanout_done[16] = {};
    HANDLE ScanoutDone(D3DKMT_HANDLE share, ULONG *slot)
    {
        for (ULONG i = 0; i < primaries.Count; ++i)
        {
            if (primaries.Shares[i] != share) continue;
            if (slot) *slot = i;
            return scanout_done[i];
        }
        return NULL;
    }
    /* Each queued frame holds a distinct buffer, so a chain has at most 16. */
    NativePublishRecord publish_records[16] = {};
    CRITICAL_SECTION publish_lock;
    HANDLE publishes_drained = NULL;
    struct { DWM_DX_SURFACE_EXCHANGE exchange; RXGK_PRIMARY_FRAME primary; UINT count; HANDLE release; } newest = {};
    bool newest_waiting = false;
    HANDLE display = NULL, display_wake = NULL, display_idle = NULL, display_stop = NULL;
    UINT spare = 0;
    UINT queued_publishes = 0;
    HMODULE retirement_module = NULL;
    UINT present_count = 0;
    DxgiFrameStatistics statistics;
    bool first_frame = true;
    struct { ULONGLONG interval, present, consumed, producer, driver, submit, poll, sleeps; } trace_frames[4096] = {};
    ULONG trace_count = 0, trace_lost = 0;
    ULONGLONG trace_previous = 0, trace_consumed = 0, trace_producer = 0, trace_driver = 0;
    ULONGLONG trace_submit = 0, trace_poll = 0, trace_sleeps = 0;
    HRESULT CheckRequest(UINT, UINT, const DXGI_PRESENT_PARAMETERS *);
    HRESULT PresentMeasured(UINT, UINT, const DXGI_PRESENT_PARAMETERS *);
    HRESULT PaceWindow(UINT interval, UINT flags);
    bool TakesAnyBuffer(UINT interval);
    bool BuffersBusy(UINT interval);
    bool foreign = false, foreign_known = false;
    D3DKMT_HANDLE foreign_share = 0;
    NativeTexture2D *foreign_target = NULL;
    NativeTexture2D *crop_texture = NULL;
    NativeTexture2D *window_target = NULL;
    NativeTexture2D *window_staging = NULL;
    bool ForeignAdapter();
    HRESULT CopyForeign(NativeTexture2D *target, NativeTexture2D *region);
    HRESULT EnsureWindowTexture(NativeTexture2D **texture, UINT width, UINT height, bool staging);
    HRESULT WriteWindow(NativeTexture2D *region);
    HRESULT PublishForeign(NativeTexture2D *);
    bool BeginDirect();
    void DumpTrace();
    bool primary = false;
    bool cross_adapter_primary = false;
    void FindPrimaryOutput()
    {
        assert(primary);
        if (!DwmGpuOutputDisplay(window, &primary_adapter_luid, &primary_source)) return;
        cross_adapter_primary = primary_adapter_luid.LowPart != device->adapter_luid.LowPart
                || primary_adapter_luid.HighPart != device->adapter_luid.HighPart;
    }
    LUID primary_adapter_luid = {};
    D3DDDI_VIDEO_PRESENT_SOURCE_ID primary_source = 0;
    ID3D11Query *primary_render_query = NULL;
    ID3D11Fence *primary_fence = NULL;
    HANDLE primary_fence_event = NULL;
    UINT64 primary_fence_value = 0;
    bool primary_fence_failed = false;
    bool primary_in_flight[16] = {};
    UINT primary_slot = 0;
    /* The completion interrupt sets the fence's event, so the wait ends with the rendering, not at the next clock tick. */
    bool WaitPrimaryFence()
    {
        if (!primary_fence && !primary_fence_failed)
        {
            primary_fence_failed = FAILED(device->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_ID3D11Fence,
                    reinterpret_cast<void **>(&primary_fence)))
                    || !(primary_fence_event = CreateEventW(NULL, FALSE, FALSE, NULL));
            if (primary_fence_failed && primary_fence) { primary_fence->Release(); primary_fence = NULL; }
        }
        if (!primary_fence) return false;
        UINT64 value = primary_fence_value + 1;
        if (FAILED(device->context->Signal(primary_fence, value))) return false;
        primary_fence_value = value;
        if (primary_fence->GetCompletedValue() >= value) return true;
        if (FAILED(primary_fence->SetEventOnCompletion(value, primary_fence_event))) return false;
        DWORD start = GetTickCount();
        while (primary_fence->GetCompletedValue() < value && GetTickCount() - start < 2000)
        {
            DWORD wait = WaitForSingleObject(primary_fence_event, 2000);
            if (wait != WAIT_OBJECT_0 && wait != WAIT_TIMEOUT) return false;
        }
        return true;
    }
    HRESULT WaitPrimaryRender()
    {
        if (WaitPrimaryFence()) return S_OK;
        if (!primary_render_query)
        {
            D3D11_QUERY_DESC qdesc = { D3D11_QUERY_EVENT, 0 };
            HRESULT hr = device->CreateQuery(&qdesc, &primary_render_query);
            if (FAILED(hr))
                return hr;
        }
        device->context->End(primary_render_query);
        device->context->Flush();
        DWORD start = GetTickCount();
        LARGE_INTEGER frequency, spin_start, now;
        QueryPerformanceFrequency(&frequency);
        QueryPerformanceCounter(&spin_start);
        for (;;)
        {
            HRESULT hr = device->context->GetData(primary_render_query, NULL, 0, 0);
            if (hr != S_FALSE)
                return SUCCEEDED(hr) ? S_OK : hr;
            if (GetTickCount() - start >= 2000)
                return S_OK;
            /* A sleep lasts a clock tick, longer than a frame's rendering usually takes: yield for the first 4 ms. */
            QueryPerformanceCounter(&now);
            if ((now.QuadPart - spin_start.QuadPart) * 250 < frequency.QuadPart)
                SwitchToThread();
            else
                Sleep(1);
        }
    }
    void WaitPrimaryShown(UINT count)
    {
        UINT latency = device->maximum_frame_latency ? device->maximum_frame_latency : NATIVE_DEFAULT_LATENCY;
        if (!NativePrimaryMayBeShown(count, latency)) return;
        D3DKMT_WAITFORIDLE shown = {};
        shown.hDevice = device->km_device;
        NTSTATUS status = D3DKMTWaitForIdle(&shown);
        if (status != STATUS_SUCCESS) ERR("The display may still read the next buffer, status %#lx.\n", status);
    }
    bool composition = false;
    ULONGLONG dcomp_surface_token = 0;
    bool dcomp_published = false;
    HRESULT EnsureDCompSurface();
    HRESULT PublishDComp(NativeTexture2D *texture);
    void DestroyDCompSurface();
    NativeCapture capture;
    bool exclusive = false;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID scanout_source = 0;
    NativeTexture2D *scanout[NATIVE_SCANOUT_BUFFERS] = {};
    D3DKMT_HANDLE scanout_allocation[NATIVE_SCANOUT_BUFFERS] = {};
    UINT scanout_next = 0;
    HRESULT EnterExclusive(IDXGIOutput *output);
    void LeaveExclusive();
    HRESULT FillScanout(NativeTexture2D *source, NativeTexture2D *target);
    HANDLE latency_semaphore = NULL;
    bool latency_queued = false;
    UINT max_latency = 1;
    bool transport_valid = false;
    bool fullscreen_layout = false;
    bool fullscreen_focused = false;
    bool FocusLost()
    {
        if (fullscreen_desc.Windowed || !IsWindow(window)) return false;
        HWND foreground = GetForegroundWindow();
        if (foreground == window) fullscreen_focused = true;
        return fullscreen_focused && foreground && foreground != window && IsWindowVisible(foreground);
    }
    bool fullscreen_mode = false;
    RECT windowed_rect = {};
    LONG windowed_style = 0, windowed_exstyle = 0;
    WCHAR fullscreen_device[CCHDEVICENAME] = {};
    IDXGIOutput *target = NULL;
    LONG in_set_fullscreen_state = 0;
    NativeSwapChain *alt_enter_next = NULL;
    DWORD alt_enter_thread = 0;
    bool alt_enter_registered = false;
    void RegisterAltEnter();
    void UnregisterAltEnter();
    void ToggleFullscreen();
    bool TryAddRef()
    {
        for (LONG count = references; count > 0; count = references)
            if (InterlockedCompareExchange(&references, count + 1, count) == count) return true;
        return false;
    }
    HRESULT ApplyFullscreen(BOOL, IDXGIOutput *);
    HRESULT ChangeMode(IDXGIOutput *, const DXGI_MODE_DESC &);
    void RestoreMode();
    HRESULT SetupFullscreenWindow(int, int, int, int);
    void RestoreWindow(const RECT *);
    bool device_child = false;
    DXGI_FORMAT publish_format = DXGI_FORMAT_UNKNOWN;

    NativeSwapChain(NativeDevice *d, IDXGIFactory *f, HWND w) : device(d), factory(f), window(w)
    {
        InitializeCriticalSection(&publish_lock);
        device->AddRef();
        factory->AddRef();
    }
    ~NativeSwapChain()
    {
        Detach();
        DrainPublishes();
        StopDisplay();
        if (latency_semaphore) CloseHandle(latency_semaphore);
        DumpTrace();
        RetirePublication();
        DestroyDCompSurface();
        CloseReleaseEvents();
        /* The publishing thread signals the drain while it holds the lock. */
        EnterCriticalSection(&publish_lock);
        LeaveCriticalSection(&publish_lock);
        DeleteCriticalSection(&publish_lock);
        for (UINT i = 0; i < 16; ++i) if (publish_records[i].completion) CloseHandle(publish_records[i].completion);
        if (publishes_drained) CloseHandle(publishes_drained);
        for (UINT i = 0; i < NATIVE_TRANSPORTS; ++i) if (transports[i]) transports[i]->Drop();
        if (foreign_target) foreign_target->Drop();
        if (crop_texture) crop_texture->Drop();
        if (window_target) window_target->Drop();
        if (window_staging) window_staging->Drop();
        if (resolved) resolved->Drop();
        if (primary_render_query) { primary_render_query->Release(); primary_render_query = NULL; }
        if (primary_fence) { primary_fence->Release(); primary_fence = NULL; }
        if (primary_fence_event) { CloseHandle(primary_fence_event); primary_fence_event = NULL; }
        for (UINT i = 0; i < 16; ++i) DropBuffer(buffers[i]);
        if (device_child) device->ChildRelease();
        else device->Release();
    }
    void Detach()
    {
        UnregisterAltEnter();
        LeaveExclusive();
        if (!fullscreen_desc.Windowed)
        {
            RestoreMode();
            RestoreWindow(&windowed_rect);
            fullscreen_desc.Windowed = TRUE;
        }
        if (target) { NativeSetOutputOwned(target, FALSE); target->Release(); target = NULL; }
        if (factory) { factory->Release(); factory = NULL; }
    }
    HRESULT AllocateBuffers(const DXGI_SWAP_CHAIN_DESC1 &requested, bool windowed);
    void DropBuffer(NativeTexture2D *buffer)
    {
        if (!buffer) return;
        {
            NativeLock guard(device);
            assert(buffer->chain == this);
            buffer->chain = NULL;
        }
        buffer->Drop();
    }
    static DWORD WINAPI DestroyPending(void *);
    HRESULT RetirePublication();
    HRESULT ReserveSurface(const DWM_DX_SURFACE_EXCHANGE &exchange);
    void ReturnReservation();
    HANDLE ReleaseEvent(NativeTexture2D *texture, D3DKMT_HANDLE *share);
    HRESULT CropSource(NativeTexture2D *texture, NativeTexture2D **region);
    HANDLE BusyEvent(NativeTexture2D *texture);
    bool Released(NativeTexture2D *texture) { return !BusyEvent(texture); }
    HRESULT TakeFreeBuffer(DWORD timeout);
    HRESULT WaitForRelease(NativeTexture2D *texture);
    bool AllReleased(DWORD timeout);
    void CloseReleaseEvents();
    HRESULT Publish(NativeTexture2D *, const DWM_DX_DIRTY &, D3DKMT_HANDLE, UINT);
    NTSTATUS SendPublication(DWM_DX_SURFACE_EXCHANGE *, const RXGK_PRIMARY_FRAME * = NULL);
    HRESULT FillTransport(UINT, const DXGI_PRESENT_PARAMETERS *);
    HRESULT CarryForward(const DXGI_PRESENT_PARAMETERS *);
    HRESULT Scroll(const DXGI_PRESENT_PARAMETERS *);
    HRESULT SaveBackBuffer(NativeTexture2D **saved);
    void RestoreDirtyRects(NativeTexture2D *saved, const DXGI_PRESENT_PARAMETERS *parameters);
    HRESULT QueuePublish(const DWM_DX_SURFACE_EXCHANGE *, const DWM_DCOMP_EXCHANGE *, HANDLE release, const RXGK_PRIMARY_FRAME * = NULL);
    void CompletePublish(NativePublishRecord *);
    void DrainPublishes();
    bool StartDisplay();
    void StopDisplay();
    bool ShowNewest(const NativePublishRecord *);
    void DisplayLoop();
    static DWORD WINAPI DisplayMain(void *context)
    {
        static_cast<NativeSwapChain *>(context)->DisplayLoop();
        return 0;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override
    {
        if (!out) return E_INVALIDARG;
        *out = NULL;
        if (IsEqualGUID(iid, IID_IDwmOverlaySwapChain) && primary)
        {
            *out = static_cast<IDwmOverlaySwapChain *>(this);
            AddRef();
            return S_OK;
        }
        if (!IsEqualGUID(iid, IID_IUnknown) && !IsEqualGUID(iid, IID_IDXGIObject)
                && !IsEqualGUID(iid, IID_IDXGIDeviceSubObject) && !IsEqualGUID(iid, IID_IDXGISwapChain)
                && !IsEqualGUID(iid, IID_IDXGISwapChain1) && !IsEqualGUID(iid, IID_IDXGISwapChain2)
                && !IsEqualGUID(iid, IID_IDXGISwapChain3) && !IsEqualGUID(iid, IID_IDXGISwapChain4)) return E_NOINTERFACE;
        *out = static_cast<IDXGISwapChain4 *>(this);
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE PresentWithOverlays(UINT interval, UINT flags, const DXGI_PRESENT_PARAMETERS *parameters,
            UINT count, const DWM_OVERLAY_PLANE *planes) override;
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&references); }
    ULONG STDMETHODCALLTYPE Release() override
    {
        ULONG count = InterlockedDecrement(&references);
        if (count) return count;
        Detach();
        /* The display thread needs the loader lock to end, which the caller can hold. */
        EnterCriticalSection(&publish_lock);
        const bool threads = queued_publishes || display;
        LeaveCriticalSection(&publish_lock);
        assert(!primary || !display);
        if (!primary && (threads || !AllReleased(0))
                && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                reinterpret_cast<LPCWSTR>(DestroyPending), &retirement_module))
        {
            device->ChildAddRef();
            device->Release();
            device_child = true;
            HANDLE thread = CreateThread(NULL, 0, DestroyPending, this, 0, NULL);
            if (thread) { CloseHandle(thread); return 0; }
            FreeLibrary(retirement_module);
            retirement_module = NULL;
        }
        delete this;
        return 0;
    }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID guid, UINT *size, void *data) override
    {
        NativeLock guard(device);
        if (IsEqualGUID(guid, GUID_LiberNTDCompSurfaceToken))
        {
            if (!composition) return DXGI_ERROR_NOT_FOUND;
            if (!size) return E_INVALIDARG;
            if (*size < sizeof(LIBERNT_DCOMP_SURFACE_TOKEN) || !data)
            {
                *size = sizeof(LIBERNT_DCOMP_SURFACE_TOKEN);
                return data ? DXGI_ERROR_MORE_DATA : S_OK;
            }
            HRESULT hr = EnsureDCompSurface();
            if (FAILED(hr)) return hr;
            LIBERNT_DCOMP_SURFACE_TOKEN token = {dcomp_surface_token};
            memcpy(data, &token, sizeof(token));
            *size = sizeof(token);
            return S_OK;
        }
        return private_data.Get(guid, size, data);
    }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID guid, UINT size, const void *data) override;
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID guid, const IUnknown *data) override { NativeLock guard(device); return private_data.Set(guid, sizeof(data), &data, const_cast<IUnknown *>(data)); }
    HRESULT STDMETHODCALLTYPE GetParent(REFIID iid, void **out) override { return factory->QueryInterface(iid, out); }
    HRESULT STDMETHODCALLTYPE GetDevice(REFIID iid, void **out) override { return out ? device->QueryInterface(iid, out) : E_POINTER; }
    HRESULT STDMETHODCALLTYPE Present(UINT interval, UINT flags) override { return Present1(interval, flags, NULL); }
    HRESULT STDMETHODCALLTYPE Present1(UINT, UINT, const DXGI_PRESENT_PARAMETERS *) override;
    HRESULT STDMETHODCALLTYPE GetBuffer(UINT index, REFIID iid, void **out) override
    {
        if (!out) return DXGI_ERROR_INVALID_CALL;
        *out = NULL;
        NativeLock guard(device);
        if (index >= desc.BufferCount || !buffers[index]) return DXGI_ERROR_INVALID_CALL;
        if (index && (desc.SwapEffect == DXGI_SWAP_EFFECT_DISCARD || desc.SwapEffect == DXGI_SWAP_EFFECT_FLIP_DISCARD))
            return DXGI_ERROR_INVALID_CALL;
        return buffers[index]->QueryInterface(iid, out);
    }
    HRESULT STDMETHODCALLTYPE SetFullscreenState(BOOL fullscreen, IDXGIOutput *output) override
    {
        if (composition || (!fullscreen && output) || (desc.Flags & DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT))
            return DXGI_ERROR_INVALID_CALL;
        if (primary) return fullscreen ? DXGI_ERROR_UNSUPPORTED : S_OK;
        if (fullscreen && (static_cast<UINT>(fullscreen_desc.ScanlineOrdering) > DXGI_MODE_SCANLINE_ORDER_LOWER_FIELD_FIRST
                || static_cast<UINT>(fullscreen_desc.Scaling) > DXGI_MODE_SCALING_STRETCHED)) return DXGI_ERROR_INVALID_CALL;
        HRESULT hr = S_OK;
        if (output) output->AddRef();
        else if (FAILED(hr = GetContainingOutput(&output))) return !fullscreen && fullscreen_desc.Windowed ? S_OK : hr;
        if (InterlockedExchange(&in_set_fullscreen_state, 1))
        {
            output->Release();
            return !fullscreen_desc.Windowed == !!fullscreen ? S_OK : DXGI_STATUS_MODE_CHANGE_IN_PROGRESS;
        }
        if (FAILED(hr = ApplyFullscreen(fullscreen, output)))
        {
            output->Release();
            hr = DXGI_ERROR_NOT_CURRENTLY_AVAILABLE;
        }
        else
        {
            if (!fullscreen) { output->Release(); output = NULL; }
            if (target) { NativeSetOutputOwned(target, FALSE); target->Release(); }
            target = output;
            if (target) NativeSetOutputOwned(target, TRUE);
        }
        InterlockedExchange(&in_set_fullscreen_state, 0);
        return hr;
    }
    HRESULT STDMETHODCALLTYPE GetFullscreenState(BOOL *fullscreen, IDXGIOutput **output) override
    {
        if (composition) return DXGI_ERROR_INVALID_CALL;
        if (!primary && FocusLost()) SetFullscreenState(FALSE, NULL);
        if (fullscreen) *fullscreen = !fullscreen_desc.Windowed;
        if (output)
        {
            *output = NULL;
            if (!fullscreen_desc.Windowed)
            {
                if (!target)
                {
                    HRESULT hr = GetContainingOutput(&target);
                    if (FAILED(hr)) return hr;
                }
                target->AddRef();
                *output = target;
            }
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetDesc(DXGI_SWAP_CHAIN_DESC *out) override
    {
        if (!out) return E_INVALIDARG;
        NativeLock guard(device);
        ZeroMemory(out, sizeof(*out));
        out->BufferDesc.Width = desc.Width;
        out->BufferDesc.Height = desc.Height;
        out->BufferDesc.RefreshRate = fullscreen_desc.RefreshRate;
        out->BufferDesc.Format = desc.Format;
        out->BufferDesc.ScanlineOrdering = fullscreen_desc.ScanlineOrdering;
        out->BufferDesc.Scaling = fullscreen_desc.Scaling;
        out->SampleDesc = desc.SampleDesc;
        out->BufferUsage = desc.BufferUsage;
        out->BufferCount = desc.BufferCount;
        out->OutputWindow = window;
        out->Windowed = fullscreen_desc.Windowed;
        out->SwapEffect = desc.SwapEffect;
        out->Flags = desc.Flags;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE ResizeBuffers(UINT, UINT, UINT, DXGI_FORMAT, UINT) override;
    HRESULT STDMETHODCALLTYPE ResizeTarget(const DXGI_MODE_DESC *mode) override
    {
        if (!mode || composition || primary) return DXGI_ERROR_INVALID_CALL;
        RECT current = {};
        GetWindowRect(window, &current);
        if (fullscreen_desc.Windowed)
        {
            RECT rect = {0, 0, static_cast<LONG>(mode->Width), static_cast<LONG>(mode->Height)};
            AdjustWindowRectEx(&rect, GetWindowLongW(window, GWL_STYLE), FALSE, GetWindowLongW(window, GWL_EXSTYLE));
            MoveWindow(window, current.left, current.top, rect.right - rect.left, rect.bottom - rect.top, TRUE);
            return S_OK;
        }
        IDXGIOutput *output = NULL;
        DXGI_OUTPUT_DESC output_desc;
        HRESULT hr = GetContainingOutput(&output);
        if (SUCCEEDED(hr)) hr = output->GetDesc(&output_desc);
        bool moved = SUCCEEDED(hr) && (output_desc.DesktopCoordinates.right - output_desc.DesktopCoordinates.left != current.right - current.left
                || output_desc.DesktopCoordinates.bottom - output_desc.DesktopCoordinates.top != current.bottom - current.top);
        if (moved) windowed_rect = current;
        if (SUCCEEDED(hr) && (desc.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH))
        {
            hr = ChangeMode(output, *mode);
            if (SUCCEEDED(hr)) hr = output->GetDesc(&output_desc);
            if (SUCCEEDED(hr) && exclusive)
            {
                LeaveExclusive();
                EnterExclusive(output);
            }
        }
        if (output) output->Release();
        if (FAILED(hr)) return hr;
        const RECT &area = output_desc.DesktopCoordinates;
        if (moved) return SetupFullscreenWindow(area.left, area.top, area.right - area.left, area.bottom - area.top);
        MoveWindow(window, area.left, area.top, area.right - area.left, area.bottom - area.top, TRUE);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetContainingOutput(IDXGIOutput **out) override
    {
        if (!out) return DXGI_ERROR_INVALID_CALL;
        *out = NULL;
        if (composition) return DXGI_ERROR_INVALID_CALL;
        if (target)
        {
            target->AddRef();
            *out = target;
            return S_OK;
        }
        HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
        for (UINT index = 0;; ++index)
        {
            IDXGIOutput *candidate = NULL;
            HRESULT hr = device->adapter->EnumOutputs(index, &candidate);
            if (FAILED(hr)) return NativeOutputError(device->km_adapter, index, hr);
            DXGI_OUTPUT_DESC output_desc;
            hr = candidate->GetDesc(&output_desc);
            if (SUCCEEDED(hr) && output_desc.Monitor == monitor) { *out = candidate; return S_OK; }
            candidate->Release();
        }
    }
    HRESULT STDMETHODCALLTYPE GetFrameStatistics(DXGI_FRAME_STATISTICS *out) override
    {
        if (!out) return DXGI_ERROR_INVALID_CALL;
        NativeLock guard(device);
        return statistics.Query(window, DxgiIsFlipEffect(desc.SwapEffect) || !fullscreen_desc.Windowed, out);
    }
    HRESULT STDMETHODCALLTYPE GetLastPresentCount(UINT *out) override { if (!out) return DXGI_ERROR_INVALID_CALL; *out = present_count; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetDesc1(DXGI_SWAP_CHAIN_DESC1 *out) override { if (!out) return E_INVALIDARG; NativeLock guard(device); *out = desc; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetFullscreenDesc(DXGI_SWAP_CHAIN_FULLSCREEN_DESC *out) override { if (!out) return E_INVALIDARG; if (composition) return DXGI_ERROR_INVALID_CALL; *out = fullscreen_desc; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetHwnd(HWND *out) override { if (!out) return DXGI_ERROR_INVALID_CALL; *out = composition ? NULL : window; return composition ? DXGI_ERROR_INVALID_CALL : S_OK; }
    HRESULT STDMETHODCALLTYPE GetCoreWindow(REFIID, void **out) override { if (out) *out = NULL; return DXGI_ERROR_INVALID_CALL; }
    BOOL STDMETHODCALLTYPE IsTemporaryMonoSupported() override { return desc.Stereo; }
    HRESULT STDMETHODCALLTYPE GetRestrictToOutput(IDXGIOutput **out) override { if (!out) return DXGI_ERROR_INVALID_CALL; *out = NULL; return S_OK; }
    HRESULT STDMETHODCALLTYPE SetBackgroundColor(const DXGI_RGBA *value) override { if (FAILED(DxgiCheckBackgroundColor(value))) return DXGI_ERROR_INVALID_CALL; NativeLock guard(device); background = *value; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetBackgroundColor(DXGI_RGBA *out) override { if (!out) return DXGI_ERROR_INVALID_CALL; NativeLock guard(device); *out = background; return S_OK; }
    HRESULT STDMETHODCALLTYPE SetRotation(DXGI_MODE_ROTATION rotation) override
    {
        NativeLock guard(device);
        HRESULT hr = DxgiCheckRotation(desc.SwapEffect, composition, rotation);
        if (hr == S_OK) this->rotation = rotation;
        return hr;
    }
    HRESULT STDMETHODCALLTYPE GetRotation(DXGI_MODE_ROTATION *out) override { NativeLock guard(device); return DxgiGetRotation(desc.SwapEffect, rotation, out); }
    HRESULT STDMETHODCALLTYPE SetSourceSize(UINT width, UINT height) override
    {
        NativeLock guard(device);
        if (!DxgiIsFlipEffect(desc.SwapEffect) || width > desc.Width || height > desc.Height) return DXGI_ERROR_INVALID_CALL;
        source_width = width;
        source_height = height;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetSourceSize(UINT *width, UINT *height) override
    {
        if (!width || !height) return DXGI_ERROR_INVALID_CALL;
        NativeLock guard(device);
        *width = source_width; *height = source_height;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetMaximumFrameLatency(UINT latency) override
    {
        NativeLock guard(device);
        if (!latency_semaphore || !latency || latency > NATIVE_MAX_CHAIN_LATENCY) return DXGI_ERROR_INVALID_CALL;
        if (latency > max_latency) ReleaseSemaphore(latency_semaphore, latency - max_latency, NULL);
        max_latency = latency;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMaximumFrameLatency(UINT *latency) override
    {
        NativeLock guard(device);
        if (!latency_semaphore || !latency) return DXGI_ERROR_INVALID_CALL;
        *latency = max_latency;
        return S_OK;
    }
    HANDLE STDMETHODCALLTYPE GetFrameLatencyWaitableObject() override
    {
        NativeLock guard(device);
        HANDLE handle = NULL;
        if (latency_semaphore)
            DuplicateHandle(GetCurrentProcess(), latency_semaphore, GetCurrentProcess(), &handle, 0, FALSE,
                    DUPLICATE_SAME_ACCESS);
        return handle;
    }
    void SignalFrameLatency();
    HRESULT STDMETHODCALLTYPE SetMatrixTransform(const DXGI_MATRIX_3X2_F *matrix) override
    {
        if (!composition) return DXGI_ERROR_INVALID_CALL;
        if (!matrix || matrix->_12 != 0 || matrix->_21 != 0) return E_INVALIDARG;
        return matrix->_11 == 1 && matrix->_22 == 1 && matrix->_31 == 0 && matrix->_32 == 0
                ? S_OK : DXGI_ERROR_UNSUPPORTED;
    }
    HRESULT STDMETHODCALLTYPE GetMatrixTransform(DXGI_MATRIX_3X2_F *matrix) override
    {
        if (!composition) return DXGI_ERROR_INVALID_CALL;
        if (!matrix) return E_INVALIDARG;
        *matrix = {1, 0, 0, 1, 0, 0};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetHDRMetaData(DXGI_HDR_METADATA_TYPE type, UINT size, void *data) override
    {
        return NativeCheckHdrMetadata(type, size, data);
    }
    /* D3D11 rotates resource identities on Present, so the application's
     * current buffer remains zero (unlike explicit D3D12 buffer rotation). */
    UINT STDMETHODCALLTYPE GetCurrentBackBufferIndex() override { return 0; }
    HRESULT STDMETHODCALLTYPE CheckColorSpaceSupport(DXGI_COLOR_SPACE_TYPE color_space, UINT *support) override
    {
        if (!support) return E_INVALIDARG;
        *support = DxgiIsColorSpaceSupported(desc, composition, color_space)
                ? DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT : 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetColorSpace1(DXGI_COLOR_SPACE_TYPE color_space) override
    {
        NativeLock guard(device);
        if (!DxgiIsColorSpaceSupported(desc, composition, color_space)) return E_INVALIDARG;
        this->color_space = color_space;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE ResizeBuffers1(UINT, UINT, UINT, DXGI_FORMAT, UINT flags,
            const UINT *, IUnknown *const *) override
    {
        /* This entry point requires a D3D12 command-queue-backed chain. */
        HRESULT hr = DxgiCheckResize(desc.SwapEffect, desc.Flags, 0, DXGI_FORMAT_UNKNOWN, flags);
        return FAILED(hr) ? hr : DXGI_ERROR_INVALID_CALL;
    }
};

HRESULT NativeSwapChain::EnsureDCompSurface()
{
    if (dcomp_surface_token) return S_OK;
    DWM_DCOMP_EXCHANGE req = {};
    req.StructSize = sizeof(req);
    req.Op = DWM_DCOMP_OP_SURFACE_CREATE;
    NTSTATUS status = static_cast<NTSTATUS>(DwmKmDComposition(reinterpret_cast<DWORD_PTR>(&req)));
    if (status < 0) return StatusToHresult(status);
    dcomp_surface_token = req.SurfaceToken;
    return S_OK;
}

void NativeSwapChain::DestroyDCompSurface()
{
    if (!dcomp_surface_token) return;
    DWM_DCOMP_EXCHANGE req = {};
    req.StructSize = sizeof(req);
    req.Op = DWM_DCOMP_OP_SURFACE_DESTROY;
    req.SurfaceToken = dcomp_surface_token;
    DwmKmDComposition(reinterpret_cast<DWORD_PTR>(&req));
    dcomp_surface_token = 0;
    dcomp_published = false;
    (void)AllReleased(5000);
}

/* The source region at the buffer origin, copied out when it is smaller than the buffer. */
HRESULT NativeSwapChain::CropSource(NativeTexture2D *texture, NativeTexture2D **region)
{
    *region = texture;
    if (!source_width || !source_height ||
            (source_width >= texture->desc.Width && source_height >= texture->desc.Height))
        return S_OK;
    if (crop_texture && (crop_texture->desc.Width != source_width || crop_texture->desc.Height != source_height))
    {
        crop_texture->Drop();
        crop_texture = NULL;
    }
    if (!crop_texture)
    {
        D3D11_TEXTURE2D_DESC crop_desc = texture->desc;
        ID3D11Texture2D *created = NULL;
        crop_desc.Width = source_width;
        crop_desc.Height = source_height;
        crop_desc.MiscFlags = composition ? D3D11_RESOURCE_MISC_SHARED : 0;
        HRESULT hr = device->CreateTexture(&crop_desc, NULL, &created, true);
        if (FAILED(hr)) return hr;
        crop_texture = static_cast<NativeTexture2D *>(created);
        crop_texture->Retain();
        created->Release();
    }
    HRESULT hr = WaitForRelease(crop_texture);
    if (FAILED(hr)) return hr;
    D3D11_BOX box = {0, 0, 0, source_width, source_height, 1};
    device->context->CopySubresourceRegion(crop_texture, 0, 0, 0, 0, texture, 0, &box);
    *region = crop_texture;
    return S_OK;
}

HRESULT NativeSwapChain::PublishDComp(NativeTexture2D *texture)
{
    HRESULT hr = EnsureDCompSurface();
    if (FAILED(hr)) return hr;
    hr = CropSource(texture, &texture);
    if (FAILED(hr)) return hr;
    DXGI_FORMAT format = texture->desc.Format;
    if (format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) format = DXGI_FORMAT_B8G8R8A8_UNORM;
    else if (format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) format = DXGI_FORMAT_R8G8B8A8_UNORM;
    if (format != DXGI_FORMAT_B8G8R8A8_UNORM && format != DXGI_FORMAT_R8G8B8A8_UNORM &&
            format != DXGI_FORMAT_R10G10B10A2_UNORM && format != DXGI_FORMAT_R16G16B16A16_FLOAT)
        return DXGI_ERROR_UNSUPPORTED;

    D3DKMT_HANDLE shared = 0;
    HANDLE release = ReleaseEvent(texture, &shared);
    if (!release) return E_OUTOFMEMORY;

    DWM_DCOMP_EXCHANGE req = {};
    req.StructSize = sizeof(req);
    req.Op = DWM_DCOMP_OP_SURFACE_PUBLISH;
    req.SurfaceToken = dcomp_surface_token;
    req.AdapterLuid = device->adapter_luid;
    req.GlobalShare = shared;
    req.Info.Magic = DWM_DX_SURFACE_INFO_MAGIC;
    req.Info.Version = DWM_DX_SURFACE_INFO_VERSION_GPU;
    req.Info.Width = texture->desc.Width;
    req.Info.Height = texture->desc.Height;
    req.Info.Format = format;
    req.SourceWidth = source_width;
    req.SourceHeight = source_height;
    req.Flags = DWM_DCOMP_SURFACE_RETAINED;
    if (desc.AlphaMode == DXGI_ALPHA_MODE_PREMULTIPLIED)
        req.Flags |= DWM_DCOMP_SURFACE_PREMULTIPLIED;
    else if (desc.AlphaMode == DXGI_ALPHA_MODE_STRAIGHT)
        req.Flags |= DWM_DCOMP_SURFACE_STRAIGHT_ALPHA;
    req.ReadyEvent = reinterpret_cast<ULONG_PTR>(release);

    ResetEvent(release);
    if (!device->software_render)
    {
        hr = QueuePublish(NULL, &req, release);
        if (FAILED(hr)) SetEvent(release);
        return hr;
    }
    NTSTATUS status = static_cast<NTSTATUS>(DwmKmDComposition(reinterpret_cast<DWORD_PTR>(&req)));
    if (status < 0)
    {
        SetEvent(release);
        return StatusToHresult(status);
    }
    dcomp_published = true;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeSwapChain::SetPrivateData(REFGUID guid, UINT size, const void *data)
{
    NativeLock guard(device);
    return private_data.Set(guid, size, data, NULL);
}

DWORD WINAPI NativeSwapChain::DestroyPending(void *argument)
{
    NativeSwapChain *swapchain = static_cast<NativeSwapChain *>(argument);
    HMODULE module = swapchain->retirement_module;
    /* The last external Release need not block the window's message thread.
     * Keep the native backing alive until DWM has stopped reading it. */
    delete swapchain;
    FreeLibraryAndExitThread(module, 0);
    return 0;
}

static struct
{
    CRITICAL_SECTION lock;
    NativePublishRecord *head, *tail;
    HANDLE wake;
    bool usable;
} native_publish_queue;
static INIT_ONCE native_publish_once = INIT_ONCE_STATIC_INIT;

static DWORD WINAPI NativePublishThread(void *)
{
    for (;;)
    {
        EnterCriticalSection(&native_publish_queue.lock);
        NativePublishRecord *record = native_publish_queue.head;
        if (record)
        {
            native_publish_queue.head = record->next;
            if (!native_publish_queue.head) native_publish_queue.tail = NULL;
        }
        LeaveCriticalSection(&native_publish_queue.lock);
        if (record) record->swapchain->CompletePublish(record);
        else WaitForSingleObject(native_publish_queue.wake, INFINITE);
    }
}

static BOOL CALLBACK NativeInitPublishQueue(PINIT_ONCE, void *, void **)
{
    HMODULE module = NULL;
    InitializeCriticalSection(&native_publish_queue.lock);
    native_publish_queue.wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    /* The thread can outlive the last chain and the application's last
     * reference to this module, so it keeps the module loaded. */
    if (!native_publish_queue.wake || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            reinterpret_cast<LPCWSTR>(NativePublishThread), &module))
        return TRUE;
    HANDLE thread = CreateThread(NULL, 0, NativePublishThread, NULL, 0, NULL);
    if (!thread)
    {
        FreeLibrary(module);
        return TRUE;
    }
    CloseHandle(thread);
    native_publish_queue.usable = true;
    return TRUE;
}

/* The driver has submitted a frame's work once it answered the present, so only then can the GPU report its end. */
HRESULT NativeDevice::SignalFrame(NativePublishRecord *record)
{
    AcquireSRWLockExclusive(&native_present_lock);
    assert(!record->waits_for_answer);
    if (!present_answered)
    {
        record->token = present_token;
        record->waits_for_answer = true;
        record->next_unanswered = unanswered;
        unanswered = record;
    }
    const bool waits = record->waits_for_answer;
    ReleaseSRWLockExclusive(&native_present_lock);
    return waits ? S_OK : EnqueueSetEvent(record->completion);
}

void NativeDevice::ForgetAnswer(NativePublishRecord *record)
{
    AcquireSRWLockExclusive(&native_present_lock);
    if (record->waits_for_answer)
    {
        NativePublishRecord **link = &unanswered;
        while (*link != record) link = &(*link)->next_unanswered;
        *link = record->next_unanswered;
        record->waits_for_answer = false;
    }
    ReleaseSRWLockExclusive(&native_present_lock);
}

/* Queue a retained frame whose GPU work was just flushed. The caller has
 * reset release, which marks the buffer busy until DWM lets it go. */
HRESULT NativeSwapChain::QueuePublish(const DWM_DX_SURFACE_EXCHANGE *exchange, const DWM_DCOMP_EXCHANGE *surface,
        HANDLE release, const RXGK_PRIMARY_FRAME *frame)
{
    assert(!exchange != !surface);
    InitOnceExecuteOnce(&native_publish_once, NativeInitPublishQueue, NULL, NULL);
    if (!native_publish_queue.usable) return E_OUTOFMEMORY;
    NativePublishRecord *record = NULL;
    EnterCriticalSection(&publish_lock);
    for (UINT i = 0; i < 16 && !record; ++i) if (!publish_records[i].busy) record = &publish_records[i];
    LeaveCriticalSection(&publish_lock);
    if (!record) return E_OUTOFMEMORY;
    if (!record->completion) record->completion = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!publishes_drained) publishes_drained = CreateEventW(NULL, TRUE, TRUE, NULL);
    if (!record->completion || !publishes_drained) return HRESULT_FROM_WIN32(GetLastError());
    HRESULT hr = device->SignalFrame(record);
    if (FAILED(hr)) return hr;
    record->next = NULL;
    record->swapchain = this;
    record->primary = frame ? *frame : RXGK_PRIMARY_FRAME{};
    record->count = present_count + 1;
    record->composition = surface != NULL;
    if (surface) record->surface = *surface;
    else record->exchange = *exchange;
    record->release = release;
    EnterCriticalSection(&publish_lock);
    record->busy = true;
    if (queued_publishes++ == 0) ResetEvent(publishes_drained);
    LeaveCriticalSection(&publish_lock);
    latency_queued = record->primary.Set.Count != 0;
    EnterCriticalSection(&native_publish_queue.lock);
    if (native_publish_queue.tail) native_publish_queue.tail->next = record;
    else native_publish_queue.head = record;
    native_publish_queue.tail = record;
    LeaveCriticalSection(&native_publish_queue.lock);
    SetEvent(native_publish_queue.wake);
    return S_OK;
}

NTSTATUS NativeSwapChain::SendPublication(DWM_DX_SURFACE_EXCHANGE *exchange, const RXGK_PRIMARY_FRAME *frame)
{
    assert(exchange->Action == DWM_DX_SURFACE_PUBLISH);
    assert(exchange->Dirty.Count <= DWM_MAX_DX_DIRTY_RECTS);
    if (send_lost) exchange->Dirty.Count = 0;
    exchange->UpdateId = publication.UpdateId;
    DWM_PRIMARY_PUBLICATION extended = {};
    if (frame && frame->Set.Count)
    {
        extended.Exchange = *exchange;
        extended.Exchange.Action = DWM_DX_SURFACE_PRIMARY;
        extended.Frame = *frame;
        exchange = &extended.Exchange;
    }
    NTSTATUS status = static_cast<NTSTATUS>(DwmKmDxSurface(reinterpret_cast<DWORD_PTR>(exchange)));
    send_lost = status < 0;
    if (send_lost) return status;
    EnterCriticalSection(&publish_lock);
    publication = *exchange;
    LeaveCriticalSection(&publish_lock);
    return status;
}

/* Runs on the publishing thread, which never takes the device lock. */
void NativeSwapChain::CompletePublish(NativePublishRecord *record)
{
    /* Device removal also sets the completion event. A frame whose GPU work
     * never retires is dropped rather than shown incomplete. */
    NTSTATUS status = STATUS_CANCELLED;
    bool completed = WaitForSingleObject(record->completion, 5000) == WAIT_OBJECT_0;
    if (completed && record->primary.Set.Count && !record->primary.Interval && ShowNewest(record))
        status = STATUS_SUCCESS;
    else if (completed)
    {
        if (display) WaitForSingleObject(display_idle, INFINITE);
        status = record->composition
                ? static_cast<NTSTATUS>(DwmKmDComposition(reinterpret_cast<DWORD_PTR>(&record->surface)))
                : SendPublication(&record->exchange, &record->primary);
        if (record->primary.Set.Count && status == DWM_PRIMARY_LATCHED)
            statistics.Latched(record->count, record->primary.Set.Device);
    }
    else if (!record->composition)
    {
        if (display) WaitForSingleObject(display_idle, INFINITE);
        send_lost = true;
    }
    bool published = status >= 0;
    if (!record->composition && !published && status != STATUS_CANCELLED) InterlockedExchange(&surface_reserved, 0);
    EnterCriticalSection(&publish_lock);
    assert(record->busy);
    assert(queued_publishes);
    device->ForgetAnswer(record);
    if (status == STATUS_CANCELLED)
    {
        /* The GPU can still set this event, which would end the wait for the record's next frame. */
        CloseHandle(record->completion);
        record->completion = NULL;
    }
    if (!published) SetEvent(record->release);
    else if (record->composition) dcomp_published = true;
    if (record->primary.Set.Count && latency_semaphore)
        ReleaseSemaphore(latency_semaphore, 1, NULL);
    record->busy = false;
    if (--queued_publishes == 0) SetEvent(publishes_drained);
    LeaveCriticalSection(&publish_lock);
}

/* Every reader of publication first lets the queued frames of this chain
 * reach DWM, so the publishing thread is its only concurrent writer. */
void NativeSwapChain::DrainPublishes()
{
    if (publishes_drained) WaitForSingleObject(publishes_drained, INFINITE);
    if (display) WaitForSingleObject(display_idle, INFINITE);
}

bool NativeSwapChain::StartDisplay()
{
    if (display) return true;
    if (!display_wake) display_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!display_idle) display_idle = CreateEventW(NULL, TRUE, TRUE, NULL);
    if (!display_stop) display_stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (display_wake && display_idle && display_stop) display = CreateThread(NULL, 0, DisplayMain, this, 0, NULL);
    return display != NULL;
}

void NativeSwapChain::StopDisplay()
{
    if (display)
    {
        SetEvent(display_stop);
        WaitForSingleObject(display, INFINITE);
        CloseHandle(display);
        display = NULL;
        assert(!newest_waiting);
    }
    HANDLE handles[] = {display_wake, display_idle, display_stop};
    for (UINT i = 0; i < ARRAYSIZE(handles); ++i) if (handles[i]) CloseHandle(handles[i]);
    display_wake = display_idle = display_stop = NULL;
}

/* Without a sync interval a complete frame waits for the display alone, and a newer one takes its place. */
bool NativeSwapChain::ShowNewest(const NativePublishRecord *record)
{
    assert(!record->composition);
    assert(record->exchange.Action == DWM_DX_SURFACE_PUBLISH);
    if (!StartDisplay()) return false;
    EnterCriticalSection(&publish_lock);
    HANDLE dropped = newest_waiting ? newest.release : NULL;
    assert(dropped != record->release);
    newest.exchange = record->exchange;
    newest.primary = record->primary;
    newest.count = record->count;
    newest.release = record->release;
    if (dropped) newest.exchange.Dirty.Count = 0;
    newest_waiting = true;
    ResetEvent(display_idle);
    LeaveCriticalSection(&publish_lock);
    SetEvent(display_wake);
    if (dropped) SetEvent(dropped);
    return true;
}

void NativeSwapChain::DisplayLoop()
{
    HANDLE wake[2] = {display_stop, display_wake};
    for (;;)
    {
        EnterCriticalSection(&publish_lock);
        bool waiting = newest_waiting;
        auto frame = newest;
        newest_waiting = false;
        if (!waiting) SetEvent(display_idle);
        LeaveCriticalSection(&publish_lock);
        if (!waiting)
        {
            if (WaitForMultipleObjects(2, wake, FALSE, INFINITE) != WAIT_OBJECT_0 + 1) return;
            continue;
        }
        NTSTATUS status = SendPublication(&frame.exchange, &frame.primary);
        if (status < 0)
        {
            InterlockedExchange(&surface_reserved, 0);
            SetEvent(frame.release);
        }
        else if (status == DWM_PRIMARY_LATCHED) statistics.Latched(frame.count, frame.primary.Set.Device);
    }
}

/* The release event of the buffer allocation currently behind texture. */
HANDLE NativeSwapChain::ReleaseEvent(NativeTexture2D *texture, D3DKMT_HANDLE *share)
{
    D3DKMT_HANDLE shared = 0;
    if (FAILED(device->get_resource_handles(device->runtime_device, texture->runtime_handle.handle,
            NULL, &shared)) || !shared)
        return NULL;
    if (share) *share = shared;
    UINT free_slot = 16;
    for (UINT i = 0; i < 16; ++i)
    {
        if (release_events[i] && release_shares[i] == shared) return release_events[i];
        if (!release_events[i] && free_slot == 16) free_slot = i;
    }
    if (free_slot == 16) return NULL;
    release_events[free_slot] = CreateEventW(NULL, TRUE, TRUE, NULL);
    if (!release_events[free_slot]) return NULL;
    release_shares[free_slot] = shared;
    return release_events[free_slot];
}

HANDLE NativeSwapChain::BusyEvent(NativeTexture2D *texture)
{
    D3DKMT_HANDLE share = 0;
    HANDLE event = ReleaseEvent(texture, &share);
    HANDLE scanout = ScanoutDone(share, NULL);
    if (event && WaitForSingleObject(event, 0) != WAIT_OBJECT_0) return event;
    return scanout && WaitForSingleObject(scanout, 0) != WAIT_OBJECT_0 ? scanout : NULL;
}

/* Makes the first buffer that is free the back buffer, or returns S_FALSE when none comes back in time.
 * Only Present may call this: later the application can have drawn into the back buffer already. */
HRESULT NativeSwapChain::TakeFreeBuffer(DWORD timeout)
{
    const UINT count = desc.BufferCount + spare;
    assert(count > 2);
    assert(count <= ARRAYSIZE(buffers));
    for (;;)
    {
        HANDLE busy[ARRAYSIZE(buffers)];
        UINT waiting = 0;
        for (UINT k = 0; k < count; ++k)
        {
            if (k == desc.BufferCount - 1) continue;
            if (HANDLE event = BusyEvent(buffers[k]))
            {
                busy[waiting++] = event;
                continue;
            }
            if (!k) return S_OK;
            DXGI_DDI_HRESOURCE pair_res[2] = {
                reinterpret_cast<DXGI_DDI_HRESOURCE>(buffers[0]->handle.pDrvPrivate),
                reinterpret_cast<DXGI_DDI_HRESOURCE>(buffers[k]->handle.pDrvPrivate)
            };
            HANDLE pair_rt[2] = { buffers[0]->runtime_handle.handle, buffers[k]->runtime_handle.handle };
            DXGI_DDI_ARG_ROTATE_RESOURCE_IDENTITIES swap_pair = {
                reinterpret_cast<DXGI_DDI_HDEVICE>(device->driver_device.pDrvPrivate), pair_res, 2 };
            HRESULT hr = device->dxgi_functions.pfnRotateResourceIdentities(&swap_pair);
            if (SUCCEEDED(hr)) hr = device->rotate_resources(device->runtime_device, pair_rt, 2);
            if (FAILED(hr)) device->removed.Set(DXGI_ERROR_DRIVER_INTERNAL_ERROR);
            return hr;
        }
        assert(waiting);
        if (!timeout || WaitForMultipleObjects(waiting, busy, FALSE, timeout) >= WAIT_OBJECT_0 + waiting) return S_FALSE;
    }
}

HRESULT NativeSwapChain::WaitForRelease(NativeTexture2D *texture)
{
    HANDLE event = ReleaseEvent(texture, NULL);
    if (!event) return S_OK;
    ULONGLONG start = NativeTraceNow();
    DWORD result = WaitForSingleObject(event, 5000);
    trace_consumed += NativeTraceNow() - start;
    if (result == WAIT_OBJECT_0) return S_OK;
    return result == WAIT_TIMEOUT ? DXGI_ERROR_WAS_STILL_DRAWING : HRESULT_FROM_WIN32(GetLastError());
}

bool NativeSwapChain::AllReleased(DWORD timeout)
{
    DWORD started = GetTickCount();
    for (UINT i = 0; i < 16; ++i)
    {
        if (!release_events[i]) continue;
        DWORD elapsed = GetTickCount() - started;
        if (WaitForSingleObject(release_events[i], elapsed < timeout ? timeout - elapsed : 0) != WAIT_OBJECT_0)
            return false;
    }
    return true;
}

void NativeSwapChain::CloseReleaseEvents()
{
    for (UINT i = 0; i < 16; ++i)
    {
        if (scanout_done[i]) CloseHandle(scanout_done[i]);
        scanout_done[i] = NULL;
        if (release_events[i]) CloseHandle(release_events[i]);
        release_events[i] = NULL;
        release_shares[i] = 0;
    }
}

HRESULT NativeSwapChain::RetirePublication()
{
    DrainPublishes();
    if (composition && dcomp_surface_token && dcomp_published)
    {
        DWM_DCOMP_EXCHANGE req = {};
        req.StructSize = sizeof(req);
        req.Op = DWM_DCOMP_OP_SURFACE_PUBLISH;
        req.SurfaceToken = dcomp_surface_token;
        req.Flags = DWM_DCOMP_SURFACE_CLEAR;
        DwmKmDComposition(reinterpret_cast<DWORD_PTR>(&req));
        dcomp_published = false;
        (void)AllReleased(5000);
        return S_OK;
    }
    send_lost = true;
    if (!publication.GlobalShare)
    {
        ReturnReservation();
        return S_OK;
    }
    DWM_DX_SURFACE_EXCHANGE exchange = publication;
    exchange.Action = DWM_DX_SURFACE_UNREGISTER;
    NTSTATUS status = static_cast<NTSTATUS>(DwmKmDxSurface(reinterpret_cast<DWORD_PTR>(&exchange)));
    /* A consumed tuple can already have been retired by window destruction
     * or resize. Never unregister a newer publication on that window. */
    HRESULT hr = PublicationToHresult(status);
    if (SUCCEEDED(hr))
    {
        ZeroMemory(&publication, sizeof(publication));
        InterlockedExchange(&surface_reserved, 0);
    }
    /* DWM releases the retained frames it still holds on its next frame. */
    if (SUCCEEDED(hr)) (void)AllReleased(5000);
    return hr;
}

HRESULT NativeSwapChain::ReserveSurface(const DWM_DX_SURFACE_EXCHANGE &exchange)
{
    if (InterlockedCompareExchange(&surface_reserved, 0, 0)) return S_OK;
    DWM_DX_SURFACE_EXCHANGE reserve = {};
    reserve.StructSize = sizeof(reserve);
    reserve.Action = DWM_DX_SURFACE_RESERVE;
    reserve.Window = exchange.Window;
    reserve.Flags = exchange.Flags;
    NTSTATUS status = static_cast<NTSTATUS>(DwmKmDxSurface(reinterpret_cast<DWORD_PTR>(&reserve)));
    if (status == STATUS_INSUFFICIENT_RESOURCES) return PublicationToHresult(status);
    if (status >= 0) InterlockedExchange(&surface_reserved, 1);
    return S_OK;
}

/* Nothing is published or queued, so the surface kept for the first frame goes back */
void NativeSwapChain::ReturnReservation()
{
    assert(!publication.GlobalShare && !queued_publishes);
    if (!InterlockedExchange(&surface_reserved, 0)) return;
    DWM_DX_SURFACE_EXCHANGE exchange = {};
    exchange.StructSize = sizeof(exchange);
    exchange.Action = DWM_DX_SURFACE_UNREGISTER;
    exchange.Window = reinterpret_cast<ULONG_PTR>(window);
    DwmKmDxSurface(reinterpret_cast<DWORD_PTR>(&exchange));
}

static RECT NativePresentDamage(const DXGI_SWAP_CHAIN_DESC1 &desc, const DXGI_PRESENT_PARAMETERS *parameters)
{
    RECT damage = {0, 0, static_cast<LONG>(desc.Width), static_cast<LONG>(desc.Height)};
    if (parameters && (parameters->DirtyRectsCount || parameters->pScrollRect))
    {
        SetRectEmpty(&damage);
        for (UINT i = 0; i < parameters->DirtyRectsCount; ++i)
            UnionRect(&damage, &damage, &parameters->pDirtyRects[i]);
        if (parameters->pScrollRect) UnionRect(&damage, &damage, parameters->pScrollRect);
    }
    return damage;
}

static DWM_DX_DIRTY NativePresentDirty(const DXGI_SWAP_CHAIN_DESC1 &desc, const DXGI_PRESENT_PARAMETERS *parameters)
{
    DWM_DX_DIRTY dirty = {};
    if ((desc.SwapEffect != DXGI_SWAP_EFFECT_SEQUENTIAL && desc.SwapEffect != DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL)
            || !parameters || !parameters->DirtyRectsCount)
        return dirty;
    for (UINT i = 0; i <= parameters->DirtyRectsCount; ++i)
    {
        const RECT *rect = i ? &parameters->pDirtyRects[i - 1] : parameters->pScrollRect;
        if (!rect || IsRectEmpty(rect)) continue;
        assert(rect->left >= 0 && rect->top >= 0);
        assert(static_cast<UINT>(rect->right) <= desc.Width);
        assert(static_cast<UINT>(rect->bottom) <= desc.Height);
        DwmDxDirtyAdd(&dirty, reinterpret_cast<const RECTL *>(rect));
    }
    return dirty;
}

static bool NativeSubtractRect(RECT *pieces, UINT &count, const RECT &cut)
{
    RECT kept[64];
    UINT total = 0;
    for (UINT i = 0; i < count; ++i)
    {
        const RECT &piece = pieces[i];
        RECT overlap;
        if (!IntersectRect(&overlap, &piece, &cut))
        {
            if (total == ARRAYSIZE(kept)) return false;
            kept[total++] = piece;
            continue;
        }
        RECT parts[4] = {{piece.left, piece.top, piece.right, overlap.top},
                         {piece.left, overlap.bottom, piece.right, piece.bottom},
                         {piece.left, overlap.top, overlap.left, overlap.bottom},
                         {overlap.right, overlap.top, piece.right, overlap.bottom}};
        for (UINT j = 0; j < ARRAYSIZE(parts); ++j)
        {
            if (IsRectEmpty(&parts[j])) continue;
            if (total == ARRAYSIZE(kept)) return false;
            kept[total++] = parts[j];
        }
    }
    memcpy(pieces, kept, total * sizeof(*kept));
    count = total;
    return true;
}

/* Whether the application drew all of the scrolled area itself, so that the scroll only tells where it came from */
static bool NativeScrollDrawn(const DXGI_PRESENT_PARAMETERS *parameters)
{
    RECT pieces[64] = {*parameters->pScrollRect};
    UINT count = 1;

    assert(parameters->pScrollRect);
    for (UINT i = 0; i < parameters->DirtyRectsCount; ++i)
        if (!NativeSubtractRect(pieces, count, parameters->pDirtyRects[i])) return false;
    return !count;
}

/* What the application drew, kept while the previous frame is copied over all of it. */
HRESULT NativeSwapChain::SaveBackBuffer(NativeTexture2D **saved)
{
    D3D11_TEXTURE2D_DESC saved_desc = buffers[0]->desc;
    ID3D11Texture2D *created = NULL;
    saved_desc.MiscFlags = 0;
    HRESULT hr = device->CreateTexture(&saved_desc, NULL, &created);
    if (FAILED(hr)) return hr;
    *saved = static_cast<NativeTexture2D *>(created);
    device->BeginCall();
    device->context->CopyResource(created, buffers[0]);
    return device->operation_error;
}

void NativeSwapChain::RestoreDirtyRects(NativeTexture2D *saved, const DXGI_PRESENT_PARAMETERS *parameters)
{
    for (UINT i = 0; i < parameters->DirtyRectsCount;)
    {
        RECT dirty = parameters->pDirtyRects[i];
        /* A neighbour in the same row joins the copy, so a present of single pixels stays affordable. */
        for (++i; i < parameters->DirtyRectsCount; ++i)
        {
            const RECT &next = parameters->pDirtyRects[i];
            if (next.top != dirty.top || next.bottom != dirty.bottom || next.left != dirty.right) break;
            dirty.right = next.right;
        }
        D3D11_BOX box = {static_cast<UINT>(dirty.left), static_cast<UINT>(dirty.top), 0,
                        static_cast<UINT>(dirty.right), static_cast<UINT>(dirty.bottom), 1};
        for (UINT eye = 0; eye < (desc.Stereo ? 2u : 1u); ++eye)
            device->context->CopySubresourceRegion(buffers[0], eye, dirty.left, dirty.top, 0, saved, eye, &box);
    }
}

HRESULT NativeSwapChain::CarryForward(const DXGI_PRESENT_PARAMETERS *parameters)
{
    UINT count = desc.BufferCount;
    RECT full = {0, 0, static_cast<LONG>(desc.Width), static_cast<LONG>(desc.Height)};
    RECT damage = NativePresentDamage(desc, parameters);
    if ((desc.SwapEffect != DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL && desc.SwapEffect != DXGI_SWAP_EFFECT_FLIP_DISCARD)
            || count < 2 || !back_presents || EqualRect(&damage, &full))
        return S_OK;
    RECT stale = {};
    if (back_presents < count) stale = full;
    for (UINT past = back_presents - (count - 1); back_presents >= count && past < back_presents; ++past)
        UnionRect(&stale, &stale, &back_damage[past % ARRAYSIZE(back_damage)]);
    if (IsRectEmpty(&stale)) return S_OK;
    RECT pieces[64] = {stale};
    UINT pieces_count = 1;
    bool exact = true;
    for (UINT i = 0; exact && i < parameters->DirtyRectsCount; ++i)
        exact = NativeSubtractRect(pieces, pieces_count, parameters->pDirtyRects[i]);
    NativeTexture2D *saved = NULL;
    if (!exact)
    {
        pieces[0] = stale;
        pieces_count = 1;
        HRESULT hr = SaveBackBuffer(&saved);
        if (FAILED(hr))
        {
            if (saved) saved->Release();
            return hr;
        }
    }
    device->BeginCall();
    for (UINT i = 0; i < pieces_count; ++i)
    {
        D3D11_BOX box = {static_cast<UINT>(pieces[i].left), static_cast<UINT>(pieces[i].top), 0,
                        static_cast<UINT>(pieces[i].right), static_cast<UINT>(pieces[i].bottom), 1};
        for (UINT eye = 0; eye < (desc.Stereo ? 2u : 1u); ++eye)
            device->context->CopySubresourceRegion(buffers[0], eye, pieces[i].left, pieces[i].top, 0,
                                                   buffers[count - 1], eye, &box);
    }
    if (saved)
    {
        RestoreDirtyRects(saved, parameters);
        saved->Release();
    }
    return device->operation_error;
}

HRESULT NativeSwapChain::Scroll(const DXGI_PRESENT_PARAMETERS *parameters)
{
    UINT count = desc.BufferCount;
    if (!parameters || !parameters->pScrollRect || !parameters->pScrollOffset || count < 2 || !back_presents) return S_OK;
    RECT pieces[64] = {*parameters->pScrollRect};
    UINT pieces_count = 1;
    bool exact = true;
    for (UINT i = 0; exact && i < parameters->DirtyRectsCount; ++i)
        exact = NativeSubtractRect(pieces, pieces_count, parameters->pDirtyRects[i]);
    NativeTexture2D *saved = NULL;
    if (!exact)
    {
        pieces[0] = *parameters->pScrollRect;
        pieces_count = 1;
        HRESULT hr = SaveBackBuffer(&saved);
        if (FAILED(hr))
        {
            if (saved) saved->Release();
            return hr;
        }
    }
    device->BeginCall();
    for (UINT i = 0; i < pieces_count; ++i)
    {
        RECT source = pieces[i];
        OffsetRect(&source, -parameters->pScrollOffset->x, -parameters->pScrollOffset->y);
        D3D11_BOX box = {static_cast<UINT>(source.left), static_cast<UINT>(source.top), 0,
                        static_cast<UINT>(source.right), static_cast<UINT>(source.bottom), 1};
        for (UINT eye = 0; eye < (desc.Stereo ? 2u : 1u); ++eye)
            device->context->CopySubresourceRegion(buffers[0], eye, pieces[i].left, pieces[i].top, 0,
                                                   buffers[count - 1], eye, &box);
    }
    if (saved)
    {
        RestoreDirtyRects(saved, parameters);
        saved->Release();
    }
    return device->operation_error;
}

/* Copy the back buffer into a transport DWM has released. That transport
 * holds an older frame, so the damage of every present since is copied. */
HRESULT NativeSwapChain::FillTransport(UINT flags, const DXGI_PRESENT_PARAMETERS *parameters)
{
    UINT frame = transport_fills + 1, index = NATIVE_TRANSPORTS;
    for (UINT i = 0; i < NATIVE_TRANSPORTS; ++i)
    {
        if (transports[i] == transport || !Released(transports[i])) continue;
        if (index == NATIVE_TRANSPORTS || transport_frame[i] > transport_frame[index]) index = i;
    }
    if (index == NATIVE_TRANSPORTS)
    {
        if (flags & DXGI_PRESENT_DO_NOT_WAIT) return DXGI_ERROR_WAS_STILL_DRAWING;
        HANDLE events[NATIVE_TRANSPORTS];
        UINT candidates[NATIVE_TRANSPORTS], count = 0;
        for (UINT i = 0; i < NATIVE_TRANSPORTS; ++i)
        {
            if (transports[i] == transport) continue;
            events[count] = ReleaseEvent(transports[i], NULL);
            if (!events[count]) return E_OUTOFMEMORY;
            candidates[count++] = i;
        }
        ULONGLONG start = NativeTraceNow();
        DWORD result = WaitForMultipleObjects(count, events, FALSE, 5000);
        trace_consumed += NativeTraceNow() - start;
        if (result >= WAIT_OBJECT_0 + count)
            return result == WAIT_TIMEOUT ? DXGI_ERROR_WAS_STILL_DRAWING : HRESULT_FROM_WIN32(GetLastError());
        index = candidates[result - WAIT_OBJECT_0];
    }
    RECT full = {0, 0, static_cast<LONG>(desc.Width), static_cast<LONG>(desc.Height)};
    RECT &damage = frame_damage[frame % ARRAYSIZE(frame_damage)];
    damage = NativePresentDamage(desc, parameters);
    UINT held = transport_frame[index];
    RECT older = {};
    if (!held || frame - held > ARRAYSIZE(frame_damage)) older = full;
    for (UINT past = held + 1; past < frame && !EqualRect(&older, &full); ++past)
        UnionRect(&older, &older, &frame_damage[past % ARRAYSIZE(frame_damage)]);
    NativeTexture2D *target = transports[index];
    NativeTexture2D *source = buffers[0];
    device->BeginCall();
    if (resolved)
    {
        device->context->ResolveSubresource(resolved, 0, buffers[0], 0, desc.Format);
        source = resolved;
    }
    /* A blt chain leaves everything outside its dirty rectangles on screen */
    const bool partial = desc.SwapEffect == DXGI_SWAP_EFFECT_SEQUENTIAL && transport && parameters && parameters->DirtyRectsCount;
    const bool convert = NativeFormatFamily(publish_format) != NativeFormatFamily(desc.Format);
    NativeTexture2D *converted = NULL;
    if (convert)
    {
        if (!device->dxgi_functions.pfnBlt) return DXGI_ERROR_UNSUPPORTED;
        if (partial)
        {
            ID3D11Texture2D *created = NULL;
            D3D11_TEXTURE2D_DESC converted_desc = target->desc;
            converted_desc.MiscFlags = 0;
            HRESULT hr = device->CreateTexture(&converted_desc, NULL, &created);
            if (FAILED(hr)) return hr;
            converted = static_cast<NativeTexture2D *>(created);
        }
        DXGI_DDI_ARG_BLT blt = {};
        blt.hDevice = reinterpret_cast<DXGI_DDI_HDEVICE>(device->driver_device.pDrvPrivate);
        blt.hDstResource = reinterpret_cast<DXGI_DDI_HRESOURCE>((converted ? converted : target)->handle.pDrvPrivate);
        blt.DstRight = desc.Width;
        blt.DstBottom = desc.Height;
        blt.hSrcResource = reinterpret_cast<DXGI_DDI_HRESOURCE>(source->handle.pDrvPrivate);
        blt.Flags.Convert = 1;
        blt.Rotate = DXGI_DDI_MODE_ROTATION_IDENTITY;
        HRESULT hr = device->dxgi_functions.pfnBlt(&blt);
        if (FAILED(hr))
        {
            if (converted) converted->Release();
            return hr;
        }
        if (converted) source = converted;
    }
    if (!convert || partial)
    {
        if (!partial && (EqualRect(&older, &full) || EqualRect(&damage, &full)))
        {
            /* A stereo frame shows its left eye on a mono desktop. */
            if (source->desc.ArraySize > 1) device->context->CopySubresourceRegion(target, 0, 0, 0, 0, source, 0, NULL);
            else device->context->CopyResource(target, source);
        }
        else
        {
            const RECT *rects = parameters->pDirtyRects;
            for (UINT i = 0; i <= parameters->DirtyRectsCount; ++i)
            {
                const RECT &r = i ? rects[i - 1] : older;
                if (IsRectEmpty(&r)) continue;
                D3D11_BOX box = {static_cast<UINT>(r.left), static_cast<UINT>(r.top), 0,
                                static_cast<UINT>(r.right), static_cast<UINT>(r.bottom), 1};
                device->context->CopySubresourceRegion(target, 0, r.left, r.top, 0, partial && !i ? transport : source, 0, &box);
            }
        }
    }
    if (converted) converted->Release();
    if (FAILED(device->operation_error)) return device->operation_error;
    transport_fills = frame;
    transport_frame[index] = frame;
    transport = target;
    return S_OK;
}

static void NativeWaitVBlanks(HWND window, UINT count)
{
    MONITORINFOEXW info = {};
    info.cbSize = sizeof(info);
    HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY);
    if (!monitor || !GetMonitorInfoW(monitor, reinterpret_cast<MONITORINFO *>(&info))) return;
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME open = {};
    lstrcpynW(open.DeviceName, info.szDevice, ARRAYSIZE(open.DeviceName));
    if (D3DKMTOpenAdapterFromGdiDisplayName(&open) < 0) return;
    D3DKMT_WAITFORVERTICALBLANKEVENT wait = {};
    wait.hAdapter = open.hAdapter;
    wait.VidPnSourceId = open.VidPnSourceId;
    for (UINT i = 0; i < count; ++i)
        if (D3DKMTWaitForVerticalBlankEvent(&wait) < 0) break;
    D3DKMT_CLOSEADAPTER close = {};
    close.hAdapter = open.hAdapter;
    D3DKMTCloseAdapter(&close);
}

bool NativeSwapChain::ForeignAdapter()
{
    if (foreign_known) return foreign;
    foreign_known = true;
    foreign = false;
    if (primary || composition || !window || (GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP)) return false;
    DXGI_ADAPTER_DESC adapter_desc;
    MONITORINFOEXW info = {};
    info.cbSize = sizeof(info);
    HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY);
    if (FAILED(device->adapter->GetDesc(&adapter_desc)) || !monitor || !GetMonitorInfoW(monitor, reinterpret_cast<MONITORINFO *>(&info))) return false;
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME open = {};
    lstrcpynW(open.DeviceName, info.szDevice, ARRAYSIZE(open.DeviceName));
    if (D3DKMTOpenAdapterFromGdiDisplayName(&open) < 0) return false;
    D3DKMT_ADAPTERTYPE display_type = {};
    D3DKMT_QUERYADAPTERINFO query = {};
    query.hAdapter = open.hAdapter;
    query.Type = KMTQAITYPE_ADAPTERTYPE;
    query.pPrivateDriverData = &display_type;
    query.PrivateDriverDataSize = sizeof(display_type);
    bool display_renders = D3DKMTQueryAdapterInfo(&query) >= 0 && display_type.RenderSupported != 0;
    D3DKMT_CLOSEADAPTER close = {};
    close.hAdapter = open.hAdapter;
    D3DKMTCloseAdapter(&close);
    if (open.AdapterLuid.LowPart == adapter_desc.AdapterLuid.LowPart
            && open.AdapterLuid.HighPart == adapter_desc.AdapterLuid.HighPart)
        return false;
    if (!display_renders && factory)
    {
        IDXGIAdapter *first_adapter = NULL;
        DXGI_ADAPTER_DESC first_desc = {};
        if (SUCCEEDED(factory->EnumAdapters(0, &first_adapter)))
        {
            bool same = SUCCEEDED(first_adapter->GetDesc(&first_desc))
                    && first_desc.AdapterLuid.LowPart == adapter_desc.AdapterLuid.LowPart
                    && first_desc.AdapterLuid.HighPart == adapter_desc.AdapterLuid.HighPart;
            first_adapter->Release();
            if (same)
                return false;
        }
    }
    foreign = true;
    return foreign;
}

HRESULT NativeSwapChain::CopyForeign(NativeTexture2D *target, NativeTexture2D *region)
{
    bool convert = NativeFormatFamily(target->desc.Format) != NativeFormatFamily(region->desc.Format);
    bool stretch = target->desc.Width != region->desc.Width || target->desc.Height != region->desc.Height;
    if (!convert && !stretch)
    {
        device->context->CopyResource(target, region);
        return S_OK;
    }
    if (!device->dxgi_functions.pfnBlt) return DXGI_ERROR_UNSUPPORTED;
    DXGI_DDI_ARG_BLT blt = {};
    blt.hDevice = reinterpret_cast<DXGI_DDI_HDEVICE>(device->driver_device.pDrvPrivate);
    blt.hDstResource = reinterpret_cast<DXGI_DDI_HRESOURCE>(target->handle.pDrvPrivate);
    blt.DstRight = target->desc.Width;
    blt.DstBottom = target->desc.Height;
    blt.hSrcResource = reinterpret_cast<DXGI_DDI_HRESOURCE>(region->handle.pDrvPrivate);
    blt.Flags.Convert = convert;
    blt.Flags.Stretch = stretch;
    blt.Rotate = DXGI_DDI_MODE_ROTATION_IDENTITY;
    return device->dxgi_functions.pfnBlt(&blt);
}

HRESULT NativeSwapChain::EnsureWindowTexture(NativeTexture2D **texture, UINT width, UINT height, bool staging)
{
    if (*texture && (*texture)->desc.Width == width && (*texture)->desc.Height == height) return S_OK;
    if (*texture) (*texture)->Drop();
    *texture = NULL;
    D3D11_TEXTURE2D_DESC texture_desc = {};
    texture_desc.Width = width;
    texture_desc.Height = height;
    texture_desc.MipLevels = texture_desc.ArraySize = 1;
    texture_desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    texture_desc.SampleDesc.Count = 1;
    texture_desc.Usage = staging ? D3D11_USAGE_STAGING : D3D11_USAGE_DEFAULT;
    texture_desc.BindFlags = staging ? 0 : D3D11_BIND_RENDER_TARGET;
    texture_desc.CPUAccessFlags = staging ? D3D11_CPU_ACCESS_READ : 0;
    ID3D11Texture2D *created = NULL;
    HRESULT hr = device->CreateTexture(&texture_desc, NULL, &created, !staging);
    if (FAILED(hr)) return hr;
    *texture = static_cast<NativeTexture2D *>(created);
    (*texture)->Retain();
    created->Release();
    return S_OK;
}

/* GDI draws into a window whose frames are presented: the next frame belongs into the same picture */
bool NativeSwapChain::BeginDirect()
{
    if (composition || DxgiIsFlipEffect(desc.SwapEffect) || !GetPropW(window, DWM_PROP_DIRECT_PRESENT)) return false;
    DrainPublishes();
    DWM_DX_SURFACE_EXCHANGE exchange = {};
    exchange.StructSize = sizeof(exchange);
    exchange.Action = DWM_DX_SURFACE_DIRECT;
    exchange.Window = reinterpret_cast<ULONG_PTR>(window);
    return static_cast<NTSTATUS>(DwmKmDxSurface(reinterpret_cast<DWORD_PTR>(&exchange))) >= 0;
}

HRESULT NativeSwapChain::WriteWindow(NativeTexture2D *region)
{
    RECT client;
    if (!GetClientRect(window, &client) || client.right <= 0 || client.bottom <= 0) return S_OK;
    UINT width = static_cast<UINT>(client.right), height = static_cast<UINT>(client.bottom);
    HRESULT hr = EnsureWindowTexture(&window_target, width, height, false);
    if (SUCCEEDED(hr)) hr = EnsureWindowTexture(&window_staging, width, height, true);
    if (SUCCEEDED(hr)) hr = CopyForeign(window_target, region);
    if (SUCCEEDED(hr) && FAILED(device->operation_error)) hr = device->operation_error;
    if (FAILED(hr)) return hr;
    device->context->CopyResource(window_staging, window_target);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    hr = device->context->Map(window_staging, 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) return hr;
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = static_cast<LONG>(mapped.RowPitch / sizeof(UINT32));
    info.bmiHeader.biHeight = -static_cast<LONG>(height);
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    DWORD style = GetWindowLongW(window, GWL_STYLE);
    HDC dc = GetDCEx(window, NULL, DCX_CACHE | (style & WS_CLIPCHILDREN ? DCX_CLIPCHILDREN : 0)
            | (style & WS_CLIPSIBLINGS ? DCX_CLIPSIBLINGS : 0));
    if (!dc || !SetDIBitsToDevice(dc, 0, 0, width, height, 0, 0, 0, height, mapped.pData, &info, DIB_RGB_COLORS))
        hr = E_FAIL;
    if (dc) ReleaseDC(window, dc);
    device->context->Unmap(window_staging, 0);
    return hr;
}

HRESULT NativeSwapChain::PublishForeign(NativeTexture2D *texture)
{
    typedef HRESULT (WINAPI *GetSurface)(HWND, LUID, HMONITOR, DWORD, UINT *, HANDLE *, ULONGLONG *);
    typedef HRESULT (WINAPI *UpdateSurface)(HWND, ULONGLONG, DWORD, HMONITOR, const RECT *);
    static GetSurface get_surface;
    static UpdateSurface update_surface;
    if (!get_surface || !update_surface)
    {
        HMODULE dwmapi = LoadLibraryW(L"dwmapi.dll");
        if (!dwmapi) return HRESULT_FROM_WIN32(GetLastError());
        get_surface = reinterpret_cast<GetSurface>(GetProcAddress(dwmapi, reinterpret_cast<LPCSTR>(static_cast<ULONG_PTR>(100))));
        update_surface = reinterpret_cast<UpdateSurface>(GetProcAddress(dwmapi, reinterpret_cast<LPCSTR>(static_cast<ULONG_PTR>(101))));
        if (!get_surface || !update_surface) return DXGI_ERROR_UNSUPPORTED;
    }
    if (IsIconic(window)) return S_OK;
    UINT format = 0;
    HANDLE shared = NULL;
    ULONGLONG update = 0;
    HRESULT hr = get_surface(window, device->adapter_luid, NULL, 0, &format, &shared, &update);
    /* FIXME: DWM composes only visible windows of the presenting process; it drops frames for the others */
    if (hr == S_FALSE || hr == E_ACCESSDENIED || hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND)
            || hr == HRESULT_FROM_WIN32(ERROR_NOT_READY)) return S_OK;
    bool window_write = hr == HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    if (FAILED(hr) && !window_write) return hr;
    D3DKMT_HANDLE share = static_cast<D3DKMT_HANDLE>(reinterpret_cast<ULONG_PTR>(shared));
    if (window_write) hr = S_OK;
    else if (!foreign_target || share != foreign_share)
    {
        if (foreign_target) foreign_target->Drop();
        foreign_target = NULL;
        foreign_share = 0;
        ID3D11Texture2D *opened = NULL;
        hr = device->OpenSharedResource(shared, __uuidof(ID3D11Texture2D), reinterpret_cast<void **>(&opened));
        if (SUCCEEDED(hr))
        {
            foreign_target = static_cast<NativeTexture2D *>(opened);
            foreign_target->Retain();
            opened->Release();
            foreign_share = share;
        }
        else
        {
            (void)update_surface(window, update, DWM_DX_UPDATE_CANCEL, NULL, NULL);
            window_write = true;
            hr = S_OK;
        }
    }
    NativeTexture2D *region = texture;
    if (SUCCEEDED(hr))
        hr = CropSource(texture, &region);
    /* The render adapter cannot make the compositor's window surface: draw the frame into the window instead */
    if (window_write) return SUCCEEDED(hr) ? WriteWindow(region) : hr;
    RECT rect = {};
    if (SUCCEEDED(hr))
    {
        rect.right = foreign_target->desc.Width;
        rect.bottom = foreign_target->desc.Height;
        hr = CopyForeign(foreign_target, region);
        if (SUCCEEDED(hr) && FAILED(device->operation_error)) hr = device->operation_error;
        if (SUCCEEDED(hr)) device->context->Flush();
    }
    HRESULT update_hr = update_surface(window, update, FAILED(hr) ? DWM_DX_UPDATE_CANCEL : 0, NULL, FAILED(hr) ? NULL : &rect);
    return FAILED(hr) ? hr : update_hr;
}

HRESULT NativeSwapChain::Publish(NativeTexture2D *texture, const DWM_DX_DIRTY &dirty, D3DKMT_HANDLE context, UINT interval)
{
    DXGI_FORMAT format = texture->desc.Format;
    if (format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) format = DXGI_FORMAT_B8G8R8A8_UNORM;
    else if (format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) format = DXGI_FORMAT_R8G8B8A8_UNORM;
    if (!NativeFlipPlaneFormat(format))
        return DXGI_ERROR_UNSUPPORTED;
    DWM_DX_SURFACE_EXCHANGE exchange = {};
    exchange.StructSize = sizeof(exchange);
    exchange.Action = DWM_DX_SURFACE_PUBLISH;
    exchange.Window = reinterpret_cast<ULONG_PTR>(window);
    exchange.AdapterLuid = device->adapter_luid;
    D3DKMT_HANDLE shared = 0;
    HANDLE release = ReleaseEvent(texture, &shared);
    if (!release) return E_OUTOFMEMORY;
    exchange.GlobalShare = shared;
    exchange.Info.Magic = DWM_DX_SURFACE_INFO_MAGIC;
    exchange.Info.Version = DWM_DX_SURFACE_INFO_VERSION_GPU;
    exchange.Info.Width = desc.Width;
    exchange.Info.Height = desc.Height;
    exchange.Info.Format = format;
    exchange.Flags = DWM_DX_PUBLISH_RETAINED;
    if (DxgiIsFlipEffect(desc.SwapEffect)) exchange.Flags |= DWM_DX_PUBLISH_FLIP;
    if (desc.AlphaMode == DXGI_ALPHA_MODE_PREMULTIPLIED)
        exchange.Flags |= DWM_DX_PUBLISH_PREMULTIPLIED;
    if (composition)
    {
        return PublishDComp(texture);
    }
    /* FIXME: a zero-size source region presents the whole buffer; Windows 11 does not show the new frame */
    else if (source_width && source_height && (source_width < desc.Width || source_height < desc.Height))
    {
        exchange.Flags |= DWM_DX_PUBLISH_SOURCE_REGION;
        exchange.SourceWidth = source_width;
        exchange.SourceHeight = source_height;
    }
    if (desc.Scaling == DXGI_SCALING_NONE) exchange.Flags |= DWM_DX_PUBLISH_UNSCALED;
    exchange.Rotation = rotation;
    /* The transport of a linear chain already holds sRGB pixels */
    if (desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT && DwmDxColorSpaceSupported(desc.Format, color_space))
        exchange.ColorSpace = color_space;
    exchange.ReadyEvent = reinterpret_cast<ULONG_PTR>(release);
    exchange.Dirty = dirty;
    exchange.UpdateRect.right = desc.Width;
    exchange.UpdateRect.bottom = desc.Height;
    ResetEvent(release);
    ULONGLONG trace_start = NativeTraceNow();
    HRESULT hr;
    if (device->software_render)
    {
        const NTSTATUS status = SendPublication(&exchange);
        if (status < 0) SetEvent(release);
        hr = PublicationToHresult(status);
    }
    else
    {
        RXGK_PRIMARY_FRAME frame = {};
        /* TODO: show the newest frame of a chain that does not allow tearing directly */
        HANDLE event = interval || spare ? ScanoutDone(shared, &frame.Slot) : NULL;
        if (event)
        {
            frame.Set = primaries;
            frame.Context = context;
            frame.Interval = interval;
            frame.Released = reinterpret_cast<ULONG_PTR>(event);
        }
        hr = ReserveSurface(exchange);
        if (SUCCEEDED(hr)) hr = QueuePublish(&exchange, NULL, release, &frame);
        if (FAILED(hr))
        {
            DrainPublishes();
            if (!publication.GlobalShare) ReturnReservation();
        }
    }
    trace_submit += NativeTraceNow() - trace_start;
    if (FAILED(hr)) SetEvent(release);
    return hr;
}

HRESULT STDMETHODCALLTYPE NativeSwapChain::PresentWithOverlays(UINT interval, UINT flags,
        const DXGI_PRESENT_PARAMETERS *parameters, UINT count, const DWM_OVERLAY_PLANE *planes)
{
    if (!primary || !count || count > DWM_MAX_OVERLAY_PLANES || !planes
            || (flags & (DXGI_PRESENT_TEST | DXGI_PRESENT_DO_NOT_SEQUENCE)))
        return DXGI_ERROR_INVALID_CALL;
    NativeLock guard(device);
    if (!device->get_single_allocation || cross_adapter_primary) return DXGI_ERROR_UNSUPPORTED;
    for (UINT i = 0; i < count; ++i)
    {
        const DWM_OVERLAY_PLANE &plane = planes[i];
        NativeTexture2D *texture = static_cast<NativeTexture2D *>(plane.Texture);
        D3DKMT_HANDLE allocation = 0;
        if (!texture || texture->device != device
                || plane.Source.right - plane.Source.left != plane.Destination.right - plane.Destination.left
                || plane.Source.bottom - plane.Source.top != plane.Destination.bottom - plane.Destination.top
                || FAILED(device->get_single_allocation(device->runtime_device,
                        texture->runtime_handle.handle, &allocation)) || !allocation)
            return DXGI_ERROR_INVALID_CALL;
        D3DKMT_MULTIPLANE_OVERLAY &overlay = overlays[i];
        ZeroMemory(&overlay, sizeof(overlay));
        overlay.LayerIndex = i + 1;
        overlay.Enabled = TRUE;
        overlay.hAllocation = allocation;
        overlay.PlaneAttributes.SrcRect = plane.Source;
        overlay.PlaneAttributes.DstRect = plane.Destination;
        overlay.PlaneAttributes.ClipRect = plane.Destination;
        overlay.PlaneAttributes.Rotation = D3DDDI_ROTATION_IDENTITY;
    }
    overlay_count = count;
    HRESULT hr = Present1(interval, flags, parameters);
    overlay_count = 0;
    return hr;
}

/* Windows 11 with WARP holds each Present for two seconds once the driver stopped answering. */
#define NATIVE_PRESENT_ANSWER_LIMIT 2000

struct NativePresentContext
{
    NativeSwapChain *swapchain;
    UINT interval;
    UINT flags;
    const DXGI_PRESENT_PARAMETERS *parameters;
    D3DKMT_HANDLE source_allocation;
    bool submitted;
    bool composed;
    HRESULT result;
    D3DKMT_HANDLE kernel_context;
    DWORD thread;
    bool answered;
    bool completed;
    DXGIDDICB_PRESENT answer;
};

static void *NativeBeginPresent(NativeDevice *device, NativePresentContext *context)
{
    AcquireSRWLockExclusive(&native_present_lock);
    assert(!device->pending_present);
    if (!++device->present_token) ++device->present_token;
    device->present_answered = false;
    context->thread = GetCurrentThreadId();
    device->pending_present = context;
    void *token = reinterpret_cast<void *>(device->present_token);
    ReleaseSRWLockExclusive(&native_present_lock);
    return token;
}

static bool NativeEndPresent(NativeDevice *device, DWORD limit)
{
    AcquireSRWLockExclusive(&native_present_lock);
    NativePresentContext *context = device->pending_present;
    assert(context);
    const ULONGLONG start = GetTickCount64();
    ULONGLONG elapsed = 0;
    while (!context->answered && elapsed < limit)
    {
        SleepConditionVariableSRW(&native_present_answered, &native_present_lock, static_cast<DWORD>(limit - elapsed), 0);
        elapsed = GetTickCount64() - start;
    }
    device->pending_present = NULL;
    context->kernel_context = device->present_context;
    const bool answered = context->answered;
    ReleaseSRWLockExclusive(&native_present_lock);
    return answered;
}

static HRESULT NativeDriverPresent(NativeDevice *device, const DXGI_DDI_ARG_PRESENT *args)
{
    if (device->dxgi_functions.pfnPresent) return device->dxgi_functions.pfnPresent(const_cast<DXGI_DDI_ARG_PRESENT *>(args));
    DXGI_DDI_ARG_PRESENTSURFACE surface = {args->hSurfaceToPresent, args->SrcSubResourceIndex};
    DXGI_DDI_ARG_PRESENT1 present = {};
    present.hDevice = args->hDevice;
    present.phSurfacesToPresent = &surface;
    present.SurfacesToPresent = 1;
    present.hDstResource = args->hDstResource;
    present.DstSubResourceIndex = args->DstSubResourceIndex;
    present.pDXGIContext = args->pDXGIContext;
    present.Flags = args->Flags;
    present.FlipInterval = args->FlipInterval;
    return device->wddm20_dxgi.pfnPresent1(&present);
}

static HRESULT NativeCompletePresent(NativePresentContext *context, const DXGIDDICB_PRESENT *callback)
{
    NativeSwapChain *swapchain = context->swapchain;
    NativeDevice *device = swapchain->device;
    if (swapchain->exclusive)
    {
        if (callback->hSrcAllocation != context->source_allocation || callback->hDstAllocation || context->submitted)
            return context->result = E_INVALIDARG;
        D3DKMT_PRESENT flip = {};
        flip.hDevice = device->km_device;
        flip.hContext = callback->hContext ? static_cast<D3DKMT_HANDLE>(reinterpret_cast<ULONG_PTR>(callback->hContext)) : 0;
        flip.hWindow = swapchain->window;
        flip.VidPnSourceId = swapchain->scanout_source;
        flip.hSource = callback->hSrcAllocation;
        flip.Flags.Flip = 1;
        flip.Flags.RestrictVidPnSource = 1;
        flip.Flags.FlipDoNotWait = !!(context->flags & DXGI_PRESENT_DO_NOT_WAIT);
        flip.Flags.FlipRestart = !!(context->flags & DXGI_PRESENT_RESTART);
        flip.FlipInterval = static_cast<D3DDDI_FLIPINTERVAL_TYPE>(context->interval);
        flip.PresentCount = swapchain->present_count + 1;
        flip.Flags.PresentCountValid = 1;
        flip.BroadcastContextCount = callback->BroadcastContextCount;
        for (UINT i = 0; i < callback->BroadcastContextCount; ++i)
            flip.BroadcastContext[i] = static_cast<D3DKMT_HANDLE>(reinterpret_cast<ULONG_PTR>(callback->BroadcastContext[i]));
        NTSTATUS status = D3DKMTPresent(&flip);
        context->submitted = status == STATUS_SUCCESS;
        context->result = status == STATUS_GRAPHICS_PRESENT_OCCLUDED ? DXGI_STATUS_OCCLUDED
                : status == STATUS_DEVICE_BUSY ? DXGI_ERROR_WAS_STILL_DRAWING : StatusToHresult(status);
        return context->result == DXGI_STATUS_OCCLUDED ? S_OK : context->result;
    }
    if (!swapchain->primary)
    {
        /* This runtime publishes a shared client texture to DWM after the UMD
         * returns and the producing GPU EVENT completes. A destination-free
         * KMT Blt would be a second, unresolved presentation of that frame.
         * Only the exact owned source can use this composition transport. */
        if (!context->source_allocation || callback->hSrcAllocation != context->source_allocation ||
            callback->hDstAllocation || callback->BroadcastContextCount || context->composed)
            context->result = E_INVALIDARG;
        else
        {
            context->composed = true;
            context->result = S_OK;
        }
        return context->result;
    }
    D3DKMT_PRESENT present = {};
    present.hDevice = device->km_device;
    present.hContext = callback->hContext ? static_cast<D3DKMT_HANDLE>(reinterpret_cast<ULONG_PTR>(callback->hContext)) : 0;
    present.hWindow = swapchain->window;
    present.hSource = callback->hSrcAllocation;
    present.hDestination = callback->hDstAllocation;
    present.VidPnSourceId = swapchain->primary_source;
    present.SrcRect.right = swapchain->desc.Width;
    present.SrcRect.bottom = swapchain->desc.Height;
    if (!GetClientRect(swapchain->window, &present.DstRect)) return DXGI_ERROR_INVALID_CALL;
    POINT origin = {0, 0};
    if (!ClientToScreen(swapchain->window, &origin)) return DXGI_ERROR_INVALID_CALL;
    OffsetRect(&present.DstRect, origin.x, origin.y);
    present.Flags.Blt = 1;
    present.Flags.SrcRectValid = present.Flags.DstRectValid = 1;
    if (swapchain->cross_adapter_primary)
        present.Flags.RestrictVidPnSource = 1;
    present.Flags.FlipDoNotWait = !!(context->flags & DXGI_PRESENT_DO_NOT_WAIT);
    present.Flags.FlipRestart = !!(context->flags & DXGI_PRESENT_RESTART);
    present.FlipInterval = static_cast<D3DDDI_FLIPINTERVAL_TYPE>(context->interval);
    present.PresentCount = swapchain->present_count + 1;
    present.Flags.PresentCountValid = 1;
    present.BroadcastContextCount = callback->BroadcastContextCount;
    for (UINT i = 0; i < callback->BroadcastContextCount; ++i)
        present.BroadcastContext[i] = static_cast<D3DKMT_HANDLE>(reinterpret_cast<ULONG_PTR>(callback->BroadcastContext[i]));
    /* The negotiated D3D11.0 interface uses the Windows 7 callback prefix.
     * Later WDDM fields are not present in every driver's stack object. */
    /* The registered compositor's complete output is promoted to a flip by
     * win32k. Its damage describes rendering work, not a partial scanout. */
    if ((!swapchain->primary || swapchain->cross_adapter_primary) && context->parameters && context->parameters->DirtyRectsCount)
    {
        present.SubRectCnt = context->parameters->DirtyRectsCount;
        present.pSrcSubRects = context->parameters->pDirtyRects;
    }
    D3DKMT_MOVE_RECT move = {};
    D3DKMT_PRESENT_RGNS regions = {};
    if (swapchain->cross_adapter_primary && present.SubRectCnt && context->parameters->pScrollRect && context->parameters->pScrollOffset)
    {
        move.DestRect = *context->parameters->pScrollRect;
        move.SourcePoint.x = move.DestRect.left - context->parameters->pScrollOffset->x;
        move.SourcePoint.y = move.DestRect.top - context->parameters->pScrollOffset->y;
        regions.DirtyRectCount = present.SubRectCnt;
        regions.pDirtyRects = present.pSrcSubRects;
        regions.MoveRectCount = 1;
        regions.pMoveRects = &move;
        present.pPresentRegions = &regions;
    }
    /* Retire this frame's rendering work with a per-frame EVENT query rather
     * than a device-wide D3DKMTWaitForIdle, so unrelated client contexts on
     * the same GPU keep pipelining. */
    NTSTATUS status = STATUS_SUCCESS;
    if (!swapchain->cross_adapter_primary || !device->software_render)
    {
        HRESULT wait_hr = swapchain->WaitPrimaryRender();
        if (FAILED(wait_hr))
        {
            D3DKMT_WAITFORIDLE ready = {};
            ready.hDevice = device->km_device;
            status = D3DKMTWaitForIdle(&ready);
            if (status != STATUS_SUCCESS)
            {
                context->result = StatusToHresult(status);
                return context->result;
            }
        }
    }
    if (swapchain->overlay_count)
    {
        assert(!swapchain->cross_adapter_primary);
        /* The same flip with the overlay planes above the output. */
        D3DKMT_MULTIPLANE_OVERLAY planes[1 + DWM_MAX_OVERLAY_PLANES] = {};
        D3DKMT_PRESENT_MULTIPLANE_OVERLAY overlay = {};
        planes[0].LayerIndex = 0;
        planes[0].Enabled = TRUE;
        planes[0].hAllocation = present.hSource;
        planes[0].PlaneAttributes.SrcRect = present.SrcRect;
        planes[0].PlaneAttributes.DstRect = present.DstRect;
        planes[0].PlaneAttributes.ClipRect = present.DstRect;
        planes[0].PlaneAttributes.Rotation = D3DDDI_ROTATION_IDENTITY;
        for (UINT i = 0; i < swapchain->overlay_count; ++i)
            planes[i + 1] = swapchain->overlays[i];
        overlay.hContext = present.hContext;
        overlay.BroadcastContextCount = present.BroadcastContextCount;
        for (UINT i = 0; i < present.BroadcastContextCount; ++i)
            overlay.BroadcastContext[i] = present.BroadcastContext[i];
        overlay.VidPnSourceId = present.VidPnSourceId;
        overlay.PresentCount = present.PresentCount;
        overlay.FlipInterval = present.FlipInterval;
        overlay.Flags.PresentCountValid = 1;
        overlay.Flags.FlipDoNotWait = present.Flags.FlipDoNotWait;
        overlay.Flags.FlipRestart = present.Flags.FlipRestart;
        overlay.PresentPlaneCount = swapchain->overlay_count + 1;
        overlay.pPresentPlanes = planes;
        status = D3DKMTPresentMultiPlaneOverlay(&overlay);
    }
    else
        status = D3DKMTPresent(&present);
    context->submitted = status == STATUS_SUCCESS;
    if (context->submitted && (!swapchain->cross_adapter_primary || !device->software_render))
    {
        /* Mark this physical primary buffer in-flight instead of stalling the
         * whole GPU immediately; we only wait if/when this exact buffer
         * rotates back around for reuse. */
        if (swapchain->desc.BufferCount <= 1)
        {
            D3DKMT_WAITFORIDLE ready = {};
            ready.hDevice = device->km_device;
            status = D3DKMTWaitForIdle(&ready);
        }
        else if (swapchain->primary_slot < ARRAYSIZE(swapchain->primary_in_flight))
        {
            swapchain->primary_in_flight[swapchain->primary_slot] = true;
        }
    }
    /* Only the privately registered compositor output can be suspended by
     * source ownership. Ordinary client flip chains keep their DXGI contract. */
    context->result = swapchain->primary && status == STATUS_GRAPHICS_PRESENT_OCCLUDED
            ? DXGI_STATUS_OCCLUDED : status == STATUS_DEVICE_BUSY
            ? DXGI_ERROR_WAS_STILL_DRAWING : StatusToHresult(status);
    /* Occlusion is the runtime's result; the driver's present itself succeeded. */
    return context->result == DXGI_STATUS_OCCLUDED ? S_OK : context->result;
}

static DXGI_FORMAT NativePublishFormat(DXGI_FORMAT format)
{
    switch (format)
    {
        case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return DXGI_FORMAT_R8G8B8A8_UNORM;
        default: return DXGI_FORMAT_B8G8R8A8_UNORM;
    }
}

static bool NativeDisplayFormat(DXGI_FORMAT format)
{
    return format == DXGI_FORMAT_R16G16B16A16_FLOAT || format == DXGI_FORMAT_R10G10B10A2_UNORM
            || format == DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM || format == DXGI_FORMAT_R8G8B8A8_UNORM
            || format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || format == DXGI_FORMAT_B8G8R8A8_UNORM
            || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
}

HRESULT STDMETHODCALLTYPE NativeTextureResource::GetParent(REFIID iid, void **out)
{
    D3D11_RESOURCE_DIMENSION dimension;
    NativeSwapChain *chain = NULL;
    texture->GetType(&dimension);
    if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D)
    {
        NativeLock guard(device);
        chain = static_cast<NativeTexture2D *>(static_cast<ID3D11Texture2D *>(texture))->chain;
        if (chain && !chain->TryAddRef()) chain = NULL;
    }
    if (!chain) return device->QueryInterface(iid, out);
    HRESULT hr = chain->QueryInterface(iid, out);
    chain->Release();
    return hr;
}

HRESULT NativeSwapChain::AllocateBuffers(const DXGI_SWAP_CHAIN_DESC1 &requested, bool windowed)
{
    if (!NativeDisplayFormat(requested.Format)) return E_INVALIDARG;
    if (!requested.Width || !requested.Height || !requested.BufferCount || requested.BufferCount > 16
            || !requested.SampleDesc.Count) return DXGI_ERROR_INVALID_CALL;
    bool flip = DxgiIsFlipEffect(requested.SwapEffect);
    if (flip && (requested.Flags & (DXGI_SWAP_CHAIN_FLAG_RESTRICT_SHARED_RESOURCE_DRIVER | DXGI_SWAP_CHAIN_FLAG_HW_PROTECTED)))
        return E_INVALIDARG;
    if (requested.Stereo && (!flip || primary)) return DXGI_ERROR_INVALID_CALL;
    if ((requested.Flags & DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT) && !flip) return DXGI_ERROR_INVALID_CALL;
    if ((requested.Flags & DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT) && !latency_semaphore
            && !(latency_semaphore = CreateSemaphoreW(NULL, 1, LONG_MAX, NULL)))
        return HRESULT_FROM_WIN32(GetLastError());
    bool multisampled = requested.SampleDesc.Count > 1;
    UINT quality_levels = 1;
    if (multisampled && (flip || primary || composition
            || FAILED(device->CheckMultisampleQualityLevels(requested.Format, requested.SampleDesc.Count, &quality_levels))))
        return DXGI_ERROR_INVALID_CALL;
    if (requested.SampleDesc.Quality >= quality_levels) return DXGI_ERROR_INVALID_CALL;
    if ((flip && requested.BufferCount < 2) || (!flip && requested.SwapEffect != DXGI_SWAP_EFFECT_DISCARD
            && requested.SwapEffect != DXGI_SWAP_EFFECT_SEQUENTIAL)) return DXGI_ERROR_INVALID_CALL;
    if (requested.BufferCount > 1 && (!device->dxgi_functions.pfnRotateResourceIdentities || !device->rotate_resources)) return DXGI_ERROR_UNSUPPORTED;
    if (requested.AlphaMode != DXGI_ALPHA_MODE_UNSPECIFIED && requested.AlphaMode != DXGI_ALPHA_MODE_IGNORE
            && !(composition && requested.AlphaMode == DXGI_ALPHA_MODE_PREMULTIPLIED)) return DXGI_ERROR_UNSUPPORTED;
    if (primary && requested.Format != DXGI_FORMAT_B8G8R8A8_UNORM) return DXGI_ERROR_UNSUPPORTED;
    DXGI_FORMAT new_publish_format = NativePublishFormat(requested.Format);
    D3D11_TEXTURE2D_DESC texture_desc = {};
    texture_desc.Width = requested.Width;
    texture_desc.Height = requested.Height;
    texture_desc.MipLevels = 1;
    texture_desc.ArraySize = requested.Stereo ? 2 : 1;
    texture_desc.Format = requested.Format;
    texture_desc.SampleDesc = requested.SampleDesc;
    texture_desc.Usage = D3D11_USAGE_DEFAULT;
    if (requested.BufferUsage & DXGI_USAGE_RENDER_TARGET_OUTPUT) texture_desc.BindFlags |= D3D11_BIND_RENDER_TARGET;
    if (requested.BufferUsage & DXGI_USAGE_SHADER_INPUT) texture_desc.BindFlags |= D3D11_BIND_SHADER_RESOURCE;
    if (requested.BufferUsage & DXGI_USAGE_UNORDERED_ACCESS) texture_desc.BindFlags |= D3D11_BIND_UNORDERED_ACCESS;
    if (requested.Flags & DXGI_SWAP_CHAIN_FLAG_GDI_COMPATIBLE) texture_desc.MiscFlags |= D3D11_RESOURCE_MISC_GDI_COMPATIBLE;
    DXGI_DDI_PRIMARY_DESC primary_desc = {};
    primary_desc.VidPnSourceId = primary_source;
    primary_desc.ModeDesc.Width = requested.Width;
    primary_desc.ModeDesc.Height = requested.Height;
    primary_desc.ModeDesc.Format = requested.Format;
    primary_desc.ModeDesc.RefreshRate.Numerator = fullscreen_desc.RefreshRate.Numerator;
    primary_desc.ModeDesc.RefreshRate.Denominator = fullscreen_desc.RefreshRate.Denominator;
    primary_desc.ModeDesc.ScanlineOrdering = DXGI_DDI_MODE_SCANLINE_ORDER_PROGRESSIVE;
    primary_desc.ModeDesc.Rotation = DXGI_DDI_MODE_ROTATION_IDENTITY;
    NativeTexture2D *new_buffers[16] = {};
    NativeTexture2D *new_transports[NATIVE_TRANSPORTS] = {};
    NativeTexture2D *new_resolved = NULL;
    HRESULT hr = S_OK;
    BOOL cross_adapter = FALSE;
    D3DKMT_CURRENTDISPLAYMODE mode = {};
    DXGI_DDI_PRIMARY_DESC optional = {};
    RXGK_PRIMARY_SET set = {};
    BOOL candidate = windowed && !primary && !composition && device->get_single_allocation && device->get_resource_handles &&
            NativeFlipCandidate(&requested);
    BOOL display = window && !device->software_render &&
            NativeFlipOutput(window, &device->adapter_luid, &cross_adapter, candidate ? &requested : NULL, &mode) &&
            NativeOptionalPrimary(&optional, &mode.DisplayMode, requested.Format);
    optional.VidPnSourceId = mode.VidPnSourceId;
    bool tearing = (requested.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) &&
            requested.SwapEffect == DXGI_SWAP_EFFECT_FLIP_DISCARD && requested.BufferCount < ARRAYSIZE(buffers);
    for (UINT i = 0; i < requested.BufferCount + (display && tearing);)
    {
        ID3D11Texture2D *texture = NULL;
        optional.DriverFlags = 0;
        hr = device->CreateTexture(&texture_desc, NULL, &texture, !multisampled,
                display ? &optional : (primary && !cross_adapter_primary) ? &primary_desc : NULL);
        D3DKMT_HANDLE allocation = 0, share = 0;
        if (display && SUCCEEDED(hr))
        {
            HANDLE identity = static_cast<NativeTexture2D *>(texture)->runtime_handle.handle;
            hr = device->get_single_allocation(device->runtime_device, identity, &allocation);
            if (SUCCEEDED(hr)) hr = device->get_resource_handles(device->runtime_device, identity, NULL, &share);
        }
        const BOOL scanout = NativeCanScanOut(&optional, allocation, share);
        if (i == requested.BufferCount && (hr != S_OK || !scanout))
        {
            assert(display && tearing);
            if (texture) texture->Release();
            tearing = false;
            hr = S_OK;
            break;
        }
        if (NativeFlipRetry(&display, hr, scanout))
        {
            if (texture) texture->Release();
            /* Rotating identities requires every buffer to have the same capabilities. */
            while (i)
            {
                DropBuffer(new_buffers[--i]);
                new_buffers[i] = NULL;
            }
            continue;
        }
        if (FAILED(hr)) break;
        set.Allocations[i] = allocation;
        set.Shares[i] = share;
        new_buffers[i] = static_cast<NativeTexture2D *>(texture);
        assert(new_buffers[i]->desc.ArraySize == texture_desc.ArraySize);
        new_buffers[i]->chain = this;
        new_buffers[i]->read_only = i && !primary;
        if (new_buffers[i]->read_only) new_buffers[i]->usage |= DXGI_USAGE_READ_ONLY;
        if (requested.SwapEffect == DXGI_SWAP_EFFECT_DISCARD) new_buffers[i]->usage |= DXGI_USAGE_DISCARD_ON_PRESENT;
        new_buffers[i]->Retain();
        texture->Release();
        ++i;
    }
    texture_desc.ArraySize = 1;
    texture_desc.SampleDesc.Count = 1;
    texture_desc.SampleDesc.Quality = 0;
    if (SUCCEEDED(hr) && multisampled)
    {
        ID3D11Texture2D *texture = NULL;
        hr = device->CreateTexture(&texture_desc, NULL, &texture);
        if (SUCCEEDED(hr))
        {
            new_resolved = static_cast<NativeTexture2D *>(texture);
            new_resolved->Retain();
            texture->Release();
        }
    }
    /* Single buffering and the bit-block transfer model, which copies each
     * presented frame, need an immutable publication; composition also
     * needs retained history for damage across rotating back buffers. */
    if (display) new_publish_format = requested.Format;
    D3D11_TEXTURE2D_DESC transport_desc = texture_desc;
    transport_desc.Format = new_publish_format;
    if (NativeFormatFamily(new_publish_format) != NativeFormatFamily(requested.Format))
        transport_desc.BindFlags |= D3D11_BIND_RENDER_TARGET;
    bool blt_model = requested.SwapEffect == DXGI_SWAP_EFFECT_DISCARD || requested.SwapEffect == DXGI_SWAP_EFFECT_SEQUENTIAL;
    /* A window shown on another adapter's output receives each frame as a cross-adapter copy. */
    for (UINT i = 0; SUCCEEDED(hr) && !primary
            && (requested.BufferCount == 1 || blt_model || cross_adapter || composition || multisampled || requested.Stereo
                || new_publish_format != requested.Format) && i < NATIVE_TRANSPORTS; ++i)
    {
        ID3D11Texture2D *texture = NULL;
        hr = device->CreateTexture(&transport_desc, NULL, &texture, true);
        if (SUCCEEDED(hr))
        {
            new_transports[i] = static_cast<NativeTexture2D *>(texture);
            new_transports[i]->Retain();
            texture->Release();
        }
    }
    if (SUCCEEDED(hr)) hr = RetirePublication();
    if (SUCCEEDED(hr))
    {
        for (UINT i = 0; i < 16; ++i)
        {
            DropBuffer(buffers[i]);
            buffers[i] = new_buffers[i];
            new_buffers[i] = NULL;
        }
        for (UINT i = 0; i < NATIVE_TRANSPORTS; ++i)
        {
            if (transports[i]) transports[i]->Drop();
            transports[i] = new_transports[i];
            new_transports[i] = NULL;
            transport_frame[i] = 0;
        }
        if (resolved) resolved->Drop();
        resolved = new_resolved;
        new_resolved = NULL;
        transport_fills = 0;
        back_presents = 0;
        transport = NULL;
        transport_valid = false;
        desc = requested;
        spare = display && tearing;
        source_width = desc.Width;
        source_height = desc.Height;
        publish_format = new_publish_format;
        CloseReleaseEvents();
        primaries = {};
        statistics.ClearLatch();
        if (display && !transports[0])
        {
            set.Device = device->km_device;
            set.Format = desc.Format;
            set.Count = desc.BufferCount + spare;
            for (UINT i = 0; i < set.Count; ++i)
            {
                scanout_done[i] = CreateEventW(NULL, TRUE, TRUE, NULL);
                if (!scanout_done[i]) set.Count = 0;
            }
            primaries = set;
        }
        if (foreign_target) foreign_target->Drop();
        foreign_target = NULL;
        foreign_share = 0;
        foreign_known = false;
        if (crop_texture) crop_texture->Drop();
        crop_texture = NULL;
    }
    for (UINT i = 0; i < NATIVE_TRANSPORTS; ++i) if (new_transports[i]) new_transports[i]->Drop();
    if (new_resolved) new_resolved->Drop();
    for (UINT i = 0; i < 16; ++i) DropBuffer(new_buffers[i]);
    return hr;
}

static LONG NativeFullscreenStyle(LONG style)
{
    return style & ~(WS_POPUP | WS_MAXIMIZEBOX | WS_MINIMIZEBOX | WS_THICKFRAME | WS_SYSMENU | WS_DLGFRAME | WS_BORDER);
}

static LONG NativeFullscreenExStyle(LONG exstyle)
{
    return exstyle & ~(WS_EX_DLGMODALFRAME | WS_EX_TOOLWINDOW | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_CONTEXTHELP);
}

struct NativeWindowState : public NativeAllocation
{
    HWND window;
    HWND after;
    LONG style, exstyle;
    int x, y, width, height;
    UINT flags;
    bool set_style;
    bool foreground;
};

static DWORD WINAPI NativeApplyWindowState(void *context)
{
    NativeWindowState *state = static_cast<NativeWindowState *>(context);
    if (state->set_style)
    {
        SetWindowLongW(state->window, GWL_STYLE, state->style);
        SetWindowLongW(state->window, GWL_EXSTYLE, state->exstyle);
    }
    SetWindowPos(state->window, state->after, state->x, state->y, state->width, state->height, state->flags);
    if (state->foreground) SetForegroundWindow(state->window);
    delete state;
    return 0;
}

static void NativeSetWindowState(NativeWindowState *state)
{
    if (GetWindowThreadProcessId(state->window, NULL) == GetCurrentThreadId())
    {
        NativeApplyWindowState(state);
        return;
    }
    HANDLE thread = CreateThread(NULL, 0, NativeApplyWindowState, state, 0, NULL);
    if (thread) CloseHandle(thread);
    else delete state;
}

HRESULT NativeSwapChain::ChangeMode(IDXGIOutput *output, const DXGI_MODE_DESC &requested)
{
    DXGI_OUTPUT_DESC output_desc;
    HRESULT hr = output->GetDesc(&output_desc);
    if (FAILED(hr)) return hr;
    DXGI_MODE_DESC closest = {};
    if (FAILED(output->FindClosestMatchingMode(&requested, &closest, NULL))) closest = requested;
    if (fullscreen_mode && lstrcmpiW(fullscreen_device, output_desc.DeviceName)) RestoreMode();
    DEVMODEW mode = {};
    mode.dmSize = sizeof(mode);
    mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
    mode.dmPelsWidth = closest.Width;
    mode.dmPelsHeight = closest.Height;
    LONG changed = DISP_CHANGE_BADMODE;
    if (closest.RefreshRate.Numerator && closest.RefreshRate.Denominator)
    {
        mode.dmFields |= DM_DISPLAYFREQUENCY;
        mode.dmDisplayFrequency = (closest.RefreshRate.Numerator + closest.RefreshRate.Denominator / 2)
                / closest.RefreshRate.Denominator;
        changed = ChangeDisplaySettingsExW(output_desc.DeviceName, &mode, NULL, CDS_FULLSCREEN, NULL);
        mode.dmFields &= ~DM_DISPLAYFREQUENCY;
    }
    if (changed != DISP_CHANGE_SUCCESSFUL)
        changed = ChangeDisplaySettingsExW(output_desc.DeviceName, &mode, NULL, CDS_FULLSCREEN, NULL);
    if (changed != DISP_CHANGE_SUCCESSFUL) return DXGI_ERROR_NOT_CURRENTLY_AVAILABLE;
    lstrcpynW(fullscreen_device, output_desc.DeviceName, ARRAYSIZE(fullscreen_device));
    fullscreen_mode = true;
    return S_OK;
}

void NativeSwapChain::RestoreMode()
{
    if (!fullscreen_mode) return;
    ChangeDisplaySettingsExW(fullscreen_device, NULL, NULL, 0, NULL);
    fullscreen_mode = false;
}

HRESULT NativeSwapChain::SetupFullscreenWindow(int x, int y, int width, int height)
{
    if (!IsWindow(window)) return DXGI_ERROR_NOT_CURRENTLY_AVAILABLE;
    NativeWindowState *state = new NativeWindowState;
    if (!state) return E_OUTOFMEMORY;
    windowed_style = GetWindowLongW(window, GWL_STYLE);
    windowed_exstyle = GetWindowLongW(window, GWL_EXSTYLE);
    fullscreen_layout = true;
    state->window = window;
    state->after = HWND_TOPMOST;
    state->x = x;
    state->y = y;
    state->width = width;
    state->height = height;
    state->flags = SWP_FRAMECHANGED | SWP_NOACTIVATE;
    state->style = NativeFullscreenStyle(windowed_style);
    state->exstyle = NativeFullscreenExStyle(windowed_exstyle);
    state->set_style = true;
    state->foreground = true;
    NativeSetWindowState(state);
    return S_OK;
}

void NativeSwapChain::RestoreWindow(const RECT *rect)
{
    if (!fullscreen_layout) return;
    fullscreen_layout = false;
    NativeWindowState *state = new NativeWindowState;
    if (!state) return;
    state->window = window;
    state->foreground = false;
    state->after = (windowed_exstyle & WS_EX_TOPMOST) ? HWND_TOPMOST : HWND_NOTOPMOST;
    state->flags = SWP_FRAMECHANGED | SWP_NOACTIVATE | ((windowed_style & WS_VISIBLE) ? SWP_SHOWWINDOW : SWP_HIDEWINDOW);
    LONG style = GetWindowLongW(window, GWL_STYLE);
    LONG exstyle = GetWindowLongW(window, GWL_EXSTYLE);
    windowed_style ^= (windowed_style ^ style) & WS_VISIBLE;
    windowed_exstyle ^= (windowed_exstyle ^ exstyle) & WS_EX_TOPMOST;
    state->style = windowed_style;
    state->exstyle = windowed_exstyle;
    state->set_style = style == NativeFullscreenStyle(windowed_style) && exstyle == NativeFullscreenExStyle(windowed_exstyle);
    if (rect)
    {
        state->x = rect->left;
        state->y = rect->top;
        state->width = rect->right - rect->left;
        state->height = rect->bottom - rect->top;
    }
    else
    {
        state->x = state->y = state->width = state->height = 0;
        state->flags |= SWP_NOMOVE | SWP_NOSIZE;
    }
    NativeSetWindowState(state);
}

struct NativeAltEnterHook : public NativeAllocation
{
    NativeAltEnterHook *next;
    DWORD thread;
    HHOOK hook;
    UINT users;
};

static SRWLOCK native_alt_enter_lock = SRWLOCK_INIT;
static NativeSwapChain *native_alt_enter_chains;
static NativeAltEnterHook *native_alt_enter_hooks;

static LRESULT CALLBACK NativeAltEnterProc(int code, WPARAM wparam, LPARAM lparam)
{
    const MSG *msg = reinterpret_cast<const MSG *>(lparam);
    if (code == HC_ACTION && wparam == PM_REMOVE && msg->message == WM_SYSKEYDOWN
            && msg->wParam == VK_RETURN && (msg->lParam & (KF_ALTDOWN << 16)))
    {
        NativeSwapChain *chain;
        AcquireSRWLockShared(&native_alt_enter_lock);
        for (chain = native_alt_enter_chains; chain; chain = chain->alt_enter_next)
            if (chain->window == msg->hwnd && chain->TryAddRef()) break;
        ReleaseSRWLockShared(&native_alt_enter_lock);
        if (chain)
        {
            chain->ToggleFullscreen();
            chain->Release();
        }
    }
    return CallNextHookEx(NULL, code, wparam, lparam);
}

void NativeSwapChain::RegisterAltEnter()
{
    DWORD process = 0;
    DWORD thread = GetWindowThreadProcessId(window, &process);
    if (!thread || process != GetCurrentProcessId()) return;
    AcquireSRWLockExclusive(&native_alt_enter_lock);
    NativeAltEnterHook *hook;
    for (hook = native_alt_enter_hooks; hook; hook = hook->next)
        if (hook->thread == thread) break;
    if (!hook && (hook = new NativeAltEnterHook))
    {
        hook->thread = thread;
        hook->users = 0;
        if ((hook->hook = SetWindowsHookExW(WH_GETMESSAGE, NativeAltEnterProc, NULL, thread)))
        {
            hook->next = native_alt_enter_hooks;
            native_alt_enter_hooks = hook;
        }
        else
        {
            delete hook;
            hook = NULL;
        }
    }
    if (hook)
    {
        ++hook->users;
        alt_enter_thread = thread;
        alt_enter_next = native_alt_enter_chains;
        native_alt_enter_chains = this;
        alt_enter_registered = true;
    }
    ReleaseSRWLockExclusive(&native_alt_enter_lock);
}

void NativeSwapChain::UnregisterAltEnter()
{
    if (!alt_enter_registered) return;
    HHOOK unhook = NULL;
    AcquireSRWLockExclusive(&native_alt_enter_lock);
    for (NativeSwapChain **link = &native_alt_enter_chains; *link; link = &(*link)->alt_enter_next)
    {
        if (*link != this) continue;
        *link = alt_enter_next;
        break;
    }
    for (NativeAltEnterHook **link = &native_alt_enter_hooks; *link; link = &(*link)->next)
    {
        NativeAltEnterHook *hook = *link;
        if (hook->thread != alt_enter_thread) continue;
        if (!--hook->users)
        {
            *link = hook->next;
            unhook = hook->hook;
            delete hook;
        }
        break;
    }
    alt_enter_registered = false;
    ReleaseSRWLockExclusive(&native_alt_enter_lock);
    if (unhook) UnhookWindowsHookEx(unhook);
}

void NativeSwapChain::ToggleFullscreen()
{
    typedef BOOL (WINAPI *PFN_ASSOCIATION)(IDXGIFactory *, HWND, UINT *);
    static PFN_ASSOCIATION association;
    if (!association)
    {
        HMODULE dxgi = GetModuleHandleW(L"dxgi.dll");
        if (dxgi) association = reinterpret_cast<PFN_ASSOCIATION>(GetProcAddress(dxgi, "RosDxgiGetWindowAssociation"));
    }
    UINT flags = 0;
    if (association && association(factory, window, &flags)
            && (flags & (DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES))) return;
    SetFullscreenState(fullscreen_desc.Windowed, NULL);
}

HRESULT NativeSwapChain::ApplyFullscreen(BOOL fullscreen, IDXGIOutput *output)
{
    DXGI_OUTPUT_DESC output_desc;
    HRESULT hr;
    if (desc.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH)
    {
        if (fullscreen)
        {
            DXGI_MODE_DESC mode = {};
            mode.Width = desc.Width;
            mode.Height = desc.Height;
            mode.RefreshRate = fullscreen_desc.RefreshRate;
            mode.Format = desc.Format;
            if (FAILED(hr = ChangeMode(output, mode))) return hr;
        }
        else RestoreMode();
    }
    if (fullscreen)
    {
        if (FAILED(hr = output->GetDesc(&output_desc))) return hr;
        const RECT &area = output_desc.DesktopCoordinates;
        if (fullscreen_desc.Windowed)
        {
            if (FAILED(hr = SetupFullscreenWindow(area.left, area.top, area.right - area.left, area.bottom - area.top)))
                return hr;
            fullscreen_focused = GetForegroundWindow() == window;
        }
        else
        {
            MoveWindow(window, area.left, area.top, area.right - area.left, area.bottom - area.top, TRUE);
            ShowWindow(window, SW_SHOW);
        }
        EnterExclusive(output);
    }
    else
    {
        LeaveExclusive();
        if (!fullscreen_desc.Windowed) RestoreWindow(&windowed_rect);
    }
    fullscreen_desc.Windowed = !fullscreen;
    return S_OK;
}

HRESULT NativeSwapChain::EnterExclusive(IDXGIOutput *output)
{
    NativeLock guard(device);
    if (exclusive) return S_OK;
    if (primary || composition || !window || !device->dxgi_functions.pfnBlt || !device->get_single_allocation) return S_FALSE;
    DXGI_OUTPUT_DESC output_desc;
    DXGI_ADAPTER_DESC adapter_desc;
    if (FAILED(output->GetDesc(&output_desc)) || FAILED(device->adapter->GetDesc(&adapter_desc))) return S_FALSE;
    /* TODO: scan out rotated outputs; they stay composed */
    if (output_desc.Rotation != DXGI_MODE_ROTATION_IDENTITY && output_desc.Rotation != DXGI_MODE_ROTATION_UNSPECIFIED)
        return S_FALSE;
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME open = {};
    lstrcpynW(open.DeviceName, output_desc.DeviceName, ARRAYSIZE(open.DeviceName));
    if (D3DKMTOpenAdapterFromGdiDisplayName(&open) < 0) return S_FALSE;
    D3DKMT_CLOSEADAPTER close = {};
    close.hAdapter = open.hAdapter;
    D3DKMTCloseAdapter(&close);
    if (open.AdapterLuid.LowPart != adapter_desc.AdapterLuid.LowPart
            || open.AdapterLuid.HighPart != adapter_desc.AdapterLuid.HighPart) return S_FALSE;
    const RECT &area = output_desc.DesktopCoordinates;
    D3D11_TEXTURE2D_DESC texture_desc = {};
    texture_desc.Width = area.right - area.left;
    texture_desc.Height = area.bottom - area.top;
    texture_desc.MipLevels = texture_desc.ArraySize = 1;
    /* FIXME: 10-bit and FP16 swap chains are scanned out through 8-bit surfaces */
    texture_desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    texture_desc.SampleDesc.Count = 1;
    texture_desc.Usage = D3D11_USAGE_DEFAULT;
    texture_desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    DXGI_DDI_PRIMARY_DESC primary_desc = {};
    DEVMODEW mode = {};
    mode.dmSize = sizeof(mode);
    primary_desc.VidPnSourceId = open.VidPnSourceId;
    primary_desc.ModeDesc.Width = texture_desc.Width;
    primary_desc.ModeDesc.Height = texture_desc.Height;
    primary_desc.ModeDesc.Format = texture_desc.Format;
    if (EnumDisplaySettingsW(output_desc.DeviceName, ENUM_CURRENT_SETTINGS, &mode) && mode.dmDisplayFrequency > 1)
    {
        primary_desc.ModeDesc.RefreshRate.Numerator = mode.dmDisplayFrequency;
        primary_desc.ModeDesc.RefreshRate.Denominator = 1;
    }
    primary_desc.ModeDesc.ScanlineOrdering = DXGI_DDI_MODE_SCANLINE_ORDER_PROGRESSIVE;
    primary_desc.ModeDesc.Rotation = DXGI_DDI_MODE_ROTATION_IDENTITY;
    NativeTexture2D *surfaces[ARRAYSIZE(scanout)] = {};
    D3DKMT_HANDLE allocations[ARRAYSIZE(scanout)] = {};
    HRESULT hr = S_OK;
    for (UINT i = 0; i < ARRAYSIZE(scanout) && SUCCEEDED(hr); ++i)
    {
        ID3D11Texture2D *texture = NULL;
        hr = device->CreateTexture(&texture_desc, NULL, &texture, true, &primary_desc);
        if (FAILED(hr)) break;
        surfaces[i] = static_cast<NativeTexture2D *>(texture);
        surfaces[i]->Retain();
        texture->Release();
        hr = device->get_single_allocation(device->runtime_device, surfaces[i]->runtime_handle.handle, &allocations[i]);
        if (SUCCEEDED(hr) && !allocations[i]) hr = E_FAIL;
    }
    if (SUCCEEDED(hr))
    {
        D3DKMT_VIDPNSOURCEOWNER_TYPE type = D3DKMT_VIDPNSOURCEOWNER_EXCLUSIVE;
        D3DDDI_VIDEO_PRESENT_SOURCE_ID source = open.VidPnSourceId;
        D3DKMT_SETVIDPNSOURCEOWNER owner = {};
        owner.hDevice = device->km_device;
        owner.pType = &type;
        owner.pVidPnSourceId = &source;
        owner.VidPnSourceCount = 1;
        if (D3DKMTSetVidPnSourceOwner(&owner) != STATUS_SUCCESS) hr = S_FALSE;
    }
    if (hr != S_OK)
    {
        for (UINT i = 0; i < ARRAYSIZE(scanout); ++i) if (surfaces[i]) surfaces[i]->Drop();
        return S_FALSE;
    }
    for (UINT i = 0; i < ARRAYSIZE(scanout); ++i)
    {
        scanout[i] = surfaces[i];
        scanout_allocation[i] = allocations[i];
    }
    scanout_source = open.VidPnSourceId;
    scanout_next = 0;
    exclusive = true;
    capture.Start(device, open.AdapterLuid, scanout_source, texture_desc.Width, texture_desc.Height, desc.Flags);
    return S_OK;
}

void NativeSwapChain::LeaveExclusive()
{
    NativeLock guard(device);
    if (!exclusive) return;
    capture.Stop();
    D3DKMT_SETVIDPNSOURCEOWNER owner = {};
    owner.hDevice = device->km_device;
    D3DKMTSetVidPnSourceOwner(&owner);
    exclusive = false;
    for (UINT i = 0; i < ARRAYSIZE(scanout); ++i)
    {
        if (scanout[i]) scanout[i]->Drop();
        scanout[i] = NULL;
        scanout_allocation[i] = 0;
    }
}

HRESULT NativeSwapChain::FillScanout(NativeTexture2D *source, NativeTexture2D *target)
{
    bool convert = NativeFormatFamily(target->desc.Format) != NativeFormatFamily(source->desc.Format);
    bool stretch = target->desc.Width != source->desc.Width || target->desc.Height != source->desc.Height;
    if (!convert && !stretch)
    {
        if (source->desc.ArraySize > 1) device->context->CopySubresourceRegion(target, 0, 0, 0, 0, source, 0, NULL);
        else device->context->CopyResource(target, source);
        return device->operation_error;
    }
    DXGI_DDI_ARG_BLT blt = {};
    blt.hDevice = reinterpret_cast<DXGI_DDI_HDEVICE>(device->driver_device.pDrvPrivate);
    blt.hDstResource = reinterpret_cast<DXGI_DDI_HRESOURCE>(target->handle.pDrvPrivate);
    blt.DstRight = target->desc.Width;
    blt.DstBottom = target->desc.Height;
    blt.hSrcResource = reinterpret_cast<DXGI_DDI_HRESOURCE>(source->handle.pDrvPrivate);
    blt.Flags.Convert = convert;
    blt.Flags.Stretch = stretch;
    blt.Rotate = DXGI_DDI_MODE_ROTATION_IDENTITY;
    HRESULT hr = device->dxgi_functions.pfnBlt(&blt);
    return FAILED(hr) ? hr : device->operation_error;
}

HRESULT STDMETHODCALLTYPE NativeDevice::create_swapchain(IDXGIFactory *factory, HWND window,
        const DXGI_SWAP_CHAIN_DESC1 *requested, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC *fullscreen,
        IDXGIOutput *output, IDXGISwapChain1 **out)
{
    if (!out) return E_INVALIDARG;
    *out = NULL;
    if (!factory || (window && !IsWindow(window)) || !requested || !fullscreen) return DXGI_ERROR_INVALID_CALL;
    if (output || (!fullscreen->Windowed && !window)) return DXGI_ERROR_UNSUPPORTED;
    if (!dxgi_functions.pfnPresent && !(wddm20 && wddm20_dxgi.pfnPresent1)) return DXGI_ERROR_UNSUPPORTED;
    if (feature_level < D3D_FEATURE_LEVEL_10_0)
    {
        UINT support = 0;

        if (FAILED(CheckFormatSupport(requested->Format, &support)) || !(support & D3D11_FORMAT_SUPPORT_DISPLAY))
            return E_INVALIDARG;
    }
    if (requested->Flags & (DXGI_SWAP_CHAIN_FLAG_NONPREROTATED | DXGI_SWAP_CHAIN_FLAG_DISPLAY_ONLY
            | DXGI_SWAP_CHAIN_FLAG_FOREGROUND_LAYER | DXGI_SWAP_CHAIN_FLAG_YUV_VIDEO)) return DXGI_ERROR_INVALID_CALL;
    if (window && (requested->Flags & DXGI_SWAP_CHAIN_FLAG_FULLSCREEN_VIDEO)) return DXGI_ERROR_INVALID_CALL;
    NativeSwapChain *swapchain;
    HRESULT hr;
    {
        NativeLock guard(this);
        swapchain = new NativeSwapChain(this, factory, window);
        if (!swapchain) return E_OUTOFMEMORY;
        swapchain->fullscreen_desc = *fullscreen;
        swapchain->fullscreen_desc.Windowed = TRUE;
        if (window) GetWindowRect(window, &swapchain->windowed_rect);
        swapchain->composition = !window;
        swapchain->primary = window && GetPropW(window, DWM_PROP_GPU_OUTPUT) != NULL;
        if (swapchain->primary) swapchain->FindPrimaryOutput();
        DXGI_SWAP_CHAIN_DESC1 desc = *requested;
        RECT client = {};
        hr = !window || GetClientRect(window, &client) ? S_OK : DXGI_ERROR_INVALID_CALL;
        if (!window && (!desc.Width || !desc.Height)) hr = DXGI_ERROR_INVALID_CALL;
        if (window && !fullscreen->Windowed)
        {
            MONITORINFO monitor = {};
            monitor.cbSize = sizeof(monitor);
            if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &monitor)) client = monitor.rcMonitor;
        }
        if (!desc.Width || !desc.Height)
        {
            desc.Width = client.right > client.left ? client.right - client.left : 8;
            desc.Height = client.bottom > client.top ? client.bottom - client.top : 8;
        }
        if (SUCCEEDED(hr)) hr = swapchain->AllocateBuffers(desc, fullscreen->Windowed);
        swapchain->statistics.Start(DxgiIsFlipEffect(desc.SwapEffect));
    }
    if (SUCCEEDED(hr) && !fullscreen->Windowed) hr = swapchain->SetFullscreenState(TRUE, NULL);
    if (FAILED(hr)) { swapchain->Release(); return hr; }
    if (window && !swapchain->composition && !swapchain->primary) swapchain->RegisterAltEnter();
    *out = swapchain;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeSwapChain::ResizeBuffers(UINT count, UINT width, UINT height, DXGI_FORMAT format, UINT flags)
{
    NativeLock guard(device);
    HRESULT hr = DxgiCheckResize(desc.SwapEffect, desc.Flags, count, format, flags);
    if (FAILED(hr)) return hr;
    for (UINT i = 0; i < desc.BufferCount; ++i)
        if (buffers[i] && buffers[i]->references) return DXGI_ERROR_INVALID_CALL;
    DXGI_SWAP_CHAIN_DESC1 requested = desc;
    RECT client = {};
    if (composition && (!width || !height)) return E_INVALIDARG;
    if (!composition && !GetClientRect(window, &client)) return DXGI_ERROR_INVALID_CALL;
    if (count) requested.BufferCount = count;
    if (!width || !height)
    {
        width = client.right > client.left ? client.right - client.left : 8;
        height = client.bottom > client.top ? client.bottom - client.top : 8;
    }
    const LUID previous_luid = primary_adapter_luid;
    const D3DDDI_VIDEO_PRESENT_SOURCE_ID previous_source = primary_source;
    const bool previous_cross_adapter = cross_adapter_primary;
    if (primary) FindPrimaryOutput();
    requested.Width = width;
    requested.Height = height;
    if (format != DXGI_FORMAT_UNKNOWN) requested.Format = format;
    requested.Flags = flags;
    hr = AllocateBuffers(requested, fullscreen_desc.Windowed);
    if (SUCCEEDED(hr))
    {
        first_frame = true;
        primary_slot = 0;
        ZeroMemory(primary_in_flight, sizeof(primary_in_flight));
    }
    else
    {
        primary_adapter_luid = previous_luid;
        primary_source = previous_source;
        cross_adapter_primary = previous_cross_adapter;
    }
    return hr;
}

bool NativeSwapChain::TakesAnyBuffer(UINT interval)
{
    return !interval && desc.SwapEffect == DXGI_SWAP_EFFECT_FLIP_DISCARD && window && !transports[0] && !exclusive;
}

bool NativeSwapChain::BuffersBusy(UINT interval)
{
    if (!transports[0])
    {
        if (desc.BufferCount <= 2) return false;
        const UINT usable = TakesAnyBuffer(interval) ? desc.BufferCount + spare : 2;
        for (UINT i = 1; i < usable; ++i) if (Released(buffers[i])) return false;
        return true;
    }
    for (UINT i = 0; i < NATIVE_TRANSPORTS; ++i)
        if (transports[i] != transport && Released(transports[i])) return false;
    return true;
}

/* A frame that comes late has no wait left, and the application goes on at once. */
HRESULT NativeSwapChain::PaceWindow(UINT interval, UINT flags)
{
    UINT count;
    {
        NativeLock guard(device);
        if (!window || composition || primary || exclusive || device->null_render) return S_OK;
        if (primaries.Count)
        {
            UINT limit = latency_semaphore ? max_latency :
                    device->maximum_frame_latency ? device->maximum_frame_latency : NATIVE_DEFAULT_LATENCY;
            EnterCriticalSection(&publish_lock);
            bool full = queued_publishes >= limit;
            LeaveCriticalSection(&publish_lock);
            if (flags & DXGI_PRESENT_DO_NOT_WAIT)
            {
                if (full || BuffersBusy(interval) ||
                    (buffers[0]->pending_release && WaitForSingleObject(buffers[0]->pending_release, 0) != WAIT_OBJECT_0) ||
                    (buffers[0]->pending_scanout && WaitForSingleObject(buffers[0]->pending_scanout, 0) != WAIT_OBJECT_0))
                    return DXGI_ERROR_WAS_STILL_DRAWING;
            }
            else if (full) WaitForSingleObject(publishes_drained, INFINITE);
            if (statistics.LatchedCount() == present_count && present_count)
                return S_OK;
        }
        bool flip = DxgiIsFlipEffect(desc.SwapEffect);
        if (flags & DXGI_PRESENT_DO_NOT_WAIT)
        {
            UINT limit = max(device->maximum_frame_latency ? device->maximum_frame_latency : 3, latency_semaphore ? max_latency : 1);
            if (BuffersBusy(interval) || (flip && statistics.QueueFull(window, interval, limit))) return DXGI_ERROR_WAS_STILL_DRAWING;
            /* On Windows 11 a chain that copies its frames waits for the display despite the flag. */
            if (flip) return S_OK;
        }
        count = statistics.RefreshesToWait(window, flip, interval);
        if (!count) return S_OK;
        device->context->Flush();
    }
    NativeWaitVBlanks(window, count);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeSwapChain::Present1(UINT interval, UINT flags, const DXGI_PRESENT_PARAMETERS *parameters)
{
    ULONGLONG start = NativeTraceNow();
    trace_consumed = trace_producer = trace_driver = 0;
    trace_submit = trace_poll = trace_sleeps = 0;
    HRESULT hr = CheckRequest(interval, flags, parameters);
    if (hr == S_OK && !(flags & (DXGI_PRESENT_TEST | DXGI_PRESENT_DO_NOT_SEQUENCE))) hr = PaceWindow(interval, flags);
    if (hr == S_OK) hr = PresentMeasured(interval, flags, parameters);
    ULONGLONG end = NativeTraceNow();
    if (hr == S_OK && !(flags & DXGI_PRESENT_TEST) && !latency_queued) SignalFrameLatency();
    if (hr == S_OK && !(flags & DXGI_PRESENT_TEST))
    {
        if (trace_count < ARRAYSIZE(trace_frames))
        {
            trace_frames[trace_count].interval = trace_previous ? end - trace_previous : 0;
            trace_frames[trace_count].present = end - start;
            trace_frames[trace_count].consumed = trace_consumed;
            trace_frames[trace_count].producer = trace_producer;
            trace_frames[trace_count].driver = trace_driver;
            trace_frames[trace_count].submit = trace_submit;
            trace_frames[trace_count].poll = trace_poll;
            trace_frames[trace_count].sleeps = trace_sleeps;
            ++trace_count;
        }
        else ++trace_lost;
        trace_previous = end;
    }
    return hr;
}

struct NativeLatencyWait
{
    HANDLE event;
    HANDLE semaphore;
    HANDLE wait;
};

static VOID CALLBACK NativeLatencyRetired(PVOID context, BOOLEAN)
{
    NativeLatencyWait *wait = static_cast<NativeLatencyWait *>(context);
    ReleaseSemaphore(wait->semaphore, 1, NULL);
    UnregisterWait(wait->wait);
    CloseHandle(wait->event);
    CloseHandle(wait->semaphore);
    HeapFree(GetProcessHeap(), 0, wait);
}

void NativeSwapChain::SignalFrameLatency()
{
    NativeLock guard(device);
    if (!latency_semaphore) return;
    NativeLatencyWait *wait = static_cast<NativeLatencyWait *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*wait)));
    if (wait && (wait->event = CreateEventW(NULL, FALSE, FALSE, NULL))
            && DuplicateHandle(GetCurrentProcess(), latency_semaphore, GetCurrentProcess(), &wait->semaphore, 0, FALSE,
                    DUPLICATE_SAME_ACCESS)
            && RegisterWaitForSingleObject(&wait->wait, wait->event, NativeLatencyRetired, wait, INFINITE,
                    WT_EXECUTEONLYONCE))
    {
        if (FAILED(device->EnqueueSetEvent(wait->event))) SetEvent(wait->event);
        return;
    }
    ReleaseSemaphore(latency_semaphore, 1, NULL);
    if (wait)
    {
        if (wait->event) CloseHandle(wait->event);
        if (wait->semaphore) CloseHandle(wait->semaphore);
        HeapFree(GetProcessHeap(), 0, wait);
    }
}

void NativeSwapChain::DumpTrace()
{
    const ULONG skip = 60;
    if (primary || trace_count <= skip) return;
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    ULONGLONG *values = static_cast<ULONGLONG *>(HeapAlloc(GetProcessHeap(), 0, trace_count * sizeof(*values)));
    if (!values) return;
    const char *names[] = {"interval", "present", "consumed_wait", "producer_wait", "driver_present", "producer_submit", "producer_poll", "producer_sleeps"};
    for (ULONG metric = 0; metric < ARRAYSIZE(names); ++metric)
    {
        ULONGLONG sum = 0;
        ULONG count = trace_count - skip;
        for (ULONG i = skip; i < trace_count; ++i)
        {
            auto &f = trace_frames[i];
            ULONGLONG v = metric == 0 ? f.interval : metric == 1 ? f.present : metric == 2 ? f.consumed : metric == 3 ? f.producer : metric == 4 ? f.driver : metric == 5 ? f.submit : metric == 6 ? f.poll : f.sleeps;
            values[i - skip] = v; sum += v;
        }
        qsort(values, count, sizeof(*values), NativeTraceCompare);
        char line[384];
        _snprintf(line, sizeof(line), "NATIVE_PRESENT_TIMING pid=%lu metric=%s samples=%lu lost=%lu avg_us=%I64u p95_us=%I64u p99_us=%I64u max_us=%I64u buffers=%u transport=%u\n",
            GetCurrentProcessId(), names[metric], count, trace_lost,
            sum * 1000000 / frequency.QuadPart / count,
            values[(count - 1) * 95 / 100] * 1000000 / frequency.QuadPart,
            values[(count - 1) * 99 / 100] * 1000000 / frequency.QuadPart,
            values[count - 1] * 1000000 / frequency.QuadPart, desc.BufferCount, transport != NULL);
        line[sizeof(line)-1] = 0; OutputDebugStringA(line);
    }
    HeapFree(GetProcessHeap(), 0, values);
}

HRESULT NativeSwapChain::CheckRequest(UINT interval, UINT flags, const DXGI_PRESENT_PARAMETERS *parameters)
{
    /* TODO: present durations set through IDXGISwapChainMedia::SetPresentDuration; the frame presents at the sync interval */
    DXGI_SWAP_CHAIN_DESC1 checked = desc;
    if (primary) checked.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    HRESULT valid = DxgiCheckPresent(checked, !primary && first_frame, interval, flags, parameters);
    if (FAILED(valid)) return valid;
    /* TODO: scroll a primary or exclusive fullscreen swap chain; refused with E_NOTIMPL unless the application drew that area */
    if (parameters && parameters->pScrollRect && (exclusive || (primary && !NativeScrollDrawn(parameters)))) return E_NOTIMPL;
    NativeLock guard(device);
    if ((flags & DXGI_PRESENT_ALLOW_TEARING) && (interval || !(desc.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING)
            || !fullscreen_desc.Windowed)) return DXGI_ERROR_INVALID_CALL;
    HRESULT device_status = device->GetDeviceRemovedReason();
    if (FAILED(device_status)) return device_status;
    /* Window destruction retired the publication of a bound composition chain. */
    if (composition && window && !IsWindow(window)) window = NULL;
    if (!composition && !IsWindow(window)) return DXGI_ERROR_INVALID_CALL;
    if (!composition && IsIconic(window) && desc.SwapEffect != DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL
            && desc.SwapEffect != DXGI_SWAP_EFFECT_FLIP_DISCARD) return DXGI_STATUS_OCCLUDED;
    if (!composition && !primary && FocusLost())
    {
        if (!(flags & DXGI_PRESENT_TEST)) SetFullscreenState(FALSE, NULL);
        return DXGI_STATUS_OCCLUDED;
    }
    if (flags & DXGI_PRESENT_TEST) return S_OK;
    /* The private compositor primary has a blocking retirement contract.
     * Ordinary client swap chains retain their nonblocking publication path. */
    if (primary && (flags & DXGI_PRESENT_DO_NOT_WAIT)) return DXGI_ERROR_INVALID_CALL;
    if (parameters)
    {
        if (!primary && !exclusive && !transports[0] && parameters->DirtyRectsCount && desc.SwapEffect != DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL)
        {
            const RECT &rect = parameters->pDirtyRects[0];
            /* The current compositor publication carries one complete client
             * frame; precise partial damage needs a versioned history. */
            if (parameters->DirtyRectsCount != 1 || rect.left || rect.top
                    || static_cast<UINT>(rect.right) != desc.Width || static_cast<UINT>(rect.bottom) != desc.Height)
                return E_NOTIMPL;
        }
    }
    return S_OK;
}

static HRESULT APIENTRY NativePresent(HANDLE runtime_device, DXGIDDICB_PRESENT *callback)
{
    if (!callback || !callback->pDXGIContext || !callback->hSrcAllocation
            || callback->BroadcastContextCount > D3DDDI_MAX_BROADCAST_CONTEXT) return E_INVALIDARG;
    AcquireSRWLockExclusive(&native_present_lock);
    NativeDevice *device = native_present_devices;
    while (device && device->runtime_device != runtime_device) device = device->next_presenting;
    if (!device)
    {
        ReleaseSRWLockExclusive(&native_present_lock);
        return E_INVALIDARG;
    }
    device->present_context = static_cast<D3DKMT_HANDLE>(reinterpret_cast<ULONG_PTR>(callback->hContext));
    NativePresentContext *context = device->pending_present;
    if (context && reinterpret_cast<ULONG_PTR>(callback->pDXGIContext) != device->present_token) context = NULL;
    const bool complete = context && context->thread == GetCurrentThreadId();
    if (reinterpret_cast<ULONG_PTR>(callback->pDXGIContext) == device->present_token) device->present_answered = true;
    for (NativePublishRecord **link = &device->unanswered; *link; link = &(*link)->next_unanswered)
    {
        NativePublishRecord *record = *link;
        if (record->token != reinterpret_cast<ULONG_PTR>(callback->pDXGIContext)) continue;
        *link = record->next_unanswered;
        record->waits_for_answer = false;
        device->enqueue_event(runtime_device, record->completion);
        break;
    }
    HRESULT hr = S_OK;
    if (context && context->answered && !complete) hr = E_INVALIDARG;
    else if (context && !context->answered)
    {
        /* An older driver's structure ends after these members. */
        context->answer.hSrcAllocation = callback->hSrcAllocation;
        context->answer.hDstAllocation = callback->hDstAllocation;
        context->answer.hContext = callback->hContext;
        context->answer.BroadcastContextCount = callback->BroadcastContextCount;
        for (UINT i = 0; i < callback->BroadcastContextCount; ++i)
            context->answer.BroadcastContext[i] = callback->BroadcastContext[i];
        context->answered = true;
        WakeAllConditionVariable(&native_present_answered);
    }
    if (complete) context->completed = true;
    ReleaseSRWLockExclusive(&native_present_lock);
    return complete ? NativeCompletePresent(context, callback) : hr;
}

HRESULT NativeSwapChain::PresentMeasured(UINT interval, UINT flags, const DXGI_PRESENT_PARAMETERS *parameters)
{
    NativeLock guard(device);
    latency_queued = false;
    /* The window, the mode or the device can have changed during the wait for the display. */
    HRESULT valid = CheckRequest(interval, flags, parameters);
    if (valid != S_OK) return valid;
    if (flags & DXGI_PRESENT_TEST)
    {
        if (!primary) return S_OK;
        D3DKMT_CHECKVIDPNEXCLUSIVEOWNERSHIP check = {};
        D3DKMT_HANDLE close_handle = 0;
        if (cross_adapter_primary)
        {
            D3DKMT_OPENADAPTERFROMLUID open = {};
            open.AdapterLuid = primary_adapter_luid;
            NTSTATUS open_status = D3DKMTOpenAdapterFromLuid(&open);
            if (open_status < 0) return StatusToHresult(open_status);
            check.hAdapter = open.hAdapter;
            close_handle = open.hAdapter;
        }
        else
            check.hAdapter = device->km_adapter;
        check.VidPnSourceId = primary_source;
        NTSTATUS status = D3DKMTCheckVidPnExclusiveOwnership(&check);
        if (close_handle)
        {
            D3DKMT_CLOSEADAPTER close = {};
            close.hAdapter = close_handle;
            D3DKMTCloseAdapter(&close);
        }
        if (status == STATUS_GRAPHICS_PRESENT_OCCLUDED) return DXGI_STATUS_OCCLUDED;
        if (status == STATUS_SUCCESS) return S_OK;
        return status < 0 ? StatusToHresult(status) : E_UNEXPECTED;
    }
    bool sequence = !(flags & DXGI_PRESENT_DO_NOT_SEQUENCE);
    if (!sequence && !present_count) return S_OK;
    if (device->null_render)
    {
        first_frame = false;
        statistics.Presented(++present_count, DxgiIsFlipEffect(desc.SwapEffect), interval);
        if (sequence && (desc.SwapEffect == DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL || desc.SwapEffect == DXGI_SWAP_EFFECT_FLIP_DISCARD))
        {
            ID3D11RenderTargetView *targets[8];
            for (UINT i = 0; i < 8; ++i)
            {
                NativeRenderTargetView *view = static_cast<NativeRenderTargetView *>(device->context->render_targets[i]);
                targets[i] = view && view->texture == buffers[0] ? NULL : view;
            }
            NativeStateBypass(device->context)->OMSetRenderTargets(8, targets, NULL);
        }
        return S_OK;
    }
    if (!primary && !exclusive && sequence)
    {
        NativeWaitPendingRelease(buffers[0]);
        HRESULT hr = CarryForward(parameters);
        if (FAILED(hr)) return hr;
        hr = Scroll(parameters);
        if (FAILED(hr)) return hr;
        if (transports[0])
            hr = FillTransport(flags, parameters);
        /* The next buffer becomes the back buffer. With three or more, DWM
         * frees it without this present, so a caller that may not block is
         * refused until one it can use is free. A two-buffer chain frees it by presenting. */
        else if ((flags & DXGI_PRESENT_DO_NOT_WAIT) && BuffersBusy(interval))
            hr = DXGI_ERROR_WAS_STILL_DRAWING;
        if (FAILED(hr)) return hr;
    }
    const DWM_DX_DIRTY dirty = present_lost ? DWM_DX_DIRTY{} : NativePresentDirty(desc, parameters);
    present_lost = true;
    bool direct = false;
    NativeTexture2D *source = transport && !exclusive ? transport : buffers[sequence ? 0 : desc.BufferCount - 1];
    NativeWaitPendingRelease(source);
    D3DKMT_HANDLE source_allocation = 0;
    if (exclusive)
    {
        device->BeginCall();
        if (resolved)
        {
            device->context->ResolveSubresource(resolved, 0, source, 0, desc.Format);
            source = resolved;
        }
        WaitPrimaryShown(ARRAYSIZE(scanout));
        HRESULT hr = FillScanout(source, scanout[scanout_next]);
        if (FAILED(hr)) return hr;
        source = scanout[scanout_next];
        source_allocation = scanout_allocation[scanout_next];
    }
    else if (!primary)
    {
        if (!device->get_single_allocation) return DXGI_ERROR_UNSUPPORTED;
        HRESULT hr = device->get_single_allocation(device->runtime_device, source->runtime_handle.handle, &source_allocation);
        if (FAILED(hr)) return hr;
        if (!source_allocation) return DXGI_ERROR_INVALID_CALL;
    }
    NativePresentContext context = {this, interval, flags, parameters, source_allocation, false, false, E_FAIL};
    DXGI_DDI_ARG_PRESENT args = {};
    args.hDevice = reinterpret_cast<DXGI_DDI_HDEVICE>(device->driver_device.pDrvPrivate);
    args.hSurfaceToPresent = reinterpret_cast<DXGI_DDI_HRESOURCE>(source->handle.pDrvPrivate);
    if (exclusive || primary) args.Flags.Flip = 1;
    else args.Flags.Blt = 1;
    args.FlipInterval = static_cast<DXGI_DDI_FLIP_INTERVAL_TYPE>(interval);
    device->BeginCall();
    ULONGLONG trace_driver_start = NativeTraceNow();
    args.pDXGIContext = NativeBeginPresent(device, &context);
    HRESULT hr = NativeDriverPresent(device, &args);
    const bool shown_by_driver = primary || exclusive;
    /* Nothing else says when a software driver has finished a frame for DWM. */
    const bool needs_answer = shown_by_driver || device->software_render;
    const bool answered = NativeEndPresent(device,
            needs_answer && hr == S_OK && SUCCEEDED(device->operation_error) ? NATIVE_PRESENT_ANSWER_LIMIT : 0);
    trace_driver += NativeTraceNow() - trace_driver_start;
    if (FAILED(hr)) return hr;
    if (FAILED(device->operation_error)) return device->operation_error;
    if (hr != S_OK) return hr;
    if (answered && !context.completed) NativeCompletePresent(&context, &context.answer);
    else if (!answered && !needs_answer)
    {
        context.composed = true;
        context.result = S_OK;
    }
    else if (!answered)
    {
        ERR("The driver did not answer a present within %u ms.\n", NATIVE_PRESENT_ANSWER_LIMIT);
        /* An application gets S_OK, as on Windows 11; DWM has to know that its frame is not on the display. */
        if (!primary) context.result = S_OK;
    }
    const bool dropped = needs_answer && !primary && !answered;
    /* Drivers may return S_OK after a nonfatal callback result. A suspended
     * output did not present a frame and must not advance buffer identities. */
    if (context.result != S_OK) return context.result;
    if (!dropped && (shown_by_driver ? !context.submitted : !context.composed)) return E_FAIL;
    if (exclusive && !dropped)
    {
        capture.Presented(source);
        scanout_next = (scanout_next + 1) % ARRAYSIZE(scanout);
    }
    if (!primary && !exclusive && sequence)
    {
        transport_valid = transport != NULL;
        if (dropped) send_lost = true;
        else if (composition)
        {
            hr = PublishDComp(source);
            if (FAILED(hr)) return hr;
        }
        else if (window)
        {
            NativeTexture2D *region = source;
            direct = BeginDirect();
            if (direct)
            {
                hr = CropSource(source, &region);
                if (SUCCEEDED(hr)) hr = WriteWindow(region);
            }
            else hr = ForeignAdapter() ? PublishForeign(source) : Publish(source, dirty, context.kernel_context, interval);
            if (FAILED(hr)) return hr;
        }
        if (!dropped) present_lost = direct;
    }
    first_frame = false;
    statistics.Presented(++present_count, DxgiIsFlipEffect(desc.SwapEffect), interval);
    if (desc.BufferCount > 1 && sequence && !resolved)
    {
        DXGI_DDI_HRESOURCE resources[16];
        HANDLE runtime_resources[16];
        for (UINT i = 0; i < desc.BufferCount; ++i)
        {
            resources[i] = reinterpret_cast<DXGI_DDI_HRESOURCE>(buffers[i]->handle.pDrvPrivate);
            runtime_resources[i] = buffers[i]->runtime_handle.handle;
        }
        DXGI_DDI_ARG_ROTATE_RESOURCE_IDENTITIES rotate = {args.hDevice, resources, desc.BufferCount};
        hr = device->dxgi_functions.pfnRotateResourceIdentities(&rotate);
        if (SUCCEEDED(hr)) hr = device->rotate_resources(device->runtime_device, runtime_resources, desc.BufferCount);
        if (FAILED(hr)) { device->removed.Set(DXGI_ERROR_DRIVER_INTERNAL_ERROR); return hr; }
        if (primary && desc.BufferCount > 1)
        {
            primary_slot = (primary_slot + 1) % desc.BufferCount;
            if (primary_slot < ARRAYSIZE(primary_in_flight) &&
                primary_in_flight[primary_slot])
            {
                WaitPrimaryShown(desc.BufferCount);
                primary_in_flight[primary_slot] = false;
            }
        }
        if (TakesAnyBuffer(interval) && desc.BufferCount + spare > 2)
        {
            hr = TakeFreeBuffer((flags & DXGI_PRESENT_DO_NOT_WAIT) ? 0 : 5000);
            if (FAILED(hr)) return hr;
        }
        back_damage[back_presents++ % ARRAYSIZE(back_damage)] = NativePresentDamage(desc, parameters);
        /* The application renders into the new back buffer once Present
         * returns, so DWM must have released that frame first. */
        if ((window || composition) && !transports[0] && !exclusive)
        {
            D3DKMT_HANDLE share = 0;
            HANDLE event = ReleaseEvent(buffers[0], &share);
            HANDLE scanout = ScanoutDone(share, NULL);
            if (event && (WaitForSingleObject(event, 0) != WAIT_OBJECT_0 ||
                          (scanout && WaitForSingleObject(scanout, 0) != WAIT_OBJECT_0)))
            {
                NativeWaitPendingRelease(buffers[0]);
                if ((!scanout || DuplicateHandle(GetCurrentProcess(), scanout, GetCurrentProcess(), &buffers[0]->pending_scanout,
                        SYNCHRONIZE, FALSE, 0)) && DuplicateHandle(GetCurrentProcess(), event, GetCurrentProcess(),
                        &buffers[0]->pending_release, SYNCHRONIZE, FALSE, 0))
                    InterlockedIncrement(&device->pending_releases);
                else
                {
                    if (buffers[0]->pending_scanout)
                    {
                        CloseHandle(buffers[0]->pending_scanout);
                        buffers[0]->pending_scanout = NULL;
                    }
                    if (scanout)
                    {
                        WaitForSingleObject(event, INFINITE);
                        WaitForSingleObject(scanout, INFINITE);
                    }
                    else
                    {
                        hr = WaitForRelease(buffers[0]);
                        if (FAILED(hr)) return hr;
                    }
                }
            }
        }
    }
    if (sequence && (desc.SwapEffect == DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL || desc.SwapEffect == DXGI_SWAP_EFFECT_FLIP_DISCARD))
    {
        ID3D11RenderTargetView *targets[8];
        for (UINT i = 0; i < 8; ++i)
        {
            NativeRenderTargetView *view = static_cast<NativeRenderTargetView *>(device->context->render_targets[i]);
            targets[i] = view && view->texture == buffers[0] ? NULL : view;
        }
        NativeStateBypass(device->context)->OMSetRenderTargets(8, targets, NULL);
    }
    return S_OK;
}

static UINT NativeVertexFormatSize(DXGI_FORMAT format)
{
    switch (format)
    {
        case DXGI_FORMAT_R32G32B32A32_FLOAT: case DXGI_FORMAT_R32G32B32A32_UINT: case DXGI_FORMAT_R32G32B32A32_SINT: return 16;
        case DXGI_FORMAT_R32G32B32_FLOAT: case DXGI_FORMAT_R32G32B32_UINT: case DXGI_FORMAT_R32G32B32_SINT: return 12;
        case DXGI_FORMAT_R16G16B16A16_FLOAT: case DXGI_FORMAT_R16G16B16A16_UNORM: case DXGI_FORMAT_R16G16B16A16_UINT:
        case DXGI_FORMAT_R16G16B16A16_SNORM: case DXGI_FORMAT_R16G16B16A16_SINT:
        case DXGI_FORMAT_R32G32_FLOAT: case DXGI_FORMAT_R32G32_UINT: case DXGI_FORMAT_R32G32_SINT: return 8;
        case DXGI_FORMAT_R10G10B10A2_UNORM: case DXGI_FORMAT_R10G10B10A2_UINT: case DXGI_FORMAT_R11G11B10_FLOAT:
        case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UINT: case DXGI_FORMAT_R8G8B8A8_SNORM: case DXGI_FORMAT_R8G8B8A8_SINT:
        case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8X8_UNORM:
        case DXGI_FORMAT_R16G16_FLOAT: case DXGI_FORMAT_R16G16_UNORM: case DXGI_FORMAT_R16G16_UINT:
        case DXGI_FORMAT_R16G16_SNORM: case DXGI_FORMAT_R16G16_SINT:
        case DXGI_FORMAT_R32_FLOAT: case DXGI_FORMAT_R32_UINT: case DXGI_FORMAT_R32_SINT: return 4;
        case DXGI_FORMAT_R8G8_UNORM: case DXGI_FORMAT_R8G8_UINT: case DXGI_FORMAT_R8G8_SNORM: case DXGI_FORMAT_R8G8_SINT:
        case DXGI_FORMAT_R16_FLOAT: case DXGI_FORMAT_R16_UNORM: case DXGI_FORMAT_R16_UINT: case DXGI_FORMAT_R16_SNORM: case DXGI_FORMAT_R16_SINT: return 2;
        case DXGI_FORMAT_R8_UNORM: case DXGI_FORMAT_R8_UINT: case DXGI_FORMAT_R8_SNORM: case DXGI_FORMAT_R8_SINT: return 1;
        default: return 0;
    }
}

static bool NativeTypedUavFormat(DXGI_FORMAT format)
{
    UINT size = NativeVertexFormatSize(format);
    return format == DXGI_FORMAT_A8_UNORM || (size && size != 12 && format != DXGI_FORMAT_B8G8R8A8_UNORM
            && format != DXGI_FORMAT_B8G8R8X8_UNORM);
}

static UINT NativeBufferFormatSize(DXGI_FORMAT format)
{
    /* These typed buffer formats are mandatory independently of the DDI's
     * optional BUFFER bit, just like the core vertex-input format set. */
    if (format == DXGI_FORMAT_B8G8R8A8_UNORM || format == DXGI_FORMAT_B8G8R8X8_UNORM) return 4;
    return NativeVertexFormatSize(format);
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateInputLayout(const D3D11_INPUT_ELEMENT_DESC *elements, UINT count,
        const void *code, SIZE_T length, ID3D11InputLayout **out)
{
    if (out) *out = NULL;
    if (!elements || count > D3D11_IA_VERTEX_INPUT_STRUCTURE_ELEMENT_COUNT || !code || !length) return E_INVALIDARG;
    if (!functions.pfnCalcPrivateElementLayoutSize || !functions.pfnCreateElementLayout || !functions.pfnDestroyElementLayout) return E_NOTIMPL;
    struct InputSignature
    {
        vkd3d_shader_signature value = {};
        ~InputSignature() { vkd3d_shader_free_shader_signature(&value); }
    } signature;
    vkd3d_shader_code bytecode = {code, length};
    int result = vkd3d_shader_parse_input_signature(&bytecode, &signature.value, NULL);
    if (result < 0) return result == VKD3D_ERROR_OUT_OF_MEMORY ? E_OUTOFMEMORY : E_INVALIDARG;
    D3D10DDIARG_INPUT_ELEMENT_DESC declarations[D3D11_IA_VERTEX_INPUT_STRUCTURE_ELEMENT_COUNT] = {};
    UINT offsets[32] = {}, slot_classes[32] = {}, step_rates[32] = {}, used = 0;
    /* These are optional vertex formats that typed buffers do not share. */
    auto packed = [](DXGI_FORMAT format) { return format == DXGI_FORMAT_B5G6R5_UNORM
            || format == DXGI_FORMAT_B5G5R5A1_UNORM || format == DXGI_FORMAT_B4G4R4A4_UNORM; };
    bool used_slots[32] = {}, provided[D3D11_IA_VERTEX_INPUT_STRUCTURE_ELEMENT_COUNT] = {};
    for (UINT i = 0; i < count; ++i)
    {
        const D3D11_INPUT_ELEMENT_DESC &input = elements[i];
        UINT size = packed(input.Format) ? 2 : NativeVertexFormatSize(input.Format), support = 0;
        SIZE_T name_length = input.SemanticName ? strlen(input.SemanticName) : 0;
        if (name_length && input.SemanticName[name_length - 1] >= '0' && input.SemanticName[name_length - 1] <= '9')
            return E_INVALIDARG;
        for (UINT j = 0; input.SemanticName && j < i; ++j)
            if (elements[j].SemanticIndex == input.SemanticIndex && !_stricmp(elements[j].SemanticName, input.SemanticName))
                return E_INVALIDARG;
        if (!input.SemanticName || !size || input.InputSlot >= 32
                || (input.InputSlotClass != D3D11_INPUT_PER_VERTEX_DATA && input.InputSlotClass != D3D11_INPUT_PER_INSTANCE_DATA)
                || (input.InputSlotClass == D3D11_INPUT_PER_VERTEX_DATA && input.InstanceDataStepRate)) return E_INVALIDARG;
        if (used_slots[input.InputSlot] && (slot_classes[input.InputSlot] != input.InputSlotClass
                || step_rates[input.InputSlot] != input.InstanceDataStepRate)) return E_INVALIDARG;
        used_slots[input.InputSlot] = true;
        slot_classes[input.InputSlot] = input.InputSlotClass;
        step_rates[input.InputSlot] = input.InstanceDataStepRate;
        if (FAILED(CheckFormatSupport(input.Format, &support)) || !(support & D3D11_FORMAT_SUPPORT_IA_VERTEX_BUFFER)) return E_INVALIDARG;
        UINT alignment = min(size, 4u);
        UINT offset = input.AlignedByteOffset == D3D11_APPEND_ALIGNED_ELEMENT
                ? (offsets[input.InputSlot] + alignment - 1) & ~(alignment - 1) : input.AlignedByteOffset;
        if (offset % alignment) return E_INVALIDARG;
        offsets[input.InputSlot] = offset + size;
        vkd3d_shader_signature_element *entry = vkd3d_shader_find_signature_element(&signature.value,
                input.SemanticName, input.SemanticIndex, 0);
        if (!entry) continue;
        UINT index = static_cast<UINT>(entry - signature.value.elements);
        if (index < D3D11_IA_VERTEX_INPUT_STRUCTURE_ELEMENT_COUNT) provided[index] = true;
        if (entry->sysval_semantic != VKD3D_SHADER_SV_NONE) continue;
        for (UINT j = 0; j < used; ++j)
            if (declarations[j].InputRegister == entry->register_index) return E_INVALIDARG;
        D3D10DDIARG_INPUT_ELEMENT_DESC &declaration = declarations[used++];
        declaration.InputSlot = input.InputSlot;
        declaration.AlignedByteOffset = offset;
        declaration.Format = input.Format;
        declaration.InputSlotClass = static_cast<D3D10_DDI_INPUT_CLASSIFICATION>(input.InputSlotClass);
        declaration.InstanceDataStepRate = input.InstanceDataStepRate;
        declaration.InputRegister = entry->register_index;
    }
    for (UINT i = 0; i < signature.value.element_count; ++i)
    {
        const vkd3d_shader_signature_element &entry = signature.value.elements[i];
        if (!_stricmp(entry.semantic_name, "SV_VertexID") || !_stricmp(entry.semantic_name, "SV_InstanceID")) continue;
        if (i >= D3D11_IA_VERTEX_INPUT_STRUCTURE_ELEMENT_COUNT || !provided[i]) return E_INVALIDARG;
    }
    if (!out) return S_FALSE;
    NativeLock guard(this);
    NativeInputLayout *layout = new NativeInputLayout(this);
    if (!layout) return E_OUTOFMEMORY;
    D3D10DDIARG_CREATEELEMENTLAYOUT args = {declarations, used};
    SIZE_T size = functions.pfnCalcPrivateElementLayoutSize(driver_device, &args);
    layout->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!layout->handle.pDrvPrivate) { layout->Release(); return E_OUTOFMEMORY; }
    D3D10DDI_HRTELEMENTLAYOUT runtime_layout = {layout};
    BeginCall();
    functions.pfnCreateElementLayout(driver_device, &args, layout->handle, runtime_layout);
    HRESULT hr = operation_error;
    if (FAILED(hr)) { layout->Release(); return hr; }
    layout->created = true;
    *out = layout;
    return S_OK;
}

static bool NativeBoundAsOutput(const NativeContext *context, ID3D11Resource *resource)
{
    for (UINT i = 0; i < 4; ++i)
        if (context->stream_outputs[i] == resource) return true;
    for (UINT i = 0; i < 8; ++i)
        if (NativeRange(context->render_targets[i]).resource == resource) return true;
    for (UINT i = 0, end = NativeSlotEnd(context->compute_uavs); i < end; ++i)
        if (NativeRange(context->compute_uavs[i]).resource == resource) return true;
    for (UINT i = 0, end = NativeSlotEnd(context->pixel_uavs); i < end; ++i)
        if (NativeRange(context->pixel_uavs[i]).resource == resource) return true;
    return false;
}

static void NativeUnbindBufferInputs(NativeContext *context, ID3D11Resource *resource)
{
    if (!resource) return;
    for (UINT i = 0; i < 32; ++i)
        if (context->vertex_buffers[i] == resource)
        {
            ID3D11Buffer *empty = NULL;
            UINT stride = context->vertex_strides[i], offset = context->vertex_offsets[i];
            context->IASetVertexBuffers(i, 1, &empty, &stride, &offset);
        }
    if (context->index_buffer == resource)
        context->IASetIndexBuffer(NULL, context->index_format, context->index_offset);
}

void STDMETHODCALLTYPE NativeContext::IASetVertexBuffers(UINT start, UINT count, ID3D11Buffer *const *buffers,
        const UINT *strides, const UINT *offsets)
{
    if (StateCallIgnored()) return;
    if (start > 32 || count > 32 - start || (buffers && count && (!strides || !offsets))
            || !device->functions.pfnIaSetVertexBuffers) return;
    NativeLock guard(device);
    D3D10DDI_HRESOURCE handles[32] = {};
    ID3D11Buffer *accepted[32] = {};
    UINT new_strides[32] = {}, new_offsets[32] = {};
    for (UINT i = 0; i < count; ++i)
    {
        new_strides[i] = strides ? strides[i] : 0;
        new_offsets[i] = offsets ? offsets[i] : 0;
        if (!buffers || !buffers[i]) continue;
        NativeBuffer *buffer = GetNativeBuffer(buffers[i], device);
        if (!buffer || !(buffer->desc.BindFlags & D3D11_BIND_VERTEX_BUFFER)
                || strides[i] > D3D11_REQ_MULTI_ELEMENT_STRUCTURE_SIZE_IN_BYTES) return;
        if (NativeBoundAsOutput(this, buffers[i])) continue;
        handles[i] = buffer->handle;
        accepted[i] = buffers[i];
    }
    if (deferred && !recording_disabled)
    {
        NativeCommandArray<ID3D11Buffer *> values(count, accepted);
        NativeCommandArray<UINT> copied_strides(count, new_strides), copied_offsets(count, new_offsets);
        if (Captured(values) && Captured(copied_strides) && Captured(copied_offsets))
            Record([=](NativeContext *context) { context->IASetVertexBuffers(start, count,
                    values.Data(), copied_strides.Data(), copied_offsets.Data()); });
    }
    if (!deferred) device->functions.pfnIaSetVertexBuffers(device->driver_device, start, count, handles, new_strides, new_offsets);
    for (UINT i = 0; i < count; ++i)
    {
        ReplaceObject(vertex_buffers[start + i], accepted[i]);
        vertex_strides[start + i] = new_strides[i];
        vertex_offsets[start + i] = new_offsets[i];
    }
}

void STDMETHODCALLTYPE NativeContext::IASetIndexBuffer(ID3D11Buffer *buffer, DXGI_FORMAT format, UINT offset)
{
    if (StateCallIgnored()) return;
    if (!device->functions.pfnIaSetIndexBuffer) return;
    NativeLock guard(device);
    D3D10DDI_HRESOURCE handle = {};
    if (buffer)
    {
        NativeBuffer *object = GetNativeBuffer(buffer, device);
        UINT alignment = format == DXGI_FORMAT_R16_UINT ? 2 : format == DXGI_FORMAT_R32_UINT ? 4 : 0;
        if (!object || !(object->desc.BindFlags & D3D11_BIND_INDEX_BUFFER) || !alignment || offset % alignment) return;
        if (NativeBoundAsOutput(this, buffer)) buffer = NULL;
        else handle = object->handle;
    }
    if (deferred && !recording_disabled)
    {
        NativeCommandRef<ID3D11Buffer> retained(buffer);
        Record([=](NativeContext *context) { context->IASetIndexBuffer(retained.Get(), format, offset); });
    }
    if (!deferred) device->functions.pfnIaSetIndexBuffer(device->driver_device, handle, format, offset);
    ReplaceObject(index_buffer, buffer);
    index_format = format;
    index_offset = offset;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateDepthStencilView(ID3D11Resource *resource,
        const D3D11_DEPTH_STENCIL_VIEW_DESC *input, ID3D11DepthStencilView **out)
{
    if (out) *out = NULL;
    NativeTextureInfo info;
    NativeTextureInfo *texture = GetNativeTexture(resource, this, &info);
    if (!texture || texture->dimension == D3D10DDIRESOURCE_TEXTURE3D
            || !(texture->desc.BindFlags & D3D11_BIND_DEPTH_STENCIL)) return E_INVALIDARG;
    if (!functions.pfnCalcPrivateDepthStencilViewSize || !functions.pfnCreateDepthStencilView
            || !functions.pfnDestroyDepthStencilView) return E_NOTIMPL;
    D3D11_DEPTH_STENCIL_VIEW_DESC desc;
    ZeroMemory(&desc, sizeof(desc));
    if (input) desc = *input;
    else
    {
        desc.Format = texture->desc.Format;
        if (texture->dimension == D3D10DDIRESOURCE_TEXTURE1D)
        {
            desc.ViewDimension = texture->desc.ArraySize > 1 ? D3D11_DSV_DIMENSION_TEXTURE1DARRAY : D3D11_DSV_DIMENSION_TEXTURE1D;
            desc.Texture1DArray.ArraySize = texture->desc.ArraySize;
        }
        else if (texture->desc.SampleDesc.Count > 1)
            desc.ViewDimension = texture->desc.ArraySize > 1 ? D3D11_DSV_DIMENSION_TEXTURE2DMSARRAY : D3D11_DSV_DIMENSION_TEXTURE2DMS;
        else
            desc.ViewDimension = texture->desc.ArraySize > 1 ? D3D11_DSV_DIMENSION_TEXTURE2DARRAY : D3D11_DSV_DIMENSION_TEXTURE2D;
        if (desc.ViewDimension == D3D11_DSV_DIMENSION_TEXTURE2DARRAY) desc.Texture2DArray.ArraySize = texture->desc.ArraySize;
        if (desc.ViewDimension == D3D11_DSV_DIMENSION_TEXTURE2DMSARRAY) desc.Texture2DMSArray.ArraySize = texture->desc.ArraySize;
    }
    if (desc.Flags & ~(D3D11_DSV_READ_ONLY_DEPTH | D3D11_DSV_READ_ONLY_STENCIL)) return E_INVALIDARG;
    if (desc.Flags && ddi10) return E_INVALIDARG;
    D3D11DDIARG_CREATEDEPTHSTENCILVIEW args = {};
    args.hDrvResource = texture->handle;
    args.Format = desc.Format == DXGI_FORMAT_UNKNOWN ? texture->desc.Format : desc.Format;
    args.Flags = desc.Flags;
    args.ResourceDimension = texture->dimension == D3D10DDIRESOURCE_TEXTURE1D
            ? D3D10DDIRESOURCE_TEXTURE1D : D3D10DDIRESOURCE_TEXTURE2D;
    if ((desc.ViewDimension == D3D11_DSV_DIMENSION_TEXTURE1D || desc.ViewDimension == D3D11_DSV_DIMENSION_TEXTURE1DARRAY)
            != (texture->dimension == D3D10DDIRESOURCE_TEXTURE1D)) return E_INVALIDARG;
    DXGI_FORMAT base_format = NativeDepthResourceFormat(args.Format);
    if (base_format == DXGI_FORMAT_UNKNOWN || (texture->desc.Format != args.Format
            && texture->desc.Format != base_format)) return E_INVALIDARG;
    switch (desc.ViewDimension)
    {
        case D3D11_DSV_DIMENSION_TEXTURE1D:
        case D3D11_DSV_DIMENSION_TEXTURE2D:
            if (texture->desc.SampleDesc.Count != 1) return E_INVALIDARG;
            args.Tex2D.MipSlice = desc.Texture2D.MipSlice;
            args.Tex2D.ArraySize = 1;
            break;
        case D3D11_DSV_DIMENSION_TEXTURE1DARRAY:
        case D3D11_DSV_DIMENSION_TEXTURE2DARRAY:
            if (texture->desc.SampleDesc.Count != 1) return E_INVALIDARG;
            if (!NativeViewSliceRange(desc.Texture2DArray.FirstArraySlice, desc.Texture2DArray.ArraySize,
                    texture->desc.ArraySize)) return E_INVALIDARG;
            args.Tex2D.MipSlice = desc.Texture2DArray.MipSlice;
            args.Tex2D.FirstArraySlice = desc.Texture2DArray.FirstArraySlice;
            args.Tex2D.ArraySize = desc.Texture2DArray.ArraySize;
            break;
        case D3D11_DSV_DIMENSION_TEXTURE2DMS:
            /* The MS view forms also accept single-sample resources. The
             * DDI describes the actual resource and selects mip zero. */
            args.Tex2D.ArraySize = 1;
            break;
        case D3D11_DSV_DIMENSION_TEXTURE2DMSARRAY:
            if (!NativeViewSliceRange(desc.Texture2DMSArray.FirstArraySlice, desc.Texture2DMSArray.ArraySize,
                    texture->desc.ArraySize)) return E_INVALIDARG;
            args.Tex2D.FirstArraySlice = desc.Texture2DMSArray.FirstArraySlice;
            args.Tex2D.ArraySize = desc.Texture2DMSArray.ArraySize;
            break;
        default: return E_INVALIDARG;
    }
    if (args.Tex2D.MipSlice >= texture->desc.MipLevels || !args.Tex2D.ArraySize
            || args.Tex2D.FirstArraySlice >= texture->desc.ArraySize
            || args.Tex2D.ArraySize > texture->desc.ArraySize - args.Tex2D.FirstArraySlice) return E_INVALIDARG;
    if (!out) return S_FALSE;
    NativeLock guard(this);
    NativeDepthView *view = new NativeDepthView(this);
    if (!view) return E_OUTOFMEMORY;
    view->texture = resource;
    NativeRetainResource(resource);
    view->resource_handle = texture->handle;
    view->desc = desc;
    view->desc.Format = args.Format;
    view->mip_slice = args.Tex2D.MipSlice;
    view->first_slice = args.Tex2D.FirstArraySlice;
    view->slice_count = args.Tex2D.ArraySize;
    SIZE_T size = functions.pfnCalcPrivateDepthStencilViewSize(driver_device, &args);
    view->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!view->handle.pDrvPrivate) { view->Release(); return E_OUTOFMEMORY; }
    D3D10DDI_HRTDEPTHSTENCILVIEW runtime_view = {view};
    BeginCall();
    functions.pfnCreateDepthStencilView(driver_device, &args, view->handle, runtime_view);
    HRESULT hr = operation_error;
    if (FAILED(hr)) { view->Release(); return hr; }
    view->created = true;
    *out = view;
    return S_OK;
}

void STDMETHODCALLTYPE NativeContext::ClearDepthStencilView(ID3D11DepthStencilView *input, UINT flags, FLOAT depth, UINT8 stencil)
{
    if (deferred)
    {
        NativeLock guard(device);
        NativeCommandRef<ID3D11DepthStencilView> retained(input);
        Record([=](NativeContext *context) { context->ClearDepthStencilView(retained.Get(), flags, depth, stencil); });
        return;
    }

    NativeDepthView *view = static_cast<NativeDepthView *>(input);
    if (!view || view->device != device || !device->functions.pfnClearDepthStencilView
            || (flags & ~(D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL))) return;
    NativeLock guard(device);
    device->functions.pfnClearDepthStencilView(device->driver_device, view->handle, flags, min(1.0f, max(0.0f, depth)), stencil);
}

template<class Interface>
static void NativeReturnObject(Interface *object, Interface **out)
{
    if (!out) return;
    *out = object;
    if (object) object->AddRef();
}

template<class Interface, UINT capacity>
static void NativeGetSlots(NativeDevice *device, Interface *const (&slots)[capacity], UINT start, UINT count, Interface **out)
{
    if (!out || start > capacity || count > capacity - start) return;
    NativeLock guard(device);
    for (UINT i = 0; i < count; ++i) NativeReturnObject(slots[start + i], out + i);
}

#define NATIVE_STAGE_GETTERS(Prefix, Stage, Interface, Shader) \
void STDMETHODCALLTYPE NativeContext::Prefix##GetConstantBuffers(UINT start, UINT count, ID3D11Buffer **out) { NativeGetSlots(device, constant_buffers[Stage], start, count, out); } \
void STDMETHODCALLTYPE NativeContext::Prefix##GetShaderResources(UINT start, UINT count, ID3D11ShaderResourceView **out) { NativeGetSlots(device, shader_resources[Stage], start, count, out); } \
void STDMETHODCALLTYPE NativeContext::Prefix##GetSamplers(UINT start, UINT count, ID3D11SamplerState **out) \
{ if (Stage == 1 && StateCallIgnored()) return; NativeGetSlots(device, samplers[Stage], start, count, out); } \
void STDMETHODCALLTYPE NativeContext::Prefix##GetShader(Interface **out, ID3D11ClassInstance **, UINT *count) \
{ NativeLock guard(device); NativeReturnObject(Shader, out); if (count) *count = 0; }
NATIVE_STAGE_GETTERS(VS, 0, ID3D11VertexShader, vertex_shader)
NATIVE_STAGE_GETTERS(PS, 1, ID3D11PixelShader, pixel_shader)
NATIVE_STAGE_GETTERS(GS, 2, ID3D11GeometryShader, geometry_shader)
NATIVE_STAGE_GETTERS(HS, 3, ID3D11HullShader, hull_shader)
NATIVE_STAGE_GETTERS(DS, 4, ID3D11DomainShader, domain_shader)
NATIVE_STAGE_GETTERS(CS, 5, ID3D11ComputeShader, compute_shader)
#undef NATIVE_STAGE_GETTERS

void STDMETHODCALLTYPE NativeContext::IAGetInputLayout(ID3D11InputLayout **out) { NativeLock guard(device); NativeReturnObject(input_layout, out); }
void STDMETHODCALLTYPE NativeContext::IAGetVertexBuffers(UINT start, UINT count, ID3D11Buffer **out, UINT *strides, UINT *offsets)
{
    if (start > 32 || count > 32 - start) return;
    NativeLock guard(device);
    for (UINT i = 0; i < count; ++i)
    {
        if (out) NativeReturnObject(vertex_buffers[start + i], out + i);
        if (strides) strides[i] = vertex_strides[start + i];
        if (offsets) offsets[i] = vertex_offsets[start + i];
    }
}
void STDMETHODCALLTYPE NativeContext::IAGetIndexBuffer(ID3D11Buffer **out, DXGI_FORMAT *format, UINT *offset)
{
    NativeLock guard(device);
    NativeReturnObject(index_buffer, out);
    if (format) *format = index_format;
    if (offset) *offset = index_offset;
}
void STDMETHODCALLTYPE NativeContext::IAGetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY *out) { if (out) { NativeLock guard(device); *out = topology; } }
void STDMETHODCALLTYPE NativeContext::OMGetRenderTargets(UINT count, ID3D11RenderTargetView **targets, ID3D11DepthStencilView **depth)
{
    if (count > 8) return;
    NativeLock guard(device);
    if (targets) for (UINT i = 0; i < count; ++i) NativeReturnObject(render_targets[i], targets + i);
    NativeReturnObject(depth_view, depth);
}
void STDMETHODCALLTYPE NativeContext::OMGetBlendState(ID3D11BlendState **out, FLOAT factors[4], UINT *mask)
{
    NativeLock guard(device);
    NativeReturnObject(blend_state, out);
    if (factors) memcpy(factors, blend_factor, sizeof(blend_factor));
    if (mask) *mask = sample_mask;
}
void STDMETHODCALLTYPE NativeContext::OMGetDepthStencilState(ID3D11DepthStencilState **out, UINT *reference)
{
    NativeLock guard(device);
    NativeReturnObject(depth_stencil_state, out);
    if (reference) *reference = stencil_ref;
}
void STDMETHODCALLTYPE NativeContext::RSGetState(ID3D11RasterizerState **out) { NativeLock guard(device); NativeReturnObject(rasterizer_state, out); }
void STDMETHODCALLTYPE NativeContext::RSGetViewports(UINT *count, D3D11_VIEWPORT *out)
{
    if (!count) return;
    NativeLock guard(device);
    if (out)
    {
        UINT copied = min(*count, viewport_count);
        memcpy(out, viewports, copied * sizeof(*out));
        if (*count > copied) ZeroMemory(out + copied, (*count - copied) * sizeof(*out));
    }
    *count = viewport_count;
}
void STDMETHODCALLTYPE NativeContext::RSGetScissorRects(UINT *count, D3D11_RECT *out)
{
    if (!count) return;
    NativeLock guard(device);
    if (out)
    {
        UINT copied = min(*count, scissor_count);
        memcpy(out, scissors, copied * sizeof(*out));
        if (*count > copied) ZeroMemory(out + copied, (*count - copied) * sizeof(*out));
    }
    *count = scissor_count;
}

#include "native_uav.inl"
#include "native_commands.inl"
#include "native_device5.inl"

static void NativeDropFence(NativeFence *fence)
{
    fence->Drop();
}

/* The fence would keep its device alive, so the device holds it privately. */
extern "C" HRESULT d3d11_native_device_attach_on12(ID3D11Device *device, IUnknown *on12, ID3D11Fence *fence)
{
    ID3D11Device *found = NULL;
    if (FAILED(device->QueryInterface(NativeDevicePrivateGuid, reinterpret_cast<void **>(&found))))
        return E_NOINTERFACE;
    NativeDevice *native = static_cast<NativeDevice *>(found);
    HRESULT hr = S_OK;
    {
        NativeLock guard(native);
        if (native->on12) hr = E_FAIL;
        else
        {
            native->on12 = on12;
            native->on12_fence = static_cast<NativeFence *>(fence);
            native->on12_fence->Retain();
        }
    }
    found->Release();
    return hr;
}

template<class Object> static void NativeDescribeWrapped(Object *object, const D3D11_RESOURCE_FLAGS *flags)
{
    if (flags)
    {
        object->desc.BindFlags = flags->BindFlags;
        object->desc.CPUAccessFlags = flags->CPUAccessFlags;
    }
    object->desc.MiscFlags = flags ? flags->MiscFlags : 0;
}

extern "C" HRESULT d3d11_native_open_wrapped(ID3D11Device *device, HANDLE shared, REFIID iid, void **out)
{
    ID3D11Device *found = NULL;
    if (FAILED(device->QueryInterface(NativeDevicePrivateGuid, reinterpret_cast<void **>(&found)))) return E_NOINTERFACE;
    HRESULT hr = static_cast<NativeDevice *>(found)->OpenSharedTexture(shared, 0, iid, out, true);
    found->Release();
    return hr;
}

extern "C" void d3d11_native_describe_wrapped(ID3D11Resource *resource, const D3D11_RESOURCE_FLAGS *flags)
{
    D3D11_RESOURCE_DIMENSION dimension;
    resource->GetType(&dimension);
    switch (dimension)
    {
        case D3D11_RESOURCE_DIMENSION_BUFFER:
            NativeDescribeWrapped(static_cast<NativeBuffer *>(resource), flags);
            if (flags) static_cast<NativeBuffer *>(resource)->desc.StructureByteStride = flags->StructureByteStride;
            break;
        case D3D11_RESOURCE_DIMENSION_TEXTURE1D:
            NativeDescribeWrapped(static_cast<NativeTexture1D *>(resource), flags);
            break;
        case D3D11_RESOURCE_DIMENSION_TEXTURE2D:
            NativeDescribeWrapped(static_cast<NativeTexture2D *>(resource), flags);
            break;
        case D3D11_RESOURCE_DIMENSION_TEXTURE3D:
            NativeDescribeWrapped(static_cast<NativeTexture3D *>(resource), flags);
            break;
        default:
            break;
    }
}
#include "native_d3d10.inl"
#include "native_video.inl"
