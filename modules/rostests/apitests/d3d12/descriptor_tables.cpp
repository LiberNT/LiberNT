/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for descriptor tables larger than the shader register counts of resource binding tier 1
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include "descriptor_tables.h"

#define IMAGES 200u
#define SAMPLERS 40u
#define BUFFERS 100u
#define NULL_IMAGE 42u
#define SKIPPED 150u
#define VALUES 11u
#define STRIDE 12u
#define NUMBERS 2u
#define TARGET 16u
#define ROW_PITCH 256u
#define IMAGE_STRIDE 512u
#define RESULT_SIZE (IMAGES * STRIDE * 4u)
#define BUFFER_OFFSET (IMAGES * IMAGE_STRIDE)
#define NUMBER_OFFSET (BUFFER_OFFSET + BUFFERS * 256u)
#define MIP_OFFSET (NUMBER_OFFSET + NUMBERS * IMAGE_STRIDE)
#define UPLOAD_SIZE (MIP_OFFSET + LEVELS * IMAGE_STRIDE)
#define FIXED_BORDER 1.0f
#define SINGLES 130u
#define LEVELS 3u
#define LATE_SAMPLERS 24u
#define MORE_VALUES (SINGLES + 2u + LEVELS + LATE_SAMPLERS + 1u)

enum view { VIEW_UNUSED, VIEW_NUMBERS, VIEW_BUFFERS = VIEW_NUMBERS + NUMBERS, VIEW_IMAGES = VIEW_BUFFERS + BUFFERS, VIEW_CONSTANT = VIEW_IMAGES + IMAGES, VIEW_COUNT = VIEW_CONSTANT + 4 };
enum parameter { PARAMETER_IMAGES, PARAMETER_BUFFERS, PARAMETER_UNUSED, PARAMETER_NUMBERS, PARAMETER_CONSTANT, PARAMETER_HIGH, PARAMETER_HIGHER, PARAMETER_SAMPLERS, PARAMETER_RESULT, PARAMETER_CONSTANTS, PARAMETER_COUNT };

struct tables_test
{
    struct d3d12_test_context context;
    ID3D12RootSignature *root[2];
    ID3D12PipelineState *compute[2], *graphics[2];
    ID3D12DescriptorHeap *views, *staging, *samplers, *targets;
    ID3D12Resource *images[IMAGES], *numbers[NUMBERS], *unused, *written, *upload, *result, *readback, *target;
    BOOL software;
};

static UINT ImageWidth(UINT image)
{
    return 1 + image % 7;
}

static UINT ImageHeight(UINT image)
{
    return 1 + image % 3;
}

static ID3D12Resource *CreateTexture(struct tables_test *t, DXGI_FORMAT format, UINT width, UINT height, D3D12_RESOURCE_FLAGS flags,
                                     D3D12_RESOURCE_STATES state, UINT levels = 1)
{
    const D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_RESOURCE_DESC desc = {};
    ID3D12Resource *texture = NULL;
    HRESULT hr;

    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = width;
    desc.Height = height;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = (UINT16)levels;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.Flags = flags;
    hr = t->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, NULL,
        __uuidof(ID3D12Resource), reinterpret_cast<void **>(&texture));
    ok(hr == S_OK, "texture %ux%u: %#lx\n", width, height, hr);
    return texture;
}

static ID3D12Resource *CreateBuffer(struct tables_test *t, D3D12_HEAP_TYPE type, UINT size, D3D12_RESOURCE_FLAGS flags,
                                    D3D12_RESOURCE_STATES state)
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
    desc.Flags = flags;
    hr = t->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, NULL,
        __uuidof(ID3D12Resource), reinterpret_cast<void **>(&buffer));
    ok(hr == S_OK, "buffer of type %u: %#lx\n", type, hr);
    return buffer;
}

