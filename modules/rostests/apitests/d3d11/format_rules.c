/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Format support queries for the unknown format and the second set of format support flags
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <d3d11_2.h>
#include <dxgi.h>

static HRESULT Support2(ID3D11Device *device, DXGI_FORMAT format, UINT *support2)
{
    D3D11_FEATURE_DATA_FORMAT_SUPPORT2 data = {format, 0xcdcdcdcd};
    HRESULT hr;

    hr = ID3D11Device_CheckFeatureSupport(device, D3D11_FEATURE_FORMAT_SUPPORT2, &data, sizeof(data));
    *support2 = data.OutFormatSupport2;
    return hr;
}

static BOOL Shares(ID3D11Device *device)
{
    D3D11_TEXTURE2D_DESC desc = {16, 16, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT,
            D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, D3D11_RESOURCE_MISC_SHARED};
    ID3D11Texture2D *texture = NULL;
    IDXGIResource *resource = NULL;
    HANDLE handle = NULL;

    if (FAILED(ID3D11Device_CreateTexture2D(device, &desc, NULL, &texture)))
        return FALSE;
    if (SUCCEEDED(ID3D11Texture2D_QueryInterface(texture, &IID_IDXGIResource, (void **)&resource)))
    {
        IDXGIResource_GetSharedHandle(resource, &handle);
        IDXGIResource_Release(resource);
    }
    ID3D11Texture2D_Release(texture);
    return handle != NULL;
}

static BOOL KnownFormat(UINT format)
{
    return format <= DXGI_FORMAT_B4G4R4A4_UNORM && format != DXGI_FORMAT_R1_UNORM;
}

static BOOL PartialDepthFormat(UINT format)
{
    return format == DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS || format == DXGI_FORMAT_X32_TYPELESS_G8X24_UINT
            || format == DXGI_FORMAT_R24_UNORM_X8_TYPELESS || format == DXGI_FORMAT_X24_TYPELESS_G8_UINT;
}

static BOOL TypelessOrSrgbFormat(UINT format)
{
    switch (format)
    {
        case DXGI_FORMAT_R32G32B32A32_TYPELESS: case DXGI_FORMAT_R32G32B32_TYPELESS:
        case DXGI_FORMAT_R16G16B16A16_TYPELESS: case DXGI_FORMAT_R32G32_TYPELESS:
        case DXGI_FORMAT_R32G8X24_TYPELESS: case DXGI_FORMAT_R10G10B10A2_TYPELESS:
        case DXGI_FORMAT_R8G8B8A8_TYPELESS: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        case DXGI_FORMAT_R16G16_TYPELESS: case DXGI_FORMAT_R32_TYPELESS: case DXGI_FORMAT_R24G8_TYPELESS:
        case DXGI_FORMAT_R8G8_TYPELESS: case DXGI_FORMAT_R16_TYPELESS: case DXGI_FORMAT_R8_TYPELESS:
        case DXGI_FORMAT_B8G8R8A8_TYPELESS: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8X8_TYPELESS: case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
            return TRUE;
        default:
            return FALSE;
    }
}

static void CheckFormatNumber(ID3D11Device *device, ID3D11Device2 *device2, const char *name, UINT format)
{
    const BOOL known = KnownFormat(format);
    UINT support = 0xcdcdcdcd, samples, levels;
    HRESULT hr;

    if (!known)
    {
        hr = ID3D11Device_CheckFormatSupport(device, format, &support);
        ok(hr == E_FAIL && !support, "%s format %#x support: %#lx, %#x\n", name, format, hr, support);
        levels = 0xcdcdcdcd;
        hr = ID3D11Device2_CheckMultisampleQualityLevels1(device2, format, 4, 0, &levels);
        ok(hr == E_INVALIDARG && levels == 0xcdcdcdcd, "%s format %#x: %#lx, %#x levels\n", name, format, hr, levels);
        levels = 0xcdcdcdcd;
        hr = ID3D11Device2_CheckMultisampleQualityLevels1(device2, format, 4,
                D3D11_CHECK_MULTISAMPLE_QUALITY_LEVELS_TILED_RESOURCE, &levels);
        ok(hr == E_INVALIDARG && levels == 0xcdcdcdcd, "%s tiled format %#x: %#lx, %#x levels\n", name, format, hr,
           levels);
    }
    if (TypelessOrSrgbFormat(format))
    {
        ID3D11Device_CheckFormatSupport(device, format, &support);
        ok(!(support & D3D11_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW), "%s format %#x: typed UAV in %#x\n", name,
           format, support);
    }
    for (samples = 1; samples <= D3D11_MAX_MULTISAMPLE_SAMPLE_COUNT; samples *= 2)
    {
        levels = 0xcdcdcdcd;
        hr = ID3D11Device_CheckMultisampleQualityLevels(device, format, samples, &levels);
        if (!known)
            ok(hr == E_INVALIDARG && levels == 0xcdcdcdcd, "%s format %#x, %u samples: %#lx, %#x levels\n", name, format, samples, hr,
               levels);
        else if (samples == 1)
            ok(hr == S_OK && levels == 1, "%s format %#x, 1 sample: %#lx, %#x levels\n", name, format, hr, levels);
        else if (PartialDepthFormat(format))
            ok(hr == S_OK && !levels, "%s format %#x, %u samples: %#lx, %#x levels\n", name, format, samples, hr,
               levels);
        else
            ok(hr == S_OK && levels != 0xcdcdcdcd, "%s format %#x, %u samples: %#lx, %#x levels\n", name, format,
               samples, hr, levels);
    }
}

