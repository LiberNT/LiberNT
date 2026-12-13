/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     State of a direct command list after ClearState and Reset
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"

enum STATE_PART
{
    PART_NONE,
    PART_VIEWPORT,
    PART_SCISSOR,
    PART_TARGET,
    PART_BLEND_FACTOR,
    PART_STENCIL_REF,
    PART_PREDICATION,
    PART_DEPTH_BOUNDS,
    PART_SHADING_RATE,
    PART_COUNT
};

static const char *const PartNames[PART_COUNT] =
{
    "nothing", "viewport", "scissor", "target", "blend factor", "stencil reference", "predication", "depth bounds", "shading rate"
};

struct STATE_TEST
{
    struct d3d12_test_context Context;
    ID3D12GraphicsCommandList5 *List;
    ID3D12PipelineState *Pipeline;
    ID3D12PipelineState *BoundsPipeline;
    ID3D12PipelineState *ParityPipeline;
    ID3D12Resource *Target;
    ID3D12Resource *Depth;
    ID3D12Resource *Predicate;
    ID3D12DescriptorHeap *DepthHeap;
};

static ID3D12Resource *CreateResource(ID3D12Device *Device, D3D12_HEAP_TYPE Type, const D3D12_RESOURCE_DESC *Desc, D3D12_RESOURCE_STATES State)
{
    D3D12_HEAP_PROPERTIES Heap = {};
    ID3D12Resource *Resource = NULL;
    HRESULT Hr;

    Heap.Type = Type;
    Hr = Device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, Desc, State, NULL, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&Resource));
    ok(Hr == S_OK, "resource: %#lx\n", Hr);
    return Resource;
}

