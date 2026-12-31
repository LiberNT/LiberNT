/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Direct3D 12 device on a user-mode display driver
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "native12.h"
#include "../d3d11/nativeerror.h"
#include "../d3d11/nativeadapter.h"
#include "native12_device.h"
#include "native12_objects.h"
#include "native12_depth.h"
#include <assert.h>

WINE_DEFAULT_DEBUG_CHANNEL(d3d12);

static SRWLOCK Native12DeviceListLock = SRWLOCK_INIT;
static Native12Device *Native12DeviceList;
static SRWLOCK Native12SingletonLock = SRWLOCK_INIT;
static Native12Device *Native12Singletons[16];

static Native12Device *Native12FindSingleton(const LUID &luid, D3D_FEATURE_LEVEL minimum_level)
{
    for (Native12Device *device : Native12Singletons)
    {
        if (device && device->luid.LowPart == luid.LowPart && device->luid.HighPart == luid.HighPart
                && device->feature_level >= minimum_level)
        {
            device->AddRef();
            return device;
        }
    }
    return NULL;
}

Native12PrivateData::~Native12PrivateData()
{
    while (head)
    {
        Entry *entry = head;
        head = entry->next;
        if (entry->object) entry->object->Release();
        HeapFree(GetProcessHeap(), 0, entry);
    }
}

HRESULT Native12PrivateData::Get(REFGUID guid, UINT *size, void *data)
{
    if (!size) return E_INVALIDARG;
    AcquireSRWLockShared(&lock);
    for (Entry *entry = head; entry; entry = entry->next)
    {
        if (!IsEqualGUID(entry->guid, guid)) continue;
        UINT needed = entry->is_interface ? sizeof(IUnknown *) : entry->size;
        HRESULT hr = S_OK;
        if (!data) *size = needed;
        else if (*size < needed) { *size = needed; hr = DXGI_ERROR_MORE_DATA; }
        else
        {
            if (entry->is_interface)
            {
                if (entry->object) entry->object->AddRef();
                *static_cast<IUnknown **>(data) = entry->object;
            }
            else memcpy(data, entry->data, entry->size);
            *size = needed;
        }
        ReleaseSRWLockShared(&lock);
        return hr;
    }
    ReleaseSRWLockShared(&lock);
    *size = 0;
    return DXGI_ERROR_NOT_FOUND;
}

HRESULT Native12PrivateData::Set(REFGUID guid, UINT size, const void *data, IUnknown *object)
{
    if (object) return Store(guid, 0, NULL, object, true);
    return Store(guid, size, data, NULL, false);
}

HRESULT Native12PrivateData::SetInterface(REFGUID guid, IUnknown *object)
{
    return Store(guid, 0, NULL, object, true);
}

HRESULT Native12PrivateData::Store(REFGUID guid, UINT size, const void *data, IUnknown *object, bool is_interface)
{
    Entry *fresh = NULL;
    if (is_interface || (data && size))
    {
        fresh = static_cast<Entry *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
                sizeof(Entry) + (is_interface ? 0 : size)));
        if (!fresh) return E_OUTOFMEMORY;
        fresh->guid = guid;
        fresh->size = is_interface ? 0 : size;
        fresh->object = object;
        fresh->is_interface = is_interface;
        if (object) object->AddRef();
        else if (!is_interface) memcpy(fresh->data, data, size);
    }
    AcquireSRWLockExclusive(&lock);
    Entry **link = &head, *old = NULL;
    while (*link)
    {
        if (IsEqualGUID((*link)->guid, guid))
        {
            old = *link;
            *link = old->next;
            break;
        }
        link = &(*link)->next;
    }
    if (fresh)
    {
        fresh->next = head;
        head = fresh;
    }
    ReleaseSRWLockExclusive(&lock);
    if (old)
    {
        if (old->object) old->object->Release();
        HeapFree(GetProcessHeap(), 0, old);
    }
    return (fresh || old) ? S_OK : S_FALSE;
}

static HRESULT APIENTRY Native12QueryAdapter(HANDLE handle, const D3DDDICB_QUERYADAPTERINFO *args)
{
    if (!args || !handle || reinterpret_cast<ULONG_PTR>(handle) > ~0u) return E_INVALIDARG;
    D3DKMT_QUERYADAPTERINFO query = {};
    query.hAdapter = static_cast<D3DKMT_HANDLE>(reinterpret_cast<ULONG_PTR>(handle));
    query.Type = KMTQAITYPE_UMDRIVERPRIVATE;
    query.pPrivateDriverData = args->pPrivateDriverData;
    query.PrivateDriverDataSize = args->PrivateDriverDataSize;
    return Native12StatusToHresult(D3DKMTQueryAdapterInfo(&query));
}

static HRESULT APIENTRY Native12QueryAdapter2(HANDLE handle, const D3DDDICB_QUERYADAPTERINFO2 *args)
{
    return RosUmdQueryAdapterInfo2(handle, args, D3DKMTQueryAdapterInfo);
}

Native12Device *Native12Device::FromRuntime(HANDLE runtime)
{
    Native12Device *found = NULL;
    AcquireSRWLockShared(&Native12DeviceListLock);
    for (Native12Device *device = Native12DeviceList; device; device = device->next)
    {
        if (device->runtime_device == runtime)
        {
            found = device;
            break;
        }
    }
    ReleaseSRWLockShared(&Native12DeviceListLock);
    return found;
}

Native12Device *Native12Device::FromKernelHandle(HANDLE handle)
{
    Native12Device *found = NULL;
    AcquireSRWLockShared(&Native12DeviceListLock);
    for (Native12Device *device = Native12DeviceList; device; device = device->next)
    {
        if (device->runtime_device == handle
                || reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(device->km_adapter)) == handle)
        {
            found = device;
            break;
        }
    }
    ReleaseSRWLockShared(&Native12DeviceListLock);
    return found;
}

typedef HRESULT (APIENTRY *Native12KernelCallback)(HANDLE, void *);


static HRESULT Native12TraceKernelCallback(UINT index, HANDLE handle, void *args)
{
    Native12Device *device = Native12Device::FromKernelHandle(handle);
    if (!device) return E_INVALIDARG;
    Native12KernelCallback real = reinterpret_cast<Native12KernelCallback *>(&device->driver_callbacks)[index];
    HRESULT hr = real(handle, args);
    if (FAILED(hr)) WARN("Kernel callback slot %u failed, hr %#lx.\n", index, hr);
    else if (index == offsetof(D3DDDI_DEVICECALLBACKS, pfnMapGpuVirtualAddressCb) / sizeof(void *))
    {
        const D3DDDI_MAPGPUVIRTUALADDRESS *map = static_cast<const D3DDDI_MAPGPUVIRTUALADDRESS *>(args);
        TRACE("Map allocation %#x, base %#I64x, range %#I64x-%#I64x, offset %#I64x, pages %#I64x, "
                "protection %#I64x/%#I64x -> %#I64x, fence %#I64x, hr %#lx.\n", map->hAllocation,
                map->BaseAddress, map->MinimumAddress, map->MaximumAddress, map->OffsetInPages,
                map->SizeInPages, map->Protection.Value, map->DriverProtection, map->VirtualAddress,
                map->PagingFenceValue, hr);
    }
    else if (index == offsetof(D3DDDI_DEVICECALLBACKS, pfnSubmitCommandCb) / sizeof(void *))
    {
        const D3DDDICB_SUBMITCOMMAND *submit = static_cast<const D3DDDICB_SUBMITCOMMAND *>(args);
        TRACE("Submit commands %#I64x, length %u, flags %#x, %u contexts, first %p, private data %u bytes, hr %#lx.\n",
                submit->Commands, submit->CommandLength, submit->Flags.Value, submit->BroadcastContextCount,
                submit->BroadcastContext[0], submit->PrivateDriverDataSize, hr);
    }
    else if (index == offsetof(D3DDDI_DEVICECALLBACKS, pfnSignalSynchronizationObjectFromGpu2Cb) / sizeof(void *))
    {
        const D3DDDICB_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2 *signal =
                static_cast<const D3DDDICB_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2 *>(args);
        TRACE("Signal %u objects, first %#x, flags %#x, %lu contexts, value %#I64x, hr %#lx.\n",
                signal->ObjectCount, signal->ObjectCount ? signal->ObjectHandleArray[0] : 0, signal->Flags.Value,
                signal->BroadcastContextCount, signal->FenceValue, hr);
    }
    else TRACE("Kernel callback slot %u.\n", index);
    return hr;
}

template <UINT Index> static HRESULT APIENTRY Native12KernelThunk(HANDLE handle, void *args)
{
    return Native12TraceKernelCallback(Index, handle, args);
}

#define NATIVE12_THUNK(n) reinterpret_cast<void *>(static_cast<Native12KernelCallback>(Native12KernelThunk<n>))
#define NATIVE12_THUNKS8(n) NATIVE12_THUNK(n), NATIVE12_THUNK(n + 1), NATIVE12_THUNK(n + 2), \
        NATIVE12_THUNK(n + 3), NATIVE12_THUNK(n + 4), NATIVE12_THUNK(n + 5), NATIVE12_THUNK(n + 6), \
        NATIVE12_THUNK(n + 7)

static void *const Native12KernelThunks[] =
{
    NATIVE12_THUNKS8(0), NATIVE12_THUNKS8(8), NATIVE12_THUNKS8(16), NATIVE12_THUNKS8(24),
    NATIVE12_THUNKS8(32), NATIVE12_THUNKS8(40), NATIVE12_THUNKS8(48), NATIVE12_THUNKS8(56),
    NATIVE12_THUNKS8(64), NATIVE12_THUNKS8(72), NATIVE12_THUNKS8(80), NATIVE12_THUNKS8(88),
};

static_assert(sizeof(D3DDDI_DEVICECALLBACKS) <= sizeof(Native12KernelThunks), "kernel callback thunk count");

static void APIENTRY Native12SetError(D3D10DDI_HRTDEVICE handle, HRESULT hr)
{
    Native12Device *device = Native12Device::FromRuntime(handle.handle);
    WARN("Driver reported device error %#lx.\n", hr);
    hr = NativeDriverErrorToApi(hr);
    if (device && FAILED(hr)) device->ReportError(hr);
}

/* An error the driver reports while it creates an object on this thread fails that creation. */
void Native12Device::BeginCreation(CreationError *creation)
{
    creation->thread = GetCurrentThreadId();
    creation->error = S_OK;
    AcquireSRWLockExclusive(&creation_lock);
    creation->next = creation_errors;
    creation_errors = creation;
    ReleaseSRWLockExclusive(&creation_lock);
}

HRESULT Native12Device::EndCreation(CreationError *creation)
{
    CreationError **link = &creation_errors;

    assert(creation->thread == GetCurrentThreadId());
    AcquireSRWLockExclusive(&creation_lock);
    while (*link != creation)
    {
        assert(*link);
        link = &(*link)->next;
    }
    *link = creation->next;
    ReleaseSRWLockExclusive(&creation_lock);
    if (FAILED(creation->error)) return creation->error;
    return d3d12_runtime_device_removed(&validation) ? DXGI_ERROR_DEVICE_REMOVED : S_OK;
}

void Native12Device::ReportError(HRESULT hr)
{
    const DWORD thread = GetCurrentThreadId();
    CreationError *creation;

    assert(FAILED(hr));
    AcquireSRWLockShared(&creation_lock);
    for (creation = creation_errors; creation && creation->thread != thread; creation = creation->next);
    if (creation && SUCCEEDED(creation->error)) creation->error = hr;
    ReleaseSRWLockShared(&creation_lock);
    if (hr != E_OUTOFMEMORY && SUCCEEDED(RefreshRemovedReason()))
        InterlockedCompareExchange(reinterpret_cast<LONG *>(&removed_reason), hr, S_OK);
}

static void APIENTRY Native12SetCommandListError(D3D12DDI_HRTCOMMANDLIST handle, HRESULT hr)
{
    Native12SetCommandListErrorObject(handle.handle, hr);
}

static void APIENTRY Native12SetCommandListTable(D3D12DDI_HRTCOMMANDLIST list, D3D12DDI_HRTTABLE table)
{
    Native12SetCommandListTableObject(list.handle, table.handle);
}

static HRESULT APIENTRY Native12CreateContext(D3D12DDI_HRTCOMMANDQUEUE queue, D3DDDICB_CREATECONTEXT *args)
{
    Native12Device *device = Native12QueueDevice(queue.handle);
    if (!device || !device->kernel_callbacks.pfnCreateContextCb) return E_INVALIDARG;
    HRESULT hr = device->kernel_callbacks.pfnCreateContextCb(device->runtime_device, args);
    TRACE("queue %p, node %u, engine affinity %#x, flags %#x, context %p, hr %#lx.\n", queue.handle,
            args->NodeOrdinal, args->EngineAffinity, args->Flags.Value, args->hContext, hr);
    if (SUCCEEDED(hr)) Native12QueueAddContext(queue.handle, args->hContext, args->NodeOrdinal);
    return hr;
}

