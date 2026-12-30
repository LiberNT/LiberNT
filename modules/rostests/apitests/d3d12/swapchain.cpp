/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Source region, tearing presents and frame latency of Direct3D 12 window swap chains
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"
#include <dxgi1_5.h>
#include <libernt/dxgi_frames.h>
#include <libernt/dwmflip.h>

#define SWAPCHAIN_WIDTH 128u
#define SWAPCHAIN_HEIGHT 96u
#define SOURCE_WIDTH 64u
#define SOURCE_HEIGHT 48u
#define TEARING_FRAMES 60u
#define TEARING_SUSTAINED_FRAMES 240u
#define TEARING_BURST_SLOTS 3u

static void CheckSourceSize(IDXGISwapChain3 *chain, UINT width, UINT height, HRESULT expected,
        UINT expected_width, UINT expected_height)
{
    UINT actual_width = ~0u, actual_height = ~0u;
    HRESULT hr = chain->SetSourceSize(width, height);
    HRESULT query = chain->GetSourceSize(&actual_width, &actual_height);

    ok(hr == expected, "SetSourceSize(%u, %u) = %#lx, expected %#lx\n", width, height, hr, expected);
    ok(query == S_OK && actual_width == expected_width && actual_height == expected_height,
       "After SetSourceSize(%u, %u): GetSourceSize %#lx %u x %u, expected %u x %u\n", width, height, query,
       actual_width, actual_height, expected_width, expected_height);
}

static BOOL ScreenColorNear(HDC screen, POINT origin, LONG x, LONG y, COLORREF expected)
{
    COLORREF pixel = GetPixel(screen, origin.x + x, origin.y + y);

    return pixel != CLR_INVALID &&
           abs((int)GetRValue(pixel) - (int)GetRValue(expected)) <= 8 &&
           abs((int)GetGValue(pixel) - (int)GetGValue(expected)) <= 8 &&
           abs((int)GetBValue(pixel) - (int)GetBValue(expected)) <= 8;
}

static BOOL WaitForScreenColor(HDC screen, POINT origin, LONG x, LONG y, COLORREF expected)
{
    DWORD start = GetTickCount();

    do
    {
        if (ScreenColorNear(screen, origin, x, y, expected))
            return TRUE;
        Sleep(10);
    } while (GetTickCount() - start < 2000);
    return FALSE;
}

