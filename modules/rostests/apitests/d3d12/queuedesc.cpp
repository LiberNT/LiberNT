/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Command queue, allocator and list creation check their arguments
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"

static BOOL RealtimeSupported(ID3D12Device *device, D3D12_COMMAND_LIST_TYPE type)
{
    D3D12_FEATURE_DATA_COMMAND_QUEUE_PRIORITY priority = {};

    priority.CommandListType = type;
    priority.Priority = D3D12_COMMAND_QUEUE_PRIORITY_GLOBAL_REALTIME;
    return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_COMMAND_QUEUE_PRIORITY, &priority, sizeof(priority)))
            && priority.PriorityForTypeIsSupported;
}

static void TestQueues(ID3D12Device *device)
{
    static const struct
    {
        const char *name;
        INT type;
        INT priority;
        UINT flags;
        UINT node_mask;
        HRESULT expected;
    }
    tests[] =
    {
        { "direct", D3D12_COMMAND_LIST_TYPE_DIRECT, D3D12_COMMAND_QUEUE_PRIORITY_NORMAL, 0, 0, S_OK },
        { "compute high", D3D12_COMMAND_LIST_TYPE_COMPUTE, D3D12_COMMAND_QUEUE_PRIORITY_HIGH,
          D3D12_COMMAND_QUEUE_FLAG_DISABLE_GPU_TIMEOUT, 1, S_OK },
        { "copy", D3D12_COMMAND_LIST_TYPE_COPY, D3D12_COMMAND_QUEUE_PRIORITY_NORMAL, 0, 1, S_OK },
        { "priority between", D3D12_COMMAND_LIST_TYPE_COPY, 50, 0, 0, E_INVALIDARG },
        { "negative priority", D3D12_COMMAND_LIST_TYPE_DIRECT, -1, 0, 0, E_INVALIDARG },
        { "flag 2", D3D12_COMMAND_LIST_TYPE_DIRECT, D3D12_COMMAND_QUEUE_PRIORITY_NORMAL, 0x2, 0, E_INVALIDARG },
        { "flag 4", D3D12_COMMAND_LIST_TYPE_COMPUTE, D3D12_COMMAND_QUEUE_PRIORITY_NORMAL, 0x4, 0, E_INVALIDARG },
        { "second node", D3D12_COMMAND_LIST_TYPE_DIRECT, D3D12_COMMAND_QUEUE_PRIORITY_NORMAL, 0, 2, E_INVALIDARG },
        { "two nodes", D3D12_COMMAND_LIST_TYPE_COPY, D3D12_COMMAND_QUEUE_PRIORITY_NORMAL, 0, 3, E_INVALIDARG },
        { "bundle", D3D12_COMMAND_LIST_TYPE_BUNDLE, D3D12_COMMAND_QUEUE_PRIORITY_NORMAL, 0, 0, E_INVALIDARG },
        { "type 7", 7, D3D12_COMMAND_QUEUE_PRIORITY_NORMAL, 0, 0, E_INVALIDARG },
    };
    D3D12_COMMAND_QUEUE_DESC desc = {}, got;
    ID3D12CommandQueue *queue;
    HRESULT hr;

    for (UINT i = 0; i < ARRAYSIZE(tests); ++i)
    {
        desc.Type = static_cast<D3D12_COMMAND_LIST_TYPE>(tests[i].type);
        desc.Priority = tests[i].priority;
        desc.Flags = static_cast<D3D12_COMMAND_QUEUE_FLAGS>(tests[i].flags);
        desc.NodeMask = tests[i].node_mask;
        hr = device->CreateCommandQueue(&desc, __uuidof(ID3D12CommandQueue), NULL);
        ok(hr == (SUCCEEDED(tests[i].expected) ? E_UNEXPECTED : tests[i].expected),
                "%s: CreateCommandQueue without an output returned %#lx\n", tests[i].name, hr);
        queue = NULL;
        hr = device->CreateCommandQueue(&desc, __uuidof(ID3D12CommandQueue), reinterpret_cast<void **>(&queue));
        ok(hr == tests[i].expected, "%s: CreateCommandQueue returned %#lx\n", tests[i].name, hr);
        if (FAILED(hr)) continue;
        got = queue->GetDesc();
        ok(got.Type == desc.Type && got.Priority == desc.Priority && got.Flags == desc.Flags,
                "%s: description %d %d %#x\n", tests[i].name, got.Type, got.Priority, got.Flags);
        ok(got.NodeMask == 1, "%s: node mask %#x\n", tests[i].name, got.NodeMask);
        queue->Release();
    }

    if (RealtimeSupported(device, D3D12_COMMAND_LIST_TYPE_DIRECT))
    {
        skip("Realtime queues depend on the caller's privileges.\n");
        return;
    }
    desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    desc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_GLOBAL_REALTIME;
    desc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
    desc.NodeMask = 0;
    hr = device->CreateCommandQueue(&desc, __uuidof(ID3D12CommandQueue), NULL);
    ok(hr == DXGI_ERROR_UNSUPPORTED, "realtime without an output: %#lx\n", hr);
    queue = NULL;
    hr = device->CreateCommandQueue(&desc, __uuidof(ID3D12CommandQueue), reinterpret_cast<void **>(&queue));
    ok(hr == DXGI_ERROR_UNSUPPORTED, "realtime: %#lx\n", hr);
    if (queue) queue->Release();
}

