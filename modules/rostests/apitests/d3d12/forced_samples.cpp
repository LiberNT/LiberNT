/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for rasterizing at a forced sample count, with a target and with unordered access only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>

#define WIDTH 8u
#define STENCIL_ONLY 2
#define check_hr(Call, Expected, ...) do { HRESULT Hr_ = (Call); ok(Hr_ == (Expected), __VA_ARGS__); \
    if (Hr_ != (Expected)) trace("  returned %#lx\n", Hr_); } while (0)
#define DROP(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)

/* The long edge follows 3x + 5y = 30 + 1/32 in pixels, which no sample position lies on. */
static const char ShaderSource[] =
    "float4 vs(uint id : SV_VertexID) : SV_Position\n"
    "{\n"
    "    float2 p = float2(id == 1 ? 2566 : -4, id == 2 ? 1540 : -2) / 256;\n"
    "    return float4((p.x + 8) / 16 - 1, 1 - (p.y + 8) / 16, 0.5, 1);\n"
    "}\n"
    "struct colors { uint mask : SV_Target0; float4 sum : SV_Target1; };\n"
    "colors ps_color(float4 p : SV_Position, uint mask : SV_Coverage) { colors c; c.mask = mask; c.sum = 0.25; return c; }\n"
    "colors ps_sample(float4 p : SV_Position, uint s : SV_SampleIndex) { colors c; c.mask = s; c.sum = 0.25; return c; }\n"
    "colors ps_inputs(sample float4 p : SV_Position) { colors c; c.mask = p.x; c.sum = 0.25; return c; }\n"
    "colors ps_write(float4 p : SV_Position, out uint mask : SV_Coverage) { colors c; c.mask = 1; c.sum = 0.25; mask = 1; return c; }\n"
    "colors ps_depth(float4 p : SV_Position, out float d : SV_Depth) { colors c; c.mask = 1; c.sum = 0.25; d = 0; return c; }\n"
    "float4 ps_many(float4 p : SV_Position, uint mask : SV_Coverage) : SV_Target { return float4(1, mask, frac(p.x), frac(p.y)); }\n"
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
    "}\n";

static const int Positions[4][16][2] =
{
    { { 0, 0 } },
    { { -2, -6 }, { 6, -2 }, { -6, 2 }, { 2, 6 } },
    { { 1, -3 }, { -1, 3 }, { 5, 1 }, { -3, -5 }, { -5, 5 }, { -7, -1 }, { 3, 7 }, { 7, -7 } },
    { { 1, 1 }, { -1, -3 }, { -3, 2 }, { 4, -1 }, { -5, -2 }, { 2, 5 }, { 5, 3 }, { 3, -5 },
      { -2, 6 }, { 0, -7 }, { -4, -6 }, { -6, 4 }, { -8, 0 }, { 7, -4 }, { 6, 7 }, { -7, -8 } },
};

struct FORCED_SETUP
{
    d3d12_test_context Context;
    ID3D12RootSignature *Root;
    ID3D12DescriptorHeap *Rtvs;
    ID3D12QueryHeap *Queries;
    ID3D12Resource *Targets[2];
    ID3D12Resource *Seen;
    ID3D12Resource *Readback;
};

static UINT Expected(UINT Samples, UINT X, UINT Y)
{
    const int (*Pattern)[2] = Positions[Samples == 16 ? 3 : Samples == 8 ? 2 : Samples == 4];
    UINT Index, Mask = 0;

    for (Index = 0; Index < Samples; Index++)
    {
        const int SampleX = (int)X * 16 + 8 + Pattern[Index][0], SampleY = (int)Y * 16 + 8 + Pattern[Index][1];
        if (2 * (3 * SampleX + 5 * SampleY) < 2 * 480 + 1)
            Mask |= 1u << Index;
    }
    return Mask;
}

static ID3DBlob *Compile(const char *Entry, const char *Profile)
{
    ID3DBlob *Code = NULL;

    check_hr(D3DCompile(ShaderSource, sizeof(ShaderSource) - 1, NULL, NULL, NULL, Entry, Profile, 0, 0, &Code, NULL), S_OK, "compile %s\n", Entry);
    return Code;
}

