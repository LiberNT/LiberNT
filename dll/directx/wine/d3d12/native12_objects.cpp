/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Direct3D 12 command lists on a user-mode display driver
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "native12.h"
#include "native12_device.h"
#include "native12_objects.h"
#include "native12_barriers.h"
#include <winternl.h>
#include <assert.h>
#include <float.h>

WINE_DEFAULT_DEBUG_CHANNEL(d3d12);

static_assert(sizeof(D3D12_VIEWPORT) == sizeof(D3D12DDI_VIEWPORT), "viewport layout");
static_assert(sizeof(D3D12_VERTEX_BUFFER_VIEW) == sizeof(D3D12DDI_VERTEX_BUFFER_VIEW), "vertex buffer view layout");
static_assert(sizeof(D3D12_INDEX_BUFFER_VIEW) == sizeof(D3D12DDI_INDEX_BUFFER_VIEW), "index buffer view layout");
static_assert(sizeof(D3D12_STREAM_OUTPUT_BUFFER_VIEW) == sizeof(D3D12DDI_STREAM_OUTPUT_BUFFER_VIEW),
        "stream output view layout");
static_assert(sizeof(D3D12_BOX) == sizeof(D3D12DDI_BOX), "box layout");

template<typename Function> struct Native12NoCall;
template<typename... Arguments> struct Native12NoCall<void (APIENTRY *)(Arguments...)>
{
    static void APIENTRY Call(Arguments...) {}
};

/* A closed or failed command list calls this table, so nothing recorded into it reaches the driver. */
static const NATIVE12_LIST_FUNCS Native12NoListFunctions =
{
#define NATIVE12_NO_CALL(name) Native12NoCall<decltype(NATIVE12_LIST_FUNCS::name)>::Call,
    NATIVE12_NO_CALL(pfnCloseCommandList)
    NATIVE12_NO_CALL(pfnResetCommandList)
    NATIVE12_NO_CALL(pfnDrawInstanced)
    NATIVE12_NO_CALL(pfnDrawIndexedInstanced)
    NATIVE12_NO_CALL(pfnDispatch)
    NATIVE12_NO_CALL(pfnClearUnorderedAccessViewUint)
    NATIVE12_NO_CALL(pfnClearUnorderedAccessViewFloat)
    NATIVE12_NO_CALL(pfnClearRenderTargetView)
    NATIVE12_NO_CALL(pfnClearDepthStencilView)
    NATIVE12_NO_CALL(pfnDiscardResource)
    NATIVE12_NO_CALL(pfnCopyTextureRegion)
    NATIVE12_NO_CALL(pfnResourceCopy)
    NATIVE12_NO_CALL(pfnCopyTiles)
    NATIVE12_NO_CALL(pfnCopyBufferRegion)
    NATIVE12_NO_CALL(pfnResourceResolveSubresource)
    NATIVE12_NO_CALL(pfnExecuteBundle)
    NATIVE12_NO_CALL(pfnExecuteIndirect)
    NATIVE12_NO_CALL(pfnResourceBarrier)
    NATIVE12_NO_CALL(pfnBlt)
    NATIVE12_NO_CALL(pfnPresent)
    NATIVE12_NO_CALL(pfnBeginQuery)
    NATIVE12_NO_CALL(pfnEndQuery)
    NATIVE12_NO_CALL(pfnResolveQueryData)
    NATIVE12_NO_CALL(pfnSetPredication)
    NATIVE12_NO_CALL(pfnIaSetTopology)
    NATIVE12_NO_CALL(pfnRsSetViewports)
    NATIVE12_NO_CALL(pfnRsSetScissorRects)
    NATIVE12_NO_CALL(pfnOmSetBlendFactor)
    NATIVE12_NO_CALL(pfnOmSetStencilRef)
    NATIVE12_NO_CALL(pfnSetPipelineState)
    NATIVE12_NO_CALL(pfnSetDescriptorHeaps)
    NATIVE12_NO_CALL(pfnSetComputeRootSignature)
    NATIVE12_NO_CALL(pfnSetGraphicsRootSignature)
    NATIVE12_NO_CALL(pfnSetComputeRootDescriptorTable)
    NATIVE12_NO_CALL(pfnSetGraphicsRootDescriptorTable)
    NATIVE12_NO_CALL(pfnSetComputeRoot32BitConstant)
    NATIVE12_NO_CALL(pfnSetGraphicsRoot32BitConstant)
    NATIVE12_NO_CALL(pfnSetComputeRoot32BitConstants)
    NATIVE12_NO_CALL(pfnSetGraphicsRoot32BitConstants)
    NATIVE12_NO_CALL(pfnSetComputeRootConstantBufferView)
    NATIVE12_NO_CALL(pfnSetGraphicsRootConstantBufferView)
    NATIVE12_NO_CALL(pfnSetComputeRootShaderResourceView)
    NATIVE12_NO_CALL(pfnSetGraphicsRootShaderResourceView)
    NATIVE12_NO_CALL(pfnSetComputeRootUnorderedAccessView)
    NATIVE12_NO_CALL(pfnSetGraphicsRootUnorderedAccessView)
    NATIVE12_NO_CALL(pfnIASetIndexBuffer)
    NATIVE12_NO_CALL(pfnIASetVertexBuffers)
    NATIVE12_NO_CALL(pfnSOSetTargets)
    NATIVE12_NO_CALL(pfnOMSetRenderTargets)
    NATIVE12_NO_CALL(pfnSetMarker)
    NATIVE12_NO_CALL(pfnClearRootArguments)
    NATIVE12_NO_CALL(pfnAtomicCopyBufferRegion)
    NATIVE12_NO_CALL(pfnOMSetDepthBounds)
    NATIVE12_NO_CALL(pfnSetSamplePositions)
    NATIVE12_NO_CALL(pfnResourceResolveSubresourceRegion)
    NATIVE12_NO_CALL(pfnSetProtectedResourceSession)
    NATIVE12_NO_CALL(pfnWriteBufferImmediate)
    NATIVE12_NO_CALL(pfnSetViewInstanceMask)
    NATIVE12_NO_CALL(pfnInitializeMetaCommand)
    NATIVE12_NO_CALL(pfnExecuteMetaCommand)
    NATIVE12_NO_CALL(pfnBuildRaytracingAccelerationStructure)
    NATIVE12_NO_CALL(pfnEmitRaytracingAccelerationStructurePostbuildInfo)
    NATIVE12_NO_CALL(pfnCopyRaytracingAccelerationStructure)
    NATIVE12_NO_CALL(pfnSetPipelineState1)
    NATIVE12_NO_CALL(pfnDispatchRays)
    NATIVE12_NO_CALL(pfnRSSetShadingRate)
    NATIVE12_NO_CALL(pfnRSSetShadingRateImage)
    NATIVE12_NO_CALL(pfnDispatchMesh)
    NATIVE12_NO_CALL(pfnBarrier)
    NATIVE12_NO_CALL(pfnOmSetAlphaBlendFactor)
    NATIVE12_NO_CALL(pfnOmSetFrontAndBackStencilRef)
    NATIVE12_NO_CALL(pfnRSSetDepthBias)
    NATIVE12_NO_CALL(pfnIASetIndexBufferStripCutValue)
    NATIVE12_NO_CALL(pfnSetProgram)
    NATIVE12_NO_CALL(pfnDispatchGraph)
#undef NATIVE12_NO_CALL
};
static_assert(sizeof(NATIVE12_LIST_FUNCS) == 75 * sizeof(void *), "every command list function has an empty version");

enum Native12ListTypes : UINT
{
    LIST_DIRECT = 1u << D3D12_COMMAND_LIST_TYPE_DIRECT,
    LIST_COMPUTE = LIST_DIRECT | 1u << D3D12_COMMAND_LIST_TYPE_COMPUTE,
    LIST_COPY = LIST_COMPUTE | 1u << D3D12_COMMAND_LIST_TYPE_COPY,
    LIST_GRAPHICS = LIST_DIRECT | 1u << D3D12_COMMAND_LIST_TYPE_BUNDLE,
    LIST_SHADER = LIST_COMPUTE | 1u << D3D12_COMMAND_LIST_TYPE_BUNDLE,
};

enum Native12PassRules : UINT
{
    PASS_CLOSED = 1,
    PASS_NOT_SUSPENDED = 2,
    PASS_WORK = PASS_CLOSED | PASS_NOT_SUSPENDED,
};

void Native12SetCommandListErrorObject(HANDLE handle, HRESULT hr)
{
    Native12CommandList *list = static_cast<Native12CommandList *>(handle);
    if (!list || Native12VideoListError(handle, hr)) return;
    WARN("Driver reported error %#lx on command list %p.\n", hr, list);
    list->Fail(hr);
}

void Native12SetCommandListTableObject(HANDLE handle, HANDLE table)
{
    Native12CommandList *list = static_cast<Native12CommandList *>(handle);
    const NATIVE12_LIST_FUNCS *functions;

    if (!list || Native12VideoListError(handle, S_OK)) return;
    if (!(functions = list->device->FindListTable(table)))
    {
        WARN("Ignoring unknown command list table %p.\n", table);
        return;
    }
    list->SetDriverTable(functions);
}

static D3D12DDI_CPU_DESCRIPTOR_HANDLE Native12CpuHandle(D3D12_CPU_DESCRIPTOR_HANDLE handle)
{
    D3D12DDI_CPU_DESCRIPTOR_HANDLE result;
    result.ptr = handle.ptr;
    return result;
}

static D3D12DDI_GPU_DESCRIPTOR_HANDLE Native12GpuHandle(D3D12_GPU_DESCRIPTOR_HANDLE handle)
{
    D3D12DDI_GPU_DESCRIPTOR_HANDLE result;
    result.ptr = handle.ptr;
    return result;
}

static D3D12DDIARG_BUFFER_PLACEMENT Native12Placement(ID3D12Resource *resource, UINT64 offset)
{
    D3D12DDIARG_BUFFER_PLACEMENT placement = {};
    if (resource) placement.BaseAddress.UMD.hResource = Native12UnwrapResource(resource)->driver;
    placement.BaseAddress.UMD.Offset = offset;
    return placement;
}

Native12CommandList::Native12CommandList(Native12Device *owner) : Native12Child(owner)
{
    driver.pDrvPrivate = reinterpret_cast<BYTE *>(this) + Native12PartOffset<Native12CommandList>();
    table = &Native12NoListFunctions;
    driver_table = &device->list_functions;
}

HRESULT Native12CommandList::Create(Native12Device *device, D3D12_COMMAND_LIST_TYPE type,
        Native12CommandAllocator *pool, ID3D12PipelineState *initial_state, Native12CommandList **out)
{
    D3D12DDIARG_CREATE_COMMAND_LIST_0040 args = {};
    args.Type = type == D3D12_COMMAND_LIST_TYPE_BUNDLE ? D3D12DDI_COMMAND_LIST_TYPE_BUNDLE
            : D3D12DDI_COMMAND_LIST_TYPE_DIRECT;
    args.QueueFlags = Native12QueueFlags(type);
    args.ID = static_cast<UINT64>(InterlockedIncrement64(&device->list_sequence));
    args.NodeMask = 1;
    const Native12DriverPart part = { Native12PartOffset<Native12CommandList>(),
            device->functions.pfnCalcPrivateCommandListSize(device->driver_device, &args) };
    Native12CommandList *list = new (part) Native12CommandList(device);
    if (!list) return E_OUTOFMEMORY;
    list->type = type;
    list->id = args.ID;
    HRESULT hr = list->Initialize(args, pool, initial_state);
    if (FAILED(hr)) list->Release();
    else *out = list;
    return hr;
}

HRESULT Native12CommandList::Initialize(const D3D12DDIARG_CREATE_COMMAND_LIST_0040 &args,
        Native12CommandAllocator *pool, ID3D12PipelineState *initial_state)
{
    D3D12DDI_HRTCOMMANDLIST runtime = {};
    runtime.handle = this;
    HRESULT hr = device->functions.pfnCreateCommandList(device->driver_device, &args, driver, runtime);
    if (FAILED(hr))
    {
        WARN("The driver failed to create a command list of type %u, hr %#lx.\n", type, hr);
        return hr;
    }
    driver_created = true;

    D3D12DDIARG_CREATE_COMMAND_RECORDER_0040 recorder_args = {};
    recorder_args.QueueFlags = args.QueueFlags;
    SIZE_T size = device->functions.pfnCalcPrivateCommandRecorderSize(device->driver_device, &recorder_args);
    recorder.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!recorder.pDrvPrivate) return E_OUTOFMEMORY;
    if (FAILED(hr = device->functions.pfnCreateCommandRecorder(device->driver_device, &recorder_args, recorder)))
    {
        WARN("The driver failed to create a command recorder, hr %#lx.\n", hr);
        return hr;
    }
    recorder_created = true;
    dred_enabled = (type == D3D12_COMMAND_LIST_TYPE_DIRECT || type == D3D12_COMMAND_LIST_TYPE_COMPUTE)
            && device->dred_auto_breadcrumbs == D3D12_DRED_ENABLEMENT_FORCED_ON && driver_table->pfnWriteBufferImmediate
            && (device->options.WriteBufferImmediateQueueFlags & args.QueueFlags);
    return pool ? Reset(pool, initial_state) : S_OK;
}

void Native12CommandList::DredRecord(D3D12_AUTO_BREADCRUMB_OP op)
{
    D3D12DDI_WRITEBUFFERIMMEDIATE_PARAMETER_0032 parameter;
    D3D12DDI_WRITEBUFFERIMMEDIATE_MODE_0032 mode = D3D12DDI_WRITEBUFFERIMMEDIATE_MODE_MARKER_OUT;
    UINT slot = dred->count % 65536;

    if (!recording) return;
    if (slot >= dred->capacity)
    {
        UINT capacity = dred->capacity ? dred->capacity * 2 : 256;
        void *history = dred->history
                ? HeapReAlloc(GetProcessHeap(), 0, dred->history, capacity * sizeof(*dred->history))
                : HeapAlloc(GetProcessHeap(), 0, capacity * sizeof(*dred->history));

        if (!history) return;
        dred->history = static_cast<D3D12_AUTO_BREADCRUMB_OP *>(history);
        dred->capacity = capacity;
    }
    dred->history[slot] = op;
    parameter.Dst = dred->address;
    parameter.Value = ++dred->count;
    table->pfnWriteBufferImmediate(driver, 1, &parameter, &mode);
}

Native12CommandList::~Native12CommandList()
{
    if (recording && allocator)
        InterlockedCompareExchangePointer(reinterpret_cast<void *volatile *>(&allocator->recording_list), NULL, this);
    if (driver_created) device->functions.pfnDestroyCommandList(device->driver_device, driver);
    if (recorder_created) device->functions.pfnDestroyCommandRecorder(device->driver_device, recorder);
    if (recorder.pDrvPrivate) HeapFree(GetProcessHeap(), 0, recorder.pDrvPrivate);
    if (dred_enabled) device->DredListDestroyed(this);
    if (allocator) allocator->ReleaseInternal();
    ClearPassResolves();
    for (UINT i = 0; i < ARRAYSIZE(default_states); ++i)
    {
        if (!default_states[i]) continue;
        device->AddRef();
        device->AddRef();
        default_states[i]->Release();
    }
}

void Native12CommandList::SetDriverTable(const NATIVE12_LIST_FUNCS *functions)
{
    if (table == driver_table) table = functions;
    driver_table = functions;
}

void Native12CommandList::Fail(HRESULT hr)
{
    assert(FAILED(hr));
    if (SUCCEEDED(error)) error = hr;
    table = &Native12NoListFunctions;
}

bool Native12CommandList::Refused(HRESULT hr)
{
    if (SUCCEEDED(hr)) return false;
    Fail(hr);
    return true;
}

bool Native12CommandList::Enter(UINT lists, UINT pass_rules)
{
    if ((lists & (1u << type)) && !(pass_open && (pass_rules & PASS_CLOSED))
            && !(pass_suspended && (pass_rules & PASS_NOT_SUSPENDED)))
        return true;
    Fail(E_FAIL);
    return false;
}

void Native12CommandList::SetDefaultPipelineState()
{
    if (type != D3D12_COMMAND_LIST_TYPE_DIRECT && type != D3D12_COMMAND_LIST_TYPE_BUNDLE
            && type != D3D12_COMMAND_LIST_TYPE_COMPUTE)
        return;
    for (UINT i = type == D3D12_COMMAND_LIST_TYPE_COMPUTE ? 1 : 0; i < ARRAYSIZE(default_states); ++i)
    {
        if (!default_states[i])
        {
            if (FAILED(Native12CreateDefaultPipelineState(device, i == 1, &default_states[i]))) continue;
            device->Release();
            device->Release();
        }
        table->pfnSetPipelineState(driver, static_cast<Native12PipelineState *>(default_states[i])->driver);
    }
}

