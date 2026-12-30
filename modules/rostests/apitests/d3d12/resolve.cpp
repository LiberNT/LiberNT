/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for resolving multisampled textures by average, minimum and maximum
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>
#include <math.h>

#define SIZE 16u
#define SAMPLES 4u

static const char shader_source[] =
    "cbuffer values : register(b0) { float4 color; uint4 number; float depth; }\n"
    "float4 vs(uint id : SV_VertexID) : SV_Position { return float4(id == 1 ? 3 : -1, id == 2 ? 3 : -1, depth, 1); }\n"
    "float4 ps_float() : SV_Target { return color; }\n"
    "uint4 ps_uint() : SV_Target { return number; }\n"
    "int4 ps_int() : SV_Target { return asint(number); }\n"
    "Texture2DMSArray<float> depths : register(t0); Texture2DMSArray<uint2> stencils : register(t1);\n"
    "RWByteAddressBuffer results : register(u0);\n"
    "[numthreads(1, 1, 1)] void cs() {\n"
    "  for (uint i = 0; i < 4; ++i) results.Store2(i * 8, uint2(asuint(depths.Load(int3(5, 3, 1), i)),\n"
    "    stencils.Load(int3(5, 3, 1), i).g)); }\n";

struct constants
{
    FLOAT color[4];
    UINT number[4];
    FLOAT depth;
};

static const struct constants sample_values[SAMPLES] =
{
    { { 0.2f, 1.0f, 0.0f, 0.6f }, { 7, 0x80000000, 100, 1 }, 0.25f },
    { { 0.4f, 0.0f, -2.0f, 0.6f }, { 3, 2, 101, 1 }, 0.75f },
    { { 0.0f, 0.75f, 3.5f, 0.6f }, { 9, 5, 99, 1 }, 0.5f },
    { { 1.0f, 0.65f, 0.6f, 0.6f }, { 8, 0xffffffff, 98, 1 }, 0.625f },
};
static const UINT stencil_values[SAMPLES] = { 0x40, 0x11, 0x90, 0x22 };

enum shader
{
    SHADER_FLOAT, SHADER_UINT, SHADER_INT, SHADER_DEPTH,
};

struct resolve_case
{
    DXGI_FORMAT format;
    const char *name;
    enum shader shader;
    UINT plane;
    UINT bytes;
    DXGI_FORMAT view;
    const char *average, *minimum, *maximum, *untouched;
    UINT channel_bytes;
};

static const struct resolve_case cases[] =
{
    { DXGI_FORMAT_R8G8B8A8_UNORM, "R8G8B8A8_UNORM", SHADER_FLOAT, 0, 4, DXGI_FORMAT_R8G8B8A8_UNORM, "66996699", "00000099", "ffffff99", "00000000", 1 },
    { DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, "R8G8B8A8_UNORM_SRGB", SHADER_FLOAT, 0, 4, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, "aacca999", "00000099", "ffffff99", "00000000", 1 },
    { DXGI_FORMAT_R16G16B16A16_FLOAT, "R16G16B16A16_FLOAT", SHADER_FLOAT, 0, 8, DXGI_FORMAT_R16G16B16A16_FLOAT, "6636cc383338cc38", "0000000000c0cc38", "003c003c0043cc38", "0000000000000000", 2 },
    { DXGI_FORMAT_R10G10B10A2_UNORM, "R10G10B10A2_UNORM", SHADER_FLOAT, 0, 4, DXGI_FORMAT_R10G10B10A2_UNORM, "99999999", "00000080", "ffffffbf", "00000000" },
    { DXGI_FORMAT_R32_FLOAT, "R32_FLOAT", SHADER_FLOAT, 0, 4, DXGI_FORMAT_R32_FLOAT, "cdcccc3e", "00000000", "0000803f", "00000000", 4 },
    { DXGI_FORMAT_R32G32_UINT, "R32G32_UINT", SHADER_UINT, 0, 8, DXGI_FORMAT_R32G32_UINT, NULL, "0300000002000000", "09000000ffffffff", "0000000000000000" },
    { DXGI_FORMAT_R32G32_SINT, "R32G32_SINT", SHADER_INT, 0, 8, DXGI_FORMAT_R32G32_SINT, NULL, "0300000000000080", "0900000005000000", "0000000000000000" },
    { DXGI_FORMAT_D32_FLOAT, "D32_FLOAT", SHADER_DEPTH, 0, 4, DXGI_FORMAT_R32_FLOAT, NULL, "0000803e", "0000403f", "00000000" },
    { DXGI_FORMAT_D24_UNORM_S8_UINT, "D24_UNORM_S8_UINT depth", SHADER_DEPTH, 0, 4, DXGI_FORMAT_R24_UNORM_X8_TYPELESS, NULL, "00004000", "ffffbf00", "00000000" },
    { DXGI_FORMAT_D24_UNORM_S8_UINT, "D24_UNORM_S8_UINT stencil", SHADER_DEPTH, 1, 1, DXGI_FORMAT_X24_TYPELESS_G8_UINT, NULL, "11", "90", "33" },
    { DXGI_FORMAT_D32_FLOAT_S8X24_UINT, "D32_FLOAT_S8X24_UINT depth", SHADER_DEPTH, 0, 4, DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS, NULL, "0000803e", "0000403f", "00000000" },
    { DXGI_FORMAT_D32_FLOAT_S8X24_UINT, "D32_FLOAT_S8X24_UINT stencil", SHADER_DEPTH, 1, 1, DXGI_FORMAT_X32_TYPELESS_G8X24_UINT, NULL, "11", "90", "33" },
};

