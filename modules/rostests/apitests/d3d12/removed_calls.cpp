/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What creation and queue calls return once the device is removed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>

static const char shader_source[] =
    "RWByteAddressBuffer result : register(u0);\n"
    "[numthreads(1, 1, 1)] void cs() { result.Store(0, 1); }\n";

struct removed_env
{
    ID3D12Device *device;
    ID3D12CommandQueue *queue;
    ID3D12Fence *fence;
    ID3D12CommandAllocator *allocator;
    ID3D12DescriptorHeap *views;
    ID3D12Resource *upload;
    ID3DBlob *root_blob;
    ID3DBlob *shader;
    ID3D12RootSignature *root;
    ID3D12Heap *heap;
};

static void DestroyEnv(struct removed_env *env)
{
    if (env->heap) env->heap->Release();
    if (env->root) env->root->Release();
    if (env->shader) env->shader->Release();
    if (env->root_blob) env->root_blob->Release();
    if (env->upload) env->upload->Release();
    if (env->views) env->views->Release();
    if (env->allocator) env->allocator->Release();
    if (env->fence) env->fence->Release();
    if (env->queue) env->queue->Release();
    if (env->device) env->device->Release();
    memset(env, 0, sizeof(*env));
}

static void BufferDesc(D3D12_RESOURCE_DESC *desc, UINT64 width)
{
    memset(desc, 0, sizeof(*desc));
    desc->Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc->Width = width;
    desc->Height = 1;
    desc->DepthOrArraySize = 1;
    desc->MipLevels = 1;
    desc->SampleDesc.Count = 1;
    desc->Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
}

static BOOL CreateEnv(struct removed_env *env)
{
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_UPLOAD };
    D3D12_DESCRIPTOR_RANGE range = {};
    D3D12_ROOT_PARAMETER parameter = {};
    D3D12_ROOT_SIGNATURE_DESC root_desc = {};
    D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {};
    D3D12_COMMAND_QUEUE_DESC queue_desc = {};
    D3D12_HEAP_DESC memory = {};
    D3D12_RESOURCE_DESC desc;
    HRESULT hr;

    memset(env, 0, sizeof(*env));
    if (!(env->device = d3d12_test_create_device())) return FALSE;
    queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    hr = env->device->CreateCommandQueue(&queue_desc, __uuidof(ID3D12CommandQueue), reinterpret_cast<void **>(&env->queue));
    ok(hr == S_OK, "CreateCommandQueue: %#lx\n", hr);
    hr = env->device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), reinterpret_cast<void **>(&env->fence));
    ok(hr == S_OK, "CreateFence: %#lx\n", hr);
    hr = env->device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator),
            reinterpret_cast<void **>(&env->allocator));
    ok(hr == S_OK, "CreateCommandAllocator: %#lx\n", hr);
    heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap_desc.NumDescriptors = 1;
    hr = env->device->CreateDescriptorHeap(&heap_desc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&env->views));
    ok(hr == S_OK, "CreateDescriptorHeap: %#lx\n", hr);
    BufferDesc(&desc, 0x10000);
    hr = env->device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ, NULL,
            __uuidof(ID3D12Resource), reinterpret_cast<void **>(&env->upload));
    ok(hr == S_OK, "CreateCommittedResource: %#lx\n", hr);
    memory.SizeInBytes = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    memory.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    memory.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    hr = env->device->CreateHeap(&memory, __uuidof(ID3D12Heap), reinterpret_cast<void **>(&env->heap));
    ok(hr == S_OK, "CreateHeap: %#lx\n", hr);
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    range.NumDescriptors = 1;
    parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameter.DescriptorTable.NumDescriptorRanges = 1;
    parameter.DescriptorTable.pDescriptorRanges = &range;
    root_desc.NumParameters = 1;
    root_desc.pParameters = &parameter;
    hr = D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1_0, &env->root_blob, NULL);
    ok(hr == S_OK, "D3D12SerializeRootSignature: %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = env->device->CreateRootSignature(0, env->root_blob->GetBufferPointer(), env->root_blob->GetBufferSize(),
                __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&env->root));
        ok(hr == S_OK, "CreateRootSignature: %#lx\n", hr);
    }
    hr = D3DCompile(shader_source, sizeof(shader_source) - 1, NULL, NULL, NULL, "cs", "cs_5_0", 0, 0, &env->shader, NULL);
    ok(hr == S_OK, "D3DCompile: %#lx\n", hr);
    if (env->queue && env->fence && env->allocator && env->views && env->upload && env->root && env->shader && env->heap) return TRUE;
    DestroyEnv(env);
    return FALSE;
}

