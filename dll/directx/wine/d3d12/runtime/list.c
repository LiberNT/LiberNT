/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validation of the calls recorded into a command list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "runtime_private.h"

#define D3D12_LIST_TYPE(type) (1u << D3D12_COMMAND_LIST_TYPE_##type)

static const D3D12_RESOURCE_STATES d3d12_write_states = D3D12_RESOURCE_STATE_RENDER_TARGET
        | D3D12_RESOURCE_STATE_UNORDERED_ACCESS | D3D12_RESOURCE_STATE_DEPTH_WRITE | D3D12_RESOURCE_STATE_STREAM_OUT
        | D3D12_RESOURCE_STATE_COPY_DEST | D3D12_RESOURCE_STATE_RESOLVE_DEST
        | D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE | D3D12_RESOURCE_STATE_VIDEO_DECODE_WRITE
        | D3D12_RESOURCE_STATE_VIDEO_PROCESS_WRITE | D3D12_RESOURCE_STATE_VIDEO_ENCODE_WRITE;
static const D3D12_RESOURCE_STATES d3d12_compute_states = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER
        | D3D12_RESOURCE_STATE_UNORDERED_ACCESS | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE
        | D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT | D3D12_RESOURCE_STATE_COPY_DEST | D3D12_RESOURCE_STATE_COPY_SOURCE;
static const D3D12_RESOURCE_STATES d3d12_graphics_states = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER
        | D3D12_RESOURCE_STATE_INDEX_BUFFER | D3D12_RESOURCE_STATE_RENDER_TARGET
        | D3D12_RESOURCE_STATE_UNORDERED_ACCESS | D3D12_RESOURCE_STATE_DEPTH_WRITE | D3D12_RESOURCE_STATE_DEPTH_READ
        | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
        | D3D12_RESOURCE_STATE_STREAM_OUT | D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT | D3D12_RESOURCE_STATE_COPY_DEST
        | D3D12_RESOURCE_STATE_COPY_SOURCE | D3D12_RESOURCE_STATE_RESOLVE_DEST | D3D12_RESOURCE_STATE_RESOLVE_SOURCE
        | D3D12_RESOURCE_STATE_SHADING_RATE_SOURCE;
static const D3D12_RESOURCE_STATES d3d12_video_states = D3D12_RESOURCE_STATE_VIDEO_DECODE_READ
        | D3D12_RESOURCE_STATE_VIDEO_DECODE_WRITE | D3D12_RESOURCE_STATE_VIDEO_PROCESS_READ
        | D3D12_RESOURCE_STATE_VIDEO_PROCESS_WRITE | D3D12_RESOURCE_STATE_VIDEO_ENCODE_READ
        | D3D12_RESOURCE_STATE_VIDEO_ENCODE_WRITE;

struct d3d12_copy_region
{
    UINT64 width;
    UINT height;
    UINT depth;
    UINT samples;
    UINT quality;
    DXGI_FORMAT family;
    struct d3d12_format_info format;
};

static BOOL d3d12_is_buffer(const struct d3d12_runtime_list_resource *resource)
{
    return resource->desc->Dimension == D3D12_RESOURCE_DIMENSION_BUFFER;
}

static BOOL d3d12_range_fits(UINT64 offset, UINT64 size, UINT64 limit)
{
    return offset <= limit && size <= limit - offset;
}

static UINT d3d12_list_subresource_count(const D3D12_RESOURCE_DESC *desc)
{
    struct d3d12_format_info format = {0};
    UINT layers = desc->Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? 1 : desc->DepthOrArraySize;

    if (desc->Dimension == D3D12_RESOURCE_DIMENSION_BUFFER)
        return 1;
    d3d12_format_get_info(desc->Format, &format);
    return desc->MipLevels * layers * (format.planes ? format.planes : 1);
}

static BOOL d3d12_same_reference_use(const struct d3d12_runtime_list_resource *dst,
        const struct d3d12_runtime_list_resource *src)
{
    return !((dst->desc->Flags ^ src->desc->Flags) & (D3D12_RESOURCE_FLAG_VIDEO_DECODE_REFERENCE_ONLY
            | D3D12_RESOURCE_FLAG_VIDEO_ENCODE_REFERENCE_ONLY));
}

