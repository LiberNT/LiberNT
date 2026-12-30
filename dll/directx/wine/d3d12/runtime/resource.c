/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared validation of resource descriptions and copyable footprints
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "runtime_private.h"

void d3d12_format_plane_layout(const struct d3d12_format_info *format, UINT plane, UINT64 *width, UINT *height,
        UINT *block_bytes, DXGI_FORMAT *plane_format)
{
    if (format->luma_bytes)
    {
        if (plane)
        {
            *width = (*width + 1) / 2;
            *height = (*height + 1) / 2;
        }
        *block_bytes = format->luma_bytes * (plane ? 2 : 1);
        if (format->luma_bytes == 1) *plane_format = plane ? DXGI_FORMAT_R8G8_TYPELESS : DXGI_FORMAT_R8_TYPELESS;
        else *plane_format = plane ? DXGI_FORMAT_R16G16_TYPELESS : DXGI_FORMAT_R16_TYPELESS;
        return;
    }
    if (format->planes == 2)
    {
        *block_bytes = plane ? 1 : 4;
        *plane_format = plane ? DXGI_FORMAT_R8_TYPELESS : DXGI_FORMAT_R32_TYPELESS;
    }
}

static BOOL d3d12_valid_texture_state(const D3D12_RESOURCE_DESC *desc, D3D12_RESOURCE_STATES state)
{
    const UINT shader = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    UINT reads = D3D12_RESOURCE_STATE_COPY_SOURCE | D3D12_RESOURCE_STATE_RESOLVE_SOURCE
            | D3D12_RESOURCE_STATE_SHADING_RATE_SOURCE | D3D12_RESOURCE_STATE_VIDEO_DECODE_READ
            | D3D12_RESOURCE_STATE_VIDEO_PROCESS_READ | D3D12_RESOURCE_STATE_VIDEO_ENCODE_READ;
    UINT writes = D3D12_RESOURCE_STATE_COPY_DEST | D3D12_RESOURCE_STATE_RESOLVE_DEST
            | D3D12_RESOURCE_STATE_VIDEO_DECODE_WRITE | D3D12_RESOURCE_STATE_VIDEO_PROCESS_WRITE
            | D3D12_RESOURCE_STATE_VIDEO_ENCODE_WRITE;
    const UINT value = state;

    if (value == D3D12_RESOURCE_STATE_COMMON || value == D3D12_RESOURCE_STATE_GENERIC_READ)
        return TRUE;
    if (!(desc->Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE)) reads |= shader;
    if (desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) writes |= D3D12_RESOURCE_STATE_RENDER_TARGET;
    if (desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) writes |= D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    if (desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)
    {
        reads |= D3D12_RESOURCE_STATE_DEPTH_READ;
        writes |= D3D12_RESOURCE_STATE_DEPTH_WRITE;
    }
    return !(value & ~reads) || (!(value & ~writes) && !(value & (value - 1)));
}

