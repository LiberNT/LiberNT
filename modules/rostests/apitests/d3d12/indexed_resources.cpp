/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for resources and samplers that a shader picks with a different index on each thread or pixel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include "indexed_resources.h"
#include <math.h>

#define IMAGES 6u
#define THREADS 64u
#define VALUES 20u
#define TARGET 16u
#define ROW_PITCH 256u
#define SUMS_OFFSET (THREADS * VALUES * 4u)
#define SUM_STRIDE 16u
#define RAW_STRIDE 256u
#define BLOCK_OFFSET 1024u
#define UPLOAD_SIZE 65536u

enum view
{
    VIEW_IMAGES, VIEW_SAMPLES = 6, VIEW_RAW = 8, VIEW_RESULT = 11, VIEW_GRIDS, VIEW_SUMS = 15, VIEW_BLOCKS = 18, VIEW_COUNT = 21
};

struct indexed_test
{
    struct d3d12_test_context context;
    ID3D12RootSignature *root;
    ID3D12DescriptorHeap *views, *samplers, *targets;
    ID3D12Resource *images[IMAGES], *samples[2], *grids[3], *result, *upload, *readback, *target;
    ID3D12PipelineState *compute, *graphics;
};

static UINT ImageHeight(UINT image)
{
    return image < 3 ? 4 : 8;
}

static float Texel(UINT image, UINT level, int x, int y)
{
    return 100.0f * image + 50.0f * level + x + 4.0f * y;
}

/* Filter 0 takes the nearest texel and 1 interpolates, both clamped to the edge; 2 and 3 do the same and wrap around. */
static float Sample(UINT filter, UINT image, UINT level, float u, float v, int dx, int dy)
{
    const int width = 4 >> level, height = ImageHeight(image) >> level;
    const bool linear = filter & 1, wrap = filter & 2;
    const float x = u * width - (linear ? 0.5f : 0.0f), y = v * height - (linear ? 0.5f : 0.0f);
    const float part_x = linear ? x - floorf(x) : 0, part_y = linear ? y - floorf(y) : 0;
    float value = 0;

    for (int i = 0; i < 4; ++i)
    {
        const float weight = (i & 1 ? part_x : 1 - part_x) * (i & 2 ? part_y : 1 - part_y);
        int column = static_cast<int>(floorf(x)) + dx + (i & 1), row = static_cast<int>(floorf(y)) + dy + (i >> 1);

        if (wrap)
        {
            column = (column % width + width) % width;
            row = (row % height + height) % height;
        }
        else
        {
            column = max(0, min(column, width - 1));
            row = max(0, min(row, height - 1));
        }
        value += weight * Texel(image, level, column, row);
    }
    return value;
}

static ID3D12Resource *CreateTexture(struct indexed_test *t, DXGI_FORMAT format, UINT width, UINT height, UINT levels, UINT samples,
                                     D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state, const FLOAT *color)
{
    const D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_CLEAR_VALUE clear = { format };
    D3D12_RESOURCE_DESC desc = {};
    ID3D12Resource *texture = NULL;
    HRESULT hr;

    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = width;
    desc.Height = height;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = levels;
    desc.Format = format;
    desc.SampleDesc.Count = samples;
    desc.Flags = flags;
    if (color) memcpy(clear.Color, color, sizeof(clear.Color));
    hr = t->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, color ? &clear : NULL,
        __uuidof(ID3D12Resource), reinterpret_cast<void **>(&texture));
    ok(hr == S_OK, "texture %ux%u: %#lx\n", width, height, hr);
    return texture;
}

static ID3D12Resource *CreateBuffer(struct indexed_test *t, D3D12_HEAP_TYPE type, UINT size, D3D12_RESOURCE_FLAGS flags,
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

static ID3D12DescriptorHeap *CreateHeap(struct indexed_test *t, D3D12_DESCRIPTOR_HEAP_TYPE type, UINT count)
{
    const D3D12_DESCRIPTOR_HEAP_DESC desc = { type, count,
        type == D3D12_DESCRIPTOR_HEAP_TYPE_RTV ? D3D12_DESCRIPTOR_HEAP_FLAG_NONE : D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE };
    ID3D12DescriptorHeap *heap = NULL;
    const HRESULT hr = t->context.device->CreateDescriptorHeap(&desc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&heap));

    ok(hr == S_OK, "descriptor heap of type %u: %#lx\n", type, hr);
    return heap;
}

