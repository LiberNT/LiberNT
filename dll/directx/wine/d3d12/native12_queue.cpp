/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Direct3D 12 fences, command queues and command allocators
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "native12.h"
#include "native12_device.h"
#include "native12_objects.h"

WINE_DEFAULT_DEBUG_CHANNEL(d3d12);

D3D12DDI_COMMAND_QUEUE_FLAGS Native12QueueFlags(D3D12_COMMAND_LIST_TYPE type)
{
    switch (type)
    {
        case D3D12_COMMAND_LIST_TYPE_COMPUTE:
            return static_cast<D3D12DDI_COMMAND_QUEUE_FLAGS>(
                    D3D12DDI_COMMAND_QUEUE_FLAG_COMPUTE | D3D12DDI_COMMAND_QUEUE_FLAG_COPY);
        case D3D12_COMMAND_LIST_TYPE_COPY:
            return D3D12DDI_COMMAND_QUEUE_FLAG_COPY;
        case D3D12_COMMAND_LIST_TYPE_VIDEO_DECODE:
            return D3D12DDI_COMMAND_QUEUE_FLAG_0022_VIDEO_DECODE;
        case D3D12_COMMAND_LIST_TYPE_VIDEO_PROCESS:
            return D3D12DDI_COMMAND_QUEUE_FLAG_0022_VIDEO_PROCESS;
        case D3D12_COMMAND_LIST_TYPE_VIDEO_ENCODE:
            return D3D12DDI_COMMAND_QUEUE_FLAG_0053_VIDEO_ENCODE;
        default:
            return static_cast<D3D12DDI_COMMAND_QUEUE_FLAGS>(D3D12DDI_COMMAND_QUEUE_FLAG_3D
                    | D3D12DDI_COMMAND_QUEUE_FLAG_COMPUTE | D3D12DDI_COMMAND_QUEUE_FLAG_COPY);
    }
}

Native12Device *Native12QueueDevice(HANDLE queue)
{
    return queue ? static_cast<Native12CommandQueue *>(queue)->device : NULL;
}

HRESULT Native12Fence::Initialize(UINT64 initial_value, D3D12_FENCE_FLAGS creation_flags)
{
    flags = creation_flags;
    if (!device->kernel_callbacks.pfnCreateSynchronizationObject2Cb) return E_NOINTERFACE;
    D3DDDICB_CREATESYNCHRONIZATIONOBJECT2 create = {};
    create.Info.Type = D3DDDI_MONITORED_FENCE;
    create.Info.Flags.NoGPUAccess = 1;
    create.Info.MonitoredFence.InitialFenceValue = initial_value;
    create.Info.MonitoredFence.EngineAffinity = 1;
    /* TODO: D3D12_FENCE_FLAG_SHARED_CROSS_ADAPTER fences on another adapter */
    if (creation_flags & (D3D12_FENCE_FLAG_SHARED | D3D12_FENCE_FLAG_SHARED_CROSS_ADAPTER))
    {
        create.Info.Flags.Shared = 1;
        create.Info.Flags.NtSecuritySharing = 1;
    }
    HRESULT hr = device->kernel_callbacks.pfnCreateSynchronizationObject2Cb(device->runtime_device, &create);
    if (FAILED(hr))
    {
        WARN("Failed to create a monitored fence, hr %#lx.\n", hr);
        return hr;
    }
    sync = create.hSyncObject;
    value = static_cast<const volatile UINT64 *>(create.Info.MonitoredFence.FenceValueCPUVirtualAddress);
    if (!value) return E_FAIL;
    return CreateDriverFence(create.Info.MonitoredFence.FenceValueGPUVirtualAddress);
}

HRESULT Native12Fence::InitializeOpened(D3DKMT_HANDLE opened, const volatile UINT64 *cpu_value,
        D3DGPU_VIRTUAL_ADDRESS gpu_value)
{
    flags = D3D12_FENCE_FLAG_SHARED;
    sync = opened;
    value = cpu_value;
    if (!value) return E_FAIL;
    return CreateDriverFence(gpu_value);
}

