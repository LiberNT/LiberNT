/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ID3D12Device::CheckFeatureSupport reports the format support Direct3D 12 requires
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"
#include <d3d12video.h>

#define LAST_LISTED_FORMAT 115
#define UNDEFINED_SUPPORT1_BITS 0x00022000u
#define VIDEO_SUPPORT1_BITS (D3D12_FORMAT_SUPPORT1_DECODER_OUTPUT | D3D12_FORMAT_SUPPORT1_VIDEO_PROCESSOR_OUTPUT \
        | D3D12_FORMAT_SUPPORT1_VIDEO_PROCESSOR_INPUT | D3D12_FORMAT_SUPPORT1_VIDEO_ENCODER)

struct required_format
{
    DXGI_FORMAT format;
    UINT support1;
    BOOL exact;
    BOOL optional;
};

static const required_format required_formats[] =
{
    { DXGI_FORMAT_R32G32B32A32_TYPELESS, 0x001010f0, TRUE },
    { DXGI_FORMAT_R32G32B32_TYPELESS, 0x001010f0, TRUE },
    { DXGI_FORMAT_R8G8B8A8_TYPELESS, 0x001010f0, TRUE },
    { DXGI_FORMAT_R32G8X24_TYPELESS, 0x001010b0, TRUE },
    { DXGI_FORMAT_R24G8_TYPELESS, 0x001010b0, TRUE },
    { DXGI_FORMAT_D32_FLOAT_S8X24_UINT, 0x003110b0, TRUE },
    { DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS, 0x04d017b0, TRUE },
    { DXGI_FORMAT_X32_TYPELESS_G8X24_UINT, 0x005011b0, TRUE },
    { DXGI_FORMAT_D24_UNORM_S8_UINT, 0x003110b0, TRUE },
    { DXGI_FORMAT_R24_UNORM_X8_TYPELESS, 0x04d017b0, TRUE },
    { DXGI_FORMAT_X24_TYPELESS_G8_UINT, 0x005011b0, TRUE },
    { DXGI_FORMAT_D32_FLOAT, 0x003110b0, TRUE },
    { DXGI_FORMAT_D16_UNORM, 0x003110b0, TRUE },
    { DXGI_FORMAT_R32_FLOAT, 0x06f4d7fb, TRUE },
    { DXGI_FORMAT_R32_UINT, 0x027051ff, TRUE },
    { DXGI_FORMAT_R16_UNORM, 0x06f4d7f3, TRUE },
    { DXGI_FORMAT_R16_UINT, 0x027051f7, TRUE },
    { DXGI_FORMAT_R8G8B8A8_UNORM, 0x03fcd3f3, TRUE },
    { DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 0x01fcd3f0, TRUE },
    { DXGI_FORMAT_B8G8R8A8_UNORM, 0x01fcd3f3, FALSE },
    { DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, 0x01fcd3f0, TRUE },
    { DXGI_FORMAT_R10G10B10A2_UNORM, 0x03fcd3f3, TRUE },
    { DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM, 0x01180020, TRUE },
    { DXGI_FORMAT_A8_UNORM, 0x02e4d3f0, TRUE },
    { DXGI_FORMAT_BC1_TYPELESS, 0x001010e0, TRUE },
    { DXGI_FORMAT_BC1_UNORM, 0x009013e0, TRUE },
    { DXGI_FORMAT_BC3_UNORM_SRGB, 0x009013e0, TRUE },
    { DXGI_FORMAT_BC5_SNORM, 0x009013e0, TRUE },
    { DXGI_FORMAT_BC7_UNORM, 0x009013e0, TRUE },
    { DXGI_FORMAT_AYUV, 0x0280d320, FALSE, TRUE },
    { DXGI_FORMAT_NV12, 0x0280c320, FALSE },
    { DXGI_FORMAT_YUY2, 0x02800320, FALSE },
    { DXGI_FORMAT_P8, 0x00000020, FALSE, TRUE },
};

static const DXGI_FORMAT logic_op_formats[] =
{
    DXGI_FORMAT_R32G32B32A32_UINT, DXGI_FORMAT_R16G16B16A16_UINT, DXGI_FORMAT_R32G32_UINT,
    DXGI_FORMAT_R10G10B10A2_UINT, DXGI_FORMAT_R8G8B8A8_UINT, DXGI_FORMAT_R16G16_UINT,
    DXGI_FORMAT_R32_UINT, DXGI_FORMAT_R8G8_UINT, DXGI_FORMAT_R16_UINT, DXGI_FORMAT_R8_UINT,
    DXGI_FORMAT_R32G32B32_UINT,
};