static BOOL d3d12_valid_initial_state(const struct d3d12_runtime *runtime, D3D12_HEAP_TYPE heap_type,
        const D3D12_RESOURCE_DESC *desc, D3D12_RESOURCE_STATES state)
{
    const UINT shader = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;

    if (heap_type == D3D12_HEAP_TYPE_READBACK)
        return state == D3D12_RESOURCE_STATE_COMMON || state == D3D12_RESOURCE_STATE_COPY_DEST;
    if (heap_type == D3D12_HEAP_TYPE_UPLOAD)
        return !(state & ~D3D12_RESOURCE_STATE_GENERIC_READ) && (state == D3D12_RESOURCE_STATE_GENERIC_READ
                || !(desc->Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) || !(state & shader));
    if (state == D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE)
        return runtime->raytracing_tier && desc->Dimension == D3D12_RESOURCE_DIMENSION_BUFFER
                && (desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    /* These are promoted from and decay to the common state, so any other one stands for it. */
    if (desc->Dimension == D3D12_RESOURCE_DIMENSION_BUFFER || (desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS))
        return TRUE;
    return d3d12_valid_texture_state(desc, state);
}

static void d3d12_tile_shape(const D3D12_RESOURCE_DESC *desc, const struct d3d12_format_info *format, UINT tile_bytes,
        UINT64 *tile_width, UINT64 *tile_height, UINT64 *tile_depth)
{
    UINT tile_texels = tile_bytes / format->block_bytes / desc->SampleDesc.Count;

    *tile_depth = 1;
    if (desc->Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE1D)
    {
        *tile_width = tile_texels;
        *tile_height = 1;
    }
    else
    {
        UINT log_size = 0, log_depth, log_height;
        while ((2u << log_size) <= tile_texels) ++log_size;
        log_depth = desc->Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? log_size / 3 : 0;
        log_height = (log_size - log_depth) / 2;
        *tile_width = (1ull << (log_size - log_depth - log_height)) * format->block_width;
        *tile_height = (1ull << log_height) * format->block_height;
        *tile_depth = 1ull << log_depth;
    }
}

static BOOL d3d12_small_texture(const D3D12_RESOURCE_DESC *desc, const struct d3d12_format_info *format)
{
    UINT64 tile_width, tile_height, tile_depth, tiles;

    if (desc->Layout != D3D12_TEXTURE_LAYOUT_UNKNOWN
            || (desc->Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)))
        return FALSE;
    d3d12_tile_shape(desc, format, D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT, &tile_width, &tile_height, &tile_depth);
    tiles = ((desc->Width + tile_width - 1) / tile_width) * ((desc->Height + tile_height - 1) / tile_height);
    if (desc->Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D)
        tiles *= (desc->DepthOrArraySize + tile_depth - 1) / tile_depth;
    return tiles <= D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT / D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT;
}