/* The top-left source quadrant is red, the rest of the back buffer blue. */
static BOOL PresentQuadrant(struct d3d12_test_context *context, IDXGISwapChain3 *chain, UINT flags = 0, bool reverse = false, UINT interval = 0)
{
    static const FLOAT blue[4] = {0.0f, 0.0f, 1.0f, 1.0f}, red[4] = {1.0f, 0.0f, 0.0f, 1.0f};
    D3D12_RECT quadrant = {0, 0, (LONG)SOURCE_WIDTH, (LONG)SOURCE_HEIGHT};
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = d3d12_test_rtv(context, 0);
    ID3D12Resource *buffer = NULL;
    HRESULT hr;

    hr = chain->GetBuffer(chain->GetCurrentBackBufferIndex(), __uuidof(ID3D12Resource),
                          reinterpret_cast<void **>(&buffer));
    ok(hr == S_OK && buffer, "GetBuffer: %#lx\n", hr);
    if (!buffer)
        return FALSE;
    context->device->CreateRenderTargetView(buffer, NULL, rtv);
    hr = context->allocator->Reset();
    ok(hr == S_OK, "allocator Reset: %#lx\n", hr);
    hr = context->list->Reset(context->allocator, NULL);
    ok(hr == S_OK, "list Reset: %#lx\n", hr);
    d3d12_test_transition(context->list, buffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    context->list->ClearRenderTargetView(rtv, reverse ? red : blue, 0, NULL);
    context->list->ClearRenderTargetView(rtv, reverse ? blue : red, 1, &quadrant);
    d3d12_test_transition(context->list, buffer, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
    buffer->Release();
    if (!d3d12_test_execute(context, context->list, D3D12_TEST_WAIT))
        return FALSE;
    hr = chain->Present(interval, flags);
    ok(hr == S_OK, "Present with flags %#x: %#lx\n", flags, hr);
    return hr == S_OK;
}

static IDXGISwapChain3 *CreateChain(struct d3d12_test_context *context, IDXGIFactory2 *factory, HWND window, UINT flags,
        UINT width = SWAPCHAIN_WIDTH, UINT height = SWAPCHAIN_HEIGHT, UINT count = 2,
        DXGI_FORMAT format = DXGI_FORMAT_B8G8R8A8_UNORM)
{
    DXGI_SWAP_CHAIN_DESC1 desc = {};
    IDXGISwapChain1 *chain1 = NULL;
    IDXGISwapChain3 *chain = NULL;
    HRESULT hr;

    desc.Width = width;
    desc.Height = height;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = count;
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.Flags = flags;
    hr = factory->CreateSwapChainForHwnd(context->queue, window, &desc, NULL, NULL, &chain1);
    ok(hr == S_OK && chain1, "CreateSwapChainForHwnd with flags %#x: %#lx\n", flags, hr);
    if (!chain1)
        return NULL;
    hr = chain1->QueryInterface(__uuidof(IDXGISwapChain3), reinterpret_cast<void **>(&chain));
    ok(hr == S_OK && chain, "IDXGISwapChain3: %#lx\n", hr);
    chain1->Release();
    return chain;
}

static void TracePresents(struct d3d12_test_context *context, IDXGIFactory2 *factory, HWND window)
{
    LARGE_INTEGER start, end, frequency;
    IDXGISwapChain3 *chain;
    UINT frames = 0;

    chain = CreateChain(context, factory, window, 0);
    if (!chain)
        return;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
    while (frames < TEARING_FRAMES && PresentQuadrant(context, chain))
        ++frames;
    QueryPerformanceCounter(&end);
    ok(frames == TEARING_FRAMES, "%u of %u presents succeeded\n", frames, TEARING_FRAMES);
    trace("%u presents with a sync interval of 0 took %lu ms\n", frames,
          (ULONG)((end.QuadPart - start.QuadPart) * 1000 / frequency.QuadPart));
    d3d12_test_wait_queue(context->device, context->queue, D3D12_TEST_WAIT);
    chain->Release();
}

/* Keep copy surfaces busy without waiting for the queue on every present. */
static void TestSustainedTearingPresents(struct d3d12_test_context *context, IDXGIFactory2 *factory,
        HWND window, HDC screen, POINT origin)
{
    static const FLOAT blue[4] = {0.0f, 0.0f, 1.0f, 1.0f}, green[4] = {0.0f, 1.0f, 0.0f, 1.0f};
    static const FLOAT red[4] = {1.0f, 0.0f, 0.0f, 1.0f};
    D3D12_RECT quadrant = {0, 0, (LONG)SOURCE_WIDTH, (LONG)SOURCE_HEIGHT};
    ID3D12CommandAllocator *allocators[TEARING_BURST_SLOTS] = {};
    ID3D12GraphicsCommandList *lists[TEARING_BURST_SLOTS] = {};
    ID3D12Fence *burst_fence = NULL;
    IDXGISwapChain3 *chain = NULL;
    LARGE_INTEGER start, end, frequency;
    HANDLE burst_event = NULL;
    ULONG elapsed_ms;
    UINT frames = 0, i;
    HRESULT hr = S_OK;

    chain = CreateChain(context, factory, window, DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING);
    if (!chain)
        return;

    burst_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(burst_event != NULL, "CreateEventW: %lu\n", GetLastError());
    hr = context->device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence),
                                      reinterpret_cast<void **>(&burst_fence));
    ok(hr == S_OK && burst_fence, "CreateFence: %#lx\n", hr);
    for (i = 0; i < TEARING_BURST_SLOTS && SUCCEEDED(hr); ++i)
    {
        hr = context->device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                     __uuidof(ID3D12CommandAllocator),
                                                     reinterpret_cast<void **>(&allocators[i]));
        ok(hr == S_OK && allocators[i], "CreateCommandAllocator %u: %#lx\n", i, hr);
        if (SUCCEEDED(hr))
        {
            hr = context->device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocators[i], NULL,
                                                    __uuidof(ID3D12GraphicsCommandList),
                                                    reinterpret_cast<void **>(&lists[i]));
            ok(hr == S_OK && lists[i], "CreateCommandList %u: %#lx\n", i, hr);
            if (SUCCEEDED(hr))
                hr = lists[i]->Close();
        }
    }

    if (burst_event && burst_fence && SUCCEEDED(hr))
    {
        QueryPerformanceFrequency(&frequency);
        QueryPerformanceCounter(&start);
        while (frames < TEARING_SUSTAINED_FRAMES)
        {
            UINT slot = frames % TEARING_BURST_SLOTS;
            D3D12_CPU_DESCRIPTOR_HANDLE rtv = d3d12_test_rtv(context, 1 + slot);
            ID3D12Resource *buffer = NULL;
            ID3D12CommandList *cmd_list;

            if (frames >= TEARING_BURST_SLOTS)
            {
                UINT64 needed = frames - TEARING_BURST_SLOTS + 1;
                if (burst_fence->GetCompletedValue() < needed)
                {
                    hr = burst_fence->SetEventOnCompletion(needed, burst_event);
                    ok(hr == S_OK, "SetEventOnCompletion: %#lx\n", hr);
                    if (FAILED(hr) || WaitForSingleObject(burst_event, D3D12_TEST_WAIT) != WAIT_OBJECT_0)
                        break;
                }
            }

            hr = chain->GetBuffer(chain->GetCurrentBackBufferIndex(), __uuidof(ID3D12Resource),
                                  reinterpret_cast<void **>(&buffer));
            ok(hr == S_OK && buffer, "GetBuffer %u: %#lx\n", frames, hr);
            if (!buffer)
                break;

            hr = allocators[slot]->Reset();
            ok(hr == S_OK, "allocator Reset %u: %#lx\n", frames, hr);
            if (FAILED(hr))
            {
                buffer->Release();
                break;
            }
            hr = lists[slot]->Reset(allocators[slot], NULL);
            ok(hr == S_OK, "list Reset %u: %#lx\n", frames, hr);
            if (FAILED(hr))
            {
                buffer->Release();
                break;
            }

            context->device->CreateRenderTargetView(buffer, NULL, rtv);
            d3d12_test_transition(lists[slot], buffer, D3D12_RESOURCE_STATE_PRESENT,
                                  D3D12_RESOURCE_STATE_RENDER_TARGET);
            if (frames + 1 == TEARING_SUSTAINED_FRAMES)
            {
                lists[slot]->ClearRenderTargetView(rtv, green, 0, NULL);
                lists[slot]->ClearRenderTargetView(rtv, red, 1, &quadrant);
            }
            else
            {
                lists[slot]->ClearRenderTargetView(rtv, blue, 0, NULL);
            }
            d3d12_test_transition(lists[slot], buffer, D3D12_RESOURCE_STATE_RENDER_TARGET,
                                  D3D12_RESOURCE_STATE_PRESENT);
            buffer->Release();

            hr = lists[slot]->Close();
            ok(hr == S_OK, "list Close %u: %#lx\n", frames, hr);
            if (FAILED(hr))
                break;

            cmd_list = lists[slot];
            context->queue->ExecuteCommandLists(1, &cmd_list);
            hr = context->queue->Signal(burst_fence, frames + 1);
            ok(hr == S_OK, "Signal %u: %#lx\n", frames, hr);
            if (FAILED(hr))
                break;

            hr = chain->Present(0, DXGI_PRESENT_ALLOW_TEARING);
            ok(hr == S_OK, "Sustained tearing Present %u: %#lx\n", frames, hr);
            if (FAILED(hr))
                break;
            ++frames;
        }
        QueryPerformanceCounter(&end);
        elapsed_ms = (ULONG)((end.QuadPart - start.QuadPart) * 1000 / frequency.QuadPart);
        ok(frames == TEARING_SUSTAINED_FRAMES, "%u of %u sustained tearing presents succeeded\n",
           frames, TEARING_SUSTAINED_FRAMES);
        trace("%u sustained tearing presents took %lu ms\n", frames, elapsed_ms);
        ok(d3d12_test_wait_queue(context->device, context->queue, D3D12_TEST_WAIT),
           "The queue did not go idle after sustained tearing presents\n");
        if (frames == TEARING_SUSTAINED_FRAMES)
        {
            ok(WaitForScreenColor(screen, origin, SWAPCHAIN_WIDTH * 3 / 4, SWAPCHAIN_HEIGHT * 3 / 4, RGB(0, 255, 0)),
               "The final sustained tearing present never reached the screen\n");
            ok(WaitForScreenColor(screen, origin, SWAPCHAIN_WIDTH / 4, SWAPCHAIN_HEIGHT / 4, RGB(255, 0, 0)),
               "The final sustained tearing present quadrant never reached the screen\n");
        }
    }

    d3d12_test_wait_queue(context->device, context->queue, D3D12_TEST_WAIT);
    for (i = 0; i < TEARING_BURST_SLOTS; ++i)
    {
        if (lists[i]) lists[i]->Release();
        if (allocators[i]) allocators[i]->Release();
    }
    if (burst_fence) burst_fence->Release();
    if (burst_event) CloseHandle(burst_event);
    chain->Release();
}