HRESULT d3d12_runtime_check_copy_buffer(const struct d3d12_runtime_list_resource *dst, UINT64 dst_offset,
        const struct d3d12_runtime_list_resource *src, UINT64 src_offset, UINT64 size)
{
    if (!dst || !src || !d3d12_is_buffer(dst) || !d3d12_is_buffer(src))
        return E_INVALIDARG;
    if (size && (!d3d12_range_fits(dst_offset, size, dst->desc->Width)
            || !d3d12_range_fits(src_offset, size, src->desc->Width)))
        return E_INVALIDARG;
    return S_OK;
}

HRESULT d3d12_runtime_check_copy_resource(const struct d3d12_runtime_list_resource *dst,
        const struct d3d12_runtime_list_resource *src)
{
    if (!dst || !src || src->heap_type == D3D12_HEAP_TYPE_READBACK || dst->heap_type == D3D12_HEAP_TYPE_UPLOAD
            || !d3d12_same_reference_use(dst, src))
        return E_INVALIDARG;
    return S_OK;
}

static HRESULT d3d12_footprint_region(const struct d3d12_runtime *runtime,
        const D3D12_PLACED_SUBRESOURCE_FOOTPRINT *placed, UINT64 buffer_size, struct d3d12_copy_region *region)
{
    const D3D12_SUBRESOURCE_FOOTPRINT *footprint = &placed->Footprint;
    UINT limit = footprint->Depth > 1 ? D3D12_REQ_TEXTURE3D_U_V_OR_W_DIMENSION : D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION;
    UINT64 row_bytes, rows;

    if (!runtime->unrestricted_copy_pitch && (placed->Offset % D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT
            || footprint->RowPitch % D3D12_TEXTURE_DATA_PITCH_ALIGNMENT))
        return E_INVALIDARG;
    if (footprint->Format == DXGI_FORMAT_UNKNOWN || !d3d12_runtime_known_format(footprint->Format)
            || !d3d12_format_get_info(footprint->Format, &region->format) || !region->format.block_bytes)
        return E_INVALIDARG;
    if (region->format.planes > 1 && !region->format.luma_bytes)
        return E_INVALIDARG;
    if (!footprint->Width || !footprint->Height || !footprint->Depth || footprint->Width > limit
            || footprint->Height > limit || footprint->Depth > D3D12_REQ_TEXTURE3D_U_V_OR_W_DIMENSION)
        return E_INVALIDARG;
    if (!d3d12_format_is_compressed(footprint->Format) && (footprint->Width % region->format.block_width
            || footprint->Height % region->format.block_height))
        return E_INVALIDARG;

    row_bytes = (UINT64)((footprint->Width + region->format.block_width - 1) / region->format.block_width)
            * region->format.block_bytes;
    rows = (UINT64)((footprint->Height + region->format.block_height - 1) / region->format.block_height)
            * footprint->Depth;
    if (region->format.luma_bytes)
        rows = rows * 3 / 2;
    if (footprint->RowPitch < row_bytes
            || !d3d12_range_fits(placed->Offset, (rows - 1) * footprint->RowPitch + row_bytes, buffer_size))
        return E_INVALIDARG;

    region->width = footprint->Width;
    region->height = footprint->Height;
    region->depth = footprint->Depth;
    region->samples = 1;
    region->quality = 0;
    region->family = d3d12_format_family(d3d12_format_is_depth(footprint->Format)
            ? (footprint->Format == DXGI_FORMAT_D16_UNORM ? DXGI_FORMAT_R16_TYPELESS : DXGI_FORMAT_R32_TYPELESS)
            : footprint->Format);
    return S_OK;
}