static HRESULT APIENTRY Native12CreateContextVirtual(D3D12DDI_HRTCOMMANDQUEUE queue,
        D3DDDICB_CREATECONTEXTVIRTUAL *args)
{
    Native12Device *device = Native12QueueDevice(queue.handle);
    if (!device || !device->kernel_callbacks.pfnCreateContextVirtualCb) return E_INVALIDARG;
    HRESULT hr = device->kernel_callbacks.pfnCreateContextVirtualCb(device->runtime_device, args);
    TRACE("queue %p, node %u, engine affinity %#x, flags %#x, context %p, hr %#lx.\n", queue.handle,
            args->NodeOrdinal, args->EngineAffinity, args->Flags.Value, args->hContext, hr);
    if (SUCCEEDED(hr)) Native12QueueAddContext(queue.handle, args->hContext, args->NodeOrdinal);
    return hr;
}

static HRESULT APIENTRY Native12DestroyContext(D3D12DDI_HRTCOMMANDQUEUE queue, const D3DDDICB_DESTROYCONTEXT *args)
{
    Native12Device *device = Native12QueueDevice(queue.handle);
    if (!device || !device->kernel_callbacks.pfnDestroyContextCb) return E_INVALIDARG;
    Native12QueueRemoveContext(queue.handle, args->hContext);
    HRESULT hr = device->kernel_callbacks.pfnDestroyContextCb(device->runtime_device, args);
    TRACE("queue %p, context %p, hr %#lx.\n", queue.handle, args->hContext, hr);
    return hr;
}

static HRESULT APIENTRY Native12CreatePagingQueue(D3D12DDI_HRTCOMMANDQUEUE queue, D3DDDICB_CREATEPAGINGQUEUE *args)
{
    Native12Device *device = Native12QueueDevice(queue.handle);
    if (!device || !device->kernel_callbacks.pfnCreatePagingQueueCb) return E_INVALIDARG;
    HRESULT hr = device->kernel_callbacks.pfnCreatePagingQueueCb(device->runtime_device, args);
    TRACE("queue %p, paging queue %#x, hr %#lx.\n", queue.handle, args->hPagingQueue, hr);
    return hr;
}

static HRESULT APIENTRY Native12DestroyPagingQueue(D3D12DDI_HRTCOMMANDQUEUE queue,
        const D3DDDI_DESTROYPAGINGQUEUE *args)
{
    Native12Device *device = Native12QueueDevice(queue.handle);
    if (!device || !device->kernel_callbacks.pfnDestroyPagingQueueCb) return E_INVALIDARG;
    return device->kernel_callbacks.pfnDestroyPagingQueueCb(device->runtime_device, args);
}

static HRESULT APIENTRY Native12MakeResident(D3D12DDI_HRTDEVICE handle, D3D12DDI_HRTPAGINGQUEUE queue,
        D3DDDI_MAKERESIDENT *args)
{
    Native12Device *device = Native12Device::FromRuntime(handle.handle);
    if (!device || !args || !device->kernel_callbacks.pfnMakeResidentCb) return E_INVALIDARG;
    if (queue.handle == &device->paging_queue) args->hPagingQueue = device->paging_queue.hPagingQueue;
    HRESULT hr = device->kernel_callbacks.pfnMakeResidentCb(device->runtime_device, args);
    TRACE("paging queue %#x, %u allocations, flags %#x, fence %#I64x, hr %#lx.\n", args->hPagingQueue,
            args->NumAllocations, args->Flags.Value, args->PagingFenceValue, hr);
    return hr;
}

static HRESULT APIENTRY Native12Evict(D3D12DDI_HRTDEVICE handle, const D3DDDICB_EVICT *args)
{
    Native12Device *device = Native12Device::FromRuntime(handle.handle);
    if (!device || !args || !device->kernel_callbacks.pfnEvictCb) return E_INVALIDARG;
    D3DDDICB_EVICT copy = *args;
    HRESULT hr = device->kernel_callbacks.pfnEvictCb(device->runtime_device, &copy);
    TRACE("%u allocations, flags %#x, hr %#lx.\n", args->NumAllocations, args->Flags.Value, hr);
    return hr;
}

static HRESULT APIENTRY Native12ReclaimAllocations2(D3D12DDI_HRTDEVICE handle, D3D12DDI_HRTPAGINGQUEUE queue,
        D3D12DDICB_RECLAIMALLOCATIONS2 *args)
{
    Native12Device *device = Native12Device::FromRuntime(handle.handle);
    if (!device || !args || !device->kernel_callbacks.pfnReclaimAllocations2Cb) return E_INVALIDARG;
    D3DDDICB_RECLAIMALLOCATIONS2 reclaim = {};
    reclaim.PagingQueue = queue.handle == &device->paging_queue ? device->paging_queue.hPagingQueue : 0;
    reclaim.NumAllocations = args->NumAllocations;
    reclaim.HandleList = args->HandleList;
    reclaim.pDiscarded = args->pDiscarded;
    HRESULT hr = device->kernel_callbacks.pfnReclaimAllocations2Cb(device->runtime_device, &reclaim);
    args->PagingFenceValue = reclaim.PagingFenceValue;
    TRACE("%u allocations, hr %#lx.\n", args->NumAllocations, hr);
    return hr;
}

static HRESULT APIENTRY Native12OfferAllocations(D3D12DDI_HRTDEVICE handle, const D3D12DDICB_OFFERALLOCATIONS *args)
{
    Native12Device *device = Native12Device::FromRuntime(handle.handle);
    if (!device || !args || !device->kernel_callbacks.pfnOfferAllocationsCb) return E_INVALIDARG;
    D3DDDICB_OFFERALLOCATIONS offer = {};
    offer.HandleList = args->HandleList;
    offer.NumAllocations = args->NumAllocations;
    offer.Priority = args->Priority;
    HRESULT hr = device->kernel_callbacks.pfnOfferAllocationsCb(device->runtime_device, &offer);
    TRACE("%u allocations, priority %u, hr %#lx.\n", args->NumAllocations, args->Priority, hr);
    return hr;
}

static HRESULT APIENTRY Native12Allocate(D3D12DDI_HRTDEVICE handle, D3D12DDICB_ALLOCATE_0022 *args)
{
    Native12Device *device = Native12Device::FromRuntime(handle.handle);
    if (!device || !args || !args->NumAllocations || !args->pAllocationInfo
            || !device->kernel_callbacks.pfnAllocateCb)
        return E_INVALIDARG;

    D3DDDI_ALLOCATIONINFO2 local[8];
    D3DDDI_ALLOCATIONINFO2 *info = local;
    if (args->NumAllocations > ARRAYSIZE(local))
    {
        info = static_cast<D3DDDI_ALLOCATIONINFO2 *>(
                HeapAlloc(GetProcessHeap(), 0, args->NumAllocations * sizeof(*info)));
        if (!info) return E_OUTOFMEMORY;
    }
    ZeroMemory(info, args->NumAllocations * sizeof(*info));
    for (UINT i = 0; i < args->NumAllocations; ++i)
    {
        const D3D12DDI_ALLOCATION_INFO_0022 &source = args->pAllocationInfo[i];
        info[i].pSystemMem = source.pSystemMem;
        info[i].pPrivateDriverData = source.pPrivateDriverData;
        info[i].PrivateDriverDataSize = source.PrivateDriverDataSize;
        info[i].VidPnSourceId = source.VidPnSourceId;
        info[i].Flags.Primary = !!(source.Flags & D3D12DDI_ALLOCATION_INFO_FLAGS_0022_PRIMARY);
        info[i].Flags.Stereo = !!(source.Flags & D3D12DDI_ALLOCATION_INFO_FLAGS_0022_STEREO);
        if (source.Flags & D3D12DDI_ALLOCATION_INFO_FLAGS_0022_OVERRIDE_PRIORITY)
        {
            info[i].Flags.OverridePriority = 1;
            info[i].Priority = source.Priority;
        }
    }

    Native12NameDisplay(&device->display_requests, args->hResource, args->NumAllocations, info);
    D3DDDICB_ALLOCATE allocate = {};
    allocate.pPrivateDriverData = args->pPrivateDriverData;
    allocate.PrivateDriverDataSize = args->PrivateDriverDataSize;
    allocate.hResource = args->hResource;
    allocate.NumAllocations = args->NumAllocations;
    allocate.pAllocationInfo2 = info;
    HRESULT hr = device->kernel_callbacks.pfnAllocateCb(device->runtime_device, &allocate);
    TRACE("resource %p, %u allocations, private data %u bytes, first %#x, hr %#lx.\n", args->hResource,
            args->NumAllocations, args->PrivateDriverDataSize, info[0].hAllocation, hr);
    if (SUCCEEDED(hr))
    {
        args->hKMResource = allocate.hKMResource;
        Native12RecordDisplay(&device->display_requests, args->hResource, args->NumAllocations, info);
        for (UINT i = 0; i < args->NumAllocations; ++i)
        {
            args->pAllocationInfo[i].hAllocation = info[i].hAllocation;
            args->pAllocationInfo[i].GpuVirtualAddress = info[i].GpuVirtualAddress;
        }
    }
    else
    {
        WARN("Allocation of %u items for resource %p failed, hr %#lx.\n", args->NumAllocations,
                args->hResource, hr);
    }
    if (info != local) HeapFree(GetProcessHeap(), 0, info);
    return hr;
}

static HRESULT APIENTRY Native12KernelAllocate(HANDLE handle, D3DDDICB_ALLOCATE *args)
{
    Native12Device *device = Native12Device::FromKernelHandle(handle);
    if (!device || !args || !args->NumAllocations || !args->pAllocationInfo
            || !device->kernel_callbacks.pfnAllocateCb)
        return E_INVALIDARG;

    D3DDDI_ALLOCATIONINFO2 local[8];
    D3DDDI_ALLOCATIONINFO2 *info = local;
    if (args->NumAllocations > ARRAYSIZE(local))
    {
        info = static_cast<D3DDDI_ALLOCATIONINFO2 *>(
                HeapAlloc(GetProcessHeap(), 0, args->NumAllocations * sizeof(*info)));
        if (!info) return E_OUTOFMEMORY;
    }
    ZeroMemory(info, args->NumAllocations * sizeof(*info));
    for (UINT i = 0; i < args->NumAllocations; ++i)
    {
        const D3DDDI_ALLOCATIONINFO &source = args->pAllocationInfo[i];
        info[i].pSystemMem = source.pSystemMem;
        info[i].pPrivateDriverData = source.pPrivateDriverData;
        info[i].PrivateDriverDataSize = source.PrivateDriverDataSize;
        info[i].VidPnSourceId = source.VidPnSourceId;
        info[i].Flags.Primary = source.Flags.Primary;
        info[i].Flags.Stereo = source.Flags.Stereo;
    }

    Native12NameDisplay(&device->display_requests, args->hResource, args->NumAllocations, info);
    D3DDDICB_ALLOCATE allocate = *args;
    allocate.pAllocationInfo2 = info;
    HRESULT hr = device->kernel_callbacks.pfnAllocateCb(handle, &allocate);
    TRACE("resource %p, %u allocations, private data %u bytes, first %#x, hr %#lx.\n", args->hResource,
            args->NumAllocations, args->PrivateDriverDataSize, info[0].hAllocation, hr);
    if (SUCCEEDED(hr))
    {
        args->hKMResource = allocate.hKMResource;
        Native12RecordDisplay(&device->display_requests, args->hResource, args->NumAllocations, info);
        for (UINT i = 0; i < args->NumAllocations; ++i)
            args->pAllocationInfo[i].hAllocation = info[i].hAllocation;
    }
    if (info != local) HeapFree(GetProcessHeap(), 0, info);
    return hr;
}

static HRESULT APIENTRY Native12Deallocate(D3D12DDI_HRTDEVICE handle, const D3D12DDICB_DEALLOCATE_0022 *args)
{
    Native12Device *device = Native12Device::FromRuntime(handle.handle);
    if (!device || !args || !device->kernel_callbacks.pfnDeallocate2Cb) return E_INVALIDARG;
    D3DDDICB_DEALLOCATE2 deallocate = {};
    deallocate.hResource = args->hResource;
    deallocate.NumAllocations = args->NumAllocations;
    deallocate.HandleList = args->HandleList;
    deallocate.Flags.AssumeNotInUse = !!(args->Flags & D3D12DDI_DEALLOCATE_FLAGS_0022_ASSUME_NOT_IN_USE);
    deallocate.Flags.SynchronousDestroy = !!(args->Flags & D3D12DDI_DEALLOCATE_FLAGS_0022_SYNCHRONOUS_DESTROY);
    HRESULT hr = device->kernel_callbacks.pfnDeallocate2Cb(device->runtime_device, &deallocate);
    TRACE("resource %p, %u allocations, flags %#x, hr %#lx.\n", args->hResource, args->NumAllocations,
            args->Flags, hr);
    return hr;
}

static HRESULT APIENTRY Native12CreateSchedulingGroupContext(D3D12DDI_HRTSCHEDULINGGROUP_0050,
        D3DDDICB_CREATECONTEXT *)
{
    FIXME("Scheduling group contexts are not implemented.\n");
    return E_NOTIMPL;
}

static HRESULT APIENTRY Native12CreateSchedulingGroupContextVirtual(D3D12DDI_HRTSCHEDULINGGROUP_0050,
        D3DDDICB_CREATECONTEXTVIRTUAL *)
{
    FIXME("Scheduling group contexts are not implemented.\n");
    return E_NOTIMPL;
}

