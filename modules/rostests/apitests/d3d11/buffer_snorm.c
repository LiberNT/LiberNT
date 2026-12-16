/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Direct3D 11 typed buffer views in SNORM formats load signed normalized values in every stage
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wine/test.h>

#define ELEMENTS 2
#define STR2(x) #x
#define STR(x) STR2(x)

static const char VertexSource[] =
    "Buffer<float4> b;\n"
    "struct o { float4 p : SV_Position; nointerpolation float4 v : VALUE; };\n"
    "o main(uint id : SV_VertexID)\n"
    "{\n"
    "    o r;\n"
    "    r.p = float4((id + 0.5f) * 2.0f / " STR(ELEMENTS) ".0f - 1.0f, 0.0f, 0.0f, 1.0f);\n"
    "    r.v = b.Load(id);\n"
    "    return r;\n"
    "}\n";

static const char PassPixelSource[] =
    "float4 main(float4 p : SV_Position, nointerpolation float4 v : VALUE) : SV_Target { return v; }\n";

static const char PositionVertexSource[] =
    "float4 main(uint id : SV_VertexID) : SV_Position\n"
    "{\n"
    "    return float4((id + 0.5f) * 2.0f / " STR(ELEMENTS) ".0f - 1.0f, 0.0f, 0.0f, 1.0f);\n"
    "}\n";

static const char LoadPixelSource[] =
    "Buffer<float4> b;\n"
    "float4 main(float4 p : SV_Position) : SV_Target { return b.Load((uint)p.x); }\n";

static const char ComputeSource[] =
    "Buffer<float4> b;\n"
    "RWStructuredBuffer<float4> u;\n"
    "[numthreads(2, 1, 1)]\n"
    "void main(uint3 id : SV_DispatchThreadID) { u[id.x] = b.Load(id.x); }\n";

typedef struct _SNORM_CASE
{
    DXGI_FORMAT Format;
    const char *Name;
    UINT Stride;
    BYTE Data[16];
    float Expected[ELEMENTS][4];
} SNORM_CASE;

#define S8(v) (BYTE)(signed char)(v)
#define S16(v) (BYTE)((short)(v) & 0xFF), (BYTE)(((short)(v) >> 8) & 0xFF)

static const SNORM_CASE Cases[] =
{
    {DXGI_FORMAT_R8G8B8A8_SNORM, "R8G8B8A8_SNORM", 4,
     {S8(127), S8(-128), S8(-127), S8(0), S8(64), S8(-64), S8(1), S8(-1)},
     {{1.0f, -1.0f, -1.0f, 0.0f}, {64.0f / 127.0f, -64.0f / 127.0f, 1.0f / 127.0f, -1.0f / 127.0f}}},
    {DXGI_FORMAT_R8G8_SNORM, "R8G8_SNORM", 2,
     {S8(127), S8(-128), S8(-64), S8(2)},
     {{1.0f, -1.0f, 0.0f, 1.0f}, {-64.0f / 127.0f, 2.0f / 127.0f, 0.0f, 1.0f}}},
    {DXGI_FORMAT_R8_SNORM, "R8_SNORM", 1,
     {S8(-127), S8(5)},
     {{-1.0f, 0.0f, 0.0f, 1.0f}, {5.0f / 127.0f, 0.0f, 0.0f, 1.0f}}},
    {DXGI_FORMAT_R16G16B16A16_SNORM, "R16G16B16A16_SNORM", 8,
     {S16(32767), S16(-32768), S16(-32767), S16(0), S16(16384), S16(-16384), S16(1), S16(-1)},
     {{1.0f, -1.0f, -1.0f, 0.0f}, {16384.0f / 32767.0f, -16384.0f / 32767.0f, 1.0f / 32767.0f, -1.0f / 32767.0f}}},
    {DXGI_FORMAT_R16G16_SNORM, "R16G16_SNORM", 4,
     {S16(-32768), S16(32767), S16(300), S16(-300)},
     {{-1.0f, 1.0f, 0.0f, 1.0f}, {300.0f / 32767.0f, -300.0f / 32767.0f, 0.0f, 1.0f}}},
    {DXGI_FORMAT_R16_SNORM, "R16_SNORM", 2,
     {S16(32767), S16(-1)},
     {{1.0f, 0.0f, 0.0f, 1.0f}, {-1.0f / 32767.0f, 0.0f, 0.0f, 1.0f}}},
};

