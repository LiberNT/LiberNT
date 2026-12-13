/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Packed YUV textures can be created where the format is supported and lay out by macro pixel
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"

static void ViewAsColour(ID3D12Device *device, ID3D12Resource *resource)
{
    D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {};
    D3D12_SHADER_RESOURCE_VIEW_DESC view = {};
    ID3D12DescriptorHeap *heap = NULL;
    HRESULT hr;

    heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap_desc.NumDescriptors = 1;
    hr = device->CreateDescriptorHeap(&heap_desc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&heap));
    ok(hr == S_OK, "CreateDescriptorHeap: %#lx\n", hr);
    if (FAILED(hr)) return;
    view.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Texture2D.MipLevels = 1;
    device->CreateShaderResourceView(resource, &view, heap->GetCPUDescriptorHandleForHeapStart());
    hr = device->GetDeviceRemovedReason();
    ok(hr == S_OK, "packed YUV texture viewed as colour: removed reason %#lx\n", hr);
    heap->Release();
}

START_TEST(packedyuv)
{
    static const struct
    {
        DXGI_FORMAT format;
        UINT row_bytes;
    }
    tests[] =
    {
        { DXGI_FORMAT_YUY2, 640 },
        { DXGI_FORMAT_Y210, 1280 },
        { DXGI_FORMAT_Y216, 1280 },
        { DXGI_FORMAT_AYUV, 1280 },
        { DXGI_FORMAT_Y410, 1280 },
        { DXGI_FORMAT_Y416, 2560 },
    };
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    D3D12_FEATURE_DATA_FORMAT_SUPPORT support;
    D3D12_RESOURCE_DESC desc = {};
    ID3D12Resource *resource;
    ID3D12Device *device;
    UINT64 row_bytes, total;
    UINT rows;
    HRESULT hr;

    if (!(device = d3d12_test_create_device())) return;
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = 320;
    desc.Height = 240;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    for (UINT i = 0; i < ARRAYSIZE(tests); ++i)
    {
        support.Format = tests[i].format;
        if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support)))
                || !(support.Support1 & D3D12_FORMAT_SUPPORT1_TEXTURE2D))
        {
            skip("Format %u has no 2D texture support.\n", tests[i].format);
            continue;
        }
        desc.Format = tests[i].format;
        resource = NULL;
        hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, NULL,
                __uuidof(ID3D12Resource), reinterpret_cast<void **>(&resource));
        ok(hr == S_OK, "format %u: CreateCommittedResource returned %#lx\n", tests[i].format, hr);
        if (resource && tests[i].format == DXGI_FORMAT_YUY2) ViewAsColour(device, resource);
        if (resource) resource->Release();
        memset(&footprint, 0, sizeof(footprint));
        rows = 0;
        row_bytes = total = 0;
        device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, &rows, &row_bytes, &total);
        ok(rows == 240 && row_bytes == tests[i].row_bytes, "format %u: %u rows of %u bytes\n", tests[i].format, rows,
                static_cast<UINT>(row_bytes));
        ok(footprint.Footprint.RowPitch == ((tests[i].row_bytes + 255) & ~255u), "format %u: pitch %u\n",
                tests[i].format, footprint.Footprint.RowPitch);
        ok(total == static_cast<UINT64>(footprint.Footprint.RowPitch) * 239 + tests[i].row_bytes,
                "format %u: total %u\n", tests[i].format, static_cast<UINT>(total));
    }
    hr = device->GetDeviceRemovedReason();
    ok(hr == S_OK, "removed reason %#lx\n", hr);
    device->Release();
}
