/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared validation of heaps and of committed, placed and reserved resources
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "runtime_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(d3d12);

HRESULT d3d12_runtime_validate_heap_properties(const struct d3d12_runtime *runtime, const D3D12_HEAP_PROPERTIES *properties,
        D3D12_HEAP_FLAGS flags)
{
    if (flags & ~(D3D12_HEAP_FLAG_SHARED | D3D12_HEAP_FLAG_DENY_BUFFERS | D3D12_HEAP_FLAG_ALLOW_DISPLAY
            | D3D12_HEAP_FLAG_SHARED_CROSS_ADAPTER | D3D12_HEAP_FLAG_DENY_RT_DS_TEXTURES
            | D3D12_HEAP_FLAG_DENY_NON_RT_DS_TEXTURES | D3D12_HEAP_FLAG_HARDWARE_PROTECTED
            | D3D12_HEAP_FLAG_ALLOW_WRITE_WATCH | D3D12_HEAP_FLAG_ALLOW_SHADER_ATOMICS
            | D3D12_HEAP_FLAG_CREATE_NOT_RESIDENT | D3D12_HEAP_FLAG_CREATE_NOT_ZEROED))
        return E_INVALIDARG;
    if (!d3d12_runtime_valid_node_mask(runtime, properties->CreationNodeMask) || (properties->VisibleNodeMask
            && !(properties->VisibleNodeMask & (properties->CreationNodeMask ? properties->CreationNodeMask : 1))))
        return E_INVALIDARG;
    if ((flags & D3D12_HEAP_FLAG_SHARED) && !(flags & D3D12_HEAP_FLAG_SHARED_CROSS_ADAPTER)
            && (properties->Type == D3D12_HEAP_TYPE_UPLOAD || properties->Type == D3D12_HEAP_TYPE_READBACK
            || (properties->Type == D3D12_HEAP_TYPE_CUSTOM
            && properties->CPUPageProperty != D3D12_CPU_PAGE_PROPERTY_NOT_AVAILABLE)))
        return E_INVALIDARG;
    switch (properties->Type)
    {
        case D3D12_HEAP_TYPE_GPU_UPLOAD:
            if (!runtime->gpu_upload_heaps
                    || (flags & (D3D12_HEAP_FLAG_SHARED | D3D12_HEAP_FLAG_SHARED_CROSS_ADAPTER
                    | D3D12_HEAP_FLAG_ALLOW_DISPLAY)))
                return E_INVALIDARG;
            return properties->CPUPageProperty == D3D12_CPU_PAGE_PROPERTY_UNKNOWN
                    && properties->MemoryPoolPreference == D3D12_MEMORY_POOL_UNKNOWN ? S_OK : E_INVALIDARG;
        case D3D12_HEAP_TYPE_DEFAULT:
        case D3D12_HEAP_TYPE_UPLOAD:
        case D3D12_HEAP_TYPE_READBACK:
            return properties->CPUPageProperty == D3D12_CPU_PAGE_PROPERTY_UNKNOWN
                    && properties->MemoryPoolPreference == D3D12_MEMORY_POOL_UNKNOWN ? S_OK : E_INVALIDARG;
        case D3D12_HEAP_TYPE_CUSTOM:
            if (properties->CPUPageProperty == D3D12_CPU_PAGE_PROPERTY_UNKNOWN
                    || properties->CPUPageProperty > D3D12_CPU_PAGE_PROPERTY_WRITE_BACK)
                return E_INVALIDARG;
            if (properties->MemoryPoolPreference == D3D12_MEMORY_POOL_L0)
                return S_OK;
            if (properties->MemoryPoolPreference != D3D12_MEMORY_POOL_L1 || runtime->uma)
                return E_INVALIDARG;
            return properties->CPUPageProperty == D3D12_CPU_PAGE_PROPERTY_NOT_AVAILABLE
                    || (properties->CPUPageProperty == D3D12_CPU_PAGE_PROPERTY_WRITE_COMBINE
                    && runtime->gpu_upload_heaps) ? S_OK : E_INVALIDARG;
        default:
            return E_INVALIDARG;
    }
}