static ID3D12PipelineState *CreatePipeline(STATE_TEST *Test, const DWORD *Code, SIZE_T CodeSize, BOOL DepthBounds)
{
    struct
    {
        struct { D3D12_PIPELINE_STATE_SUBOBJECT_TYPE Type; ID3D12RootSignature *Signature; } Root;
        struct { D3D12_PIPELINE_STATE_SUBOBJECT_TYPE Type; D3D12_SHADER_BYTECODE Code; } Vertex;
        struct { D3D12_PIPELINE_STATE_SUBOBJECT_TYPE Type; D3D12_SHADER_BYTECODE Code; } Pixel;
        __declspec(align(8)) struct { D3D12_PIPELINE_STATE_SUBOBJECT_TYPE Type; D3D12_BLEND_DESC Desc; } Blend;
        __declspec(align(8)) struct { D3D12_PIPELINE_STATE_SUBOBJECT_TYPE Type; D3D12_RASTERIZER_DESC Desc; } Rasterizer;
        __declspec(align(8)) struct { D3D12_PIPELINE_STATE_SUBOBJECT_TYPE Type; D3D12_DEPTH_STENCIL_DESC1 Desc; } DepthStencil;
        __declspec(align(8)) struct { D3D12_PIPELINE_STATE_SUBOBJECT_TYPE Type; D3D12_PRIMITIVE_TOPOLOGY_TYPE Topology; } Primitive;
        __declspec(align(8)) struct { D3D12_PIPELINE_STATE_SUBOBJECT_TYPE Type; D3D12_RT_FORMAT_ARRAY Formats; } Targets;
        __declspec(align(8)) struct { D3D12_PIPELINE_STATE_SUBOBJECT_TYPE Type; DXGI_FORMAT Format; } DepthFormat;
    } Stream;
    D3D12_PIPELINE_STATE_STREAM_DESC Desc = { sizeof(Stream), &Stream };
    ID3D12PipelineState *Pipeline = NULL;
    ID3D12Device2 *Device = NULL;
    HRESULT Hr;

    ZeroMemory(&Stream, sizeof(Stream));
    Stream.Root.Type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE;
    Stream.Root.Signature = Test->Context.root_signature;
    Stream.Vertex.Type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VS;
    Stream.Vertex.Code.pShaderBytecode = vs_fullscreen_code;
    Stream.Vertex.Code.BytecodeLength = vs_fullscreen_code_size;
    Stream.Pixel.Type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS;
    Stream.Pixel.Code.pShaderBytecode = Code;
    Stream.Pixel.Code.BytecodeLength = CodeSize;
    Stream.Blend.Type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND;
    Stream.Blend.Desc.RenderTarget[0].BlendEnable = TRUE;
    Stream.Blend.Desc.RenderTarget[0].SrcBlend = D3D12_BLEND_BLEND_FACTOR;
    Stream.Blend.Desc.RenderTarget[0].DestBlend = D3D12_BLEND_ZERO;
    Stream.Blend.Desc.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
    Stream.Blend.Desc.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
    Stream.Blend.Desc.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ZERO;
    Stream.Blend.Desc.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
    Stream.Blend.Desc.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    Stream.Rasterizer.Type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER;
    Stream.Rasterizer.Desc.FillMode = D3D12_FILL_MODE_SOLID;
    Stream.Rasterizer.Desc.CullMode = D3D12_CULL_MODE_NONE;
    Stream.DepthStencil.Type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL1;
    Stream.DepthStencil.Desc.StencilEnable = TRUE;
    Stream.DepthStencil.Desc.StencilReadMask = 0xff;
    Stream.DepthStencil.Desc.FrontFace.StencilFailOp = D3D12_STENCIL_OP_KEEP;
    Stream.DepthStencil.Desc.FrontFace.StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
    Stream.DepthStencil.Desc.FrontFace.StencilPassOp = D3D12_STENCIL_OP_KEEP;
    Stream.DepthStencil.Desc.FrontFace.StencilFunc = D3D12_COMPARISON_FUNC_EQUAL;
    Stream.DepthStencil.Desc.BackFace = Stream.DepthStencil.Desc.FrontFace;
    Stream.DepthStencil.Desc.DepthBoundsTestEnable = DepthBounds;
    Stream.Primitive.Type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PRIMITIVE_TOPOLOGY;
    Stream.Primitive.Topology = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    Stream.Targets.Type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS;
    Stream.Targets.Formats.NumRenderTargets = 1;
    Stream.Targets.Formats.RTFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    Stream.DepthFormat.Type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT;
    Stream.DepthFormat.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    Test->Context.device->QueryInterface(__uuidof(ID3D12Device2), reinterpret_cast<void **>(&Device));
    if (!Device)
        return NULL;
    Hr = Device->CreatePipelineState(&Desc, __uuidof(ID3D12PipelineState), reinterpret_cast<void **>(&Pipeline));
    ok(Hr == S_OK, "pipeline, depth bounds %d: %#lx\n", DepthBounds, Hr);
    Device->Release();
    return Pipeline;
}

static void SetPart(STATE_TEST *Test, STATE_PART Part, BOOL Unusual)
{
    static const FLOAT Factors[2][4] = { { 1.0f, 1.0f, 1.0f, 1.0f }, { 0.0f, 0.0f, 0.0f, 0.0f } };
    const D3D12_VIEWPORT Viewport = { 0.0f, 0.0f, (FLOAT)D3D12_TEST_SIZE, (FLOAT)D3D12_TEST_SIZE, 0.0f, 1.0f };
    const D3D12_CPU_DESCRIPTOR_HANDLE TargetView = d3d12_test_rtv(&Test->Context, 0);
    const D3D12_CPU_DESCRIPTOR_HANDLE DepthView = Test->DepthHeap->GetCPUDescriptorHandleForHeapStart();
    const D3D12_RECT Scissor = { 0, 0, D3D12_TEST_SIZE, D3D12_TEST_SIZE };

    switch (Part)
    {
        case PART_VIEWPORT:
            Test->List->RSSetViewports(1, &Viewport);
            break;
        case PART_SCISSOR:
            Test->List->RSSetScissorRects(1, &Scissor);
            break;
        case PART_TARGET:
            Test->List->OMSetRenderTargets(1, &TargetView, FALSE, &DepthView);
            break;
        case PART_BLEND_FACTOR:
            Test->List->OMSetBlendFactor(Factors[!!Unusual]);
            break;
        case PART_STENCIL_REF:
            Test->List->OMSetStencilRef(Unusual ? 1 : 0);
            break;
        case PART_PREDICATION:
            Test->List->SetPredication(Unusual ? Test->Predicate : NULL, 0, D3D12_PREDICATION_OP_EQUAL_ZERO);
            break;
        case PART_DEPTH_BOUNDS:
            if (Test->BoundsPipeline)
                Test->List->OMSetDepthBounds(Unusual ? 0.75f : 0.0f, 1.0f);
            break;
        case PART_SHADING_RATE:
            if (Test->ParityPipeline)
                Test->List->RSSetShadingRate(Unusual ? D3D12_SHADING_RATE_2X2 : D3D12_SHADING_RATE_1X1, NULL);
            break;
        default:
            break;
    }
}

