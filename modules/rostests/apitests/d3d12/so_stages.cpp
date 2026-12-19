/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stream output, tessellation modes and their statistics queries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>
#include <math.h>

#define SO_DATA_SIZE 8192u
#define SO_RECYCLED_PIPELINES 128u
#define SO_FILLED_OFFSET 0u
#define SO_STATISTICS_OFFSET 256u
#define SO_PIPELINE_OFFSET 512u
#define SO_SAMPLES_OFFSET 768u
#define SO_READBACK_SIZE (SO_DATA_SIZE + 1024u)

struct so_vertex
{
    float position[4];
    float tag[2];
};

struct so_result
{
    UINT64 filled;
    D3D12_QUERY_DATA_SO_STATISTICS statistics;
    D3D12_QUERY_DATA_PIPELINE_STATISTICS pipeline;
    UINT64 samples;
    struct so_vertex vertices[SO_DATA_SIZE / sizeof(struct so_vertex)];
};

struct so_context
{
    struct d3d12_test_context base;
    ID3D12RootSignature *root_signature;
    ID3D12QueryHeap *so_queries;
    ID3D12QueryHeap *pipeline_queries;
    ID3D12QueryHeap *occlusion_queries;
    ID3D12Resource *target;
    ID3D12Resource *data;
    ID3D12Resource *filled;
    ID3D12Resource *upload;
    ID3D12Resource *readback;
};

struct so_case
{
    const char *name;
    const char *hull;
    float factor;
    UINT corners;
    UINT primitives;
    float area;
};

static const char so_source[] =
    "cbuffer factors : register(b0) { float factor; };\n"
    "struct point_t { float4 position : SV_Position; float2 tag : TAG; };\n"
    "struct constants { float e[4] : SV_TessFactor; float i[2] : SV_InsideTessFactor; };\n"
    "point_t vs(uint id : SV_VertexID)\n"
    "{\n"
    "    point_t o;\n"
    "    o.position = float4((id & 1) ? 1 : -1, (id & 2) ? -1 : 1, 0, 1);\n"
    "    o.tag = float2(id, 7);\n"
    "    return o;\n"
    "}\n"
    "constants patch()\n"
    "{\n"
    "    constants c;\n"
    "    c.e[0] = c.e[1] = c.e[2] = c.e[3] = factor;\n"
    "    c.i[0] = c.i[1] = factor;\n"
    "    return c;\n"
    "}\n"
    "#define HULL(name, part, topology) [domain(\"quad\")] [partitioning(part)] [outputtopology(topology)] \\\n"
    "    [outputcontrolpoints(4)] [patchconstantfunc(\"patch\")] \\\n"
    "    point_t name(InputPatch<point_t, 4> p, uint id : SV_OutputControlPointID) { return p[id]; }\n"
    "HULL(hs_integer, \"integer\", \"triangle_cw\")\n"
    "HULL(hs_ccw, \"integer\", \"triangle_ccw\")\n"
    "HULL(hs_point, \"integer\", \"point\")\n"
    "HULL(hs_odd, \"fractional_odd\", \"triangle_cw\")\n"
    "HULL(hs_even, \"fractional_even\", \"triangle_cw\")\n"
    "[domain(\"quad\")]\n"
    "point_t ds(constants c, float2 uv : SV_DomainLocation, const OutputPatch<point_t, 4> p)\n"
    "{\n"
    "    point_t o;\n"
    "    o.position = lerp(lerp(p[0].position, p[1].position, uv.x), lerp(p[2].position, p[3].position, uv.x), uv.y);\n"
    "    o.tag = uv;\n"
    "    return o;\n"
    "}\n"
    "[maxvertexcount(6)]\n"
    "void gs(triangle point_t p[3], inout TriangleStream<point_t> s)\n"
    "{\n"
    "    for (uint n = 0; n < 2; ++n)\n"
    "    {\n"
    "        for (uint i = 0; i < 3; ++i)\n"
    "        {\n"
    "            point_t o = p[i];\n"
    "            o.tag = float2(n, i);\n"
    "            s.Append(o);\n"
    "        }\n"
    "        s.RestartStrip();\n"
    "    }\n"
    "}\n"
    "float4 ps() : SV_Target { return float4(0, 1, 0, 1); }\n"
    "float4 ps_blue() : SV_Target { return float4(0, 0, 1, 1); }\n";

