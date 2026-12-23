/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Creating an object without an output pointer validates the description and creates nothing
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d10_1.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wine/test.h>

static const char shader_source[] =
    "struct vs_out { float4 position : SV_POSITION; };\n"
    "vs_out vs_main(float3 position : POSITION) { vs_out o; o.position = float4(position, 1.0); return o; }\n"
    "float4 ps_main(vs_out i) : SV_TARGET { return float4(0.0, 1.0, 0.0, 1.0); }\n"
    "[maxvertexcount(3)] void gs_main(triangle vs_out i[3], inout TriangleStream<vs_out> s)\n"
    "{ s.Append(i[0]); s.Append(i[1]); s.Append(i[2]); }\n"
    "RWBuffer<uint> u : register(u0);\n"
    "[numthreads(1, 1, 1)] void cs_main(uint3 id : SV_DispatchThreadID) { u[id.x] = id.x; }\n";

static ID3DBlob *Compile(const char *entry, const char *target)
{
    ID3DBlob *code = NULL, *errors = NULL;
    HRESULT hr;

    hr = D3DCompile(shader_source, sizeof(shader_source) - 1, NULL, NULL, NULL, entry, target, 0, 0, &code, &errors);
    ok(hr == S_OK, "D3DCompile(%s) returned %#lx\n", entry, hr);
    if (errors)
        ID3D10Blob_Release(errors);
    return code;
}

static ID3D11Texture2D *CreateTexture(ID3D11Device *device, DXGI_FORMAT format, UINT bind)
{
    D3D11_TEXTURE2D_DESC desc = {0};
    ID3D11Texture2D *texture = NULL;
    HRESULT hr;

    desc.Width = 16;
    desc.Height = 16;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = bind;
    hr = ID3D11Device_CreateTexture2D(device, &desc, NULL, &texture);
    ok(hr == S_OK, "CreateTexture2D(format %u, bind %#x) returned %#lx\n", format, bind, hr);
    return texture;
}

static void TestResources(ID3D11Device *device)
{
    D3D11_TEXTURE1D_DESC desc1d = {0};
    D3D11_TEXTURE2D_DESC desc2d = {0};
    D3D11_TEXTURE3D_DESC desc3d = {0};
    D3D11_BUFFER_DESC buffer = {0};
    HRESULT hr;

    buffer.ByteWidth = 64;
    buffer.Usage = D3D11_USAGE_DEFAULT;
    buffer.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    hr = ID3D11Device_CreateBuffer(device, &buffer, NULL, NULL);
    ok(hr == S_FALSE, "buffer: %#lx\n", hr);
    buffer.ByteWidth = 0;
    hr = ID3D11Device_CreateBuffer(device, &buffer, NULL, NULL);
    ok(hr == E_INVALIDARG, "empty buffer: %#lx\n", hr);
    buffer.ByteWidth = 20;
    buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    hr = ID3D11Device_CreateBuffer(device, &buffer, NULL, NULL);
    ok(hr == E_INVALIDARG, "unaligned constant buffer: %#lx\n", hr);

    desc1d.Width = 16;
    desc1d.MipLevels = 1;
    desc1d.ArraySize = 1;
    desc1d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc1d.Usage = D3D11_USAGE_DEFAULT;
    desc1d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    hr = ID3D11Device_CreateTexture1D(device, &desc1d, NULL, NULL);
    ok(hr == S_FALSE, "texture 1D: %#lx\n", hr);
    desc1d.Width = 0;
    hr = ID3D11Device_CreateTexture1D(device, &desc1d, NULL, NULL);
    ok(hr == E_INVALIDARG, "empty texture 1D: %#lx\n", hr);

    desc2d.Width = 16;
    desc2d.Height = 16;
    desc2d.MipLevels = 1;
    desc2d.ArraySize = 1;
    desc2d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc2d.SampleDesc.Count = 1;
    desc2d.Usage = D3D11_USAGE_DEFAULT;
    desc2d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    hr = ID3D11Device_CreateTexture2D(device, &desc2d, NULL, NULL);
    ok(hr == S_FALSE, "texture 2D: %#lx\n", hr);
    desc2d.Width = 0;
    hr = ID3D11Device_CreateTexture2D(device, &desc2d, NULL, NULL);
    ok(hr == E_INVALIDARG, "empty texture 2D: %#lx\n", hr);

    desc3d.Width = 16;
    desc3d.Height = 16;
    desc3d.Depth = 4;
    desc3d.MipLevels = 1;
    desc3d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc3d.Usage = D3D11_USAGE_DEFAULT;
    desc3d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    hr = ID3D11Device_CreateTexture3D(device, &desc3d, NULL, NULL);
    ok(hr == S_FALSE, "texture 3D: %#lx\n", hr);
    desc3d.Width = 0;
    hr = ID3D11Device_CreateTexture3D(device, &desc3d, NULL, NULL);
    ok(hr == E_INVALIDARG, "empty texture 3D: %#lx\n", hr);
}