/* Formats no feature level requires: a device without them fails the query and reports no support. */
static BOOL OptionalFormat(DXGI_FORMAT format)
{
    switch (format)
    {
        case DXGI_FORMAT_AYUV: case DXGI_FORMAT_Y410: case DXGI_FORMAT_Y416: case DXGI_FORMAT_P010:
        case DXGI_FORMAT_P016: case DXGI_FORMAT_Y210: case DXGI_FORMAT_Y216: case DXGI_FORMAT_NV11:
        case DXGI_FORMAT_AI44: case DXGI_FORMAT_IA44: case DXGI_FORMAT_P8: case DXGI_FORMAT_A8P8:
            return TRUE;
        default:
            return FALSE;
    }
}

static D3D12_FEATURE_DATA_FORMAT_SUPPORT QuerySupport(ID3D12Device *device, DXGI_FORMAT format, HRESULT *result = NULL)
{
    D3D12_FEATURE_DATA_FORMAT_SUPPORT data = {};
    HRESULT hr;

    data.Format = format;
    hr = device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &data, sizeof(data));
    if (OptionalFormat(format) && hr == E_FAIL)
        ok(!data.Support1 && !data.Support2, "format %u: unsupported with %#x %#x\n", format, data.Support1, data.Support2);
    else
        ok(hr == S_OK, "format %u: CheckFeatureSupport: %#lx\n", format, hr);
    if (result) *result = hr;
    return data;
}

