/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared validation of resource views and samplers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "runtime_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(d3d12);

static void d3d12_runtime_invalid_view(const struct d3d12_runtime *runtime, const char *kind)
{
    WARN("Invalid %s description.\n", kind);
    d3d12_runtime_remove_device(runtime, DXGI_ERROR_INVALID_CALL);
}

static BOOL d3d12_view_castable(const struct d3d12_runtime_resource *resource, DXGI_FORMAT view, UINT plane)
{
    DXGI_FORMAT format = resource->desc.Format, family = d3d12_format_family(format);

    /* TODO: check the view format against the castable formats and the formats a video resource may be viewed as */
    if (resource->castable || d3d12_format_is_planar_video(format) || d3d12_format_is_packed_video(format)) return TRUE;
    if (family == DXGI_FORMAT_R32G8X24_TYPELESS)
        return view == (plane ? DXGI_FORMAT_X32_TYPELESS_G8X24_UINT : DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS) && plane < 2;
    if (family == DXGI_FORMAT_R24G8_TYPELESS)
        return view == (plane ? DXGI_FORMAT_X24_TYPELESS_G8_UINT : DXGI_FORMAT_R24_UNORM_X8_TYPELESS) && plane < 2;
    if (plane) return FALSE;
    if (view == format) return TRUE;
    if (d3d12_format_family(view) != family) return FALSE;
    return d3d12_format_is_typeless(format) || d3d12_format_is_float(view) == d3d12_format_is_float(format);
}

/* Only the 2D views name a plane; in the others the format selects it */
static UINT d3d12_view_plane(DXGI_FORMAT view)
{
    return view == DXGI_FORMAT_X24_TYPELESS_G8_UINT || view == DXGI_FORMAT_X32_TYPELESS_G8X24_UINT;
}

static BOOL d3d12_valid_component_mapping(UINT mapping)
{
    if (mapping & ~((D3D12_SHADER_COMPONENT_MAPPING_ALWAYS_SET_BIT_AVOIDING_ZEROMEM_MISTAKES << 1) - 1)) return FALSE;
    if (!(mapping & D3D12_SHADER_COMPONENT_MAPPING_ALWAYS_SET_BIT_AVOIDING_ZEROMEM_MISTAKES)) return FALSE;
    for (UINT i = 0; i < 4; ++i)
    {
        if (D3D12_DECODE_SHADER_4_COMPONENT_MAPPING(i, mapping) > D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1)
            return FALSE;
    }
    return TRUE;
}

static BOOL d3d12_valid_subresource_range(UINT first, UINT count, UINT total)
{
    if (first >= total) return FALSE;
    return count == UINT_MAX || (count && count <= total - first);
}

static BOOL d3d12_valid_buffer_srv(const struct d3d12_runtime_resource *resource,
        const D3D12_SHADER_RESOURCE_VIEW_DESC *desc)
{
    const D3D12_BUFFER_SRV *buffer = &desc->Buffer;
    struct d3d12_format_info info = {0};
    UINT64 count;
    UINT size;

    if (buffer->Flags & ~D3D12_BUFFER_SRV_FLAG_RAW) return FALSE;
    if (buffer->StructureByteStride)
    {
        if (desc->Format || (buffer->Flags & D3D12_BUFFER_SRV_FLAG_RAW)
                || desc->Shader4ComponentMapping != D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING)
            return FALSE;
        size = buffer->StructureByteStride;
    }
    else if (buffer->Flags & D3D12_BUFFER_SRV_FLAG_RAW)
    {
        if (desc->Format != DXGI_FORMAT_R32_TYPELESS || buffer->FirstElement % 4) return FALSE;
        size = sizeof(UINT);
    }
    else
    {
        if (!d3d12_format_is_shader_view(desc->Format) || d3d12_format_is_compressed(desc->Format)) return FALSE;
        size = d3d12_format_get_info(desc->Format, &info) && info.planes == 1 ? info.block_bytes : 0;
    }
    if (!resource) return TRUE;
    if (resource->desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER || !buffer->NumElements) return FALSE;
    /* TODO: check the range of a buffer view whose format has no fixed element size */
    if (!size) return TRUE;
    count = resource->desc.Width / size;
    return buffer->FirstElement <= count && buffer->NumElements <= count - buffer->FirstElement;
}

