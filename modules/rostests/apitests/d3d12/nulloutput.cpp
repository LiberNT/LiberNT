/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Device creation methods given no output or no description return without dereferencing it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"

static void TestCommandObjects(ID3D12Device *device)
{
    D3D12_COMMAND_SIGNATURE_DESC signature = {};
    D3D12_INDIRECT_ARGUMENT_DESC argument = {};
    D3D12_COMMAND_QUEUE_DESC queue = {};
    D3D12_QUERY_HEAP_DESC query = {};
    ID3D12CommandAllocator *allocator = NULL;
    ID3D12Device4 *device4 = NULL;
    ID3D12Fence *fence;
    HRESULT hr;

    queue.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    hr = device->CreateCommandQueue(&queue, __uuidof(ID3D12CommandQueue), NULL);
    ok(hr == E_UNEXPECTED, "command queue: %#lx\n", hr);
    hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), NULL);
    ok(hr == E_UNEXPECTED, "command allocator: %#lx\n", hr);

    hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator),
            reinterpret_cast<void **>(&allocator));
    ok(hr == S_OK, "CreateCommandAllocator: %#lx\n", hr);
    if (allocator)
    {
        hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator, NULL,
                __uuidof(ID3D12GraphicsCommandList), NULL);
        ok(hr == E_UNEXPECTED, "command list: %#lx\n", hr);
        allocator->Release();
    }
    if (SUCCEEDED(device->QueryInterface(__uuidof(ID3D12Device4), reinterpret_cast<void **>(&device4))))
    {
        hr = device4->CreateCommandList1(0, D3D12_COMMAND_LIST_TYPE_DIRECT, D3D12_COMMAND_LIST_FLAG_NONE,
                __uuidof(ID3D12GraphicsCommandList), NULL);
        ok(hr == E_UNEXPECTED, "closed command list: %#lx\n", hr);
        device4->Release();
    }

    query.Type = D3D12_QUERY_HEAP_TYPE_OCCLUSION;
    query.Count = 1;
    hr = device->CreateQueryHeap(&query, __uuidof(ID3D12QueryHeap), NULL);
    ok(hr == E_UNEXPECTED, "query heap: %#lx\n", hr);

    argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW;
    signature.ByteStride = sizeof(D3D12_DRAW_ARGUMENTS);
    signature.NumArgumentDescs = 1;
    signature.pArgumentDescs = &argument;
    hr = device->CreateCommandSignature(&signature, NULL, __uuidof(ID3D12CommandSignature), NULL);
    ok(hr == E_UNEXPECTED, "command signature: %#lx\n", hr);

    hr = device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), NULL);
    ok(hr == S_FALSE, "fence: %#lx\n", hr);
    hr = device->CreateFence(0, static_cast<D3D12_FENCE_FLAGS>(8), __uuidof(ID3D12Fence), NULL);
    ok(hr == E_INVALIDARG, "fence with flag 8: %#lx\n", hr);
    fence = reinterpret_cast<ID3D12Fence *>(1);
    hr = device->CreateFence(0, static_cast<D3D12_FENCE_FLAGS>(0x80), __uuidof(ID3D12Fence),
            reinterpret_cast<void **>(&fence));
    ok(hr == E_INVALIDARG, "fence with flag 0x80: %#lx\n", hr);
    ok(fence == reinterpret_cast<ID3D12Fence *>(1), "fence with flag 0x80: output %p\n", fence);
}

static void TestMemoryObjects(ID3D12Device *device)
{
    D3D12_DESCRIPTOR_HEAP_DESC descriptors = {};
    D3D12_HEAP_PROPERTIES properties = {};
    D3D12_RESOURCE_DESC buffer = {};
    D3D12_HEAP_DESC heap = {};
    ID3D12Heap *placement = NULL;
    HRESULT hr;

    heap.SizeInBytes = 65536;
    heap.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    hr = device->CreateHeap(&heap, __uuidof(ID3D12Heap), NULL);
    ok(hr == S_FALSE, "heap: %#lx\n", hr);
    heap.Alignment = 4096;
    hr = device->CreateHeap(&heap, __uuidof(ID3D12Heap), NULL);
    ok(hr == E_INVALIDARG, "heap with 4K alignment: %#lx\n", hr);
    heap.Alignment = 0;
    heap.SizeInBytes = 1ull << 40;
    hr = device->CreateHeap(&heap, __uuidof(ID3D12Heap), NULL);
    ok(hr == S_FALSE, "1 TiB heap: %#lx\n", hr);
    heap.SizeInBytes = 65536;

    buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    buffer.Width = 256;
    buffer.Height = 1;
    buffer.DepthOrArraySize = 1;
    buffer.MipLevels = 1;
    buffer.SampleDesc.Count = 1;
    buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    hr = device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_COMMON, NULL,
            __uuidof(ID3D12Resource), NULL);
    ok(hr == S_FALSE, "committed buffer: %#lx\n", hr);
    buffer.Width = 0;
    hr = device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_COMMON, NULL,
            __uuidof(ID3D12Resource), NULL);
    ok(hr == E_INVALIDARG, "empty committed buffer: %#lx\n", hr);
    buffer.Width = 256;

    hr = device->CreateHeap(&heap, __uuidof(ID3D12Heap), reinterpret_cast<void **>(&placement));
    ok(hr == S_OK, "CreateHeap: %#lx\n", hr);
    if (placement)
    {
        hr = device->CreatePlacedResource(placement, 0, &buffer, D3D12_RESOURCE_STATE_COMMON, NULL,
                __uuidof(ID3D12Resource), NULL);
        ok(hr == E_UNEXPECTED, "placed buffer: %#lx\n", hr);
        placement->Release();
    }

    descriptors.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    descriptors.NumDescriptors = 4;
    hr = device->CreateDescriptorHeap(&descriptors, __uuidof(ID3D12DescriptorHeap), NULL);
    ok(hr == S_FALSE, "descriptor heap: %#lx\n", hr);
    descriptors.NumDescriptors = 0;
    hr = device->CreateDescriptorHeap(&descriptors, __uuidof(ID3D12DescriptorHeap), NULL);
    ok(hr == S_FALSE, "empty descriptor heap: %#lx\n", hr);
}