HRESULT STDMETHODCALLTYPE Native12CommandList::QueryInterface(REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    if (IsEqualGUID(iid, IID_ID3D12GraphicsCommandList) || IsEqualGUID(iid, IID_ID3D12GraphicsCommandList1)
            || IsEqualGUID(iid, IID_ID3D12GraphicsCommandList2) || IsEqualGUID(iid, IID_ID3D12GraphicsCommandList3)
            || IsEqualGUID(iid, IID_ID3D12GraphicsCommandList4) || IsEqualGUID(iid, IID_ID3D12GraphicsCommandList5)
            || IsEqualGUID(iid, IID_ID3D12GraphicsCommandList6) || IsEqualGUID(iid, IID_ID3D12GraphicsCommandList7)
            || IsEqualGUID(iid, IID_ID3D12GraphicsCommandList8) || IsEqualGUID(iid, IID_ID3D12GraphicsCommandList9)
            || IsEqualGUID(iid, IID_ID3D12GraphicsCommandList10) || IsEqualGUID(iid, IID_ID3D12CommandList)
            || IsEqualGUID(iid, IID_ID3D12DeviceChild) || IsEqualGUID(iid, IID_ID3D12Object)
            || IsEqualGUID(iid, IID_IUnknown))
    {
        *out = static_cast<ID3D12GraphicsCommandList10 *>(this);
        AddRef();
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

D3D12_COMMAND_LIST_TYPE STDMETHODCALLTYPE Native12CommandList::GetType() { return type; }

HRESULT STDMETHODCALLTYPE Native12CommandList::Close()
{
    if (!recording) return E_FAIL;
    if (pass_open || open_queries) Fail(E_FAIL);
    table->pfnCloseCommandList(driver);
    table = &Native12NoListFunctions;
    recording = false;
    if (allocator) InterlockedCompareExchangePointer(reinterpret_cast<void *volatile *>(&allocator->recording_list),
            NULL, this);
    return error;
}

void Native12CommandList::SetDefaultState(ID3D12PipelineState *pipeline_state)
{
    static const FLOAT blend_factor[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    static const D3D12DDI_VERTEX_BUFFER_VIEW vertex_buffers[D3D12_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT] = {};
    static const D3D12DDI_STREAM_OUTPUT_BUFFER_VIEW stream_buffers[D3D12_SO_BUFFER_SLOT_COUNT] = {};
    static const D3D12DDI_RECT scissors[D3D12_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE] = {};
    static const D3D12DDI_SHADING_RATE_COMBINER_0062 combiners[D3D12_RS_SET_SHADING_RATE_COMBINER_COUNT] = {};
    const D3D12DDI_HRESOURCE no_resource = {};

    assert(recording);
    if (type != D3D12_COMMAND_LIST_TYPE_DIRECT && type != D3D12_COMMAND_LIST_TYPE_BUNDLE
            && type != D3D12_COMMAND_LIST_TYPE_COMPUTE)
        return;
    ZeroMemory(bound_heaps, sizeof(bound_heaps));
    ZeroMemory(root_arguments, sizeof(root_arguments));
    graphics_bound = compute_bound = raytracing_bound = false;
    if (type != D3D12_COMMAND_LIST_TYPE_COMPUTE)
        table->pfnIaSetTopology(driver, static_cast<D3D12DDI_PRIMITIVE_TOPOLOGY>(D3D_PRIMITIVE_TOPOLOGY_UNDEFINED));
    table->pfnSetDescriptorHeaps(driver, 0, NULL);
    if (type == D3D12_COMMAND_LIST_TYPE_DIRECT)
    {
        table->pfnIASetVertexBuffers(driver, 0, ARRAYSIZE(vertex_buffers), vertex_buffers);
        table->pfnIASetIndexBuffer(driver, NULL);
        table->pfnSOSetTargets(driver, 0, ARRAYSIZE(stream_buffers), stream_buffers);
        table->pfnOMSetRenderTargets(driver, 0, NULL, FALSE, NULL);
        table->pfnRsSetViewports(driver, 0, NULL);
        table->pfnRsSetScissorRects(driver, ARRAYSIZE(scissors), scissors);
        table->pfnOmSetBlendFactor(driver, blend_factor);
        table->pfnOmSetStencilRef(driver, 0);
        if (device->options.DepthBoundsTestSupported)
            table->pfnOMSetDepthBounds(driver, 0.0f, 1.0f);
        if (device->options.VariableShadingRateTier != D3D12DDI_VARIABLE_SHADING_RATE_TIER_NOT_SUPPORTED)
            table->pfnRSSetShadingRate(driver, D3D12DDI_SHADING_RATE_0062_1X1, combiners);
        if (device->options.VariableShadingRateTier == D3D12DDI_VARIABLE_SHADING_RATE_TIER_2)
            table->pfnRSSetShadingRateImage(driver, no_resource);
    }
    if (type != D3D12_COMMAND_LIST_TYPE_BUNDLE)
    {
        table->pfnSetPredication(driver, no_resource, 0, D3D12DDI_PREDICATION_OP_EQUAL_ZERO);
        table->pfnClearRootArguments(driver);
    }
    if (pipeline_state) SetPipelineState(pipeline_state);
    else SetDefaultPipelineState();
}

HRESULT STDMETHODCALLTYPE Native12CommandList::Reset(ID3D12CommandAllocator *pool,
        ID3D12PipelineState *initial_state)
{
    if (recording || !pool) return E_FAIL;
    if (FAILED(error)) return error;
    Native12CommandAllocator *target = static_cast<Native12CommandAllocator *>(pool);
    if (target->type != type) return E_INVALIDARG;
    if (InterlockedCompareExchangePointer(reinterpret_cast<void *volatile *>(&target->recording_list), this, NULL))
        return E_INVALIDARG;
    Native12CommandAllocator *previous = allocator;
    allocator = target;
    allocator->AddInternal();
    assert(table == &Native12NoListFunctions);
    table = driver_table;
    pass_open = pass_suspended = pass_resumed = false;
    open_queries = 0;
    device->functions.pfnCommandRecorderSetCommandPoolAsTarget(device->driver_device, recorder, target->driver);
    D3D12DDIARG_RESETCOMMANDLIST_0040 args = {};
    args.hDrvCommandRecorder = recorder;
    args.ID = id;
    table->pfnResetCommandList(driver, &args);
    recording = true;
    if (dred_enabled && (dred = target->DredAcquire(this)))
    {
        D3D12DDI_WRITEBUFFERIMMEDIATE_PARAMETER_0032 parameter = {dred->address, 0};
        D3D12DDI_WRITEBUFFERIMMEDIATE_MODE_0032 mode = D3D12DDI_WRITEBUFFERIMMEDIATE_MODE_MARKER_IN;

        table->pfnWriteBufferImmediate(driver, 1, &parameter, &mode);
    }
    if (previous) previous->ReleaseInternal();
    pipeline_set = false;
    pipeline_flags = D3D12_PIPELINE_STATE_FLAG_NONE;
    SetDefaultState(initial_state);
    return error;
}

void STDMETHODCALLTYPE Native12CommandList::ClearState(ID3D12PipelineState *pipeline_state)
{
    if (!Enter(LIST_COMPUTE, PASS_CLOSED)) return;
    SetDefaultState(pipeline_state);
}

void STDMETHODCALLTYPE Native12CommandList::DrawInstanced(UINT vertex_count, UINT instance_count,
        UINT start_vertex, UINT start_instance)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_DRAWINSTANCED);
    if (!Enter(LIST_GRAPHICS, PASS_NOT_SUSPENDED)) return;
    if (type != D3D12_COMMAND_LIST_TYPE_BUNDLE && !graphics_bound) return;
    table->pfnDrawInstanced(driver, vertex_count, instance_count, start_vertex, start_instance);
}

void STDMETHODCALLTYPE Native12CommandList::DrawIndexedInstanced(UINT index_count, UINT instance_count,
        UINT start_index, INT base_vertex, UINT start_instance)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_DRAWINDEXEDINSTANCED);
    if (!Enter(LIST_GRAPHICS, PASS_NOT_SUSPENDED)) return;
    if (type != D3D12_COMMAND_LIST_TYPE_BUNDLE && !graphics_bound) return;
    table->pfnDrawIndexedInstanced(driver, index_count, instance_count, start_index, base_vertex, start_instance);
}

void STDMETHODCALLTYPE Native12CommandList::Dispatch(UINT x, UINT y, UINT z)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_DISPATCH);
    if (!Enter(LIST_SHADER, PASS_WORK)) return;
    if (type != D3D12_COMMAND_LIST_TYPE_BUNDLE && !compute_bound) return;
    table->pfnDispatch(driver, x, y, z);
}

void STDMETHODCALLTYPE Native12CommandList::CopyBufferRegion(ID3D12Resource *dst, UINT64 dst_offset,
        ID3D12Resource *src, UINT64 src_offset, UINT64 byte_count)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_COPYBUFFERREGION);
    if (!Enter(LIST_COPY, PASS_WORK)) return;
    if (Refused(d3d12_runtime_check_copy_buffer(Native12ListResource(dst).Get(), dst_offset,
            Native12ListResource(src).Get(), src_offset, byte_count)) || !byte_count)
        return;
    table->pfnCopyBufferRegion(driver, Native12Placement(dst, dst_offset), Native12Placement(src, src_offset),
            byte_count);
}

static void Native12CopyLocation(const D3D12_TEXTURE_COPY_LOCATION *location,
        D3D12DDIARG_BUFFER_PLACEMENT *placement, D3D12DDIARG_PLACED_RESOURCE *placed,
        D3D12DDIARG_PHYSICAL_SUBRESOURCE_PITCHED_LAYOUT *layout)
{
    ZeroMemory(placed, sizeof(*placed));
    if (location->Type == D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT)
    {
        const D3D12_SUBRESOURCE_FOOTPRINT &footprint = location->PlacedFootprint.Footprint;
        struct d3d12_format_info format = {};
        d3d12_format_get_info(footprint.Format, &format);
        if (!format.block_width) format.block_width = 1;
        if (!format.block_height) format.block_height = 1;
        UINT rows = (footprint.Height + format.block_height - 1) / format.block_height;
        *placement = Native12Placement(location->pResource, location->PlacedFootprint.Offset);
        layout->Format = footprint.Format;
        if (layout->Format == DXGI_FORMAT_D32_FLOAT) layout->Format = DXGI_FORMAT_R32_FLOAT;
        else if (layout->Format == DXGI_FORMAT_D16_UNORM) layout->Format = DXGI_FORMAT_R16_UNORM;
        layout->PhysicalWidth = (footprint.Width + format.block_width - 1) / format.block_width * format.block_width;
        layout->PhysicalHeight = rows * format.block_height;
        layout->PhysicalDepth = footprint.Depth;
        layout->Pitch = footprint.RowPitch;
        layout->SlicePitch = footprint.RowPitch * rows;
        placed->Layout = D3D12DDI_RL_PLACED_PHYSICAL_SUBRESOURCE_PITCHED;
        placed->pLayout = layout;
    }
    else
    {
        *placement = Native12Placement(location->pResource, location->SubresourceIndex);
        placed->Layout = D3D12DDI_RL_SELECT_SUBRESOURCE;
    }
}

void STDMETHODCALLTYPE Native12CommandList::CopyTextureRegion(const D3D12_TEXTURE_COPY_LOCATION *dst,
        UINT dst_x, UINT dst_y, UINT dst_z, const D3D12_TEXTURE_COPY_LOCATION *src, const D3D12_BOX *src_box)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_COPYTEXTUREREGION);
    if (!Enter(LIST_COPY, PASS_WORK)) return;
    D3D12DDIARG_BUFFER_PLACEMENT dst_placement, src_placement;
    D3D12DDIARG_PLACED_RESOURCE dst_placed, src_placed;
    D3D12DDIARG_PHYSICAL_SUBRESOURCE_PITCHED_LAYOUT dst_layout = {}, src_layout = {};

    BOOL empty;
    if (Refused(d3d12_runtime_check_copy_texture(&device->validation, dst,
            Native12ListResource(dst ? dst->pResource : NULL).Get(), dst_x, dst_y, dst_z, src,
            Native12ListResource(src ? src->pResource : NULL).Get(), &src_box, &empty)) || empty)
        return;
    Native12CopyLocation(dst, &dst_placement, &dst_placed, &dst_layout);
    Native12CopyLocation(src, &src_placement, &src_placed, &src_layout);
    table->pfnCopyTextureRegion(driver, &dst_placement, dst_placed, dst_x, dst_y, dst_z, &src_placement,
            src_placed, reinterpret_cast<const D3D12DDI_BOX *>(src_box));
}

void STDMETHODCALLTYPE Native12CommandList::CopyResource(ID3D12Resource *dst, ID3D12Resource *src)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_COPYRESOURCE);
    if (!Enter(LIST_COPY, PASS_WORK)) return;
    if (Refused(d3d12_runtime_check_copy_resource(Native12ListResource(dst).Get(), Native12ListResource(src).Get()))) return;
    table->pfnResourceCopy(driver, Native12UnwrapResource(dst)->driver, Native12UnwrapResource(src)->driver);
}

void STDMETHODCALLTYPE Native12CommandList::CopyTiles(ID3D12Resource *tiled,
        const D3D12_TILED_RESOURCE_COORDINATE *start, const D3D12_TILE_REGION_SIZE *size, ID3D12Resource *buffer,
        UINT64 buffer_offset, D3D12_TILE_COPY_FLAGS flags)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_COPYTILES);
    if (!Enter(LIST_COPY, PASS_WORK)) return;
    if (!tiled || !buffer || !start || !size) return;
    table->pfnCopyTiles(driver, Native12UnwrapResource(tiled)->driver,
            reinterpret_cast<const D3D12DDI_TILED_RESOURCE_COORDINATE *>(start),
            reinterpret_cast<const D3D12DDI_TILE_REGION_SIZE *>(size), Native12UnwrapResource(buffer)->driver,
            buffer_offset, static_cast<D3D12DDI_TILE_COPY_FLAGS>(flags));
}

void STDMETHODCALLTYPE Native12CommandList::ResolveSubresource(ID3D12Resource *dst, UINT dst_sub_resource,
        ID3D12Resource *src, UINT src_sub_resource, DXGI_FORMAT format)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_RESOLVESUBRESOURCE);
    if (!Enter(LIST_DIRECT, PASS_WORK)) return;
    if (Refused(d3d12_runtime_check_resolve(&device->validation, Native12ListResource(dst).Get(), dst_sub_resource, 0, 0,
            Native12ListResource(src).Get(), src_sub_resource, NULL, format, D3D12_RESOLVE_MODE_AVERAGE)))
        return;
    table->pfnResourceResolveSubresource(driver, Native12UnwrapResource(dst)->driver, dst_sub_resource,
            Native12UnwrapResource(src)->driver, src_sub_resource, format);
}

void STDMETHODCALLTYPE Native12CommandList::IASetPrimitiveTopology(D3D12_PRIMITIVE_TOPOLOGY topology)
{
    if (!Enter(LIST_GRAPHICS)) return;
    table->pfnIaSetTopology(driver, static_cast<D3D12DDI_PRIMITIVE_TOPOLOGY>(topology));
}

void STDMETHODCALLTYPE Native12CommandList::RSSetViewports(UINT count, const D3D12_VIEWPORT *viewports)
{
    if (!Enter(LIST_DIRECT)) return;
    table->pfnRsSetViewports(driver, count, reinterpret_cast<const D3D12DDI_VIEWPORT *>(viewports));
}

void STDMETHODCALLTYPE Native12CommandList::RSSetScissorRects(UINT count, const D3D12_RECT *rects)
{
    if (!Enter(LIST_DIRECT)) return;
    table->pfnRsSetScissorRects(driver, count, rects);
}

