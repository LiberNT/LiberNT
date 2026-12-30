/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     CreateCommittedResource checks heap types, heap flags and initial states
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"

static BOOL GpuUploadHeaps(ID3D12Device *device)
{
    D3D12_FEATURE_DATA_D3D12_OPTIONS16 options = {};

    return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS16, &options, sizeof(options)))
            && options.GPUUploadHeapSupported;
}

START_TEST(committed)
{
    enum kind { BUFFER, TEXTURE };
    static const struct
    {
        const char *name;
        enum kind kind;
        UINT heap;
        UINT flags;
        UINT state;
        HRESULT expected;
    }
    tests[] =
    {
        { "buffer", BUFFER, D3D12_HEAP_TYPE_DEFAULT, 0, D3D12_RESOURCE_STATE_COMMON, S_OK },
        { "buffer in unordered access", BUFFER, D3D12_HEAP_TYPE_DEFAULT, 0, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, S_OK },
        { "buffer as render target", BUFFER, D3D12_HEAP_TYPE_DEFAULT, 0, D3D12_RESOURCE_STATE_RENDER_TARGET, S_OK },
        { "buffer in depth write", BUFFER, D3D12_HEAP_TYPE_DEFAULT, 0, D3D12_RESOURCE_STATE_DEPTH_WRITE, S_OK },
        { "buffer in an unknown state", BUFFER, D3D12_HEAP_TYPE_DEFAULT, 0, 0x40000000, S_OK },
        { "texture", TEXTURE, D3D12_HEAP_TYPE_DEFAULT, 0, D3D12_RESOURCE_STATE_COPY_DEST, S_OK },
        { "texture as render target", TEXTURE, D3D12_HEAP_TYPE_DEFAULT, 0, D3D12_RESOURCE_STATE_RENDER_TARGET,
          E_INVALIDARG },
        { "texture in an unknown state", TEXTURE, D3D12_HEAP_TYPE_DEFAULT, 0, 0x40000000, E_INVALIDARG },
        { "upload buffer", BUFFER, D3D12_HEAP_TYPE_UPLOAD, 0, D3D12_RESOURCE_STATE_GENERIC_READ, S_OK },
        { "common upload buffer", BUFFER, D3D12_HEAP_TYPE_UPLOAD, 0, D3D12_RESOURCE_STATE_COMMON, S_OK },
        { "upload buffer as copy destination", BUFFER, D3D12_HEAP_TYPE_UPLOAD, 0, D3D12_RESOURCE_STATE_COPY_DEST,
          E_INVALIDARG },
        { "upload texture", TEXTURE, D3D12_HEAP_TYPE_UPLOAD, 0, D3D12_RESOURCE_STATE_GENERIC_READ, E_INVALIDARG },
        { "readback buffer", BUFFER, D3D12_HEAP_TYPE_READBACK, 0, D3D12_RESOURCE_STATE_COPY_DEST, S_OK },
        { "readback buffer for reading", BUFFER, D3D12_HEAP_TYPE_READBACK, 0, D3D12_RESOURCE_STATE_GENERIC_READ,
          E_INVALIDARG },
        { "heap type 9", BUFFER, 9, 0, D3D12_RESOURCE_STATE_COMMON, E_INVALIDARG },
        { "shared", TEXTURE, D3D12_HEAP_TYPE_DEFAULT, D3D12_HEAP_FLAG_SHARED, D3D12_RESOURCE_STATE_COMMON, S_OK },
        { "not zeroed", BUFFER, D3D12_HEAP_TYPE_DEFAULT, D3D12_HEAP_FLAG_CREATE_NOT_ZEROED, D3D12_RESOURCE_STATE_COMMON,
          S_OK },
        { "buffer denying buffers", BUFFER, D3D12_HEAP_TYPE_DEFAULT, D3D12_HEAP_FLAG_DENY_BUFFERS,
          D3D12_RESOURCE_STATE_COMMON, E_INVALIDARG },
        { "texture denying buffers", TEXTURE, D3D12_HEAP_TYPE_DEFAULT, D3D12_HEAP_FLAG_DENY_BUFFERS,
          D3D12_RESOURCE_STATE_COMMON, E_INVALIDARG },
        { "texture denying textures", TEXTURE, D3D12_HEAP_TYPE_DEFAULT, D3D12_HEAP_FLAG_DENY_NON_RT_DS_TEXTURES,
          D3D12_RESOURCE_STATE_COMMON, E_INVALIDARG },
        { "buffer denying targets", BUFFER, D3D12_HEAP_TYPE_DEFAULT, D3D12_HEAP_FLAG_DENY_RT_DS_TEXTURES,
          D3D12_RESOURCE_STATE_COMMON, E_INVALIDARG },
        { "unknown heap flag", BUFFER, D3D12_HEAP_TYPE_DEFAULT, 0x40000000, D3D12_RESOURCE_STATE_COMMON, E_INVALIDARG },
    };
    D3D12_RESOURCE_DESC buffer = {}, texture = {};
    D3D12_HEAP_PROPERTIES heap = {};
    ID3D12Resource *resource;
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
    texture.Width = 32;
    texture.Height = 32;
    texture.DepthOrArraySize = 1;
    texture.MipLevels = 1;
    texture.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    texture.SampleDesc.Count = 1;

    for (UINT i = 0; i < ARRAYSIZE(tests) + 1; ++i)
    {
        const char *name = i < ARRAYSIZE(tests) ? tests[i].name : "gpu upload buffer";
        const D3D12_RESOURCE_DESC *desc = i < ARRAYSIZE(tests) && tests[i].kind == TEXTURE ? &texture : &buffer;
        D3D12_HEAP_FLAGS flags = static_cast<D3D12_HEAP_FLAGS>(i < ARRAYSIZE(tests) ? tests[i].flags : 0);
        D3D12_RESOURCE_STATES state = static_cast<D3D12_RESOURCE_STATES>(i < ARRAYSIZE(tests) ? tests[i].state : 0);
        HRESULT expected;

        heap.Type = static_cast<D3D12_HEAP_TYPE>(i < ARRAYSIZE(tests) ? tests[i].heap : D3D12_HEAP_TYPE_GPU_UPLOAD);
        expected = i < ARRAYSIZE(tests) ? tests[i].expected : GpuUploadHeaps(device) ? S_OK : E_INVALIDARG;
        resource = NULL;
        hr = device->CreateCommittedResource(&heap, flags, desc, state, NULL, __uuidof(ID3D12Resource),
                reinterpret_cast<void **>(&resource));
        ok(hr == expected, "%s: CreateCommittedResource returned %#lx\n", name, hr);
        ok((resource != NULL) == SUCCEEDED(hr), "%s: resource %p\n", name, resource);
        if (resource) resource->Release();
    }
    hr = device->GetDeviceRemovedReason();
    ok(hr == S_OK, "removed reason %#lx\n", hr);
    device->Release();
}