static BOOL d3d12_valid_srv(const struct d3d12_runtime *runtime, const struct d3d12_runtime_resource *resource,
        const D3D12_SHADER_RESOURCE_VIEW_DESC *desc)
{
    D3D12_RESOURCE_DIMENSION dimension;
    DXGI_FORMAT format;
    UINT mips, layers;

    if (resource && (resource->desc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE)) return FALSE;
    if (!desc)
        return resource && resource->desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER
                && d3d12_format_is_shader_view(resource->desc.Format);
    if (!d3d12_valid_component_mapping(desc->Shader4ComponentMapping)) return FALSE;
    switch (desc->ViewDimension)
    {
        case D3D12_SRV_DIMENSION_BUFFER:
            return d3d12_valid_buffer_srv(resource, desc);
        case D3D12_SRV_DIMENSION_TEXTURE1D: case D3D12_SRV_DIMENSION_TEXTURE1DARRAY:
            dimension = D3D12_RESOURCE_DIMENSION_TEXTURE1D;
            break;
        case D3D12_SRV_DIMENSION_TEXTURE2D: case D3D12_SRV_DIMENSION_TEXTURE2DARRAY:
        case D3D12_SRV_DIMENSION_TEXTURE2DMS: case D3D12_SRV_DIMENSION_TEXTURE2DMSARRAY:
        case D3D12_SRV_DIMENSION_TEXTURECUBE: case D3D12_SRV_DIMENSION_TEXTURECUBEARRAY:
            dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            break;
        case D3D12_SRV_DIMENSION_TEXTURE3D:
            dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D;
            break;
        case D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE:
            return runtime->raytracing_tier && !resource && !desc->Format
                    && desc->Shader4ComponentMapping == D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING
                    && !(desc->RaytracingAccelerationStructure.Location % D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT);
        default:
            return FALSE;
    }
    format = desc->Format;
    if (!format && resource) format = resource->desc.Format;
    if (!d3d12_format_is_shader_view(format)) return FALSE;
    if (!resource) return TRUE;
    if (resource->desc.Dimension != dimension) return FALSE;
    mips = d3d12_resource_mip_levels(&resource->desc);
    layers = dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? 1 : resource->desc.DepthOrArraySize;
    switch (desc->ViewDimension)
    {
        case D3D12_SRV_DIMENSION_TEXTURE1D:
            return d3d12_view_castable(resource, format, d3d12_view_plane(format))
                    && d3d12_valid_subresource_range(desc->Texture1D.MostDetailedMip, desc->Texture1D.MipLevels, mips);
        case D3D12_SRV_DIMENSION_TEXTURE1DARRAY:
            return d3d12_view_castable(resource, format, d3d12_view_plane(format))
                    && d3d12_valid_subresource_range(desc->Texture1DArray.MostDetailedMip,
                    desc->Texture1DArray.MipLevels, mips)
                    && d3d12_valid_subresource_range(desc->Texture1DArray.FirstArraySlice,
                    desc->Texture1DArray.ArraySize, layers);
        case D3D12_SRV_DIMENSION_TEXTURE2D:
            return d3d12_view_castable(resource, format, desc->Texture2D.PlaneSlice)
                    && d3d12_valid_subresource_range(desc->Texture2D.MostDetailedMip, desc->Texture2D.MipLevels, mips);
        case D3D12_SRV_DIMENSION_TEXTURE2DARRAY:
            return d3d12_view_castable(resource, format, desc->Texture2DArray.PlaneSlice)
                    && d3d12_valid_subresource_range(desc->Texture2DArray.MostDetailedMip,
                    desc->Texture2DArray.MipLevels, mips)
                    && d3d12_valid_subresource_range(desc->Texture2DArray.FirstArraySlice,
                    desc->Texture2DArray.ArraySize, layers);
        case D3D12_SRV_DIMENSION_TEXTURE2DMS:
            return d3d12_view_castable(resource, format, d3d12_view_plane(format));
        case D3D12_SRV_DIMENSION_TEXTURE2DMSARRAY:
            return d3d12_view_castable(resource, format, d3d12_view_plane(format))
                    && d3d12_valid_subresource_range(desc->Texture2DMSArray.FirstArraySlice,
                    desc->Texture2DMSArray.ArraySize, layers);
        case D3D12_SRV_DIMENSION_TEXTURE3D:
            return d3d12_view_castable(resource, format, d3d12_view_plane(format))
                    && d3d12_valid_subresource_range(desc->Texture3D.MostDetailedMip, desc->Texture3D.MipLevels, mips);
        case D3D12_SRV_DIMENSION_TEXTURECUBE:
            return d3d12_view_castable(resource, format, d3d12_view_plane(format))
                    && d3d12_valid_subresource_range(desc->TextureCube.MostDetailedMip, desc->TextureCube.MipLevels,
                    mips);
        default:
            break;
    }
    if (!d3d12_view_castable(resource, format, d3d12_view_plane(format))
            || !d3d12_valid_subresource_range(desc->TextureCubeArray.MostDetailedMip,
            desc->TextureCubeArray.MipLevels, mips)
            || desc->TextureCubeArray.First2DArrayFace >= layers)
        return FALSE;
    layers = (layers - desc->TextureCubeArray.First2DArrayFace) / 6;
    return layers && (desc->TextureCubeArray.NumCubes == UINT_MAX || (desc->TextureCubeArray.NumCubes
            && desc->TextureCubeArray.NumCubes <= layers));
}

