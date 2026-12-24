/*
 * PROJECT:     LiberNT Direct3D 11 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Direct3D 11 on 12 device over the native Direct3D 11 runtime
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include <windows.h>
#include <d3d11_4.h>
#include <d3d12.h>
#include <d3d11on12.h>
#include <dxgi1_4.h>
#include <wine/debug.h>
#include <assert.h>

WINE_DEFAULT_DEBUG_CHANNEL(d3d11);

extern "C" HRESULT d3d11_native_device_attach_on12(ID3D11Device *device, IUnknown *on12, ID3D11Fence *fence);
extern "C" HRESULT d3d11_native_open_wrapped(ID3D11Device *device, HANDLE shared, REFIID iid, void **out);
extern "C" void d3d11_native_describe_wrapped(ID3D11Resource *resource, const D3D11_RESOURCE_FLAGS *flags);

static const GUID NativeOn12WrapGuid =
    { 0x6f1e5a3c, 0x2b7d, 0x4c41, { 0x9a, 0x0e, 0x51, 0x8d, 0x3c, 0x72, 0xb4, 0x16 } };
static const GUID Native12LegacyShareGuid =
    { 0xb76833be, 0x2939, 0x4a19, { 0x81, 0x2a, 0xc4, 0xd6, 0xb4, 0x80, 0x1a, 0x6c } };

/* One Direct3D 12 resource seen through a Direct3D 11 one. A resource whose heap cannot be opened by the Direct3D 11
 * device is mirrored by a shareable twin, copied on the application's queue at each change of owner. */
class NativeOn12Wrap final : public IUnknown
{
    LONG references = 1;
public:
    ID3D12Resource *resource = NULL;
    ID3D12Resource *twin = NULL;
    ID3D12CommandAllocator *allocator = NULL;
    ID3D12GraphicsCommandList *list = NULL;
    ID3D12Fence *fence = NULL;
    UINT64 recorded = 0; /* the fence value reached once the last recorded commands are done */
    D3D12_RESOURCE_STATES input = D3D12_RESOURCE_STATE_COMMON, output = D3D12_RESOURCE_STATE_COMMON;
    bool unwrapped = false;

    virtual ~NativeOn12Wrap()
    {
        Finish();
        if (list) list->Release();
        if (allocator) allocator->Release();
        if (twin) twin->Release();
        if (resource) resource->Release();
        if (fence) fence->Release();
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override
    {
        if (!out) return E_POINTER;
        *out = NULL;
        if (!IsEqualGUID(iid, IID_IUnknown)) return E_NOINTERFACE;
        *out = static_cast<IUnknown *>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&references); }
    ULONG STDMETHODCALLTYPE Release() override
    {
        LONG count = InterlockedDecrement(&references);
        assert(count >= 0);
        if (!count) delete this;
        return count;
    }
    void Finish()
    {
        if (recorded && fence->GetCompletedValue() < recorded) fence->SetEventOnCompletion(recorded, NULL);
    }
    HRESULT Begin()
    {
        HRESULT hr = S_OK;
        if (!list)
        {
            ID3D12Device *device = NULL;
            hr = resource->GetDevice(IID_ID3D12Device, reinterpret_cast<void **>(&device));
            if (SUCCEEDED(hr))
                hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_ID3D12CommandAllocator,
                        reinterpret_cast<void **>(&allocator));
            if (SUCCEEDED(hr))
                hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator, NULL,
                        IID_ID3D12GraphicsCommandList, reinterpret_cast<void **>(&list));
            if (device) device->Release();
            return hr;
        }
        Finish();
        hr = allocator->Reset();
        return SUCCEEDED(hr) ? list->Reset(allocator, NULL) : hr;
    }
    void Transition(ID3D12Resource *object, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
    {
        if (before == after) return;
        D3D12_RESOURCE_BARRIER barrier = {};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = object;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore = before;
        barrier.Transition.StateAfter = after;
        list->ResourceBarrier(1, &barrier);
    }
    void Copy(ID3D12Resource *target, D3D12_RESOURCE_STATES target_before, D3D12_RESOURCE_STATES target_after,
            ID3D12Resource *source, D3D12_RESOURCE_STATES source_state)
    {
        D3D12_RESOURCE_STATES reading = source_state & D3D12_RESOURCE_STATE_COPY_SOURCE ? source_state
                : D3D12_RESOURCE_STATE_COPY_SOURCE;
        Transition(target, target_before, D3D12_RESOURCE_STATE_COPY_DEST);
        Transition(source, source_state, reading);
        list->CopyResource(target, source);
        Transition(source, reading, source_state);
        Transition(target, D3D12_RESOURCE_STATE_COPY_DEST, target_after);
    }
};

