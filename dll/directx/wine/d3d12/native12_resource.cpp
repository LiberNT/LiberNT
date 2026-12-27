/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Direct3D 12 resources, descriptor heaps and views
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "native12.h"
#include "native12_device.h"
#include "native12_objects.h"

WINE_DEFAULT_DEBUG_CHANNEL(d3d12);

static bool Native12IntegerFormat(DXGI_FORMAT format)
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

void Native12FormatSupport(DXGI_FORMAT format, UINT ddi_support, UINT *support1, UINT *support2)
{
    UINT first = 0, second = 0;
    struct d3d12_format_info info = {};
    d3d12_format_get_info(format, &info);
    bool integer = Native12IntegerFormat(format);
    bool depth = d3d12_format_is_depth(format);
    bool block_compressed = info.block_width == 4 && info.block_height == 4;
    bool unsupported = !!(ddi_support & D3D10_DDI_FORMAT_SUPPORT_NOT_SUPPORTED);

    if (!unsupported)
    {
        if ((ddi_support & D3D10_DDI_FORMAT_SUPPORT_SHADER_SAMPLE) && !integer)
            first |= D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE;
        if (ddi_support & D3D10_DDI_FORMAT_SUPPORT_RENDERTARGET) first |= D3D12_FORMAT_SUPPORT1_RENDER_TARGET;
        if ((ddi_support & D3D10_DDI_FORMAT_SUPPORT_BLENDABLE) && !integer) first |= D3D12_FORMAT_SUPPORT1_BLENDABLE;
        if (ddi_support & D3D10_DDI_FORMAT_SUPPORT_MULTISAMPLE_RENDERTARGET)
            first |= D3D12_FORMAT_SUPPORT1_MULTISAMPLE_RENDERTARGET | D3D12_FORMAT_SUPPORT1_MULTISAMPLE_RESOLVE;
        if (ddi_support & D3D10_DDI_FORMAT_SUPPORT_MULTISAMPLE_LOAD) first |= D3D12_FORMAT_SUPPORT1_MULTISAMPLE_LOAD;
        if (ddi_support & D3D11_1DDI_FORMAT_SUPPORT_SHADER_GATHER) first |= D3D12_FORMAT_SUPPORT1_SHADER_GATHER;
        if (ddi_support & D3D11_1DDI_FORMAT_SUPPORT_VERTEX_BUFFER) first |= D3D12_FORMAT_SUPPORT1_IA_VERTEX_BUFFER;
        if (ddi_support & D3D11_1DDI_FORMAT_SUPPORT_BUFFER)
            first |= D3D12_FORMAT_SUPPORT1_BUFFER | D3D12_FORMAT_SUPPORT1_SHADER_LOAD;
        if (ddi_support & D3D11_1DDI_FORMAT_SUPPORT_DECODER_OUTPUT) first |= D3D12_FORMAT_SUPPORT1_DECODER_OUTPUT;
        if (ddi_support & D3D11_1DDI_FORMAT_SUPPORT_VIDEO_PROCESSOR_OUTPUT)
            first |= D3D12_FORMAT_SUPPORT1_VIDEO_PROCESSOR_OUTPUT;
        if (ddi_support & D3D11_1DDI_FORMAT_SUPPORT_VIDEO_PROCESSOR_INPUT)
            first |= D3D12_FORMAT_SUPPORT1_VIDEO_PROCESSOR_INPUT;
        if (ddi_support & D3D11_1DDI_FORMAT_SUPPORT_VIDEO_ENCODER) first |= D3D12_FORMAT_SUPPORT1_VIDEO_ENCODER;
        if (ddi_support & D3D11_1DDI_FORMAT_SUPPORT_CAPTURE) first |= D3D12_RUNTIME_FORMAT_CAPTURE;
        /* A driver's typed UAV beyond the format list needs writes; reads alone imply it only where the list allows it. */
        if ((ddi_support & D3D11_1DDI_FORMAT_SUPPORT_UAV_WRITES) || ((ddi_support & D3DWDDM2_0DDI_FORMAT_SUPPORT_UAV_READS)
                && d3d12_runtime_format_allows(format, D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW)))
        {
            first |= D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW;
            second |= D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE;
            if (ddi_support & D3DWDDM2_0DDI_FORMAT_SUPPORT_UAV_READS) second |= D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD;
        }

        if (ddi_support & (D3D10_DDI_FORMAT_SUPPORT_SHADER_SAMPLE | D3D10_DDI_FORMAT_SUPPORT_RENDERTARGET
                | D3D10_DDI_FORMAT_SUPPORT_BLENDABLE))
        {
            first |= D3D12_FORMAT_SUPPORT1_TEXTURE1D | D3D12_FORMAT_SUPPORT1_TEXTURE2D
                    | D3D12_FORMAT_SUPPORT1_TEXTURECUBE | D3D12_FORMAT_SUPPORT1_MIP
                    | D3D12_FORMAT_SUPPORT1_SHADER_LOAD;
            if (block_compressed) first &= ~D3D12_FORMAT_SUPPORT1_TEXTURE1D;
            else if (!depth) first |= D3D12_FORMAT_SUPPORT1_TEXTURE3D;
        }
        if (depth)
            first |= D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL | D3D12_FORMAT_SUPPORT1_TEXTURE2D
                    | D3D12_FORMAT_SUPPORT1_MIP;
        if ((format == DXGI_FORMAT_R32_UINT || format == DXGI_FORMAT_R32_SINT)
                && (second & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE))
            second |= D3D12_FORMAT_SUPPORT2_UAV_ATOMIC_ADD | D3D12_FORMAT_SUPPORT2_UAV_ATOMIC_BITWISE_OPS
                    | D3D12_FORMAT_SUPPORT2_UAV_ATOMIC_COMPARE_STORE_OR_COMPARE_EXCHANGE
                    | D3D12_FORMAT_SUPPORT2_UAV_ATOMIC_EXCHANGE | D3D12_FORMAT_SUPPORT2_UAV_ATOMIC_SIGNED_MIN_OR_MAX
                    | D3D12_FORMAT_SUPPORT2_UAV_ATOMIC_UNSIGNED_MIN_OR_MAX;
    }
    *support1 = first;
    *support2 = second;
}

static D3D12DDI_RESOURCE_FLAGS_0003 Native12ResourceFlags(UINT ddi_build, const D3D12_RESOURCE_DESC *desc,
        D3D12_RESOURCE_STATES state)
{
    UINT flags = D3D12DDI_RESOURCE_FLAG_0003_NONE;
    if (desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) flags |= D3D12DDI_RESOURCE_FLAG_0003_RENDER_TARGET;
    if (desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) flags |= D3D12DDI_RESOURCE_FLAG_0003_DEPTH_STENCIL;
    if (desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS)
        flags |= D3D12DDI_RESOURCE_FLAG_0022_UNORDERED_ACCESS;
    if (!(desc->Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))
        flags |= D3D12DDI_RESOURCE_FLAG_0003_SHADER_RESOURCE;
    if (desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_CROSS_ADAPTER) flags |= D3D12DDI_RESOURCE_FLAG_0003_CROSS_ADAPTER;
    if (desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS)
        flags |= D3D12DDI_RESOURCE_FLAG_0003_SIMULTANEOUS_ACCESS;
    if (desc->Flags & D3D12_RESOURCE_FLAG_VIDEO_DECODE_REFERENCE_ONLY)
        flags |= D3D12DDI_RESOURCE_FLAG_0020_VIDEO_DECODE_REFERENCE_ONLY;
    if (desc->Flags & D3D12_RESOURCE_FLAG_VIDEO_ENCODE_REFERENCE_ONLY)
        flags |= D3D12DDI_RESOURCE_FLAG_0080_VIDEO_ENCODE_REFERENCE_ONLY;
    if (ddi_build >= D3D12DDI_BUILD_VERSION_0088 && (state == D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE
            || (desc->Flags & D3D12_RESOURCE_FLAG_RAYTRACING_ACCELERATION_STRUCTURE)))
        flags |= D3D12DDI_RESOURCE_FLAG_0088_RAYTRACING_ACCELERATION_STRUCTURE;
    return static_cast<D3D12DDI_RESOURCE_FLAGS_0003>(flags);
}

static D3D12DDI_BARRIER_LAYOUT Native12InitialLayout(const D3D12_RESOURCE_DESC *desc, D3D12_RESOURCE_STATES state)
{
    if (desc->Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) return D3D12DDI_BARRIER_LAYOUT_UNDEFINED;
    switch (state)
    {
        case D3D12_RESOURCE_STATE_COMMON: return D3D12DDI_BARRIER_LAYOUT_COMMON;
        case D3D12_RESOURCE_STATE_RENDER_TARGET: return D3D12DDI_BARRIER_LAYOUT_RENDER_TARGET;
        case D3D12_RESOURCE_STATE_UNORDERED_ACCESS: return D3D12DDI_BARRIER_LAYOUT_UNORDERED_ACCESS;
        case D3D12_RESOURCE_STATE_DEPTH_WRITE: return D3D12DDI_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE;
        case D3D12_RESOURCE_STATE_DEPTH_READ: return D3D12DDI_BARRIER_LAYOUT_DEPTH_STENCIL_READ;
        case D3D12_RESOURCE_STATE_COPY_DEST: return D3D12DDI_BARRIER_LAYOUT_LEGACY_COPY_DEST;
        case D3D12_RESOURCE_STATE_COPY_SOURCE: return D3D12DDI_BARRIER_LAYOUT_LEGACY_COPY_SOURCE;
        case D3D12_RESOURCE_STATE_RESOLVE_DEST: return D3D12DDI_BARRIER_LAYOUT_RESOLVE_DEST;
        case D3D12_RESOURCE_STATE_RESOLVE_SOURCE: return D3D12DDI_BARRIER_LAYOUT_RESOLVE_SOURCE;
        case D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE: return D3D12DDI_BARRIER_LAYOUT_LEGACY_PIXEL_SHADER_RESOURCE;
        default:
            if (state & (D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE))
                return (state & D3D12_RESOURCE_STATE_COPY_SOURCE)
                        ? D3D12DDI_BARRIER_LAYOUT_LEGACY_DIRECT_QUEUE_GENERIC_READ_COMPUTE_QUEUE_ACCESSIBLE
                        : D3D12DDI_BARRIER_LAYOUT_LEGACY_SHADER_RESOURCE;
            return D3D12DDI_BARRIER_LAYOUT_COMMON;
    }
}

static void Native12HeapPlacement(Native12Device *device, const D3D12_HEAP_PROPERTIES *properties,
        D3D12DDIARG_CREATEHEAP_0001 *heap)
{
    switch (properties->Type)
    {
        case D3D12_HEAP_TYPE_UPLOAD:
            heap->MemoryPool = D3D12DDI_MEMORY_POOL_L0;
            heap->CPUPageProperty = D3D12DDI_CPU_PAGE_PROPERTY_WRITE_COMBINE;
            break;
        case D3D12_HEAP_TYPE_READBACK:
            heap->MemoryPool = D3D12DDI_MEMORY_POOL_L0;
            heap->CPUPageProperty = D3D12DDI_CPU_PAGE_PROPERTY_WRITE_BACK;
            break;
        case D3D12_HEAP_TYPE_GPU_UPLOAD:
            heap->MemoryPool = device->memory.UMA ? D3D12DDI_MEMORY_POOL_L0 : D3D12DDI_MEMORY_POOL_L1;
            heap->CPUPageProperty = device->memory.CacheCoherent ? D3D12DDI_CPU_PAGE_PROPERTY_WRITE_BACK
                    : D3D12DDI_CPU_PAGE_PROPERTY_WRITE_COMBINE;
            break;
        case D3D12_HEAP_TYPE_CUSTOM:
            heap->MemoryPool = properties->MemoryPoolPreference == D3D12_MEMORY_POOL_L1
                    ? D3D12DDI_MEMORY_POOL_L1 : D3D12DDI_MEMORY_POOL_L0;
            heap->CPUPageProperty = properties->CPUPageProperty == D3D12_CPU_PAGE_PROPERTY_WRITE_COMBINE
                    ? D3D12DDI_CPU_PAGE_PROPERTY_WRITE_COMBINE
                    : properties->CPUPageProperty == D3D12_CPU_PAGE_PROPERTY_WRITE_BACK
                    ? D3D12DDI_CPU_PAGE_PROPERTY_WRITE_BACK : D3D12DDI_CPU_PAGE_PROPERTY_NOT_AVAILABLE;
            break;
        default:
            heap->MemoryPool = device->memory.UMA ? D3D12DDI_MEMORY_POOL_L0 : D3D12DDI_MEMORY_POOL_L1;
            heap->CPUPageProperty = D3D12DDI_CPU_PAGE_PROPERTY_NOT_AVAILABLE;
            break;
    }
    heap->CreationNodeMask = properties->CreationNodeMask ? properties->CreationNodeMask : 1;
    heap->VisibleNodeMask = properties->VisibleNodeMask ? properties->VisibleNodeMask : 1;
}

HRESULT Native12Device::QueryPlacedResourceSupport(D3D12_FEATURE_DATA_PLACED_RESOURCE_SUPPORT_INFO *caps)
{
    D3D12DDI_FEATURE_DATA_PLACED_RESOURCE_SUPPORT_INFO_106 placed = {};
    D3D12DDIARG_CREATEHEAP_0001 heap = {};
    HRESULT hr;

    Native12HeapPlacement(this, &caps->DestHeapProperties, &heap);
    placed.Format = caps->Format;
    placed.ResourceType = static_cast<D3D12DDI_RESOURCE_TYPE>(caps->Dimension);
    placed.MemoryPool = heap.MemoryPool;
    placed.CPUPageProperty = heap.CPUPageProperty;
    placed.CreationNodeMask = heap.CreationNodeMask;
    placed.VisibleNodeMask = heap.VisibleNodeMask;
    hr = QueryFeature106(D3D12DDI_FEATURE_PLACED_RESOURCE_SUPPORT_INFO_106, &placed, sizeof(placed), &placed.Supported);
    if (SUCCEEDED(hr))
        caps->Supported = placed.Supported;
    return hr;
}

