/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for typed loads through unordered access views
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <d3d11_3.h>
#include <d3dcompiler.h>
#include <wine/test.h>

#define TEXELS 4u

static const char shader_source[] =
    "Texture2D<TYPE> texture_read : register(t0); Buffer<TYPE> buffer_read : register(t1);\n"
    "RWTexture2D<TYPE> texture_load : register(u0); RWBuffer<TYPE> buffer_load : register(u1);\n"
    "RWByteAddressBuffer results : register(u2);\n"
    "[numthreads(4, 1, 1)] void read(uint3 id : SV_DispatchThreadID)\n"
    "{\n"
    "    results.Store4(id.x * 32, asuint(texture_read.Load(int3(id.x, 1, 0))));\n"
    "    results.Store4(id.x * 32 + 16, asuint(buffer_read[id.x]));\n"
    "}\n"
    "[numthreads(4, 1, 1)] void load(uint3 id : SV_DispatchThreadID)\n"
    "{\n"
    "    results.Store4(id.x * 32, asuint(texture_load[uint2(id.x, 1)]));\n"
    "    results.Store4(id.x * 32 + 16, asuint(buffer_load[id.x]));\n"
    "}\n";

enum load_type { LOAD_FLOAT, LOAD_UINT, LOAD_SINT };
enum load_rule { LOAD_REQUIRED, LOAD_ADDITIONAL, LOAD_OPTIONAL };

struct load_case
{
    DXGI_FORMAT format;
    UINT bytes;
    enum load_type type;
    enum load_rule rule;
    const char *name;
};

#define CASE(format, bytes, type, rule) { DXGI_FORMAT_##format, bytes, LOAD_##type, LOAD_##rule, #format }

static const struct load_case cases[] =
{
    CASE(R32_FLOAT, 4, FLOAT, REQUIRED), CASE(R32_UINT, 4, UINT, REQUIRED), CASE(R32_SINT, 4, SINT, REQUIRED),
    CASE(R32G32B32A32_FLOAT, 16, FLOAT, ADDITIONAL), CASE(R32G32B32A32_UINT, 16, UINT, ADDITIONAL),
    CASE(R32G32B32A32_SINT, 16, SINT, ADDITIONAL), CASE(R16G16B16A16_FLOAT, 8, FLOAT, ADDITIONAL),
    CASE(R16G16B16A16_UINT, 8, UINT, ADDITIONAL), CASE(R16G16B16A16_SINT, 8, SINT, ADDITIONAL),
    CASE(R8G8B8A8_UNORM, 4, FLOAT, ADDITIONAL), CASE(R8G8B8A8_UINT, 4, UINT, ADDITIONAL),
    CASE(R8G8B8A8_SINT, 4, SINT, ADDITIONAL), CASE(R16_FLOAT, 2, FLOAT, ADDITIONAL), CASE(R16_UINT, 2, UINT, ADDITIONAL),
    CASE(R16_SINT, 2, SINT, ADDITIONAL), CASE(R8_UNORM, 1, FLOAT, ADDITIONAL), CASE(R8_UINT, 1, UINT, ADDITIONAL),
    CASE(R8_SINT, 1, SINT, ADDITIONAL),
    CASE(R16G16B16A16_UNORM, 8, FLOAT, OPTIONAL), CASE(R16G16B16A16_SNORM, 8, FLOAT, OPTIONAL),
    CASE(R32G32_FLOAT, 8, FLOAT, OPTIONAL), CASE(R32G32_UINT, 8, UINT, OPTIONAL), CASE(R32G32_SINT, 8, SINT, OPTIONAL),
    CASE(R10G10B10A2_UNORM, 4, FLOAT, OPTIONAL), CASE(R10G10B10A2_UINT, 4, UINT, OPTIONAL),
    CASE(R11G11B10_FLOAT, 4, FLOAT, OPTIONAL), CASE(R8G8B8A8_SNORM, 4, FLOAT, OPTIONAL),
    CASE(R16G16_FLOAT, 4, FLOAT, OPTIONAL), CASE(R16G16_UNORM, 4, FLOAT, OPTIONAL), CASE(R16G16_UINT, 4, UINT, OPTIONAL),
    CASE(R16G16_SNORM, 4, FLOAT, OPTIONAL), CASE(R16G16_SINT, 4, SINT, OPTIONAL), CASE(R8G8_UNORM, 2, FLOAT, OPTIONAL),
    CASE(R8G8_UINT, 2, UINT, OPTIONAL), CASE(R8G8_SNORM, 2, FLOAT, OPTIONAL), CASE(R8G8_SINT, 2, SINT, OPTIONAL),
    CASE(R16_UNORM, 2, FLOAT, OPTIONAL), CASE(R16_SNORM, 2, FLOAT, OPTIONAL), CASE(R8_SNORM, 1, FLOAT, OPTIONAL),
    CASE(A8_UNORM, 1, FLOAT, OPTIONAL), CASE(B8G8R8A8_UNORM, 4, FLOAT, OPTIONAL), CASE(B5G6R5_UNORM, 2, FLOAT, OPTIONAL),
    CASE(B5G5R5A1_UNORM, 2, FLOAT, OPTIONAL), CASE(B4G4R4A4_UNORM, 2, FLOAT, OPTIONAL),
};