static ID3D11Device *Device;
static ID3D11DeviceContext *Context;

static ID3DBlob *Compile(const char *Source, const char *Target)
{
    ID3DBlob *code = NULL, *errors = NULL;
    HRESULT hr;

    hr = D3DCompile(Source, strlen(Source), NULL, NULL, NULL, "main", Target, 0, 0, &code, &errors);
    ok(hr == S_OK, "D3DCompile for %s: 0x%08lx %s\n", Target, hr,
       errors ? (const char *)ID3D10Blob_GetBufferPointer(errors) : "");
    if (errors)
        ID3D10Blob_Release(errors);
    return code;
}

static ID3D11VertexShader *CreateVertexShader(const char *Source)
{
    ID3D11VertexShader *shader = NULL;
    ID3DBlob *code = Compile(Source, "vs_4_0");

    if (!code)
        return NULL;
    ok(ID3D11Device_CreateVertexShader(Device, ID3D10Blob_GetBufferPointer(code),
                                       ID3D10Blob_GetBufferSize(code), NULL, &shader) == S_OK,
       "CreateVertexShader failed\n");
    ID3D10Blob_Release(code);
    return shader;
}

static ID3D11PixelShader *CreatePixelShader(const char *Source)
{
    ID3D11PixelShader *shader = NULL;
    ID3DBlob *code = Compile(Source, "ps_4_0");

    if (!code)
        return NULL;
    ok(ID3D11Device_CreatePixelShader(Device, ID3D10Blob_GetBufferPointer(code),
                                      ID3D10Blob_GetBufferSize(code), NULL, &shader) == S_OK,
       "CreatePixelShader failed\n");
    ID3D10Blob_Release(code);
    return shader;
}

static ID3D11Buffer *CreateBuffer(UINT Size, UINT Bind, UINT Misc, UINT Stride, D3D11_USAGE Usage,
                                  UINT CpuAccess, const void *Data)
{
    D3D11_SUBRESOURCE_DATA init = {0};
    D3D11_BUFFER_DESC desc = {0};
    ID3D11Buffer *buffer = NULL;
    HRESULT hr;

    desc.ByteWidth = Size;
    desc.Usage = Usage;
    desc.BindFlags = Bind;
    desc.CPUAccessFlags = CpuAccess;
    desc.MiscFlags = Misc;
    desc.StructureByteStride = Stride;
    init.pSysMem = Data;
    hr = ID3D11Device_CreateBuffer(Device, &desc, Data ? &init : NULL, &buffer);
    ok(hr == S_OK, "CreateBuffer: 0x%08lx\n", hr);
    return buffer;
}

static ID3D11ShaderResourceView *CreateSnormView(const SNORM_CASE *Case, ID3D11Buffer **Buffer)
{
    D3D11_SHADER_RESOURCE_VIEW_DESC desc = {0};
    ID3D11ShaderResourceView *view = NULL;
    HRESULT hr;

    *Buffer = CreateBuffer(sizeof(Case->Data), D3D11_BIND_SHADER_RESOURCE, 0, 0,
                           D3D11_USAGE_IMMUTABLE, 0, Case->Data);
    if (!*Buffer)
        return NULL;
    desc.Format = Case->Format;
    desc.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
    desc.Buffer.FirstElement = 0;
    desc.Buffer.NumElements = ELEMENTS;
    hr = ID3D11Device_CreateShaderResourceView(Device, (ID3D11Resource *)*Buffer, &desc, &view);
    ok(hr == S_OK, "%s: CreateShaderResourceView: 0x%08lx\n", Case->Name, hr);
    return view;
}

static void CheckValues(const char *Stage, const SNORM_CASE *Case, const float *Values, UINT Pitch)
{
    UINT i, c;

    for (i = 0; i < ELEMENTS; i++)
    {
        const float *got = (const float *)((const BYTE *)Values + i * Pitch);

        for (c = 0; c < 4; c++)
        {
            float diff = got[c] - Case->Expected[i][c];

            ok(diff <= 1e-6f && diff >= -1e-6f, "%s %s element %u component %u: %.9g, expected %.9g\n",
               Stage, Case->Name, i, c, got[c], Case->Expected[i][c]);
        }
    }
}