static D3D12_CPU_DESCRIPTOR_HANDLE Slot(struct indexed_test *t, ID3D12DescriptorHeap *heap, UINT index)
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle = heap->GetCPUDescriptorHandleForHeapStart();

    handle.ptr += index * t->context.device->GetDescriptorHandleIncrementSize(heap->GetDesc().Type);
    return handle;
}

static BOOL CreatePipelines(struct indexed_test *t)
{
    D3D12_DESCRIPTOR_RANGE ranges[4] = {};
    D3D12_ROOT_PARAMETER parameters[2] = {};
    D3D12_ROOT_SIGNATURE_DESC root = {};
    D3D12_COMPUTE_PIPELINE_STATE_DESC compute = {};
    D3D12_GRAPHICS_PIPELINE_STATE_DESC graphics = {};
    ID3DBlob *blob = NULL;
    HRESULT hr;

    ranges[0] = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, VIEW_RESULT, 0, 0, VIEW_IMAGES };
    ranges[1] = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, VIEW_BLOCKS - VIEW_RESULT, 0, 0, VIEW_RESULT };
    ranges[2] = { D3D12_DESCRIPTOR_RANGE_TYPE_CBV, VIEW_COUNT - VIEW_BLOCKS, 0, 0, VIEW_BLOCKS };
    ranges[3] = { D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 5, 0, 0, 0 };
    parameters[0].ParameterType = parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[0].DescriptorTable = { 3, ranges };
    parameters[1].DescriptorTable = { 1, ranges + 3 };
    root.NumParameters = 2;
    root.pParameters = parameters;
    hr = D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, NULL);
    ok(hr == S_OK, "root signature blob: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    hr = t->context.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
        __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&t->root));
    ok(hr == S_OK, "root signature: %#lx\n", hr);
    blob->Release();
    if (FAILED(hr)) return FALSE;

    compute.pRootSignature = t->root;
    compute.CS = { IndexedCompute, sizeof(IndexedCompute) };
    hr = t->context.device->CreateComputePipelineState(&compute, __uuidof(ID3D12PipelineState), reinterpret_cast<void **>(&t->compute));
    ok(hr == S_OK, "compute pipeline: %#lx\n", hr);
    graphics.pRootSignature = t->root;
    graphics.VS = { IndexedVertex, sizeof(IndexedVertex) };
    graphics.PS = { IndexedPixel, sizeof(IndexedPixel) };
    graphics.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    graphics.SampleMask = ~0u;
    graphics.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    graphics.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    graphics.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    graphics.NumRenderTargets = 1;
    graphics.RTVFormats[0] = DXGI_FORMAT_R32G32B32A32_FLOAT;
    graphics.SampleDesc.Count = 1;
    hr = t->context.device->CreateGraphicsPipelineState(&graphics, __uuidof(ID3D12PipelineState), reinterpret_cast<void **>(&t->graphics));
    ok(hr == S_OK, "graphics pipeline: %#lx\n", hr);
    return t->compute && t->graphics;
}

static void CreateViews(struct indexed_test *t)
{
    static const D3D12_FILTER filters[5] = { D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT,
        D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT, D3D12_FILTER_COMPARISON_MIN_MAG_MIP_POINT };
    ID3D12Device *device = t->context.device;

    for (UINT i = 0; i < IMAGES; ++i) device->CreateShaderResourceView(t->images[i], NULL, Slot(t, t->views, VIEW_IMAGES + i));
    for (UINT i = 0; i < 2; ++i) device->CreateShaderResourceView(t->samples[i], NULL, Slot(t, t->views, VIEW_SAMPLES + i));
    for (UINT i = 0; i < 4; ++i)
    {
        D3D12_UNORDERED_ACCESS_VIEW_DESC desc = {};

        desc.Format = DXGI_FORMAT_R32_TYPELESS;
        desc.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
        desc.Buffer.FirstElement = i ? (SUMS_OFFSET + (i - 1) * SUM_STRIDE) / 4 : 0;
        desc.Buffer.NumElements = i ? SUM_STRIDE / 4 : SUMS_OFFSET / 4;
        desc.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
        device->CreateUnorderedAccessView(t->result, NULL, &desc, Slot(t, t->views, i ? VIEW_SUMS + i - 1 : VIEW_RESULT));
    }
    for (UINT i = 0; i < 3; ++i)
    {
        const D3D12_CONSTANT_BUFFER_VIEW_DESC block = { t->upload->GetGPUVirtualAddress() + BLOCK_OFFSET + i * 256, 256 };
        D3D12_SHADER_RESOURCE_VIEW_DESC desc = {};

        desc.Format = DXGI_FORMAT_R32_TYPELESS;
        desc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        desc.Buffer.FirstElement = i * RAW_STRIDE / 4;
        desc.Buffer.NumElements = 16 + i * 4;
        desc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
        device->CreateShaderResourceView(t->upload, &desc, Slot(t, t->views, VIEW_RAW + i));
        device->CreateUnorderedAccessView(t->grids[i], NULL, NULL, Slot(t, t->views, VIEW_GRIDS + i));
        device->CreateConstantBufferView(&block, Slot(t, t->views, VIEW_BLOCKS + i));
    }
    for (UINT i = 0; i < ARRAYSIZE(filters); ++i)
    {
        D3D12_SAMPLER_DESC desc = {};

        desc.Filter = filters[i];
        desc.AddressU = desc.AddressV = desc.AddressW = i == 2 || i == 3 ? D3D12_TEXTURE_ADDRESS_MODE_WRAP : D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        desc.ComparisonFunc = i == 4 ? D3D12_COMPARISON_FUNC_LESS_EQUAL : D3D12_COMPARISON_FUNC_NEVER;
        desc.MaxLOD = D3D12_FLOAT32_MAX;
        device->CreateSampler(&desc, Slot(t, t->samplers, i));
    }
}

