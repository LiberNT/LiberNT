/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Resources created with an initial barrier layout, whatever the device reports for enhanced barriers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"

static void FillBuffer(D3D12_RESOURCE_DESC1 *desc)
{
    memset(desc, 0, sizeof(*desc));
    desc->Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc->Width = 8192;
    desc->Height = 1;
    desc->DepthOrArraySize = 1;
    desc->MipLevels = 1;
    desc->SampleDesc.Count = 1;
    desc->Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
}

static void FillTexture(D3D12_RESOURCE_DESC1 *desc, D3D12_RESOURCE_FLAGS flags)
{
    memset(desc, 0, sizeof(*desc));
    desc->Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc->Width = 64;
    desc->Height = 64;
    desc->DepthOrArraySize = 1;
    desc->MipLevels = 1;
    desc->Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc->SampleDesc.Count = 1;
    desc->Flags = flags;
}

static void TestCommitted(ID3D12Device10 *device)
{
    static const struct
    {
        const char *name;
        BOOL texture;
        UINT flags;
        UINT layout;
        HRESULT expected;
    }
    tests[] =
    {
        { "undefined buffer", FALSE, 0, D3D12_BARRIER_LAYOUT_UNDEFINED, S_OK },
        { "common buffer", FALSE, 0, D3D12_BARRIER_LAYOUT_COMMON, E_INVALIDARG },
        { "render target", TRUE, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_BARRIER_LAYOUT_RENDER_TARGET, S_OK },
        { "copy source", TRUE, 0, D3D12_BARRIER_LAYOUT_COPY_SOURCE, S_OK },
        { "shader resource", TRUE, 0, D3D12_BARRIER_LAYOUT_SHADER_RESOURCE, S_OK },
        { "direct queue copy destination", TRUE, 0, D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_DEST, S_OK },
        { "common texture", TRUE, 0, D3D12_BARRIER_LAYOUT_COMMON, S_OK },
    };
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_RESOURCE_DESC1 desc;
    ID3D12Resource *resource;
    HRESULT hr;

    for (UINT i = 0; i < ARRAYSIZE(tests); ++i)
    {
        if (tests[i].texture) FillTexture(&desc, static_cast<D3D12_RESOURCE_FLAGS>(tests[i].flags));
        else FillBuffer(&desc);
        resource = NULL;
        hr = device->CreateCommittedResource3(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                static_cast<D3D12_BARRIER_LAYOUT>(tests[i].layout), NULL, NULL, 0, NULL, __uuidof(ID3D12Resource),
                reinterpret_cast<void **>(&resource));
        ok(hr == tests[i].expected, "%s: CreateCommittedResource3 returned %#lx\n", tests[i].name, hr);
        ok((resource != NULL) == SUCCEEDED(hr), "%s: resource %p\n", tests[i].name, resource);
        if (resource) resource->Release();
    }
}

static void TestPlaced(ID3D12Device10 *device)
{
    D3D12_HEAP_DESC heap_desc = {};
    D3D12_RESOURCE_DESC1 desc;
    ID3D12Resource *resource;
    ID3D12Heap *heap = NULL;
    HRESULT hr;

    heap_desc.SizeInBytes = 4 * D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    heap_desc.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap_desc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES;
    hr = device->CreateHeap(&heap_desc, __uuidof(ID3D12Heap), reinterpret_cast<void **>(&heap));
    ok(hr == S_OK, "CreateHeap: %#lx\n", hr);
    if (FAILED(hr)) return;
    FillTexture(&desc, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
    resource = NULL;
    hr = device->CreatePlacedResource2(heap, 0, &desc, D3D12_BARRIER_LAYOUT_RENDER_TARGET, NULL, 0, NULL,
            __uuidof(ID3D12Resource), reinterpret_cast<void **>(&resource));
    ok(hr == S_OK, "placed render target: %#lx\n", hr);
    if (resource) resource->Release();
    heap->Release();

    heap_desc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    hr = device->CreateHeap(&heap_desc, __uuidof(ID3D12Heap), reinterpret_cast<void **>(&heap));
    ok(hr == S_OK, "CreateHeap: %#lx\n", hr);
    if (FAILED(hr)) return;
    FillBuffer(&desc);
    resource = NULL;
    hr = device->CreatePlacedResource2(heap, D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT, &desc,
            D3D12_BARRIER_LAYOUT_UNDEFINED, NULL, 0, NULL, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&resource));
    ok(hr == S_OK, "placed buffer: %#lx\n", hr);
    if (resource) resource->Release();
    heap->Release();
}

START_TEST(createlayout)
{
    ID3D12Device10 *device10;
    ID3D12Device *device;
    HRESULT hr;

    if (!(device = d3d12_test_create_device())) return;
    if (FAILED(device->QueryInterface(__uuidof(ID3D12Device10), reinterpret_cast<void **>(&device10))))
    {
        skip("No ID3D12Device10.\n");
        device->Release();
        return;
    }
    TestCommitted(device10);
    TestPlaced(device10);
    device10->Release();
    hr = device->GetDeviceRemovedReason();
    ok(hr == S_OK, "removed reason %#lx\n", hr);
    device->Release();
}
