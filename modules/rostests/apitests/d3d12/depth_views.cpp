/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for reading the depth and stencil planes through shader views
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>

#define SIZE 16u

static const char shader_source[] =
    "#if SAMPLES > 1\n"
    "Texture2DMS<float4> depths : register(t0); Texture2DMS<uint4> stencils : register(t1);\n"
    "#define POSITION int2(5, 3), SAMPLES - 1\n"
    "#else\n"
    "Texture2D<float4> depths : register(t0); Texture2D<uint4> stencils : register(t1);\n"
    "#define POSITION int3(5, 3, 0)\n"
    "#endif\n"
    "RWByteAddressBuffer results : register(u0);\n"
    "[numthreads(1, 1, 1)] void cs()\n"
    "{\n"
    "    results.Store4(0, asuint(depths.Load(POSITION)));\n"
    "    results.Store4(16, stencils.Load(POSITION));\n"
    "}\n";

struct view_case
{
    const char *name;
    DXGI_FORMAT format, depth, stencil;
    UINT mapping;
    FLOAT depths[4];
    UINT stencils[4];
};

#define DEFAULT_MAPPING D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING
#define TURNED_MAPPING D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(3, 2, 1, 0)

static const struct view_case cases[] =
{
    { "D16", DXGI_FORMAT_D16_UNORM, DXGI_FORMAT_R16_UNORM, DXGI_FORMAT_UNKNOWN, DEFAULT_MAPPING, { 1, 0, 0, 1 } },
    { "D32", DXGI_FORMAT_D32_FLOAT, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_UNKNOWN, DEFAULT_MAPPING, { 1, 0, 0, 1 } },
    { "D24S8", DXGI_FORMAT_D24_UNORM_S8_UINT, DXGI_FORMAT_R24_UNORM_X8_TYPELESS, DXGI_FORMAT_X24_TYPELESS_G8_UINT,
      DEFAULT_MAPPING, { 1, 0, 0, 1 }, { 0, 0x5a, 0, 1 } },
    { "D32S8", DXGI_FORMAT_D32_FLOAT_S8X24_UINT, DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS, DXGI_FORMAT_X32_TYPELESS_G8X24_UINT,
      DEFAULT_MAPPING, { 1, 0, 0, 1 }, { 0, 0x5a, 0, 1 } },
    { "D24S8 turned", DXGI_FORMAT_D24_UNORM_S8_UINT, DXGI_FORMAT_R24_UNORM_X8_TYPELESS, DXGI_FORMAT_X24_TYPELESS_G8_UINT,
      TURNED_MAPPING, { 1, 0, 0, 1 }, { 1, 0, 0x5a, 0 } },
    { "D32S8 turned", DXGI_FORMAT_D32_FLOAT_S8X24_UINT, DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS,
      DXGI_FORMAT_X32_TYPELESS_G8X24_UINT, TURNED_MAPPING, { 1, 0, 0, 1 }, { 1, 0, 0x5a, 0 } },
};

struct view_test
{
    struct d3d12_test_context context;
    ID3D12RootSignature *root;
    ID3D12PipelineState *pipelines[2];
    ID3D12DescriptorHeap *dsv_heap, *srv_heap;
    ID3D12Resource *results, *readback;
};

static ID3D12PipelineState *CreatePipeline(struct view_test *t, const char *samples)
{
    const D3D_SHADER_MACRO macros[] = { { "SAMPLES", samples }, { NULL, NULL } };
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {};
    ID3D12PipelineState *pipeline = NULL;
    ID3DBlob *code = NULL;
    HRESULT hr;

    hr = D3DCompile(shader_source, sizeof(shader_source) - 1, NULL, macros, NULL, "cs", "cs_5_0", 0, 0, &code, NULL);
    ok(hr == S_OK, "shader for %s samples: %#lx\n", samples, hr);
    if (FAILED(hr)) return NULL;
    desc.pRootSignature = t->root;
    desc.CS.pShaderBytecode = code->GetBufferPointer();
    desc.CS.BytecodeLength = code->GetBufferSize();
    hr = t->context.device->CreateComputePipelineState(&desc, __uuidof(ID3D12PipelineState),
        reinterpret_cast<void **>(&pipeline));
    ok(hr == S_OK, "pipeline for %s samples: %#lx\n", samples, hr);
    code->Release();
    return pipeline;
}