/* No channel of any format is a NaN or a denormal */
static const BYTE pattern[16 * TEXELS] =
{
    0x12, 0x34, 0x56, 0x3e, 0xfe, 0x21, 0x93, 0xbf, 0x80, 0x45, 0x67, 0x40, 0x7f, 0x5a, 0xa5, 0xc1,
    0x00, 0x3c, 0x80, 0x3f, 0x01, 0x38, 0x29, 0xc2, 0xff, 0x35, 0x11, 0x42, 0x81, 0x31, 0xd2, 0x3d,
    0x66, 0x4b, 0x0c, 0xbe, 0x99, 0x2e, 0xf0, 0x41, 0x40, 0xb5, 0x3a, 0xc0, 0xc0, 0x29, 0x77, 0x3c,
    0xab, 0x48, 0xee, 0x3f, 0x55, 0x33, 0x08, 0xbf, 0x24, 0x2a, 0x9d, 0x43, 0xdb, 0x3e, 0x61, 0xbc,
};

static ID3D11Device *device;
static ID3D11DeviceContext *context;

struct load_test
{
    ID3D11ComputeShader *shaders[3][2];
    ID3D11Buffer *results, *staging;
    ID3D11UnorderedAccessView *output;
};

static ID3D11ComputeShader *create_shader(const char *type, const char *entry)
{
    const D3D_SHADER_MACRO macros[] = { { "TYPE", type }, { NULL, NULL } };
    ID3D11ComputeShader *shader = NULL;
    ID3DBlob *code = NULL;
    HRESULT hr;

    hr = D3DCompile(shader_source, sizeof(shader_source) - 1, NULL, macros, NULL, entry, "cs_5_0", 0, 0, &code, NULL);
    ok(hr == S_OK, "%s %s: %#lx\n", type, entry, hr);
    if (FAILED(hr))
        return NULL;
    hr = ID3D11Device_CreateComputeShader(device, ID3D10Blob_GetBufferPointer(code), ID3D10Blob_GetBufferSize(code), NULL, &shader);
    ok(hr == S_OK, "%s %s: CreateComputeShader %#lx\n", type, entry, hr);
    ID3D10Blob_Release(code);
    return shader;
}

static ID3D11Buffer *create_buffer(const void *data, UINT size, D3D11_USAGE usage, UINT bind, UINT access, UINT misc)
{
    D3D11_BUFFER_DESC desc = { size, usage, bind, access, misc };
    D3D11_SUBRESOURCE_DATA initial = { data };
    ID3D11Buffer *buffer = NULL;
    HRESULT hr = ID3D11Device_CreateBuffer(device, &desc, data ? &initial : NULL, &buffer);

    ok(hr == S_OK, "CreateBuffer: %#lx\n", hr);
    return buffer;
}

static BOOL init_test(struct load_test *t)
{
    static const char *const types[] = { "float4", "uint4", "int4" };
    D3D11_UNORDERED_ACCESS_VIEW_DESC output = {0};
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(types); ++i)
    {
        if (!(t->shaders[i][0] = create_shader(types[i], "read")) || !(t->shaders[i][1] = create_shader(types[i], "load")))
            return FALSE;
    }
    t->results = create_buffer(NULL, 32 * TEXELS, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0,
            D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS);
    t->staging = create_buffer(NULL, 32 * TEXELS, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0);
    if (!t->results || !t->staging)
        return FALSE;
    output.Format = DXGI_FORMAT_R32_TYPELESS;
    output.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    output.Buffer.NumElements = 8 * TEXELS;
    output.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
    hr = ID3D11Device_CreateUnorderedAccessView(device, (ID3D11Resource *)t->results, &output, &t->output);
    ok(hr == S_OK, "CreateUnorderedAccessView: %#lx\n", hr);
    return SUCCEEDED(hr);
}