static BOOL d3d12_format_is_unordered_access(DXGI_FORMAT format)
{
    return d3d12_format_is_shader_view(format) && !d3d12_format_is_srgb(format) && !d3d12_format_is_compressed(format);
}

static BOOL d3d12_unordered_access_castable(const struct d3d12_runtime *runtime,
        const struct d3d12_runtime_resource *resource, DXGI_FORMAT view, UINT plane)
{
    DXGI_FORMAT family = d3d12_format_family(resource->desc.Format);

    if (!plane && (view == DXGI_FORMAT_R32_UINT || view == DXGI_FORMAT_R32_SINT || view == DXGI_FORMAT_R32_FLOAT)
            && (family == DXGI_FORMAT_R10G10B10A2_TYPELESS || family == DXGI_FORMAT_R8G8B8A8_TYPELESS
            || family == DXGI_FORMAT_B8G8R8A8_TYPELESS || family == DXGI_FORMAT_B8G8R8X8_TYPELESS
            || family == DXGI_FORMAT_R16G16_TYPELESS))
        return TRUE;
    if (family == DXGI_FORMAT_R32G8X24_TYPELESS)
        return !plane && view == DXGI_FORMAT_R32G32_UINT && runtime->depth_stencil_interleaved;
    return d3d12_view_castable(resource, view, plane);
}

static BOOL d3d12_valid_buffer_uav(const struct d3d12_runtime_resource *resource, const struct d3d12_runtime_resource *counter,
        const D3D12_UNORDERED_ACCESS_VIEW_DESC *desc)
{
    const D3D12_BUFFER_UAV *buffer = &desc->Buffer;
    struct d3d12_format_info info = {0};
    UINT64 count;
    UINT size;

    if (buffer->Flags & ~D3D12_BUFFER_UAV_FLAG_RAW) return FALSE;
    if (buffer->StructureByteStride)
    {
        if (desc->Format || (buffer->Flags & D3D12_BUFFER_UAV_FLAG_RAW)) return FALSE;
        size = buffer->StructureByteStride;
    }
    else if (buffer->Flags & D3D12_BUFFER_UAV_FLAG_RAW)
    {
        if (desc->Format != DXGI_FORMAT_R32_TYPELESS || buffer->FirstElement % 4) return FALSE;
        size = sizeof(UINT);
    }
    else
    {
        if (!d3d12_format_is_unordered_access(desc->Format)) return FALSE;
        size = d3d12_format_get_info(desc->Format, &info) && info.planes == 1 ? info.block_bytes : 0;
    }
    if (counter)
    {
        if (!buffer->StructureByteStride || counter->desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER
                || buffer->CounterOffsetInBytes % D3D12_UAV_COUNTER_PLACEMENT_ALIGNMENT
                || buffer->CounterOffsetInBytes >= counter->desc.Width
                || counter->desc.Width - buffer->CounterOffsetInBytes < sizeof(UINT))
            return FALSE;
    }
    else if (buffer->CounterOffsetInBytes)
    {
        return FALSE;
    }
    if (!resource) return TRUE;
    if (resource->desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER || !buffer->NumElements) return FALSE;
    /* TODO: check the range of a buffer view whose format has no fixed element size */
    if (!size) return TRUE;
    count = resource->desc.Width / size;
    return buffer->FirstElement <= count && buffer->NumElements <= count - buffer->FirstElement;
}

