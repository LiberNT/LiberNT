/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for what feature level 11_1 adds to shaders and the rasterizer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <math.h>
#include <stdio.h>
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wine/test.h>
#include "software_adapter.h"

#define WIDTH 8u
#define SLOTS 64u
#define check_hr(Call, Expected, ...) do { HRESULT Hr_ = (Call); ok(Hr_ == (Expected), __VA_ARGS__); \
    if (Hr_ != (Expected)) trace("  returned %#lx\n", Hr_); } while (0)
#define DROP(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)

/* The long edge follows 3x + 5y = 6015/256 in pixels, which no sample position lies on. */
static const char ForcedSource[] =
    "float4 vs(uint id : SV_VertexID) : SV_Position\n"
    "{\n"
    "    float2 p = float2(id == 1 ? 2005 : 0, id == 2 ? 1203 : 0) / 256;\n"
    "    return float4(p.x / 4 - 1, 1 - p.y / 4, 0.5, 1);\n"
    "}\n"
    "struct colors { uint mask : SV_Target0; float4 sum : SV_Target1; };\n"
    "RWByteAddressBuffer Seen : register(u2);\n"
    "void ps_uav(float4 p : SV_Position, uint mask : SV_Coverage)\n"
    "{\n"
    "    uint at = ((uint)p.y * 8 + (uint)p.x) * 4;\n"
    "    Seen.InterlockedOr(at, mask);\n"
    "    Seen.InterlockedAdd(at + 256, 1);\n"
    "}\n"
    "colors ps_both(float4 p : SV_Position, uint mask : SV_Coverage)\n"
    "{\n"
    "    colors c;\n"
    "    ps_uav(p, mask);\n"
    "    c.mask = mask;\n"
    "    c.sum = 0.25;\n"
    "    return c;\n"
    "}\n"
    "float4 ps_many(float4 p : SV_Position, uint mask : SV_Coverage) : SV_Target { return float4(1, mask, frac(p.x), frac(p.y)); }\n";

/* Every stage writes the words it runs for, each through its own slot above the eight of level 11_0. */
static const char StageSource[] =
    "RWByteAddressBuffer VertexOut : register(u8);\n"
    "RWByteAddressBuffer HullOut : register(u20);\n"
    "RWByteAddressBuffer PatchOut : register(u31);\n"
    "RWByteAddressBuffer DomainOut : register(u32);\n"
    "RWByteAddressBuffer GeometryOut : register(u47);\n"
    "RWByteAddressBuffer PixelOut : register(u63);\n"
    "struct point_type { float4 p : POSITION; };\n"
    "struct corner { float4 p : SV_Position; };\n"
    "struct patch { float edges[3] : SV_TessFactor; float inside : SV_InsideTessFactor; };\n"
    "point_type vs(uint id : SV_VertexID)\n"
    "{\n"
    "    point_type o;\n"
    "    o.p = float4(id == 1 ? 3 : -1, id == 2 ? -3 : 1, 0.5, 1);\n"
    "    VertexOut.Store(id * 4, 0x100 + id);\n"
    "    return o;\n"
    "}\n"
    "patch hs_patch(InputPatch<point_type, 3> input, uint id : SV_PrimitiveID)\n"
    "{\n"
    "    patch o;\n"
    "    o.edges[0] = o.edges[1] = o.edges[2] = o.inside = 1;\n"
    "    PatchOut.Store(id * 4, 0x200 + id);\n"
    "    return o;\n"
    "}\n"
    "[domain(\"tri\")] [partitioning(\"integer\")] [outputtopology(\"triangle_cw\")] [outputcontrolpoints(3)] [patchconstantfunc(\"hs_patch\")]\n"
    "point_type hs(InputPatch<point_type, 3> input, uint id : SV_OutputControlPointID)\n"
    "{\n"
    "    HullOut.Store(id * 4, 0x300 + id);\n"
    "    return input[id];\n"
    "}\n"
    "[domain(\"tri\")] point_type ds(patch factors, float3 at : SV_DomainLocation, const OutputPatch<point_type, 3> input)\n"
    "{\n"
    "    point_type o;\n"
    "    uint corner = at.x > 0.5 ? 0 : at.y > 0.5 ? 1 : 2;\n"
    "    o.p = input[0].p * at.x + input[1].p * at.y + input[2].p * at.z;\n"
    "    DomainOut.Store(corner * 4, 0x400 + corner);\n"
    "    return o;\n"
    "}\n"
    "[maxvertexcount(3)] void gs(triangle point_type input[3], uint id : SV_PrimitiveID, inout TriangleStream<corner> output)\n"
    "{\n"
    "    GeometryOut.Store(id * 4, 0x500 + id);\n"
    "    for (uint i = 0; i < 3; ++i) { corner c; c.p = input[i].p; output.Append(c); }\n"
    "}\n"
    "float4 ps(float4 p : SV_Position) : SV_Target { PixelOut.Store((uint)p.x * 4, 0x600 + (uint)p.x); return 1; }\n";

static const char SumSource[] =
    "cbuffer input : register(b0) { uint4 Source[4]; uint4 Start; };\n"
    "RWByteAddressBuffer Out : register(u0);\n"
    "[numthreads(4, 1, 1)] void cs(uint3 id : SV_DispatchThreadID)\n"
    "{ Out.Store4(id.x * 16, msad4(Source[id.x].x, Source[id.x].yz, Start)); }\n";