static void free_test(struct load_test *t)
{
    UINT i;

    for (i = 0; i < 6; ++i)
    {
        if (t->shaders[i / 2][i % 2])
            ID3D11ComputeShader_Release(t->shaders[i / 2][i % 2]);
    }
    if (t->output)
        ID3D11UnorderedAccessView_Release(t->output);
    if (t->staging)
        ID3D11Buffer_Release(t->staging);
    if (t->results)
        ID3D11Buffer_Release(t->results);
}

static BOOL run(struct load_test *t, ID3D11ComputeShader *shader, UINT *values)
{
    D3D11_MAPPED_SUBRESOURCE map;
    HRESULT hr;

    ID3D11DeviceContext_CSSetShader(context, shader, NULL, 0);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(context, 2, 1, &t->output, NULL);
    ID3D11DeviceContext_Dispatch(context, 1, 1, 1);
    ID3D11DeviceContext_ClearState(context);
    ID3D11DeviceContext_CopyResource(context, (ID3D11Resource *)t->staging, (ID3D11Resource *)t->results);
    hr = ID3D11DeviceContext_Map(context, (ID3D11Resource *)t->staging, 0, D3D11_MAP_READ, 0, &map);
    ok(hr == S_OK, "Map: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    memcpy(values, map.pData, 32 * TEXELS);
    ID3D11DeviceContext_Unmap(context, (ID3D11Resource *)t->staging, 0);
    return TRUE;
}

static void test_load(const char *driver, struct load_test *t, const struct load_case *test, BOOL buffers)
{
    BYTE texels[2][sizeof(pattern)];
    const D3D11_SUBRESOURCE_DATA rows = { texels, sizeof(pattern) };
    UINT sampled[8 * TEXELS], loaded[8 * TEXELS], i;
    D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {0};
    D3D11_SHADER_RESOURCE_VIEW_DESC srv = {0};
    ID3D11UnorderedAccessView *uavs[2] = {0};
    ID3D11ShaderResourceView *srvs[2] = {0};
    D3D11_TEXTURE2D_DESC desc = {0};
    ID3D11Texture2D *texture = NULL;
    ID3D11Buffer *buffer;
    HRESULT hr;

    memcpy(texels[0], pattern, sizeof(pattern));
    memcpy(texels[1], pattern, sizeof(pattern));
    desc.Width = TEXELS;
    desc.Height = 2;
    desc.MipLevels = desc.ArraySize = 1;
    desc.Format = test->format;
    desc.SampleDesc.Count = 1;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
    hr = ID3D11Device_CreateTexture2D(device, &desc, &rows, &texture);
    ok(hr == S_OK, "%s: %s: CreateTexture2D %#lx\n", driver, test->name, hr);
    buffer = create_buffer(pattern, sizeof(pattern), D3D11_USAGE_DEFAULT, desc.BindFlags, 0, 0);
    if (texture && buffer)
    {
        hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource *)texture, NULL, &srvs[0]);
        ok(hr == S_OK, "%s: %s: texture read view %#lx\n", driver, test->name, hr);
        hr = ID3D11Device_CreateUnorderedAccessView(device, (ID3D11Resource *)texture, NULL, &uavs[0]);
        ok(hr == S_OK, "%s: %s: texture load view %#lx\n", driver, test->name, hr);
    }
    if (texture && buffer && buffers)
    {
        srv.Format = uav.Format = test->format;
        srv.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
        srv.Buffer.NumElements = TEXELS;
        hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource *)buffer, &srv, &srvs[1]);
        ok(hr == S_OK, "%s: %s: buffer read view %#lx\n", driver, test->name, hr);
        uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        uav.Buffer.NumElements = TEXELS;
        hr = ID3D11Device_CreateUnorderedAccessView(device, (ID3D11Resource *)buffer, &uav, &uavs[1]);
        ok(hr == S_OK, "%s: %s: buffer load view %#lx\n", driver, test->name, hr);
    }
    if (srvs[0] && uavs[0])
    {
        BOOL done;

        ID3D11DeviceContext_CSSetShaderResources(context, 0, ARRAYSIZE(srvs), srvs);
        done = run(t, t->shaders[test->type][0], sampled);
        ID3D11DeviceContext_CSSetUnorderedAccessViews(context, 0, ARRAYSIZE(uavs), uavs, NULL);
        done = done && run(t, t->shaders[test->type][1], loaded);
        for (i = 0; done && i < TEXELS; ++i)
        {
            const UINT *from = sampled + 8 * i, *to = loaded + 8 * i;

            ok(!memcmp(from, to, 16), "%s: %s: texel %u loads %08x %08x %08x %08x, reads %08x %08x %08x %08x\n", driver,
                    test->name, i, to[0], to[1], to[2], to[3], from[0], from[1], from[2], from[3]);
            ok(from[0] | from[1] | from[2] | from[3], "%s: %s: texel %u reads nothing\n", driver, test->name, i);
            ok(!memcmp(from + 4, to + 4, 16), "%s: %s: element %u loads %08x %08x %08x %08x, reads %08x %08x %08x %08x\n", driver,
                    test->name, i, to[4], to[5], to[6], to[7], from[4], from[5], from[6], from[7]);
        }
    }
    for (i = 0; i < 2; ++i)
    {
        if (srvs[i])
            ID3D11ShaderResourceView_Release(srvs[i]);
        if (uavs[i])
            ID3D11UnorderedAccessView_Release(uavs[i]);
    }
    if (buffer)
        ID3D11Buffer_Release(buffer);
    if (texture)
        ID3D11Texture2D_Release(texture);
}