static HRESULT APIENTRY Native12CreateHwQueue(D3D12DDI_HRTCOMMANDQUEUE, D3DDDICB_CREATEHWQUEUE *)
{
    FIXME("Hardware queues are not implemented.\n");
    return E_NOTIMPL;
}

DWORD WINAPI Native12BackgroundWorker(void *parameter)
{
    Native12BackgroundWork *work = static_cast<Native12BackgroundWork *>(parameter);
    Native12Device *device = work->device;

    work->callback(work->context);
    HeapFree(GetProcessHeap(), 0, work);
    if (device)
    {
        device->BackgroundDone();
        device->Release();
    }
    return 0;
}

HRESULT Native12Device::QueueBackground(Native12BackgroundWork *work)
{
    bool deferred;

    AddRef();
    AcquireSRWLockExclusive(&background_lock);
    deferred = background_disabled;
    if (deferred)
    {
        work->next = background_deferred;
        background_deferred = work;
    }
    else ++background_running;
    ReleaseSRWLockExclusive(&background_lock);
    if (deferred || QueueUserWorkItem(Native12BackgroundWorker, work, WT_EXECUTEDEFAULT)) return S_OK;
    HRESULT hr = HRESULT_FROM_WIN32(GetLastError());
    HeapFree(GetProcessHeap(), 0, work);
    BackgroundDone();
    Release();
    return hr;
}

void Native12Device::BackgroundDone()
{
    HANDLE events[ARRAYSIZE(background_events)];
    UINT count = 0;

    AcquireSRWLockExclusive(&background_lock);
    if (!--background_running)
    {
        for (UINT i = 0; i < ARRAYSIZE(background_events); ++i)
        {
            if (!background_events[i]) continue;
            events[count++] = background_events[i];
            background_events[i] = NULL;
        }
    }
    ReleaseSRWLockExclusive(&background_lock);
    for (UINT i = 0; i < count; ++i) SetEvent(events[i]);
}

static HRESULT APIENTRY Native12QueueBackgroundWork(D3D12DDI_HRTDEVICE runtime, PFND3D12DDI_UMD_CALLBACK_METHOD callback,
        PFND3D12DDI_UMD_CALLBACK_METHOD, void *context)
{
    if (!callback) return E_INVALIDARG;
    Native12BackgroundWork *work = static_cast<Native12BackgroundWork *>(
            HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*work)));
    if (!work) return E_OUTOFMEMORY;
    work->callback = callback;
    work->context = context;
    work->device = Native12Device::FromRuntime(runtime.handle);
    if (work->device) return work->device->QueueBackground(work);
    if (!QueueUserWorkItem(Native12BackgroundWorker, work, WT_EXECUTEDEFAULT))
    {
        HeapFree(GetProcessHeap(), 0, work);
        return HRESULT_FROM_WIN32(GetLastError());
    }
    return S_OK;
}

static D3D_FEATURE_LEVEL Native12LevelFromPipeline(D3D12DDI_3DPIPELINELEVEL level)
{
    switch (level)
    {
        case D3D12DDI_3DPIPELINELEVEL_11_0: return D3D_FEATURE_LEVEL_11_0;
        case D3D12DDI_3DPIPELINELEVEL_11_1: return D3D_FEATURE_LEVEL_11_1;
        case D3D12DDI_3DPIPELINELEVEL_12_0: return D3D_FEATURE_LEVEL_12_0;
        case D3D12DDI_3DPIPELINELEVEL_12_1: return D3D_FEATURE_LEVEL_12_1;
        case D3D12DDI_3DPIPELINELEVEL_12_2: return D3D_FEATURE_LEVEL_12_2;
        default: return static_cast<D3D_FEATURE_LEVEL>(0);
    }
}

HRESULT Native12Driver::QueryCaps(D3D12DDICAPS_TYPE type, void *info, void *data, UINT size)
{
    D3D12DDIARG_GETCAPS caps = {};
    caps.Type = type;
    caps.pInfo = info;
    caps.pData = data;
    caps.DataSize = size;
    return adapter_functions.pfnGetCaps(driver_adapter, &caps);
}

HRESULT Native12Device::QueryFeature106(D3D12DDICAPS_TYPE type, void *data, UINT size, BOOL *supported)
{
    BYTE answer[64];
    SIZE_T offset = reinterpret_cast<BYTE *>(supported) - static_cast<BYTE *>(data);
    BOOL answered;

    if (ddi_build < D3D12DDI_BUILD_VERSION_0106)
    {
        *supported = TRUE;
        return S_OK;
    }
    if (size > sizeof(answer) || offset + sizeof(BOOL) > size) return E_INVALIDARG;
    /* A driver that cannot answer is reported like Windows 11 does, and the caller's data stays as it was */
    memcpy(answer, data, size);
    if (FAILED(QueryCaps(type, NULL, answer, size))) return E_UNEXPECTED;
    memcpy(&answered, answer + offset, sizeof(answered));
    /* Optional only on D3D_FEATURE_LEVEL_1_0_GENERIC, which this runtime does not create. */
    if (!answered) return DXGI_ERROR_DRIVER_INTERNAL_ERROR;
    memcpy(data, answer, size);
    return S_OK;
}

static const ROS_UMD_ADAPTER_CALLBACKS Native12AdapterCallbacks = { Native12QueryAdapter, NULL, Native12QueryAdapter2 };

HRESULT Native12Driver::Open(IDXGIAdapter *selected_adapter, D3D_FEATURE_LEVEL minimum_level, BOOL *driver_found)
{
    DXGI_ADAPTER_DESC desc;
    HRESULT hr = selected_adapter->GetDesc(&desc);
    if (FAILED(hr)) return hr;
    luid = desc.AdapterLuid;
    render_luid = luid;

    if (FAILED(NativeOpenRenderAdapter(&render_luid, &km_adapter))) return DXGI_ERROR_UNSUPPORTED;

    D3DKMT_UMDFILENAMEINFO name = {};
    name.Version = KMTUMDVERSION_DX12;
    D3DKMT_QUERYADAPTERINFO query = {};
    query.hAdapter = km_adapter;
    query.Type = KMTQAITYPE_UMDRIVERNAME;
    query.pPrivateDriverData = &name;
    query.PrivateDriverDataSize = sizeof(name);
    if (D3DKMTQueryAdapterInfo(&query) < 0 || !name.UmdFileName[0]) return DXGI_ERROR_UNSUPPORTED;
    name.UmdFileName[MAX_PATH - 1] = 0;
    DWORD load_flags = 0;
    if ((name.UmdFileName[0] == '\\' && name.UmdFileName[1] == '\\')
            || (name.UmdFileName[1] == ':' && name.UmdFileName[2] == '\\'))
        load_flags = LOAD_WITH_ALTERED_SEARCH_PATH;
    umd = LoadLibraryExW(name.UmdFileName, NULL, load_flags);
    if (!umd) return DXGI_ERROR_UNSUPPORTED;
    PFND3D12DDI_OPENADAPTER open_adapter =
            reinterpret_cast<PFND3D12DDI_OPENADAPTER>(GetProcAddress(umd, "OpenAdapter12"));
    if (!open_adapter) return DXGI_ERROR_UNSUPPORTED;

    D3D12DDIARG_OPENADAPTER args = {};
    args.hRTAdapter.handle = reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(km_adapter));
    args.pAdapterCallbacks = reinterpret_cast<const D3DDDI_ADAPTERCALLBACKS *>(&Native12AdapterCallbacks);
    args.pAdapterFuncs = reinterpret_cast<D3D12DDI_ADAPTERFUNCS *>(&adapter_functions);
    if (FAILED(hr = open_adapter(&args)))
    {
        WARN("OpenAdapter12 failed, hr %#lx.\n", hr);
        return DXGI_ERROR_UNSUPPORTED;
    }
    driver_adapter = args.hAdapter;
    adapter_open = true;
    if (!adapter_functions.pfnGetSupportedVersions || !adapter_functions.pfnGetCaps
            || !adapter_functions.pfnCalcPrivateDeviceSize || !adapter_functions.pfnCreateDevice
            || !adapter_functions.pfnFillDDITable || !adapter_functions.pfnCloseAdapter)
        return DXGI_ERROR_UNSUPPORTED;

    UINT32 version_count = 0;
    if (FAILED(adapter_functions.pfnGetSupportedVersions(driver_adapter, &version_count, NULL))
            || !version_count || version_count > 4096)
        return DXGI_ERROR_UNSUPPORTED;
    UINT64 *versions = static_cast<UINT64 *>(HeapAlloc(GetProcessHeap(), 0, version_count * sizeof(*versions)));
    if (!versions) return E_OUTOFMEMORY;
    UINT32 capacity = version_count;
    ddi_build = 0;
    if (SUCCEEDED(adapter_functions.pfnGetSupportedVersions(driver_adapter, &version_count, versions)))
        ddi_build = Native12SelectDdiBuild(versions, version_count < capacity ? version_count : capacity);
    HeapFree(GetProcessHeap(), 0, versions);
    if (!ddi_build)
    {
        WARN("The driver offers none of the D3D12 DDI builds %u, %u and %u.\n", D3D12DDI_BUILD_VERSION_0110,
                D3D12DDI_BUILD_VERSION_0102, D3D12DDI_BUILD_VERSION_0082);
        return DXGI_ERROR_UNSUPPORTED;
    }
    *driver_found = TRUE;

    D3D12DDI_3DPIPELINELEVEL pipeline_level = static_cast<D3D12DDI_3DPIPELINELEVEL>(0);
    if (FAILED(hr = QueryCaps(D3D12DDICAPS_TYPE_3DPIPELINESUPPORT, NULL, &pipeline_level, sizeof(pipeline_level))))
        return DXGI_ERROR_UNSUPPORTED;
    D3D12DDI_3DPIPELINESUPPORT1_DATA_0081 support = { NATIVE12_MAXIMUM_PIPELINE_LEVEL, pipeline_level };
    hr = QueryCaps(D3D12DDICAPS_TYPE_0081_3DPIPELINESUPPORT1, NULL, &support, sizeof(support));
    pipeline_level = Native12SelectPipelineLevel(pipeline_level, hr, support.MaximumDriverSupportedFeatureLevel);
    feature_level = Native12LevelFromPipeline(pipeline_level);
    if (!feature_level || feature_level < minimum_level) return DXGI_ERROR_UNSUPPORTED;

    D3D12DDIARG_CALCPRIVATEDEVICESIZE size_args = {};
    size_args.Interface = NATIVE12_DDI_INTERFACE;
    size_args.Version = ddi_build << 16;
    device_size = adapter_functions.pfnCalcPrivateDeviceSize(driver_adapter, &size_args);
    return device_size ? S_OK : E_FAIL;
}

void Native12Driver::CloseAdapter()
{
    if (adapter_open && adapter_functions.pfnCloseAdapter) adapter_functions.pfnCloseAdapter(driver_adapter);
    adapter_open = false;
}

void Native12Driver::Close()
{
    CloseAdapter();
    if (km_adapter)
    {
        D3DKMT_CLOSEADAPTER close = {};
        close.hAdapter = km_adapter;
        D3DKMTCloseAdapter(&close);
        km_adapter = 0;
    }
    if (umd) FreeLibrary(umd);
    umd = NULL;
}

Native12Device::Native12Device(const Native12Driver &opened) : Native12Driver(opened)
{
    driver_device.pDrvPrivate = reinterpret_cast<BYTE *>(this) + Native12PartOffset<Native12Device>();
}