static const int Positions[4][16][2] =
{
    { { 0, 0 } },
    { { -2, -6 }, { 6, -2 }, { -6, 2 }, { 2, 6 } },
    { { 1, -3 }, { -1, 3 }, { 5, 1 }, { -3, -5 }, { -5, 5 }, { -7, -1 }, { 3, 7 }, { 7, -7 } },
    { { 1, 1 }, { -1, -3 }, { -3, 2 }, { 4, -1 }, { -5, -2 }, { 2, 5 }, { 5, 3 }, { 3, -5 },
      { -2, 6 }, { 0, -7 }, { -4, -6 }, { -6, 4 }, { -8, 0 }, { 7, -4 }, { 6, 7 }, { -7, -8 } },
};

struct LEVEL_SETUP
{
    D3D_FEATURE_LEVEL Level;
    ID3D11Device *Device;
    ID3D11Device1 *Device1;
    ID3D11DeviceContext *Context;
};

static UINT Expected(UINT Samples, UINT X, UINT Y)
{
    const int (*Pattern)[2] = Positions[Samples == 16 ? 3 : Samples == 8 ? 2 : Samples == 4];
    UINT Index, Mask = 0;

    for (Index = 0; Index < Samples; Index++)
    {
        const int SampleX = (int)X * 16 + 8 + Pattern[Index][0], SampleY = (int)Y * 16 + 8 + Pattern[Index][1];
        if (16 * (3 * SampleX + 5 * SampleY) < 6015)
            Mask |= 1u << Index;
    }
    return Mask;
}

static ID3DBlob *Compile(const char *Source, const char *Entry, const char *Profile)
{
    ID3DBlob *Code = NULL, *Errors = NULL;
    HRESULT Hr = D3DCompile(Source, strlen(Source), NULL, NULL, NULL, Entry, Profile, 0, 0, &Code, &Errors);

    ok(Hr == S_OK, "compile %s: %#lx %s\n", Entry, Hr, Errors ? (const char *)Errors->GetBufferPointer() : "");
    DROP(Errors);
    return Code;
}

static ID3D11DeviceChild *CreateShader(LEVEL_SETUP &S, const char *Source, const char *Entry, const char *Profile)
{
    ID3DBlob *Code = Compile(Source, Entry, Profile);
    ID3D11DeviceChild *Shader = NULL;
    HRESULT Hr = E_FAIL;

    if (!Code)
        return NULL;
    const void *Data = Code->GetBufferPointer();
    const SIZE_T Size = Code->GetBufferSize();
    switch (*Profile)
    {
        case 'v': Hr = S.Device->CreateVertexShader(Data, Size, NULL, (ID3D11VertexShader **)&Shader); break;
        case 'h': Hr = S.Device->CreateHullShader(Data, Size, NULL, (ID3D11HullShader **)&Shader); break;
        case 'd': Hr = S.Device->CreateDomainShader(Data, Size, NULL, (ID3D11DomainShader **)&Shader); break;
        case 'g': Hr = S.Device->CreateGeometryShader(Data, Size, NULL, (ID3D11GeometryShader **)&Shader); break;
        case 'p': Hr = S.Device->CreatePixelShader(Data, Size, NULL, (ID3D11PixelShader **)&Shader); break;
        case 'c': Hr = S.Device->CreateComputeShader(Data, Size, NULL, (ID3D11ComputeShader **)&Shader); break;
    }
    ok(Hr == S_OK, "level %#x: create %s: %#lx\n", S.Level, Entry, Hr);
    Code->Release();
    return Shader;
}

static ID3D11Buffer *CreateBuffer(LEVEL_SETUP &S, UINT Size, UINT Stride, ID3D11UnorderedAccessView **View)
{
    static const BYTE Zero[512] = {};
    D3D11_BUFFER_DESC Desc = { Size, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0,
                               (UINT)(Stride ? D3D11_RESOURCE_MISC_BUFFER_STRUCTURED : D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS), Stride };
    D3D11_UNORDERED_ACCESS_VIEW_DESC ViewDesc = { Stride ? DXGI_FORMAT_UNKNOWN : DXGI_FORMAT_R32_TYPELESS, D3D11_UAV_DIMENSION_BUFFER };
    D3D11_SUBRESOURCE_DATA Initial = { Zero };
    ID3D11Buffer *Buffer = NULL;

    check_hr(S.Device->CreateBuffer(&Desc, &Initial, &Buffer), S_OK, "buffer of %u\n", Size);
    ViewDesc.Buffer.NumElements = Size / (Stride ? Stride : 4);
    ViewDesc.Buffer.Flags = Stride ? D3D11_BUFFER_UAV_FLAG_COUNTER : D3D11_BUFFER_UAV_FLAG_RAW;
    if (Buffer)
        check_hr(S.Device->CreateUnorderedAccessView(Buffer, &ViewDesc, View), S_OK, "view of %u\n", Size);
    return Buffer;
}