static void test_driver(const char *driver, BOOL software)
{
    D3D11_FEATURE_DATA_D3D11_OPTIONS2 options = {0};
    struct load_test t = {0};
    BOOL ready;
    HRESULT hr;
    UINT i;

    hr = ID3D11Device_CheckFeatureSupport(device, D3D11_FEATURE_D3D11_OPTIONS2, &options, sizeof(options));
    ok(hr == S_OK, "%s: OPTIONS2 %#lx\n", driver, hr);
    ready = init_test(&t);
    ok(options.TypedUAVLoadAdditionalFormats || !software, "%s: no additional typed load formats\n", driver);
    for (i = 0; ready && i < ARRAYSIZE(cases); ++i)
    {
        D3D11_FEATURE_DATA_FORMAT_SUPPORT2 second = { cases[i].format };
        const BOOL required = cases[i].rule == LOAD_REQUIRED
                || (cases[i].rule == LOAD_ADDITIONAL && options.TypedUAVLoadAdditionalFormats);
        UINT first = 0;
        BOOL loads;

        ID3D11Device_CheckFormatSupport(device, cases[i].format, &first);
        ID3D11Device_CheckFeatureSupport(device, D3D11_FEATURE_FORMAT_SUPPORT2, &second, sizeof(second));
        loads = !!(second.OutFormatSupport2 & D3D11_FORMAT_SUPPORT2_UAV_TYPED_LOAD);
        ok(loads || !required, "%s: %s: typed loads are not reported: %#x\n", driver, cases[i].name, second.OutFormatSupport2);
        if (loads || required)
            test_load(driver, &t, &cases[i], !!(first & D3D11_FORMAT_SUPPORT_BUFFER));
        else
            skip("%s: %s has no typed loads\n", driver, cases[i].name);
    }
    ID3D11DeviceContext_ClearState(context);
    free_test(&t);
}

START_TEST(typed_load)
{
    static const D3D_DRIVER_TYPE types[] = { D3D_DRIVER_TYPE_WARP, D3D_DRIVER_TYPE_HARDWARE };
    static const char *const names[] = { "software", "hardware" };
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(types); ++i)
    {
        hr = D3D11CreateDevice(NULL, types[i], NULL, 0, &level, 1, D3D11_SDK_VERSION, &device, NULL, &context);
        if (FAILED(hr))
        {
            skip("no %s device: %#lx\n", names[i], hr);
            continue;
        }
        test_driver(names[i], types[i] == D3D_DRIVER_TYPE_WARP);
        ID3D11DeviceContext_Release(context);
        ID3D11Device_Release(device);
    }
}
