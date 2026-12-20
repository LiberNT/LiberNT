/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the depth bias, the depth clip and the clamp to the viewport's depth range
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>
#include "depth_rules.h"

#define ROW_PITCH 256u

static const DXGI_FORMAT resource_formats[DEPTH_FORMATS] =
    { DXGI_FORMAT_R16_TYPELESS, DXGI_FORMAT_R24G8_TYPELESS, DXGI_FORMAT_R32_TYPELESS };
static const DXGI_FORMAT view_formats[DEPTH_FORMATS] =
    { DXGI_FORMAT_D16_UNORM, DXGI_FORMAT_D24_UNORM_S8_UINT, DXGI_FORMAT_D32_FLOAT };
static const DXGI_FORMAT copy_formats[DEPTH_FORMATS] =
    { DXGI_FORMAT_R16_TYPELESS, DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_R32_TYPELESS };

struct depth_test
{
    struct d3d12_test_context context;
    ID3D12RootSignature *root;
    ID3D12DescriptorHeap *rtv_heap, *dsv_heap;
    ID3D12Resource *color, *depth[DEPTH_FORMATS], *readback;
    ID3DBlob *vertex, *pixel[2];
};

static ID3DBlob *Compile(const char *entry, const char *profile)
{
    ID3DBlob *code = NULL;
    HRESULT hr;

    hr = D3DCompile(depth_rules_source, sizeof(depth_rules_source) - 1, NULL, NULL, NULL, entry, profile, 0, 0, &code, NULL);
    ok(hr == S_OK, "%s: %#lx\n", entry, hr);
    return code;
}

static ID3D12Resource *CreateTexture(struct depth_test *t, DXGI_FORMAT format, DXGI_FORMAT view, BOOL depth)
{
    const D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_RESOURCE_DESC desc = {};
    D3D12_CLEAR_VALUE clear = {};
    ID3D12Resource *texture = NULL;
    HRESULT hr;

    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = desc.Height = DEPTH_RULES_SIZE;
    desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.Flags = depth ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    clear.Format = view;
    if (!depth) clear.Color[0] = -8;
    hr = t->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
        depth ? D3D12_RESOURCE_STATE_DEPTH_WRITE : D3D12_RESOURCE_STATE_RENDER_TARGET, &clear,
        __uuidof(ID3D12Resource), reinterpret_cast<void **>(&texture));
    ok(hr == S_OK, "texture of format %u: %#lx\n", format, hr);
    return texture;
}

static D3D12_CPU_DESCRIPTOR_HANDLE DepthView(struct depth_test *t, UINT format)
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle = t->dsv_heap->GetCPUDescriptorHandleForHeapStart();

    handle.ptr += format * t->context.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    return handle;
}

static BOOL Init(struct depth_test *t)
{
    const D3D12_DESCRIPTOR_HEAP_DESC rtv_desc = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1 };
    const D3D12_DESCRIPTOR_HEAP_DESC dsv_desc = { D3D12_DESCRIPTOR_HEAP_TYPE_DSV, DEPTH_FORMATS };
    const D3D12_HEAP_PROPERTIES readback = { D3D12_HEAP_TYPE_READBACK };
    D3D12_ROOT_PARAMETER parameter = {};
    D3D12_ROOT_SIGNATURE_DESC root_desc = { 1, &parameter };
    D3D12_RESOURCE_DESC buffer = {};
    ID3DBlob *blob = NULL;
    HRESULT hr;

    if (!d3d12_test_init(&t->context)) return FALSE;
    t->vertex = Compile("vs", "vs_5_0");
    t->pixel[0] = Compile("ps", "ps_5_0");
    t->pixel[1] = Compile("ps_depth", "ps_5_0");
    if (!t->vertex || !t->pixel[0] || !t->pixel[1]) return FALSE;
    parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameter.Constants.Num32BitValues = 4;
    hr = D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, NULL);
    ok(hr == S_OK, "root signature blob: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    hr = t->context.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
        __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&t->root));
    ok(hr == S_OK, "root signature: %#lx\n", hr);
    blob->Release();
    if (FAILED(hr)) return FALSE;
    hr = t->context.device->CreateDescriptorHeap(&rtv_desc, __uuidof(ID3D12DescriptorHeap),
        reinterpret_cast<void **>(&t->rtv_heap));
    ok(hr == S_OK, "target view heap: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    hr = t->context.device->CreateDescriptorHeap(&dsv_desc, __uuidof(ID3D12DescriptorHeap),
        reinterpret_cast<void **>(&t->dsv_heap));
    ok(hr == S_OK, "depth view heap: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    buffer.Width = 2 * ROW_PITCH * DEPTH_RULES_SIZE;
    buffer.Height = buffer.DepthOrArraySize = buffer.MipLevels = 1;
    buffer.SampleDesc.Count = 1;
    buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    hr = t->context.device->CreateCommittedResource(&readback, D3D12_HEAP_FLAG_NONE, &buffer,
        D3D12_RESOURCE_STATE_COPY_DEST, NULL, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&t->readback));
    ok(hr == S_OK, "readback buffer: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    t->color = CreateTexture(t, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT, FALSE);
    if (!t->color) return FALSE;
    t->context.device->CreateRenderTargetView(t->color, NULL, t->rtv_heap->GetCPUDescriptorHandleForHeapStart());
    for (UINT i = 0; i < DEPTH_FORMATS; ++i)
    {
        D3D12_DEPTH_STENCIL_VIEW_DESC view = { view_formats[i], D3D12_DSV_DIMENSION_TEXTURE2D };

        t->depth[i] = CreateTexture(t, resource_formats[i], view_formats[i], TRUE);
        if (!t->depth[i]) return FALSE;
        t->context.device->CreateDepthStencilView(t->depth[i], &view, DepthView(t, i));
    }
    return TRUE;
}

