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

typedef struct _RESOURCE_ARRAY_TEST
{
    const char *Name;
    const char *Target;
    const char *Source;
    EXPECTED_BIND Binds[5];
} RESOURCE_ARRAY_TEST;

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
    },
    {
        "const", "ps_5_1",
        "Texture2D t[4] : register(t2, space1); SamplerState s : register(s0);\n"
        "float4 main(float2 uv : TEXCOORD) : SV_Target { return t[1].Sample(s, uv) + t[3].Sample(s, uv); }\n",
        {
            { "s", D3D_SIT_SAMPLER, 0, 1, 0, 0, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0 },
            { "t", D3D_SIT_TEXTURE, 2, 4, D3D_SIF_TEXTURE_COMPONENTS, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_TEXTURE2D, (UINT)-1, 1, 0 },
        },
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
};

static void TestResourceArray(const RESOURCE_ARRAY_TEST *Test)
{
    ID3D12ShaderReflection *Reflection = NULL;
    ID3DBlob *Code = NULL, *Errors = NULL;
    D3D12_SHADER_DESC ShaderDesc;
    UINT Expected, i;
    HRESULT hr;

    hr = pCompileShader(Test->Source, strlen(Test->Source), Test->Name, NULL, NULL, "main", Test->Target, 0, 0, &Code, &Errors);
    ok(hr == S_OK, "%s: D3DCompile returned 0x%08lx: %s\n", Test->Name, hr,
       Errors ? (const char *)ID3D10Blob_GetBufferPointer(Errors) : "");
    if (Errors)
        ID3D10Blob_Release(Errors);
    if (FAILED(hr))
        return;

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

START_TEST(ResourceArrays)
{
    HMODULE Compiler = LoadLibraryW(L"d3dcompiler_47.dll");
    UINT i;

    ok(Compiler != NULL, "d3dcompiler_47 does not load, error %lu\n", GetLastError());
    if (!Compiler)
        return;

    pD3DReflect = (void *)GetProcAddress(Compiler, "D3DReflect");
    pCompileShader = (void *)GetProcAddress(Compiler, "D3DCompile");
    ok(pD3DReflect && pCompileShader, "d3dcompiler_47 lacks D3DReflect or D3DCompile\n");
    if (!pD3DReflect || !pCompileShader)
        return;

    for (i = 0; i < ARRAYSIZE(Tests); ++i)
        TestResourceArray(&Tests[i]);

    FreeLibrary(Compiler);
}