static void CheckFormatNumbers(D3D_DRIVER_TYPE type, const char *name)
{
    ID3D11Device *device = NULL;
    ID3D11Device2 *device2 = NULL;
    UINT format;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, type, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &device, NULL, NULL);
    if (FAILED(hr))
    {
        skip("no %s device: %#lx\n", name, hr);
        return;
    }
    hr = ID3D11Device_QueryInterface(device, &IID_ID3D11Device2, (void **)&device2);
    ok(hr == S_OK, "%s: ID3D11Device2: %#lx\n", name, hr);
    if (FAILED(hr))
    {
        ID3D11Device_Release(device);
        return;
    }
    for (format = 1; format <= DXGI_FORMAT_A4B4G4R4_UNORM + 1; ++format)
        CheckFormatNumber(device, device2, name, format);
    CheckFormatNumber(device, device2, name, 0x7fffffff);
    ID3D11Device2_Release(device2);
    ID3D11Device_Release(device);
}

static BOOL ShareableFormat(UINT format, D3D_FEATURE_LEVEL level)
{
    if (level < D3D_FEATURE_LEVEL_10_0)
    {
        switch (format)
        {
            case DXGI_FORMAT_R16G16B16A16_FLOAT: case DXGI_FORMAT_R10G10B10A2_UNORM:
            case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
            case DXGI_FORMAT_R8G8_UNORM: case DXGI_FORMAT_R8_UNORM: case DXGI_FORMAT_A8_UNORM:
            case DXGI_FORMAT_BC1_UNORM: case DXGI_FORMAT_BC1_UNORM_SRGB:
            case DXGI_FORMAT_BC2_UNORM: case DXGI_FORMAT_BC2_UNORM_SRGB:
            case DXGI_FORMAT_BC3_UNORM: case DXGI_FORMAT_BC3_UNORM_SRGB:
            case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8X8_UNORM:
            case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
                return TRUE;
            default:
                return FALSE;
        }
    }
    return (format >= DXGI_FORMAT_R32G32B32A32_TYPELESS && format <= DXGI_FORMAT_R32G32B32A32_SINT)
            || (format >= DXGI_FORMAT_R16G16B16A16_TYPELESS && format <= DXGI_FORMAT_R16G16B16A16_SINT)
            || (format >= DXGI_FORMAT_R10G10B10A2_TYPELESS && format <= DXGI_FORMAT_R32_SINT)
            || (format >= DXGI_FORMAT_R8G8_TYPELESS && format <= DXGI_FORMAT_A8_UNORM)
            || (format >= DXGI_FORMAT_BC1_TYPELESS && format <= DXGI_FORMAT_BC3_UNORM_SRGB)
            || (format >= DXGI_FORMAT_B8G8R8A8_UNORM && format <= DXGI_FORMAT_B8G8R8X8_UNORM_SRGB)
            || (format >= DXGI_FORMAT_AYUV && format <= DXGI_FORMAT_P010)
            || (format >= DXGI_FORMAT_420_OPAQUE && format <= DXGI_FORMAT_Y216);
}

static BOOL DisplayableFormat(UINT format)
{
    return format == DXGI_FORMAT_R16G16B16A16_FLOAT || format == DXGI_FORMAT_R10G10B10A2_UNORM
            || format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM
            || format == DXGI_FORMAT_NV12 || format == DXGI_FORMAT_P010 || format == DXGI_FORMAT_YUY2;
}

static BOOL LogicOpFormat(UINT format)
{
    switch (format)
    {
        case DXGI_FORMAT_R32G32B32A32_UINT: case DXGI_FORMAT_R32G32B32_UINT: case DXGI_FORMAT_R16G16B16A16_UINT:
        case DXGI_FORMAT_R32G32_UINT: case DXGI_FORMAT_R10G10B10A2_UINT: case DXGI_FORMAT_R8G8B8A8_UINT:
        case DXGI_FORMAT_R16G16_UINT: case DXGI_FORMAT_R32_UINT: case DXGI_FORMAT_R8G8_UINT:
        case DXGI_FORMAT_R16_UINT: case DXGI_FORMAT_R8_UINT:
            return TRUE;
        default:
            return FALSE;
    }
}