HRESULT Native12Fence::CreateDriverFence(D3DGPU_VIRTUAL_ADDRESS gpu_value)
{
    HRESULT hr;
    D3D12DDI_FENCE info = {};
    info.FenceValue.BaseAddress = gpu_value;
    D3D12DDIARG_CREATE_FENCE args = {};
    args.FenceCount = 1;
    args.Fences = &info;
    SIZE_T size = device->functions.pfnCalcPrivateFenceSize(device->driver_device, &args);
    driver.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!driver.pDrvPrivate) return E_OUTOFMEMORY;
    if (FAILED(hr = device->functions.pfnCreateFence(device->driver_device, driver, &args)))
    {
        WARN("The driver failed to create a fence at %#I64x, hr %#lx.\n", info.FenceValue.BaseAddress, hr);
        return hr;
    }
    driver_created = true;
    TRACE("Fence %p, sync %#x, cpu %p, gpu %#I64x.\n", this, sync, value, info.FenceValue.BaseAddress);
    return S_OK;
}

Native12Fence::~Native12Fence()
{
    if (driver_created) device->functions.pfnDestroyFence(device->driver_device, driver);
    if (driver.pDrvPrivate) HeapFree(GetProcessHeap(), 0, driver.pDrvPrivate);
    if (sync && device->kernel_callbacks.pfnDestroySynchronizationObjectCb)
    {
        D3DDDICB_DESTROYSYNCHRONIZATIONOBJECT destroy = {};
        destroy.hSyncObject = sync;
        device->kernel_callbacks.pfnDestroySynchronizationObjectCb(device->runtime_device, &destroy);
    }
}

