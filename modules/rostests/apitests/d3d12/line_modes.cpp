/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the kinds of lines a pipeline state selects, on one and several samples
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>
#include <math.h>

#define SIZE 64u
#define ROW_PITCH 256u
#define LINES 4u

enum line_mode { ALIASED, QUAD, SMOOTH, MODES };

static const char *const mode_names[MODES] = { "aliased", "multisample", "antialiased" };

/* In pixels, one line in each quarter of the target. */
static const float lines[LINES][4] =
    { { 4.25f, 6.5f, 26.75f, 15.125f }, { 40.5f, 27.0f, 47.25f, 5.75f }, { 5.0f, 47.75f, 27.0f, 47.75f }, { 41.125f, 37.25f, 59.5f, 58.0f } };

static const char source[] =
    "cbuffer C : register(b0) { float4 l[4]; };\n"
    "float4 vs(uint i : SV_VertexID) : SV_Position\n"
    "{ float2 p = i & 1 ? l[i / 2].zw : l[i / 2].xy; return float4(p.x / 32 - 1, 1 - p.y / 32, 0.5, 1); }\n"
    "float4 ps() : SV_Target { return 1; }\n";

struct line_test
{
    struct d3d12_test_context context;
    ID3D12RootSignature *root;
    ID3D12DescriptorHeap *heap;
    ID3D12Resource *target[2], *resolved, *readback;
    ID3DBlob *vertex, *pixel;
};

static ID3DBlob *Compile(const char *entry, const char *profile)
{
    ID3DBlob *code = NULL;
    const HRESULT hr = D3DCompile(source, sizeof(source) - 1, NULL, NULL, NULL, entry, profile, 0, 0, &code, NULL);

    ok(hr == S_OK, "%s: %#lx\n", entry, hr);
    return code;
}

static ID3D12Resource *CreateTexture(struct line_test *t, UINT samples, D3D12_RESOURCE_STATES state)
{
    const D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    const D3D12_CLEAR_VALUE clear = { DXGI_FORMAT_R8G8B8A8_UNORM };
    D3D12_RESOURCE_DESC desc = {};
    ID3D12Resource *texture = NULL;
    HRESULT hr;

    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = desc.Height = SIZE;
    desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = samples;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    hr = t->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, &clear,
        __uuidof(ID3D12Resource), reinterpret_cast<void **>(&texture));
    ok(hr == S_OK, "texture of %u samples: %#lx\n", samples, hr);
    return texture;
}

static D3D12_CPU_DESCRIPTOR_HANDLE View(struct line_test *t, UINT index)
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle = t->heap->GetCPUDescriptorHandleForHeapStart();

    handle.ptr += index * t->context.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    return handle;
}

static BOOL Init(struct line_test *t)
{
    const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 2 };
    const D3D12_HEAP_PROPERTIES readback = { D3D12_HEAP_TYPE_READBACK };
    D3D12_ROOT_PARAMETER parameter = {};
    D3D12_ROOT_SIGNATURE_DESC root_desc = { 1, &parameter };
    D3D12_RESOURCE_DESC buffer = {};
    ID3DBlob *blob = NULL;
    HRESULT hr;

    if (!d3d12_test_init(&t->context)) return FALSE;
    t->vertex = Compile("vs", "vs_5_0");
    t->pixel = Compile("ps", "ps_5_0");
    if (!t->vertex || !t->pixel) return FALSE;
    parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameter.Constants.Num32BitValues = 4 * LINES;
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

static ID3D12PipelineState *CreatePipeline(struct line_test *t, UINT mode, UINT samples)
{
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
    ID3D12PipelineState *pipeline = NULL;
    HRESULT hr;

    desc.pRootSignature = t->root;
    desc.VS.pShaderBytecode = t->vertex->GetBufferPointer();
    desc.VS.BytecodeLength = t->vertex->GetBufferSize();
    desc.PS.pShaderBytecode = t->pixel->GetBufferPointer();
    desc.PS.BytecodeLength = t->pixel->GetBufferSize();
    desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    desc.SampleMask = ~0u;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.RasterizerState.DepthClipEnable = TRUE;
    desc.RasterizerState.MultisampleEnable = mode == QUAD;
    desc.RasterizerState.AntialiasedLineEnable = mode == SMOOTH;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = samples;
    hr = t->context.device->CreateGraphicsPipelineState(&desc, __uuidof(ID3D12PipelineState), reinterpret_cast<void **>(&pipeline));
    ok(hr == S_OK, "%s, %u samples: pipeline %#lx\n", mode_names[mode], samples, hr);
    return pipeline;
}

