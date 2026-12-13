/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests who receives the system values that a geometry shader writes on a Direct3D 12 pipeline
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>

#define POINTS 8u
#define DATA_SIZE 256u
#define UNTOUCHED 77u

static const char source[] =
    "struct O { float4 p : SV_Position; uint2 a : A; uint s : SV_RenderTargetArrayIndex; uint v : SV_ViewportArrayIndex; uint n : SV_PrimitiveID; };\n"
    "uint vs(uint i : SV_VertexID) : I { return i; }\n"
    "[maxvertexcount(1)] void gs(point uint i[1] : I, uint n : SV_PrimitiveID, inout PointStream<O> t)\n"
    "{ O o; o.p = float4(i[0], 2, 3, 4); o.a = i[0] * 7; o.s = i[0] + 100; o.v = i[0] + 200; o.n = n + 300; t.Append(o); }\n"
    "[maxvertexcount(3)] void gsdraw(point uint i[1] : I, uint n : SV_PrimitiveID, inout TriangleStream<O> t)\n"
    "{ O o; o.a = i[0] * 7; o.s = (i[0] * 3) % 8; o.v = (i[0] * 5) % 8; o.n = n * 11 + 300; float x = i[0] / 4.0 - 0.99;\n"
    "  o.p = float4(x, 1, 0, 1); t.Append(o); o.p = float4(x + 0.23, 1, 0, 1); t.Append(o); o.p = float4(x + 0.12, -3, 0, 1); t.Append(o); }\n"
    "uint4 ps(O i) : SV_Target { return uint4(i.a.x, i.s, i.v, i.n); }\n"
    "uint4 psid(O i) : SV_Target { return uint4(1, 2, 3, i.n); }\n";

static const struct
{
    const char *name;
    UINT factor, base;
} values[] = { { "A", 7, 0 }, { "SV_RenderTargetArrayIndex", 1, 100 }, { "SV_ViewportArrayIndex", 1, 200 }, { "SV_PrimitiveID", 1, 300 } };

struct so_test
{
    struct d3d12_test_context context;
    ID3D12RootSignature *root;
    ID3D12Resource *data, *filled, *zeros, *readback;
    ID3DBlob *vertex, *geometry;
};

static ID3D12Resource *CreateBuffer(struct so_test *t, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state)
{
    const D3D12_HEAP_PROPERTIES heap = { type };
    D3D12_RESOURCE_DESC desc = {};
    ID3D12Resource *buffer = NULL;
    HRESULT hr;

    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = DATA_SIZE;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    hr = t->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, NULL,
        __uuidof(ID3D12Resource), reinterpret_cast<void **>(&buffer));
    ok(hr == S_OK, "buffer: %#lx\n", hr);
    return buffer;
}