static void TestViewsOf(ID3D11Device *device, ID3D11Texture2D *srv_texture, ID3D11Texture2D *rtv_texture,
        ID3D11Texture2D *dsv_texture, ID3D11Texture2D *uav_texture);

static void TestViews(ID3D11Device *device)
{
    ID3D11Texture2D *srv_texture, *rtv_texture, *dsv_texture, *uav_texture;

    srv_texture = CreateTexture(device, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE);
    rtv_texture = CreateTexture(device, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET);
    dsv_texture = CreateTexture(device, DXGI_FORMAT_D24_UNORM_S8_UINT, D3D11_BIND_DEPTH_STENCIL);
    uav_texture = CreateTexture(device, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
    if (srv_texture && rtv_texture && dsv_texture && uav_texture)
        TestViewsOf(device, srv_texture, rtv_texture, dsv_texture, uav_texture);

    if (srv_texture) ID3D11Texture2D_Release(srv_texture);
    if (rtv_texture) ID3D11Texture2D_Release(rtv_texture);
    if (dsv_texture) ID3D11Texture2D_Release(dsv_texture);
    if (uav_texture) ID3D11Texture2D_Release(uav_texture);
}

static void TestViewsOf(ID3D11Device *device, ID3D11Texture2D *srv_texture, ID3D11Texture2D *rtv_texture,
        ID3D11Texture2D *dsv_texture, ID3D11Texture2D *uav_texture)
{
    D3D11_SHADER_RESOURCE_VIEW_DESC srv = {0};
    HRESULT hr;

    hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource *)srv_texture, NULL, NULL);
    ok(hr == S_FALSE, "shader resource view: %#lx\n", hr);
    srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srv.Texture2D.MipLevels = 2;
    hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource *)srv_texture, &srv, NULL);
    ok(hr == E_INVALIDARG, "shader resource view past the last mip: %#lx\n", hr);
    hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource *)rtv_texture, NULL, NULL);
    ok(hr == E_INVALIDARG, "shader resource view without the bind flag: %#lx\n", hr);

    hr = ID3D11Device_CreateRenderTargetView(device, (ID3D11Resource *)rtv_texture, NULL, NULL);
    ok(hr == S_FALSE, "render target view: %#lx\n", hr);
    hr = ID3D11Device_CreateRenderTargetView(device, (ID3D11Resource *)srv_texture, NULL, NULL);
    ok(hr == E_INVALIDARG, "render target view without the bind flag: %#lx\n", hr);

    hr = ID3D11Device_CreateDepthStencilView(device, (ID3D11Resource *)dsv_texture, NULL, NULL);
    ok(hr == S_FALSE, "depth stencil view: %#lx\n", hr);
    hr = ID3D11Device_CreateDepthStencilView(device, (ID3D11Resource *)srv_texture, NULL, NULL);
    ok(hr == E_INVALIDARG, "depth stencil view without the bind flag: %#lx\n", hr);

    hr = ID3D11Device_CreateUnorderedAccessView(device, (ID3D11Resource *)uav_texture, NULL, NULL);
    ok(hr == S_FALSE, "unordered access view: %#lx\n", hr);
    hr = ID3D11Device_CreateUnorderedAccessView(device, (ID3D11Resource *)srv_texture, NULL, NULL);
    ok(hr == E_INVALIDARG, "unordered access view without the bind flag: %#lx\n", hr);
}

static void TestShadersOf(ID3D11Device *device, ID3DBlob *vs, ID3DBlob *ps, ID3DBlob *gs, ID3DBlob *cs);

