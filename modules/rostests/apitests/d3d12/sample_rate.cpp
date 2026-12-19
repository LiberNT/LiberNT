/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for pixel shaders that run once for each sample
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>
#include <math.h>

#define SIZE 16u
#define ROW_PITCH 256u

/* With the standard pattern of four samples the averages are 1.5 and 3.5 for the index and its square, and
 * (2 * 2 + 6 * 6) / 2 / 256 for the square of either offset from the centre. */
#define OFFSET_SQUARE 0.078125f

static const struct sample_case
{
    const char *name, *entry;
    float single[4], several[4];
} cases[] =
{
    { "index", "ps_index", { 0, 0, 0, 1 }, { 1.5f, 3.5f, 0, 1 } },
    { "attribute", "ps_attribute", { 0, 0, 0, 1 }, { OFFSET_SQUARE, OFFSET_SQUARE, 0, 1 } },
    { "position", "ps_position", { 0, 0, 0, 1 }, { OFFSET_SQUARE, OFFSET_SQUARE, 0, 1 } },
    { "pixel", "ps_pixel", { 0, 0, 0, 1 }, { 0, 0, 0, 1 } },
    { "coverage", "ps_coverage", { 1, 0, 0, 1 }, { 15, 1.5f, 0, 1 } },
    { "count", "ps_count", { 1, 0, 0, 1 }, { 4, 0, 0, 1 } },
    { "discard", "ps_discard", { 1, 1, 1, 1 }, { 0.75f, 0.75f, 0.75f, 0.75f } },
};

static const char source[] =
    "float4 vs(uint i : SV_VertexID, out float2 t : T) : SV_Position\n"
    "{ float2 c = float2(i & 1, i >> 1) * 2; t = c * 16; return float4(c.x * 2 - 1, 1 - c.y * 2, 0.5, 1); }\n"
    "float4 square(float2 a, float4 p) { a -= floor(p.xy) + 0.5; return float4(a * a, 0, 1); }\n"
    "float4 ps_index(float4 p : SV_Position, float2 t : T, uint s : SV_SampleIndex) : SV_Target { return float4(s, s * s, 0, 1); }\n"
    "float4 ps_attribute(float4 p : SV_Position, sample float2 t : T) : SV_Target { return square(t, p); }\n"
    "float4 ps_position(linear noperspective sample float4 p : SV_Position) : SV_Target { return square(p.xy, p); }\n"
    "float4 ps_pixel(float4 p : SV_Position, float2 t : T) : SV_Target { return square(t, p) + square(p.xy, p) * float4(1, 1, 1, 0); }\n"
    "float4 ps_coverage(float4 p : SV_Position, float2 t : T, uint c : SV_Coverage, uint s : SV_SampleIndex) : SV_Target { return float4(c, s, 0, 1); }\n"
    "float4 ps_count(float4 p : SV_Position, float2 t : T) : SV_Target { return float4(GetRenderTargetSampleCount(), 0, 0, 1); }\n"
    "float4 ps_discard(float4 p : SV_Position, float2 t : T, uint s : SV_SampleIndex) : SV_Target { if (s == 2) discard; return 1; }\n";

struct sample_test
{
    struct d3d12_test_context context;
    ID3D12RootSignature *root;
    ID3D12DescriptorHeap *heap;
    ID3D12Resource *target[2], *resolved, *readback;
    ID3DBlob *vertex;
};

static ID3DBlob *Compile(const char *entry, const char *profile)
{
    ID3DBlob *code = NULL;
    const HRESULT hr = D3DCompile(source, sizeof(source) - 1, NULL, NULL, NULL, entry, profile, 0, 0, &code, NULL);

    ok(hr == S_OK, "%s: %#lx\n", entry, hr);
    return code;
}

static ID3D12Resource *CreateTexture(struct sample_test *t, UINT samples, D3D12_RESOURCE_STATES state)
{
    const D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    const D3D12_CLEAR_VALUE clear = { DXGI_FORMAT_R32G32B32A32_FLOAT };
    D3D12_RESOURCE_DESC desc = {};
    ID3D12Resource *texture = NULL;
    HRESULT hr;

    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = desc.Height = SIZE;
    desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    desc.SampleDesc.Count = samples;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    hr = t->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, &clear,
        __uuidof(ID3D12Resource), reinterpret_cast<void **>(&texture));
    ok(hr == S_OK, "texture of %u samples: %#lx\n", samples, hr);
    return texture;
}

