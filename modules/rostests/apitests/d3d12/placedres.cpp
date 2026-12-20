/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     CreatePlacedResource checks the offset, the heap alignment and what the heap may hold
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"

#define PAGE D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT

static ID3D12Heap *CreateTestHeap(ID3D12Device *device, UINT flags, UINT64 size, UINT64 alignment)
{
    D3D12_HEAP_DESC desc = {};
    ID3D12Heap *heap = NULL;
    HRESULT hr;

    desc.SizeInBytes = size;
    desc.Alignment = alignment;
    desc.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    desc.Flags = static_cast<D3D12_HEAP_FLAGS>(flags);
    hr = device->CreateHeap(&desc, __uuidof(ID3D12Heap), reinterpret_cast<void **>(&heap));
    ok(hr == S_OK, "CreateHeap(%#x): %#lx\n", flags, hr);
    return heap;
}

static void Check(ID3D12Device *device, ID3D12Heap *heap, UINT64 offset, const D3D12_RESOURCE_DESC *desc, UINT state,
        const char *name, HRESULT expected)
{
    ID3D12Resource *resource = NULL;
    HRESULT hr;

    if (!heap) return;
    hr = device->CreatePlacedResource(heap, offset, desc, static_cast<D3D12_RESOURCE_STATES>(state), NULL,
            __uuidof(ID3D12Resource), reinterpret_cast<void **>(&resource));
    ok(hr == expected, "%s: CreatePlacedResource returned %#lx\n", name, hr);
    ok((resource != NULL) == SUCCEEDED(hr), "%s: resource %p\n", name, resource);
    if (resource) resource->Release();
}

static void TestSmallTextures(ID3D12Device *device, ID3D12Heap *heap, const D3D12_RESOURCE_DESC *desc)
{
    static const struct { UINT width, height; UINT16 layers, mips; } sizes[] = { { 16, 16, 1, 1 }, { 64, 64, 1, 1 }, { 17, 9, 2, 3 } };
    const BOOL software = d3d12_test_is_software(device);

    for (UINT i = 0; i < ARRAYSIZE(sizes); ++i)
    {
        D3D12_RESOURCE_DESC texture = *desc;
        D3D12_RESOURCE_ALLOCATION_INFO info;
        char name[64];

        texture.Width = sizes[i].width;
        texture.Height = sizes[i].height;
        texture.DepthOrArraySize = sizes[i].layers;
        texture.MipLevels = sizes[i].mips;
        info = device->GetResourceAllocationInfo(0, 1, &texture);
        ok(info.Alignment == D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT || (!software && info.Alignment == PAGE),
           "small texture %u: alignment %#I64x\n", i, info.Alignment);
        ok(info.SizeInBytes && info.SizeInBytes <= PAGE && !(info.SizeInBytes % info.Alignment), "small texture %u: size %#I64x\n", i,
           info.SizeInBytes);
        if (info.SizeInBytes > PAGE) continue;
        sprintf(name, "small texture %u at the end", i);
        Check(device, heap, 4 * PAGE - info.SizeInBytes, &texture, D3D12_RESOURCE_STATE_COMMON, name, S_OK);
        if (info.Alignment != D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT) continue;
        sprintf(name, "small texture %u past the end", i);
        Check(device, heap, 4 * PAGE - info.SizeInBytes + info.Alignment, &texture, D3D12_RESOURCE_STATE_COMMON, name, E_INVALIDARG);
    }
}