class NativeOn12 final : public ID3D11On12Device2
{
public:
    ID3D11Device *device11 = NULL;
    ID3D12Device *device12 = NULL;
    ID3D12CommandQueue *queue12 = NULL;
    /* Both runtimes advance this fence; its values grow in the order of the ownership changes. */
    ID3D12Fence *fence = NULL;
    ID3D11Fence *fence11 = NULL; /* held by the device */
    UINT64 fence_value = 0;
    CRITICAL_SECTION lock;

    NativeOn12() { InitializeCriticalSection(&lock); }
    ~NativeOn12()
    {
        if (fence) fence->Release();
        if (queue12) queue12->Release();
        if (device12) device12->Release();
        DeleteCriticalSection(&lock);
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override
    {
        if (!out) return E_POINTER;
        if (IsEqualGUID(iid, IID_ID3D11On12Device) || IsEqualGUID(iid, IID_ID3D11On12Device1)
                || IsEqualGUID(iid, IID_ID3D11On12Device2))
        {
            *out = static_cast<ID3D11On12Device2 *>(this);
            device11->AddRef();
            return S_OK;
        }
        return device11->QueryInterface(iid, out);
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return device11->AddRef(); }
    ULONG STDMETHODCALLTYPE Release() override { return device11->Release(); }

    /* Direct3D 12 work queued so far completes before Direct3D 11 work submitted from now on. */
    void HandTo11(UINT64 value)
    {
        ID3D11DeviceContext *context = NULL;
        ID3D11DeviceContext4 *context4 = NULL;
        if (FAILED(queue12->Signal(fence, value))) return;
        device11->GetImmediateContext(&context);
        HRESULT hr = context->QueryInterface(IID_ID3D11DeviceContext4, reinterpret_cast<void **>(&context4));
        if (SUCCEEDED(hr)) hr = context4->Wait(fence11, value);
        if (FAILED(hr)) fence->SetEventOnCompletion(value, NULL);
        if (context4) context4->Release();
        context->Release();
    }

    /* Direct3D 11 work recorded so far completes before commands executed on the queue from now on. */
    HRESULT HandTo12(ID3D12CommandQueue *queue, UINT64 value)
    {
        ID3D11DeviceContext *context = NULL;
        ID3D11DeviceContext4 *context4 = NULL;
        device11->GetImmediateContext(&context);
        HRESULT hr = context->QueryInterface(IID_ID3D11DeviceContext4, reinterpret_cast<void **>(&context4));
        if (SUCCEEDED(hr)) hr = context4->Signal(fence11, value);
        if (SUCCEEDED(hr)) hr = queue->Wait(fence, value);
        if (context4) context4->Release();
        context->Release();
        return hr;
    }

    static NativeOn12Wrap *Wrap(ID3D11Resource *resource)
    {
        NativeOn12Wrap *wrap = NULL;
        UINT size = sizeof(wrap);
        if (!resource || FAILED(resource->GetPrivateData(NativeOn12WrapGuid, &size, &wrap))) return NULL;
        return wrap;
    }

    HRESULT Execute(ID3D12GraphicsCommandList *list)
    {
        HRESULT hr = list->Close();
        ID3D12CommandList *lists[] = { list };
        if (SUCCEEDED(hr)) queue12->ExecuteCommandLists(1, lists);
        return hr;
    }

    HRESULT Acquire(NativeOn12Wrap *wrap, D3D12_RESOURCE_STATES from, UINT64 value)
    {
        /* A resource shared with its twin starts every ownership by Direct3D 11 in its input state. */
        if (!wrap->twin && from == wrap->input) return S_OK;
        HRESULT hr = wrap->Begin();
        if (FAILED(hr)) return hr;
        wrap->Transition(wrap->resource, from, wrap->input);
        if (wrap->twin)
            wrap->Copy(wrap->twin, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COMMON, wrap->resource, wrap->input);
        if (SUCCEEDED(hr = Execute(wrap->list))) wrap->recorded = value;
        return hr;
    }

    HRESULT Give(NativeOn12Wrap *wrap, D3D12_RESOURCE_STATES to, UINT64 value)
    {
        if (!wrap->twin && wrap->input == to) return S_OK;
        HRESULT hr = wrap->Begin();
        if (FAILED(hr)) return hr;
        if (wrap->twin)
            wrap->Copy(wrap->resource, wrap->input, to, wrap->twin, D3D12_RESOURCE_STATE_COMMON);
        else
            wrap->Transition(wrap->resource, wrap->input, to);
        if (SUCCEEDED(hr = Execute(wrap->list))) wrap->recorded = value;
        return hr;
    }

    HRESULT Open(ID3D12Resource *resource, REFIID iid, void **out)
    {
        UINT legacy = 0, legacy_size = sizeof(legacy);
        HANDLE shared = NULL;

        if (SUCCEEDED(resource->GetPrivateData(Native12LegacyShareGuid, &legacy_size, &legacy)) && legacy)
            return device11->OpenSharedResource(reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(legacy)), iid, out);
        HRESULT hr = device12->CreateSharedHandle(resource, NULL, GENERIC_ALL, NULL, &shared);
        if (FAILED(hr)) return hr;
        hr = d3d11_native_open_wrapped(device11, shared, iid, out);
        CloseHandle(shared);
        return hr;
    }