static D3D12_CPU_DESCRIPTOR_HANDLE View(struct sample_test *t, UINT index)
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle = t->heap->GetCPUDescriptorHandleForHeapStart();

    handle.ptr += index * t->context.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    return handle;
}

static BOOL Init(struct sample_test *t)
{
    const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 2 };
    const D3D12_HEAP_PROPERTIES readback = { D3D12_HEAP_TYPE_READBACK };
    D3D12_ROOT_SIGNATURE_DESC root_desc = {};
    D3D12_RESOURCE_DESC buffer = {};
    ID3DBlob *blob = NULL;
    HRESULT hr;

    if (!d3d12_test_init(&t->context)) return FALSE;
    t->vertex = Compile("vs", "vs_5_0");
    if (!t->vertex) return FALSE;
    hr = D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, NULL);
    ok(hr == S_OK, "root signature blob: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    hr = t->context.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
        __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&t->root));
    ok(hr == S_OK, "root signature: %#lx\n", hr);
    blob->Release();
    if (FAILED(hr)) return FALSE;
    hr = t->context.device->CreateDescriptorHeap(&heap_desc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&t->heap));
    ok(hr == S_OK, "target view heap: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    buffer.Width = ROW_PITCH * SIZE;
    buffer.Height = buffer.DepthOrArraySize = buffer.MipLevels = 1;
    buffer.SampleDesc.Count = 1;
    buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    hr = t->context.device->CreateCommittedResource(&readback, D3D12_HEAP_FLAG_NONE, &buffer,
        D3D12_RESOURCE_STATE_COPY_DEST, NULL, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&t->readback));
    ok(hr == S_OK, "readback buffer: %#lx\n", hr);
    t->target[0] = CreateTexture(t, 1, D3D12_RESOURCE_STATE_RENDER_TARGET);
    t->target[1] = CreateTexture(t, 4, D3D12_RESOURCE_STATE_RENDER_TARGET);
    t->resolved = CreateTexture(t, 1, D3D12_RESOURCE_STATE_RESOLVE_DEST);
    if (!t->readback || !t->target[0] || !t->target[1] || !t->resolved) return FALSE;
    for (UINT i = 0; i < 2; ++i) t->context.device->CreateRenderTargetView(t->target[i], NULL, View(t, i));
    return TRUE;
}

static ID3D12PipelineState *CreatePipeline(struct sample_test *t, const struct sample_case *c, UINT samples)
{
    ID3DBlob *pixel = Compile(c->entry, "ps_5_0");
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
    ID3D12PipelineState *pipeline = NULL;
    HRESULT hr;

    if (!pixel) return NULL;
    desc.pRootSignature = t->root;
    desc.VS.pShaderBytecode = t->vertex->GetBufferPointer();
    desc.VS.BytecodeLength = t->vertex->GetBufferSize();
    desc.PS.pShaderBytecode = pixel->GetBufferPointer();
    desc.PS.BytecodeLength = pixel->GetBufferSize();
    desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    desc.SampleMask = ~0u;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.RasterizerState.DepthClipEnable = TRUE;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = DXGI_FORMAT_R32G32B32A32_FLOAT;
    desc.SampleDesc.Count = samples;
    hr = t->context.device->CreateGraphicsPipelineState(&desc, __uuidof(ID3D12PipelineState), reinterpret_cast<void **>(&pipeline));
    ok(hr == S_OK, "%s, %u samples: pipeline %#lx\n", c->name, samples, hr);
    pixel->Release();
    return pipeline;
}