void STDMETHODCALLTYPE Native12CommandList::OMSetBlendFactor(const FLOAT blend_factor[4])
{
    if (!Enter(LIST_GRAPHICS)) return;
    static const FLOAT ones[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    table->pfnOmSetBlendFactor(driver, blend_factor ? blend_factor : ones);
}

void STDMETHODCALLTYPE Native12CommandList::OMSetStencilRef(UINT stencil_ref)
{
    if (!Enter(LIST_GRAPHICS)) return;
    table->pfnOmSetStencilRef(driver, stencil_ref);
}

void STDMETHODCALLTYPE Native12CommandList::SetPipelineState(ID3D12PipelineState *pipeline_state)
{
    if (!Enter(LIST_SHADER)) return;
    if (!pipeline_state) return;
    Native12PipelineState *pipeline = static_cast<Native12PipelineState *>(pipeline_state);
    compute_bound = pipeline->compute;
    graphics_bound = !pipeline->compute;
    raytracing_bound = false;
    pipeline_set = true;
    pipeline_flags = pipeline->flags;
    table->pfnSetPipelineState(driver, pipeline->driver);
}

static void Native12AliasingBarrier(ID3D12Resource *resource, UINT flags, D3D12DDIARG_RESOURCE_BARRIER_0022 *barrier)
{
    ZeroMemory(barrier, sizeof(*barrier));
    barrier->Type = D3D12DDI_RESOURCE_BARRIER_TYPE_0022_RANGED;
    barrier->Flags = static_cast<D3D12DDI_RESOURCE_BARRIER_FLAGS>(D3D12DDI_RESOURCE_BARRIER_FLAG_0022_ALIASING | flags);
    if (resource) barrier->Ranged.hResource = Native12UnwrapResource(resource)->driver;
    barrier->Ranged.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier->Ranged.Range.End = ~static_cast<UINT64>(0);
}

D3D12DDIARG_RESOURCE_BARRIER_0022 *Native12AllocateBarriers(UINT count)
{
    SIZE_T bytes;

    if (!Native12BarrierBytes(count, &bytes)) return NULL;
    return static_cast<D3D12DDIARG_RESOURCE_BARRIER_0022 *>(HeapAlloc(GetProcessHeap(), 0, bytes));
}

UINT Native12ConvertResourceBarriers(UINT count, const D3D12_RESOURCE_BARRIER *barriers,
        D3D12DDIARG_RESOURCE_BARRIER_0022 *converted)
{
    UINT used = 0;

    for (UINT i = 0; i < count; ++i)
    {
        D3D12DDIARG_RESOURCE_BARRIER_0022 &target = converted[used];
        ZeroMemory(&target, sizeof(target));
        target.Flags = static_cast<D3D12DDI_RESOURCE_BARRIER_FLAGS>(barriers[i].Flags);
        switch (barriers[i].Type)
        {
            case D3D12_RESOURCE_BARRIER_TYPE_TRANSITION:
                if (!barriers[i].Transition.pResource) continue;
                target.Type = D3D12DDI_RESOURCE_BARRIER_TYPE_TRANSITION;
                target.Transition.hResource = Native12UnwrapResource(barriers[i].Transition.pResource)->driver;
                target.Transition.Subresource = barriers[i].Transition.Subresource;
                target.Transition.StateBefore =
                        static_cast<D3D12DDI_RESOURCE_STATES>(barriers[i].Transition.StateBefore);
                target.Transition.StateAfter =
                        static_cast<D3D12DDI_RESOURCE_STATES>(barriers[i].Transition.StateAfter);
                break;
            case D3D12_RESOURCE_BARRIER_TYPE_UAV:
                target.Type = D3D12DDI_RESOURCE_BARRIER_TYPE_UAV;
                if (barriers[i].UAV.pResource)
                    target.UAV.hResource = Native12UnwrapResource(barriers[i].UAV.pResource)->driver;
                break;
            case D3D12_RESOURCE_BARRIER_TYPE_ALIASING:
                if (!barriers[i].Aliasing.pResourceBefore && !barriers[i].Aliasing.pResourceAfter)
                {
                    Native12AliasingBarrier(NULL, D3D12DDI_RESOURCE_BARRIER_FLAG_NONE, &target);
                    break;
                }
                Native12AliasingBarrier(barriers[i].Aliasing.pResourceBefore, D3D12DDI_RESOURCE_BARRIER_FLAG_BEGIN_ONLY,
                        &target);
                Native12AliasingBarrier(barriers[i].Aliasing.pResourceAfter, D3D12DDI_RESOURCE_BARRIER_FLAG_END_ONLY,
                        &converted[++used]);
                break;
            default:
                continue;
        }
        ++used;
    }
    return used;
}

void Native12CommandList::EnhancedResourceBarrier(UINT count, const D3D12_RESOURCE_BARRIER *barriers)
{
    D3D12DDIARG_BARRIER_0094 local[16];
    D3D12DDIARG_BARRIER_0094 *converted = local;
    const UINT64 bytes = static_cast<UINT64>(count) * sizeof(*converted);

    if (count > ARRAYSIZE(local) && (static_cast<SIZE_T>(bytes) != bytes
            || !(converted = static_cast<D3D12DDIARG_BARRIER_0094 *>(HeapAlloc(GetProcessHeap(), 0, static_cast<SIZE_T>(bytes))))))
    {
        Fail(E_OUTOFMEMORY);
        return;
    }
    for (UINT i = 0; i < count; ++i)
    {
        ID3D12Resource *resource = barriers[i].Type == D3D12_RESOURCE_BARRIER_TYPE_TRANSITION ? barriers[i].Transition.pResource
                : barriers[i].Type == D3D12_RESOURCE_BARRIER_TYPE_UAV ? barriers[i].UAV.pResource : NULL;
        const Native12Resource *native = resource ? Native12UnwrapResource(resource) : NULL;
        Native12BarrierTarget target = NATIVE12_BARRIER_TEXTURE;
        D3D12DDI_HRESOURCE handle = {};

        if (native)
        {
            handle = native->driver;
            if (native->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) target = NATIVE12_BARRIER_BUFFER;
            else if (native->desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS)
                target = NATIVE12_BARRIER_SIMULTANEOUS_TEXTURE;
        }
        Native12EnhancedBarrier(&barriers[i], target, handle, &converted[i]);
    }
    table->pfnBarrier(driver, count, converted);
    if (converted != local) HeapFree(GetProcessHeap(), 0, converted);
}

void STDMETHODCALLTYPE Native12CommandList::ResourceBarrier(UINT count, const D3D12_RESOURCE_BARRIER *barriers)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_RESOURCEBARRIER);
    if (!Enter(LIST_COPY, PASS_NOT_SUSPENDED)) return;
    D3D12DDIARG_RESOURCE_BARRIER_0022 local[16];
    D3D12DDIARG_RESOURCE_BARRIER_0022 *converted = local;
    UINT used;

    if (!recording || !count || !barriers) return;
    for (UINT i = 0; i < count; ++i)
    {
        ID3D12Resource *first = barriers[i].Type == D3D12_RESOURCE_BARRIER_TYPE_TRANSITION ? barriers[i].Transition.pResource
                : barriers[i].Type == D3D12_RESOURCE_BARRIER_TYPE_ALIASING ? barriers[i].Aliasing.pResourceBefore
                : barriers[i].Type == D3D12_RESOURCE_BARRIER_TYPE_UAV ? barriers[i].UAV.pResource : NULL;
        ID3D12Resource *second = barriers[i].Type == D3D12_RESOURCE_BARRIER_TYPE_ALIASING
                ? barriers[i].Aliasing.pResourceAfter : NULL;
        if (Refused(d3d12_runtime_check_barrier(&device->validation, type, &barriers[i], Native12ListResource(first).Get(),
                Native12ListResource(second).Get())))
            return;
    }
    if (device->EnhancedBarriersSupported() && table->pfnBarrier)
    {
        EnhancedResourceBarrier(count, barriers);
        return;
    }
    if (count > ARRAYSIZE(local) / NATIVE12_DDI_PER_BARRIER)
    {
        converted = Native12AllocateBarriers(count);
        if (!converted)
        {
            Fail(E_OUTOFMEMORY);
            return;
        }
    }
    used = Native12ConvertResourceBarriers(count, barriers, converted);
    if (used) table->pfnResourceBarrier(driver, used, converted);
    if (converted != local) HeapFree(GetProcessHeap(), 0, converted);
}

void STDMETHODCALLTYPE Native12CommandList::ExecuteBundle(ID3D12GraphicsCommandList *command_list)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_EXECUTEBUNDLE);
    if (!Enter(LIST_DIRECT, PASS_NOT_SUSPENDED)) return;
    if (!command_list) return;
    Native12CommandList *bundle = static_cast<Native12CommandList *>(command_list);
    bool valid = !bundle->recording && bundle->type == D3D12_COMMAND_LIST_TYPE_BUNDLE;
    for (UINT i = 0; i < ARRAYSIZE(bound_heaps); ++i)
        valid = valid && (!bundle->bound_heaps[i] || bundle->bound_heaps[i] == bound_heaps[i]);
    if (!valid)
    {
        Fail(E_INVALIDARG);
        return;
    }
    /* The driver never closed a failed bundle, so it must not run one. */
    if (FAILED(bundle->error)) return;
    table->pfnExecuteBundle(driver, bundle->driver);
    ZeroMemory(root_arguments, sizeof(root_arguments));
    if (bundle->pipeline_set)
    {
        graphics_bound = bundle->graphics_bound;
        compute_bound = bundle->compute_bound;
        raytracing_bound = bundle->raytracing_bound;
        pipeline_flags = bundle->pipeline_flags;
    }
}

void STDMETHODCALLTYPE Native12CommandList::SetDescriptorHeaps(UINT count, ID3D12DescriptorHeap *const *heaps)
{
    if (!Enter(LIST_SHADER)) return;
    D3D12DDI_HDESCRIPTORHEAP handles[D3D12DDI_DESCRIPTOR_HEAP_TYPE_NUM_TYPES];

    const D3D12_DESCRIPTOR_HEAP_DESC *descs[ARRAYSIZE(handles)];

    count = min(count, static_cast<UINT>(ARRAYSIZE(handles)));
    for (UINT i = 0; i < count; ++i)
        descs[i] = heaps[i] ? &static_cast<Native12DescriptorHeap *>(heaps[i])->desc : NULL;
    if (Refused(d3d12_runtime_check_set_heaps(count, descs))) return;
    ZeroMemory(bound_heaps, sizeof(bound_heaps));
    for (UINT i = 0; i < count; ++i)
    {
        const Native12DescriptorHeap *heap = static_cast<Native12DescriptorHeap *>(heaps[i]);
        assert(heap->desc.Type < ARRAYSIZE(bound_heaps));
        bound_heaps[heap->desc.Type] = heap;
        handles[i] = heap->driver;
    }
    table->pfnSetDescriptorHeaps(driver, count, handles);
}

void Native12CommandList::ApplyRootArgument(UINT bind_point, UINT index)
{
    Native12RootArguments &arguments = root_arguments[bind_point];
    bool compute = bind_point == 1;
    D3D12_GPU_DESCRIPTOR_HANDLE table_handle;

    switch (arguments.types[index])
    {
        case D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE:
            table_handle.ptr = arguments.values[index];
            if (compute) table->pfnSetComputeRootDescriptorTable(driver, index, Native12GpuHandle(table_handle));
            else table->pfnSetGraphicsRootDescriptorTable(driver, index, Native12GpuHandle(table_handle));
            break;
        case D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS:
            if (compute) table->pfnSetComputeRoot32BitConstants(driver, index, arguments.constant_counts[index],
                    &arguments.constants[arguments.constant_offsets[index]], 0);
            else table->pfnSetGraphicsRoot32BitConstants(driver, index, arguments.constant_counts[index],
                    &arguments.constants[arguments.constant_offsets[index]], 0);
            break;
        case D3D12_ROOT_PARAMETER_TYPE_CBV:
            if (compute) table->pfnSetComputeRootConstantBufferView(driver, index, arguments.values[index]);
            else table->pfnSetGraphicsRootConstantBufferView(driver, index, arguments.values[index]);
            break;
        case D3D12_ROOT_PARAMETER_TYPE_SRV:
            if (compute) table->pfnSetComputeRootShaderResourceView(driver, index, arguments.values[index]);
            else table->pfnSetGraphicsRootShaderResourceView(driver, index, arguments.values[index]);
            break;
        case D3D12_ROOT_PARAMETER_TYPE_UAV:
            if (compute) table->pfnSetComputeRootUnorderedAccessView(driver, index, arguments.values[index]);
            else table->pfnSetGraphicsRootUnorderedAccessView(driver, index, arguments.values[index]);
            break;
    }
}

void Native12CommandList::BindRootSignature(UINT bind_point, Native12RootSignature *signature)
{
    Native12RootArguments &arguments = root_arguments[bind_point];
    D3D12DDI_HROOTSIGNATURE handle = {};
    UINT kept = 0;

    if (signature && signature->driver.pDrvPrivate == arguments.bound) return;
    if (signature)
    {
        handle = signature->driver;
        while (kept < arguments.count && kept < signature->parameter_count
                && arguments.keys[kept] == signature->parameter_keys[kept])
            ++kept;
    }
    if (bind_point == 1) table->pfnSetComputeRootSignature(driver, handle);
    else table->pfnSetGraphicsRootSignature(driver, handle);

    arguments.set &= kept >= D3D12_MAX_ROOT_COST ? ~0ull : (1ull << kept) - 1;
    arguments.bound = handle.pDrvPrivate;
    arguments.count = signature ? signature->parameter_count : 0;
    for (UINT i = 0; i < arguments.count; ++i)
    {
        arguments.keys[i] = signature->parameter_keys[i];
        arguments.types[i] = signature->parameter_types[i];
        arguments.constant_counts[i] = signature->parameter_constants[i];
        arguments.constant_offsets[i] = signature->constant_offsets[i];
    }
    for (UINT i = 0; i < kept; ++i)
        if (arguments.set & (1ull << i)) ApplyRootArgument(bind_point, i);
}

void Native12CommandList::RecordRootValue(UINT bind_point, UINT index, UINT64 value)
{
    Native12RootArguments &arguments = root_arguments[bind_point];
    if (index >= arguments.count) return;
    arguments.values[index] = value;
    arguments.set |= 1ull << index;
}

void Native12CommandList::RecordRootConstants(UINT bind_point, UINT index, UINT count, const void *data, UINT offset)
{
    Native12RootArguments &arguments = root_arguments[bind_point];
    if (index >= arguments.count || arguments.types[index] != D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS
            || offset > arguments.constant_counts[index] || count > arguments.constant_counts[index] - offset)
        return;
    memcpy(&arguments.constants[arguments.constant_offsets[index] + offset], data, count * sizeof(UINT));
    arguments.set |= 1ull << index;
}

void STDMETHODCALLTYPE Native12CommandList::SetComputeRootSignature(ID3D12RootSignature *root_signature)
{
    if (!Enter(LIST_SHADER)) return;
    BindRootSignature(1, static_cast<Native12RootSignature *>(root_signature));
}

void STDMETHODCALLTYPE Native12CommandList::SetGraphicsRootSignature(ID3D12RootSignature *root_signature)
{
    if (!Enter(LIST_GRAPHICS)) return;
    BindRootSignature(0, static_cast<Native12RootSignature *>(root_signature));
}

void STDMETHODCALLTYPE Native12CommandList::SetComputeRootDescriptorTable(UINT index,
        D3D12_GPU_DESCRIPTOR_HANDLE base_descriptor)
{
    if (!Enter(LIST_SHADER)) return;
    RecordRootValue(1, index, base_descriptor.ptr);
    table->pfnSetComputeRootDescriptorTable(driver, index, Native12GpuHandle(base_descriptor));
}

void STDMETHODCALLTYPE Native12CommandList::SetGraphicsRootDescriptorTable(UINT index,
        D3D12_GPU_DESCRIPTOR_HANDLE base_descriptor)
{
    if (!Enter(LIST_GRAPHICS)) return;
    RecordRootValue(0, index, base_descriptor.ptr);
    table->pfnSetGraphicsRootDescriptorTable(driver, index, Native12GpuHandle(base_descriptor));
}

void STDMETHODCALLTYPE Native12CommandList::SetComputeRoot32BitConstant(UINT index, UINT data, UINT dst_offset)
{
    if (!Enter(LIST_SHADER)) return;
    RecordRootConstants(1, index, 1, &data, dst_offset);
    table->pfnSetComputeRoot32BitConstant(driver, index, data, dst_offset);
}

void STDMETHODCALLTYPE Native12CommandList::SetGraphicsRoot32BitConstant(UINT index, UINT data, UINT dst_offset)
{
    if (!Enter(LIST_GRAPHICS)) return;
    RecordRootConstants(0, index, 1, &data, dst_offset);
    table->pfnSetGraphicsRoot32BitConstant(driver, index, data, dst_offset);
}

void STDMETHODCALLTYPE Native12CommandList::SetComputeRoot32BitConstants(UINT index, UINT count,
        const void *data, UINT dst_offset)
{
    if (!Enter(LIST_SHADER)) return;
    RecordRootConstants(1, index, count, data, dst_offset);
    table->pfnSetComputeRoot32BitConstants(driver, index, count, data, dst_offset);
}