struct resolver
{
    struct d3d12_test_context context;
    ID3D12GraphicsCommandList1 *list1;
    ID3D12RootSignature *root;
    ID3D12DescriptorHeap *dsv_heap;
    ID3D12Resource *readback;
    ID3DBlob *vertex, *pixel[3], *compute;
    ID3D12PipelineState *reader;
    ID3D12DescriptorHeap *srv_heap;
    ID3D12Resource *results;
    BOOL partial_depth, software;
};

static BOOL Init(struct resolver *r)
{
    static const char *const names[] = { "ps_float", "ps_uint", "ps_int" };
    D3D12_DESCRIPTOR_HEAP_DESC heap_desc = { D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 2 };
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_READBACK };
    D3D12_DESCRIPTOR_HEAP_DESC srv_desc = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 2, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE };
    D3D12_DESCRIPTOR_RANGE range = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2 };
    D3D12_ROOT_PARAMETER parameters[3] = {};
    D3D12_ROOT_SIGNATURE_DESC root_desc = { RTL_NUMBER_OF(parameters), parameters };
    D3D12_RESOURCE_DESC desc = {};
    D3D12_FEATURE_DATA_D3D12_OPTIONS2 options = {};
    ID3DBlob *blob = NULL;
    HRESULT hr;

    if (!d3d12_test_init(&r->context)) return FALSE;
    r->software = d3d12_test_is_software(r->context.device);
    hr = r->context.list->QueryInterface(__uuidof(ID3D12GraphicsCommandList1), reinterpret_cast<void **>(&r->list1));
    ok(hr == S_OK, "ID3D12GraphicsCommandList1: %#lx\n", hr);
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[0].Constants.Num32BitValues = sizeof(struct constants) / sizeof(UINT);
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[1].DescriptorTable.NumDescriptorRanges = 1;
    parameters[1].DescriptorTable.pDescriptorRanges = &range;
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    hr = D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, NULL);
    ok(hr == S_OK, "root signature blob: %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = r->context.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
            __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&r->root));
        ok(hr == S_OK, "root signature: %#lx\n", hr);
        blob->Release();
    }
    hr = D3DCompile(shader_source, sizeof(shader_source) - 1, NULL, NULL, NULL, "vs", "vs_5_0", 0, 0, &r->vertex, NULL);
    ok(hr == S_OK, "vertex shader: %#lx\n", hr);
    for (UINT i = 0; i < RTL_NUMBER_OF(names); ++i)
    {
        hr = D3DCompile(shader_source, sizeof(shader_source) - 1, NULL, NULL, NULL, names[i], "ps_5_0", 0, 0, &r->pixel[i], NULL);
        ok(hr == S_OK, "%s: %#lx\n", names[i], hr);
    }
    hr = D3DCompile(shader_source, sizeof(shader_source) - 1, NULL, NULL, NULL, "cs", "cs_5_0", 0, 0, &r->compute, NULL);
    ok(hr == S_OK, "cs: %#lx\n", hr);
    hr = r->context.device->CreateDescriptorHeap(&srv_desc, __uuidof(ID3D12DescriptorHeap),
        reinterpret_cast<void **>(&r->srv_heap));
    ok(hr == S_OK, "shader view heap: %#lx\n", hr);
    hr = r->context.device->CreateDescriptorHeap(&heap_desc, __uuidof(ID3D12DescriptorHeap),
        reinterpret_cast<void **>(&r->dsv_heap));
    ok(hr == S_OK, "depth view heap: %#lx\n", hr);
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = 16384;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    hr = r->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
        NULL, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&r->readback));
    ok(hr == S_OK, "readback buffer: %#lx\n", hr);
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    hr = r->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
        NULL, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&r->results));
    ok(hr == S_OK, "results buffer: %#lx\n", hr);
    if (SUCCEEDED(r->context.device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS2, &options, sizeof(options))))
        r->partial_depth = options.ProgrammableSamplePositionsTier != D3D12_PROGRAMMABLE_SAMPLE_POSITIONS_TIER_NOT_SUPPORTED;
    return r->list1 && r->root && r->vertex && r->pixel[0] && r->pixel[1] && r->pixel[2] && r->dsv_heap && r->readback
        && r->compute && r->srv_heap && r->results;
}