static void TestAllocators(ID3D12Device *device)
{
    HRESULT hr;

    hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), NULL);
    ok(hr == E_UNEXPECTED, "direct allocator without an output: %#lx\n", hr);
    hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_BUNDLE, __uuidof(ID3D12CommandAllocator), NULL);
    ok(hr == E_UNEXPECTED, "bundle allocator without an output: %#lx\n", hr);
    hr = device->CreateCommandAllocator(static_cast<D3D12_COMMAND_LIST_TYPE>(7), __uuidof(ID3D12CommandAllocator),
            NULL);
    ok(hr == E_INVALIDARG, "type 7 allocator without an output: %#lx\n", hr);
}

static void TestLists(ID3D12Device *device)
{
    static const UINT nodes[] = { 0, 1, 2, 3 };
    ID3D12GraphicsCommandList *list;
    ID3D12CommandAllocator *allocator;
    ID3D12Device4 *device4;
    HRESULT hr;

    hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator),
            reinterpret_cast<void **>(&allocator));
    ok(hr == S_OK, "CreateCommandAllocator: %#lx\n", hr);
    if (FAILED(hr)) return;
    for (UINT i = 0; i < ARRAYSIZE(nodes); ++i)
    {
        list = NULL;
        hr = device->CreateCommandList(nodes[i], D3D12_COMMAND_LIST_TYPE_DIRECT, allocator, NULL,
                __uuidof(ID3D12GraphicsCommandList), reinterpret_cast<void **>(&list));
        ok(hr == (nodes[i] <= 1 ? S_OK : E_INVALIDARG), "list on node mask %u: %#lx\n", nodes[i], hr);
        if (FAILED(hr)) continue;
        list->Close();
        list->Release();
        allocator->Reset();
    }
    hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator, NULL,
            __uuidof(ID3D12GraphicsCommandList), NULL);
    ok(hr == E_UNEXPECTED, "list without an output: %#lx\n", hr);
    allocator->Release();

    if (FAILED(device->QueryInterface(__uuidof(ID3D12Device4), reinterpret_cast<void **>(&device4))))
    {
        skip("No ID3D12Device4.\n");
        return;
    }
    for (UINT type = 7; type <= 8; ++type)
    {
        list = NULL;
        hr = device4->CreateCommandList1(0, static_cast<D3D12_COMMAND_LIST_TYPE>(type), D3D12_COMMAND_LIST_FLAG_NONE,
                __uuidof(ID3D12GraphicsCommandList), reinterpret_cast<void **>(&list));
        ok(hr == E_INVALIDARG, "closed list of type %u: %#lx\n", type, hr);
        if (SUCCEEDED(hr)) list->Release();
    }
    hr = device4->CreateCommandList1(0, D3D12_COMMAND_LIST_TYPE_DIRECT, D3D12_COMMAND_LIST_FLAG_NONE,
            __uuidof(ID3D12GraphicsCommandList), NULL);
    ok(hr == E_UNEXPECTED, "closed list without an output: %#lx\n", hr);
    list = NULL;
    hr = device4->CreateCommandList1(0, D3D12_COMMAND_LIST_TYPE_DIRECT, static_cast<D3D12_COMMAND_LIST_FLAGS>(1),
            __uuidof(ID3D12GraphicsCommandList), reinterpret_cast<void **>(&list));
    ok(hr == S_OK, "closed list with flag 1: %#lx\n", hr);
    if (list) list->Release();
    device4->Release();
}