/* DXGI_PRESENT_ALLOW_TEARING needs a swap chain created for it and a sync interval of 0; such presents are not held
 * to the refresh rate, keep the back buffer order and reach the screen. */
static void TestTearingPresents(struct d3d12_test_context *context, IDXGIFactory2 *factory, HDC screen)
{
    IDXGIFactory5 *factory5 = NULL;
    IDXGISwapChain3 *chain;
    LARGE_INTEGER start, end, frequency;
    POINT origin = {340 + SWAPCHAIN_WIDTH + 16, 300};
    DEVMODEW mode = {};
    ULONG refresh, budget_ms, elapsed_ms;
    BOOL supported = FALSE;
    UINT frames = 0, index;
    HWND window;
    HRESULT hr;

    hr = factory->QueryInterface(__uuidof(IDXGIFactory5), reinterpret_cast<void **>(&factory5));
    ok(hr == S_OK, "IDXGIFactory5: %#lx\n", hr);
    if (factory5)
    {
        hr = factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &supported, sizeof(supported));
        ok(hr == S_OK, "CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING): %#lx\n", hr);
        factory5->Release();
    }
    if (!supported)
    {
        skip("Tearing presents are not supported\n");
        return;
    }
    window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"STATIC", L"d3d12 tearing", WS_POPUP | WS_VISIBLE,
                             origin.x, origin.y, SWAPCHAIN_WIDTH, SWAPCHAIN_HEIGHT, NULL, NULL, NULL, NULL);
    ok(window != NULL, "CreateWindow: %lu\n", GetLastError());
    if (!window)
        return;

    chain = CreateChain(context, factory, window, 0);
    if (chain)
    {
        hr = chain->Present(0, DXGI_PRESENT_ALLOW_TEARING);
        ok(hr == DXGI_ERROR_INVALID_CALL, "Tearing present without the creation flag: %#lx\n", hr);
        chain->Release();
    }
    chain = CreateChain(context, factory, window, DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING);
    if (chain)
    {
        hr = chain->Present(1, DXGI_PRESENT_ALLOW_TEARING);
        ok(hr == DXGI_ERROR_INVALID_CALL, "Tearing present with a sync interval of 1: %#lx\n", hr);
        mode.dmSize = sizeof(mode);
        refresh = EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &mode) && mode.dmDisplayFrequency > 1 ?
                  mode.dmDisplayFrequency : 60;
        QueryPerformanceFrequency(&frequency);
        QueryPerformanceCounter(&start);
        while (frames < TEARING_FRAMES)
        {
            index = chain->GetCurrentBackBufferIndex();
            ok(index == frames % 2, "Back buffer %u before present %u\n", index, frames);
            if (!PresentQuadrant(context, chain, DXGI_PRESENT_ALLOW_TEARING))
                break;
            ++frames;
        }
        QueryPerformanceCounter(&end);
        elapsed_ms = (ULONG)((end.QuadPart - start.QuadPart) * 1000 / frequency.QuadPart);
        budget_ms = TEARING_FRAMES * 1000 / refresh / 4;
        ok(frames == TEARING_FRAMES, "%u of %u tearing presents succeeded\n", frames, TEARING_FRAMES);
        trace("%u tearing presents took %lu ms, budget %lu ms at %lu Hz\n", frames, elapsed_ms, budget_ms, refresh);
        /* TODO: that tearing presents do not wait for vertical blanks needs a non-timing check */
        ok(WaitForScreenColor(screen, origin, SWAPCHAIN_WIDTH * 3 / 4, SWAPCHAIN_HEIGHT * 3 / 4, RGB(0, 0, 255)),
           "The last tearing present never reached the screen\n");
        ok(WaitForScreenColor(screen, origin, SWAPCHAIN_WIDTH / 4, SWAPCHAIN_HEIGHT / 4, RGB(255, 0, 0)),
           "The last tearing present never reached the screen\n");
        d3d12_test_wait_queue(context->device, context->queue, D3D12_TEST_WAIT);
        chain->Release();
    }
    TestSustainedTearingPresents(context, factory, window, screen, origin);
    DestroyWindow(window);
}