static ID3D12Resource *CreateTexture(struct resolver *r, const struct resolve_case *test, UINT samples)
{
    const BOOL depth = test->shader == SHADER_DEPTH;
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_RESOURCE_DESC desc = {};
    ID3D12Resource *texture = NULL;
    HRESULT hr;

    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = desc.Height = SIZE;
    desc.DepthOrArraySize = 2;
    desc.MipLevels = 1;
    desc.Format = test->format;
    desc.SampleDesc.Count = samples;
    desc.Flags = depth ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    hr = r->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
        depth ? D3D12_RESOURCE_STATE_DEPTH_WRITE : D3D12_RESOURCE_STATE_RENDER_TARGET, NULL, __uuidof(ID3D12Resource),
        reinterpret_cast<void **>(&texture));
    ok(hr == S_OK, "%s: texture with %u samples: %#lx\n", test->name, samples, hr);
    return texture;
}

static D3D12_CPU_DESCRIPTOR_HANDLE CreateView(struct resolver *r, const struct resolve_case *test, ID3D12Resource *texture,
    UINT slot, BOOL samples)
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle;

    if (test->shader == SHADER_DEPTH)
    {
        D3D12_DEPTH_STENCIL_VIEW_DESC desc = {};

        handle.ptr = r->dsv_heap->GetCPUDescriptorHandleForHeapStart().ptr
            + slot * r->context.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
        desc.Format = test->format;
        desc.ViewDimension = samples ? D3D12_DSV_DIMENSION_TEXTURE2DMSARRAY : D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
        if (samples) desc.Texture2DMSArray.FirstArraySlice = desc.Texture2DMSArray.ArraySize = 1;
        else desc.Texture2DArray.FirstArraySlice = desc.Texture2DArray.ArraySize = 1;
        r->context.device->CreateDepthStencilView(texture, &desc, handle);
    }
    else
    {
        D3D12_RENDER_TARGET_VIEW_DESC desc = {};

        handle = d3d12_test_rtv(&r->context, slot);
        desc.Format = test->format;
        desc.ViewDimension = samples ? D3D12_RTV_DIMENSION_TEXTURE2DMSARRAY : D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
        if (samples) desc.Texture2DMSArray.FirstArraySlice = desc.Texture2DMSArray.ArraySize = 1;
        else desc.Texture2DArray.FirstArraySlice = desc.Texture2DArray.ArraySize = 1;
        r->context.device->CreateRenderTargetView(texture, &desc, handle);
    }
    return handle;
}

