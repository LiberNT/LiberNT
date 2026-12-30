/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Resource and heap creation check sizes, resource flags, texture states, clear values and nodes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"

static HRESULT Create(ID3D12Device *device, const D3D12_HEAP_PROPERTIES *heap, const D3D12_RESOURCE_DESC *desc,
        UINT state, const D3D12_CLEAR_VALUE *clear)
{
    ID3D12Resource *resource = NULL;
    HRESULT hr;

    hr = device->CreateCommittedResource(heap, D3D12_HEAP_FLAG_NONE, desc, static_cast<D3D12_RESOURCE_STATES>(state),
            clear, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&resource));
    ok((resource != NULL) == SUCCEEDED(hr), "resource %p, hr %#lx\n", resource, hr);
    if (resource) resource->Release();
    return hr;
}

static void FillTexture(D3D12_RESOURCE_DESC *desc, DXGI_FORMAT format, UINT flags)
{
    memset(desc, 0, sizeof(*desc));
    desc->Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc->Width = 32;
    desc->Height = 32;
    desc->DepthOrArraySize = 1;
    desc->MipLevels = 1;
    desc->Format = format;
    desc->SampleDesc.Count = 1;
    desc->Flags = static_cast<D3D12_RESOURCE_FLAGS>(flags);
}

static void TestAllocationInfo(ID3D12Device *device)
{
    static const struct
    {
        const char *name;
        UINT64 width;
        UINT height;
        UINT16 mips;
        BOOL valid;
    }
    tests[] =
    {
        { "zero width", 0, 32, 1, FALSE },
        { "zero height", 32, 0, 1, FALSE },
        { "more mip levels than the chain", 32, 32, 7, TRUE },
    };
    D3D12_RESOURCE_ALLOCATION_INFO info;
    D3D12_RESOURCE_DESC desc;

    for (UINT i = 0; i < ARRAYSIZE(tests); ++i)
    {
        FillTexture(&desc, DXGI_FORMAT_R8G8B8A8_UNORM, 0);
        desc.Width = tests[i].width;
        desc.Height = tests[i].height;
        desc.MipLevels = tests[i].mips;
        info = device->GetResourceAllocationInfo(0, 1, &desc);
        if (tests[i].valid)
            ok(info.SizeInBytes && info.SizeInBytes != ~0ull, "%s: size %I64u\n", tests[i].name, info.SizeInBytes);
        else
            ok(info.SizeInBytes == ~0ull, "%s: size %I64u\n", tests[i].name, info.SizeInBytes);
        ok(info.Alignment == D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT, "%s: alignment %I64u\n", tests[i].name,
                info.Alignment);
    }
    FillTexture(&desc, DXGI_FORMAT_R8G8B8A8_UNORM, 0);
    info = device->GetResourceAllocationInfo(0, 1, &desc);
    ok(info.SizeInBytes && info.SizeInBytes != ~0ull, "valid texture: size %I64u\n", info.SizeInBytes);
}

static void TestLayoutRules(ID3D12Device *device)
{
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layouts[2];
    D3D12_RESOURCE_ALLOCATION_INFO info;
    D3D12_FEATURE_DATA_FORMAT_SUPPORT support = {};
    D3D12_RESOURCE_DESC desc;
    UINT64 total;
    HRESULT hr;

    /* Row-major textures need a cross-adapter heap, but their layout can be queried anywhere. */
    FillTexture(&desc, DXGI_FORMAT_R8G8B8A8_UNORM, 0);
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, NULL,
            __uuidof(ID3D12Resource), NULL);
    ok(hr == E_INVALIDARG, "row-major texture in a default heap: %#lx\n", hr);
    info = device->GetResourceAllocationInfo(0, 1, &desc);
    ok(info.SizeInBytes && info.SizeInBytes != ~0ull, "row-major texture: size %I64u\n", info.SizeInBytes);
    desc.MipLevels = 2;
    info = device->GetResourceAllocationInfo(0, 1, &desc);
    ok(info.SizeInBytes == ~0ull, "row-major texture with two mip levels: size %I64u\n", info.SizeInBytes);

    /* 4:2:0 textures need an even width and height. */
    support.Format = DXGI_FORMAT_NV12;
    if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support)))
            || !(support.Support1 & D3D12_FORMAT_SUPPORT1_TEXTURE2D))
    {
        skip("NV12 textures are not supported\n");
        return;
    }
    FillTexture(&desc, DXGI_FORMAT_NV12, 0);
    desc.Width = 64;
    desc.Height = 64;
    hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, NULL,
            __uuidof(ID3D12Resource), NULL);
    ok(hr == S_FALSE, "even NV12 texture: %#lx\n", hr);
    desc.Width = 65;
    desc.Height = 65;
    hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, NULL,
            __uuidof(ID3D12Resource), NULL);
    ok(hr == E_INVALIDARG, "odd NV12 texture: %#lx\n", hr);
    total = 0;
    device->GetCopyableFootprints(&desc, 0, 2, 0, layouts, NULL, NULL, &total);
    ok(total == ~0ull, "odd NV12 footprints: total %I64u\n", total);
    info = device->GetResourceAllocationInfo(0, 1, &desc);
    ok(info.SizeInBytes == ~0ull, "odd NV12 texture: size %I64u\n", info.SizeInBytes);
    desc.Width = 64;
    hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, NULL,
            __uuidof(ID3D12Resource), NULL);
    ok(hr == E_INVALIDARG, "NV12 texture with an odd height: %#lx\n", hr);

    /* Both planes of a planar texture use twice the texture data pitch alignment. */
    for (UINT i = 0; i < 3; ++i)
    {
        static const UINT widths[] = { 2, 514, 640 }, pitches[] = { 512, 1024, 1024 };

        desc.Width = widths[i];
        desc.Height = 64;
        memset(layouts, 0, sizeof(layouts));
        device->GetCopyableFootprints(&desc, 0, 2, 0, layouts, NULL, NULL, &total);
        ok(layouts[0].Footprint.RowPitch == pitches[i] && layouts[1].Footprint.RowPitch == pitches[i],
                "NV12 width %u: pitches %u %u\n", widths[i], layouts[0].Footprint.RowPitch, layouts[1].Footprint.RowPitch);
        ok(layouts[1].Offset == 64ull * pitches[i], "NV12 width %u: chroma offset %I64u\n", widths[i], layouts[1].Offset);
        ok(total == 64ull * pitches[i] + 31ull * pitches[i] + ((widths[i] + 1) / 2) * 2,
                "NV12 width %u: total %I64u\n", widths[i], total);
    }
}