static HRESULT d3d12_copy_location_region(const struct d3d12_runtime *runtime, const D3D12_TEXTURE_COPY_LOCATION *location,
        const struct d3d12_runtime_list_resource *resource, struct d3d12_copy_region *region)
{
    const D3D12_RESOURCE_DESC *desc;
    UINT layers, mip, plane;

    if (!resource)
        return E_INVALIDARG;
    desc = resource->desc;
    if (location->Type == D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT)
        return d3d12_is_buffer(resource)
                ? d3d12_footprint_region(runtime, &location->PlacedFootprint, desc->Width, region) : E_INVALIDARG;
    if (location->Type != D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX || d3d12_is_buffer(resource)
            || location->SubresourceIndex >= d3d12_list_subresource_count(desc)
            || !d3d12_format_get_info(desc->Format, &region->format))
        return E_INVALIDARG;

    layers = desc->Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? 1 : desc->DepthOrArraySize;
    mip = location->SubresourceIndex % desc->MipLevels;
    plane = location->SubresourceIndex / (desc->MipLevels * layers);
    region->width = max(desc->Width >> mip, 1);
    region->height = max(desc->Height >> mip, 1);
    region->depth = desc->Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? d3d12_resource_volume_slices(desc, mip) : 1;
    region->samples = desc->SampleDesc.Count;
    region->quality = desc->SampleDesc.Quality;
    region->family = d3d12_format_family(desc->Format);
    if (region->format.planes > 1)
        d3d12_format_plane_layout(&region->format, plane, &region->width, &region->height,
                &region->format.block_bytes, &region->family);
    region->width = (region->width + region->format.block_width - 1) / region->format.block_width
            * region->format.block_width;
    region->height = (region->height + region->format.block_height - 1) / region->format.block_height
            * region->format.block_height;
    return S_OK;
}

static BOOL d3d12_block_copy(DXGI_FORMAT blocks, DXGI_FORMAT words)
{
    switch (blocks)
    {
        case DXGI_FORMAT_BC1_TYPELESS:
        case DXGI_FORMAT_BC4_TYPELESS:
            return words == DXGI_FORMAT_R16G16B16A16_TYPELESS || words == DXGI_FORMAT_R32G32_TYPELESS;
        case DXGI_FORMAT_BC2_TYPELESS:
        case DXGI_FORMAT_BC3_TYPELESS:
        case DXGI_FORMAT_BC5_TYPELESS:
        case DXGI_FORMAT_BC6H_TYPELESS:
        case DXGI_FORMAT_BC7_TYPELESS:
            return words == DXGI_FORMAT_R32G32B32A32_TYPELESS;
        case DXGI_FORMAT_R9G9B9E5_SHAREDEXP:
            return words == DXGI_FORMAT_R32_TYPELESS;
        default:
            return FALSE;
    }
}

static BOOL d3d12_region_fits(UINT offset, UINT64 size, UINT src_block, UINT dst_block, UINT64 limit)
{
    return d3d12_range_fits(offset, (size + src_block - 1) / src_block * dst_block, limit);
}

HRESULT d3d12_runtime_check_copy_texture(const struct d3d12_runtime *runtime, const D3D12_TEXTURE_COPY_LOCATION *dst,
        const struct d3d12_runtime_list_resource *dst_resource, UINT x, UINT y, UINT z,
        const D3D12_TEXTURE_COPY_LOCATION *src, const struct d3d12_runtime_list_resource *src_resource,
        const D3D12_BOX **box, BOOL *empty)
{
    struct d3d12_copy_region to = {0}, from = {0}, size;
    const D3D12_BOX *part = *box;
    UINT src_block_width, src_block_height, dst_block_width, dst_block_height;
    HRESULT hr;

    *empty = FALSE;
    if (!dst || !src)
        return E_INVALIDARG;
    if (FAILED(hr = d3d12_copy_location_region(runtime, dst, dst_resource, &to))
            || FAILED(hr = d3d12_copy_location_region(runtime, src, src_resource, &from)))
        return hr;
    if (src_resource->heap_type == D3D12_HEAP_TYPE_READBACK || dst_resource->heap_type == D3D12_HEAP_TYPE_UPLOAD
            || !d3d12_same_reference_use(dst_resource, src_resource))
        return E_INVALIDARG;
    if (from.samples != to.samples || (from.samples != 1 && from.quality != to.quality))
        return E_INVALIDARG;
    if (x % to.format.block_width || y % to.format.block_height)
        return E_INVALIDARG;
    if (part && (part->left >= part->right || part->top >= part->bottom || part->front >= part->back))
    {
        *empty = TRUE;
        return S_OK;
    }
    if (part && ((part->left | part->right) % from.format.block_width
            || (part->top | part->bottom) % from.format.block_height))
        return E_INVALIDARG;
    if (from.family != to.family && !d3d12_block_copy(from.family, to.family) && !d3d12_block_copy(to.family, from.family))
        return E_INVALIDARG;

    size = from;
    if (part)
    {
        size.width = part->right - part->left;
        size.height = part->bottom - part->top;
        size.depth = part->back - part->front;
    }
    src_block_width = from.family == to.family ? 1 : from.format.block_width;
    src_block_height = from.family == to.family ? 1 : from.format.block_height;
    dst_block_width = from.family == to.family ? 1 : to.format.block_width;
    dst_block_height = from.family == to.family ? 1 : to.format.block_height;
    if (!d3d12_region_fits(x, size.width, src_block_width, dst_block_width, to.width)
            || !d3d12_region_fits(y, size.height, src_block_height, dst_block_height, to.height)
            || !d3d12_range_fits(z, size.depth, to.depth))
        return E_INVALIDARG;
    if (part && (part->right > from.width || part->bottom > from.height || part->back > from.depth))
        return E_INVALIDARG;
    if (size.width == from.width && size.height == from.height && size.depth == from.depth)
        *box = part = NULL;
    if (runtime->sample_positions_tier == D3D12_PROGRAMMABLE_SAMPLE_POSITIONS_TIER_NOT_SUPPORTED
            && (((dst_resource->desc->Flags | src_resource->desc->Flags) & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)
            || to.samples != 1)
            && (part || x || y || z || size.width != to.width || size.height != to.height || size.depth != to.depth))
        return E_INVALIDARG;
    return S_OK;
}