static ID3D12PipelineState *CreatePipeline(struct resolver *r, const struct resolve_case *test, UINT sample)
{
    const BOOL depth = test->shader == SHADER_DEPTH;
    const BOOL stencil = test->format == DXGI_FORMAT_D24_UNORM_S8_UINT || test->format == DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
    ID3D12PipelineState *pipeline = NULL;
    HRESULT hr;

    desc.pRootSignature = r->root;
    desc.VS.pShaderBytecode = r->vertex->GetBufferPointer();
    desc.VS.BytecodeLength = r->vertex->GetBufferSize();
    if (!depth)
    {
        desc.PS.pShaderBytecode = r->pixel[test->shader]->GetBufferPointer();
        desc.PS.BytecodeLength = r->pixel[test->shader]->GetBufferSize();
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = test->format;
    }
    else desc.DSVFormat = test->format;
    desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    desc.SampleMask = 1u << sample;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.DepthStencilState.DepthEnable = depth;
    desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    desc.DepthStencilState.StencilEnable = stencil;
    desc.DepthStencilState.StencilWriteMask = 0xff;
    desc.DepthStencilState.FrontFace.StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    desc.DepthStencilState.FrontFace.StencilFailOp = D3D12_STENCIL_OP_KEEP;
    desc.DepthStencilState.FrontFace.StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
    desc.DepthStencilState.FrontFace.StencilPassOp = D3D12_STENCIL_OP_REPLACE;
    desc.DepthStencilState.BackFace = desc.DepthStencilState.FrontFace;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.SampleDesc.Count = SAMPLES;
    hr = r->context.device->CreateGraphicsPipelineState(&desc, __uuidof(ID3D12PipelineState),
        reinterpret_cast<void **>(&pipeline));
    ok(hr == S_OK, "%s: pipeline %u: %#lx\n", test->name, sample, hr);
    return pipeline;
}

static BOOL Execute(struct resolver *r, const char *name, const char *what)
{
    BOOL done = d3d12_test_execute(&r->context, r->context.list, D3D12_TEST_WAIT);
    HRESULT hr;

    ok(done, "%s %s: the list did not complete\n", name, what);
    hr = r->context.device->GetDeviceRemovedReason();
    ok(hr == S_OK, "%s %s: device removed, %#lx\n", name, what, hr);
    if (!done || FAILED(hr)) return FALSE;
    ok((hr = r->context.allocator->Reset()) == S_OK, "%s: allocator Reset %#lx\n", name, hr);
    ok((hr = r->context.list->Reset(r->context.allocator, NULL)) == S_OK, "%s: list Reset %#lx\n", name, hr);
    return SUCCEEDED(hr);
}

struct plane_case
{
    DXGI_FORMAT format, depth_view, stencil_view;
    const char *name;
};

static const struct plane_case planes[] =
{
    { DXGI_FORMAT_D24_UNORM_S8_UINT, DXGI_FORMAT_R24_UNORM_X8_TYPELESS, DXGI_FORMAT_X24_TYPELESS_G8_UINT, "D24_UNORM_S8_UINT" },
    { DXGI_FORMAT_D32_FLOAT_S8X24_UINT, DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS, DXGI_FORMAT_X32_TYPELESS_G8X24_UINT,
        "D32_FLOAT_S8X24_UINT" },
};

struct sample { FLOAT depth; UINT stencil; };

static ID3D12PipelineState *CreateReader(struct resolver *r)
{
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {};
    ID3D12PipelineState *pipeline = NULL;
    HRESULT hr;

    desc.pRootSignature = r->root;
    desc.CS.pShaderBytecode = r->compute->GetBufferPointer();
    desc.CS.BytecodeLength = r->compute->GetBufferSize();
    hr = r->context.device->CreateComputePipelineState(&desc, __uuidof(ID3D12PipelineState),
        reinterpret_cast<void **>(&pipeline));
    ok(hr == S_OK, "compute pipeline %#lx\n", hr);
    return pipeline;
}

