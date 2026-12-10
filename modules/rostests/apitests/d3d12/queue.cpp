/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Free-threaded command queue submission with per-wait fences
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "d3d12_apitest.h"

#define QUEUE_THREADS 4
#define QUEUE_SUBMISSIONS 8

struct queue_thread
{
    ID3D12Device *device;
    ID3D12CommandQueue *queue;
    UINT index;
    UINT completed;
    HRESULT failure;
};

static DWORD WINAPI QueueThread(void *parameter)
{
    struct queue_thread *thread = static_cast<struct queue_thread *>(parameter);
    ID3D12CommandAllocator *allocator = NULL;
    ID3D12GraphicsCommandList *list = NULL;
    ID3D12DescriptorHeap *heap = NULL;
    ID3D12Resource *target;
    D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {};
    D3D12_CPU_DESCRIPTOR_HANDLE rtv;
    HANDLE event = CreateEventA(NULL, FALSE, FALSE, NULL);
    FLOAT color[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    HRESULT hr;

    heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    heap_desc.NumDescriptors = 1;
    thread->device->CreateDescriptorHeap(&heap_desc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&heap));
    thread->device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator),
            reinterpret_cast<void **>(&allocator));
    target = d3d12_test_create_target(thread->device, DXGI_FORMAT_R8G8B8A8_UNORM);
    if (!heap || !allocator || !target)
    {
        thread->failure = E_FAIL;
        goto done;
    }
    rtv = heap->GetCPUDescriptorHandleForHeapStart();
    thread->device->CreateRenderTargetView(target, NULL, rtv);
    hr = thread->device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator, NULL,
            __uuidof(ID3D12GraphicsCommandList), reinterpret_cast<void **>(&list));
    if (FAILED(hr))
    {
        thread->failure = hr;
        goto done;
    }
    list->Close();
    for (UINT i = 0; i < QUEUE_SUBMISSIONS; ++i)
    {
        ID3D12CommandList *lists[1] = { list };
        ID3D12Fence *fence = NULL;

        color[0] = (FLOAT)thread->index / QUEUE_THREADS;
        allocator->Reset();
        list->Reset(allocator, NULL);
        list->ClearRenderTargetView(rtv, color, 0, NULL);
        list->Close();
        thread->queue->ExecuteCommandLists(1, lists);
        hr = thread->device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence),
                reinterpret_cast<void **>(&fence));
        if (SUCCEEDED(hr)) hr = thread->queue->Signal(fence, 1);
        if (SUCCEEDED(hr)) hr = fence->SetEventOnCompletion(1, event);
        if (SUCCEEDED(hr) && WaitForSingleObject(event, D3D12_TEST_WAIT) != WAIT_OBJECT_0) hr = HRESULT_FROM_WIN32(WAIT_TIMEOUT);
        if (fence) fence->Release();
        if (FAILED(hr))
        {
            thread->failure = hr;
            break;
        }
        ++thread->completed;
    }
done:
    if (list) list->Release();
    if (target) target->Release();
    if (allocator) allocator->Release();
    if (heap) heap->Release();
    CloseHandle(event);
    return 0;
}

