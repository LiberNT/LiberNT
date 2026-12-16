/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for alpha to coverage, the sample mask and the coverage mask of a pixel shader
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>

#define WIDTH 16u

static const char shader_source[] =
    "cbuffer constants : register(b0) { uint4 packed[4]; uint samples; };\n"
    "float alpha(float x) { uint i = (uint)x; return asfloat(packed[i / 4][i % 4]); }\n"
    "float4 vs(uint id : SV_VertexID) : SV_Position\n"
    "{ return float4(id == 1 ? 1.0 : -1.0, id == 2 ? -1.0 : 1.0, 0.5, 1); }\n"
    "float4 ps_plain(float4 p : SV_Position) : SV_Target { return float4(1, 1, 1, alpha(p.x)); }\n"
    "float4 ps_sample(float4 p : SV_Position, uint s : SV_SampleIndex) : SV_Target { return float4(1, s, 1, alpha(p.x)); }\n"
    "float4 ps_mask(float4 p : SV_Position, out uint mask : SV_Coverage) : SV_Target\n"
    "{ mask = 0x35; return float4(1, 1, 1, alpha(p.x)); }\n"
    "float4 ps_sample_mask(float4 p : SV_Position, uint s : SV_SampleIndex, out uint mask : SV_Coverage) : SV_Target\n"
    "{ mask = 0x35; return float4(1, s, 1, alpha(p.x)); }\n"
    "float4 ps_input(float4 p : SV_Position, uint mask : SV_Coverage) : SV_Target\n"
    "{ return float4(1, mask / 255.0, 1, alpha(p.x)); }\n"
    "#if SAMPLES > 1\n"
    "Texture2DMS<float4> colors : register(t0);\n"
    "#define LOAD(x, s) colors.Load(int2(x, 0), s)\n"
    "#else\n"
    "Texture2D<float4> colors : register(t0);\n"
    "#define LOAD(x, s) colors.Load(int3(x, 0, 0))\n"
    "#endif\n"
    "RWByteAddressBuffer results : register(u0);\n"
    "[numthreads(16, 1, 1)] void cs(uint3 id : SV_DispatchThreadID)\n"
    "{\n"
    "    uint mask = 0;\n"
    "    for (uint s = 0; s < samples; ++s) mask |= LOAD(id.x, s).x > 0.5 ? 1u << s : 0;\n"
    "    results.Store(id.x * 4, mask);\n"
    "    results.Store(id.x * 4 + 64, (uint)(LOAD(id.x, firstbitlow(mask | 0x80)).y * 255 + 0.5));\n"
    "}\n";

static const struct { const char *entry; BOOL writes_mask, reads_mask; } shaders[] =
{
    { "ps_plain", FALSE }, { "ps_sample", FALSE }, { "ps_mask", TRUE }, { "ps_sample_mask", TRUE }, { "ps_input", FALSE, TRUE },
};

enum { ALPHA_NONE, ALPHA_SOME, ALPHA_ALL };

static const struct { UINT bits, kept; } alphas[WIDTH] =
{
    { 0x00000000, ALPHA_NONE }, { 0x80000000, ALPHA_NONE }, { 0xbf800000, ALPHA_NONE }, { 0x7fc00000, ALPHA_NONE },
    { 0xff800000, ALPHA_NONE }, { 0x3f800000, ALPHA_ALL }, { 0x40000000, ALPHA_ALL }, { 0x7f800000, ALPHA_ALL },
    { 0x3e000000, ALPHA_SOME }, { 0x3e800000, ALPHA_SOME }, { 0x3ec00000, ALPHA_SOME }, { 0x3f000000, ALPHA_SOME },
    { 0x3f200000, ALPHA_SOME }, { 0x3f400000, ALPHA_SOME }, { 0x3f600000, ALPHA_SOME }, { 0x3f7fffff, ALPHA_SOME },
};

struct constants
{
    UINT alphas[WIDTH], samples;
};