START_TEST(placedres)
{
    D3D12_RESOURCE_DESC buffer = {}, texture = {}, target;
    ID3D12Heap *buffers, *textures, *targets, *wide;
    ID3D12Device *device;
    HRESULT hr;

    if (!(device = d3d12_test_create_device())) return;
    buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    buffer.Width = 4096;
    buffer.Height = 1;
    buffer.DepthOrArraySize = 1;
    buffer.MipLevels = 1;
    buffer.SampleDesc.Count = 1;
    buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    texture.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texture.Width = 16;
    texture.Height = 16;
    texture.DepthOrArraySize = 1;
    texture.MipLevels = 1;
    texture.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    texture.SampleDesc.Count = 1;
    target = texture;
    target.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

    buffers = CreateTestHeap(device, D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS, 4 * PAGE, 0);
    textures = CreateTestHeap(device, D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES, 4 * PAGE, 0);
    targets = CreateTestHeap(device, D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES, 4 * PAGE, 0);
    wide = CreateTestHeap(device, D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES, D3D12_DEFAULT_MSAA_RESOURCE_PLACEMENT_ALIGNMENT,
            D3D12_DEFAULT_MSAA_RESOURCE_PLACEMENT_ALIGNMENT);

    Check(device, buffers, 0, &buffer, D3D12_RESOURCE_STATE_COMMON, "buffer", S_OK);
    if (buffers)
    {
        hr = device->CreatePlacedResource(buffers, 0, &buffer, D3D12_RESOURCE_STATE_COMMON, NULL,
                __uuidof(ID3D12Resource), NULL);
        ok(hr == E_UNEXPECTED, "buffer without an output: %#lx\n", hr);
        hr = device->CreatePlacedResource(buffers, 512, &buffer, D3D12_RESOURCE_STATE_COMMON, NULL,
                __uuidof(ID3D12Resource), NULL);
        ok(hr == E_INVALIDARG, "unaligned buffer without an output: %#lx\n", hr);
    }
    Check(device, buffers, 3 * PAGE, &buffer, D3D12_RESOURCE_STATE_COMMON, "last buffer", S_OK);
    Check(device, buffers, 512, &buffer, D3D12_RESOURCE_STATE_COMMON, "unaligned buffer", E_INVALIDARG);
    Check(device, buffers, 4 * PAGE, &buffer, D3D12_RESOURCE_STATE_COMMON, "buffer past the end", E_INVALIDARG);
    Check(device, buffers, ~(UINT64)0 - PAGE + 1, &buffer, D3D12_RESOURCE_STATE_COMMON, "wrapping buffer",
            E_INVALIDARG);
    Check(device, buffers, 0, &texture, D3D12_RESOURCE_STATE_COMMON, "texture in a buffer heap", E_INVALIDARG);
    Check(device, targets, 0, &buffer, D3D12_RESOURCE_STATE_COMMON, "buffer in a target heap", E_INVALIDARG);
    Check(device, targets, 0, &target, D3D12_RESOURCE_STATE_RENDER_TARGET, "target", S_OK);
    Check(device, targets, 0, &texture, D3D12_RESOURCE_STATE_COMMON, "texture in a target heap", E_INVALIDARG);
    Check(device, textures, 0, &target, D3D12_RESOURCE_STATE_RENDER_TARGET, "target in a texture heap", E_INVALIDARG);
    Check(device, textures, PAGE, &texture, D3D12_RESOURCE_STATE_COPY_DEST, "texture", S_OK);

    texture.Alignment = D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT;
    Check(device, textures, D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT, &texture, D3D12_RESOURCE_STATE_COMMON,
            "small texture", S_OK);
    Check(device, textures, 512, &texture, D3D12_RESOURCE_STATE_COMMON, "unaligned small texture", E_INVALIDARG);
    if (textures) TestSmallTextures(device, textures, &texture);

    target.SampleDesc.Count = 4;
    Check(device, targets, 0, &target, D3D12_RESOURCE_STATE_RENDER_TARGET, "multisampled target in a narrow heap",
            E_INVALIDARG);
    Check(device, wide, 0, &target, D3D12_RESOURCE_STATE_RENDER_TARGET, "multisampled target", S_OK);

    if (wide) wide->Release();
    if (targets) targets->Release();
    if (textures) textures->Release();
    if (buffers) buffers->Release();
    hr = device->GetDeviceRemovedReason();
    ok(hr == S_OK, "removed reason %#lx\n", hr);
    device->Release();
}
