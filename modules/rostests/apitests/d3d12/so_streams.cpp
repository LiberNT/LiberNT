/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for geometry shaders that write several streams on a Direct3D 12 pipeline
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <stdio.h>
#include "so_streams.h"
#include "so_streams_model.h"

#define SLOTS D3D12_SO_BUFFER_SLOT_COUNT
#define SLOT_SIZE 4096u
#define FILLED_AT (SLOTS * SLOT_SIZE)
#define COUNTERS_AT (FILLED_AT + SLOTS * sizeof(UINT64))
#define PIXELS_AT (COUNTERS_AT + 512u - COUNTERS_AT % 512u)
#define ROW_PITCH D3D12_TEXTURE_DATA_PITCH_ALIGNMENT
#define TOTAL_SIZE (PIXELS_AT + SLICES * POINTS * ROW_PITCH)
#define WIDE_VALUES 128u

#define CODE(x) { x, sizeof(x) }
static const D3D12_SHADER_BYTECODE geometries[STREAMS] =
    { CODE(StreamGeometryA), CODE(StreamGeometryB), CODE(StreamGeometryC), CODE(StreamGeometryD) };
static const D3D12_SHADER_BYTECODE first_pixel = CODE(StreamPixelA), raw_pixel = CODE(StreamPixelRaw);
static const D3D12_SHADER_BYTECODE vertex = CODE(StreamVertex), instances = CODE(StreamInstances), wide = CODE(StreamWide), none = { NULL, 0 };

struct streams_test
{
    struct d3d12_test_context context;
    ID3D12RootSignature *root;
    ID3D12Resource *data, *filled, *zeros, *readback, *target;
    ID3D12DescriptorHeap *views;
    ID3D12QueryHeap *queries;
    BYTE results[TOTAL_SIZE];
    StreamVertices model[STREAMS];
};

static ID3D12Resource *CreateBuffer(struct streams_test *t, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state, UINT64 size)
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

static BOOL Init(struct streams_test *t)
{
    const D3D12_ROOT_SIGNATURE_DESC root_desc = { 0, NULL, 0, NULL, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_STREAM_OUTPUT };
    const D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    const D3D12_DESCRIPTOR_HEAP_DESC views_desc = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1 };
    const D3D12_QUERY_HEAP_DESC queries_desc = { D3D12_QUERY_HEAP_TYPE_SO_STATISTICS, STREAMS };
    const D3D12_CLEAR_VALUE clear = { DXGI_FORMAT_R32G32B32A32_UINT, { { UNTOUCHED, UNTOUCHED, UNTOUCHED, UNTOUCHED } } };
    D3D12_RESOURCE_DESC desc = {};
    ID3DBlob *blob = NULL;
    HRESULT hr;

    if (!d3d12_test_init(&t->context)) return FALSE;
    hr = D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, NULL);
    ok(hr == S_OK, "root signature blob: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    hr = t->context.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
        __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&t->root));
    ok(hr == S_OK, "root signature: %#lx\n", hr);
    blob->Release();
    t->data = CreateBuffer(t, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST, SLOTS * SLOT_SIZE);
    t->filled = CreateBuffer(t, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST, SLOTS * sizeof(UINT64));
    t->zeros = CreateBuffer(t, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, SLOTS * SLOT_SIZE);
    t->readback = CreateBuffer(t, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, TOTAL_SIZE);
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = desc.Height = POINTS;
    desc.DepthOrArraySize = SLICES;
    desc.MipLevels = 1;
    desc.Format = clear.Format;
    desc.SampleDesc.Count = 1;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    hr = t->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_RENDER_TARGET, &clear,
        __uuidof(ID3D12Resource), reinterpret_cast<void **>(&t->target));
    ok(hr == S_OK, "target: %#lx\n", hr);
    hr = t->context.device->CreateDescriptorHeap(&views_desc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&t->views));
    ok(hr == S_OK, "target view heap: %#lx\n", hr);
    hr = t->context.device->CreateQueryHeap(&queries_desc, __uuidof(ID3D12QueryHeap), reinterpret_cast<void **>(&t->queries));
    ok(hr == S_OK, "query heap: %#lx\n", hr);
    if (!t->root || !t->data || !t->filled || !t->zeros || !t->readback || !t->target || !t->views || !t->queries) return FALSE;
    t->context.device->CreateRenderTargetView(t->target, NULL, t->views->GetCPUDescriptorHandleForHeapStart());
    return TRUE;
}

