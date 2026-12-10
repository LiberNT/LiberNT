/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Feature Level 11_0 SM5 shaders, UAVs, structured/raw buffers, indirect and tessellation on WARP
 * COPYRIGHT:   Copyright 2026 LiberNT WDDM Team
 */

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <string.h>
#include <wine/test.h>

#define RT_SIZE 32

static ID3D11Device *g_Device;
static ID3D11DeviceContext *g_Context;

static ID3DBlob *CompileShader(const char *src, const char *profile)
{
    ID3DBlob *code = NULL, *errs = NULL;
    HRESULT hr = D3DCompile(src, strlen(src), NULL, NULL, NULL, "main", profile, 0, 0, &code, &errs);
    ok(hr == S_OK, "D3DCompile(%s) returned 0x%08lx: %s\n",
       profile, hr, errs ? (const char *)ID3D10Blob_GetBufferPointer(errs) : "");
    if (errs)
        ID3D10Blob_Release(errs);
    return code;
}

static DWORD ReadTargetPixel(ID3D11Texture2D *rt, UINT x, UINT y)
{
    D3D11_TEXTURE2D_DESC desc = {0};
    D3D11_MAPPED_SUBRESOURCE map;
    ID3D11Texture2D *staging = NULL;
    DWORD px = 0xDEADDEADu;
    HRESULT hr;

    ID3D11Texture2D_GetDesc(rt, &desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = ID3D11Device_CreateTexture2D(g_Device, &desc, NULL, &staging);
    ok(hr == S_OK, "CreateTexture2D staging: 0x%08lx\n", hr);
    if (FAILED(hr))
        return px;

    ID3D11DeviceContext_CopyResource(g_Context, (ID3D11Resource *)staging, (ID3D11Resource *)rt);
    hr = ID3D11DeviceContext_Map(g_Context, (ID3D11Resource *)staging, 0, D3D11_MAP_READ, 0, &map);
    ok(hr == S_OK, "Map staging texture: 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        px = ((const DWORD *)((const BYTE *)map.pData + y * map.RowPitch))[x];
        ID3D11DeviceContext_Unmap(g_Context, (ID3D11Resource *)staging, 0);
    }
    ID3D11Texture2D_Release(staging);
    return px;
}

static BOOL ReadBufferDwords(ID3D11Buffer *srcBuf, UINT byteSize, UINT *outWords)
{
    D3D11_BUFFER_DESC desc = {0};
    D3D11_MAPPED_SUBRESOURCE map;
    ID3D11Buffer *staging = NULL;
    HRESULT hr;

    desc.ByteWidth = byteSize;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = ID3D11Device_CreateBuffer(g_Device, &desc, NULL, &staging);
    ok(hr == S_OK, "CreateBuffer staging: 0x%08lx\n", hr);
    if (FAILED(hr))
        return FALSE;

    ID3D11DeviceContext_CopyResource(g_Context, (ID3D11Resource *)staging, (ID3D11Resource *)srcBuf);
    hr = ID3D11DeviceContext_Map(g_Context, (ID3D11Resource *)staging, 0, D3D11_MAP_READ, 0, &map);
    ok(hr == S_OK, "Map staging buffer: 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        memcpy(outWords, map.pData, byteSize);
        ID3D11DeviceContext_Unmap(g_Context, (ID3D11Resource *)staging, 0);
    }
    ID3D11Buffer_Release(staging);
    return SUCCEEDED(hr);
}

static void Test_ComputeStructuredRawAppendIndirect(void)
{
    static const char cs_src[] =
        "struct Pair { uint a; uint b; };\n"
        "StructuredBuffer<Pair> inStruct : register(t0);\n"
        "RWStructuredBuffer<Pair> outStruct : register(u0);\n"
        "RWByteAddressBuffer rawBuf : register(u1);\n"
        "[numthreads(4, 1, 1)]\n"
        "void main(uint3 tid : SV_DispatchThreadID)\n"
        "{\n"
        "    Pair p = inStruct[tid.x];\n"
        "    Pair r;\n"
        "    r.a = p.a + p.b;\n"
        "    r.b = p.a * 10u + tid.x;\n"
        "    outStruct[tid.x] = r;\n"
        "    rawBuf.Store(tid.x * 4u, r.a ^ 0xA5A50000u);\n"
        "}\n";

    static const DWORD cs_counter_producer[] =
    {
        0x43425844, 0x013163a8, 0xe7d371b8, 0x4f71e39a, 0xd479e584, 0x00000001, 0x000000c8, 0x00000003,
        0x0000002c, 0x0000003c, 0x0000004c, 0x4e475349, 0x00000008, 0x00000000, 0x00000008, 0x4e47534f,
        0x00000008, 0x00000000, 0x00000008, 0x58454853, 0x00000074, 0x00050050, 0x0000001d, 0x0100086a,
        0x0480009e, 0x0011e000, 0x00000000, 0x00000004, 0x0200005f, 0x00020012, 0x02000068, 0x00000001,
        0x0400009b, 0x00000004, 0x00000001, 0x00000001, 0x050000b2, 0x00100012, 0x00000000, 0x0011e000,
        0x00000000, 0x080000a8, 0x0011e012, 0x00000000, 0x0010000a, 0x00000000, 0x00004001, 0x00000000,
        0x0002000a, 0x0100003e,
    };

    const UINT init_pairs[8] = { 10, 1, 20, 2, 30, 3, 40, 4 };
    const UINT dispatch_args[3] = { 1, 1, 1 };
    D3D11_BUFFER_DESC bd = {0};
    D3D11_SUBRESOURCE_DATA init = {0};
    D3D11_UNORDERED_ACCESS_VIEW_DESC uavd = {0};
    ID3DBlob *cs_blob;
    ID3D11ComputeShader *cs = NULL, *cs_cnt = NULL;
    ID3D11Buffer *in_buf = NULL, *out_buf = NULL, *raw_buf = NULL, *app_buf = NULL, *cnt_buf = NULL, *arg_buf = NULL;
    ID3D11ShaderResourceView *in_srv = NULL;
    ID3D11UnorderedAccessView *uavs[2] = { NULL, NULL };
    ID3D11UnorderedAccessView *cnt_uav = NULL;
    const UINT zero_count = 0u;
    UINT out_words[8] = {0}, raw_words[4] = {0}, cnt_word = 999u;
    UINT i;

    cs_blob = CompileShader(cs_src, "cs_5_0");
    if (!cs_blob)
        return;
    ok(ID3D11Device_CreateComputeShader(g_Device, ID3D10Blob_GetBufferPointer(cs_blob),
                                        ID3D10Blob_GetBufferSize(cs_blob), NULL, &cs) == S_OK,
       "CreateComputeShader failed\n");
    ID3D10Blob_Release(cs_blob);

    ok(ID3D11Device_CreateComputeShader(g_Device, cs_counter_producer,
                                        sizeof(cs_counter_producer), NULL, &cs_cnt) == S_OK,
       "CreateComputeShader(counter producer) failed\n");

    bd.ByteWidth = sizeof(init_pairs);
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    bd.StructureByteStride = 8;
    init.pSysMem = init_pairs;
    ok(ID3D11Device_CreateBuffer(g_Device, &bd, &init, &in_buf) == S_OK, "CreateBuffer inStruct failed\n");
    ok(ID3D11Device_CreateShaderResourceView(g_Device, (ID3D11Resource *)in_buf, NULL, &in_srv) == S_OK,
       "CreateSRV inStruct failed\n");

    bd.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    ok(ID3D11Device_CreateBuffer(g_Device, &bd, NULL, &out_buf) == S_OK, "CreateBuffer outStruct failed\n");
    ok(ID3D11Device_CreateUnorderedAccessView(g_Device, (ID3D11Resource *)out_buf, NULL, &uavs[0]) == S_OK,
       "CreateUAV outStruct failed\n");

    memset(&bd, 0, sizeof(bd));
    bd.ByteWidth = 16;
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
    ok(ID3D11Device_CreateBuffer(g_Device, &bd, NULL, &raw_buf) == S_OK, "CreateBuffer rawBuf failed\n");
    memset(&uavd, 0, sizeof(uavd));
    uavd.Format = DXGI_FORMAT_R32_TYPELESS;
    uavd.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    uavd.Buffer.NumElements = 4;
    uavd.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
    ok(ID3D11Device_CreateUnorderedAccessView(g_Device, (ID3D11Resource *)raw_buf, &uavd, &uavs[1]) == S_OK,
       "CreateUAV rawBuf failed\n");

    memset(&bd, 0, sizeof(bd));
    bd.ByteWidth = 16;
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    bd.StructureByteStride = 4;
    ok(ID3D11Device_CreateBuffer(g_Device, &bd, NULL, &app_buf) == S_OK, "CreateBuffer appendBuf failed\n");
    memset(&uavd, 0, sizeof(uavd));
    uavd.Format = DXGI_FORMAT_UNKNOWN;
    uavd.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    uavd.Buffer.NumElements = 4;
    uavd.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_COUNTER;
    ok(ID3D11Device_CreateUnorderedAccessView(g_Device, (ID3D11Resource *)app_buf, &uavd, &cnt_uav) == S_OK,
       "CreateUAV counterBuf failed\n");

    memset(&bd, 0, sizeof(bd));
    bd.ByteWidth = 4;
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    ok(ID3D11Device_CreateBuffer(g_Device, &bd, NULL, &cnt_buf) == S_OK, "CreateBuffer cnt_buf failed\n");

    memset(&bd, 0, sizeof(bd));
    bd.ByteWidth = sizeof(dispatch_args);
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.MiscFlags = D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS;
    init.pSysMem = dispatch_args;
    ok(ID3D11Device_CreateBuffer(g_Device, &bd, &init, &arg_buf) == S_OK, "CreateBuffer indirect args failed\n");

    if (cs && cs_cnt && in_srv && uavs[0] && uavs[1] && cnt_uav && cnt_buf && arg_buf)
    {
        ID3D11ShaderResourceView *null_srv = NULL;
        ID3D11UnorderedAccessView *null_uavs[2] = { NULL, NULL };

        ID3D11DeviceContext_CSSetShader(g_Context, cs, NULL, 0);
        ID3D11DeviceContext_CSSetShaderResources(g_Context, 0, 1, &in_srv);
        ID3D11DeviceContext_CSSetUnorderedAccessViews(g_Context, 0, 2, uavs, NULL);
        ID3D11DeviceContext_DispatchIndirect(g_Context, arg_buf, 0);
        ID3D11DeviceContext_CSSetUnorderedAccessViews(g_Context, 0, 2, null_uavs, NULL);
        ID3D11DeviceContext_CSSetShaderResources(g_Context, 0, 1, &null_srv);

        ID3D11DeviceContext_CSSetShader(g_Context, cs_cnt, NULL, 0);
        ID3D11DeviceContext_CSSetUnorderedAccessViews(g_Context, 0, 1, &cnt_uav, &zero_count);
        ID3D11DeviceContext_Dispatch(g_Context, 2, 1, 1);
        ID3D11DeviceContext_CopyStructureCount(g_Context, cnt_buf, 0, cnt_uav);
        ID3D11DeviceContext_CSSetUnorderedAccessViews(g_Context, 0, 1, &null_uavs[0], NULL);
        ID3D11DeviceContext_CSSetShader(g_Context, NULL, NULL, 0);

        if (ReadBufferDwords(out_buf, sizeof(out_words), out_words))
        {
            for (i = 0; i < 4; ++i)
            {
                UINT exp_a = init_pairs[i * 2] + init_pairs[i * 2 + 1];
                UINT exp_b = init_pairs[i * 2] * 10u + i;
                ok(out_words[i * 2] == exp_a && out_words[i * 2 + 1] == exp_b,
                   "outStruct[%u] = (%u, %u), expected (%u, %u)\n",
                   i, out_words[i * 2], out_words[i * 2 + 1], exp_a, exp_b);
            }
        }
        if (ReadBufferDwords(raw_buf, sizeof(raw_words), raw_words))
        {
            for (i = 0; i < 4; ++i)
            {
                UINT exp = (init_pairs[i * 2] + init_pairs[i * 2 + 1]) ^ 0xA5A50000u;
                ok(raw_words[i] == exp, "rawBuf[%u] = 0x%08x, expected 0x%08x\n", i, raw_words[i], exp);
            }
        }
        if (ReadBufferDwords(cnt_buf, sizeof(cnt_word), &cnt_word))
            ok(cnt_word == 8u, "UAV IncrementCounter count = %u, expected 8\n", cnt_word);
    }

    if (arg_buf) ID3D11Buffer_Release(arg_buf);
    if (cnt_buf) ID3D11Buffer_Release(cnt_buf);
    if (cnt_uav) ID3D11UnorderedAccessView_Release(cnt_uav);
    for (i = 0; i < 2; ++i) if (uavs[i]) ID3D11UnorderedAccessView_Release(uavs[i]);
    if (app_buf) ID3D11Buffer_Release(app_buf);
    if (raw_buf) ID3D11Buffer_Release(raw_buf);
    if (out_buf) ID3D11Buffer_Release(out_buf);
    if (in_srv) ID3D11ShaderResourceView_Release(in_srv);
    if (in_buf) ID3D11Buffer_Release(in_buf);
    if (cs_cnt) ID3D11ComputeShader_Release(cs_cnt);
    if (cs) ID3D11ComputeShader_Release(cs);
}

static void Test_GsAndTessellationAndDrawIndirect(void)
{
    static const char vs_pt_src[] =
        "struct Out { float4 pos : SV_Position; };\n"
        "Out main(uint id : SV_VertexID)\n"
        "{\n"
        "    Out o;\n"
        "    float2 p = (id == 0) ? float2(-1, -1) : ((id == 1) ? float2(-1, 3) : float2(3, -1));\n"
        "    o.pos = float4(p, 0, 1);\n"
        "    return o;\n"
        "}\n";

    static const char hs_src[] =
        "struct Cp { float4 pos : SV_Position; };\n"
        "struct HsConst { float edges[3] : SV_TessFactor; float inside : SV_InsideTessFactor; };\n"
        "HsConst PatchFn(InputPatch<Cp, 3> ip)\n"
        "{\n"
        "    HsConst c;\n"
        "    c.edges[0] = 2.0f; c.edges[1] = 2.0f; c.edges[2] = 2.0f;\n"
        "    c.inside = 2.0f;\n"
        "    return c;\n"
        "}\n"
        "[domain(\"tri\")]\n"
        "[partitioning(\"integer\")]\n"
        "[outputtopology(\"triangle_cw\")]\n"
        "[outputcontrolpoints(3)]\n"
        "[patchconstantfunc(\"PatchFn\")]\n"
        "Cp main(InputPatch<Cp, 3> ip, uint i : SV_OutputControlPointID)\n"
        "{\n"
        "    return ip[i];\n"
        "}\n";

    static const char ds_src[] =
        "struct Cp { float4 pos : SV_Position; };\n"
        "struct HsConst { float edges[3] : SV_TessFactor; float inside : SV_InsideTessFactor; };\n"
        "[domain(\"tri\")]\n"
        "Cp main(HsConst input, float3 uvw : SV_DomainLocation, const OutputPatch<Cp, 3> patch)\n"
        "{\n"
        "    Cp o;\n"
        "    o.pos = patch[0].pos * uvw.x + patch[1].pos * uvw.y + patch[2].pos * uvw.z;\n"
        "    return o;\n"
        "}\n";

    static const char gs_src[] =
        "struct V { float4 pos : SV_Position; };\n"
        "[maxvertexcount(3)]\n"
        "void main(triangle V inp[3], inout TriangleStream<V> s)\n"
        "{\n"
        "    s.Append(inp[0]);\n"
        "    s.Append(inp[1]);\n"
        "    s.Append(inp[2]);\n"
        "}\n";

    static const char ps_src[] =
        "RWTexture2D<uint> uavTex : register(u1);\n"
        "float4 main(float4 p : SV_Position) : SV_Target\n"
        "{\n"
        "    uavTex[int2(p.xy)] = 0x12345678u;\n"
        "    return float4(0.0f, 1.0f, 0.0f, 1.0f);\n"
        "}\n";

    const float clear_black[4] = { 0, 0, 0, 1 };
    const UINT clear_zero[4] = { 0, 0, 0, 0 };
    const UINT draw_args[4] = { 3, 1, 0, 0 };
    D3D11_TEXTURE2D_DESC td = {0};
    D3D11_BUFFER_DESC bd = {0};
    D3D11_SUBRESOURCE_DATA init = {0};
    D3D11_VIEWPORT vp = { 0, 0, (float)RT_SIZE, (float)RT_SIZE, 0.0f, 1.0f };
    ID3DBlob *b_vs, *b_hs, *b_ds, *b_gs, *b_ps;
    ID3D11VertexShader *vs = NULL;
    ID3D11HullShader *hs = NULL;
    ID3D11DomainShader *ds = NULL;
    ID3D11GeometryShader *gs = NULL;
    ID3D11PixelShader *ps = NULL;
    ID3D11Texture2D *rt = NULL, *uav_tex = NULL;
    ID3D11RenderTargetView *rtv = NULL;
    ID3D11UnorderedAccessView *uav = NULL;
    ID3D11Buffer *arg_buf = NULL;

    b_vs = CompileShader(vs_pt_src, "vs_5_0");
    b_hs = CompileShader(hs_src, "hs_5_0");
    b_ds = CompileShader(ds_src, "ds_5_0");
    b_gs = CompileShader(gs_src, "gs_5_0");
    b_ps = CompileShader(ps_src, "ps_5_0");
    if (b_vs) { ok(ID3D11Device_CreateVertexShader(g_Device, ID3D10Blob_GetBufferPointer(b_vs), ID3D10Blob_GetBufferSize(b_vs), NULL, &vs) == S_OK, "CreateVS\n"); ID3D10Blob_Release(b_vs); }
    if (b_hs) { ok(ID3D11Device_CreateHullShader(g_Device, ID3D10Blob_GetBufferPointer(b_hs), ID3D10Blob_GetBufferSize(b_hs), NULL, &hs) == S_OK, "CreateHS\n"); ID3D10Blob_Release(b_hs); }
    if (b_ds) { ok(ID3D11Device_CreateDomainShader(g_Device, ID3D10Blob_GetBufferPointer(b_ds), ID3D10Blob_GetBufferSize(b_ds), NULL, &ds) == S_OK, "CreateDS\n"); ID3D10Blob_Release(b_ds); }
    if (b_gs) { ok(ID3D11Device_CreateGeometryShader(g_Device, ID3D10Blob_GetBufferPointer(b_gs), ID3D10Blob_GetBufferSize(b_gs), NULL, &gs) == S_OK, "CreateGS\n"); ID3D10Blob_Release(b_gs); }
    if (b_ps) { ok(ID3D11Device_CreatePixelShader(g_Device, ID3D10Blob_GetBufferPointer(b_ps), ID3D10Blob_GetBufferSize(b_ps), NULL, &ps) == S_OK, "CreatePS\n"); ID3D10Blob_Release(b_ps); }

    td.Width = RT_SIZE;
    td.Height = RT_SIZE;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    ok(ID3D11Device_CreateTexture2D(g_Device, &td, NULL, &rt) == S_OK, "CreateTexture2D RT\n");
    if (rt)
        ok(ID3D11Device_CreateRenderTargetView(g_Device, (ID3D11Resource *)rt, NULL, &rtv) == S_OK, "CreateRTV\n");

    td.Format = DXGI_FORMAT_R32_UINT;
    td.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    ok(ID3D11Device_CreateTexture2D(g_Device, &td, NULL, &uav_tex) == S_OK, "CreateTexture2D UAV\n");
    if (uav_tex)
        ok(ID3D11Device_CreateUnorderedAccessView(g_Device, (ID3D11Resource *)uav_tex, NULL, &uav) == S_OK, "CreateUAV tex\n");

    bd.ByteWidth = sizeof(draw_args);
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.MiscFlags = D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS;
    init.pSysMem = draw_args;
    ok(ID3D11Device_CreateBuffer(g_Device, &bd, &init, &arg_buf) == S_OK, "CreateBuffer draw args\n");

    if (vs && hs && ds && gs && ps && rtv && uav && arg_buf)
    {
        ID3D11DeviceContext_ClearRenderTargetView(g_Context, rtv, clear_black);
        ID3D11DeviceContext_ClearUnorderedAccessViewUint(g_Context, uav, clear_zero);
        ID3D11DeviceContext_RSSetViewports(g_Context, 1, &vp);
        ID3D11DeviceContext_OMSetRenderTargetsAndUnorderedAccessViews(g_Context, 1, &rtv, NULL, 1, 1, &uav, NULL);
        ID3D11DeviceContext_IASetPrimitiveTopology(g_Context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ID3D11DeviceContext_VSSetShader(g_Context, vs, NULL, 0);
        ID3D11DeviceContext_HSSetShader(g_Context, NULL, NULL, 0);
        ID3D11DeviceContext_DSSetShader(g_Context, NULL, NULL, 0);
        ID3D11DeviceContext_GSSetShader(g_Context, gs, NULL, 0);
        ID3D11DeviceContext_PSSetShader(g_Context, ps, NULL, 0);
        ID3D11DeviceContext_DrawInstancedIndirect(g_Context, arg_buf, 0);
        ID3D11DeviceContext_OMSetRenderTargetsAndUnorderedAccessViews(g_Context, 0, NULL, NULL, 0, 0, NULL, NULL);

        ok(ReadTargetPixel(rt, 8, 8) == 0xFF00FF00u, "GS+Indirect RT pixel = 0x%08lx\n", ReadTargetPixel(rt, 8, 8));
        ok(ReadTargetPixel(uav_tex, 8, 8) == 0x12345678u, "GS+Indirect PS UAV pixel = 0x%08lx\n", ReadTargetPixel(uav_tex, 8, 8));

        ID3D11DeviceContext_ClearRenderTargetView(g_Context, rtv, clear_black);
        ID3D11DeviceContext_ClearUnorderedAccessViewUint(g_Context, uav, clear_zero);
        ID3D11DeviceContext_OMSetRenderTargetsAndUnorderedAccessViews(g_Context, 1, &rtv, NULL, 1, 1, &uav, NULL);
        ID3D11DeviceContext_IASetPrimitiveTopology(g_Context, D3D11_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST);
        ID3D11DeviceContext_HSSetShader(g_Context, hs, NULL, 0);
        ID3D11DeviceContext_DSSetShader(g_Context, ds, NULL, 0);
        ID3D11DeviceContext_DrawInstancedIndirect(g_Context, arg_buf, 0);

        ID3D11DeviceContext_OMSetRenderTargetsAndUnorderedAccessViews(g_Context, 0, NULL, NULL, 0, 0, NULL, NULL);
        ID3D11DeviceContext_HSSetShader(g_Context, NULL, NULL, 0);
        ID3D11DeviceContext_DSSetShader(g_Context, NULL, NULL, 0);
        ID3D11DeviceContext_GSSetShader(g_Context, NULL, NULL, 0);

        ok(ReadTargetPixel(rt, 8, 8) == 0xFF00FF00u, "Tess+GS+Indirect RT pixel = 0x%08lx\n", ReadTargetPixel(rt, 8, 8));
        ok(ReadTargetPixel(uav_tex, 8, 8) == 0x12345678u, "Tess+GS+Indirect PS UAV pixel = 0x%08lx\n", ReadTargetPixel(uav_tex, 8, 8));
    }

    if (arg_buf) ID3D11Buffer_Release(arg_buf);
    if (uav) ID3D11UnorderedAccessView_Release(uav);
    if (uav_tex) ID3D11Texture2D_Release(uav_tex);
    if (rtv) ID3D11RenderTargetView_Release(rtv);
    if (rt) ID3D11Texture2D_Release(rt);
    if (ps) ID3D11PixelShader_Release(ps);
    if (gs) ID3D11GeometryShader_Release(gs);
    if (ds) ID3D11DomainShader_Release(ds);
    if (hs) ID3D11HullShader_Release(hs);
    if (vs) ID3D11VertexShader_Release(vs);
}

START_TEST(warp_fl11)
{
    static const D3D_FEATURE_LEVEL req_levels[] =
    {
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0,
    };
    D3D_FEATURE_LEVEL got_level = 0;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0,
                           req_levels, ARRAYSIZE(req_levels),
                           D3D11_SDK_VERSION, &g_Device, &got_level, &g_Context);
    ok(hr == S_OK, "D3D11CreateDevice(WARP) returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;

    ok(got_level == D3D_FEATURE_LEVEL_11_0,
       "WARP feature level = 0x%x, expected 0xb000 (11_0)\n", got_level);
    if (got_level >= D3D_FEATURE_LEVEL_11_0)
    {
        Test_ComputeStructuredRawAppendIndirect();
        Test_GsAndTessellationAndDrawIndirect();
    }

    ID3D11DeviceContext_Release(g_Context);
    ID3D11Device_Release(g_Device);
}