static ID3D12DescriptorHeap *CreateHeap(struct tables_test *t, D3D12_DESCRIPTOR_HEAP_TYPE type, UINT count, bool visible)
{
    const D3D12_DESCRIPTOR_HEAP_DESC desc = { type, count, visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE };
    ID3D12DescriptorHeap *heap = NULL;
    const HRESULT hr = t->context.device->CreateDescriptorHeap(&desc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&heap));

    ok(hr == S_OK, "descriptor heap of type %u: %#lx\n", type, hr);
    return heap;
}

static D3D12_CPU_DESCRIPTOR_HANDLE Slot(struct tables_test *t, ID3D12DescriptorHeap *heap, UINT index)
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle = heap->GetCPUDescriptorHandleForHeapStart();

    handle.ptr += index * t->context.device->GetDescriptorHandleIncrementSize(heap->GetDesc().Type);
    return handle;
}

static D3D12_GPU_DESCRIPTOR_HANDLE Table(struct tables_test *t, ID3D12DescriptorHeap *heap, UINT index)
{
    D3D12_GPU_DESCRIPTOR_HANDLE handle = heap->GetGPUDescriptorHandleForHeapStart();

    handle.ptr += index * t->context.device->GetDescriptorHandleIncrementSize(heap->GetDesc().Type);
    return handle;
}

static BOOL CreatePipelines(struct tables_test *t, UINT unbounded)
{
    const D3D12_DESCRIPTOR_RANGE ranges[8] =
    {
        { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, unbounded ? UINT_MAX : IMAGES, 0, 0, 0 },
        { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, UINT_MAX, 0, 1, 0 },
        { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 2, 0 },
        { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, NUMBERS, 0, 3, 0 },
        { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 8, 0, 4, 0 },
        { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, UINT_MAX, 0, 5, 0 },
        { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, UINT_MAX, 0, 6, 0 },
        { D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, unbounded ? UINT_MAX : SAMPLERS, 0, 0, 0 },
    };
    D3D12_ROOT_PARAMETER parameters[PARAMETER_COUNT] = {};
    D3D12_STATIC_SAMPLER_DESC fixed = {};
    D3D12_ROOT_SIGNATURE_DESC root = {};
    D3D12_COMPUTE_PIPELINE_STATE_DESC compute = {};
    D3D12_GRAPHICS_PIPELINE_STATE_DESC graphics = {};
    ID3DBlob *blob = NULL;
    HRESULT hr;

    for (UINT i = 0; i < ARRAYSIZE(ranges); ++i)
    {
        parameters[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        parameters[i].DescriptorTable = { 1, ranges + i };
    }
    parameters[PARAMETER_RESULT].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    parameters[PARAMETER_CONSTANTS].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[PARAMETER_CONSTANTS].Constants.Num32BitValues = 2;
    fixed.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
    fixed.AddressU = fixed.AddressV = fixed.AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    fixed.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
    fixed.RegisterSpace = 1;
    root.NumParameters = PARAMETER_COUNT;
    root.pParameters = parameters;
    root.NumStaticSamplers = 1;
    root.pStaticSamplers = &fixed;
    hr = D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, NULL);
    ok(hr == S_OK, "root signature blob: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    hr = t->context.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
        __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&t->root[unbounded]));
    ok(hr == S_OK, "root signature: %#lx\n", hr);
    blob->Release();
    if (FAILED(hr)) return FALSE;

    compute.pRootSignature = t->root[unbounded];
    if (unbounded) compute.CS = { TablesComputeUnbounded, sizeof(TablesComputeUnbounded) };
    else compute.CS = { TablesCompute, sizeof(TablesCompute) };
    hr = t->context.device->CreateComputePipelineState(&compute, __uuidof(ID3D12PipelineState), reinterpret_cast<void **>(&t->compute[unbounded]));
    ok(hr == S_OK, "compute pipeline: %#lx\n", hr);
    graphics.pRootSignature = t->root[unbounded];
    graphics.VS = { TablesVertex, sizeof(TablesVertex) };
    if (unbounded) graphics.PS = { TablesPixelUnbounded, sizeof(TablesPixelUnbounded) };
    else graphics.PS = { TablesPixel, sizeof(TablesPixel) };
    graphics.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    graphics.SampleMask = ~0u;
    graphics.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    graphics.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    graphics.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    graphics.NumRenderTargets = 1;
    graphics.RTVFormats[0] = DXGI_FORMAT_R32G32B32A32_FLOAT;
    graphics.SampleDesc.Count = 1;
    hr = t->context.device->CreateGraphicsPipelineState(&graphics, __uuidof(ID3D12PipelineState), reinterpret_cast<void **>(&t->graphics[unbounded]));
    ok(hr == S_OK, "graphics pipeline: %#lx\n", hr);
    return t->compute[unbounded] && t->graphics[unbounded];
}