HRESULT d3d12_runtime_check_heap(const struct d3d12_runtime *runtime, const D3D12_HEAP_DESC *desc, void **out)
{
    BOOL readable;
    UINT deny;

    if (out)
        *out = NULL;
    if (!desc)
        return E_INVALIDARG;
    if (d3d12_runtime_device_removed(runtime))
        return DXGI_ERROR_DEVICE_REMOVED;
    if (!desc->SizeInBytes || (desc->Flags & D3D12_HEAP_FLAG_ALLOW_DISPLAY))
        return E_INVALIDARG;
    if (desc->SizeInBytes > ~0ull - D3D12_DEFAULT_MSAA_RESOURCE_PLACEMENT_ALIGNMENT)
        return E_INVALIDARG;
    if (FAILED(d3d12_runtime_validate_heap_properties(runtime, &desc->Properties, desc->Flags)))
        return E_INVALIDARG;
    deny = desc->Flags & (D3D12_HEAP_FLAG_DENY_BUFFERS | D3D12_HEAP_FLAG_DENY_RT_DS_TEXTURES
            | D3D12_HEAP_FLAG_DENY_NON_RT_DS_TEXTURES);
    readable = desc->Properties.Type == D3D12_HEAP_TYPE_UPLOAD || desc->Properties.Type == D3D12_HEAP_TYPE_READBACK;
    if ((deny && deny != D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS && deny != D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES
            && deny != D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES)
            || (!deny && runtime->resource_heap_tier < D3D12_RESOURCE_HEAP_TIER_2)
            || ((desc->Flags & D3D12_HEAP_FLAG_SHARED_CROSS_ADAPTER) && deny)
            || ((desc->Flags & (D3D12_HEAP_FLAG_SHARED | D3D12_HEAP_FLAG_ALLOW_SHADER_ATOMICS)) && readable)
            || ((desc->Flags & D3D12_HEAP_FLAG_ALLOW_WRITE_WATCH) && desc->Properties.Type == D3D12_HEAP_TYPE_DEFAULT))
        return E_INVALIDARG;
    if (desc->Alignment && desc->Alignment != D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT
            && desc->Alignment != D3D12_DEFAULT_MSAA_RESOURCE_PLACEMENT_ALIGNMENT)
        return E_INVALIDARG;
    if (!out)
        return S_FALSE;
    if (!d3d12_runtime_existing_nodes(runtime, desc->Properties.VisibleNodeMask))
        return E_INVALIDARG;
    return S_OK;
}

HRESULT d3d12_runtime_check_committed_resource(const struct d3d12_runtime *runtime, const D3D12_HEAP_PROPERTIES *properties,
        D3D12_HEAP_FLAGS flags, const D3D12_RESOURCE_DESC *desc, D3D12_RESOURCE_STATES state,
        const D3D12_CLEAR_VALUE *clear_value, void **out)
{
    HRESULT hr;

    if (!properties || !desc)
        return E_INVALIDARG;
    if (out)
        *out = NULL;
    if (d3d12_runtime_device_removed(runtime))
        return DXGI_ERROR_DEVICE_REMOVED;
    if (flags & (D3D12_HEAP_FLAG_DENY_BUFFERS | D3D12_HEAP_FLAG_DENY_RT_DS_TEXTURES
            | D3D12_HEAP_FLAG_DENY_NON_RT_DS_TEXTURES))
        return E_INVALIDARG;
    if (FAILED(hr = d3d12_runtime_validate_heap_properties(runtime, properties, flags)))
        return hr;
    if (desc->Dimension != D3D12_RESOURCE_DIMENSION_BUFFER && desc->Layout == D3D12_TEXTURE_LAYOUT_ROW_MAJOR
            && !(flags & D3D12_HEAP_FLAG_SHARED_CROSS_ADAPTER))
        return E_INVALIDARG;
    if (FAILED(hr = d3d12_runtime_validate_resource(runtime, properties->Type, flags, desc, state, clear_value)))
    {
        WARN("Invalid committed resource, dimension %u, format %#x, state %#x.\n", desc->Dimension, desc->Format, state);
        return hr;
    }
    if (!out)
        return S_FALSE;
    if (!d3d12_runtime_existing_nodes(runtime, properties->VisibleNodeMask))
        return E_INVALIDARG;
    return S_OK;
}