static void Native12ResourceArguments(UINT ddi_build, const D3D12_RESOURCE_DESC *desc,
        D3D12_RESOURCE_STATES initial_state, D3D12DDIARG_CREATERESOURCE_0109 *args)
{
    if (desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS) initial_state = D3D12_RESOURCE_STATE_COMMON;
    ZeroMemory(args, sizeof(*args));
    args->ResourceType = static_cast<D3D12DDI_RESOURCE_TYPE>(desc->Dimension);
    args->Width = desc->Width;
    args->Height = desc->Height;
    args->DepthOrArraySize = desc->DepthOrArraySize;
    args->MipLevels = d3d12_resource_mip_levels(desc);
    args->Format = desc->Format;
    args->SampleDesc = desc->SampleDesc;
    args->Layout = static_cast<D3D12DDI_TEXTURE_LAYOUT>(desc->Layout);
    args->Flags = Native12ResourceFlags(ddi_build, desc, initial_state);
    args->InitialBarrierLayout = Native12InitialSlot(ddi_build, Native12InitialLayout(desc, initial_state),
            desc->Dimension, initial_state);
}

static void Native12AskAllocation(Native12Device *device, const D3D12_RESOURCE_DESC *desc,
        const D3D12DDIARG_CREATERESOURCE_0109 *args, bool deterministic, D3D12DDI_RESOURCE_ALLOCATION_INFO_0022 *info,
        D3D12_HEAP_FLAGS heap = D3D12_HEAP_FLAG_NONE)
{
    const bool buffer = desc->Dimension == D3D12_RESOURCE_DIMENSION_BUFFER;
    UINT flags = D3D12DDI_RESOURCE_OPTIMIZATION_FLAG_NONE;

    if (buffer || !(desc->Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))
        flags |= D3D12DDI_RESOURCE_OPTIMIZATION_FLAG_SHADER_RESOURCE;
    if (buffer || (desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))
        flags |= D3D12DDI_RESOURCE_OPTIMIZATION_FLAG_UNORDERED_ACCESS;
    if (buffer || deterministic) flags |= D3D12DDI_RESOURCE_OPTIMIZATION_FLAG_DETERMINISTIC;
    ZeroMemory(info, sizeof(*info));
    device->functions.pfnCheckResourceAllocationInfo(device->driver_device, args,
            Native12Optimization(flags, heap), static_cast<UINT32>(desc->Alignment), 1, info);
}

static void Native12ApplyCreationLayout(const Native12CreationLayout *layout, D3D12DDIARG_CREATERESOURCE_0109 *args)
{
    if (!layout) return;
    args->InitialBarrierLayout = static_cast<D3D12DDI_BARRIER_LAYOUT>(layout->layout);
    args->NumCastableFormats = layout->castable_format_count;
    args->pCastableFormats = layout->castable_formats;
}

UINT Native12Resource::SubresourceCount() const
{
    struct d3d12_format_info format = {};
    if (desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) return 1;
    d3d12_format_get_info(desc.Format, &format);
    UINT layers = desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? 1 : desc.DepthOrArraySize;
    return desc.MipLevels * layers * (format.planes ? format.planes : 1);
}

static bool Native12NamedShareFormat(DXGI_FORMAT format)
{
    switch (format)
    {
        case DXGI_FORMAT_R16G16B16A16_FLOAT:
        case DXGI_FORMAT_R10G10B10A2_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8A8_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8X8_UNORM:
        case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
        case DXGI_FORMAT_R16_UNORM:
        case DXGI_FORMAT_R8_UNORM:
            return true;
        default:
            return false;
    }
}

static bool Native12SimultaneousShareFormat(DXGI_FORMAT format)
{
    if (Native12NamedShareFormat(format) || format == DXGI_FORMAT_R11G11B10_FLOAT) return true;
    return (format >= DXGI_FORMAT_R16G16B16A16_TYPELESS && format <= DXGI_FORMAT_R16G16B16A16_SINT)
            || (format >= DXGI_FORMAT_R10G10B10A2_TYPELESS && format <= DXGI_FORMAT_R10G10B10A2_UINT)
            || (format >= DXGI_FORMAT_R8G8B8A8_TYPELESS && format <= DXGI_FORMAT_R32_SINT)
            || (format >= DXGI_FORMAT_R8G8_TYPELESS && format <= DXGI_FORMAT_R8_SINT)
            || (format >= DXGI_FORMAT_B8G8R8A8_TYPELESS && format <= DXGI_FORMAT_B8G8R8X8_UNORM_SRGB)
            || (format >= DXGI_FORMAT_AYUV && format <= DXGI_FORMAT_Y216);
}

/* Direct3D 11 opens the single-level render targets of the formats it can share. */
static bool Native12OpenableByD3D11(const D3D12_RESOURCE_DESC *desc)
{
    const UINT flags = desc->Flags, target = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    const UINT refused = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL | D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE
            | D3D12_RESOURCE_FLAG_ALLOW_CROSS_ADAPTER;

    if (desc->Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc->MipLevels != 1 || desc->SampleDesc.Count != 1)
        return false;
    if ((flags & (refused | target | D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS)
            & ~static_cast<UINT>(D3D12_RESOURCE_FLAG_ALLOW_CROSS_ADAPTER)) == target
            && Native12NamedShareFormat(desc->Format))
        return true;
    return (flags & target) && (flags & D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS) && !(flags & refused)
            && !desc->SampleDesc.Quality && Native12SimultaneousShareFormat(desc->Format);
}

C_ASSERT(sizeof(Native12Resource) <= Native12Resource::driver_part_offset);
C_ASSERT(Native12Resource::driver_part_offset % MEMORY_ALLOCATION_ALIGNMENT == 0);

Native12Resource::Native12Resource(Native12Device *owner) : Native12Child(owner)
{
    driver.pDrvPrivate = reinterpret_cast<BYTE *>(this) + driver_part_offset;
}

Native12Resource *Native12Resource::Allocate(Native12Device *device, SIZE_T driver_size)
{
    const Native12DriverPart part = { driver_part_offset, driver_size };
    return new (part) Native12Resource(device);
}

void Native12ResourcePlan::Describe(const D3D12_RESOURCE_DESC *input)
{
    desc = *input;
    desc.MipLevels = d3d12_resource_mip_levels(input);
    if (!desc.SampleDesc.Count) desc.SampleDesc.Count = 1;
    if (!desc.Alignment) desc.Alignment = d3d12_resource_default_alignment(&desc);
}

HRESULT Native12ResourcePlan::Committed(Native12Device *device, const D3D12_HEAP_PROPERTIES *properties,
        D3D12_HEAP_FLAGS flags, const D3D12_RESOURCE_DESC *input, D3D12_RESOURCE_STATES initial_state,
        const D3D12_MIP_REGION *mip_region, const Native12CreationLayout *layout, bool flip)
{
    Describe(input);
    heap_properties = *properties;
    if (!heap_properties.CreationNodeMask) heap_properties.CreationNodeMask = 1;
    if (!heap_properties.VisibleNodeMask) heap_properties.VisibleNodeMask = 1;
    heap_flags = flags;
    if (desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) heap_flags |= D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    else if (desc.Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL))
        heap_flags |= D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES;
    else heap_flags |= D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;

    Native12ResourceArguments(device->ddi_build, &desc, initial_state, &resource_args);
    Native12ApplyCreationLayout(layout, &resource_args);
    if (mip_region)
        memcpy(&resource_args.SamplerFeedbackMipRegion, mip_region, sizeof(resource_args.SamplerFeedbackMipRegion));

    D3D12DDI_RESOURCE_ALLOCATION_INFO_0022 allocation;
    Native12AskAllocation(device, &desc, &resource_args, false, &allocation, flip ? flags : D3D12_HEAP_FLAG_NONE);
    if (!allocation.ResourceDataSize || allocation.ResourceDataSize == ~(UINT64)0)
    {
        WARN("The driver rejected a %u x %u resource of format %#x.\n", static_cast<UINT>(desc.Width),
                desc.Height, desc.Format);
        return E_INVALIDARG;
    }
    resource_args.Layout = allocation.Layout;
    TRACE("data %#I64x/%#x, header %#I64x/%#x, additional %#I64x/%#x, layout %#x.\n",
            allocation.ResourceDataSize, allocation.ResourceDataAlignment, allocation.AdditionalDataHeaderSize,
            allocation.AdditionalDataHeaderAlignment, allocation.AdditionalDataSize,
            allocation.AdditionalDataAlignment, allocation.Layout);

    heap_args.ByteSize = allocation.ResourceDataSize;
    heap_args.Alignment = allocation.ResourceDataAlignment;
    if (allocation.AdditionalDataHeaderSize)
    {
        UINT64 alignment = allocation.AdditionalDataHeaderAlignment ? allocation.AdditionalDataHeaderAlignment : 1;
        heap_args.ByteSize = ((heap_args.ByteSize + alignment - 1) & ~(alignment - 1))
                + allocation.AdditionalDataHeaderSize;
        if (alignment > heap_args.Alignment) heap_args.Alignment = alignment;
    }
    if (allocation.AdditionalDataSize)
    {
        UINT64 alignment = allocation.AdditionalDataAlignment ? allocation.AdditionalDataAlignment : 1;
        heap_args.ByteSize = ((heap_args.ByteSize + alignment - 1) & ~(alignment - 1))
                + allocation.AdditionalDataSize;
        if (alignment > heap_args.Alignment) heap_args.Alignment = alignment;
    }
    Native12HeapPlacement(device, properties, &heap_args);
    if (desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) heap_args.Flags = D3D12DDI_HEAP_FLAG_BUFFERS;
    else if (desc.Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL))
        heap_args.Flags = D3D12DDI_HEAP_FLAG_RT_DS_TEXTURES;
    else heap_args.Flags = D3D12DDI_HEAP_FLAG_NON_RT_DS_TEXTURES;

    if (flip) heap_args.Flags = Native12HeapFlags(heap_args.Flags, flags);

    if (heap_args.Alignment)
        heap_args.ByteSize = (heap_args.ByteSize + heap_args.Alignment - 1) & ~(heap_args.Alignment - 1);

    D3D12DDI_HPROTECTEDRESOURCESESSION_0030 session = {};
    sizes = device->functions.pfnCalcPrivateHeapAndResourceSizes(
            device->driver_device, &heap_args, &resource_args, session);
    return S_OK;
}

HRESULT Native12Resource::Initialize(const Native12ResourcePlan &plan, const D3D12_CLEAR_VALUE *clear_value, D3DKMT_HANDLE *display)
{
    desc = plan.desc;
    heap_properties = plan.heap_properties;
    heap_flags = plan.heap_flags;
    castable = plan.resource_args.NumCastableFormats != 0;
    identity = reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(InterlockedIncrement64(&device->resource_sequence)));
    driver_heap.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, plan.sizes.Heap ? plan.sizes.Heap : 1);
    if (!driver_heap.pDrvPrivate) return E_OUTOFMEMORY;

    D3D12DDI_HPROTECTEDRESOURCESESSION_0030 session = {};
    D3D12DDI_CLEAR_VALUES clear = {};
    if (clear_value)
    {
        clear.Format = clear_value->Format;
        if (desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)
        {
            clear.DepthStencil.Depth = clear_value->DepthStencil.Depth;
            clear.DepthStencil.Stencil = clear_value->DepthStencil.Stencil;
        }
        else memcpy(clear.Color, clear_value->Color, sizeof(clear.Color));
    }
    D3D12DDI_HRTRESOURCE runtime = {};
    runtime.handle = identity;
    Native12SharedObjectData nt_data = {};
    if (!shared_data && (heap_flags & D3D12_HEAP_FLAG_SHARED))
    {
        nt_data.signature = native12_shared_object_signature;
        nt_data.version = 1;
        nt_data.type = NATIVE12_SHARED_RESOURCE;
        nt_data.d3d11_openable = Native12OpenableByD3D11(&desc);
        nt_data.heap_properties = heap_properties;
        nt_data.heap_flags = heap_flags;
        nt_data.resource = desc;
        shared_data = &nt_data;
        shared_data_size = sizeof(nt_data);
        nt_sharing = true;
    }
    if (shared_data)
    {
        D3DKMT_CREATEALLOCATIONFLAGS create_flags = {};
        create_flags.CreateResource = 1;
        create_flags.CreateShared = 1;
        create_flags.NtSecuritySharing = nt_sharing;
        if (!device->register_resource) return E_NOINTERFACE;
        HRESULT registered = device->register_resource(device->runtime_device, identity, create_flags,
                shared_data, shared_data_size);
        if (nt_sharing) shared_data = NULL;
        if (FAILED(registered)) return registered;
    }
    NATIVE12_DISPLAY_REQUEST request;
    if (display) Native12BeginDisplay(&device->display_requests, &request, identity);
    HRESULT hr = device->functions.pfnCreateHeapAndResource(device->driver_device, &plan.heap_args, driver_heap,
            runtime, &plan.resource_args, clear_value ? &clear : NULL, session, driver);
    if (display) *display = Native12EndDisplay(&device->display_requests, &request);
    if (FAILED(hr))
    {
        WARN("The driver failed to create a %u x %u resource of format %#x, size %#I64x, hr %#lx.\n",
                static_cast<UINT>(desc.Width), desc.Height, desc.Format, plan.heap_args.ByteSize, hr);
        return hr;
    }
    driver_created = true;

    D3D12DDI_HRTPAGINGQUEUE paging = {};
    paging.handle = &device->paging_queue;
    D3D12DDI_HANDLE_AND_TYPE object = {};
    object.Handle = driver_heap.pDrvPrivate;
    object.Type = D3D12DDI_HT_HEAP;
    UINT64 paging_fence = 0;
    D3D12DDIARG_MAKERESIDENT_0001 resident = {};
    resident.NumAdapters = 1;
    resident.pRTPagingQueue = &paging;
    resident.NumObjects = 1;
    resident.pObjects = &object;
    resident.pPagingFenceValue = &paging_fence;
    resident.WaitMask = 1;
    hr = device->functions.pfnMakeResident(device->driver_device, &resident);
    if (FAILED(hr) && hr != E_PENDING)
    {
        WARN("The driver failed to make a new heap resident, hr %#lx.\n", hr);
        return hr;
    }
    return device->WaitForPaging(paging_fence);
}

