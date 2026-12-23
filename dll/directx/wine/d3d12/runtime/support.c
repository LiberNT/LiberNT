/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Format support rules shared by the Direct3D 12 back ends
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "runtime_private.h"
#include <d3d11.h>

typedef struct
{
    DXGI_FORMAT Format;
    UINT Support[3];
    UINT Allowed[3];
    UINT RequiredLevels;
} NATIVE_FORMAT_REQUIREMENT;

typedef struct
{
    DXGI_FORMAT Format;
    UINT Required[3];
    UINT Allowed[3];
    UINT Optional;
} NATIVE_LEVEL9_FORMAT;

#include "../../d3d11/native_formats.inl"

#define D3D12_LEVEL_11_COLUMN 2

static const UINT d3d12_video_support = D3D12_FORMAT_SUPPORT1_DECODER_OUTPUT
        | D3D12_FORMAT_SUPPORT1_VIDEO_PROCESSOR_OUTPUT | D3D12_FORMAT_SUPPORT1_VIDEO_PROCESSOR_INPUT
        | D3D12_FORMAT_SUPPORT1_VIDEO_ENCODER | D3D12_RUNTIME_FORMAT_CAPTURE;
static const UINT d3d12_unlisted_support = D3D12_FORMAT_SUPPORT1_VIDEO_ENCODER | D3D12_FORMAT_SUPPORT1_BACK_BUFFER_CAST
        | D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW;
static const UINT d3d12_d3d11_only_support = D3D11_FORMAT_SUPPORT_MIP_AUTOGEN | D3D11_FORMAT_SUPPORT_CPU_LOCKABLE;
static const UINT d3d12_uav_support2 = D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD | D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE
        | D3D12_FORMAT_SUPPORT2_UAV_ATOMIC_ADD | D3D12_FORMAT_SUPPORT2_UAV_ATOMIC_BITWISE_OPS
        | D3D12_FORMAT_SUPPORT2_UAV_ATOMIC_COMPARE_STORE_OR_COMPARE_EXCHANGE | D3D12_FORMAT_SUPPORT2_UAV_ATOMIC_EXCHANGE
        | D3D12_FORMAT_SUPPORT2_UAV_ATOMIC_SIGNED_MIN_OR_MAX | D3D12_FORMAT_SUPPORT2_UAV_ATOMIC_UNSIGNED_MIN_OR_MAX;

static const NATIVE_FORMAT_REQUIREMENT *d3d12_format_requirement(DXGI_FORMAT format)
{
    const NATIVE_FORMAT_REQUIREMENT *found = NULL;
    UINT i;

    (void)NativeLevel9Formats;
    for (i = 0; i < ARRAYSIZE(NativeFormatRequirements); ++i)
    {
        if (NativeFormatRequirements[i].Format == format)
            found = &NativeFormatRequirements[i];
    }
    return found;
}

BOOL d3d12_runtime_format_allows(DXGI_FORMAT format, UINT support1)
{
    const NATIVE_FORMAT_REQUIREMENT *found = d3d12_format_requirement(format);

    return found && (found->Allowed[D3D12_LEVEL_11_COLUMN] & support1) == support1;
}

BOOL d3d12_runtime_known_format(DXGI_FORMAT format)
{
    return (format <= DXGI_FORMAT_B4G4R4A4_UNORM && format != DXGI_FORMAT_R1_UNORM)
            || format == DXGI_FORMAT_SAMPLER_FEEDBACK_MIN_MIP_OPAQUE
            || format == DXGI_FORMAT_SAMPLER_FEEDBACK_MIP_REGION_USED_OPAQUE;
}

static BOOL d3d12_display_format(DXGI_FORMAT format)
{
    return format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB
            || format == DXGI_FORMAT_B8G8R8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB
            || format == DXGI_FORMAT_R10G10B10A2_UNORM || format == DXGI_FORMAT_R16G16B16A16_FLOAT;
}