HRESULT d3d12_runtime_check_placed_resource(const struct d3d12_runtime *runtime, BOOL have_heap, D3D12_HEAP_TYPE heap_type,
        D3D12_HEAP_FLAGS heap_flags,
        const D3D12_RESOURCE_DESC *desc, D3D12_RESOURCE_STATES state, const D3D12_CLEAR_VALUE *clear_value, void **out)
{
    if (out)
        *out = NULL;
    if (!have_heap || !desc)
        return E_INVALIDARG;
    if (d3d12_runtime_device_removed(runtime))
        return DXGI_ERROR_DEVICE_REMOVED;
    return d3d12_runtime_validate_resource(runtime, heap_type, heap_flags, desc, state, clear_value);
}

HRESULT d3d12_runtime_check_reserved_resource(const struct d3d12_runtime *runtime, const D3D12_RESOURCE_DESC *desc,
        D3D12_RESOURCE_STATES state, const D3D12_CLEAR_VALUE *clear_value, void **out)
{
    if (out)
        *out = NULL;
    if (!desc)
        return E_INVALIDARG;
    if (d3d12_runtime_device_removed(runtime))
        return DXGI_ERROR_DEVICE_REMOVED;
    if (desc->Dimension != D3D12_RESOURCE_DIMENSION_BUFFER && desc->Layout != D3D12_TEXTURE_LAYOUT_64KB_UNDEFINED_SWIZZLE)
        return E_INVALIDARG;
    return d3d12_runtime_validate_resource(runtime, D3D12_HEAP_TYPE_DEFAULT, D3D12_HEAP_FLAG_NONE, desc, state, clear_value);
}

UINT64 d3d12_resource_default_alignment(const D3D12_RESOURCE_DESC *desc)
{
    return desc->SampleDesc.Count > 1 && desc->Layout == D3D12_TEXTURE_LAYOUT_UNKNOWN
            ? D3D12_DEFAULT_MSAA_RESOURCE_PLACEMENT_ALIGNMENT : D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
}

HRESULT d3d12_runtime_check_placement(const D3D12_HEAP_DESC *heap_desc, UINT64 offset, const D3D12_RESOURCE_DESC *desc)
{
    D3D12_RESOURCE_DESC normalized = *desc;
    UINT denied;

    if (!normalized.SampleDesc.Count)
        normalized.SampleDesc.Count = 1;
    if (!normalized.Alignment)
        normalized.Alignment = d3d12_resource_default_alignment(&normalized);
    denied = normalized.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER ? D3D12_HEAP_FLAG_DENY_BUFFERS
            : normalized.Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)
            ? D3D12_HEAP_FLAG_DENY_RT_DS_TEXTURES : D3D12_HEAP_FLAG_DENY_NON_RT_DS_TEXTURES;
    if ((offset % normalized.Alignment) || normalized.Alignment > heap_desc->Alignment || (heap_desc->Flags & denied))
        return E_INVALIDARG;
    if (normalized.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER && normalized.Layout == D3D12_TEXTURE_LAYOUT_ROW_MAJOR
            && !(heap_desc->Flags & D3D12_HEAP_FLAG_SHARED_CROSS_ADAPTER))
        return E_INVALIDARG;
    return S_OK;
}

HRESULT d3d12_runtime_check_placement_size(const D3D12_HEAP_DESC *heap_desc, UINT64 offset, UINT64 size)
{
    if (!size || size == ~(UINT64)0)
        return E_INVALIDARG;
    if (offset > heap_desc->SizeInBytes || size > heap_desc->SizeInBytes - offset)
        return E_INVALIDARG;
    return S_OK;
}

void d3d12_runtime_report_heap_desc(D3D12_HEAP_DESC *desc)
{
    desc->Flags &= ~D3D12_HEAP_FLAG_CREATE_NOT_ZEROED;
}
