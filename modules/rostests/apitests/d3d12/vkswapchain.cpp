/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Swap chain buffers of the D3D12 on Vulkan bridge belong to the bridge
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "d3d12_apitest.h"
#include "vkbridge.h"

#define BUFFER_COUNT 2u

static const void *
Methods(IUnknown *object)
{
    return *reinterpret_cast<const void **>(object);
}

static void
CheckBuffers(IDXGISwapChain *chain, ID3D12Resource *texture, const char *when)
{
    ID3D12Resource *buffer;
    HRESULT hr;
    UINT i;

    for (i = 0; i < BUFFER_COUNT; ++i)
    {
        buffer = NULL;
        hr = chain->GetBuffer(i, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&buffer));
        ok(hr == S_OK && buffer, "%s: GetBuffer(%u) gave %#lx\n", when, i, hr);
        if (!buffer)
            continue;
        ok(Methods(buffer) == Methods(texture), "%s: buffer %u has the methods %p, a texture of the device has %p\n",
           when, i, Methods(buffer), Methods(texture));
        buffer->Release();
    }
}

static void
TestSwapChain(IDXGIFactory1 *factory, ID3D12Device *device, ID3D12CommandQueue *queue)
{
    D3D12_HEAP_PROPERTIES heap = {};
    D3D12_RESOURCE_DESC texture_desc = {};
    DXGI_SWAP_CHAIN_DESC desc = {};
    ID3D12Resource *texture = NULL;
    IDXGISwapChain *chain = NULL;
    HWND window;
    BOOL drained;
    HRESULT hr;

    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    texture_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texture_desc.Width = 64;
    texture_desc.Height = 64;
    texture_desc.DepthOrArraySize = 1;
    texture_desc.MipLevels = 1;
    texture_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    texture_desc.SampleDesc.Count = 1;
    texture_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &texture_desc, D3D12_RESOURCE_STATE_COMMON,
            NULL, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&texture));
    ok(hr == S_OK && texture, "CreateCommittedResource: %#lx\n", hr);
    window = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"d3d12 bridge swap chain", WS_POPUP | WS_VISIBLE, 0, 0,
            64, 64, NULL, NULL, NULL, NULL);
    ok(window != NULL, "CreateWindow: %lu\n", GetLastError());
    if (texture && window)
    {
        desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = BUFFER_COUNT;
        desc.OutputWindow = window;
        desc.Windowed = TRUE;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        hr = factory->CreateSwapChain(queue, &desc, &chain);
        ok(hr == S_OK && chain, "CreateSwapChain: %#lx\n", hr);
    }
    if (chain)
    {
        CheckBuffers(chain, texture, "new swap chain");
        hr = chain->Present(0, 0);
        ok(hr == S_OK, "Present: %#lx\n", hr);
        drained = d3d12_test_wait_queue(device, queue, D3D12_TEST_WAIT);
        ok(drained, "The queue never drained\n");
        if (drained)
        {
            hr = chain->ResizeBuffers(0, 32, 32, DXGI_FORMAT_UNKNOWN, 0);
            ok(hr == S_OK, "ResizeBuffers: %#lx\n", hr);
            if (hr == S_OK)
                CheckBuffers(chain, texture, "resized swap chain");
        }
        chain->Release();
    }
    if (window)
        DestroyWindow(window);
    if (texture)
        texture->Release();
}

START_TEST(vkswapchain)
{
    D3D12_COMMAND_QUEUE_DESC queue_desc = {};
    ID3D12CommandQueue *queue = NULL;
    IDXGIFactory1 *factory = NULL;
    ID3D12Device *device = NULL;
    HMODULE bridge = NULL;
    HRESULT hr;

    if (!IsBridgeChild())
    {
        RunBridgeChild("vkswapchain");
        return;
    }
    if (!UseHardwareVulkan())
    {
        skip("No Vulkan\n");
        return;
    }
    hr = CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory));
    ok(hr == S_OK && factory, "CreateDXGIFactory1: %#lx\n", hr);
    if (!factory)
        return;
    hr = CreateBridgeDevice(factory, &device, &bridge);
    if (!bridge)
        skip("No D3D12 on Vulkan bridge\n");
    else
        ok(hr == S_OK && device, "CreateBridgeDevice: %#lx\n", hr);
    if (device)
    {
        queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        hr = device->CreateCommandQueue(&queue_desc, __uuidof(ID3D12CommandQueue), reinterpret_cast<void **>(&queue));
        ok(hr == S_OK && queue, "CreateCommandQueue: %#lx\n", hr);
        if (queue)
        {
            TestSwapChain(factory, device, queue);
            queue->Release();
        }
        device->Release();
    }
    if (bridge)
        FreeLibrary(bridge);
    factory->Release();
}