START_TEST(resdesc)
{
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_RESOURCE_DESC buffer = {}, texture;
    D3D12_CLEAR_VALUE clear = {};
    D3D12_HEAP_DESC heap_desc = {};
    ID3D12Heap *placed_heap;
    ID3D12Device *device;
    HRESULT hr;

    if (!(device = d3d12_test_create_device())) return;
    buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    buffer.Width = 0;
    buffer.Height = 1;
    buffer.DepthOrArraySize = 1;
    buffer.MipLevels = 1;
    buffer.SampleDesc.Count = 1;
    buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    hr = Create(device, &heap, &buffer, D3D12_RESOURCE_STATE_COMMON, NULL);
    ok(hr == E_INVALIDARG, "empty buffer: %#lx\n", hr);
    buffer.Width = 256;
    hr = Create(device, &heap, &buffer, D3D12_RESOURCE_STATE_COMMON, NULL);
    ok(hr == S_OK, "small buffer: %#lx\n", hr);

    FillTexture(&texture, DXGI_FORMAT_R8G8B8A8_UNORM, 0);
    texture.Width = 0;
    hr = Create(device, &heap, &texture, D3D12_RESOURCE_STATE_COMMON, NULL);
    ok(hr == E_INVALIDARG, "texture without width: %#lx\n", hr);
    FillTexture(&texture, DXGI_FORMAT_R8G8B8A8_UNORM, 0);
    texture.Height = 0;
    hr = Create(device, &heap, &texture, D3D12_RESOURCE_STATE_COMMON, NULL);
    ok(hr == E_INVALIDARG, "texture without height: %#lx\n", hr);
    FillTexture(&texture, DXGI_FORMAT_R8G8B8A8_UNORM, 0x200);
    hr = Create(device, &heap, &texture, D3D12_RESOURCE_STATE_COMMON, NULL);
    ok(hr == E_INVALIDARG, "resource flag 0x200: %#lx\n", hr);
    FillTexture(&texture, DXGI_FORMAT_R8G8B8A8_UNORM, 0x8000);
    hr = Create(device, &heap, &texture, D3D12_RESOURCE_STATE_COMMON, NULL);
    ok(hr == E_INVALIDARG, "resource flag 0x8000: %#lx\n", hr);
    FillTexture(&texture, DXGI_FORMAT_R8G8B8A8_UNORM,
            static_cast<UINT>(D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
    hr = Create(device, &heap, &texture, D3D12_RESOURCE_STATE_COMMON, NULL);
    ok(hr == E_INVALIDARG, "render target and depth stencil: %#lx\n", hr);

    FillTexture(&texture, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    hr = Create(device, &heap, &texture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, NULL);
    ok(hr == S_OK, "unordered access texture: %#lx\n", hr);
    FillTexture(&texture, DXGI_FORMAT_R8G8B8A8_UNORM, 0);
    hr = Create(device, &heap, &texture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, NULL);
    ok(hr == E_INVALIDARG, "unordered access without the flag: %#lx\n", hr);
    hr = Create(device, &heap, &texture, D3D12_RESOURCE_STATE_DEPTH_READ, NULL);
    ok(hr == E_INVALIDARG, "depth read without the flag: %#lx\n", hr);
    hr = Create(device, &heap, &texture, D3D12_RESOURCE_STATE_INDEX_BUFFER, NULL);
    ok(hr == E_INVALIDARG, "texture as index buffer: %#lx\n", hr);
    hr = Create(device, &heap, &texture, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, NULL);
    ok(hr == S_OK, "shader resource texture: %#lx\n", hr);
    FillTexture(&texture, DXGI_FORMAT_D32_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
    hr = Create(device, &heap, &texture, D3D12_RESOURCE_STATE_DEPTH_READ, NULL);
    ok(hr == S_OK, "depth read: %#lx\n", hr);
    hr = Create(device, &heap, &texture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, NULL);
    ok(hr == E_INVALIDARG, "depth texture in unordered access: %#lx\n", hr);

    clear.Format = DXGI_FORMAT_D32_FLOAT;
    clear.DepthStencil.Depth = 0.5f;
    hr = Create(device, &heap, &texture, D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear);
    ok(hr == S_OK, "depth clear value: %#lx\n", hr);
    clear.DepthStencil.Depth = 1.5f;
    hr = Create(device, &heap, &texture, D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear);
    ok(hr == E_INVALIDARG, "depth clear value past 1: %#lx\n", hr);
    clear.DepthStencil.Depth = -0.5f;
    hr = Create(device, &heap, &texture, D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear);
    ok(hr == E_INVALIDARG, "negative depth clear value: %#lx\n", hr);

    FillTexture(&texture, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
    memset(&clear, 0, sizeof(clear));
    clear.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    hr = Create(device, &heap, &texture, D3D12_RESOURCE_STATE_RENDER_TARGET, &clear);
    ok(hr == S_OK, "colour clear value: %#lx\n", hr);
    clear.Format = DXGI_FORMAT_R32_FLOAT;
    hr = Create(device, &heap, &texture, D3D12_RESOURCE_STATE_RENDER_TARGET, &clear);
    ok(hr == E_INVALIDARG, "clear value of another family: %#lx\n", hr);
    FillTexture(&texture, DXGI_FORMAT_R16G16B16A16_FLOAT, 0);
    clear.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    hr = Create(device, &heap, &texture, D3D12_RESOURCE_STATE_COMMON, &clear);
    ok(hr == E_INVALIDARG, "clear value without a target flag: %#lx\n", hr);
    FillTexture(&texture, DXGI_FORMAT_R16G16B16A16_TYPELESS, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
    clear.Format = DXGI_FORMAT_R16G16B16A16_UNORM;
    hr = Create(device, &heap, &texture, D3D12_RESOURCE_STATE_RENDER_TARGET, &clear);
    ok(hr == S_OK, "typeless resource, typed clear value: %#lx\n", hr);
    clear.Format = DXGI_FORMAT_R16G16B16A16_TYPELESS;
    hr = Create(device, &heap, &texture, D3D12_RESOURCE_STATE_RENDER_TARGET, &clear);
    ok(hr == E_INVALIDARG, "typeless clear value: %#lx\n", hr);

    buffer.Width = 256;
    heap.CreationNodeMask = 1;
    heap.VisibleNodeMask = 1;
    hr = Create(device, &heap, &buffer, D3D12_RESOURCE_STATE_COMMON, NULL);
    ok(hr == S_OK, "node 1: %#lx\n", hr);
    heap.CreationNodeMask = 2;
    heap.VisibleNodeMask = 2;
    hr = Create(device, &heap, &buffer, D3D12_RESOURCE_STATE_COMMON, NULL);
    ok(hr == E_INVALIDARG, "node 2: %#lx\n", hr);
    heap.CreationNodeMask = 1;
    heap.VisibleNodeMask = 3;
    hr = Create(device, &heap, &buffer, D3D12_RESOURCE_STATE_COMMON, NULL);
    ok(hr == E_INVALIDARG, "visible on a missing node: %#lx\n", hr);
    hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_COMMON, NULL,
            __uuidof(ID3D12Resource), NULL);
    ok(hr == S_FALSE, "visible on a missing node without an output: %#lx\n", hr);
    heap_desc.SizeInBytes = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    heap_desc.Properties = heap;
    hr = device->CreateHeap(&heap_desc, __uuidof(ID3D12Heap), NULL);
    ok(hr == S_FALSE, "heap visible on a missing node without an output: %#lx\n", hr);
    placed_heap = NULL;
    hr = device->CreateHeap(&heap_desc, __uuidof(ID3D12Heap), reinterpret_cast<void **>(&placed_heap));
    ok(hr == E_INVALIDARG, "heap visible on a missing node: %#lx\n", hr);
    if (placed_heap) placed_heap->Release();
    heap.CreationNodeMask = 0;
    heap.VisibleNodeMask = 2;
    hr = Create(device, &heap, &buffer, D3D12_RESOURCE_STATE_COMMON, NULL);
    ok(hr == E_INVALIDARG, "visible only on a missing node: %#lx\n", hr);
    hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_COMMON, NULL,
            __uuidof(ID3D12Resource), NULL);
    ok(hr == E_INVALIDARG, "visible only on a missing node without an output: %#lx\n", hr);
    heap_desc.Properties = heap;
    hr = device->CreateHeap(&heap_desc, __uuidof(ID3D12Heap), NULL);
    ok(hr == E_INVALIDARG, "heap visible only on a missing node without an output: %#lx\n", hr);

    TestAllocationInfo(device);
    TestLayoutRules(device);
    hr = device->GetDeviceRemovedReason();
    ok(hr == S_OK, "removed reason %#lx\n", hr);
    device->Release();
}