static BOOL Init(struct so_test *t)
{
    D3D12_ROOT_SIGNATURE_DESC desc = { 0, NULL, 0, NULL, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_STREAM_OUTPUT };
    ID3DBlob *blob = NULL;
    HRESULT hr;

    if (!d3d12_test_init(&t->context)) return FALSE;
    hr = D3DCompile(source, sizeof(source) - 1, NULL, NULL, NULL, "vs", "vs_5_0", 0, 0, &t->vertex, NULL);
    ok(hr == S_OK, "vs: %#lx\n", hr);
    hr = D3DCompile(source, sizeof(source) - 1, NULL, NULL, NULL, "gs", "gs_5_0", 0, 0, &t->geometry, NULL);
    ok(hr == S_OK, "gs: %#lx\n", hr);
    hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, NULL);
    ok(hr == S_OK, "root signature blob: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    hr = t->context.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
        __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&t->root));
    ok(hr == S_OK, "root signature: %#lx\n", hr);
    blob->Release();
    t->data = CreateBuffer(t, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_STREAM_OUT);
    t->filled = CreateBuffer(t, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_STREAM_OUT);
    t->zeros = CreateBuffer(t, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    t->readback = CreateBuffer(t, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    return t->vertex && t->geometry && t->root && t->data && t->filled && t->zeros && t->readback;
}

static void Check(struct so_test *t, UINT mask)
{
    const D3D12_STREAM_OUTPUT_BUFFER_VIEW view = { t->data->GetGPUVirtualAddress(), DATA_SIZE, t->filled->GetGPUVirtualAddress() };
    D3D12_SO_DECLARATION_ENTRY entries[ARRAYSIZE(values)];
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
    ID3D12GraphicsCommandList *list = t->context.list;
    ID3D12PipelineState *pipeline = NULL;
    UINT *mapped = NULL;
    UINT count = 0, stride;
    HRESULT hr;

    for (UINT i = 0; i < ARRAYSIZE(values); ++i)
        if (mask & (1u << i)) entries[count++] = { 0, values[i].name, 0, 0, 1, 0 };
    stride = count * sizeof(UINT);
    desc.pRootSignature = t->root;
    desc.VS = { t->vertex->GetBufferPointer(), t->vertex->GetBufferSize() };
    desc.GS = { t->geometry->GetBufferPointer(), t->geometry->GetBufferSize() };
    desc.StreamOutput = { entries, count, &stride, 1, D3D12_SO_NO_RASTERIZED_STREAM };
    desc.SampleMask = ~0u;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT;
    desc.SampleDesc.Count = 1;
    hr = t->context.device->CreateGraphicsPipelineState(&desc, __uuidof(ID3D12PipelineState), reinterpret_cast<void **>(&pipeline));
    ok(hr == S_OK, "values %#x: pipeline %#lx\n", mask, hr);
    if (FAILED(hr)) return;
    d3d12_test_transition(list, t->filled, D3D12_RESOURCE_STATE_STREAM_OUT, D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyBufferRegion(t->filled, 0, t->zeros, 0, sizeof(UINT64));
    d3d12_test_transition(list, t->filled, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_STREAM_OUT);
    list->SetGraphicsRootSignature(t->root);
    list->SetPipelineState(pipeline);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_POINTLIST);
    list->SOSetTargets(0, 1, &view);
    list->DrawInstanced(POINTS, 1, 0, 0);
    list->SOSetTargets(0, 1, NULL);
    d3d12_test_transition(list, t->data, D3D12_RESOURCE_STATE_STREAM_OUT, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyResource(t->readback, t->data);
    d3d12_test_transition(list, t->data, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_STREAM_OUT);
    if (d3d12_test_execute(&t->context, list, D3D12_TEST_WAIT))
    {
        hr = t->readback->Map(0, NULL, reinterpret_cast<void **>(&mapped));
        ok(hr == S_OK, "map: %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            const UINT *got = mapped;

            for (UINT point = 0; point < POINTS; ++point)
                for (UINT i = 0; i < ARRAYSIZE(values); ++i)
                {
                    if (!(mask & (1u << i))) continue;
                    ok(*got == point * values[i].factor + values[i].base, "values %#x, point %u: %s is %u\n", mask, point, values[i].name, *got);
                    ++got;
                }
            t->readback->Unmap(0, NULL);
        }
        hr = t->context.allocator->Reset();
        ok(hr == S_OK, "allocator reset: %#lx\n", hr);
        hr = list->Reset(t->context.allocator, NULL);
        ok(hr == S_OK, "list reset: %#lx\n", hr);
    }
    pipeline->Release();
}

/* Each point lands in its own column and in the slice that the shader chose. */
static void CheckPixels(struct so_test *t, const char *entry)
{
    const BOOL all = !strcmp(entry, "ps");
    const D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT }, readback_heap = { D3D12_HEAP_TYPE_READBACK };
    const D3D12_DESCRIPTOR_HEAP_DESC views_desc = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1 };
    const D3D12_CLEAR_VALUE clear = { DXGI_FORMAT_R32G32B32A32_UINT, { { UNTOUCHED, UNTOUCHED, UNTOUCHED, UNTOUCHED } } };
    ID3D12GraphicsCommandList *list = t->context.list;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
    D3D12_RESOURCE_DESC texture_desc = {}, buffer_desc = {};
    D3D12_VIEWPORT viewports[POINTS];
    D3D12_RECT scissors[POINTS];
    D3D12_CPU_DESCRIPTOR_HANDLE view;
    ID3D12Resource *target = NULL, *readback = NULL;
    ID3D12DescriptorHeap *views = NULL;
    ID3D12PipelineState *pipeline = NULL;
    ID3DBlob *geometry = NULL, *pixel = NULL;
    BYTE *mapped = NULL;
    HRESULT hr;

    hr = D3DCompile(source, sizeof(source) - 1, NULL, NULL, NULL, "gsdraw", "gs_5_0", 0, 0, &geometry, NULL);
    ok(hr == S_OK, "gsdraw: %#lx\n", hr);
    hr = D3DCompile(source, sizeof(source) - 1, NULL, NULL, NULL, entry, "ps_5_0", 0, 0, &pixel, NULL);
    ok(hr == S_OK, "%s: %#lx\n", entry, hr);
    texture_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texture_desc.Width = texture_desc.DepthOrArraySize = POINTS;
    texture_desc.Height = texture_desc.MipLevels = 1;
    texture_desc.Format = DXGI_FORMAT_R32G32B32A32_UINT;
    texture_desc.SampleDesc.Count = 1;
    texture_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    hr = t->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &texture_desc, D3D12_RESOURCE_STATE_RENDER_TARGET, &clear,
        __uuidof(ID3D12Resource), reinterpret_cast<void **>(&target));
    ok(hr == S_OK, "target: %#lx\n", hr);
    buffer_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    buffer_desc.Width = POINTS * 512;
    buffer_desc.Height = buffer_desc.DepthOrArraySize = buffer_desc.MipLevels = 1;
    buffer_desc.SampleDesc.Count = 1;
    buffer_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    hr = t->context.device->CreateCommittedResource(&readback_heap, D3D12_HEAP_FLAG_NONE, &buffer_desc, D3D12_RESOURCE_STATE_COPY_DEST, NULL,
        __uuidof(ID3D12Resource), reinterpret_cast<void **>(&readback));
    ok(hr == S_OK, "readback: %#lx\n", hr);
    hr = t->context.device->CreateDescriptorHeap(&views_desc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&views));
    ok(hr == S_OK, "target view heap: %#lx\n", hr);
    if (geometry && pixel)
    {
        desc.pRootSignature = t->root;
        desc.VS = { t->vertex->GetBufferPointer(), t->vertex->GetBufferSize() };
        desc.GS = { geometry->GetBufferPointer(), geometry->GetBufferSize() };
        desc.PS = { pixel->GetBufferPointer(), pixel->GetBufferSize() };
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = ~0u;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R32G32B32A32_UINT;
        desc.SampleDesc.Count = 1;
        hr = t->context.device->CreateGraphicsPipelineState(&desc, __uuidof(ID3D12PipelineState), reinterpret_cast<void **>(&pipeline));
        ok(hr == S_OK, "%s: pipeline %#lx\n", entry, hr);
    }
    if (target && readback && views && pipeline)
    {
        for (UINT i = 0; i < POINTS; ++i)
        {
            viewports[i] = { 0, 0, (FLOAT)POINTS, 1, 0, 1 };
            scissors[i] = { 0, 0, (LONG)POINTS, 1 };
        }
        view = views->GetCPUDescriptorHandleForHeapStart();
        t->context.device->CreateRenderTargetView(target, NULL, view);
        list->SetGraphicsRootSignature(t->root);
        list->SetPipelineState(pipeline);
        list->RSSetViewports(POINTS, viewports);
        list->RSSetScissorRects(POINTS, scissors);
        list->OMSetRenderTargets(1, &view, FALSE, NULL);
        list->ClearRenderTargetView(view, clear.Color, 0, NULL);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_POINTLIST);
        list->DrawInstanced(POINTS, 1, 0, 0);
        d3d12_test_transition(list, target, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        for (UINT slice = 0; slice < POINTS; ++slice)
        {
            D3D12_TEXTURE_COPY_LOCATION from = { target, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX };
            D3D12_TEXTURE_COPY_LOCATION to = { readback, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };

            from.SubresourceIndex = slice;
            to.PlacedFootprint.Offset = slice * 512;
            to.PlacedFootprint.Footprint = { DXGI_FORMAT_R32G32B32A32_UINT, POINTS, 1, 1, 256 };
            list->CopyTextureRegion(&to, 0, 0, 0, &from, NULL);
        }
        if (d3d12_test_execute(&t->context, list, D3D12_TEST_WAIT))
        {
            hr = readback->Map(0, NULL, reinterpret_cast<void **>(&mapped));
            ok(hr == S_OK, "map: %#lx\n", hr);
            for (UINT slice = 0; slice < POINTS && SUCCEEDED(hr); ++slice)
                for (UINT point = 0; point < POINTS; ++point)
                {
                    const UINT *got = (const UINT *)(mapped + slice * 512) + point * 4;
                    UINT expected[4] = { point * 7, point * 3 % 8, point * 5 % 8, point * 11 + 300 };

                    if (!all)
                    {
                        expected[0] = 1;
                        expected[1] = 2;
                        expected[2] = 3;
                    }
                    if (point * 3 % 8 != slice)
                        expected[0] = expected[1] = expected[2] = expected[3] = UNTOUCHED;
                    ok(!memcmp(got, expected, sizeof(expected)), "%s, slice %u, point %u: %u %u %u %u\n", entry, slice, point, got[0], got[1], got[2], got[3]);
                }
            if (mapped) readback->Unmap(0, NULL);
            hr = t->context.allocator->Reset();
            ok(hr == S_OK, "allocator reset: %#lx\n", hr);
            hr = list->Reset(t->context.allocator, NULL);
            ok(hr == S_OK, "list reset: %#lx\n", hr);
        }
    }
    if (pipeline) pipeline->Release();
    if (views) views->Release();
    if (readback) readback->Release();
    if (target) target->Release();
    if (pixel) pixel->Release();
    if (geometry) geometry->Release();
}

START_TEST(so_values)
{
    struct so_test t = {};

    if (Init(&t))
    {
        for (UINT mask = 1; mask < 1u << ARRAYSIZE(values); ++mask)
            Check(&t, mask);
        CheckPixels(&t, "ps");
        CheckPixels(&t, "psid");
    }
    if (t.geometry) t.geometry->Release();
    if (t.vertex) t.vertex->Release();
    if (t.readback) t.readback->Release();
    if (t.zeros) t.zeros->Release();
    if (t.filled) t.filled->Release();
    if (t.data) t.data->Release();
    if (t.root) t.root->Release();
    d3d12_test_destroy(&t.context);
}