void STDMETHODCALLTYPE Native12CommandList::SetGraphicsRoot32BitConstants(UINT index, UINT count,
        const void *data, UINT dst_offset)
{
    if (!Enter(LIST_GRAPHICS)) return;
    RecordRootConstants(0, index, count, data, dst_offset);
    table->pfnSetGraphicsRoot32BitConstants(driver, index, count, data, dst_offset);
}

void STDMETHODCALLTYPE Native12CommandList::SetComputeRootConstantBufferView(UINT index,
        D3D12_GPU_VIRTUAL_ADDRESS address)
{
    if (!Enter(LIST_SHADER)) return;
    RecordRootValue(1, index, address);
    table->pfnSetComputeRootConstantBufferView(driver, index, address);
}

void STDMETHODCALLTYPE Native12CommandList::SetGraphicsRootConstantBufferView(UINT index,
        D3D12_GPU_VIRTUAL_ADDRESS address)
{
    if (!Enter(LIST_GRAPHICS)) return;
    RecordRootValue(0, index, address);
    table->pfnSetGraphicsRootConstantBufferView(driver, index, address);
}

void STDMETHODCALLTYPE Native12CommandList::SetComputeRootShaderResourceView(UINT index,
        D3D12_GPU_VIRTUAL_ADDRESS address)
{
    if (!Enter(LIST_SHADER)) return;
    RecordRootValue(1, index, address);
    table->pfnSetComputeRootShaderResourceView(driver, index, address);
}

void STDMETHODCALLTYPE Native12CommandList::SetGraphicsRootShaderResourceView(UINT index,
        D3D12_GPU_VIRTUAL_ADDRESS address)
{
    if (!Enter(LIST_GRAPHICS)) return;
    RecordRootValue(0, index, address);
    table->pfnSetGraphicsRootShaderResourceView(driver, index, address);
}

void STDMETHODCALLTYPE Native12CommandList::SetComputeRootUnorderedAccessView(UINT index,
        D3D12_GPU_VIRTUAL_ADDRESS address)
{
    if (!Enter(LIST_SHADER)) return;
    RecordRootValue(1, index, address);
    table->pfnSetComputeRootUnorderedAccessView(driver, index, address);
}

void STDMETHODCALLTYPE Native12CommandList::SetGraphicsRootUnorderedAccessView(UINT index,
        D3D12_GPU_VIRTUAL_ADDRESS address)
{
    if (!Enter(LIST_GRAPHICS)) return;
    RecordRootValue(0, index, address);
    table->pfnSetGraphicsRootUnorderedAccessView(driver, index, address);
}

void STDMETHODCALLTYPE Native12CommandList::IASetIndexBuffer(const D3D12_INDEX_BUFFER_VIEW *view)
{
    if (!Enter(LIST_GRAPHICS)) return;
    table->pfnIASetIndexBuffer(driver, reinterpret_cast<const D3D12DDI_INDEX_BUFFER_VIEW *>(view));
}

void STDMETHODCALLTYPE Native12CommandList::IASetVertexBuffers(UINT start_slot, UINT count,
        const D3D12_VERTEX_BUFFER_VIEW *views)
{
    if (!Enter(LIST_GRAPHICS)) return;
    table->pfnIASetVertexBuffers(driver, start_slot, count,
            reinterpret_cast<const D3D12DDI_VERTEX_BUFFER_VIEW *>(views));
}

void STDMETHODCALLTYPE Native12CommandList::SOSetTargets(UINT start_slot, UINT count,
        const D3D12_STREAM_OUTPUT_BUFFER_VIEW *views)
{
    if (!Enter(LIST_DIRECT)) return;
    table->pfnSOSetTargets(driver, start_slot, count,
            reinterpret_cast<const D3D12DDI_STREAM_OUTPUT_BUFFER_VIEW *>(views));
}

void STDMETHODCALLTYPE Native12CommandList::OMSetRenderTargets(UINT count,
        const D3D12_CPU_DESCRIPTOR_HANDLE *render_targets, BOOL single_handle,
        const D3D12_CPU_DESCRIPTOR_HANDLE *depth_stencil)
{
    if (!Enter(LIST_DIRECT, PASS_CLOSED)) return;
    if (count > D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT)
    {
        Fail(E_FAIL);
        return;
    }
    static_assert(sizeof(D3D12_CPU_DESCRIPTOR_HANDLE) == sizeof(D3D12DDI_CPU_DESCRIPTOR_HANDLE), "descriptor");
    table->pfnOMSetRenderTargets(driver, count,
            reinterpret_cast<const D3D12DDI_CPU_DESCRIPTOR_HANDLE *>(render_targets), single_handle,
            reinterpret_cast<const D3D12DDI_CPU_DESCRIPTOR_HANDLE *>(depth_stencil));
}

void STDMETHODCALLTYPE Native12CommandList::ClearDepthStencilView(D3D12_CPU_DESCRIPTOR_HANDLE dsv,
        D3D12_CLEAR_FLAGS flags, FLOAT depth, UINT8 stencil, UINT rect_count, const D3D12_RECT *rects)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_CLEARDEPTHSTENCILVIEW);
    if (!Enter(LIST_DIRECT, PASS_WORK)) return;
    DXGI_FORMAT format = device->GetDsvFormat(dsv.ptr);
    if (format == DXGI_FORMAT_D16_UNORM || format == DXGI_FORMAT_D32_FLOAT)
        flags = static_cast<D3D12_CLEAR_FLAGS>(flags & ~D3D12_CLEAR_FLAG_STENCIL);
    if (!(flags & (D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL))) return;
    table->pfnClearDepthStencilView(driver, Native12CpuHandle(dsv), flags, depth, stencil, rect_count, rects);
}

void STDMETHODCALLTYPE Native12CommandList::ClearRenderTargetView(D3D12_CPU_DESCRIPTOR_HANDLE rtv,
        const FLOAT color[4], UINT rect_count, const D3D12_RECT *rects)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_CLEARRENDERTARGETVIEW);
    if (!Enter(LIST_DIRECT, PASS_WORK)) return;
    bool area = !rect_count;
    for (UINT i = 0; i < rect_count && !area; ++i)
        area = rects[i].left < rects[i].right && rects[i].top < rects[i].bottom;
    if (!area) return;
    FLOAT flushed[4];
    for (UINT i = 0; i < ARRAYSIZE(flushed); ++i)
        flushed[i] = color[i] > -FLT_MIN && color[i] < FLT_MIN ? color[i] * 0.0f : color[i];
    table->pfnClearRenderTargetView(driver, Native12CpuHandle(rtv), flushed, rect_count, rects);
}

void STDMETHODCALLTYPE Native12CommandList::ClearUnorderedAccessViewUint(D3D12_GPU_DESCRIPTOR_HANDLE gpu_handle,
        D3D12_CPU_DESCRIPTOR_HANDLE cpu_handle, ID3D12Resource *resource, const UINT values[4], UINT rect_count,
        const D3D12_RECT *rects)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_CLEARUNORDEREDACCESSVIEW);
    if (!Enter(LIST_COMPUTE, PASS_WORK)) return;
    if (!resource) return;
    table->pfnClearUnorderedAccessViewUint(driver, Native12GpuHandle(gpu_handle), Native12CpuHandle(cpu_handle),
            Native12UnwrapResource(resource)->driver, values, rect_count, rects);
}

void STDMETHODCALLTYPE Native12CommandList::ClearUnorderedAccessViewFloat(D3D12_GPU_DESCRIPTOR_HANDLE gpu_handle,
        D3D12_CPU_DESCRIPTOR_HANDLE cpu_handle, ID3D12Resource *resource, const float values[4], UINT rect_count,
        const D3D12_RECT *rects)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_CLEARUNORDEREDACCESSVIEW);
    if (!Enter(LIST_COMPUTE, PASS_WORK)) return;
    if (!resource) return;
    table->pfnClearUnorderedAccessViewFloat(driver, Native12GpuHandle(gpu_handle), Native12CpuHandle(cpu_handle),
            Native12UnwrapResource(resource)->driver, values, rect_count, rects);
}

void STDMETHODCALLTYPE Native12CommandList::DiscardResource(ID3D12Resource *resource,
        const D3D12_DISCARD_REGION *region)
{
    if (!Enter(LIST_COMPUTE, PASS_CLOSED)) return;
    D3D12DDIARG_DISCARD_RESOURCE_0003 args = {};

    if (!resource || Refused(d3d12_runtime_check_discard(Native12ListResource(resource).Get(), region))) return;
    Native12Resource *target = Native12UnwrapResource(resource);
    if (region)
    {
        args.NumRects = region->NumRects;
        args.pRects = region->pRects;
        args.FirstSubresource = region->FirstSubresource;
        args.NumSubresources = region->NumSubresources;
    }
    else args.NumSubresources = target->SubresourceCount();
    table->pfnDiscardResource(driver, target->driver, &args);
}

void STDMETHODCALLTYPE Native12CommandList::BeginQuery(ID3D12QueryHeap *heap, D3D12_QUERY_TYPE query_type,
        UINT index)
{
    if (!Enter(LIST_DIRECT)) return;
    if (Refused(d3d12_runtime_check_query(type, heap ? &static_cast<Native12QueryHeap *>(heap)->desc : NULL, query_type,
            index, TRUE)))
        return;
    ++open_queries;
    table->pfnBeginQuery(driver, static_cast<Native12QueryHeap *>(heap)->driver,
            static_cast<D3D12DDI_QUERY_TYPE>(query_type), index);
}

void STDMETHODCALLTYPE Native12CommandList::EndQuery(ID3D12QueryHeap *heap, D3D12_QUERY_TYPE query_type,
        UINT index)
{
    if (!Enter(LIST_COPY)) return;
    if (Refused(d3d12_runtime_check_query(type, heap ? &static_cast<Native12QueryHeap *>(heap)->desc : NULL, query_type,
            index, FALSE)))
        return;
    if (query_type != D3D12_QUERY_TYPE_TIMESTAMP) --open_queries;
    table->pfnEndQuery(driver, static_cast<Native12QueryHeap *>(heap)->driver,
            static_cast<D3D12DDI_QUERY_TYPE>(query_type), index);
}

void STDMETHODCALLTYPE Native12CommandList::ResolveQueryData(ID3D12QueryHeap *heap, D3D12_QUERY_TYPE query_type,
        UINT start, UINT count, ID3D12Resource *buffer, UINT64 offset)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_RESOLVEQUERYDATA);
    if (!Enter(LIST_COPY, PASS_WORK)) return;
    if (Refused(d3d12_runtime_check_resolve_query(type, heap ? &static_cast<Native12QueryHeap *>(heap)->desc : NULL,
            query_type, start, count, Native12ListResource(buffer).Get(), offset)))
        return;
    table->pfnResolveQueryData(driver, static_cast<Native12QueryHeap *>(heap)->driver,
            static_cast<D3D12DDI_QUERY_TYPE>(query_type), start, count, Native12UnwrapResource(buffer)->driver,
            offset);
}

void STDMETHODCALLTYPE Native12CommandList::SetPredication(ID3D12Resource *buffer, UINT64 offset,
        D3D12_PREDICATION_OP operation)
{
    if (!Enter(LIST_COMPUTE)) return;
    if (Refused(d3d12_runtime_check_predication(Native12ListResource(buffer).Get(), offset, operation))) return;
    D3D12DDI_HRESOURCE handle = {};
    if (buffer) handle = Native12UnwrapResource(buffer)->driver;
    table->pfnSetPredication(driver, handle, offset, static_cast<D3D12DDI_PREDICATION_OP>(operation));
}

void STDMETHODCALLTYPE Native12CommandList::SetMarker(UINT, const void *, UINT)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_SETMARKER);
}
void STDMETHODCALLTYPE Native12CommandList::BeginEvent(UINT, const void *, UINT)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_BEGINEVENT);
}
void STDMETHODCALLTYPE Native12CommandList::EndEvent()
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_ENDEVENT);
}

void Native12CommandList::ResetIndirectArguments(const Native12CommandSignature *commands)
{
    static const UINT zeros[D3D12_MAX_ROOT_COST] = {};
    D3D12_INDIRECT_ARGUMENT_TYPE action = commands->arguments[commands->desc.NumArgumentDescs - 1].Type;
    bool compute = action == D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH || action == D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_RAYS;

    for (UINT i = 0; i < commands->desc.NumArgumentDescs; ++i)
    {
        const D3D12_INDIRECT_ARGUMENT_DESC &argument = commands->arguments[i];
        switch (argument.Type)
        {
            case D3D12_INDIRECT_ARGUMENT_TYPE_VERTEX_BUFFER_VIEW:
            {
                D3D12_VERTEX_BUFFER_VIEW none = {};
                IASetVertexBuffers(argument.VertexBuffer.Slot, 1, &none);
                break;
            }
            case D3D12_INDIRECT_ARGUMENT_TYPE_INDEX_BUFFER_VIEW:
                IASetIndexBuffer(NULL);
                break;
            case D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT:
                assert(argument.Constant.Num32BitValuesToSet <= ARRAYSIZE(zeros));
                if (compute) SetComputeRoot32BitConstants(argument.Constant.RootParameterIndex,
                        argument.Constant.Num32BitValuesToSet, zeros, argument.Constant.DestOffsetIn32BitValues);
                else SetGraphicsRoot32BitConstants(argument.Constant.RootParameterIndex,
                        argument.Constant.Num32BitValuesToSet, zeros, argument.Constant.DestOffsetIn32BitValues);
                break;
            case D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT_BUFFER_VIEW:
                if (compute) SetComputeRootConstantBufferView(argument.ConstantBufferView.RootParameterIndex, 0);
                else SetGraphicsRootConstantBufferView(argument.ConstantBufferView.RootParameterIndex, 0);
                break;
            case D3D12_INDIRECT_ARGUMENT_TYPE_SHADER_RESOURCE_VIEW:
                if (compute) SetComputeRootShaderResourceView(argument.ShaderResourceView.RootParameterIndex, 0);
                else SetGraphicsRootShaderResourceView(argument.ShaderResourceView.RootParameterIndex, 0);
                break;
            case D3D12_INDIRECT_ARGUMENT_TYPE_UNORDERED_ACCESS_VIEW:
                if (compute) SetComputeRootUnorderedAccessView(argument.UnorderedAccessView.RootParameterIndex, 0);
                else SetGraphicsRootUnorderedAccessView(argument.UnorderedAccessView.RootParameterIndex, 0);
                break;
            default:
                break;
        }
    }
}

void STDMETHODCALLTYPE Native12CommandList::ExecuteIndirect(ID3D12CommandSignature *signature, UINT max_count,
        ID3D12Resource *arguments, UINT64 argument_offset, ID3D12Resource *count, UINT64 count_offset)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_EXECUTEINDIRECT);
    if (!Enter(LIST_SHADER, PASS_NOT_SUSPENDED)) return;
    if (!signature) return;
    const Native12CommandSignature *commands = static_cast<Native12CommandSignature *>(signature);
    if (Refused(d3d12_runtime_check_execute_indirect(type, &commands->desc, max_count,
            Native12ListResource(arguments).Get(), argument_offset, Native12ListResource(count).Get(), count_offset)))
        return;
    table->pfnExecuteIndirect(driver, commands->driver, max_count, Native12Placement(arguments, argument_offset),
            Native12Placement(count, count_offset));
    ResetIndirectArguments(commands);
}

static_assert(sizeof(D3D12_SAMPLE_POSITION) == sizeof(D3D12DDI_SAMPLE_POSITION), "sample position layout");
static_assert(sizeof(D3D12_WRITEBUFFERIMMEDIATE_PARAMETER) == sizeof(D3D12DDI_WRITEBUFFERIMMEDIATE_PARAMETER_0032)
        && offsetof(D3D12_WRITEBUFFERIMMEDIATE_PARAMETER, Value)
        == offsetof(D3D12DDI_WRITEBUFFERIMMEDIATE_PARAMETER_0032, Value), "write immediate layout");
static_assert(sizeof(D3D12_WRITEBUFFERIMMEDIATE_MODE) == sizeof(D3D12DDI_WRITEBUFFERIMMEDIATE_MODE_0032),
        "write immediate mode");

void STDMETHODCALLTYPE Native12CommandList::AtomicCopyBufferUINT(ID3D12Resource *dst, UINT64 dst_offset,
        ID3D12Resource *src, UINT64 src_offset, UINT, ID3D12Resource *const *, const D3D12_SUBRESOURCE_RANGE_UINT64 *)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_ATOMICCOPYBUFFERUINT);
    if (!Enter(LIST_COPY, PASS_WORK)) return;
    if (Refused(dst_offset % sizeof(UINT) || src_offset % sizeof(UINT) ? E_INVALIDARG
            : d3d12_runtime_check_copy_buffer(Native12ListResource(dst).Get(), dst_offset,
            Native12ListResource(src).Get(), src_offset, sizeof(UINT))) || !table->pfnAtomicCopyBufferRegion)
        return;
    table->pfnAtomicCopyBufferRegion(driver, Native12Placement(dst, dst_offset), Native12Placement(src, src_offset),
            sizeof(UINT));
}