static ID3D12Resource *CreateResource(FORCED_SETUP &S, D3D12_HEAP_TYPE Type, DXGI_FORMAT Format, D3D12_RESOURCE_FLAGS Flags,
                                      D3D12_RESOURCE_STATES State)
{
    D3D12_HEAP_PROPERTIES Heap = { Type };
    D3D12_RESOURCE_DESC Desc = { D3D12_RESOURCE_DIMENSION_BUFFER, 0, 16384, 1, 1, 1, DXGI_FORMAT_UNKNOWN, { 1, 0 },
                                 D3D12_TEXTURE_LAYOUT_ROW_MAJOR, Flags };
    ID3D12Resource *Resource = NULL;

    if (Format != DXGI_FORMAT_UNKNOWN)
    {
        Desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        Desc.Width = Desc.Height = WIDTH;
        Desc.Format = Format;
        Desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    }
    check_hr(S.Context.device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, State, NULL, IID_PPV_ARGS(&Resource)), S_OK,
             "resource of format %u\n", Format);
    return Resource;
}

static BOOL WritesColors(const char *Entry)
{
    return *Entry && strcmp(Entry, "ps_uav") != 0;
}

static HRESULT CreatePipeline(FORCED_SETUP &S, const char *Entry, UINT Forced, UINT Samples, UINT SampleMask, BOOL Depth, DXGI_FORMAT DepthFormat,
                              ID3D12PipelineState **Pipeline)
{
    D3D12_GRAPHICS_PIPELINE_STATE_DESC Desc = {};
    ID3DBlob *Vertex = Compile("vs", "vs_5_0"), *Pixel = *Entry ? Compile(Entry, "ps_5_0") : NULL;
    const BOOL Colors = WritesColors(Entry), Many = !strcmp(Entry, "ps_many");
    HRESULT Hr = E_FAIL;

    if (Vertex && (Pixel || !*Entry))
    {
        Desc.pRootSignature = S.Root;
        Desc.VS.pShaderBytecode = Vertex->GetBufferPointer();
        Desc.VS.BytecodeLength = Vertex->GetBufferSize();
        if (Pixel)
        {
            Desc.PS.pShaderBytecode = Pixel->GetBufferPointer();
            Desc.PS.BytecodeLength = Pixel->GetBufferSize();
        }
        Desc.BlendState.IndependentBlendEnable = TRUE;
        Desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        Desc.BlendState.RenderTarget[1].BlendEnable = Colors;
        Desc.BlendState.RenderTarget[1].SrcBlend = Desc.BlendState.RenderTarget[1].DestBlend = D3D12_BLEND_ONE;
        Desc.BlendState.RenderTarget[1].SrcBlendAlpha = Desc.BlendState.RenderTarget[1].DestBlendAlpha = D3D12_BLEND_ONE;
        Desc.BlendState.RenderTarget[1].BlendOp = Desc.BlendState.RenderTarget[1].BlendOpAlpha = D3D12_BLEND_OP_ADD;
        Desc.BlendState.RenderTarget[1].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        Desc.SampleMask = SampleMask;
        Desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        Desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        Desc.RasterizerState.ForcedSampleCount = Forced;
        Desc.DepthStencilState.DepthEnable = Depth == TRUE;
        Desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        Desc.DepthStencilState.StencilEnable = Depth == STENCIL_ONLY;
        Desc.DepthStencilState.FrontFace = { D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS };
        Desc.DepthStencilState.BackFace = Desc.DepthStencilState.FrontFace;
        Desc.DSVFormat = DepthFormat;
        Desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        if (Colors)
        {
            Desc.NumRenderTargets = 2;
            Desc.RTVFormats[0] = DXGI_FORMAT_R32_UINT;
            Desc.RTVFormats[1] = DXGI_FORMAT_R8G8B8A8_UNORM;
        }
        if (Many)
        {
            Desc.NumRenderTargets = 1;
            Desc.RTVFormats[0] = DXGI_FORMAT_R32G32B32A32_FLOAT;
            Desc.RTVFormats[1] = DXGI_FORMAT_UNKNOWN;
            Desc.BlendState.RenderTarget[1].BlendEnable = FALSE;
        }
        Desc.SampleDesc.Count = Samples;
        Hr = S.Context.device->CreateGraphicsPipelineState(&Desc, IID_PPV_ARGS(Pipeline));
    }
    DROP(Vertex);
    DROP(Pixel);
    return Hr;
}