HRESULT Native12Device::Initialize(IDXGIAdapter *selected_adapter)
{
    HRESULT hr;

    d3d12_runtime_init(&validation, &Native12RuntimeCallbacks, this, &removed_reason, GetNodeCount());
    validation.anisotropic_point_mip = ddi_build >= D3D12DDI_BUILD_VERSION_0102;
    d3d12_dred_enablement(&dred_auto_breadcrumbs, &dred_page_fault);
    configuration_flags = d3d12_device_configuration_flags();

    D3DKMT_CREATEDEVICE create = {};
    create.hAdapter = km_adapter;
    if (FAILED(hr = Native12StatusToHresult(D3DKMTCreateDevice(&create)))) return hr;
    km_device = create.hDevice;

    runtime = LoadLibraryW(L"d3dumdrt.dll");
    if (!runtime) return HRESULT_FROM_WIN32(GetLastError());
    typedef HRESULT (WINAPI *CreateCallbacks)(D3DKMT_HANDLE, D3DKMT_HANDLE, UINT, D3DDDI_DEVICECALLBACKS *, HANDLE *);
    CreateCallbacks create_callbacks =
            reinterpret_cast<CreateCallbacks>(GetProcAddress(runtime, "D3DUmdRtCreateDeviceCallbacksEx"));
    destroy_callbacks =
            reinterpret_cast<HRESULT (WINAPI *)(HANDLE)>(GetProcAddress(runtime, "D3DUmdRtDestroyDeviceCallbacks"));
    release_resource = reinterpret_cast<HRESULT (WINAPI *)(HANDLE, HANDLE)>(
            GetProcAddress(runtime, "D3DUmdRtReleaseResource"));
    register_resource = reinterpret_cast<HRESULT (WINAPI *)(HANDLE, HANDLE, D3DKMT_CREATEALLOCATIONFLAGS,
            const void *, UINT)>(GetProcAddress(runtime, "D3DUmdRtRegisterResource"));
    get_resource_handles = reinterpret_cast<HRESULT (WINAPI *)(HANDLE, HANDLE, D3DKMT_HANDLE *, D3DKMT_HANDLE *)>(
            GetProcAddress(runtime, "D3DUmdRtGetResourceHandles"));
    adopt_resource = reinterpret_cast<HRESULT (WINAPI *)(HANDLE, HANDLE, D3DKMT_HANDLE, D3DKMT_HANDLE, D3DKMT_HANDLE)>(
            GetProcAddress(runtime, "D3DUmdRtAdoptResource"));
    open_sync_from_nt_handle = reinterpret_cast<HRESULT (WINAPI *)(HANDLE, HANDLE, D3DKMT_HANDLE *, PVOID *,
            D3DGPU_VIRTUAL_ADDRESS *)>(GetProcAddress(runtime, "D3DUmdRtOpenSyncObjectFromNtHandle"));
    if (!create_callbacks || !destroy_callbacks || !release_resource) return E_NOINTERFACE;
    if (FAILED(hr = create_callbacks(km_adapter, km_device, 2, &kernel_callbacks, &runtime_device))) return hr;

    AcquireSRWLockExclusive(&Native12DeviceListLock);
    next = Native12DeviceList;
    Native12DeviceList = this;
    listed = true;
    ReleaseSRWLockExclusive(&Native12DeviceListLock);

    D3DDDICB_CREATEPAGINGQUEUE paging = {};
    paging.Priority = D3DDDI_PAGINGQUEUE_PRIORITY_NORMAL;
    if (!kernel_callbacks.pfnCreatePagingQueueCb
            || FAILED(hr = kernel_callbacks.pfnCreatePagingQueueCb(runtime_device, &paging)))
    {
        WARN("Failed to create the device paging queue, hr %#lx.\n", hr);
        return FAILED(hr) ? hr : E_NOINTERFACE;
    }
    paging_queue = paging;

    core_callbacks.pfnSetErrorCb = Native12SetError;
    core_callbacks.pfnSetCommandListErrorCb = Native12SetCommandListError;
    core_callbacks.pfnSetCommandListDDITableCb = Native12SetCommandListTable;
    core_callbacks.pfnCreateContextCb = Native12CreateContext;
    core_callbacks.pfnCreateContextVirtualCb = Native12CreateContextVirtual;
    core_callbacks.pfnDestroyContextCb = Native12DestroyContext;
    core_callbacks.pfnCreatePagingQueueCb = Native12CreatePagingQueue;
    core_callbacks.pfnDestroyPagingQueueCb = Native12DestroyPagingQueue;
    core_callbacks.pfnMakeResidentCb = Native12MakeResident;
    core_callbacks.pfnEvictCb = Native12Evict;
    core_callbacks.pfnReclaimAllocations2Cb = Native12ReclaimAllocations2;
    core_callbacks.pfnOfferAllocationsCb = Native12OfferAllocations;
    core_callbacks.pfnAllocateCb = Native12Allocate;
    core_callbacks.pfnDeallocateCb = Native12Deallocate;
    core_callbacks.pfnCreateSchedulingGroupContextCb = Native12CreateSchedulingGroupContext;
    core_callbacks.pfnCreateSchedulingGroupContextVirtualCb = Native12CreateSchedulingGroupContextVirtual;
    core_callbacks.pfnCreateHwQueueCb = Native12CreateHwQueue;
    core_callbacks.pfnQueueBackgroundProcessingWorkCb = Native12QueueBackgroundWork;

    D3D12DDIARG_CREATEDEVICE_0109 create_args = {};
    create_args.hRTDevice.handle = runtime_device;
    create_args.Interface = NATIVE12_DDI_INTERFACE;
    create_args.Version = ddi_build << 16;
    driver_callbacks = kernel_callbacks;
    driver_callbacks.pfnAllocateCb = Native12KernelAllocate;
    create_args.pKTCallbacks = &driver_callbacks;
    if (WARN_ON(d3d12))
    {
        void **real = reinterpret_cast<void **>(&driver_callbacks);
        void **traced = reinterpret_cast<void **>(&traced_callbacks);
        for (UINT i = 0; i < sizeof(driver_callbacks) / sizeof(void *); ++i)
            traced[i] = real[i] ? Native12KernelThunks[i] : NULL;
        create_args.pKTCallbacks = &traced_callbacks;
    }
    create_args.hDrvDevice = driver_device;
    create_args.p12UMCallbacks_0062 = &core_callbacks;
    if (FAILED(hr = adapter_functions.pfnCreateDevice(driver_adapter, &create_args)))
    {
        WARN("The driver failed to create a DDI build %u device, hr %#lx.\n", ddi_build, hr);
        return hr;
    }
    driver_created = true;

    D3D12DDI_HRTTABLE table = {};
    if (FAILED(hr = adapter_functions.pfnFillDDITable(driver_adapter, D3D12DDI_TABLE_TYPE_DEVICE_CORE,
            &functions, ddi_build >= D3D12DDI_BUILD_VERSION_0110 ? sizeof(functions)
                    : FIELD_OFFSET(NATIVE12_DEVICE_FUNCS, pfnGetProgramIdentifier), 0, table)))
    {
        WARN("The driver failed to fill the device table, hr %#lx.\n", hr);
        return hr;
    }
    if (FAILED(hr = adapter_functions.pfnFillDDITable(driver_adapter, D3D12DDI_TABLE_TYPE_COMMAND_QUEUE_3D,
            &queue_functions, sizeof(queue_functions), 0, table)))
    {
        WARN("The driver failed to fill the command queue table, hr %#lx.\n", hr);
        return hr;
    }
    C_ASSERT(FIELD_OFFSET(NATIVE12_DEVICE_FUNCS, pfnGetProgramIdentifier) == 122 * sizeof(void *));
    C_ASSERT(FIELD_OFFSET(NATIVE12_LIST_FUNCS, pfnBarrier) == 68 * sizeof(void *));
    SIZE_T list_table_size = ddi_build >= D3D12DDI_BUILD_VERSION_0110 ? sizeof(list_functions)
            : ddi_build >= D3D12DDI_BUILD_VERSION_0102 ? FIELD_OFFSET(NATIVE12_LIST_FUNCS, pfnSetProgram)
            : FIELD_OFFSET(NATIVE12_LIST_FUNCS, pfnBarrier);
    table.handle = &list_functions;
    if (FAILED(hr = adapter_functions.pfnFillDDITable(driver_adapter, D3D12DDI_TABLE_TYPE_COMMAND_LIST_3D,
            &list_functions, list_table_size, 0, table)))
    {
        WARN("The driver failed to fill the command list table, hr %#lx.\n", hr);
        return hr;
    }
    if (FAILED(hr = FillListTables(list_table_size))) return hr;

    D3D12DDI_TEXTURE_LAYOUT_CAPS_0026 layouts = {};
    QueryCaps(D3D12DDICAPS_TYPE_D3D12_OPTIONS, NULL, &options, sizeof(options));
    validation.mesh_shaders = options.MeshShaderTier != D3D12DDI_MESH_SHADER_TIER_NOT_SUPPORTED;
    validation.dynamic_pipeline_flags = ddi_build >= D3D12DDI_BUILD_VERSION_0099;
    if (ddi_build >= D3D12DDI_BUILD_VERSION_0102)
    {
        D3D12DDI_OPTIONS_DATA_0102 limits = {};
        if (SUCCEEDED(QueryCaps(D3D12DDICAPS_TYPE_OPTIONS_0102, NULL, &limits, sizeof(limits))))
        {
            validation.outputless_sample_counts = limits.SupportedSampleCountsWithNoOutputs;
            validation.max_sampler_heap_size = limits.MaxSamplerDescriptorHeapSize;
        }
    }
    if (ddi_build >= D3D12DDI_BUILD_VERSION_0090)
        QueryCaps(D3D12DDICAPS_TYPE_OPTIONS_0090, NULL, &relaxed_casting, sizeof(relaxed_casting));
    background_supported = options.BackgroundProcessingSupported && functions.pfnSetBackgroundProcessingMode;
    if (background_supported)
    {
        BOOL further = FALSE;
        functions.pfnSetBackgroundProcessingMode(driver_device, D3D12DDI_BACKGROUND_PROCESSING_MODE_0062_ALLOWED,
                D3D12DDI_MEASUREMENTS_ACTION_0062_KEEP_ALL, &further);
    }
    QueryCaps(D3D12DDICAPS_TYPE_SHADER, NULL, &shader_caps, sizeof(shader_caps));
    QueryCaps(D3D12DDICAPS_TYPE_ARCHITECTURE_INFO, NULL, &architecture, sizeof(architecture));
    UINT node = 0;
    QueryCaps(D3D12DDICAPS_TYPE_MEMORY_ARCHITECTURE, &node, &memory, sizeof(memory));
    QueryCaps(D3D12DDICAPS_TYPE_GPUVA_CAPS, &node, &gpuva, sizeof(gpuva));
    if (ddi_build >= D3D12DDI_BUILD_VERSION_0098)
        QueryCaps(D3D12DDICAPS_TYPE_OPTIONS_0098, NULL, &gpu_upload, sizeof(gpu_upload));
    /* GPU upload heaps of a UMA adapter are in L0. */
    if (memory.UMA) gpu_upload.L1MemoryFullyCpuAccessible = TRUE;
    TRACE("UMA %u, cache coherent %u, L1 fully CPU accessible %u.\n", memory.UMA, memory.CacheCoherent,
            gpu_upload.L1MemoryFullyCpuAccessible);
    if (FAILED(QueryCaps(D3D12DDICAPS_TYPE_0022_TEXTURE_LAYOUT, NULL, &layouts, sizeof(layouts))))
        layouts.SupportsRowMajorTexture = FALSE;
    validation.cross_adapter_row_major = !!layouts.SupportsRowMajorTexture;
    validation.resource_heap_tier = options.ResourceHeapTier;
    validation.raytracing_tier = options.RaytracingTier;
    validation.uma = memory.UMA;
    validation.gpu_upload_heaps = gpu_upload.L1MemoryFullyCpuAccessible;
    validation.sample_positions_tier = options.ProgrammableSamplePositionsTier;
    validation.tiled_resources_tier = options.TiledResourcesTier;
    FillFormatSupport(&initial_formats);
    if (ddi_build >= D3D12DDI_BUILD_VERSION_0091)
    {
        D3D12DDI_OPTIONS_DATA_0091 relaxed = {};
        if (SUCCEEDED(QueryCaps(D3D12DDICAPS_TYPE_OPTIONS_0091, NULL, &relaxed, sizeof(relaxed))))
            validation.unrestricted_copy_pitch = relaxed.UnrestrictedBufferTextureCopyPitchSupported;
    }

    UINT model_count = 0;
    D3D12DDI_D3D12_SHADER_MODELS_DATA_0011 models = {};
    models.pNumShaderModelsSupported = &model_count;
    if (SUCCEEDED(QueryCaps(D3D12DDICAPS_TYPE_0011_SHADER_MODELS, NULL, &models, sizeof(models)))
            && model_count && model_count <= 64)
    {
        D3D12DDI_SHADER_MODEL list[64];
        models.pShaderModelsSupported = list;
        if (SUCCEEDED(QueryCaps(D3D12DDICAPS_TYPE_0011_SHADER_MODELS, NULL, &models, sizeof(models))))
            for (UINT i = 0; i < model_count && i < 64; ++i)
            {
                UINT major = (list[i] >> 16) & 0xff, minor = (list[i] >> 4) & 0xf;
                if (!(list[i] & 0x5)) continue;
                UINT model = (major << 4) | minor;
                if (model > highest_shader_model) highest_shader_model = model;
            }
    }
    if (highest_shader_model > D3D_HIGHEST_SHADER_MODEL) highest_shader_model = D3D_HIGHEST_SHADER_MODEL;
    validation.sampler_feedback_tier = SamplerFeedbackTier();
    UINT depth_answer[2] = {NATIVE12_DEPTH_UNANSWERED, NATIVE12_DEPTH_UNANSWERED};
    hr = QueryCaps(static_cast<D3D12DDICAPS_TYPE>(NATIVE12_CAPS_TYPE_DEPTH_UNORDERED_ACCESS), NULL, depth_answer, sizeof(depth_answer));
    Native12DepthAnswer(hr, depth_answer, &validation.depth_unordered_access, &validation.depth_stencil_interleaved);
    TRACE("Unordered access to depth: hr %#lx, answer %#x %#x.\n", hr, depth_answer[0], depth_answer[1]);
    if (highest_shader_model >= D3D_SHADER_MODEL_6_7)
    {
        D3D12DDI_OPTIONS_DATA_0093 texture_ops = {};
        if (SUCCEEDED(QueryCaps(D3D12DDICAPS_TYPE_OPTIONS_0093, NULL, &texture_ops, sizeof(texture_ops))))
            validation.writeable_msaa = texture_ops.WriteableMSAATexturesSupported;
    }

    adapter = selected_adapter;
    adapter->AddRef();
    TRACE("Native UMD %p created D3D12 device %p, feature level %#x.\n",
            umd, this, feature_level);
    return S_OK;
}