static void RenderCase(const char *Stage, const SNORM_CASE *Case, ID3D11ShaderResourceView *View,
                       ID3D11Texture2D *Target, ID3D11Texture2D *Staging, BOOL VertexLoads)
{
    static const float clear[4] = {9.0f, 9.0f, 9.0f, 9.0f};
    ID3D11ShaderResourceView *none = NULL;
    ID3D11RenderTargetView *rtv = NULL;
    D3D11_MAPPED_SUBRESOURCE map;
    D3D11_VIEWPORT viewport = {0};
    HRESULT hr;

    hr = ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)Target, NULL, &rtv);
    ok(hr == S_OK, "CreateRenderTargetView: 0x%08lx\n", hr);
    if (FAILED(hr))
        return;

    viewport.Width = (float)ELEMENTS;
    viewport.Height = 1.0f;
    viewport.MaxDepth = 1.0f;
    ID3D11DeviceContext_ClearRenderTargetView(Context, rtv, clear);
    ID3D11DeviceContext_RSSetViewports(Context, 1, &viewport);
    ID3D11DeviceContext_OMSetRenderTargets(Context, 1, &rtv, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(Context, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    if (VertexLoads)
        ID3D11DeviceContext_VSSetShaderResources(Context, 0, 1, &View);
    else
        ID3D11DeviceContext_PSSetShaderResources(Context, 0, 1, &View);
    ID3D11DeviceContext_Draw(Context, ELEMENTS, 0);
    ID3D11DeviceContext_CopyResource(Context, (ID3D11Resource *)Staging, (ID3D11Resource *)Target);
    hr = ID3D11DeviceContext_Map(Context, (ID3D11Resource *)Staging, 0, D3D11_MAP_READ, 0, &map);
    ok(hr == S_OK, "Map: 0x%08lx\n", hr);
    if (hr == S_OK)
    {
        CheckValues(Stage, Case, map.pData, 4 * sizeof(float));
        ID3D11DeviceContext_Unmap(Context, (ID3D11Resource *)Staging, 0);
    }

    ID3D11DeviceContext_VSSetShaderResources(Context, 0, 1, &none);
    ID3D11DeviceContext_PSSetShaderResources(Context, 0, 1, &none);
    ID3D11DeviceContext_OMSetRenderTargets(Context, 0, NULL, NULL);
    ID3D11RenderTargetView_Release(rtv);
}

static void DrawCase(const char *Stage, const SNORM_CASE *Case, ID3D11VertexShader *Vertex,
                     ID3D11PixelShader *Pixel, BOOL VertexLoads)
{
    ID3D11Texture2D *target = NULL, *staging = NULL;
    D3D11_TEXTURE2D_DESC desc = {0};
    ID3D11ShaderResourceView *srv;
    ID3D11Buffer *buffer = NULL;

    srv = CreateSnormView(Case, &buffer);
    desc.Width = ELEMENTS;
    desc.Height = 1;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    ok(ID3D11Device_CreateTexture2D(Device, &desc, NULL, &target) == S_OK, "CreateTexture2D failed\n");
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ok(ID3D11Device_CreateTexture2D(Device, &desc, NULL, &staging) == S_OK, "CreateTexture2D failed\n");

    ID3D11DeviceContext_VSSetShader(Context, Vertex, NULL, 0);
    ID3D11DeviceContext_PSSetShader(Context, Pixel, NULL, 0);
    if (srv && target && staging)
        RenderCase(Stage, Case, srv, target, staging, VertexLoads);

    if (staging)
        ID3D11Texture2D_Release(staging);
    if (target)
        ID3D11Texture2D_Release(target);
    if (srv)
        ID3D11ShaderResourceView_Release(srv);
    if (buffer)
        ID3D11Buffer_Release(buffer);
}

static void Test_GraphicsStages(void)
{
    ID3D11VertexShader *loading_vertex, *position_vertex;
    ID3D11PixelShader *pass_pixel, *loading_pixel;
    UINT i;

    loading_vertex = CreateVertexShader(VertexSource);
    position_vertex = CreateVertexShader(PositionVertexSource);
    pass_pixel = CreatePixelShader(PassPixelSource);
    loading_pixel = CreatePixelShader(LoadPixelSource);
    if (!loading_vertex || !position_vertex || !pass_pixel || !loading_pixel)
        return;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        DrawCase("vertex", &Cases[i], loading_vertex, pass_pixel, TRUE);
        DrawCase("pixel", &Cases[i], position_vertex, loading_pixel, FALSE);
    }

    ID3D11PixelShader_Release(loading_pixel);
    ID3D11PixelShader_Release(pass_pixel);
    ID3D11VertexShader_Release(position_vertex);
    ID3D11VertexShader_Release(loading_vertex);
}