void STDMETHODCALLTYPE Native12CommandList::AtomicCopyBufferUINT64(ID3D12Resource *dst, UINT64 dst_offset,
        ID3D12Resource *src, UINT64 src_offset, UINT, ID3D12Resource *const *, const D3D12_SUBRESOURCE_RANGE_UINT64 *)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_ATOMICCOPYBUFFERUINT64);
    if (!Enter(LIST_COPY, PASS_WORK)) return;
    if (Refused(dst_offset % sizeof(UINT64) || src_offset % sizeof(UINT64) ? E_INVALIDARG
            : d3d12_runtime_check_copy_buffer(Native12ListResource(dst).Get(), dst_offset,
            Native12ListResource(src).Get(), src_offset, sizeof(UINT64))) || !table->pfnAtomicCopyBufferRegion)
        return;
    table->pfnAtomicCopyBufferRegion(driver, Native12Placement(dst, dst_offset), Native12Placement(src, src_offset),
            sizeof(UINT64));
}

void STDMETHODCALLTYPE Native12CommandList::OMSetDepthBounds(FLOAT min, FLOAT max)
{
    if (!Enter(LIST_GRAPHICS)) return;
    if (table->pfnOMSetDepthBounds) table->pfnOMSetDepthBounds(driver, min, max);
}

void STDMETHODCALLTYPE Native12CommandList::SetSamplePositions(UINT sample_count, UINT pixel_count,
        D3D12_SAMPLE_POSITION *positions)
{
    if (!Enter(LIST_GRAPHICS)) return;
    if (table->pfnSetSamplePositions)
        table->pfnSetSamplePositions(driver, sample_count, pixel_count,
                reinterpret_cast<D3D12DDI_SAMPLE_POSITION *>(positions));
}

void STDMETHODCALLTYPE Native12CommandList::ResolveSubresourceRegion(ID3D12Resource *dst, UINT dst_sub_resource,
        UINT dst_x, UINT dst_y, ID3D12Resource *src, UINT src_sub_resource, D3D12_RECT *src_rect, DXGI_FORMAT format,
        D3D12_RESOLVE_MODE mode)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_RESOLVESUBRESOURCEREGION);
    if (!Enter(LIST_DIRECT, PASS_WORK)) return;
    if (Refused(d3d12_runtime_check_resolve(&device->validation, Native12ListResource(dst).Get(), dst_sub_resource, dst_x,
            dst_y, Native12ListResource(src).Get(), src_sub_resource, src_rect, format, mode)))
        return;
    if (!table->pfnResourceResolveSubresourceRegion) return;
    table->pfnResourceResolveSubresourceRegion(driver, Native12UnwrapResource(dst)->driver, dst_sub_resource, dst_x,
            dst_y, Native12UnwrapResource(src)->driver, src_sub_resource, src_rect, format,
            static_cast<D3D12DDI_RESOLVE_MODE>(mode));
}

void STDMETHODCALLTYPE Native12CommandList::SetViewInstanceMask(UINT mask)
{
    if (!Enter(LIST_GRAPHICS)) return;
    if (table->pfnSetViewInstanceMask) table->pfnSetViewInstanceMask(driver, mask);
}

HRESULT Native12WriteBufferImmediate(PFND3D12DDI_WRITEBUFFERIMMEDIATE_0032 write, D3D12DDI_HCOMMANDLIST list, UINT count,
        const D3D12_WRITEBUFFERIMMEDIATE_PARAMETER *parameters, const D3D12_WRITEBUFFERIMMEDIATE_MODE *modes)
{
    /* NULL means DEFAULT for every write, but drivers read the array the spec makes optional. */
    static const D3D12DDI_WRITEBUFFERIMMEDIATE_MODE_0032 defaults[16] = {};

    for (UINT i = 0; modes && i < count; ++i)
    {
        if (parameters[i].Dest % sizeof(UINT) || (modes[i] != D3D12_WRITEBUFFERIMMEDIATE_MODE_DEFAULT
                && modes[i] != D3D12_WRITEBUFFERIMMEDIATE_MODE_MARKER_IN
                && modes[i] != D3D12_WRITEBUFFERIMMEDIATE_MODE_MARKER_OUT))
            return E_INVALIDARG;
    }
    if (modes)
        write(list, count, reinterpret_cast<const D3D12DDI_WRITEBUFFERIMMEDIATE_PARAMETER_0032 *>(parameters),
                reinterpret_cast<const D3D12DDI_WRITEBUFFERIMMEDIATE_MODE_0032 *>(modes));
    for (UINT done = 0; !modes && done < count; done += ARRAYSIZE(defaults))
        write(list, min(count - done, (UINT)ARRAYSIZE(defaults)),
                reinterpret_cast<const D3D12DDI_WRITEBUFFERIMMEDIATE_PARAMETER_0032 *>(parameters + done), defaults);
    return S_OK;
}

void STDMETHODCALLTYPE Native12CommandList::WriteBufferImmediate(UINT count,
        const D3D12_WRITEBUFFERIMMEDIATE_PARAMETER *parameters, const D3D12_WRITEBUFFERIMMEDIATE_MODE *modes)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_WRITEBUFFERIMMEDIATE);
    if (pass_suspended)
    {
        Fail(E_FAIL);
        return;
    }
    if (recording && !(device->ImmediateWriteLists() & (1u << type)))
    {
        Fail(E_INVALIDARG);
        return;
    }
    if (!count || !parameters || !table->pfnWriteBufferImmediate) return;
    const HRESULT hr = Native12WriteBufferImmediate(table->pfnWriteBufferImmediate, driver, count, parameters, modes);
    if (FAILED(hr)) Fail(hr);
}

void STDMETHODCALLTYPE Native12CommandList::SetProtectedResourceSession(ID3D12ProtectedResourceSession *session)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_SETPROTECTEDRESOURCESESSION);
    D3D12DDI_HPROTECTEDRESOURCESESSION_0030 none = {};
    if (!Enter(LIST_COPY, PASS_CLOSED)) return;
    if (!session && table->pfnSetProtectedResourceSession) table->pfnSetProtectedResourceSession(driver, none);
}

void Native12CommandList::ClearPassResolves()
{
    for (UINT i = 0; i < pass_resolve_count; ++i)
    {
        Native12PassResolve &entry = pass_resolves[i];
        entry.source->Release();
        entry.destination->Release();
        HeapFree(GetProcessHeap(), 0, entry.parameters);
    }
    ZeroMemory(pass_resolves, sizeof(pass_resolves));
    pass_resolve_count = 0;
}

void Native12CommandList::AddPassResolve(const D3D12_RENDER_PASS_ENDING_ACCESS &access)
{
    if (access.Type != D3D12_RENDER_PASS_ENDING_ACCESS_TYPE_RESOLVE || pass_resolve_count == ARRAYSIZE(pass_resolves))
        return;
    const D3D12_RENDER_PASS_ENDING_ACCESS_RESOLVE_PARAMETERS &resolve = access.Resolve;
    if (!resolve.pSrcResource || !resolve.pDstResource || !resolve.SubresourceCount
            || !resolve.pSubresourceParameters) return;
    Native12PassResolve &entry = pass_resolves[pass_resolve_count];
    SIZE_T bytes = resolve.SubresourceCount * sizeof(*resolve.pSubresourceParameters);
    entry.parameters = static_cast<D3D12_RENDER_PASS_ENDING_ACCESS_RESOLVE_SUBRESOURCE_PARAMETERS *>(
            HeapAlloc(GetProcessHeap(), 0, bytes));
    if (!entry.parameters)
    {
        Fail(E_OUTOFMEMORY);
        return;
    }
    memcpy(entry.parameters, resolve.pSubresourceParameters, bytes);
    entry.source = resolve.pSrcResource;
    entry.source->AddRef();
    entry.destination = resolve.pDstResource;
    entry.destination->AddRef();
    entry.count = resolve.SubresourceCount;
    entry.format = resolve.Format;
    entry.mode = resolve.ResolveMode;
    ++pass_resolve_count;
}

static bool Native12PassBindsRaster(D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE type, bool read_only)
{
    switch (type)
    {
        case D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_DISCARD:
        case D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_PRESERVE:
        case D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_CLEAR:
        case D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_PRESERVE_LOCAL_RENDER:
            return true;
        case D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_PRESERVE_LOCAL_SRV:
            return read_only;
        default:
            return false;
    }
}

static bool Native12PassAccessMismatch(D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE begin,
        D3D12_RENDER_PASS_ENDING_ACCESS_TYPE end)
{
    return (begin == D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_NO_ACCESS) != (end == D3D12_RENDER_PASS_ENDING_ACCESS_TYPE_NO_ACCESS);
}

void STDMETHODCALLTYPE Native12CommandList::BeginRenderPass(UINT count,
        const D3D12_RENDER_PASS_RENDER_TARGET_DESC *targets, const D3D12_RENDER_PASS_DEPTH_STENCIL_DESC *depth,
        D3D12_RENDER_PASS_FLAGS flags)
{
    D3D12_CPU_DESCRIPTOR_HANDLE handles[D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT];

    if (!Enter(LIST_DIRECT)) return;
    if (pass_open || (pass_suspended && !(flags & D3D12_RENDER_PASS_FLAG_RESUMING_PASS)))
    {
        Fail(E_INVALIDARG);
        return;
    }
    if (count > D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT)
    {
        Fail(E_FAIL);
        return;
    }
    if (count && !targets) return;
    for (UINT i = 0; i < count; ++i)
        if (Native12PassAccessMismatch(targets[i].BeginningAccess.Type, targets[i].EndingAccess.Type))
        {
            Fail(E_INVALIDARG);
            return;
        }
    if (depth && (Native12PassAccessMismatch(depth->DepthBeginningAccess.Type, depth->DepthEndingAccess.Type)
            || Native12PassAccessMismatch(depth->StencilBeginningAccess.Type, depth->StencilEndingAccess.Type)))
    {
        Fail(E_INVALIDARG);
        return;
    }
    if ((flags & D3D12_RENDER_PASS_FLAG_RESUMING_PASS) && !pass_suspended) pass_resumed = true;
    pass_suspended = false;
    ClearPassResolves();
    pass_flags = flags;
    UINT bound = 0;
    for (UINT i = 0; i < count; ++i)
        if (Native12PassBindsRaster(targets[i].BeginningAccess.Type, false)) handles[bound++] = targets[i].cpuDescriptor;
    bool bind_depth = depth && (Native12PassBindsRaster(depth->DepthBeginningAccess.Type,
            !!(flags & D3D12_RENDER_PASS_FLAG_BIND_READ_ONLY_DEPTH))
            || Native12PassBindsRaster(depth->StencilBeginningAccess.Type,
            !!(flags & D3D12_RENDER_PASS_FLAG_BIND_READ_ONLY_STENCIL)));
    OMSetRenderTargets(bound, bound ? handles : NULL, FALSE, bind_depth ? &depth->cpuDescriptor : NULL);

    if (!(flags & D3D12_RENDER_PASS_FLAG_RESUMING_PASS))
    {
        for (UINT i = 0; i < count; ++i)
            if (targets[i].BeginningAccess.Type == D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_CLEAR)
                ClearRenderTargetView(targets[i].cpuDescriptor, targets[i].BeginningAccess.Clear.ClearValue.Color,
                        0, NULL);
        if (bind_depth)
        {
            UINT clear = 0;
            if (depth->DepthBeginningAccess.Type == D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_CLEAR)
                clear |= D3D12_CLEAR_FLAG_DEPTH;
            if (depth->StencilBeginningAccess.Type == D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_CLEAR)
                clear |= D3D12_CLEAR_FLAG_STENCIL;
            if (clear)
                ClearDepthStencilView(depth->cpuDescriptor, static_cast<D3D12_CLEAR_FLAGS>(clear),
                        depth->DepthBeginningAccess.Clear.ClearValue.DepthStencil.Depth,
                        depth->StencilBeginningAccess.Clear.ClearValue.DepthStencil.Stencil, 0, NULL);
        }
    }

    if (!(flags & D3D12_RENDER_PASS_FLAG_SUSPENDING_PASS))
    {
        for (UINT i = 0; i < count; ++i) AddPassResolve(targets[i].EndingAccess);
        if (depth)
        {
            AddPassResolve(depth->DepthEndingAccess);
            AddPassResolve(depth->StencilEndingAccess);
        }
    }
    pass_open = true;
}

void STDMETHODCALLTYPE Native12CommandList::EndRenderPass()
{
    if (!Enter(LIST_DIRECT)) return;
    if (!pass_open)
    {
        Fail(E_INVALIDARG);
        return;
    }
    pass_open = false;
    for (UINT i = 0; i < pass_resolve_count; ++i)
    {
        const Native12PassResolve &entry = pass_resolves[i];
        for (UINT j = 0; j < entry.count; ++j)
        {
            D3D12_RENDER_PASS_ENDING_ACCESS_RESOLVE_SUBRESOURCE_PARAMETERS &parameters = entry.parameters[j];
            ResolveSubresourceRegion(entry.destination, parameters.DstSubresource, parameters.DstX, parameters.DstY,
                    entry.source, parameters.SrcSubresource, &parameters.SrcRect, entry.format, entry.mode);
        }
    }
    ClearPassResolves();
    pass_suspended = !!(pass_flags & D3D12_RENDER_PASS_FLAG_SUSPENDING_PASS);
    pass_flags = D3D12_RENDER_PASS_FLAG_NONE;
}

void STDMETHODCALLTYPE Native12CommandList::InitializeMetaCommand(ID3D12MetaCommand *, const void *, SIZE_T) {}
void STDMETHODCALLTYPE Native12CommandList::ExecuteMetaCommand(ID3D12MetaCommand *, const void *, SIZE_T) {}

bool Native12CommandList::EnterRaytracing(UINT lists, UINT pass_rules)
{
    if (!Enter(lists, pass_rules)) return false;
    if (device->validation.raytracing_tier) return true;
    Fail(E_FAIL);
    return false;
}

void STDMETHODCALLTYPE Native12CommandList::BuildRaytracingAccelerationStructure(
        const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC *desc, UINT count,
        const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC *infos)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_BUILDRAYTRACINGACCELERATIONSTRUCTURE);
    D3D12DDIARG_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_0054 args = {};

    if (!EnterRaytracing(LIST_COMPUTE, PASS_WORK)) return;
    if (!desc || (count && !infos))
    {
        Fail(E_INVALIDARG);
        return;
    }
    args.DestAccelerationStructureData = desc->DestAccelerationStructureData;
    args.Inputs = reinterpret_cast<const D3D12DDI_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS_0054 &>(desc->Inputs);
    args.SourceAccelerationStructureData = desc->SourceAccelerationStructureData;
    args.ScratchAccelerationStructureData = desc->ScratchAccelerationStructureData;
    args.NumPostbuildInfoDescs = count;
    args.pPostbuildInfoDescs
            = reinterpret_cast<const D3D12DDI_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC_0054 *>(infos);
    table->pfnBuildRaytracingAccelerationStructure(driver, &args);
}

void STDMETHODCALLTYPE Native12CommandList::EmitRaytracingAccelerationStructurePostbuildInfo(
        const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC *desc, UINT count,
        const D3D12_GPU_VIRTUAL_ADDRESS *sources)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_EMITRAYTRACINGACCELERATIONSTRUCTUREPOSTBUILDINFO);
    D3D12DDIARG_EMIT_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_0054 args = {};

    if (!EnterRaytracing(LIST_COMPUTE, PASS_WORK)) return;
    if (!desc || (count && !sources))
    {
        Fail(E_INVALIDARG);
        return;
    }
    args.Desc = reinterpret_cast<const D3D12DDI_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC_0054 &>(*desc);
    args.NumSourceAccelerationStructures = count;
    args.pSourceAccelerationStructureData = sources;
    table->pfnEmitRaytracingAccelerationStructurePostbuildInfo(driver, &args);
}

void STDMETHODCALLTYPE Native12CommandList::CopyRaytracingAccelerationStructure(D3D12_GPU_VIRTUAL_ADDRESS destination,
        D3D12_GPU_VIRTUAL_ADDRESS source, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE mode)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_COPYRAYTRACINGACCELERATIONSTRUCTURE);
    D3D12DDIARG_COPY_RAYTRACING_ACCELERATION_STRUCTURE_0054 args = {};

    if (!EnterRaytracing(LIST_COMPUTE, PASS_WORK)) return;
    args.DestAccelerationStructureData = destination;
    args.SourceAccelerationStructureData = source;
    args.Mode = static_cast<D3D12DDI_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE>(mode);
    table->pfnCopyRaytracingAccelerationStructure(driver, &args);
}