/* The target's pixels; those of several samples are resolved to their average. */
static BOOL Draw(struct line_test *t, UINT mode, UINT samples, BYTE pixels[SIZE][SIZE][4])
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
    ID3D12PipelineState *pipeline = CreatePipeline(t, mode, samples);
    BYTE *mapped = NULL;
    BOOL done = FALSE;
    HRESULT hr;

    if (!pipeline) return FALSE;
    to.PlacedFootprint.Footprint = { DXGI_FORMAT_R8G8B8A8_UNORM, SIZE, SIZE, 1, ROW_PITCH };
    list->SetGraphicsRootSignature(t->root);
    list->SetPipelineState(pipeline);
    list->SetGraphicsRoot32BitConstants(0, 4 * LINES, lines, 0);
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);
    list->ClearRenderTargetView(view, black, 0, NULL);
    list->OMSetRenderTargets(1, &view, FALSE, NULL);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_LINELIST);
    list->DrawInstanced(2 * LINES, 1, 0, 0);
    d3d12_test_transition(list, t->target[index], D3D12_RESOURCE_STATE_RENDER_TARGET, used);
    if (samples > 1)
    {
        list->ResolveSubresource(t->resolved, 0, t->target[index], 0, DXGI_FORMAT_R8G8B8A8_UNORM);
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

/* How many of a pixel's samples lie in a rectangle 1.4 pixels wide around the line; none is close to an edge. */
static UINT CoveredSamples(UINT x, UINT y, UINT samples, BOOL *open)
{
    static const int pattern[4][2] = { { -2, -6 }, { 6, -2 }, { -6, 2 }, { 2, 6 } };
    const float *line = lines[y / (SIZE / 2) * 2 + x / (SIZE / 2)];
    const double dx = line[2] - line[0], dy = line[3] - line[1], length = sqrt(dx * dx + dy * dy);
    UINT covered = 0;

    *open = FALSE;
    for (UINT i = 0; i < samples; ++i)
    {
        const double px = x + 0.5 + (samples > 1 ? pattern[i][0] / 16.0 : 0) - line[0];
        const double py = y + 0.5 + (samples > 1 ? pattern[i][1] / 16.0 : 0) - line[1];
        const double along = (px * dx + py * dy) / length, aside = fabs(px * dy - py * dx) / length;
        const double inside = min(min(along, length - along), 0.7 - aside);

        if (fabs(inside) < 2.0 / 256) *open = TRUE;
        covered += inside > 0;
    }
    return covered;
}

static void CheckQuads(BYTE pixels[SIZE][SIZE][4], UINT samples)
{
    UINT wrong = 0;

    for (UINT y = 0; y < SIZE; ++y)
        for (UINT x = 0; x < SIZE; ++x)
        {
            BOOL open;
            const int expected = CoveredSamples(x, y, samples, &open) * 255 / samples;

            if (!open && abs(pixels[y][x][0] - expected) > 1 && ++wrong <= 4)
                trace("%u samples: pixel %u,%u is %u instead of %d\n", samples, x, y, pixels[y][x][0], expected);
        }
    ok(!wrong, "multisample lines, %u samples: %u pixels are wrong\n", samples, wrong);
}

START_TEST(line_modes)
{
    static BYTE single[SIZE][SIZE][4], several[SIZE][SIZE][4];
    struct line_test t = {};

    if (Init(&t))
    {
        for (UINT mode = 0; mode < MODES; ++mode)
        {
            UINT wrong = 0, partial = 0, lit = 0;

            if (!Draw(&t, mode, 1, single) || !Draw(&t, mode, 4, several)) break;
            if (mode == QUAD)
            {
                CheckQuads(single, 1);
                CheckQuads(several, 4);
                continue;
            }
            for (UINT y = 0; y < SIZE; ++y)
                for (UINT x = 0; x < SIZE; ++x)
                {
                    lit += single[y][x][0] != 0;
                    partial += single[y][x][3] && single[y][x][3] != 255;
                    for (UINT c = 0; c < 4; ++c) wrong += abs(single[y][x][c] - several[y][x][c]) > 1;
                }
            ok(lit > 0, "%s: no pixel is lit\n", mode_names[mode]);
            ok(!partial == (mode == ALIASED), "%s: %u pixels have a partial alpha\n", mode_names[mode], partial);
            ok(!wrong, "%s: %u values differ between one and four samples\n", mode_names[mode], wrong);
        }
    }
    for (UINT i = 0; i < 2; ++i) if (t.target[i]) t.target[i]->Release();
    if (t.resolved) t.resolved->Release();
    if (t.readback) t.readback->Release();
    if (t.heap) t.heap->Release();
    if (t.root) t.root->Release();
    if (t.vertex) t.vertex->Release();
    if (t.pixel) t.pixel->Release();
    if (t.context.device) d3d12_test_destroy(&t.context);
}
