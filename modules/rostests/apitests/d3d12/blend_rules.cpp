/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the blend factors, the blend operations, the logic operations and the write masks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>
#include <math.h>

#define WIDTH 32u
#define TARGETS 4u
#define ROW_BYTES (WIDTH * 16u)

static const char shader_source[] =
    "cbuffer constants : register(b0) { float4 first; float4 second; uint4 bits; };\n"
    "float4 vs(uint id : SV_VertexID) : SV_Position\n"
    "{ return float4(id == 2 ? 3.0 : -1.0, id == 1 ? 3.0 : -1.0, 0.5, 1); }\n"
    "void ps_dual(out float4 a : SV_Target0, out float4 b : SV_Target1) { a = first; b = second; }\n"
    "uint4 ps_bits() : SV_Target0 { return bits; }\n"
    "void ps_targets(out float4 color[4] : SV_Target0)\n"
    "{ color[0] = first; color[1] = second; color[2] = first; color[3] = second; }\n"
    "Texture2D<float4> colors : register(t0); Texture2D<uint4> integers : register(t0);\n"
    "RWByteAddressBuffer results : register(u0);\n"
    "[numthreads(32, 1, 1)] void cs_colors(uint3 id : SV_DispatchThreadID)\n"
    "{ results.Store4(id.x * 16, asuint(colors.Load(int3(id.x, 0, 0)))); }\n"
    "[numthreads(32, 1, 1)] void cs_integers(uint3 id : SV_DispatchThreadID)\n"
    "{ results.Store4(id.x * 16, integers.Load(int3(id.x, 0, 0))); }\n";

struct constants
{
    FLOAT first[4], second[4];
    UINT bits[4];
};

struct target_case
{
    const char *name;
    DXGI_FORMAT format;
    UINT channels;
    FLOAT levels[4], minimum, tolerance;
};

static const struct target_case targets[] =
{
    { "R8G8B8A8_UNORM", DXGI_FORMAT_R8G8B8A8_UNORM, 0xf, { 255, 255, 255, 255 }, 0, 0 },
    { "B8G8R8A8_UNORM", DXGI_FORMAT_B8G8R8A8_UNORM, 0xf, { 255, 255, 255, 255 }, 0, 0 },
    { "B8G8R8X8_UNORM", DXGI_FORMAT_B8G8R8X8_UNORM, 0x7, { 255, 255, 255, 255 }, 0, 0 },
    { "R8G8B8A8_UNORM_SRGB", DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 0xf, { 255, 255, 255, 255 }, 0, 0.015f },
    { "R8G8B8A8_SNORM", DXGI_FORMAT_R8G8B8A8_SNORM, 0xf, { 127, 127, 127, 127 }, -1, 0.017f },
    { "R10G10B10A2_UNORM", DXGI_FORMAT_R10G10B10A2_UNORM, 0xf, { 1023, 1023, 1023, 3 }, 0, 0 },
    { "R16G16B16A16_UNORM", DXGI_FORMAT_R16G16B16A16_UNORM, 0xf, { 65535, 65535, 65535, 65535 }, 0, 0 },
    { "R8_UNORM", DXGI_FORMAT_R8_UNORM, 0x1, { 255, 255, 255, 255 }, 0, 0 },
    { "A8_UNORM", DXGI_FORMAT_A8_UNORM, 0x8, { 255, 255, 255, 255 }, 0, 0 },
    { "R16G16_FLOAT", DXGI_FORMAT_R16G16_FLOAT, 0x3, {}, 0, 0.003f },
    { "R11G11B10_FLOAT", DXGI_FORMAT_R11G11B10_FLOAT, 0x7, {}, 0, 0.07f },
    { "R16G16B16A16_FLOAT", DXGI_FORMAT_R16G16B16A16_FLOAT, 0xf, {}, 0, 0.003f },
    { "R32G32B32A32_FLOAT", DXGI_FORMAT_R32G32B32A32_FLOAT, 0xf, {}, 0, 0.0001f },
};

struct color_case
{
    FLOAT first[4], second[4], factor[4];
};

static const FLOAT background[4] = { 0.25f, 0.5f, 0.75f, 0.4f };