static BOOL d3d12_feedback_format(DXGI_FORMAT format)
{
    return format == DXGI_FORMAT_SAMPLER_FEEDBACK_MIN_MIP_OPAQUE
            || format == DXGI_FORMAT_SAMPLER_FEEDBACK_MIP_REGION_USED_OPAQUE;
}

static HRESULT d3d12_check_feedback_resolve(const D3D12_RESOURCE_DESC *feedback, const D3D12_RESOURCE_DESC *map)
{
    if (!d3d12_feedback_format(feedback->Format) || (map->Format != DXGI_FORMAT_R8_UINT && map->Format != DXGI_FORMAT_UNKNOWN))
        return E_INVALIDARG;
    if (map->MipLevels != (feedback->Format == DXGI_FORMAT_SAMPLER_FEEDBACK_MIN_MIP_OPAQUE ? 1 : feedback->MipLevels))
        return E_INVALIDARG;
    if (map->DepthOrArraySize != feedback->DepthOrArraySize || map->SampleDesc.Count > 1 || map->SampleDesc.Quality)
        return E_INVALIDARG;
    return S_OK;
}

HRESULT d3d12_runtime_check_resolve(const struct d3d12_runtime *runtime, const struct d3d12_runtime_list_resource *dst,
        UINT dst_index, UINT x, UINT y, const struct d3d12_runtime_list_resource *src, UINT src_index,
        const D3D12_RECT *rect, DXGI_FORMAT format, D3D12_RESOLVE_MODE mode)
{
    const D3D12_RESOURCE_FLAGS single_use = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL
            | D3D12_RESOURCE_FLAG_VIDEO_DECODE_REFERENCE_ONLY | D3D12_RESOURCE_FLAG_VIDEO_ENCODE_REFERENCE_ONLY;
    const D3D12_RESOURCE_DESC *from, *to;
    UINT64 width, height;

    if (!dst || !src || src->heap_type == D3D12_HEAP_TYPE_READBACK || dst->heap_type == D3D12_HEAP_TYPE_UPLOAD)
        return E_INVALIDARG;
    to = dst->desc;
    from = src->desc;
    if (mode == D3D12_RESOLVE_MODE_ENCODE_SAMPLER_FEEDBACK)
        return d3d12_check_feedback_resolve(to, from);
    if (mode == D3D12_RESOLVE_MODE_DECODE_SAMPLER_FEEDBACK)
        return d3d12_check_feedback_resolve(from, to);

    if (to->Dimension != from->Dimension || dst_index >= d3d12_list_subresource_count(to)
            || src_index >= d3d12_list_subresource_count(from))
        return E_INVALIDARG;
    width = from->Width;
    height = from->Height;
    if (rect)
    {
        if (rect->left >= rect->right || rect->top >= rect->bottom)
            return E_INVALIDARG;
        width = (UINT)rect->right - (UINT)rect->left;
        height = (UINT)rect->bottom - (UINT)rect->top;
    }
    if (!d3d12_range_fits(x, width, to->Width) || !d3d12_range_fits(y, height, to->Height))
        return E_INVALIDARG;
    if (mode == D3D12_RESOLVE_MODE_DECOMPRESS ? to->SampleDesc.Count != from->SampleDesc.Count
            || to->SampleDesc.Quality != from->SampleDesc.Quality
            : to->SampleDesc.Count != 1 || from->SampleDesc.Count < 2)
        return E_INVALIDARG;

    if (format == DXGI_FORMAT_UNKNOWN || !d3d12_runtime_known_format(format)
            || d3d12_format_family(format) != d3d12_format_family(to->Format)
            || d3d12_format_family(format) != d3d12_format_family(from->Format))
        return E_INVALIDARG;
    if (mode < D3D12_RESOLVE_MODE_AVERAGE)
    {
        if (!d3d12_runtime_format_allows(format, D3D12_FORMAT_SUPPORT1_RENDER_TARGET)
                && !d3d12_runtime_format_allows(format, D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL)
                && format != DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS && format != DXGI_FORMAT_X32_TYPELESS_G8X24_UINT
                && format != DXGI_FORMAT_R24_UNORM_X8_TYPELESS && format != DXGI_FORMAT_X24_TYPELESS_G8_UINT)
            return E_INVALIDARG;
    }
    else if (d3d12_format_is_typeless(format)
            || !d3d12_runtime_format_allows(format, D3D12_FORMAT_SUPPORT1_MULTISAMPLE_RESOLVE))
        return E_INVALIDARG;
    if (runtime->sample_positions_tier == D3D12_PROGRAMMABLE_SAMPLE_POSITIONS_TIER_NOT_SUPPORTED
            && ((to->Flags | from->Flags) & single_use))
        return E_INVALIDARG;
    return S_OK;
}