static BOOL d3d12_valid_uav(const struct d3d12_runtime *runtime, const struct d3d12_runtime_resource *resource,
        const struct d3d12_runtime_resource *counter,
        const D3D12_UNORDERED_ACCESS_VIEW_DESC *desc)
{
    D3D12_RESOURCE_DIMENSION dimension;
    DXGI_FORMAT format;
    UINT mips, layers;

    if (resource && !(resource->desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS)) return FALSE;
    if (!desc)
        return resource && resource->desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER
                && d3d12_format_is_unordered_access(resource->desc.Format);
    switch (desc->ViewDimension)
    {
        case D3D12_UAV_DIMENSION_BUFFER:
            return d3d12_valid_buffer_uav(resource, counter, desc);
        case D3D12_UAV_DIMENSION_TEXTURE1D: case D3D12_UAV_DIMENSION_TEXTURE1DARRAY:
            dimension = D3D12_RESOURCE_DIMENSION_TEXTURE1D;
            break;
        case D3D12_UAV_DIMENSION_TEXTURE2D: case D3D12_UAV_DIMENSION_TEXTURE2DARRAY:
        case D3D12_UAV_DIMENSION_TEXTURE2DMS: case D3D12_UAV_DIMENSION_TEXTURE2DMSARRAY:
            dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            break;
        case D3D12_UAV_DIMENSION_TEXTURE3D:
            dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D;
            break;
        default:
            return FALSE;
    }
    format = desc->Format;
    if (!format && resource) format = resource->desc.Format;
    if (counter || !d3d12_format_is_unordered_access(format)) return FALSE;
    if (!resource) return TRUE;
    if (resource->desc.Dimension != dimension) return FALSE;
    mips = d3d12_resource_mip_levels(&resource->desc);
    layers = resource->desc.DepthOrArraySize;
    switch (desc->ViewDimension)
    {
        case D3D12_UAV_DIMENSION_TEXTURE1D:
            return d3d12_unordered_access_castable(runtime, resource, format, 0) && desc->Texture1D.MipSlice < mips;
        case D3D12_UAV_DIMENSION_TEXTURE1DARRAY:
            return d3d12_unordered_access_castable(runtime, resource, format, 0) && desc->Texture1DArray.MipSlice < mips
                    && d3d12_valid_subresource_range(desc->Texture1DArray.FirstArraySlice,
                    desc->Texture1DArray.ArraySize, layers);
        case D3D12_UAV_DIMENSION_TEXTURE2D:
            return d3d12_unordered_access_castable(runtime, resource, format, desc->Texture2D.PlaneSlice)
                    && desc->Texture2D.MipSlice < mips;
        case D3D12_UAV_DIMENSION_TEXTURE2DARRAY:
            return d3d12_unordered_access_castable(runtime, resource, format, desc->Texture2DArray.PlaneSlice)
                    && desc->Texture2DArray.MipSlice < mips
                    && d3d12_valid_subresource_range(desc->Texture2DArray.FirstArraySlice,
                    desc->Texture2DArray.ArraySize, layers);
        case D3D12_UAV_DIMENSION_TEXTURE2DMS:
            return d3d12_unordered_access_castable(runtime, resource, format, 0);
        case D3D12_UAV_DIMENSION_TEXTURE2DMSARRAY:
            return d3d12_unordered_access_castable(runtime, resource, format, 0)
                    && d3d12_valid_subresource_range(desc->Texture2DMSArray.FirstArraySlice,
                    desc->Texture2DMSArray.ArraySize, layers);
        default:
            break;
    }
    return d3d12_unordered_access_castable(runtime, resource, format, 0) && desc->Texture3D.MipSlice < mips
            && d3d12_valid_subresource_range(desc->Texture3D.FirstWSlice, desc->Texture3D.WSize,
            d3d12_resource_volume_slices(&resource->desc, desc->Texture3D.MipSlice));
}

