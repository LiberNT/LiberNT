/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     CreateQueryHeap checks the heap type, query count and node
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"

static BOOL MeshStatistics(ID3D12Device *device)
{
    D3D12_FEATURE_DATA_D3D12_OPTIONS9 options = {};

    return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS9, &options, sizeof(options)))
            && options.MeshShaderPipelineStatsSupported;
}

static BOOL VideoDecode(ID3D12Device *device)
{
    D3D12_COMMAND_QUEUE_DESC desc = {};
    ID3D12CommandQueue *queue = NULL;

    desc.Type = D3D12_COMMAND_LIST_TYPE_VIDEO_DECODE;
    if (FAILED(device->CreateCommandQueue(&desc, __uuidof(ID3D12CommandQueue), reinterpret_cast<void **>(&queue))))
        return FALSE;
    queue->Release();
    return TRUE;
}

START_TEST(queryheap)
{
    static const struct
    {
        const char *name;
        UINT type;
        UINT count;
        UINT node_mask;
        HRESULT expected;
    }
    tests[] =
    {
        { "occlusion", D3D12_QUERY_HEAP_TYPE_OCCLUSION, 64, 0, S_OK },
        { "timestamps on node 1", D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 2, 1, S_OK },
        { "pipeline statistics", D3D12_QUERY_HEAP_TYPE_PIPELINE_STATISTICS, 1, 0, S_OK },
        { "stream output statistics", D3D12_QUERY_HEAP_TYPE_SO_STATISTICS, 3, 0, S_OK },
        { "copy queue timestamps", D3D12_QUERY_HEAP_TYPE_COPY_QUEUE_TIMESTAMP, 100000, 0, S_OK },
        { "type 8", 8, 4, 0, E_INVALIDARG },
        { "no queries", D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 0, 0, E_INVALIDARG },
        { "second node", D3D12_QUERY_HEAP_TYPE_OCCLUSION, 4, 2, E_INVALIDARG },
        { "two nodes", D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 4, 3, E_INVALIDARG },
    };
    D3D12_QUERY_HEAP_DESC desc = {};
    ID3D12QueryHeap *heap;
    ID3D12Device *device;
    HRESULT hr, expected;

    if (!(device = d3d12_test_create_device())) return;
    for (UINT i = 0; i < ARRAYSIZE(tests) + 2; ++i)
    {
        const char *name;

        if (i < ARRAYSIZE(tests))
        {
            name = tests[i].name;
            desc.Type = static_cast<D3D12_QUERY_HEAP_TYPE>(tests[i].type);
            desc.Count = tests[i].count;
            desc.NodeMask = tests[i].node_mask;
            expected = tests[i].expected;
        }
        else if (i == ARRAYSIZE(tests))
        {
            name = "mesh pipeline statistics";
            desc.Type = D3D12_QUERY_HEAP_TYPE_PIPELINE_STATISTICS1;
            desc.Count = 4;
            desc.NodeMask = 0;
            expected = MeshStatistics(device) ? S_OK : E_INVALIDARG;
        }
        else
        {
            name = "video decode statistics";
            desc.Type = D3D12_QUERY_HEAP_TYPE_VIDEO_DECODE_STATISTICS;
            desc.Count = 4;
            desc.NodeMask = 0;
            expected = VideoDecode(device) ? S_OK : E_INVALIDARG;
        }
        hr = device->CreateQueryHeap(&desc, __uuidof(ID3D12QueryHeap), NULL);
        ok(hr == (SUCCEEDED(expected) ? E_UNEXPECTED : expected), "%s without an output: %#lx\n", name, hr);
        heap = NULL;
        hr = device->CreateQueryHeap(&desc, __uuidof(ID3D12QueryHeap), reinterpret_cast<void **>(&heap));
        ok(hr == expected, "%s: %#lx\n", name, hr);
        ok((heap != NULL) == SUCCEEDED(hr), "%s: heap %p\n", name, heap);
        if (heap) heap->Release();
    }
    hr = device->GetDeviceRemovedReason();
    ok(hr == S_OK, "removed reason %#lx\n", hr);
    device->Release();
}
