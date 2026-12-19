/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests compiling shader model 5.1 resource arrays and their reflection
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <string.h>
#include <initguid.h>
#include <d3dcompiler.h>
#include <d3d12shader.h>

typedef struct _EXPECTED_BIND
{
    const char *Name;
    D3D_SHADER_INPUT_TYPE Type;
    UINT BindPoint;
    UINT BindCount;
    UINT Flags;
    D3D_RESOURCE_RETURN_TYPE ReturnType;
    D3D_SRV_DIMENSION Dimension;
    UINT NumSamples;
    UINT Space;
    UINT Id;
} EXPECTED_BIND;

typedef struct _EXPECTED_DXBC
{
    UINT First;
    UINT Last;
    UINT Space;
    BOOL Relative;
    UINT Offset;
} EXPECTED_DXBC;

typedef struct _OPERAND_INFO
{
    DWORD Type;
    DWORD IndexCount;
    DWORD Representation[3];
    DWORD Immediate[3];
    BOOL NonUniform;
} OPERAND_INFO;

typedef struct _RESOURCE_ARRAY_TEST
{
    const char *Name;
    const char *Target;
    const char *Source;
    EXPECTED_BIND Binds[5];
    UINT CompileFlags;
    HRESULT Result;
    BOOL NonUniform;
    const EXPECTED_DXBC *Dxbc;
} RESOURCE_ARRAY_TEST;

static const EXPECTED_DXBC DxbcDynamic = { 2, 5, 1, TRUE, 2 };
static const EXPECTED_DXBC DxbcConstant = { 2, 5, 1, FALSE, 3 };
static const EXPECTED_DXBC DxbcMultiDimensional = { 0, 5, 1, TRUE, 0 };
static const EXPECTED_DXBC DxbcOuterConstant = { 1, 6, 1, TRUE, 1 };
static const EXPECTED_DXBC DxbcUnboundedDynamic = { 3, MAXDWORD, 2, TRUE, 3 };
static const EXPECTED_DXBC DxbcUnboundedConstant = { 0, MAXDWORD, 2, FALSE, 7 };

static HRESULT (WINAPI *pDisassembleShader)(const void *, SIZE_T, UINT, const char *, ID3DBlob **);
static HRESULT (WINAPI *pD3DReflect)(const void *, SIZE_T, REFIID, void **);
static HRESULT (WINAPI *pCompileShader)(const void *, SIZE_T, const char *, const D3D_SHADER_MACRO *, ID3DInclude *,
                                     const char *, const char *, UINT, UINT, ID3DBlob **, ID3DBlob **);