static void RunFormatSupport(void *)
{
    D3D12_FEATURE_DATA_D3D12_OPTIONS options = {};
    D3D12_FEATURE_DATA_FORMAT_SUPPORT unsupported = {};
    D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS quality = {};
    ID3D12Device *device;
    HRESULT hr;
    UINT format;

    if (!(device = d3d12_test_create_device())) return;

    for (const required_format &entry : required_formats)
    {
        HRESULT result;
        UINT support = QuerySupport(device, entry.format, &result).Support1;

        if (entry.optional && result == E_FAIL)
            continue;
        /* Video support is the driver's: Windows 11 reports it for R8G8B8A8_UNORM on NVIDIA, not on virtio-gpu. */
        if (entry.exact)
            ok((support & ~VIDEO_SUPPORT1_BITS) == entry.support1, "format %u: got %#x, expected %#x\n", entry.format,
               support, entry.support1);
        else
            ok((support & entry.support1) == entry.support1, "format %u: got %#x, required %#x\n", entry.format,
               support, entry.support1);
    }

    for (format = 1; format <= LAST_LISTED_FORMAT; ++format)
    {
        UINT support;

        if (format == DXGI_FORMAT_R1_UNORM) continue;
        support = QuerySupport(device, static_cast<DXGI_FORMAT>(format)).Support1;
        ok(!(support & UNDEFINED_SUPPORT1_BITS), "format %u: got undefined bits in %#x\n", format, support);
    }

    unsupported.Format = DXGI_FORMAT_R1_UNORM;
    hr = device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &unsupported, sizeof(unsupported));
    ok(hr == E_FAIL, "R1_UNORM: CheckFeatureSupport: %#lx\n", hr);
    ok(unsupported.Support1 == D3D12_FORMAT_SUPPORT1_NONE, "R1_UNORM: got %#x\n", unsupported.Support1);
    unsupported.Format = static_cast<DXGI_FORMAT>(LAST_LISTED_FORMAT + 1);
    hr = device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &unsupported, sizeof(unsupported));
    ok(hr == E_FAIL, "format %u: CheckFeatureSupport: %#lx\n", LAST_LISTED_FORMAT + 1, hr);

    hr = device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options));
    ok(hr == S_OK, "options: CheckFeatureSupport: %#lx\n", hr);
    for (DXGI_FORMAT entry : logic_op_formats)
    {
        UINT support = QuerySupport(device, entry).Support2;

        ok(!!(support & D3D12_FORMAT_SUPPORT2_OUTPUT_MERGER_LOGIC_OP) == !!options.OutputMergerLogicOp,
           "format %u: got %#x with logic op %u\n", entry, support, options.OutputMergerLogicOp);
    }
    ok(!(QuerySupport(device, DXGI_FORMAT_R8G8B8A8_UNORM).Support2 & D3D12_FORMAT_SUPPORT2_OUTPUT_MERGER_LOGIC_OP),
       "R8G8B8A8_UNORM reports logic op\n");
    ok(!!(QuerySupport(device, DXGI_FORMAT_R8G8B8A8_UNORM).Support2 & D3D12_FORMAT_SUPPORT2_TILED)
       == (options.TiledResourcesTier != D3D12_TILED_RESOURCES_TIER_NOT_SUPPORTED),
       "R8G8B8A8_UNORM tiled support is wrong for tier %u\n", options.TiledResourcesTier);
    ok(!(QuerySupport(device, DXGI_FORMAT_D24_UNORM_S8_UINT).Support2 & D3D12_FORMAT_SUPPORT2_TILED),
       "D24_UNORM_S8_UINT reports tiled support\n");
    ok(!(QuerySupport(device, DXGI_FORMAT_NV12).Support2 & D3D12_FORMAT_SUPPORT2_TILED),
       "NV12 reports tiled support\n");
    ok(!!(QuerySupport(device, DXGI_FORMAT_R32_FLOAT).Support2 & D3D12_FORMAT_SUPPORT2_UAV_ATOMIC_EXCHANGE),
       "R32_FLOAT has no atomic exchange\n");
    ok(!!(QuerySupport(device, DXGI_FORMAT_NV12).Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE),
       "NV12 has no typed store\n");

    quality.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    quality.SampleCount = 4;
    hr = device->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &quality, sizeof(quality));
    ok(hr == S_OK, "quality: CheckFeatureSupport: %#lx\n", hr);
    ok(quality.NumQualityLevels >= 1, "D24_UNORM_S8_UINT has no 4x multisampling\n");
    ok(!!(QuerySupport(device, DXGI_FORMAT_R24_UNORM_X8_TYPELESS).Support1 & D3D12_FORMAT_SUPPORT1_MULTISAMPLE_LOAD),
       "A multisampled D24_UNORM_S8_UINT cannot be read\n");

    {
        const UINT video_bits = D3D12_FORMAT_SUPPORT1_DECODER_OUTPUT | D3D12_FORMAT_SUPPORT1_VIDEO_PROCESSOR_OUTPUT
                | D3D12_FORMAT_SUPPORT1_VIDEO_PROCESSOR_INPUT | D3D12_FORMAT_SUPPORT1_VIDEO_ENCODER;
        const BOOL tiled = options.TiledResourcesTier != D3D12_TILED_RESOURCES_TIER_NOT_SUPPORTED;
        D3D12_FEATURE_DATA_FORMAT_SUPPORT any = QuerySupport(device, DXGI_FORMAT_UNKNOWN);

        ok(any.Support1 == D3D12_FORMAT_SUPPORT1_BUFFER && any.Support2 == (tiled ? D3D12_FORMAT_SUPPORT2_TILED : 0),
           "UNKNOWN: %#x %#x for tier %u\n", any.Support1, any.Support2, options.TiledResourcesTier);
        ok(!(QuerySupport(device, DXGI_FORMAT_AYUV).Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD),
           "AYUV reports typed UAV loads\n");
        if (d3d12_test_is_software(device))
        {
            ok(!(QuerySupport(device, DXGI_FORMAT_R8G8B8A8_UNORM).Support1 & video_bits),
               "R8G8B8A8_UNORM reports video support on the software adapter\n");
            D3D12_FEATURE_DATA_FORMAT_SUPPORT nv12 = {DXGI_FORMAT_NV12};

            device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &nv12, sizeof(nv12));
            ok(!(nv12.Support1 & video_bits), "NV12 reports video support on the software adapter\n");
        }

        memset(&quality, 0, sizeof(quality));
        quality.Format = static_cast<DXGI_FORMAT>(116);
        quality.SampleCount = 1;
        quality.NumQualityLevels = 0xcdcdcdcd;
        hr = device->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &quality, sizeof(quality));
        ok(hr == E_FAIL && quality.NumQualityLevels == 0xcdcdcdcd, "undefined format: %#lx, %#x levels\n",
           hr, quality.NumQualityLevels);
        quality.Format = DXGI_FORMAT_R32G32B32_FLOAT;
        quality.Flags = D3D12_MULTISAMPLE_QUALITY_LEVELS_FLAG_TILED_RESOURCE;
        hr = device->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &quality, sizeof(quality));
        ok(hr == S_OK && !quality.NumQualityLevels, "tiled R32G32B32_FLOAT: %#lx, %u levels\n",
           hr, quality.NumQualityLevels);
        quality.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        hr = device->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &quality, sizeof(quality));
        ok(hr == S_OK && quality.NumQualityLevels == (tiled ? 1u : 0u), "tiled R8G8B8A8_UNORM: %#lx, %u levels\n",
           hr, quality.NumQualityLevels);
        quality.SampleCount = 2;
        hr = device->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &quality, sizeof(quality));
        ok(hr == S_OK && !quality.NumQualityLevels, "tiled 2x R8G8B8A8_UNORM: %#lx, %u levels\n", hr,
           quality.NumQualityLevels);
        quality.SampleCount = 8;
        hr = device->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &quality, sizeof(quality));
        ok(hr == S_OK && !quality.NumQualityLevels, "tiled 8x R8G8B8A8_UNORM: %#lx, %u levels\n", hr,
           quality.NumQualityLevels);
    }

    device->Release();
}