HRESULT d3d12_runtime_validate_resource_desc(const D3D12_RESOURCE_DESC *desc)
{
    struct d3d12_format_info format = {0};

    if (!desc->Width || (desc->Flags & ~(D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL
            | D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE
            | D3D12_RESOURCE_FLAG_ALLOW_CROSS_ADAPTER | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS
            | D3D12_RESOURCE_FLAG_VIDEO_DECODE_REFERENCE_ONLY | D3D12_RESOURCE_FLAG_VIDEO_ENCODE_REFERENCE_ONLY
            | D3D12_RESOURCE_FLAG_RAYTRACING_ACCELERATION_STRUCTURE | D3D12_RESOURCE_FLAG_USE_TIGHT_ALIGNMENT))
            || ((desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)
            && (desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)))
        return E_INVALIDARG;
    switch (desc->Dimension)
    {
        case D3D12_RESOURCE_DIMENSION_BUFFER:
            if (desc->MipLevels != 1 || desc->Format != DXGI_FORMAT_UNKNOWN
                    || desc->Layout != D3D12_TEXTURE_LAYOUT_ROW_MAJOR || desc->Height != 1
                    || desc->DepthOrArraySize != 1 || desc->SampleDesc.Count != 1 || desc->SampleDesc.Quality
                    || (desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS)
                    || (desc->Alignment && desc->Alignment != D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT))
                return E_INVALIDARG;
            return S_OK;
        case D3D12_RESOURCE_DIMENSION_TEXTURE1D:
            if (desc->Height != 1) return E_INVALIDARG;
        case D3D12_RESOURCE_DIMENSION_TEXTURE2D:
        case D3D12_RESOURCE_DIMENSION_TEXTURE3D:
            break;
        default:
            return E_INVALIDARG;
    }
    if (!desc->Height || !desc->DepthOrArraySize || !desc->SampleDesc.Count) return E_INVALIDARG;
    if (desc->SampleDesc.Count > 1
            && !(desc->Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)))
        return E_INVALIDARG;
    if (desc->Format == DXGI_FORMAT_UNKNOWN || !d3d12_format_get_info(desc->Format, &format) || !format.block_bytes)
        return E_INVALIDARG;
    if ((desc->Format == DXGI_FORMAT_NV12 || desc->Format == DXGI_FORMAT_P010 || desc->Format == DXGI_FORMAT_P016
            || desc->Format == DXGI_FORMAT_420_OPAQUE) && ((desc->Width | desc->Height) & 1))
        return E_INVALIDARG;
    if (d3d12_format_is_packed_video(desc->Format) && format.block_width == 2 && (desc->Width & 1))
        return E_INVALIDARG;
    if (desc->Layout == D3D12_TEXTURE_LAYOUT_ROW_MAJOR
            && (desc->Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || d3d12_resource_mip_levels(desc) != 1
            || desc->DepthOrArraySize != 1 || desc->SampleDesc.Count != 1
            || (desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) || d3d12_format_is_planar_video(desc->Format)
            || (desc->Format >= DXGI_FORMAT_AYUV && desc->Format <= DXGI_FORMAT_A8P8)
            || (desc->Alignment && desc->Alignment != D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT)))
        return E_INVALIDARG;
    if (desc->Layout == D3D12_TEXTURE_LAYOUT_64KB_UNDEFINED_SWIZZLE && format.planes > 1) return E_INVALIDARG;
    if (desc->Layout == D3D12_TEXTURE_LAYOUT_64KB_STANDARD_SWIZZLE
            && (desc->Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE1D || desc->SampleDesc.Count != 1
            || (desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) || format.block_bytes == 12
            || (desc->Alignment && desc->Alignment != D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT)))
        return E_INVALIDARG;
    if (desc->Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE1D && format.block_height > 1) return E_INVALIDARG;
    if (desc->Alignment)
    {
        if (desc->Alignment != D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT
                && desc->Alignment != D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT
                && (desc->SampleDesc.Count == 1 || desc->Alignment != D3D12_DEFAULT_MSAA_RESOURCE_PLACEMENT_ALIGNMENT))
            return E_INVALIDARG;
        if (desc->Layout == D3D12_TEXTURE_LAYOUT_64KB_UNDEFINED_SWIZZLE
                && desc->Alignment != D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT)
            return E_INVALIDARG;
        if (desc->Alignment == D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT
                && (desc->SampleDesc.Count > 1 || !d3d12_small_texture(desc, &format)))
            return E_INVALIDARG;
    }
    return S_OK;
}

/* A format supports a use when it, or another format of its family, does. */
static BOOL d3d12_family_supports(const struct d3d12_runtime_formats *formats, DXGI_FORMAT format, UINT support1)
{
    const DXGI_FORMAT family = d3d12_format_family(format);

    for (UINT member = DXGI_FORMAT_UNKNOWN + 1; member < ARRAYSIZE(formats->support1); ++member)
    {
        if ((formats->support1[member] & support1) && d3d12_format_family((DXGI_FORMAT)member) == family)
            return TRUE;
    }
    return FALSE;
}

static BOOL d3d12_check_samples(const struct d3d12_runtime *runtime, const struct d3d12_runtime_formats *formats,
        const D3D12_RESOURCE_DESC *desc)
{
    const UINT view = desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL ? D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL
            : D3D12_FORMAT_SUPPORT1_RENDER_TARGET;
    D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS levels = {desc->Format, desc->SampleDesc.Count};
    const DXGI_FORMAT family = d3d12_format_family(desc->Format);

    for (UINT member = DXGI_FORMAT_UNKNOWN + 1; desc->Format == family && member < ARRAYSIZE(formats->support1); ++member)
    {
        if ((formats->support1[member] & view) && d3d12_format_family((DXGI_FORMAT)member) == family)
        {
            levels.Format = (DXGI_FORMAT)member;
            break;
        }
    }
    if (!(formats->support1[levels.Format] & D3D12_FORMAT_SUPPORT1_MULTISAMPLE_RENDERTARGET))
        return FALSE;
    if (desc->Layout == D3D12_TEXTURE_LAYOUT_64KB_UNDEFINED_SWIZZLE)
        levels.Flags = D3D12_MULTISAMPLE_QUALITY_LEVELS_FLAG_TILED_RESOURCE;
    if (FAILED(runtime->callbacks->check_feature(runtime->context, D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &levels, sizeof(levels)))
            || !levels.NumQualityLevels)
        return FALSE;
    return desc->SampleDesc.Quality < levels.NumQualityLevels || desc->SampleDesc.Quality == D3D12_STANDARD_MULTISAMPLE_PATTERN
            || desc->SampleDesc.Quality == D3D12_CENTER_MULTISAMPLE_PATTERN;
}