static BOOL RemoveWithInvalidCall(struct removed_env *env)
{
    D3D12_CONSTANT_BUFFER_VIEW_DESC desc;

    desc.BufferLocation = env->upload->GetGPUVirtualAddress() + 0x40;
    desc.SizeInBytes = 256;
    env->device->CreateConstantBufferView(&desc, env->views->GetCPUDescriptorHandleForHeapStart());
    return env->device->GetDeviceRemovedReason() == DXGI_ERROR_INVALID_CALL;
}

static BOOL RemoveByRequest(struct removed_env *env, ID3D12Device5 *device5)
{
    device5->RemoveDevice();
    return env->device->GetDeviceRemovedReason() == DXGI_ERROR_DEVICE_REMOVED;
}

static void CheckCalls(struct removed_env *env, const char *how, HRESULT reason)
{
    D3D12_HEAP_PROPERTIES upload = { D3D12_HEAP_TYPE_UPLOAD };
    D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {};
    D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {};
    D3D12_COMMAND_QUEUE_DESC queue_desc = {};
    D3D12_HEAP_DESC heap = {};
    D3D12_RESOURCE_DESC desc;
    ID3D12GraphicsCommandList *list = NULL;
    ID3D12CommandAllocator *allocator = NULL;
    ID3D12RootSignature *root = NULL;
    ID3D12PipelineState *pipeline = NULL;
    ID3D12DescriptorHeap *views = NULL;
    ID3D12CommandQueue *queue = NULL;
    ID3D12Resource *resource = NULL;
    ID3D12Fence *fence = NULL;
    ID3D12Heap *memory = NULL;
    D3D12_QUERY_HEAP_DESC query_desc = {};
    D3D12_INDIRECT_ARGUMENT_DESC argument = {};
    D3D12_COMMAND_SIGNATURE_DESC signature_desc = {};
    ID3D12QueryHeap *queries = NULL;
    ID3D12CommandSignature *signature = NULL;
    ID3D12Device4 *device4 = NULL;
    UINT64 completed;
    HANDLE event;
    HRESULT hr;

    hr = env->device->GetDeviceRemovedReason();
    ok(hr == reason, "%s: removed reason %#lx\n", how, hr);

    pipeline_desc.pRootSignature = env->root;
    pipeline_desc.CS.pShaderBytecode = env->shader->GetBufferPointer();
    pipeline_desc.CS.BytecodeLength = env->shader->GetBufferSize();
    hr = env->device->CreateComputePipelineState(&pipeline_desc, __uuidof(ID3D12PipelineState),
            reinterpret_cast<void **>(&pipeline));
    ok(hr == DXGI_ERROR_DEVICE_REMOVED, "%s: CreateComputePipelineState %#lx\n", how, hr);
    ok(!pipeline, "%s: pipeline %p\n", how, pipeline);
    if (pipeline) pipeline->Release();

    hr = env->queue->Signal(env->fence, 1);
    ok(hr == S_OK, "%s: Signal %#lx\n", how, hr);
    completed = env->fence->GetCompletedValue();
    ok(completed == ~0ull, "%s: completed value after the signal %#I64x\n", how, completed);
    hr = env->queue->Wait(env->fence, 0);
    ok(hr == S_OK, "%s: Wait %#lx\n", how, hr);

    queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    hr = env->device->CreateCommandQueue(&queue_desc, __uuidof(ID3D12CommandQueue), reinterpret_cast<void **>(&queue));
    ok(hr == DXGI_ERROR_DEVICE_REMOVED, "%s: CreateCommandQueue %#lx\n", how, hr);
    ok(!queue, "%s: object %p\n", how, queue);
    if (queue) queue->Release();

    hr = env->device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator),
            reinterpret_cast<void **>(&allocator));
    ok(hr == DXGI_ERROR_DEVICE_REMOVED, "%s: CreateCommandAllocator %#lx\n", how, hr);
    ok(!allocator, "%s: object %p\n", how, allocator);
    if (allocator) allocator->Release();

    hr = env->device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, env->allocator, NULL,
            __uuidof(ID3D12GraphicsCommandList), reinterpret_cast<void **>(&list));
    ok(hr == DXGI_ERROR_DEVICE_REMOVED, "%s: CreateCommandList %#lx\n", how, hr);
    ok(!list, "%s: object %p\n", how, list);
    if (list) list->Release();

    hr = env->device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), reinterpret_cast<void **>(&fence));
    ok(hr == DXGI_ERROR_DEVICE_REMOVED, "%s: CreateFence %#lx\n", how, hr);
    ok(!fence, "%s: object %p\n", how, fence);
    if (fence) fence->Release();

    heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap_desc.NumDescriptors = 1;
    hr = env->device->CreateDescriptorHeap(&heap_desc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&views));
    ok(hr == DXGI_ERROR_DEVICE_REMOVED, "%s: CreateDescriptorHeap %#lx\n", how, hr);
    ok(!views, "%s: object %p\n", how, views);
    if (views) views->Release();

    hr = env->device->CreateRootSignature(0, env->root_blob->GetBufferPointer(), env->root_blob->GetBufferSize(),
            __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&root));
    ok(hr == S_OK, "%s: CreateRootSignature %#lx\n", how, hr);
    if (root) root->Release();

    BufferDesc(&desc, 0x10000);
    hr = env->device->CreateCommittedResource(&upload, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ,
            NULL, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&resource));
    ok(hr == DXGI_ERROR_DEVICE_REMOVED, "%s: CreateCommittedResource %#lx\n", how, hr);
    ok(!resource, "%s: object %p\n", how, resource);
    if (resource) resource->Release();

    heap.SizeInBytes = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    heap.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    hr = env->device->CreateHeap(&heap, __uuidof(ID3D12Heap), reinterpret_cast<void **>(&memory));
    ok(hr == DXGI_ERROR_DEVICE_REMOVED, "%s: CreateHeap %#lx\n", how, hr);
    ok(!memory, "%s: object %p\n", how, memory);
    if (memory) memory->Release();

    resource = NULL;
    BufferDesc(&desc, D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT);
    hr = env->device->CreatePlacedResource(env->heap, 0, &desc, D3D12_RESOURCE_STATE_COMMON, NULL,
            __uuidof(ID3D12Resource), reinterpret_cast<void **>(&resource));
    ok(hr == DXGI_ERROR_DEVICE_REMOVED, "%s: CreatePlacedResource %#lx\n", how, hr);
    ok(!resource, "%s: object %p\n", how, resource);
    if (resource) resource->Release();
    resource = NULL;

    BufferDesc(&desc, D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT);
    hr = env->device->CreateReservedResource(&desc, D3D12_RESOURCE_STATE_COMMON, NULL, __uuidof(ID3D12Resource),
            reinterpret_cast<void **>(&resource));
    ok(hr == DXGI_ERROR_DEVICE_REMOVED, "%s: CreateReservedResource %#lx\n", how, hr);
    ok(!resource, "%s: object %p\n", how, resource);
    if (resource) resource->Release();

    query_desc.Type = D3D12_QUERY_HEAP_TYPE_OCCLUSION;
    query_desc.Count = 1;
    hr = env->device->CreateQueryHeap(&query_desc, __uuidof(ID3D12QueryHeap), reinterpret_cast<void **>(&queries));
    ok(hr == DXGI_ERROR_DEVICE_REMOVED, "%s: CreateQueryHeap %#lx\n", how, hr);
    ok(!queries, "%s: object %p\n", how, queries);
    if (queries) queries->Release();

    argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH;
    signature_desc.ByteStride = sizeof(D3D12_DISPATCH_ARGUMENTS);
    signature_desc.NumArgumentDescs = 1;
    signature_desc.pArgumentDescs = &argument;
    hr = env->device->CreateCommandSignature(&signature_desc, NULL, __uuidof(ID3D12CommandSignature),
            reinterpret_cast<void **>(&signature));
    ok(hr == DXGI_ERROR_DEVICE_REMOVED, "%s: CreateCommandSignature %#lx\n", how, hr);
    ok(!signature, "%s: object %p\n", how, signature);
    if (signature) signature->Release();

    if (SUCCEEDED(env->device->QueryInterface(__uuidof(ID3D12Device4), reinterpret_cast<void **>(&device4))))
    {
        hr = device4->CreateCommandList1(0, D3D12_COMMAND_LIST_TYPE_DIRECT, D3D12_COMMAND_LIST_FLAG_NONE,
                __uuidof(ID3D12GraphicsCommandList), reinterpret_cast<void **>(&list));
        ok(hr == DXGI_ERROR_DEVICE_REMOVED, "%s: CreateCommandList1 %#lx\n", how, hr);
        ok(!list, "%s: object %p\n", how, list);
        if (list) list->Release();
        device4->Release();
    }

    completed = env->fence->GetCompletedValue();
    ok(completed == ~0ull, "%s: completed value %#I64x\n", how, completed);

    event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(event != NULL, "%s: CreateEventW %lu\n", how, GetLastError());
    if (event)
    {
        hr = env->fence->SetEventOnCompletion(~0ull - 1, event);
        ok(hr == S_OK, "%s: SetEventOnCompletion %#lx\n", how, hr);
        ok(WaitForSingleObject(event, 0) == WAIT_OBJECT_0, "%s: completion event not set\n", how);
        CloseHandle(event);
    }

    hr = env->device->GetDeviceRemovedReason();
    ok(hr == reason, "%s: removed reason at the end %#lx\n", how, hr);
}

