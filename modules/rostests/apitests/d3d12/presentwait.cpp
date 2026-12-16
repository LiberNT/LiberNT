/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Direct3D 12 Present while the queue waits on a fence the CPU signals later
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "d3d12_apitest.h"

/* Shared with the thread, which keeps the swap chain and this state until Present returns */
struct present_call
{
    LONG references;
    IDXGISwapChain3 *chain;
    UINT interval;
    HRESULT hr;
};

static void ReleaseCall(struct present_call *call)
{
    if (InterlockedDecrement(&call->references))
        return;
    call->chain->Release();
    HeapFree(GetProcessHeap(), 0, call);
}

static DWORD WINAPI PresentThread(void *argument)
{
    struct present_call *call = static_cast<struct present_call *>(argument);

    call->hr = call->chain->Present(call->interval, 0);
    ReleaseCall(call);
    return 0;
}

static HANDLE StartPresent(IDXGISwapChain3 *chain, UINT interval, struct present_call **started)
{
    struct present_call *call;
    HANDLE thread;

    call = static_cast<struct present_call *>(HeapAlloc(GetProcessHeap(), 0, sizeof(*call)));
    ok(call != NULL, "HeapAlloc failed\n");
    if (!call)
        return NULL;
    call->references = 2;
    call->chain = chain;
    call->interval = interval;
    call->hr = E_FAIL;
    chain->AddRef();
    thread = CreateThread(NULL, 0, PresentThread, call, 0, NULL);
    ok(thread != NULL, "CreateThread: %lu\n", GetLastError());
    if (!thread)
    {
        ReleaseCall(call);
        ReleaseCall(call);
        return NULL;
    }
    *started = call;
    return thread;
}

/* Present may wait for the thread that owns the window, so this one keeps handling its messages */
static BOOL WaitForPresent(HANDLE thread)
{
    DWORD wait;
    MSG msg;

    for (;;)
    {
        wait = MsgWaitForMultipleObjects(1, &thread, FALSE, D3D12_TEST_BUDGET, QS_ALLINPUT);
        if (wait != WAIT_OBJECT_0 + 1)
            return wait == WAIT_OBJECT_0;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
}

static BOOL FinishPresent(HANDLE thread, struct present_call *call, HRESULT *hr)
{
    BOOL returned = WaitForPresent(thread);

    if (returned)
        *hr = call->hr;
    CloseHandle(thread);
    ReleaseCall(call);
    return returned;
}

/* FALSE when a Present or the queue still runs, so nothing they use can be released */
static BOOL TestPresentBeforeSignal(struct d3d12_test_context *context, IDXGISwapChain3 *chain, UINT interval)
{
    struct present_call *call = NULL;
    ID3D12Fence *fence = NULL;
    HANDLE thread;
    UINT index;
    HRESULT hr;

    hr = context->device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence),
                                      reinterpret_cast<void **>(&fence));
    ok(hr == S_OK && fence, "CreateFence %#lx\n", hr);
    if (!fence)
        return TRUE;

    index = chain->GetCurrentBackBufferIndex();
    hr = context->queue->Wait(fence, 1);
    ok(hr == S_OK, "Wait %#lx\n", hr);
    if (hr != S_OK)
    {
        fence->Release();
        return TRUE;
    }

    thread = StartPresent(chain, interval, &call);
    if (thread)
    {
        ok(WaitForPresent(thread),
           "Present(%u, 0) waited for a fence only the caller signals after it returns\n", interval);
        ok(fence->GetCompletedValue() == 0, "Fence completed at %I64u before the CPU signaled it\n",
           fence->GetCompletedValue());
    }
    hr = fence->Signal(1);
    ok(hr == S_OK, "Signal %#lx\n", hr);
    if (thread && !FinishPresent(thread, call, &hr))
    {
        ok(FALSE, "Present(%u, 0) never returned after the signal\n", interval);
        return FALSE;
    }
    if (!d3d12_test_wait_queue(context->device, context->queue, D3D12_TEST_BUDGET))
    {
        ok(FALSE, "The queue never drained\n");
        return FALSE;
    }
    fence->Release();
    if (!thread)
        return TRUE;
    ok(hr == S_OK, "Present(%u, 0) %#lx\n", interval, hr);
    ok(chain->GetCurrentBackBufferIndex() == (index + 1) % 2, "Back buffer %u after Present, expected %u\n",
       chain->GetCurrentBackBufferIndex(), (index + 1) % 2);

    thread = StartPresent(chain, interval, &call);
    if (!thread)
        return TRUE;
    if (!FinishPresent(thread, call, &hr))
    {
        ok(FALSE, "Present after the signal did not return\n");
        return FALSE;
    }
    ok(hr == S_OK, "Present(%u, 0) after the signal %#lx\n", interval, hr);
    ok(chain->GetCurrentBackBufferIndex() == index, "Back buffer %u after the second Present, expected %u\n",
       chain->GetCurrentBackBufferIndex(), index);
    if (!d3d12_test_wait_queue(context->device, context->queue, D3D12_TEST_BUDGET))
    {
        ok(FALSE, "The queue never drained after the second Present\n");
        return FALSE;
    }
    return TRUE;
}

