/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     CreateDescriptorHeap checks its description and reports the node it was created on
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"

static void TestDescriptions(ID3D12Device *device)
{
    static const struct
    {
        const char *name;
        UINT type;
        UINT count;
        UINT flags;
        UINT node_mask;
        HRESULT expected;
    }
    tests[] =
    {
        { "views", D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 64, 0, 0, S_OK },
        { "empty views", D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 0, 0, 0, S_OK },
        { "visible views", D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 64, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 1, S_OK },
        { "visible samplers at the limit", D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, 2048,
          D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0, S_OK },
        { "hidden samplers past the limit", D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, 4096, 0, 0, S_OK },
        { "visible render targets", D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 8, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0,
          E_INVALIDARG },
        { "visible depth stencils", D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 8, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0,
          E_INVALIDARG },
        { "visible unknown type", D3D12_DESCRIPTOR_HEAP_TYPE_NUM_TYPES, 8, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0,
          E_INVALIDARG },
        { "unknown flag", D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 8, 0x2, 0, E_INVALIDARG },
        { "unknown flag with visibility", D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 8, 0x3, 0, E_INVALIDARG },
        { "second node", D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 8, 0, 2, E_INVALIDARG },
        { "two nodes", D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 8, 0, 3, E_INVALIDARG },
    };
    D3D12_DESCRIPTOR_HEAP_DESC desc = {}, got;
    ID3D12DescriptorHeap *heap;
    HRESULT hr;

    for (UINT i = 0; i < ARRAYSIZE(tests); ++i)
    {
        desc.Type = static_cast<D3D12_DESCRIPTOR_HEAP_TYPE>(tests[i].type);
        desc.NumDescriptors = tests[i].count;
        desc.Flags = static_cast<D3D12_DESCRIPTOR_HEAP_FLAGS>(tests[i].flags);
        desc.NodeMask = tests[i].node_mask;
        heap = reinterpret_cast<ID3D12DescriptorHeap *>(0xdeadbeef);
        hr = device->CreateDescriptorHeap(&desc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&heap));
        ok(hr == tests[i].expected, "%s: CreateDescriptorHeap returned %#lx\n", tests[i].name, hr);
        if (FAILED(hr))
        {
            ok(heap == NULL, "%s: heap %p\n", tests[i].name, heap);
            continue;
        }
        got = heap->GetDesc();
        ok(got.Type == desc.Type && got.NumDescriptors == desc.NumDescriptors && got.Flags == desc.Flags,
                "%s: description %u %u %#x\n", tests[i].name, got.Type, got.NumDescriptors, got.Flags);
        ok(got.NodeMask == 1, "%s: node mask %#x\n", tests[i].name, got.NodeMask);
        heap->Release();
    }
}

static void TestCapabilityQueries(ID3D12Device *device)
{
    D3D12_DESCRIPTOR_HEAP_DESC desc = {};
    HRESULT hr;

    desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    desc.NumDescriptors = 16;
    hr = device->CreateDescriptorHeap(&desc, __uuidof(ID3D12DescriptorHeap), NULL);
    ok(hr == S_FALSE, "valid description without an output: %#lx\n", hr);
    desc.NodeMask = 2;
    hr = device->CreateDescriptorHeap(&desc, __uuidof(ID3D12DescriptorHeap), NULL);
    ok(hr == S_FALSE, "invalid description without an output: %#lx\n", hr);
    hr = device->CreateDescriptorHeap(NULL, __uuidof(ID3D12DescriptorHeap), NULL);
    ok(hr == S_FALSE, "no description and no output: %#lx\n", hr);
}

static void TestSamplerLimit(ID3D12Device *device)
{
    D3D12_DESCRIPTOR_HEAP_DESC desc = { D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE,
            D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0 };
    D3D12_FEATURE_DATA_D3D12_OPTIONS19 options = {};
    ID3D12DescriptorHeap *heap;
    HRESULT hr;

    if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS19, &options, sizeof(options))))
        desc.NumDescriptors = options.MaxSamplerDescriptorHeapSize;

    heap = NULL;
    hr = device->CreateDescriptorHeap(&desc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&heap));
    ok(hr == S_OK, "%u visible samplers, the reported limit: %#lx\n", desc.NumDescriptors, hr);
    if (heap) heap->Release();

    heap = NULL;
    ++desc.NumDescriptors;
    hr = device->CreateDescriptorHeap(&desc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&heap));
    ok(hr == E_INVALIDARG, "%u visible samplers, past the reported limit: %#lx\n", desc.NumDescriptors, hr);
    if (heap) heap->Release();
}

static void TestIncrements(ID3D12Device *device)
{
    for (UINT type = 0; type < D3D12_DESCRIPTOR_HEAP_TYPE_NUM_TYPES + 2; ++type)
    {
        UINT size = device->GetDescriptorHandleIncrementSize(static_cast<D3D12_DESCRIPTOR_HEAP_TYPE>(type));

        if (type < D3D12_DESCRIPTOR_HEAP_TYPE_NUM_TYPES)
            ok(size != 0, "type %u: increment %u\n", type, size);
        else
            ok(size == 0, "type %u: increment %u\n", type, size);
    }
}

START_TEST(descheap)
{
    ID3D12Device *device;
    HRESULT hr;

    if (!(device = d3d12_test_create_device())) return;
    TestDescriptions(device);
    TestSamplerLimit(device);
    TestCapabilityQueries(device);
    TestIncrements(device);
    hr = device->GetDeviceRemovedReason();
    ok(hr == S_OK, "removed reason %#lx\n", hr);
    device->Release();
}