static const struct color_case color_cases[] =
{
    { { 0.8f, 0.4f, 0.2f, 0.6f }, { 0.3f, 0.9f, 0.5f, 0.7f }, { 0.1f, 0.35f, 0.85f, 0.45f } },
    { { 1.5f, -0.5f, 0.25f, 1.25f }, { -0.75f, 1.75f, 0.5f, 2.0f }, { 1.5f, -0.5f, 0.25f, 2.0f } },
};

static const D3D12_BLEND factors[] =
{
    D3D12_BLEND_ZERO, D3D12_BLEND_ONE, D3D12_BLEND_SRC_COLOR, D3D12_BLEND_INV_SRC_COLOR, D3D12_BLEND_SRC_ALPHA,
    D3D12_BLEND_INV_SRC_ALPHA, D3D12_BLEND_DEST_ALPHA, D3D12_BLEND_INV_DEST_ALPHA, D3D12_BLEND_DEST_COLOR,
    D3D12_BLEND_INV_DEST_COLOR, D3D12_BLEND_SRC_ALPHA_SAT, D3D12_BLEND_BLEND_FACTOR, D3D12_BLEND_INV_BLEND_FACTOR,
    D3D12_BLEND_SRC1_COLOR, D3D12_BLEND_INV_SRC1_COLOR, D3D12_BLEND_SRC1_ALPHA, D3D12_BLEND_INV_SRC1_ALPHA,
};

#define BLEND_CASES (RTL_NUMBER_OF(factors) + 4)

struct blender
{
    struct d3d12_test_context context;
    ID3D12RootSignature *root;
    ID3DBlob *vertex, *dual, *bits, *targets;
    ID3D12PipelineState *readers[2];
    ID3D12DescriptorHeap *srv_heap, *rtv_heap;
    ID3D12Resource *results, *readback;
};

static ID3DBlob *Compile(const char *entry, const char *profile)
{
    ID3DBlob *code = NULL;
    HRESULT hr;

    hr = D3DCompile(shader_source, sizeof(shader_source) - 1, NULL, NULL, NULL, entry, profile, 0, 0, &code, NULL);
    ok(hr == S_OK, "%s: %#lx\n", entry, hr);
    return code;
}

static ID3D12PipelineState *CreateReader(struct blender *b, const char *entry)
{
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {};
    ID3D12PipelineState *pipeline = NULL;
    ID3DBlob *code = Compile(entry, "cs_5_0");
    HRESULT hr;

    if (!code) return NULL;
    desc.pRootSignature = b->root;
    desc.CS.pShaderBytecode = code->GetBufferPointer();
    desc.CS.BytecodeLength = code->GetBufferSize();
    hr = b->context.device->CreateComputePipelineState(&desc, __uuidof(ID3D12PipelineState),
        reinterpret_cast<void **>(&pipeline));
    ok(hr == S_OK, "%s pipeline: %#lx\n", entry, hr);
    code->Release();
    return pipeline;
}

static ID3D12Resource *CreateBuffer(struct blender *b, D3D12_HEAP_TYPE type, D3D12_RESOURCE_FLAGS flags,
    D3D12_RESOURCE_STATES state)
{
    D3D12_HEAP_PROPERTIES heap = { type };
    D3D12_RESOURCE_DESC desc = {};
    ID3D12Resource *buffer = NULL;
    HRESULT hr;

    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = TARGETS * ROW_BYTES;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = flags;
    hr = b->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, NULL,
        __uuidof(ID3D12Resource), reinterpret_cast<void **>(&buffer));
    ok(hr == S_OK, "buffer of heap type %u: %#lx\n", type, hr);
    return buffer;
}