static ID3D12Resource *CreateSoBuffer(ID3D12Device *device, D3D12_HEAP_TYPE type, UINT size, D3D12_RESOURCE_STATES state)
{
    D3D12_HEAP_PROPERTIES heap = {};
    D3D12_RESOURCE_DESC desc = {};
    ID3D12Resource *resource = NULL;
    HRESULT hr;

    heap.Type = type;
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = size;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, NULL,
            __uuidof(ID3D12Resource), reinterpret_cast<void **>(&resource));
    ok(hr == S_OK, "buffer of heap type %u: %#lx\n", type, hr);
    return resource;
}

static ID3D12QueryHeap *CreateSoQueries(ID3D12Device *device, D3D12_QUERY_HEAP_TYPE type)
{
    D3D12_QUERY_HEAP_DESC desc = { type, 2, 0 };
    ID3D12QueryHeap *heap = NULL;
    HRESULT hr = device->CreateQueryHeap(&desc, __uuidof(ID3D12QueryHeap), reinterpret_cast<void **>(&heap));

    ok(hr == S_OK, "query heap of type %u: %#lx\n", type, hr);
    return heap;
}

static void DestroySo(struct so_context *so)
{
    ok(so->base.device->GetDeviceRemovedReason() == S_OK, "device removed reason %#lx\n",
            so->base.device->GetDeviceRemovedReason());
    if (so->readback) so->readback->Release();
    if (so->upload) so->upload->Release();
    if (so->filled) so->filled->Release();
    if (so->data) so->data->Release();
    if (so->target) so->target->Release();
    if (so->occlusion_queries) so->occlusion_queries->Release();
    if (so->pipeline_queries) so->pipeline_queries->Release();
    if (so->so_queries) so->so_queries->Release();
    if (so->root_signature) so->root_signature->Release();
    d3d12_test_destroy(&so->base);
}

static BOOL InitSo(struct so_context *so)
{
    D3D12_ROOT_SIGNATURE_DESC desc = {};
    D3D12_ROOT_PARAMETER parameter = {};
    ID3D12Device *device;
    ID3DBlob *blob = NULL;
    HRESULT hr;

    ZeroMemory(so, sizeof(*so));
    if (!d3d12_test_init(&so->base)) return FALSE;
    device = so->base.device;
    parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameter.Constants.Num32BitValues = 1;
    desc.NumParameters = 1;
    desc.pParameters = &parameter;
    desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_STREAM_OUTPUT;
    hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, NULL);
    ok(hr == S_OK, "D3D12SerializeRootSignature: %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&so->root_signature));
        ok(hr == S_OK, "CreateRootSignature: %#lx\n", hr);
        blob->Release();
    }
    so->so_queries = CreateSoQueries(device, D3D12_QUERY_HEAP_TYPE_SO_STATISTICS);
    so->pipeline_queries = CreateSoQueries(device, D3D12_QUERY_HEAP_TYPE_PIPELINE_STATISTICS);
    so->occlusion_queries = CreateSoQueries(device, D3D12_QUERY_HEAP_TYPE_OCCLUSION);
    so->target = d3d12_test_create_target(device, DXGI_FORMAT_R8G8B8A8_UNORM);
    so->data = CreateSoBuffer(device, D3D12_HEAP_TYPE_DEFAULT, SO_DATA_SIZE, D3D12_RESOURCE_STATE_COPY_DEST);
    so->filled = CreateSoBuffer(device, D3D12_HEAP_TYPE_DEFAULT, 256, D3D12_RESOURCE_STATE_COPY_DEST);
    so->upload = CreateSoBuffer(device, D3D12_HEAP_TYPE_UPLOAD, SO_READBACK_SIZE, D3D12_RESOURCE_STATE_GENERIC_READ);
    so->readback = CreateSoBuffer(device, D3D12_HEAP_TYPE_READBACK, SO_READBACK_SIZE, D3D12_RESOURCE_STATE_COPY_DEST);
    hr = so->base.list->Close();
    ok(hr == S_OK, "Close: %#lx\n", hr);
    if (so->root_signature && so->so_queries && so->pipeline_queries && so->occlusion_queries && so->target && so->data
            && so->filled && so->upload && so->readback) return TRUE;
    ok(FALSE, "test objects could not be created\n");
    DestroySo(so);
    return FALSE;
}