Native12Resource::~Native12Resource()
{
    if (dred) device->DredUntrack(this);
    if (driver_created) device->functions.pfnDestroyHeapAndResource(device->driver_device, driver_heap, driver);
    if (identity && device->release_resource) device->release_resource(device->runtime_device, identity);
    if (driver_heap.pDrvPrivate) HeapFree(GetProcessHeap(), 0, driver_heap.pDrvPrivate);
    if (heap) heap->ReleaseInternal();
}

static HRESULT Native12MakeHeapResident(Native12Device *device, D3D12DDI_HHEAP heap);

HRESULT Native12Resource::Open(Native12Device *device, const D3D12_RESOURCE_DESC *input,
        const D3D12_HEAP_PROPERTIES *properties, D3D12_HEAP_FLAGS flags, D3DKMT_HANDLE km_resource, UINT count,
        D3DDDI_OPENALLOCATIONINFO *allocations, void *driver_data, UINT driver_data_size, bool *adopted,
        Native12Resource **out)
{
    *adopted = false;
    if (!device->functions.pfnCalcPrivateOpenedHeapAndResourceSizes || !device->functions.pfnOpenHeapAndResource
            || !device->adopt_resource)
        return E_NOTIMPL;

    D3D12DDIARG_OPENHEAP_0003 args = {};
    args.NumAllocations = count;
    args.pOpenAllocationInfo = allocations;
    args.hKMResource.handle = km_resource;
    args.pPrivateDriverData = driver_data;
    args.PrivateDriverDataSize = driver_data_size;
    args.InitialResourceState = D3D12DDI_RESOURCE_STATE_COMMON;
    D3D12DDI_HPROTECTEDRESOURCESESSION_0030 session = {};
    D3D12DDI_HEAP_AND_RESOURCE_SIZES sizes = device->functions.pfnCalcPrivateOpenedHeapAndResourceSizes(
            device->driver_device, &args, session);
    Native12Resource *resource = Allocate(device, sizes.Resource);
    if (!resource) return E_OUTOFMEMORY;
    resource->desc = *input;
    resource->heap_properties = *properties;
    resource->heap_flags = flags;
    resource->nt_sharing = true;
    HRESULT hr = resource->InitializeOpened(args, sizes.Heap, adopted);
    if (FAILED(hr)) resource->Release();
    else *out = resource;
    return hr;
}

HRESULT Native12Resource::InitializeOpened(const D3D12DDIARG_OPENHEAP_0003 &args, SIZE_T driver_heap_size,
        bool *adopted)
{
    D3D12DDI_HPROTECTEDRESOURCESESSION_0030 session = {};
    identity = reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(InterlockedIncrement64(&device->resource_sequence)));
    driver_heap.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, driver_heap_size ? driver_heap_size : 1);
    if (!driver_heap.pDrvPrivate) return E_OUTOFMEMORY;

    HRESULT hr = device->adopt_resource(device->runtime_device, identity, args.hKMResource.handle, 0,
            args.NumAllocations == 1 ? args.pOpenAllocationInfo[0].hAllocation : 0);
    if (FAILED(hr)) return hr;
    *adopted = true;
    D3D12DDI_HRTRESOURCE runtime = {};
    runtime.handle = identity;
    hr = device->functions.pfnOpenHeapAndResource(device->driver_device, &args, driver_heap, runtime, session, driver);
    if (FAILED(hr))
    {
        WARN("The driver failed to open a shared resource, hr %#lx.\n", hr);
        return hr;
    }
    driver_created = true;
    return Native12MakeHeapResident(device, driver_heap);
}

static HRESULT Native12MakeHeapResident(Native12Device *device, D3D12DDI_HHEAP heap)
{
    D3D12DDI_HRTPAGINGQUEUE paging = {};
    paging.handle = &device->paging_queue;
    D3D12DDI_HANDLE_AND_TYPE object = {};
    object.Handle = heap.pDrvPrivate;
    object.Type = D3D12DDI_HT_HEAP;
    UINT64 paging_fence = 0;
    D3D12DDIARG_MAKERESIDENT_0001 resident = {};
    resident.NumAdapters = 1;
    resident.pRTPagingQueue = &paging;
    resident.NumObjects = 1;
    resident.pObjects = &object;
    resident.pPagingFenceValue = &paging_fence;
    HRESULT hr = device->functions.pfnMakeResident(device->driver_device, &resident);
    if (FAILED(hr) && hr != E_PENDING) return hr;
    return device->WaitForPaging(paging_fence);
}

Native12Heap::Native12Heap(Native12Device *owner) : Native12Child(owner)
{
    driver.pDrvPrivate = reinterpret_cast<BYTE *>(this) + Native12PartOffset<Native12Heap>();
}

HRESULT Native12Heap::Create(Native12Device *device, const D3D12_HEAP_DESC *input, Native12Heap **out)
{
    D3D12_HEAP_DESC desc = *input;
    if (!desc.Properties.CreationNodeMask) desc.Properties.CreationNodeMask = 1;
    if (!desc.Properties.VisibleNodeMask) desc.Properties.VisibleNodeMask = 1;
    if (!desc.Alignment) desc.Alignment = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    desc.SizeInBytes = (desc.SizeInBytes + desc.Alignment - 1) & ~(desc.Alignment - 1);

    D3D12DDIARG_CREATEHEAP_0001 args = {};
    args.ByteSize = desc.SizeInBytes;
    args.Alignment = desc.Alignment;
    Native12HeapPlacement(device, &desc.Properties, &args);
    UINT flags = 0;
    if (!(desc.Flags & D3D12_HEAP_FLAG_DENY_BUFFERS)) flags |= D3D12DDI_HEAP_FLAG_BUFFERS;
    if (!(desc.Flags & D3D12_HEAP_FLAG_DENY_RT_DS_TEXTURES)) flags |= D3D12DDI_HEAP_FLAG_RT_DS_TEXTURES;
    if (!(desc.Flags & D3D12_HEAP_FLAG_DENY_NON_RT_DS_TEXTURES)) flags |= D3D12DDI_HEAP_FLAG_NON_RT_DS_TEXTURES;
    args.Flags = static_cast<D3D12DDI_HEAP_FLAGS>(flags);

    D3D12_RESOURCE_DESC whole = {};
    whole.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    whole.Width = desc.SizeInBytes;
    whole.Height = 1;
    whole.DepthOrArraySize = 1;
    whole.MipLevels = 1;
    whole.SampleDesc.Count = 1;
    whole.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    D3D12DDIARG_CREATERESOURCE_0109 resource_args;
    Native12ResourceArguments(device->ddi_build, &whole, D3D12_RESOURCE_STATE_COMMON, &resource_args);

    D3D12DDI_HPROTECTEDRESOURCESESSION_0030 session = {};
    D3D12DDI_HEAP_AND_RESOURCE_SIZES sizes = device->functions.pfnCalcPrivateHeapAndResourceSizes(
            device->driver_device, &args, &resource_args, session);
    const Native12DriverPart part = { Native12PartOffset<Native12Heap>(), sizes.Heap };
    Native12Heap *heap = new (part) Native12Heap(device);
    if (!heap) return E_OUTOFMEMORY;
    heap->desc = desc;
    heap->requested_size = input->SizeInBytes;
    HRESULT hr = heap->Initialize(args, resource_args, sizes.Resource);
    if (FAILED(hr)) heap->Release();
    else *out = heap;
    return hr;
}

HRESULT Native12Heap::Initialize(const D3D12DDIARG_CREATEHEAP_0001 &args,
        const D3D12DDIARG_CREATERESOURCE_0109 &resource_args, SIZE_T buffer_size)
{
    D3D12DDI_HPROTECTEDRESOURCESESSION_0030 session = {};
    buffer.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, buffer_size ? buffer_size : 1);
    if (!buffer.pDrvPrivate) return E_OUTOFMEMORY;
    identity = reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(InterlockedIncrement64(&device->resource_sequence)));
    if (desc.Flags & D3D12_HEAP_FLAG_SHARED)
    {
        Native12SharedObjectData data = {};
        data.signature = native12_shared_object_signature;
        data.version = 1;
        data.type = NATIVE12_SHARED_HEAP;
        data.heap_properties = desc.Properties;
        data.heap_flags = desc.Flags;
        data.heap_size = requested_size;
        data.heap_alignment = desc.Alignment;
        D3DKMT_CREATEALLOCATIONFLAGS create_flags = {};
        create_flags.CreateResource = 1;
        create_flags.CreateShared = 1;
        create_flags.NtSecuritySharing = 1;
        if (!device->register_resource) return E_NOINTERFACE;
        HRESULT registered = device->register_resource(device->runtime_device, identity, create_flags, &data, sizeof(data));
        if (FAILED(registered)) return registered;
    }
    D3D12DDI_HRTRESOURCE runtime = {};
    runtime.handle = identity;
    HRESULT hr = device->functions.pfnCreateHeapAndResource(device->driver_device, &args, driver, runtime,
            &resource_args, NULL, session, buffer);
    if (FAILED(hr))
    {
        WARN("The driver failed to create a heap of %#I64x bytes, flags %#x, hr %#lx.\n", desc.SizeInBytes,
                args.Flags, hr);
        return hr;
    }
    driver_created = true;
    return Native12MakeHeapResident(device, driver);
}

HRESULT Native12Heap::Open(Native12Device *device, const Native12SharedObjectData &data, D3DKMT_HANDLE km_resource,
        UINT count, D3DDDI_OPENALLOCATIONINFO *allocations, void *driver_data, UINT driver_data_size, bool *adopted,
        Native12Heap **out)
{
    *adopted = false;
    if (data.type != NATIVE12_SHARED_HEAP || !data.heap_size || !data.heap_alignment
            || (data.heap_alignment & (data.heap_alignment - 1))) return E_INVALIDARG;
    if (!device->functions.pfnCalcPrivateOpenedHeapAndResourceSizes || !device->functions.pfnOpenHeapAndResource
            || !device->adopt_resource)
        return E_NOTIMPL;

    D3D12DDIARG_OPENHEAP_0003 args = {};
    args.NumAllocations = count;
    args.pOpenAllocationInfo = allocations;
    args.hKMResource.handle = km_resource;
    args.pPrivateDriverData = driver_data;
    args.PrivateDriverDataSize = driver_data_size;
    args.InitialResourceState = D3D12DDI_RESOURCE_STATE_COMMON;
    D3D12DDI_HPROTECTEDRESOURCESESSION_0030 session = {};
    D3D12DDI_HEAP_AND_RESOURCE_SIZES sizes = device->functions.pfnCalcPrivateOpenedHeapAndResourceSizes(
            device->driver_device, &args, session);
    const Native12DriverPart part = { Native12PartOffset<Native12Heap>(), sizes.Heap };
    Native12Heap *heap = new (part) Native12Heap(device);
    if (!heap) return E_OUTOFMEMORY;
    heap->desc.Properties = data.heap_properties;
    heap->desc.Flags = data.heap_flags;
    heap->desc.Alignment = data.heap_alignment;
    heap->requested_size = data.heap_size;
    heap->desc.SizeInBytes = (data.heap_size + data.heap_alignment - 1) & ~(data.heap_alignment - 1);
    HRESULT hr = heap->InitializeOpened(args, sizes.Resource, adopted);
    if (FAILED(hr)) heap->Release();
    else *out = heap;
    return hr;
}

HRESULT Native12Heap::InitializeOpened(const D3D12DDIARG_OPENHEAP_0003 &args, SIZE_T buffer_size, bool *adopted)
{
    D3D12DDI_HPROTECTEDRESOURCESESSION_0030 session = {};
    identity = reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(InterlockedIncrement64(&device->resource_sequence)));
    buffer.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, buffer_size ? buffer_size : 1);
    if (!buffer.pDrvPrivate) return E_OUTOFMEMORY;

    HRESULT hr = device->adopt_resource(device->runtime_device, identity, args.hKMResource.handle, 0,
            args.NumAllocations == 1 ? args.pOpenAllocationInfo[0].hAllocation : 0);
    if (FAILED(hr)) return hr;
    *adopted = true;
    D3D12DDI_HRTRESOURCE runtime = {};
    runtime.handle = identity;
    hr = device->functions.pfnOpenHeapAndResource(device->driver_device, &args, driver, runtime, session, buffer);
    if (FAILED(hr))
    {
        WARN("The driver failed to open a shared heap, hr %#lx.\n", hr);
        return hr;
    }
    driver_created = true;
    return Native12MakeHeapResident(device, driver);
}