static void TestLatencyWaitsForFrame(struct d3d12_test_context *context, IDXGIFactory2 *factory, HWND window,
                                     HDC screen, POINT origin)
{
    static const FLOAT green[4] = {0.0f, 1.0f, 0.0f, 1.0f};
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = d3d12_test_rtv(context, 0);
    ID3D12CommandList *lists[1];
    ID3D12Resource *buffer = NULL;
    IDXGISwapChain3 *chain;
    ID3D12Fence *gate = NULL;
    HANDLE latency;
    UINT available = 0;
    DWORD wait;
    HRESULT hr;

    chain = CreateChain(context, factory, window, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT);
    if (!chain)
        return;
    latency = chain->GetFrameLatencyWaitableObject();
    ok(latency != NULL, "GetFrameLatencyWaitableObject returned NULL\n");
    hr = context->device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), reinterpret_cast<void **>(&gate));
    ok(hr == S_OK && gate, "CreateFence: %#lx\n", hr);
    if (latency && gate)
    {
        while (available < DXGI_MAX_SWAP_CHAIN_BUFFERS && WaitForSingleObject(latency, 0) == WAIT_OBJECT_0)
            ++available;
        ok(available && available < DXGI_MAX_SWAP_CHAIN_BUFFERS, "%u frames of latency before the first present\n",
           available);
        hr = chain->GetBuffer(chain->GetCurrentBackBufferIndex(), __uuidof(ID3D12Resource),
                              reinterpret_cast<void **>(&buffer));
        ok(hr == S_OK && buffer, "GetBuffer: %#lx\n", hr);
        hr = context->allocator->Reset();
        ok(hr == S_OK, "allocator Reset: %#lx\n", hr);
        hr = context->list->Reset(context->allocator, NULL);
        ok(hr == S_OK, "list Reset: %#lx\n", hr);
        if (buffer)
        {
            context->device->CreateRenderTargetView(buffer, NULL, rtv);
            d3d12_test_transition(context->list, buffer, D3D12_RESOURCE_STATE_PRESENT,
                                  D3D12_RESOURCE_STATE_RENDER_TARGET);
            context->list->ClearRenderTargetView(rtv, green, 0, NULL);
            d3d12_test_transition(context->list, buffer, D3D12_RESOURCE_STATE_RENDER_TARGET,
                                  D3D12_RESOURCE_STATE_PRESENT);
            buffer->Release();
        }
        hr = context->list->Close();
        ok(hr == S_OK, "list Close: %#lx\n", hr);
        hr = context->queue->Wait(gate, 1);
        ok(hr == S_OK, "Wait: %#lx\n", hr);
        lists[0] = context->list;
        context->queue->ExecuteCommandLists(1, lists);
        hr = chain->Present(0, 0);
        ok(hr == S_OK, "Present behind an unsignaled fence: %#lx\n", hr);
        wait = WaitForSingleObject(latency, 0);
        ok(wait == WAIT_TIMEOUT, "The frame latency object was released before the frame's queue work ran: %#lx\n",
           wait);
        hr = gate->Signal(1);
        ok(hr == S_OK, "Signal: %#lx\n", hr);
        wait = WaitForSingleObject(latency, D3D12_TEST_WAIT);
        ok(wait == WAIT_OBJECT_0, "The frame latency object was not released once the frame's queue work ran: %#lx\n",
           wait);
        ok(d3d12_test_wait_queue(context->device, context->queue, D3D12_TEST_WAIT), "The queue did not go idle\n");
        ok(WaitForScreenColor(screen, origin, SWAPCHAIN_WIDTH / 2, SWAPCHAIN_HEIGHT / 2, RGB(0, 255, 0)),
           "The frame rendered behind the fence never reached the screen\n");
    }
    if (gate) gate->Release();
    if (latency) CloseHandle(latency);
    chain->Release();
}

static void TestQueuedFrameLimit(struct d3d12_test_context *context, IDXGIFactory2 *factory, HWND window)
{
    static const struct { UINT flags, interval, present; } cases[] =
    {
        {0, 0, 0},
        {0, 1, 0},
        {DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING, 0, DXGI_PRESENT_ALLOW_TEARING},
    };
    IDXGIFactory5 *factory5 = NULL;
    BOOL tearing = FALSE;
    HRESULT hr;

    if (SUCCEEDED(factory->QueryInterface(__uuidof(IDXGIFactory5), reinterpret_cast<void **>(&factory5))))
    {
        factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof(tearing));
        factory5->Release();
    }
    for (UINT i = 0; i < ARRAYSIZE(cases); ++i)
    {
        IDXGISwapChain3 *chain;
        ID3D12Fence *gate = NULL;
        UINT accepted = 0;

        if (cases[i].flags && !tearing)
        {
            skip("No tearing\n");
            continue;
        }
        chain = CreateChain(context, factory, window, cases[i].flags);
        if (!chain)
            continue;
        hr = context->device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), reinterpret_cast<void **>(&gate));
        ok(hr == S_OK && gate, "CreateFence: %#lx\n", hr);
        if (gate)
        {
            hr = context->queue->Wait(gate, 1);
            ok(hr == S_OK, "Wait: %#lx\n", hr);
            while (accepted < 8 && (hr = chain->Present(cases[i].interval, cases[i].present | DXGI_PRESENT_DO_NOT_WAIT)) == S_OK)
                ++accepted;
            ok(accepted == 3 && hr == DXGI_ERROR_WAS_STILL_DRAWING, "Case %u: %u frames were queued, then %#lx\n", i, accepted, hr);
            ok(chain->GetCurrentBackBufferIndex() == accepted % 2, "Case %u: the back buffer is %u\n", i, chain->GetCurrentBackBufferIndex());
            hr = chain->Present(0, DXGI_PRESENT_TEST);
            ok(hr == S_OK, "Case %u: a test present returned %#lx\n", i, hr);
            hr = gate->Signal(1);
            ok(hr == S_OK, "Signal: %#lx\n", hr);
            hr = chain->Present(cases[i].interval, cases[i].present);
            ok(hr == S_OK, "Case %u: the present after the wait returned %#lx\n", i, hr);
            ok(d3d12_test_wait_queue(context->device, context->queue, D3D12_TEST_WAIT), "The queue did not go idle\n");
            gate->Release();
        }
        chain->Release();
    }
}

static BOOL GetFrames(IDXGISwapChain3 *chain, LIBERNT_SWAPCHAIN_FRAMES *frames)
{
    UINT size = sizeof(*frames);

    return chain->GetPrivateData(GUID_LiberNTSwapChainFrames, &size, frames) == S_OK && size == sizeof(*frames);
}

static BOOL WaitFence(ID3D12Fence *fence, UINT64 value)
{
    HANDLE event = CreateEventW(NULL, FALSE, FALSE, NULL);
    BOOL reached = FALSE;

    if (event && SUCCEEDED(fence->SetEventOnCompletion(value, event)))
        reached = WaitForSingleObject(event, D3D12_TEST_WAIT) == WAIT_OBJECT_0;
    if (event) CloseHandle(event);
    return reached;
}