static ID3D12PipelineState *CreatePipeline(struct depth_test *t, UINT index, UINT format, UINT shape)
{
    static const D3D12_PRIMITIVE_TOPOLOGY_TYPE topologies[DEPTH_SHAPES] = { D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
        D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE, D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT };
    ID3DBlob *pixel = t->pixel[depth_cases[index].writes];
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
    ID3D12PipelineState *pipeline = NULL;
    HRESULT hr;

    desc.pRootSignature = t->root;
    desc.VS.pShaderBytecode = t->vertex->GetBufferPointer();
    desc.VS.BytecodeLength = t->vertex->GetBufferSize();
    desc.PS.pShaderBytecode = pixel->GetBufferPointer();
    desc.PS.BytecodeLength = pixel->GetBufferSize();
    desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    desc.SampleMask = ~0u;
    desc.RasterizerState.FillMode = shape == DEPTH_WIRE ? D3D12_FILL_MODE_WIREFRAME : D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.RasterizerState.DepthBias = depth_cases[index].bias;
    desc.RasterizerState.SlopeScaledDepthBias = depth_cases[index].slope_bias;
    desc.RasterizerState.DepthBiasClamp = depth_cases[index].bias_clamp;
    desc.RasterizerState.DepthClipEnable = depth_cases[index].clip;
    desc.DepthStencilState.DepthEnable = TRUE;
    desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    desc.PrimitiveTopologyType = topologies[shape];
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = DXGI_FORMAT_R32_FLOAT;
    desc.DSVFormat = view_formats[format];
    desc.SampleDesc.Count = 1;
    hr = t->context.device->CreateGraphicsPipelineState(&desc, __uuidof(ID3D12PipelineState),
        reinterpret_cast<void **>(&pipeline));
    ok(hr == S_OK, "%s, %s, %s: pipeline %#lx\n", depth_cases[index].name, depth_format_names[format],
        depth_shape_names[shape], hr);
    return pipeline;
}

static void Copy(struct depth_test *t, ID3D12Resource *texture, DXGI_FORMAT format, UINT64 offset)
{
    D3D12_TEXTURE_COPY_LOCATION source = { texture, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX };
    D3D12_TEXTURE_COPY_LOCATION target = { t->readback, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };

    target.PlacedFootprint.Offset = offset;
    target.PlacedFootprint.Footprint.Format = format;
    target.PlacedFootprint.Footprint.Width = target.PlacedFootprint.Footprint.Height = DEPTH_RULES_SIZE;
    target.PlacedFootprint.Footprint.Depth = 1;
    target.PlacedFootprint.Footprint.RowPitch = ROW_PITCH;
    t->context.list->CopyTextureRegion(&target, 0, 0, 0, &source, NULL);
}