static BOOL d3d12_check_tiled_texture(const struct d3d12_runtime *runtime, const D3D12_RESOURCE_DESC *desc,
        const struct d3d12_format_info *format)
{
    const UINT last = d3d12_resource_mip_levels(desc) - 1;
    UINT64 tile_width, tile_height, tile_depth;

    if (!d3d12_tiled_format(desc->Format))
        return FALSE;
    if (runtime->tiled_resources_tier >= D3D12_TILED_RESOURCES_TIER_4)
        return TRUE;
    if (desc->Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE1D)
        return FALSE;
    if (desc->Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D || desc->DepthOrArraySize == 1)
        return TRUE;
    d3d12_tile_shape(desc, format, D3D12_TILED_RESOURCE_TILE_SIZE_IN_BYTES, &tile_width, &tile_height, &tile_depth);
    return last < 16 && desc->Width >> last >= tile_width && desc->Height >> last >= tile_height;
}

static BOOL d3d12_check_video_reference(const struct d3d12_runtime *runtime, const D3D12_RESOURCE_DESC *desc, UINT use)
{
    D3D12_FEATURE_DATA_FORMAT_SUPPORT support = {desc->Format};

    return desc->Flags == (use | D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE)
            && desc->Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && desc->Layout == D3D12_TEXTURE_LAYOUT_UNKNOWN
            && d3d12_resource_mip_levels(desc) == 1
            && runtime->callbacks->video_list_type_supported
            && runtime->callbacks->video_list_type_supported(runtime->context, D3D12_COMMAND_LIST_TYPE_VIDEO_DECODE, FALSE)
            && SUCCEEDED(runtime->callbacks->check_feature(runtime->context, D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support)))
            && (use != D3D12_RESOURCE_FLAG_VIDEO_DECODE_REFERENCE_ONLY || (support.Support1 & D3D12_FORMAT_SUPPORT1_DECODER_OUTPUT));
}

static BOOL d3d12_depth_unordered_access(const struct d3d12_runtime *runtime, const D3D12_RESOURCE_DESC *desc)
{
    DXGI_FORMAT family = d3d12_format_family(desc->Format);

    return runtime->depth_unordered_access && desc->SampleDesc.Count == 1
            && !(desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS)
            && (family == DXGI_FORMAT_R32_TYPELESS || family == DXGI_FORMAT_R16_TYPELESS || family == DXGI_FORMAT_R32G8X24_TYPELESS);
}