static BOOL d3d12_argument_buffer(const struct d3d12_runtime_list_resource *buffer, UINT64 offset, UINT64 size)
{
    return buffer && d3d12_is_buffer(buffer) && buffer->heap_type != D3D12_HEAP_TYPE_READBACK
            && d3d12_range_fits(offset, size, buffer->desc->Width);
}

HRESULT d3d12_runtime_check_execute_indirect(D3D12_COMMAND_LIST_TYPE type, const D3D12_COMMAND_SIGNATURE_DESC *signature,
        UINT max_count, const struct d3d12_runtime_list_resource *arguments, UINT64 offset,
        const struct d3d12_runtime_list_resource *count, UINT64 count_offset)
{
    D3D12_INDIRECT_ARGUMENT_TYPE action = signature->pArgumentDescs[signature->NumArgumentDescs - 1].Type;

    if (type == D3D12_COMMAND_LIST_TYPE_BUNDLE && (count || signature->NumArgumentDescs != 1))
        return E_INVALIDARG;
    if ((offset | count_offset) % sizeof(UINT))
        return E_INVALIDARG;
    if (!d3d12_argument_buffer(arguments, offset, (UINT64)signature->ByteStride * max_count))
        return E_INVALIDARG;
    if (count ? !d3d12_argument_buffer(count, count_offset, sizeof(UINT)) : count_offset != 0)
        return E_INVALIDARG;
    if (type == D3D12_COMMAND_LIST_TYPE_COMPUTE && (action == D3D12_INDIRECT_ARGUMENT_TYPE_DRAW
            || action == D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED || action == D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_MESH))
        return E_INVALIDARG;
    return S_OK;
}

struct d3d12_query_rule
{
    UINT first;
    UINT last;
    UINT bytes;
    UINT lists;
};

