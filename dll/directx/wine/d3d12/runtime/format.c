/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Format and subresource rules shared by the Direct3D 12 back ends
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "runtime_private.h"

BOOL d3d12_format_get_info(DXGI_FORMAT format, struct d3d12_format_info *info)
{
    UINT value = format;

    info->block_width = 1;
    info->block_height = 1;
    info->planes = 1;
    info->luma_bytes = 0;
    if (format == DXGI_FORMAT_NV12 || format == DXGI_FORMAT_P010 || format == DXGI_FORMAT_P016)
    {
        info->luma_bytes = format == DXGI_FORMAT_NV12 ? 1 : 2;
        info->block_bytes = info->luma_bytes;
        info->planes = 2;
        return TRUE;
    }
    if (value >= DXGI_FORMAT_R32G32B32A32_TYPELESS && value <= DXGI_FORMAT_R32G32B32A32_SINT) info->block_bytes = 16;
    else if (value >= DXGI_FORMAT_R32G32B32_TYPELESS && value <= DXGI_FORMAT_R32G32B32_SINT) info->block_bytes = 12;
    else if (value >= DXGI_FORMAT_R16G16B16A16_TYPELESS && value <= DXGI_FORMAT_R32G32_SINT) info->block_bytes = 8;
    else if (value >= DXGI_FORMAT_R32G8X24_TYPELESS && value <= DXGI_FORMAT_X32_TYPELESS_G8X24_UINT)
    {
        info->block_bytes = 8;
        info->planes = 2;
    }
    else if (value >= DXGI_FORMAT_R10G10B10A2_TYPELESS && value <= DXGI_FORMAT_R32_SINT) info->block_bytes = 4;
    else if (value >= DXGI_FORMAT_R24G8_TYPELESS && value <= DXGI_FORMAT_X24_TYPELESS_G8_UINT)
    {
        info->block_bytes = 4;
        info->planes = 2;
    }
    else if (value >= DXGI_FORMAT_R8G8_TYPELESS && value <= DXGI_FORMAT_R16_SINT) info->block_bytes = 2;
    else if ((value >= DXGI_FORMAT_R8_TYPELESS && value <= DXGI_FORMAT_A8_UNORM) || value == DXGI_FORMAT_420_OPAQUE
            || (value >= DXGI_FORMAT_AI44 && value <= DXGI_FORMAT_P8))
        info->block_bytes = 1;
    else if (value == DXGI_FORMAT_A8P8) info->block_bytes = 2;
    else if (value == DXGI_FORMAT_R9G9B9E5_SHAREDEXP) info->block_bytes = 4;
    else if (value == DXGI_FORMAT_R8G8_B8G8_UNORM || value == DXGI_FORMAT_G8R8_G8B8_UNORM || value == DXGI_FORMAT_YUY2)
    {
        info->block_width = 2;
        info->block_bytes = 4;
    }
    else if (value == DXGI_FORMAT_Y210 || value == DXGI_FORMAT_Y216)
    {
        info->block_width = 2;
        info->block_bytes = 8;
    }
    else if (value == DXGI_FORMAT_AYUV || value == DXGI_FORMAT_Y410) info->block_bytes = 4;
    else if (value == DXGI_FORMAT_Y416) info->block_bytes = 8;
    else if ((value >= DXGI_FORMAT_BC1_TYPELESS && value <= DXGI_FORMAT_BC1_UNORM_SRGB)
            || (value >= DXGI_FORMAT_BC4_TYPELESS && value <= DXGI_FORMAT_BC4_SNORM))
    {
        info->block_width = 4;
        info->block_height = 4;
        info->block_bytes = 8;
    }
    else if ((value >= DXGI_FORMAT_BC2_TYPELESS && value <= DXGI_FORMAT_BC3_UNORM_SRGB)
            || (value >= DXGI_FORMAT_BC5_TYPELESS && value <= DXGI_FORMAT_BC5_SNORM)
            || (value >= DXGI_FORMAT_BC6H_TYPELESS && value <= DXGI_FORMAT_BC7_UNORM_SRGB))
    {
        info->block_width = 4;
        info->block_height = 4;
        info->block_bytes = 16;
    }
    else if (value == DXGI_FORMAT_B5G6R5_UNORM || value == DXGI_FORMAT_B5G5R5A1_UNORM
            || value == DXGI_FORMAT_B4G4R4A4_UNORM) info->block_bytes = 2;
    else if (value >= DXGI_FORMAT_B8G8R8A8_UNORM && value <= DXGI_FORMAT_B8G8R8X8_UNORM_SRGB) info->block_bytes = 4;
    else if (value == DXGI_FORMAT_SAMPLER_FEEDBACK_MIN_MIP_OPAQUE
            || value == DXGI_FORMAT_SAMPLER_FEEDBACK_MIP_REGION_USED_OPAQUE) info->block_bytes = 1;
    else
    {
        info->block_bytes = 0;
        return FALSE;
    }
    return TRUE;
}