static BOOL ReadSamples(struct resolver *r, const struct plane_case *test, ID3D12Resource *texture, const char *what,
    struct sample samples[SAMPLES])
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle = r->srv_heap->GetCPUDescriptorHandleForHeapStart();
    ID3D12GraphicsCommandList *list = r->context.list;
    D3D12_SHADER_RESOURCE_VIEW_DESC view = {};
    BOOL done;
    void *data;

    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMSARRAY;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Texture2DMSArray.ArraySize = 2;
    view.Format = test->depth_view;
    r->context.device->CreateShaderResourceView(texture, &view, handle);
    handle.ptr += r->context.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    view.Format = test->stencil_view;
    r->context.device->CreateShaderResourceView(texture, &view, handle);
    list->SetDescriptorHeaps(1, &r->srv_heap);
    list->SetComputeRootSignature(r->root);
    list->SetPipelineState(r->reader);
    list->SetComputeRootDescriptorTable(1, r->srv_heap->GetGPUDescriptorHandleForHeapStart());
    list->SetComputeRootUnorderedAccessView(2, r->results->GetGPUVirtualAddress());
    list->Dispatch(1, 1, 1);
    d3d12_test_transition(list, r->results, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(r->readback, 0, r->results, 0, SAMPLES * sizeof(*samples));
    d3d12_test_transition(list, r->results, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    done = Execute(r, test->name, what) && SUCCEEDED(r->readback->Map(0, NULL, &data));
    if (!done) return FALSE;
    memcpy(samples, data, SAMPLES * sizeof(*samples));
    r->readback->Unmap(0, NULL);
    return TRUE;
}

static void CheckSample(const struct plane_case *test, const char *what, UINT index, const struct sample *sample, FLOAT depth,
    UINT stencil)
{
    ok(fabsf(sample->depth - depth) < 0.0001f && sample->stencil == stencil, "%s %s: sample %u is %f %#x, expected %f %#x\n",
        test->name, what, index, sample->depth, sample->stencil, depth, stencil);
}

static void Texel(const BYTE *data, UINT bytes, char *text)
{
    for (UINT i = 0; i < bytes; ++i) sprintf(text + 2 * i, "%02x", data[i]);
}

/* The rounding of an average is left to the driver: one step of a channel is allowed */
static BOOL SameAverage(const BYTE *data, const char *expected, const struct resolve_case *test)
{
    const UINT size = test->channel_bytes ? test->channel_bytes : test->bytes;
    const LONGLONG step = test->channel_bytes ? 1 : 0;

    for (UINT channel = 0; channel < test->bytes / size; ++channel)
    {
        UINT wanted = 0, got = 0, value;

        for (UINT i = 0; i < size; ++i)
        {
            sscanf(expected + 2 * (channel * size + i), "%2x", &value);
            wanted |= value << (8 * i);
            got |= data[channel * size + i] << (8 * i);
        }
        if (static_cast<LONGLONG>(got) - wanted > step || static_cast<LONGLONG>(wanted) - got > step) return FALSE;
    }
    return TRUE;
}

static void Resolve(struct resolver *r, const struct resolve_case *test, ID3D12Resource *samples, ID3D12Resource *target,
    D3D12_CPU_DESCRIPTOR_HANDLE view, D3D12_RESOLVE_MODE mode, const D3D12_RECT *rect, UINT x, UINT y,
    const char *expected, const char *what)
{
    static const FLOAT zero_color[4] = {};
    const BOOL depth = test->shader == SHADER_DEPTH;
    const D3D12_RESOURCE_STATES state = depth ? D3D12_RESOURCE_STATE_DEPTH_WRITE : D3D12_RESOURCE_STATE_RENDER_TARGET;
    const UINT index = 1 + 2 * test->plane;
    D3D12_RECT area = { 0, 0, SIZE, SIZE };
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    D3D12_RESOURCE_DESC desc = target->GetDesc();
    D3D12_TEXTURE_COPY_LOCATION to = {}, from = {};
    UINT64 total;
    UINT wrong = 0;
    BYTE *data;
    char text[33];
    HRESULT hr;

    if (rect)
    {
        area.left = x;
        area.top = y;
        area.right = x + rect->right - rect->left;
        area.bottom = y + rect->bottom - rect->top;
    }
    if (depth) r->context.list->ClearDepthStencilView(view, D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 0.0f, 0x33, 0, NULL);
    else r->context.list->ClearRenderTargetView(view, zero_color, 0, NULL);
    d3d12_test_transition(r->context.list, target, state, D3D12_RESOURCE_STATE_RESOLVE_DEST);
    if (mode == D3D12_RESOLVE_MODE_DECOMPRESS) r->context.list->ResolveSubresource(target, index, samples, index, test->view);
    else r->list1->ResolveSubresourceRegion(target, index, x, y, samples, index, const_cast<D3D12_RECT *>(rect), test->view, mode);
    d3d12_test_transition(r->context.list, target, D3D12_RESOURCE_STATE_RESOLVE_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
    r->context.device->GetCopyableFootprints(&desc, index, 1, 0, &footprint, NULL, NULL, &total);
    to.pResource = r->readback;
    to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint = footprint;
    from.pResource = target;
    from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    from.SubresourceIndex = index;
    r->context.list->CopyTextureRegion(&to, 0, 0, 0, &from, NULL);
    d3d12_test_transition(r->context.list, target, D3D12_RESOURCE_STATE_COPY_SOURCE, state);
    if (!Execute(r, test->name, what)) return;
    hr = r->readback->Map(0, NULL, reinterpret_cast<void **>(&data));
    ok(hr == S_OK, "%s: Map %#lx\n", test->name, hr);
    if (FAILED(hr)) return;
    Texel(data + area.top * footprint.Footprint.RowPitch + area.left * test->bytes, test->bytes, text);
    ok(expected == test->average ? SameAverage(data + area.top * footprint.Footprint.RowPitch + area.left * test->bytes,
        expected, test) : !strcmp(text, expected), "%s %s: got %s, expected %s\n", test->name, what, text, expected);
    for (LONG row = 0; row < static_cast<LONG>(SIZE); ++row)
        for (LONG column = 0; column < static_cast<LONG>(SIZE); ++column)
        {
            const BOOL inside = row >= area.top && row < area.bottom && column >= area.left && column < area.right;
            char texel[33];

            Texel(data + row * footprint.Footprint.RowPitch + column * test->bytes, test->bytes, texel);
            if (strcmp(texel, inside ? text : test->untouched)) ++wrong;
        }
    ok(!wrong, "%s %s: %u texels are wrong\n", test->name, what, wrong);
    r->readback->Unmap(0, NULL);
}

static BOOL TestFormat(struct resolver *r, const struct resolve_case *test)
{
    static const D3D12_RECT rect = { 1, 2, 9, 7 };
    const BOOL depth = test->shader == SHADER_DEPTH;
    const D3D12_VIEWPORT viewport = { 0.0f, 0.0f, SIZE, SIZE, 0.0f, 1.0f };
    const D3D12_RECT scissor = { 0, 0, SIZE, SIZE };
    ID3D12Resource *samples = CreateTexture(r, test, SAMPLES), *target = CreateTexture(r, test, 1);
    ID3D12PipelineState *pipelines[SAMPLES] = {};
    const struct plane_case *planes_of = NULL;
    D3D12_CPU_DESCRIPTOR_HANDLE view, target_view;
    BOOL ready = samples && target;

    for (UINT i = 0; i < RTL_NUMBER_OF(planes); ++i)
        if (planes[i].format == test->format) planes_of = &planes[i];

    for (UINT i = 0; i < SAMPLES; ++i)
        if (!(pipelines[i] = CreatePipeline(r, test, i))) ready = FALSE;
    if (ready)
    {
        view = CreateView(r, test, samples, 0, TRUE);
        target_view = CreateView(r, test, target, 1, FALSE);
        r->context.list->SetGraphicsRootSignature(r->root);
        r->context.list->RSSetViewports(1, &viewport);
        r->context.list->RSSetScissorRects(1, &scissor);
        r->context.list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        r->context.list->OMSetRenderTargets(depth ? 0 : 1, depth ? NULL : &view, FALSE, depth ? &view : NULL);
        for (UINT i = 0; i < SAMPLES; ++i)
        {
            r->context.list->SetPipelineState(pipelines[i]);
            r->context.list->OMSetStencilRef(stencil_values[i]);
            r->context.list->SetGraphicsRoot32BitConstants(0, sizeof(struct constants) / sizeof(UINT), &sample_values[i], 0);
            r->context.list->DrawInstanced(3, 1, 0, 0);
        }
        if (planes_of)
        {
            struct sample drawn[SAMPLES];

            d3d12_test_transition(r->context.list, samples, D3D12_RESOURCE_STATE_DEPTH_WRITE,
                D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            if (ReadSamples(r, planes_of, samples, "drawn", drawn))
                for (UINT i = 0; i < SAMPLES; ++i)
                    CheckSample(planes_of, "drawn", i, &drawn[i], sample_values[i].depth, stencil_values[i]);
        }
        d3d12_test_transition(r->context.list, samples, planes_of ? D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE
            : depth ? D3D12_RESOURCE_STATE_DEPTH_WRITE : D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
        ready = Execute(r, test->name, "drawn");
    }
    if (ready)
    {
        if (test->average)
        {
            Resolve(r, test, samples, target, target_view, D3D12_RESOLVE_MODE_DECOMPRESS, NULL, 0, 0, test->average, "resolved");
            Resolve(r, test, samples, target, target_view, D3D12_RESOLVE_MODE_AVERAGE, &rect, 3, 1, test->average, "average");
        }
        if (test->plane && !r->software) skip("%s: a hardware driver may leave the stencil alone\n", test->name);
        else if (!depth || r->partial_depth)
        {
            Resolve(r, test, samples, target, target_view, D3D12_RESOLVE_MODE_MIN, &rect, 3, 1, test->minimum, "minimum");
            Resolve(r, test, samples, target, target_view, D3D12_RESOLVE_MODE_MAX, &rect, 3, 1, test->maximum, "maximum");
            Resolve(r, test, samples, target, target_view, D3D12_RESOLVE_MODE_MAX, NULL, 0, 0, test->maximum, "whole maximum");
        }
        else skip("%s: depth buffers cannot be resolved\n", test->name);
    }
    for (UINT i = 0; i < SAMPLES; ++i)
        if (pipelines[i]) pipelines[i]->Release();
    if (target) target->Release();
    if (samples) samples->Release();
    return SUCCEEDED(r->context.device->GetDeviceRemovedReason());
}

static void TestPlaneCopy(struct resolver *r, const struct plane_case *test, UINT plane)
{
    const struct resolve_case source = { test->format, test->name, SHADER_DEPTH };
    const D3D12_CLEAR_FLAGS both = D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL;
    const char *what = plane ? "stencil copied" : "depth copied";
    ID3D12Resource *from = CreateTexture(r, &source, SAMPLES), *to = CreateTexture(r, &source, SAMPLES);
    D3D12_TEXTURE_COPY_LOCATION copy_from = {}, copy_to = {};
    struct sample samples[SAMPLES];

    if (from && to)
    {
        r->context.list->ClearDepthStencilView(CreateView(r, &source, from, 0, TRUE), both, 0.75f, 0x5a, 0, NULL);
        r->context.list->ClearDepthStencilView(CreateView(r, &source, to, 1, TRUE), both, 0.25f, 0x11, 0, NULL);
        d3d12_test_transition(r->context.list, from, D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_COPY_SOURCE);
        d3d12_test_transition(r->context.list, to, D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_COPY_DEST);
        copy_from.pResource = from;
        copy_to.pResource = to;
        copy_from.Type = copy_to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        copy_from.SubresourceIndex = copy_to.SubresourceIndex = 1 + 2 * plane;
        r->context.list->CopyTextureRegion(&copy_to, 0, 0, 0, &copy_from, NULL);
        d3d12_test_transition(r->context.list, to, D3D12_RESOURCE_STATE_COPY_DEST,
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        if (ReadSamples(r, test, to, what, samples))
            for (UINT i = 0; i < SAMPLES; ++i) CheckSample(test, what, i, &samples[i], plane ? 0.25f : 0.75f, plane ? 0x5a : 0x11);
    }
    if (to) to->Release();
    if (from) from->Release();
}

static void RunResolve(void *)
{
    struct resolver r = {};
    const BOOL ready = Init(&r) && (r.reader = CreateReader(&r)) != NULL;

    for (UINT i = 0; i < RTL_NUMBER_OF(planes) * 2 && ready; ++i) TestPlaneCopy(&r, &planes[i / 2], i % 2);
    if (ready)
        for (UINT i = 0; i < RTL_NUMBER_OF(cases) && TestFormat(&r, &cases[i]); ++i);
    for (UINT i = 0; i < RTL_NUMBER_OF(r.pixel); ++i)
        if (r.pixel[i]) r.pixel[i]->Release();
    if (r.vertex) r.vertex->Release();
    if (r.compute) r.compute->Release();
    if (r.reader) r.reader->Release();
    if (r.srv_heap) r.srv_heap->Release();
    if (r.results) r.results->Release();
    if (r.readback) r.readback->Release();
    if (r.dsv_heap) r.dsv_heap->Release();
    if (r.root) r.root->Release();
    if (r.list1) r.list1->Release();
    if (r.context.device) d3d12_test_destroy(&r.context);
}

START_TEST(resolve)
{
    d3d12_test_bounded("resolve", RunResolve, NULL, D3D12_TEST_BUDGET);
}