static void CreateViews(struct tables_test *t)
{
    ID3D12Device *device = t->context.device;
    D3D12_SHADER_RESOURCE_VIEW_DESC desc = {};

    device->CreateShaderResourceView(t->unused, NULL, Slot(t, t->staging, VIEW_UNUSED));
    for (UINT i = 0; i < NUMBERS; ++i) device->CreateShaderResourceView(t->numbers[i], NULL, Slot(t, t->staging, VIEW_NUMBERS + i));
    desc.Format = DXGI_FORMAT_R32_FLOAT;
    desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    desc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    for (UINT i = 0; i < BUFFERS; ++i)
    {
        desc.Buffer.FirstElement = (BUFFER_OFFSET + i * 256) / 4;
        desc.Buffer.NumElements = 1 + i % 60;
        device->CreateShaderResourceView(t->upload, &desc, Slot(t, t->staging, VIEW_BUFFERS + i));
    }
    desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    desc.Texture2D = { 0, 1 };
    for (UINT i = 0; i < IMAGES; ++i)
        device->CreateShaderResourceView(i == NULL_IMAGE ? NULL : t->images[i], &desc, Slot(t, t->staging, VIEW_IMAGES + i));
    device->CreateUnorderedAccessView(t->written, NULL, NULL, Slot(t, t->staging, VIEW_CONSTANT));
    for (UINT i = 1; i < 4; ++i) device->CreateShaderResourceView(t->images[i], &desc, Slot(t, t->staging, VIEW_CONSTANT + i));
    device->CopyDescriptorsSimple(VIEW_COUNT, Slot(t, t->views, 0), Slot(t, t->staging, 0), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    for (UINT i = 0; i < SAMPLERS; ++i)
    {
        D3D12_SAMPLER_DESC sampler = {};

        sampler.Filter = i & 1 ? D3D12_FILTER_MIN_MAG_MIP_LINEAR : D3D12_FILTER_MIN_MAG_MIP_POINT;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
        sampler.BorderColor[0] = 2.0f + i;
        device->CreateSampler(&sampler, Slot(t, t->samplers, i));
    }
    device->CreateRenderTargetView(t->target, NULL, Slot(t, t->targets, 0));
}

static void Copy(struct tables_test *t, ID3D12Resource *texture, UINT level, UINT y, DXGI_FORMAT format, UINT width, UINT offset)
{
    D3D12_TEXTURE_COPY_LOCATION to = { texture, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX };
    D3D12_TEXTURE_COPY_LOCATION from = { t->upload, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };

    from.PlacedFootprint.Offset = offset;
    from.PlacedFootprint.Footprint = { format, width, 1, 1, ROW_PITCH };
    to.SubresourceIndex = level;
    t->context.list->CopyTextureRegion(&to, 0, y, 0, &from, NULL);
}

static void Upload(struct tables_test *t, ID3D12Resource *texture, DXGI_FORMAT format, UINT width, UINT offset)
{
    Copy(t, texture, 0, 0, format, width, offset);
    d3d12_test_transition(t->context.list, texture, D3D12_RESOURCE_STATE_COPY_DEST,
        D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
}

static BOOL Fill(struct tables_test *t)
{
    BYTE *mapped = NULL;
    const HRESULT hr = t->upload->Map(0, NULL, reinterpret_cast<void **>(&mapped));

    ok(hr == S_OK, "map: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    for (UINT i = 0; i < BUFFERS; ++i) *reinterpret_cast<float *>(mapped + BUFFER_OFFSET + i * 256) = 1000.0f + i;
    for (UINT i = 0; i < IMAGES; ++i)
    {
        for (UINT x = 0; x < ImageWidth(i); ++x) reinterpret_cast<float *>(mapped + i * IMAGE_STRIDE)[x] = 100.0f + i;
        Upload(t, t->images[i], DXGI_FORMAT_R32_FLOAT, ImageWidth(i), i * IMAGE_STRIDE);
    }
    for (UINT i = 0; i < NUMBERS; ++i)
    {
        *reinterpret_cast<UINT *>(mapped + NUMBER_OFFSET + i * IMAGE_STRIDE) = 500 + i;
        Upload(t, t->numbers[i], DXGI_FORMAT_R32_UINT, 1, NUMBER_OFFSET + i * IMAGE_STRIDE);
    }
    for (UINT i = 0; i < LEVELS; ++i)
        for (UINT x = 0; x < 4; ++x) reinterpret_cast<float *>(mapped + MIP_OFFSET + i * IMAGE_STRIDE)[x] = 100.0f + i;
    t->upload->Unmap(0, NULL);
    return d3d12_test_execute(&t->context, t->context.list, D3D12_TEST_WAIT);
}

static BOOL Init(struct tables_test *t)
{
    if (!CreatePipelines(t, 0) || !CreatePipelines(t, 1)) return FALSE;
    t->views = CreateHeap(t, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, VIEW_COUNT, true);
    t->staging = CreateHeap(t, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, VIEW_COUNT, false);
    t->samplers = CreateHeap(t, D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, SAMPLERS, true);
    t->targets = CreateHeap(t, D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, false);
    t->upload = CreateBuffer(t, D3D12_HEAP_TYPE_UPLOAD, UPLOAD_SIZE, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
    t->readback = CreateBuffer(t, D3D12_HEAP_TYPE_READBACK, RESULT_SIZE, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    t->result = CreateBuffer(t, D3D12_HEAP_TYPE_DEFAULT, RESULT_SIZE, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    t->target = CreateTexture(t, DXGI_FORMAT_R32G32B32A32_FLOAT, TARGET, TARGET, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
        D3D12_RESOURCE_STATE_RENDER_TARGET);
    t->unused = CreateTexture(t, DXGI_FORMAT_R32_FLOAT, 4, 4, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    t->written = CreateTexture(t, DXGI_FORMAT_R32_FLOAT, 4, 4, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    if (!t->views || !t->staging || !t->samplers || !t->targets || !t->upload || !t->readback || !t->result || !t->target || !t->unused || !t->written)
        return FALSE;
    for (UINT i = 0; i < IMAGES; ++i)
    {
        t->images[i] = CreateTexture(t, DXGI_FORMAT_R32_FLOAT, ImageWidth(i), ImageHeight(i), D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
        if (!t->images[i]) return FALSE;
    }
    for (UINT i = 0; i < NUMBERS; ++i)
    {
        t->numbers[i] = CreateTexture(t, DXGI_FORMAT_R32_UINT, 1, 1, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
        if (!t->numbers[i]) return FALSE;
    }
    CreateViews(t);
    return Fill(t);
}

static BOOL ResetList(struct tables_test *t)
{
    HRESULT hr = t->context.allocator->Reset();

    ok(hr == S_OK, "reset allocator: %#lx\n", hr);
    hr = t->context.list->Reset(t->context.allocator, NULL);
    ok(hr == S_OK, "reset list: %#lx\n", hr);
    return hr == S_OK;
}

static BOOL Begin(struct tables_test *t, UINT unbounded, bool compute)
{
    static const UINT constants[2] = { SKIPPED, 0 };
    ID3D12DescriptorHeap *heaps[] = { t->views, t->samplers };
    const D3D12_GPU_DESCRIPTOR_HANDLE tables[8] = { Table(t, t->views, VIEW_IMAGES), Table(t, t->views, VIEW_BUFFERS),
        Table(t, t->views, VIEW_UNUSED), Table(t, t->views, VIEW_NUMBERS),
        Table(t, t->views, VIEW_CONSTANT), Table(t, t->views, VIEW_IMAGES), Table(t, t->views, VIEW_IMAGES), Table(t, t->samplers, 0) };
    ID3D12GraphicsCommandList *list = t->context.list;

    if (!ResetList(t)) return FALSE;
    list->SetPipelineState(compute ? t->compute[unbounded] : t->graphics[unbounded]);
    list->SetDescriptorHeaps(ARRAYSIZE(heaps), heaps);
    if (compute)
    {
        list->SetComputeRootSignature(t->root[unbounded]);
        for (UINT i = 0; i < ARRAYSIZE(tables); ++i) list->SetComputeRootDescriptorTable(i, tables[i]);
        list->SetComputeRootUnorderedAccessView(PARAMETER_RESULT, t->result->GetGPUVirtualAddress());
        list->SetComputeRoot32BitConstants(PARAMETER_CONSTANTS, ARRAYSIZE(constants), constants, 0);
    }
    else
    {
        list->SetGraphicsRootSignature(t->root[unbounded]);
        for (UINT i = 0; i < ARRAYSIZE(tables); ++i) list->SetGraphicsRootDescriptorTable(i, tables[i]);
        list->SetGraphicsRootUnorderedAccessView(PARAMETER_RESULT, t->result->GetGPUVirtualAddress());
        list->SetGraphicsRoot32BitConstants(PARAMETER_CONSTANTS, ARRAYSIZE(constants), constants, 0);
    }
    return TRUE;
}

static const float *Results(struct tables_test *t)
{
    float *mapped = NULL;
    HRESULT hr;

    if (!d3d12_test_execute(&t->context, t->context.list, D3D12_TEST_WAIT)) return NULL;
    hr = t->readback->Map(0, NULL, reinterpret_cast<void **>(&mapped));
    ok(hr == S_OK, "map: %#lx\n", hr);
    return mapped;
}

static void TestThreads(struct tables_test *t, UINT unbounded)
{
    static const char *const names[VALUES] = { "load", "sample", "static sampler", "image size", "gather", "buffer", "buffer size", "unused", "integer gather",
        "constant indices", "constant index with sampler table" };
    ID3D12GraphicsCommandList *list = t->context.list;
    const float *values;

    if (!Begin(t, unbounded, true)) return;
    list->Dispatch((IMAGES + 63) / 64, 1, 1);
    d3d12_test_transition(list, t->result, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(t->readback, 0, t->result, 0, RESULT_SIZE);
    d3d12_test_transition(list, t->result, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    values = Results(t);
    if (!values) return;
    for (UINT i = 0; i < IMAGES; ++i, values += STRIDE)
    {
        /* The Windows software adapter answers size queries with one index for four threads. */
        const UINT queried = t->software && !is_reactos() ? i & ~3u : i;
        const float size = queried == NULL_IMAGE ? 0.0f : ImageWidth(queried) * 100.0f + ImageHeight(queried);
        const float border = i == NULL_IMAGE ? 0.0f : 2.0f + i % SAMPLERS;
        const float expected[VALUES] = { i == NULL_IMAGE ? 0.0f : 100.0f + i, border, i == NULL_IMAGE ? 0.0f : FIXED_BORDER, size, border,
            1000.0f + i % BUFFERS, 1.0f + queried % BUFFERS % 60, 7.0f, 500.0f + i % NUMBERS, 604.0f, 2.0f + i % SAMPLERS };

        if (i == SKIPPED) continue;
        for (UINT k = 0; k < VALUES; ++k)
            ok(values[k] == expected[k], "unbounded %u, image %u, %s: %f instead of %f\n", unbounded, i, names[k], values[k], expected[k]);
    }
    t->readback->Unmap(0, NULL);
}

static void TestPixels(struct tables_test *t, UINT unbounded)
{
    static const char *const names[4] = { "load", "sample", "static sampler", "buffer" };
    const D3D12_VIEWPORT viewport = { 0, 0, TARGET, TARGET, 0, 1 };
    const D3D12_RECT scissor = { 0, 0, TARGET, TARGET };
    const D3D12_CPU_DESCRIPTOR_HANDLE view = Slot(t, t->targets, 0);
    const D3D12_TEXTURE_COPY_LOCATION from = { t->target, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX };
    D3D12_TEXTURE_COPY_LOCATION to = { t->readback, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };
    ID3D12GraphicsCommandList *list = t->context.list;
    const float *values;

    to.PlacedFootprint.Footprint = { DXGI_FORMAT_R32G32B32A32_FLOAT, TARGET, TARGET, 1, ROW_PITCH };
    if (!Begin(t, unbounded, false)) return;
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);
    list->OMSetRenderTargets(1, &view, FALSE, NULL);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->DrawInstanced(3, 1, 0, 0);
    d3d12_test_transition(list, t->target, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyTextureRegion(&to, 0, 0, 0, &from, NULL);
    d3d12_test_transition(list, t->target, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    values = Results(t);
    if (!values) return;
    for (UINT i = 0; i < IMAGES; ++i, values += 4)
    {
        const bool null = i == NULL_IMAGE;
        const float expected[4] = { null ? 0.0f : 100.0f + i, null ? 0.0f : 2.0f + i % SAMPLERS, null ? 0.0f : FIXED_BORDER, 1000.0f + i % BUFFERS };

        if (i == SKIPPED) continue;
        for (UINT k = 0; k < 4; ++k)
            ok(values[k] == expected[k], "unbounded %u, pixel %u, %s: %f instead of %f\n", unbounded, i, names[k], values[k], expected[k]);
    }
    t->readback->Unmap(0, NULL);
}

struct more_test
{
    ID3D12RootSignature *root;
    ID3D12PipelineState *pipeline;
    ID3D12DescriptorHeap *views, *samplers;
    ID3D12Resource *mips, *old, *replacement;
};

static BOOL CreateMore(struct tables_test *t, struct more_test *m)
{
    const D3D12_DESCRIPTOR_RANGE ranges[4] =
    {
        { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, SINGLES, 0, 2, 0 },
        { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, LEVELS, 0, 1, SINGLES },
        { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, SINGLES + LEVELS },
        { D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, UINT_MAX, 0, 0, 0 },
    };
    D3D12_ROOT_PARAMETER parameters[5] = {};
    D3D12_ROOT_SIGNATURE_DESC root = {};
    D3D12_COMPUTE_PIPELINE_STATE_DESC compute = {};
    ID3DBlob *blob = NULL;
    HRESULT hr;

    parameters[0].ParameterType = parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[0].DescriptorTable = { 3, ranges };
    parameters[1].DescriptorTable = { 1, ranges + 3 };
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    parameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    parameters[3].Descriptor.RegisterSpace = 3;
    parameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[4].Constants.Num32BitValues = 2;
    root.NumParameters = ARRAYSIZE(parameters);
    root.pParameters = parameters;
    hr = D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, NULL);
    ok(hr == S_OK, "root signature blob: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    hr = t->context.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
        __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&m->root));
    ok(hr == S_OK, "root signature: %#lx\n", hr);
    blob->Release();
    if (FAILED(hr)) return FALSE;
    compute.pRootSignature = m->root;
    compute.CS = { TablesMore, sizeof(TablesMore) };
    hr = t->context.device->CreateComputePipelineState(&compute, __uuidof(ID3D12PipelineState), reinterpret_cast<void **>(&m->pipeline));
    ok(hr == S_OK, "compute pipeline: %#lx\n", hr);
    m->views = CreateHeap(t, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, SINGLES + LEVELS + 1, true);
    m->samplers = CreateHeap(t, D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, LATE_SAMPLERS, true);
    m->mips = CreateTexture(t, DXGI_FORMAT_R32_FLOAT, 4, 4, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST, LEVELS);
    m->old = CreateTexture(t, DXGI_FORMAT_R32_FLOAT, 4, 1, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    return hr == S_OK && m->views && m->samplers && m->mips && m->old;
}

static void LateSampler(struct tables_test *t, struct more_test *m, UINT i)
{
    D3D12_SAMPLER_DESC sampler = {};

    sampler.Filter = i & 1 ? D3D12_FILTER_MIN_MAG_MIP_LINEAR : D3D12_FILTER_MIN_MAG_MIP_POINT;
    if (i & 2) sampler.Filter = i & 1 ? D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT : D3D12_FILTER_MIN_MAG_POINT_MIP_LINEAR;
    sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    sampler.AddressV = i & 4 ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    sampler.AddressW = i & 8 ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    if (i & 16) sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
    sampler.BorderColor[0] = 2.0f + i;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    t->context.device->CreateSampler(&sampler, Slot(t, m->samplers, i));
}

static void RunMore(struct tables_test *t, struct more_test *m, UINT samplers, bool replaced)
{
    ID3D12DescriptorHeap *heaps[] = { m->views, m->samplers };
    ID3D12GraphicsCommandList *list = t->context.list;
    const float *values;

    list->SetPipelineState(m->pipeline);
    list->SetDescriptorHeaps(ARRAYSIZE(heaps), heaps);
    list->SetComputeRootSignature(m->root);
    list->SetComputeRootDescriptorTable(0, Table(t, m->views, 0));
    list->SetComputeRootShaderResourceView(3, t->upload->GetGPUVirtualAddress() + BUFFER_OFFSET);
    for (UINT i = 0; i < 3; ++i)
    {
        const UINT constants[2] = { i == 2 ? samplers - 1 : samplers, replaced };

        list->SetComputeRootDescriptorTable(1, Table(t, m->samplers, i == 2));
        list->SetComputeRootUnorderedAccessView(2, t->result->GetGPUVirtualAddress() + i * MORE_VALUES * 4);
        list->SetComputeRoot32BitConstants(4, 2, constants, 0);
        list->Dispatch(1, 1, 1);
    }
    d3d12_test_transition(list, t->result, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(t->readback, 0, t->result, 0, RESULT_SIZE);
    d3d12_test_transition(list, t->result, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    values = Results(t);
    if (!values) return;
    for (UINT i = 0; i < 3; ++i, values += MORE_VALUES)
    {
        const float *value = values;

        for (UINT k = 0; k < SINGLES; ++k, ++value)
            ok(*value == (k == NULL_IMAGE ? 0.0f : 100.0f + k), "dispatch %u, single %u: %f\n", i, k, *value);
        ok(*value == 1000.0f, "dispatch %u, root view: %f\n", i, *value);
        ++value;
        ok(*value == (replaced ? 101.0f : 7.0f), "dispatch %u, replaced %u: %f\n", i, replaced, *value);
        ++value;
        for (UINT k = 0; k < LEVELS; ++k, ++value)
            ok(*value == 100.0f + k, "dispatch %u, clamp to level %u: %f\n", i, k, *value);
        for (UINT k = 0; k < samplers - (i == 2); ++k)
            ok(value[k] == 2.0f + k + (i == 2), "dispatch %u, %u samplers, sampler %u: %f\n", i, samplers, k, value[k]);
    }
    t->readback->Unmap(0, NULL);
}

static void TestMore(struct tables_test *t)
{
    ID3D12GraphicsCommandList *list = t->context.list;
    D3D12_SHADER_RESOURCE_VIEW_DESC desc = {};
    struct more_test m = {};

    if (CreateMore(t, &m) && ResetList(t))
    {
        t->context.device->CopyDescriptorsSimple(SINGLES, Slot(t, m.views, 0), Slot(t, t->staging, VIEW_IMAGES), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        desc.Format = DXGI_FORMAT_R32_FLOAT;
        desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        for (UINT i = 0; i < LEVELS; ++i)
        {
            desc.Texture2D = { 0, LEVELS, 0, (float)i };
            t->context.device->CreateShaderResourceView(m.mips, &desc, Slot(t, m.views, SINGLES + i));
            for (UINT y = 0; y < 4u >> i; ++y) Copy(t, m.mips, i, y, DXGI_FORMAT_R32_FLOAT, 4 >> i, MIP_OFFSET + i * IMAGE_STRIDE);
        }
        d3d12_test_transition(list, m.mips, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        t->context.device->CreateShaderResourceView(m.old, NULL, Slot(t, m.views, SINGLES + LEVELS));
        for (UINT i = 0; i < 2; ++i) LateSampler(t, &m, i);
        RunMore(t, &m, 2, false);

        m.old->Release();
        m.old = NULL;
        m.replacement = CreateTexture(t, DXGI_FORMAT_R32_FLOAT, 2, 1, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
        for (UINT i = 2; i < LATE_SAMPLERS; ++i) LateSampler(t, &m, i);
        if (m.replacement && ResetList(t))
        {
            t->context.device->CreateShaderResourceView(m.replacement, NULL, Slot(t, t->staging, VIEW_UNUSED));
            Upload(t, m.replacement, DXGI_FORMAT_R32_FLOAT, 2, IMAGE_STRIDE);
            RunMore(t, &m, LATE_SAMPLERS, false);
            if (ResetList(t))
            {
                t->context.device->CopyDescriptorsSimple(1, Slot(t, m.views, SINGLES + LEVELS), Slot(t, t->staging, VIEW_UNUSED), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
                RunMore(t, &m, LATE_SAMPLERS, true);
            }
        }
    }
    IUnknown *const objects[] = { m.pipeline, m.root, m.views, m.samplers, m.mips, m.old, m.replacement };
    for (UINT i = 0; i < ARRAYSIZE(objects); ++i) if (objects[i]) objects[i]->Release();
}

static void Destroy(struct tables_test *t)
{
    IUnknown *const objects[] = { t->compute[0], t->compute[1], t->graphics[0], t->graphics[1], t->root[0], t->root[1], t->views, t->staging,
        t->samplers, t->targets, t->upload, t->result, t->readback, t->target, t->unused, t->written };

    for (UINT i = 0; i < ARRAYSIZE(objects); ++i) if (objects[i]) objects[i]->Release();
    for (UINT i = 0; i < IMAGES; ++i) if (t->images[i]) t->images[i]->Release();
    for (UINT i = 0; i < NUMBERS; ++i) if (t->numbers[i]) t->numbers[i]->Release();
}

static void Run(void *argument)
{
    struct tables_test test = {};
    D3D12_FEATURE_DATA_D3D12_OPTIONS options = {};
    HRESULT hr;

    UNREFERENCED_PARAMETER(argument);
    if (d3d12_test_init(&test.context))
    {
        hr = test.context.device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options));
        ok(hr == S_OK, "options: %#lx\n", hr);
        test.software = d3d12_test_is_software(test.context.device);
        if (test.software && is_reactos())
            ok(options.ResourceBindingTier >= D3D12_RESOURCE_BINDING_TIER_2, "resource binding tier %d\n", options.ResourceBindingTier);
        if (options.ResourceBindingTier < D3D12_RESOURCE_BINDING_TIER_2) skip("The tables need resource binding tier 2\n");
        else if (Init(&test))
        {
            test.images[SKIPPED]->Release();
            test.images[SKIPPED] = NULL;
            test.unused->Release();
            test.unused = NULL;
            test.written->Release();
            test.written = NULL;
            for (UINT unbounded = 0; unbounded < 2; ++unbounded)
            {
                TestThreads(&test, unbounded);
                TestPixels(&test, unbounded);
            }
            TestMore(&test);
        }
        Destroy(&test);
    }
    d3d12_test_destroy(&test.context);
}

START_TEST(descriptor_tables)
{
    ok(d3d12_test_bounded("descriptor_tables", Run, NULL, D3D12_TEST_BUDGET), "The test did not finish\n");
}