BOOL d3d12_format_is_depth(DXGI_FORMAT format)
{
    return format == DXGI_FORMAT_D32_FLOAT_S8X24_UINT || format == DXGI_FORMAT_D32_FLOAT
            || format == DXGI_FORMAT_D24_UNORM_S8_UINT || format == DXGI_FORMAT_D16_UNORM;
}

UINT16 d3d12_resource_mip_levels(const D3D12_RESOURCE_DESC *desc)
{
    if (desc->MipLevels) return desc->MipLevels;
    UINT64 size = desc->Width;
    if (desc->Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE1D && desc->Height > size) size = desc->Height;
    if (desc->Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D && desc->DepthOrArraySize > size)
        size = desc->DepthOrArraySize;
    UINT16 levels = 1;
    while (size > 1)
    {
        size >>= 1;
        ++levels;
    }
    return levels;
}

DXGI_FORMAT d3d12_format_family(DXGI_FORMAT format)
{
    static const BYTE roots[] =
    {
        DXGI_FORMAT_R32G32B32A32_TYPELESS, DXGI_FORMAT_R32G32B32_TYPELESS, DXGI_FORMAT_R16G16B16A16_TYPELESS,
        DXGI_FORMAT_R32G32_TYPELESS, DXGI_FORMAT_R32G8X24_TYPELESS, DXGI_FORMAT_R10G10B10A2_TYPELESS,
        DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R16G16_TYPELESS,
        DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_R24G8_TYPELESS, DXGI_FORMAT_R8G8_TYPELESS, DXGI_FORMAT_R16_TYPELESS,
        DXGI_FORMAT_R8_TYPELESS, DXGI_FORMAT_A8_UNORM, DXGI_FORMAT_R1_UNORM, DXGI_FORMAT_R9G9B9E5_SHAREDEXP,
        DXGI_FORMAT_R8G8_B8G8_UNORM, DXGI_FORMAT_G8R8_G8B8_UNORM, DXGI_FORMAT_BC1_TYPELESS, DXGI_FORMAT_BC2_TYPELESS,
        DXGI_FORMAT_BC3_TYPELESS, DXGI_FORMAT_BC4_TYPELESS, DXGI_FORMAT_BC5_TYPELESS, DXGI_FORMAT_B5G6R5_UNORM,
        DXGI_FORMAT_B5G5R5A1_UNORM,
    };
    UINT i = ARRAYSIZE(roots);

    switch (format)
    {
        case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_TYPELESS: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
            return DXGI_FORMAT_B8G8R8A8_TYPELESS;
        case DXGI_FORMAT_B8G8R8X8_UNORM: case DXGI_FORMAT_B8G8R8X8_TYPELESS: case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
            return DXGI_FORMAT_B8G8R8X8_TYPELESS;
        case DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM:
            return DXGI_FORMAT_R10G10B10A2_TYPELESS;
        case DXGI_FORMAT_BC6H_TYPELESS: case DXGI_FORMAT_BC6H_UF16: case DXGI_FORMAT_BC6H_SF16:
            return DXGI_FORMAT_BC6H_TYPELESS;
        case DXGI_FORMAT_BC7_TYPELESS: case DXGI_FORMAT_BC7_UNORM: case DXGI_FORMAT_BC7_UNORM_SRGB:
            return DXGI_FORMAT_BC7_TYPELESS;
        default:
            break;
    }
    if (format >= DXGI_FORMAT_R32G32B32A32_TYPELESS && format <= DXGI_FORMAT_B5G5R5A1_UNORM)
    {
        while (roots[--i] > format);
        return (DXGI_FORMAT)(roots[i]);
    }
    if ((format >= DXGI_FORMAT_AYUV && format <= DXGI_FORMAT_B4G4R4A4_UNORM)
            || (format >= DXGI_FORMAT_P208 && format <= DXGI_FORMAT_V408)
            || (format >= DXGI_FORMAT_SAMPLER_FEEDBACK_MIN_MIP_OPAQUE && format <= DXGI_FORMAT_A4B4G4R4_UNORM))
        return format;
    return DXGI_FORMAT_UNKNOWN;
}