static BOOL ReadBuffer(LEVEL_SETUP &S, ID3D11Buffer *Buffer, void *Data, UINT Size)
{
    D3D11_BUFFER_DESC Desc = { 512, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ };
    D3D11_MAPPED_SUBRESOURCE Map = {};
    ID3D11Buffer *Staging = NULL;
    const D3D11_BOX Box = { 0, 0, 0, Size, 1, 1 };

    memset(Data, 0xcc, Size);
    check_hr(S.Device->CreateBuffer(&Desc, NULL, &Staging), S_OK, "staging buffer\n");
    if (!Staging)
        return FALSE;
    S.Context->CopySubresourceRegion(Staging, 0, 0, 0, 0, Buffer, 0, &Box);
    check_hr(S.Context->Map(Staging, 0, D3D11_MAP_READ, 0, &Map), S_OK, "map buffer\n");
    if (Map.pData)
    {
        memcpy(Data, Map.pData, Size);
        S.Context->Unmap(Staging, 0);
    }
    Staging->Release();
    return Map.pData != NULL;
}

static ID3D11Texture2D *CreateTarget(LEVEL_SETUP &S, DXGI_FORMAT Format, UINT Samples, ID3D11RenderTargetView **View)
{
    D3D11_TEXTURE2D_DESC Desc = { WIDTH, WIDTH, 1, 1, Format, { Samples, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET };
    ID3D11Texture2D *Texture = NULL;
    const FLOAT Black[4] = {};

    check_hr(S.Device->CreateTexture2D(&Desc, NULL, &Texture), S_OK, "target of format %u\n", Format);
    if (Texture)
        check_hr(S.Device->CreateRenderTargetView(Texture, NULL, View), S_OK, "target view of format %u\n", Format);
    if (*View)
        S.Context->ClearRenderTargetView(*View, Black);
    return Texture;
}

static BOOL ReadTarget(LEVEL_SETUP &S, ID3D11Texture2D *Texture, void *Data, UINT Pixel)
{
    D3D11_TEXTURE2D_DESC Desc;
    D3D11_MAPPED_SUBRESOURCE Map = {};
    ID3D11Texture2D *Staging = NULL;
    UINT Y;

    Texture->GetDesc(&Desc);
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    memset(Data, 0xcc, WIDTH * WIDTH * Pixel);
    check_hr(S.Device->CreateTexture2D(&Desc, NULL, &Staging), S_OK, "staging texture\n");
    if (!Staging)
        return FALSE;
    S.Context->CopyResource(Staging, Texture);
    check_hr(S.Context->Map(Staging, 0, D3D11_MAP_READ, 0, &Map), S_OK, "map texture\n");
    for (Y = 0; Map.pData && Y < WIDTH; Y++)
        memcpy((BYTE *)Data + Y * WIDTH * Pixel, (const BYTE *)Map.pData + Y * Map.RowPitch, WIDTH * Pixel);
    if (Map.pData)
        S.Context->Unmap(Staging, 0);
    Staging->Release();
    return Map.pData != NULL;
}

static ID3D11RasterizerState1 *CreateRaster(LEVEL_SETUP &S, UINT Forced, HRESULT Wanted)
{
    D3D11_RASTERIZER_DESC1 Desc = {};
    ID3D11RasterizerState1 *State = NULL;

    Desc.FillMode = D3D11_FILL_SOLID;
    Desc.CullMode = D3D11_CULL_NONE;
    Desc.DepthClipEnable = TRUE;
    Desc.ForcedSampleCount = Forced;
    check_hr(S.Device1->CreateRasterizerState1(&Desc, &State), Wanted, "level %#x: forced %u\n", S.Level, Forced);
    if (State)
    {
        State->GetDesc1(&Desc);
        ok(Desc.ForcedSampleCount == Forced, "level %#x: forced %u reads back as %u\n", S.Level, Forced, Desc.ForcedSampleCount);
    }
    return State;
}

static void TestRasterDesc(LEVEL_SETUP &S)
{
    const FLOAT Nan = NAN;
    const D3D11_RASTERIZER_DESC1 Plain = { D3D11_FILL_SOLID, D3D11_CULL_NONE, FALSE, 0, 0, 0, TRUE };
    const BOOL Old = S.Level < D3D_FEATURE_LEVEL_10_0;
    D3D11_RASTERIZER_DESC1 Descs[8] = { Plain, Plain, Plain, Plain, Plain, Plain, Plain, Plain };
    HRESULT Wanted[8] = { E_INVALIDARG, E_INVALIDARG, S_OK, S_OK, S_OK, S_OK, S_OK, S_OK };
    UINT Index;

    Descs[0].DepthBiasClamp = Nan;
    Descs[1].SlopeScaledDepthBias = Nan;
    Descs[2].SlopeScaledDepthBias = INFINITY;
    Descs[3].MultisampleEnable = TRUE;
    Descs[4].MultisampleEnable = TRUE;
    Descs[4].ForcedSampleCount = 1;
    Wanted[4] = S.Level >= D3D_FEATURE_LEVEL_11_1 ? S_OK : E_INVALIDARG;
    Descs[5].MultisampleEnable = TRUE;
    Descs[5].ForcedSampleCount = 4;
    Wanted[5] = S.Level >= D3D_FEATURE_LEVEL_11_0 ? S_OK : E_INVALIDARG;
    Descs[6].DepthBiasClamp = 0.5f;
    Descs[7].DepthClipEnable = FALSE;
    Wanted[6] = Wanted[7] = Old ? E_OUTOFMEMORY : S_OK;
    for (Index = 0; Index < ARRAYSIZE(Descs); Index++)
    {
        ID3D11RasterizerState1 *State = NULL;

        check_hr(S.Device1->CreateRasterizerState1(&Descs[Index], &State), Wanted[Index], "level %#x: description %u\n", S.Level, Index);
        ok(!State == FAILED(Wanted[Index]), "level %#x: description %u gives %p\n", S.Level, Index, State);
        DROP(State);
        check_hr(S.Device1->CreateRasterizerState1(&Descs[Index], NULL), SUCCEEDED(Wanted[Index]) ? S_FALSE : Wanted[Index],
                 "level %#x: description %u, no state\n", S.Level, Index);
    }
}

static void SetForcedState(LEVEL_SETUP &S, UINT Forced, ID3D11DeviceChild *Vertex, ID3D11DeviceChild *Pixel)
{
    const D3D11_VIEWPORT Viewport = { 0, 0, WIDTH, WIDTH, 0, 1 };
    ID3D11RasterizerState1 *Raster = CreateRaster(S, Forced, S_OK);

    S.Context->ClearState();
    S.Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    S.Context->VSSetShader((ID3D11VertexShader *)Vertex, NULL, 0);
    S.Context->PSSetShader((ID3D11PixelShader *)Pixel, NULL, 0);
    S.Context->RSSetViewports(1, &Viewport);
    S.Context->RSSetState(Raster);
    DROP(Raster);
}

static void TestForced(LEVEL_SETUP &S, ID3D11DeviceChild *Vertex, ID3D11DeviceChild *Pixel, BOOL Colors, UINT Forced, UINT SampleMask)
{
    const UINT Samples = Forced ? Forced : 1;
    const BOOL Runs = Forced || (SampleMask & 1);
    /* A mask that leaves no output sample lets a hardware driver skip the shader or, with a forced sample count, still write. */
    const BOOL Free = !(SampleMask & 1) && !IsSoftwareDevice(S.Device);
    D3D11_QUERY_DESC QueryDesc = { D3D11_QUERY_OCCLUSION };
    D3D11_BLEND_DESC Desc = {};
    ID3D11Texture2D *Targets[2] = {};
    ID3D11RenderTargetView *Views[2] = {};
    ID3D11UnorderedAccessView *SeenView = NULL;
    ID3D11BlendState *Blend = NULL;
    ID3D11Query *Query = NULL;
    ID3D11Buffer *Seen;
    UINT Masks[WIDTH * WIDTH], Sums[WIDTH * WIDTH], Words[128], X, Y, Index;
    UINT64 Counted = ~0ull, Passed = 0, Touched = 0;

    Desc.IndependentBlendEnable = TRUE;
    Desc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    Desc.RenderTarget[1].BlendEnable = TRUE;
    Desc.RenderTarget[1].SrcBlend = Desc.RenderTarget[1].DestBlend = D3D11_BLEND_ONE;
    Desc.RenderTarget[1].SrcBlendAlpha = Desc.RenderTarget[1].DestBlendAlpha = D3D11_BLEND_ONE;
    Desc.RenderTarget[1].BlendOp = Desc.RenderTarget[1].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    Desc.RenderTarget[1].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    check_hr(S.Device->CreateBlendState(&Desc, &Blend), S_OK, "blend state\n");
    check_hr(S.Device->CreateQuery(&QueryDesc, &Query), S_OK, "query\n");
    Targets[0] = CreateTarget(S, DXGI_FORMAT_R32_UINT, 1, &Views[0]);
    Targets[1] = CreateTarget(S, DXGI_FORMAT_R8G8B8A8_UNORM, 1, &Views[1]);
    Seen = CreateBuffer(S, 512, 0, &SeenView);
    if (Blend && Query && Views[0] && Views[1] && SeenView)
    {
        SetForcedState(S, Forced, Vertex, Pixel);
        S.Context->OMSetBlendState(Blend, NULL, SampleMask);
        S.Context->OMSetRenderTargetsAndUnorderedAccessViews(Colors ? 2 : 0, Colors ? Views : NULL, NULL, 2, 1, &SeenView, NULL);
        S.Context->Begin(Query);
        S.Context->Draw(3, 0);
        S.Context->End(Query);
        S.Context->ClearState();
        if (ReadTarget(S, Targets[0], Masks, 4) && ReadTarget(S, Targets[1], Sums, 4) && ReadBuffer(S, Seen, Words, sizeof(Words)))
        {
            for (Y = 0; Y < WIDTH; Y++)
            {
                for (X = 0; X < WIDTH; X++)
                {
                    const UINT At = Y * WIDTH + X, Want = Runs ? Expected(Samples, X, Y) : 0, Color = Colors && (SampleMask & 1) && Want;

                    for (Index = 0; (SampleMask & 1) && Index < Samples; Index++)
                        Passed += Want >> Index & 1;
                    Touched += !!Expected(Samples, X, Y);
                    if (Free)
                    {
                        const UINT Covered = Expected(Samples, X, Y);

                        ok((!Masks[At] && !Sums[At]) || (Colors && Covered && Masks[At] == Covered), "level %#x forced %u, mask %#x: pixel %u,%u holds %#x and %#x, covered %#x\n",
                           S.Level, Forced, SampleMask, X, Y, Masks[At], Sums[At], Covered);
                        ok((!Words[At] && !Words[64 + At]) || (Covered && (Words[At] == Covered || (Forced && !Colors && Words[At] == (Covered & SampleMask))) && Words[64 + At] == 1), "level %#x forced %u, targets %u, mask %#x: pixel %u,%u ran %u times with %#x, covered %#x\n",
                           S.Level, Forced, Colors ? 2 : 0, SampleMask, X, Y, Words[64 + At], Words[At], Covered);
                        continue;
                    }
                    ok(Masks[At] == (Color ? Want : 0), "level %#x forced %u, mask %#x: pixel %u,%u holds %#x, covered %#x\n",
                       S.Level, Forced, SampleMask, X, Y, Masks[At], Want);
                    ok(Color ? (Sums[At] == 0x40404040 || Sums[At] == 0x3f3f3f3f) : !Sums[At], "level %#x forced %u, mask %#x: pixel %u,%u sums to %#x\n",
                       S.Level, Forced, SampleMask, X, Y, Sums[At]);
                    /* Without targets a hardware driver may still apply the mask to the coverage the shader sees and to whether it runs. */
                    ok((Words[At] == Want && Words[64 + At] == !!Want) || (!Colors && Forced && !IsSoftwareDevice(S.Device) && Words[At] == (Want & SampleMask) && (Words[64 + At] == !!Want || Words[64 + At] == !!(Want & SampleMask))),
                       "level %#x forced %u, targets %u, mask %#x: pixel %u,%u ran %u times with %#x, covered %#x\n",
                       S.Level, Forced, Colors ? 2 : 0, SampleMask, X, Y, Words[64 + At], Words[At], Want);
                }
            }
            /* The copies above completed on the CPU, so the query before them has its answer. */
            check_hr(S.Context->GetData(Query, &Counted, sizeof(Counted), 0), S_OK, "level %#x forced %u: query\n", S.Level, Forced);
            /* How a forced sample count enters the query was never specified tightly: hardware counts whole pixels too. */
            ok(Counted == Passed || (!IsSoftwareDevice(S.Device) && (Forced || Free) && Counted <= Touched * max(Samples, 2u)), "level %#x forced %u, targets %u, mask %#x: %u samples passed, expected %u\n", S.Level, Forced, Colors ? 2 : 0,
               SampleMask, (UINT)Counted, (UINT)Passed);
        }
    }
    DROP(SeenView);
    DROP(Seen);
    for (Index = 0; Index < 2; Index++)
    {
        DROP(Views[Index]);
        DROP(Targets[Index]);
    }
    DROP(Query);
    DROP(Blend);
}

static void TestMany(LEVEL_SETUP &S, ID3D11DeviceChild *Vertex, ID3D11DeviceChild *Pixel, UINT Forced, UINT SampleMask)
{
    ID3D11RenderTargetView *ManyView = NULL, *SingleView = NULL;
    ID3D11Texture2D *Many = CreateTarget(S, DXGI_FORMAT_R32G32B32A32_FLOAT, 4, &ManyView);
    ID3D11Texture2D *Single = CreateTarget(S, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, &SingleView);
    FLOAT Pixels[WIDTH * WIDTH][4];
    UINT X, Y;

    if (ManyView && Single)
    {
        SetForcedState(S, Forced, Vertex, Pixel);
        S.Context->OMSetBlendState(NULL, NULL, SampleMask);
        S.Context->OMSetRenderTargets(1, &ManyView, NULL);
        S.Context->Draw(3, 0);
        S.Context->ClearState();
        S.Context->ResolveSubresource(Single, 0, Many, 0, DXGI_FORMAT_R32G32B32A32_FLOAT);
        for (Y = 0; ReadTarget(S, Single, Pixels, sizeof(Pixels[0])) && Y < WIDTH; Y++)
        {
            for (X = 0; X < WIDTH; X++)
            {
                const UINT Covered = Expected(Forced ? 1 : 4, X, Y), Written = (Forced ? (Covered ? 0xf : 0) : Covered) & SampleMask;
                const UINT Seen = Forced ? Covered : Written;
                const FLOAT Part = ((Written & 1) + (Written >> 1 & 1) + (Written >> 2 & 1) + (Written >> 3 & 1)) / 4.0f, *Got = Pixels[Y * WIDTH + X];

                ok(Got[0] == Part && Got[1] == Part * Seen && Got[2] == Part / 2 && Got[3] == Part / 2,
                   "level %#x, 4 samples forced %u, mask %#x: pixel %u,%u is %f %f %f %f, expected %f of %#x\n", S.Level, Forced, SampleMask,
                   X, Y, Got[0], Got[1], Got[2], Got[3], Part, Seen);
            }
        }
    }
    DROP(SingleView);
    DROP(Single);
    DROP(ManyView);
    DROP(Many);
}

static void TestRaster(LEVEL_SETUP &S)
{
    static const UINT Counts[] = { 0, 1, 4, 8, 16 }, Masks[] = { ~0u, 0x5, 0xe, 0 }, Bad[] = { 2, 3, 5, 32, ~0u };
    const UINT Colored = S.Level >= D3D_FEATURE_LEVEL_11_1 ? 5 : 2, Plain = S.Level >= D3D_FEATURE_LEVEL_11_1 ? 5 : 4;
    const UINT Most = S.Level >= D3D_FEATURE_LEVEL_11_1 ? 16 : S.Level >= D3D_FEATURE_LEVEL_11_0 ? 8 : 1;
    ID3D11DeviceChild *Vertex, *Both, *Uav, *Many;
    UINT Index, Mask;

    for (Index = 0; Index < ARRAYSIZE(Bad); Index++)
    {
        ID3D11RasterizerState1 *State = CreateRaster(S, Bad[Index], E_INVALIDARG);
        DROP(State);
    }
    for (Index = 0; Index < ARRAYSIZE(Counts); Index++)
    {
        ID3D11RasterizerState1 *State = CreateRaster(S, Counts[Index], Counts[Index] <= Most ? S_OK : E_INVALIDARG);
        DROP(State);
    }
    TestRasterDesc(S);
    if (S.Level < D3D_FEATURE_LEVEL_11_0)
        return;
    Vertex = CreateShader(S, ForcedSource, "vs", "vs_5_0");
    Both = CreateShader(S, ForcedSource, "ps_both", "ps_5_0");
    Uav = CreateShader(S, ForcedSource, "ps_uav", "ps_5_0");
    Many = CreateShader(S, ForcedSource, "ps_many", "ps_5_0");
    for (Mask = 0; Vertex && Both && Uav && Many && Mask < ARRAYSIZE(Masks); Mask++)
    {
        for (Index = 0; Index < Colored; Index++)
            TestForced(S, Vertex, Both, TRUE, Counts[Index], Masks[Mask]);
        for (Index = 0; Index < Plain; Index++)
            TestForced(S, Vertex, Uav, FALSE, Counts[Index], Masks[Mask]);
        TestMany(S, Vertex, Many, 0, Masks[Mask]);
        TestMany(S, Vertex, Many, 1, Masks[Mask]);
    }
    DROP(Many);
    DROP(Uav);
    DROP(Both);
    DROP(Vertex);
}

static void TestStages(LEVEL_SETUP &S)
{
    static const struct { UINT Slot, First, Count; } Writers[] =
    {
        { 8, 0x100, 3 }, { 20, 0x300, 3 }, { 31, 0x200, 1 }, { 32, 0x400, 3 }, { 47, 0x500, 1 }, { 63, 0x600, WIDTH },
    };
    const D3D11_VIEWPORT Viewport = { 0, 0, WIDTH, WIDTH, 0, 1 };
    ID3D11DeviceChild *Shaders[5] =
    {
        CreateShader(S, StageSource, "vs", "vs_5_0"), CreateShader(S, StageSource, "hs", "hs_5_0"), CreateShader(S, StageSource, "ds", "ds_5_0"),
        CreateShader(S, StageSource, "gs", "gs_5_0"), CreateShader(S, StageSource, "ps", "ps_5_0"),
    };
    ID3D11UnorderedAccessView *Views[SLOTS] = {};
    ID3D11RenderTargetView *TargetView = NULL;
    ID3D11Texture2D *Target = CreateTarget(S, DXGI_FORMAT_R8G8B8A8_UNORM, 1, &TargetView);
    ID3D11Buffer *Buffers[ARRAYSIZE(Writers)] = {};
    UINT Index, Word, Words[16];

    for (Index = 0; Index < ARRAYSIZE(Writers); Index++)
        Buffers[Index] = CreateBuffer(S, sizeof(Words), 0, &Views[Writers[Index].Slot]);
    if (Shaders[0] && Shaders[1] && Shaders[2] && Shaders[3] && Shaders[4] && TargetView)
    {
        S.Context->ClearState();
        S.Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST);
        S.Context->VSSetShader((ID3D11VertexShader *)Shaders[0], NULL, 0);
        S.Context->HSSetShader((ID3D11HullShader *)Shaders[1], NULL, 0);
        S.Context->DSSetShader((ID3D11DomainShader *)Shaders[2], NULL, 0);
        S.Context->GSSetShader((ID3D11GeometryShader *)Shaders[3], NULL, 0);
        S.Context->PSSetShader((ID3D11PixelShader *)Shaders[4], NULL, 0);
        S.Context->RSSetViewports(1, &Viewport);
        S.Context->OMSetRenderTargetsAndUnorderedAccessViews(1, &TargetView, NULL, 1, SLOTS - 1, Views + 1, NULL);
        S.Context->Draw(3, 0);
        S.Context->ClearState();
    }
    for (Index = 0; Index < ARRAYSIZE(Writers); Index++)
    {
        if (Buffers[Index] && ReadBuffer(S, Buffers[Index], Words, sizeof(Words)))
        {
            for (Word = 0; Word < ARRAYSIZE(Words); Word++)
                ok(Words[Word] == (Word < Writers[Index].Count ? Writers[Index].First + Word : 0), "slot %u word %u holds %#x\n",
                   Writers[Index].Slot, Word, Words[Word]);
        }
        DROP(Views[Writers[Index].Slot]);
        DROP(Buffers[Index]);
    }
    DROP(TargetView);
    DROP(Target);
    for (Index = 0; Index < ARRAYSIZE(Shaders); Index++)
        DROP(Shaders[Index]);
}