static void TestRules(FORCED_SETUP &S)
{
    static const struct
    {
        const char *Entry;
        UINT Forced;
        UINT Samples;
        BOOL Depth;
        DXGI_FORMAT DepthFormat;
        HRESULT Expected;
    } Cases[] =
    {
        { "ps_color", 0, 1, FALSE, DXGI_FORMAT_UNKNOWN, S_OK },
        { "ps_color", 1, 1, FALSE, DXGI_FORMAT_UNKNOWN, S_OK },
        { "ps_color", 2, 1, FALSE, DXGI_FORMAT_UNKNOWN, E_INVALIDARG },
        { "ps_color", 3, 1, FALSE, DXGI_FORMAT_UNKNOWN, E_INVALIDARG },
        { "ps_color", 4, 1, FALSE, DXGI_FORMAT_UNKNOWN, S_OK },
        { "ps_color", 8, 1, FALSE, DXGI_FORMAT_UNKNOWN, S_OK },
        { "ps_color", 16, 1, FALSE, DXGI_FORMAT_UNKNOWN, S_OK },
        { "ps_color", 32, 1, FALSE, DXGI_FORMAT_UNKNOWN, E_INVALIDARG },
        { "ps_color", 4, 4, FALSE, DXGI_FORMAT_UNKNOWN, E_INVALIDARG },
        { "ps_color", 1, 4, FALSE, DXGI_FORMAT_UNKNOWN, S_OK },
        { "ps_color", 4, 1, TRUE, DXGI_FORMAT_D32_FLOAT, E_INVALIDARG },
        { "ps_color", 1, 1, TRUE, DXGI_FORMAT_D32_FLOAT, E_INVALIDARG },
        { "ps_color", 4, 1, FALSE, DXGI_FORMAT_D32_FLOAT, E_INVALIDARG },
        { "ps_color", 1, 1, FALSE, DXGI_FORMAT_D32_FLOAT, E_INVALIDARG },
        { "ps_sample", 4, 1, FALSE, DXGI_FORMAT_UNKNOWN, E_INVALIDARG },
        { "ps_sample", 1, 1, FALSE, DXGI_FORMAT_UNKNOWN, E_INVALIDARG },
        { "ps_inputs", 4, 1, FALSE, DXGI_FORMAT_UNKNOWN, E_INVALIDARG },
        { "ps_inputs", 1, 1, FALSE, DXGI_FORMAT_UNKNOWN, E_INVALIDARG },
        { "ps_inputs", 0, 1, FALSE, DXGI_FORMAT_UNKNOWN, S_OK },
        { "ps_depth", 1, 1, FALSE, DXGI_FORMAT_UNKNOWN, E_INVALIDARG },
        { "ps_depth", 0, 1, FALSE, DXGI_FORMAT_UNKNOWN, S_OK },
        { "ps_write", 4, 1, FALSE, DXGI_FORMAT_UNKNOWN, S_OK },
        { "ps_depth", 4, 1, FALSE, DXGI_FORMAT_UNKNOWN, E_INVALIDARG },
        { "ps_color", 4, 1, TRUE, DXGI_FORMAT_UNKNOWN, E_INVALIDARG },
        { "ps_color", 1, 1, TRUE, DXGI_FORMAT_UNKNOWN, E_INVALIDARG },
        { "ps_color", 0, 1, TRUE, DXGI_FORMAT_UNKNOWN, S_OK },
        { "ps_color", 4, 1, STENCIL_ONLY, DXGI_FORMAT_UNKNOWN, E_INVALIDARG },
        { "ps_color", 0, 1, STENCIL_ONLY, DXGI_FORMAT_UNKNOWN, S_OK },
        { "", 0, 1, FALSE, DXGI_FORMAT_UNKNOWN, S_OK },
        { "", 0, 4, FALSE, DXGI_FORMAT_UNKNOWN, E_INVALIDARG },
        { "", 4, 1, FALSE, DXGI_FORMAT_UNKNOWN, S_OK },
        { "", 4, 4, FALSE, DXGI_FORMAT_UNKNOWN, E_INVALIDARG },
        { "", 1, 4, FALSE, DXGI_FORMAT_UNKNOWN, E_INVALIDARG },
        { "ps_uav", 16, 1, FALSE, DXGI_FORMAT_UNKNOWN, S_OK },
        { "ps_uav", 4, 1, FALSE, DXGI_FORMAT_UNKNOWN, S_OK },
        { "ps_uav", 0, 4, FALSE, DXGI_FORMAT_UNKNOWN, E_INVALIDARG },
        { "ps_uav", 0, 1, TRUE, DXGI_FORMAT_D32_FLOAT, S_OK },
        { "ps_uav", 0, 4, TRUE, DXGI_FORMAT_D32_FLOAT, S_OK },
        { "ps_uav", 1, 1, TRUE, DXGI_FORMAT_D32_FLOAT, E_INVALIDARG },
    };
    D3D12_FEATURE_DATA_D3D12_OPTIONS19 Options = {};
    ID3D12PipelineState *Pipeline = NULL;
    UINT Index;

    if (FAILED(S.Context.device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS19, &Options, sizeof(Options))))
        Options.SupportedSampleCountsWithNoOutputs = 1;
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        const BOOL Outputless = !WritesColors(Cases[Index].Entry) && !Cases[Index].Depth && Cases[Index].DepthFormat == DXGI_FORMAT_UNKNOWN
                             && Cases[Index].Forced <= 1 && Cases[Index].Samples > 1;
        const HRESULT Expected = Outputless && (Options.SupportedSampleCountsWithNoOutputs & Cases[Index].Samples) ? S_OK : Cases[Index].Expected;

        check_hr(CreatePipeline(S, Cases[Index].Entry, Cases[Index].Forced, Cases[Index].Samples, ~0u, Cases[Index].Depth, Cases[Index].DepthFormat,
                                &Pipeline), Expected, "%s forced %u on %u samples, depth %u format %u\n", Cases[Index].Entry,
                 Cases[Index].Forced, Cases[Index].Samples, Cases[Index].Depth, Cases[Index].DepthFormat);
        DROP(Pipeline);
    }
}