static void TestShaders(ID3D11Device *device)
{
    ID3DBlob *vs, *ps, *gs, *cs;

    vs = Compile("vs_main", "vs_4_0");
    ps = Compile("ps_main", "ps_4_0");
    gs = Compile("gs_main", "gs_4_0");
    cs = Compile("cs_main", "cs_5_0");
    if (vs && ps && gs && cs)
        TestShadersOf(device, vs, ps, gs, cs);

    if (vs) ID3D10Blob_Release(vs);
    if (ps) ID3D10Blob_Release(ps);
    if (gs) ID3D10Blob_Release(gs);
    if (cs) ID3D10Blob_Release(cs);
}

static void TestShadersOf(ID3D11Device *device, ID3DBlob *vs, ID3DBlob *ps, ID3DBlob *gs, ID3DBlob *cs)
{
    static const D3D11_INPUT_ELEMENT_DESC element = { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                                                      D3D11_INPUT_PER_VERTEX_DATA, 0 };
    static const D3D11_INPUT_ELEMENT_DESC missing = { "TEXCOORD", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                                                      D3D11_INPUT_PER_VERTEX_DATA, 0 };
    static const DWORD junk[] = { 0x12345678, 0x9abcdef0, 0x0badf00d, 0xdeadbeef };
    HRESULT hr;

    hr = ID3D11Device_CreateVertexShader(device, ID3D10Blob_GetBufferPointer(vs), ID3D10Blob_GetBufferSize(vs), NULL, NULL);
    ok(hr == S_FALSE, "vertex shader: %#lx\n", hr);
    hr = ID3D11Device_CreateVertexShader(device, junk, sizeof(junk), NULL, NULL);
    ok(hr == E_INVALIDARG, "junk vertex shader: %#lx\n", hr);
    hr = ID3D11Device_CreateVertexShader(device, ID3D10Blob_GetBufferPointer(ps), ID3D10Blob_GetBufferSize(ps), NULL, NULL);
    ok(hr == E_INVALIDARG, "pixel shader as vertex shader: %#lx\n", hr);

    hr = ID3D11Device_CreatePixelShader(device, ID3D10Blob_GetBufferPointer(ps), ID3D10Blob_GetBufferSize(ps), NULL, NULL);
    ok(hr == S_FALSE, "pixel shader: %#lx\n", hr);
    hr = ID3D11Device_CreatePixelShader(device, junk, sizeof(junk), NULL, NULL);
    ok(hr == E_INVALIDARG, "junk pixel shader: %#lx\n", hr);

    hr = ID3D11Device_CreateGeometryShader(device, ID3D10Blob_GetBufferPointer(gs), ID3D10Blob_GetBufferSize(gs), NULL, NULL);
    ok(hr == S_FALSE, "geometry shader: %#lx\n", hr);
    hr = ID3D11Device_CreateGeometryShader(device, junk, sizeof(junk), NULL, NULL);
    ok(hr == E_INVALIDARG, "junk geometry shader: %#lx\n", hr);

    hr = ID3D11Device_CreateComputeShader(device, ID3D10Blob_GetBufferPointer(cs), ID3D10Blob_GetBufferSize(cs), NULL, NULL);
    ok(hr == S_FALSE, "compute shader: %#lx\n", hr);
    hr = ID3D11Device_CreateComputeShader(device, junk, sizeof(junk), NULL, NULL);
    ok(hr == E_INVALIDARG, "junk compute shader: %#lx\n", hr);

    hr = ID3D11Device_CreateInputLayout(device, &element, 1, ID3D10Blob_GetBufferPointer(vs), ID3D10Blob_GetBufferSize(vs), NULL);
    ok(hr == S_FALSE, "input layout: %#lx\n", hr);
    hr = ID3D11Device_CreateInputLayout(device, &missing, 1, ID3D10Blob_GetBufferPointer(vs), ID3D10Blob_GetBufferSize(vs), NULL);
    ok(hr == E_INVALIDARG, "input layout without the shader's input: %#lx\n", hr);
}