static void Test_ComputeStage(void)
{
    D3D11_UNORDERED_ACCESS_VIEW_DESC uav_desc = {0};
    ID3D11UnorderedAccessView *uav = NULL;
    ID3D11Buffer *output, *staging, *buffer;
    ID3D11ComputeShader *shader = NULL;
    ID3D11ShaderResourceView *srv;
    D3D11_MAPPED_SUBRESOURCE map;
    ID3DBlob *code;
    HRESULT hr;
    UINT i;

    code = Compile(ComputeSource, "cs_5_0");
    if (!code)
        return;
    ok(ID3D11Device_CreateComputeShader(Device, ID3D10Blob_GetBufferPointer(code),
                                        ID3D10Blob_GetBufferSize(code), NULL, &shader) == S_OK,
       "CreateComputeShader failed\n");
    ID3D10Blob_Release(code);
    output = CreateBuffer(ELEMENTS * 4 * sizeof(float), D3D11_BIND_UNORDERED_ACCESS,
                          D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 4 * sizeof(float), D3D11_USAGE_DEFAULT, 0, NULL);
    staging = CreateBuffer(ELEMENTS * 4 * sizeof(float), 0, 0, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ, NULL);
    if (!shader || !output || !staging)
        return;
    uav_desc.Format = DXGI_FORMAT_UNKNOWN;
    uav_desc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    uav_desc.Buffer.NumElements = ELEMENTS;
    ok(ID3D11Device_CreateUnorderedAccessView(Device, (ID3D11Resource *)output, &uav_desc, &uav) == S_OK,
       "CreateUnorderedAccessView failed\n");
    if (!uav)
        return;

    ID3D11DeviceContext_CSSetShader(Context, shader, NULL, 0);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(Context, 0, 1, &uav, NULL);
    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        srv = CreateSnormView(&Cases[i], &buffer);
        if (!srv)
            continue;
        ID3D11DeviceContext_CSSetShaderResources(Context, 0, 1, &srv);
        ID3D11DeviceContext_Dispatch(Context, 1, 1, 1);
        ID3D11DeviceContext_CopyResource(Context, (ID3D11Resource *)staging, (ID3D11Resource *)output);
        hr = ID3D11DeviceContext_Map(Context, (ID3D11Resource *)staging, 0, D3D11_MAP_READ, 0, &map);
        ok(hr == S_OK, "Map: 0x%08lx\n", hr);
        if (hr == S_OK)
        {
            CheckValues("compute", &Cases[i], map.pData, 4 * sizeof(float));
            ID3D11DeviceContext_Unmap(Context, (ID3D11Resource *)staging, 0);
        }
        ID3D11ShaderResourceView_Release(srv);
        ID3D11Buffer_Release(buffer);
    }

    srv = NULL;
    uav = NULL;
    ID3D11DeviceContext_CSSetShaderResources(Context, 0, 1, &srv);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(Context, 0, 1, &uav, NULL);
    ID3D11DeviceContext_CSSetShader(Context, NULL, NULL, 0);
    ID3D11Buffer_Release(staging);
    ID3D11Buffer_Release(output);
    ID3D11ComputeShader_Release(shader);
}

START_TEST(buffer_snorm)
{
    static const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL level;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, levels, ARRAYSIZE(levels), D3D11_SDK_VERSION,
                           &Device, &level, &Context);
    if (FAILED(hr))
    {
        skip("no hardware device at feature level 10_0 or higher: 0x%08lx\n", hr);
        return;
    }
    trace("feature level %#x\n", level);
    Test_GraphicsStages();
    if (level >= D3D_FEATURE_LEVEL_11_0)
        Test_ComputeStage();
    else
        skip("compute shaders need feature level 11_0\n");
    ID3D11DeviceContext_Release(Context);
    ID3D11Device_Release(Device);
}