/* One shader writes every slot, and the last ones keep a counter. */
static void TestAllSlots(LEVEL_SETUP &S, BOOL Pixel)
{
    static char Source[16384];
    const D3D11_VIEWPORT Viewport = { 0, 0, 1, 1, 0, 1 };
    const UINT First = Pixel ? 1 : 0, Counted = SLOTS - 4;
    ID3D11UnorderedAccessView *Views[SLOTS] = {};
    ID3D11Buffer *Buffers[SLOTS] = {}, *Counts = NULL;
    ID3D11UnorderedAccessView *CountsView = NULL;
    ID3D11RenderTargetView *TargetView = NULL;
    ID3D11DeviceChild *Shader, *Vertex = NULL;
    ID3D11Texture2D *Target = NULL;
    UINT Initial[SLOTS], Slot, Words[4], At = 0;

    for (Slot = First; Slot < SLOTS; Slot++)
        At += sprintf(Source + At, "%s b%u : register(u%u);\n", Slot < Counted ? "RWByteAddressBuffer" : "RWStructuredBuffer<uint>", Slot, Slot);
    At += sprintf(Source + At, "%s{\n", Pixel ? "float4 ps(float4 p : SV_Position) : SV_Target\n" : "[numthreads(1, 1, 1)] void cs()\n");
    for (Slot = First; Slot < SLOTS; Slot++)
        At += sprintf(Source + At, Slot < Counted ? "b%u.Store(4, %u);\n" : "b%u[b%u.IncrementCounter()] = %u;\n", Slot, Slot < Counted ? Slot + 100 : Slot,
                      Slot + 100);
    At += sprintf(Source + At, "%s}\nfloat4 vs(uint id : SV_VertexID) : SV_Position\n"
                  "{ return float4(id == 1 ? 3 : -1, id == 2 ? -3 : 1, 0.5, 1); }\n", Pixel ? "return 1;\n" : "");
    ok(At < sizeof(Source), "%u characters\n", At);

    Shader = CreateShader(S, Source, Pixel ? "ps" : "cs", Pixel ? "ps_5_0" : "cs_5_0");
    for (Slot = 0; Slot < SLOTS; Slot++)
    {
        Initial[Slot] = 2;
        if (Slot >= First)
            Buffers[Slot] = CreateBuffer(S, sizeof(Words), Slot < Counted ? 0 : 4, &Views[Slot]);
    }
    Counts = CreateBuffer(S, 64, 0, &CountsView);
    S.Context->ClearState();
    if (Shader && Pixel)
    {
        Vertex = CreateShader(S, Source, "vs", "vs_5_0");
        Target = CreateTarget(S, DXGI_FORMAT_R8G8B8A8_UNORM, 1, &TargetView);
        S.Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        S.Context->VSSetShader((ID3D11VertexShader *)Vertex, NULL, 0);
        S.Context->PSSetShader((ID3D11PixelShader *)Shader, NULL, 0);
        S.Context->RSSetViewports(1, &Viewport);
        S.Context->OMSetRenderTargetsAndUnorderedAccessViews(1, &TargetView, NULL, First, SLOTS - First, Views + First, Initial);
        S.Context->Draw(3, 0);
    }
    else if (Shader)
    {
        S.Context->CSSetShader((ID3D11ComputeShader *)Shader, NULL, 0);
        S.Context->CSSetUnorderedAccessViews(0, SLOTS, Views, Initial);
        S.Context->Dispatch(1, 1, 1);
    }
    S.Context->ClearState();
    for (Slot = Counted; Counts && Slot < SLOTS; Slot++)
        S.Context->CopyStructureCount(Counts, (Slot - Counted) * 4, Views[Slot]);
    for (Slot = First; Slot < SLOTS; Slot++)
    {
        const UINT Word = Slot < Counted ? 1 : 2;

        if (Buffers[Slot] && ReadBuffer(S, Buffers[Slot], Words, sizeof(Words)))
            ok(Words[Word] == Slot + 100 && !Words[0] && !Words[3] && !Words[3 - Word], "%s slot %u holds %u %u %u %u\n", Pixel ? "pixel" : "compute", Slot,
               Words[0], Words[1], Words[2], Words[3]);
    }
    if (Counts && ReadBuffer(S, Counts, Words, sizeof(Words)))
        ok(Words[0] == 3 && Words[1] == 3 && Words[2] == 3 && Words[3] == 3, "%s counters are %u %u %u %u\n", Pixel ? "pixel" : "compute",
           Words[0], Words[1], Words[2], Words[3]);
    DROP(CountsView);
    DROP(Counts);
    for (Slot = 0; Slot < SLOTS; Slot++)
    {
        DROP(Views[Slot]);
        DROP(Buffers[Slot]);
    }
    DROP(TargetView);
    DROP(Target);
    DROP(Vertex);
    DROP(Shader);
}