static BOOL KnownFormat(UINT format)
{
    return (format <= LAST_LISTED_FORMAT && format != DXGI_FORMAT_R1_UNORM)
            || format == DXGI_FORMAT_SAMPLER_FEEDBACK_MIN_MIP_OPAQUE
            || format == DXGI_FORMAT_SAMPLER_FEEDBACK_MIP_REGION_USED_OPAQUE;
}

static BOOL PartialDepthFormat(UINT format)
{
    return format == DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS || format == DXGI_FORMAT_X32_TYPELESS_G8X24_UINT
            || format == DXGI_FORMAT_R24_UNORM_X8_TYPELESS || format == DXGI_FORMAT_X24_TYPELESS_G8_UINT;
}

static BOOL LogicOpFormat(UINT format)
{
    for (DXGI_FORMAT entry : logic_op_formats)
        if (entry == format) return TRUE;
    return FALSE;
}

static void CheckDerivedSupport(ID3D12Device *device, UINT format)
{
    D3D12_FEATURE_DATA_FORMAT_SUPPORT support = {static_cast<DXGI_FORMAT>(format)};
    D3D12_FEATURE_DATA_D3D12_OPTIONS options = {};
    D3D12_FEATURE_DATA_D3D12_OPTIONS7 options7 = {};
    const HRESULT hr = device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support));

    device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options));
    device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS7, &options7, sizeof(options7));
    ok(!(support.Support2 & D3D12_FORMAT_SUPPORT2_MULTIPLANE_OVERLAY), "format %u: overlay in %#x\n", format,
       support.Support2);
    ok(!(support.Support1 & D3D12_FORMAT_SUPPORT1_BLENDABLE)
            || (support.Support1 & D3D12_FORMAT_SUPPORT1_RENDER_TARGET), "format %u: blendable, no target in %#x\n",
       format, support.Support1);
    if (SUCCEEDED(hr))
        ok(!!(support.Support2 & D3D12_FORMAT_SUPPORT2_OUTPUT_MERGER_LOGIC_OP)
                == (options.OutputMergerLogicOp && LogicOpFormat(format)), "format %u: logic op in %#x\n", format,
           support.Support2);
    if (format > LAST_LISTED_FORMAT)
    {
        if (options7.SamplerFeedbackTier == D3D12_SAMPLER_FEEDBACK_TIER_NOT_SUPPORTED)
            ok(hr == E_FAIL && !support.Support1 && !support.Support2, "format %u: %#lx, %#x %#x\n", format, hr,
               support.Support1, support.Support2);
        else
            ok(hr == S_OK && support.Support1 == (D3D12_FORMAT_SUPPORT1_TEXTURE2D | D3D12_FORMAT_SUPPORT1_MIP)
                    && support.Support2 == D3D12_FORMAT_SUPPORT2_SAMPLER_FEEDBACK, "format %u: %#lx, %#x %#x\n", format,
               hr, support.Support1, support.Support2);
    }
}