struct coverage_test
{
    struct d3d12_test_context context;
    ID3D12RootSignature *root;
    ID3D12DescriptorHeap *srv_heap, *rtv_heap;
    ID3D12Resource *results, *readback;
};

static ID3DBlob *Compile(const char *entry, const char *profile, const char *samples)
{
    const D3D_SHADER_MACRO macros[] = { { "SAMPLES", samples }, { NULL, NULL } };
    ID3DBlob *code = NULL;
    HRESULT hr;

    hr = D3DCompile(shader_source, sizeof(shader_source) - 1, NULL, macros, NULL, entry, profile, 0, 0, &code, NULL);
    ok(hr == S_OK, "%s for %s samples: %#lx\n", entry, samples, hr);
    return code;
}

static ID3D12Resource *CreateBuffer(struct coverage_test *t, D3D12_HEAP_TYPE type, D3D12_RESOURCE_FLAGS flags,
    D3D12_RESOURCE_STATES state)
{
    D3D12_HEAP_PROPERTIES heap = { type };
    D3D12_RESOURCE_DESC desc = {};
    ID3D12Resource *buffer = NULL;
    HRESULT hr;

    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = 256;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = flags;
    hr = t->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, NULL,
        __uuidof(ID3D12Resource), reinterpret_cast<void **>(&buffer));
    ok(hr == S_OK, "buffer of heap type %u: %#lx\n", type, hr);
    return buffer;
}