static void TestSums(LEVEL_SETUP &S)
{
    static const UINT Input[5][4] =
    {
        { 0x01020304, 0x05060708, 0x090a0b0c }, { 0xff00ff00, 0x00ff00ff, 0x80808080 }, { 0x00000000, 0xffffffff, 0xffffffff },
        { 0x80c04001, 0x01fe7f80, 0xc0300210 }, { 7, 0xfffffffe, 0, 0x10000 },
    };
    ID3D11DeviceChild *Shader = CreateShader(S, SumSource, "cs", "cs_5_0");
    D3D11_BUFFER_DESC Desc = { sizeof(Input), D3D11_USAGE_IMMUTABLE, D3D11_BIND_CONSTANT_BUFFER };
    D3D11_SUBRESOURCE_DATA Initial = { Input };
    ID3D11UnorderedAccessView *View = NULL;
    ID3D11Buffer *Constants = NULL, *Output = CreateBuffer(S, 64, 0, &View);
    UINT Words[16], Case, Offset, Byte;

    check_hr(S.Device->CreateBuffer(&Desc, &Initial, &Constants), S_OK, "constants\n");
    if (Shader && Constants && View)
    {
        S.Context->ClearState();
        S.Context->CSSetShader((ID3D11ComputeShader *)Shader, NULL, 0);
        S.Context->CSSetConstantBuffers(0, 1, &Constants);
        S.Context->CSSetUnorderedAccessViews(0, 1, &View, NULL);
        S.Context->Dispatch(1, 1, 1);
        S.Context->ClearState();
        for (Case = 0; ReadBuffer(S, Output, Words, sizeof(Words)) && Case < 4; Case++)
        {
            const BYTE *Source = (const BYTE *)&Input[Case][1];

            for (Offset = 0; Offset < 4; Offset++)
            {
                UINT Want = Input[4][Offset];

                for (Byte = 0; Byte < 4; Byte++)
                {
                    const int Reference = Input[Case][0] >> (Byte * 8) & 0xff;

                    if (Reference)
                        Want += abs(Reference - Source[Offset + Byte]);
                }
                ok(Words[Case * 4 + Offset] == Want, "case %u offset %u sums to %#x, expected %#x\n", Case, Offset, Words[Case * 4 + Offset], Want);
            }
        }
    }
    DROP(Constants);
    DROP(View);
    DROP(Output);
    DROP(Shader);
}

