/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for reading the depth and stencil planes through shader views
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <math.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wine/test.h>

#define SIZE 16

static const char shader_source[] =
    "#if SAMPLES > 1\n"
    "Texture2DMS<float4> depths : register(t0); Texture2DMS<uint4> stencils : register(t1);\n"
    "#define POSITION int2(5, 3), SAMPLES - 1\n"
    "#else\n"
    "Texture2D<float4> depths : register(t0); Texture2D<uint4> stencils : register(t1);\n"
    "#define POSITION int3(5, 3, 0)\n"
    "#endif\n"
    "RWByteAddressBuffer results : register(u0);\n"
    "[numthreads(1, 1, 1)] void cs()\n"
    "{\n"
    "    results.Store4(0, asuint(depths.Load(POSITION)));\n"
    "    results.Store4(16, stencils.Load(POSITION));\n"
    "}\n";

struct view_case
{
    const char *name;
    DXGI_FORMAT texture, target, depth, stencil;
    UINT stencils[4];
};

static const struct view_case cases[] =
{
    { "D16", DXGI_FORMAT_R16_TYPELESS, DXGI_FORMAT_D16_UNORM, DXGI_FORMAT_R16_UNORM, DXGI_FORMAT_UNKNOWN },
    { "D32", DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_D32_FLOAT, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_UNKNOWN },
    { "D24S8", DXGI_FORMAT_R24G8_TYPELESS, DXGI_FORMAT_D24_UNORM_S8_UINT, DXGI_FORMAT_R24_UNORM_X8_TYPELESS,
      DXGI_FORMAT_X24_TYPELESS_G8_UINT, { 0, 0x5a, 0, 1 } },
    { "D32S8", DXGI_FORMAT_R32G8X24_TYPELESS, DXGI_FORMAT_D32_FLOAT_S8X24_UINT, DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS,
      DXGI_FORMAT_X32_TYPELESS_G8X24_UINT, { 0, 0x5a, 0, 1 } },
};

static ID3D11Device *device;
static ID3D11DeviceContext *context;

static ID3D11ComputeShader *create_shader(const char *samples)
{
    const D3D_SHADER_MACRO macros[] = { { "SAMPLES", samples }, { NULL, NULL } };
    ID3D11ComputeShader *shader = NULL;
    ID3DBlob *code = NULL;
    HRESULT hr;

    hr = D3DCompile(shader_source, sizeof(shader_source) - 1, NULL, macros, NULL, "cs", "cs_5_0", 0, 0, &code, NULL);
    ok(hr == S_OK, "shader for %s samples: %#lx\n", samples, hr);
    if (FAILED(hr))
        return NULL;
    hr = ID3D11Device_CreateComputeShader(device, ID3D10Blob_GetBufferPointer(code), ID3D10Blob_GetBufferSize(code), NULL, &shader);
    ok(hr == S_OK, "CreateComputeShader for %s samples: %#lx\n", samples, hr);
    ID3D10Blob_Release(code);
    return shader;
}

static ID3D11Buffer *create_buffer(D3D11_USAGE usage, UINT bind, UINT access, UINT misc)
{
    D3D11_BUFFER_DESC desc = { 32, usage, bind, access, misc };
    ID3D11Buffer *buffer = NULL;
    HRESULT hr = ID3D11Device_CreateBuffer(device, &desc, NULL, &buffer);

    ok(hr == S_OK, "CreateBuffer: %#lx\n", hr);
    return buffer;
}

static ID3D11ShaderResourceView *create_view(ID3D11Texture2D *texture, DXGI_FORMAT format, UINT samples)
{
    D3D11_SHADER_RESOURCE_VIEW_DESC desc = {0};
    ID3D11ShaderResourceView *view = NULL;
    HRESULT hr;

    if (format == DXGI_FORMAT_UNKNOWN)
        return NULL;
    desc.Format = format;
    desc.ViewDimension = samples > 1 ? D3D11_SRV_DIMENSION_TEXTURE2DMS : D3D11_SRV_DIMENSION_TEXTURE2D;
    if (samples == 1)
        desc.Texture2D.MipLevels = 1;
    hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource *)texture, &desc, &view);
    ok(hr == S_OK, "CreateShaderResourceView(%u): %#lx\n", format, hr);
    return view;
}