static void TestDroppedFrameSignal(struct d3d12_test_context *context, IDXGIFactory2 *factory, HWND window)
{
    static const UINT flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    LIBERNT_SWAPCHAIN_FRAMES frames;
    ID3D12Fence *gates[2] = {}, *marker = NULL;
    IDXGISwapChain3 *chain;
    HRESULT hr;
    UINT i;

    chain = CreateChain(context, factory, window, flags);
    if (!chain)
        return;
    if (!GetFrames(chain, &frames))
    {
        skip("The swap chain does not report its frames\n");
        chain->Release();
        return;
    }
    for (i = 0; i < 2; ++i)
    {
        hr = context->device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence),
                                          reinterpret_cast<void **>(&gates[i]));
        ok(hr == S_OK, "CreateFence %u: %#lx\n", i, hr);
    }
    hr = context->device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), reinterpret_cast<void **>(&marker));
    ok(hr == S_OK, "CreateFence marker: %#lx\n", hr);
    if (gates[0] && gates[1] && marker)
    {
        hr = context->queue->Wait(gates[0], 1);
        ok(hr == S_OK, "Wait: %#lx\n", hr);
        hr = chain->Present(0, 0);
        ok(hr == S_OK, "Present behind the first fence: %#lx\n", hr);
        hr = context->queue->Signal(marker, 1);
        ok(hr == S_OK, "Signal marker: %#lx\n", hr);
        hr = chain->ResizeBuffers(0, SWAPCHAIN_WIDTH, SWAPCHAIN_HEIGHT, DXGI_FORMAT_UNKNOWN, flags);
        ok(hr == S_OK, "ResizeBuffers with a frame waiting on the queue: %#lx\n", hr);
        ok(GetFrames(chain, &frames) && !frames.Completed && frames.Dropped == 1,
           "After the first resize: %lu frames completed, %lu dropped\n", frames.Completed, frames.Dropped);

        hr = context->queue->Wait(gates[1], 1);
        ok(hr == S_OK, "Wait: %#lx\n", hr);
        hr = chain->Present(0, 0);
        ok(hr == S_OK, "Present behind the second fence: %#lx\n", hr);
        hr = gates[0]->Signal(1);
        ok(hr == S_OK, "Signal: %#lx\n", hr);
        ok(WaitFence(marker, 1), "The queue did not pass the dropped frame\n");
        hr = chain->ResizeBuffers(0, SWAPCHAIN_WIDTH, SWAPCHAIN_HEIGHT, DXGI_FORMAT_UNKNOWN, flags);
        ok(hr == S_OK, "ResizeBuffers with a frame waiting on the queue: %#lx\n", hr);
        ok(GetFrames(chain, &frames) && !frames.Completed,
           "A frame behind an unsignaled fence was completed by the late signal of a dropped frame: "
           "%lu frames completed, %lu dropped\n", frames.Completed, frames.Dropped);

        hr = gates[1]->Signal(1);
        ok(hr == S_OK, "Signal: %#lx\n", hr);
        ok(d3d12_test_wait_queue(context->device, context->queue, D3D12_TEST_WAIT), "The queue did not go idle\n");
    }
    if (marker) marker->Release();
    for (i = 0; i < 2; ++i)
        if (gates[i]) gates[i]->Release();
    chain->Release();
}

static void TestFullscreenWithLatencyObject(struct d3d12_test_context *context, IDXGIFactory2 *factory)
{
    IDXGISwapChain3 *plain, *waitable;
    HRESULT plain_hr, hr;
    BOOL fullscreen;
    HANDLE latency;
    HWND window;

    window = CreateWindowExW(0, L"STATIC", L"d3d12 fullscreen", WS_POPUP | WS_VISIBLE, 0, 0, SWAPCHAIN_WIDTH, SWAPCHAIN_HEIGHT,
                             NULL, NULL, NULL, NULL);
    ok(window != NULL, "CreateWindow: %lu\n", GetLastError());
    if (!window)
        return;
    SetForegroundWindow(window);
    plain = CreateChain(context, factory, window, 0);
    if (plain)
    {
        plain_hr = plain->SetFullscreenState(TRUE, NULL);
        ok(plain_hr == S_OK || plain_hr == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE, "SetFullscreenState without a latency object: %#lx\n", plain_hr);
        if (plain_hr == S_OK)
        {
            hr = plain->SetFullscreenState(FALSE, NULL);
            ok(hr == S_OK, "Leaving fullscreen without a latency object: %#lx\n", hr);
        }
        plain->Release();
        waitable = CreateChain(context, factory, window, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT);
        if (waitable)
        {
            latency = waitable->GetFrameLatencyWaitableObject();
            ok(latency != NULL, "No frame latency waitable object\n");
            hr = waitable->SetFullscreenState(TRUE, NULL);
            ok(hr == plain_hr, "SetFullscreenState with a latency object: %#lx, without one %#lx\n", hr, plain_hr);
            if (hr == S_OK)
            {
                fullscreen = FALSE;
                hr = waitable->GetFullscreenState(&fullscreen, NULL);
                ok(hr == S_OK && fullscreen, "GetFullscreenState: %#lx, fullscreen %d\n", hr, fullscreen);
                hr = waitable->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT);
                ok(hr == S_OK, "ResizeBuffers in fullscreen: %#lx\n", hr);
                if (latency)
                    ok(WaitForSingleObject(latency, 0) == WAIT_OBJECT_0, "The latency object is not signalled in fullscreen\n");
                hr = waitable->SetFullscreenState(FALSE, NULL);
                ok(hr == S_OK, "Leaving fullscreen with a latency object: %#lx\n", hr);
            }
            if (latency) CloseHandle(latency);
            waitable->Release();
        }
    }
    DestroyWindow(window);
}

