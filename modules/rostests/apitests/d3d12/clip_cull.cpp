/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests clip and cull distances in every arrangement on a Direct3D 12 pipeline
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>
#include "clip_cull.h"

#define ROW_PITCH (SIZE * 16u)

struct clip_test
{
    struct d3d12_test_context context;
    ID3D12RootSignature *root;
    ID3D12DescriptorHeap *heap;
    ID3D12Resource *targets[2], *readback, *vertices;
    FLOAT images[2][SIZE * SIZE][4];
};

static ID3DBlob *Compile(const char *source, const char *entry, const char *profile, const char *name)
{
    ID3DBlob *code = NULL;
    const HRESULT hr = D3DCompile(source, strlen(source), NULL, NULL, NULL, entry, profile, 0, 0, &code, NULL);

    ok(hr == S_OK, "%s: compile %s: %#lx\n", name, entry, hr);
    return code;
}

static D3D12_SHADER_BYTECODE Code(ID3DBlob *blob)
{
    return { blob ? blob->GetBufferPointer() : NULL, blob ? blob->GetBufferSize() : 0 };
}

static D3D12_CPU_DESCRIPTOR_HANDLE View(struct clip_test *t, UINT index)
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle = t->heap->GetCPUDescriptorHandleForHeapStart();

    handle.ptr += index * t->context.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    return handle;
}

static ID3D12Resource *CreateBuffer(struct clip_test *t, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state, UINT64 size)
{
    const D3D12_HEAP_PROPERTIES heap = { type };
    D3D12_RESOURCE_DESC desc = {};
    ID3D12Resource *buffer = NULL;
    HRESULT hr;

    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = size;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    hr = t->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, NULL,
        __uuidof(ID3D12Resource), reinterpret_cast<void **>(&buffer));
    ok(hr == S_OK, "buffer: %#lx\n", hr);
    return buffer;
}

static BOOL Init(struct clip_test *t)
{
    const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 2 };
    const D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    const D3D12_CLEAR_VALUE clear = { DXGI_FORMAT_R32G32B32A32_FLOAT, { { UNTOUCHED, UNTOUCHED, UNTOUCHED, UNTOUCHED } } };
    D3D12_ROOT_SIGNATURE_DESC root_desc = { 0, NULL, 0, NULL, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT };
    D3D12_RESOURCE_DESC desc = {};
    ID3DBlob *blob = NULL;
    void *mapped = NULL;
    HRESULT hr;

    if (!d3d12_test_init(&t->context)) return FALSE;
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
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = desc.Height = SIZE;
    desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    for (UINT i = 0; i < 2; ++i)
    {
        hr = t->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_RENDER_TARGET, &clear,
            __uuidof(ID3D12Resource), reinterpret_cast<void **>(&t->targets[i]));
        ok(hr == S_OK, "target: %#lx\n", hr);
        if (FAILED(hr)) return FALSE;
        t->context.device->CreateRenderTargetView(t->targets[i], NULL, View(t, i));
    }
    t->readback = CreateBuffer(t, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, 2 * SIZE * ROW_PITCH);
    t->vertices = CreateBuffer(t, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, sizeof(Corners));
    if (!t->readback || !t->vertices) return FALSE;
    hr = t->vertices->Map(0, NULL, &mapped);
    ok(hr == S_OK, "map vertices: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    memcpy(mapped, Corners, sizeof(Corners));
    t->vertices->Unmap(0, NULL);
    return TRUE;
}

static ID3D12PipelineState *CreatePipeline(struct clip_test *t, UINT layout, PATH path, USE use, const char *name)
{
    static const D3D12_INPUT_ELEMENT_DESC elements[] =
    {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "A", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "B", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };
    static char source[8192];
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
    ID3D12PipelineState *pipeline = NULL;
    ID3DBlob *blobs[5] = {};
    HRESULT hr;

    MakeSource(layout, use, source);
    blobs[0] = Compile(source, path == PathVertex ? "vs" : "through", "vs_5_0", name);
    blobs[1] = Compile(source, "ps", "ps_5_0", name);
    if (path == PathGeometry) blobs[2] = Compile(source, "gs", "gs_5_0", name);
    if (path == PathDomain)
    {
        blobs[3] = Compile(source, "hs", "hs_5_0", name);
        blobs[4] = Compile(source, "ds", "ds_5_0", name);
    }
    desc.pRootSignature = t->root;
    desc.VS = Code(blobs[0]);
    desc.PS = Code(blobs[1]);
    desc.GS = Code(blobs[2]);
    desc.HS = Code(blobs[3]);
    desc.DS = Code(blobs[4]);
    desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    desc.SampleMask = ~0u;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.RasterizerState.DepthClipEnable = TRUE;
    desc.InputLayout = { elements, ARRAYSIZE(elements) };
    desc.PrimitiveTopologyType = path == PathDomain ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH : D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.NumRenderTargets = 2;
    desc.RTVFormats[0] = desc.RTVFormats[1] = DXGI_FORMAT_R32G32B32A32_FLOAT;
    desc.SampleDesc.Count = 1;
    hr = t->context.device->CreateGraphicsPipelineState(&desc, __uuidof(ID3D12PipelineState), reinterpret_cast<void **>(&pipeline));
    ok(hr == S_OK, "%s: pipeline %#lx\n", name, hr);
    for (UINT i = 0; i < ARRAYSIZE(blobs); ++i)
        if (blobs[i]) blobs[i]->Release();
    return pipeline;
}