static void CheckLevel(D3D_DRIVER_TYPE type, D3D_FEATURE_LEVEL level)
{
    D3D11_FEATURE_DATA_D3D11_OPTIONS options = {0};
    ID3D11Device *device = NULL;
    UINT format, support2;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, type, NULL, 0, &level, 1, D3D11_SDK_VERSION, &device, NULL, NULL);
    if (FAILED(hr))
    {
        skip("driver type %u has no level %#x: %#lx\n", type, level, hr);
        return;
    }
    ID3D11Device_CheckFeatureSupport(device, D3D11_FEATURE_D3D11_OPTIONS, &options, sizeof(options));
    for (format = 1; format <= DXGI_FORMAT_B4G4R4A4_UNORM; ++format)
    {
        const BOOL compressed11 = format >= DXGI_FORMAT_BC6H_TYPELESS && format <= DXGI_FORMAT_BC7_UNORM_SRGB;
        UINT support = 0, levels = 0xcdcdcdcd;

        if (!KnownFormat(format)) continue;
        ID3D11Device_CheckFormatSupport(device, format, &support);
        ok(!(support & D3D11_FORMAT_SUPPORT_BLENDABLE) || (support & D3D11_FORMAT_SUPPORT_RENDER_TARGET),
           "type %u, level %#x, format %u: blendable, no target in %#x\n", type, level, format, support);
        hr = Support2(device, format, &support2);
        ok(hr == (support2 ? S_OK : E_FAIL), "type %u, level %#x, format %u: %#lx, %#x\n", type, level, format, hr,
           support2);
        if (support)
            ok(!!(support2 & D3D11_FORMAT_SUPPORT2_SHAREABLE) == ShareableFormat(format, level),
               "type %u, level %#x, format %u: shareable in %#x\n", type, level, format, support2);
        if (support)
            ok(!!(support2 & D3D11_FORMAT_SUPPORT2_DISPLAYABLE) == DisplayableFormat(format),
               "type %u, level %#x, format %u: displayable in %#x\n", type, level, format, support2);
        if (support)
            ok(!!(support2 & D3D11_FORMAT_SUPPORT2_OUTPUT_MERGER_LOGIC_OP) == (options.OutputMergerLogicOp
                    && level >= D3D_FEATURE_LEVEL_10_0 && LogicOpFormat(format)),
               "type %u, level %#x, format %u: logic op in %#x\n", type, level, format, support2);
        hr = ID3D11Device_CheckMultisampleQualityLevels(device, format, 1, &levels);
        if (compressed11 && level < D3D_FEATURE_LEVEL_11_0)
            ok(hr == E_INVALIDARG && levels == 0xcdcdcdcd, "type %u, level %#x, format %u: %#lx, %#x levels\n", type,
               level, format, hr, levels);
        else
            ok(hr == S_OK && levels == 1, "type %u, level %#x, format %u: %#lx, %#x levels\n", type, level, format, hr,
               levels);
    }
    if (level < D3D_FEATURE_LEVEL_10_0)
    {
        hr = Support2(device, DXGI_FORMAT_R10G10B10A2_UNORM, &support2);
        ok(hr == S_OK && (support2 & D3D11_FORMAT_SUPPORT2_DISPLAYABLE) && (support2 & D3D11_FORMAT_SUPPORT2_SHAREABLE),
           "type %u, level %#x, R10G10B10A2_UNORM: %#lx, %#x\n", type, level, hr, support2);
    }
    ID3D11Device_Release(device);
}

static void CheckLevels(D3D_DRIVER_TYPE type)
{
    static const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_12_1, D3D_FEATURE_LEVEL_12_0, D3D_FEATURE_LEVEL_11_1,
            D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0, D3D_FEATURE_LEVEL_9_3,
            D3D_FEATURE_LEVEL_9_2, D3D_FEATURE_LEVEL_9_1};
    UINT i;

    for (i = 0; i < ARRAYSIZE(levels); ++i)
        CheckLevel(type, levels[i]);
}