    HRESULT STDMETHODCALLTYPE CreateWrappedResource(IUnknown *resource, const D3D11_RESOURCE_FLAGS *flags,
            D3D12_RESOURCE_STATES input_state, D3D12_RESOURCE_STATES output_state, REFIID iid, void **out) override
    {
        NativeOn12Wrap *wrap = NULL;
        ID3D11Resource *wrapped = NULL;
        ID3D12Resource *resource12 = NULL;

        if (!resource || !out) return E_INVALIDARG;
        *out = NULL;
        if (FAILED(resource->QueryInterface(IID_ID3D12Resource, reinterpret_cast<void **>(&resource12))))
            return E_INVALIDARG;
        D3D12_RESOURCE_DESC desc = resource12->GetDesc();
        if (flags && (((flags->BindFlags & D3D11_BIND_RENDER_TARGET) && !(desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET))
                || ((flags->BindFlags & D3D11_BIND_DEPTH_STENCIL) && !(desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL))
                || ((flags->BindFlags & D3D11_BIND_UNORDERED_ACCESS) && !(desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))
                || ((flags->BindFlags & D3D11_BIND_SHADER_RESOURCE) && (desc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))))
        {
            resource12->Release();
            return E_INVALIDARG;
        }
        if (!(wrap = new NativeOn12Wrap()))
        {
            resource12->Release();
            return E_OUTOFMEMORY;
        }
        wrap->resource = resource12;
        wrap->fence = fence;
        fence->AddRef();
        wrap->input = input_state;
        wrap->output = output_state;
        HRESULT hr = Open(resource12, IID_ID3D11Resource, reinterpret_cast<void **>(&wrapped));
        if (FAILED(hr))
        {
            D3D12_HEAP_PROPERTIES heap = {};
            D3D12_HEAP_FLAGS heap_flags;
            if (SUCCEEDED(resource12->GetHeapProperties(&heap, &heap_flags)) && heap.Type != D3D12_HEAP_TYPE_DEFAULT)
            {
                /* TODO: resources of upload, readback and custom heaps, whose state cannot change */
                wrap->Release();
                return E_INVALIDARG;
            }
            heap = {};
            heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            desc.Alignment = 0;
            if (desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER) desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
            hr = device12->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_SHARED, &desc, D3D12_RESOURCE_STATE_COMMON, NULL,
                    IID_ID3D12Resource, reinterpret_cast<void **>(&wrap->twin));
            if (SUCCEEDED(hr)) hr = Open(wrap->twin, IID_ID3D11Resource, reinterpret_cast<void **>(&wrapped));
        }
        if (SUCCEEDED(hr)) hr = wrapped->QueryInterface(iid, out);
        if (SUCCEEDED(hr))
        {
            d3d11_native_describe_wrapped(wrapped, flags);
            hr = wrapped->SetPrivateDataInterface(NativeOn12WrapGuid, wrap);
            if (SUCCEEDED(hr))
            {
                EnterCriticalSection(&lock);
                UINT64 value = ++fence_value;
                hr = Acquire(wrap, input_state, value);
                HandTo11(value);
                LeaveCriticalSection(&lock);
            }
            if (FAILED(hr))
            {
                static_cast<IUnknown *>(*out)->Release();
                *out = NULL;
            }
        }
        if (wrapped) wrapped->Release();
        wrap->Release();
        return hr;
    }

    void STDMETHODCALLTYPE ReleaseWrappedResources(ID3D11Resource *const *resources, UINT count) override
    {
        if (!count) return;
        EnterCriticalSection(&lock);
        if (FAILED(HandTo12(queue12, ++fence_value))) WARN("The queue does not wait for Direct3D 11 work.\n");
        UINT64 value = ++fence_value;
        for (UINT i = 0; i < count; ++i)
        {
            NativeOn12Wrap *wrap = Wrap(resources[i]);
            if (!wrap) continue;
            HRESULT hr = Give(wrap, wrap->output, value);
            if (FAILED(hr)) WARN("Failed to release wrapped resource %p, hr %#lx.\n", resources[i], hr);
            wrap->Release();
        }
        queue12->Signal(fence, value);
        LeaveCriticalSection(&lock);
    }

    void STDMETHODCALLTYPE AcquireWrappedResources(ID3D11Resource *const *resources, UINT count) override
    {
        if (!count) return;
        EnterCriticalSection(&lock);
        UINT64 value = ++fence_value;
        for (UINT i = 0; i < count; ++i)
        {
            NativeOn12Wrap *wrap = Wrap(resources[i]);
            if (!wrap) continue;
            HRESULT hr = Acquire(wrap, wrap->input, value);
            if (FAILED(hr)) WARN("Failed to acquire wrapped resource %p, hr %#lx.\n", resources[i], hr);
            wrap->Release();
        }
        HandTo11(value);
        LeaveCriticalSection(&lock);
    }

    HRESULT STDMETHODCALLTYPE GetD3D12Device(REFIID iid, ID3D12Device **out) override
    {
        if (!out) return E_INVALIDARG;
        return device12->QueryInterface(iid, reinterpret_cast<void **>(out));
    }

    HRESULT STDMETHODCALLTYPE UnwrapUnderlyingResource(ID3D11Resource *resource, ID3D12CommandQueue *queue, REFIID iid,
            void **out) override
    {
        if (out) *out = NULL;
        if (!resource || !queue || !out) return E_INVALIDARG;
        D3D11_RESOURCE_DIMENSION dimension;
        resource->GetType(&dimension);
        if (dimension == D3D11_RESOURCE_DIMENSION_BUFFER) return E_INVALIDARG;
        NativeOn12Wrap *wrap = Wrap(resource);
        /* TODO: resources created by the Direct3D 11 device itself, which have no Direct3D 12 object */
        if (!wrap) return E_NOTIMPL;
        EnterCriticalSection(&lock);
        HRESULT hr = wrap->unwrapped ? E_INVALIDARG : HandTo12(queue12, ++fence_value);
        if (SUCCEEDED(hr))
        {
            UINT64 value = ++fence_value;
            hr = Give(wrap, D3D12_RESOURCE_STATE_COMMON, value);
            if (SUCCEEDED(hr)) hr = queue12->Signal(fence, value);
            if (SUCCEEDED(hr) && queue != queue12) hr = queue->Wait(fence, value);
            if (SUCCEEDED(hr)) hr = wrap->resource->QueryInterface(iid, out);
            if (SUCCEEDED(hr)) wrap->unwrapped = true;
        }
        LeaveCriticalSection(&lock);
        wrap->Release();
        return hr;
    }

    HRESULT STDMETHODCALLTYPE ReturnUnderlyingResource(ID3D11Resource *resource, UINT count, UINT64 *values,
            ID3D12Fence **fences) override
    {
        if (!resource || (count && (!values || !fences))) return E_INVALIDARG;
        NativeOn12Wrap *wrap = Wrap(resource);
        if (!wrap) return E_INVALIDARG;
        EnterCriticalSection(&lock);
        HRESULT hr = wrap->unwrapped ? S_OK : E_INVALIDARG;
        for (UINT i = 0; i < count && SUCCEEDED(hr); ++i) hr = fences[i] ? queue12->Wait(fences[i], values[i]) : E_INVALIDARG;
        if (SUCCEEDED(hr))
        {
            UINT64 value = ++fence_value;
            hr = Acquire(wrap, D3D12_RESOURCE_STATE_COMMON, value);
            HandTo11(value);
            wrap->unwrapped = false;
        }
        LeaveCriticalSection(&lock);
        wrap->Release();
        return hr;
    }

    HRESULT Initialize()
    {
        ID3D11Device5 *device5 = NULL;
        HANDLE shared = NULL;
        HRESULT hr = device12->CreateFence(0, D3D12_FENCE_FLAG_SHARED, IID_ID3D12Fence, reinterpret_cast<void **>(&fence));
        if (SUCCEEDED(hr)) hr = device12->CreateSharedHandle(fence, NULL, GENERIC_ALL, NULL, &shared);
        if (SUCCEEDED(hr)) hr = device11->QueryInterface(IID_ID3D11Device5, reinterpret_cast<void **>(&device5));
        if (SUCCEEDED(hr)) hr = device5->OpenSharedFence(shared, IID_ID3D11Fence, reinterpret_cast<void **>(&fence11));
        if (device5) device5->Release();
        if (shared) CloseHandle(shared);
        return hr;
    }
};