static ID3D12Resource *CreateBuffer(struct view_test *t, D3D12_HEAP_TYPE type, D3D12_RESOURCE_FLAGS flags,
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

static BOOL Init(struct view_test *t)
{
    D3D12_DESCRIPTOR_HEAP_DESC dsv_desc = { D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1 };
    D3D12_DESCRIPTOR_HEAP_DESC srv_desc = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 2, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE };
    D3D12_DESCRIPTOR_RANGE range = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2 };
    D3D12_ROOT_PARAMETER parameters[2] = {};
    D3D12_ROOT_SIGNATURE_DESC root_desc = { RTL_NUMBER_OF(parameters), parameters };
    ID3DBlob *blob = NULL;
    HRESULT hr;

    if (!d3d12_test_init(&t->context)) return FALSE;
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[0].DescriptorTable.NumDescriptorRanges = 1;
    parameters[0].DescriptorTable.pDescriptorRanges = &range;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    hr = D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, NULL);
    ok(hr == S_OK, "root signature blob: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    hr = t->context.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
        __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&t->root));
    ok(hr == S_OK, "root signature: %#lx\n", hr);
    blob->Release();
    if (FAILED(hr)) return FALSE;
    hr = t->context.device->CreateDescriptorHeap(&dsv_desc, __uuidof(ID3D12DescriptorHeap),
        reinterpret_cast<void **>(&t->dsv_heap));
    ok(hr == S_OK, "depth view heap: %#lx\n", hr);
    hr = t->context.device->CreateDescriptorHeap(&srv_desc, __uuidof(ID3D12DescriptorHeap),
        reinterpret_cast<void **>(&t->srv_heap));
    ok(hr == S_OK, "shader view heap: %#lx\n", hr);
    t->pipelines[0] = CreatePipeline(t, "1");
    t->pipelines[1] = CreatePipeline(t, "4");
    t->results = CreateBuffer(t, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    t->readback = CreateBuffer(t, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    return t->dsv_heap && t->srv_heap && t->pipelines[0] && t->pipelines[1] && t->results && t->readback;
}

static void CreateView(struct view_test *t, ID3D12Resource *texture, DXGI_FORMAT format, UINT mapping, UINT samples, UINT plane)
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle = t->srv_heap->GetCPUDescriptorHandleForHeapStart();
    D3D12_SHADER_RESOURCE_VIEW_DESC desc = {};

    handle.ptr += plane * t->context.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    desc.Format = format ? format : DXGI_FORMAT_R8_UINT;
    desc.Shader4ComponentMapping = mapping;
    desc.ViewDimension = samples > 1 ? D3D12_SRV_DIMENSION_TEXTURE2DMS : D3D12_SRV_DIMENSION_TEXTURE2D;
    if (samples == 1)
    {
        desc.Texture2D.MipLevels = 1;
        desc.Texture2D.PlaneSlice = format ? plane : 0;
    }
    t->context.device->CreateShaderResourceView(format ? texture : NULL, &desc, handle);
}