static void TestPipelineObjects(ID3D12Device *device)
{
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline = {};
    D3D12_PIPELINE_STATE_STREAM_DESC stream = {};
    D3D12_ROOT_SIGNATURE_DESC root = {};
    ID3D12RootSignature *signature = NULL;
    ID3D12Device2 *device2 = NULL;
    ID3DBlob *blob = NULL;
    HRESULT hr;

    root.Flags = D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS;
    hr = D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, NULL);
    ok(hr == S_OK, "D3D12SerializeRootSignature: %#lx\n", hr);
    if (FAILED(hr)) return;
    hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), __uuidof(ID3D12RootSignature),
            NULL);
    ok(hr == S_FALSE, "root signature: %#lx\n", hr);
    hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), __uuidof(ID3D12RootSignature),
            reinterpret_cast<void **>(&signature));
    ok(hr == S_OK, "CreateRootSignature: %#lx\n", hr);
    hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), __uuidof(ID3D12RootSignature),
            NULL);
    ok(hr == S_FALSE, "root signature already created: %#lx\n", hr);
    blob->Release();
    if (!signature) return;

    pipeline.pRootSignature = signature;
    pipeline.VS.pShaderBytecode = vs_fullscreen_code;
    pipeline.VS.BytecodeLength = vs_fullscreen_code_size;
    pipeline.PS.pShaderBytecode = ps_green_code;
    pipeline.PS.BytecodeLength = ps_green_code_size;
    pipeline.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pipeline.SampleMask = UINT_MAX;
    pipeline.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pipeline.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pipeline.RasterizerState.DepthClipEnable = TRUE;
    pipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pipeline.NumRenderTargets = 1;
    pipeline.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    pipeline.SampleDesc.Count = 1;
    hr = device->CreateGraphicsPipelineState(&pipeline, __uuidof(ID3D12PipelineState), NULL);
    ok(hr == S_FALSE, "graphics pipeline state: %#lx\n", hr);

    if (SUCCEEDED(device->QueryInterface(__uuidof(ID3D12Device2), reinterpret_cast<void **>(&device2))))
    {
        hr = device2->CreatePipelineState(&stream, __uuidof(ID3D12PipelineState), NULL);
        ok(hr == E_INVALIDARG, "pipeline state stream: %#lx\n", hr);
        device2->Release();
    }
    signature->Release();
}

static void TestMissingDescriptions(ID3D12Device *device)
{
    D3D12_HEAP_PROPERTIES properties = {};
    D3D12_RESOURCE_DESC buffer = {};
    D3D12_HEAP_DESC heap_desc = {};
    ID3D12Heap *heap = NULL;
    void *out;
    HRESULT hr;

    out = NULL;
    hr = device->CreateCommandQueue(NULL, __uuidof(ID3D12CommandQueue), &out);
    ok(hr == E_INVALIDARG && !out, "command queue without a description: %#lx\n", hr);

    buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    buffer.Width = 256;
    buffer.Height = 1;
    buffer.DepthOrArraySize = 1;
    buffer.MipLevels = 1;
    buffer.SampleDesc.Count = 1;
    buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    hr = device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, NULL, D3D12_RESOURCE_STATE_COMMON, NULL,
            __uuidof(ID3D12Resource), &out);
    ok(hr == E_INVALIDARG && !out, "committed resource without a description: %#lx\n", hr);
    hr = device->CreateReservedResource(NULL, D3D12_RESOURCE_STATE_COMMON, NULL, __uuidof(ID3D12Resource), &out);
    ok(hr == E_INVALIDARG && !out, "reserved resource without a description: %#lx\n", hr);

    heap_desc.SizeInBytes = 65536;
    heap_desc.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap_desc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    hr = device->CreateHeap(&heap_desc, __uuidof(ID3D12Heap), reinterpret_cast<void **>(&heap));
    ok(hr == S_OK, "CreateHeap: %#lx\n", hr);
    if (heap)
    {
        hr = device->CreatePlacedResource(heap, 0, NULL, D3D12_RESOURCE_STATE_COMMON, NULL, __uuidof(ID3D12Resource),
                &out);
        ok(hr == E_INVALIDARG && !out, "placed resource without a description: %#lx\n", hr);
        heap->Release();
    }
    hr = device->CreatePlacedResource(NULL, 0, &buffer, D3D12_RESOURCE_STATE_COMMON, NULL, __uuidof(ID3D12Resource),
            &out);
    ok(hr == E_INVALIDARG && !out, "placed resource without a heap: %#lx\n", hr);
}

START_TEST(nulloutput)
{
    ID3D12Device *device;

    if (!(device = d3d12_test_create_device())) return;
    TestCommandObjects(device);
    TestMemoryObjects(device);
    TestPipelineObjects(device);
    TestMissingDescriptions(device);
    ok(device->GetDeviceRemovedReason() == S_OK, "device removed\n");
    device->Release();
}