extern "C" void d3d11_native_on12_free(IUnknown *on12)
{
    delete static_cast<NativeOn12 *>(static_cast<ID3D11On12Device2 *>(on12));
}

/* Direct3D 11 runs on one direct queue, which must live as long as the device asks its own work to. */
static HRESULT NativeOn12Queue(IUnknown *const *queues, UINT count, UINT flags, ID3D12Device *device12, ID3D12CommandQueue **out)
{
    D3D12_COMMAND_QUEUE_DESC desc = {};
    *out = NULL;
    if (!count)
    {
        if (flags & D3D11_CREATE_DEVICE_DISABLE_GPU_TIMEOUT) desc.Flags = D3D12_COMMAND_QUEUE_FLAG_DISABLE_GPU_TIMEOUT;
        return device12->CreateCommandQueue(&desc, IID_ID3D12CommandQueue, reinterpret_cast<void **>(out));
    }
    if (count != 1 || !queues[0]
            || FAILED(queues[0]->QueryInterface(IID_ID3D12CommandQueue, reinterpret_cast<void **>(out)))) return E_INVALIDARG;
    desc = (*out)->GetDesc();
    if (desc.Type == D3D12_COMMAND_LIST_TYPE_DIRECT && (!(flags & D3D11_CREATE_DEVICE_DISABLE_GPU_TIMEOUT)
            || (desc.Flags & D3D12_COMMAND_QUEUE_FLAG_DISABLE_GPU_TIMEOUT))) return S_OK;
    (*out)->Release();
    *out = NULL;
    return E_INVALIDARG;
}