Native12Heap::~Native12Heap()
{
    if (driver_created) device->functions.pfnDestroyHeapAndResource(device->driver_device, driver, buffer);
    if (identity && device->release_resource) device->release_resource(device->runtime_device, identity);
    if (buffer.pDrvPrivate) HeapFree(GetProcessHeap(), 0, buffer.pDrvPrivate);
}

HRESULT Native12Heap::MapBase(void **base)
{
    if (!mapping)
    {
        void *address = NULL;
        HRESULT hr = device->functions.pfnMapHeap(device->driver_device, driver, &address);
        if (FAILED(hr) || !address)
        {
            WARN("The driver failed to map a heap, hr %#lx.\n", hr);
            return FAILED(hr) ? hr : E_FAIL;
        }
        if (InterlockedCompareExchangePointer(&mapping, address, NULL))
            device->functions.pfnUnmapHeap(device->driver_device, driver);
    }
    *base = mapping;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE Native12Heap::QueryInterface(REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    if (IsEqualGUID(iid, IID_ID3D12Heap1) || IsEqualGUID(iid, IID_ID3D12Heap) || IsEqualGUID(iid, IID_ID3D12Pageable)
            || IsEqualGUID(iid, IID_ID3D12DeviceChild) || IsEqualGUID(iid, IID_ID3D12Object)
            || IsEqualGUID(iid, IID_IUnknown))
    {
        *out = static_cast<ID3D12Heap1 *>(this);
        AddRef();
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

HRESULT STDMETHODCALLTYPE Native12Heap::GetProtectedResourceSession(REFIID, void **session)
{
    if (session) *session = NULL;
    return DXGI_ERROR_NOT_FOUND;
}

D3D12_HEAP_DESC *STDMETHODCALLTYPE Native12Heap::GetDesc(D3D12_HEAP_DESC *out)
{
    *out = desc;
    out->SizeInBytes = requested_size;
    d3d12_runtime_report_heap_desc(out);
    return out;
}

HRESULT Native12ResourcePlan::Reserved(Native12Device *device, const D3D12_RESOURCE_DESC *input,
        D3D12_RESOURCE_STATES initial_state, const Native12CreationLayout *layout)
{
    Describe(input);
    heap_properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    Native12ResourceArguments(device->ddi_build, &desc, initial_state, &resource_args);
    Native12ApplyCreationLayout(layout, &resource_args);
    D3D12DDI_RESOURCE_ALLOCATION_INFO_0022 allocation;
    Native12AskAllocation(device, &desc, &resource_args, true, &allocation);
    if (!allocation.ResourceDataSize || allocation.ResourceDataSize == ~(UINT64)0)
    {
        WARN("The driver rejected a reserved %u x %u resource of format %#x.\n", static_cast<UINT>(desc.Width),
                desc.Height, desc.Format);
        return E_INVALIDARG;
    }
    resource_args.Layout = allocation.Layout;
    D3D12DDI_HPROTECTEDRESOURCESESSION_0030 session = {};
    sizes = device->functions.pfnCalcPrivateHeapAndResourceSizes(device->driver_device, NULL, &resource_args, session);
    return S_OK;
}

HRESULT Native12Resource::InitializeReserved(const Native12ResourcePlan &plan, const D3D12_CLEAR_VALUE *clear_value)
{
    desc = plan.desc;
    heap_properties = plan.heap_properties;
    castable = plan.resource_args.NumCastableFormats != 0;
    reserved = true;
    D3D12DDI_HPROTECTEDRESOURCESESSION_0030 session = {};
    D3D12DDI_CLEAR_VALUES clear = {};
    if (clear_value)
    {
        clear.Format = clear_value->Format;
        if (desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)
        {
            clear.DepthStencil.Depth = clear_value->DepthStencil.Depth;
            clear.DepthStencil.Stencil = clear_value->DepthStencil.Stencil;
        }
        else memcpy(clear.Color, clear_value->Color, sizeof(clear.Color));
    }
    D3D12DDI_HRTRESOURCE runtime = {};
    D3D12DDI_HHEAP no_heap = {};
    HRESULT hr = device->functions.pfnCreateHeapAndResource(device->driver_device, NULL, no_heap, runtime,
            &plan.resource_args, clear_value ? &clear : NULL, session, driver);
    if (FAILED(hr))
    {
        WARN("The driver failed to reserve a %u x %u resource of format %#x, hr %#lx.\n",
                static_cast<UINT>(desc.Width), desc.Height, desc.Format, hr);
        return hr;
    }
    driver_created = true;
    TRACE("Reserved resource %p, address %#I64x.\n", this,
            device->functions.pfnCheckResourceVirtualAddress(device->driver_device, driver));
    return S_OK;
}

HRESULT Native12ResourcePlan::Placed(Native12Device *device, Native12Heap *parent, UINT64 offset,
        const D3D12_RESOURCE_DESC *input, D3D12_RESOURCE_STATES initial_state, const D3D12_MIP_REGION *mip_region,
        const Native12CreationLayout *layout)
{
    Describe(input);
    HRESULT placement = d3d12_runtime_check_placement(&parent->desc, offset, &desc);
    if (FAILED(placement)) return placement;
    heap_properties = parent->desc.Properties;
    heap_flags = parent->desc.Flags;

    Native12ResourceArguments(device->ddi_build, &desc, initial_state, &resource_args);
    Native12ApplyCreationLayout(layout, &resource_args);
    if (mip_region)
        memcpy(&resource_args.SamplerFeedbackMipRegion, mip_region, sizeof(resource_args.SamplerFeedbackMipRegion));
    D3D12DDI_RESOURCE_ALLOCATION_INFO_0022 allocation;
    Native12AskAllocation(device, &desc, &resource_args, true, &allocation);
    if (FAILED(placement = d3d12_runtime_check_placement_size(&parent->desc, offset, allocation.ResourceDataSize)))
        return placement;
    heap_size = (allocation.ResourceDataSize + desc.Alignment - 1) & ~(desc.Alignment - 1);
    if (desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER)
        Native12AskAllocation(device, &desc, &resource_args, false, &allocation);
    resource_args.Layout = allocation.Layout;
    resource_args.ReuseBufferGPUVA.BaseAddress.UMD.hResource = parent->buffer;
    resource_args.ReuseBufferGPUVA.BaseAddress.UMD.Offset = offset;

    D3D12DDI_HPROTECTEDRESOURCESESSION_0030 session = {};
    sizes = device->functions.pfnCalcPrivateHeapAndResourceSizes(
            device->driver_device, NULL, &resource_args, session);
    return S_OK;
}

HRESULT Native12Resource::InitializePlaced(const Native12ResourcePlan &plan, Native12Heap *parent, UINT64 offset,
        const D3D12_CLEAR_VALUE *clear_value)
{
    desc = plan.desc;
    heap = parent;
    heap->AddInternal();
    heap_offset = offset;
    heap_size = plan.heap_size;
    heap_properties = plan.heap_properties;
    heap_flags = plan.heap_flags;
    castable = plan.resource_args.NumCastableFormats != 0;
    D3D12DDI_HPROTECTEDRESOURCESESSION_0030 session = {};
    if (plan.sizes.Heap)
    {
        driver_heap.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, plan.sizes.Heap);
        if (!driver_heap.pDrvPrivate) return E_OUTOFMEMORY;
    }

    D3D12DDI_CLEAR_VALUES clear = {};
    if (clear_value)
    {
        clear.Format = clear_value->Format;
        if (desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)
        {
            clear.DepthStencil.Depth = clear_value->DepthStencil.Depth;
            clear.DepthStencil.Stencil = clear_value->DepthStencil.Stencil;
        }
        else memcpy(clear.Color, clear_value->Color, sizeof(clear.Color));
    }
    D3D12DDI_HRTRESOURCE runtime = {};
    HRESULT hr = device->functions.pfnCreateHeapAndResource(device->driver_device, NULL, driver_heap, runtime,
            &plan.resource_args, clear_value ? &clear : NULL, session, driver);
    if (FAILED(hr))
    {
        WARN("The driver failed to place a %u x %u resource of format %#x at heap offset %#I64x, hr %#lx.\n",
                static_cast<UINT>(desc.Width), desc.Height, desc.Format, offset, hr);
        return hr;
    }
    driver_created = true;
    TRACE("Placed resource %p in heap %p at %#I64x, address %#I64x.\n", this, parent, offset,
            device->functions.pfnCheckResourceVirtualAddress(device->driver_device, driver));
    return S_OK;
}

HRESULT STDMETHODCALLTYPE Native12Resource::QueryInterface(REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    if (IsEqualGUID(iid, IID_ID3D12Resource2) || IsEqualGUID(iid, IID_ID3D12Resource1)
            || IsEqualGUID(iid, IID_ID3D12Resource) || IsEqualGUID(iid, IID_ID3D12Pageable)
            || IsEqualGUID(iid, IID_ID3D12DeviceChild) || IsEqualGUID(iid, IID_ID3D12Object)
            || IsEqualGUID(iid, IID_IUnknown))
    {
        *out = static_cast<ID3D12Resource2 *>(this);
        AddRef();
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

HRESULT STDMETHODCALLTYPE Native12Resource::GetProtectedResourceSession(REFIID, void **session)
{
    if (session) *session = NULL;
    return DXGI_ERROR_NOT_FOUND;
}

D3D12_RESOURCE_DESC1 *STDMETHODCALLTYPE Native12Resource::GetDesc1(D3D12_RESOURCE_DESC1 *out)
{
    ZeroMemory(out, sizeof(*out));
    out->Dimension = desc.Dimension;
    out->Alignment = desc.Alignment;
    out->Width = desc.Width;
    out->Height = desc.Height;
    out->DepthOrArraySize = desc.DepthOrArraySize;
    out->MipLevels = desc.MipLevels;
    out->Format = desc.Format;
    out->SampleDesc = desc.SampleDesc;
    out->Layout = desc.Layout;
    out->Flags = desc.Flags;
    return out;
}

HRESULT STDMETHODCALLTYPE Native12Resource::Map(UINT sub_resource, const D3D12_RANGE *, void **data)
{
    if (sub_resource >= SubresourceCount()) return E_INVALIDARG;
    if (heap_properties.Type == D3D12_HEAP_TYPE_DEFAULT) return E_INVALIDARG;
    if (data && desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER && desc.Layout == D3D12_TEXTURE_LAYOUT_UNKNOWN)
        return E_INVALIDARG;
    if (!mapping && heap)
    {
        void *base = NULL;
        HRESULT hr = heap->MapBase(&base);
        if (FAILED(hr)) return hr;
        InterlockedCompareExchangePointer(&mapping, static_cast<BYTE *>(base) + heap_offset, NULL);
    }
    if (!mapping)
    {
        void *base = NULL;
        HRESULT hr = device->functions.pfnMapHeap(device->driver_device, driver_heap, &base);
        if (FAILED(hr) || !base)
        {
            WARN("The driver failed to map a heap, hr %#lx.\n", hr);
            return FAILED(hr) ? hr : E_FAIL;
        }
        if (InterlockedCompareExchangePointer(&mapping, base, NULL))
            device->functions.pfnUnmapHeap(device->driver_device, driver_heap);
    }
    InterlockedIncrement(&map_count);
    if (data)
    {
        UINT64 offset = 0;
        if (desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER)
        {
            D3D12DDI_SUBRESOURCE_INFO info = {};
            device->functions.pfnCheckSubresourceInfo(device->driver_device, driver, sub_resource, &info);
            offset = info.Offset;
        }
        *data = static_cast<BYTE *>(mapping) + offset;
    }
    return S_OK;
}

void STDMETHODCALLTYPE Native12Resource::Unmap(UINT, const D3D12_RANGE *)
{
    if (map_count > 0) InterlockedDecrement(&map_count);
}

D3D12_RESOURCE_DESC *STDMETHODCALLTYPE Native12Resource::GetDesc(D3D12_RESOURCE_DESC *out)
{
    *out = desc;
    return out;
}

D3D12_GPU_VIRTUAL_ADDRESS STDMETHODCALLTYPE Native12Resource::GetGPUVirtualAddress()
{
    if (desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER) return 0;
    if (!address_valid)
    {
        address = device->functions.pfnCheckResourceVirtualAddress(device->driver_device, driver);
        address_valid = true;
    }
    return address;
}

static HRESULT Native12SubresourceBox(const Native12Resource *resource, UINT sub_resource, const D3D12_BOX *input,
        D3D12_BOX *box, struct d3d12_format_info *format)
{
    const D3D12_RESOURCE_DESC &desc = resource->desc;
    if (resource->reserved || desc.SampleDesc.Count > 1 || sub_resource >= resource->SubresourceCount())
        return E_INVALIDARG;
    if (resource->heap_properties.Type == D3D12_HEAP_TYPE_DEFAULT
            || (resource->heap_properties.Type == D3D12_HEAP_TYPE_CUSTOM
                && resource->heap_properties.CPUPageProperty == D3D12_CPU_PAGE_PROPERTY_NOT_AVAILABLE))
        return E_INVALIDARG;
    UINT64 width = desc.Width;
    UINT height = 1, depth = 1;
    format->block_width = format->block_height = format->block_bytes = format->planes = 1;
    if (desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER)
    {
        if (!d3d12_format_get_info(desc.Format, format)) return E_INVALIDARG;
        UINT layers = desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? 1 : desc.DepthOrArraySize;
        UINT mip = sub_resource % desc.MipLevels;
        UINT plane = sub_resource / (desc.MipLevels * layers);
        DXGI_FORMAT plane_format = desc.Format;
        width = desc.Width >> mip;
        height = desc.Height >> mip;
        if (format->planes == 2)
            d3d12_format_plane_layout(format, plane, &width, &height, &format->block_bytes, &plane_format);
        depth = desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? desc.DepthOrArraySize >> mip : 1;
        if (!width) width = 1;
        if (!height) height = 1;
        if (!depth) depth = 1;
    }
    if (!input)
    {
        box->left = box->top = box->front = 0;
        box->right = static_cast<UINT>(width);
        box->bottom = height;
        box->back = depth;
        return width > ~0u ? E_INVALIDARG : S_OK;
    }
    if (input->right > width || input->bottom > height || input->back > depth) return E_INVALIDARG;
    if (input->left >= input->right || input->top >= input->bottom || input->front >= input->back) return S_FALSE;
    if (input->left % format->block_width || input->top % format->block_height
            || (input->right % format->block_width && input->right != width)
            || (input->bottom % format->block_height && input->bottom != height))
        return E_INVALIDARG;
    *box = *input;
    return S_OK;
}

static void Native12CopyRows(BYTE *dst, UINT64 dst_row_pitch, UINT64 dst_slice_pitch, const BYTE *src,
        UINT64 src_row_pitch, UINT64 src_slice_pitch, UINT64 row_bytes, UINT rows, UINT slices)
{
    for (UINT z = 0; z < slices; ++z)
        for (UINT y = 0; y < rows; ++y)
            memcpy(dst + z * dst_slice_pitch + y * dst_row_pitch, src + z * src_slice_pitch + y * src_row_pitch,
                    static_cast<SIZE_T>(row_bytes));
}

static HRESULT Native12CopyThroughQueue(Native12Resource *resource, UINT sub_resource, const D3D12_BOX &box,
        UINT64 row_bytes, UINT rows, UINT slices, BYTE *data, UINT64 row_pitch, UINT64 slice_pitch, bool write)
{
    Native12Device *device = resource->device;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
    device->GetCopyableFootprints(&resource->desc, sub_resource, 1, 0, &footprint, NULL, NULL, NULL);
    footprint.Footprint.Width = box.right - box.left;
    footprint.Footprint.Height = box.bottom - box.top;
    footprint.Footprint.Depth = slices;
    footprint.Footprint.RowPitch = static_cast<UINT>((row_bytes + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1)
            & ~static_cast<UINT64>(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1));
    UINT64 staging_slice = static_cast<UINT64>(footprint.Footprint.RowPitch) * rows;

    D3D12_HEAP_PROPERTIES heap = {};
    heap.Type = write ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC buffer = {};
    buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    buffer.Width = staging_slice * slices;
    buffer.Height = buffer.DepthOrArraySize = buffer.MipLevels = 1;
    buffer.SampleDesc.Count = 1;
    buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    D3D12_COMMAND_QUEUE_DESC queue_desc = {};
    queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;

    ID3D12Resource *staging = NULL;
    ID3D12CommandQueue *queue = NULL;
    ID3D12CommandAllocator *allocator = NULL;
    ID3D12GraphicsCommandList *list = NULL;
    ID3D12Fence *fence = NULL;
    BYTE *mapped = NULL;
    HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer,
            write ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST, NULL,
            IID_ID3D12Resource, reinterpret_cast<void **>(&staging));
    if (SUCCEEDED(hr)) hr = staging->Map(0, NULL, reinterpret_cast<void **>(&mapped));
    if (SUCCEEDED(hr) && write)
        Native12CopyRows(mapped, footprint.Footprint.RowPitch, staging_slice, data, row_pitch, slice_pitch,
                row_bytes, rows, slices);
    if (SUCCEEDED(hr)) hr = device->CreateCommandQueue(&queue_desc, IID_ID3D12CommandQueue,
            reinterpret_cast<void **>(&queue));
    if (SUCCEEDED(hr)) hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
            IID_ID3D12CommandAllocator, reinterpret_cast<void **>(&allocator));
    if (SUCCEEDED(hr)) hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator, NULL,
            IID_ID3D12GraphicsCommandList, reinterpret_cast<void **>(&list));
    if (SUCCEEDED(hr)) hr = device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_ID3D12Fence,
            reinterpret_cast<void **>(&fence));
    if (SUCCEEDED(hr))
    {
        D3D12_TEXTURE_COPY_LOCATION texture = {};
        texture.pResource = resource;
        texture.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        texture.SubresourceIndex = sub_resource;
        D3D12_TEXTURE_COPY_LOCATION placed = {};
        placed.pResource = staging;
        placed.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        placed.PlacedFootprint = footprint;
        D3D12_RESOURCE_BARRIER barrier = {};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = resource;
        barrier.Transition.Subresource = sub_resource;
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COMMON;
        barrier.Transition.StateAfter = write ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COPY_SOURCE;
        list->ResourceBarrier(1, &barrier);
        if (write) list->CopyTextureRegion(&texture, box.left, box.top, box.front, &placed, NULL);
        else list->CopyTextureRegion(&placed, 0, 0, 0, &texture, &box);
        barrier.Transition.StateBefore = barrier.Transition.StateAfter;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COMMON;
        list->ResourceBarrier(1, &barrier);
        hr = list->Close();
    }
    if (SUCCEEDED(hr))
    {
        ID3D12CommandList *lists[] = {list};
        queue->ExecuteCommandLists(1, lists);
        hr = queue->Signal(fence, 1);
    }
    if (SUCCEEDED(hr)) hr = fence->SetEventOnCompletion(1, NULL);
    if (SUCCEEDED(hr) && !write)
        Native12CopyRows(data, row_pitch, slice_pitch, mapped, footprint.Footprint.RowPitch, staging_slice,
                row_bytes, rows, slices);
    if (fence) fence->Release();
    if (list) list->Release();
    if (allocator) allocator->Release();
    if (queue) queue->Release();
    if (mapped) staging->Unmap(0, NULL);
    if (staging) staging->Release();
    if (FAILED(hr)) WARN("Subresource %u transfer failed, hr %#lx.\n", sub_resource, hr);
    return hr;
}

