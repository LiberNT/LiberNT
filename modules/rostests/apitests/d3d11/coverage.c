/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for alpha to coverage together with the coverage mask of a pixel shader
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <math.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wine/test.h>

#define WIDTH 8
#define SAMPLES 4
#define FULL 0xf

static const char shader_source[] =
    "cbuffer constants : register(b0) { uint4 bits[2]; };\n"
    "float alpha(float x) { uint i = (uint)x; return asfloat(bits[i / 4][i % 4]); }\n"
    "float4 vs(uint id : SV_VertexID) : SV_Position\n"
    "{ return float4(id == 1 ? 1.0 : -1.0, id == 2 ? -1.0 : 1.0, 0.5, 1); }\n"
    "float4 ps_plain(float4 p : SV_Position) : SV_Target { return float4(1, 1, 1, alpha(p.x)); }\n"
    "float4 ps_mask(float4 p : SV_Position, out uint mask : SV_Coverage) : SV_Target\n"
    "{ mask = 0x5; return float4(1, 1, 1, alpha(p.x)); }\n"
    "#ifdef READER\n"
    "Texture2DMS<float4> colors : register(t0);\n"
    "RWByteAddressBuffer results : register(u0);\n"
    "[numthreads(8, 1, 1)] void cs(uint3 id : SV_DispatchThreadID)\n"
    "{\n"
    "    uint mask = 0;\n"
    "    for (uint s = 0; s < 4; ++s) mask |= colors.Load(int2(id.x, 0), s).x > 0.5 ? 1u << s : 0;\n"
    "    results.Store(id.x * 4, mask);\n"
    "}\n"
    "#endif\n";

static const UINT alphas[WIDTH] =
{
    0x00000000, 0xbf800000, 0x7fc00000, 0xff800000, 0x3f800000, 0x40000000, 0x7f800000, 0x3f7fffff,
};

static ID3D11Device *device;
static ID3D11DeviceContext *context;

struct coverage_test
{
    ID3D11VertexShader *vertex;
    ID3D11ComputeShader *reader;
    ID3D11Buffer *constants, *results, *staging;
    ID3D11UnorderedAccessView *output;
    ID3D11Texture2D *texture;
    ID3D11RenderTargetView *target;
    ID3D11ShaderResourceView *view;
    ID3D11BlendState *blends[2];
    ID3D11RasterizerState *raster;
};

static ID3DBlob *compile(const char *entry, const char *profile)
{
    static const D3D_SHADER_MACRO macros[] = { { "READER", "1" }, { NULL, NULL } };
    ID3DBlob *code = NULL;
    HRESULT hr;

    hr = D3DCompile(shader_source, sizeof(shader_source) - 1, NULL, *entry == 'c' ? macros : NULL, NULL, entry, profile, 0, 0,
            &code, NULL);
    ok(hr == S_OK, "%s as %s: %#lx\n", entry, profile, hr);
    return code;
}

static ID3D11Buffer *create_buffer(const void *data, D3D11_USAGE usage, UINT bind, UINT access, UINT misc)
{
    D3D11_BUFFER_DESC desc = { WIDTH * 4, usage, bind, access, misc };
    D3D11_SUBRESOURCE_DATA initial = { data };
    ID3D11Buffer *buffer = NULL;
    HRESULT hr = ID3D11Device_CreateBuffer(device, &desc, data ? &initial : NULL, &buffer);

    ok(hr == S_OK, "CreateBuffer: %#lx\n", hr);
    return buffer;
}