static BOOL d3d12_format_is_render_target(DXGI_FORMAT format)
{
    return d3d12_format_is_shader_view(format) && !d3d12_format_is_compressed(format);
}

static BOOL d3d12_valid_rtv(const struct d3d12_runtime_resource *resource, const D3D12_RENDER_TARGET_VIEW_DESC *desc)
{
    D3D12_RESOURCE_DIMENSION dimension;
    DXGI_FORMAT format;
    UINT mips, layers;

    if (resource && !(resource->desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)) return FALSE;
    if (!desc) return resource && d3d12_format_is_render_target(resource->desc.Format);
    switch (desc->ViewDimension)
    {
        case D3D12_RTV_DIMENSION_BUFFER:
            dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            break;
        case D3D12_RTV_DIMENSION_TEXTURE1D: case D3D12_RTV_DIMENSION_TEXTURE1DARRAY:
            dimension = D3D12_RESOURCE_DIMENSION_TEXTURE1D;
            break;
        case D3D12_RTV_DIMENSION_TEXTURE2D: case D3D12_RTV_DIMENSION_TEXTURE2DARRAY:
        case D3D12_RTV_DIMENSION_TEXTURE2DMS: case D3D12_RTV_DIMENSION_TEXTURE2DMSARRAY:
            dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            break;
        case D3D12_RTV_DIMENSION_TEXTURE3D:
            dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D;
            break;
        default:
            return FALSE;
    }
    format = desc->Format;
    if (!format && resource) format = resource->desc.Format;
    if (!d3d12_format_is_render_target(format)) return FALSE;
    if (!resource) return TRUE;
    if (resource->desc.Dimension != dimension) return FALSE;
    mips = d3d12_resource_mip_levels(&resource->desc);
    layers = resource->desc.DepthOrArraySize;
    switch (desc->ViewDimension)
    {
        case D3D12_RTV_DIMENSION_BUFFER:
            return TRUE;
        case D3D12_RTV_DIMENSION_TEXTURE1D:
            return d3d12_view_castable(resource, format, 0) && desc->Texture1D.MipSlice < mips;
        case D3D12_RTV_DIMENSION_TEXTURE1DARRAY:
            return d3d12_view_castable(resource, format, 0) && desc->Texture1DArray.MipSlice < mips
                    && d3d12_valid_subresource_range(desc->Texture1DArray.FirstArraySlice,
                    desc->Texture1DArray.ArraySize, layers);
        case D3D12_RTV_DIMENSION_TEXTURE2D:
            return d3d12_view_castable(resource, format, desc->Texture2D.PlaneSlice) && desc->Texture2D.MipSlice < mips;
        case D3D12_RTV_DIMENSION_TEXTURE2DARRAY:
            return d3d12_view_castable(resource, format, desc->Texture2DArray.PlaneSlice)
                    && desc->Texture2DArray.MipSlice < mips
                    && d3d12_valid_subresource_range(desc->Texture2DArray.FirstArraySlice,
                    desc->Texture2DArray.ArraySize, layers);
        case D3D12_RTV_DIMENSION_TEXTURE2DMS:
            return d3d12_view_castable(resource, format, 0);
        case D3D12_RTV_DIMENSION_TEXTURE2DMSARRAY:
            return d3d12_view_castable(resource, format, 0)
                    && d3d12_valid_subresource_range(desc->Texture2DMSArray.FirstArraySlice,
                    desc->Texture2DMSArray.ArraySize, layers);
        default:
            break;
    }
    return d3d12_view_castable(resource, format, 0) && desc->Texture3D.MipSlice < mips
            && d3d12_valid_subresource_range(desc->Texture3D.FirstWSlice, desc->Texture3D.WSize,
            d3d12_resource_volume_slices(&resource->desc, desc->Texture3D.MipSlice));
}