static HRESULT Native12TransferSubresource(Native12Resource *resource, UINT sub_resource, const D3D12_BOX *input,
        BYTE *data, UINT64 row_pitch, UINT64 slice_pitch, bool write)
{
    D3D12_BOX box;
    struct d3d12_format_info format = {};
    HRESULT hr = Native12SubresourceBox(resource, sub_resource, input, &box, &format);
    if (hr != S_OK) return SUCCEEDED(hr) ? S_OK : hr;
    UINT64 row_bytes = (box.right - box.left + format.block_width - 1) / format.block_width
            * static_cast<UINT64>(format.block_bytes);
    UINT rows = (box.bottom - box.top + format.block_height - 1) / format.block_height;
    UINT slices = box.back - box.front;
    if (resource->desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER
            && resource->desc.Layout != D3D12_TEXTURE_LAYOUT_ROW_MAJOR)
        return Native12CopyThroughQueue(resource, sub_resource, box, row_bytes, rows, slices, data, row_pitch,
                slice_pitch, write);

    BYTE *base = NULL;
    if (FAILED(hr = resource->Map(sub_resource, NULL, reinterpret_cast<void **>(&base)))) return hr;
    UINT64 resource_row = row_bytes, resource_slice = row_bytes;
    if (resource->desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER)
    {
        D3D12DDI_SUBRESOURCE_INFO info = {};
        resource->device->functions.pfnCheckSubresourceInfo(resource->device->driver_device, resource->driver,
                sub_resource, &info);
        resource_row = info.RowStride;
        resource_slice = info.DepthStride;
    }
    base += box.front * resource_slice + box.top / format.block_height * resource_row
            + box.left / format.block_width * static_cast<UINT64>(format.block_bytes);
    if (write) Native12CopyRows(base, resource_row, resource_slice, data, row_pitch, slice_pitch, row_bytes, rows, slices);
    else Native12CopyRows(data, row_pitch, slice_pitch, base, resource_row, resource_slice, row_bytes, rows, slices);
    resource->Unmap(sub_resource, NULL);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE Native12Resource::WriteToSubresource(UINT dst_sub_resource, const D3D12_BOX *dst_box,
        const void *src_data, UINT src_row_pitch, UINT src_slice_pitch)
{
    TRACE("sub-resource %u, box %p, data %p, pitch %u/%u.\n", dst_sub_resource, dst_box, src_data, src_row_pitch,
            src_slice_pitch);
    if (!src_data || desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) return E_INVALIDARG;
    return Native12TransferSubresource(this, dst_sub_resource, dst_box,
            static_cast<BYTE *>(const_cast<void *>(src_data)), src_row_pitch, src_slice_pitch, true);
}

HRESULT STDMETHODCALLTYPE Native12Resource::ReadFromSubresource(void *dst_data, UINT dst_row_pitch,
        UINT dst_slice_pitch, UINT src_sub_resource, const D3D12_BOX *src_box)
{
    TRACE("data %p, pitch %u/%u, sub-resource %u, box %p.\n", dst_data, dst_row_pitch, dst_slice_pitch,
            src_sub_resource, src_box);
    if (!dst_data || desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) return E_INVALIDARG;
    return Native12TransferSubresource(this, src_sub_resource, src_box, static_cast<BYTE *>(dst_data), dst_row_pitch,
            dst_slice_pitch, false);
}

HRESULT STDMETHODCALLTYPE Native12Resource::GetHeapProperties(D3D12_HEAP_PROPERTIES *properties,
        D3D12_HEAP_FLAGS *flags)
{
    if (reserved) return E_INVALIDARG;
    if (properties) *properties = heap_properties;
    if (flags) *flags = heap_flags;
    return S_OK;
}

HRESULT Native12Device::WaitForPaging(UINT64 fence_value)
{
    if (!fence_value || !paging_queue.hSyncObject) return S_OK;
    const volatile UINT64 *current = static_cast<const volatile UINT64 *>(paging_queue.FenceValueCPUVirtualAddress);
    if (current && *current >= fence_value) return S_OK;
    if (!kernel_callbacks.pfnWaitForSynchronizationObjectFromCpuCb) return E_NOINTERFACE;
    D3DDDICB_WAITFORSYNCHRONIZATIONOBJECTFROMCPU wait = {};
    wait.ObjectCount = 1;
    wait.ObjectHandleArray = &paging_queue.hSyncObject;
    wait.FenceValueArray = &fence_value;
    return kernel_callbacks.pfnWaitForSynchronizationObjectFromCpuCb(runtime_device, &wait);
}

HRESULT STDMETHODCALLTYPE Native12Device::CreateCommittedResource(const D3D12_HEAP_PROPERTIES *properties,
        D3D12_HEAP_FLAGS flags, const D3D12_RESOURCE_DESC *desc, D3D12_RESOURCE_STATES initial_state,
        const D3D12_CLEAR_VALUE *clear_value, REFIID iid, void **out)
{
    return CreateCommittedResourceRegion(properties, flags, desc, initial_state, clear_value, NULL, iid, out);
}

HRESULT Native12Device::CreateCommittedResourceRegion(const D3D12_HEAP_PROPERTIES *properties, D3D12_HEAP_FLAGS flags,
        const D3D12_RESOURCE_DESC *desc, D3D12_RESOURCE_STATES initial_state, const D3D12_CLEAR_VALUE *clear_value,
        const D3D12_MIP_REGION *mip_region, REFIID iid, void **out, const Native12CreationLayout *layout)
{
    HRESULT hr = d3d12_runtime_check_committed_resource(&validation, properties, flags, desc, initial_state, clear_value,
            out);
    if (SUCCEEDED(hr) && !mip_region && Native12FeedbackFormat(desc->Format)) return E_INVALIDARG;
    if (hr != S_OK) return hr;
    Native12ResourcePlan plan;
    if (FAILED(hr = plan.Committed(this, properties, flags, desc, initial_state, mip_region, layout))) return hr;
    Native12Resource *resource = Native12Resource::Allocate(this, plan.sizes.Resource);
    if (!resource) return E_OUTOFMEMORY;
    hr = resource->Initialize(plan, clear_value);
    if (SUCCEEDED(hr)) DredTrack(resource);
    if (SUCCEEDED(hr)) hr = resource->QueryInterface(iid, out);
    resource->Release();
    return hr;
}

D3D12_RESOURCE_ALLOCATION_INFO *STDMETHODCALLTYPE Native12Device::GetResourceAllocationInfo(
        D3D12_RESOURCE_ALLOCATION_INFO *out, UINT, UINT count, const D3D12_RESOURCE_DESC *descs)
{
    return GetResourceAllocationInfoRegion(out, count, descs, NULL);
}

D3D12_RESOURCE_ALLOCATION_INFO *Native12Device::GetResourceAllocationInfoRegion(D3D12_RESOURCE_ALLOCATION_INFO *out,
        UINT count, const D3D12_RESOURCE_DESC *descs, const D3D12_MIP_REGION *mip_region)
{
    out->SizeInBytes = 0;
    out->Alignment = 0;
    for (UINT i = 0; i < count; ++i)
    {
        D3D12DDIARG_CREATERESOURCE_0109 args;
        D3D12_RESOURCE_DESC desc = descs[i];
        desc.MipLevels = d3d12_resource_mip_levels(&descs[i]);
        if (!desc.Alignment) desc.Alignment = d3d12_resource_default_alignment(&desc);
        if ((!mip_region && Native12FeedbackFormat(desc.Format))
                || FAILED(d3d12_runtime_check_resource_desc(&validation, &desc)))
        {
            out->SizeInBytes = ~(UINT64)0;
            out->Alignment = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
            return out;
        }
        Native12ResourceArguments(ddi_build, &desc, D3D12_RESOURCE_STATE_COMMON, &args);
        if (mip_region) memcpy(&args.SamplerFeedbackMipRegion, mip_region, sizeof(args.SamplerFeedbackMipRegion));
        D3D12DDI_RESOURCE_ALLOCATION_INFO_0022 info;
        Native12AskAllocation(this, &desc, &args, true, &info);
        if (!info.ResourceDataSize || info.ResourceDataSize == ~(UINT64)0)
        {
            out->SizeInBytes = ~(UINT64)0;
            out->Alignment = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
            return out;
        }
        if (info.ResourceDataAlignment < desc.Alignment) info.ResourceDataAlignment = static_cast<UINT32>(desc.Alignment);
        if (info.ResourceDataAlignment > out->Alignment) out->Alignment = info.ResourceDataAlignment;
        out->SizeInBytes = (out->SizeInBytes + info.ResourceDataAlignment - 1)
                & ~static_cast<UINT64>(info.ResourceDataAlignment - 1);
        out->SizeInBytes += info.ResourceDataSize;
    }
    if (out->Alignment)
        out->SizeInBytes = (out->SizeInBytes + out->Alignment - 1) & ~(out->Alignment - 1);
    return out;
}

D3D12_HEAP_PROPERTIES *STDMETHODCALLTYPE Native12Device::GetCustomHeapProperties(D3D12_HEAP_PROPERTIES *out,
        UINT, D3D12_HEAP_TYPE type)
{
    ZeroMemory(out, sizeof(*out));
    out->Type = D3D12_HEAP_TYPE_CUSTOM;
    out->CreationNodeMask = 1;
    out->VisibleNodeMask = 1;
    switch (type)
    {
        case D3D12_HEAP_TYPE_UPLOAD:
            out->CPUPageProperty = memory.CacheCoherent ? D3D12_CPU_PAGE_PROPERTY_WRITE_BACK
                    : D3D12_CPU_PAGE_PROPERTY_WRITE_COMBINE;
            out->MemoryPoolPreference = D3D12_MEMORY_POOL_L0;
            break;
        case D3D12_HEAP_TYPE_READBACK:
            out->CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_WRITE_BACK;
            out->MemoryPoolPreference = D3D12_MEMORY_POOL_L0;
            break;
        case D3D12_HEAP_TYPE_GPU_UPLOAD:
            out->CPUPageProperty = memory.CacheCoherent ? D3D12_CPU_PAGE_PROPERTY_WRITE_BACK
                    : D3D12_CPU_PAGE_PROPERTY_WRITE_COMBINE;
            out->MemoryPoolPreference = memory.UMA ? D3D12_MEMORY_POOL_L0 : D3D12_MEMORY_POOL_L1;
            break;
        case D3D12_HEAP_TYPE_DEFAULT:
            out->CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_NOT_AVAILABLE;
            out->MemoryPoolPreference = memory.UMA ? D3D12_MEMORY_POOL_L0 : D3D12_MEMORY_POOL_L1;
            break;
        default:
            out->Type = static_cast<D3D12_HEAP_TYPE>(0);
            break;
    }
    return out;
}

void STDMETHODCALLTYPE Native12Device::GetCopyableFootprints(const D3D12_RESOURCE_DESC *desc, UINT first,
        UINT count, UINT64 base_offset, D3D12_PLACED_SUBRESOURCE_FOOTPRINT *layouts, UINT *rows,
        UINT64 *row_sizes, UINT64 *total)
{
    d3d12_runtime_copyable_footprints(&validation, desc, desc && !Native12FeedbackFormat(desc->Format), first, count,
            base_offset, layouts, rows, row_sizes, total);
}

HRESULT Native12DescriptorHeap::Initialize(const D3D12_DESCRIPTOR_HEAP_DESC *input)
{
    desc = *input;
    desc.NodeMask = d3d12_runtime_creation_node_mask(desc.NodeMask);
    D3D12DDIARG_CREATE_DESCRIPTOR_HEAP_0001 args = {};
    args.Type = static_cast<D3D12DDI_DESCRIPTOR_HEAP_TYPE>(desc.Type);
    args.NumDescriptors = desc.NumDescriptors;
    UINT flags = D3D12DDI_DESCRIPTOR_HEAP_FLAG_CPU_VISIBLE;
    if (desc.Flags & D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE) flags |= D3D12DDI_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    args.Flags = static_cast<D3D12DDI_DESCRIPTOR_HEAP_FLAGS>(flags);
    args.NodeMask = desc.NodeMask ? desc.NodeMask : 1;
    SIZE_T size = device->functions.pfnCalcPrivateDescriptorHeapSize(device->driver_device, &args);
    driver.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!driver.pDrvPrivate) return E_OUTOFMEMORY;
    HRESULT hr = device->functions.pfnCreateDescriptorHeap(device->driver_device, &args, driver);
    if (FAILED(hr))
    {
        WARN("The driver failed to create a descriptor heap of type %u with %u entries, hr %#lx.\n",
                desc.Type, desc.NumDescriptors, hr);
        return hr;
    }
    driver_created = true;
    cpu_start.ptr = device->functions.pfnGetCPUDescriptorHandleForHeapStart(device->driver_device, driver).ptr;
    if (desc.Flags & D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE)
        gpu_start.ptr = device->functions.pfnGetGPUDescriptorHandleForHeapStart(device->driver_device, driver).ptr;
    if (desc.Type == D3D12_DESCRIPTOR_HEAP_TYPE_DSV && desc.NumDescriptors)
    {
        increment = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
        dsv_formats = static_cast<DXGI_FORMAT *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
                desc.NumDescriptors * sizeof(*dsv_formats)));
        if (!dsv_formats) return E_OUTOFMEMORY;
        AcquireSRWLockExclusive(&device->dsv_lock);
        next_dsv = device->dsv_heaps;
        device->dsv_heaps = this;
        ReleaseSRWLockExclusive(&device->dsv_lock);
    }
    return S_OK;
}

