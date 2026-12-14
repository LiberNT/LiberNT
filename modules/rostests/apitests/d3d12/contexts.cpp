/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Fence waits on several command queues end once the GPU has passed their values
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "d3d12_apitest.h"

#define CONTEXT_COUNT 4
#define CONTEXT_BATCH 8
#define CONTEXT_ROUNDS 32

struct context_queue
{
    ID3D12CommandQueue *queue;
    ID3D12CommandAllocator *allocator;
    ID3D12GraphicsCommandList *lists[CONTEXT_BATCH];
    ID3D12Resource *target;
    ID3D12Fence *fence;
    HANDLE events[CONTEXT_BATCH];
    UINT64 value;
};

static BOOL CreateContextQueue(struct d3d12_test_context *context, struct context_queue *queue, UINT index)
{
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = d3d12_test_rtv(context, index);
    const FLOAT color[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    D3D12_COMMAND_QUEUE_DESC desc = {};

    desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    queue->target = d3d12_test_create_target(context->device, DXGI_FORMAT_R8G8B8A8_UNORM);
    if (!queue->target ||
        FAILED(context->device->CreateCommandQueue(&desc, __uuidof(ID3D12CommandQueue),
                                                   reinterpret_cast<void **>(&queue->queue))) ||
        FAILED(context->device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator),
                                                       reinterpret_cast<void **>(&queue->allocator))) ||
        FAILED(context->device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence),
                                            reinterpret_cast<void **>(&queue->fence))))
    {
        return FALSE;
    }
    context->device->CreateRenderTargetView(queue->target, NULL, rtv);
    for (UINT i = 0; i < CONTEXT_BATCH; ++i)
    {
        queue->events[i] = CreateEventA(NULL, FALSE, FALSE, NULL);
        if (!queue->events[i] ||
            FAILED(context->device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, queue->allocator, NULL,
                                                      __uuidof(ID3D12GraphicsCommandList),
                                                      reinterpret_cast<void **>(&queue->lists[i]))))
        {
            return FALSE;
        }
        queue->lists[i]->ClearRenderTargetView(rtv, color, 0, NULL);
        if (FAILED(queue->lists[i]->Close()))
            return FALSE;
    }
    return TRUE;
}

static void DestroyContextQueue(struct context_queue *queue)
{
    for (UINT i = 0; i < CONTEXT_BATCH; ++i)
    {
        if (queue->lists[i]) queue->lists[i]->Release();
        if (queue->events[i]) CloseHandle(queue->events[i]);
    }
    if (queue->fence) queue->fence->Release();
    if (queue->allocator) queue->allocator->Release();
    if (queue->queue) queue->queue->Release();
    if (queue->target) queue->target->Release();
}

static BOOL SubmitBatch(struct context_queue *queue, UINT index)
{
    for (UINT i = 0; i < CONTEXT_BATCH; ++i)
    {
        ID3D12CommandList *lists[1] = { queue->lists[i] };
        HRESULT hr;

        queue->queue->ExecuteCommandLists(1, lists);
        hr = queue->queue->Signal(queue->fence, queue->value + i + 1);
        if (SUCCEEDED(hr)) hr = queue->fence->SetEventOnCompletion(queue->value + i + 1, queue->events[i]);
        ok(hr == S_OK, "queue %u: value %lu can not be submitted: %#lx\n", index, (ULONG)queue->value + i + 1, hr);
        if (FAILED(hr)) return FALSE;
    }
    return TRUE;
}

static BOOL WaitForBatch(struct context_queue *queue, UINT index)
{
    for (UINT i = 0; i < CONTEXT_BATCH; ++i)
    {
        DWORD wait = WaitForSingleObject(queue->events[i], D3D12_TEST_WAIT);

        ok(wait == WAIT_OBJECT_0, "queue %u: the wait for %lu did not end (%lu), and the fence is at %lu\n", index,
           (ULONG)queue->value + i + 1, wait, (ULONG)queue->fence->GetCompletedValue());
        if (wait != WAIT_OBJECT_0) return FALSE;
    }
    queue->value += CONTEXT_BATCH;
    ok(queue->fence->GetCompletedValue() == queue->value, "queue %u: the fence is at %lu, expected %lu\n", index,
       (ULONG)queue->fence->GetCompletedValue(), (ULONG)queue->value);
    return TRUE;
}

static void RunContexts(void *)
{
    struct context_queue queues[CONTEXT_COUNT] = {};
    struct d3d12_test_context context;
    BOOL running = TRUE;
    HRESULT hr;

    if (!d3d12_test_init(&context)) return;
    for (UINT i = 0; i < CONTEXT_COUNT && running; ++i)
    {
        running = CreateContextQueue(&context, &queues[i], i);
        ok(running, "queue %u can not be created\n", i);
    }
    for (UINT round = 0; round < CONTEXT_ROUNDS && running; ++round)
    {
        for (UINT i = 0; i < CONTEXT_COUNT && running; ++i)
            running = SubmitBatch(&queues[i], i);
        for (UINT i = 0; i < CONTEXT_COUNT && running; ++i)
            running = WaitForBatch(&queues[i], i);
    }
    hr = context.device->GetDeviceRemovedReason();
    ok(hr == S_OK, "device removed: %#lx\n", hr);
    /* The GPU may still use the objects of a batch that did not finish */
    if (!running) return;
    for (UINT i = 0; i < CONTEXT_COUNT; ++i)
        DestroyContextQueue(&queues[i]);
    d3d12_test_destroy(&context);
}

START_TEST(contexts)
{
    d3d12_test_bounded("contexts", RunContexts, NULL, D3D12_TEST_BUDGET * 4);
}