/* Draws the points and collects the buffers, how far they are filled, the counters of each stream and the pixels. */
static BOOL Run(struct streams_test *t, const char *name, D3D12_SHADER_BYTECODE geometry, D3D12_SHADER_BYTECODE pixel,
                const D3D12_STREAM_OUTPUT_DESC *output, const UINT sizes[SLOTS])
{
    const D3D12_CPU_DESCRIPTOR_HANDLE view = t->views->GetCPUDescriptorHandleForHeapStart();
    const D3D12_VIEWPORT viewport = { 0, 0, (FLOAT)POINTS, (FLOAT)POINTS, 0, 1 };
    const D3D12_RECT scissor = { 0, 0, (LONG)POINTS, (LONG)POINTS };
    static const FLOAT clear[4] = { (FLOAT)UNTOUCHED, (FLOAT)UNTOUCHED, (FLOAT)UNTOUCHED, (FLOAT)UNTOUCHED };
    ID3D12GraphicsCommandList *list = t->context.list;
    D3D12_STREAM_OUTPUT_BUFFER_VIEW buffers[SLOTS] = {};
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
    ID3D12PipelineState *pipeline = NULL;
    const D3D12_RANGE read = { 0, TOTAL_SIZE }, written = {};
    BYTE *mapped = NULL;
    HRESULT hr;
    BOOL done;

    desc.pRootSignature = t->root;
    desc.VS = vertex;
    desc.GS = geometry;
    desc.PS = pixel;
    if (output) desc.StreamOutput = *output;
    desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    desc.SampleMask = ~0u;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.RasterizerState.DepthClipEnable = TRUE;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT;
    desc.SampleDesc.Count = 1;
    if (pixel.pShaderBytecode)
    {
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R32G32B32A32_UINT;
    }
    hr = t->context.device->CreateGraphicsPipelineState(&desc, __uuidof(ID3D12PipelineState), reinterpret_cast<void **>(&pipeline));
    ok(hr == S_OK, "%s: pipeline %#lx\n", name, hr);
    if (FAILED(hr)) return FALSE;

    list->CopyBufferRegion(t->data, 0, t->zeros, 0, SLOTS * SLOT_SIZE);
    list->CopyBufferRegion(t->filled, 0, t->zeros, 0, SLOTS * sizeof(UINT64));
    d3d12_test_transition(list, t->data, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_STREAM_OUT);
    d3d12_test_transition(list, t->filled, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_STREAM_OUT);
    for (UINT slot = 0; slot < SLOTS; ++slot)
        if (sizes[slot])
            buffers[slot] = { t->data->GetGPUVirtualAddress() + slot * SLOT_SIZE, sizes[slot], t->filled->GetGPUVirtualAddress() + slot * sizeof(UINT64) };
    list->ClearRenderTargetView(view, clear, 0, NULL);
    list->SetGraphicsRootSignature(t->root);
    list->SetPipelineState(pipeline);
    if (pixel.pShaderBytecode) list->OMSetRenderTargets(1, &view, FALSE, NULL);
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_POINTLIST);
    list->SOSetTargets(0, SLOTS, buffers);
    for (UINT stream = 0; stream < STREAMS; ++stream)
        list->BeginQuery(t->queries, (D3D12_QUERY_TYPE)(D3D12_QUERY_TYPE_SO_STATISTICS_STREAM0 + stream), stream);
    list->DrawInstanced(POINTS, 1, 0, 0);
    for (UINT stream = 0; stream < STREAMS; ++stream)
    {
        list->EndQuery(t->queries, (D3D12_QUERY_TYPE)(D3D12_QUERY_TYPE_SO_STATISTICS_STREAM0 + stream), stream);
        list->ResolveQueryData(t->queries, (D3D12_QUERY_TYPE)(D3D12_QUERY_TYPE_SO_STATISTICS_STREAM0 + stream), stream, 1, t->readback,
                               COUNTERS_AT + stream * sizeof(D3D12_QUERY_DATA_SO_STATISTICS));
    }
    list->SOSetTargets(0, SLOTS, NULL);
    d3d12_test_transition(list, t->data, D3D12_RESOURCE_STATE_STREAM_OUT, D3D12_RESOURCE_STATE_COPY_SOURCE);
    d3d12_test_transition(list, t->filled, D3D12_RESOURCE_STATE_STREAM_OUT, D3D12_RESOURCE_STATE_COPY_SOURCE);
    d3d12_test_transition(list, t->target, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(t->readback, 0, t->data, 0, SLOTS * SLOT_SIZE);
    list->CopyBufferRegion(t->readback, FILLED_AT, t->filled, 0, SLOTS * sizeof(UINT64));
    for (UINT slice = 0; slice < SLICES; ++slice)
    {
        D3D12_TEXTURE_COPY_LOCATION from = { t->target, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX };
        D3D12_TEXTURE_COPY_LOCATION to = { t->readback, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };

        from.SubresourceIndex = slice;
        to.PlacedFootprint.Offset = PIXELS_AT + slice * POINTS * ROW_PITCH;
        to.PlacedFootprint.Footprint = { DXGI_FORMAT_R32G32B32A32_UINT, POINTS, POINTS, 1, ROW_PITCH };
        list->CopyTextureRegion(&to, 0, 0, 0, &from, NULL);
    }
    d3d12_test_transition(list, t->data, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    d3d12_test_transition(list, t->filled, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    d3d12_test_transition(list, t->target, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    done = d3d12_test_execute(&t->context, list, D3D12_TEST_WAIT);
    if (done)
    {
        hr = t->readback->Map(0, &read, reinterpret_cast<void **>(&mapped));
        ok(hr == S_OK, "%s: map %#lx\n", name, hr);
        done = SUCCEEDED(hr);
        if (done)
        {
            memcpy(t->results, mapped, TOTAL_SIZE);
            t->readback->Unmap(0, &written);
        }
        hr = t->context.allocator->Reset();
        ok(hr == S_OK, "%s: allocator reset %#lx\n", name, hr);
        hr = list->Reset(t->context.allocator, NULL);
        ok(hr == S_OK, "%s: list reset %#lx\n", name, hr);
    }
    pipeline->Release();
    return done;
}

/* The software adapter of Windows lets the clip distance of one stream clip another, and draws every stream of a shader
 * without a declaration. */
static void CheckPixels(struct streams_test *t, const char *name, const StreamVertices *stream, BOOL quirk)
{
    static UINT expected[SLICES][POINTS][POINTS][4];

    ModelPixels(stream, expected);
    for (UINT slice = 0; slice < SLICES; ++slice)
        for (UINT row = 0; row < POINTS; ++row)
            for (UINT column = 0; column < POINTS; ++column)
            {
                const UINT *got = (const UINT *)&t->results[PIXELS_AT + (slice * POINTS + row) * ROW_PITCH] + column * 4;

                ok(!memcmp(got, expected[slice][row][column], 4 * sizeof(UINT)) || (quirk && !is_reactos()),
                   "%s: slice %u, row %u, column %u: %u %u %u %u\n", name, slice, row, column, got[0], got[1], got[2], got[3]);
            }
}

static void CheckCounters(struct streams_test *t, const char *name, UINT stream, UINT written, UINT needed)
{
    const D3D12_QUERY_DATA_SO_STATISTICS *got = (const D3D12_QUERY_DATA_SO_STATISTICS *)&t->results[COUNTERS_AT] + stream;

    ok(got->NumPrimitivesWritten == written && got->PrimitivesStorageNeeded == needed, "%s: stream %u wrote %I64u of %I64u, expected %u of %u\n",
       name, stream, got->NumPrimitivesWritten, got->PrimitivesStorageNeeded, written, needed);
}

static void CheckFilled(struct streams_test *t, const char *name, UINT slot, UINT64 expected)
{
    const UINT64 got = ((const UINT64 *)&t->results[FILLED_AT])[slot];

    ok(got == expected, "%s: slot %u holds %I64u bytes, expected %I64u\n", name, slot, got, expected);
}

/* Compares whole vertices. Those past the limit have to stay zero. */
static void CheckVertices(struct streams_test *t, const char *name, UINT slot, const StreamVertices *stream, UINT first, UINT count, UINT limit)
{
    limit = min(limit, stream->Count);
    for (UINT index = 0; index < MAX_VERTICES; ++index)
        for (UINT value = 0; value < count; ++value)
        {
            const UINT got = ((const UINT *)&t->results[slot * SLOT_SIZE])[index * count + value];
            const UINT expected = index < limit ? stream->Values[index][first + value].u : 0;

            ok(got == expected, "%s: slot %u, vertex %u, value %u is %#x, expected %#x\n", name, slot, index, value, got, expected);
        }
    CheckFilled(t, name, slot, limit * count * sizeof(UINT));
}

/* Pixel shaders only link to the first stream. They get the registers of the stream that is drawn. */
static void ModelRawPixels(StreamVertices *stream, UINT number)
{
    static const UINT values[STREAMS][4] = { { 0, 1, 2, 3 }, { 0, 1, 2, 7 }, { 0, 1, 2, 3 }, { 0, 1, 2, 3 } };

    for (UINT index = 0; index < stream->Count; ++index)
        for (UINT i = 0; i < 4; ++i)
            stream->Pixel[index][i] = stream->Values[index][values[number][i]].u;
}

/* Every stream fills a buffer of its own and any one of them can be drawn. */
static void TestAllStreams(struct streams_test *t, UINT rasterized, BOOL draw, BOOL shortened)
{
    UINT sizes[SLOTS] = { SLOT_SIZE, SLOT_SIZE, SLOT_SIZE, SLOT_SIZE }, strides[SLOTS] = {};
    D3D12_SO_DECLARATION_ENTRY entries[STREAMS * ARRAYSIZE(StreamElements[0])];
    D3D12_STREAM_OUTPUT_DESC output = { entries, 0, strides, SLOTS, draw ? rasterized : D3D12_SO_NO_RASTERIZED_STREAM };
    char name[64];

    sprintf(name, "stream %u%s%s", rasterized, draw ? "" : ", not drawn", shortened ? ", short buffer" : "");
    ModelGeometry(t->model);
    for (UINT stream = 0; stream < STREAMS; ++stream)
    {
        const UINT slot = SLOTS - 1 - stream;

        for (UINT i = 0; i < ARRAYSIZE(StreamElements[stream]) && StreamElements[stream][i].Name; ++i)
        {
            const StreamElement *element = &StreamElements[stream][i];

            entries[output.NumEntries++] = { stream, ElementName(element, stream, rasterized), element->Index, 0, (BYTE)element->Count, (BYTE)slot };
            strides[slot] += element->Count * sizeof(UINT);
        }
    }
    if (shortened) sizes[SLOTS - 1 - 2] = strides[SLOTS - 1 - 2] * 5 + 8;
    if (!Run(t, name, geometries[rasterized], !draw ? none : rasterized ? raw_pixel : first_pixel, &output, sizes)) return;
    for (UINT stream = 0; stream < STREAMS; ++stream)
    {
        const UINT slot = SLOTS - 1 - stream, limit = shortened && stream == 2 ? 5 : t->model[stream].Count;

        CheckVertices(t, name, slot, &t->model[stream], 0, strides[slot] / sizeof(UINT), limit);
        CheckCounters(t, name, stream, limit, t->model[stream].Count);
    }
    if (rasterized) ModelRawPixels(&t->model[rasterized], rasterized);
    CheckPixels(t, name, draw ? &t->model[rasterized] : NULL, rasterized == 3);
}

/* A stream can be split over slots, have gaps, or be left out. */
static void TestSplit(struct streams_test *t)
{
    static const UINT sizes[SLOTS] = { SLOT_SIZE, SLOT_SIZE, SLOT_SIZE }, strides[] = { 4 * 4, 5 * 4, 6 * 4 };
    static const D3D12_SO_DECLARATION_ENTRY entries[] =
    {
        { 2, "C", 0, 0, 4, 0 },
        { 2, "C", 1, 0, 4, 1 },
        { 2, "SV_ClipDistance", 0, 0, 1, 1 },
        { 3, NULL, 0, 0, 1, 2 },
        { 3, "E", 0, 1, 2, 2 },
        { 3, NULL, 0, 0, 2, 2 },
        { 3, "SV_PrimitiveID", 0, 0, 1, 2 },
    };
    const D3D12_STREAM_OUTPUT_DESC output = { entries, ARRAYSIZE(entries), strides, ARRAYSIZE(strides), 0 };

    ModelGeometry(t->model);
    if (!Run(t, "split", geometries[0], first_pixel, &output, sizes)) return;
    CheckVertices(t, "split", 0, &t->model[2], 0, 4, MAX_VERTICES);
    CheckVertices(t, "split", 1, &t->model[2], 4, 5, MAX_VERTICES);
    for (UINT index = 0; index < POINTS; ++index)
    {
        const UINT *got = (const UINT *)&t->results[2 * SLOT_SIZE] + index * 6;
        const Value *expected = t->model[3].Values[index];

        ok(!got[0] && got[1] == expected[5].u && got[2] == expected[6].u && !got[3] && !got[4] && got[5] == expected[12].u,
           "split: vertex %u: %u %u %u %u %u %u\n", index, got[0], got[1], got[2], got[3], got[4], got[5]);
    }
    CheckFilled(t, "split", 2, POINTS * strides[2]);
    CheckFilled(t, "split", 3, 0);
    CheckCounters(t, "split", 0, t->model[0].Count, t->model[0].Count);
    CheckCounters(t, "split", 2, t->model[2].Count, t->model[2].Count);
    CheckCounters(t, "split", 3, t->model[3].Count, t->model[3].Count);
    CheckPixels(t, "split", &t->model[0], FALSE);
}

/* Without a declaration the first stream is drawn. */
static void TestNoDeclaration(struct streams_test *t)
{
    static const UINT sizes[SLOTS] = { SLOT_SIZE };

    ModelGeometry(t->model);
    if (!Run(t, "no declaration", geometries[0], first_pixel, NULL, sizes)) return;
    CheckVertices(t, "no declaration", 0, &t->model[0], 0, 4, 0);
    CheckPixels(t, "no declaration", &t->model[0], TRUE);
}

static void TestInstances(struct streams_test *t)
{
    static const UINT sizes[SLOTS] = { SLOT_SIZE, SLOT_SIZE }, strides[] = { 6 * 4, 13 * 4 };
    static const D3D12_SO_DECLARATION_ENTRY entries[] =
    {
        { 0, "SV_Position", 0, 0, 4, 0 },
        { 0, "A", 0, 0, 2, 0 },
        { 1, "D", 0, 0, 4, 1 },
        { 1, "E", 0, 0, 4, 1 },
        { 1, "P", 0, 0, 4, 1 },
        { 1, "SV_PrimitiveID", 0, 0, 1, 1 },
    };
    const D3D12_STREAM_OUTPUT_DESC output = { entries, ARRAYSIZE(entries), strides, ARRAYSIZE(strides), 0 };

    ModelInstances(t->model);
    if (!Run(t, "instances", instances, first_pixel, &output, sizes)) return;
    CheckVertices(t, "instances", 0, &t->model[0], 0, 6, MAX_VERTICES);
    CheckVertices(t, "instances", 1, &t->model[1], 0, 13, MAX_VERTICES);
    CheckCounters(t, "instances", 0, t->model[0].Count, t->model[0].Count);
    CheckCounters(t, "instances", 1, t->model[1].Count, t->model[1].Count);
    CheckPixels(t, "instances", &t->model[0], FALSE);
}

/* Two streams of 32 registers each, declared one component at a time and each register backwards. */
static void TestWide(struct streams_test *t)
{
    static const UINT sizes[SLOTS] = { SLOT_SIZE, SLOT_SIZE }, strides[] = { WIDE_VALUES * 4, WIDE_VALUES * 4 };
    static D3D12_SO_DECLARATION_ENTRY entries[2 * WIDE_VALUES];
    const D3D12_STREAM_OUTPUT_DESC output = { entries, ARRAYSIZE(entries), strides, ARRAYSIZE(strides), D3D12_SO_NO_RASTERIZED_STREAM };

    for (UINT i = 0; i < ARRAYSIZE(entries); ++i)
        entries[i] = { i / WIDE_VALUES, "W", i % WIDE_VALUES / 4, (BYTE)(3 - i % 4), 1, (BYTE)(i / WIDE_VALUES) };
    if (!Run(t, "wide", wide, none, &output, sizes)) return;
    for (UINT stream = 0; stream < 2; ++stream)
    {
        for (UINT i = 0; i < SLOT_SIZE / sizeof(UINT); ++i)
        {
            const UINT got = ((const UINT *)&t->results[stream * SLOT_SIZE])[i];

            ok(got == i / WIDE_VALUES * 1000 + stream * 500 + (i % WIDE_VALUES ^ 3), "wide: stream %u, vertex %u, value %u is %u\n",
               stream, i / WIDE_VALUES, i % WIDE_VALUES, got);
        }
        CheckFilled(t, "wide", stream, SLOT_SIZE);
        CheckCounters(t, "wide", stream, POINTS, POINTS);
    }
}

START_TEST(so_streams)
{
    static struct streams_test t;

    if (Init(&t))
    {
        for (UINT stream = 0; stream < STREAMS; ++stream)
            TestAllStreams(&t, stream, TRUE, FALSE);
        TestAllStreams(&t, 0, FALSE, FALSE);
        TestAllStreams(&t, 1, TRUE, TRUE);
        TestSplit(&t);
        TestNoDeclaration(&t);
        TestInstances(&t);
        TestWide(&t);
        ok(t.context.device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", t.context.device->GetDeviceRemovedReason());
    }
    if (t.queries) t.queries->Release();
    if (t.views) t.views->Release();
    if (t.target) t.target->Release();
    if (t.readback) t.readback->Release();
    if (t.zeros) t.zeros->Release();
    if (t.filled) t.filled->Release();
    if (t.data) t.data->Release();
    if (t.root) t.root->Release();
    d3d12_test_destroy(&t.context);
}