void Native12Device::SetDsvFormat(SIZE_T descriptor, DXGI_FORMAT format)
{
    AcquireSRWLockShared(&dsv_lock);
    for (Native12DescriptorHeap *heap = dsv_heaps; heap; heap = heap->next_dsv)
    {
        SIZE_T offset = descriptor - heap->cpu_start.ptr;
        if (descriptor >= heap->cpu_start.ptr && heap->increment && offset / heap->increment < heap->desc.NumDescriptors)
        {
            heap->dsv_formats[offset / heap->increment] = format;
            break;
        }
    }
    ReleaseSRWLockShared(&dsv_lock);
}

DXGI_FORMAT Native12Device::GetDsvFormat(SIZE_T descriptor)
{
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    AcquireSRWLockShared(&dsv_lock);
    for (Native12DescriptorHeap *heap = dsv_heaps; heap; heap = heap->next_dsv)
    {
        SIZE_T offset = descriptor - heap->cpu_start.ptr;
        if (descriptor >= heap->cpu_start.ptr && heap->increment && offset / heap->increment < heap->desc.NumDescriptors)
        {
            format = heap->dsv_formats[offset / heap->increment];
            break;
        }
    }
    ReleaseSRWLockShared(&dsv_lock);
    return format;
}

Native12DescriptorHeap::~Native12DescriptorHeap()
{
    if (dsv_formats)
    {
        AcquireSRWLockExclusive(&device->dsv_lock);
        for (Native12DescriptorHeap **link = &device->dsv_heaps; *link; link = &(*link)->next_dsv)
        {
            if (*link == this)
            {
                *link = next_dsv;
                break;
            }
        }
        ReleaseSRWLockExclusive(&device->dsv_lock);
        HeapFree(GetProcessHeap(), 0, dsv_formats);
    }
    if (driver_created) device->functions.pfnDestroyDescriptorHeap(device->driver_device, driver);
    if (driver.pDrvPrivate) HeapFree(GetProcessHeap(), 0, driver.pDrvPrivate);
}