static BOOL Draw(struct clip_test *t, UINT layout, PATH path, USE use, const char *name)
{
    const D3D12_VIEWPORT viewport = { 0, 0, SIZE, SIZE, 0, 1 };
    const D3D12_RECT scissor = { 0, 0, SIZE, SIZE };
    const D3D12_VERTEX_BUFFER_VIEW view = { t->vertices->GetGPUVirtualAddress(), sizeof(Corners), sizeof(CORNER) };
    const D3D12_CPU_DESCRIPTOR_HANDLE first = View(t, 0);
    const FLOAT untouched[4] = { UNTOUCHED, UNTOUCHED, UNTOUCHED, UNTOUCHED };
    ID3D12GraphicsCommandList *list = t->context.list;
    ID3D12PipelineState *pipeline = CreatePipeline(t, layout, path, use, name);
    void *mapped = NULL;
    BOOL done = FALSE;
    HRESULT hr;

    if (!pipeline) return FALSE;
    list->SetGraphicsRootSignature(t->root);
    list->SetPipelineState(pipeline);
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);
    list->OMSetRenderTargets(2, &first, TRUE, NULL);
    list->ClearRenderTargetView(View(t, 0), untouched, 0, NULL);
    list->ClearRenderTargetView(View(t, 1), untouched, 0, NULL);
    list->IASetPrimitiveTopology(path == PathDomain ? D3D_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST : D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->IASetVertexBuffers(0, 1, &view);
    list->DrawInstanced(SHAPES * 3, 1, 0, 0);
    for (UINT i = 0; i < 2; ++i)
    {
        const D3D12_TEXTURE_COPY_LOCATION from = { t->targets[i], D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX };
        D3D12_TEXTURE_COPY_LOCATION to = { t->readback, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };

        to.PlacedFootprint.Offset = i * SIZE * ROW_PITCH;
        to.PlacedFootprint.Footprint = { DXGI_FORMAT_R32G32B32A32_FLOAT, SIZE, SIZE, 1, ROW_PITCH };
        d3d12_test_transition(list, t->targets[i], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyTextureRegion(&to, 0, 0, 0, &from, NULL);
        d3d12_test_transition(list, t->targets[i], D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
    if (d3d12_test_execute(&t->context, list, D3D12_TEST_WAIT))
    {
        hr = t->readback->Map(0, NULL, &mapped);
        ok(hr == S_OK, "%s: map: %#lx\n", name, hr);
        if (SUCCEEDED(hr))
        {
            memcpy(t->images, mapped, sizeof(t->images));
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

START_TEST(clip_cull)
{
    static struct clip_test t;
    const FLOAT (*const images[2])[4] = { t.images[0], t.images[1] };

    MakeTriangles();
    if (Init(&t) && Draw(&t, ARRAYSIZE(Layouts), PathVertex, UseNone, "uncut"))
    {
        memcpy(Whole, t.images[0], sizeof(Whole));
        for (UINT layout = 0; layout < ARRAYSIZE(Layouts); ++layout)
            for (UINT path = 0; path < PathCount; ++path)
                for (UINT use = 0; use < UseCount; ++use)
                {
                    char name[128];

                    sprintf(name, "clip %u+%u, cull %u+%u, written by the %s shader, pixel shader reads %s", Layouts[layout].Clips0, Layouts[layout].Clips1,
                            Layouts[layout].Culls0, Layouts[layout].Culls1, PathNames[path], UseNames[use]);
                    if (Draw(&t, layout, (PATH)path, (USE)use, name))
                        CheckTriangles(images, layout, (USE)use, name);
                }
    }
    if (t.vertices) t.vertices->Release();
    if (t.readback) t.readback->Release();
    for (UINT i = 0; i < 2; ++i)
        if (t.targets[i]) t.targets[i]->Release();
    if (t.heap) t.heap->Release();
    if (t.root) t.root->Release();
    d3d12_test_destroy(&t.context);
}