static BOOL init_test(struct coverage_test *t)
{
    D3D11_RASTERIZER_DESC raster = { D3D11_FILL_SOLID, D3D11_CULL_NONE };
    D3D11_UNORDERED_ACCESS_VIEW_DESC output = {0};
    D3D11_TEXTURE2D_DESC desc = {0};
    D3D11_BLEND_DESC blend = {0};
    ID3DBlob *code;
    HRESULT hr;
    UINT i;

    if ((code = compile("vs", "vs_4_0")))
    {
        hr = ID3D11Device_CreateVertexShader(device, ID3D10Blob_GetBufferPointer(code), ID3D10Blob_GetBufferSize(code), NULL, &t->vertex);
        ok(hr == S_OK, "CreateVertexShader: %#lx\n", hr);
        ID3D10Blob_Release(code);
    }
    if ((code = compile("cs", "cs_5_0")))
    {
        hr = ID3D11Device_CreateComputeShader(device, ID3D10Blob_GetBufferPointer(code), ID3D10Blob_GetBufferSize(code), NULL, &t->reader);
        ok(hr == S_OK, "CreateComputeShader: %#lx\n", hr);
        ID3D10Blob_Release(code);
    }
    t->constants = create_buffer(alphas, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0);
    t->results = create_buffer(NULL, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS);
    t->staging = create_buffer(NULL, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0);
    if (!t->vertex || !t->reader || !t->constants || !t->results || !t->staging)
        return FALSE;
    output.Format = DXGI_FORMAT_R32_TYPELESS;
    output.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    output.Buffer.NumElements = WIDTH;
    output.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
    hr = ID3D11Device_CreateUnorderedAccessView(device, (ID3D11Resource *)t->results, &output, &t->output);
    ok(hr == S_OK, "CreateUnorderedAccessView: %#lx\n", hr);
    desc.Width = WIDTH;
    desc.Height = desc.MipLevels = desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = SAMPLES;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    hr = ID3D11Device_CreateTexture2D(device, &desc, NULL, &t->texture);
    ok(hr == S_OK, "CreateTexture2D: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = ID3D11Device_CreateRenderTargetView(device, (ID3D11Resource *)t->texture, NULL, &t->target);
    ok(hr == S_OK, "CreateRenderTargetView: %#lx\n", hr);
    hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource *)t->texture, NULL, &t->view);
    ok(hr == S_OK, "CreateShaderResourceView: %#lx\n", hr);
    blend.RenderTarget[0].SrcBlend = blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    blend.RenderTarget[0].DestBlend = blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
    blend.RenderTarget[0].BlendOp = blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    for (i = 0; i < ARRAYSIZE(t->blends); ++i)
    {
        blend.AlphaToCoverageEnable = i;
        hr = ID3D11Device_CreateBlendState(device, &blend, &t->blends[i]);
        ok(hr == S_OK, "CreateBlendState(%u): %#lx\n", i, hr);
    }
    raster.DepthClipEnable = TRUE;
    hr = ID3D11Device_CreateRasterizerState(device, &raster, &t->raster);
    ok(hr == S_OK, "CreateRasterizerState: %#lx\n", hr);
    return t->output && t->target && t->view && t->blends[0] && t->blends[1] && t->raster;
}

static void free_test(struct coverage_test *t)
{
    IUnknown *objects[] =
    {
        (IUnknown *)t->vertex, (IUnknown *)t->reader, (IUnknown *)t->constants, (IUnknown *)t->results, (IUnknown *)t->staging,
        (IUnknown *)t->output, (IUnknown *)t->texture, (IUnknown *)t->target, (IUnknown *)t->view, (IUnknown *)t->blends[0],
        (IUnknown *)t->blends[1], (IUnknown *)t->raster,
    };
    UINT i;

    for (i = 0; i < ARRAYSIZE(objects); ++i)
    {
        if (objects[i])
            IUnknown_Release(objects[i]);
    }
}