static void TestOccludedPresentReleasesLatency(struct d3d12_test_context *context, IDXGIFactory2 *factory)
{
    IDXGISwapChain3 *chain;
    HWND window, other;
    BOOL fullscreen = FALSE;
    HANDLE latency;
    HRESULT hr;

    window = CreateWindowExW(0, L"STATIC", L"d3d12 occluded", WS_POPUP | WS_VISIBLE, 0, 0, SWAPCHAIN_WIDTH, SWAPCHAIN_HEIGHT,
                             NULL, NULL, NULL, NULL);
    other = CreateWindowExW(0, L"STATIC", L"d3d12 focus thief", WS_POPUP | WS_VISIBLE, SWAPCHAIN_WIDTH, 0, SWAPCHAIN_WIDTH,
                            SWAPCHAIN_HEIGHT, NULL, NULL, NULL, NULL);
    ok(window && other, "CreateWindow: %lu\n", GetLastError());
    if (!window || !other)
        goto done;
    keybd_event(VK_MENU, 0, 0, 0);
    keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
    SetForegroundWindow(window);
    ok(GetForegroundWindow() == window, "The test window is not in the foreground\n");
    chain = CreateChain(context, factory, window, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT);
    if (!chain)
        goto done;
    hr = chain->SetMaximumFrameLatency(1);
    ok(hr == S_OK, "SetMaximumFrameLatency: %#lx\n", hr);
    latency = chain->GetFrameLatencyWaitableObject();
    ok(latency != NULL, "No frame latency waitable object\n");
    hr = chain->SetFullscreenState(TRUE, NULL);
    if (hr == S_OK && latency)
    {
        chain->GetFullscreenState(&fullscreen, NULL);
        ok(fullscreen, "The swap chain did not go fullscreen\n");
        hr = chain->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT);
        ok(hr == S_OK, "ResizeBuffers in fullscreen: %#lx\n", hr);
        ok(WaitForSingleObject(latency, 0) == WAIT_OBJECT_0, "The first frame slot is not free\n");
        SetForegroundWindow(other);
        ok(GetForegroundWindow() == other, "The other window did not take the foreground\n");
        hr = chain->Present(0, 0);
        ok(hr == DXGI_STATUS_OCCLUDED, "Present after losing the focus: %#lx\n", hr);
        ok(WaitForSingleObject(latency, 0) == WAIT_OBJECT_0, "The occluded present did not give its frame slot back\n");
        chain->SetFullscreenState(FALSE, NULL);
    }
    else
        skip("Fullscreen is not available: %#lx\n", hr);
    if (latency) CloseHandle(latency);
    d3d12_test_wait_queue(context->device, context->queue, D3D12_TEST_WAIT);
    chain->Release();
done:
    if (other) DestroyWindow(other);
    if (window) DestroyWindow(window);
}

static DWM_FLIP_STATS ObserveFlip()
{
    typedef DWORD_PTR (NTAPI *Call)(DWORD_PTR, DWORD);
    Call call = reinterpret_cast<Call>(GetProcAddress(GetModuleHandleW(L"win32u.dll"), "NtUserCallOneParam"));
    DWM_FLIP_QUERY query = {};
    query.Exchange.StructSize = sizeof(query.Exchange);
    query.Exchange.Action = DWM_DX_SURFACE_FLIP_STATS;
    if (!call || call(reinterpret_cast<DWORD_PTR>(&query), DWM_ROUTINE_DXSURFACE)) return {};
    return query.Stats;
}

typedef HRESULT (WINAPI *FlushDesktop)();

static void TestReplacement(d3d12_test_context *context, IDXGIFactory2 *factory, HWND window, FlushDesktop flush, bool require)
{
    UINT width = GetSystemMetrics(SM_CXSCREEN), height = GetSystemMetrics(SM_CYSCREEN);
    IDXGISwapChain3 *chain = CreateChain(context, factory, window, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT,
            width, height, 3);
    if (!chain) return;
    HANDLE credit = chain->GetFrameLatencyWaitableObject();
    ok(credit && WaitForSingleObject(credit, 0) == WAIT_OBJECT_0, "Missing initial credit\n");
    DWM_FLIP_STATS first = {};
    for (UINT i = 0; i < 4; ++i)
    {
        if (!PresentQuadrant(context, chain, 0, false, 1)) break;
        ok(WaitForSingleObject(credit, INFINITE) == WAIT_OBJECT_0, "No synchronized credit\n");
        ok(WaitForSingleObject(credit, 0) == WAIT_TIMEOUT, "Duplicate synchronized credit\n");
        ok(flush() == S_OK, "Synchronized flush failed\n");
        DWM_FLIP_STATS seen = ObserveFlip();
        if (!i) first = seen;
        if (require || first.Scanout)
            ok(seen.Scanout && seen.Latches == first.Latches + i, "Lost ordered flip %u\n", i);
    }
    HWND desktop = GetDesktopWindow();
    DWM_FLIP_STATS before = ObserveFlip();
    ok(SetPropW(desktop, DWM_PROP_COMPOSITION_HOLD, ULongToHandle(GetTickCount() | 1)), "Cannot hold composition\n");
    for (UINT i = 0; i < 8; ++i)
    {
        if (!PresentQuadrant(context, chain, DXGI_PRESENT_DO_NOT_WAIT, i == 7)) break;
        ok(WaitForSingleObject(credit, INFINITE) == WAIT_OBJECT_0, "No replacement credit %u\n", i);
        ok(WaitForSingleObject(credit, 0) == WAIT_TIMEOUT, "Duplicate replacement credit %u\n", i);
        ok(chain->GetCurrentBackBufferIndex() == (i + 5) % 3, "Wrong buffer %u\n", i);
        DWM_FLIP_STATS seen = ObserveFlip();
        ok(!seen.Scanout && seen.Latches == before.Latches, "Zero interval armed flip %u\n", i);
        if (before.Scanout) ok(seen.Presented == before.Presented, "Composition advanced during hold %u\n", i);
    }
    RemovePropW(desktop, DWM_PROP_COMPOSITION_HOLD);
    ok(flush() == S_OK, "Replacement flush failed\n");
    DWM_FLIP_STATS after = ObserveFlip();
    ok(after.Presented > before.Presented && after.Latches == before.Latches, "Replacement was not composed\n");
    if (before.Scanout)
    {
        ok(after.Fallbacks == before.Fallbacks + 1, "Expected one fallback\n");
        ok(after.EventRevocations > before.EventRevocations, "Scanout grant not withdrawn\n");
    }
    HDC screen = GetDC(NULL);
    ok(GetPixel(screen, width / 2, height / 2) == RGB(255, 0, 0), "Newest frame missing\n");
    ok(GetPixel(screen, 20, 20) == RGB(0, 0, 255), "Newest quadrant missing\n");
    ReleaseDC(NULL, screen);
    ok(flush() == S_OK, "Capture flush failed\n");
    ok(SetPropW(desktop, DWM_PROP_COMPOSITION_HOLD, ULongToHandle(GetTickCount() | 1)), "Cannot hold final frame\n");
    if (PresentQuadrant(context, chain))
        ok(WaitForSingleObject(credit, INFINITE) == WAIT_OBJECT_0, "No final credit\n");
    chain->Release();
    RemovePropW(desktop, DWM_PROP_COMPOSITION_HOLD);
    ok(flush() == S_OK, "Destruction flush failed\n");
    ok(!ObserveFlip().Scanout, "Destroyed chain retained scanout\n");
    ok(WaitForSingleObject(credit, 0) == WAIT_TIMEOUT, "Duplicate credit on destruction\n");
    if (credit) CloseHandle(credit);
}