HRESULT STDMETHODCALLTYPE Native12Fence::QueryInterface(REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    if (IsEqualGUID(iid, IID_ID3D12Fence) || IsEqualGUID(iid, IID_ID3D12Fence1)
            || IsEqualGUID(iid, IID_ID3D12Pageable) || IsEqualGUID(iid, IID_ID3D12DeviceChild)
            || IsEqualGUID(iid, IID_ID3D12Object) || IsEqualGUID(iid, IID_IUnknown))
    {
        *out = static_cast<ID3D12Fence1 *>(this);
        AddRef();
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

D3D12_FENCE_FLAGS STDMETHODCALLTYPE Native12Fence::GetCreationFlags()
{
    return flags;
}

UINT64 STDMETHODCALLTYPE Native12Fence::GetCompletedValue()
{
    if (d3d12_runtime_device_removed(&device->validation)) return ~0ull;
    return *value;
}

HRESULT STDMETHODCALLTYPE Native12Fence::SetEventOnCompletion(UINT64 fence_value, HANDLE event)
{
    if (d3d12_runtime_device_removed(&device->validation))
    {
        if (event) SetEvent(event);
        return S_OK;
    }
    if (!device->kernel_callbacks.pfnWaitForSynchronizationObjectFromCpuCb) return E_NOINTERFACE;
    D3DDDICB_WAITFORSYNCHRONIZATIONOBJECTFROMCPU wait = {};
    wait.ObjectCount = 1;
    wait.ObjectHandleArray = &sync;
    wait.FenceValueArray = &fence_value;
    wait.hAsyncEvent = event;
    return device->kernel_callbacks.pfnWaitForSynchronizationObjectFromCpuCb(device->runtime_device, &wait);
}

HRESULT STDMETHODCALLTYPE Native12Fence::Signal(UINT64 fence_value)
{
    D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU signal = {};
    signal.hDevice = device->km_device;
    signal.ObjectCount = 1;
    signal.ObjectHandleArray = &sync;
    signal.FenceValueArray = &fence_value;
    signal.Flags.AllowFenceRewind = 1;
    return Native12StatusToHresult(D3DKMTSignalSynchronizationObjectFromCpu(&signal));
}

static BOOL Native12VideoListTypeSupported(void *context, D3D12_COMMAND_LIST_TYPE type, BOOL queue)
{
    Native12Device *device = static_cast<Native12Device *>(context);

    switch (type)
    {
        case D3D12_COMMAND_LIST_TYPE_VIDEO_DECODE:
            return device->EnsureVideo() && (!queue || device->video_areas.VideoDecodeSupport);
        case D3D12_COMMAND_LIST_TYPE_VIDEO_PROCESS:
            return device->EnsureVideoProcess();
        case D3D12_COMMAND_LIST_TYPE_VIDEO_ENCODE:
            return device->EnsureVideoEncode();
        default:
            return FALSE;
    }
}

static HRESULT Native12CheckFeature(void *context, D3D12_FEATURE feature, void *data, UINT size)
{
    return static_cast<Native12Device *>(context)->CheckFeatureSupport(feature, data, size);
}

const struct d3d12_runtime_callbacks Native12RuntimeCallbacks =
{
    Native12VideoListTypeSupported,
    Native12CheckFeature,
};

static D3D12DDIARG_CREATECOMMANDQUEUE_0050 Native12QueueArgs(const D3D12_COMMAND_QUEUE_DESC &desc)
{
    D3D12DDIARG_CREATECOMMANDQUEUE_0050 args = {};
    args.QueueFlags = Native12QueueFlags(desc.Type);
    args.NodeMask = desc.NodeMask ? desc.NodeMask : 1;
    if (desc.Priority == D3D12_COMMAND_QUEUE_PRIORITY_GLOBAL_REALTIME)
        args.QueueCreationFlags = D3D12DDI_COMMAND_QUEUE_CREATION_FLAG_GLOBAL_REALTIME_PRIORITY;
    return args;
}

Native12CommandQueue::Native12CommandQueue(Native12Device *owner) : Native12Child(owner)
{
    driver.pDrvPrivate = reinterpret_cast<BYTE *>(this) + Native12PartOffset<Native12CommandQueue>();
}

HRESULT Native12CommandQueue::Create(Native12Device *device, const D3D12_COMMAND_QUEUE_DESC *input,
        Native12CommandQueue **out)
{
    const D3D12DDIARG_CREATECOMMANDQUEUE_0050 args = Native12QueueArgs(*input);
    const Native12DriverPart part = { Native12PartOffset<Native12CommandQueue>(),
            device->functions.pfnCalcPrivateCommandQueueSize(device->driver_device, &args) };
    Native12CommandQueue *queue = new (part) Native12CommandQueue(device);
    if (!queue) return E_OUTOFMEMORY;
    HRESULT hr = queue->Initialize(input);
    if (FAILED(hr)) queue->Release();
    else *out = queue;
    return hr;
}

HRESULT Native12CommandQueue::Initialize(const D3D12_COMMAND_QUEUE_DESC *input)
{
    desc = *input;
    if (!desc.NodeMask) desc.NodeMask = 1;
    const D3D12DDIARG_CREATECOMMANDQUEUE_0050 args = Native12QueueArgs(desc);
    D3D12DDI_HRTCOMMANDQUEUE runtime = {};
    runtime.handle = this;
    AcquireSRWLockExclusive(&device->queue_lock);
    next_queue = device->queues;
    device->queues = this;
    listed = true;
    ReleaseSRWLockExclusive(&device->queue_lock);
    HRESULT hr = device->functions.pfnCreateCommandQueue(device->driver_device, &args, driver, runtime);
    if (FAILED(hr))
    {
        WARN("The driver failed to create a command queue of type %u, hr %#lx.\n", desc.Type, hr);
        return hr;
    }
    driver_created = true;
    return S_OK;
}

Native12CommandQueue::~Native12CommandQueue()
{
    if (driver_created) device->functions.pfnDestroyCommandQueue(device->driver_device, driver);
    if (listed)
    {
        AcquireSRWLockExclusive(&device->queue_lock);
        for (Native12CommandQueue **link = &device->queues; *link; link = &(*link)->next_queue)
        {
            if (*link == this)
            {
                *link = next_queue;
                break;
            }
        }
        ReleaseSRWLockExclusive(&device->queue_lock);
    }
}

void Native12CommandQueue::AddContext(HANDLE context, UINT node)
{
    AcquireSRWLockExclusive(&context_lock);
    if (!context_count) clock_node = node;
    if (context_count < ARRAYSIZE(contexts))
    {
        contexts[context_count] = context;
        context_nodes[context_count] = node;
        ++context_count;
    }
    else WARN("Queue %p has no room to track context %p.\n", this, context);
    ReleaseSRWLockExclusive(&context_lock);
}

void Native12CommandQueue::RemoveContext(HANDLE context)
{
    AcquireSRWLockExclusive(&context_lock);
    for (UINT i = 0; i < context_count; ++i)
    {
        if (contexts[i] != context) continue;
        --context_count;
        for (UINT j = i; j < context_count; ++j)
        {
            contexts[j] = contexts[j + 1];
            context_nodes[j] = context_nodes[j + 1];
        }
        if (context_count) clock_node = context_nodes[0];
        break;
    }
    ReleaseSRWLockExclusive(&context_lock);
}

UINT Native12CommandQueue::WaitContexts(HANDLE *out)
{
    AcquireSRWLockShared(&context_lock);
    UINT count = context_count;
    for (UINT i = 0; i < count; ++i) out[i] = contexts[i];
    ReleaseSRWLockShared(&context_lock);
    return count;
}

void Native12QueueAddContext(HANDLE queue, HANDLE context, UINT node)
{
    if (queue) static_cast<Native12CommandQueue *>(queue)->AddContext(context, node);
}

void Native12QueueRemoveContext(HANDLE queue, HANDLE context)
{
    if (queue) static_cast<Native12CommandQueue *>(queue)->RemoveContext(context);
}

HRESULT STDMETHODCALLTYPE Native12CommandQueue::QueryInterface(REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    if (IsEqualGUID(iid, IID_ID3D12CommandQueue) || IsEqualGUID(iid, IID_ID3D12Pageable)
            || IsEqualGUID(iid, IID_ID3D12DeviceChild) || IsEqualGUID(iid, IID_ID3D12Object)
            || IsEqualGUID(iid, IID_IUnknown))
    {
        *out = static_cast<ID3D12CommandQueue *>(this);
        AddRef();
        return S_OK;
    }
    if (IsEqualGUID(iid, IID_IWineDXGISwapChainFactory))
    {
        *out = static_cast<IWineDXGISwapChainFactory *>(this);
        AddRef();
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static_assert(sizeof(D3D12DDI_TILED_RESOURCE_COORDINATE) == sizeof(D3D12_TILED_RESOURCE_COORDINATE),
        "tile coordinate layout");
static_assert(sizeof(D3D12DDI_TILE_REGION_SIZE) == sizeof(D3D12_TILE_REGION_SIZE), "tile region layout");
static_assert(sizeof(D3D12DDI_TILE_RANGE_FLAGS) == sizeof(D3D12_TILE_RANGE_FLAGS), "tile range flags layout");

void STDMETHODCALLTYPE Native12CommandQueue::UpdateTileMappings(ID3D12Resource *resource, UINT region_count,
        const D3D12_TILED_RESOURCE_COORDINATE *coordinates, const D3D12_TILE_REGION_SIZE *sizes,
        ID3D12Heap *heap, UINT range_count, const D3D12_TILE_RANGE_FLAGS *range_flags,
        const UINT *heap_range_offsets, const UINT *range_tile_counts, D3D12_TILE_MAPPING_FLAGS flags)
{
    if (!resource) return;
    D3D12DDI_HHEAP driver_heap = {};
    if (heap) driver_heap = static_cast<Native12Heap *>(heap)->driver;
    const D3D12DDI_COMMAND_QUEUE_FUNCS_VIDEO_0020 *video = VideoFunctions();
    AcquireSRWLockExclusive(&submit_lock);
    (video ? video->pfnUpdateTileMappings : device->queue_functions.pfnUpdateTileMappings)(driver, Native12UnwrapResource(resource)->driver, region_count,
            reinterpret_cast<const D3D12DDI_TILED_RESOURCE_COORDINATE *>(coordinates),
            reinterpret_cast<const D3D12DDI_TILE_REGION_SIZE *>(sizes), driver_heap, range_count,
            reinterpret_cast<const D3D12DDI_TILE_RANGE_FLAGS *>(range_flags), heap_range_offsets,
            range_tile_counts, static_cast<D3D12DDI_TILE_MAPPING_FLAGS>(flags));
    ReleaseSRWLockExclusive(&submit_lock);
}

void STDMETHODCALLTYPE Native12CommandQueue::CopyTileMappings(ID3D12Resource *dst,
        const D3D12_TILED_RESOURCE_COORDINATE *dst_start, ID3D12Resource *src,
        const D3D12_TILED_RESOURCE_COORDINATE *src_start, const D3D12_TILE_REGION_SIZE *size,
        D3D12_TILE_MAPPING_FLAGS flags)
{
    if (!dst || !src || !dst_start || !src_start || !size) return;
    const D3D12DDI_COMMAND_QUEUE_FUNCS_VIDEO_0020 *video = VideoFunctions();
    AcquireSRWLockExclusive(&submit_lock);
    (video ? video->pfnCopyTileMappings : device->queue_functions.pfnCopyTileMappings)(driver, Native12UnwrapResource(dst)->driver,
            reinterpret_cast<const D3D12DDI_TILED_RESOURCE_COORDINATE *>(dst_start),
            Native12UnwrapResource(src)->driver,
            reinterpret_cast<const D3D12DDI_TILED_RESOURCE_COORDINATE *>(src_start),
            reinterpret_cast<const D3D12DDI_TILE_REGION_SIZE *>(size),
            static_cast<D3D12DDI_TILE_MAPPING_FLAGS>(flags));
    ReleaseSRWLockExclusive(&submit_lock);
}

void STDMETHODCALLTYPE Native12CommandQueue::ExecuteCommandLists(UINT count, ID3D12CommandList *const *lists)
{
    D3D12DDI_HCOMMANDLIST local[16];
    D3D12DDI_HCOMMANDLIST *handles = local;

    if (!count || !lists) return;
    if (VideoFunctions())
    {
        ExecuteVideoLists(count, lists);
        return;
    }
    bool suspended = false;
    for (UINT i = 0; i <= count; ++i)
    {
        bool valid = !suspended;
        if (i < count)
        {
            const Native12CommandList *list = lists[i]->GetType() == desc.Type
                    ? static_cast<Native12CommandList *>(static_cast<ID3D12GraphicsCommandList *>(lists[i])) : NULL;
            valid = list && !list->recording && SUCCEEDED(list->error) && (!list->pass_resumed || suspended);
            if (valid) suspended = (suspended && !list->pass_resumed) || list->pass_suspended;
        }
        if (!valid)
        {
            InterlockedCompareExchange(reinterpret_cast<LONG *>(&device->removed_reason), DXGI_ERROR_INVALID_CALL,
                    S_OK);
            return;
        }
    }
    if (count > ARRAYSIZE(local))
    {
        handles = static_cast<D3D12DDI_HCOMMANDLIST *>(HeapAlloc(GetProcessHeap(), 0, count * sizeof(*handles)));
        if (!handles) return;
    }
    for (UINT i = 0; i < count; ++i)
    {
        Native12CommandList *list = static_cast<Native12CommandList *>(
                static_cast<ID3D12GraphicsCommandList *>(lists[i]));
        handles[i] = list->driver;
        if (list->dred) device->DredExecuted(list->dred, this);
    }
    TRACE("queue %p, %u lists.\n", this, count);
    AcquireSRWLockExclusive(&submit_lock);
    device->queue_functions.pfnExecuteCommandLists(driver, count, handles);
    ReleaseSRWLockExclusive(&submit_lock);
    TRACE("queue %p done.\n", this);
    if (handles != local) HeapFree(GetProcessHeap(), 0, handles);
}

void Native12CommandQueue::ExecuteVideoLists(UINT count, ID3D12CommandList *const *lists)
{
    D3D12DDI_HCOMMANDLIST local[16];
    D3D12DDI_HCOMMANDLIST *handles = local;

    for (UINT i = 0; i < count; ++i)
    {
        Native12VideoListCore *list = lists[i]->GetType() == desc.Type ? Native12VideoListFromInterface(lists[i]) : NULL;

        if (!list || list->recording)
        {
            InterlockedCompareExchange(reinterpret_cast<LONG *>(&device->removed_reason), DXGI_ERROR_INVALID_CALL,
                    S_OK);
            return;
        }
    }
    if (count > ARRAYSIZE(local))
    {
        handles = static_cast<D3D12DDI_HCOMMANDLIST *>(HeapAlloc(GetProcessHeap(), 0, count * sizeof(*handles)));
        if (!handles) return;
    }
    for (UINT i = 0; i < count; ++i)
        handles[i] = Native12VideoListFromInterface(lists[i])->driver;
    AcquireSRWLockExclusive(&submit_lock);
    VideoFunctions()->pfnExecuteCommandLists(driver, count, handles);
    ReleaseSRWLockExclusive(&submit_lock);
    if (handles != local) HeapFree(GetProcessHeap(), 0, handles);
}

const D3D12DDI_COMMAND_QUEUE_FUNCS_VIDEO_0020 *Native12CommandQueue::VideoFunctions()
{
    if (desc.Type == D3D12_COMMAND_LIST_TYPE_VIDEO_DECODE) return &device->video_queue_functions;
    if (desc.Type == D3D12_COMMAND_LIST_TYPE_VIDEO_PROCESS) return &device->process_queue_functions;
    if (desc.Type == D3D12_COMMAND_LIST_TYPE_VIDEO_ENCODE) return &device->encode_queue_functions;
    return NULL;
}

void STDMETHODCALLTYPE Native12CommandQueue::SetMarker(UINT, const void *, UINT) {}
void STDMETHODCALLTYPE Native12CommandQueue::BeginEvent(UINT, const void *, UINT) {}
void STDMETHODCALLTYPE Native12CommandQueue::EndEvent() {}

HRESULT STDMETHODCALLTYPE Native12CommandQueue::Signal(ID3D12Fence *fence, UINT64 value)
{
    if (!fence) return E_INVALIDARG;
    if (!device->kernel_callbacks.pfnSignalSynchronizationObjectFromGpu2Cb) return E_NOINTERFACE;
    Native12Fence *native = static_cast<Native12Fence *>(fence);
    /* TODO: linked adapters also call pfnSignalFence, masked by pfnGetImplicitPhysicalAdapterMask */
    AcquireSRWLockExclusive(&submit_lock);
    if (d3d12_runtime_device_removed(&device->validation))
    {
        ReleaseSRWLockExclusive(&submit_lock);
        return S_OK;
    }

    HANDLE targets[D3DDDI_MAX_BROADCAST_CONTEXT];
    D3DDDICB_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2 signal = {};
    signal.ObjectCount = 1;
    signal.ObjectHandleArray = &native->sync;
    /* Every context of the queue, as Windows does: work still running on any of them precedes the signal. */
    signal.BroadcastContextCount = WaitContexts(targets);
    signal.BroadcastContextArray = targets;
    signal.MonitoredFenceValueArray = &value;
    signal.Flags.AllowFenceRewind = 1;
    if (!signal.BroadcastContextCount)
    {
        ReleaseSRWLockExclusive(&submit_lock);
        return E_FAIL;
    }
    HRESULT hr = device->kernel_callbacks.pfnSignalSynchronizationObjectFromGpu2Cb(device->runtime_device, &signal);
    ReleaseSRWLockExclusive(&submit_lock);
    TRACE("queue %p, fence %p, value %#I64x, %lu contexts, first %p, hr %#lx.\n", this, fence, value,
            signal.BroadcastContextCount, targets[0], hr);
    return hr;
}

HRESULT STDMETHODCALLTYPE Native12CommandQueue::Wait(ID3D12Fence *fence, UINT64 value)
{
    if (!fence) return E_INVALIDARG;
    if (!device->kernel_callbacks.pfnWaitForSynchronizationObjectFromGpuCb) return E_NOINTERFACE;
    Native12Fence *native = static_cast<Native12Fence *>(fence);
    /* TODO: linked adapters also call pfnWaitForFence, masked by pfnGetImplicitPhysicalAdapterMask */
    AcquireSRWLockExclusive(&submit_lock);
    if (d3d12_runtime_device_removed(&device->validation))
    {
        ReleaseSRWLockExclusive(&submit_lock);
        return S_OK;
    }

    HANDLE targets[D3DDDI_MAX_BROADCAST_CONTEXT];
    UINT count = WaitContexts(targets);
    HRESULT hr = count ? S_OK : E_FAIL;
    for (UINT i = 0; i < count && SUCCEEDED(hr); ++i)
    {
        D3DDDICB_WAITFORSYNCHRONIZATIONOBJECTFROMGPU wait = {};
        wait.hContext = targets[i];
        wait.ObjectCount = 1;
        wait.ObjectHandleArray = &native->sync;
        wait.MonitoredFenceValueArray = &value;
        hr = device->kernel_callbacks.pfnWaitForSynchronizationObjectFromGpuCb(device->runtime_device, &wait);
    }
    ReleaseSRWLockExclusive(&submit_lock);
    TRACE("queue %p, fence %p, value %#I64x, %u contexts, hr %#lx.\n", this, fence, value, count, hr);
    return hr;
}

HRESULT Native12CommandQueue::QueryClock(DXGK_GPUCLOCKDATA *clock)
{
    D3DKMT_QUERYCLOCKCALIBRATION query = {};
    query.hAdapter = device->km_adapter;
    AcquireSRWLockShared(&context_lock);
    query.NodeOrdinal = clock_node;
    ReleaseSRWLockShared(&context_lock);
    NTSTATUS status = D3DKMTQueryClockCalibration(&query);
    if (status < 0)
    {
        WARN("queue %p, node %u, no clock, status %#lx.\n", this, query.NodeOrdinal, status);
        return E_FAIL;
    }
    *clock = query.ClockData;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE Native12CommandQueue::GetTimestampFrequency(UINT64 *frequency)
{
    DXGK_GPUCLOCKDATA clock;
    HRESULT hr;
    if (!frequency) return E_INVALIDARG;
    if (FAILED(hr = QueryClock(&clock))) return hr;
    *frequency = clock.GpuFrequency;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE Native12CommandQueue::GetClockCalibration(UINT64 *gpu_timestamp, UINT64 *cpu_timestamp)
{
    DXGK_GPUCLOCKDATA clock;
    HRESULT hr;
    if (!gpu_timestamp || !cpu_timestamp) return E_INVALIDARG;
    if (FAILED(hr = QueryClock(&clock))) return hr;
    *gpu_timestamp = clock.GpuClockCounter;
    *cpu_timestamp = clock.CpuClockCounter;
    return S_OK;
}

D3D12_COMMAND_QUEUE_DESC *STDMETHODCALLTYPE Native12CommandQueue::GetDesc(D3D12_COMMAND_QUEUE_DESC *out)
{
    *out = desc;
    return out;
}

HRESULT Native12CommandAllocator::Initialize(D3D12_COMMAND_LIST_TYPE list_type)
{
    type = list_type;
    D3D12DDIARG_CREATE_COMMAND_POOL_0040 args = {};
    SIZE_T size = device->functions.pfnCalcPrivateCommandPoolSize(device->driver_device, &args);
    driver.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!driver.pDrvPrivate) return E_OUTOFMEMORY;
    HRESULT hr = device->functions.pfnCreateCommandPool(device->driver_device, &args, driver);
    if (FAILED(hr))
    {
        WARN("The driver failed to create a command pool, hr %#lx.\n", hr);
        return hr;
    }
    driver_created = true;
    return S_OK;
}

Native12DredList *Native12CommandAllocator::DredAcquire(Native12CommandList *list)
{
    D3D12_HEAP_PROPERTIES properties = {};
    D3D12_RESOURCE_DESC desc = {};
    D3D12_RANGE none = {};
    Native12DredList *record;
    void *data;

    for (record = dred_records; record && record->in_use; record = record->allocator_next) {}
    if (!record)
    {
        if (!(record = new Native12DredList())) return NULL;
        properties.Type = D3D12_HEAP_TYPE_READBACK;
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = sizeof(UINT32);
        desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_COPY_DEST, NULL, IID_ID3D12Resource, reinterpret_cast<void **>(&record->buffer)))
                || FAILED(record->buffer->Map(0, &none, &data)))
        {
            if (record->buffer) record->buffer->Release();
            delete record;
            return NULL;
        }
        record->counter = static_cast<volatile UINT32 *>(data);
        record->address = record->buffer->GetGPUVirtualAddress();
        record->allocator_next = dred_records;
        dred_records = record;
    }
    record->in_use = true;
    record->list = list;
    record->count = 0;
    *record->counter = 0;
    return record;
}

Native12CommandAllocator::~Native12CommandAllocator()
{
    for (Native12DredList *record = dred_records, *next; record; record = next)
    {
        next = record->allocator_next;
        device->DredForget(record);
        if (record->buffer) record->buffer->Release();
        if (record->history) HeapFree(GetProcessHeap(), 0, record->history);
        delete record;
    }
    if (driver_created) device->functions.pfnDestroyCommandPool(device->driver_device, driver);
    if (driver.pDrvPrivate) HeapFree(GetProcessHeap(), 0, driver.pDrvPrivate);
}

HRESULT STDMETHODCALLTYPE Native12CommandAllocator::QueryInterface(REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    if (IsEqualGUID(iid, IID_ID3D12CommandAllocator) || IsEqualGUID(iid, IID_ID3D12Pageable)
            || IsEqualGUID(iid, IID_ID3D12DeviceChild) || IsEqualGUID(iid, IID_ID3D12Object)
            || IsEqualGUID(iid, IID_IUnknown))
    {
        *out = static_cast<ID3D12CommandAllocator *>(this);
        AddRef();
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

HRESULT STDMETHODCALLTYPE Native12CommandAllocator::Reset()
{
    if (recording_list) return E_FAIL;
    device->functions.pfnResetCommandPool(device->driver_device, driver);
    for (Native12DredList *record = dred_records; record; record = record->allocator_next)
    {
        device->DredForget(record);
        record->in_use = false;
        record->list = NULL;
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE Native12Device::CreateCommandQueue(const D3D12_COMMAND_QUEUE_DESC *desc, REFIID iid,
        void **out)
{
    HRESULT hr = d3d12_runtime_check_command_queue(&validation, desc, out);
    if (hr != S_OK) return hr;
    Native12CommandQueue *queue;
    if (FAILED(hr = Native12CommandQueue::Create(this, desc, &queue))) return hr;
    hr = queue->QueryInterface(iid, out);
    queue->Release();
    return hr;
}

HRESULT STDMETHODCALLTYPE Native12Device::CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE type, REFIID iid,
        void **out)
{
    HRESULT hr = d3d12_runtime_check_command_allocator(&validation, type, out);
    if (hr != S_OK) return hr;
    Native12CommandAllocator *allocator = new Native12CommandAllocator(this);
    if (!allocator) return E_OUTOFMEMORY;
    hr = allocator->Initialize(type);
    if (SUCCEEDED(hr)) hr = allocator->QueryInterface(iid, out);
    allocator->Release();
    return hr;
}

HRESULT STDMETHODCALLTYPE Native12Device::CreateFence(UINT64 initial_value, D3D12_FENCE_FLAGS flags, REFIID iid,
        void **out)
{
    if (flags & ~(D3D12_FENCE_FLAG_SHARED | D3D12_FENCE_FLAG_SHARED_CROSS_ADAPTER | D3D12_FENCE_FLAG_NON_MONITORED))
        return E_INVALIDARG;
    if (!out) return S_FALSE;
    *out = NULL;
    if (d3d12_runtime_device_removed(&validation)) return DXGI_ERROR_DEVICE_REMOVED;
    Native12Fence *fence = new Native12Fence(this);
    if (!fence) return E_OUTOFMEMORY;
    HRESULT hr = fence->Initialize(initial_value, flags);
    if (SUCCEEDED(hr)) hr = fence->QueryInterface(iid, out);
    fence->Release();
    return hr;
}