static ID3D12PipelineState *CreateSoPipeline(struct so_context *so, const char *name, const char *hull, BOOL geometry,
        BOOL capture, UINT rasterized, const char *pixel = "ps")
{
    static const D3D12_SO_DECLARATION_ENTRY entries[] =
    {
        { 0, "SV_Position", 0, 0, 4, 0 },
        { 0, "TAG", 0, 0, 2, 0 },
    };
    static const UINT stride = sizeof(struct so_vertex);
    const char *const names[5] = { "vs", hull, hull ? "ds" : NULL, geometry ? "gs" : NULL, pixel };
    static const char *const profiles[5] = { "vs_5_0", "hs_5_0", "ds_5_0", "gs_5_0", "ps_5_0" };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
    D3D12_SHADER_BYTECODE *const stages[5] = { &desc.VS, &desc.HS, &desc.DS, &desc.GS, &desc.PS };
    ID3D12PipelineState *pipeline = NULL;
    ID3DBlob *code[5] = {};
    HRESULT hr;

    for (UINT i = 0; i < ARRAYSIZE(names); ++i)
    {
        if (!names[i]) continue;
        hr = D3DCompile(so_source, sizeof(so_source) - 1, NULL, NULL, NULL, names[i], profiles[i], 0, 0, &code[i], NULL);
        ok(hr == S_OK, "%s: D3DCompile %s: %#lx\n", name, names[i], hr);
        if (FAILED(hr)) continue;
        stages[i]->pShaderBytecode = code[i]->GetBufferPointer();
        stages[i]->BytecodeLength = code[i]->GetBufferSize();
    }
    desc.pRootSignature = so->root_signature;
    if (capture)
    {
        desc.StreamOutput.pSODeclaration = entries;
        desc.StreamOutput.NumEntries = ARRAYSIZE(entries);
        desc.StreamOutput.pBufferStrides = &stride;
        desc.StreamOutput.NumStrides = 1;
        desc.StreamOutput.RasterizedStream = rasterized;
    }
    desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    desc.SampleMask = ~0u;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.RasterizerState.DepthClipEnable = TRUE;
    desc.PrimitiveTopologyType = hull ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH : D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    hr = so->base.device->CreateGraphicsPipelineState(&desc, __uuidof(ID3D12PipelineState),
            reinterpret_cast<void **>(&pipeline));
    ok(hr == S_OK, "%s: CreateGraphicsPipelineState: %#lx\n", name, hr);
    for (UINT i = 0; i < ARRAYSIZE(code); ++i)
        if (code[i]) code[i]->Release();
    return pipeline;
}