static void TestOptions(LEVEL_SETUP &S)
{
    const BOOL Shader5 = S.Level >= D3D_FEATURE_LEVEL_11_0;
    D3D11_FEATURE_DATA_D3D11_OPTIONS Options = {};
    D3D11_FEATURE_DATA_DOUBLES Doubles = {};

    check_hr(S.Device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &Options, sizeof(Options)), S_OK, "level %#x: options\n", S.Level);
    check_hr(S.Device->CheckFeatureSupport(D3D11_FEATURE_DOUBLES, &Doubles, sizeof(Doubles)), S_OK, "level %#x: doubles\n", S.Level);
#define check_option(Name, Wanted) ok(Options.Name == (Wanted), "level %#x: " #Name " is %d\n", S.Level, Options.Name)
    check_option(UAVOnlyRenderingForcedSampleCount, Shader5);
    check_option(DiscardAPIsSeenByDriver, TRUE);
    check_option(FlagsForUpdateAndCopySeenByDriver, TRUE);
    check_option(ClearView, TRUE);
    check_option(CopyWithOverlap, TRUE);
    check_option(ConstantBufferPartialUpdate, TRUE);
    check_option(ConstantBufferOffsetting, TRUE);
    check_option(MapNoOverwriteOnDynamicConstantBuffer, TRUE);
    check_option(MapNoOverwriteOnDynamicBufferSRV, S.Level >= D3D_FEATURE_LEVEL_10_0);
    check_option(MultisampleRTVWithForcedSampleCountOne, TRUE);
    check_option(SAD4ShaderInstructions, Shader5);
    check_option(ExtendedResourceSharing, TRUE);
    check_option(ExtendedDoublesShaderInstructions, Doubles.DoublePrecisionFloatShaderOps);
