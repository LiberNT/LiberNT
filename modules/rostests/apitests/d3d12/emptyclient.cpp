/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Direct3D 12 window swap chains on a window whose client area is empty
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "d3d12_apitest.h"
#include "vkbridge.h"

#define GROWN_WIDTH 200u
#define GROWN_HEIGHT 100u

static void CheckBuffers(IDXGISwapChain *chain, UINT width, UINT height, const char *when)
{
    DXGI_SWAP_CHAIN_DESC desc = {};
    ID3D12Resource *buffer = NULL;
    D3D12_RESOURCE_DESC buffer_desc;
    HRESULT hr;
    UINT i;

    hr = chain->GetDesc(&desc);
    ok(hr == S_OK, "%s: GetDesc %#lx\n", when, hr);
    ok(desc.BufferDesc.Width == width && desc.BufferDesc.Height == height,
       "%s: swap chain %u x %u, expected %u x %u\n", when, desc.BufferDesc.Width, desc.BufferDesc.Height,
       width, height);
    for (i = 0; i < desc.BufferCount; ++i)
    {
        hr = chain->GetBuffer(i, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&buffer));
        ok(hr == S_OK && buffer, "%s: GetBuffer(%u) %#lx\n", when, i, hr);
        if (!buffer)
            continue;
        buffer_desc = buffer->GetDesc();
        ok(buffer_desc.Width == width && buffer_desc.Height == height,
           "%s: buffer %u is %I64u x %u, expected %u x %u\n", when, i, buffer_desc.Width, buffer_desc.Height,
           width, height);
        buffer->Release();
        buffer = NULL;
    }
}

static void TestWindow(struct d3d12_test_context *context, IDXGIFactory *factory, int window_width,
                       int window_height, UINT width, UINT height)
{
    DXGI_SWAP_CHAIN_DESC desc = {};
    IDXGISwapChain *chain = NULL;
    char when[64];
    RECT client;
    HWND window;
    HRESULT hr;

    window = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"d3d12 empty client", WS_POPUP | WS_VISIBLE, 0, 0,
                             window_width, window_height, NULL, NULL, NULL, NULL);
    ok(window != NULL, "CreateWindow %d x %d: %lu\n", window_width, window_height, GetLastError());
    if (!window)
        return;
    ok(GetClientRect(window, &client) && client.right == window_width && client.bottom == window_height,
       "Client area of the %d x %d window is %ld x %ld\n", window_width, window_height, client.right, client.bottom);

    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.OutputWindow = window;
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    hr = factory->CreateSwapChain(context->queue, &desc, &chain);
    ok(hr == S_OK && chain, "CreateSwapChain on a %d x %d client area: %#lx\n", window_width, window_height, hr);
    if (chain)
    {
        sprintf(when, "%d x %d client area", window_width, window_height);
        CheckBuffers(chain, width, height, when);
        hr = chain->Present(0, 0);
        ok(hr == S_OK, "%s: Present(0, 0) %#lx\n", when, hr);
        hr = chain->Present(1, 0);
        ok(hr == S_OK, "%s: Present(1, 0) %#lx\n", when, hr);
        ok(d3d12_test_wait_queue(context->device, context->queue, D3D12_TEST_WAIT), "%s: the queue never drained\n",
           when);
        hr = chain->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, 0);
        ok(hr == S_OK, "%s: ResizeBuffers on the empty client area %#lx\n", when, hr);
        CheckBuffers(chain, width, height, when);
        hr = chain->Present(0, 0);
        ok(hr == S_OK, "%s: Present(0, 0) after ResizeBuffers %#lx\n", when, hr);
        ok(d3d12_test_wait_queue(context->device, context->queue, D3D12_TEST_WAIT), "%s: the queue never drained\n",
           when);

        ok(SetWindowPos(window, NULL, 0, 0, GROWN_WIDTH, GROWN_HEIGHT, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE),
           "SetWindowPos: %lu\n", GetLastError());
        if (IsBridgeChild())
        {
            hr = chain->Present(0, 0);
            ok(hr == S_OK, "%s: Present(0, 0) on the grown window %#lx\n", when, hr);
            ok(d3d12_test_wait_queue(context->device, context->queue, D3D12_TEST_WAIT), "%s: the queue never drained\n",
               when);
        }
        hr = chain->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, 0);
        ok(hr == S_OK, "%s: ResizeBuffers to the grown window %#lx\n", when, hr);
        sprintf(when, "%d x %d window grown", window_width, window_height);
        CheckBuffers(chain, GROWN_WIDTH, GROWN_HEIGHT, when);
        hr = chain->Present(0, 0);
        ok(hr == S_OK, "%s: Present(0, 0) %#lx\n", when, hr);
        ok(d3d12_test_wait_queue(context->device, context->queue, D3D12_TEST_WAIT), "%s: the queue never drained\n",
           when);
        chain->Release();
    }
    DestroyWindow(window);
}

/* Adapters that have a Vulkan driver but no D3D12 driver */
static void TestBridge(void)
{
    struct d3d12_test_context context = {};
    D3D12_COMMAND_QUEUE_DESC queue_desc = {};
    IDXGIFactory1 *factory = NULL;
    HMODULE bridge = NULL;
    HRESULT hr;

    if (!UseHardwareVulkan())
    {
        skip("No Vulkan\n");
        return;
    }
    hr = CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory));
    ok(hr == S_OK && factory, "CreateDXGIFactory1: %#lx\n", hr);
    if (!factory)
        return;
    hr = CreateBridgeDevice(factory, &context.device, &bridge);
    if (hr == DXGI_ERROR_UNSUPPORTED)
        skip("No D3D12 on Vulkan bridge\n");
    else
        ok(hr == S_OK && context.device, "CreateBridgeDevice: %#lx\n", hr);
    if (context.device)
    {
        queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        hr = context.device->CreateCommandQueue(&queue_desc, __uuidof(ID3D12CommandQueue),
                reinterpret_cast<void **>(&context.queue));
        ok(hr == S_OK && context.queue, "CreateCommandQueue: %#lx\n", hr);
    }
    if (context.queue)
    {
        TestWindow(&context, factory, 100, 0, 100, 8);
        TestWindow(&context, factory, 0, 50, 8, 50);
        TestWindow(&context, factory, 0, 0, 8, 8);
        context.queue->Release();
    }
    if (context.device)
        context.device->Release();
    if (bridge)
        FreeLibrary(bridge);
    factory->Release();
}

START_TEST(emptyclient)
{
    struct d3d12_test_context context;
    IDXGIFactory *factory = NULL;
    HRESULT hr;

    if (IsBridgeChild())
    {
        TestBridge();
        return;
    }
    RunBridgeChild("emptyclient");

    if (!d3d12_test_init(&context))
    {
        skip("No D3D12 device\n");
        return;
    }
    hr = context.list->Close();
    ok(hr == S_OK, "Close the initial list: %#lx\n", hr);
    hr = CreateDXGIFactory1(__uuidof(IDXGIFactory), reinterpret_cast<void **>(&factory));
    ok(hr == S_OK && factory, "CreateDXGIFactory1: %#lx\n", hr);
    if (factory)
    {
        TestWindow(&context, factory, 100, 0, 100, 8);
        TestWindow(&context, factory, 0, 50, 8, 50);
        TestWindow(&context, factory, 0, 0, 8, 8);
        factory->Release();
    }
    d3d12_test_destroy(&context);
}