static void CheckBurstOrdering(struct d3d12_test_context *context)
{
    D3D12_COMMAND_QUEUE_DESC qdesc = {};
    ID3D12CommandQueue *queue2 = NULL;
    ID3D12CommandAllocator *alloc2 = NULL;
    ID3D12GraphicsCommandList *list_red = NULL;
    ID3D12GraphicsCommandList *list_green = NULL;
    ID3D12Fence *cross_fence = NULL;
    ID3D12Resource *rt = NULL;
    ID3D12DescriptorHeap *heap = NULL;
    D3D12_DESCRIPTOR_HEAP_DESC hdesc = {};
    D3D12_CPU_DESCRIPTOR_HANDLE rtv;
    const FLOAT red[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    const FLOAT green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    UINT64 fence_val = 100;
    DWORD pixel = 0;
    HRESULT hr;

    qdesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    hr = context->device->CreateCommandQueue(&qdesc, __uuidof(ID3D12CommandQueue), reinterpret_cast<void **>(&queue2));
    ok(hr == S_OK && queue2 != NULL, "CreateCommandQueue(2) failed: %#lx\n", hr);
    hr = context->device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
            __uuidof(ID3D12CommandAllocator), reinterpret_cast<void **>(&alloc2));
    ok(hr == S_OK && alloc2 != NULL, "CreateCommandAllocator(2) failed: %#lx\n", hr);
    if (alloc2)
    {
        hr = context->device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc2, NULL,
                __uuidof(ID3D12GraphicsCommandList), reinterpret_cast<void **>(&list_red));
        hr = context->device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc2, NULL,
                __uuidof(ID3D12GraphicsCommandList), reinterpret_cast<void **>(&list_green));
    }
    hr = context->device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence),
            reinterpret_cast<void **>(&cross_fence));
    hdesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    hdesc.NumDescriptors = 1;
    hr = context->device->CreateDescriptorHeap(&hdesc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&heap));
    rt = d3d12_test_create_target(context->device, DXGI_FORMAT_R8G8B8A8_UNORM);
    if (!queue2 || !alloc2 || !list_red || !list_green || !cross_fence || !heap || !rt)
    {
        if (rt) rt->Release();
        if (heap) heap->Release();
        if (cross_fence) cross_fence->Release();
        if (list_green) list_green->Release();
        if (list_red) list_red->Release();
        if (alloc2) alloc2->Release();
        if (queue2) queue2->Release();
        return;
    }

    rtv = heap->GetCPUDescriptorHandleForHeapStart();
    context->device->CreateRenderTargetView(rt, NULL, rtv);
    list_red->ClearRenderTargetView(rtv, red, 0, NULL);
    list_red->Close();
    list_green->ClearRenderTargetView(rtv, green, 0, NULL);
    list_green->Close();

    for (UINT i = 0; i < 24; ++i)
    {
        ID3D12CommandList *lists2[1] = { list_red };
        queue2->ExecuteCommandLists(1, lists2);
        hr = queue2->Signal(cross_fence, i + 1);
        ok(hr == S_OK, "burst Signal(%u) failed: %#lx\n", i + 1, hr);
        hr = context->queue->Wait(cross_fence, i + 1);
        ok(hr == S_OK, "burst Wait(%u) failed: %#lx\n", i + 1, hr);
    }

    {
        ID3D12CommandList *lists1[1] = { list_green };
        context->queue->ExecuteCommandLists(1, lists1);
    }

    hr = context->queue->Signal(context->fence, fence_val);
    ok(hr == S_OK, "final Signal failed: %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = context->fence->SetEventOnCompletion(fence_val, context->event);
        ok(hr == S_OK, "SetEventOnCompletion failed: %#lx\n", hr);
        ok(WaitForSingleObject(context->event, D3D12_TEST_WAIT) == WAIT_OBJECT_0,
                "burst cross-queue fence did not complete\n");
    }

    ok(d3d12_test_read_texel(context, rt, D3D12_RESOURCE_STATE_RENDER_TARGET, 4, 4, &pixel),
            "burst ordering readback failed\n");
    ok(pixel == 0xff00ff00u, "burst cross-queue final pixel 0x%08lx, expected 0xff00ff00\n", pixel);

    rt->Release();
    heap->Release();
    cross_fence->Release();
    list_green->Release();
    list_red->Release();
    alloc2->Release();
    queue2->Release();
}

static void RunQueue(void *)
{
    struct d3d12_test_context context;
    struct queue_thread threads[QUEUE_THREADS] = {};
    HANDLE handles[QUEUE_THREADS];
    DWORD wait;

    if (!d3d12_test_init(&context)) return;
    for (UINT i = 0; i < QUEUE_THREADS; ++i)
    {
        threads[i].device = context.device;
        threads[i].queue = context.queue;
        threads[i].index = i;
        handles[i] = CreateThread(NULL, 0, QueueThread, &threads[i], 0, NULL);
        ok(handles[i] != NULL, "CreateThread %u failed\n", i);
    }
    wait = WaitForMultipleObjects(QUEUE_THREADS, handles, TRUE, D3D12_TEST_BUDGET);
    ok(wait == WAIT_OBJECT_0, "threads did not finish: %lu\n", wait);
    if (wait != WAIT_OBJECT_0) return;
    for (UINT i = 0; i < QUEUE_THREADS; ++i)
    {
        ok(threads[i].failure == S_OK, "thread %u failed with %#lx after %u iterations\n", i, threads[i].failure,
                threads[i].completed);
        ok(threads[i].completed == QUEUE_SUBMISSIONS, "thread %u completed %u iterations\n", i, threads[i].completed);
        if (handles[i]) CloseHandle(handles[i]);
    }
    CheckBurstOrdering(&context);
    ok(context.device->GetDeviceRemovedReason() == S_OK, "device removed: %#lx\n",
            context.device->GetDeviceRemovedReason());
    d3d12_test_destroy(&context);
}

START_TEST(queue)
{
    d3d12_test_bounded("queue", RunQueue, NULL, D3D12_TEST_BUDGET + D3D12_TEST_WAIT);
}