static BOOL d3d12_back_buffer_cast_format(DXGI_FORMAT format)
{
    return format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB
            || format == DXGI_FORMAT_R10G10B10A2_UNORM || format == DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM
            || format == DXGI_FORMAT_B8G8R8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
}

static BOOL d3d12_logic_op_format(DXGI_FORMAT format)
{
    switch (format)
    {
        case DXGI_FORMAT_R32G32B32A32_UINT: case DXGI_FORMAT_R32G32B32_UINT:
        case DXGI_FORMAT_R16G16B16A16_UINT: case DXGI_FORMAT_R32G32_UINT:
        case DXGI_FORMAT_R10G10B10A2_UINT: case DXGI_FORMAT_R8G8B8A8_UINT:
        case DXGI_FORMAT_R16G16_UINT: case DXGI_FORMAT_R32_UINT:
        case DXGI_FORMAT_R8G8_UINT: case DXGI_FORMAT_R16_UINT: case DXGI_FORMAT_R8_UINT:
            return TRUE;
        default:
            return FALSE;
    }
}

static BOOL d3d12_video_format(DXGI_FORMAT format)
{
    return (format >= DXGI_FORMAT_AYUV && format <= DXGI_FORMAT_A8P8) || (format >= DXGI_FORMAT_P208 && format <= DXGI_FORMAT_V408);
}

BOOL d3d12_tiled_format(DXGI_FORMAT format)
{
    if (format > DXGI_FORMAT_B4G4R4A4_UNORM || (format >= DXGI_FORMAT_AYUV && format <= DXGI_FORMAT_A8P8))
        return FALSE;
    switch (format)
    {
        case DXGI_FORMAT_R32G32B32_TYPELESS: case DXGI_FORMAT_R32G32B32_FLOAT:
        case DXGI_FORMAT_R32G32B32_UINT: case DXGI_FORMAT_R32G32B32_SINT:
        case DXGI_FORMAT_R32G8X24_TYPELESS: case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
        case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS: case DXGI_FORMAT_X32_TYPELESS_G8X24_UINT:
        case DXGI_FORMAT_R24G8_TYPELESS: case DXGI_FORMAT_D24_UNORM_S8_UINT:
        case DXGI_FORMAT_R24_UNORM_X8_TYPELESS: case DXGI_FORMAT_X24_TYPELESS_G8_UINT:
        case DXGI_FORMAT_R1_UNORM: case DXGI_FORMAT_R8G8_B8G8_UNORM: case DXGI_FORMAT_G8R8_G8B8_UNORM:
            return FALSE;
        default:
            return TRUE;
    }
}

static BOOL d3d12_srgb_format(DXGI_FORMAT format)
{
    switch (format)
    {
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        case DXGI_FORMAT_BC1_UNORM_SRGB:
        case DXGI_FORMAT_BC2_UNORM_SRGB:
        case DXGI_FORMAT_BC3_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
        case DXGI_FORMAT_BC7_UNORM_SRGB:
            return TRUE;
        default:
            return FALSE;
    }
}

