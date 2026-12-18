/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Threads that create heaps and place textures in them at the same time
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "d3d12_apitest.h"

#define THREADS 8
#define TEXTURES 32

struct LOADER
{
    ID3D12Device *device;
    HANDLE start;
    D3D12_RESOURCE_DESC texture;
    UINT64 size;
    HRESULT heap_hr[TEXTURES], texture_hr[TEXTURES];
    ID3D12Heap *heaps[TEXTURES];
    ID3D12Resource *textures[TEXTURES];
};

static DWORD WINAPI LoadTextures(void *parameter)
{
    LOADER *loader = static_cast<LOADER *>(parameter);
    D3D12_HEAP_DESC desc = {};

    desc.SizeInBytes = loader->size;
    desc.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    desc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;
    WaitForSingleObject(loader->start, INFINITE);
    for (UINT i = 0; i < TEXTURES; ++i)
    {
        loader->heap_hr[i] = loader->device->CreateHeap(&desc, __uuidof(ID3D12Heap),
                reinterpret_cast<void **>(&loader->heaps[i]));
        if (FAILED(loader->heap_hr[i])) continue;
        loader->texture_hr[i] = loader->device->CreatePlacedResource(loader->heaps[i], 0, &loader->texture,
                D3D12_RESOURCE_STATE_COPY_DEST, NULL, __uuidof(ID3D12Resource),
                reinterpret_cast<void **>(&loader->textures[i]));
    }
    return 0;
}

START_TEST(heaps_parallel)
{
    static LOADER loaders[THREADS];
    D3D12_RESOURCE_ALLOCATION_INFO info;
    D3D12_RESOURCE_DESC texture = {};
    HANDLE threads[THREADS], start;
    ID3D12Device *device;
    UINT created = 0;
    HRESULT hr;

    if (!(device = d3d12_test_create_device())) return;
    texture.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texture.Width = 512;
    texture.Height = 512;
    texture.DepthOrArraySize = 1;
    texture.MipLevels = 7;
    texture.Format = DXGI_FORMAT_BC7_UNORM;
    texture.SampleDesc.Count = 1;
    info = device->GetResourceAllocationInfo(0, 1, &texture);
    ok(info.SizeInBytes && info.SizeInBytes != ~(UINT64)0, "texture size %#I64x\n", info.SizeInBytes);
    start = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(start != NULL, "CreateEvent failed: %lu\n", GetLastError());
    if (!start || !info.SizeInBytes || info.SizeInBytes == ~(UINT64)0)
    {
        if (start) CloseHandle(start);
        device->Release();
        return;
    }

    for (UINT i = 0; i < THREADS; ++i)
    {
        loaders[i].device = device;
        loaders[i].start = start;
        loaders[i].texture = texture;
        loaders[i].size = info.SizeInBytes;
        threads[i] = CreateThread(NULL, 0, LoadTextures, &loaders[i], 0, NULL);
        ok(threads[i] != NULL, "CreateThread %u failed: %lu\n", i, GetLastError());
        if (!threads[i]) break;
        ++created;
    }
    SetEvent(start);
    for (UINT i = 0; i < created; ++i)
    {
        WaitForSingleObject(threads[i], INFINITE);
        CloseHandle(threads[i]);
    }
    CloseHandle(start);

    for (UINT i = 0; i < created; ++i)
    {
        for (UINT j = 0; j < TEXTURES; ++j)
        {
            ok(loaders[i].heap_hr[j] == S_OK, "thread %u: CreateHeap %u returned %#lx\n", i, j, loaders[i].heap_hr[j]);
            if (!loaders[i].heaps[j]) continue;
            ok(loaders[i].texture_hr[j] == S_OK, "thread %u: CreatePlacedResource %u returned %#lx\n", i, j,
               loaders[i].texture_hr[j]);
            if (loaders[i].textures[j]) loaders[i].textures[j]->Release();
            loaders[i].heaps[j]->Release();
        }
    }
    hr = device->GetDeviceRemovedReason();
    ok(hr == S_OK, "removed reason %#lx\n", hr);
    device->Release();
}