static void TestCase(struct depth_test *t, UINT index, UINT format, UINT shape)
{
    static const D3D12_PRIMITIVE_TOPOLOGY topologies[DEPTH_SHAPES] = { D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP,
        D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP, D3D_PRIMITIVE_TOPOLOGY_LINELIST, D3D_PRIMITIVE_TOPOLOGY_POINTLIST };
    static const UINT vertices[DEPTH_SHAPES] = { 4, 4, 2, 1 };
    const struct { float z, slope, written; UINT shape; } constants =
        { depth_cases[index].z, depth_cases[index].slope, depth_cases[index].written, shape };
    const D3D12_VIEWPORT viewport = { 0, 0, DEPTH_RULES_SIZE, DEPTH_RULES_SIZE, depth_cases[index].min_depth,
        depth_cases[index].max_depth };
    const D3D12_RECT scissor = { 0, 0, DEPTH_RULES_SIZE, DEPTH_RULES_SIZE };
    const D3D12_CPU_DESCRIPTOR_HANDLE color = t->rtv_heap->GetCPUDescriptorHandleForHeapStart();
    const D3D12_CPU_DESCRIPTOR_HANDLE depth = DepthView(t, format);
    const FLOAT empty[4] = { -8 };
    ID3D12GraphicsCommandList *list = t->context.list;
    ID3D12PipelineState *pipeline = CreatePipeline(t, index, format, shape);
    BYTE *mapped = NULL;
    HRESULT hr;

    if (!pipeline) return;
    list->SetGraphicsRootSignature(t->root);
    list->SetPipelineState(pipeline);
    list->SetGraphicsRoot32BitConstants(0, 4, &constants, 0);
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);
    list->ClearRenderTargetView(color, empty, 0, NULL);
    list->ClearDepthStencilView(depth, D3D12_CLEAR_FLAG_DEPTH, 0, 0, 0, NULL);
    list->OMSetRenderTargets(1, &color, FALSE, &depth);
    list->IASetPrimitiveTopology(topologies[shape]);
    list->DrawInstanced(vertices[shape], 1, 0, 0);
    d3d12_test_transition(list, t->color, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    d3d12_test_transition(list, t->depth[format], D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_COPY_SOURCE);
    Copy(t, t->color, DXGI_FORMAT_R32_FLOAT, 0);
    Copy(t, t->depth[format], copy_formats[format], ROW_PITCH * DEPTH_RULES_SIZE);
    d3d12_test_transition(list, t->color, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    d3d12_test_transition(list, t->depth[format], D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    if (d3d12_test_execute(&t->context, list, D3D12_TEST_WAIT))
    {
        hr = t->readback->Map(0, NULL, reinterpret_cast<void **>(&mapped));
        ok(hr == S_OK, "map: %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            CheckDepth(index, format, shape, mapped + ROW_PITCH * (DEPTH_RULES_SIZE + 2),
                reinterpret_cast<const float *>(mapped + ROW_PITCH * 2));
            t->readback->Unmap(0, NULL);
        }
        hr = t->context.allocator->Reset();
        ok(hr == S_OK, "allocator reset: %#lx\n", hr);
        hr = list->Reset(t->context.allocator, NULL);
        ok(hr == S_OK, "list reset: %#lx\n", hr);
    }
    pipeline->Release();
}

START_TEST(depth_rules)
{
    struct depth_test t = {};

    if (Init(&t))
    {
        for (UINT format = 0; format < DEPTH_FORMATS; ++format)
            for (UINT shape = 0; shape < DEPTH_SHAPES; ++shape)
                for (UINT index = 0; index < RTL_NUMBER_OF(depth_cases); ++index)
                    TestCase(&t, index, format, shape);
    }
    for (UINT i = 0; i < DEPTH_FORMATS; ++i) if (t.depth[i]) t.depth[i]->Release();
    if (t.color) t.color->Release();
    if (t.readback) t.readback->Release();
    if (t.rtv_heap) t.rtv_heap->Release();
    if (t.dsv_heap) t.dsv_heap->Release();
    if (t.root) t.root->Release();
    if (t.vertex) t.vertex->Release();
    for (UINT i = 0; i < 2; ++i) if (t.pixel[i]) t.pixel[i]->Release();
    if (t.context.device) d3d12_test_destroy(&t.context);
}