static HRESULT d3d12_check_resource_desc(const struct d3d12_runtime *runtime, const struct d3d12_runtime_formats *formats,
        const D3D12_RESOURCE_DESC *desc)
{
    const UINT targets = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    const UINT shared_writes = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;
    const UINT sampled_writes = runtime->writeable_msaa ? D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS : shared_writes;
    const UINT references = D3D12_RESOURCE_FLAG_VIDEO_DECODE_REFERENCE_ONLY | D3D12_RESOURCE_FLAG_VIDEO_ENCODE_REFERENCE_ONLY;
    const UINT flags = desc->Flags;
    struct d3d12_format_info format = {0};
    UINT dimension, limit;
    HRESULT hr;

    assert(runtime->callbacks && runtime->callbacks->check_feature);
    if (FAILED(hr = d3d12_runtime_validate_resource_desc(desc)))
        return hr;
    if (desc->Dimension == D3D12_RESOURCE_DIMENSION_BUFFER)
        return flags & (D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL | references) ? E_INVALIDARG : S_OK;

    /* TODO: the layout of sampler feedback maps */
    if (desc->Format >= ARRAYSIZE(formats->support1))
        return runtime->sampler_feedback_tier ? S_OK : E_INVALIDARG;
    d3d12_format_get_info(desc->Format, &format);
    switch (desc->Dimension)
    {
        case D3D12_RESOURCE_DIMENSION_TEXTURE1D:
            dimension = D3D12_FORMAT_SUPPORT1_TEXTURE1D;
            limit = D3D12_REQ_TEXTURE1D_U_DIMENSION;
            break;
        case D3D12_RESOURCE_DIMENSION_TEXTURE2D:
            dimension = D3D12_FORMAT_SUPPORT1_TEXTURE2D;
            limit = D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION;
            break;
        default:
            dimension = D3D12_FORMAT_SUPPORT1_TEXTURE3D;
            limit = D3D12_REQ_TEXTURE3D_U_V_OR_W_DIMENSION;
            break;
    }
    /* Whether one plain layer may be larger than every adapter has to support is up to the driver. */
    if (desc->DepthOrArraySize > D3D12_REQ_TEXTURE2D_ARRAY_AXIS_DIMENSION || ((desc->Width > limit || desc->Height > limit)
            && (desc->Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc->DepthOrArraySize != 1 || desc->SampleDesc.Count != 1)))
        return E_INVALIDARG;
    if (!(formats->support1[desc->Format] & dimension))
        return E_INVALIDARG;
    if ((flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)
            && !d3d12_family_supports(formats, desc->Format, D3D12_FORMAT_SUPPORT1_RENDER_TARGET))
        return E_INVALIDARG;
    /* The texels of B8G8R8X8_TYPELESS can only be written as words. */
    if ((flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) && desc->Format != DXGI_FORMAT_B8G8R8X8_TYPELESS
            && !(flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)
            && !d3d12_family_supports(formats, desc->Format, D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW))
        return E_INVALIDARG;
    if ((flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)
            && (((flags & shared_writes) && !d3d12_depth_unordered_access(runtime, desc))
            || desc->Format == DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM
            || !d3d12_family_supports(formats, desc->Format, D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL)))
        return E_INVALIDARG;
    if ((flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) && !(flags & (D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL | references)))
        return E_INVALIDARG;
    if ((flags & D3D12_RESOURCE_FLAG_VIDEO_DECODE_REFERENCE_ONLY)
            && !d3d12_check_video_reference(runtime, desc, D3D12_RESOURCE_FLAG_VIDEO_DECODE_REFERENCE_ONLY))
        return E_INVALIDARG;
    if ((flags & D3D12_RESOURCE_FLAG_VIDEO_ENCODE_REFERENCE_ONLY)
            && !d3d12_check_video_reference(runtime, desc, D3D12_RESOURCE_FLAG_VIDEO_ENCODE_REFERENCE_ONLY))
        return E_INVALIDARG;
    if (desc->SampleDesc.Count > 1 && (!(flags & targets) || (flags & sampled_writes)
            || desc->Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc->MipLevels != 1
            || !d3d12_check_samples(runtime, formats, desc)))
        return E_INVALIDARG;
    if (format.block_width == 2 && (desc->Width & 1))
        return E_INVALIDARG;
    if (d3d12_resource_mip_levels(desc) != 1 && !(formats->support1[desc->Format] & D3D12_FORMAT_SUPPORT1_MIP))
        return E_INVALIDARG;
    if (d3d12_format_is_planar_video(desc->Format) && desc->Alignment == D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT)
        return E_INVALIDARG;
    if (desc->Layout > D3D12_TEXTURE_LAYOUT_64KB_STANDARD_SWIZZLE)
        return E_INVALIDARG;
    if (desc->Layout == D3D12_TEXTURE_LAYOUT_ROW_MAJOR && !runtime->cross_adapter_row_major
            && (flags & (targets | D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS)))
        return E_INVALIDARG;
    if (desc->Layout == D3D12_TEXTURE_LAYOUT_64KB_UNDEFINED_SWIZZLE && runtime->tiled_resources_tier
            && !d3d12_check_tiled_texture(runtime, desc, &format))
        return E_INVALIDARG;
    return S_OK;
}