static BOOL d3d12_query_rule(UINT heap_type, D3D12_COMMAND_LIST_TYPE list_type, UINT type, struct d3d12_query_rule *rule)
{
    static const struct d3d12_query_rule rules[] =
    {
        {D3D12_QUERY_TYPE_OCCLUSION, D3D12_QUERY_TYPE_BINARY_OCCLUSION, sizeof(UINT64),
                D3D12_LIST_TYPE(DIRECT)},
        {D3D12_QUERY_TYPE_TIMESTAMP, D3D12_QUERY_TYPE_TIMESTAMP, sizeof(UINT64),
                D3D12_LIST_TYPE(DIRECT) | D3D12_LIST_TYPE(COMPUTE)},
        {D3D12_QUERY_TYPE_PIPELINE_STATISTICS, D3D12_QUERY_TYPE_PIPELINE_STATISTICS,
                sizeof(D3D12_QUERY_DATA_PIPELINE_STATISTICS), D3D12_LIST_TYPE(DIRECT)},
        {D3D12_QUERY_TYPE_SO_STATISTICS_STREAM0, D3D12_QUERY_TYPE_SO_STATISTICS_STREAM3,
                sizeof(D3D12_QUERY_DATA_SO_STATISTICS), D3D12_LIST_TYPE(DIRECT)},
        {D3D12_QUERY_TYPE_VIDEO_DECODE_STATISTICS, D3D12_QUERY_TYPE_VIDEO_DECODE_STATISTICS, 0x20, 0},
        {D3D12_QUERY_TYPE_TIMESTAMP, D3D12_QUERY_TYPE_TIMESTAMP, sizeof(UINT64), D3D12_LIST_TYPE(COPY)},
        {1, 0, 0, 0},
        {D3D12_QUERY_TYPE_PIPELINE_STATISTICS1, D3D12_QUERY_TYPE_PIPELINE_STATISTICS1,
                sizeof(D3D12_QUERY_DATA_PIPELINE_STATISTICS1), D3D12_LIST_TYPE(DIRECT)},
    };

    if (heap_type >= ARRAYSIZE(rules))
        return FALSE;
    *rule = rules[heap_type];
    return type >= rule->first && type <= rule->last && (rule->lists & (1u << list_type));
}

HRESULT d3d12_runtime_check_query(D3D12_COMMAND_LIST_TYPE list_type, const D3D12_QUERY_HEAP_DESC *heap,
        D3D12_QUERY_TYPE type, UINT index, BOOL begin)
{
    struct d3d12_query_rule rule;

    if (!heap || index >= heap->Count || !d3d12_query_rule(heap->Type, list_type, type, &rule))
        return E_INVALIDARG;
    if (begin && type == D3D12_QUERY_TYPE_TIMESTAMP)
        return E_INVALIDARG;
    return S_OK;
}

HRESULT d3d12_runtime_check_resolve_query(D3D12_COMMAND_LIST_TYPE list_type, const D3D12_QUERY_HEAP_DESC *heap,
        D3D12_QUERY_TYPE type, UINT start, UINT count, const struct d3d12_runtime_list_resource *buffer, UINT64 offset)
{
    struct d3d12_query_rule rule;

    if (!heap || !d3d12_query_rule(heap->Type, list_type, type, &rule) || !d3d12_range_fits(start, count, heap->Count))
        return E_INVALIDARG;
    if (!buffer || !d3d12_is_buffer(buffer) || buffer->heap_type == D3D12_HEAP_TYPE_UPLOAD || offset % sizeof(UINT64)
            || !d3d12_range_fits(offset, (UINT64)count * rule.bytes, buffer->desc->Width))
        return E_INVALIDARG;
    return S_OK;
}

HRESULT d3d12_runtime_check_predication(const struct d3d12_runtime_list_resource *buffer, UINT64 offset,
        D3D12_PREDICATION_OP operation)
{
    if (!buffer)
        return offset || operation != D3D12_PREDICATION_OP_EQUAL_ZERO ? E_INVALIDARG : S_OK;
    if ((UINT)operation > D3D12_PREDICATION_OP_NOT_EQUAL_ZERO || offset % sizeof(UINT64)
            || !d3d12_argument_buffer(buffer, offset, sizeof(UINT64)))
        return E_INVALIDARG;
    return S_OK;
}

HRESULT d3d12_runtime_check_discard(const struct d3d12_runtime_list_resource *resource, const D3D12_DISCARD_REGION *region)
{
    if (!region)
        return S_OK;
    if (!d3d12_range_fits(region->FirstSubresource, region->NumSubresources, d3d12_list_subresource_count(resource->desc)))
        return E_INVALIDARG;
    if (region->NumRects && ((region->NumSubresources > 1 && resource->desc->MipLevels > 1)
            || (!d3d12_is_buffer(resource) && resource->desc->Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D)))
        return E_INVALIDARG;
    return S_OK;
}