static void TestPriorityQuery(ID3D12Device *device)
{
    static const struct
    {
        UINT type, priority;
        HRESULT expected;
        BOOL supported;
    }
    tests[] =
    {
        { D3D12_COMMAND_LIST_TYPE_DIRECT, D3D12_COMMAND_QUEUE_PRIORITY_NORMAL, S_OK, TRUE },
        { D3D12_COMMAND_LIST_TYPE_DIRECT, D3D12_COMMAND_QUEUE_PRIORITY_HIGH, S_OK, TRUE },
        { D3D12_COMMAND_LIST_TYPE_DIRECT, D3D12_COMMAND_QUEUE_PRIORITY_GLOBAL_REALTIME, S_OK, FALSE },
        { D3D12_COMMAND_LIST_TYPE_DIRECT, 7, E_INVALIDARG },
        { D3D12_COMMAND_LIST_TYPE_BUNDLE, D3D12_COMMAND_QUEUE_PRIORITY_NORMAL, S_OK, TRUE },
        { D3D12_COMMAND_LIST_TYPE_COPY, D3D12_COMMAND_QUEUE_PRIORITY_HIGH, S_OK, TRUE },
        { D3D12_COMMAND_LIST_TYPE_VIDEO_ENCODE, D3D12_COMMAND_QUEUE_PRIORITY_NORMAL, S_OK, TRUE },
        { D3D12_COMMAND_LIST_TYPE_VIDEO_ENCODE, 7, E_INVALIDARG },
        { 7, D3D12_COMMAND_QUEUE_PRIORITY_NORMAL, E_INVALIDARG },
    };
    D3D12_FEATURE_DATA_COMMAND_QUEUE_PRIORITY data;
    HRESULT hr;

    for (UINT i = 0; i < ARRAYSIZE(tests); ++i)
    {
        data.CommandListType = static_cast<D3D12_COMMAND_LIST_TYPE>(tests[i].type);
        data.Priority = tests[i].priority;
        data.PriorityForTypeIsSupported = 0xcdcdcdcd;
        hr = device->CheckFeatureSupport(D3D12_FEATURE_COMMAND_QUEUE_PRIORITY, &data, sizeof(data));
        ok(hr == tests[i].expected, "type %u, priority %u: %#lx\n", tests[i].type, tests[i].priority, hr);
        if (SUCCEEDED(tests[i].expected))
            ok(data.PriorityForTypeIsSupported == tests[i].supported, "type %u, priority %u: supported %d\n",
                    tests[i].type, tests[i].priority, data.PriorityForTypeIsSupported);
        else
            ok(data.PriorityForTypeIsSupported == (BOOL)0xcdcdcdcd, "type %u, priority %u: output %#x\n",
                    tests[i].type, tests[i].priority, data.PriorityForTypeIsSupported);
    }
}

START_TEST(queuedesc)
{
    ID3D12Device *device;
    HRESULT hr;

    if (!(device = d3d12_test_create_device())) return;
    TestQueues(device);
    TestAllocators(device);
    TestLists(device);
    TestPriorityQuery(device);
    hr = device->GetDeviceRemovedReason();
    ok(hr == S_OK, "removed reason %#lx\n", hr);
    device->Release();
}