static const RESOURCE_ARRAY_TEST Tests[] =
{
    {
        "dyn", "ps_5_1",
        "Texture2D t[4] : register(t2, space1); SamplerState s : register(s0);\n"
        "cbuffer c : register(b0) { uint i; }\n"
        "float4 main(float2 uv : TEXCOORD) : SV_Target { return t[i].Sample(s, uv); }\n",
        {
            { "s", D3D_SIT_SAMPLER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
            { "t", D3D_SIT_TEXTURE, 2, 4, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 1, 0 },
            { "c", D3D_SIT_CBUFFER, 0, 1, D3D_SIF_USERPACKED, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
        },
        0, S_OK, FALSE, &DxbcDynamic,
    },
    {
        "const", "ps_5_1",
        "Texture2D t[4] : register(t2, space1); SamplerState s : register(s0);\n"
        "float4 main(float2 uv : TEXCOORD) : SV_Target { return t[1].Sample(s, uv) + t[3].Sample(s, uv); }\n",
        {
            { "s", D3D_SIT_SAMPLER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
            { "t", D3D_SIT_TEXTURE, 2, 4, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 1, 0 },
        },
        0, S_OK, FALSE, &DxbcConstant,
    },
    {
        "samplers", "ps_5_1",
        "Texture2D t : register(t0); SamplerState s[3] : register(s1, space3);\n"
        "cbuffer c : register(b0) { uint i; }\n"
        "float4 main(float2 uv : TEXCOORD) : SV_Target { return t.Sample(s[i], uv); }\n",
        {
            { "s", D3D_SIT_SAMPLER, 1, 3, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 3, 0 },
            { "t", D3D_SIT_TEXTURE, 0, 1, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 0, 0 },
            { "c", D3D_SIT_CBUFFER, 0, 1, D3D_SIF_USERPACKED, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
        },
    },
    {
        "auto", "ps_5_1",
        "Texture2D a; Texture2D t[3]; Texture2D b; SamplerState s;\n"
        "cbuffer c { uint i; }\n"
        "float4 main(float2 uv : TEXCOORD) : SV_Target { return a.Sample(s, uv) + t[i].Sample(s, uv) + b.Sample(s, uv); }\n",
        {
            { "s", D3D_SIT_SAMPLER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
            { "a", D3D_SIT_TEXTURE, 0, 1, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 0, 0 },
            { "t", D3D_SIT_TEXTURE, 1, 3, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 0, 1 },
            { "b", D3D_SIT_TEXTURE, 4, 1, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 0, 2 },
            { "c", D3D_SIT_CBUFFER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
        },
    },
    {
        "uav", "cs_5_1",
        "RWTexture2D<float4> u[2] : register(u1); RWStructuredBuffer<uint> b[2] : register(u4, space1);\n"
        "cbuffer c : register(b0) { uint i; }\n"
        "[numthreads(1, 1, 1)] void main(uint3 id : SV_DispatchThreadID) { u[i][id.xy] = 1; InterlockedAdd(b[i][id.x], 1); }\n",
        {
            { "u", D3D_SIT_UAV_RWTYPED, 1, 2, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 0, 0 },
            { "b", D3D_SIT_UAV_RWSTRUCTURED, 4, 2, 0, D3D_RETURN_TYPE_MIXED, D3D_SRV_DIMENSION_BUFFER, 4, 1, 1 },
            { "c", D3D_SIT_CBUFFER, 0, 1, D3D_SIF_USERPACKED, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
        },
    },
    {
        "srvbuf", "vs_5_1",
        "StructuredBuffer<float4> b[2] : register(t0); Buffer<float4> f[2] : register(t2);\n"
        "cbuffer c : register(b0) { uint i; }\n"
        "float4 main(uint v : SV_VertexID) : SV_Position { return b[i][v] + f[i].Load(v); }\n",
        {
            { "b", D3D_SIT_STRUCTURED, 0, 2, 0, D3D_RETURN_TYPE_MIXED, D3D_SRV_DIMENSION_BUFFER, 16, 0, 0 },
            { "f", D3D_SIT_TEXTURE, 2, 2, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_BUFFER, (UINT)-1, 0, 1 },
            { "c", D3D_SIT_CBUFFER, 0, 1, D3D_SIF_USERPACKED, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
        },
    },
    {
        "size_static", "ps_5_1",
        "static const uint N = 4; Texture2D t[N] : register(t0); SamplerState s;\n"
        "cbuffer c { uint i; }\n"
        "float4 main(float2 uv : TEXCOORD) : SV_Target { return t[i].Sample(s, uv); }\n",
        {
            { "s", D3D_SIT_SAMPLER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
            { "t", D3D_SIT_TEXTURE, 0, 4, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 0, 0 },
            { "c", D3D_SIT_CBUFFER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
        },
    },
    {
        "size_expr", "ps_5_1",
        "#define M 2\nTexture2D t[M * 2 + 1] : register(t0); SamplerState s;\n"
        "cbuffer c { uint i; }\n"
        "float4 main(float2 uv : TEXCOORD) : SV_Target { return t[i % 5].Sample(s, uv); }\n",
        {
            { "s", D3D_SIT_SAMPLER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
            { "t", D3D_SIT_TEXTURE, 0, 5, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 0, 0 },
            { "c", D3D_SIT_CBUFFER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
        },
    },
    {
        "multidim", "ps_5_1",
        "Texture2D t[2][3] : register(t0, space1); SamplerState s;\n"
        "cbuffer c { uint i, j; }\n"
        "float4 main(float2 uv : TEXCOORD) : SV_Target { return t[i][j].Sample(s, uv); }\n",
        {
            { "s", D3D_SIT_SAMPLER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
            { "t", D3D_SIT_TEXTURE, 0, 6, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 1, 0 },
            { "c", D3D_SIT_CBUFFER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
        },
        0, S_OK, FALSE, &DxbcMultiDimensional,
    },
    {
        "param", "ps_5_1",
        "Texture2D t[2] : register(t0); SamplerState s;\n"
        "cbuffer c { uint i; }\n"
        "float4 f(Texture2D x[2], uint k, float2 uv) { return x[k].Sample(s, uv); }\n"
        "float4 main(float2 uv : TEXCOORD) : SV_Target { return f(t, i, uv); }\n",
        {
            { "s", D3D_SIT_SAMPLER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
            { "t", D3D_SIT_TEXTURE, 0, 2, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 0, 0 },
            { "c", D3D_SIT_CBUFFER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
        },
    },
    {
        "unused", "ps_5_1",
        "Texture2D t[4] : register(t0); SamplerState s;\n"
        "float4 main(float2 uv : TEXCOORD) : SV_Target { return t[2].Sample(s, uv); }\n",
        {
            { "s", D3D_SIT_SAMPLER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
            { "t", D3D_SIT_TEXTURE, 0, 4, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 0, 0 },
        },
    },
    {
        "sm50", "ps_5_0",
        "Texture2D t[4] : register(t2); SamplerState s : register(s0);\n"
        "float4 main(float2 uv : TEXCOORD) : SV_Target { return t[1].Sample(s, uv) + t[3].Sample(s, uv); }\n",
        {
            { "s", D3D_SIT_SAMPLER, 0, 1, D3D_SIF_USERPACKED, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
            { "t[1]", D3D_SIT_TEXTURE, 3, 1, D3D_SIF_USERPACKED | D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 0, 3 },
            { "t[3]", D3D_SIT_TEXTURE, 5, 1, D3D_SIF_USERPACKED | D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 0, 5 },
        },
    },
    {
        "outerconst", "ps_5_1",
        "Texture2D t[2][3] : register(t1, space1); SamplerState s;\n"
        "cbuffer c { uint j; }\n"
        "float4 main(float2 uv : TEXCOORD) : SV_Target { return t[1][j].Sample(s, uv); }\n",
        {
            { "s", D3D_SIT_SAMPLER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
            { "t", D3D_SIT_TEXTURE, 1, 6, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 1, 0 },
            { "c", D3D_SIT_CBUFFER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
        },
        0, S_OK, FALSE, &DxbcOuterConstant,
    },
    {
        "nonuni", "ps_5_1",
        "Texture2D t[4] : register(t0); SamplerState s;\n"
        "float4 main(float2 uv : TEXCOORD, nointerpolation uint i : IDX) : SV_Target { return t[NonUniformResourceIndex(i)].Sample(s, uv); }\n",
        {
            { "s", D3D_SIT_SAMPLER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
            { "t", D3D_SIT_TEXTURE, 0, 4, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 0, 0 },
        },
        0, S_OK, TRUE,
    },
    {
        "nonuni_s", "ps_5_1",
        "Texture2D t : register(t0); SamplerState s[2];\n"
        "float4 main(float2 uv : TEXCOORD, nointerpolation uint i : IDX) : SV_Target { return t.Sample(s[NonUniformResourceIndex(i)], uv); }\n",
        {
            { "s", D3D_SIT_SAMPLER, 0, 2, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
            { "t", D3D_SIT_TEXTURE, 0, 1, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 0, 0 },
        },
        0, S_OK, TRUE,
    },
    {
        "nonuni50", "ps_5_0",
        "Texture2D t[4] : register(t0); SamplerState s;\n"
        "float4 main(float2 uv : TEXCOORD, nointerpolation uint i : IDX) : SV_Target { return t[NonUniformResourceIndex(1)].Sample(s, uv); }\n",
        { { NULL } },
        0, E_FAIL, FALSE,
    },
    {
        "ub_dyn", "ps_5_1",
        "Texture2D t[] : register(t0, space2); SamplerState s : register(s0);\n"
        "float4 main(float2 uv : TEXCOORD, nointerpolation uint i : IDX) : SV_Target { return t[NonUniformResourceIndex(i)].Sample(s, uv); }\n",
        {
            { "s", D3D_SIT_SAMPLER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
            { "t", D3D_SIT_TEXTURE, 0, 0, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 2, 0 },
        },
        D3DCOMPILE_ENABLE_UNBOUNDED_DESCRIPTOR_TABLES, S_OK, TRUE,
    },
    {
        "ub_noflag", "ps_5_1",
        "Texture2D t[] : register(t0, space2); SamplerState s : register(s0);\n"
        "float4 main(float2 uv : TEXCOORD, nointerpolation uint i : IDX) : SV_Target { return t[NonUniformResourceIndex(i)].Sample(s, uv); }\n",
        { { NULL } },
        0, E_FAIL, FALSE,
    },
    {
        "ub_uniform", "ps_5_1",
        "Texture2D t[] : register(t3, space2); SamplerState s : register(s0); cbuffer c { uint i; }\n"
        "float4 main(float2 uv : TEXCOORD) : SV_Target { return t[i].Sample(s, uv); }\n",
        {
            { "s", D3D_SIT_SAMPLER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
            { "t", D3D_SIT_TEXTURE, 3, 0, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 2, 0 },
            { "c", D3D_SIT_CBUFFER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
        },
        D3DCOMPILE_ENABLE_UNBOUNDED_DESCRIPTOR_TABLES, S_OK, FALSE, &DxbcUnboundedDynamic,
    },
    {
        "ub_const", "ps_5_1",
        "Texture2D t[] : register(t0, space2); SamplerState s : register(s0);\n"
        "float4 main(float2 uv : TEXCOORD) : SV_Target { return t[7].Sample(s, uv); }\n",
        {
            { "s", D3D_SIT_SAMPLER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
            { "t", D3D_SIT_TEXTURE, 0, 0, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 2, 0 },
        },
        D3DCOMPILE_ENABLE_UNBOUNDED_DESCRIPTOR_TABLES, S_OK, FALSE, &DxbcUnboundedConstant,
    },
    {
        "ub_noreg", "ps_5_1",
        "Texture2D a; Texture2D t[]; SamplerState s; cbuffer c { uint i; }\n"
        "float4 main(float2 uv : TEXCOORD) : SV_Target { return a.Sample(s, uv) + t[i].Sample(s, uv); }\n",
        {
            { "s", D3D_SIT_SAMPLER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
            { "a", D3D_SIT_TEXTURE, 0, 1, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 0, 0 },
            { "t", D3D_SIT_TEXTURE, 1, 0, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 0, 1 },
            { "c", D3D_SIT_CBUFFER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
        },
        D3DCOMPILE_ENABLE_UNBOUNDED_DESCRIPTOR_TABLES, S_OK, FALSE,
    },
    {
        "ub_overlap", "ps_5_1",
        "Texture2D t[] : register(t0); Texture2D b : register(t5); SamplerState s; cbuffer c { uint i; }\n"
        "float4 main(float2 uv : TEXCOORD) : SV_Target { return b.Sample(s, uv) + t[i].Sample(s, uv); }\n",
        { { NULL } },
        D3DCOMPILE_ENABLE_UNBOUNDED_DESCRIPTOR_TABLES, E_FAIL, FALSE,
    },
    {
        "ub_uav", "cs_5_1",
        "RWBuffer<float> u[] : register(u0, space1); cbuffer c { uint i; }\n"
        "[numthreads(1, 1, 1)] void main(uint3 id : SV_DispatchThreadID) { u[i][id.x] = 1; }\n",
        {
            { "u", D3D_SIT_UAV_RWTYPED, 0, 0, 0, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_BUFFER, (UINT)-1, 1, 0 },
            { "c", D3D_SIT_CBUFFER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
        },
        D3DCOMPILE_ENABLE_UNBOUNDED_DESCRIPTOR_TABLES, S_OK, FALSE,
    },
    {
        "ub_sampler", "ps_5_1",
        "Texture2D t : register(t0); SamplerState s[] : register(s0, space4); cbuffer c { uint i; }\n"
        "float4 main(float2 uv : TEXCOORD) : SV_Target { return t.Sample(s[i], uv); }\n",
        {
            { "s", D3D_SIT_SAMPLER, 0, 0, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 4, 0 },
            { "t", D3D_SIT_TEXTURE, 0, 1, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 0, 0 },
            { "c", D3D_SIT_CBUFFER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
        },
        D3DCOMPILE_ENABLE_UNBOUNDED_DESCRIPTOR_TABLES, S_OK, FALSE,
    },
    {
        "ub_50", "ps_5_0",
        "Texture2D t[] : register(t0); SamplerState s;\n"
        "float4 main(float2 uv : TEXCOORD) : SV_Target { return t[0].Sample(s, uv); }\n",
        { { NULL } },
        D3DCOMPILE_ENABLE_UNBOUNDED_DESCRIPTOR_TABLES, E_FAIL, FALSE,
    },
    {
        "ub_2d", "ps_5_1",
        "Texture2D t[][2] : register(t0, space2); SamplerState s; cbuffer c { uint i, j; }\n"
        "float4 main(float2 uv : TEXCOORD) : SV_Target { return t[i][j].Sample(s, uv); }\n",
        {
            { "s", D3D_SIT_SAMPLER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
            { "t", D3D_SIT_TEXTURE, 0, 0, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 2, 0 },
            { "c", D3D_SIT_CBUFFER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
        },
        D3DCOMPILE_ENABLE_UNBOUNDED_DESCRIPTOR_TABLES, S_OK, FALSE,
    },
    {
        "st_array", "ps_5_1",
        "struct S { Texture2D t; float4 k; }; S a[3]; SamplerState s; cbuffer c { uint i; }\n"
        "float4 main(float2 uv : TEXCOORD) : SV_Target { return a[i].t.Sample(s, uv); }\n",
        { { NULL } },
        0, E_FAIL, FALSE,
    },
};

static const DWORD *ReadOperand(const DWORD *Token, const DWORD *End, OPERAND_INFO *Info)
{
    DWORD Operand, Extended, i;

    if (Token >= End)
        return NULL;
    Operand = *Token++;
    Info->Type = (Operand >> 12) & 0xff;
    Info->IndexCount = (Operand >> 20) & 3;
    Info->NonUniform = FALSE;
    for (Extended = Operand; Extended & 0x80000000;)
    {
        if (Token >= End)
            return NULL;
        Extended = *Token++;
        if ((Extended & 0x3f) == 1 && (Extended & (1u << 17)))
            Info->NonUniform = TRUE;
    }

    for (i = 0; i < Info->IndexCount; ++i)
    {
        OPERAND_INFO Relative;
        DWORD Representation = (Operand >> (22 + 3 * i)) & 7;

        Info->Representation[i] = Representation;
        Info->Immediate[i] = 0;
        if (Representation == 0 || Representation == 3)
        {
            if (Token >= End)
                return NULL;
            Info->Immediate[i] = *Token++;
        }
        else if (Representation == 1 || Representation == 4)
        {
            if (End - Token < 2)
                return NULL;
            Info->Immediate[i] = Token[0];
            Token += 2;
        }
        if (Representation >= 2 && !(Token = ReadOperand(Token, End, &Relative)))
            return NULL;
    }

    if (Info->Type == 4)
        Token += (Operand & 3) == 2 ? 4 : 1;
    else if (Info->Type == 5)
        Token += (Operand & 3) == 2 ? 8 : 2;
    return Token <= End ? Token : NULL;
}

static BOOL FindShaderTokens(const char *Name, ID3DBlob *Code, const DWORD **Shader, const DWORD **End)
{
    const BYTE *Data = ID3D10Blob_GetBufferPointer(Code);
    SIZE_T Size = ID3D10Blob_GetBufferSize(Code);
    DWORD Chunks, i;

    *Shader = NULL;
    *End = NULL;
    ok(Size >= 32, "%s: blob of %lu bytes\n", Name, (ULONG)Size);
    if (Size < 32)
        return FALSE;

    Chunks = *(const DWORD *)(Data + 28);
    for (i = 0; i < Chunks && 32 + 4 * (i + 1) <= Size; ++i)
    {
        DWORD Offset = ((const DWORD *)(Data + 32))[i], ChunkSize;

        if (Offset > Size - 8)
            break;
        ChunkSize = *(const DWORD *)(Data + Offset + 4);
        if (ChunkSize > Size - Offset - 8)
            break;
        if (!memcmp(Data + Offset, "SHEX", 4) || !memcmp(Data + Offset, "SHDR", 4))
        {
            *Shader = (const DWORD *)(Data + Offset + 8);
            *End = *Shader + ChunkSize / 4;
            break;
        }
    }
    ok(*Shader != NULL && *End - *Shader >= 2, "%s: no shader chunk\n", Name);
    return *Shader != NULL && *End - *Shader >= 2;
}

static void CheckDxbc(const RESOURCE_ARRAY_TEST *Test, ID3DBlob *Code)
{
    const DWORD *Shader, *End, *Token;
    const EXPECTED_DXBC *Expected = Test->Dxbc;
    BOOL FoundDeclaration = FALSE, FoundSample = FALSE;
    DWORD i;

    if (!FindShaderTokens(Test->Name, Code, &Shader, &End))
        return;

    for (Token = Shader + 2; Token < End;)
    {
        DWORD Opcode = *Token & 0x7ff, Length = (*Token >> 24) & 0x7f;
        const DWORD *Next, *Operands = Token + 1;
        OPERAND_INFO Operand;

        if (Opcode == 0x35 && End - Token >= 2)
            Length = Token[1];
        ok(Length && Length <= (DWORD)(End - Token), "%s: bad instruction length %lu\n", Test->Name, Length);
        if (!Length || Length > (DWORD)(End - Token))
            break;
        Next = Token + Length;

        if (*Token & 0x80000000)
        {
            while (Operands < Next && (*Operands & 0x80000000))
                ++Operands;
            ++Operands;
        }

        if (Opcode == 0x58 && !FoundDeclaration)
        {
            const DWORD *Rest = ReadOperand(Operands, Next, &Operand);

            if (Rest && Operand.Type == 7 && Operand.IndexCount == 3 && Next - Rest >= 2)
            {
                FoundDeclaration = TRUE;
                ok(Operand.Immediate[1] == Expected->First, "%s: declaration starts at %lu, expected %u\n",
                   Test->Name, Operand.Immediate[1], Expected->First);
                ok(Operand.Immediate[2] == Expected->Last, "%s: declaration ends at %lu, expected %u\n",
                   Test->Name, Operand.Immediate[2], Expected->Last);
                ok(Rest[1] == Expected->Space, "%s: declaration space %lu, expected %u\n", Test->Name, Rest[1], Expected->Space);
            }
        }
        else if (Opcode == 0x45 && !FoundSample)
        {
            const DWORD *Rest = Operands;

            for (i = 0; i < 3 && Rest; ++i)
                Rest = ReadOperand(Rest, Next, &Operand);
            if (Rest && Operand.Type == 7 && Operand.IndexCount == 2)
            {
                BOOL Relative = Operand.Representation[1] == 2 || Operand.Representation[1] == 3;

                FoundSample = TRUE;
                ok(Relative == Expected->Relative, "%s: relative index %u, expected %u\n", Test->Name, Relative, Expected->Relative);
                ok(Operand.Immediate[1] == Expected->Offset, "%s: register offset %lu, expected %u\n",
                   Test->Name, Operand.Immediate[1], Expected->Offset);
            }
        }
        Token = Next;
    }

    ok(FoundDeclaration, "%s: no resource declaration\n", Test->Name);
    ok(FoundSample, "%s: no sample instruction reads the resource\n", Test->Name);
}

static void TestResourceArray(const RESOURCE_ARRAY_TEST *Test)
{
    ID3D12ShaderReflection *Reflection = NULL;
    ID3DBlob *Code = NULL, *Errors = NULL, *Text;
    D3D12_SHADER_DESC ShaderDesc;
    UINT Expected, i;
    HRESULT hr;

    hr = pCompileShader(Test->Source, strlen(Test->Source), Test->Name, NULL, NULL, "main", Test->Target,
                        Test->CompileFlags, 0, &Code, &Errors);
    ok(hr == Test->Result, "%s: D3DCompile returned 0x%08lx, expected 0x%08lx: %s\n", Test->Name, hr, Test->Result,
       Errors ? (const char *)ID3D10Blob_GetBufferPointer(Errors) : "");
    if (Errors)
        ID3D10Blob_Release(Errors);
    if (FAILED(hr))
    {
        ok(Code == NULL, "%s: a failed compile returned code\n", Test->Name);
        return;
    }

    hr = pDisassembleShader(ID3D10Blob_GetBufferPointer(Code), ID3D10Blob_GetBufferSize(Code), 0, NULL, &Text);
    ok(hr == S_OK, "%s: D3DDisassemble returned 0x%08lx\n", Test->Name, hr);
    if (SUCCEEDED(hr))
    {
        BOOL NonUniform = strstr(ID3D10Blob_GetBufferPointer(Text), "nonuniform") != NULL;

        ok(NonUniform == Test->NonUniform, "%s: nonuniform operand %u, expected %u\n", Test->Name, NonUniform, Test->NonUniform);
        ID3D10Blob_Release(Text);
    }

    if (Test->Dxbc)
        CheckDxbc(Test, Code);

    hr = pD3DReflect(ID3D10Blob_GetBufferPointer(Code), ID3D10Blob_GetBufferSize(Code),
                     &IID_ID3D12ShaderReflection, (void **)&Reflection);
    ok(hr == S_OK, "%s: D3DReflect returned 0x%08lx\n", Test->Name, hr);
    if (FAILED(hr))
    {
        ID3D10Blob_Release(Code);
        return;
    }

    for (Expected = 0; Expected < ARRAYSIZE(Test->Binds) && Test->Binds[Expected].Name; ++Expected)
        ;

    hr = ID3D12ShaderReflection_GetDesc(Reflection, &ShaderDesc);
    ok(hr == S_OK, "%s: GetDesc returned 0x%08lx\n", Test->Name, hr);
    if (FAILED(hr))
    {
        ID3D12ShaderReflection_Release(Reflection);
        ID3D10Blob_Release(Code);
        return;
    }
    ok(ShaderDesc.BoundResources == Expected, "%s: %u bound resources, expected %u\n",
       Test->Name, ShaderDesc.BoundResources, Expected);

    for (i = 0; i < Expected && i < ShaderDesc.BoundResources; ++i)
    {
        const EXPECTED_BIND *Bind = &Test->Binds[i];
        D3D12_SHADER_INPUT_BIND_DESC Desc;

        hr = ID3D12ShaderReflection_GetResourceBindingDesc(Reflection, i, &Desc);
        ok(hr == S_OK, "%s: GetResourceBindingDesc(%u) returned 0x%08lx\n", Test->Name, i, hr);
        if (FAILED(hr))
            continue;

        ok(!strcmp(Desc.Name, Bind->Name), "%s %u: name %s, expected %s\n", Test->Name, i, Desc.Name, Bind->Name);
        ok(Desc.Type == Bind->Type, "%s %s: type %u, expected %u\n", Test->Name, Bind->Name, Desc.Type, Bind->Type);
        ok(Desc.BindPoint == Bind->BindPoint, "%s %s: bind point %u, expected %u\n",
           Test->Name, Bind->Name, Desc.BindPoint, Bind->BindPoint);
        ok(Desc.BindCount == Bind->BindCount, "%s %s: bind count %u, expected %u\n",
           Test->Name, Bind->Name, Desc.BindCount, Bind->BindCount);
        ok(Desc.uFlags == Bind->Flags, "%s %s: flags 0x%x, expected 0x%x\n", Test->Name, Bind->Name, Desc.uFlags, Bind->Flags);
        ok(Desc.ReturnType == Bind->ReturnType, "%s %s: return type %u, expected %u\n",
           Test->Name, Bind->Name, Desc.ReturnType, Bind->ReturnType);
        ok(Desc.Dimension == Bind->Dimension, "%s %s: dimension %u, expected %u\n",
           Test->Name, Bind->Name, Desc.Dimension, Bind->Dimension);
        ok(Desc.NumSamples == Bind->NumSamples, "%s %s: samples %u, expected %u\n",
           Test->Name, Bind->Name, Desc.NumSamples, Bind->NumSamples);
        ok(Desc.Space == Bind->Space, "%s %s: space %u, expected %u\n", Test->Name, Bind->Name, Desc.Space, Bind->Space);
        ok(Desc.uID == Bind->Id, "%s %s: id %u, expected %u\n", Test->Name, Bind->Name, Desc.uID, Bind->Id);
    }

    ID3D12ShaderReflection_Release(Reflection);
    ID3D10Blob_Release(Code);
}

static void TestUavNonUniform(void)
{
    static const struct
    {
        const char *Name;
        const char *Source;
        DWORD Opcode;
        BOOL NonUniform;
    } Tests[] =
    {
        {
            "uav_store_nonuni",
            "RWBuffer<uint> u[4] : register(u0);\n"
            "[numthreads(1, 1, 1)] void main(uint3 id : SV_DispatchThreadID) { u[NonUniformResourceIndex(id.x)][0] = 1; }\n",
            0xa4, TRUE,
        },
        {
            "uav_atomic_nonuni",
            "RWBuffer<uint> u[4] : register(u0);\n"
            "[numthreads(1, 1, 1)] void main(uint3 id : SV_DispatchThreadID) { InterlockedAdd(u[NonUniformResourceIndex(id.x)][0], 1); }\n",
            0xad, TRUE,
        },
        {
            "uav_store_uniform",
            "RWBuffer<uint> u[4] : register(u0); cbuffer c { uint i; }\n"
            "[numthreads(1, 1, 1)] void main(uint3 id : SV_DispatchThreadID) { u[i][0] = 1; }\n",
            0xa4, FALSE,
        },
    };
    UINT t;

    for (t = 0; t < ARRAYSIZE(Tests); ++t)
    {
        ID3DBlob *Code = NULL, *Errors = NULL;
        const DWORD *Shader, *End, *Token;
        BOOL Found = FALSE;
        HRESULT hr;

        hr = pCompileShader(Tests[t].Source, strlen(Tests[t].Source), Tests[t].Name, NULL, NULL, "main", "cs_5_1",
                            0, 0, &Code, &Errors);
        ok(hr == S_OK, "%s: D3DCompile returned 0x%08lx: %s\n", Tests[t].Name, hr,
           Errors ? (const char *)ID3D10Blob_GetBufferPointer(Errors) : "");
        if (Errors)
            ID3D10Blob_Release(Errors);
        if (FAILED(hr))
            continue;

        if (FindShaderTokens(Tests[t].Name, Code, &Shader, &End))
        {
            for (Token = Shader + 2; Token < End;)
            {
                DWORD Opcode = *Token & 0x7ff, Length = (*Token >> 24) & 0x7f;
                const DWORD *Operands = Token + 1;
                OPERAND_INFO Operand;

                if (Opcode == 0x35 && End - Token >= 2)
                    Length = Token[1];
                ok(Length && Length <= (DWORD)(End - Token), "%s: bad instruction length %lu\n", Tests[t].Name, Length);
                if (!Length || Length > (DWORD)(End - Token))
                    break;
                if (*Token & 0x80000000)
                {
                    while (Operands < Token + Length && (*Operands & 0x80000000))
                        ++Operands;
                    ++Operands;
                }
                if (Opcode == Tests[t].Opcode && !Found && ReadOperand(Operands, Token + Length, &Operand))
                {
                    Found = TRUE;
                    ok(Operand.Type == 30, "%s: first operand type %lu, expected a UAV\n", Tests[t].Name, Operand.Type);
                    ok(Operand.NonUniform == Tests[t].NonUniform, "%s: UAV operand nonuniform %u, expected %u\n",
                       Tests[t].Name, Operand.NonUniform, Tests[t].NonUniform);
                }
                Token += Length;
            }
            ok(Found, "%s: no instruction 0x%lx\n", Tests[t].Name, Tests[t].Opcode);
        }
        ID3D10Blob_Release(Code);
    }
}

START_TEST(ResourceArrays)
{
    HMODULE Compiler = LoadLibraryW(L"d3dcompiler_47.dll");
    UINT i;

    ok(Compiler != NULL, "d3dcompiler_47 does not load, error %lu\n", GetLastError());
    if (!Compiler)
        return;

    pDisassembleShader = (void *)GetProcAddress(Compiler, "D3DDisassemble");
    pD3DReflect = (void *)GetProcAddress(Compiler, "D3DReflect");
    pCompileShader = (void *)GetProcAddress(Compiler, "D3DCompile");
    ok(pDisassembleShader && pD3DReflect && pCompileShader, "d3dcompiler_47 lacks D3DDisassemble, D3DReflect or D3DCompile\n");
    if (!pDisassembleShader || !pD3DReflect || !pCompileShader)
    {
        FreeLibrary(Compiler);
        return;
    }

    for (i = 0; i < ARRAYSIZE(Tests); ++i)
        TestResourceArray(&Tests[i]);
    TestUavNonUniform();

    FreeLibrary(Compiler);
}