/* More frames than any swap chain queues: they can only all be accepted when earlier ones retire */
#define PARKED_PRESENTS 40

/* A second queue waits for work that only comes after the frames, as it does when a game hands a frame to compute */
static void TestPresentWithParkedQueue(struct d3d12_test_context *context, IDXGISwapChain3 *chain, UINT interval)
{
    D3D12_COMMAND_QUEUE_DESC desc = {};
    ID3D12CommandQueue *parked = NULL;
    ID3D12Fence *fence = NULL;
    UINT accepted;
    HRESULT hr;

    desc.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
    hr = context->device->CreateCommandQueue(&desc, __uuidof(ID3D12CommandQueue), reinterpret_cast<void **>(&parked));
    ok(hr == S_OK && parked, "CreateCommandQueue %#lx\n", hr);
    hr = context->device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence),
                                      reinterpret_cast<void **>(&fence));
    ok(hr == S_OK && fence, "CreateFence %#lx\n", hr);
    if (parked && fence)
    {
        hr = parked->Wait(fence, 1);
        ok(hr == S_OK, "Wait %#lx\n", hr);
        for (accepted = 0; accepted < PARKED_PRESENTS; ++accepted)
        {
            hr = chain->Present(interval, 0);
            if (hr != S_OK)
                break;
        }
        ok(accepted == PARKED_PRESENTS, "Present(%u, 0) %u returned %#lx while another queue waits\n", interval,
           accepted, hr);
        ok(fence->GetCompletedValue() == 0, "Fence completed at %I64u before the CPU signaled it\n",
           fence->GetCompletedValue());
        if (accepted == PARKED_PRESENTS)
        {
            ok(d3d12_test_wait_queue(context->device, context->queue, D3D12_TEST_BUDGET),
               "The presenting queue never drained\n");
            hr = chain->ResizeBuffers(2, 64, 64, DXGI_FORMAT_R8G8B8A8_UNORM, 0);
            ok(hr == S_OK, "ResizeBuffers %#lx while another queue waits\n", hr);
        }
        hr = fence->Signal(1);
        ok(hr == S_OK, "Signal %#lx\n", hr);
        ok(d3d12_test_wait_queue(context->device, parked, D3D12_TEST_BUDGET), "The parked queue never drained\n");
        ok(d3d12_test_wait_queue(context->device, context->queue, D3D12_TEST_BUDGET), "The queue never drained\n");
    }
    if (fence)
        fence->Release();
    if (parked)
        parked->Release();
}

START_TEST(presentwait)
{
    struct d3d12_test_context context;
    DXGI_SWAP_CHAIN_DESC desc = {};
    IDXGISwapChain3 *chain3 = NULL;
    IDXGISwapChain *chain = NULL;
    IDXGIFactory *factory = NULL;
    HWND window;
    HRESULT hr;

    if (!d3d12_test_init(&context))
    {
        skip("No D3D12 device\n");
        return;
    }
    hr = context.list->Close();
    ok(hr == S_OK, "Close the initial list: %#lx\n", hr);
    hr = CreateDXGIFactory1(__uuidof(IDXGIFactory), reinterpret_cast<void **>(&factory));
    ok(hr == S_OK && factory, "CreateDXGIFactory1: %#lx\n", hr);
    window = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"d3d12 present wait", WS_POPUP | WS_VISIBLE, 0, 0, 64, 64,
                             NULL, NULL, NULL, NULL);
    ok(window != NULL, "CreateWindow: %lu\n", GetLastError());
    if (factory && window)
    {
        desc.BufferDesc.Width = 64;
        desc.BufferDesc.Height = 64;
        desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.OutputWindow = window;
        desc.Windowed = TRUE;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        hr = factory->CreateSwapChain(context.queue, &desc, &chain);
        ok(hr == S_OK && chain, "CreateSwapChain %#lx\n", hr);
        if (chain)
        {
            hr = chain->QueryInterface(__uuidof(IDXGISwapChain3), reinterpret_cast<void **>(&chain3));
            ok(hr == S_OK && chain3, "QueryInterface(IDXGISwapChain3) %#lx\n", hr);
        }
        if (chain3)
        {
            if (!TestPresentBeforeSignal(&context, chain3, 0) || !TestPresentBeforeSignal(&context, chain3, 1))
                return;
            TestPresentWithParkedQueue(&context, chain3, 0);
            TestPresentWithParkedQueue(&context, chain3, 1);
            chain3->Release();
        }
        if (chain)
            chain->Release();
    }
    if (window)
        DestroyWindow(window);
    if (factory)
        factory->Release();
    d3d12_test_destroy(&context);
}