static void CopyTarget(FORCED_SETUP &S, UINT Index, UINT64 Offset, DXGI_FORMAT Format)
{
    D3D12_TEXTURE_COPY_LOCATION From = { S.Targets[Index], D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX };
    D3D12_TEXTURE_COPY_LOCATION To = { S.Readback, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };

    To.PlacedFootprint.Offset = Offset;
    To.PlacedFootprint.Footprint = { Format, WIDTH, WIDTH, 1, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT };
    d3d12_test_transition(S.Context.list, S.Targets[Index], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    S.Context.list->CopyTextureRegion(&To, 0, 0, 0, &From, NULL);
    d3d12_test_transition(S.Context.list, S.Targets[Index], D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
}

static void TestDraw(FORCED_SETUP &S, const char *Entry, UINT Forced, UINT SampleMask)
{
    const D3D12_VIEWPORT Viewport = { -8, -8, 32, 32, 0, 1 };
    const D3D12_RECT Scissor = { 0, 0, WIDTH, WIDTH };
    const BOOL Colors = WritesColors(Entry), Buffer = !strcmp(Entry, "ps_uav") || !strcmp(Entry, "ps_both");
    const BOOL Runs = Forced || (SampleMask & 1);
    const UINT Samples = Forced ? Forced : 1;
    const FLOAT Black[4] = {};
    ID3D12GraphicsCommandList *List = S.Context.list;
    ID3D12PipelineState *Pipeline = NULL;
    D3D12_CPU_DESCRIPTOR_HANDLE Rtv = S.Rtvs->GetCPUDescriptorHandleForHeapStart();
    const BYTE *Data = NULL;
    UINT Index, X, Y, Passed = 0;

    check_hr(CreatePipeline(S, Entry, Forced, 1, SampleMask, FALSE, DXGI_FORMAT_UNKNOWN, &Pipeline), S_OK, "%s forced %u\n", Entry, Forced);
    if (!Pipeline)
        return;
    List->SetGraphicsRootSignature(S.Root);
    List->SetGraphicsRootUnorderedAccessView(0, S.Seen->GetGPUVirtualAddress());
    List->RSSetViewports(1, &Viewport);
    List->RSSetScissorRects(1, &Scissor);
    List->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    for (Index = 0; Index < 2; Index++, Rtv.ptr += S.Context.rtv_increment)
        List->ClearRenderTargetView(Rtv, Black, 0, NULL);
    Rtv = S.Rtvs->GetCPUDescriptorHandleForHeapStart();
    List->OMSetRenderTargets(Colors ? 2 : 0, Colors ? &Rtv : NULL, Colors, NULL);
    List->SetPipelineState(Pipeline);
    List->BeginQuery(S.Queries, D3D12_QUERY_TYPE_OCCLUSION, 0);
    List->DrawInstanced(3, 1, 0, 0);
    List->EndQuery(S.Queries, D3D12_QUERY_TYPE_OCCLUSION, 0);
    CopyTarget(S, 0, 0, DXGI_FORMAT_R32_UINT);
    CopyTarget(S, 1, 4096, DXGI_FORMAT_R8G8B8A8_UNORM);
    d3d12_test_transition(List, S.Seen, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    List->CopyBufferRegion(S.Readback, 8192, S.Seen, 0, 512);
    d3d12_test_transition(List, S.Seen, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    List->ResolveQueryData(S.Queries, D3D12_QUERY_TYPE_OCCLUSION, 0, 1, S.Readback, 8704);
    if (d3d12_test_execute(&S.Context, List, D3D12_TEST_WAIT))
    {
        check_hr(S.Readback->Map(0, NULL, (void **)&Data), S_OK, "%s forced %u: map\n", Entry, Forced);
        for (Y = 0; Data && Y < WIDTH; Y++)
        {
            for (X = 0; X < WIDTH; X++)
            {
                const UINT Want = Runs ? Expected(Samples, X, Y) : 0, Color = Colors && (SampleMask & 1) && Want;
                const UINT Mask = *(const UINT *)(Data + Y * 256 + X * 4), Sum = *(const UINT *)(Data + 4096 + Y * 256 + X * 4);
                const UINT *Seen = (const UINT *)(Data + 8192) + Y * WIDTH + X;

                for (Index = 0; (SampleMask & 1) && Index < Samples; Index++)
                    Passed += Want >> Index & 1;
                ok(Mask == (!Color ? 0 : strcmp(Entry, "ps_write") ? Want : 1), "%s forced %u, sample mask %#x: pixel %u,%u holds %#x, covered %#x\n",
                   Entry, Forced, SampleMask, X, Y, Mask, Want);
                ok(Color ? (Sum == 0x40404040 || Sum == 0x3f3f3f3f) : !Sum, "%s forced %u, sample mask %#x: pixel %u,%u sums to %#x\n",
                   Entry, Forced, SampleMask, X, Y, Sum);
                ok(Seen[0] == (Buffer ? Want : 0) && Seen[64] == (Buffer && Want), "%s forced %u, sample mask %#x: pixel %u,%u ran %u times with %#x, covered %#x\n",
                   Entry, Forced, SampleMask, X, Y, Seen[64], Seen[0], Want);
            }
        }
        if (Data)
        {
            ok(*(const UINT64 *)(Data + 8704) == Passed, "%s forced %u, sample mask %#x: %u samples passed, expected %u\n", Entry, Forced, SampleMask,
               (UINT)*(const UINT64 *)(Data + 8704), Passed);
            S.Readback->Unmap(0, NULL);
        }
    }
    else
    {
        ok(0, "%s forced %u: the list did not complete\n", Entry, Forced);
    }
    check_hr(S.Context.allocator->Reset(), S_OK, "allocator\n");
    check_hr(List->Reset(S.Context.allocator, NULL), S_OK, "list\n");
    DROP(Pipeline);
    DROP(S.Seen);
    S.Seen = CreateResource(S, D3D12_HEAP_TYPE_DEFAULT, DXGI_FORMAT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                            D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
}

static void TestMany(FORCED_SETUP &S, UINT Forced, UINT SampleMask)
{
    const D3D12_VIEWPORT Viewport = { -8, -8, 32, 32, 0, 1 };
    const D3D12_RECT Scissor = { 0, 0, WIDTH, WIDTH };
    const FLOAT Black[4] = {};
    ID3D12GraphicsCommandList *List = S.Context.list;
    D3D12_HEAP_PROPERTIES Heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_RESOURCE_DESC Desc = { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, WIDTH, WIDTH, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, { 4, 0 },
                                 D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET };
    D3D12_DESCRIPTOR_HEAP_DESC Views = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1 };
    D3D12_TEXTURE_COPY_LOCATION From = {}, To = { S.Readback, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };
    ID3D12PipelineState *Pipeline = NULL;
    ID3D12DescriptorHeap *Rtvs = NULL;
    ID3D12Resource *Many = NULL, *Single = NULL;
    const FLOAT *Data = NULL;
    UINT X, Y;

    check_hr(CreatePipeline(S, "ps_many", Forced, 4, SampleMask, FALSE, DXGI_FORMAT_UNKNOWN, &Pipeline), S_OK, "ps_many forced %u\n", Forced);
    check_hr(S.Context.device->CreateDescriptorHeap(&Views, IID_PPV_ARGS(&Rtvs)), S_OK, "view\n");
    check_hr(S.Context.device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, D3D12_RESOURCE_STATE_RENDER_TARGET, NULL,
                                                       IID_PPV_ARGS(&Many)), S_OK, "4 samples\n");
    Desc.SampleDesc.Count = 1;
    check_hr(S.Context.device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, D3D12_RESOURCE_STATE_RESOLVE_DEST, NULL,
                                                       IID_PPV_ARGS(&Single)), S_OK, "1 sample\n");
    if (Pipeline && Rtvs && Many && Single)
    {
        const D3D12_CPU_DESCRIPTOR_HANDLE Rtv = Rtvs->GetCPUDescriptorHandleForHeapStart();

        S.Context.device->CreateRenderTargetView(Many, NULL, Rtv);
        List->SetGraphicsRootSignature(S.Root);
        List->SetGraphicsRootUnorderedAccessView(0, S.Seen->GetGPUVirtualAddress());
        List->RSSetViewports(1, &Viewport);
        List->RSSetScissorRects(1, &Scissor);
        List->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        List->OMSetRenderTargets(1, &Rtv, FALSE, NULL);
        List->ClearRenderTargetView(Rtv, Black, 0, NULL);
        List->SetPipelineState(Pipeline);
        List->DrawInstanced(3, 1, 0, 0);
        d3d12_test_transition(List, Many, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
        List->ResolveSubresource(Single, 0, Many, 0, DXGI_FORMAT_R32G32B32A32_FLOAT);
        d3d12_test_transition(List, Single, D3D12_RESOURCE_STATE_RESOLVE_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
        From.pResource = Single;
        From.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        To.PlacedFootprint.Footprint = { DXGI_FORMAT_R32G32B32A32_FLOAT, WIDTH, WIDTH, 1, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT };
        List->CopyTextureRegion(&To, 0, 0, 0, &From, NULL);
        if (d3d12_test_execute(&S.Context, List, D3D12_TEST_WAIT))
            check_hr(S.Readback->Map(0, NULL, (void **)&Data), S_OK, "ps_many forced %u: map\n", Forced);
        else
            ok(0, "ps_many forced %u: the list did not complete\n", Forced);
        for (Y = 0; Data && Y < WIDTH; Y++)
        {
            for (X = 0; X < WIDTH; X++)
            {
                const UINT Covered = Expected(Forced ? 1 : 4, X, Y), Samples = Forced ? (Covered ? 0xf : 0) : Covered;
                const UINT Written = Samples & SampleMask, Seen = Forced ? Covered : Written;
                const FLOAT *Pixel = Data + Y * 64 + X * 4;
                const FLOAT Part = ((Written & 1) + (Written >> 1 & 1) + (Written >> 2 & 1) + (Written >> 3 & 1)) / 4.0f;

                ok(Pixel[0] == Part && Pixel[1] == Part * Seen && Pixel[2] == Part / 2 && Pixel[3] == Part / 2,
                   "4 samples forced %u, sample mask %#x: pixel %u,%u is %f %f %f %f, expected %f of %#x\n", Forced, SampleMask, X, Y,
                   Pixel[0], Pixel[1], Pixel[2], Pixel[3], Part, Seen);
            }
        }
        if (Data)
            S.Readback->Unmap(0, NULL);
        check_hr(S.Context.allocator->Reset(), S_OK, "allocator\n");
        check_hr(List->Reset(S.Context.allocator, NULL), S_OK, "list\n");
    }
    DROP(Single);
    DROP(Many);
    DROP(Rtvs);
    DROP(Pipeline);
}

static BOOL Init(FORCED_SETUP &S)
{
    D3D12_DESCRIPTOR_HEAP_DESC Heap = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 2 };
    D3D12_QUERY_HEAP_DESC Queries = { D3D12_QUERY_HEAP_TYPE_OCCLUSION, 1 };
    D3D12_ROOT_PARAMETER Parameter = {};
    D3D12_ROOT_SIGNATURE_DESC Root = { 1, &Parameter };
    D3D12_CPU_DESCRIPTOR_HANDLE Rtv;
    ID3DBlob *Blob = NULL;

    if (!d3d12_test_init(&S.Context))
        return FALSE;
    Parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    Parameter.Descriptor.ShaderRegister = 2;
    check_hr(D3D12SerializeRootSignature(&Root, D3D_ROOT_SIGNATURE_VERSION_1_0, &Blob, NULL), S_OK, "serialize\n");
    if (!Blob)
        return FALSE;
    check_hr(S.Context.device->CreateRootSignature(0, Blob->GetBufferPointer(), Blob->GetBufferSize(), IID_PPV_ARGS(&S.Root)), S_OK, "root\n");
    DROP(Blob);
    check_hr(S.Context.device->CreateDescriptorHeap(&Heap, IID_PPV_ARGS(&S.Rtvs)), S_OK, "views\n");
    check_hr(S.Context.device->CreateQueryHeap(&Queries, IID_PPV_ARGS(&S.Queries)), S_OK, "queries\n");
    S.Targets[0] = CreateResource(S, D3D12_HEAP_TYPE_DEFAULT, DXGI_FORMAT_R32_UINT, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
                                  D3D12_RESOURCE_STATE_RENDER_TARGET);
    S.Targets[1] = CreateResource(S, D3D12_HEAP_TYPE_DEFAULT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
                                  D3D12_RESOURCE_STATE_RENDER_TARGET);
    S.Seen = CreateResource(S, D3D12_HEAP_TYPE_DEFAULT, DXGI_FORMAT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                            D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    S.Readback = CreateResource(S, D3D12_HEAP_TYPE_READBACK, DXGI_FORMAT_UNKNOWN, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    if (!S.Root || !S.Rtvs || !S.Queries || !S.Targets[0] || !S.Targets[1] || !S.Seen || !S.Readback)
        return FALSE;
    Rtv = S.Rtvs->GetCPUDescriptorHandleForHeapStart();
    S.Context.device->CreateRenderTargetView(S.Targets[0], NULL, Rtv);
    Rtv.ptr += S.Context.rtv_increment;
    S.Context.device->CreateRenderTargetView(S.Targets[1], NULL, Rtv);
    return TRUE;
}

static void RunForced(void *)
{
    static const UINT Counts[] = { 0, 1, 4, 8, 16 }, Masks[] = { 0x5, 0x56, 0x1, 0xe, 0 };
    FORCED_SETUP S = {};
    UINT Index, Mask;

    if (Init(S))
    {
        TestRules(S);
        for (Index = 0; Index < ARRAYSIZE(Counts); Index++)
        {
            TestDraw(S, "ps_color", Counts[Index], ~0u);
            TestDraw(S, "ps_uav", Counts[Index], ~0u);
            TestDraw(S, "ps_both", Counts[Index], ~0u);
            TestDraw(S, "ps_write", Counts[Index], ~0u);
            for (Mask = 0; Mask < ARRAYSIZE(Masks); Mask++)
            {
                TestDraw(S, "ps_uav", Counts[Index], Masks[Mask]);
                TestDraw(S, "ps_both", Counts[Index], Masks[Mask]);
            }
        }
        for (Mask = 0; Mask < ARRAYSIZE(Masks); Mask++)
        {
            TestMany(S, 0, Masks[Mask]);
            TestMany(S, 1, Masks[Mask]);
        }
        TestMany(S, 0, ~0u);
        TestMany(S, 1, ~0u);
    }
    DROP(S.Readback);
    DROP(S.Seen);
    DROP(S.Targets[0]);
    DROP(S.Targets[1]);
    DROP(S.Queries);
    DROP(S.Rtvs);
    DROP(S.Root);
    if (S.Context.device)
        d3d12_test_destroy(&S.Context);
}

START_TEST(forced_samples)
{
    d3d12_test_bounded("forced_samples", RunForced, NULL, D3D12_TEST_BUDGET);
}