/* The target's pixels; those of several samples are resolved to their average. */
static BOOL Draw(struct sample_test *t, const struct sample_case *c, UINT samples, float pixels[SIZE][SIZE][4])
{
    const UINT index = samples > 1;
    const D3D12_VIEWPORT viewport = { 0, 0, SIZE, SIZE, 0, 1 };
    const D3D12_RECT scissor = { 0, 0, SIZE, SIZE };
    const D3D12_CPU_DESCRIPTOR_HANDLE view = View(t, index);
    const D3D12_RESOURCE_STATES used = samples > 1 ? D3D12_RESOURCE_STATE_RESOLVE_SOURCE : D3D12_RESOURCE_STATE_COPY_SOURCE;
    const FLOAT black[4] = {};
    D3D12_TEXTURE_COPY_LOCATION from = { samples > 1 ? t->resolved : t->target[index], D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX };
    D3D12_TEXTURE_COPY_LOCATION to = { t->readback, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };
    ID3D12GraphicsCommandList *list = t->context.list;
    ID3D12PipelineState *pipeline = CreatePipeline(t, c, samples);
    BYTE *mapped = NULL;
    BOOL done = FALSE;
    HRESULT hr;

    if (!pipeline) return FALSE;
    to.PlacedFootprint.Footprint = { DXGI_FORMAT_R32G32B32A32_FLOAT, SIZE, SIZE, 1, ROW_PITCH };
    list->SetGraphicsRootSignature(t->root);
    list->SetPipelineState(pipeline);
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);
    list->ClearRenderTargetView(view, black, 0, NULL);
    list->OMSetRenderTargets(1, &view, FALSE, NULL);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->DrawInstanced(3, 1, 0, 0);
    d3d12_test_transition(list, t->target[index], D3D12_RESOURCE_STATE_RENDER_TARGET, used);
    if (samples > 1)
    {
        list->ResolveSubresource(t->resolved, 0, t->target[index], 0, DXGI_FORMAT_R32G32B32A32_FLOAT);
        d3d12_test_transition(list, t->resolved, D3D12_RESOURCE_STATE_RESOLVE_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
    }
    list->CopyTextureRegion(&to, 0, 0, 0, &from, NULL);
    if (samples > 1) d3d12_test_transition(list, t->resolved, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RESOLVE_DEST);
    d3d12_test_transition(list, t->target[index], used, D3D12_RESOURCE_STATE_RENDER_TARGET);
    if (d3d12_test_execute(&t->context, list, D3D12_TEST_WAIT))
    {
        hr = t->readback->Map(0, NULL, reinterpret_cast<void **>(&mapped));
        ok(hr == S_OK, "map: %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            memcpy(pixels, mapped, SIZE * ROW_PITCH);
            t->readback->Unmap(0, NULL);
            done = TRUE;
        }
        hr = t->context.allocator->Reset();
        ok(hr == S_OK, "allocator reset: %#lx\n", hr);
        hr = list->Reset(t->context.allocator, NULL);
        ok(hr == S_OK, "list reset: %#lx\n", hr);
    }
    pipeline->Release();
    return done;
}

START_TEST(sample_rate)
{
    static float pixels[SIZE][SIZE][4];
    struct sample_test t = {};

    if (Init(&t))
    {
        for (UINT i = 0; i < RTL_NUMBER_OF(cases); ++i)
            for (UINT samples = 1; samples <= 4; samples += 3)
            {
                const float *expected = samples == 1 ? cases[i].single : cases[i].several;
                UINT wrong = 0;

                if (!Draw(&t, &cases[i], samples, pixels)) continue;
                for (UINT y = 0; y < SIZE; ++y)
                    for (UINT x = 0; x < SIZE; ++x)
                    {
                        BOOL good = TRUE;

                        /* An adapter may split the triangle where it leaves the target. */
                        if (!strcmp(cases[i].name, "coverage") && (x == y || x + y == SIZE - 1)) continue;
                        for (UINT j = 0; j < 4; ++j) good = good && fabs(pixels[y][x][j] - expected[j]) < 1e-4;
                        if (!good && ++wrong <= 2)
                            trace("%s, %u samples: pixel %u,%u is %g,%g,%g,%g\n", cases[i].name, samples, x, y, pixels[y][x][0],
                                pixels[y][x][1], pixels[y][x][2], pixels[y][x][3]);
                    }
                ok(!wrong, "%s, %u samples: %u pixels are wrong\n", cases[i].name, samples, wrong);
            }
    }
    for (UINT i = 0; i < 2; ++i) if (t.target[i]) t.target[i]->Release();
    if (t.resolved) t.resolved->Release();
    if (t.readback) t.readback->Release();
    if (t.heap) t.heap->Release();
    if (t.root) t.root->Release();
    if (t.vertex) t.vertex->Release();
    if (t.context.device) d3d12_test_destroy(&t.context);
}
