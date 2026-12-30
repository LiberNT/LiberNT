/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     CreateHeap checks the heap flags against the heap type and keeps the size it was given
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"

START_TEST(heapdesc)
{
    static const struct
    {
        const char *name;
        UINT64 size;
        UINT type;
        UINT flags;
        HRESULT expected;
    }
    tests[] =
    {
        { "everything", 65536, D3D12_HEAP_TYPE_DEFAULT, 0, S_OK },
        { "odd size", 70000, D3D12_HEAP_TYPE_DEFAULT, D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS, S_OK },
        { "one byte", 1, D3D12_HEAP_TYPE_DEFAULT, D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES, S_OK },
        { "targets", 65536, D3D12_HEAP_TYPE_DEFAULT, D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES, S_OK },
        { "textures without buffers", 65536, D3D12_HEAP_TYPE_DEFAULT, D3D12_HEAP_FLAG_DENY_BUFFERS, E_INVALIDARG },
        { "buffers and targets", 65536, D3D12_HEAP_TYPE_DEFAULT, D3D12_HEAP_FLAG_DENY_NON_RT_DS_TEXTURES, E_INVALIDARG },
        { "nothing", 65536, D3D12_HEAP_TYPE_DEFAULT, static_cast<UINT>(D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS)
          | D3D12_HEAP_FLAG_DENY_BUFFERS, E_INVALIDARG },
        { "shared", 65536, D3D12_HEAP_TYPE_DEFAULT, D3D12_HEAP_FLAG_SHARED, S_OK },
        { "shared upload", 65536, D3D12_HEAP_TYPE_UPLOAD, D3D12_HEAP_FLAG_SHARED, E_INVALIDARG },
        { "shared readback", 65536, D3D12_HEAP_TYPE_READBACK, D3D12_HEAP_FLAG_SHARED, E_INVALIDARG },
        { "cross adapter", 65536, D3D12_HEAP_TYPE_DEFAULT, static_cast<UINT>(D3D12_HEAP_FLAG_SHARED)
          | D3D12_HEAP_FLAG_SHARED_CROSS_ADAPTER, S_OK },
        { "cross adapter buffers", 65536, D3D12_HEAP_TYPE_DEFAULT, static_cast<UINT>(D3D12_HEAP_FLAG_SHARED)
          | D3D12_HEAP_FLAG_SHARED_CROSS_ADAPTER | D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS, E_INVALIDARG },
        { "write watch upload", 65536, D3D12_HEAP_TYPE_UPLOAD, D3D12_HEAP_FLAG_ALLOW_WRITE_WATCH, S_OK },
        { "write watch default", 65536, D3D12_HEAP_TYPE_DEFAULT, D3D12_HEAP_FLAG_ALLOW_WRITE_WATCH, E_INVALIDARG },
        { "atomics default", 65536, D3D12_HEAP_TYPE_DEFAULT, D3D12_HEAP_FLAG_ALLOW_SHADER_ATOMICS, S_OK },
        { "atomics readback", 65536, D3D12_HEAP_TYPE_READBACK, D3D12_HEAP_FLAG_ALLOW_SHADER_ATOMICS, E_INVALIDARG },
    };
    D3D12_HEAP_DESC desc = {}, got;
    ID3D12Device *device;
    ID3D12Heap *heap;
    HRESULT hr;

    if (!(device = d3d12_test_create_device())) return;
    for (UINT i = 0; i < ARRAYSIZE(tests); ++i)
    {
        desc.SizeInBytes = tests[i].size;
        desc.Properties.Type = static_cast<D3D12_HEAP_TYPE>(tests[i].type);
        desc.Flags = static_cast<D3D12_HEAP_FLAGS>(tests[i].flags);
        heap = NULL;
        hr = device->CreateHeap(&desc, __uuidof(ID3D12Heap), reinterpret_cast<void **>(&heap));
        ok(hr == tests[i].expected, "%s: CreateHeap returned %#lx\n", tests[i].name, hr);
        ok((heap != NULL) == SUCCEEDED(hr), "%s: heap %p\n", tests[i].name, heap);
        if (!heap) continue;
        got = heap->GetDesc();
        ok(got.SizeInBytes == tests[i].size, "%s: size %u\n", tests[i].name, static_cast<UINT>(got.SizeInBytes));
        ok(got.Flags == desc.Flags, "%s: flags %#x\n", tests[i].name, got.Flags);
        heap->Release();
    }
    desc.SizeInBytes = 65536;
    desc.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    desc.Flags = D3D12_HEAP_FLAG_CREATE_NOT_ZEROED;
    heap = NULL;
    hr = device->CreateHeap(&desc, __uuidof(ID3D12Heap), reinterpret_cast<void **>(&heap));
    ok(hr == S_OK, "not zeroed: %#lx\n", hr);
    if (heap)
    {
        got = heap->GetDesc();
        ok(!got.Flags, "not zeroed: flags %#x\n", got.Flags);
        heap->Release();
    }
    desc.Flags = D3D12_HEAP_FLAG_NONE;
    desc.Alignment = 4096;
    hr = device->CreateHeap(&desc, __uuidof(ID3D12Heap), NULL);
    ok(hr == E_INVALIDARG, "4K alignment without an output: %#lx\n", hr);
    desc.Alignment = D3D12_DEFAULT_MSAA_RESOURCE_PLACEMENT_ALIGNMENT | D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    hr = device->CreateHeap(&desc, __uuidof(ID3D12Heap), NULL);
    ok(hr == E_INVALIDARG, "two alignments without an output: %#lx\n", hr);
    desc.Alignment = D3D12_DEFAULT_MSAA_RESOURCE_PLACEMENT_ALIGNMENT;
    hr = device->CreateHeap(&desc, __uuidof(ID3D12Heap), NULL);
    ok(hr == S_FALSE, "multisample alignment without an output: %#lx\n", hr);
    desc.Alignment = 0;
    desc.SizeInBytes = 0xffffffffffbfffffull;
    hr = device->CreateHeap(&desc, __uuidof(ID3D12Heap), NULL);
    ok(hr == S_FALSE, "largest size without an output: %#lx\n", hr);
    desc.SizeInBytes = 0xffffffffffc00000ull;
    hr = device->CreateHeap(&desc, __uuidof(ID3D12Heap), NULL);
    ok(hr == E_INVALIDARG, "size within 4 MB of the end without an output: %#lx\n", hr);
    heap = NULL;
    hr = device->CreateHeap(&desc, __uuidof(ID3D12Heap), reinterpret_cast<void **>(&heap));
    ok(hr == E_INVALIDARG && !heap, "size within 4 MB of the end: %#lx, %p\n", hr, heap);
    if (heap) heap->Release();

    hr = device->GetDeviceRemovedReason();
    ok(hr == S_OK, "removed reason %#lx\n", hr);
    device->Release();
}
