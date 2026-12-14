/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for typed loads through unordered access views
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>

#define TEXELS 4u
#define BUFFER_SIZE 4096u

static const char shader_source[] =
    "Texture2D<TYPE> texture_read : register(t0); Buffer<TYPE> buffer_read : register(t1);\n"
    "RWTexture2D<TYPE> texture_load : register(u0); RWBuffer<TYPE> buffer_load : register(u1);\n"
    "RWByteAddressBuffer results : register(u2);\n"
    "[numthreads(4, 1, 1)] void read(uint3 id : SV_DispatchThreadID)\n"
    "{\n"
    "    results.Store4(id.x * 32, asuint(texture_read.Load(int3(id.x, 1, 0))));\n"
    "    results.Store4(id.x * 32 + 16, asuint(buffer_read[id.x]));\n"
    "}\n"
    "[numthreads(4, 1, 1)] void load(uint3 id : SV_DispatchThreadID)\n"
    "{\n"
    "    results.Store4(id.x * 32, asuint(texture_load[uint2(id.x, 1)]));\n"
    "    results.Store4(id.x * 32 + 16, asuint(buffer_load[id.x]));\n"
    "}\n";

enum load_type { LOAD_FLOAT, LOAD_UINT, LOAD_SINT };
enum load_rule { LOAD_REQUIRED, LOAD_ADDITIONAL, LOAD_OPTIONAL };

struct load_case
{
    DXGI_FORMAT format;
    UINT bytes;
    enum load_type type;
    enum load_rule rule;
    const char *name;
};

#define CASE(format, bytes, type, rule) { DXGI_FORMAT_##format, bytes, LOAD_##type, LOAD_##rule, #format }

static const struct load_case cases[] =
{
    CASE(R32_FLOAT, 4, FLOAT, REQUIRED), CASE(R32_UINT, 4, UINT, REQUIRED), CASE(R32_SINT, 4, SINT, REQUIRED),
    CASE(R32G32B32A32_FLOAT, 16, FLOAT, ADDITIONAL), CASE(R32G32B32A32_UINT, 16, UINT, ADDITIONAL),
    CASE(R32G32B32A32_SINT, 16, SINT, ADDITIONAL), CASE(R16G16B16A16_FLOAT, 8, FLOAT, ADDITIONAL),
    CASE(R16G16B16A16_UINT, 8, UINT, ADDITIONAL), CASE(R16G16B16A16_SINT, 8, SINT, ADDITIONAL),
    CASE(R8G8B8A8_UNORM, 4, FLOAT, ADDITIONAL), CASE(R8G8B8A8_UINT, 4, UINT, ADDITIONAL),
    CASE(R8G8B8A8_SINT, 4, SINT, ADDITIONAL), CASE(R16_FLOAT, 2, FLOAT, ADDITIONAL), CASE(R16_UINT, 2, UINT, ADDITIONAL),
    CASE(R16_SINT, 2, SINT, ADDITIONAL), CASE(R8_UNORM, 1, FLOAT, ADDITIONAL), CASE(R8_UINT, 1, UINT, ADDITIONAL),
    CASE(R8_SINT, 1, SINT, ADDITIONAL),
    CASE(R16G16B16A16_UNORM, 8, FLOAT, OPTIONAL), CASE(R16G16B16A16_SNORM, 8, FLOAT, OPTIONAL),
    CASE(R32G32_FLOAT, 8, FLOAT, OPTIONAL), CASE(R32G32_UINT, 8, UINT, OPTIONAL), CASE(R32G32_SINT, 8, SINT, OPTIONAL),
    CASE(R10G10B10A2_UNORM, 4, FLOAT, OPTIONAL), CASE(R10G10B10A2_UINT, 4, UINT, OPTIONAL),
    CASE(R11G11B10_FLOAT, 4, FLOAT, OPTIONAL), CASE(R8G8B8A8_SNORM, 4, FLOAT, OPTIONAL),
    CASE(R16G16_FLOAT, 4, FLOAT, OPTIONAL), CASE(R16G16_UNORM, 4, FLOAT, OPTIONAL), CASE(R16G16_UINT, 4, UINT, OPTIONAL),
    CASE(R16G16_SNORM, 4, FLOAT, OPTIONAL), CASE(R16G16_SINT, 4, SINT, OPTIONAL), CASE(R8G8_UNORM, 2, FLOAT, OPTIONAL),
    CASE(R8G8_UINT, 2, UINT, OPTIONAL), CASE(R8G8_SNORM, 2, FLOAT, OPTIONAL), CASE(R8G8_SINT, 2, SINT, OPTIONAL),
    CASE(R16_UNORM, 2, FLOAT, OPTIONAL), CASE(R16_SNORM, 2, FLOAT, OPTIONAL), CASE(R8_SNORM, 1, FLOAT, OPTIONAL),
    CASE(A8_UNORM, 1, FLOAT, OPTIONAL), CASE(B8G8R8A8_UNORM, 4, FLOAT, OPTIONAL), CASE(B5G6R5_UNORM, 2, FLOAT, OPTIONAL),
    CASE(B5G5R5A1_UNORM, 2, FLOAT, OPTIONAL), CASE(B4G4R4A4_UNORM, 2, FLOAT, OPTIONAL),
};