static BOOL d3d12_valid_dsv(const struct d3d12_runtime_resource *resource, const D3D12_DEPTH_STENCIL_VIEW_DESC *desc)
{
    DXGI_FORMAT format;
    UINT mips, layers;

    if (resource && !(resource->desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)) return FALSE;
    if (!desc) return resource && d3d12_format_is_depth(resource->desc.Format);
    if (desc->Flags & ~(D3D12_DSV_FLAG_READ_ONLY_DEPTH | D3D12_DSV_FLAG_READ_ONLY_STENCIL)) return FALSE;
    if (desc->ViewDimension < D3D12_DSV_DIMENSION_TEXTURE1D || desc->ViewDimension > D3D12_DSV_DIMENSION_TEXTURE2DMSARRAY)
        return FALSE;
    format = desc->Format;
    if (!format && resource) format = resource->desc.Format;
    if (!d3d12_format_is_depth(format)) return FALSE;
    if ((desc->Flags & D3D12_DSV_FLAG_READ_ONLY_STENCIL) && format != DXGI_FORMAT_D24_UNORM_S8_UINT
            && format != DXGI_FORMAT_D32_FLOAT_S8X24_UINT)
        return FALSE;
    if (!resource) return TRUE;
    if (resource->desc.Dimension != (desc->ViewDimension <= D3D12_DSV_DIMENSION_TEXTURE1DARRAY
            ? D3D12_RESOURCE_DIMENSION_TEXTURE1D : D3D12_RESOURCE_DIMENSION_TEXTURE2D))
        return FALSE;
    /* TODO: check the view format against the castable formats of the resource */
    if (format != resource->desc.Format && !resource->castable && (!d3d12_format_is_typeless(resource->desc.Format)
            || d3d12_format_family(format) != d3d12_format_family(resource->desc.Format)))
        return FALSE;
    mips = d3d12_resource_mip_levels(&resource->desc);
    layers = resource->desc.DepthOrArraySize;
    switch (desc->ViewDimension)
    {
        case D3D12_DSV_DIMENSION_TEXTURE1D:
            return desc->Texture1D.MipSlice < mips;
        case D3D12_DSV_DIMENSION_TEXTURE1DARRAY:
            return desc->Texture1DArray.MipSlice < mips && d3d12_valid_subresource_range(
                    desc->Texture1DArray.FirstArraySlice, desc->Texture1DArray.ArraySize, layers);
        case D3D12_DSV_DIMENSION_TEXTURE2D:
            return desc->Texture2D.MipSlice < mips;
        case D3D12_DSV_DIMENSION_TEXTURE2DARRAY:
            return desc->Texture2DArray.MipSlice < mips && d3d12_valid_subresource_range(
                    desc->Texture2DArray.FirstArraySlice, desc->Texture2DArray.ArraySize, layers);
        case D3D12_DSV_DIMENSION_TEXTURE2DMSARRAY:
            return d3d12_valid_subresource_range(desc->Texture2DMSArray.FirstArraySlice,
                    desc->Texture2DMSArray.ArraySize, layers);
        default:
            return TRUE;
    }
}

static BOOL d3d12_valid_cbv(const D3D12_CONSTANT_BUFFER_VIEW_DESC *desc)
{
    return !(desc->BufferLocation % D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT)
            && !(desc->SizeInBytes % D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT)
            && desc->SizeInBytes <= D3D12_REQ_CONSTANT_BUFFER_ELEMENT_COUNT * 4 * sizeof(UINT);
}

static BOOL d3d12_valid_sampler(const D3D12_SAMPLER_DESC *desc, BOOL point_mip_anisotropy)
{
    UINT filter = desc->Filter;

    if (filter & ~((D3D12_FILTER_REDUCTION_TYPE_MASK << D3D12_FILTER_REDUCTION_TYPE_SHIFT)
            | D3D12_ANISOTROPIC_FILTERING_BIT | D3D12_FILTER_MIN_MAG_MIP_LINEAR))
        return FALSE;
    if ((filter & D3D12_ANISOTROPIC_FILTERING_BIT)
            && (D3D12_DECODE_MIN_FILTER(filter) != D3D12_FILTER_TYPE_LINEAR
            || D3D12_DECODE_MAG_FILTER(filter) != D3D12_FILTER_TYPE_LINEAR
            || (D3D12_DECODE_MIP_FILTER(filter) != D3D12_FILTER_TYPE_LINEAR && !point_mip_anisotropy)))
        return FALSE;
    if (desc->AddressU < D3D12_TEXTURE_ADDRESS_MODE_WRAP || desc->AddressU > D3D12_TEXTURE_ADDRESS_MODE_MIRROR_ONCE
            || desc->AddressV < D3D12_TEXTURE_ADDRESS_MODE_WRAP || desc->AddressV > D3D12_TEXTURE_ADDRESS_MODE_MIRROR_ONCE
            || desc->AddressW < D3D12_TEXTURE_ADDRESS_MODE_WRAP || desc->AddressW > D3D12_TEXTURE_ADDRESS_MODE_MIRROR_ONCE)
        return FALSE;
    if (desc->MipLODBias < D3D12_MIP_LOD_BIAS_MIN || desc->MipLODBias > D3D12_MIP_LOD_BIAS_MAX) return FALSE;
    if (desc->MaxAnisotropy > D3D12_MAX_MAXANISOTROPY) return FALSE;
    return !D3D12_DECODE_IS_COMPARISON_FILTER(filter)
            || (desc->ComparisonFunc >= D3D12_COMPARISON_FUNC_NEVER && desc->ComparisonFunc <= D3D12_COMPARISON_FUNC_ALWAYS);
}