static BOOL Init(struct blender *b)
{
    D3D12_DESCRIPTOR_HEAP_DESC srv_desc = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, TARGETS, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE };
    D3D12_DESCRIPTOR_HEAP_DESC rtv_desc = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, TARGETS };
    D3D12_DESCRIPTOR_RANGE range = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1 };
    D3D12_ROOT_PARAMETER parameters[3] = {};
    D3D12_ROOT_SIGNATURE_DESC root_desc = { RTL_NUMBER_OF(parameters), parameters };
    ID3DBlob *blob = NULL;
    HRESULT hr;

    if (!d3d12_test_init(&b->context)) return FALSE;
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[0].DescriptorTable.NumDescriptorRanges = 1;
    parameters[0].DescriptorTable.pDescriptorRanges = &range;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[2].Constants.Num32BitValues = sizeof(struct constants) / sizeof(UINT);
    hr = D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, NULL);
    ok(hr == S_OK, "root signature blob: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    hr = b->context.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
        __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&b->root));
    ok(hr == S_OK, "root signature: %#lx\n", hr);
    blob->Release();
    if (FAILED(hr)) return FALSE;
    hr = b->context.device->CreateDescriptorHeap(&srv_desc, __uuidof(ID3D12DescriptorHeap),
        reinterpret_cast<void **>(&b->srv_heap));
    ok(hr == S_OK, "shader view heap: %#lx\n", hr);
    hr = b->context.device->CreateDescriptorHeap(&rtv_desc, __uuidof(ID3D12DescriptorHeap),
        reinterpret_cast<void **>(&b->rtv_heap));
    ok(hr == S_OK, "target view heap: %#lx\n", hr);
    b->vertex = Compile("vs", "vs_5_0");
    b->dual = Compile("ps_dual", "ps_5_0");
    b->bits = Compile("ps_bits", "ps_5_0");
    b->targets = Compile("ps_targets", "ps_5_0");
    b->readers[0] = CreateReader(b, "cs_colors");
    b->readers[1] = CreateReader(b, "cs_integers");
    b->results = CreateBuffer(b, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    b->readback = CreateBuffer(b, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    return b->srv_heap && b->rtv_heap && b->vertex && b->dual && b->bits && b->targets && b->readers[0] && b->readers[1]
        && b->results && b->readback;
}

static D3D12_CPU_DESCRIPTOR_HANDLE TargetView(struct blender *b, UINT index)
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle = b->rtv_heap->GetCPUDescriptorHandleForHeapStart();

    handle.ptr += index * b->context.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    return handle;
}

static ID3D12Resource *CreateTarget(struct blender *b, const char *name, DXGI_FORMAT format, UINT index)
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle = b->srv_heap->GetCPUDescriptorHandleForHeapStart();
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_RESOURCE_DESC desc = {};
    ID3D12Resource *texture = NULL;
    HRESULT hr;

    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = WIDTH;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    hr = b->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_RENDER_TARGET,
        NULL, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&texture));
    ok(hr == S_OK, "%s target: %#lx\n", name, hr);
    if (FAILED(hr)) return NULL;
    b->context.device->CreateRenderTargetView(texture, NULL, TargetView(b, index));
    handle.ptr += index * b->context.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    b->context.device->CreateShaderResourceView(texture, NULL, handle);
    return texture;
}

static ID3D12PipelineState *CreatePipeline(struct blender *b, ID3DBlob *pixel, DXGI_FORMAT format, UINT count,
    const D3D12_BLEND_DESC *blend)
{
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
    ID3D12PipelineState *pipeline = NULL;

    desc.pRootSignature = b->root;
    desc.VS.pShaderBytecode = b->vertex->GetBufferPointer();
    desc.VS.BytecodeLength = b->vertex->GetBufferSize();
    desc.PS.pShaderBytecode = pixel->GetBufferPointer();
    desc.PS.BytecodeLength = pixel->GetBufferSize();
    desc.BlendState = *blend;
    desc.SampleMask = ~0u;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.NumRenderTargets = count;
    for (UINT i = 0; i < count; ++i) desc.RTVFormats[i] = format;
    desc.SampleDesc.Count = 1;
    const HRESULT hr = b->context.device->CreateGraphicsPipelineState(&desc, __uuidof(ID3D12PipelineState),
        reinterpret_cast<void **>(&pipeline));
    ok(hr == S_OK, "format %u, %u targets: pipeline %#lx\n", format, count, hr);
    return pipeline;
}