/* No channel of any format is a NaN or a denormal */
static const BYTE pattern[16 * TEXELS] =
{
    0x12, 0x34, 0x56, 0x3e, 0xfe, 0x21, 0x93, 0xbf, 0x80, 0x45, 0x67, 0x40, 0x7f, 0x5a, 0xa5, 0xc1,
    0x00, 0x3c, 0x80, 0x3f, 0x01, 0x38, 0x29, 0xc2, 0xff, 0x35, 0x11, 0x42, 0x81, 0x31, 0xd2, 0x3d,
    0x66, 0x4b, 0x0c, 0xbe, 0x99, 0x2e, 0xf0, 0x41, 0x40, 0xb5, 0x3a, 0xc0, 0xc0, 0x29, 0x77, 0x3c,
    0xab, 0x48, 0xee, 0x3f, 0x55, 0x33, 0x08, 0xbf, 0x24, 0x2a, 0x9d, 0x43, 0xdb, 0x3e, 0x61, 0xbc,
};

struct load_test
{
    struct d3d12_test_context context;
    ID3D12RootSignature *root;
    ID3D12PipelineState *pipelines[3][2];
    ID3D12DescriptorHeap *heap;
    ID3D12Resource *upload, *source, *results, *readback;
};

static ID3D12PipelineState *CreatePipeline(struct load_test *t, const char *type, const char *entry)
{
    const D3D_SHADER_MACRO macros[] = { { "TYPE", type }, { NULL, NULL } };
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {};
    ID3D12PipelineState *pipeline = NULL;
    ID3DBlob *code = NULL;
    HRESULT hr;

    hr = D3DCompile(shader_source, sizeof(shader_source) - 1, NULL, macros, NULL, entry, "cs_5_0", 0, 0, &code, NULL);
    ok(hr == S_OK, "%s %s shader: %#lx\n", type, entry, hr);
    if (FAILED(hr)) return NULL;
    desc.pRootSignature = t->root;
    desc.CS.pShaderBytecode = code->GetBufferPointer();
    desc.CS.BytecodeLength = code->GetBufferSize();
    hr = t->context.device->CreateComputePipelineState(&desc, __uuidof(ID3D12PipelineState),
        reinterpret_cast<void **>(&pipeline));
    ok(hr == S_OK, "%s %s pipeline: %#lx\n", type, entry, hr);
    code->Release();
    return pipeline;
}

static ID3D12Resource *CreateResource(struct load_test *t, D3D12_HEAP_TYPE type, DXGI_FORMAT format, D3D12_RESOURCE_STATES state)
{
    D3D12_HEAP_PROPERTIES heap = { type };
    D3D12_RESOURCE_DESC desc = {};
    ID3D12Resource *resource = NULL;
    HRESULT hr;

    desc.Dimension = format ? D3D12_RESOURCE_DIMENSION_TEXTURE2D : D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = format ? TEXELS : BUFFER_SIZE;
    desc.Height = format ? 2 : 1;
    desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.Layout = format ? D3D12_TEXTURE_LAYOUT_UNKNOWN : D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (type == D3D12_HEAP_TYPE_DEFAULT) desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    hr = t->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, NULL,
        __uuidof(ID3D12Resource), reinterpret_cast<void **>(&resource));
    ok(hr == S_OK, "resource of format %u in heap type %u: %#lx\n", format, type, hr);
    return resource;
}