BOOL d3d12_runtime_check_srv(const struct d3d12_runtime *runtime, const struct d3d12_runtime_resource *resource,
        const D3D12_SHADER_RESOURCE_VIEW_DESC *desc)
{
    if (d3d12_valid_srv(runtime, resource, desc))
        return TRUE;
    d3d12_runtime_invalid_view(runtime, "shader resource view");
    return FALSE;
}

BOOL d3d12_runtime_check_uav(const struct d3d12_runtime *runtime, const struct d3d12_runtime_resource *resource,
        const struct d3d12_runtime_resource *counter, const D3D12_UNORDERED_ACCESS_VIEW_DESC *desc)
{
    if (d3d12_valid_uav(runtime, resource, counter, desc))
        return TRUE;
    d3d12_runtime_invalid_view(runtime, "unordered access view");
    return FALSE;
}

BOOL d3d12_runtime_check_rtv(const struct d3d12_runtime *runtime, const struct d3d12_runtime_resource *resource,
        const D3D12_RENDER_TARGET_VIEW_DESC *desc)
{
    if (d3d12_valid_rtv(resource, desc))
        return TRUE;
    d3d12_runtime_invalid_view(runtime, "render target view");
    return FALSE;
}

BOOL d3d12_runtime_check_dsv(const struct d3d12_runtime *runtime, const struct d3d12_runtime_resource *resource,
        const D3D12_DEPTH_STENCIL_VIEW_DESC *desc)
{
    if (d3d12_valid_dsv(resource, desc))
        return TRUE;
    d3d12_runtime_invalid_view(runtime, "depth stencil view");
    return FALSE;
}

BOOL d3d12_runtime_check_cbv(const struct d3d12_runtime *runtime, const D3D12_CONSTANT_BUFFER_VIEW_DESC *desc)
{
    if (!desc || d3d12_valid_cbv(desc))
        return TRUE;
    d3d12_runtime_invalid_view(runtime, "constant buffer view");
    return FALSE;
}

BOOL d3d12_runtime_check_sampler(const struct d3d12_runtime *runtime, const D3D12_SAMPLER_DESC *desc)
{
    if (!desc)
        return FALSE;
    if (d3d12_valid_sampler(desc, runtime->anisotropic_point_mip))
        return TRUE;
    d3d12_runtime_invalid_view(runtime, "sampler");
    return FALSE;
}

HRESULT d3d12_runtime_check_descriptor_heap(const struct d3d12_runtime *runtime, const D3D12_DESCRIPTOR_HEAP_DESC *desc,
        void **out)
{
    if (!out)
        return S_FALSE;
    *out = NULL;
    if (!desc)
        return E_INVALIDARG;
    if (d3d12_runtime_device_removed(runtime))
        return DXGI_ERROR_DEVICE_REMOVED;
    if ((desc->Flags & ~D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE) || !d3d12_runtime_valid_node_mask(runtime, desc->NodeMask))
        return E_INVALIDARG;
    if ((desc->Flags & D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE)
            && ((desc->Type != D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV && desc->Type != D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER)
            || (desc->Type == D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER
            && desc->NumDescriptors > D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE)))
        return E_INVALIDARG;
    return S_OK;
}