static void TestStates(ID3D11Device *device)
{
    D3D11_DEPTH_STENCIL_DESC depth = {0};
    D3D11_RASTERIZER_DESC raster = {0};
    D3D11_SAMPLER_DESC sampler = {0};
    D3D11_BLEND_DESC blend = {0};
    D3D11_QUERY_DESC query = {0};
    HRESULT hr;

    blend.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    blend.RenderTarget[0].DestBlend = D3D11_BLEND_ZERO;
    blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
    blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    hr = ID3D11Device_CreateBlendState(device, &blend, NULL);
    ok(hr == S_FALSE, "blend state: %#lx\n", hr);
    hr = ID3D11Device_CreateBlendState(device, NULL, NULL);
    ok(hr == E_INVALIDARG, "blend state without a description: %#lx\n", hr);

    depth.DepthEnable = TRUE;
    depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    depth.DepthFunc = D3D11_COMPARISON_LESS;
    depth.FrontFace.StencilFailOp = depth.FrontFace.StencilDepthFailOp = depth.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
    depth.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
    depth.BackFace = depth.FrontFace;
    hr = ID3D11Device_CreateDepthStencilState(device, &depth, NULL);
    ok(hr == S_FALSE, "depth stencil state: %#lx\n", hr);
    hr = ID3D11Device_CreateDepthStencilState(device, NULL, NULL);
    ok(hr == E_INVALIDARG, "depth stencil state without a description: %#lx\n", hr);

    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_BACK;
    raster.DepthClipEnable = TRUE;
    hr = ID3D11Device_CreateRasterizerState(device, &raster, NULL);
    ok(hr == S_FALSE, "rasterizer state: %#lx\n", hr);
    raster.FillMode = 0;
    hr = ID3D11Device_CreateRasterizerState(device, &raster, NULL);
    ok(hr == E_INVALIDARG, "rasterizer state with fill mode 0: %#lx\n", hr);
    raster.FillMode = 1;
    hr = ID3D11Device_CreateRasterizerState(device, &raster, NULL);
    ok(hr == E_INVALIDARG, "rasterizer state with fill mode 1: %#lx\n", hr);
    raster.FillMode = 4;
    hr = ID3D11Device_CreateRasterizerState(device, &raster, NULL);
    ok(hr == E_INVALIDARG, "rasterizer state with fill mode 4: %#lx\n", hr);
    raster.FillMode = D3D11_FILL_WIREFRAME;
    raster.CullMode = 0;
    hr = ID3D11Device_CreateRasterizerState(device, &raster, NULL);
    ok(hr == E_INVALIDARG, "rasterizer state with cull mode 0: %#lx\n", hr);
    raster.CullMode = 4;
    hr = ID3D11Device_CreateRasterizerState(device, &raster, NULL);
    ok(hr == E_INVALIDARG, "rasterizer state with cull mode 4: %#lx\n", hr);
    raster.CullMode = D3D11_CULL_NONE;
    hr = ID3D11Device_CreateRasterizerState(device, &raster, NULL);
    ok(hr == S_FALSE, "wireframe rasterizer state without culling: %#lx\n", hr);

    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;
    hr = ID3D11Device_CreateSamplerState(device, &sampler, NULL);
    ok(hr == S_FALSE, "sampler state: %#lx\n", hr);
    sampler.AddressU = 0;
    hr = ID3D11Device_CreateSamplerState(device, &sampler, NULL);
    ok(hr == E_INVALIDARG, "sampler state with address mode 0: %#lx\n", hr);
    sampler.AddressU = D3D11_TEXTURE_ADDRESS_MIRROR_ONCE;
    sampler.AddressV = 0;
    hr = ID3D11Device_CreateSamplerState(device, &sampler, NULL);
    ok(hr == E_INVALIDARG, "sampler state with V address mode 0: %#lx\n", hr);
    sampler.AddressV = D3D11_TEXTURE_ADDRESS_BORDER;
    sampler.AddressW = 6;
    hr = ID3D11Device_CreateSamplerState(device, &sampler, NULL);
    ok(hr == E_INVALIDARG, "sampler state with W address mode 6: %#lx\n", hr);
    sampler.AddressW = D3D11_TEXTURE_ADDRESS_MIRROR;
    hr = ID3D11Device_CreateSamplerState(device, &sampler, NULL);
    ok(hr == S_FALSE, "sampler state with mirror-once, border and mirror: %#lx\n", hr);

    query.Query = D3D11_QUERY_EVENT;
    hr = ID3D11Device_CreateQuery(device, &query, NULL);
    ok(hr == S_FALSE, "query: %#lx\n", hr);
    query.Query = 1000;
    hr = ID3D11Device_CreateQuery(device, &query, NULL);
    ok(hr == E_INVALIDARG, "unknown query: %#lx\n", hr);

    query.Query = D3D11_QUERY_OCCLUSION_PREDICATE;
    hr = ID3D11Device_CreatePredicate(device, &query, NULL);
    ok(hr == S_FALSE, "predicate: %#lx\n", hr);
    query.Query = D3D11_QUERY_EVENT;
    hr = ID3D11Device_CreatePredicate(device, &query, NULL);
    ok(hr == E_INVALIDARG, "event as predicate: %#lx\n", hr);
}