static void CheckLateWork(BOOL by_request)
{
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_READBACK };
    ID3D12GraphicsCommandList *list = NULL;
    ID3D12Resource *readback = NULL;
    ID3D12CommandList *lists[1];
    ID3D12Device5 *device5 = NULL;
    volatile DWORD *source = NULL, *result = NULL;
    struct removed_env env;
    D3D12_RESOURCE_DESC desc;
    BOOL removed;
    HRESULT hr;

    if (!CreateEnv(&env))
        return;
    BufferDesc(&desc, 0x10000);
    hr = env.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, NULL,
            __uuidof(ID3D12Resource), reinterpret_cast<void **>(&readback));
    ok(hr == S_OK, "CreateCommittedResource for the result: %#lx\n", hr);
    hr = env.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, env.allocator, NULL,
            __uuidof(ID3D12GraphicsCommandList), reinterpret_cast<void **>(&list));
    ok(hr == S_OK, "CreateCommandList: %#lx\n", hr);
    if (readback && list)
    {
        env.upload->Map(0, NULL, const_cast<void **>(reinterpret_cast<volatile void **>(&source)));
        readback->Map(0, NULL, const_cast<void **>(reinterpret_cast<volatile void **>(&result)));
        ok(source && result, "Map: %p, %p\n", source, result);
    }
    if (source && result)
    {
        list->CopyBufferRegion(readback, 0, env.upload, 0, 0x10000);
        hr = list->Close();
        ok(hr == S_OK, "Close: %#lx\n", hr);
        lists[0] = list;
        source[0] = 0x11111111;
        env.queue->ExecuteCommandLists(1, lists);
        ok(d3d12_test_wait_queue(env.device, env.queue, D3D12_TEST_WAIT), "the first copy did not finish\n");
        ok(result[0] == 0x11111111, "the first copy left %#lx\n", result[0]);

        source[0] = 0x22222222;
        if (by_request && SUCCEEDED(env.device->QueryInterface(__uuidof(ID3D12Device5), reinterpret_cast<void **>(&device5))))
        {
            removed = RemoveByRequest(&env, device5);
            device5->Release();
        }
        else
        {
            removed = RemoveWithInvalidCall(&env);
        }
        ok(removed, "the device was not removed\n");
        env.queue->ExecuteCommandLists(1, lists);
        env.queue->Release();
        env.queue = NULL;
        ok(result[0] == 0x11111111, "by request %d: work given to a removed device still ran, %#lx\n", by_request, result[0]);
    }
    if (list) list->Release();
    if (readback) readback->Release();
    DestroyEnv(&env);
}