static BOOL d3d12_video_supported(const struct d3d12_runtime *runtime)
{
    static const D3D12_COMMAND_LIST_TYPE types[] = {D3D12_COMMAND_LIST_TYPE_VIDEO_DECODE,
            D3D12_COMMAND_LIST_TYPE_VIDEO_PROCESS, D3D12_COMMAND_LIST_TYPE_VIDEO_ENCODE};
    UINT i;

    for (i = 0; runtime->callbacks->video_list_type_supported && i < ARRAYSIZE(types); ++i)
    {
        if (runtime->callbacks->video_list_type_supported(runtime->context, types[i], TRUE))
            return TRUE;
    }
    return FALSE;
}

static BOOL d3d12_list_state_allowed(const struct d3d12_runtime *runtime, D3D12_COMMAND_LIST_TYPE type,
        D3D12_RESOURCE_STATES state)
{
    switch (type)
    {
        case D3D12_COMMAND_LIST_TYPE_COPY:
            return !(state & ~(D3D12_RESOURCE_STATE_COPY_DEST | D3D12_RESOURCE_STATE_COPY_SOURCE));
        case D3D12_COMMAND_LIST_TYPE_COMPUTE:
            return !(state & ~d3d12_compute_states);
        default:
            return !(state & ~(d3d12_graphics_states | d3d12_video_states))
                    && (!(state & d3d12_video_states) || d3d12_video_supported(runtime));
    }
}

static BOOL d3d12_resource_state_allowed(const struct d3d12_runtime *runtime,
        const struct d3d12_runtime_list_resource *resource, D3D12_RESOURCE_STATES state)
{
    const D3D12_RESOURCE_DESC *desc = resource->desc;
    BOOL buffer = d3d12_is_buffer(resource);

    if (state == D3D12_RESOURCE_STATE_COMMON)
        return TRUE;
    if ((state & (state - 1)) && (state & d3d12_write_states))
        return FALSE;
    if (resource->heap_type == D3D12_HEAP_TYPE_READBACK && state != D3D12_RESOURCE_STATE_COPY_DEST)
        return FALSE;
    if (resource->heap_type == D3D12_HEAP_TYPE_UPLOAD && (state & ~D3D12_RESOURCE_STATE_GENERIC_READ))
        return FALSE;
    if (buffer && (state & (D3D12_RESOURCE_STATE_RENDER_TARGET | D3D12_RESOURCE_STATE_DEPTH_WRITE
            | D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_RESOLVE_DEST | D3D12_RESOURCE_STATE_RESOLVE_SOURCE)))
        return FALSE;
    if (!buffer && state != D3D12_RESOURCE_STATE_GENERIC_READ && (state & (D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER
            | D3D12_RESOURCE_STATE_INDEX_BUFFER | D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT
            | D3D12_RESOURCE_STATE_STREAM_OUT)))
        return FALSE;
    if (((state & D3D12_RESOURCE_STATE_RENDER_TARGET) && !(desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET))
            || ((state & D3D12_RESOURCE_STATE_UNORDERED_ACCESS)
            && !(desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))
            || ((state & (D3D12_RESOURCE_STATE_DEPTH_WRITE | D3D12_RESOURCE_STATE_DEPTH_READ))
            && !(desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL))
            || (state != D3D12_RESOURCE_STATE_GENERIC_READ && (state & D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE)
            && (desc->Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE)))
        return FALSE;
    if ((state & D3D12_RESOURCE_STATE_RESOLVE_DEST) && desc->SampleDesc.Count != 1
            && runtime->sample_positions_tier == D3D12_PROGRAMMABLE_SAMPLE_POSITIONS_TIER_NOT_SUPPORTED)
        return FALSE;
    if ((desc->Flags & D3D12_RESOURCE_FLAG_VIDEO_DECODE_REFERENCE_ONLY)
            && (state & ~(D3D12_RESOURCE_STATE_VIDEO_DECODE_WRITE | D3D12_RESOURCE_STATE_VIDEO_DECODE_READ
            | D3D12_RESOURCE_STATE_COPY_SOURCE | D3D12_RESOURCE_STATE_COPY_DEST)))
        return FALSE;
    if ((desc->Flags & D3D12_RESOURCE_FLAG_VIDEO_ENCODE_REFERENCE_ONLY)
            && (state & ~(D3D12_RESOURCE_STATE_VIDEO_ENCODE_WRITE | D3D12_RESOURCE_STATE_VIDEO_ENCODE_READ
            | D3D12_RESOURCE_STATE_COPY_SOURCE | D3D12_RESOURCE_STATE_COPY_DEST)))
        return FALSE;
    return TRUE;
}