HRESULT Native12Device::FillListTables(SIZE_T list_table_size)
{
    D3D12DDI_TABLE_REQUEST *requests;
    UINT32 count = 0, total = 2;
    HRESULT hr = S_OK;

    if (adapter_functions.pfnGetOptionalDDITables
            && SUCCEEDED(adapter_functions.pfnGetOptionalDDITables(driver_adapter, &count, NULL)) && count)
    {
        if (!(requests = static_cast<D3D12DDI_TABLE_REQUEST *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
                count * sizeof(*requests)))))
            return E_OUTOFMEMORY;
        if (SUCCEEDED(adapter_functions.pfnGetOptionalDDITables(driver_adapter, &count, requests)))
        {
            for (UINT32 i = 0; i < count; ++i)
                if (requests[i].tableType == D3D12DDI_TABLE_TYPE_COMMAND_LIST_3D) total += requests[i].numTables;
        }
        HeapFree(GetProcessHeap(), 0, requests);
    }

    if (!(list_tables = static_cast<NATIVE12_LIST_FUNCS *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
            (total - 1) * sizeof(*list_tables)))))
        return E_OUTOFMEMORY;
    list_table_count = total - 1;
    for (UINT i = 0; i < list_table_count && SUCCEEDED(hr); ++i)
    {
        D3D12DDI_HRTTABLE table;
        table.handle = &list_tables[i];
        if (FAILED(hr = adapter_functions.pfnFillDDITable(driver_adapter, D3D12DDI_TABLE_TYPE_COMMAND_LIST_3D,
                &list_tables[i], list_table_size, i + 1, table)))
            WARN("The driver failed to fill command list table %u, hr %#lx.\n", i + 1, hr);
    }
    return hr;
}

const NATIVE12_LIST_FUNCS *Native12Device::FindListTable(HANDLE table)
{
    if (table == &list_functions) return &list_functions;
    for (UINT i = 0; i < list_table_count; ++i)
        if (table == &list_tables[i]) return &list_tables[i];
    return NULL;
}

static void Native12DredFree(void **arena);

Native12Device::~Native12Device()
{
    for (Native12DredAllocation *next; dred_live || dred_freed;)
    {
        Native12DredAllocation *&list = dred_live ? dred_live : dred_freed;
        next = list->next;
        if (list->name) HeapFree(GetProcessHeap(), 0, list->name);
        delete list;
        list = next;
    }
    Native12DredFree(&dred_crumb_arena);
    Native12DredFree(&dred_fault_arena);
    if (driver_created && adapter_functions.pfnDestroyDevice) adapter_functions.pfnDestroyDevice(driver_device);
    if (paging_queue.hPagingQueue && kernel_callbacks.pfnDestroyPagingQueueCb)
    {
        D3DDDI_DESTROYPAGINGQUEUE destroy = {};
        destroy.hPagingQueue = paging_queue.hPagingQueue;
        kernel_callbacks.pfnDestroyPagingQueueCb(runtime_device, &destroy);
    }
    if (listed)
    {
        AcquireSRWLockExclusive(&Native12DeviceListLock);
        for (Native12Device **link = &Native12DeviceList; *link; link = &(*link)->next)
        {
            if (*link == this)
            {
                *link = next;
                break;
            }
        }
        ReleaseSRWLockExclusive(&Native12DeviceListLock);
    }
    if (runtime_device && destroy_callbacks) destroy_callbacks(runtime_device);
    CloseAdapter();
    if (list_tables) HeapFree(GetProcessHeap(), 0, list_tables);
    if (km_device)
    {
        D3DKMT_DESTROYDEVICE destroy = {};
        destroy.hDevice = km_device;
        D3DKMTDestroyDevice(&destroy);
    }
    if (adapter) adapter->Release();
    if (runtime) FreeLibrary(runtime);
    Close();
}

HRESULT STDMETHODCALLTYPE Native12Device::QueryInterface(REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    if (IsEqualGUID(iid, IID_ID3D12Device) || IsEqualGUID(iid, IID_ID3D12Device1)
            || IsEqualGUID(iid, IID_ID3D12Device2) || IsEqualGUID(iid, IID_ID3D12Device3)
            || IsEqualGUID(iid, IID_ID3D12Device4) || IsEqualGUID(iid, IID_ID3D12Device5)
            || IsEqualGUID(iid, IID_ID3D12Device6) || IsEqualGUID(iid, IID_ID3D12Device7)
            || IsEqualGUID(iid, IID_ID3D12Device8) || IsEqualGUID(iid, IID_ID3D12Device9)
            || IsEqualGUID(iid, IID_ID3D12Device10) || IsEqualGUID(iid, IID_ID3D12Device11)
            || IsEqualGUID(iid, IID_ID3D12Device12) || IsEqualGUID(iid, IID_ID3D12Device13)
            || IsEqualGUID(iid, IID_ID3D12Device14) || IsEqualGUID(iid, IID_ID3D12Object)
            || IsEqualGUID(iid, IID_IUnknown))
    {
        *out = static_cast<ID3D12Device14 *>(this);
        AddRef();
        return S_OK;
    }
    if (IsEqualGUID(iid, IID_ID3D12DeviceRemovedExtendedData) || IsEqualGUID(iid, IID_ID3D12DeviceRemovedExtendedData1)
            || IsEqualGUID(iid, IID_ID3D12DeviceRemovedExtendedData2))
    {
        *out = static_cast<ID3D12DeviceRemovedExtendedData2 *>(this);
        AddRef();
        return S_OK;
    }
    if (IsEqualGUID(iid, IID_ID3D12DeviceConfiguration) || IsEqualGUID(iid, IID_ID3D12DeviceConfiguration1))
    {
        *out = static_cast<ID3D12DeviceConfiguration1 *>(this);
        AddRef();
        return S_OK;
    }
    if ((IsEqualGUID(iid, __uuidof(ID3D12VideoDevice)) || IsEqualGUID(iid, __uuidof(ID3D12VideoDevice1))
            || IsEqualGUID(iid, __uuidof(ID3D12VideoDevice2)) || IsEqualGUID(iid, __uuidof(ID3D12VideoDevice3)))
            && EnsureVideo())
    {
        *out = static_cast<ID3D12VideoDevice3 *>(this);
        AddRef();
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

HRESULT Native12Device::RefreshRemovedReason()
{
    if (SUCCEEDED(removed_reason) && km_device)
    {
        D3DKMT_GETDEVICESTATE state = {};
        state.hDevice = km_device;
        state.StateType = D3DKMT_DEVICESTATE_EXECUTION;
        state.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
        NTSTATUS status = D3DKMTGetDeviceState(&state);
        if (status == STATUS_DEVICE_REMOVED || state.ExecutionState != D3DKMT_DEVICEEXECUTION_ACTIVE)
            InterlockedCompareExchange(reinterpret_cast<LONG *>(&removed_reason), DXGI_ERROR_DEVICE_REMOVED, S_OK);
    }
    return removed_reason;
}

HRESULT Native12Device::DredStatus(D3D12_DRED_ENABLEMENT enablement)
{
    if (enablement != D3D12_DRED_ENABLEMENT_FORCED_ON) return DXGI_ERROR_UNSUPPORTED;
    return SUCCEEDED(RefreshRemovedReason()) ? DXGI_ERROR_NOT_CURRENTLY_AVAILABLE : S_OK;
}

const GUID Native12DebugObjectNameW = {0x4cca5fd8, 0x921f, 0x42c8, {0x85, 0x66, 0x70, 0xca, 0xf2, 0xa9, 0xb7, 0x41}};

struct Native12DredBlock
{
    Native12DredBlock *next;
    UINT64 align;
};

static void *Native12DredAlloc(void **arena, SIZE_T size)
{
    Native12DredBlock *block = static_cast<Native12DredBlock *>(
            HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*block) + size));

    if (!block) return NULL;
    block->next = static_cast<Native12DredBlock *>(*arena);
    *arena = block;
    return block + 1;
}

static void Native12DredFree(void **arena)
{
    Native12DredBlock *block = static_cast<Native12DredBlock *>(*arena), *next;

    for (; block; block = next)
    {
        next = block->next;
        HeapFree(GetProcessHeap(), 0, block);
    }
    *arena = NULL;
}

static WCHAR *Native12DredNameW(void **arena, ID3D12Object *object)
{
    UINT size = 0;
    WCHAR *name;

    if (!object || FAILED(object->GetPrivateData(Native12DebugObjectNameW, &size, NULL)) || !size) return NULL;
    if (!(name = static_cast<WCHAR *>(Native12DredAlloc(arena, size + sizeof(WCHAR))))) return NULL;
    if (FAILED(object->GetPrivateData(Native12DebugObjectNameW, &size, name))) return NULL;
    return name;
}

static const char *Native12DredNameA(void **arena, const WCHAR *name)
{
    char *output;
    int size;

    if (!name || (size = WideCharToMultiByte(CP_ACP, 0, name, -1, NULL, 0, NULL, NULL)) <= 0) return NULL;
    if (!(output = static_cast<char *>(Native12DredAlloc(arena, size)))) return NULL;
    WideCharToMultiByte(CP_ACP, 0, name, -1, output, size, NULL, NULL);
    return output;
}

void Native12Device::DredExecuted(Native12DredList *record, ID3D12CommandQueue *queue)
{
    AcquireSRWLockExclusive(&dred_lock);
    if (record->queue != queue)
    {
        queue->AddRef();
        if (record->queue) record->queue->Release();
        record->queue = queue;
    }
    if (!record->listed)
    {
        record->next = dred_lists;
        dred_lists = record;
        record->listed = true;
    }
    ReleaseSRWLockExclusive(&dred_lock);
}

void Native12Device::DredForget(Native12DredList *record)
{
    AcquireSRWLockExclusive(&dred_lock);
    for (Native12DredList **entry = &dred_lists; *entry; entry = &(*entry)->next)
    {
        if (*entry != record) continue;
        *entry = record->next;
        break;
    }
    record->listed = false;
    ReleaseSRWLockExclusive(&dred_lock);
    if (record->queue) record->queue->Release();
    record->queue = NULL;
}

void Native12Device::DredListDestroyed(Native12CommandList *list)
{
    AcquireSRWLockExclusive(&dred_lock);
    for (Native12DredList **entry = &dred_lists; *entry;)
    {
        Native12DredList *record = *entry;

        if (record->list != list)
        {
            entry = &record->next;
            continue;
        }
        *entry = record->next;
        record->listed = false;
        record->list = NULL;
        if (record->queue) record->queue->Release();
        record->queue = NULL;
    }
    ReleaseSRWLockExclusive(&dred_lock);
}

void Native12Device::DredTrack(Native12Resource *resource)
{
    Native12DredAllocation *allocation;

    if (dred_page_fault != D3D12_DRED_ENABLEMENT_FORCED_ON || resource->desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER
            || !(allocation = new Native12DredAllocation()))
        return;
    allocation->resource = resource;
    allocation->address = resource->GetGPUVirtualAddress();
    allocation->size = resource->desc.Width;
    resource->dred = allocation;
    AcquireSRWLockExclusive(&dred_lock);
    allocation->next = dred_live;
    dred_live = allocation;
    ReleaseSRWLockExclusive(&dred_lock);
}

void Native12Device::DredUntrack(Native12Resource *resource)
{
    Native12DredAllocation *allocation = resource->dred, *drop = NULL;
    UINT size = 0;

    if (SUCCEEDED(resource->private_data.Get(Native12DebugObjectNameW, &size, NULL)) && size
            && (allocation->name = static_cast<WCHAR *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
            size + sizeof(WCHAR)))))
        resource->private_data.Get(Native12DebugObjectNameW, &size, allocation->name);
    AcquireSRWLockExclusive(&dred_lock);
    for (Native12DredAllocation **entry = &dred_live; *entry; entry = &(*entry)->next)
    {
        if (*entry != allocation) continue;
        *entry = allocation->next;
        break;
    }
    allocation->resource = NULL;
    allocation->next = dred_freed;
    dred_freed = allocation;
    if (++dred_freed_count > 64)
    {
        Native12DredAllocation **entry = &dred_freed;
        while ((*entry)->next) entry = &(*entry)->next;
        drop = *entry;
        *entry = NULL;
        --dred_freed_count;
    }
    ReleaseSRWLockExclusive(&dred_lock);
    resource->dred = NULL;
    if (drop)
    {
        if (drop->name) HeapFree(GetProcessHeap(), 0, drop->name);
        delete drop;
    }
}