static void RunRemovedCalls(void *)
{
    struct removed_env env;
    ID3D12Device5 *device5;
    BOOL removed;

    if (!CreateEnv(&env))
    {
        skip("no device\n");
        return;
    }
    removed = RemoveWithInvalidCall(&env);
    ok(removed, "an invalid constant buffer view did not remove the device\n");
    if (removed)
        CheckCalls(&env, "invalid call", DXGI_ERROR_INVALID_CALL);
    DestroyEnv(&env);

    if (!CreateEnv(&env))
        return;
    if (FAILED(env.device->QueryInterface(__uuidof(ID3D12Device5), reinterpret_cast<void **>(&device5))))
    {
        skip("ID3D12Device5 is not available\n");
        DestroyEnv(&env);
        return;
    }
    removed = RemoveByRequest(&env, device5);
    device5->Release();
    ok(removed, "RemoveDevice did not remove the device\n");
    if (removed)
        CheckCalls(&env, "removal request", DXGI_ERROR_DEVICE_REMOVED);
    DestroyEnv(&env);
    CheckLateWork(TRUE);
    CheckLateWork(FALSE);
}

START_TEST(removed_calls)
{
    d3d12_test_bounded("removed_calls", RunRemovedCalls, NULL, D3D12_TEST_BUDGET);
}