static HRESULT d3d12_check_transition(const struct d3d12_runtime *runtime, D3D12_COMMAND_LIST_TYPE type,
        D3D12_RESOURCE_BARRIER_FLAGS flags, const D3D12_RESOURCE_TRANSITION_BARRIER *barrier,
        const struct d3d12_runtime_list_resource *resource)
{
    if (!resource || (barrier->Subresource != D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES
            && barrier->Subresource >= d3d12_list_subresource_count(resource->desc)))
        return E_INVALIDARG;
    if (barrier->StateBefore == barrier->StateAfter)
        return E_INVALIDARG;
    if ((barrier->StateBefore | barrier->StateAfter) & D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE)
        return E_INVALIDARG;
    if (flags == D3D12_RESOURCE_BARRIER_FLAG_END_ONLY)
        return S_OK;
    if (!d3d12_list_state_allowed(runtime, type, barrier->StateBefore)
            || !d3d12_list_state_allowed(runtime, type, barrier->StateAfter)
            || !d3d12_resource_state_allowed(runtime, resource, barrier->StateBefore)
            || !d3d12_resource_state_allowed(runtime, resource, barrier->StateAfter))
        return E_INVALIDARG;
    return S_OK;
}

static HRESULT d3d12_check_aliasing(const struct d3d12_runtime_list_resource *before,
        const struct d3d12_runtime_list_resource *after)
{
    if ((before && before->committed) || (after && after->committed))
        return E_INVALIDARG;
    if (!before || !after || !before->heap || !after->heap)
        return S_OK;
    if (before->heap != after->heap || after->heap_offset >= before->heap_offset + before->heap_size
            || before->heap_offset >= after->heap_offset + after->heap_size)
        return E_INVALIDARG;
    return S_OK;
}

HRESULT d3d12_runtime_check_barrier(const struct d3d12_runtime *runtime, D3D12_COMMAND_LIST_TYPE type,
        const D3D12_RESOURCE_BARRIER *barrier, const struct d3d12_runtime_list_resource *first,
        const struct d3d12_runtime_list_resource *second)
{
    switch (barrier->Type)
    {
        case D3D12_RESOURCE_BARRIER_TYPE_TRANSITION:
            if (barrier->Flags != D3D12_RESOURCE_BARRIER_FLAG_NONE && barrier->Flags != D3D12_RESOURCE_BARRIER_FLAG_BEGIN_ONLY
                    && barrier->Flags != D3D12_RESOURCE_BARRIER_FLAG_END_ONLY)
                return E_INVALIDARG;
            return d3d12_check_transition(runtime, type, barrier->Flags, &barrier->Transition, first);
        case D3D12_RESOURCE_BARRIER_TYPE_ALIASING:
            return barrier->Flags ? E_INVALIDARG : d3d12_check_aliasing(first, second);
        case D3D12_RESOURCE_BARRIER_TYPE_UAV:
            return barrier->Flags || (first && !(first->desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))
                    ? E_INVALIDARG : S_OK;
        default:
            return E_INVALIDARG;
    }
}

HRESULT d3d12_runtime_check_set_heaps(UINT count, const D3D12_DESCRIPTOR_HEAP_DESC *const *heaps)
{
    UINT types = 0, i;

    for (i = 0; i < count; ++i)
    {
        if (!heaps[i] || heaps[i]->Type > D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER || (types & (1u << heaps[i]->Type))
                || !(heaps[i]->Flags & D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE))
            return E_INVALIDARG;
        types |= 1u << heaps[i]->Type;
    }
    return S_OK;
}