static void TestIndependentFlip(d3d12_test_context *context, IDXGIFactory2 *factory, bool require, DXGI_FORMAT format)
{
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    FlushDesktop flush = dwm ? reinterpret_cast<FlushDesktop>(GetProcAddress(dwm, "DwmFlush")) : NULL;
    int width = GetSystemMetrics(SM_CXSCREEN), height = GetSystemMetrics(SM_CYSCREEN);
    HWND window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", NULL, WS_POPUP | WS_VISIBLE,
            0, 0, width, height, NULL, NULL, NULL, NULL);
    ok(window && flush, "Failed to prepare the desktop\n");
    if (window && flush)
    {
        SetForegroundWindow(window);
        UpdateWindow(window);
        HCURSOR cursor = SetCursor(NULL);
        IDXGISwapChain3 *chain = CreateChain(context, factory, window, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT,
                width, height, 2, format);
        if (chain)
        {
            HANDLE credit = chain->GetFrameLatencyWaitableObject();
            ok(credit && WaitForSingleObject(credit, 0) == WAIT_OBJECT_0, "Missing initial credit\n");
            DWM_FLIP_STATS first = {};
            for (UINT i = 0; i < 6; ++i)
            {
                if (!PresentQuadrant(context, chain, i == 2 ? DXGI_PRESENT_DO_NOT_WAIT : 0, i % 2, 1)) break;
                ok(WaitForSingleObject(credit, INFINITE) == WAIT_OBJECT_0, "Credit failed\n");
                ok(flush() == S_OK, "Flush failed\n");
                DWM_FLIP_STATS seen = ObserveFlip();
                if (!i)
                {
                    first = seen;
                    ok(first.Window == reinterpret_cast<ULONG_PTR>(window) && first.Grants, "No nomination\n");
                    if (require) ok(first.Scanout, "No grant\n");
                }
                else if (first.Scanout)
                {
                    ok(seen.Scanout && seen.Latches == first.Latches + i, "Lost flip %u\n", i);
                    ok(seen.Presented == first.Presented, "DWM redrew flip %u\n", i);
                }
                ok(chain->GetCurrentBackBufferIndex() == (i + 1) % 2, "Wrong next buffer %u\n", i);
            }
            DWM_FLIP_STATS before = ObserveFlip();
            if (PresentQuadrant(context, chain))
            {
                ok(WaitForSingleObject(credit, INFINITE) == WAIT_OBJECT_0, "No interval-zero credit\n");
                ok(flush() == S_OK, "Interval-zero flush failed\n");
                DWM_FLIP_STATS composed = ObserveFlip();
                ok(composed.Latches == before.Latches && composed.Presented > before.Presented, "Interval zero was not composed\n");
                if (before.Scanout) ok(composed.Fallbacks == before.Fallbacks + 1, "Missing fallback\n");
                if (PresentQuadrant(context, chain, 0, true, 1))
                {
                    ok(WaitForSingleObject(credit, INFINITE) == WAIT_OBJECT_0, "No restart credit\n");
                    ok(flush() == S_OK, "Restart flush failed\n");
                    DWM_FLIP_STATS resumed = ObserveFlip();
                    ok(resumed.Latches == composed.Latches + !!composed.Scanout, "Unexpected restart latch count\n");
                    ok((resumed.Presented == composed.Presented) == !!composed.Scanout, "Unexpected restart composition\n");
                }
            }
            HDC screen = GetDC(NULL);
            ok(GetPixel(screen, width / 2, height / 2) == RGB(255, 0, 0), "Last red frame missing\n");
            ok(GetPixel(screen, 20, 20) == RGB(0, 0, 255), "Last blue quadrant missing\n");
            ReleaseDC(NULL, screen);
            ok(flush() == S_OK, "Capture flush failed\n");
            DWM_FLIP_STATS last = ObserveFlip();
            trace("Capture %I64u -> %I64u, presented %I64u -> %I64u, grants %I64u -> %I64u, revocations %I64u -> %I64u, scanout %lu\n",
                  first.Captures, last.Captures, first.Presented, last.Presented, first.Grants, last.Grants,
                  first.EventRevocations, last.EventRevocations, last.Scanout);
            ok(last.Captures > first.Captures && last.Presented > first.Presented, "Capture did not compose\n");
            ok(last.EventRevocations > first.EventRevocations && (!last.Scanout || last.Grants > first.Grants),
               "The original grant survived capture\n");
            if (format == DXGI_FORMAT_R10G10B10A2_UNORM)
            {
                ok(chain->SetColorSpace1(DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020) == S_OK, "HDR selection failed\n");
                if (PresentQuadrant(context, chain, 0, false, 1))
                {
                    ok(WaitForSingleObject(credit, INFINITE) == WAIT_OBJECT_0, "HDR credit failed\n");
                    ok(flush() == S_OK, "HDR flush failed\n");
                    DWM_FLIP_STATS hdr = ObserveFlip();
                    ok(!hdr.Scanout && hdr.Latches == last.Latches && hdr.Presented > last.Presented, "HDR frame was not composed\n");
                }
            }
            if (credit) CloseHandle(credit);
            chain->Release();
        }
        if (format == DXGI_FORMAT_B8G8R8A8_UNORM) TestReplacement(context, factory, window, flush, require);
        SetCursor(cursor);
    }
    if (window) DestroyWindow(window);
    if (dwm) FreeLibrary(dwm);
}