static void test_views(const char *driver, const struct view_case *test, UINT samples, ID3D11ComputeShader *shader,
        ID3D11Buffer *results, ID3D11UnorderedAccessView *output, ID3D11Buffer *staging)
{
    static const FLOAT expected[4] = { 0.75f, 0.0f, 0.0f, 1.0f };
    ID3D11ShaderResourceView *views[2], *none[2] = {0};
    D3D11_DEPTH_STENCIL_VIEW_DESC target_desc = {0};
    D3D11_TEXTURE2D_DESC desc = {0};
    ID3D11DepthStencilView *target = NULL;
    ID3D11Texture2D *texture;
    D3D11_MAPPED_SUBRESOURCE map;
    HRESULT hr;
    UINT i;

    desc.Width = desc.Height = SIZE;
    desc.MipLevels = desc.ArraySize = 1;
    desc.Format = test->texture;
    desc.SampleDesc.Count = samples;
    desc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    hr = ID3D11Device_CreateTexture2D(device, &desc, NULL, &texture);
    ok(hr == S_OK, "%s: %s with %u samples: CreateTexture2D %#lx\n", driver, test->name, samples, hr);
    if (FAILED(hr))
        return;
    target_desc.Format = test->target;
    target_desc.ViewDimension = samples > 1 ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D;
    hr = ID3D11Device_CreateDepthStencilView(device, (ID3D11Resource *)texture, &target_desc, &target);
    ok(hr == S_OK, "%s: %s with %u samples: CreateDepthStencilView %#lx\n", driver, test->name, samples, hr);
    views[0] = create_view(texture, test->depth, samples);
    views[1] = create_view(texture, test->stencil, samples);
    if (target && views[0])
    {
        ID3D11DeviceContext_ClearDepthStencilView(context, target, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 0.75f, 0x5a);
        ID3D11DeviceContext_CSSetShader(context, shader, NULL, 0);
        ID3D11DeviceContext_CSSetShaderResources(context, 0, 2, views);
        ID3D11DeviceContext_CSSetUnorderedAccessViews(context, 0, 1, &output, NULL);
        ID3D11DeviceContext_Dispatch(context, 1, 1, 1);
        ID3D11DeviceContext_CSSetShaderResources(context, 0, 2, none);
        ID3D11DeviceContext_CopyResource(context, (ID3D11Resource *)staging, (ID3D11Resource *)results);
        hr = ID3D11DeviceContext_Map(context, (ID3D11Resource *)staging, 0, D3D11_MAP_READ, 0, &map);
        ok(hr == S_OK, "%s: %s with %u samples: Map %#lx\n", driver, test->name, samples, hr);
        if (SUCCEEDED(hr))
        {
            const FLOAT *depths = map.pData;
            const UINT *stencils = (const UINT *)map.pData + 4;

            for (i = 0; i < 4; ++i)
            {
                ok(fabsf(depths[i] - expected[i]) < 0.0001f, "%s: %s with %u samples: depth channel %u is %f, expected %f\n",
                        driver, test->name, samples, i, depths[i], expected[i]);
                ok(stencils[i] == test->stencils[i], "%s: %s with %u samples: stencil channel %u is %#x, expected %#x\n",
                        driver, test->name, samples, i, stencils[i], test->stencils[i]);
            }
            ID3D11DeviceContext_Unmap(context, (ID3D11Resource *)staging, 0);
        }
    }
    if (views[0])
        ID3D11ShaderResourceView_Release(views[0]);
    if (views[1])
        ID3D11ShaderResourceView_Release(views[1]);
    if (target)
        ID3D11DepthStencilView_Release(target);
    ID3D11Texture2D_Release(texture);
}

static void test_driver(const char *driver)
{
    D3D11_UNORDERED_ACCESS_VIEW_DESC desc = {0};
    ID3D11UnorderedAccessView *output = NULL;
    ID3D11ComputeShader *shaders[2];
    ID3D11Buffer *results, *staging;
    UINT i;

    shaders[0] = create_shader("1");
    shaders[1] = create_shader("4");
    results = create_buffer(D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS);
    staging = create_buffer(D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0);
    if (results)
    {
        desc.Format = DXGI_FORMAT_R32_TYPELESS;
        desc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        desc.Buffer.NumElements = 8;
        desc.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
        ok(ID3D11Device_CreateUnorderedAccessView(device, (ID3D11Resource *)results, &desc, &output) == S_OK,
                "CreateUnorderedAccessView failed\n");
    }
    if (shaders[0] && shaders[1] && output && staging)
    {
        for (i = 0; i < ARRAYSIZE(cases) * 2; ++i)
            test_views(driver, &cases[i / 2], i % 2 ? 4 : 1, shaders[i % 2], results, output, staging);
    }
    if (output)
        ID3D11UnorderedAccessView_Release(output);
    if (results)
        ID3D11Buffer_Release(results);
    if (staging)
        ID3D11Buffer_Release(staging);
    for (i = 0; i < ARRAYSIZE(shaders); ++i)
    {
        if (shaders[i])
            ID3D11ComputeShader_Release(shaders[i]);
    }
}

START_TEST(depth_views)
{
    static const struct
    {
        D3D_DRIVER_TYPE type;
        const char *name;
    }
    drivers[] =
    {
        { D3D_DRIVER_TYPE_WARP, "software" },
        { D3D_DRIVER_TYPE_HARDWARE, "hardware" },
    };
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(drivers); ++i)
    {
        hr = D3D11CreateDevice(NULL, drivers[i].type, NULL, 0, &level, 1, D3D11_SDK_VERSION, &device, NULL, &context);
        if (FAILED(hr))
        {
            skip("no %s device: %#lx\n", drivers[i].name, hr);
            continue;
        }
        test_driver(drivers[i].name);
        ID3D11DeviceContext_Release(context);
        ID3D11Device_Release(device);
    }
}