static BOOL DrawSo(struct so_context *so, const char *name, ID3D12PipelineState *pipeline, BOOL patches, float factor,
        UINT draws, UINT filled, UINT view_size, BOOL rebind, struct so_result *result)
{
    static const FLOAT black[4] = {};
    ID3D12GraphicsCommandList *list = so->base.list;
    D3D12_STREAM_OUTPUT_BUFFER_VIEW view;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv;
    BOOL complete;
    BYTE *map;
    UINT bits;
    HRESULT hr;

    ZeroMemory(result, sizeof(*result));
    hr = so->upload->Map(0, NULL, reinterpret_cast<void **>(&map));
    ok(hr == S_OK, "%s: Map upload: %#lx\n", name, hr);
    if (FAILED(hr)) return FALSE;
    ZeroMemory(map, SO_READBACK_SIZE);
    CopyMemory(map + SO_DATA_SIZE, &filled, sizeof(filled));
    so->upload->Unmap(0, NULL);

    hr = so->base.allocator->Reset();
    ok(hr == S_OK, "%s: allocator Reset: %#lx\n", name, hr);
    hr = list->Reset(so->base.allocator, NULL);
    ok(hr == S_OK, "%s: list Reset: %#lx\n", name, hr);
    if (FAILED(hr)) return FALSE;

    CopyMemory(&bits, &factor, sizeof(bits));
    rtv = d3d12_test_rtv(&so->base, 0);
    so->base.device->CreateRenderTargetView(so->target, NULL, rtv);
    d3d12_test_bind_target(&so->base, list, 1, &rtv);
    list->ClearRenderTargetView(rtv, black, 0, NULL);
    list->CopyBufferRegion(so->data, 0, so->upload, 0, SO_DATA_SIZE);
    list->CopyBufferRegion(so->filled, 0, so->upload, SO_DATA_SIZE, 256);
    d3d12_test_transition(list, so->data, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_STREAM_OUT);
    d3d12_test_transition(list, so->filled, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_STREAM_OUT);
    list->SetGraphicsRootSignature(so->root_signature);
    list->SetGraphicsRoot32BitConstant(0, bits, 0);
    list->SetPipelineState(pipeline);
    list->IASetPrimitiveTopology(patches ? D3D_PRIMITIVE_TOPOLOGY_4_CONTROL_POINT_PATCHLIST
            : D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    view.BufferLocation = so->data->GetGPUVirtualAddress();
    view.SizeInBytes = view_size;
    view.BufferFilledSizeLocation = so->filled->GetGPUVirtualAddress();
    list->SOSetTargets(0, 1, view_size ? &view : NULL);
    list->BeginQuery(so->so_queries, D3D12_QUERY_TYPE_SO_STATISTICS_STREAM0, 1);
    list->BeginQuery(so->pipeline_queries, D3D12_QUERY_TYPE_PIPELINE_STATISTICS, 1);
    list->BeginQuery(so->occlusion_queries, D3D12_QUERY_TYPE_OCCLUSION, 1);
    for (UINT i = 0; i < draws; ++i)
        list->DrawInstanced(4, 1, 0, 0);
    list->EndQuery(so->occlusion_queries, D3D12_QUERY_TYPE_OCCLUSION, 1);
    list->EndQuery(so->pipeline_queries, D3D12_QUERY_TYPE_PIPELINE_STATISTICS, 1);
    list->EndQuery(so->so_queries, D3D12_QUERY_TYPE_SO_STATISTICS_STREAM0, 1);
    list->SOSetTargets(0, 1, NULL);
    if (rebind) list->SOSetTargets(0, 1, &view);
    d3d12_test_transition(list, so->data, D3D12_RESOURCE_STATE_STREAM_OUT, D3D12_RESOURCE_STATE_COPY_SOURCE);
    d3d12_test_transition(list, so->filled, D3D12_RESOURCE_STATE_STREAM_OUT, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(so->readback, 0, so->data, 0, SO_DATA_SIZE);
    list->CopyBufferRegion(so->readback, SO_DATA_SIZE + SO_FILLED_OFFSET, so->filled, 0, sizeof(UINT64));
    list->ResolveQueryData(so->so_queries, D3D12_QUERY_TYPE_SO_STATISTICS_STREAM0, 1, 1, so->readback,
            SO_DATA_SIZE + SO_STATISTICS_OFFSET);
    list->ResolveQueryData(so->pipeline_queries, D3D12_QUERY_TYPE_PIPELINE_STATISTICS, 1, 1, so->readback,
            SO_DATA_SIZE + SO_PIPELINE_OFFSET);
    list->ResolveQueryData(so->occlusion_queries, D3D12_QUERY_TYPE_OCCLUSION, 1, 1, so->readback,
            SO_DATA_SIZE + SO_SAMPLES_OFFSET);
    d3d12_test_transition(list, so->data, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    d3d12_test_transition(list, so->filled, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    complete = d3d12_test_execute(&so->base, list, D3D12_TEST_WAIT);
    ok(complete, "%s: the draw did not complete\n", name);
    if (!complete) return FALSE;

    hr = so->readback->Map(0, NULL, reinterpret_cast<void **>(&map));
    ok(hr == S_OK, "%s: Map readback: %#lx\n", name, hr);
    if (FAILED(hr)) return FALSE;
    CopyMemory(result->vertices, map, sizeof(result->vertices));
    CopyMemory(&result->filled, map + SO_DATA_SIZE + SO_FILLED_OFFSET, sizeof(result->filled));
    CopyMemory(&result->statistics, map + SO_DATA_SIZE + SO_STATISTICS_OFFSET, sizeof(result->statistics));
    CopyMemory(&result->pipeline, map + SO_DATA_SIZE + SO_PIPELINE_OFFSET, sizeof(result->pipeline));
    CopyMemory(&result->samples, map + SO_DATA_SIZE + SO_SAMPLES_OFFSET, sizeof(result->samples));
    so->readback->Unmap(0, NULL);
    return TRUE;
}

static void CheckCounts(const char *name, const struct so_result *result, UINT filled, UINT written, UINT needed)
{
    ok(static_cast<UINT>(result->filled) == filled, "%s: filled size %u, expected %u\n", name,
            static_cast<UINT>(result->filled), filled);
    ok(result->statistics.NumPrimitivesWritten == written, "%s: %I64u primitives written, expected %u\n", name,
            result->statistics.NumPrimitivesWritten, written);
    ok(result->statistics.PrimitivesStorageNeeded == needed, "%s: %I64u primitives needed, expected %u\n", name,
            result->statistics.PrimitivesStorageNeeded, needed);
}

static void CheckPixel(struct so_context *so, const char *name, DWORD expected)
{
    DWORD texel = ~expected;

    ok(d3d12_test_read_texel(&so->base, so->target, D3D12_RESOURCE_STATE_RENDER_TARGET, 8, 8, &texel),
            "%s: readback failed\n", name);
    ok(texel == expected, "%s: pixel %08lx, expected %08lx\n", name, texel, expected);
}

static float CoveredArea(const struct so_vertex *v, UINT count)
{
    float area = 0.0f;

    for (UINT i = 0; i + 2 < count; i += 3)
        area += ((v[i + 1].position[0] - v[i].position[0]) * (v[i + 2].position[1] - v[i].position[1])
                - (v[i + 2].position[0] - v[i].position[0]) * (v[i + 1].position[1] - v[i].position[1])) / 2.0f;
    return area;
}

static void RunTessellated(struct so_context *so, struct so_result *result)
{
    static const struct so_case cases[] =
    {
        { "one quad", "hs_integer", 1.0f, 3, 2, -4.0f },
        { "integer 2.5", "hs_integer", 2.5f, 3, 18, -4.0f },
        { "counter-clockwise", "hs_ccw", 2.0f, 3, 8, 4.0f },
        { "points", "hs_point", 2.0f, 1, 9, 0.0f },
        { "fractional odd", "hs_odd", 2.0f, 3, 18, -4.0f },
        { "fractional even", "hs_even", 1.0f, 3, 8, -4.0f },
        { "culled", "hs_integer", 0.0f, 3, 0, 0.0f },
    };

    for (UINT i = 0; i < ARRAYSIZE(cases); ++i)
    {
        const struct so_case *test = &cases[i];
        ID3D12PipelineState *pipeline = CreateSoPipeline(so, test->name, test->hull, FALSE, TRUE, 0);
        UINT count = test->primitives * test->corners;

        if (!pipeline) continue;
        if (DrawSo(so, test->name, pipeline, TRUE, test->factor, 1, 0, SO_DATA_SIZE, TRUE, result))
        {
            CheckCounts(test->name, result, count * sizeof(struct so_vertex), test->primitives, test->primitives);
            for (UINT j = 0; j < count; ++j)
            {
                const struct so_vertex *v = &result->vertices[j];

                ok(fabs(v->position[0] - (v->tag[0] * 2 - 1)) < 0.001 && fabs(v->position[1] - (1 - v->tag[1] * 2)) < 0.001
                        && v->position[2] == 0.0f && v->position[3] == 1.0f, "%s: vertex %u at %f,%f,%f,%f for %f,%f\n",
                        test->name, j, v->position[0], v->position[1], v->position[2], v->position[3], v->tag[0], v->tag[1]);
            }
            if (test->corners == 3)
                ok(fabs(CoveredArea(result->vertices, count) - test->area) < 0.001f, "%s: area %f, expected %f\n",
                        test->name, CoveredArea(result->vertices, count), test->area);
            ok(result->pipeline.IAVertices == 4, "%s: %I64u input vertices\n", test->name, result->pipeline.IAVertices);
            ok(result->pipeline.IAPrimitives == 1, "%s: %I64u input primitives\n", test->name, result->pipeline.IAPrimitives);
            ok(result->pipeline.HSInvocations == 1, "%s: %I64u hull shader invocations\n", test->name,
                    result->pipeline.HSInvocations);
            ok(!result->pipeline.DSInvocations == !test->primitives, "%s: %I64u domain shader invocations\n", test->name,
                    result->pipeline.DSInvocations);
            ok(result->pipeline.CInvocations == test->primitives, "%s: %I64u clipped primitives\n", test->name,
                    result->pipeline.CInvocations);
            if (test->corners == 3)
                ok(result->samples == (test->primitives ? D3D12_TEST_SIZE * D3D12_TEST_SIZE : 0), "%s: %I64u samples\n",
                        test->name, result->samples);
        }
        pipeline->Release();
    }
}

static void RunRecycled(void *)
{
    struct so_result *result;
    struct so_context so;

    if (!InitSo(&so)) return;
    result = static_cast<struct so_result *>(HeapAlloc(GetProcessHeap(), 0, sizeof(*result)));
    ok(result != NULL, "out of memory\n");
    for (UINT i = 0; result && i < SO_RECYCLED_PIPELINES; ++i)
    {
        ID3D12PipelineState *pipeline = CreateSoPipeline(&so, "recycled", NULL, FALSE, FALSE, 0, i & 1 ? "ps_blue" : "ps");
        BOOL drawn = pipeline && DrawSo(&so, "recycled", pipeline, FALSE, 0.0f, 1, 0, SO_DATA_SIZE, FALSE, result);

        if (pipeline) pipeline->Release();
        if (!drawn) break;
        CheckPixel(&so, "recycled", i & 1 ? 0xffff0000 : 0xff00ff00);
    }
    if (result) HeapFree(GetProcessHeap(), 0, result);
    DestroySo(&so);
}

static void RunStages(void *)
{
    struct so_result *result;
    struct so_context so;
    ID3D12PipelineState *pipeline;

    if (!InitSo(&so)) return;
    result = static_cast<struct so_result *>(HeapAlloc(GetProcessHeap(), 0, sizeof(*result)));
    if (!result)
    {
        ok(FALSE, "out of memory\n");
        DestroySo(&so);
        return;
    }

    if ((pipeline = CreateSoPipeline(&so, "vertex stage", NULL, FALSE, TRUE, 0)))
    {
        if (DrawSo(&so, "vertex stage", pipeline, FALSE, 0.0f, 1, 0, SO_DATA_SIZE, TRUE, result))
        {
            CheckCounts("vertex stage", result, 6 * sizeof(struct so_vertex), 2, 2);
            for (UINT i = 0; i < 6; ++i)
                ok(result->vertices[i].tag[1] == 7.0f, "vertex stage: vertex %u has tag %f\n", i, result->vertices[i].tag[1]);
            CheckPixel(&so, "vertex stage", 0xff00ff00);
        }
        if (DrawSo(&so, "unbound", pipeline, FALSE, 0.0f, 1, 0, SO_DATA_SIZE, FALSE, result))
            CheckCounts("unbound", result, 6 * sizeof(struct so_vertex), 2, 2);
        if (DrawSo(&so, "no buffer", pipeline, FALSE, 0.0f, 1, 0, 0, FALSE, result))
        {
            CheckCounts("no buffer", result, 0, 0, 2);
            CheckPixel(&so, "no buffer", 0xff00ff00);
        }
        if (DrawSo(&so, "appended", pipeline, FALSE, 0.0f, 2, sizeof(struct so_vertex), SO_DATA_SIZE, TRUE, result))
        {
            CheckCounts("appended", result, 13 * sizeof(struct so_vertex), 4, 4);
            ok(result->vertices[0].tag[1] == 0.0f, "appended: the first vertex was overwritten\n");
            for (UINT i = 1; i < 13; ++i)
                ok(result->vertices[i].tag[1] == 7.0f, "appended: vertex %u has tag %f\n", i, result->vertices[i].tag[1]);
            ok(result->vertices[13].tag[1] == 0.0f, "appended: a vertex was written past the end\n");
        }
        if (DrawSo(&so, "overflow", pipeline, FALSE, 0.0f, 2, 0, 10 * sizeof(struct so_vertex), TRUE, result))
        {
            CheckCounts("overflow", result, 9 * sizeof(struct so_vertex), 3, 4);
            ok(result->vertices[9].tag[1] == 0.0f, "overflow: a vertex was written past the view\n");
        }
        pipeline->Release();
    }
    if ((pipeline = CreateSoPipeline(&so, "capture only", NULL, FALSE, TRUE, D3D12_SO_NO_RASTERIZED_STREAM)))
    {
        if (DrawSo(&so, "capture only", pipeline, FALSE, 0.0f, 1, 0, SO_DATA_SIZE, TRUE, result))
        {
            CheckCounts("capture only", result, 6 * sizeof(struct so_vertex), 2, 2);
            CheckPixel(&so, "capture only", 0);
        }
        pipeline->Release();
    }
    if ((pipeline = CreateSoPipeline(&so, "geometry stage", NULL, TRUE, TRUE, 0)))
    {
        if (DrawSo(&so, "geometry stage", pipeline, FALSE, 0.0f, 1, 0, SO_DATA_SIZE, TRUE, result))
        {
            CheckCounts("geometry stage", result, 12 * sizeof(struct so_vertex), 4, 4);
            for (UINT i = 0; i < 12; ++i)
                ok(result->vertices[i].tag[0] == (i / 3) % 2 && result->vertices[i].tag[1] == i % 3,
                        "geometry stage: vertex %u has tag %f,%f\n", i, result->vertices[i].tag[0], result->vertices[i].tag[1]);
            ok(result->pipeline.GSInvocations == 2, "geometry stage: %I64u invocations\n", result->pipeline.GSInvocations);
            ok(result->pipeline.GSPrimitives == 4, "geometry stage: %I64u primitives\n", result->pipeline.GSPrimitives);
        }
        pipeline->Release();
    }
    if ((pipeline = CreateSoPipeline(&so, "no capture", NULL, FALSE, FALSE, 0)))
    {
        if (DrawSo(&so, "no capture", pipeline, FALSE, 0.0f, 1, 0, SO_DATA_SIZE, TRUE, result))
        {
            CheckCounts("no capture", result, 0, 0, 0);
            CheckPixel(&so, "no capture", 0xff00ff00);
        }
        pipeline->Release();
    }
    RunTessellated(&so, result);

    HeapFree(GetProcessHeap(), 0, result);
    DestroySo(&so);
}

START_TEST(so_stages)
{
    d3d12_test_bounded("stages", RunStages, NULL, D3D12_TEST_BUDGET);
    d3d12_test_bounded("recycled pipelines", RunRecycled, NULL, D3D12_TEST_BUDGET);
}