void STDMETHODCALLTYPE Native12CommandList::SetPipelineState1(ID3D12StateObject *state_object)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_SETPIPELINESTATE1);
    Native12StateObject *object = static_cast<Native12StateObject *>(state_object);

    if (!EnterRaytracing(LIST_SHADER)) return;
    if (!object) return;
    if (!object->IsRaytracingPipeline())
    {
        Fail(E_INVALIDARG);
        return;
    }
    graphics_bound = compute_bound = false;
    raytracing_bound = pipeline_set = true;
    pipeline_flags = D3D12_PIPELINE_STATE_FLAG_NONE;
    table->pfnSetPipelineState1(driver, object->driver);
}

void STDMETHODCALLTYPE Native12CommandList::DispatchRays(const D3D12_DISPATCH_RAYS_DESC *desc)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_DISPATCHRAYS);

    if (!EnterRaytracing(LIST_SHADER, PASS_WORK)) return;
    if (!desc || (type != D3D12_COMMAND_LIST_TYPE_BUNDLE && !raytracing_bound)) return;
    table->pfnDispatchRays(driver, reinterpret_cast<const D3D12DDIARG_DISPATCH_RAYS_0054 *>(desc));
}

static bool Native12ShadingRateValid(D3D12_SHADING_RATE rate, bool additional)
{
    switch (rate)
    {
        case D3D12_SHADING_RATE_1X1:
        case D3D12_SHADING_RATE_1X2:
        case D3D12_SHADING_RATE_2X1:
        case D3D12_SHADING_RATE_2X2:
            return true;
        case D3D12_SHADING_RATE_2X4:
        case D3D12_SHADING_RATE_4X2:
        case D3D12_SHADING_RATE_4X4:
            return additional;
        default:
            return false;
    }
}

void STDMETHODCALLTYPE Native12CommandList::RSSetShadingRate(D3D12_SHADING_RATE rate,
        const D3D12_SHADING_RATE_COMBINER *combiners)
{
    bool additional = device->options.VariableShadingRateTier != D3D12DDI_VARIABLE_SHADING_RATE_TIER_NOT_SUPPORTED
            && device->options.AdditionalShadingRatesSupported;
    if (type != D3D12_COMMAND_LIST_TYPE_DIRECT && type != D3D12_COMMAND_LIST_TYPE_BUNDLE)
    {
        Fail(E_FAIL);
        return;
    }
    if (!Native12ShadingRateValid(rate, additional) || (combiners && (combiners[0] > D3D12_SHADING_RATE_COMBINER_SUM
            || combiners[1] > D3D12_SHADING_RATE_COMBINER_SUM)))
    {
        Fail(E_INVALIDARG);
        return;
    }
    if (table->pfnRSSetShadingRate)
        table->pfnRSSetShadingRate(driver, static_cast<D3D12DDI_SHADING_RATE_0062>(rate),
                reinterpret_cast<const D3D12DDI_SHADING_RATE_COMBINER_0062 *>(combiners));
}

void STDMETHODCALLTYPE Native12CommandList::RSSetShadingRateImage(ID3D12Resource *shading_rate_image)
{
    const Native12Resource *image = shading_rate_image ? Native12UnwrapResource(shading_rate_image) : NULL;
    D3D12DDI_HRESOURCE handle = {};

    if (!Enter(LIST_GRAPHICS)) return;
    if (shading_rate_image && (!image || image->desc.Format != DXGI_FORMAT_R8_UINT
            || image->desc.DepthOrArraySize != 1 || image->desc.MipLevels != 1
            || image->desc.SampleDesc.Count != 1 || image->desc.SampleDesc.Quality))
    {
        Fail(E_INVALIDARG);
        return;
    }
    if (image) handle = image->driver;
    if (table->pfnRSSetShadingRateImage) table->pfnRSSetShadingRateImage(driver, handle);
    else Fail(E_FAIL);
}

void STDMETHODCALLTYPE Native12CommandList::DispatchMesh(UINT x, UINT y, UINT z)
{
    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_DISPATCHMESH);
    if (!Enter(LIST_GRAPHICS, PASS_NOT_SUSPENDED)) return;
    if (type != D3D12_COMMAND_LIST_TYPE_BUNDLE && !graphics_bound) return;
    table->pfnDispatchMesh(driver, x, y, z);
}