START_TEST(format_rules)
{
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    D3D11_FEATURE_DATA_FORMAT_SUPPORT support = {DXGI_FORMAT_UNKNOWN, 0xcdcdcdcd};
    D3D11_FEATURE_DATA_D3D11_OPTIONS1 options1 = {0};
    ID3D11Device *device = NULL;
    UINT support2;
    HRESULT hr;

    CheckFormatNumbers(D3D_DRIVER_TYPE_WARP, "WARP");
    CheckFormatNumbers(D3D_DRIVER_TYPE_HARDWARE, "hardware");
    CheckLevels(D3D_DRIVER_TYPE_WARP);
    CheckLevels(D3D_DRIVER_TYPE_HARDWARE);

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1, D3D11_SDK_VERSION, &device, NULL, NULL);
    if (FAILED(hr))
    {
        skip("no feature level 11_0 device: %#lx\n", hr);
        return;
    }

    hr = ID3D11Device_CheckFeatureSupport(device, D3D11_FEATURE_FORMAT_SUPPORT, &support, sizeof(support));
    ok(hr == S_OK && support.OutFormatSupport == (D3D11_FORMAT_SUPPORT_BUFFER | D3D11_FORMAT_SUPPORT_CPU_LOCKABLE),
       "UNKNOWN: %#lx, %#x\n", hr, support.OutFormatSupport);
    hr = Support2(device, DXGI_FORMAT_UNKNOWN, &support2);
    ok(hr == E_FAIL && !support2, "UNKNOWN second support: %#lx, %#x\n", hr, support2);
    hr = Support2(device, DXGI_FORMAT_R32G32B32_TYPELESS, &support2);
    ok(hr == E_FAIL && !support2, "R32G32B32_TYPELESS second support: %#lx, %#x\n", hr, support2);

    hr = Support2(device, DXGI_FORMAT_R8G8B8A8_UNORM, &support2);
    ok(hr == S_OK && (support2 & D3D11_FORMAT_SUPPORT2_DISPLAYABLE), "R8G8B8A8_UNORM: %#lx, %#x\n", hr, support2);
    hr = Support2(device, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, &support2);
    ok(!(support2 & D3D11_FORMAT_SUPPORT2_DISPLAYABLE), "R8G8B8A8_UNORM_SRGB: %#lx, %#x\n", hr, support2);
    hr = Support2(device, DXGI_FORMAT_R32_UINT, &support2);
    ok(hr == S_OK && (support2 & D3D11_FORMAT_SUPPORT2_UAV_TYPED_LOAD) && (support2 & D3D11_FORMAT_SUPPORT2_UAV_ATOMIC_ADD),
       "R32_UINT: %#lx, %#x\n", hr, support2);
    if (SUCCEEDED(Support2(device, DXGI_FORMAT_AYUV, &support2)))
        ok(!(support2 & D3D11_FORMAT_SUPPORT2_UAV_TYPED_LOAD), "AYUV reports typed UAV loads: %#x\n", support2);

    ID3D11Device_CheckFeatureSupport(device, D3D11_FEATURE_D3D11_OPTIONS1, &options1, sizeof(options1));
    hr = Support2(device, DXGI_FORMAT_R8G8B8A8_UNORM, &support2);
    ok(!!(support2 & D3D11_FORMAT_SUPPORT2_TILED) == (options1.TiledResourcesTier != D3D11_TILED_RESOURCES_NOT_SUPPORTED),
       "R8G8B8A8_UNORM tiled %#x for tier %u\n", support2, options1.TiledResourcesTier);
    hr = Support2(device, DXGI_FORMAT_R32G32B32_FLOAT, &support2);
    ok(!(support2 & D3D11_FORMAT_SUPPORT2_TILED), "R32G32B32_FLOAT tiled: %#lx, %#x\n", hr, support2);

    if (Shares(device))
    {
        hr = Support2(device, DXGI_FORMAT_R8G8B8A8_UNORM, &support2);
        ok(!!(support2 & D3D11_FORMAT_SUPPORT2_SHAREABLE), "R8G8B8A8_UNORM is not shareable: %#x\n", support2);
        hr = Support2(device, DXGI_FORMAT_R32G32_FLOAT, &support2);
        ok(hr == S_OK && !(support2 & D3D11_FORMAT_SUPPORT2_SHAREABLE), "R32G32_FLOAT: %#lx, %#x\n", hr, support2);
        hr = Support2(device, DXGI_FORMAT_BC1_UNORM, &support2);
        ok(hr == S_OK && (support2 & D3D11_FORMAT_SUPPORT2_SHAREABLE), "BC1_UNORM: %#lx, %#x\n", hr, support2);
        hr = Support2(device, DXGI_FORMAT_BC7_UNORM, &support2);
        /* Without tiled resources BC7 has no second support flag, and the query fails. */
        ok((hr == S_OK || (hr == E_FAIL && !support2)) && !(support2 & D3D11_FORMAT_SUPPORT2_SHAREABLE),
           "BC7_UNORM: %#lx, %#x\n", hr, support2);
    }
    else
        skip("the device does not share textures\n");
    ID3D11Device_Release(device);
}
