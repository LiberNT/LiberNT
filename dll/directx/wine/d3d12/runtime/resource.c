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

static BOOL d3d12_valid_resource_state(D3D12_RESOURCE_STATES state)
{
    const UINT valid = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER | D3D12_RESOURCE_STATE_INDEX_BUFFER
            | D3D12_RESOURCE_STATE_RENDER_TARGET | D3D12_RESOURCE_STATE_UNORDERED_ACCESS
            | D3D12_RESOURCE_STATE_DEPTH_WRITE | D3D12_RESOURCE_STATE_DEPTH_READ
            | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
            | D3D12_RESOURCE_STATE_STREAM_OUT | D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT
            | D3D12_RESOURCE_STATE_COPY_DEST | D3D12_RESOURCE_STATE_COPY_SOURCE
            | D3D12_RESOURCE_STATE_RESOLVE_DEST | D3D12_RESOURCE_STATE_RESOLVE_SOURCE
            | D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE | D3D12_RESOURCE_STATE_SHADING_RATE_SOURCE
            | D3D12_RESOURCE_STATE_VIDEO_DECODE_READ | D3D12_RESOURCE_STATE_VIDEO_DECODE_WRITE
            | D3D12_RESOURCE_STATE_VIDEO_PROCESS_READ | D3D12_RESOURCE_STATE_VIDEO_PROCESS_WRITE
            | D3D12_RESOURCE_STATE_VIDEO_ENCODE_READ | D3D12_RESOURCE_STATE_VIDEO_ENCODE_WRITE;
    const UINT writes = D3D12_RESOURCE_STATE_RENDER_TARGET | D3D12_RESOURCE_STATE_UNORDERED_ACCESS
            | D3D12_RESOURCE_STATE_DEPTH_WRITE | D3D12_RESOURCE_STATE_STREAM_OUT | D3D12_RESOURCE_STATE_COPY_DEST
            | D3D12_RESOURCE_STATE_RESOLVE_DEST | D3D12_RESOURCE_STATE_VIDEO_DECODE_WRITE
            | D3D12_RESOURCE_STATE_VIDEO_PROCESS_WRITE | D3D12_RESOURCE_STATE_VIDEO_ENCODE_WRITE;
    UINT value = state;
    if (value & ~valid) return FALSE;
    if ((value & writes) && (value & (value - 1))) return FALSE;
    return TRUE;
}

static BOOL d3d12_small_texture(const D3D12_RESOURCE_DESC *desc, const struct d3d12_format_info *format)
{
    UINT64 tile_width, tile_height, tile_depth = 1, tiles;
    UINT tile_texels = D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT / format->block_bytes;

    if (desc->Layout != D3D12_TEXTURE_LAYOUT_UNKNOWN
            || (desc->Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)))
        return FALSE;
    if (desc->Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE1D)
    {
        tile_width = tile_texels;
        tile_height = 1;
    }
    else
    {
        UINT log_size = 0, log_depth, log_height;
        while ((2u << log_size) <= tile_texels) ++log_size;
        log_depth = desc->Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? log_size / 3 : 0;
        log_height = (log_size - log_depth) / 2;
        tile_width = (1ull << (log_size - log_depth - log_height)) * format->block_width;
        tile_height = (1ull << log_height) * format->block_height;
        tile_depth = 1ull << log_depth;
    }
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
            || d3d12_format_is_packed_video(desc->Format)
            || (desc->Alignment && desc->Alignment != D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT)))
        return E_INVALIDARG;
    if (desc->Layout == D3D12_TEXTURE_LAYOUT_64KB_UNDEFINED_SWIZZLE && format.planes > 1) return E_INVALIDARG;
    if (desc->Layout == D3D12_TEXTURE_LAYOUT_64KB_STANDARD_SWIZZLE) return E_INVALIDARG;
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

HRESULT d3d12_runtime_validate_resource(D3D12_HEAP_TYPE heap_type, const D3D12_RESOURCE_DESC *desc,
        D3D12_RESOURCE_STATES state, const D3D12_CLEAR_VALUE *clear_value)
{
    BOOL buffer = desc->Dimension == D3D12_RESOURCE_DIMENSION_BUFFER;
    if (heap_type == D3D12_HEAP_TYPE_UPLOAD || heap_type == D3D12_HEAP_TYPE_READBACK)
    {
        if (!buffer) return E_INVALIDARG;
        if (desc->Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))
            return E_INVALIDARG;
    }
    if (heap_type == D3D12_HEAP_TYPE_UPLOAD && state != D3D12_RESOURCE_STATE_GENERIC_READ
            && state != D3D12_RESOURCE_STATE_COMMON)
        return E_INVALIDARG;
    if (heap_type == D3D12_HEAP_TYPE_READBACK && state != D3D12_RESOURCE_STATE_COPY_DEST) return E_INVALIDARG;
    if (!buffer && (!d3d12_valid_resource_state(state)
            || ((state & D3D12_RESOURCE_STATE_RENDER_TARGET) && !(desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET))
            || ((state & (D3D12_RESOURCE_STATE_DEPTH_WRITE | D3D12_RESOURCE_STATE_DEPTH_READ))
            && !(desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL))
            || ((state & D3D12_RESOURCE_STATE_UNORDERED_ACCESS)
            && !(desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))
            || (state != D3D12_RESOURCE_STATE_GENERIC_READ && (state & D3D12_RESOURCE_STATE_INDEX_BUFFER))))
        return E_INVALIDARG;
    if (clear_value && buffer) return E_INVALIDARG;
    if (clear_value && (!(desc->Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL))
            || d3d12_format_is_typeless(clear_value->Format)
            || d3d12_format_family(clear_value->Format) != d3d12_format_family(desc->Format)
            || ((desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)
            && (clear_value->DepthStencil.Depth < 0.0f || clear_value->DepthStencil.Depth > 1.0f))))
        return E_INVALIDARG;
    return d3d12_runtime_validate_resource_desc(desc);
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

void d3d12_runtime_copyable_footprints(const D3D12_RESOURCE_DESC *desc, UINT first, UINT count, UINT64 base_offset,
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT *layouts, UINT *rows, UINT64 *row_sizes, UINT64 *total)
{
    struct d3d12_format_info format = {0};
    UINT64 offset = base_offset;

    if (total) *total = ~(UINT64)0;
    if (!desc) return;
    if (FAILED(d3d12_runtime_validate_resource_desc(desc)))
    {
        d3d12_invalid_footprints(count, layouts, rows, row_sizes);
        return;
    }
    if (desc->Dimension == D3D12_RESOURCE_DIMENSION_BUFFER)
    {
        if (first || count > 1)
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
    UINT pitch_alignment = D3D12_TEXTURE_DATA_PITCH_ALIGNMENT * (format.luma_bytes ? 1 : planes);
    UINT64 total_bytes = 0;
    if (first >= mips * layers * planes || count > mips * layers * planes - first)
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
        DXGI_FORMAT plane_format = desc->Format;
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