#undef check_option
    if (S.Level >= D3D_FEATURE_LEVEL_11_1)
        ok(Options.OutputMergerLogicOp, "no logic operations\n");
    trace("level %#x: logic %d doubles %d\n", S.Level, Options.OutputMergerLogicOp,
          Doubles.DoublePrecisionFloatShaderOps);
}

START_TEST(level_11_1)
{
    static const D3D_FEATURE_LEVEL Levels[] =
    {
        D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0, D3D_FEATURE_LEVEL_9_3, D3D_FEATURE_LEVEL_9_1,
    };
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Levels); Index++)
    {
        LEVEL_SETUP S = { Levels[Index] };

        check_hr(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Levels[Index], 1, D3D11_SDK_VERSION, &S.Device, NULL, &S.Context), S_OK,
                 "level %#x\n", Levels[Index]);
        if (!S.Device)
            continue;
        check_hr(S.Device->QueryInterface(IID_PPV_ARGS(&S.Device1)), S_OK, "ID3D11Device1\n");
        if (S.Device1)
            TestRaster(S);
        TestOptions(S);
        if (Levels[Index] == D3D_FEATURE_LEVEL_11_1)
        {
            TestStages(S);
            TestAllSlots(S, FALSE);
            TestAllSlots(S, TRUE);
            TestSums(S);
        }
        S.Context->ClearState();
        DROP(S.Device1);
        DROP(S.Context);
        DROP(S.Device);
    }
}