HRESULT Native12Device::DredBreadcrumbs(const D3D12_AUTO_BREADCRUMB_NODE1 **head)
{
    D3D12_AUTO_BREADCRUMB_NODE1 *previous = NULL, *node;
    HRESULT hr = DredStatus(dred_auto_breadcrumbs);

    if (FAILED(hr) || hr == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE) return hr;
    *head = NULL;
    AcquireSRWLockExclusive(&dred_lock);
    if (dred_crumbs_done)
    {
        *head = dred_crumb_head;
        ReleaseSRWLockExclusive(&dred_lock);
        return S_OK;
    }
    for (Native12DredList *record = dred_lists; record; record = record->next)
    {
        if (!(node = static_cast<D3D12_AUTO_BREADCRUMB_NODE1 *>(Native12DredAlloc(&dred_crumb_arena, sizeof(*node)))))
        {
            hr = E_OUTOFMEMORY;
            break;
        }
        node->pCommandListDebugNameW = Native12DredNameW(&dred_crumb_arena, static_cast<ID3D12GraphicsCommandList *>(
                record->list));
        node->pCommandListDebugNameA = Native12DredNameA(&dred_crumb_arena, node->pCommandListDebugNameW);
        node->pCommandQueueDebugNameW = Native12DredNameW(&dred_crumb_arena, record->queue);
        node->pCommandQueueDebugNameA = Native12DredNameA(&dred_crumb_arena, node->pCommandQueueDebugNameW);
        node->pCommandList = static_cast<ID3D12GraphicsCommandList *>(record->list);
        node->pCommandQueue = record->queue;
        node->BreadcrumbCount = record->count;
        node->pLastBreadcrumbValue = const_cast<const UINT *>(record->counter);
        node->pCommandHistory = record->history;
        if (previous) previous->pNext = node;
        else *head = node;
        previous = node;
    }
    if (SUCCEEDED(hr))
    {
        dred_crumb_head = *head;
        dred_crumbs_done = true;
    }
    ReleaseSRWLockExclusive(&dred_lock);
    return hr;
}