HRESULT d3d12_runtime_check_resource_desc(const struct d3d12_runtime *runtime, const D3D12_RESOURCE_DESC *desc)
{
    return d3d12_check_resource_desc(runtime, d3d12_runtime_formats(runtime), desc);
}

HRESULT d3d12_runtime_validate_resource(const struct d3d12_runtime *runtime, D3D12_HEAP_TYPE heap_type,
        D3D12_HEAP_FLAGS heap_flags, const D3D12_RESOURCE_DESC *desc,
        D3D12_RESOURCE_STATES state, const D3D12_CLEAR_VALUE *clear_value)
{
    const struct d3d12_runtime_formats *formats = d3d12_runtime_formats(runtime);
    BOOL buffer = desc->Dimension == D3D12_RESOURCE_DIMENSION_BUFFER;

    if (heap_type == D3D12_HEAP_TYPE_UPLOAD || heap_type == D3D12_HEAP_TYPE_READBACK)
    {
        if (!buffer) return E_INVALIDARG;
        if (desc->Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))
            return E_INVALIDARG;
    }
    if (!d3d12_valid_initial_state(runtime, heap_type, desc, state)) return E_INVALIDARG;
    if (clear_value && buffer) return E_INVALIDARG;
    /* TODO: create textures of the standard swizzle on a driver that supports it */
    if (!buffer && desc->Layout == D3D12_TEXTURE_LAYOUT_64KB_STANDARD_SWIZZLE) return E_INVALIDARG;
    if ((desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_CROSS_ADAPTER) && !(heap_flags & D3D12_HEAP_FLAG_SHARED_CROSS_ADAPTER))
        return E_INVALIDARG;
    if (!buffer && desc->Layout == D3D12_TEXTURE_LAYOUT_ROW_MAJOR
            && (!(desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_CROSS_ADAPTER) || desc->Format >= ARRAYSIZE(formats->support1)
            || !(formats->support1[desc->Format] & D3D12_FORMAT_SUPPORT1_DISPLAY)))
        return E_INVALIDARG;
    if (clear_value && (!(desc->Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL))
            || !d3d12_format_clears(desc->Format, clear_value->Format)
            || clear_value->Format >= ARRAYSIZE(formats->support1)
            || !(formats->support1[clear_value->Format] & (desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL
            ? D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL : D3D12_FORMAT_SUPPORT1_RENDER_TARGET))
            || ((desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)
            && !(clear_value->DepthStencil.Depth >= 0.0f && clear_value->DepthStencil.Depth <= 1.0f))))
        return E_INVALIDARG;
    return d3d12_check_resource_desc(runtime, formats, desc);
}

static void d3d12_invalid_footprints(UINT count, D3D12_PLACED_SUBRESOURCE_FOOTPRINT *layouts, UINT *rows,
        UINT64 *row_sizes)
{
    for (UINT i = 0; i < count; ++i)
    {
        if (layouts) memset(&layouts[i], 0xff, sizeof(layouts[i]));
        if (rows) rows[i] = ~0u;
        if (row_sizes) row_sizes[i] = ~(UINT64)0;
    }
}