BOOL d3d12_format_is_typeless(DXGI_FORMAT format)
{
    switch (format)
    {
        case DXGI_FORMAT_R32G32B32A32_TYPELESS: case DXGI_FORMAT_R32G32B32_TYPELESS:
        case DXGI_FORMAT_R16G16B16A16_TYPELESS: case DXGI_FORMAT_R32G32_TYPELESS: case DXGI_FORMAT_R32G8X24_TYPELESS:
        case DXGI_FORMAT_R10G10B10A2_TYPELESS: case DXGI_FORMAT_R8G8B8A8_TYPELESS: case DXGI_FORMAT_R16G16_TYPELESS:
        case DXGI_FORMAT_R32_TYPELESS: case DXGI_FORMAT_R24G8_TYPELESS: case DXGI_FORMAT_R8G8_TYPELESS:
        case DXGI_FORMAT_R16_TYPELESS: case DXGI_FORMAT_R8_TYPELESS: case DXGI_FORMAT_BC1_TYPELESS:
        case DXGI_FORMAT_BC2_TYPELESS: case DXGI_FORMAT_BC3_TYPELESS: case DXGI_FORMAT_BC4_TYPELESS:
        case DXGI_FORMAT_BC5_TYPELESS: case DXGI_FORMAT_B8G8R8A8_TYPELESS: case DXGI_FORMAT_B8G8R8X8_TYPELESS:
        case DXGI_FORMAT_BC6H_TYPELESS: case DXGI_FORMAT_BC7_TYPELESS:
            return TRUE;
        default:
            return FALSE;
    }
}

BOOL d3d12_format_is_float(DXGI_FORMAT format)
{
    switch (format)
    {
        case DXGI_FORMAT_R32G32B32A32_FLOAT: case DXGI_FORMAT_R32G32B32_FLOAT: case DXGI_FORMAT_R16G16B16A16_FLOAT:
        case DXGI_FORMAT_R32G32_FLOAT: case DXGI_FORMAT_R11G11B10_FLOAT: case DXGI_FORMAT_R16G16_FLOAT:
        case DXGI_FORMAT_D32_FLOAT: case DXGI_FORMAT_R32_FLOAT: case DXGI_FORMAT_R16_FLOAT:
            return TRUE;
        default:
            return FALSE;
    }
}

BOOL d3d12_format_is_compressed(DXGI_FORMAT format)
{
    return (format >= DXGI_FORMAT_BC1_TYPELESS && format <= DXGI_FORMAT_BC5_SNORM)
            || (format >= DXGI_FORMAT_BC6H_TYPELESS && format <= DXGI_FORMAT_BC7_UNORM_SRGB);
}

BOOL d3d12_format_is_packed_video(DXGI_FORMAT format)
{
    return format == DXGI_FORMAT_AYUV || format == DXGI_FORMAT_Y410 || format == DXGI_FORMAT_Y416
            || format == DXGI_FORMAT_YUY2 || format == DXGI_FORMAT_Y210 || format == DXGI_FORMAT_Y216;
}

BOOL d3d12_format_is_planar_video(DXGI_FORMAT format)
{
    return format == DXGI_FORMAT_NV12 || format == DXGI_FORMAT_P010 || format == DXGI_FORMAT_P016
            || format == DXGI_FORMAT_420_OPAQUE || format == DXGI_FORMAT_NV11 || format == DXGI_FORMAT_P208
            || format == DXGI_FORMAT_V208 || format == DXGI_FORMAT_V408;
}

BOOL d3d12_format_is_shader_view(DXGI_FORMAT format)
{
    return d3d12_format_family(format) != DXGI_FORMAT_UNKNOWN && !d3d12_format_is_typeless(format)
            && !d3d12_format_is_depth(format);
}

BOOL d3d12_format_is_srgb(DXGI_FORMAT format)
{
    return format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || format == DXGI_FORMAT_BC1_UNORM_SRGB
            || format == DXGI_FORMAT_BC2_UNORM_SRGB || format == DXGI_FORMAT_BC3_UNORM_SRGB
            || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB || format == DXGI_FORMAT_B8G8R8X8_UNORM_SRGB
            || format == DXGI_FORMAT_BC7_UNORM_SRGB;
}

UINT d3d12_resource_volume_slices(const D3D12_RESOURCE_DESC *desc, UINT mip)
{
    UINT slices = mip < 16 ? desc->DepthOrArraySize >> mip : 0;

    return slices ? slices : 1;
}

BOOL d3d12_format_clears(DXGI_FORMAT resource, DXGI_FORMAT clear)
{
    if (d3d12_format_is_typeless(clear)) return FALSE;
    if (clear == resource) return TRUE;
    switch (resource)
    {
        case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
            return d3d12_format_family(clear) == d3d12_format_family(resource);
        case DXGI_FORMAT_R10G10B10A2_UNORM:
            return clear == DXGI_FORMAT_R10G10B10A2_UINT;
        case DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM: case DXGI_FORMAT_R10G10B10A2_TYPELESS:
            return clear == DXGI_FORMAT_R10G10B10A2_UNORM || clear == DXGI_FORMAT_R10G10B10A2_UINT;
        default:
            return d3d12_format_is_typeless(resource) && d3d12_format_family(clear) == resource;
    }
}