HRESULT Native12Device::DredPageFault(D3D12_DRED_PAGE_FAULT_OUTPUT2 *output)
{
    D3D12_DRED_ALLOCATION_NODE1 *node, *tails[2] = {};
    D3DKMT_GETDEVICESTATE state = {};
    HRESULT hr = DredStatus(dred_page_fault);

    if (FAILED(hr) || hr == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE) return hr;
    AcquireSRWLockExclusive(&dred_lock);
    if (dred_fault_done)
    {
        *output = dred_fault;
        ReleaseSRWLockExclusive(&dred_lock);
        return S_OK;
    }
    ZeroMemory(output, sizeof(*output));
    state.hDevice = km_device;
    state.StateType = D3DKMT_DEVICESTATE_PAGE_FAULT;
    if (km_device && D3DKMTGetDeviceState(&state) >= 0)
        output->PageFaultVA = state.PageFaultState.FaultedVirtualAddress;
    for (UINT list = 0; output->PageFaultVA && list < 2; ++list)
    {
        for (Native12DredAllocation *allocation = list ? dred_freed : dred_live; allocation; allocation = allocation->next)
        {
            if (output->PageFaultVA < allocation->address
                    || output->PageFaultVA - allocation->address >= allocation->size)
                continue;
            if (!(node = static_cast<D3D12_DRED_ALLOCATION_NODE1 *>(
                    Native12DredAlloc(&dred_fault_arena, sizeof(*node)))))
                break;
            node->AllocationType = D3D12_DRED_ALLOCATION_TYPE_RESOURCE;
            if (allocation->resource)
            {
                node->ObjectNameW = Native12DredNameW(&dred_fault_arena, allocation->resource);
                node->pObject = static_cast<ID3D12Resource *>(allocation->resource);
            }
            else
            {
                node->ObjectNameW = allocation->name;
            }
            node->ObjectNameA = Native12DredNameA(&dred_fault_arena, node->ObjectNameW);
            if (tails[list]) tails[list]->pNext = node;
            else if (list) output->pHeadRecentFreedAllocationNode = node;
            else output->pHeadExistingAllocationNode = node;
            tails[list] = node;
        }
    }
    dred_fault = *output;
    dred_fault_done = true;
    ReleaseSRWLockExclusive(&dred_lock);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE Native12Device::GetAutoBreadcrumbsOutput(D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT *output)
{
    const D3D12_AUTO_BREADCRUMB_NODE1 *head = NULL;
    HRESULT hr = DredBreadcrumbs(&head);

    if (hr == S_OK) output->pHeadAutoBreadcrumbNode = reinterpret_cast<const D3D12_AUTO_BREADCRUMB_NODE *>(head);
    return hr;
}

HRESULT STDMETHODCALLTYPE Native12Device::GetPageFaultAllocationOutput(D3D12_DRED_PAGE_FAULT_OUTPUT *output)
{
    D3D12_DRED_PAGE_FAULT_OUTPUT2 data;
    HRESULT hr = DredPageFault(&data);

    if (hr != S_OK) return hr;
    output->PageFaultVA = data.PageFaultVA;
    output->pHeadExistingAllocationNode = reinterpret_cast<const D3D12_DRED_ALLOCATION_NODE *>(
            data.pHeadExistingAllocationNode);
    output->pHeadRecentFreedAllocationNode = reinterpret_cast<const D3D12_DRED_ALLOCATION_NODE *>(
            data.pHeadRecentFreedAllocationNode);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE Native12Device::GetAutoBreadcrumbsOutput1(D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT1 *output)
{
    const D3D12_AUTO_BREADCRUMB_NODE1 *head = NULL;
    HRESULT hr = DredBreadcrumbs(&head);

    if (hr == S_OK) output->pHeadAutoBreadcrumbNode = head;
    return hr;
}

HRESULT STDMETHODCALLTYPE Native12Device::GetPageFaultAllocationOutput1(D3D12_DRED_PAGE_FAULT_OUTPUT1 *output)
{
    D3D12_DRED_PAGE_FAULT_OUTPUT2 data;
    HRESULT hr = DredPageFault(&data);

    if (hr != S_OK) return hr;
    output->PageFaultVA = data.PageFaultVA;
    output->pHeadExistingAllocationNode = data.pHeadExistingAllocationNode;
    output->pHeadRecentFreedAllocationNode = data.pHeadRecentFreedAllocationNode;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE Native12Device::GetPageFaultAllocationOutput2(D3D12_DRED_PAGE_FAULT_OUTPUT2 *output)
{
    return DredPageFault(output);
}

D3D12_DRED_DEVICE_STATE STDMETHODCALLTYPE Native12Device::GetDeviceState()
{
    return D3D12_DRED_DEVICE_STATE_UNKNOWN;
}

ULONG STDMETHODCALLTYPE Native12Device::AddRef() { return InterlockedIncrement(&references); }

ULONG STDMETHODCALLTYPE Native12Device::Release()
{
    AcquireSRWLockExclusive(&Native12SingletonLock);
    ULONG count = InterlockedDecrement(&references);
    if (!count)
    {
        for (Native12Device *&entry : Native12Singletons)
            if (entry == this) entry = NULL;
    }
    ReleaseSRWLockExclusive(&Native12SingletonLock);
    if (!count) delete this;
    return count;
}

HRESULT STDMETHODCALLTYPE Native12Device::GetPrivateData(REFGUID guid, UINT *size, void *data)
{
    return private_data.Get(guid, size, data);
}

HRESULT STDMETHODCALLTYPE Native12Device::SetPrivateData(REFGUID guid, UINT size, const void *data)
{
    return private_data.Set(guid, size, data, NULL);
}

HRESULT STDMETHODCALLTYPE Native12Device::SetPrivateDataInterface(REFGUID guid, const IUnknown *data)
{
    return private_data.SetInterface(guid, const_cast<IUnknown *>(data));
}

HRESULT STDMETHODCALLTYPE Native12Device::SetName(const WCHAR *name)
{
    return private_data.Set(Native12DebugObjectNameW, name ? static_cast<UINT>((lstrlenW(name) + 1) * sizeof(WCHAR)) : 0,
            name, NULL);
}

UINT STDMETHODCALLTYPE Native12Device::GetNodeCount() { return 1; }

template <typename T> static bool Native12FeatureData(void *data, UINT size, T **out)
{
    if (!data || size != sizeof(T)) return false;
    *out = static_cast<T *>(data);
    return true;
}

HRESULT Native12Device::GetFormatSupport(D3D12_FEATURE_DATA_FORMAT_SUPPORT *caps, UINT video)
{
    UINT ddi_support = 0, support1 = 0, support2 = 0;

    if (caps->Format != DXGI_FORMAT_UNKNOWN && d3d12_runtime_known_format(caps->Format))
    {
        functions.pfnCheckFormatSupport(driver_device, caps->Format, &ddi_support);
        Native12FormatSupport(caps->Format, ddi_support, &support1, &support2);
    }
    return d3d12_runtime_format_support(caps, ddi_support == D3D10_DDI_FORMAT_SUPPORT_NOT_SUPPORTED, support1, support2,
            !!options.OutputMergerLogicOp, options.TiledResourcesTier != 0, SamplerFeedbackTier() != D3D12_SAMPLER_FEEDBACK_TIER_NOT_SUPPORTED, video);
}

void Native12Device::FillFormatSupport(struct d3d12_runtime_formats *formats)
{
    for (UINT format = DXGI_FORMAT_UNKNOWN + 1; format < ARRAYSIZE(formats->support1); ++format)
    {
        D3D12_FEATURE_DATA_FORMAT_SUPPORT caps = { static_cast<DXGI_FORMAT>(format) };

        formats->support1[format] = SUCCEEDED(GetFormatSupport(&caps, 0)) ? caps.Support1 : 0;
    }
    d3d12_runtime_set_formats(&validation, formats);
}

D3D12_COMMAND_LIST_SUPPORT_FLAGS Native12Device::ImmediateWriteLists() const
{
    static const struct
    {
        UINT queue;
        UINT lists;
    } lists[] =
    {
        { D3D12DDI_COMMAND_QUEUE_FLAG_3D, D3D12_COMMAND_LIST_SUPPORT_FLAG_DIRECT | D3D12_COMMAND_LIST_SUPPORT_FLAG_BUNDLE },
        { D3D12DDI_COMMAND_QUEUE_FLAG_COMPUTE, D3D12_COMMAND_LIST_SUPPORT_FLAG_COMPUTE },
        { D3D12DDI_COMMAND_QUEUE_FLAG_COPY, D3D12_COMMAND_LIST_SUPPORT_FLAG_COPY },
        { D3D12DDI_COMMAND_QUEUE_FLAG_0022_VIDEO_DECODE, D3D12_COMMAND_LIST_SUPPORT_FLAG_VIDEO_DECODE },
        { D3D12DDI_COMMAND_QUEUE_FLAG_0022_VIDEO_PROCESS, D3D12_COMMAND_LIST_SUPPORT_FLAG_VIDEO_PROCESS },
        { D3D12DDI_COMMAND_QUEUE_FLAG_0053_VIDEO_ENCODE, D3D12_COMMAND_LIST_SUPPORT_FLAG_VIDEO_ENCODE },
    };
    UINT flags = D3D12_COMMAND_LIST_SUPPORT_FLAG_NONE;

    for (UINT i = 0; i < ARRAYSIZE(lists); ++i)
        if (options.WriteBufferImmediateQueueFlags & lists[i].queue) flags |= lists[i].lists;
    return static_cast<D3D12_COMMAND_LIST_SUPPORT_FLAGS>(flags);
}

HRESULT STDMETHODCALLTYPE Native12Device::CheckFeatureSupport(D3D12_FEATURE feature, void *data, UINT size)
{
    switch (feature)
    {
        case D3D12_FEATURE_D3D12_OPTIONS:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            ZeroMemory(caps, sizeof(*caps));
            caps->DoublePrecisionFloatShaderOps = !!shader_caps.DoubleOps;
            caps->OutputMergerLogicOp = !!options.OutputMergerLogicOp;
            caps->MinPrecisionSupport = static_cast<D3D12_SHADER_MIN_PRECISION_SUPPORT>(shader_caps.MinPrecision);
            caps->TiledResourcesTier = static_cast<D3D12_TILED_RESOURCES_TIER>(options.TiledResourcesTier);
            caps->ResourceBindingTier = static_cast<D3D12_RESOURCE_BINDING_TIER>(options.ResourceBindingTier);
            caps->PSSpecifiedStencilRefSupported = !!shader_caps.ShaderSpecifiedStencilRef;
            caps->TypedUAVLoadAdditionalFormats = !!shader_caps.TypedUAVLoadAdditionalFormats;
            caps->ROVsSupported = !!shader_caps.ROVs;
            caps->ConservativeRasterizationTier =
                    static_cast<D3D12_CONSERVATIVE_RASTERIZATION_TIER>(options.ConservativeRasterizationTier);
            caps->MaxGPUVirtualAddressBitsPerResource = gpuva.MaxGPUVirtualAddressBitsPerResource;
            caps->StandardSwizzle64KBSupported = FALSE;
            caps->CrossNodeSharingTier = D3D12_CROSS_NODE_SHARING_TIER_NOT_SUPPORTED;
            caps->CrossAdapterRowMajorTextureSupported = validation.cross_adapter_row_major;
            caps->VPAndRTArrayIndexFromAnyShaderFeedingRasterizerSupportedWithoutGSEmulation =
                    !!options.VPAndRTArrayIndexFromAnyShaderFeedingRasterizerSupportedWithoutGSEmulation;
            caps->ResourceHeapTier = static_cast<D3D12_RESOURCE_HEAP_TIER>(options.ResourceHeapTier);
            return S_OK;
        }
        case D3D12_FEATURE_ARCHITECTURE:
        {
            D3D12_FEATURE_DATA_ARCHITECTURE *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            if (caps->NodeIndex) return E_INVALIDARG;
            caps->TileBasedRenderer = !!architecture.TileBasedDeferredRenderer;
            caps->UMA = !!memory.UMA;
            caps->CacheCoherentUMA = !!memory.CacheCoherent;
            return S_OK;
        }
        case D3D12_FEATURE_ARCHITECTURE1:
        {
            D3D12_FEATURE_DATA_ARCHITECTURE1 *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            if (caps->NodeIndex) return E_INVALIDARG;
            caps->TileBasedRenderer = !!architecture.TileBasedDeferredRenderer;
            caps->UMA = !!memory.UMA;
            caps->CacheCoherentUMA = !!memory.CacheCoherent;
            caps->IsolatedMMU = d3d12_runtime_isolated_mmu(km_adapter);
            return S_OK;
        }
        case D3D12_FEATURE_FEATURE_LEVELS:
        {
            D3D12_FEATURE_DATA_FEATURE_LEVELS *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            return d3d12_runtime_feature_levels(caps, feature_level);
        }
        case D3D12_FEATURE_GPU_VIRTUAL_ADDRESS_SUPPORT:
        {
            D3D12_FEATURE_DATA_GPU_VIRTUAL_ADDRESS_SUPPORT *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            caps->MaxGPUVirtualAddressBitsPerResource = gpuva.MaxGPUVirtualAddressBitsPerResource;
            caps->MaxGPUVirtualAddressBitsPerProcess = d3d12_runtime_process_va_bits(km_adapter,
                    gpuva.MaxGPUVirtualAddressBitsPerResource);
            return S_OK;
        }
        case D3D12_FEATURE_SHADER_MODEL:
        {
            D3D12_FEATURE_DATA_SHADER_MODEL *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            if (caps->HighestShaderModel != D3D_SHADER_MODEL_5_1 && (caps->HighestShaderModel < D3D_SHADER_MODEL_6_0
                    || caps->HighestShaderModel > D3D_HIGHEST_SHADER_MODEL))
                return E_INVALIDARG;
            if (caps->HighestShaderModel > highest_shader_model)
                caps->HighestShaderModel = static_cast<D3D_SHADER_MODEL>(highest_shader_model);
            return S_OK;
        }
        case D3D12_FEATURE_D3D12_OPTIONS1:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS1 *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            ZeroMemory(caps, sizeof(*caps));
            caps->WaveOps = !!shader_caps.WaveOps;
            caps->WaveLaneCountMin = shader_caps.WaveLaneCountMin;
            caps->WaveLaneCountMax = shader_caps.WaveLaneCountMax;
            caps->TotalLaneCount = shader_caps.TotalLaneCount;
            caps->ExpandedComputeResourceStates = TRUE;
            caps->Int64ShaderOps = !!shader_caps.Int64Ops;
            return S_OK;
        }
        case D3D12_FEATURE_FORMAT_SUPPORT:
        {
            D3D12_FEATURE_DATA_FORMAT_SUPPORT *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            UINT video = (EnsureVideo() ? D3D12_FORMAT_SUPPORT1_DECODER_OUTPUT : 0)
                    | (EnsureVideoProcess() ? D3D12_FORMAT_SUPPORT1_VIDEO_PROCESSOR_OUTPUT
                            | D3D12_FORMAT_SUPPORT1_VIDEO_PROCESSOR_INPUT : 0)
                    | (EnsureVideoEncode() ? D3D12_FORMAT_SUPPORT1_VIDEO_ENCODER : 0);
            if (video) video |= D3D12_RUNTIME_FORMAT_CAPTURE;
            return GetFormatSupport(caps, video);
        }
        case D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS:
        {
            D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS *caps;
            BOOL query_driver;
            HRESULT hr;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            hr = d3d12_runtime_multisample_levels(caps, options.TiledResourcesTier != 0, &query_driver);
            if (FAILED(hr) || !query_driver) return hr;
            functions.pfnCheckMultisampleQualityLevels(driver_device, caps->Format, caps->SampleCount,
                    static_cast<D3D12DDI_MULTISAMPLE_QUALITY_LEVEL_FLAGS>(caps->Flags), &caps->NumQualityLevels);
            return S_OK;
        }
        case D3D12_FEATURE_FORMAT_INFO:
        {
            D3D12_FEATURE_DATA_FORMAT_INFO *caps;
            struct d3d12_format_info info = {};
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            if (caps->Format == DXGI_FORMAT_UNKNOWN)
            {
                caps->PlaneCount = 1;
                return S_OK;
            }
            if (d3d12_format_get_info(caps->Format, &info) && info.block_bytes)
            {
                caps->PlaneCount = static_cast<UINT8>(info.planes);
                return S_OK;
            }
            switch (caps->Format)
            {
                case DXGI_FORMAT_NV12: case DXGI_FORMAT_P010: case DXGI_FORMAT_P016: case DXGI_FORMAT_NV11:
                    caps->PlaneCount = 2;
                    return S_OK;
                case DXGI_FORMAT_AYUV: case DXGI_FORMAT_Y410: case DXGI_FORMAT_Y416: case DXGI_FORMAT_420_OPAQUE:
                case DXGI_FORMAT_YUY2: case DXGI_FORMAT_Y210: case DXGI_FORMAT_Y216: case DXGI_FORMAT_AI44:
                case DXGI_FORMAT_IA44: case DXGI_FORMAT_P8: case DXGI_FORMAT_A8P8:
                    caps->PlaneCount = 1;
                    return S_OK;
                default:
                    return E_INVALIDARG;
            }
        }
        case D3D12_FEATURE_D3D12_OPTIONS2:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS2 *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            caps->DepthBoundsTestSupported = !!options.DepthBoundsTestSupported;
            caps->ProgrammableSamplePositionsTier =
                    static_cast<D3D12_PROGRAMMABLE_SAMPLE_POSITIONS_TIER>(options.ProgrammableSamplePositionsTier);
            return S_OK;
        }
        case D3D12_FEATURE_D3D12_OPTIONS3:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS3 *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            ZeroMemory(caps, sizeof(*caps));
            caps->CopyQueueTimestampQueriesSupported = !!options.CopyQueueTimestampQueriesSupported;
            caps->CastingFullyTypedFormatSupported = TRUE;
            caps->BarycentricsSupported = !!options.BarycentricsSupported;
            caps->ViewInstancingTier = static_cast<D3D12_VIEW_INSTANCING_TIER>(options.ViewInstancingTier);
            caps->WriteBufferImmediateSupportFlags = ImmediateWriteLists();
            return S_OK;
        }
        case D3D12_FEATURE_D3D12_OPTIONS4:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS4 *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            ZeroMemory(caps, sizeof(*caps));
            caps->MSAA64KBAlignedTextureSupported = TRUE;
            caps->SharedResourceCompatibilityTier = D3D12_SHARED_RESOURCE_COMPATIBILITY_TIER_2;
            caps->Native16BitShaderOpsSupported = !!shader_caps.Native16BitOps;
            return S_OK;
        }
        case D3D12_FEATURE_D3D12_OPTIONS5:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS5 *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            ZeroMemory(caps, sizeof(*caps));
            caps->SRVOnlyTiledResourceTier3 = options.SRVOnlyTiledResourceTier3
                    || options.TiledResourcesTier >= D3D12DDI_TILED_RESOURCES_TIER_3;
            caps->RenderPassesTier = D3D12_RENDER_PASS_TIER_0;
            caps->RaytracingTier = static_cast<D3D12_RAYTRACING_TIER>(validation.raytracing_tier);
            return S_OK;
        }
        case D3D12_FEATURE_D3D12_OPTIONS6:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS6 *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            ZeroMemory(caps, sizeof(*caps));
            caps->AdditionalShadingRatesSupported = !!options.AdditionalShadingRatesSupported;
            caps->PerPrimitiveShadingRateSupportedWithViewportIndexing = !!options.PerPrimitiveShadingRateSupportedWithViewportIndexing;
            caps->VariableShadingRateTier = static_cast<D3D12_VARIABLE_SHADING_RATE_TIER>(options.VariableShadingRateTier);
            caps->ShadingRateImageTileSize = options.ShadingRateImageTileSize;
            caps->BackgroundProcessingSupported = background_supported;
            return S_OK;
        }
        case D3D12_FEATURE_D3D12_OPTIONS7:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS7 *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            ZeroMemory(caps, sizeof(*caps));
            caps->MeshShaderTier = static_cast<D3D12_MESH_SHADER_TIER>(options.MeshShaderTier);
            caps->SamplerFeedbackTier = SamplerFeedbackTier();
            return S_OK;
        }
        case D3D12_FEATURE_EXISTING_HEAPS:
        {
            D3D12_FEATURE_DATA_EXISTING_HEAPS *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            caps->Supported = FALSE;
            return S_OK;
        }
        case D3D12_FEATURE_CROSS_NODE:
        {
            D3D12_FEATURE_DATA_CROSS_NODE *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            caps->SharingTier = static_cast<D3D12_CROSS_NODE_SHARING_TIER>(options.CrossNodeSharingTier);
            caps->AtomicShaderInstructions = FALSE;
            return S_OK;
        }
        case D3D12_FEATURE_SERIALIZATION:
        {
            D3D12_FEATURE_DATA_SERIALIZATION *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            if (caps->NodeIndex) return E_INVALIDARG;
            caps->HeapSerializationTier = D3D12_HEAP_SERIALIZATION_TIER_0;
            return S_OK;
        }
        case D3D12_FEATURE_SHADER_CACHE:
        {
            D3D12_FEATURE_DATA_SHADER_CACHE *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            caps->SupportFlags = D3D12_SHADER_CACHE_SUPPORT_SINGLE_PSO | D3D12_SHADER_CACHE_SUPPORT_SHADER_CONTROL_CLEAR
                    | D3D12_SHADER_CACHE_SUPPORT_SHADER_SESSION_DELETE;
            if (functions.pfnCreatePipelineLibrary && functions.pfnAddPipelineStateToLibrary
                    && functions.pfnSerializeLibrary)
                caps->SupportFlags |= D3D12_SHADER_CACHE_SUPPORT_LIBRARY;
            if (options.DriverManagedShaderCachePresent)
                caps->SupportFlags |= D3D12_SHADER_CACHE_SUPPORT_DRIVER_MANAGED_CACHE;
            return S_OK;
        }
        case D3D12_FEATURE_COMMAND_QUEUE_PRIORITY:
        {
            D3D12_FEATURE_DATA_COMMAND_QUEUE_PRIORITY *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            return d3d12_runtime_queue_priority(caps);
        }
        case D3D12_FEATURE_ROOT_SIGNATURE:
        {
            D3D12_FEATURE_DATA_ROOT_SIGNATURE *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            return d3d12_runtime_root_signature_feature(caps);
        }
        case D3D12_FEATURE_PROTECTED_RESOURCE_SESSION_SUPPORT:
        {
            D3D12_FEATURE_DATA_PROTECTED_RESOURCE_SESSION_SUPPORT *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            if (caps->NodeIndex) return E_INVALIDARG;
            caps->Support = D3D12_PROTECTED_RESOURCE_SESSION_SUPPORT_FLAG_NONE;
            return S_OK;
        }
        case D3D12_FEATURE_PROTECTED_RESOURCE_SESSION_TYPE_COUNT:
        {
            D3D12_FEATURE_DATA_PROTECTED_RESOURCE_SESSION_TYPE_COUNT *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            if (caps->NodeIndex) return E_INVALIDARG;
            caps->Count = 0;
            return S_OK;
        }
        case D3D12_FEATURE_PROTECTED_RESOURCE_SESSION_TYPES:
        {
            D3D12_FEATURE_DATA_PROTECTED_RESOURCE_SESSION_TYPES *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            return d3d12_runtime_session_types(&validation, caps);
        }
        case D3D12_FEATURE_DISPLAYABLE:
        {
            D3D12_FEATURE_DATA_DISPLAYABLE *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            caps->DisplayableTexture = FALSE;
            caps->SharedResourceCompatibilityTier = D3D12_SHARED_RESOURCE_COMPATIBILITY_TIER_0;
            return S_OK;
        }
        case D3D12_FEATURE_QUERY_META_COMMAND:
            return E_INVALIDARG;
        case D3D12_FEATURE_D3D12_OPTIONS8:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS8 *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            caps->UnalignedBlockTexturesSupported = TRUE;
            return S_OK;
        }
        case D3D12_FEATURE_D3D12_OPTIONS9:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS9 *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            ZeroMemory(caps, sizeof(*caps));
            caps->MeshShaderPipelineStatsSupported = options.MeshShaderTier != D3D12DDI_MESH_SHADER_TIER_NOT_SUPPORTED;
            caps->MeshShaderSupportsFullRangeRenderTargetArrayIndex = options.MeshShaderSupportsFullRangeRenderTargetArrayIndex;
            caps->AtomicInt64OnTypedResourceSupported = !!shader_caps.AtomicInt64OnTypedResource;
            caps->AtomicInt64OnGroupSharedSupported = !!shader_caps.AtomicInt64OnGroupShared;
            return S_OK;
        }
        case D3D12_FEATURE_D3D12_OPTIONS10:
        {
            const bool image_rates = options.VariableShadingRateTier >= D3D12DDI_VARIABLE_SHADING_RATE_TIER_2;
            D3D12_FEATURE_DATA_D3D12_OPTIONS10 *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            caps->VariableRateShadingSumCombinerSupported = image_rates && options.VariableRateShadingSumCombinerSupported;
            caps->MeshShaderPerPrimitiveShadingRateSupported = image_rates
                    && options.MeshShaderTier != D3D12DDI_MESH_SHADER_TIER_NOT_SUPPORTED
                    && options.MeshShaderPerPrimitiveShadingRateSupported;
            return S_OK;
        }
        case D3D12_FEATURE_D3D12_OPTIONS11:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS11 *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            caps->AtomicInt64OnDescriptorHeapResourceSupported = !!shader_caps.AtomicInt64OnDescriptorHeapResource;
            return S_OK;
        }
        case D3D12_FEATURE_D3D12_OPTIONS12:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS12 *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            caps->MSPrimitivesPipelineStatisticIncludesCulledPrimitives = ddi_build < D3D12DDI_BUILD_VERSION_0086
                    ? D3D12_TRI_STATE_UNKNOWN : options.MSPrimitivesPipelineStatisticIncludesCulledPrimitives
                    ? D3D12_TRI_STATE_TRUE : D3D12_TRI_STATE_FALSE;
            caps->EnhancedBarriersSupported = EnhancedBarriersSupported();
            caps->RelaxedFormatCastingSupported = EnhancedBarriersSupported() && relaxed_casting.RelaxedFormatCastingSupported;
            return S_OK;
        }
        case D3D12_FEATURE_D3D12_OPTIONS13:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS13 *caps;
            D3D12DDI_OPTIONS_DATA_0091 relaxed = {};
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            ZeroMemory(caps, sizeof(*caps));
            if (ddi_build >= D3D12DDI_BUILD_VERSION_0091
                    && SUCCEEDED(QueryCaps(D3D12DDICAPS_TYPE_OPTIONS_0091, NULL, &relaxed, sizeof(relaxed))))
            {
                caps->UnrestrictedBufferTextureCopyPitchSupported = !!relaxed.UnrestrictedBufferTextureCopyPitchSupported;
                caps->UnrestrictedVertexElementAlignmentSupported = !!relaxed.UnrestrictedVertexElementAlignmentSupported;
                caps->InvertedViewportHeightFlipsYSupported = !!relaxed.InvertedViewportHeightFlipsYSupported;
                caps->InvertedViewportDepthFlipsZSupported = !!relaxed.InvertedViewportDepthFlipsZSupported;
            }
            caps->TextureCopyBetweenDimensionsSupported = ddi_build >= D3D12DDI_BUILD_VERSION_0091;
            caps->AlphaBlendFactorSupported = ddi_build >= D3D12DDI_BUILD_VERSION_0092;
            return S_OK;
        }
        case D3D12_FEATURE_D3D12_OPTIONS14:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS14 *caps;
            D3D12DDI_OPTIONS_DATA_0093 texture_ops = {};
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            ZeroMemory(caps, sizeof(*caps));
            if (highest_shader_model >= D3D_SHADER_MODEL_6_7
                    && SUCCEEDED(QueryCaps(D3D12DDICAPS_TYPE_OPTIONS_0093, NULL, &texture_ops, sizeof(texture_ops))))
            {
                caps->AdvancedTextureOpsSupported = !!texture_ops.AdvancedTextureOpsSupported;
                caps->WriteableMSAATexturesSupported = !!texture_ops.WriteableMSAATexturesSupported;
            }
            caps->IndependentFrontAndBackStencilRefMaskSupported = ddi_build >= D3D12DDI_BUILD_VERSION_0095;
            return S_OK;
        }
        case D3D12_FEATURE_D3D12_OPTIONS15:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS15 *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            ZeroMemory(caps, sizeof(*caps));
            caps->TriangleFanSupported = ddi_build >= D3D12DDI_BUILD_VERSION_0097;
            caps->DynamicIndexBufferStripCutSupported = ddi_build >= D3D12DDI_BUILD_VERSION_0099;
            return S_OK;
        }
        case D3D12_FEATURE_D3D12_OPTIONS16:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS16 *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            ZeroMemory(caps, sizeof(*caps));
            caps->DynamicDepthBiasSupported = ddi_build >= D3D12DDI_BUILD_VERSION_0099;
            caps->GPUUploadHeapSupported = !!gpu_upload.L1MemoryFullyCpuAccessible;
            return S_OK;
        }
        case D3D12_FEATURE_D3D12_OPTIONS17:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS17 *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            ZeroMemory(caps, sizeof(*caps));
            caps->NonNormalizedCoordinateSamplersSupported = ddi_build >= D3D12DDI_BUILD_VERSION_0100;
            return S_OK;
        }
        case D3D12_FEATURE_D3D12_OPTIONS18:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS18 *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            caps->RenderPassesValid = TRUE;
            return S_OK;
        }
        case D3D12_FEATURE_D3D12_OPTIONS19:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS19 *caps;
            D3D12DDI_OPTIONS_DATA_0101 compute = {};
            D3D12DDI_OPTIONS_DATA_0102 limits = {};
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            ZeroMemory(caps, sizeof(*caps));
            caps->RasterizerDesc2Supported = TRUE;
            caps->NarrowQuadrilateralLinesSupported = ddi_build >= D3D12DDI_BUILD_VERSION_0102;
            caps->AnisoFilterWithPointMipSupported = ddi_build >= D3D12DDI_BUILD_VERSION_0102;
            caps->SupportedSampleCountsWithNoOutputs = 1;
            caps->MaxSamplerDescriptorHeapSize = D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE;
            caps->MaxSamplerDescriptorHeapSizeWithStaticSamplers = D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE;
            caps->MaxViewDescriptorHeapSize = D3D12_MAX_SHADER_VISIBLE_DESCRIPTOR_HEAP_SIZE_TIER_2;
            if (ddi_build >= D3D12DDI_BUILD_VERSION_0102
                    && SUCCEEDED(QueryCaps(D3D12DDICAPS_TYPE_OPTIONS_0102, NULL, &limits, sizeof(limits))))
            {
                caps->MismatchingOutputDimensionsSupported = TRUE;
                caps->PointSamplingAddressesNeverRoundUp = TRUE;
                caps->SupportedSampleCountsWithNoOutputs = limits.SupportedSampleCountsWithNoOutputs;
                caps->MaxSamplerDescriptorHeapSize = limits.MaxSamplerDescriptorHeapSize;
                caps->MaxSamplerDescriptorHeapSizeWithStaticSamplers = limits.MaxSamplerDescriptorHeapSizeWithStaticSamplers;
                caps->MaxViewDescriptorHeapSize = limits.MaxViewDescriptorHeapSize;
            }
            if (ddi_build >= D3D12DDI_BUILD_VERSION_0101
                    && SUCCEEDED(QueryCaps(D3D12DDICAPS_TYPE_OPTIONS_0101, NULL, &compute, sizeof(compute))))
                caps->ComputeOnlyCustomHeapSupported = !!compute.ComputeOnlyCustomHeapSupported;
            return S_OK;
        }
        case D3D12_FEATURE_D3D12_OPTIONS20:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS20 *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            caps->ComputeOnlyWriteWatchSupported = FALSE;
            caps->RecreateAtTier = D3D12_RECREATE_AT_TIER_NOT_SUPPORTED;
            return S_OK;
        }
        case D3D12_FEATURE_D3D12_OPTIONS21:
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS21 *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            caps->WorkGraphsTier = D3D12_WORK_GRAPHS_TIER_NOT_SUPPORTED;
            caps->ExecuteIndirectTier = D3D12_EXECUTE_INDIRECT_TIER_1_0;
            caps->SampleCmpGradientAndBiasSupported = FALSE;
            caps->ExtendedCommandInfoSupported = FALSE;
            return S_OK;
        }
        case D3D12_FEATURE_PREDICATION:
        {
            D3D12_FEATURE_DATA_PREDICATION *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            return QueryFeature106(D3D12DDI_FEATURE_D3D12_PREDICATION_106, caps, sizeof(*caps), &caps->Supported);
        }
        case D3D12_FEATURE_PLACED_RESOURCE_SUPPORT_INFO:
        {
            D3D12_FEATURE_DATA_PLACED_RESOURCE_SUPPORT_INFO *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            return QueryPlacedResourceSupport(caps);
        }
        case D3D12_FEATURE_HARDWARE_COPY:
        {
            D3D12_FEATURE_DATA_HARDWARE_COPY *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            return QueryFeature106(D3D12DDI_FEATURE_HARDWARE_COPY_106, caps, sizeof(*caps), &caps->Supported);
        }
        case D3D12_FEATURE_UAV_OF_DEPTH_STENCIL:
        {
            D3D12_FEATURE_DATA_UAV_OF_DEPTH_STENCIL *caps;
            if (!Native12FeatureData(data, size, &caps)) return E_INVALIDARG;
            caps->UAVOfDepthStencilSupported = validation.depth_unordered_access;
            caps->D32S8Interleaved = validation.depth_stencil_interleaved;
            return S_OK;
        }
        default:
            WARN("Unknown feature %#x.\n", feature);
            return E_INVALIDARG;
    }
}