static BOOL Init(struct load_test *t)
{
    static const char *const types[] = { "float4", "uint4", "int4" };
    D3D12_DESCRIPTOR_HEAP_DESC heap = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 4, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE };
    D3D12_DESCRIPTOR_RANGE ranges[2] = { { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2 }, { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 2 } };
    D3D12_ROOT_PARAMETER parameters[2] = {};
    D3D12_ROOT_SIGNATURE_DESC root = { RTL_NUMBER_OF(parameters), parameters };
    ID3DBlob *blob = NULL;
    BYTE *data = NULL;
    HRESULT hr;

    if (!d3d12_test_init(&t->context)) return FALSE;
    ranges[1].OffsetInDescriptorsFromTableStart = 2;
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[0].DescriptorTable.NumDescriptorRanges = RTL_NUMBER_OF(ranges);
    parameters[0].DescriptorTable.pDescriptorRanges = ranges;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    parameters[1].Descriptor.ShaderRegister = 2;
    hr = D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, NULL);
    ok(hr == S_OK, "root signature blob: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    hr = t->context.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
        __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&t->root));
    ok(hr == S_OK, "root signature: %#lx\n", hr);
    blob->Release();
    if (FAILED(hr)) return FALSE;
    hr = t->context.device->CreateDescriptorHeap(&heap, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&t->heap));
    ok(hr == S_OK, "descriptor heap: %#lx\n", hr);
    for (UINT i = 0; i < RTL_NUMBER_OF(types); ++i)
        if (!(t->pipelines[i][0] = CreatePipeline(t, types[i], "read"))
            || !(t->pipelines[i][1] = CreatePipeline(t, types[i], "load"))) return FALSE;
    t->upload = CreateResource(t, D3D12_HEAP_TYPE_UPLOAD, DXGI_FORMAT_UNKNOWN, D3D12_RESOURCE_STATE_GENERIC_READ);
    t->source = CreateResource(t, D3D12_HEAP_TYPE_DEFAULT, DXGI_FORMAT_UNKNOWN, D3D12_RESOURCE_STATE_COMMON);
    t->results = CreateResource(t, D3D12_HEAP_TYPE_DEFAULT, DXGI_FORMAT_UNKNOWN, D3D12_RESOURCE_STATE_COMMON);
    t->readback = CreateResource(t, D3D12_HEAP_TYPE_READBACK, DXGI_FORMAT_UNKNOWN, D3D12_RESOURCE_STATE_COPY_DEST);
    if (!t->heap || !t->upload || !t->source || !t->results || !t->readback) return FALSE;
    hr = t->upload->Map(0, NULL, reinterpret_cast<void **>(&data));
    ok(hr == S_OK, "upload Map: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    memcpy(data, pattern, sizeof(pattern));
    memcpy(data + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT, pattern, sizeof(pattern));
    t->upload->Unmap(0, NULL);
    return TRUE;
}

static void CreateViews(struct load_test *t, ID3D12Resource *texture, DXGI_FORMAT format, BOOL buffers)
{
    ID3D12Resource *buffer = buffers ? t->source : NULL;
    const UINT step = t->context.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_CPU_DESCRIPTOR_HANDLE handle = t->heap->GetCPUDescriptorHandleForHeapStart();
    D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
    D3D12_UNORDERED_ACCESS_VIEW_DESC uav = {};

    t->context.device->CreateShaderResourceView(texture, NULL, handle);
    srv.Format = buffers ? format : DXGI_FORMAT_R32_FLOAT;
    srv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Buffer.NumElements = TEXELS;
    handle.ptr += step;
    t->context.device->CreateShaderResourceView(buffer, &srv, handle);
    handle.ptr += step;
    t->context.device->CreateUnorderedAccessView(texture, NULL, NULL, handle);
    uav.Format = buffers ? format : DXGI_FORMAT_R32_FLOAT;
    uav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    uav.Buffer.NumElements = TEXELS;
    handle.ptr += step;
    t->context.device->CreateUnorderedAccessView(buffer, NULL, &uav, handle);
}