static void TestD3D10(void)
{
    typedef HRESULT (WINAPI *CREATE10)(IDXGIAdapter *, D3D10_DRIVER_TYPE, HMODULE, UINT, D3D10_FEATURE_LEVEL1, UINT,
            ID3D10Device1 **);
    ID3D10Texture2D *srv_texture = NULL;
    ID3D10RenderTargetView *rtv = NULL;
    ID3D10DepthStencilView *dsv = NULL;
    ID3D10RasterizerState *raster_state = NULL;
    ID3D10SamplerState *sampler_state = NULL;
    D3D10_RASTERIZER_DESC raster = {0};
    D3D10_TEXTURE2D_DESC texture = {0};
    D3D10_SAMPLER_DESC sampler = {0};
    ID3D10Device1 *device = NULL;
    HMODULE module;
    CREATE10 create;
    HRESULT hr;

    module = LoadLibraryW(L"d3d10_1.dll");
    create = module ? (CREATE10)GetProcAddress(module, "D3D10CreateDevice1") : NULL;
    hr = create ? create(NULL, D3D10_DRIVER_TYPE_HARDWARE, NULL, 0, D3D10_FEATURE_LEVEL_10_0, D3D10_1_SDK_VERSION, &device)
            : E_FAIL;
    if (FAILED(hr))
    {
        skip("no Direct3D 10 device: %#lx\n", hr);
        if (module) FreeLibrary(module);
        return;
    }

    raster.FillMode = 0;
    raster.CullMode = D3D10_CULL_BACK;
    hr = ID3D10Device1_CreateRasterizerState(device, &raster, &raster_state);
    ok(hr == E_INVALIDARG && !raster_state, "Direct3D 10 rasterizer state with fill mode 0: %#lx, %p\n", hr, raster_state);
    if (raster_state) ID3D10RasterizerState_Release(raster_state);

    sampler.Filter = D3D10_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = 0;
    sampler.AddressV = sampler.AddressW = D3D10_TEXTURE_ADDRESS_WRAP;
    sampler.MaxLOD = D3D10_FLOAT32_MAX;
    hr = ID3D10Device1_CreateSamplerState(device, &sampler, &sampler_state);
    ok(hr == E_INVALIDARG && !sampler_state, "Direct3D 10 sampler state with address mode 0: %#lx, %p\n", hr,
            sampler_state);
    if (sampler_state) ID3D10SamplerState_Release(sampler_state);

    texture.Width = 16;
    texture.Height = 16;
    texture.MipLevels = 1;
    texture.ArraySize = 1;
    texture.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    texture.SampleDesc.Count = 1;
    texture.Usage = D3D10_USAGE_DEFAULT;
    texture.BindFlags = D3D10_BIND_SHADER_RESOURCE;
    hr = ID3D10Device1_CreateTexture2D(device, &texture, NULL, &srv_texture);
    ok(hr == S_OK, "Direct3D 10 texture: %#lx\n", hr);
    if (srv_texture)
    {
        hr = ID3D10Device1_CreateRenderTargetView(device, (ID3D10Resource *)srv_texture, NULL, &rtv);
        ok(hr == E_INVALIDARG && !rtv, "Direct3D 10 render target view without the bind flag: %#lx, %p\n", hr, rtv);
        if (rtv) ID3D10RenderTargetView_Release(rtv);
        hr = ID3D10Device1_CreateDepthStencilView(device, (ID3D10Resource *)srv_texture, NULL, &dsv);
        ok(hr == E_INVALIDARG && !dsv, "Direct3D 10 depth stencil view without the bind flag: %#lx, %p\n", hr, dsv);
        if (dsv) ID3D10DepthStencilView_Release(dsv);
        ID3D10Texture2D_Release(srv_texture);
    }

    ID3D10Device1_Release(device);
    FreeLibrary(module);
}

START_TEST(null_output)
{
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    ID3D11Device *device = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1, D3D11_SDK_VERSION, &device, NULL, NULL);
    if (FAILED(hr))
    {
        skip("no feature level 11_0 device: %#lx\n", hr);
        return;
    }

    TestResources(device);
    TestViews(device);
    TestShaders(device);
    TestStates(device);
    ID3D11Device_Release(device);
    TestD3D10();
}