static void TestPart(STATE_TEST *Test, STATE_PART Part, BOOL Reset)
{
    ID3D12PipelineState *Pipeline = Part == PART_DEPTH_BOUNDS ? Test->BoundsPipeline : Part == PART_SHADING_RATE ? Test->ParityPipeline : Test->Pipeline;
    const BOOL Drawn = Part != PART_VIEWPORT && Part != PART_SCISSOR && Part != PART_TARGET;
    const DWORD Expected = !Drawn ? 0xffff0000u : Part == PART_SHADING_RATE ? 0xff000000u : 0xff00ff00u;
    const D3D12_CPU_DESCRIPTOR_HANDLE DepthView = Test->DepthHeap->GetCPUDescriptorHandleForHeapStart();
    static const FLOAT Blue[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
    DWORD Texel = 0, Neighbour = 0;
    HRESULT Hr;

    if (!Pipeline)
    {
        skip("%s is not supported\n", PartNames[Part]);
        return;
    }
    Test->Context.allocator->Reset();
    Hr = Test->List->Reset(Test->Context.allocator, NULL);
    ok(Hr == S_OK, "Reset: %#lx\n", Hr);
    for (UINT i = PART_VIEWPORT; i < PART_COUNT; ++i)
        SetPart(Test, (STATE_PART)i, TRUE);
    if (Reset)
    {
        Hr = Test->List->Close();
        ok(Hr == S_OK, "Close: %#lx\n", Hr);
        Hr = Test->List->Reset(Test->Context.allocator, Pipeline);
        ok(Hr == S_OK, "second Reset: %#lx\n", Hr);
    }
    else
    {
        Test->List->ClearState(Pipeline);
    }
    if (Part != PART_PREDICATION)
        SetPart(Test, PART_PREDICATION, FALSE);
    Test->List->ClearRenderTargetView(d3d12_test_rtv(&Test->Context, 0), Blue, 0, NULL);
    Test->List->ClearDepthStencilView(DepthView, D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 0.5f, 0, 0, NULL);
    for (UINT i = PART_VIEWPORT; i < PART_COUNT; ++i)
        if (i != (UINT)Part && i != PART_PREDICATION)
            SetPart(Test, (STATE_PART)i, FALSE);
    Test->List->SetGraphicsRootSignature(Test->Context.root_signature);
    Test->List->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    Test->List->DrawInstanced(3, 1, 0, 0);
    ok(d3d12_test_execute(&Test->Context, Test->List, D3D12_TEST_WAIT), "%s: the draw did not complete\n", PartNames[Part]);
    d3d12_test_read_texel(&Test->Context, Test->Target, D3D12_RESOURCE_STATE_RENDER_TARGET, 4, 4, &Texel);
    ok(Texel == Expected, "%s after %s: %#lx, expected %#lx\n", PartNames[Part], Reset ? "Reset" : "ClearState", Texel, Expected);
    if (Part == PART_SHADING_RATE)
    {
        d3d12_test_read_texel(&Test->Context, Test->Target, D3D12_RESOURCE_STATE_RENDER_TARGET, 5, 5, &Neighbour);
        ok(Neighbour == 0xff00ffffu, "shading rate after %s: second pixel %#lx\n", Reset ? "Reset" : "ClearState", Neighbour);
    }
}

static void RunClearState(void *)
{
    D3D12_FEATURE_DATA_D3D12_OPTIONS2 Options2 = {};
    D3D12_FEATURE_DATA_D3D12_OPTIONS6 Options6 = {};
    D3D12_DESCRIPTOR_HEAP_DESC HeapDesc = {};
    D3D12_RESOURCE_DESC Desc = {};
    ID3D12Device *Device;
    STATE_TEST Test = {};

    if (!d3d12_test_init(&Test.Context))
        return;
    Device = Test.Context.device;
    ok(d3d12_test_execute(&Test.Context, Test.Context.list, D3D12_TEST_WAIT), "the empty list did not complete\n");
    Device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS2, &Options2, sizeof(Options2));
    Device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS6, &Options6, sizeof(Options6));
    Test.Context.list->QueryInterface(__uuidof(ID3D12GraphicsCommandList5), reinterpret_cast<void **>(&Test.List));
    Test.Pipeline = CreatePipeline(&Test, ps_green_code, ps_green_code_size, FALSE);
    if (Options2.DepthBoundsTestSupported)
        Test.BoundsPipeline = CreatePipeline(&Test, ps_green_code, ps_green_code_size, TRUE);
    if (Options6.VariableShadingRateTier != D3D12_VARIABLE_SHADING_RATE_TIER_NOT_SUPPORTED)
        Test.ParityPipeline = CreatePipeline(&Test, ps_parity_code, ps_parity_code_size, FALSE);
    Test.Target = d3d12_test_create_target(Device, DXGI_FORMAT_R8G8B8A8_UNORM);
    Desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    Desc.Width = D3D12_TEST_SIZE;
    Desc.Height = D3D12_TEST_SIZE;
    Desc.DepthOrArraySize = 1;
    Desc.MipLevels = 1;
    Desc.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    Desc.SampleDesc.Count = 1;
    Desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    Test.Depth = CreateResource(Device, D3D12_HEAP_TYPE_DEFAULT, &Desc, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    ZeroMemory(&Desc, sizeof(Desc));
    Desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    Desc.Width = 64;
    Desc.Height = 1;
    Desc.DepthOrArraySize = 1;
    Desc.MipLevels = 1;
    Desc.SampleDesc.Count = 1;
    Desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Test.Predicate = CreateResource(Device, D3D12_HEAP_TYPE_UPLOAD, &Desc, D3D12_RESOURCE_STATE_GENERIC_READ);
    HeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    HeapDesc.NumDescriptors = 1;
    Device->CreateDescriptorHeap(&HeapDesc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&Test.DepthHeap));
    if (Test.List && Test.Pipeline && Test.Target && Test.Depth && Test.Predicate && Test.DepthHeap)
    {
        Device->CreateRenderTargetView(Test.Target, NULL, d3d12_test_rtv(&Test.Context, 0));
        Device->CreateDepthStencilView(Test.Depth, NULL, Test.DepthHeap->GetCPUDescriptorHandleForHeapStart());
        for (UINT Part = PART_NONE; Part < PART_COUNT; ++Part)
        {
            TestPart(&Test, (STATE_PART)Part, FALSE);
            TestPart(&Test, (STATE_PART)Part, TRUE);
        }
    }
    ok(Device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Device->GetDeviceRemovedReason());
    if (Test.DepthHeap)
        Test.DepthHeap->Release();
    if (Test.Predicate)
        Test.Predicate->Release();
    if (Test.Depth)
        Test.Depth->Release();
    if (Test.Target)
        Test.Target->Release();
    if (Test.ParityPipeline)
        Test.ParityPipeline->Release();
    if (Test.BoundsPipeline)
        Test.BoundsPipeline->Release();
    if (Test.Pipeline)
        Test.Pipeline->Release();
    if (Test.List)
        Test.List->Release();
    d3d12_test_destroy(&Test.Context);
}

START_TEST(clear_state)
{
    d3d12_test_bounded("clear_state", RunClearState, NULL, D3D12_TEST_BUDGET);
}