static BOOL read_masks(struct coverage_test *t, UINT *masks)
{
    ID3D11RenderTargetView *no_target = NULL;
    ID3D11ShaderResourceView *no_view = NULL;
    D3D11_MAPPED_SUBRESOURCE map;
    HRESULT hr;

    ID3D11DeviceContext_OMSetRenderTargets(context, 1, &no_target, NULL);
    ID3D11DeviceContext_CSSetShader(context, t->reader, NULL, 0);
    ID3D11DeviceContext_CSSetShaderResources(context, 0, 1, &t->view);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(context, 0, 1, &t->output, NULL);
    ID3D11DeviceContext_Dispatch(context, 1, 1, 1);
    ID3D11DeviceContext_CSSetShaderResources(context, 0, 1, &no_view);
    ID3D11DeviceContext_CopyResource(context, (ID3D11Resource *)t->staging, (ID3D11Resource *)t->results);
    hr = ID3D11DeviceContext_Map(context, (ID3D11Resource *)t->staging, 0, D3D11_MAP_READ, 0, &map);
    ok(hr == S_OK, "Map: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    memcpy(masks, map.pData, WIDTH * sizeof(*masks));
    ID3D11DeviceContext_Unmap(context, (ID3D11Resource *)t->staging, 0);
    return TRUE;
}

static void draw(struct coverage_test *t, ID3D11PixelShader *shader, BOOL alpha, BOOL blend_last)
{
    static const D3D11_VIEWPORT viewport = { 0, 0, 4 * WIDTH, 4 * WIDTH, 0, 1 };
    static const FLOAT black[4];

    ID3D11DeviceContext_ClearRenderTargetView(context, t->target, black);
    ID3D11DeviceContext_OMSetRenderTargets(context, 1, &t->target, NULL);
    ID3D11DeviceContext_RSSetViewports(context, 1, &viewport);
    ID3D11DeviceContext_RSSetState(context, t->raster);
    ID3D11DeviceContext_IASetPrimitiveTopology(context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(context, t->vertex, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(context, 0, 1, &t->constants);
    if (blend_last)
        ID3D11DeviceContext_PSSetShader(context, shader, NULL, 0);
    ID3D11DeviceContext_OMSetBlendState(context, t->blends[alpha], NULL, ~0u);
    if (!blend_last)
        ID3D11DeviceContext_PSSetShader(context, shader, NULL, 0);
    ID3D11DeviceContext_Draw(context, 3, 0);
}

static void test_shaders(const char *driver, struct coverage_test *t, const char *profile)
{
    static const char *const entries[2] = { "ps_plain", "ps_mask" };
    ID3D11PixelShader *shaders[2] = {0};
    UINT masks[WIDTH], i, pixel;
    ID3DBlob *code;
    HRESULT hr;

    for (i = 0; i < ARRAYSIZE(shaders); ++i)
    {
        if (!(code = compile(entries[i], profile)))
            continue;
        hr = ID3D11Device_CreatePixelShader(device, ID3D10Blob_GetBufferPointer(code), ID3D10Blob_GetBufferSize(code), NULL, &shaders[i]);
        ok(hr == S_OK, "%s: %s as %s: CreatePixelShader %#lx\n", driver, entries[i], profile, hr);
        ID3D10Blob_Release(code);
    }
    for (i = 0; i < 8 && shaders[0] && shaders[1]; ++i)
    {
        const BOOL writes_mask = i & 1, blend_last = !!(i & 4);
        const UINT whole = writes_mask ? 0x5 : FULL;
        BOOL alpha = !!(i & 2);

        draw(t, shaders[!writes_mask], alpha, blend_last);
        draw(t, shaders[writes_mask], alpha, blend_last);
        if (!read_masks(t, masks))
            break;
        if (alpha && !writes_mask && masks[0] == whole)
        {
            skip("%s: the adapter ignores alpha to coverage\n", driver);
            alpha = FALSE;
        }
        for (pixel = 0; pixel < WIDTH - 1; ++pixel)
        {
            const UINT expected = alpha && !writes_mask && pixel < 4 ? 0 : whole;

            ok(masks[pixel] == expected, "%s: %s as %s, alpha to coverage %d, blend state last %d: alpha %#x keeps %#x, expected %#x\n",
                    driver, entries[writes_mask], profile, alpha, blend_last, alphas[pixel], masks[pixel], expected);
        }
    }
    for (i = 0; i < ARRAYSIZE(shaders); ++i)
    {
        if (shaders[i])
            ID3D11PixelShader_Release(shaders[i]);
    }
}

static void test_driver(const char *driver)
{
    struct coverage_test t = {0};

    if (init_test(&t))
    {
        test_shaders(driver, &t, "ps_4_1");
        test_shaders(driver, &t, "ps_5_0");
    }
    ID3D11DeviceContext_ClearState(context);
    free_test(&t);
}

START_TEST(coverage)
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