static void CheckVideoSupport(ID3D12Device *device)
{
    const struct
    {
        DXGI_FORMAT format;
        UINT support;
    }
    required[] =
    {
        {DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, D3D12_FORMAT_SUPPORT1_VIDEO_PROCESSOR_OUTPUT},
        {DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, D3D12_FORMAT_SUPPORT1_VIDEO_PROCESSOR_OUTPUT},
        {DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM, D3D12_FORMAT_SUPPORT1_VIDEO_PROCESSOR_OUTPUT},
        {DXGI_FORMAT_420_OPAQUE, D3D12_FORMAT_SUPPORT1_VIDEO_PROCESSOR_INPUT
                | D3D12_FORMAT_SUPPORT1_VIDEO_PROCESSOR_OUTPUT},
    };
    D3D12_FEATURE_DATA_FORMAT_SUPPORT nv12 = {DXGI_FORMAT_NV12};

    device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &nv12, sizeof(nv12));
    if (!(nv12.Support1 & D3D12_FORMAT_SUPPORT1_VIDEO_PROCESSOR_INPUT))
    {
        skip("no video processing\n");
        return;
    }
    for (const auto &entry : required)
    {
        D3D12_FEATURE_DATA_FORMAT_SUPPORT support = {entry.format};
        const HRESULT hr = device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support));

        ok(hr == S_OK && (support.Support1 & entry.support) == entry.support, "format %u: %#lx, %#x without %#x\n",
           entry.format, hr, support.Support1, entry.support);
    }
}

static void CheckFormatNumber(ID3D12Device *device, UINT number)
{
    static const UINT sample_counts[] = {1, 2, 4, 8, 16, 32};
    const DXGI_FORMAT format = static_cast<DXGI_FORMAT>(number);
    const BOOL known = KnownFormat(number);
    D3D12_FEATURE_DATA_FORMAT_SUPPORT support = {format};
    D3D12_FEATURE_DATA_FORMAT_INFO info = {format};
    HRESULT hr;

    hr = device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_INFO, &info, sizeof(info));
    ok(hr == (known ? S_OK : E_INVALIDARG), "format %#x info: %#lx\n", number, hr);

    if (known && number) CheckDerivedSupport(device, number);
    if (!known)
    {
        support.Support1 = static_cast<D3D12_FORMAT_SUPPORT1>(~0u);
        support.Support2 = static_cast<D3D12_FORMAT_SUPPORT2>(~0u);
        hr = device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support));
        ok(hr == E_FAIL && !support.Support1 && !support.Support2, "format %#x support: %#lx, %#x %#x\n", number, hr,
           support.Support1, support.Support2);
    }

    for (UINT count : sample_counts)
    {
        D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS quality = {format, count,
                D3D12_MULTISAMPLE_QUALITY_LEVELS_FLAG_NONE, 0xcdcdcdcd};

        hr = device->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &quality, sizeof(quality));
        if (!known)
            ok(hr == E_FAIL && quality.NumQualityLevels == 0xcdcdcdcd, "format %#x, %u samples: %#lx, %#x levels\n",
               number, count, hr, quality.NumQualityLevels);
        else if (count == 1)
            ok(hr == S_OK && quality.NumQualityLevels == 1, "format %#x, 1 sample: %#lx, %#x levels\n", number, hr,
               quality.NumQualityLevels);
        else if (PartialDepthFormat(number))
            ok(hr == S_OK && !quality.NumQualityLevels, "format %#x, %u samples: %#lx, %#x levels\n", number, count,
               hr, quality.NumQualityLevels);
        else
            ok(hr == S_OK && quality.NumQualityLevels != 0xcdcdcdcd, "format %#x, %u samples: %#lx, %#x levels\n",
               number, count, hr, quality.NumQualityLevels);
    }
}

static void RunFormatNumbers(void *)
{
    ID3D12Device *device;

    if (!(device = d3d12_test_create_device())) return;
    for (UINT format = 0; format <= DXGI_FORMAT_A4B4G4R4_UNORM + 1; ++format)
        CheckFormatNumber(device, format);
    CheckFormatNumber(device, 0x7fffffff);
    CheckVideoSupport(device);
    device->Release();
}

START_TEST(formatsupport)
{
    d3d12_test_bounded("format numbers", RunFormatNumbers, NULL, D3D12_TEST_BUDGET);
    d3d12_test_bounded("formatsupport", RunFormatSupport, NULL, D3D12_TEST_BUDGET);
}