#define NATIVE12_SAME_LAYOUT(name) static_assert(static_cast<UINT>(D3D12_BARRIER_LAYOUT_##name) \
        == static_cast<UINT>(D3D12DDI_BARRIER_LAYOUT_##name), "barrier layout " #name)
NATIVE12_SAME_LAYOUT(UNDEFINED);
NATIVE12_SAME_LAYOUT(COMMON);
NATIVE12_SAME_LAYOUT(PRESENT);
NATIVE12_SAME_LAYOUT(GENERIC_READ);
NATIVE12_SAME_LAYOUT(RENDER_TARGET);
NATIVE12_SAME_LAYOUT(UNORDERED_ACCESS);
NATIVE12_SAME_LAYOUT(DEPTH_STENCIL_WRITE);
NATIVE12_SAME_LAYOUT(DEPTH_STENCIL_READ);
NATIVE12_SAME_LAYOUT(SHADER_RESOURCE);
NATIVE12_SAME_LAYOUT(COPY_SOURCE);
NATIVE12_SAME_LAYOUT(COPY_DEST);
NATIVE12_SAME_LAYOUT(RESOLVE_SOURCE);
NATIVE12_SAME_LAYOUT(RESOLVE_DEST);
NATIVE12_SAME_LAYOUT(SHADING_RATE_SOURCE);
NATIVE12_SAME_LAYOUT(VIDEO_DECODE_READ);
NATIVE12_SAME_LAYOUT(VIDEO_DECODE_WRITE);
NATIVE12_SAME_LAYOUT(VIDEO_PROCESS_READ);
NATIVE12_SAME_LAYOUT(VIDEO_PROCESS_WRITE);
NATIVE12_SAME_LAYOUT(VIDEO_ENCODE_READ);
NATIVE12_SAME_LAYOUT(VIDEO_ENCODE_WRITE);
NATIVE12_SAME_LAYOUT(DIRECT_QUEUE_COMMON);
NATIVE12_SAME_LAYOUT(DIRECT_QUEUE_GENERIC_READ);
NATIVE12_SAME_LAYOUT(DIRECT_QUEUE_UNORDERED_ACCESS);
NATIVE12_SAME_LAYOUT(DIRECT_QUEUE_SHADER_RESOURCE);
NATIVE12_SAME_LAYOUT(DIRECT_QUEUE_COPY_SOURCE);
NATIVE12_SAME_LAYOUT(DIRECT_QUEUE_COPY_DEST);
NATIVE12_SAME_LAYOUT(COMPUTE_QUEUE_COMMON);
NATIVE12_SAME_LAYOUT(COMPUTE_QUEUE_GENERIC_READ);
NATIVE12_SAME_LAYOUT(COMPUTE_QUEUE_UNORDERED_ACCESS);
NATIVE12_SAME_LAYOUT(COMPUTE_QUEUE_SHADER_RESOURCE);
NATIVE12_SAME_LAYOUT(COMPUTE_QUEUE_COPY_SOURCE);
NATIVE12_SAME_LAYOUT(COMPUTE_QUEUE_COPY_DEST);
NATIVE12_SAME_LAYOUT(VIDEO_QUEUE_COMMON);
#undef NATIVE12_SAME_LAYOUT
static_assert(static_cast<UINT>(D3D12_BARRIER_TYPE_GLOBAL) == static_cast<UINT>(D3D12DDI_BARRIER_TYPE_GLOBAL), "global barrier");
static_assert(static_cast<UINT>(D3D12_BARRIER_TYPE_TEXTURE) == static_cast<UINT>(D3D12DDI_BARRIER_TYPE_TEXTURE), "texture barrier");
static_assert(static_cast<UINT>(D3D12_BARRIER_TYPE_BUFFER) == static_cast<UINT>(D3D12DDI_BARRIER_TYPE_BUFFER), "buffer barrier");
static_assert(sizeof(D3D12_BARRIER_SUBRESOURCE_RANGE) == sizeof(D3D12DDI_BARRIER_SUBRESOURCE_RANGE_0088), "subresource range");

void STDMETHODCALLTYPE Native12CommandList::Barrier(UINT32 group_count, const D3D12_BARRIER_GROUP *groups)
{
    D3D12DDIARG_BARRIER_0094 local[16];
    D3D12DDIARG_BARRIER_0094 *barriers = local;
    UINT32 total = 0, index = 0;

    Native12Crumb crumb(this, D3D12_AUTO_BREADCRUMB_OP_BARRIER);
    if (!Enter(LIST_COPY, PASS_NOT_SUSPENDED)) return;
    for (UINT32 i = 0; i < group_count; ++i)
    {
        if (groups[i].Type > D3D12_BARRIER_TYPE_BUFFER)
        {
            Fail(E_FAIL);
            return;
        }
        total += groups[i].NumBarriers;
    }
    if (!total) return;
    /* TODO: CEnhancedBarrierValidator rejects invalid sync, access and layout combinations */
    if (!device->EnhancedBarriersSupported() || !table->pfnBarrier)
    {
        Fail(E_FAIL);
        return;
    }
    if (total > ARRAYSIZE(local)
            && !(barriers = static_cast<D3D12DDIARG_BARRIER_0094 *>(HeapAlloc(GetProcessHeap(), 0, total * sizeof(*barriers)))))
    {
        Fail(E_OUTOFMEMORY);
        return;
    }
    ZeroMemory(barriers, total * sizeof(*barriers));
    for (UINT32 i = 0; i < group_count; ++i)
    {
        for (UINT32 j = 0; j < groups[i].NumBarriers; ++j, ++index)
        {
            D3D12DDIARG_BARRIER_0094 *out = &barriers[index];

            out->Type = static_cast<D3D12DDI_BARRIER_TYPE>(groups[i].Type);
            if (groups[i].Type == D3D12_BARRIER_TYPE_GLOBAL)
            {
                const D3D12_GLOBAL_BARRIER *in = &groups[i].pGlobalBarriers[j];

                out->GlobalBarrier.SyncBefore = static_cast<D3D12DDI_BARRIER_SYNC>(in->SyncBefore);
                out->GlobalBarrier.SyncAfter = static_cast<D3D12DDI_BARRIER_SYNC>(in->SyncAfter);
                out->GlobalBarrier.AccessBefore = static_cast<D3D12DDI_BARRIER_ACCESS>(in->AccessBefore);
                out->GlobalBarrier.AccessAfter = static_cast<D3D12DDI_BARRIER_ACCESS>(in->AccessAfter);
            }
            else if (groups[i].Type == D3D12_BARRIER_TYPE_TEXTURE)
            {
                const D3D12_TEXTURE_BARRIER *in = &groups[i].pTextureBarriers[j];

                out->TextureBarrier.SyncBefore = static_cast<D3D12DDI_BARRIER_SYNC>(in->SyncBefore);
                out->TextureBarrier.SyncAfter = static_cast<D3D12DDI_BARRIER_SYNC>(in->SyncAfter);
                out->TextureBarrier.AccessBefore = static_cast<D3D12DDI_BARRIER_ACCESS>(in->AccessBefore);
                out->TextureBarrier.AccessAfter = static_cast<D3D12DDI_BARRIER_ACCESS>(in->AccessAfter);
                out->TextureBarrier.LayoutBefore = static_cast<D3D12DDI_BARRIER_LAYOUT>(in->LayoutBefore);
                out->TextureBarrier.LayoutAfter = static_cast<D3D12DDI_BARRIER_LAYOUT>(in->LayoutAfter);
                out->TextureBarrier.hResource = Native12UnwrapResource(in->pResource)->driver;
                memcpy(&out->TextureBarrier.Subresources, &in->Subresources, sizeof(in->Subresources));
                out->TextureBarrier.Flags = static_cast<D3D12DDI_TEXTURE_BARRIER_FLAGS_0088>(in->Flags);
            }
            else
            {
                const D3D12_BUFFER_BARRIER *in = &groups[i].pBufferBarriers[j];

                out->BufferBarrier.SyncBefore = static_cast<D3D12DDI_BARRIER_SYNC>(in->SyncBefore);
                out->BufferBarrier.SyncAfter = static_cast<D3D12DDI_BARRIER_SYNC>(in->SyncAfter);
                out->BufferBarrier.AccessBefore = static_cast<D3D12DDI_BARRIER_ACCESS>(in->AccessBefore);
                out->BufferBarrier.AccessAfter = static_cast<D3D12DDI_BARRIER_ACCESS>(in->AccessAfter);
                out->BufferBarrier.hResource = Native12UnwrapResource(in->pResource)->driver;
            }
        }
    }
    table->pfnBarrier(driver, total, barriers);
    if (barriers != local) HeapFree(GetProcessHeap(), 0, barriers);
}

void STDMETHODCALLTYPE Native12CommandList::OMSetFrontAndBackStencilRef(UINT front, UINT back)
{
    if (table->pfnOmSetFrontAndBackStencilRef) table->pfnOmSetFrontAndBackStencilRef(driver, front, back);
}

void STDMETHODCALLTYPE Native12CommandList::RSSetDepthBias(FLOAT bias, FLOAT clamp, FLOAT slope_scaled_bias)
{
    if (table->pfnRSSetDepthBias && (pipeline_flags & D3D12_PIPELINE_STATE_FLAG_DYNAMIC_DEPTH_BIAS))
        table->pfnRSSetDepthBias(driver, bias, clamp, slope_scaled_bias);
}

void STDMETHODCALLTYPE Native12CommandList::IASetIndexBufferStripCutValue(D3D12_INDEX_BUFFER_STRIP_CUT_VALUE value)
{
    if (table->pfnIASetIndexBufferStripCutValue
            && (pipeline_flags & D3D12_PIPELINE_STATE_FLAG_DYNAMIC_INDEX_BUFFER_STRIP_CUT))
        table->pfnIASetIndexBufferStripCutValue(driver, static_cast<D3D12DDI_INDEX_BUFFER_STRIP_CUT_VALUE>(value));
}

void STDMETHODCALLTYPE Native12CommandList::SetProgram(const D3D12_SET_PROGRAM_DESC *) {}
void STDMETHODCALLTYPE Native12CommandList::DispatchGraph(const D3D12_DISPATCH_GRAPH_DESC *) {}

HRESULT STDMETHODCALLTYPE Native12Device::CreateCommandList(UINT node_mask, D3D12_COMMAND_LIST_TYPE type,
        ID3D12CommandAllocator *allocator, ID3D12PipelineState *initial_state, REFIID iid, void **out)
{
    HRESULT check = d3d12_runtime_check_command_list(&validation, node_mask, type, allocator != NULL,
            allocator ? static_cast<Native12CommandAllocator *>(allocator)->type : type, out);
    if (check != S_OK) return check;
    if (type == D3D12_COMMAND_LIST_TYPE_VIDEO_DECODE)
    {
        Native12VideoDecodeCommandList *video = new Native12VideoDecodeCommandList(this);
        if (!video) return E_OUTOFMEMORY;
        HRESULT hr = video->Initialize(static_cast<Native12CommandAllocator *>(allocator));
        if (SUCCEEDED(hr)) hr = video->QueryInterface(iid, out);
        video->Release();
        return hr;
    }
    if (type == D3D12_COMMAND_LIST_TYPE_VIDEO_PROCESS)
    {
        Native12VideoProcessCommandList *video = new Native12VideoProcessCommandList(this);
        if (!video) return E_OUTOFMEMORY;
        HRESULT hr = video->Initialize(static_cast<Native12CommandAllocator *>(allocator));
        if (SUCCEEDED(hr)) hr = video->QueryInterface(iid, out);
        video->Release();
        return hr;
    }
    if (type == D3D12_COMMAND_LIST_TYPE_VIDEO_ENCODE)
    {
        Native12VideoEncodeCommandList *video = new Native12VideoEncodeCommandList(this);
        if (!video) return E_OUTOFMEMORY;
        HRESULT hr = video->Initialize(static_cast<Native12CommandAllocator *>(allocator));
        if (SUCCEEDED(hr)) hr = video->QueryInterface(iid, out);
        video->Release();
        return hr;
    }
    Native12CommandList *list;
    HRESULT hr = Native12CommandList::Create(this, type, static_cast<Native12CommandAllocator *>(allocator),
            initial_state, &list);
    if (FAILED(hr)) return hr;
    hr = list->QueryInterface(iid, out);
    list->Release();
    return hr;
}

HRESULT STDMETHODCALLTYPE Native12Device::CreateHeap(const D3D12_HEAP_DESC *desc, REFIID iid, void **out)
{
    HRESULT hr = d3d12_runtime_check_heap(&validation, desc, out);
    if (hr != S_OK) return hr;
    Native12Heap *heap;
    if (FAILED(hr = Native12Heap::Create(this, desc, &heap))) return hr;
    hr = heap->QueryInterface(iid, out);
    heap->Release();
    return hr;
}

HRESULT STDMETHODCALLTYPE Native12Device::CreatePlacedResource(ID3D12Heap *heap, UINT64 offset,
        const D3D12_RESOURCE_DESC *desc, D3D12_RESOURCE_STATES initial_state,
        const D3D12_CLEAR_VALUE *clear_value, REFIID iid, void **out)
{
    return CreatePlacedResourceRegion(heap, offset, desc, initial_state, clear_value, NULL, iid, out);
}

HRESULT Native12Device::CreatePlacedResourceRegion(ID3D12Heap *heap, UINT64 offset, const D3D12_RESOURCE_DESC *desc,
        D3D12_RESOURCE_STATES initial_state, const D3D12_CLEAR_VALUE *clear_value, const D3D12_MIP_REGION *mip_region,
        REFIID iid, void **out, const Native12CreationLayout *layout)
{
    HRESULT hr = d3d12_runtime_check_placed_resource(&validation, heap != NULL,
            heap ? static_cast<Native12Heap *>(heap)->desc.Properties.Type : D3D12_HEAP_TYPE_DEFAULT,
            heap ? static_cast<Native12Heap *>(heap)->desc.Flags : D3D12_HEAP_FLAG_NONE, desc, initial_state,
            clear_value, out);
    if (FAILED(hr)) return hr;
    if (!mip_region && Native12FeedbackFormat(desc->Format)) return E_INVALIDARG;
    Native12ResourcePlan plan;
    hr = plan.Placed(this, static_cast<Native12Heap *>(heap), offset, desc, initial_state, mip_region, layout);
    if (FAILED(hr)) return hr;
    Native12Resource *resource = Native12Resource::Allocate(this, plan.sizes.Resource);
    if (!resource) return E_OUTOFMEMORY;
    hr = resource->InitializePlaced(plan, static_cast<Native12Heap *>(heap), offset, clear_value);
    if (SUCCEEDED(hr)) DredTrack(resource);
    if (SUCCEEDED(hr)) hr = out ? resource->QueryInterface(iid, out) : E_UNEXPECTED;
    resource->Release();
    return hr;
}

HRESULT STDMETHODCALLTYPE Native12Device::CreateReservedResource(const D3D12_RESOURCE_DESC *desc,
        D3D12_RESOURCE_STATES initial_state, const D3D12_CLEAR_VALUE *clear_value, REFIID iid, void **out)
{
    return CreateReservedResourceRegion(desc, initial_state, clear_value, iid, out, NULL);
}

HRESULT Native12Device::CreateReservedResourceRegion(const D3D12_RESOURCE_DESC *desc,
        D3D12_RESOURCE_STATES initial_state, const D3D12_CLEAR_VALUE *clear_value, REFIID iid, void **out,
        const Native12CreationLayout *layout)
{
    HRESULT hr = d3d12_runtime_check_reserved_resource(&validation, desc, initial_state, clear_value, out);
    if (FAILED(hr)) return hr;
    if (Native12FeedbackFormat(desc->Format)) return E_INVALIDARG;
    Native12ResourcePlan plan;
    if (FAILED(hr = plan.Reserved(this, desc, initial_state, layout))) return hr;
    Native12Resource *resource = Native12Resource::Allocate(this, plan.sizes.Resource);
    if (!resource) return E_OUTOFMEMORY;
    hr = resource->InitializeReserved(plan, clear_value);
    if (SUCCEEDED(hr)) hr = out ? resource->QueryInterface(iid, out) : S_FALSE;
    resource->Release();
    return hr;
}

/* Named objects live in the session's BaseNamedObjects directory, as kernel32's do. */
static void Native12SharedObjectAttributes(OBJECT_ATTRIBUTES *object, UNICODE_STRING *string,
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

HRESULT STDMETHODCALLTYPE Native12Device::CreateSharedHandle(ID3D12DeviceChild *object,
        const SECURITY_ATTRIBUTES *attributes, DWORD access, const WCHAR *name, HANDLE *out)
{
    if (!object || !out) return E_INVALIDARG;
    ID3D12Resource *resource = NULL;
    ID3D12Fence *fence = NULL;
    ID3D12Heap *heap = NULL;
    D3DKMT_HANDLE km_resource = 0;
    HRESULT hr = E_INVALIDARG;
    if (SUCCEEDED(object->QueryInterface(IID_ID3D12Fence, reinterpret_cast<void **>(&fence))))
    {
        Native12Fence *impl = static_cast<Native12Fence *>(fence);
        if (impl->flags & (D3D12_FENCE_FLAG_SHARED | D3D12_FENCE_FLAG_SHARED_CROSS_ADAPTER))
        {
            km_resource = impl->sync;
            hr = S_OK;
        }
        fence->Release();
    }
    else if (SUCCEEDED(object->QueryInterface(IID_ID3D12Resource, reinterpret_cast<void **>(&resource))))
    {
        Native12Resource *impl = Native12UnwrapResource(resource);
        if (impl->nt_sharing && get_resource_handles)
            hr = get_resource_handles(runtime_device, impl->identity, &km_resource, NULL);
        resource->Release();
    }
    else if (SUCCEEDED(object->QueryInterface(IID_ID3D12Heap, reinterpret_cast<void **>(&heap))))
    {
        Native12Heap *impl = static_cast<Native12Heap *>(heap);
        if ((impl->desc.Flags & D3D12_HEAP_FLAG_SHARED) && get_resource_handles)
            hr = get_resource_handles(runtime_device, impl->identity, &km_resource, NULL);
        heap->Release();
    }
    else
    {
        return E_INVALIDARG;
    }
    if (FAILED(hr)) return hr;
    OBJECT_ATTRIBUTES attributes_nt;
    UNICODE_STRING name_nt;
    Native12SharedObjectAttributes(&attributes_nt, &name_nt, attributes, name);
    HANDLE handle = NULL;
    NTSTATUS status = D3DKMTShareObjects(1, &km_resource, &attributes_nt, access, &handle);
    if (status == STATUS_OBJECT_NAME_COLLISION) return DXGI_ERROR_NAME_ALREADY_EXISTS;
    hr = Native12StatusToHresult(status);
    if (SUCCEEDED(hr)) *out = handle;
    return hr;
}

HRESULT Native12Device::OpenSharedFence(HANDLE handle, REFIID iid, void **out)
{
    D3DGPU_VIRTUAL_ADDRESS gpu_value = 0;
    D3DKMT_HANDLE sync = 0;
    PVOID cpu_value = NULL;
    if (!open_sync_from_nt_handle) return E_NOTIMPL;
    HRESULT hr = open_sync_from_nt_handle(runtime_device, handle, &sync, &cpu_value, &gpu_value);
    if (FAILED(hr)) return E_INVALIDARG;
    Native12Fence *fence = new Native12Fence(this);
    if (!fence)
    {
        D3DDDICB_DESTROYSYNCHRONIZATIONOBJECT destroy = {};
        destroy.hSyncObject = sync;
        kernel_callbacks.pfnDestroySynchronizationObjectCb(runtime_device, &destroy);
        return E_OUTOFMEMORY;
    }
    hr = fence->InitializeOpened(sync, static_cast<const volatile UINT64 *>(cpu_value), gpu_value);
    if (SUCCEEDED(hr)) hr = out ? fence->QueryInterface(iid, out) : S_FALSE;
    fence->Release();
    return hr;
}

static D3D12_RESOURCE_FLAGS Native12OpenedFlags(UINT bind)
{
    UINT flags = 0;
    if (bind & D3D11_BIND_RENDER_TARGET) flags |= D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    if (bind & D3D11_BIND_DEPTH_STENCIL) flags |= D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    if (bind & D3D11_BIND_UNORDERED_ACCESS) flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    if (!(bind & D3D11_BIND_SHADER_RESOURCE) && (bind & D3D11_BIND_DEPTH_STENCIL))
        flags |= D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE;
    if (!(bind & D3D11_BIND_DEPTH_STENCIL)) flags |= D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;
    return static_cast<D3D12_RESOURCE_FLAGS>(flags);
}

static bool Native12DescribeOpenedTexture(const NativeSharedTextureData &data, D3D12_RESOURCE_DESC *desc)
{
    if (data.signature != native_shared_texture_signature || data.version != 1) return false;
    desc->Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc->Width = data.desc.Width;
    desc->Height = data.desc.Height;
    desc->DepthOrArraySize = static_cast<UINT16>(data.desc.ArraySize);
    desc->MipLevels = static_cast<UINT16>(data.desc.MipLevels);
    desc->Format = data.desc.Format;
    desc->SampleDesc = data.desc.SampleDesc;
    desc->Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    desc->Flags = Native12OpenedFlags(data.desc.BindFlags);
    return desc->Width && desc->Height && desc->DepthOrArraySize && desc->MipLevels && desc->SampleDesc.Count;
}

static bool Native12DescribeOpenedResource(const NativeSharedResourceData &data, D3D12_RESOURCE_DESC *desc)
{
    if (data.signature != native_shared_resource_signature || data.version != 1) return false;
    desc->Height = desc->DepthOrArraySize = desc->MipLevels = 1;
    desc->SampleDesc.Count = 1;
    desc->Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    switch (data.dimension)
    {
        case D3D11_RESOURCE_DIMENSION_BUFFER:
            desc->Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc->Width = data.desc.buffer.ByteWidth;
            desc->Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            desc->Flags = Native12OpenedFlags(data.desc.buffer.BindFlags) & ~D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;
            break;
        case D3D11_RESOURCE_DIMENSION_TEXTURE1D:
            desc->Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE1D;
            desc->Width = data.desc.texture1d.Width;
            desc->DepthOrArraySize = static_cast<UINT16>(data.desc.texture1d.ArraySize);
            desc->MipLevels = static_cast<UINT16>(data.desc.texture1d.MipLevels);
            desc->Format = data.desc.texture1d.Format;
            desc->Flags = Native12OpenedFlags(data.desc.texture1d.BindFlags);
            break;
        case D3D11_RESOURCE_DIMENSION_TEXTURE3D:
            desc->Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D;
            desc->Width = data.desc.texture3d.Width;
            desc->Height = data.desc.texture3d.Height;
            desc->DepthOrArraySize = static_cast<UINT16>(data.desc.texture3d.Depth);
            desc->MipLevels = static_cast<UINT16>(data.desc.texture3d.MipLevels);
            desc->Format = data.desc.texture3d.Format;
            desc->Flags = Native12OpenedFlags(data.desc.texture3d.BindFlags);
            break;
        default:
            return false;
    }
    return desc->Width && desc->Height && desc->DepthOrArraySize && desc->MipLevels;
}

HRESULT STDMETHODCALLTYPE Native12Device::OpenSharedHandle(HANDLE handle, REFIID iid, void **out)
{
    if (out) *out = NULL;
    if (!handle) return E_INVALIDARG;
    if (IsEqualGUID(iid, IID_ID3D12Fence) || IsEqualGUID(iid, IID_ID3D12Fence1))
        return OpenSharedFence(handle, iid, out);
    D3DKMT_QUERYRESOURCEINFOFROMNTHANDLE query = {};
    query.hDevice = km_device;
    query.hNtHandle = handle;
    HRESULT hr = Native12StatusToHresult(D3DKMTQueryResourceInfoFromNtHandle(&query));
    if (FAILED(hr)) return OpenSharedFence(handle, iid, out);
    if ((query.PrivateRuntimeDataSize != sizeof(NativeSharedTextureData)
            && query.PrivateRuntimeDataSize != sizeof(NativeProjectedTextureData)
            && query.PrivateRuntimeDataSize != sizeof(NativeSharedResourceData)
            && query.PrivateRuntimeDataSize != sizeof(Native12SharedObjectData)) || !query.NumAllocations
            || query.NumAllocations > ~0u / sizeof(D3DDDI_OPENALLOCATIONINFO2)) return E_INVALIDARG;

    NativeProjectedTextureData projected = {};
    NativeSharedTextureData &data = projected.texture;
    NativeSharedResourceData resource_data = {};
    Native12SharedObjectData object_data = {};
    const bool texture2d = query.PrivateRuntimeDataSize == sizeof(data) || query.PrivateRuntimeDataSize == sizeof(projected);
    const bool object12 = query.PrivateRuntimeDataSize == sizeof(object_data);
    static_assert(sizeof(data) != sizeof(resource_data) && sizeof(data) != sizeof(object_data)
            && sizeof(resource_data) != sizeof(object_data), "Shared runtime data sizes must differ");
    D3DKMT_OPENRESOURCEFROMNTHANDLE open = {};
    open.hDevice = km_device;
    open.hNtHandle = handle;
    open.NumAllocations = query.NumAllocations;
    open.pOpenAllocationInfo2 = static_cast<D3DDDI_OPENALLOCATIONINFO2 *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
            query.NumAllocations * sizeof(*open.pOpenAllocationInfo2)));
    open.PrivateRuntimeDataSize = query.PrivateRuntimeDataSize;
    open.pPrivateRuntimeData = object12 ? static_cast<void *>(&object_data)
            : texture2d ? static_cast<void *>(&projected) : static_cast<void *>(&resource_data);
    open.ResourcePrivateDriverDataSize = query.ResourcePrivateDriverDataSize;
    open.pResourcePrivateDriverData = HeapAlloc(GetProcessHeap(), 0,
            query.ResourcePrivateDriverDataSize ? query.ResourcePrivateDriverDataSize : 1);
    open.TotalPrivateDriverDataBufferSize = query.TotalPrivateDriverDataSize;
    open.pTotalPrivateDriverDataBuffer = HeapAlloc(GetProcessHeap(), 0,
            query.TotalPrivateDriverDataSize ? query.TotalPrivateDriverDataSize : 1);
    D3DDDI_OPENALLOCATIONINFO *allocations = static_cast<D3DDDI_OPENALLOCATIONINFO *>(HeapAlloc(GetProcessHeap(),
            HEAP_ZERO_MEMORY, query.NumAllocations * sizeof(*allocations)));
    Native12Resource *resource = NULL;
    if (!open.pOpenAllocationInfo2 || !open.pResourcePrivateDriverData || !open.pTotalPrivateDriverDataBuffer || !allocations)
        hr = E_OUTOFMEMORY;
    else
        hr = Native12StatusToHresult(D3DKMTOpenResourceFromNtHandle(&open));
    if (SUCCEEDED(hr) && open.hSyncObject)
    {
        D3DKMT_DESTROYSYNCHRONIZATIONOBJECT destroy = {};
        destroy.hSyncObject = open.hSyncObject;
        D3DKMTDestroySynchronizationObject(&destroy);
    }
    if (SUCCEEDED(hr) && open.hKeyedMutex)
    {
        D3DKMT_DESTROYKEYEDMUTEX destroy = {};
        destroy.hKeyedMutex = open.hKeyedMutex;
        D3DKMTDestroyKeyedMutex(&destroy);
    }
    D3D12_RESOURCE_DESC desc = {};
    D3D12_HEAP_PROPERTIES heap_properties = {};
    D3D12_HEAP_FLAGS heap_flags = D3D12_HEAP_FLAG_SHARED;
    Native12Heap *heap = NULL;
    if (SUCCEEDED(hr) && object12)
    {
        if (!Native12ValidSharedObject(object_data)) hr = E_INVALIDARG;
        desc = object_data.resource;
        heap_properties = object_data.heap_properties;
        heap_flags = object_data.heap_flags;
    }
    else if (SUCCEEDED(hr))
    {
        if (!(texture2d ? Native12DescribeOpenedTexture(data, &desc) : Native12DescribeOpenedResource(resource_data, &desc)))
            hr = E_INVALIDARG;
        else desc.Alignment = d3d12_resource_default_alignment(&desc);
        heap_properties.Type = D3D12_HEAP_TYPE_DEFAULT;
        heap_properties.CreationNodeMask = heap_properties.VisibleNodeMask = 1;
    }
    if (SUCCEEDED(hr))
    {
        for (UINT i = 0; i < open.NumAllocations; ++i)
        {
            allocations[i].hAllocation = open.pOpenAllocationInfo2[i].hAllocation;
            allocations[i].pPrivateDriverData = open.pOpenAllocationInfo2[i].pPrivateDriverData;
            allocations[i].PrivateDriverDataSize = open.pOpenAllocationInfo2[i].PrivateDriverDataSize;
        }
        bool adopted = false;
        if (object12 && object_data.type == NATIVE12_SHARED_HEAP)
        {
            hr = Native12Heap::Open(this, object_data, open.hResource, open.NumAllocations, allocations,
                    open.pResourcePrivateDriverData, open.ResourcePrivateDriverDataSize, &adopted, &heap);
            if (SUCCEEDED(hr)) hr = out ? heap->QueryInterface(iid, out) : S_FALSE;
        }
        else
        {
            hr = Native12Resource::Open(this, &desc, &heap_properties, heap_flags, open.hResource, open.NumAllocations,
                    allocations, open.pResourcePrivateDriverData, open.ResourcePrivateDriverDataSize, &adopted, &resource);
            if (SUCCEEDED(hr)) hr = out ? resource->QueryInterface(iid, out) : S_FALSE;
        }
        if (adopted) open.hResource = 0;
    }
    if (heap) heap->Release();
    if (resource) resource->Release();
    if (open.hResource)
    {
        D3DKMT_DESTROYALLOCATION destroy = {};
        destroy.hDevice = km_device;
        destroy.hResource = open.hResource;
        D3DKMTDestroyAllocation(&destroy);
    }
    HeapFree(GetProcessHeap(), 0, allocations);
    HeapFree(GetProcessHeap(), 0, open.pTotalPrivateDriverDataBuffer);
    HeapFree(GetProcessHeap(), 0, open.pResourcePrivateDriverData);
    HeapFree(GetProcessHeap(), 0, open.pOpenAllocationInfo2);
    return hr;
}