static BOOL Fill(struct indexed_test *t)
{
    ID3D12GraphicsCommandList *list = t->context.list;
    BYTE *mapped = NULL;
    const HRESULT hr = t->upload->Map(0, NULL, reinterpret_cast<void **>(&mapped));

    ok(hr == S_OK, "map: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    for (UINT i = 0; i < 3; ++i)
    {
        for (UINT k = 0; k < 16 + i * 4; ++k) reinterpret_cast<float *>(mapped + i * RAW_STRIDE)[k] = 1000.0f * i + k;
        reinterpret_cast<float *>(mapped + BLOCK_OFFSET + i * 256)[1] = 70.0f + i;
    }
    for (UINT i = 0; i < IMAGES; ++i)
    {
        for (UINT level = 0; level < 2; ++level)
        {
            const UINT offset = 4096 * (1 + i * 2 + level), width = 4 >> level, height = ImageHeight(i) >> level;
            D3D12_TEXTURE_COPY_LOCATION to = { t->images[i], D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX };
            D3D12_TEXTURE_COPY_LOCATION from = { t->upload, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };

            for (UINT y = 0; y < height; ++y)
                for (UINT x = 0; x < width; ++x)
                    reinterpret_cast<float *>(mapped + offset + y * ROW_PITCH)[x] = Texel(i, level, x, y);
            to.SubresourceIndex = level;
            from.PlacedFootprint.Offset = offset;
            from.PlacedFootprint.Footprint = { DXGI_FORMAT_R32_FLOAT, width, height, 1, ROW_PITCH };
            list->CopyTextureRegion(&to, 0, 0, 0, &from, NULL);
        }
        d3d12_test_transition(list, t->images[i], D3D12_RESOURCE_STATE_COPY_DEST,
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }
    t->upload->Unmap(0, NULL);
    for (UINT i = 0; i < 2; ++i)
    {
        const FLOAT color[4] = { 5.0f + 4 * i };

        t->context.device->CreateRenderTargetView(t->samples[i], NULL, Slot(t, t->targets, i));
        list->ClearRenderTargetView(Slot(t, t->targets, i), color, 0, NULL);
        d3d12_test_transition(list, t->samples[i], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    }
    return d3d12_test_execute(&t->context, list, D3D12_TEST_WAIT);
}

static BOOL Init(struct indexed_test *t)
{
    const FLOAT first[4] = { 5 }, second[4] = { 9 }, black[4] = {};

    if (!d3d12_test_init(&t->context) || !CreatePipelines(t)) return FALSE;
    t->views = CreateHeap(t, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, VIEW_COUNT);
    t->samplers = CreateHeap(t, D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, 5);
    t->targets = CreateHeap(t, D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 3);
    t->upload = CreateBuffer(t, D3D12_HEAP_TYPE_UPLOAD, UPLOAD_SIZE, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
    t->readback = CreateBuffer(t, D3D12_HEAP_TYPE_READBACK, UPLOAD_SIZE, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    t->result = CreateBuffer(t, D3D12_HEAP_TYPE_DEFAULT, SUMS_OFFSET + 3 * SUM_STRIDE, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    t->target = CreateTexture(t, DXGI_FORMAT_R32G32B32A32_FLOAT, TARGET, TARGET, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
        D3D12_RESOURCE_STATE_RENDER_TARGET, black);
    if (!t->views || !t->samplers || !t->targets || !t->upload || !t->readback || !t->result || !t->target) return FALSE;
    for (UINT i = 0; i < IMAGES; ++i)
    {
        t->images[i] = CreateTexture(t, DXGI_FORMAT_R32_FLOAT, 4, ImageHeight(i), 2, 1, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST, NULL);
        if (!t->images[i]) return FALSE;
    }
    for (UINT i = 0; i < 2; ++i)
    {
        t->samples[i] = CreateTexture(t, DXGI_FORMAT_R32_FLOAT, 4, 4, 1, 4, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
            D3D12_RESOURCE_STATE_RENDER_TARGET, i ? second : first);
        if (!t->samples[i]) return FALSE;
    }
    for (UINT i = 0; i < 3; ++i)
    {
        t->grids[i] = CreateTexture(t, DXGI_FORMAT_R32_FLOAT, 8, 8 + i, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS, NULL);
        if (!t->grids[i]) return FALSE;
    }
    CreateViews(t);
    t->context.device->CreateRenderTargetView(t->target, NULL, Slot(t, t->targets, 2));
    return Fill(t);
}

static BOOL Begin(struct indexed_test *t, bool compute)
{
    ID3D12DescriptorHeap *heaps[] = { t->views, t->samplers };
    ID3D12GraphicsCommandList *list = t->context.list;
    HRESULT hr = t->context.allocator->Reset();

    ok(hr == S_OK, "reset allocator: %#lx\n", hr);
    hr = list->Reset(t->context.allocator, compute ? t->compute : t->graphics);
    ok(hr == S_OK, "reset list: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;

    list->SetDescriptorHeaps(ARRAYSIZE(heaps), heaps);
    for (UINT i = 0; i < ARRAYSIZE(heaps); ++i)
    {
        if (!i && compute) list->SetComputeRootSignature(t->root);
        if (!i && !compute) list->SetGraphicsRootSignature(t->root);
        if (compute) list->SetComputeRootDescriptorTable(i, heaps[i]->GetGPUDescriptorHandleForHeapStart());
        else list->SetGraphicsRootDescriptorTable(i, heaps[i]->GetGPUDescriptorHandleForHeapStart());
    }
    return TRUE;
}

static const float *Results(struct indexed_test *t)
{
    float *mapped = NULL;
    HRESULT hr;

    if (!d3d12_test_execute(&t->context, t->context.list, D3D12_TEST_WAIT)) return NULL;
    hr = t->readback->Map(0, NULL, reinterpret_cast<void **>(&mapped));
    ok(hr == S_OK, "map: %#lx\n", hr);
    return mapped;
}

static void TestThreads(struct indexed_test *t)
{
    static const char *const names[VALUES] =
    {
        "level 0 clamped", "level 0 wrapped", "indexed sampler", "indexed image and sampler", "gather x", "gather y", "gather z", "gather w",
        "load", "load with an offset", "gradients", "sample with an offset", "samples", "raw size", "constants", "raw load",
        "grid", "sum", "sizes", "comparison",
    };
    static const float sums[3] = { 693, 651, 672 };
    const float *values;

    if (!Begin(t, true)) return;
    t->context.list->Dispatch(1, 1, 1);
    d3d12_test_transition(t->context.list, t->result, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    t->context.list->CopyBufferRegion(t->readback, 0, t->result, 0, SUMS_OFFSET);
    values = Results(t);
    if (!values) return;
    for (UINT i = 0; i < THREADS; ++i, values += VALUES)
    {
        const UINT image = i % IMAGES, buffer = i % 3, height = ImageHeight(image), x = i & 3, y = (i >> 2) & 3;
        const float u = (x + 0.75f) / 4, v = (y + 0.75f) / 4, lod = log2f((i & 1 ? 0.5f : 0.25f) * height);
        /* The Windows software adapter answers size queries and reads constants with one index for four threads. */
        const UINT queried = is_reactos() ? i : i & ~3u, queried_buffer = queried % 3;
        const float expected[VALUES] =
        {
            Sample(1, image, 0, u, v, 0, 0), Sample(2, image, 0, u + 0.5f, v + 0.5f, 0, 0),
            Sample(i / 16, 2, 0, u + 0.5f, v + 0.5f, 0, 0), Sample(i / 6 % 4, image, 1, u + 0.5f, v + 0.5f, 0, 0),
            Sample(0, image, 0, floorf(u * 4 - 0.5f) / 4 + 0.125f, (floorf(v * height - 0.5f) + 0.5f) / height, 0, 1),
            Sample(0, image, 0, floorf(u * 4 - 0.5f) / 4 + 0.125f, (floorf(v * height - 0.5f) + 0.5f) / height, 1, 1),
            Sample(0, image, 0, floorf(u * 4 - 0.5f) / 4 + 0.125f, (floorf(v * height - 0.5f) + 0.5f) / height, 1, 0),
            Sample(0, image, 0, floorf(u * 4 - 0.5f) / 4 + 0.125f, (floorf(v * height - 0.5f) + 0.5f) / height, 0, 0),
            Texel(image, 0, x, y), Texel(image, 1, i & 1, 1),
            Sample(1, image, lod >= 1, u, v, 0, 0), Sample(1, image, 0, u, v, 1, -1),
            5.0f + 4 * (i & 1), 64.0f + 16 * queried_buffer, 70.0f + queried_buffer, 1000.0f * buffer + i % 8,
            (i + 1) % THREADS + 0.5f, sums[buffer], 4 + ImageHeight(queried % IMAGES) * 100 + (8.0f + queried_buffer) * 10000,
            Sample(0, image, 0, u, v, 0, 0) >= 100.0f * image + 8 ? 1.0f : 0.0f,
        };

        for (UINT k = 0; k < VALUES; ++k)
            ok(fabsf(values[k] - expected[k]) <= 0.01f, "thread %u, %s: %f instead of %f\n", i, names[k], values[k], expected[k]);
    }
    t->readback->Unmap(0, NULL);
}

static void TestPixels(struct indexed_test *t)
{
    static const char *const names[4] = { "indexed image and sampler", "bias", "comparison", "level of detail" };
    const D3D12_VIEWPORT viewport = { 0, 0, TARGET, TARGET, 0, 1 };
    const D3D12_RECT scissor = { 0, 0, TARGET, TARGET };
    const D3D12_CPU_DESCRIPTOR_HANDLE view = Slot(t, t->targets, 2);
    const D3D12_TEXTURE_COPY_LOCATION from = { t->target, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX };
    D3D12_TEXTURE_COPY_LOCATION to = { t->readback, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };
    ID3D12GraphicsCommandList *list = t->context.list;
    const float *values;

    to.PlacedFootprint.Footprint = { DXGI_FORMAT_R32G32B32A32_FLOAT, TARGET, TARGET, 1, ROW_PITCH };
    if (!Begin(t, false)) return;
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);
    list->OMSetRenderTargets(1, &view, FALSE, NULL);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->DrawInstanced(3, 1, 0, 0);
    d3d12_test_transition(list, t->target, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyTextureRegion(&to, 0, 0, 0, &from, NULL);
    values = Results(t);
    if (!values) return;
    for (UINT y = 0; y < TARGET; ++y)
    {
        for (UINT x = 0; x < TARGET; ++x)
        {
            const float u = (x + 0.5f) / 4, v = (y + 0.5f) / 4, *pixel = values + y * ROW_PITCH / 4 + x * 4;
            /* The Windows software adapter may take the level of detail from the size of another pixel's image. */
            const UINT image = x % IMAGES, level = ImageHeight(image) == 8 || (!is_reactos() && pixel[3] == 1);
            const float expected[4] = { Sample(y % 4, image, level, u, v, 0, 0), Sample(3, image, 1, u, v, 0, 0),
                Sample(0, image, level, u, v, 0, 0) >= 100.0f * image + 8 ? 1.0f : 0.0f, static_cast<float>(level) };

            for (UINT k = 0; k < 4; ++k)
                ok(fabsf(pixel[k] - expected[k]) <= 0.01f, "pixel %u,%u, %s: %f instead of %f\n", x, y, names[k], pixel[k], expected[k]);
        }
    }
    t->readback->Unmap(0, NULL);
}

static void Destroy(struct indexed_test *t)
{
    IUnknown *const objects[] = { t->compute, t->graphics, t->root, t->views, t->samplers, t->targets, t->result, t->upload, t->readback,
        t->target, t->samples[0], t->samples[1], t->grids[0], t->grids[1], t->grids[2] };

    for (UINT i = 0; i < ARRAYSIZE(objects); ++i) if (objects[i]) objects[i]->Release();
    for (UINT i = 0; i < IMAGES; ++i) if (t->images[i]) t->images[i]->Release();
    d3d12_test_destroy(&t->context);
}

static void Run(void *argument)
{
    struct indexed_test test = {};

    UNREFERENCED_PARAMETER(argument);
    if (Init(&test))
    {
        TestThreads(&test);
        TestPixels(&test);
    }
    Destroy(&test);
}

START_TEST(indexed_resources)
{
    ok(d3d12_test_bounded("indexed_resources", Run, NULL, D3D12_TEST_BUDGET), "The test did not finish\n");
}