static void Begin(struct blender *b, UINT count)
{
    const D3D12_VIEWPORT viewport = { 0, 0, WIDTH, 1, 0, 1 };
    ID3D12GraphicsCommandList *list = b->context.list;
    D3D12_CPU_DESCRIPTOR_HANDLE views[TARGETS];

    for (UINT i = 0; i < count; ++i) views[i] = TargetView(b, i);
    list->SetGraphicsRootSignature(b->root);
    list->OMSetRenderTargets(count, views, FALSE, NULL);
    list->RSSetViewports(1, &viewport);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}

static void DrawPixel(struct blender *b, ID3D12PipelineState *pipeline, UINT x)
{
    const D3D12_RECT scissor = { static_cast<LONG>(x), 0, static_cast<LONG>(x + 1), 1 };

    b->context.list->RSSetScissorRects(1, &scissor);
    b->context.list->SetPipelineState(pipeline);
    b->context.list->DrawInstanced(3, 1, 0, 0);
}

static BOOL Finish(struct blender *b, const char *name, ID3D12Resource *const *textures, UINT count, UINT reader, void *data)
{
    ID3D12GraphicsCommandList *list = b->context.list;
    const UINT step = b->context.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    void *mapped = NULL;
    HRESULT hr;

    list->SetDescriptorHeaps(1, &b->srv_heap);
    list->SetComputeRootSignature(b->root);
    list->SetPipelineState(b->readers[reader]);
    for (UINT i = 0; i < count; ++i)
    {
        D3D12_GPU_DESCRIPTOR_HANDLE handle = b->srv_heap->GetGPUDescriptorHandleForHeapStart();

        handle.ptr += i * step;
        d3d12_test_transition(list, textures[i], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->SetComputeRootDescriptorTable(0, handle);
        list->SetComputeRootUnorderedAccessView(1, b->results->GetGPUVirtualAddress() + i * ROW_BYTES);
        list->Dispatch(1, 1, 1);
    }
    d3d12_test_transition(list, b->results, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyResource(b->readback, b->results);
    d3d12_test_transition(list, b->results, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    if (!d3d12_test_execute(&b->context, list, D3D12_TEST_WAIT))
    {
        ok(0, "%s: the list did not complete\n", name);
        return FALSE;
    }
    hr = b->readback->Map(0, NULL, &mapped);
    ok(hr == S_OK, "%s: Map %#lx\n", name, hr);
    if (SUCCEEDED(hr))
    {
        memcpy(data, mapped, count * ROW_BYTES);
        b->readback->Unmap(0, NULL);
    }
    ok(b->context.allocator->Reset() == S_OK, "%s: allocator Reset failed\n", name);
    ok(list->Reset(b->context.allocator, NULL) == S_OK, "%s: list Reset failed\n", name);
    return SUCCEEDED(hr);
}

static D3D12_BLEND AlphaFactor(D3D12_BLEND factor)
{
    switch (factor)
    {
        case D3D12_BLEND_SRC_COLOR: return D3D12_BLEND_SRC_ALPHA;
        case D3D12_BLEND_INV_SRC_COLOR: return D3D12_BLEND_INV_SRC_ALPHA;
        case D3D12_BLEND_DEST_COLOR: return D3D12_BLEND_DEST_ALPHA;
        case D3D12_BLEND_INV_DEST_COLOR: return D3D12_BLEND_INV_DEST_ALPHA;
        case D3D12_BLEND_SRC1_COLOR: return D3D12_BLEND_SRC1_ALPHA;
        case D3D12_BLEND_INV_SRC1_COLOR: return D3D12_BLEND_INV_SRC1_ALPHA;
        default: return factor;
    }
}

static D3D12_RENDER_TARGET_BLEND_DESC BlendCase(UINT index)
{
    static const D3D12_BLEND_OP sums[] = { D3D12_BLEND_OP_ADD, D3D12_BLEND_OP_SUBTRACT, D3D12_BLEND_OP_REV_SUBTRACT };
    const UINT count = RTL_NUMBER_OF(factors);
    D3D12_RENDER_TARGET_BLEND_DESC blend = {};

    blend.BlendEnable = TRUE;
    blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    blend.SrcBlend = factors[index % count];
    blend.DestBlend = factors[(index * 5 + 3) % count];
    blend.SrcBlendAlpha = AlphaFactor(factors[(index * 3 + 1) % count]);
    blend.DestBlendAlpha = AlphaFactor(factors[(index * 7 + 2) % count]);
    blend.BlendOp = sums[index % 3];
    blend.BlendOpAlpha = sums[(index / 3) % 3];
    if (index >= count)
    {
        const UINT extra = index - count;

        blend.BlendOp = extra == 0 ? D3D12_BLEND_OP_MIN : extra == 1 ? D3D12_BLEND_OP_MAX : D3D12_BLEND_OP_ADD;
        blend.BlendOpAlpha = extra == 0 || extra == 3 ? D3D12_BLEND_OP_MAX : D3D12_BLEND_OP_MIN;
        blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
        blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        blend.SrcBlendAlpha = D3D12_BLEND_ZERO;
        blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    }
    return blend;
}

static FLOAT Clamp(const struct target_case *target, UINT channel, FLOAT value)
{
    if (!target->levels[channel]) return value;
    if (value < target->minimum) return target->minimum;
    return value > 1.0f ? 1.0f : value;
}

static FLOAT Factor(D3D12_BLEND factor, UINT channel, const FLOAT *first, const FLOAT *second, const FLOAT *back,
    const FLOAT *constant)
{
    switch (factor)
    {
        case D3D12_BLEND_ONE: return 1.0f;
        case D3D12_BLEND_SRC_COLOR: return first[channel];
        case D3D12_BLEND_INV_SRC_COLOR: return 1.0f - first[channel];
        case D3D12_BLEND_SRC_ALPHA: return first[3];
        case D3D12_BLEND_INV_SRC_ALPHA: return 1.0f - first[3];
        case D3D12_BLEND_DEST_ALPHA: return back[3];
        case D3D12_BLEND_INV_DEST_ALPHA: return 1.0f - back[3];
        case D3D12_BLEND_DEST_COLOR: return back[channel];
        case D3D12_BLEND_INV_DEST_COLOR: return 1.0f - back[channel];
        case D3D12_BLEND_SRC_ALPHA_SAT: return channel == 3 ? 1.0f : first[3] < 1.0f - back[3] ? first[3] : 1.0f - back[3];
        case D3D12_BLEND_BLEND_FACTOR: return constant[channel];
        case D3D12_BLEND_INV_BLEND_FACTOR: return 1.0f - constant[channel];
        case D3D12_BLEND_SRC1_COLOR: return second[channel];
        case D3D12_BLEND_INV_SRC1_COLOR: return 1.0f - second[channel];
        case D3D12_BLEND_SRC1_ALPHA: return second[3];
        case D3D12_BLEND_INV_SRC1_ALPHA: return 1.0f - second[3];
        default: return 0.0f;
    }
}

static void Expect(const struct target_case *target, const D3D12_RENDER_TARGET_BLEND_DESC *blend,
    const struct color_case *color, FLOAT *expected)
{
    FLOAT first[4], second[4], constant[4], back[4];

    for (UINT i = 0; i < 4; ++i)
    {
        first[i] = Clamp(target, i, color->first[i]);
        second[i] = Clamp(target, i, color->second[i]);
        constant[i] = Clamp(target, i, color->factor[i]);
        back[i] = target->channels & 1u << i ? background[i] : i == 3 ? 1.0f : 0.0f;
        if (target->levels[i] && target->format != DXGI_FORMAT_R8G8B8A8_UNORM_SRGB)
            back[i] = floorf(back[i] * target->levels[i] + 0.5f) / target->levels[i];
    }
    for (UINT i = 0; i < 4; ++i)
    {
        const D3D12_BLEND_OP op = i == 3 ? blend->BlendOpAlpha : blend->BlendOp;
        const FLOAT source = first[i] * Factor(i == 3 ? blend->SrcBlendAlpha : blend->SrcBlend, i, first, second, back, constant);
        const FLOAT kept = back[i] * Factor(i == 3 ? blend->DestBlendAlpha : blend->DestBlend, i, first, second, back, constant);

        if (op == D3D12_BLEND_OP_ADD) expected[i] = source + kept;
        else if (op == D3D12_BLEND_OP_SUBTRACT) expected[i] = source - kept;
        else if (op == D3D12_BLEND_OP_REV_SUBTRACT) expected[i] = kept - source;
        else if (op == D3D12_BLEND_OP_MIN) expected[i] = first[i] < back[i] ? first[i] : back[i];
        else expected[i] = first[i] > back[i] ? first[i] : back[i];
        expected[i] = Clamp(target, i, expected[i]);
        if (target->format == DXGI_FORMAT_R11G11B10_FLOAT && expected[i] < 0.0f) expected[i] = 0.0f;
    }
}

static void TestBlends(struct blender *b, const struct target_case *target, ID3D12PipelineState *const *pipelines,
    const struct color_case *color, UINT color_index)
{
    ID3D12GraphicsCommandList *list = b->context.list;
    struct constants constants = {};
    FLOAT data[WIDTH][4];
    ID3D12Resource *texture;

    if (!(texture = CreateTarget(b, target->name, target->format, 0))) return;
    memcpy(constants.first, color->first, sizeof(constants.first));
    memcpy(constants.second, color->second, sizeof(constants.second));
    Begin(b, 1);
    list->SetGraphicsRoot32BitConstants(2, sizeof(constants) / sizeof(UINT), &constants, 0);
    list->OMSetBlendFactor(color->factor);
    list->ClearRenderTargetView(TargetView(b, 0), background, 0, NULL);
    for (UINT i = 0; i < BLEND_CASES; ++i)
        if (pipelines[i]) DrawPixel(b, pipelines[i], i);
    if (Finish(b, target->name, &texture, 1, 0, data))
    {
        for (UINT i = 0; i < BLEND_CASES; ++i)
        {
            const D3D12_RENDER_TARGET_BLEND_DESC blend = BlendCase(i);
            FLOAT expected[4];

            Expect(target, &blend, color, expected);
            for (UINT channel = 0; channel < 4; ++channel)
            {
                const FLOAT levels = target->levels[channel];
                const FLOAT tolerance = target->tolerance ? target->tolerance : (levels < 10 ? 0.6f : 1.6f) / levels;

                if (!(target->channels & 1u << channel)) continue;
                ok(fabsf(data[i][channel] - expected[channel]) <= tolerance,
                    "%s color %u: channel %u of factors %u/%u op %u, alpha %u/%u op %u is %f, expected %f\n", target->name,
                    color_index, channel, blend.SrcBlend, blend.DestBlend, blend.BlendOp, blend.SrcBlendAlpha,
                    blend.DestBlendAlpha, blend.BlendOpAlpha, data[i][channel], expected[channel]);
            }
        }
    }
    texture->Release();
}

static void TestTarget(struct blender *b, const struct target_case *target)
{
    D3D12_FEATURE_DATA_FORMAT_SUPPORT support = { target->format };
    ID3D12PipelineState *pipelines[BLEND_CASES] = {};
    D3D12_BLEND_DESC blend = {};
    HRESULT hr;

    hr = b->context.device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support));
    if (FAILED(hr) || !(support.Support1 & D3D12_FORMAT_SUPPORT1_BLENDABLE))
    {
        skip("%s: blending is not supported\n", target->name);
        return;
    }
    for (UINT i = 0; i < BLEND_CASES; ++i)
    {
        blend.RenderTarget[0] = BlendCase(i);
        pipelines[i] = CreatePipeline(b, b->dual, target->format, 1, &blend);
    }
    for (UINT i = 0; i < RTL_NUMBER_OF(color_cases); ++i) TestBlends(b, target, pipelines, &color_cases[i], i);
    for (UINT i = 0; i < BLEND_CASES; ++i)
        if (pipelines[i]) pipelines[i]->Release();
}

static UINT Combine(D3D12_LOGIC_OP op, UINT source, UINT back)
{
    switch (op)
    {
        case D3D12_LOGIC_OP_CLEAR: return 0;
        case D3D12_LOGIC_OP_SET: return ~0u;
        case D3D12_LOGIC_OP_COPY: return source;
        case D3D12_LOGIC_OP_COPY_INVERTED: return ~source;
        case D3D12_LOGIC_OP_NOOP: return back;
        case D3D12_LOGIC_OP_INVERT: return ~back;
        case D3D12_LOGIC_OP_AND: return source & back;
        case D3D12_LOGIC_OP_NAND: return ~(source & back);
        case D3D12_LOGIC_OP_OR: return source | back;
        case D3D12_LOGIC_OP_NOR: return ~(source | back);
        case D3D12_LOGIC_OP_XOR: return source ^ back;
        case D3D12_LOGIC_OP_EQUIV: return ~(source ^ back);
        case D3D12_LOGIC_OP_AND_REVERSE: return source & ~back;
        case D3D12_LOGIC_OP_AND_INVERTED: return ~source & back;
        case D3D12_LOGIC_OP_OR_REVERSE: return source | ~back;
        default: return ~source | back;
    }
}

static void TestLogic(struct blender *b, const char *name, DXGI_FORMAT format, UINT channels, UINT limit)
{
    static const FLOAT back[4] = { 0x3c, 0x0f, 0x55, 0x99 };
    ID3D12PipelineState *pipelines[D3D12_LOGIC_OP_OR_INVERTED + 1] = {};
    struct constants constants = { {}, {}, { 0x5a, 0xc3, 0x0f, 0xaa } };
    ID3D12GraphicsCommandList *list = b->context.list;
    D3D12_BLEND_DESC blend = {};
    UINT data[WIDTH][4];
    ID3D12Resource *texture;

    if (!(texture = CreateTarget(b, name, format, 0))) return;
    Begin(b, 1);
    list->SetGraphicsRoot32BitConstants(2, sizeof(constants) / sizeof(UINT), &constants, 0);
    list->ClearRenderTargetView(TargetView(b, 0), back, 0, NULL);
    blend.RenderTarget[0].LogicOpEnable = TRUE;
    for (UINT i = 0; i < RTL_NUMBER_OF(pipelines); ++i)
    {
        blend.RenderTarget[0].LogicOp = static_cast<D3D12_LOGIC_OP>(i);
        blend.RenderTarget[0].RenderTargetWriteMask = i % 4 == 3 ? D3D12_COLOR_WRITE_ENABLE_RED : D3D12_COLOR_WRITE_ENABLE_ALL;
        if ((pipelines[i] = CreatePipeline(b, b->bits, format, 1, &blend))) DrawPixel(b, pipelines[i], i);
    }
    if (Finish(b, name, &texture, 1, 1, data))
    {
        for (UINT i = 0; i < RTL_NUMBER_OF(pipelines); ++i)
        {
            for (UINT channel = 0; channel < channels; ++channel)
            {
                const UINT kept = static_cast<UINT>(back[channel]);
                const UINT expected = i % 4 == 3 && channel ? kept
                    : Combine(static_cast<D3D12_LOGIC_OP>(i), constants.bits[channel], kept) & limit;

                ok(data[i][channel] == expected, "%s: channel %u of logic operation %u is %#x, expected %#x\n", name, channel, i,
                    data[i][channel], expected);
            }
        }
    }
    for (UINT i = 0; i < RTL_NUMBER_OF(pipelines); ++i)
        if (pipelines[i]) pipelines[i]->Release();
    texture->Release();
}

static void TestTargets(struct blender *b, BOOL independent)
{
    static const UINT8 masks[TARGETS] = { 0xf, 0x5, 0x0, 0x8 };
    static const UINT used_cases[TARGETS] = { 1, 3, RTL_NUMBER_OF(factors), RTL_NUMBER_OF(factors) + 1 };
    const struct color_case *color = &color_cases[0];
    const struct target_case *target = &targets[0];
    ID3D12GraphicsCommandList *list = b->context.list;
    ID3D12Resource *textures[TARGETS] = {};
    ID3D12PipelineState *pipeline;
    struct constants constants = {};
    D3D12_BLEND_DESC blend = {};
    FLOAT data[TARGETS][WIDTH][4];

    blend.IndependentBlendEnable = independent;
    for (UINT i = 0; i < TARGETS; ++i)
    {
        if (!(textures[i] = CreateTarget(b, target->name, target->format, i))) return;
        blend.RenderTarget[i] = BlendCase(used_cases[i]);
        blend.RenderTarget[i].BlendEnable = i != 1;
        blend.RenderTarget[i].RenderTargetWriteMask = masks[i];
    }
    if (!(pipeline = CreatePipeline(b, b->targets, target->format, TARGETS, &blend))) return;
    memcpy(constants.first, color->first, sizeof(constants.first));
    memcpy(constants.second, color->second, sizeof(constants.second));
    Begin(b, TARGETS);
    list->SetGraphicsRoot32BitConstants(2, sizeof(constants) / sizeof(UINT), &constants, 0);
    list->OMSetBlendFactor(color->factor);
    for (UINT i = 0; i < TARGETS; ++i) list->ClearRenderTargetView(TargetView(b, i), background, 0, NULL);
    DrawPixel(b, pipeline, 3);
    if (Finish(b, "targets", textures, TARGETS, 0, data))
    {
        for (UINT i = 0; i < TARGETS; ++i)
        {
            const D3D12_RENDER_TARGET_BLEND_DESC *used = &blend.RenderTarget[independent ? i : 0];
            struct color_case output = *color;
            FLOAT expected[4];

            if (i & 1) memcpy(output.first, color->second, sizeof(output.first));
            Expect(target, used, &output, expected);
            for (UINT channel = 0; channel < 4; ++channel)
            {
                const FLOAT value = !(used->RenderTargetWriteMask & 1u << channel) ? background[channel]
                    : used->BlendEnable ? expected[channel] : output.first[channel];

                ok(fabsf(data[i][3][channel] - value) <= 1.6f / 255.0f, "%s target %u: channel %u is %f, expected %f\n",
                    independent ? "independent" : "common", i, channel, data[i][3][channel], value);
                ok(fabsf(data[i][4][channel] - background[channel]) <= 1.6f / 255.0f,
                    "%s target %u: channel %u beside the draw is %f, expected %f\n", independent ? "independent" : "common", i,
                    channel, data[i][4][channel], background[channel]);
            }
        }
    }
    pipeline->Release();
    for (UINT i = 0; i < TARGETS; ++i) textures[i]->Release();
}

static void RunBlends(void *)
{
    D3D12_FEATURE_DATA_D3D12_OPTIONS options = {};
    struct blender b = {};

    if (Init(&b))
    {
        for (UINT i = 0; i < RTL_NUMBER_OF(targets); ++i)
            if (SUCCEEDED(b.context.device->GetDeviceRemovedReason())) TestTarget(&b, &targets[i]);
        TestTargets(&b, FALSE);
        TestTargets(&b, TRUE);
        b.context.device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options));
        ok(options.OutputMergerLogicOp, "logic operations are not supported\n");
        if (options.OutputMergerLogicOp)
        {
            TestLogic(&b, "R8G8B8A8_UINT", DXGI_FORMAT_R8G8B8A8_UINT, 4, 0xff);
            TestLogic(&b, "R16G16_UINT", DXGI_FORMAT_R16G16_UINT, 2, 0xffff);
            TestLogic(&b, "R32_UINT", DXGI_FORMAT_R32_UINT, 1, ~0u);
        }
    }
    if (b.readback) b.readback->Release();
    if (b.results) b.results->Release();
    for (UINT i = 0; i < RTL_NUMBER_OF(b.readers); ++i)
        if (b.readers[i]) b.readers[i]->Release();
    if (b.targets) b.targets->Release();
    if (b.bits) b.bits->Release();
    if (b.dual) b.dual->Release();
    if (b.vertex) b.vertex->Release();
    if (b.rtv_heap) b.rtv_heap->Release();
    if (b.srv_heap) b.srv_heap->Release();
    if (b.root) b.root->Release();
    if (b.context.device) d3d12_test_destroy(&b.context);
}

START_TEST(blend_rules)
{
    d3d12_test_bounded("blend", RunBlends, NULL, D3D12_TEST_BUDGET);
}