HRESULT d3d12_runtime_format_support(D3D12_FEATURE_DATA_FORMAT_SUPPORT *data, BOOL refused, UINT support1,
        UINT support2, BOOL logic_op, BOOL tiled, BOOL feedback, UINT video)
{
    const NATIVE_FORMAT_REQUIREMENT *found;
    DXGI_FORMAT format = data->Format;
    UINT first = support1, second = support2;

    assert(data);
    data->Support1 = D3D12_FORMAT_SUPPORT1_NONE;
    data->Support2 = D3D12_FORMAT_SUPPORT2_NONE;
    if (format == DXGI_FORMAT_UNKNOWN)
    {
        data->Support1 = D3D12_FORMAT_SUPPORT1_BUFFER;
        if (tiled)
            data->Support2 = D3D12_FORMAT_SUPPORT2_TILED;
        return S_OK;
    }
    if (!d3d12_runtime_known_format(format))
        return E_FAIL;
    if (format > DXGI_FORMAT_B4G4R4A4_UNORM)
    {
        if (!feedback)
            return E_FAIL;
        data->Support1 = D3D12_FORMAT_SUPPORT1_TEXTURE2D | D3D12_FORMAT_SUPPORT1_MIP;
        data->Support2 = D3D12_FORMAT_SUPPORT2_SAMPLER_FEEDBACK;
        return S_OK;
    }

    assert(!(video & ~d3d12_video_support));
    first &= ~(d3d12_video_support & ~video);

    /* No sRGB format allows typed unordered access, whatever the driver reports for its storage format. */
    if (d3d12_format_is_typeless(format) || d3d12_srgb_format(format))
        first &= ~D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW;
    if (d3d12_display_format(format) && (first & D3D12_FORMAT_SUPPORT1_RENDER_TARGET))
        first |= D3D12_FORMAT_SUPPORT1_DISPLAY;
    if (format == DXGI_FORMAT_R16_UINT || format == DXGI_FORMAT_R32_UINT)
        first |= D3D12_FORMAT_SUPPORT1_IA_INDEX_BUFFER;

    found = d3d12_format_requirement(format);
    if (refused && !(found && (found->RequiredLevels & (1u << D3D12_LEVEL_11_COLUMN))))
        return E_FAIL;
    first &= d3d12_unlisted_support | (found ? found->Allowed[D3D12_LEVEL_11_COLUMN] : 0);
    if (found)
        first |= found->Support[D3D12_LEVEL_11_COLUMN] & ~(d3d12_video_support & ~video);
    if (!(first & D3D12_FORMAT_SUPPORT1_RENDER_TARGET))
        first &= ~D3D12_FORMAT_SUPPORT1_BLENDABLE;
    first &= ~d3d12_d3d11_only_support;

    if (first & D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW)
        second |= D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE;
    else
        second &= ~d3d12_uav_support2;
    if (d3d12_video_format(format))
        second &= ~D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD;
    if (format == DXGI_FORMAT_R32_FLOAT && (second & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE))
        second |= D3D12_FORMAT_SUPPORT2_UAV_ATOMIC_EXCHANGE;
    if (logic_op && d3d12_logic_op_format(format))
        second |= D3D12_FORMAT_SUPPORT2_OUTPUT_MERGER_LOGIC_OP;
    if (tiled && d3d12_tiled_format(format))
        second |= D3D12_FORMAT_SUPPORT2_TILED;
    if ((first & D3D12_FORMAT_SUPPORT1_DISPLAY) && d3d12_back_buffer_cast_format(format))
        first |= D3D12_FORMAT_SUPPORT1_BACK_BUFFER_CAST;

    if (!first && !second)
        return E_FAIL;
    data->Support1 = first;
    data->Support2 = second;
    return S_OK;
}

HRESULT d3d12_runtime_multisample_levels(D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS *data, BOOL tiled,
        BOOL *query_driver)
{
    assert(data);
    assert(query_driver);
    *query_driver = FALSE;
    if (!d3d12_runtime_known_format(data->Format))
        return E_FAIL;
    data->NumQualityLevels = 0;
    if (!data->SampleCount)
        return E_FAIL;
    if ((data->Flags & D3D12_MULTISAMPLE_QUALITY_LEVELS_FLAG_TILED_RESOURCE)
            && ((data->Format != DXGI_FORMAT_UNKNOWN && (!tiled || !d3d12_tiled_format(data->Format)))
            || (data->SampleCount != 1 && data->SampleCount != 4)))
        return S_OK;
    if (data->SampleCount == 1)
    {
        data->NumQualityLevels = 1;
        return S_OK;
    }
    if (data->Format != DXGI_FORMAT_UNKNOWN)
        *query_driver = TRUE;
    return S_OK;
}