extern "C" HRESULT d3d11_native_on12_create_device(IUnknown *device, UINT flags,
        const D3D_FEATURE_LEVEL *feature_levels, UINT feature_level_count, IUnknown *const *queues,
        UINT queue_count, UINT node_mask, ID3D11Device **d3d11_device, ID3D11DeviceContext **d3d11_context,
        D3D_FEATURE_LEVEL *obtained_feature_level)
{
    ID3D12Device *device12 = NULL;
    ID3D12CommandQueue *queue12 = NULL;
    IDXGIFactory4 *factory = NULL;
    IDXGIAdapter *adapter = NULL;
    ID3D11Device *device11 = NULL;
    ID3D11DeviceContext *context11 = NULL;
    D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    NativeOn12 *on12 = NULL;
    HRESULT hr;

    if (d3d11_device) *d3d11_device = NULL;
    if (d3d11_context) *d3d11_context = NULL;
    if (obtained_feature_level && feature_levels && obtained_feature_level >= feature_levels
            && obtained_feature_level < feature_levels + feature_level_count) return E_INVALIDARG;
    if (obtained_feature_level) *obtained_feature_level = static_cast<D3D_FEATURE_LEVEL>(0);
    if (!device || !!queues != !!queue_count || node_mask > 1) return E_INVALIDARG;
    if (FAILED(device->QueryInterface(IID_ID3D12Device, reinterpret_cast<void **>(&device12))))
        return E_INVALIDARG;
    hr = NativeOn12Queue(queues, queue_count, flags, device12, &queue12);
    if (SUCCEEDED(hr)) hr = CreateDXGIFactory1(IID_IDXGIFactory4, reinterpret_cast<void **>(&factory));
    if (SUCCEEDED(hr))
        hr = factory->EnumAdapterByLuid(device12->GetAdapterLuid(), IID_IDXGIAdapter,
                reinterpret_cast<void **>(&adapter));
    if (SUCCEEDED(hr))
        hr = D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, flags, feature_levels, feature_level_count,
                D3D11_SDK_VERSION, &device11, &level, &context11);
    if (SUCCEEDED(hr) && !(on12 = new NativeOn12())) hr = E_OUTOFMEMORY;
    if (SUCCEEDED(hr))
    {
        on12->device11 = device11;
        on12->device12 = device12;
        on12->queue12 = queue12;
        device12 = NULL;
        queue12 = NULL;
        hr = on12->Initialize();
        if (SUCCEEDED(hr))
            hr = d3d11_native_device_attach_on12(device11, static_cast<ID3D11On12Device2 *>(on12), on12->fence11);
        if (on12->fence11) on12->fence11->Release();
        if (FAILED(hr)) delete on12;
    }
    if (factory) factory->Release();
    if (adapter) adapter->Release();
    if (queue12) queue12->Release();
    if (device12) device12->Release();
    if (FAILED(hr))
    {
        WARN("Failed to create a Direct3D 11 on 12 device, hr %#lx.\n", hr);
        if (context11) context11->Release();
        if (device11) device11->Release();
        return hr;
    }
    if (obtained_feature_level) *obtained_feature_level = level;
    if (d3d11_context) *d3d11_context = context11;
    else context11->Release();
    if (d3d11_device) *d3d11_device = device11;
    else device11->Release();
    return d3d11_device || d3d11_context ? S_OK : S_FALSE;
}