HRESULT STDMETHODCALLTYPE Native12Device::OpenSharedHandleByName(const WCHAR *name, DWORD access, HANDLE *out)
{
    OBJECT_ATTRIBUTES attributes_nt;
    UNICODE_STRING name_nt;
    if (!name || !out) return E_INVALIDARG;
    Native12SharedObjectAttributes(&attributes_nt, &name_nt, NULL, name);
    D3DKMT_OPENNTHANDLEFROMNAME open = {};
    open.dwDesiredAccess = access;
    open.pObjAttrib = &attributes_nt;
    NTSTATUS status = D3DKMTOpenNtHandleFromName(&open);
    if (status == STATUS_OBJECT_TYPE_MISMATCH)
    {
        D3DKMT_OPENSYNCOBJECTNTHANDLEFROMNAME sync = {};
        sync.dwDesiredAccess = access;
        sync.pObjAttrib = &attributes_nt;
        status = D3DKMTOpenSyncObjectNtHandleFromName(&sync);
        open.hNtHandle = sync.hNtHandle;
    }
    *out = status >= 0 ? open.hNtHandle : NULL;
    if (status == STATUS_OBJECT_NAME_NOT_FOUND) return E_HANDLE;
    return Native12StatusToHresult(status);
}

HRESULT STDMETHODCALLTYPE Native12Device::MakeResident(UINT, ID3D12Pageable *const *)
{
    return S_OK;
}

HRESULT STDMETHODCALLTYPE Native12Device::Evict(UINT, ID3D12Pageable *const *)
{
    return S_OK;
}

HRESULT Native12QueryHeap::Initialize(const D3D12_QUERY_HEAP_DESC *input)
{
    desc = *input;
    D3D12DDIARG_CREATE_QUERY_HEAP_0001 args = {};
    args.Type = static_cast<D3D12DDI_QUERY_HEAP_TYPE>(desc.Type);
    args.Count = desc.Count;
    args.NodeMask = desc.NodeMask ? desc.NodeMask : 1;
    SIZE_T size = device->functions.pfnCalcPrivateQueryHeapSize(device->driver_device, &args);
    driver.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!driver.pDrvPrivate) return E_OUTOFMEMORY;
    HRESULT hr = device->functions.pfnCreateQueryHeap(device->driver_device, &args, driver);
    if (FAILED(hr))
    {
        WARN("The driver failed to create a query heap of type %u with %u queries, hr %#lx.\n", desc.Type,
                desc.Count, hr);
        return hr;
    }
    driver_created = true;
    return S_OK;
}

Native12QueryHeap::~Native12QueryHeap()
{
    if (driver_created) device->functions.pfnDestroyQueryHeap(device->driver_device, driver);
    if (driver.pDrvPrivate) HeapFree(GetProcessHeap(), 0, driver.pDrvPrivate);
}

HRESULT STDMETHODCALLTYPE Native12QueryHeap::QueryInterface(REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    if (IsEqualGUID(iid, IID_ID3D12QueryHeap) || IsEqualGUID(iid, IID_ID3D12Pageable)
            || IsEqualGUID(iid, IID_ID3D12DeviceChild) || IsEqualGUID(iid, IID_ID3D12Object)
            || IsEqualGUID(iid, IID_IUnknown))
    {
        *out = static_cast<ID3D12QueryHeap *>(this);
        AddRef();
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

HRESULT STDMETHODCALLTYPE Native12Device::CreateQueryHeap(const D3D12_QUERY_HEAP_DESC *desc, REFIID iid,
        void **out)
{
    HRESULT check = d3d12_runtime_check_query_heap(&validation, desc, out);
    if (check != S_OK) return check;
    Native12QueryHeap *heap = new Native12QueryHeap(this);
    if (!heap) return E_OUTOFMEMORY;
    HRESULT hr = heap->Initialize(desc);
    if (SUCCEEDED(hr)) hr = heap->QueryInterface(iid, out);
    heap->Release();
    return hr;
}

BOOL Native12DeveloperModeEnabled(void)
{
    DWORD value = 0, size = sizeof(value);

    return RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AppModelUnlock",
            L"AllowDevelopmentWithoutDevLicense", RRF_RT_REG_DWORD, NULL, &value, &size) == ERROR_SUCCESS && value;
}

HRESULT STDMETHODCALLTYPE Native12Device::SetStablePowerState(BOOL enable)
{
    D3DKMT_SETSTABLEPOWERSTATE stable = {};

    /* FIXME: Windows 11 keeps refusing a process it refused once developer mode is turned on; this reads it on every call */
    if (!Native12DeveloperModeEnabled())
    {
        InterlockedCompareExchange(reinterpret_cast<LONG *>(&removed_reason), DXGI_ERROR_INVALID_CALL, S_OK);
        return E_FAIL;
    }
    stable.hAdapter = km_adapter;
    stable.Enabled = enable;
    return Native12StatusToHresult(D3DKMTSetStablePowerState(&stable));
}

static_assert(sizeof(D3D12DDI_INDIRECT_ARGUMENT_DESC) == sizeof(D3D12_INDIRECT_ARGUMENT_DESC),
        "indirect argument layout");

HRESULT Native12CommandSignature::Initialize(const D3D12_COMMAND_SIGNATURE_DESC *input,
        ID3D12RootSignature *signature)
{
    for (UINT i = 0; i < input->NumArgumentDescs; ++i)
    {
        D3D12_INDIRECT_ARGUMENT_TYPE type = input->pArgumentDescs[i].Type;
        if ((type == D3D12_INDIRECT_ARGUMENT_TYPE_DRAW || type == D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED
                || type == D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH || type == D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_MESH
                || type == D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_RAYS)
                && i != input->NumArgumentDescs - 1)
            return E_INVALIDARG;
    }
    SIZE_T bytes = input->NumArgumentDescs * sizeof(*arguments);
    arguments = static_cast<D3D12_INDIRECT_ARGUMENT_DESC *>(HeapAlloc(GetProcessHeap(), 0, bytes));
    if (!arguments) return E_OUTOFMEMORY;
    memcpy(arguments, input->pArgumentDescs, bytes);
    desc = *input;
    desc.pArgumentDescs = arguments;
    D3D12DDIARG_CREATE_COMMAND_SIGNATURE_0001 args = {};
    args.ByteStride = input->ByteStride;
    args.NumArgumentDescs = input->NumArgumentDescs;
    args.pArgumentDescs = reinterpret_cast<const D3D12DDI_INDIRECT_ARGUMENT_DESC *>(input->pArgumentDescs);
    args.NodeMask = input->NodeMask ? input->NodeMask : 1;
    if (signature)
    {
        root_signature = static_cast<Native12RootSignature *>(signature);
        root_signature->AddRef();
        args.hRootSignature = root_signature->driver;
    }
    SIZE_T size = device->functions.pfnCalcPrivateCommandSignatureSize(device->driver_device, &args);
    driver.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!driver.pDrvPrivate) return E_OUTOFMEMORY;
    HRESULT hr = device->functions.pfnCreateCommandSignature(device->driver_device, &args, driver);
    if (FAILED(hr))
    {
        WARN("The driver failed to create a command signature with %u arguments, hr %#lx.\n",
                input->NumArgumentDescs, hr);
        return hr;
    }
    driver_created = true;
    return S_OK;
}

Native12CommandSignature::~Native12CommandSignature()
{
    if (driver_created) device->functions.pfnDestroyCommandSignature(device->driver_device, driver);
    if (driver.pDrvPrivate) HeapFree(GetProcessHeap(), 0, driver.pDrvPrivate);
    if (root_signature) root_signature->Release();
    if (arguments) HeapFree(GetProcessHeap(), 0, arguments);
}

HRESULT STDMETHODCALLTYPE Native12CommandSignature::QueryInterface(REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    if (IsEqualGUID(iid, IID_ID3D12CommandSignature) || IsEqualGUID(iid, IID_ID3D12Pageable)
            || IsEqualGUID(iid, IID_ID3D12DeviceChild) || IsEqualGUID(iid, IID_ID3D12Object)
            || IsEqualGUID(iid, IID_IUnknown))
    {
        *out = static_cast<ID3D12CommandSignature *>(this);
        AddRef();
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static const struct d3d12_runtime_root_signature *Native12RuntimeRoot(const Native12RootSignature *root,
        struct d3d12_runtime_root_signature *storage)
{
    if (!root) return NULL;
    storage->parameter_count = root->parameter_count;
    for (UINT i = 0; i < root->parameter_count; ++i)
    {
        storage->parameter_types[i] = root->parameter_types[i];
        storage->parameter_constants[i] = root->parameter_constants[i];
    }
    return storage;
}

HRESULT STDMETHODCALLTYPE Native12Device::CreateCommandSignature(const D3D12_COMMAND_SIGNATURE_DESC *desc,
        ID3D12RootSignature *root_signature, REFIID iid, void **out)
{
    struct d3d12_runtime_root_signature root;
    HRESULT check = d3d12_runtime_check_command_signature(&validation, desc,
            Native12RuntimeRoot(static_cast<Native12RootSignature *>(root_signature), &root), out);
    if (check != S_OK) return check;
    Native12CommandSignature *signature = new Native12CommandSignature(this);
    if (!signature) return E_OUTOFMEMORY;
    HRESULT hr = signature->Initialize(desc, root_signature);
    if (SUCCEEDED(hr)) hr = signature->QueryInterface(iid, out);
    signature->Release();
    return hr;
}

static void Native12TileShape(const D3D12_RESOURCE_DESC *desc, D3D12_TILE_SHAPE *shape)
{
    struct d3d12_format_info format = {};
    shape->WidthInTexels = D3D12_TILED_RESOURCE_TILE_SIZE_IN_BYTES;
    shape->HeightInTexels = 1;
    shape->DepthInTexels = 1;
    if (desc->Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) return;
    d3d12_format_get_info(desc->Format, &format);
    UINT block_bits = format.block_bytes * 8;
    if (desc->Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D)
    {
        if (format.block_width == 4)
        {
            shape->WidthInTexels = format.block_bytes == 8 ? 128 : 64;
            shape->HeightInTexels = 64;
            shape->DepthInTexels = 16;
            return;
        }
        switch (block_bits)
        {
            case 8: shape->WidthInTexels = 64; shape->HeightInTexels = 32; shape->DepthInTexels = 32; break;
            case 16: shape->WidthInTexels = 32; shape->HeightInTexels = 32; shape->DepthInTexels = 32; break;
            case 32: shape->WidthInTexels = 32; shape->HeightInTexels = 32; shape->DepthInTexels = 16; break;
            case 64: shape->WidthInTexels = 32; shape->HeightInTexels = 16; shape->DepthInTexels = 16; break;
            default: shape->WidthInTexels = 16; shape->HeightInTexels = 16; shape->DepthInTexels = 16; break;
        }
        return;
    }
    UINT width = 64, height = 64;
    if (format.block_width == 4)
    {
        width = format.block_bytes == 8 ? 512 : 256;
        height = 256;
    }
    else
    {
        switch (block_bits)
        {
            case 8: width = 256; height = 256; break;
            case 16: width = 256; height = 128; break;
            case 32: width = 128; height = 128; break;
            case 64: width = 128; height = 64; break;
            default: width = 64; height = 64; break;
        }
    }
    switch (desc->SampleDesc.Count)
    {
        case 2: width /= 2; break;
        case 4: width /= 2; height /= 2; break;
        case 8: width /= 4; height /= 2; break;
        case 16: width /= 4; height /= 4; break;
        default: break;
    }
    shape->WidthInTexels = width;
    shape->HeightInTexels = height;
}

void STDMETHODCALLTYPE Native12Device::GetResourceTiling(ID3D12Resource *resource, UINT *total_tiles,
        D3D12_PACKED_MIP_INFO *packed, D3D12_TILE_SHAPE *shape, UINT *tiling_count, UINT first_tiling,
        D3D12_SUBRESOURCE_TILING *tilings)
{
    if (!resource) return;
    Native12Resource *target = Native12UnwrapResource(resource);
    const D3D12_RESOURCE_DESC &desc = target->desc;
    D3D12_TILE_SHAPE standard = {};
    Native12TileShape(&desc, &standard);
    if (shape) *shape = standard;

    UINT packed_mips = 0, packed_tiles = 0;
    if (desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER)
        functions.pfnGetMipPacking(driver_device, target->driver, &packed_mips, &packed_tiles);
    UINT layers = desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? 1 : desc.DepthOrArraySize;
    UINT standard_mips = desc.MipLevels > packed_mips ? desc.MipLevels - packed_mips : 0;
    UINT requested = tiling_count ? *tiling_count : 0;
    UINT written = 0, tile = 0;

    for (UINT layer = 0; layer < layers; ++layer)
    {
        for (UINT mip = 0; mip < desc.MipLevels; ++mip)
        {
            UINT subresource = layer * desc.MipLevels + mip;
            D3D12_SUBRESOURCE_TILING tiling = {};
            if (desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER)
            {
                tiling.WidthInTiles = static_cast<UINT>((desc.Width + standard.WidthInTexels - 1)
                        / standard.WidthInTexels);
                tiling.HeightInTiles = 1;
                tiling.DepthInTiles = 1;
                tiling.StartTileIndexInOverallResource = tile;
                tile += tiling.WidthInTiles;
            }
            else if (mip < standard_mips)
            {
                UINT width = max(1u, static_cast<UINT>(desc.Width >> mip));
                UINT height = max(1u, desc.Height >> mip);
                UINT depth = desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D
                        ? max(1u, static_cast<UINT>(desc.DepthOrArraySize) >> mip) : 1;
                tiling.WidthInTiles = (width + standard.WidthInTexels - 1) / standard.WidthInTexels;
                tiling.HeightInTiles = static_cast<UINT16>((height + standard.HeightInTexels - 1)
                        / standard.HeightInTexels);
                tiling.DepthInTiles = static_cast<UINT16>((depth + standard.DepthInTexels - 1)
                        / standard.DepthInTexels);
                tiling.StartTileIndexInOverallResource = tile;
                tile += tiling.WidthInTiles * tiling.HeightInTiles * tiling.DepthInTiles;
            }
            else tiling.StartTileIndexInOverallResource = D3D12_PACKED_TILE;
            if (tilings && subresource >= first_tiling && written < requested) tilings[written++] = tiling;
        }
        if (packed_mips)
        {
            if (!layer && packed)
            {
                packed->NumStandardMips = static_cast<UINT8>(standard_mips);
                packed->NumPackedMips = static_cast<UINT8>(packed_mips);
                packed->NumTilesForPackedMips = packed_tiles;
                packed->StartTileIndexInOverallResource = tile;
            }
            tile += packed_tiles;
        }
    }
    if (!packed_mips && packed)
    {
        packed->NumStandardMips = static_cast<UINT8>(desc.MipLevels);
        packed->NumPackedMips = 0;
        packed->NumTilesForPackedMips = 0;
        packed->StartTileIndexInOverallResource = 0;
    }
    if (total_tiles) *total_tiles = tile;
    if (tiling_count) *tiling_count = written;
}