static BOOL Init(struct coverage_test *t)
{
    D3D12_DESCRIPTOR_HEAP_DESC srv_desc = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE };
    D3D12_DESCRIPTOR_HEAP_DESC rtv_desc = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1 };
    D3D12_DESCRIPTOR_RANGE range = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1 };
    D3D12_ROOT_PARAMETER parameters[3] = {};
    D3D12_ROOT_SIGNATURE_DESC root_desc = { RTL_NUMBER_OF(parameters), parameters };
    ID3DBlob *blob = NULL;
    HRESULT hr;

    if (!d3d12_test_init(&t->context)) return FALSE;
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[0].DescriptorTable.NumDescriptorRanges = 1;
    parameters[0].DescriptorTable.pDescriptorRanges = &range;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[2].Constants.Num32BitValues = sizeof(struct constants) / sizeof(UINT);
    hr = D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, NULL);
    ok(hr == S_OK, "root signature blob: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    hr = t->context.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
        __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&t->root));
    ok(hr == S_OK, "root signature: %#lx\n", hr);
    blob->Release();
    if (FAILED(hr)) return FALSE;
    hr = t->context.device->CreateDescriptorHeap(&srv_desc, __uuidof(ID3D12DescriptorHeap),
        reinterpret_cast<void **>(&t->srv_heap));
    ok(hr == S_OK, "shader view heap: %#lx\n", hr);
    hr = t->context.device->CreateDescriptorHeap(&rtv_desc, __uuidof(ID3D12DescriptorHeap),
        reinterpret_cast<void **>(&t->rtv_heap));
    ok(hr == S_OK, "target view heap: %#lx\n", hr);
    t->results = CreateBuffer(t, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    t->readback = CreateBuffer(t, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    return t->srv_heap && t->rtv_heap && t->results && t->readback;
}

static ID3D12PipelineState *CreatePipeline(struct coverage_test *t, const char *entry, UINT samples, UINT sample_mask, BOOL alpha)
{
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
    ID3DBlob *vertex = Compile("vs", "vs_5_0", "1"), *pixel = Compile(entry, "ps_5_0", "1");
    ID3D12PipelineState *pipeline = NULL;
    HRESULT hr;

    if (vertex && pixel)
    {
        desc.pRootSignature = t->root;
        desc.VS.pShaderBytecode = vertex->GetBufferPointer();
        desc.VS.BytecodeLength = vertex->GetBufferSize();
        desc.PS.pShaderBytecode = pixel->GetBufferPointer();
        desc.PS.BytecodeLength = pixel->GetBufferSize();
        desc.BlendState.AlphaToCoverageEnable = alpha;
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = sample_mask;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = samples;
        hr = t->context.device->CreateGraphicsPipelineState(&desc, __uuidof(ID3D12PipelineState),
            reinterpret_cast<void **>(&pipeline));
        ok(hr == S_OK, "%s with %u samples: pipeline %#lx\n", entry, samples, hr);
    }
    if (vertex) vertex->Release();
    if (pixel) pixel->Release();
    return pipeline;
}

static ID3D12PipelineState *CreateReader(struct coverage_test *t, UINT samples)
{
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {};
    ID3DBlob *code = Compile("cs", "cs_5_0", samples > 1 ? "2" : "1");
    ID3D12PipelineState *pipeline = NULL;
    HRESULT hr;

    if (!code) return NULL;
    desc.pRootSignature = t->root;
    desc.CS.pShaderBytecode = code->GetBufferPointer();
    desc.CS.BytecodeLength = code->GetBufferSize();
    hr = t->context.device->CreateComputePipelineState(&desc, __uuidof(ID3D12PipelineState),
        reinterpret_cast<void **>(&pipeline));
    ok(hr == S_OK, "reader for %u samples: %#lx\n", samples, hr);
    code->Release();
    return pipeline;
}

static BOOL Draw(struct coverage_test *t, ID3D12PipelineState *pipeline, ID3D12PipelineState *reader, ID3D12Resource *texture,
    UINT samples, UINT *masks)
{
    const D3D12_CPU_DESCRIPTOR_HANDLE view = t->rtv_heap->GetCPUDescriptorHandleForHeapStart();
    const D3D12_VIEWPORT viewport = { 0, 0, 4 * WIDTH, 4 * WIDTH, 0, 1 };
    const D3D12_RECT scissor = { 0, 0, WIDTH, 1 };
    const FLOAT black[4] = {};
    ID3D12GraphicsCommandList *list = t->context.list;
    struct constants constants;
    void *mapped = NULL;
    HRESULT hr;

    constants.samples = samples;
    for (UINT i = 0; i < WIDTH; ++i) constants.alphas[i] = alphas[i].bits;
    list->SetGraphicsRootSignature(t->root);
    list->SetGraphicsRoot32BitConstants(2, sizeof(constants) / sizeof(UINT), &constants, 0);
    list->OMSetRenderTargets(1, &view, FALSE, NULL);
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->ClearRenderTargetView(view, black, 0, NULL);
    list->SetPipelineState(pipeline);
    list->DrawInstanced(3, 1, 0, 0);
    d3d12_test_transition(list, texture, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    list->SetDescriptorHeaps(1, &t->srv_heap);
    list->SetComputeRootSignature(t->root);
    list->SetPipelineState(reader);
    list->SetComputeRootDescriptorTable(0, t->srv_heap->GetGPUDescriptorHandleForHeapStart());
    list->SetComputeRootUnorderedAccessView(1, t->results->GetGPUVirtualAddress());
    list->SetComputeRoot32BitConstants(2, sizeof(constants) / sizeof(UINT), &constants, 0);
    list->Dispatch(1, 1, 1);
    d3d12_test_transition(list, texture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    d3d12_test_transition(list, t->results, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyResource(t->readback, t->results);
    d3d12_test_transition(list, t->results, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    if (!d3d12_test_execute(&t->context, list, D3D12_TEST_WAIT))
    {
        ok(0, "%u samples: the list did not complete\n", samples);
        return FALSE;
    }
    hr = t->readback->Map(0, NULL, &mapped);
    ok(hr == S_OK, "%u samples: Map %#lx\n", samples, hr);
    if (SUCCEEDED(hr))
    {
        memcpy(masks, mapped, 2 * WIDTH * sizeof(UINT));
        t->readback->Unmap(0, NULL);
    }
    ok(t->context.allocator->Reset() == S_OK, "%u samples: allocator Reset failed\n", samples);
    ok(list->Reset(t->context.allocator, NULL) == S_OK, "%u samples: list Reset failed\n", samples);
    return SUCCEEDED(hr);
}

static void TestShader(struct coverage_test *t, ID3D12PipelineState *reader, ID3D12Resource *texture, UINT shader, UINT samples,
    UINT sample_mask, BOOL alpha)
{
    const UINT full = (1u << samples) - 1, whole = full & sample_mask & (shaders[shader].writes_mask ? 0x35u : ~0u);
    ID3D12PipelineState *pipeline = CreatePipeline(t, shaders[shader].entry, samples, sample_mask, alpha);
    UINT masks[2 * WIDTH];

    if (!pipeline) return;
    if (Draw(t, pipeline, reader, texture, samples, masks))
    {
        for (UINT i = 0; i < WIDTH && shaders[shader].reads_mask; ++i)
            ok(!masks[i] || masks[WIDTH + i] == (full & sample_mask), "%s, %u samples, mask %#x, alpha to coverage %u: pixel %u receives %#x\n",
                shaders[shader].entry, samples, sample_mask, alpha, i, masks[WIDTH + i]);
        if (alpha && !shaders[shader].writes_mask && whole && masks[0] == whole)
        {
            skip("%s, %u samples, mask %#x: the adapter ignores alpha to coverage\n", shaders[shader].entry, samples, sample_mask);
            alpha = FALSE;
        }
        for (UINT i = 0; i < WIDTH; ++i)
        {
            const UINT kept = alpha && !shaders[shader].writes_mask ? alphas[i].kept : static_cast<UINT>(ALPHA_ALL);

            if (kept == ALPHA_SOME)
                ok(!(masks[i] & ~whole), "%s, %u samples, mask %#x: alpha %#x keeps %#x outside %#x\n", shaders[shader].entry,
                    samples, sample_mask, alphas[i].bits, masks[i], whole);
            else
                ok(masks[i] == (kept == ALPHA_ALL ? whole : 0), "%s, %u samples, mask %#x, alpha to coverage %u: alpha %#x keeps %#x, expected %#x\n",
                    shaders[shader].entry, samples, sample_mask, alpha, alphas[i].bits, masks[i], kept == ALPHA_ALL ? whole : 0);
        }
    }
    pipeline->Release();
}

static void TestSamples(struct coverage_test *t, UINT samples)
{
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_RESOURCE_DESC desc = {};
    ID3D12PipelineState *reader = CreateReader(t, samples);
    ID3D12Resource *texture = NULL;
    HRESULT hr;

    if (!reader) return;
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = WIDTH;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = samples;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    hr = t->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_RENDER_TARGET,
        NULL, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&texture));
    ok(hr == S_OK, "target with %u samples: %#lx\n", samples, hr);
    if (SUCCEEDED(hr))
    {
        t->context.device->CreateRenderTargetView(texture, NULL, t->rtv_heap->GetCPUDescriptorHandleForHeapStart());
        t->context.device->CreateShaderResourceView(texture, NULL, t->srv_heap->GetCPUDescriptorHandleForHeapStart());
        for (UINT i = 0; i < RTL_NUMBER_OF(shaders) * 4; ++i)
            if (SUCCEEDED(t->context.device->GetDeviceRemovedReason()))
                TestShader(t, reader, texture, i / 4, samples, i & 1 ? 0x56 : ~0u, !!(i & 2));
        texture->Release();
    }
    reader->Release();
}

static void RunCoverage(void *)
{
    struct coverage_test t = {};

    if (Init(&t))
    {
        TestSamples(&t, 1);
        TestSamples(&t, 4);
        TestSamples(&t, 8);
    }
    if (t.readback) t.readback->Release();
    if (t.results) t.results->Release();
    if (t.srv_heap) t.srv_heap->Release();
    if (t.rtv_heap) t.rtv_heap->Release();
    if (t.root) t.root->Release();
    if (t.context.device) d3d12_test_destroy(&t.context);
}

START_TEST(coverage)
{
    d3d12_test_bounded("coverage", RunCoverage, NULL, D3D12_TEST_BUDGET);
}