START_TEST(swapchain)
{
    struct d3d12_test_context context;
    DXGI_SWAP_CHAIN_DESC1 desc = {};
    IDXGISwapChain1 *chain1 = NULL;
    IDXGISwapChain3 *chain = NULL;
    IDXGIFactory2 *factory = NULL;
    POINT origin = {340, 300};
    UINT width = ~0u, height = ~0u;
    HWND window;
    HDC screen;
    HRESULT hr;

    if (!d3d12_test_init(&context))
    {
        skip("No D3D12 device\n");
        return;
    }
    hr = context.list->Close();
    ok(hr == S_OK, "Close the initial list: %#lx\n", hr);
    hr = CreateDXGIFactory2(0, __uuidof(IDXGIFactory2), reinterpret_cast<void **>(&factory));
    ok(hr == S_OK, "CreateDXGIFactory2: %#lx\n", hr);
    char **args;
    if (factory && winetest_get_mainargs(&args) > 2 && (!strcmp(args[2], "independent") || !strcmp(args[2], "mock")))
    {
        DXGI_FORMAT format = DXGI_FORMAT_B8G8R8A8_UNORM;
        if (winetest_get_mainargs(&args) > 3)
            format = !strcmp(args[3], "rgba") ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_R10G10B10A2_UNORM;
        TestIndependentFlip(&context, factory, !strcmp(args[2], "mock"), format);
        factory->Release();
        d3d12_test_destroy(&context);
        return;
    }
    window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"STATIC", L"d3d12 swapchain", WS_POPUP | WS_VISIBLE,
                             origin.x, origin.y, SWAPCHAIN_WIDTH, SWAPCHAIN_HEIGHT, NULL, NULL, NULL, NULL);
    ok(window != NULL, "CreateWindow: %lu\n", GetLastError());
    screen = GetDC(NULL);
    if (factory && window && screen)
    {
        desc.Width = SWAPCHAIN_WIDTH;
        desc.Height = SWAPCHAIN_HEIGHT;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.Scaling = DXGI_SCALING_STRETCH;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        hr = factory->CreateSwapChainForHwnd(context.queue, window, &desc, NULL, NULL, &chain1);
        ok(hr == S_OK && chain1, "CreateSwapChainForHwnd: %#lx\n", hr);
        if (chain1)
            hr = chain1->QueryInterface(__uuidof(IDXGISwapChain3), reinterpret_cast<void **>(&chain));
        ok(hr == S_OK && chain, "IDXGISwapChain3: %#lx\n", hr);
    }
    if (chain)
    {
        hr = chain->GetSourceSize(&width, &height);
        ok(hr == S_OK && width == SWAPCHAIN_WIDTH && height == SWAPCHAIN_HEIGHT,
           "Initial source %#lx %u x %u\n", hr, width, height);
        CheckSourceSize(chain, SWAPCHAIN_WIDTH + 1, SWAPCHAIN_HEIGHT, DXGI_ERROR_INVALID_CALL,
                        SWAPCHAIN_WIDTH, SWAPCHAIN_HEIGHT);
        CheckSourceSize(chain, 0, SWAPCHAIN_HEIGHT, S_OK, 0, SWAPCHAIN_HEIGHT);
        CheckSourceSize(chain, 0, 0, S_OK, 0, 0);
        CheckSourceSize(chain, SOURCE_WIDTH, SOURCE_HEIGHT, S_OK, SOURCE_WIDTH, SOURCE_HEIGHT);
        if (PresentQuadrant(&context, chain))
            ok(WaitForScreenColor(screen, origin, SWAPCHAIN_WIDTH * 3 / 4, SWAPCHAIN_HEIGHT * 3 / 4, RGB(255, 0, 0)),
               "The source region was not stretched over the window\n");
        CheckSourceSize(chain, SWAPCHAIN_WIDTH, SWAPCHAIN_HEIGHT, S_OK, SWAPCHAIN_WIDTH, SWAPCHAIN_HEIGHT);
        if (PresentQuadrant(&context, chain))
            ok(WaitForScreenColor(screen, origin, SWAPCHAIN_WIDTH * 3 / 4, SWAPCHAIN_HEIGHT * 3 / 4, RGB(0, 0, 255)),
               "The full source never reached the screen\n");
        CheckSourceSize(chain, SOURCE_WIDTH, SOURCE_HEIGHT, S_OK, SOURCE_WIDTH, SOURCE_HEIGHT);
        d3d12_test_wait_queue(context.device, context.queue, D3D12_TEST_WAIT);
        hr = chain->ResizeBuffers(0, SWAPCHAIN_WIDTH, SWAPCHAIN_HEIGHT, DXGI_FORMAT_UNKNOWN, 0);
        ok(hr == S_OK, "ResizeBuffers: %#lx\n", hr);
        width = height = ~0u;
        hr = chain->GetSourceSize(&width, &height);
        ok(hr == S_OK && width == SWAPCHAIN_WIDTH && height == SWAPCHAIN_HEIGHT,
           "After ResizeBuffers: GetSourceSize %#lx %u x %u\n", hr, width, height);
        chain->Release();
    }
    if (chain1) chain1->Release();
    if (factory && window && screen)
        TestLatencyWaitsForFrame(&context, factory, window, screen, origin);
    if (factory && window)
        TestQueuedFrameLimit(&context, factory, window);
    if (factory && window)
        TestDroppedFrameSignal(&context, factory, window);
    if (factory)
        TestFullscreenWithLatencyObject(&context, factory);
    if (factory)
        TestOccludedPresentReleasesLatency(&context, factory);
    if (factory && window)
        TracePresents(&context, factory, window);
    if (factory && screen)
        TestTearingPresents(&context, factory, screen);
    if (screen) ReleaseDC(NULL, screen);
    if (window) DestroyWindow(window);
    if (factory) factory->Release();
    d3d12_test_destroy(&context);
}