LUID *STDMETHODCALLTYPE Native12Device::GetAdapterLuid(LUID *out)
{
    *out = luid;
    return out;
}

HRESULT STDMETHODCALLTYPE Native12Device::GetDeviceRemovedReason() { return RefreshRemovedReason(); }

HRESULT Native12CreateDevice(IUnknown *adapter, D3D_FEATURE_LEVEL minimum_level, BOOL factory_device, UINT factory_flags,
        D3D12_DRED_ENABLEMENT auto_breadcrumbs, D3D12_DRED_ENABLEMENT page_fault, UINT configuration, REFIID iid,
        void **out, BOOL *driver_found)
{
    BOOL independent = factory_device;
    IDXGIAdapter *selected = NULL;
    HRESULT hr;

    *driver_found = FALSE;

    if (!d3d12_runtime_valid_feature_level(minimum_level)) return E_INVALIDARG;
    if (adapter)
    {
        if (FAILED(hr = adapter->QueryInterface(IID_IDXGIAdapter, reinterpret_cast<void **>(&selected))))
            return E_INVALIDARG;
    }
    else
    {
        IDXGIFactory1 *factory;
        if (FAILED(hr = CreateDXGIFactory1(IID_IDXGIFactory1, reinterpret_cast<void **>(&factory)))) return hr;
        hr = factory->EnumAdapters(0, &selected);
        factory->Release();
        if (FAILED(hr)) return hr;
    }

    DXGI_ADAPTER_DESC adapter_desc;
    if (FAILED(hr = selected->GetDesc(&adapter_desc)))
    {
        selected->Release();
        return hr;
    }
    Native12Device *device = NULL;
    AcquireSRWLockExclusive(&Native12SingletonLock);
    device = Native12FindSingleton(adapter_desc.AdapterLuid, minimum_level);
    ReleaseSRWLockExclusive(&Native12SingletonLock);
    if (device && factory_device && (!(factory_flags & D3D12_DEVICE_FACTORY_FLAG_ALLOW_RETURNING_EXISTING_DEVICE)
            || (device->configuration_flags != configuration
            && !(factory_flags & D3D12_DEVICE_FACTORY_FLAG_ALLOW_RETURNING_INCOMPATIBLE_EXISTING_DEVICE))))
    {
        device->Release();
        selected->Release();
        return DXGI_ERROR_ALREADY_EXISTS;
    }
    if (device)
    {
        *driver_found = TRUE;
        hr = S_OK;
    }
    else
    {
        Native12Driver driver;
        if (SUCCEEDED(hr = driver.Open(selected, minimum_level, driver_found)))
        {
            const Native12DriverPart part = { Native12PartOffset<Native12Device>(), driver.device_size };
            if (!(device = new (part) Native12Device(driver))) hr = E_OUTOFMEMORY;
        }
        if (!device)
        {
            driver.Close();
            selected->Release();
            return hr;
        }
        hr = device->Initialize(selected);
        if (SUCCEEDED(hr) && independent)
        {
            device->dred_auto_breadcrumbs = auto_breadcrumbs;
            device->dred_page_fault = page_fault;
            device->configuration_flags = configuration;
        }
        if (SUCCEEDED(hr) && !(factory_flags & D3D12_DEVICE_FACTORY_FLAG_DISALLOW_STORING_NEW_DEVICE_AS_SINGLETON))
        {
            Native12Device *existing;
            AcquireSRWLockExclusive(&Native12SingletonLock);
            if (!(existing = Native12FindSingleton(adapter_desc.AdapterLuid, minimum_level)))
            {
                for (Native12Device *&entry : Native12Singletons)
                {
                    if (!entry)
                    {
                        entry = device;
                        break;
                    }
                }
            }
            ReleaseSRWLockExclusive(&Native12SingletonLock);
            if (existing)
            {
                device->Release();
                device = existing;
            }
        }
    }
    selected->Release();
    if (SUCCEEDED(hr))
    {
        if (!out) hr = S_FALSE;
        else hr = device->QueryInterface(iid, out);
    }
    device->Release();
    return hr;
}

extern "C" HRESULT d3d12_native_create_device(IUnknown *adapter, D3D_FEATURE_LEVEL minimum_level, BOOL factory_device,
        UINT factory_flags, D3D12_DRED_ENABLEMENT auto_breadcrumbs, D3D12_DRED_ENABLEMENT page_fault, UINT configuration,
        REFIID iid, void **out, BOOL *driver_found)
{
    return Native12CreateDevice(adapter, minimum_level, factory_device, factory_flags, auto_breadcrumbs, page_fault,
            configuration, iid, out, driver_found);
}