static void TestViews(struct view_test *t, const struct view_case *test, UINT samples)
{
    const FLOAT depth = 0.75f;
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_CLEAR_FLAGS flags = D3D12_CLEAR_FLAG_DEPTH;
    D3D12_DEPTH_STENCIL_VIEW_DESC view = {};
    D3D12_RESOURCE_DESC desc = {};
    ID3D12GraphicsCommandList *list = t->context.list;
    ID3D12Resource *texture = NULL;
    struct { FLOAT depths[4]; UINT stencils[4]; } *data;
    HRESULT hr;

    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = desc.Height = SIZE;
    desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.Format = test->format;
    desc.SampleDesc.Count = samples;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    hr = t->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_DEPTH_WRITE,
        NULL, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&texture));
    ok(hr == S_OK, "%s with %u samples: %#lx\n", test->name, samples, hr);
    if (FAILED(hr)) return;
    view.Format = test->format;
    view.ViewDimension = samples > 1 ? D3D12_DSV_DIMENSION_TEXTURE2DMS : D3D12_DSV_DIMENSION_TEXTURE2D;
    t->context.device->CreateDepthStencilView(texture, &view, t->dsv_heap->GetCPUDescriptorHandleForHeapStart());
    CreateView(t, texture, test->depth, DEFAULT_MAPPING, samples, 0);
    CreateView(t, texture, test->stencil, test->mapping, samples, 1);

    if (test->stencil) flags = flags | D3D12_CLEAR_FLAG_STENCIL;
    list->ClearDepthStencilView(t->dsv_heap->GetCPUDescriptorHandleForHeapStart(), flags, depth, 0x5a, 0, NULL);
    d3d12_test_transition(list, texture, D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    list->SetDescriptorHeaps(1, &t->srv_heap);
    list->SetComputeRootSignature(t->root);
    list->SetPipelineState(t->pipelines[samples > 1]);
    list->SetComputeRootDescriptorTable(0, t->srv_heap->GetGPUDescriptorHandleForHeapStart());
    list->SetComputeRootUnorderedAccessView(1, t->results->GetGPUVirtualAddress());
    list->Dispatch(1, 1, 1);
    d3d12_test_transition(list, t->results, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(t->readback, 0, t->results, 0, sizeof(*data));
    d3d12_test_transition(list, t->results, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    if (d3d12_test_execute(&t->context, list, D3D12_TEST_WAIT))
    {
        hr = t->readback->Map(0, NULL, reinterpret_cast<void **>(&data));
        ok(hr == S_OK, "%s with %u samples: Map %#lx\n", test->name, samples, hr);
        for (UINT i = 0; SUCCEEDED(hr) && i < RTL_NUMBER_OF(data->depths); ++i)
        {
            const FLOAT expected = i ? test->depths[i] : depth, error = data->depths[i] - expected;

            ok(error > -0.0001f && error < 0.0001f, "%s with %u samples: depth channel %u is %f, expected %f\n", test->name,
                samples, i, data->depths[i], expected);
            ok(data->stencils[i] == test->stencils[i], "%s with %u samples: stencil channel %u is %#x, expected %#x\n",
                test->name, samples, i, data->stencils[i], test->stencils[i]);
        }
        if (SUCCEEDED(hr)) t->readback->Unmap(0, NULL);
        ok((hr = t->context.allocator->Reset()) == S_OK, "allocator Reset %#lx\n", hr);
        ok((hr = list->Reset(t->context.allocator, NULL)) == S_OK, "list Reset %#lx\n", hr);
    }
    else ok(0, "%s with %u samples: the list did not complete\n", test->name, samples);
    texture->Release();
}

static void RunViews(void *)
{
    struct view_test t = {};

    if (Init(&t))
        for (UINT i = 0; i < RTL_NUMBER_OF(cases) * 2; ++i)
            if (SUCCEEDED(t.context.device->GetDeviceRemovedReason())) TestViews(&t, &cases[i / 2], i % 2 ? 4 : 1);
    if (t.readback) t.readback->Release();
    if (t.results) t.results->Release();
    for (UINT i = 0; i < RTL_NUMBER_OF(t.pipelines); ++i)
        if (t.pipelines[i]) t.pipelines[i]->Release();
    if (t.srv_heap) t.srv_heap->Release();
    if (t.dsv_heap) t.dsv_heap->Release();
    if (t.root) t.root->Release();
    if (t.context.device) d3d12_test_destroy(&t.context);
}

START_TEST(depth_views)
{
    d3d12_test_bounded("depth views", RunViews, NULL, D3D12_TEST_BUDGET);
}