static void TestLoad(struct load_test *t, const struct load_case *test, BOOL buffers)
{
    static const D3D12_RESOURCE_STATES read = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    ID3D12GraphicsCommandList *list = t->context.list;
    D3D12_TEXTURE_COPY_LOCATION to = {}, from = {};
    ID3D12Resource *texture;
    UINT *data = NULL;
    HRESULT hr;

    texture = CreateResource(t, D3D12_HEAP_TYPE_DEFAULT, test->format, D3D12_RESOURCE_STATE_COPY_DEST);
    if (!texture) return;
    CreateViews(t, texture, test->format, buffers);
    to.pResource = texture;
    from.pResource = t->upload;
    from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    from.PlacedFootprint.Footprint.Format = test->format;
    from.PlacedFootprint.Footprint.Width = TEXELS;
    from.PlacedFootprint.Footprint.Height = 2;
    from.PlacedFootprint.Footprint.Depth = 1;
    from.PlacedFootprint.Footprint.RowPitch = D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;
    list->CopyTextureRegion(&to, 0, 0, 0, &from, NULL);
    list->CopyBufferRegion(t->source, 0, t->upload, 0, sizeof(pattern));
    list->SetDescriptorHeaps(1, &t->heap);
    list->SetComputeRootSignature(t->root);
    list->SetPipelineState(t->pipelines[test->type][0]);
    list->SetComputeRootDescriptorTable(0, t->heap->GetGPUDescriptorHandleForHeapStart());
    list->SetComputeRootUnorderedAccessView(1, t->results->GetGPUVirtualAddress());

    d3d12_test_transition(list, texture, D3D12_RESOURCE_STATE_COPY_DEST, read);
    d3d12_test_transition(list, t->source, D3D12_RESOURCE_STATE_COPY_DEST, read);
    list->Dispatch(1, 1, 1);
    d3d12_test_transition(list, t->results, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(t->readback, 0, t->results, 0, 32 * TEXELS);
    d3d12_test_transition(list, t->results, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    d3d12_test_transition(list, texture, read, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    d3d12_test_transition(list, t->source, read, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    list->SetPipelineState(t->pipelines[test->type][1]);
    list->Dispatch(1, 1, 1);
    d3d12_test_transition(list, t->results, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(t->readback, 32 * TEXELS, t->results, 0, 32 * TEXELS);
    if (d3d12_test_execute(&t->context, list, D3D12_TEST_WAIT))
    {
        hr = t->readback->Map(0, NULL, reinterpret_cast<void **>(&data));
        ok(hr == S_OK, "%s: Map %#lx\n", test->name, hr);
        for (UINT i = 0; SUCCEEDED(hr) && i < TEXELS; ++i)
        {
            const UINT *sampled = data + 8 * i, *loaded = data + 8 * (TEXELS + i);

            ok(!memcmp(sampled, loaded, 16), "%s: texel %u loads %08x %08x %08x %08x, reads %08x %08x %08x %08x\n",
                test->name, i, loaded[0], loaded[1], loaded[2], loaded[3], sampled[0], sampled[1], sampled[2], sampled[3]);
            ok(!memcmp(sampled + 4, loaded + 4, 16), "%s: element %u loads %08x %08x %08x %08x, reads %08x %08x %08x %08x\n",
                test->name, i, loaded[4], loaded[5], loaded[6], loaded[7], sampled[4], sampled[5], sampled[6], sampled[7]);
            ok(sampled[0] | sampled[1] | sampled[2] | sampled[3], "%s: texel %u reads nothing\n", test->name, i);
        }
        if (SUCCEEDED(hr)) t->readback->Unmap(0, NULL);
        ok((hr = t->context.allocator->Reset()) == S_OK, "allocator Reset %#lx\n", hr);
        ok((hr = list->Reset(t->context.allocator, NULL)) == S_OK, "list Reset %#lx\n", hr);
    }
    else ok(0, "%s: the list did not complete\n", test->name);
    texture->Release();
}

static void RunLoads(void *)
{
    D3D12_FEATURE_DATA_D3D12_OPTIONS options = {};
    struct load_test t = {};

    if (Init(&t))
    {
        t.context.device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options));
        ok(options.TypedUAVLoadAdditionalFormats || !d3d12_test_is_software(t.context.device),
            "no additional typed load formats\n");
        for (UINT i = 0; i < RTL_NUMBER_OF(cases); ++i)
        {
            D3D12_FEATURE_DATA_FORMAT_SUPPORT support = { cases[i].format };
            const BOOL required = cases[i].rule == LOAD_REQUIRED
                || (cases[i].rule == LOAD_ADDITIONAL && options.TypedUAVLoadAdditionalFormats);
            HRESULT hr = t.context.device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support));
            const BOOL loads = !!(support.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD);

            ok(hr == S_OK, "%s: CheckFeatureSupport %#lx\n", cases[i].name, hr);
            ok(loads || !required, "%s: typed loads are not reported: %#x\n", cases[i].name, support.Support2);
            if (!loads && !required) skip("%s has no typed loads\n", cases[i].name);
            else if (SUCCEEDED(t.context.device->GetDeviceRemovedReason()))
                TestLoad(&t, &cases[i], !!(support.Support1 & D3D12_FORMAT_SUPPORT1_BUFFER));
        }
        ok(t.context.device->GetDeviceRemovedReason() == S_OK, "the device was removed\n");
    }
    if (t.readback) t.readback->Release();
    if (t.results) t.results->Release();
    if (t.source) t.source->Release();
    if (t.upload) t.upload->Release();
    for (UINT i = 0; i < RTL_NUMBER_OF(t.pipelines); ++i)
        for (UINT j = 0; j < RTL_NUMBER_OF(t.pipelines[i]); ++j)
            if (t.pipelines[i][j]) t.pipelines[i][j]->Release();
    if (t.heap) t.heap->Release();
    if (t.root) t.root->Release();
    if (t.context.device) d3d12_test_destroy(&t.context);
}

START_TEST(typed_load)
{
    d3d12_test_bounded("typed loads", RunLoads, NULL, D3D12_TEST_BUDGET);
}