void d3d12_runtime_copyable_footprints(const struct d3d12_runtime *runtime, const D3D12_RESOURCE_DESC *desc,
        BOOL valid_mip_region, UINT first, UINT count, UINT64 base_offset,
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT *layouts, UINT *rows, UINT64 *row_sizes, UINT64 *total)
{
    struct d3d12_format_info format = {0};
    UINT64 offset = base_offset;

    if (total) *total = ~(UINT64)0;
    if (!desc) return;
    if (!valid_mip_region || FAILED(d3d12_runtime_check_resource_desc(runtime, desc))
            || (desc->Dimension == D3D12_RESOURCE_DIMENSION_BUFFER && desc->Width >= ~0u))
    {
        d3d12_invalid_footprints(count, layouts, rows, row_sizes);
        return;
    }
    if (desc->Dimension == D3D12_RESOURCE_DIMENSION_BUFFER)
    {
        if (count && (first || count > 1))
        {
            d3d12_invalid_footprints(count, layouts, rows, row_sizes);
            return;
        }
        if (count)
        {
            if (layouts)
            {
                layouts[0].Offset = base_offset;
                layouts[0].Footprint.Format = DXGI_FORMAT_UNKNOWN;
                layouts[0].Footprint.Width = (UINT)(desc->Width);
                layouts[0].Footprint.Height = 1;
                layouts[0].Footprint.Depth = 1;
                layouts[0].Footprint.RowPitch = ((UINT)(desc->Width) + 255) & ~255u;
            }
            if (rows) rows[0] = 1;
            if (row_sizes) row_sizes[0] = desc->Width;
        }
        if (total) *total = count ? desc->Width : 0;
        return;
    }
    if (!d3d12_format_get_info(desc->Format, &format)) return;

    UINT mips = d3d12_resource_mip_levels(desc);
    UINT layers = desc->Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? 1 : desc->DepthOrArraySize;
    UINT planes = format.planes ? format.planes : 1;
    /* An opaque texture counts as one plane, but is laid out as the first of two. */
    const BOOL opaque = desc->Format == DXGI_FORMAT_420_OPAQUE;
    UINT pitch_alignment = D3D12_TEXTURE_DATA_PITCH_ALIGNMENT * (opaque ? 2 : planes);
    UINT64 total_bytes = 0;
    if (count && (first >= mips * layers * planes || count > mips * layers * planes - first))
    {
        d3d12_invalid_footprints(count, layouts, rows, row_sizes);
        return;
    }
    offset = 0;
    for (UINT i = 0; i < count; ++i)
    {
        UINT subresource = first + i;
        UINT mip = subresource % mips;
        UINT plane = subresource / (mips * layers);
        UINT64 width = desc->Width >> mip;
        UINT height = desc->Height >> mip;
        UINT depth = desc->Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? desc->DepthOrArraySize >> mip : 1;
        UINT block_bytes = format.block_bytes;
        DXGI_FORMAT plane_format = opaque ? DXGI_FORMAT_R8_TYPELESS : desc->Format;
        if (!width) width = 1;
        if (!height) height = 1;
        if (!depth) depth = 1;
        if (planes == 2) d3d12_format_plane_layout(&format, plane, &width, &height, &block_bytes, &plane_format);
        width = (width + format.block_width - 1) / format.block_width * format.block_width;
        height = (height + format.block_height - 1) / format.block_height * format.block_height;
        UINT blocks_high = height / format.block_height;
        UINT64 row_size = width / format.block_width * block_bytes;
        UINT row_pitch = ((UINT)(row_size) + pitch_alignment - 1) & ~(pitch_alignment - 1);
        UINT64 size = (UINT64)(row_pitch) * (blocks_high - 1) + row_size;
        size += (UINT64)(depth - 1) * ((size + pitch_alignment - 1) & ~(UINT64)(pitch_alignment - 1));
        if (layouts)
        {
            layouts[i].Offset = base_offset + offset;
            layouts[i].Footprint.Format = plane_format;
            layouts[i].Footprint.Width = (UINT)(width);
            layouts[i].Footprint.Height = height;
            layouts[i].Footprint.Depth = depth;
            layouts[i].Footprint.RowPitch = row_pitch;
        }
        if (rows) rows[i] = blocks_high;
        if (row_sizes) row_sizes[i] = row_size;
        total_bytes = offset + size;
        offset = (total_bytes + D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT - 1)
                & ~(UINT64)(D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT - 1);
    }
    if (total) *total = total_bytes;
}