HRESULT STDMETHODCALLTYPE Native12DescriptorHeap::QueryInterface(REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    if (IsEqualGUID(iid, IID_ID3D12DescriptorHeap) || IsEqualGUID(iid, IID_ID3D12Pageable)
            || IsEqualGUID(iid, IID_ID3D12DeviceChild) || IsEqualGUID(iid, IID_ID3D12Object)
            || IsEqualGUID(iid, IID_IUnknown))
    {
        *out = static_cast<ID3D12DescriptorHeap *>(this);
        AddRef();
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

D3D12_DESCRIPTOR_HEAP_DESC *STDMETHODCALLTYPE Native12DescriptorHeap::GetDesc(D3D12_DESCRIPTOR_HEAP_DESC *out)
{
    *out = desc;
    return out;
}

D3D12_CPU_DESCRIPTOR_HANDLE *STDMETHODCALLTYPE Native12DescriptorHeap::GetCPUDescriptorHandleForHeapStart(
        D3D12_CPU_DESCRIPTOR_HANDLE *out)
{
    *out = cpu_start;
    return out;
}

D3D12_GPU_DESCRIPTOR_HANDLE *STDMETHODCALLTYPE Native12DescriptorHeap::GetGPUDescriptorHandleForHeapStart(
        D3D12_GPU_DESCRIPTOR_HANDLE *out)
{
    *out = gpu_start;
    return out;
}

HRESULT STDMETHODCALLTYPE Native12Device::CreateDescriptorHeap(const D3D12_DESCRIPTOR_HEAP_DESC *desc, REFIID iid,
        void **out)
{
    HRESULT hr = d3d12_runtime_check_descriptor_heap(&validation, desc, out);
    if (hr != S_OK) return hr;
    Native12DescriptorHeap *heap = new Native12DescriptorHeap(this);
    if (!heap) return E_OUTOFMEMORY;
    hr = heap->Initialize(desc);
    if (SUCCEEDED(hr)) hr = heap->QueryInterface(iid, out);
    heap->Release();
    return hr;
}

UINT STDMETHODCALLTYPE Native12Device::GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE type)
{
    if (static_cast<UINT>(type) >= D3D12_DESCRIPTOR_HEAP_TYPE_NUM_TYPES) return 0;
    return functions.pfnGetDescriptorSizeInBytes(driver_device, static_cast<D3D12DDI_DESCRIPTOR_HEAP_TYPE>(type));
}

static const struct d3d12_runtime_resource *Native12ViewResource(const Native12Resource *resource,
        struct d3d12_runtime_resource *storage)
{
    if (!resource) return NULL;
    storage->desc = resource->desc;
    storage->castable = resource->castable;
    return storage;
}

static D3D12DDI_CPU_DESCRIPTOR_HANDLE Native12Descriptor(D3D12_CPU_DESCRIPTOR_HANDLE handle)
{
    D3D12DDI_CPU_DESCRIPTOR_HANDLE result;
    result.ptr = handle.ptr;
    return result;
}

void STDMETHODCALLTYPE Native12Device::CreateRenderTargetView(ID3D12Resource *input,
        const D3D12_RENDER_TARGET_VIEW_DESC *desc, D3D12_CPU_DESCRIPTOR_HANDLE descriptor)
{
    Native12Resource *resource = Native12UnwrapResource(input);
    D3D12DDIARG_CREATE_RENDER_TARGET_VIEW_0002 args = {};

    struct d3d12_runtime_resource view_resource;
    if (!d3d12_runtime_check_rtv(&validation, Native12ViewResource(resource, &view_resource), desc)) return;
    if (resource) args.hDrvResource = resource->driver;
    args.Format = desc && desc->Format ? desc->Format : resource ? resource->desc.Format : DXGI_FORMAT_UNKNOWN;
    D3D12_RTV_DIMENSION dimension = desc ? desc->ViewDimension : D3D12_RTV_DIMENSION_UNKNOWN;
    if (!desc && resource)
    {
        switch (resource->desc.Dimension)
        {
            case D3D12_RESOURCE_DIMENSION_BUFFER: dimension = D3D12_RTV_DIMENSION_BUFFER; break;
            case D3D12_RESOURCE_DIMENSION_TEXTURE1D: dimension = D3D12_RTV_DIMENSION_TEXTURE1DARRAY; break;
            case D3D12_RESOURCE_DIMENSION_TEXTURE3D: dimension = D3D12_RTV_DIMENSION_TEXTURE3D; break;
            default: dimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY; break;
        }
    }
    UINT layers = resource ? resource->desc.DepthOrArraySize : 1;
    switch (dimension)
    {
        case D3D12_RTV_DIMENSION_BUFFER:
            args.ResourceDimension = D3D12DDI_RD_BUFFER;
            if (desc)
            {
                args.Buffer.FirstElement = desc->Buffer.FirstElement;
                args.Buffer.NumElements = desc->Buffer.NumElements;
            }
            break;
        case D3D12_RTV_DIMENSION_TEXTURE1D:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE1D;
            args.Tex1D.MipSlice = desc->Texture1D.MipSlice;
            args.Tex1D.ArraySize = 1;
            break;
        case D3D12_RTV_DIMENSION_TEXTURE1DARRAY:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE1D;
            args.Tex1D.MipSlice = desc ? desc->Texture1DArray.MipSlice : 0;
            args.Tex1D.FirstArraySlice = desc ? desc->Texture1DArray.FirstArraySlice : 0;
            args.Tex1D.ArraySize = desc ? desc->Texture1DArray.ArraySize : layers;
            break;
        case D3D12_RTV_DIMENSION_TEXTURE2D:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE2D;
            args.Tex2D.MipSlice = desc->Texture2D.MipSlice;
            args.Tex2D.ArraySize = 1;
            args.Tex2D.PlaneSlice = desc->Texture2D.PlaneSlice;
            break;
        case D3D12_RTV_DIMENSION_TEXTURE2DARRAY:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE2D;
            args.Tex2D.MipSlice = desc ? desc->Texture2DArray.MipSlice : 0;
            args.Tex2D.FirstArraySlice = desc ? desc->Texture2DArray.FirstArraySlice : 0;
            args.Tex2D.ArraySize = desc ? desc->Texture2DArray.ArraySize : layers;
            args.Tex2D.PlaneSlice = desc ? desc->Texture2DArray.PlaneSlice : 0;
            break;
        case D3D12_RTV_DIMENSION_TEXTURE2DMS:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE2D;
            args.Tex2D.ArraySize = 1;
            break;
        case D3D12_RTV_DIMENSION_TEXTURE2DMSARRAY:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE2D;
            args.Tex2D.FirstArraySlice = desc->Texture2DMSArray.FirstArraySlice;
            args.Tex2D.ArraySize = desc->Texture2DMSArray.ArraySize;
            break;
        case D3D12_RTV_DIMENSION_TEXTURE3D:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE3D;
            args.Tex3D.MipSlice = desc ? desc->Texture3D.MipSlice : 0;
            args.Tex3D.FirstW = desc ? desc->Texture3D.FirstWSlice : 0;
            args.Tex3D.WSize = desc ? desc->Texture3D.WSize : ~0u;
            break;
        default:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE2D;
            break;
    }
    if (args.ResourceDimension == D3D12DDI_RD_TEXTURE1D && args.Tex1D.ArraySize == UINT_MAX)
        args.Tex1D.ArraySize = layers > args.Tex1D.FirstArraySlice ? layers - args.Tex1D.FirstArraySlice : 0;
    if (args.ResourceDimension == D3D12DDI_RD_TEXTURE2D && args.Tex2D.ArraySize == UINT_MAX)
        args.Tex2D.ArraySize = layers > args.Tex2D.FirstArraySlice ? layers - args.Tex2D.FirstArraySlice : 0;
    if (args.ResourceDimension == D3D12DDI_RD_TEXTURE3D && args.Tex3D.WSize == UINT_MAX)
    {
        UINT depth = max(1u, layers >> args.Tex3D.MipSlice);
        args.Tex3D.WSize = depth > args.Tex3D.FirstW ? depth - args.Tex3D.FirstW : 0;
    }
    functions.pfnCreateRenderTargetView(driver_device, &args, Native12Descriptor(descriptor));
}

void STDMETHODCALLTYPE Native12Device::CreateDepthStencilView(ID3D12Resource *input,
        const D3D12_DEPTH_STENCIL_VIEW_DESC *desc, D3D12_CPU_DESCRIPTOR_HANDLE descriptor)
{
    Native12Resource *resource = Native12UnwrapResource(input);
    D3D12DDIARG_CREATE_DEPTH_STENCIL_VIEW args = {};

    struct d3d12_runtime_resource view_resource;
    if (!d3d12_runtime_check_dsv(&validation, Native12ViewResource(resource, &view_resource), desc)) return;
    if (resource) args.hDrvResource = resource->driver;
    args.Format = desc && desc->Format ? desc->Format : resource ? resource->desc.Format : DXGI_FORMAT_UNKNOWN;
    args.Flags = static_cast<D3D12DDI_CREATE_DEPTH_STENCIL_VIEW_FLAGS>(desc ? desc->Flags : 0);
    UINT layers = resource ? resource->desc.DepthOrArraySize : 1;
    D3D12_DSV_DIMENSION dimension = desc ? desc->ViewDimension : D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
    switch (dimension)
    {
        case D3D12_DSV_DIMENSION_TEXTURE1D:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE1D;
            args.Tex1D.MipSlice = desc->Texture1D.MipSlice;
            args.Tex1D.ArraySize = 1;
            break;
        case D3D12_DSV_DIMENSION_TEXTURE1DARRAY:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE1D;
            args.Tex1D.MipSlice = desc->Texture1DArray.MipSlice;
            args.Tex1D.FirstArraySlice = desc->Texture1DArray.FirstArraySlice;
            args.Tex1D.ArraySize = desc->Texture1DArray.ArraySize;
            break;
        case D3D12_DSV_DIMENSION_TEXTURE2D:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE2D;
            args.Tex2D.MipSlice = desc->Texture2D.MipSlice;
            args.Tex2D.ArraySize = 1;
            break;
        case D3D12_DSV_DIMENSION_TEXTURE2DMS:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE2D;
            args.Tex2D.ArraySize = 1;
            break;
        case D3D12_DSV_DIMENSION_TEXTURE2DMSARRAY:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE2D;
            args.Tex2D.FirstArraySlice = desc->Texture2DMSArray.FirstArraySlice;
            args.Tex2D.ArraySize = desc->Texture2DMSArray.ArraySize;
            break;
        default:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE2D;
            args.Tex2D.MipSlice = desc ? desc->Texture2DArray.MipSlice : 0;
            args.Tex2D.FirstArraySlice = desc ? desc->Texture2DArray.FirstArraySlice : 0;
            args.Tex2D.ArraySize = desc ? desc->Texture2DArray.ArraySize : layers;
            break;
    }
    if (args.ResourceDimension == D3D12DDI_RD_TEXTURE1D && args.Tex1D.ArraySize == UINT_MAX)
        args.Tex1D.ArraySize = layers > args.Tex1D.FirstArraySlice ? layers - args.Tex1D.FirstArraySlice : 0;
    if (args.ResourceDimension == D3D12DDI_RD_TEXTURE2D && args.Tex2D.ArraySize == UINT_MAX)
        args.Tex2D.ArraySize = layers > args.Tex2D.FirstArraySlice ? layers - args.Tex2D.FirstArraySlice : 0;
    SetDsvFormat(descriptor.ptr, args.Format);
    functions.pfnCreateDepthStencilView(driver_device, &args, Native12Descriptor(descriptor));
}

void STDMETHODCALLTYPE Native12Device::CreateShaderResourceView(ID3D12Resource *input,
        const D3D12_SHADER_RESOURCE_VIEW_DESC *desc, D3D12_CPU_DESCRIPTOR_HANDLE descriptor)
{
    Native12Resource *resource = Native12UnwrapResource(input);
    D3D12DDIARG_CREATE_SHADER_RESOURCE_VIEW_0002 args = {};

    struct d3d12_runtime_resource view_resource;
    if (!d3d12_runtime_check_srv(&validation, Native12ViewResource(resource, &view_resource), desc)) return;
    if (resource) args.hDrvResource = resource->driver;
    args.Format = desc && desc->Format ? desc->Format : resource ? resource->desc.Format : DXGI_FORMAT_UNKNOWN;
    args.Shader4ComponentMapping = desc ? desc->Shader4ComponentMapping : D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    D3D12_SRV_DIMENSION dimension = desc ? desc->ViewDimension : D3D12_SRV_DIMENSION_UNKNOWN;
    if (!desc && resource)
    {
        switch (resource->desc.Dimension)
        {
            case D3D12_RESOURCE_DIMENSION_BUFFER: dimension = D3D12_SRV_DIMENSION_BUFFER; break;
            case D3D12_RESOURCE_DIMENSION_TEXTURE1D: dimension = D3D12_SRV_DIMENSION_TEXTURE1DARRAY; break;
            case D3D12_RESOURCE_DIMENSION_TEXTURE3D: dimension = D3D12_SRV_DIMENSION_TEXTURE3D; break;
            default: dimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY; break;
        }
    }
    UINT layers = resource ? resource->desc.DepthOrArraySize : 1;
    switch (dimension)
    {
        case D3D12_SRV_DIMENSION_BUFFER:
            args.ResourceDimension = D3D12DDI_RD_BUFFER;
            if (desc)
            {
                args.Buffer.FirstElement = desc->Buffer.FirstElement;
                args.Buffer.NumElements = desc->Buffer.NumElements;
                args.Buffer.StructureByteStride = desc->Buffer.StructureByteStride;
                args.Buffer.Flags = static_cast<D3D12DDI_BUFFER_SRV_FLAGS>(desc->Buffer.Flags);
            }
            break;
        case D3D12_SRV_DIMENSION_TEXTURE1D:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE1D;
            args.Tex1D.MostDetailedMip = desc->Texture1D.MostDetailedMip;
            args.Tex1D.MipLevels = desc->Texture1D.MipLevels;
            args.Tex1D.ArraySize = 1;
            args.Tex1D.ResourceMinLODClamp = desc->Texture1D.ResourceMinLODClamp;
            break;
        case D3D12_SRV_DIMENSION_TEXTURE1DARRAY:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE1D;
            args.Tex1D.MostDetailedMip = desc ? desc->Texture1DArray.MostDetailedMip : 0;
            args.Tex1D.MipLevels = desc ? desc->Texture1DArray.MipLevels : ~0u;
            args.Tex1D.FirstArraySlice = desc ? desc->Texture1DArray.FirstArraySlice : 0;
            args.Tex1D.ArraySize = desc ? desc->Texture1DArray.ArraySize : layers;
            args.Tex1D.ResourceMinLODClamp = desc ? desc->Texture1DArray.ResourceMinLODClamp : 0.0f;
            break;
        case D3D12_SRV_DIMENSION_TEXTURE2D:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE2D;
            args.Tex2D.MostDetailedMip = desc->Texture2D.MostDetailedMip;
            args.Tex2D.MipLevels = desc->Texture2D.MipLevels;
            args.Tex2D.ArraySize = 1;
            args.Tex2D.PlaneSlice = desc->Texture2D.PlaneSlice;
            args.Tex2D.ResourceMinLODClamp = desc->Texture2D.ResourceMinLODClamp;
            break;
        case D3D12_SRV_DIMENSION_TEXTURE2DARRAY:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE2D;
            args.Tex2D.MostDetailedMip = desc ? desc->Texture2DArray.MostDetailedMip : 0;
            args.Tex2D.MipLevels = desc ? desc->Texture2DArray.MipLevels : ~0u;
            args.Tex2D.FirstArraySlice = desc ? desc->Texture2DArray.FirstArraySlice : 0;
            args.Tex2D.ArraySize = desc ? desc->Texture2DArray.ArraySize : layers;
            args.Tex2D.PlaneSlice = desc ? desc->Texture2DArray.PlaneSlice : 0;
            args.Tex2D.ResourceMinLODClamp = desc ? desc->Texture2DArray.ResourceMinLODClamp : 0.0f;
            break;
        case D3D12_SRV_DIMENSION_TEXTURE2DMS:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE2D;
            args.Tex2D.MipLevels = 1;
            args.Tex2D.ArraySize = 1;
            break;
        case D3D12_SRV_DIMENSION_TEXTURE2DMSARRAY:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE2D;
            args.Tex2D.MipLevels = 1;
            args.Tex2D.FirstArraySlice = desc->Texture2DMSArray.FirstArraySlice;
            args.Tex2D.ArraySize = desc->Texture2DMSArray.ArraySize;
            break;
        case D3D12_SRV_DIMENSION_TEXTURE3D:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE3D;
            args.Tex3D.MostDetailedMip = desc ? desc->Texture3D.MostDetailedMip : 0;
            args.Tex3D.MipLevels = desc ? desc->Texture3D.MipLevels : ~0u;
            args.Tex3D.ResourceMinLODClamp = desc ? desc->Texture3D.ResourceMinLODClamp : 0.0f;
            break;
        case D3D12_SRV_DIMENSION_TEXTURECUBE:
            args.ResourceDimension = D3D12DDI_RD_TEXTURECUBE;
            args.TexCube.MostDetailedMip = desc->TextureCube.MostDetailedMip;
            args.TexCube.MipLevels = desc->TextureCube.MipLevels;
            args.TexCube.NumCubes = 1;
            args.TexCube.ResourceMinLODClamp = desc->TextureCube.ResourceMinLODClamp;
            break;
        case D3D12_SRV_DIMENSION_TEXTURECUBEARRAY:
            args.ResourceDimension = D3D12DDI_RD_TEXTURECUBE;
            args.TexCube.MostDetailedMip = desc->TextureCubeArray.MostDetailedMip;
            args.TexCube.MipLevels = desc->TextureCubeArray.MipLevels;
            args.TexCube.First2DArrayFace = desc->TextureCubeArray.First2DArrayFace;
            args.TexCube.NumCubes = desc->TextureCubeArray.NumCubes;
            args.TexCube.ResourceMinLODClamp = desc->TextureCubeArray.ResourceMinLODClamp;
            break;
        case D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE:
            args.ResourceDimension = D3D12DDI_RD_RAYTRACING_ACCELERATION_STRUCTURE_0042;
            args.RaytracingAccelerationStructure.Location = desc->RaytracingAccelerationStructure.Location;
            break;
        default:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE2D;
            break;
    }
    if (resource)
    {
        UINT mips = d3d12_resource_mip_levels(&resource->desc);
        switch (args.ResourceDimension)
        {
            case D3D12DDI_RD_TEXTURE1D:
                if (args.Tex1D.MipLevels == UINT_MAX)
                    args.Tex1D.MipLevels = mips > args.Tex1D.MostDetailedMip ? mips - args.Tex1D.MostDetailedMip : 0;
                if (args.Tex1D.ArraySize == UINT_MAX)
                    args.Tex1D.ArraySize = layers > args.Tex1D.FirstArraySlice ? layers - args.Tex1D.FirstArraySlice : 0;
                break;
            case D3D12DDI_RD_TEXTURE2D:
                if (args.Tex2D.MipLevels == UINT_MAX)
                    args.Tex2D.MipLevels = mips > args.Tex2D.MostDetailedMip ? mips - args.Tex2D.MostDetailedMip : 0;
                if (args.Tex2D.ArraySize == UINT_MAX)
                    args.Tex2D.ArraySize = layers > args.Tex2D.FirstArraySlice ? layers - args.Tex2D.FirstArraySlice : 0;
                break;
            case D3D12DDI_RD_TEXTURE3D:
                if (args.Tex3D.MipLevels == UINT_MAX)
                    args.Tex3D.MipLevels = mips > args.Tex3D.MostDetailedMip ? mips - args.Tex3D.MostDetailedMip : 0;
                break;
            case D3D12DDI_RD_TEXTURECUBE:
                if (args.TexCube.MipLevels == UINT_MAX)
                    args.TexCube.MipLevels = mips > args.TexCube.MostDetailedMip
                            ? mips - args.TexCube.MostDetailedMip : 0;
                if (args.TexCube.NumCubes == UINT_MAX)
                    args.TexCube.NumCubes = layers > args.TexCube.First2DArrayFace
                            ? (layers - args.TexCube.First2DArrayFace) / 6 : 0;
                break;
            default:
                break;
        }
    }
    functions.pfnCreateShaderResourceView(driver_device, &args, Native12Descriptor(descriptor));
}

void STDMETHODCALLTYPE Native12Device::CreateUnorderedAccessView(ID3D12Resource *input,
        ID3D12Resource *counter_input, const D3D12_UNORDERED_ACCESS_VIEW_DESC *desc,
        D3D12_CPU_DESCRIPTOR_HANDLE descriptor)
{
    Native12Resource *resource = Native12UnwrapResource(input);
    Native12Resource *counter = Native12UnwrapResource(counter_input);
    D3D12DDIARG_CREATE_UNORDERED_ACCESS_VIEW_0002 args = {};

    struct d3d12_runtime_resource view_resource, view_counter;
    if (!d3d12_runtime_check_uav(&validation, Native12ViewResource(resource, &view_resource),
            Native12ViewResource(counter, &view_counter), desc))
        return;
    if (resource) args.hDrvResource = resource->driver;
    args.Format = desc && desc->Format ? desc->Format : resource ? resource->desc.Format : DXGI_FORMAT_UNKNOWN;
    D3D12_UAV_DIMENSION dimension = desc ? desc->ViewDimension : D3D12_UAV_DIMENSION_UNKNOWN;
    if (!desc && resource)
    {
        switch (resource->desc.Dimension)
        {
            case D3D12_RESOURCE_DIMENSION_BUFFER: dimension = D3D12_UAV_DIMENSION_BUFFER; break;
            case D3D12_RESOURCE_DIMENSION_TEXTURE1D: dimension = D3D12_UAV_DIMENSION_TEXTURE1DARRAY; break;
            case D3D12_RESOURCE_DIMENSION_TEXTURE3D: dimension = D3D12_UAV_DIMENSION_TEXTURE3D; break;
            default: dimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY; break;
        }
    }
    UINT layers = resource ? resource->desc.DepthOrArraySize : 1;
    switch (dimension)
    {
        case D3D12_UAV_DIMENSION_BUFFER:
            args.ResourceDimension = D3D12DDI_RD_BUFFER;
            if (counter) args.Buffer.hDrvCounterResource = counter->driver;
            if (desc)
            {
                args.Buffer.FirstElement = desc->Buffer.FirstElement;
                args.Buffer.NumElements = desc->Buffer.NumElements;
                args.Buffer.StructureByteStride = desc->Buffer.StructureByteStride;
                args.Buffer.CounterOffsetInBytes = desc->Buffer.CounterOffsetInBytes;
                args.Buffer.Flags = static_cast<D3D12DDI_BUFFER_UAV_FLAGS>(desc->Buffer.Flags);
            }
            break;
        case D3D12_UAV_DIMENSION_TEXTURE1D:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE1D;
            args.Tex1D.MipSlice = desc->Texture1D.MipSlice;
            args.Tex1D.ArraySize = 1;
            break;
        case D3D12_UAV_DIMENSION_TEXTURE1DARRAY:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE1D;
            args.Tex1D.MipSlice = desc ? desc->Texture1DArray.MipSlice : 0;
            args.Tex1D.FirstArraySlice = desc ? desc->Texture1DArray.FirstArraySlice : 0;
            args.Tex1D.ArraySize = desc ? desc->Texture1DArray.ArraySize : layers;
            break;
        case D3D12_UAV_DIMENSION_TEXTURE2D:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE2D;
            args.Tex2D.MipSlice = desc->Texture2D.MipSlice;
            args.Tex2D.ArraySize = 1;
            args.Tex2D.PlaneSlice = desc->Texture2D.PlaneSlice;
            break;
        case D3D12_UAV_DIMENSION_TEXTURE2DMS:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE2D;
            args.Tex2D.ArraySize = 1;
            break;
        case D3D12_UAV_DIMENSION_TEXTURE2DMSARRAY:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE2D;
            args.Tex2D.FirstArraySlice = desc->Texture2DMSArray.FirstArraySlice;
            args.Tex2D.ArraySize = desc->Texture2DMSArray.ArraySize;
            break;
        case D3D12_UAV_DIMENSION_TEXTURE3D:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE3D;
            args.Tex3D.MipSlice = desc ? desc->Texture3D.MipSlice : 0;
            args.Tex3D.FirstW = desc ? desc->Texture3D.FirstWSlice : 0;
            args.Tex3D.WSize = desc ? desc->Texture3D.WSize : ~0u;
            break;
        default:
            args.ResourceDimension = D3D12DDI_RD_TEXTURE2D;
            args.Tex2D.MipSlice = desc ? desc->Texture2DArray.MipSlice : 0;
            args.Tex2D.FirstArraySlice = desc ? desc->Texture2DArray.FirstArraySlice : 0;
            args.Tex2D.ArraySize = desc ? desc->Texture2DArray.ArraySize : layers;
            args.Tex2D.PlaneSlice = desc ? desc->Texture2DArray.PlaneSlice : 0;
            break;
    }
    if (args.ResourceDimension == D3D12DDI_RD_TEXTURE1D && args.Tex1D.ArraySize == UINT_MAX)
        args.Tex1D.ArraySize = layers > args.Tex1D.FirstArraySlice ? layers - args.Tex1D.FirstArraySlice : 0;
    if (args.ResourceDimension == D3D12DDI_RD_TEXTURE2D && args.Tex2D.ArraySize == UINT_MAX)
        args.Tex2D.ArraySize = layers > args.Tex2D.FirstArraySlice ? layers - args.Tex2D.FirstArraySlice : 0;
    if (args.ResourceDimension == D3D12DDI_RD_TEXTURE3D && args.Tex3D.WSize == UINT_MAX)
    {
        UINT depth = max(1u, layers >> args.Tex3D.MipSlice);
        args.Tex3D.WSize = depth > args.Tex3D.FirstW ? depth - args.Tex3D.FirstW : 0;
    }
    functions.pfnCreateUnorderedAccessView(driver_device, &args, Native12Descriptor(descriptor));
}

void STDMETHODCALLTYPE Native12Device::CreateConstantBufferView(const D3D12_CONSTANT_BUFFER_VIEW_DESC *desc,
        D3D12_CPU_DESCRIPTOR_HANDLE descriptor)
{
    D3D12DDI_CONSTANT_BUFFER_VIEW_DESC args = {};
    if (!d3d12_runtime_check_cbv(&validation, desc)) return;
    if (desc)
    {
        args.BufferLocation = desc->BufferLocation;
        args.SizeInBytes = desc->SizeInBytes;
    }
    functions.pfnCreateConstantBufferView(driver_device, &args, Native12Descriptor(descriptor));
}

void STDMETHODCALLTYPE Native12Device::CreateSampler(const D3D12_SAMPLER_DESC *desc,
        D3D12_CPU_DESCRIPTOR_HANDLE descriptor)
{
    D3D12DDI_SAMPLER_DESC_0096 sampler = {};
    D3D12DDIARG_CREATE_SAMPLER_0096 args = {};

    if (!d3d12_runtime_check_sampler(&validation, desc)) return;
    sampler.Filter = static_cast<D3D12DDI_FILTER>(desc->Filter);
    sampler.AddressU = static_cast<D3D12DDI_TEXTURE_ADDRESS_MODE>(desc->AddressU);
    sampler.AddressV = static_cast<D3D12DDI_TEXTURE_ADDRESS_MODE>(desc->AddressV);
    sampler.AddressW = static_cast<D3D12DDI_TEXTURE_ADDRESS_MODE>(desc->AddressW);
    sampler.MipLODBias = desc->MipLODBias;
    sampler.MaxAnisotropy = desc->MaxAnisotropy;
    sampler.ComparisonFunc = static_cast<D3D12DDI_COMPARISON_FUNC>(desc->ComparisonFunc);
    memcpy(sampler.FloatBorderColor, desc->BorderColor, sizeof(sampler.FloatBorderColor));
    sampler.MinLOD = desc->MinLOD;
    sampler.MaxLOD = desc->MaxLOD;
    args.pSamplerDesc = &sampler;
    functions.pfnCreateSampler(driver_device, &args, Native12Descriptor(descriptor));
}

void STDMETHODCALLTYPE Native12Device::CreateSampler2(const D3D12_SAMPLER_DESC2 *desc,
        D3D12_CPU_DESCRIPTOR_HANDLE descriptor)
{
    D3D12DDI_SAMPLER_DESC_0096 sampler = {};
    D3D12DDIARG_CREATE_SAMPLER_0096 args = {};

    /* TODO: check the sampler description the way CreateSampler does */
    if (!desc) return;
    sampler.Filter = static_cast<D3D12DDI_FILTER>(desc->Filter);
    sampler.AddressU = static_cast<D3D12DDI_TEXTURE_ADDRESS_MODE>(desc->AddressU);
    sampler.AddressV = static_cast<D3D12DDI_TEXTURE_ADDRESS_MODE>(desc->AddressV);
    sampler.AddressW = static_cast<D3D12DDI_TEXTURE_ADDRESS_MODE>(desc->AddressW);
    sampler.MipLODBias = desc->MipLODBias;
    sampler.MaxAnisotropy = desc->MaxAnisotropy;
    sampler.ComparisonFunc = static_cast<D3D12DDI_COMPARISON_FUNC>(desc->ComparisonFunc);
    memcpy(sampler.UintBorderColor, desc->UintBorderColor, sizeof(sampler.UintBorderColor));
    sampler.MinLOD = desc->MinLOD;
    sampler.MaxLOD = desc->MaxLOD;
    sampler.Flags = static_cast<D3D12DDI_SAMPLER_FLAGS_0096>(desc->Flags);
    args.pSamplerDesc = &sampler;
    functions.pfnCreateSampler(driver_device, &args, Native12Descriptor(descriptor));
}

void STDMETHODCALLTYPE Native12Device::CopyDescriptors(UINT dst_count,
        const D3D12_CPU_DESCRIPTOR_HANDLE *dst_starts, const UINT *dst_sizes, UINT src_count,
        const D3D12_CPU_DESCRIPTOR_HANDLE *src_starts, const UINT *src_sizes, D3D12_DESCRIPTOR_HEAP_TYPE type)
{
    static_assert(sizeof(D3D12_CPU_DESCRIPTOR_HANDLE) == sizeof(D3D12DDI_CPU_DESCRIPTOR_HANDLE), "descriptor");
    functions.pfnCopyDescriptors(driver_device, dst_count,
            reinterpret_cast<const D3D12DDI_CPU_DESCRIPTOR_HANDLE *>(dst_starts), dst_sizes, src_count,
            reinterpret_cast<const D3D12DDI_CPU_DESCRIPTOR_HANDLE *>(src_starts), src_sizes,
            static_cast<D3D12DDI_DESCRIPTOR_HEAP_TYPE>(type));
    if (type != D3D12_DESCRIPTOR_HEAP_TYPE_DSV || !dst_starts || !src_starts) return;
    UINT increment = GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    UINT src_index = 0, src_offset = 0;
    for (UINT dst_index = 0; dst_index < dst_count && src_index < src_count; ++dst_index)
    {
        UINT dst_size = dst_sizes ? dst_sizes[dst_index] : 1;
        for (UINT i = 0; i < dst_size && src_index < src_count; ++i)
        {
            SetDsvFormat(dst_starts[dst_index].ptr + i * increment,
                    GetDsvFormat(src_starts[src_index].ptr + src_offset * increment));
            if (++src_offset == (src_sizes ? src_sizes[src_index] : 1))
            {
                src_offset = 0;
                ++src_index;
            }
        }
    }
}

void STDMETHODCALLTYPE Native12Device::CopyDescriptorsSimple(UINT count, const D3D12_CPU_DESCRIPTOR_HANDLE dst,
        const D3D12_CPU_DESCRIPTOR_HANDLE src, D3D12_DESCRIPTOR_HEAP_TYPE type)
{
    functions.pfnCopyDescriptorsSimple(driver_device, count, Native12Descriptor(dst), Native12Descriptor(src),
            static_cast<D3D12DDI_DESCRIPTOR_HEAP_TYPE>(type));
    if (type != D3D12_DESCRIPTOR_HEAP_TYPE_DSV) return;
    UINT increment = GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    for (UINT i = 0; i < count; ++i)
        SetDsvFormat(dst.ptr + i * increment, GetDsvFormat(src.ptr + i * increment));
}
